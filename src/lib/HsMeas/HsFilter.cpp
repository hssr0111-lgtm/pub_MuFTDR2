//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsFilter.cpp
//	目的		:	フィルター。旧版は float で作業するので、x87 の計算(53bit)をしてから float に丸める
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "lib/HsMeas/HsFilter.h"

#include <algorithm>
#include <cfloat>
#include <utility>

#include "lib/HsMath/HsFftSg.h"
#include "lib/HsMath/HsMathVC6.h"
#include "lib/base/HsConv.h"
#include "lib/base/HsParallel.h"

namespace
{
	constexpr int		MAX_TAG_BYTES	= 31;		// 新しいTAGの長さの上限 [byte]
	constexpr int64_t	MAX_FFT_POINTS	= 1 << 26;	// 周波数のフィルターにかける点数の上限。FFT の点数は、この2倍まで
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

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Notify
	// [機能]	4096点ごとに進捗を通知する
	// [引数]	pProgress	: 通知先。nullptr なら通知しない
	//			nDone		: 済んだ点数
	//			nTotal		: 全部の点数
	// [戻値]	true:続行、false:中止
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool Notify(IHsProgress* pProgress, int64_t nDone, int64_t nTotal)
	{
		return !pProgress || nDone % 4096 != 0 || pProgress->OnProgress(nDone, nTotal);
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
		const int64_t	nNext	= nCount - nCenter;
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
		ForBlocks(nTotalVal, NOTIFY_UNIT, nUse, nullptr, 0, [&](int64_t nFrom, int64_t nTo, int nThread)
		{
			double*			pRead	= adRead.GetData() + NOTIFY_UNIT * nThread;
			const int64_t	nPos	= nStart - nCenter;					// afVal[0] の位置
			const int64_t	nLo		= std::clamp<int64_t>(-nPos, nFrom, nTo);
			const int64_t	nHi		= std::clamp<int64_t>(data.GetAbsSteps() - nPos, nLo, nTo);
			std::fill(pVal + nFrom, pVal + nLo, FLT_MAX);
			std::fill(pVal + nHi, pVal + nTo, FLT_MAX);
			data.ReadValues(ch, nPos + nLo, nHi - nLo, pRead, false);
			for (int64_t k = nLo; k < nHi; ++k)
			{
				const double	d	= pRead[k - nLo];
				pVal[k] = channel.IsValidValue(d) ? static_cast<float>(d) : FLT_MAX;
			}
		});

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
			for (int64_t i = nFrom + nCenter; i < nTo + nCenter; ++i)
			{
				// 区間の有効な値を集める-----------------------------------------------------------
				double	dTotal	= 0.0;
				int64_t	n		= 0;
				for (int64_t j = -nCenter; j < nNext; ++j)
				{
					const float	f	= pVal[i + j];
					if (f != FLT_MAX)
					{
						if (bMedian)
						{
							pTmp[n] = f;
						}
						else
						{
							dTotal += f;
						}
						++n;
					}
				}
				// 中央値か平均---------------------------------------------------------------------
				if (bMedian)
				{
					// 有効な値がないときは、前の区間の作業配列の先頭(最初は 0)が残る
					std::sort(pTmp, pTmp + n);
					afRes[i - nCenter] = pTmp[n / 2];
				}
				else
				{
					afRes[i - nCenter] = static_cast<float>(dTotal / static_cast<double>(n));
				}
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
	// [戻値]	true:成功、false:中止
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool SetDataFFT(const CHsDataMF& data, int ch, int64_t nStart, int64_t nSteps, CHsFloatArray& afV, IHsProgress* pProgress)
	{
		// 有効な値の写し===========================================================================
		const Limit	limit(data.GetChannel(ch));
		const auto	Read	= [&data, ch](int64_t nPos) { return static_cast<float>(data.GetData(ch, nPos, false)); };
		for (int64_t i = 0; i < nSteps; ++i)
		{
			if (!Notify(pProgress, i, nSteps))
			{
				return false;
			}
			const float	fV	= Read(nStart + i);
			if (!limit.IsOut(fV))
			{
				afV[i] = fV;
				continue;
			}
			// 無効な区間の長さを数える-------------------------------------------------------------
			int64_t		nCnt	= 1;
			const float	fV1		= Read(nStart + i - 1);
			float		fV2		= fV1;
			for (int64_t j = i + 1; j < nSteps; ++j)
			{
				fV2 = Read(nStart + j);
				if (limit.IsIn(fV2))
				{
					break;
				}
				++nCnt;
			}
			// 直前が有効なら直線で補間、そうでなければ直後の値で埋める-----------------------------
			if (limit.IsIn(fV1))
			{
				float	fDF	= 0.0f;
				if (limit.IsIn(fV2))
				{
					fDF = static_cast<float>((static_cast<double>(fV2) - fV1) / static_cast<double>(nCnt + 1));
				}
				for (int64_t j = 0; j < nCnt; ++j)
				{
					afV[i + j] = static_cast<float>(fV1 + static_cast<double>(fDF) * static_cast<double>(j));
				}
			}
			else
			{
				for (int64_t j = 0; j < nCnt; ++j)
				{
					afV[i + j] = fV2;
				}
			}
			i += nCnt;		// 旧版は無効な区間の直後の1点を飛ばすので 0 のまま(直すときは nCnt - 1)
		}
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FillOutside
	// [機能]	FFT のデータの外側を、両端で折り返した値で埋める
	// [引数]	afV		: データ。先頭の nSteps 点は入れてある。大きさは nSteps の2倍以上
	//			nSteps	: 点数
	// [戻値]	なし
	// [備考]	FFT はデータが繰り返すとみなすので、旧版のように 0 で埋めると、両端の段差で結果が大きくずれる。
	//			後ろは末尾で折り返した値から、先頭で折り返した値へ少しずつ移し、繰り返しのつなぎ目にも段差を作らない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void FillOutside(CHsFloatArray& afV, int64_t nSteps)
	{
		const int64_t	nRest	= afV.GetSize() - nSteps;
		// 端で折り返し続けた並びの、i 番目の値
		const auto		Mirror	= [&afV, nSteps](int64_t i)
		{
			i = ((i % (nSteps * 2)) + nSteps * 2) % (nSteps * 2);
			return static_cast<double>(afV[i < nSteps ? i : nSteps * 2 - 1 - i]);
		};
		for (int64_t i = 0; i < nRest; ++i)
		{
			// 埋める部分の 1/4 から 3/4 までで移す
			const double	t	= std::clamp((i + 0.5) / static_cast<double>(nRest) * 2.0 - 0.5, 0.0, 1.0);
			const double	w	= t * t * (3.0 - 2.0 * t);
			const double	dA	= Mirror(nSteps + i);
			const double	dB	= Mirror(i - nRest);
			afV[nSteps + i] = static_cast<float>(dA + (dB - dA) * w);
		}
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
	// [戻値]	Ok、NoMemory、Canceled
	// [備考]	点数が MAX_FFT_POINTS を超えるときは NoMemory
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	EHsAnalResult Frequency(const CHsDataMF& data, const HsFilterParam& param, int64_t nStart, int64_t nSteps,
		CHsFloatArray& afV, IHsProgress* pProgress)
	{
		if (nSteps > MAX_FFT_POINTS)
		{
			return EHsAnalResult::NoMemory;
		}
		// FFT の点数(nSteps の2倍以上の2のべき)とデータの準備======================================
		int	nFft	= 2;
		while (nFft < nSteps * 2)
		{
			nFft *= 2;
		}
		if (!afV.SetSize(nFft))
		{
			return EHsAnalResult::NoMemory;
		}
		if (!SetDataFFT(data, param.nChannel, nStart, nSteps, afV, pProgress))
		{
			return EHsAnalResult::Canceled;
		}
		FillOutside(afV, nSteps);
		// 変換=====================================================================================
		CHsFftWork	work;
		if (!HsRealFFT(afV.GetData(), nFft, false, work))
		{
			return EHsAnalResult::NoMemory;
		}
		// 通さない区画を消す処理の準備=============================================================
		const double	dDelta	= static_cast<double>(data.GetSmpRateHz()) / nFft;	// 1区画の幅
		const uint32_t	nHalf	= static_cast<uint32_t>(nFft / 2);					// 最高周波数の区画
		const uint32_t	nBins	= nHalf + 1;
		// 周波数の区画の番号。最高周波数より上は nBins
		const auto	Cut	= [dDelta, nBins](double dFreq)
		{
			const double	d	= dFreq / dDelta;
			return d < nBins ? static_cast<uint32_t>(HsFtol(d)) : nBins;
		};
		// [nFrom, nTo) の区画を 0 にする。並びは pData[2k]=実部, [2k+1]=虚部。
		// 0番の区画は実部だけで、pData[1] は最高周波数の実部
		const auto	Zero	= [&afV, nHalf](uint32_t nFrom, uint32_t nTo)
		{
			for (uint32_t i = nFrom; i < std::min(nTo, nHalf); ++i)
			{
				afV[2 * static_cast<int64_t>(i)] = 0.0f;
				if (i != 0)
				{
					afV[2 * static_cast<int64_t>(i) + 1] = 0.0f;
				}
			}
			if (nFrom <= nHalf && nHalf < nTo)
			{
				afV[1] = 0.0f;
			}
		};
		// フィルターの種類ごとに区画を消す---------------------------------------------------------
		if (param.eType == EHsFilterType::LowPass)
		{
			Zero(Cut(param.dValue1), nBins);
		}
		else if (param.eType == EHsFilterType::HighPass)
		{
			Zero(0, Cut(param.dValue1));
		}
		else
		{
			// 2つの周波数の間を通す。どちらが大きくてもよい
			Zero(0, Cut(std::min(param.dValue1, param.dValue2)));
			Zero(Cut(std::max(param.dValue1, param.dValue2)), nBins);
		}
		// 逆変換。余分に足した点は捨てる===========================================================
		if (pProgress && !pProgress->OnProgress(0, 1))
		{
			return EHsAnalResult::Canceled;
		}
		if (!HsRealFFT(afV.GetData(), nFft, true, work))
		{
			return EHsAnalResult::NoMemory;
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
	// [備考]	微分で前後のどちらかが有効範囲外の点は、下限値にする。積分は範囲外の値を足さない。
	//			積分は足す順番で結果が変わるので、1スレッドで行う
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	EHsAnalResult Calculus(const CHsDataMF& data, const HsFilterParam& param, int64_t nStart, int64_t nSteps,
		CHsFloatArray& afV, IHsProgress* pProgress, int nThreads)
	{
		// 準備=====================================================================================
		const int	ch	= param.nChannel;
		if (!afV.SetSize(nSteps))
		{
			return EHsAnalResult::NoMemory;
		}
		const Limit	limit(data.GetChannel(ch));
		const auto	Read	= [&data, ch](int64_t nPos) { return static_cast<float>(data.GetData(ch, nPos, false)); };
		double		dSum	= 0.0;
		// 1点ずつの計算============================================================================
		// 旧版は最後の1点を計算しない。微分は先頭が 0、積分は末尾が 0 のまま
		// 微分-------------------------------------------------------------------------------------
		if (param.eType == EHsFilterType::Differential)
		{
			const int	nUse	= HsPickThreads(nThreads, nSteps, POINTS_PER_THREAD);
			const bool	bDone	= ForBlocks(nSteps - 1, BlockSize(nSteps - 1, NOTIFY_UNIT, nUse), nUse, pProgress,
				nSteps, [&](int64_t nFrom, int64_t nTo, int)
			{
				for (int64_t i = nFrom; i < nTo; ++i)
				{
					const float	fV1	= Read(nStart + i);
					const float	fV2	= Read(nStart + i + 1);
					afV[i + 1] = (limit.IsOut(fV1) || limit.IsOut(fV2))
						? limit.fMin
						: static_cast<float>((static_cast<double>(fV2) - fV1) * param.dValue1);
				}
			});
			return bDone ? EHsAnalResult::Ok : EHsAnalResult::Canceled;
		}
		// 積分-------------------------------------------------------------------------------------
		for (int64_t i = 0; i < nSteps - 1; ++i)
		{
			if (!Notify(pProgress, i, nSteps))
			{
				return EHsAnalResult::Canceled;
			}
			const float	fV1	= Read(nStart + i);
			if (!limit.IsOut(fV1))
			{
				dSum += fV1 / param.dValue1;
			}
			afV[i] = static_cast<float>(dSum);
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
		case EHsFilterType::MovingAvg:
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
		eResult = Frequency(input, calc, nFrom, nTo - nFrom, afRes, pProgress);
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
	// 違うグループのチャンネル(共通の時間軸を除く)に書き戻すときは、引き伸ばしてから書く
	const bool	bSameGroup	= bRows && work.GetChannelGroup(nDst) == nGroup;
	if (!bSameGroup && !work.IsCommonAxisChannel(nDst))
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
	int					nSrcCol		= ch;
	int					nDstCol		= nDst;
	int64_t				nWriteFrom	= nFrom;
	int64_t				nWriteTo	= nTo;
	const CHsDataGroup*	pMap		= nullptr;		// 位置から行にするときのグループ
	if (bSameGroup)
	{
		if (!out.AssignGroupView(work, nGroup))
		{
			return EHsAnalResult::NoMemory;
		}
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
			const double	dSrc	= target.GetData(nSrcCol, i, false);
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
