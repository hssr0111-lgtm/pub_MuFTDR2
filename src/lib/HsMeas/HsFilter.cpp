//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsFilter.cpp
//	目的		:	フィルター。旧版は float で作業するので、x87 の計算(53bit)をしてから float に丸める
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "lib/HsMeas/HsFilter.h"

#include <algorithm>
#include <atomic>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <utility>

#include "lib/HsMath/HsMathVC6.h"
#include "lib/HsMeas/HsFftBand.h"
#include "lib/base/HsConv.h"
#include "lib/base/HsParallel.h"

namespace
{
	constexpr int		MAX_TAG_BYTES	= 31;		// 新しいTAGの長さの上限 [byte]
	constexpr int64_t	MAX_FFT_POINTS	= 1 << 28;	// 周波数のフィルターにかける点数の上限。作業域は1点につき 8 byte 余り
	constexpr int64_t	WORK_PER_THREAD	= 1 << 18;	// 1スレッドに持たせる値の数の下限
	constexpr int64_t	POINTS_PER_THREAD	= 1 << 15;	// 微分と書き戻しで、1スレッドに持たせる点数の下限
	constexpr int64_t	SMOOTH_UNIT		= 1024;		// 移動平均と中央値で、進捗を通知する点数
	constexpr int64_t	NOTIFY_UNIT		= 4096;		// 微分と書き戻しで、進捗を通知する点数

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ForBlocks
	// [機能]	点 0 ～ nCount-1 を nBlock 点のまとまりにして、複数のスレッドで処理する
	// [引数]	nCount		: 点数
	//			nBlock		: まとまりの点数
	//			nUse		: スレッド数。1 は呼び出し元で順に処理する
	//			pProgress	: 進捗の通知先。nullptr なら通知しない
	//			nTotal		: 進捗の全体の量
	//			func		: void(int64_t nFrom, int64_t nTo, int nThread)。[nFrom, nTo) を処理する
	// [戻値]	true:成功、false:中止
	// [備考]	進捗は呼び出し元のスレッドが、まとまりの組を始める前に通知する。1スレッドでは nBlock 点ごと
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	template <class FUNC>
	bool ForBlocks(int64_t nCount, int64_t nBlock, int nUse, IHsProgress* pProgress, int64_t nTotal, FUNC func)
	{
		// 一度に割り振るまとまりの数。スレッドを作る時間が目立たないようにする
		const int64_t	nGroup	= nUse <= 1 ? 1 : static_cast<int64_t>(nUse) * 16;
		for (int64_t nBase = 0; nBase < nCount; nBase += nBlock * nGroup)
		{
			if (pProgress && !pProgress->OnProgress(nBase, nTotal))
			{
				return false;
			}
			const int64_t	nTop	= std::min(nCount, nBase + nBlock * nGroup);
			HsParallelInvoke((nTop - nBase + nBlock - 1) / nBlock, nUse, [&](int64_t j, int nThread)
			{
				func(nBase + j * nBlock, std::min(nTop, nBase + (j + 1) * nBlock), nThread);
				return true;
			});
		}
		return true;
	}

	// まとまりの点数。複数のスレッドでは、点数が少なくても分かれるようにする
	int64_t BlockSize(int64_t nCount, int64_t nUnit, int nUse)
	{
		return nUse <= 1 ? nUnit : std::clamp<int64_t>(nCount / (static_cast<int64_t>(nUse) * 4), 1, nUnit);
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	旧版の有効範囲の判定
	//			非数は範囲外(VC6の比較)
	//-----------------------------------------------------------------------------------------------------------------
	struct Limit
	{
		float	fMin;	// 有効範囲の下限
		float	fMax;	// 有効範囲の上限
		bool	bUse;	// 有効範囲の指定があるか

		// 上下限が両方 0、または下限が上限以上のときは、判定しない
		explicit Limit(const CHsScaleData& channel)
			: fMin(channel.GetMinLimit())
			, fMax(channel.GetMaxLimit())
			, bUse(!(fMin == 0 && fMax == 0) && !(fMin >= fMax))
		{
		}
		bool	IsOut(double d) const	{ return bUse && (HsVcLe(d, fMin) || HsVcLe(fMax, d));	}	// 範囲外か(上下限の値も範囲外)
		bool	IsIn(float f) const		{ return f > fMin && HsVcLt(f, fMax);					}	// 範囲内か
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Smooth
	// [機能]	移動平均と中央値の計算。前後を含む作業配列を作ってから、1点ずつ区間の値をまとめる
	// [引数]	data		: 対象のデータ
	//			param		: フィルターの指定
	//			nStart		: 開始のデータ番号
	//			nLen		: 計算する点数
	//			afRes		: 結果(nLen点)
	//			pProgress	: 進捗の通知先。nullptr なら通知しない
	//			nThreads	: スレッド数。0 は自動
	// [戻値]	Ok、NoMemory、Canceled
	// [備考]	作業配列では、無効な値を FLT_MAX で表す。区間ごとに独立なので、点の範囲で分けて並列にする
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	EHsAnalResult Smooth(const CHsDataMF& data, const HsFilterParam& param, int64_t nStart, int64_t nLen, CHsFloatArray& afRes,
		IHsProgress* pProgress, int nThreads)
	{
		const int		ch		= param.nChannel;
		const int64_t	nCount	= param.nAvgCount;
		const int64_t	nCenter	= nCount / 2;
		// 作業配列の確保===========================================================================
		const int		nUse		= HsPickThreads(nThreads, std::min(nLen, INT64_MAX / nCount) * nCount, WORK_PER_THREAD);
		const bool		bMedian		= param.eType == EHsFilterType::Median;
		const int64_t	nTotalVal	= nLen + nCount;			// 前後の余白を含む点数
		const int64_t	nBlock		= BlockSize(nLen, SMOOTH_UNIT, nUse);
		CHsFloatArray	afVal, afTmp;
		CHsDoubleArray	adRead;
		CHsInt64Array	anLast;									// まとまりごとの、それより前の最後の有効な値の位置
		if (!afVal.SetSize(nTotalVal) || !afRes.SetSize(nLen) || !afTmp.SetSize(nCount * nUse)
			|| !adRead.SetSize(NOTIFY_UNIT * nUse) || !anLast.SetSize(bMedian ? (nLen + nBlock - 1) / nBlock : 0))
		{
			return EHsAnalResult::NoMemory;
		}
		// 作業配列の準備===========================================================================
		// 読めない値と、データの先頭より前、終わりより後ろは無効値(FLT_MAX)。開始位置より前でもデータがあれば使う。
		// GetData は範囲外を別の位置に丸めるので、範囲は先に調べる
		const CHsScaleData&	channel	= data.GetChannel(ch);
		float*				pVal	= afVal.GetData();
		std::atomic<bool>	bMinusZero{ false };					// 値に -0.0 があるか
		ForBlocks(nTotalVal, NOTIFY_UNIT, nUse, nullptr, 0, [&](int64_t nFrom, int64_t nTo, int nThread)
		{
			double*			pRead	= adRead.GetData() + NOTIFY_UNIT * nThread;
			const int64_t	nPos	= nStart - nCenter;					// afVal[0] の位置
			const int64_t	nLo		= std::clamp<int64_t>(-nPos, nFrom, nTo);
			const int64_t	nHi		= std::clamp<int64_t>(data.GetAbsSteps() - nPos, nLo, nTo);
			std::fill(pVal + nFrom, pVal + nLo, FLT_MAX);
			std::fill(pVal + nHi, pVal + nTo, FLT_MAX);
			data.ReadValues(ch, nPos + nLo, nHi - nLo, pRead, false);
			bool	bFound	= false;
			for (int64_t k = nLo; k < nHi; ++k)
			{
				const double	d	= pRead[k - nLo];
				pVal[k] = channel.IsValidValue(d) ? static_cast<float>(d) : FLT_MAX;
				bFound	= bFound || (pVal[k] == 0.0f && std::signbit(pVal[k]));
			}
			if (bFound)
			{
				bMinusZero = true;
			}
		});
		// 0.0 と -0.0 の並びは標準ライブラリの並べ替えで決まる。-0.0 があるときだけ、0 になった結果を、
		// 区間を並べ替えて求め直す。i は作業配列の区間の先頭で、番号 nIndex(負なら中央)の値を返す
		CHsFloatArray	afZero;
		if (bMedian && bMinusZero && !afZero.SetSize(nCount * nUse))
		{
			return EHsAnalResult::NoMemory;
		}
		const auto	SortZero	= [&](int64_t i, int64_t nIndex, int nThread)
		{
			float*	p		= afZero.GetData() + nCount * nThread;
			float*	pEnd	= std::copy_if(pVal + i, pVal + i + nCount, p, [](float f) { return f != FLT_MAX; });
			std::sort(p, pEnd);
			return p[nIndex < 0 ? (pEnd - p) / 2 : nIndex];
		};

		// 中央値で引き継ぐ値の位置=================================================================
		// 旧版は、有効な値がない区間では、前の区間の並べ替えた先頭の値が残る。まとまりの先頭の位置を先に調べておく
		for (int64_t j = 0, k = 0, nLast = -1; j < anLast.GetSize(); ++j)
		{
			// まとまりの直前の区間の終わりまで
			for (; j > 0 && k < j * nBlock + nCount - 1; ++k)
			{
				nLast = pVal[k] != FLT_MAX ? k : nLast;
			}
			anLast[j] = nLast;
		}

		// 区間ごとの計算===========================================================================
		const bool	bDone	= ForBlocks(nLen, nBlock, nUse, pProgress, nLen, [&](int64_t nFrom, int64_t nTo, int nThread)
		{
			float*	pTmp	= afTmp.GetData() + nCount * nThread;
			// 直前の有効な値がある区間を並べ替え直して、作業配列の先頭を順に処理したときと同じにする
			if (bMedian)
			{
				float			fCarry	= 0.0f;		// 有効な値が1度もなければ 0
				const int64_t	nLast	= anLast[nFrom / nBlock];
				if (nLast >= 0)
				{
					const int64_t	nTop	= std::min(nFrom - 1, nLast);
					int64_t			n		= 0;
					for (int64_t k = nTop; k < nTop + nCount; ++k)
					{
						if (pVal[k] != FLT_MAX)
						{
							pTmp[n++] = pVal[k];
						}
					}
					std::sort(pTmp, pTmp + n);
					fCarry = pTmp[0];
				}
				pTmp[0] = fCarry;
			}
			// i 番目の結果は、作業配列の i から nCount 点で決まる
			if (bMedian)
			{
				// 中央値。並べた値を保ち、1点ずつ出し入れする。同じ値は、区間の中の順に並べる------
				float	fLowest	= pTmp[0];			// 有効な値がない区間では、前の区間の先頭の値になる
				int64_t	n		= 0;				// 並べた値の数
				int64_t	nOld	= 0;				// 前の区間の n
				const bool	bMinus	= bMinusZero;
				for (int64_t j = nFrom; j < nFrom + nCount; ++j)
				{
					if (pVal[j] != FLT_MAX)
					{
						pTmp[n++] = pVal[j];
					}
				}
				std::stable_sort(pTmp, pTmp + n);
				for (int64_t i = nFrom; i < nTo; ++i)
				{
					if (i > nFrom)
					{
						const float	fOld	= pVal[i - 1];
						const float	fNew	= pVal[i + nCount - 1];
						if (fOld != FLT_MAX)
						{
							float*	p	= std::lower_bound(pTmp, pTmp + n, fOld);
							std::memmove(p, p + 1, static_cast<size_t>(pTmp + n - p - 1) * sizeof(float));
							--n;
						}
						if (fNew != FLT_MAX)
						{
							float*	p	= std::upper_bound(pTmp, pTmp + n, fNew);
							std::memmove(p + 1, p, static_cast<size_t>(pTmp + n - p) * sizeof(float));
							*p = fNew;
							++n;
						}
					}
					if (n > 0)
					{
						fLowest		= pTmp[0];
						afRes[i]	= pTmp[n / 2] == 0.0f && bMinus ? SortZero(i, -1, nThread) : pTmp[n / 2];
					}
					else
					{
						// 値がなくなった最初の区間で、前の区間の先頭の値を決める
						fLowest		= nOld > 0 && fLowest == 0.0f && bMinus ? SortZero(i - 1, 0, nThread) : fLowest;
						afRes[i]	= fLowest;
					}
					nOld = n;
				}
				return;
			}
			// 移動平均。LANES 点を同時に計算する。1点の中で足す順番は変えない----------------------
			constexpr int	LANES	= 8;
			int64_t			i		= nFrom;
			for (; i + LANES <= nTo; i += LANES)
			{
				double			adTotal[LANES]	= {};
				double			adCount[LANES]	= {};
				const float*	p				= pVal + i;
				for (int64_t j = 0; j < nCount; ++j, ++p)
				{
					for (int k = 0; k < LANES; ++k)
					{
						// 無効な値の代わりの -0.0 は、足しても結果が変わらない
						const bool	bValid	= p[k] != FLT_MAX;
						adTotal[k]	+= bValid ? static_cast<double>(p[k]) : -0.0;
						adCount[k]	+= bValid ? 1.0 : 0.0;
					}
				}
				for (int k = 0; k < LANES; ++k)
				{
					afRes[i + k] = static_cast<float>(adTotal[k] / adCount[k]);
				}
			}
			for (; i < nTo; ++i)
			{
				double	dTotal	= 0.0;
				int64_t	n		= 0;
				for (int64_t j = 0; j < nCount; ++j)
				{
					if (pVal[i + j] != FLT_MAX)
					{
						dTotal += pVal[i + j];
						++n;
					}
				}
				afRes[i] = static_cast<float>(dTotal / static_cast<double>(n));
			}
		});
		return bDone ? EHsAnalResult::Ok : EHsAnalResult::Canceled;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SetDataFFT
	// [機能]	FFT 用のデータを作る。無効な区間は前後の値で直線補間する
	// [引数]	data		: 対象のデータ
	//			ch			: チャンネル番号
	//			nStart		: 開始のデータ番号
	//			nSteps		: 点数
	//			afV			: 作ったデータの書き込み先
	//			pProgress	: 進捗の通知先。nullptr なら通知しない
	//			nThreads	: スレッド数。0 は自動
	// [戻値]	Ok、NoMemory、Canceled
	// [備考]	非数と無限大も無効とする(1点でもあると、全部の結果が非数になる)。片側にだけ有効な値があれば、その値で埋める。
	//			有効な値がなければ 0。旧版は、無効な区間の直後の1点が 0 のまま残る
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	EHsAnalResult SetDataFFT(const CHsDataMF& data, int ch, int64_t nStart, int64_t nSteps, CHsFloatArray& afV,
		IHsProgress* pProgress, int nThreads)
	{
		// 値の読出し===============================================================================
		const Limit		limit(data.GetChannel(ch));
		const auto		IsBad	= [&limit](float f) { return !std::isfinite(f) || limit.IsOut(f); };
		const int		nUse	= HsPickThreads(nThreads, nSteps, POINTS_PER_THREAD);
		float* const	pV		= afV.GetData();
		CHsDoubleArray	adRead;				// スレッドごとの、読んだ値
		if (!adRead.SetSize(NOTIFY_UNIT * nUse))
		{
			return EHsAnalResult::NoMemory;
		}
		const bool	bRead	= ForBlocks(nSteps, NOTIFY_UNIT, nUse, pProgress, nSteps, [&](int64_t nFrom, int64_t nTo, int nThread)
		{
			double*	pRead	= adRead.GetData() + NOTIFY_UNIT * nThread;
			data.ReadValues(ch, nStart + nFrom, nTo - nFrom, pRead, false);
			std::transform(pRead, pRead + (nTo - nFrom), pV + nFrom, [](double d) { return static_cast<float>(d); });
		});
		if (!bRead)
		{
			return EHsAnalResult::Canceled;
		}
		// 無効な区間の補間=========================================================================
		// 直前の値。範囲の前にデータがあれば、それも使う
		float	fLast	= nStart > 0 ? static_cast<float>(data.GetData(ch, nStart - 1, false)) : FLT_MAX;
		bool	bLast	= nStart > 0 && !IsBad(fLast);
		for (int64_t i = 0; i < nSteps; ++i)
		{
			if (!IsBad(pV[i]))
			{
				fLast	= pV[i];
				bLast	= true;
				continue;
			}
			// 無効な区間 [i, nNext)----------------------------------------------------------------
			int64_t	nNext	= i + 1;
			while (nNext < nSteps && IsBad(pV[nNext]))
			{
				++nNext;
			}
			const bool		bNext	= nNext < nSteps;
			const double	dTo		= bNext ? pV[nNext] : bLast ? fLast : 0.0;
			const double	dFrom	= bLast ? fLast : dTo;
			const double	dSlope	= (dTo - dFrom) / static_cast<double>(nNext - i + 1);
			for (int64_t j = i; j < nNext; ++j)
			{
				pV[j] = static_cast<float>(dFrom + dSlope * static_cast<double>(j - i + 1));
			}
			i = nNext - 1;
		}
		return EHsAnalResult::Ok;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FillOutside
	// [機能]	FFT のデータの外側を、両端で折り返した値で埋める
	// [引数]	afV			: データ。先頭の nSteps 点は入れてある。大きさは nSteps の2倍以上
	//			nSteps		: 点数
	//			nThreads	: スレッド数。0 は自動
	// [戻値]	なし
	// [備考]	FFT はデータが繰り返すとみなすので、旧版のように 0 で埋めると、両端の段差で結果が大きくずれる。
	//			後ろは末尾で折り返した値から、先頭で折り返した値へ少しずつ移し、繰り返しのつなぎ目にも段差を作らない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void FillOutside(CHsFloatArray& afV, int64_t nSteps, int nThreads)
	{
		const int64_t	nRest	= afV.GetSize() - nSteps;
		float* const	pV		= afV.GetData();
		// 端で折り返し続けた並びの、i 番目の値
		const auto		Mirror	= [pV, nSteps](int64_t i)
		{
			i = ((i % (nSteps * 2)) + nSteps * 2) % (nSteps * 2);
			return static_cast<double>(pV[i < nSteps ? i : nSteps * 2 - 1 - i]);
		};
		ForBlocks(nRest, NOTIFY_UNIT, HsPickThreads(nThreads, nRest, POINTS_PER_THREAD), nullptr, nRest,
			[&](int64_t nFrom, int64_t nTo, int)
		{
			for (int64_t i = nFrom; i < nTo; ++i)
			{
				// 埋める部分の 1/4 から 3/4 までで移す
				const double	t	= std::clamp((i + 0.5) / static_cast<double>(nRest) * 2.0 - 0.5, 0.0, 1.0);
				const double	w	= t * t * (3.0 - 2.0 * t);
				const double	dA	= Mirror(nSteps + i);
				const double	dB	= Mirror(i - nRest);
				pV[nSteps + i] = static_cast<float>(dA + (dB - dA) * w);
			}
		});
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Frequency
	// [機能]	周波数のフィルター。FFT をして、通さない区画を 0 にしてから逆変換する
	// [引数]	data		: 対象のデータ
	//			param		: フィルターの指定(ローパス、ハイパス、バンドパス)
	//			nStart		: 開始のデータ番号
	//			nSteps		: 点数
	//			afV			: 結果(nSteps点)
	//			pProgress	: 進捗の通知先。nullptr なら通知しない
	//			nThreads	: スレッド数。0 は自動
	// [戻値]	Ok、NoMemory、Canceled
	// [備考]	点数が MAX_FFT_POINTS を超えるときは NoMemory。
	//			ローパスは指定より低い周波数、ハイパスは指定以上の周波数を通す。平均値(0Hz)は、ローパスではいつも通す。
	//			バンドパスの幅が1区画より狭いときは、一番近い1つの区画を通す(平均値は除く)
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	EHsAnalResult Frequency(const CHsDataMF& data, const HsFilterParam& param, int64_t nStart, int64_t nSteps,
		CHsFloatArray& afV, IHsProgress* pProgress, int nThreads)
	{
		// データの準備=============================================================================
		if (nSteps > MAX_FFT_POINTS)
		{
			return EHsAnalResult::NoMemory;
		}
		const int64_t	nFft	= HsFftSize(nSteps * 2);
		if (!afV.SetSize(nFft))
		{
			return EHsAnalResult::NoMemory;
		}
		const EHsAnalResult	eSet	= SetDataFFT(data, param.nChannel, nStart, nSteps, afV, pProgress, nThreads);
		if (eSet != EHsAnalResult::Ok)
		{
			return eSet;
		}
		FillOutside(afV, nSteps, nThreads);
		// 通す区画 [nFrom, nTo)====================================================================
		const double	dDelta	= static_cast<double>(data.GetSmpRateHz()) / static_cast<double>(nFft);		// 1区画の幅
		const int64_t	nBins	= nFft / 2 + 1;
		// 周波数が dFreq 以上の、最初の区画。最高周波数より上は nBins
		const auto		Bin		= [dDelta, nBins](double dFreq)
		{
			const double	d	= std::ceil(dFreq / dDelta);
			return d < static_cast<double>(nBins) ? static_cast<int64_t>(d) : nBins;
		};
		int64_t			nFrom	= 0;
		int64_t			nTo		= nBins;
		if (param.eType == EHsFilterType::LowPass)
		{
			nTo = std::max<int64_t>(1, Bin(param.dValue1));
		}
		else if (param.eType == EHsFilterType::HighPass)
		{
			nFrom = Bin(param.dValue1);
		}
		else
		{
			// 2つの周波数の間を通す。どちらが大きくてもよい
			const double	dLow	= std::min(param.dValue1, param.dValue2);
			const double	dHigh	= std::max(param.dValue1, param.dValue2);
			nFrom	= Bin(dLow);
			nTo		= Bin(dHigh);
			if (nFrom >= nTo && nFrom < nBins)
			{
				nFrom	= std::clamp<int64_t>(std::llround((dLow + dHigh) * 0.5 / dDelta), 1, nBins - 1);
				nTo		= nFrom + 1;
			}
		}
		// 変換。余分に足した点は捨てる=============================================================
		const EHsAnalResult	eFft	= HsFftBand(afV.GetData(), nFft, nFrom, nTo, pProgress, nThreads);
		if (eFft != EHsAnalResult::Ok)
		{
			return eFft;
		}
		return afV.SetSize(nSteps) ? EHsAnalResult::Ok : EHsAnalResult::NoMemory;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Calculus
	// [機能]	微分と積分
	// [引数]	data		: 対象のデータ
	//			param		: フィルターの指定。dValue1 が微分の乗数、積分の除数
	//			nStart		: 開始のデータ番号
	//			nSteps		: 点数
	//			afV			: 結果(nSteps点)
	//			pProgress	: 進捗の通知先。nullptr なら通知しない
	//			nThreads	: 微分のスレッド数。0 は自動
	// [戻値]	Ok、NoMemory、Canceled
	// [備考]	微分で前後のどちらかが有効範囲外の点は、下限値にする。データの先頭は前の点がないので、次の点の
	//			結果と同じにする。積分は範囲外の値を足さない。
	//			積分は足す順番で結果が変わるので、1スレッドで行う
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	EHsAnalResult Calculus(const CHsDataMF& data, const HsFilterParam& param, int64_t nStart, int64_t nSteps,
		CHsFloatArray& afV, IHsProgress* pProgress, int nThreads)
	{
		// 準備=====================================================================================
		const int		ch		= param.nChannel;
		const bool		bDiff	= param.eType == EHsFilterType::Differential;
		const int		nUse	= bDiff ? HsPickThreads(nThreads, nSteps, POINTS_PER_THREAD) : 1;	// 積分は順に足す
		CHsDoubleArray	adRead;
		if (!afV.SetSize(nSteps) || !adRead.SetSize((NOTIFY_UNIT + 1) * nUse))
		{
			return EHsAnalResult::NoMemory;
		}
		const Limit	limit(data.GetChannel(ch));
		double		dSum	= 0.0;
		// まとまりごとの計算=======================================================================
		// 微分の先頭の点は、前の点がないこともあるので、後で決める
		const int64_t	nCalc	= bDiff ? nSteps - 1 : nSteps;
		const auto		Diff	= [&](float fV1, float fV2)
		{
			return (limit.IsOut(fV1) || limit.IsOut(fV2)) ? limit.fMin
				: static_cast<float>((static_cast<double>(fV2) - fV1) * param.dValue1);
		};
		const bool		bDone	= ForBlocks(nCalc, BlockSize(nCalc, NOTIFY_UNIT, nUse), nUse, pProgress,
			nSteps, [&](int64_t nFrom, int64_t nTo, int nThread)
		{
			double*			pRead	= adRead.GetData() + (NOTIFY_UNIT + 1) * nThread;
			const int64_t	nCount	= nTo - nFrom;
			data.ReadValues(ch, nStart + nFrom, bDiff ? nCount + 1 : nCount, pRead, false);
			// 微分---------------------------------------------------------------------------------
			if (bDiff)
			{
				float*	pRes	= afV.GetData() + nFrom + 1;
				float	fV1		= static_cast<float>(pRead[0]);
				for (int64_t i = 0; i < nCount; ++i)
				{
					const float	fV2	= static_cast<float>(pRead[i + 1]);
					pRes[i] = Diff(fV1, fV2);
					fV1 = fV2;
				}
				return;
			}
			// 積分---------------------------------------------------------------------------------
			float*	pRes	= afV.GetData() + nFrom;
			double	dTotal	= dSum;
			for (int64_t i = 0; i < nCount; ++i)
			{
				const float	fV	= static_cast<float>(pRead[i]);
				if (!limit.IsOut(fV))
				{
					dTotal += fV / param.dValue1;
				}
				pRes[i] = static_cast<float>(dTotal);
			}
			dSum = dTotal;
		});
		if (!bDone)
		{
			return EHsAnalResult::Canceled;
		}
		// 微分の先頭の点---------------------------------------------------------------------------
		if (bDiff && nStart > 0)
		{
			data.ReadValues(ch, nStart - 1, 2, adRead.GetData(), false);
			afV[0] = Diff(static_cast<float>(adRead[0]), static_cast<float>(adRead[1]));
		}
		else if (bDiff && nSteps > 1)
		{
			afV[0] = afV[1];
		}
		return EHsAnalResult::Ok;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CheckParam
	// [機能]	フィルターの種類ごとに、指定の値を調べる
	// [引数]	param	: フィルターの指定
	// [戻値]	true:使える、false:使えない
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool CheckParam(const HsFilterParam& param)
	{
		switch (param.eType)
		{
		case EHsFilterType::MovingAvg:		return param.nAvgCount >= 2;		// 旧版は、画面で 2 を指定できるが何もしない
		case EHsFilterType::Median:			return param.nAvgCount >= 3;
		case EHsFilterType::LowPass:
		case EHsFilterType::HighPass:		return param.dValue1 > 0.0;
		case EHsFilterType::BandPass:		return param.dValue1 > 0.0 && param.dValue2 > 0.0;
		case EHsFilterType::Differential:
		case EHsFilterType::Integral:		return true;
		}
		return false;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsDefaultFilterTag
// [機能]	旧版の画面が出す結果のTAG(元のTAG + "_FLT")を作る
// [引数]	source	: 元のチャンネル
// [戻値]	結果のTAG
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString HsDefaultFilterTag(const CHsScaleData& source)
{
	return source.GetTagName() + "_FLT";
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsFilterDeviceName
// [機能]	結果のチャンネルに付ける計測装置名を返す
// [引数]	eType	: フィルターの種類
// [戻値]	装置名。種類が範囲外なら空文字列
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
const char* HsFilterDeviceName(EHsFilterType eType)
{
	static const char* const	NAME[]	=
	{
		"MOVING FILTER", "MEDIAN FILTER", "LoPass FILTER", "HiPass FILTER", "BandPass FILTER", "Diff FILTER", "Integ FILTER",
	};
	const int	n	= static_cast<int>(eType);
	return (n >= 0 && n < 7) ? NAME[n] : "";
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsApplyFilter
// [機能]	フィルターをかけて、結果を新しいチャンネルにする(同じTAGがあれば上書き)
// [引数]	data		: 対象のデータ。Ok 以外では変えない
//			param		: フィルターの指定
//			pszNewTag	: 結果のTAG。新しく作るときは Shift_JIS で MAX_TAG_BYTES まで
//			pProgress	: 進捗の通知先。nullptr なら通知しない
//			pValues		: 書き戻し前の値の受け取り先。nullptr なら返さない
//			nThreads	: スレッド数。0 は自動
// [戻値]	Ok、NoData、BadArgument、NoMemory、Canceled
// [備考]	共通の時間軸でないグループのチャンネルは、そのグループの行(元の点)で計算する。指定の範囲は、始まる位置が
//			[nStart, nEnd) に入る行。新しいチャンネルは同じグループに入れる。別のグループのチャンネルに
//			上書きするときは、引き伸ばしてから、計算した行の値を書く。pValues は行ごとの値になる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsAnalResult HsApplyFilter(CHsDataMF& data, const HsFilterParam& param, const char* pszNewTag, IHsProgress* pProgress,
	CHsFloatArray* pValues, int nThreads)
{
	// 条件チェック=================================================================================
	const int64_t	nAbs	= data.GetAbsSteps();
	const int		ch		= param.nChannel;
	if (nAbs <= 0 || data.GetChannels() <= 0)
	{
		return EHsAnalResult::NoData;
	}
	if (ch < 0 || ch >= data.GetChannels() || data.GetChannel(ch).IsBitData() || !pszNewTag || !CheckParam(param)
		|| param.nStart < 0 || param.nStart >= nAbs)
	{
		return EHsAnalResult::BadArgument;
	}
	// 書き込み先と範囲=============================================================================
	const CHsString	strTag	= pszNewTag;
	int				nDst	= data.Tag2Index(strTag);
	if (nDst < 0 && (strTag.IsEmpty() || CHsConv::Utf8ToSjis(strTag).GetLength() > MAX_TAG_BYTES))
	{
		return EHsAnalResult::BadArgument;
	}
	const bool		bSmooth	= param.eType == EHsFilterType::MovingAvg || param.eType == EHsFilterType::Median;
	const int64_t	nStart	= param.nStart;
	// 旧版にない上限。データより後ろは指定できない
	int64_t			nEnd	= (param.nEnd <= nStart || param.nEnd > nAbs) ? nAbs : param.nEnd;
	if (bSmooth)
	{
		if (nStart + param.nAvgCount / 2 >= nAbs)
		{
			return EHsAnalResult::BadArgument;
		}
	}

	// グループの行で計算するときは、行の範囲にする=================================================
	const bool		bRows	= !data.IsCommonAxisChannel(ch);
	const int		nGroup	= bRows ? data.GetChannelGroup(ch) : -1;
	CHsDataMF		rows;
	HsFilterParam	calc	= param;
	int64_t			nFrom	= nStart;
	int64_t			nTo		= nEnd;
	if (bRows)
	{
		if (!rows.AssignGroupView(data, nGroup))
		{
			return EHsAnalResult::NoMemory;
		}
		calc.nChannel	= data.GetGroupColumn(ch);
		nFrom			= data.RowFrom(ch, nStart);
		nTo				= nEnd >= nAbs ? rows.GetAbsSteps() : data.RowFrom(ch, nEnd);
		if (nFrom >= nTo || (bSmooth && nFrom + param.nAvgCount / 2 >= rows.GetAbsSteps()))
		{
			return EHsAnalResult::BadArgument;
		}
	}
	const CHsDataMF&	input	= bRows ? rows : data;

	// フィルターの計算=============================================================================
	CHsFloatArray	afRes;
	EHsAnalResult	eResult	= EHsAnalResult::Ok;
	switch (param.eType)
	{
	case EHsFilterType::MovingAvg:
	case EHsFilterType::Median:
		eResult = Smooth(input, calc, nFrom, nTo - nFrom, afRes, pProgress, nThreads);
		break;
	case EHsFilterType::LowPass:
	case EHsFilterType::HighPass:
	case EHsFilterType::BandPass:
		eResult = Frequency(input, calc, nFrom, nTo - nFrom, afRes, pProgress, nThreads);
		break;
	default:
		eResult = Calculus(input, calc, nFrom, nTo - nFrom, afRes, pProgress, nThreads);
		break;
	}
	if (eResult != EHsAnalResult::Ok)
	{
		return eResult;
	}

	// 結果のチャンネルの準備=======================================================================
	// 作業用の写しに書いて、成功したら入れ替える
	CHsDataMF			work;
	CHsScaleDataArray	aAdd;
	// 同じTAGがなければ、元のチャンネルの写しを追加する
	if (nDst < 0)
	{
		CHsScaleData	scale	= data.GetChannel(ch);
		scale.SetTagName(strTag);
		scale.SetSave(false);		// 旧版と同じ
		scale.SetValidBits(0);		// 計算した値なので、元の分解能は当てはまらない
		if (aAdd.Add(scale) < 0)
		{
			return EHsAnalResult::NoMemory;
		}
	}
	const EHsLoadResult	eCopy	= work.AssignAppended(data, aAdd, pProgress, nGroup);
	if (eCopy != EHsLoadResult::Ok)
	{
		return eCopy == EHsLoadResult::Canceled ? EHsAnalResult::Canceled : EHsAnalResult::NoMemory;
	}
	nDst = work.Tag2Index(strTag);
	if (nDst < 0)
	{
		return EHsAnalResult::BadArgument;		// TAGの前後の空白などで見つからない
	}
	// 時間軸の違うチャンネル(共通の時間軸を除く)に書き戻すときは、引き伸ばしてから書く。
	// ほかは、書き戻す先が疎な表なら、そのグループだけを先に密にする
	const bool	bSameAxis	= bRows && work.IsGrouped()
		&& work.GetGroup(work.GetChannelGroup(nDst)).IsSameAxis(data.GetGroup(nGroup));
	const bool	bExpand		= !bSameAxis && !work.IsCommonAxisChannel(nDst);
	if (!bExpand)
	{
		CHsIntArray	anDst;
		if (anDst.Add(nDst) < 0)
		{
			return EHsAnalResult::NoMemory;
		}
		const EHsLoadResult	eDense	= work.AskMakeDense(anDst, pProgress);
		if (eDense != EHsLoadResult::Ok)
		{
			return eDense == EHsLoadResult::Canceled ? EHsAnalResult::Canceled : EHsAnalResult::NoMemory;
		}
	}
	const bool	bSameGroup	= bSameAxis && work.IsGrouped();
	if (bExpand)
	{
		const EHsLoadResult	eExpand	= work.AskExpandGroups(pProgress);
		if (eExpand != EHsLoadResult::Ok)
		{
			return eExpand == EHsLoadResult::Canceled ? EHsAnalResult::Canceled : EHsAnalResult::NoMemory;
		}
	}
	work.SetDeviceName(nDst, HsFilterDeviceName(param.eType));
	// 結果の書き込み===============================================================================
	// 書く先と範囲。同じグループなら行の単位。共通の時間軸のチャンネルに行の結果を書くときは、位置の範囲にする
	CHsDataMF			out;
	CHsDataMF			from;					// 元のチャンネルが書き先と別の表のときの、元の表
	const CHsDataMF*	pSource		= nullptr;	// 元の値を読むデータ
	int					nSrcCol		= ch;
	int					nDstCol		= nDst;
	int64_t				nWriteFrom	= nFrom;
	int64_t				nWriteTo	= nTo;
	const CHsDataGroup*	pMap		= nullptr;		// 位置から行にするときのグループ
	if (bSameGroup)
	{
		const int	nDstGroup	= work.GetChannelGroup(nDst);
		const int	nSrcGroup	= work.GetChannelGroup(ch);
		if (!out.AssignGroupView(work, nDstGroup)
			|| (nSrcGroup != nDstGroup && !from.AssignGroupView(work, nSrcGroup)))
		{
			return EHsAnalResult::NoMemory;
		}
		pSource	= nSrcGroup != nDstGroup ? &from : &out;
		nSrcCol	= work.GetGroupColumn(ch);
		nDstCol	= work.GetGroupColumn(nDst);
	}
	else if (bRows)
	{
		pMap		= &data.GetGroup(nGroup);
		nWriteFrom	= std::clamp<int64_t>(pMap->RowStart(nFrom), 0, nAbs);
		nWriteTo	= std::clamp<int64_t>(pMap->RowStart(nTo), nWriteFrom, nAbs);
	}
	CHsDataMF&		target	= bSameGroup ? out : work;
	const CHsDataMF&	source	= pSource ? *pSource : target;
	const Limit		limit(target.GetChannel(nDstCol));
	// 遅れのあるチャンネルがあると、遅れ補正をする書き込みで複数の点が同じ行になることがあるので、順に書く
	const bool		bSameRow	= target.GetSteps() != target.GetAbsSteps();
	const int64_t	nWrite		= nWriteTo - nWriteFrom;
	const int		nUse		= bSameRow ? 1 : HsPickThreads(nThreads, nWrite, POINTS_PER_THREAD);
	const bool		bDone		= ForBlocks(nWrite, BlockSize(nWrite, NOTIFY_UNIT, nUse), nUse, pProgress, nWrite,
		[&](int64_t nBegin, int64_t nLast, int)
	{
		for (int64_t i = nWriteFrom + nBegin; i < nWriteFrom + nLast; ++i)
		{
			const double	dSrc	= source.GetData(nSrcCol, i, false);
			if (limit.IsOut(dSrc))
			{
				// 旧版は有効範囲外の点だけ遅れ補正をした位置に書く(直すときは false にする)
				target.SetData(nDstCol, i, dSrc, true);
			}
			else
			{
				target.SetData(nDstCol, i, afRes[(pMap ? pMap->RowAt(i) : i) - nFrom], false);
			}
		}
	});
	if (!bDone)
	{
		return EHsAnalResult::Canceled;
	}
	// データの入れ替え=============================================================================
	data = std::move(work);
	if (pValues)
	{
		*pValues = std::move(afRes);
	}
	return EHsAnalResult::Ok;
}
