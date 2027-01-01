//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ・計算）
//	ファイル名	:	HsSpectrum.cpp
//	目的		:	Welch の方法のスペクトル
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "core/HsSpectrum.h"

#include <algorithm>
#include <cmath>
#include <new>
#include <utility>

#include "lib/base/HsNumText.h"
#include "lib/base/HsParallel.h"

// スレッドは使わない。設定は HsFftBand.cpp と同じにする
#define POCKETFFT_NO_MULTITHREADING
#include "pocketfft_hdronly.h"
#include "lib/base/HsTranslate.h"

namespace
{
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	計算の分け方
	//-----------------------------------------------------------------------------------------------------------------
	constexpr double	PI				= 3.14159265358979323846;
	constexpr int64_t	JOB_SAMPLES		= 1 << 16;			// 1つの仕事の新しい点数の目安。区切りの足し方を決めるので変えない
	constexpr int64_t	JOBS_PER_THREAD	= 8;				// 中止を調べる間の、スレッドごとの仕事の数
	constexpr int64_t	MEMORY_BUDGET	= 512LL << 20;		// 作業領域の上限の目安 [byte]
	constexpr int64_t	WORK_PER_THREAD	= 1 << 17;			// 1スレッドに持たせる点数の下限

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	1チャンネルの読み方
	//-----------------------------------------------------------------------------------------------------------------
	struct SSource
	{
		const CHsDataMF*	pData	= nullptr;	// 読むデータ(グループの表か、元のデータ)
		int					nColumn	= 0;		// pData の中のチャンネル番号
		int64_t				nTop	= 0;		// 範囲の最初の行
		int64_t				nSegments	= 0;	// 区切りの数
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SegmentCount
	// [機能]	50% ずつ重ねた区切りの数を返す
	// [引数]	nPoints	: 点数
	//			nFft	: 区切りの点数
	// [戻値]	区切りの数
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int64_t SegmentCount(int64_t nPoints, int64_t nFft)
	{
		return nFft > 0 && nPoints >= nFft ? (nPoints - nFft) / (nFft / 2) + 1 : 0;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MakeWindow
	// [機能]	窓の値を作る
	// [引数]	eWindow	: 窓
	//			aWindow	: 出力先。大きさは区切りの点数
	// [戻値]	なし
	// [備考]	周期的な形(端の次が先頭)。フラットトップは HFT95(区間の間の周波数の誤差が 0.05% 以内)
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void MakeWindow(EHsSpecWindow eWindow, CHsDoubleArray& aWindow)
	{
		static constexpr double	HANN[]		= { 0.5, -0.5 };
		static constexpr double	FLATTOP[]	= { 1.0, -1.9383379, 1.3045202, -0.4028270, 0.0350665 };
		const int64_t	n		= aWindow.GetSize();
		const double*	pCoef	= eWindow == EHsSpecWindow::Hann ? HANN : FLATTOP;
		const int		nCoef	= eWindow == EHsSpecWindow::Hann ? 2 : eWindow == EHsSpecWindow::FlatTop ? 5 : 0;
		for (int64_t i = 0; i < n; ++i)
		{
			double	d	= nCoef ? 0.0 : 1.0;
			for (int m = 0; m < nCoef; ++m)
			{
				d += pCoef[m] * std::cos(2.0 * PI * static_cast<double>(m * i % n) / static_cast<double>(n));
			}
			aWindow[i] = d;
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	AddSegments
	// [機能]	連続する区切りのパワーを足す
	// [引数]	source	: 読み方
	//			channel	: チャンネル情報
	//			bDelay	: true:遅れの補正をする
	//			plan	: FFT
	//			pWindow	: 窓
	//			nFirst	: 最初の区切りの番号
	//			nCount	: 区切りの数
	//			pRead	: 作業領域(読む点数の分)
	//			pWork	: 作業領域(区切りの点数)
	//			pSum	: パワーの和(nFft/2+1 個)。0 にしてから足す
	// [戻値]	使った区切りの数
	// [備考]	欠測(有効範囲の外と NaN)を含む区切りは使わない。例外(bad_alloc)は呼び出し元で受ける
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int64_t AddSegments(const SSource& source, const CHsScaleData& channel, bool bDelay,
		const pocketfft::detail::pocketfft_r<double>& plan, const CHsDoubleArray& aWindow, int64_t nFirst, int64_t nCount,
		double* pRead, double* pWork, double* pSum)
	{
		const int64_t	n		= aWindow.GetSize();
		const int64_t	nHop	= n / 2;
		const int64_t	nHalf	= n / 2;
		std::fill_n(pSum, nHalf + 1, 0.0);
		source.pData->ReadValues(source.nColumn, source.nTop + nFirst * nHop, n + (nCount - 1) * nHop, pRead, bDelay);
		int64_t	nUsed	= 0;
		for (int64_t s = 0; s < nCount; ++s)
		{
			const double*	p		= pRead + s * nHop;
			double			dSum	= 0.0;
			int64_t			i		= 0;
			for (; i < n && channel.IsValidValue(p[i]); ++i)
			{
				dSum += p[i];
			}
			if (i < n)
			{
				continue;
			}
			const double	dMean	= dSum / static_cast<double>(n);
			for (i = 0; i < n; ++i)
			{
				pWork[i] = (p[i] - dMean) * aWindow[i];
			}
			// 結果の並びは r0, r1, i1, r2, i2, ..., r(n/2)
			plan.exec(pWork, 1.0, true);
			pSum[0] += pWork[0] * pWork[0];
			for (int64_t k = 1; k < nHalf; ++k)
			{
				pSum[k] += pWork[2 * k - 1] * pWork[2 * k - 1] + pWork[2 * k] * pWork[2 * k];
			}
			pSum[nHalf] += pWork[n - 1] * pWork[n - 1];
			++nUsed;
		}
		return nUsed;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CalcLine
	// [機能]	1チャンネルの区切りを並列で計算する
	// [引数]	data		: 対象のデータ
	//			source		: 読み方
	//			eWindow		: 窓
	//			bDelay		: true:遅れの補正をする
	//			line		: nFft を入れた結果
	//			pProgress	: 進み具合の通知先
	//			nDone		: 全体の済んだ区切りの数。進める
	//			nTotal		: 全体の区切りの数
	//			nThreads	: スレッド数。0 は自動
	// [戻値]	Ok、Canceled、NoMemory
	// [備考]	仕事(続きの区切り)ごとの和を、仕事の順に足すので、結果はスレッド数によらない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	EHsAnalResult CalcLine(const CHsDataMF& data, const SSource& source, EHsSpecWindow eWindow, bool bDelay,
		CHsSpectrumLine& line, IHsProgress* pProgress, int64_t& nDone, int64_t nTotal, int nThreads)
	{
		const int64_t	n		= line.nFft;
		const int64_t	nBins	= n / 2 + 1;
		CHsDoubleArray	aWindow;
		if (!aWindow.SetSize(n) || !line.adPower.SetSize(nBins))
		{
			return EHsAnalResult::NoMemory;
		}
		MakeWindow(eWindow, aWindow);
		for (int64_t i = 0; i < n; ++i)
		{
			line.dSum	+= aWindow[i];
			line.dSumSq	+= aWindow[i] * aWindow[i];
		}
		// 仕事の大きさ、スレッド数、まとまり-------------------------------------------------------
		const int64_t	nPerJob		= std::max<int64_t>(JOB_SAMPLES / (n / 2), 1);
		const int64_t	nJobs		= (source.nSegments + nPerJob - 1) / nPerJob;
		const int64_t	nSpan		= n + (nPerJob - 1) * (n / 2);
		const int64_t	nThreadSize	= nSpan + n;		// 読む領域と、FFT する領域
		int				nUse		= static_cast<int>(std::min<int64_t>(nJobs,
			HsPickThreads(nThreads, source.nSegments * (n / 2), WORK_PER_THREAD)));
		// FFT の中の作業領域の分も見込む
		nUse = static_cast<int>(std::clamp<int64_t>(MEMORY_BUDGET / ((nThreadSize + 2 * n) * 8), 1, std::max(nUse, 1)));
		const int64_t	nBatch		= std::min(nJobs, std::clamp<int64_t>(MEMORY_BUDGET / (nBins * 8),
			nUse, nUse * JOBS_PER_THREAD));
		CHsDoubleArray	aBuffer;
		CHsDoubleArray	aSum;
		CHsInt64Array	anUsed;
		if (!aBuffer.SetSize(nThreadSize * nUse) || !aSum.SetSize(nBins * nBatch) || !anUsed.SetSize(nBatch))
		{
			return EHsAnalResult::NoMemory;
		}
		double*					pBuffer	= aBuffer.GetData();
		double*					pSum	= aSum.GetData();
		int64_t*				pUsed	= anUsed.GetData();
		const CHsScaleData&		channel	= data.GetChannel(line.nChannel);
		try
		{
			const pocketfft::detail::pocketfft_r<double>	plan(static_cast<size_t>(n));
			for (int64_t nFirst = 0; nFirst < nJobs; nFirst += nBatch)
			{
				if (pProgress && !pProgress->OnProgress(nDone, nTotal))
				{
					return EHsAnalResult::Canceled;
				}
				const int64_t	nNow	= std::min(nBatch, nJobs - nFirst);
				const bool		bOk		= HsParallelInvoke(nNow, nUse, [&](int64_t j, int nThread)
				{
					const int64_t	nSegment	= (nFirst + j) * nPerJob;
					double*			pRead		= pBuffer + nThread * nThreadSize;
					try
					{
						pUsed[j] = AddSegments(source, channel, bDelay, plan, aWindow, nSegment,
							std::min(nPerJob, source.nSegments - nSegment), pRead, pRead + nSpan, pSum + j * nBins);
					}
					catch (const std::bad_alloc&)
					{
						return false;
					}
					return true;
				});
				if (!bOk)
				{
					return EHsAnalResult::NoMemory;
				}
				// 仕事の順に足す
				for (int64_t j = 0; j < nNow; ++j)
				{
					const double*	p	= pSum + j * nBins;
					for (int64_t k = 0; k < nBins; ++k)
					{
						line.adPower[k] += p[k];
					}
					line.nUsed	+= pUsed[j];
					nDone		+= std::min(nPerJob, source.nSegments - (nFirst + j) * nPerJob);
				}
			}
		}
		catch (const std::bad_alloc&)
		{
			return EHsAnalResult::NoMemory;
		}
		line.nSkipped = source.nSegments - line.nUsed;
		if (line.nUsed > 0)
		{
			for (int64_t k = 0; k < nBins; ++k)
			{
				line.adPower[k] /= static_cast<double>(line.nUsed);
			}
		}
		else
		{
			line.adPower.RemoveAll();
		}
		return EHsAnalResult::Ok;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsSpectrumLine::GetValue
// [機能]	周波数の値を、縦軸の量にする
// [引数]	eQuantity	: 縦軸の量
//			k			: 周波数の番号
// [戻値]	値
// [備考]	片側なので、0 とナイキストのほかは2倍する(振幅は和で、密度は2乗の和で直す)
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
double CHsSpectrumLine::GetValue(EHsSpecQuantity eQuantity, int64_t k) const
{
	const double	dSide	= (k == 0 || 2 * k == nFft) ? 1.0 : 2.0;
	if (eQuantity == EHsSpecQuantity::Amplitude)
	{
		return dSide * std::sqrt(adPower[k]) / dSum;
	}
	const double	dPsd	= dSide * adPower[k] / (dRate * dSumSq);
	return eQuantity == EHsSpecQuantity::Psd ? dPsd : std::sqrt(dPsd);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsSpectrumLine::FindPeak
// [機能]	周波数の範囲の中で、値が最大の番号を求める
// [引数]	dLo	: 下端 [Hz]
//			dHi	: 上端 [Hz]
// [戻値]	番号。範囲に周波数がなければ -1
// [備考]	0 Hz は除く。同じ値は、低い周波数。振幅と密度で位置は同じ
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int64_t CHsSpectrumLine::FindPeak(double dLo, double dHi) const
{
	int64_t	nPeak	= -1;
	double	dPeak	= 0.0;
	for (int64_t k = 1; k < GetBins(); ++k)
	{
		const double	f	= GetFreq(k);
		if (f < dLo || f > dHi)
		{
			continue;
		}
		const double	d	= GetValue(EHsSpecQuantity::Amplitude, k);
		if (nPeak < 0 || d > dPeak)
		{
			nPeak	= k;
			dPeak	= d;
		}
	}
	return nPeak;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsSpectrumUnit
// [機能]	縦軸の量の単位を作る
// [引数]	strUnit		: チャンネルの単位
//			eQuantity	: 縦軸の量
// [戻値]	単位の文字列
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString HsSpectrumUnit(const CHsString& strUnit, EHsSpecQuantity eQuantity)
{
	CHsString	str	= strUnit;
	if (eQuantity == EHsSpecQuantity::Asd)
	{
		if (str.IsEmpty())
		{
			str = "1";
		}
		str += "/√Hz";
	}
	else if (eQuantity == EHsSpecQuantity::Psd)
	{
		if (str.IsEmpty())
		{
			str = "1";
		}
		else
		{
			str += "²";
		}
		str += "/Hz";
	}
	return str;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsSpectrumAutoFft
// [機能]	自動の FFT の点数を決める
// [引数]	nPoints	: 範囲の点数
// [戻値]	点数。足りなければ 0
// [備考]	HS_SPEC_AVERAGES 回以上平均できる一番大きいもの(HS_SPEC_FFT_MIN ～ HS_SPEC_AUTO_MAX)。
//			範囲が下限より短ければ、範囲に入る一番大きいもの
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int HsSpectrumAutoFft(int64_t nPoints)
{
	int	n	= HS_SPEC_AUTO_MAX;
	while (n > HS_SPEC_FFT_MIN && SegmentCount(nPoints, n) < HS_SPEC_AVERAGES)
	{
		n /= 2;
	}
	while (n >= HS_SPEC_FFT_LEAST && n > nPoints)
	{
		n /= 2;
	}
	return n >= HS_SPEC_FFT_LEAST ? n : 0;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsCalcSpectrum
// [機能]	チャンネルごとのスペクトルを求める
// [引数]	data		: 対象のデータ
//			anChannel	: チャンネル番号
//			nStart		: 範囲の最初の位置
//			nCount		: 範囲の点数。データの外の分は使わない
//			nFft		: FFT の点数(2 のべき乗)。HS_SPEC_FFT_AUTO は自動
//			eWindow		: 窓
//			bDelay		: true:遅れの補正をする
//			result		: 結果の出力先
//			pProgress	: 進捗の通知先。nullptr なら通知しない
//			nThreads	: スレッド数。0 は自動
// [戻値]	Ok、NoData、BadArgument、NoMemory、Canceled
// [備考]	周波数の違うチャンネルは、それぞれの元の点と周波数で計算する。
//			点数が足りないチャンネルは、nUsed が 0 の線になる。
//			自動の点数は、欠測のない区切りが1つもなければ、HS_SPEC_FFT_MIN まで半分ずつ減らす
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsAnalResult HsCalcSpectrum(const CHsDataMF& data, const CHsIntArray& anChannel, int64_t nStart, int64_t nCount,
	int nFft, EHsSpecWindow eWindow, bool bDelay, CHsSpectrumResult& result, IHsProgress* pProgress, int nThreads)
{
	const int64_t	nSteps	= data.GetSteps();
	if (data.GetChannels() <= 0 || nSteps <= 0)
	{
		return EHsAnalResult::NoData;
	}
	if (nFft != HS_SPEC_FFT_AUTO && (nFft < HS_SPEC_FFT_LEAST || nFft > HS_SPEC_FFT_MAX || (nFft & (nFft - 1)) != 0))
	{
		return EHsAnalResult::BadArgument;
	}
	nStart	= std::clamp<int64_t>(nStart, 0, nSteps);
	nCount	= std::clamp<int64_t>(nCount, 0, nSteps - nStart);
	if (nCount <= 0 || anChannel.IsEmpty())
	{
		return EHsAnalResult::NoData;
	}
	CHsGroupViews		views;
	CHsSpectrumResult	work;
	CHsArray<SSource>	aSource;
	if (!views.Init(data) || !work.aLine.SetSize(anChannel.GetSize()) || !aSource.SetSize(anChannel.GetSize()))
	{
		return EHsAnalResult::NoMemory;
	}
	// チャンネルごとの読み方-----------------------------------------------------------------------
	int64_t	nTotal	= 0;
	for (int64_t i = 0; i < anChannel.GetSize(); ++i)
	{
		const int	nCh	= anChannel[i];
		if (nCh < 0 || nCh >= data.GetChannels())
		{
			return EHsAnalResult::BadArgument;
		}
		CHsSpectrumLine&	line	= work.aLine[i];
		SSource&			source	= aSource[i];
		const CHsDataMF*	pView	= views.Find(nCh);
		line.nChannel	= nCh;
		line.strName	= data.GetChannel(nCh).GetDataName();
		line.strUnit	= data.GetChannel(nCh).GetUnit();
		source.pData	= pView ? pView : &data;
		source.nColumn	= pView ? views.Column(nCh) : nCh;
		source.nTop		= pView ? data.RowFrom(nCh, nStart) : nStart;
		line.nPoints	= (pView ? data.RowFrom(nCh, nStart + nCount) : nStart + nCount) - source.nTop;
		if (pView)
		{
			const CHsDataGroup&	group	= data.GetGroup(data.GetChannelGroup(nCh));
			line.dRate = HsSampleRateToHz(group.m_dSmpRate, group.m_nRateType);
		}
		else
		{
			line.dRate = data.GetSmpRateHz();
		}
		const int	n	= nFft != HS_SPEC_FFT_AUTO ? nFft : HsSpectrumAutoFft(line.nPoints);
		source.nSegments	= (line.dRate > 0.0 && std::isfinite(line.dRate)) ? SegmentCount(line.nPoints, n) : 0;
		line.nFft			= source.nSegments > 0 ? n : 0;
		nTotal				+= source.nSegments;
	}
	// 計算-----------------------------------------------------------------------------------------
	int64_t	nDone	= 0;
	for (int64_t i = 0; i < anChannel.GetSize(); ++i)
	{
		if (aSource[i].nSegments <= 0)
		{
			continue;
		}
		const EHsAnalResult	eResult	= CalcLine(data, aSource[i], eWindow, bDelay, work.aLine[i], pProgress, nDone,
			nTotal, nThreads);
		if (eResult != EHsAnalResult::Ok)
		{
			return eResult;
		}
		// 自動の点数で、どの区切りにも欠測があれば、点数を半分にしてやり直す-----------------------
		CHsSpectrumLine&	line	= work.aLine[i];
		if (nFft == HS_SPEC_FFT_AUTO && !line.IsValid() && line.nFft > HS_SPEC_FFT_MIN)
		{
			line.nFft				/= 2;
			line.dSum				= 0.0;
			line.dSumSq				= 0.0;
			aSource[i].nSegments	= SegmentCount(line.nPoints, line.nFft);
			nTotal					+= aSource[i].nSegments;
			--i;
		}
	}
	if (pProgress && !pProgress->OnProgress(nTotal, nTotal))
	{
		return EHsAnalResult::Canceled;
	}
	result = std::move(work);
	return EHsAnalResult::Ok;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsSpectrumTable::CHsSpectrumTable
// [機能]	列の並びを作る
// [引数]	result		: 計算の結果
//			anLine		: 表にする線の番号
//			eQuantity	: 縦軸の量
// [戻値]	なし
// [備考]	列の確保に失敗した分は入れない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsSpectrumTable::CHsSpectrumTable(const CHsSpectrumResult& result, const CHsIntArray& anLine, EHsSpecQuantity eQuantity)
	: m_result(result), m_eQuantity(eQuantity)
{
	for (int64_t i = 0; i < anLine.GetSize(); ++i)
	{
		const CHsSpectrumLine&	first	= result.aLine[anLine[i]];
		const auto	Same	= [&first](const CHsSpectrumLine& line)
		{
			return line.IsValid() && line.dRate == first.dRate && line.nFft == first.nFft;
		};
		// 同じ並びの線は、最初の線の組にまとめる
		bool	bDone	= !first.IsValid();
		for (int64_t j = 0; !bDone && j < i; ++j)
		{
			bDone = Same(result.aLine[anLine[j]]);
		}
		if (bDone)
		{
			continue;
		}
		m_aCol.Add(SCol{ anLine[i], true });
		for (int64_t j = i; j < anLine.GetSize(); ++j)
		{
			if (Same(result.aLine[anLine[j]]))
			{
				m_aCol.Add(SCol{ anLine[j], false });
			}
		}
		m_nRows = std::max(m_nRows, first.GetBins() + 1);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsSpectrumTable::GetText
// [機能]	欄の文字列を返す
// [引数]	nRow	: 行番号(0 は見出し)
//			nCol	: 列番号
// [戻値]	文字列。範囲外は空
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString CHsSpectrumTable::GetText(int64_t nRow, int nCol) const
{
	if (nRow < 0 || nRow >= GetRows() || nCol < 0 || nCol >= GetCols())
	{
		return CHsString();
	}
	const SCol&				col		= m_aCol[nCol];
	const CHsSpectrumLine&	line	= m_result.aLine[col.nLine];
	if (nRow == 0)
	{
		if (col.bFreq)
		{
			return HsTr("周波数[Hz]");
		}
		CHsString		str		= line.strName;
		const CHsString	strUnit	= HsSpectrumUnit(line.strUnit, m_eQuantity);
		if (!strUnit.IsEmpty())
		{
			str += "[";
			str += strUnit;
			str += "]";
		}
		return str;
	}
	const int64_t	k	= nRow - 1;
	if (k >= line.GetBins())
	{
		return CHsString();
	}
	return HsFormatG(col.bFreq ? line.GetFreq(k) : line.GetValue(m_eQuantity, k), 10);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsSpectrumListTable::GetText
// [機能]	欄の文字列を返す
// [引数]	nRow	: 行番号(0 は見出し)
//			nCol	: 列番号
// [戻値]	文字列。範囲外は空
// [備考]	数値の桁は、画面の一覧と同じ。項目名の中のタブと改行は空白にする
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString CHsSpectrumListTable::GetText(int64_t nRow, int nCol) const
{
	if (nRow < 0 || nRow >= GetRows() || nCol < 0 || nCol >= GetCols())
	{
		return CHsString();
	}
	if (nRow == 0)
	{
		const char* const	apsz[]	= { HsTr("項目名"), HsTr("最大の周波数[Hz]"), HsTr("周期[s]"), HsTr("区切り[個]"), HsTr("欠測で除外[個]") };
		return apsz[nCol];
	}
	const CHsSpectrumLine&	line	= m_result.aLine[m_anLine[nRow - 1]];
	if (nCol == 0)
	{
		CHsString	str	= line.strName;
		str.Replace("\t", " ");
		str.Replace("\r", " ");
		str.Replace("\n", " ");
		return str;
	}
	if (nCol >= 3)
	{
		return HsFormatG(static_cast<double>(nCol == 3 ? line.nUsed : line.nSkipped), 17);
	}
	const int64_t	k	= line.IsValid() ? line.FindPeak(m_dLo, m_dHi) : -1;
	if (k < 0)
	{
		return CHsString();
	}
	return nCol == 1 ? HsFormatG(line.GetFreq(k), 6) : HsFormatG(1.0 / line.GetFreq(k), 4);
}
