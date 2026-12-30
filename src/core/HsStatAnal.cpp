//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ・計算）
//	ファイル名	:	HsStatAnal.cpp
//	目的		:	統計演算と、区間の指定
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "core/HsStatAnal.h"

#include <algorithm>
#include <atomic>
#include <cfloat>
#include <cmath>
#include <utility>

#include "core/HsTableText.h"
#include "lib/base/HsParallel.h"

namespace
{
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	大きさの上限
	//-----------------------------------------------------------------------------------------------------------------
	constexpr int64_t	MAX_CELLS		= 16 * 1024 * 1024;	// 区間数 × チャンネル数
	constexpr int64_t	MAX_POSITIONS	= 1000000;			// 区切る開始位置の数の上限
	constexpr int64_t	MIN_RANGE_LIMIT	= 1 << 24;			// 1区間の点数の上限の下限値。これとデータ数の4倍の大きい方までを認める

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	複数のスレッドで計算するときの大きさ
	//-----------------------------------------------------------------------------------------------------------------
	constexpr int64_t	WORK_PER_THREAD	= 1 << 18;			// 1スレッドに持たせる値の数の下限
	constexpr int64_t	BATCH_BYTES		= 32 * 1024 * 1024;	// 中止を調べる間に処理するデータの大きさ [byte]
	constexpr int64_t	BLOCK_BYTES		= 256 * 1024;		// 列の組を一度に読む行の大きさ(キャッシュに載る量) [byte]
	constexpr int64_t	MAX_BLOCK		= 2048;				// 一度に読む行数の上限

	// 1区間の点数の上限。旧版は範囲外の位置を最後の値として数えるので、終わらないほどの指定は断る
	int64_t RangeLimit(const CHsDataMF& data)
	{
		return std::max<int64_t>(MIN_RANGE_LIMIT, data.GetAbsSteps() * 4);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	AccumulateRows
	// [機能]	チャンネル [nFrom, nTo) の、nRows 行の値を、最小、最大、合計、二乗和に加える
	// [引数]	data	: 対象のデータ
	//			nFrom	: 最初のチャンネル
	//			nTo		: 最後の次のチャンネル
	//			nPos	: 最初の位置
	//			nRows	: 行数
	//			bDelay	: true:遅れの補正をする
	//			pValue	: 区間の値の先頭
	//			pCount	: チャンネルごとの有効な点の数
	//			pBuffer	: 作業領域(nBlock 個)
	//			nBlock	: 一度に読む行数
	//			views	: 行の単位で読むグループのデータ
	// [戻値]	なし
	// [備考]	各チャンネルの中では行の順に加える。値と有効判定は GetData と同じ。
	//			共通の時間軸でないグループのチャンネルは、始まる位置が区間に入る行(元の点)だけを数える
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void AccumulateRows(const CHsDataMF& data, const CHsGroupViews& views, int nFrom, int nTo, int64_t nPos,
		int64_t nRows, bool bDelay, double* pValue, int64_t* pCount, double* pBuffer, int64_t nBlock)
	{
		for (int64_t y = 0; y < nRows; y += nBlock)
		{
			const int64_t	n	= std::min(nBlock, nRows - y);
			for (int x = nFrom; x < nTo; ++x)
			{
				// 読む行の範囲 [r, rEnd)。グループのデータでは、位置の区間に始まる行
				const CHsDataMF*	pView	= views.Find(x);
				const CHsDataMF&	src		= pView ? *pView : data;
				const int			nColumn	= pView ? views.Column(x) : x;
				int64_t				r		= pView ? data.RowFrom(x, nPos + y) : nPos + y;
				const int64_t		rEnd	= pView ? data.RowFrom(x, nPos + y + n) : r + n;
				const CHsScaleData&	channel	= data.GetChannel(x);
				double*				p		= pValue + x * HS_STAT_KINDS;
				double				dSum	= p[HS_STAT_SUM];
				double				dSum2	= p[HS_STAT_SUM2];
				double				dMin	= p[HS_STAT_MIN];
				double				dMax	= p[HS_STAT_MAX];
				int64_t				nCount	= pCount[x];
				for (int64_t nRead = 0; r < rEnd; r += nRead)		// rEnd を超えない(端の位置であふれない)
				{
					// 疎な表の欠測の塊は、欠測の値が有効範囲の外なら読まずに飛ばす
					const int64_t	nBlank	= src.GetBlankRun(nColumn, r, rEnd - r, bDelay);
					if (nBlank > 0 && !channel.IsValidValue(src.GetData(nColumn, r, bDelay)))
					{
						nRead = nBlank;
						continue;
					}
					nRead	= std::min(nBlock, rEnd - r);
					src.ReadValues(nColumn, r, nRead, pBuffer, bDelay);
					for (int64_t i = 0; i < nRead; ++i)
					{
						const double	dV	= pBuffer[i];
						if (!channel.IsValidValue(dV))
						{
							continue;
						}
						dSum	+= dV;
						dSum2	+= (dV * dV);
						dMin	= dV < dMin ? dV : dMin;
						dMax	= dV > dMax ? dV : dMax;
						++nCount;
					}
				}
				p[HS_STAT_SUM]	= dSum;
				p[HS_STAT_SUM2]	= dSum2;
				p[HS_STAT_MIN]	= dMin;
				p[HS_STAT_MAX]	= dMax;
				pCount[x]		= nCount;
			}
		}
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsStatLimit
// [機能]	区間に使える点数を返す
// [引数]	data	: 対象のデータ
//			bDelay	: true:遅れの補正をする
// [戻値]	点数
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int64_t HsStatLimit(const CHsDataMF& data, bool bDelay)
{
	return bDelay ? data.GetSteps() : data.GetAbsSteps();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsStatAddSegment
// [機能]	0 <= nStart <= nEnd <= HsStatLimit のときだけ区間を足す
// [引数]	data		: 対象のデータ
//			bDelay		: true:遅れの補正をする
//			nStart		: 区間の開始位置
//			nEnd		: 区間の終了位置(含まない)
//			aSegment	: 追加先
// [戻値]	true:足した、false:範囲外か確保の失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsStatAddSegment(const CHsDataMF& data, bool bDelay, int64_t nStart, int64_t nEnd, CHsStatSegmentArray& aSegment)
{
	if (nStart < 0 || nEnd < 0 || nStart > nEnd || nEnd > HsStatLimit(data, bDelay))
	{
		return false;
	}
	return aSegment.Add(HsStatSegment{ nStart, nEnd - nStart }) >= 0;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsStatFromLines
// [機能]	読み取り線の位置 + nOffset から nRange 点の区間の並びを作る
// [引数]	data		: 対象のデータ
//			bDelay		: true:遅れの補正をする
//			aPos		: 読み取り線の位置
//			nOffset		: 線の位置から区間の開始までのずれ
//			nRange		: 区間の点数
//			aSegment	: 出力先
// [戻値]	true:区間がある、false:1つもない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsStatFromLines(const CHsDataMF& data, bool bDelay, const CHsInt64Array& aPos, int nOffset, int nRange,
	CHsStatSegmentArray& aSegment)
{
	aSegment.RemoveAll();
	for (int64_t i = 0; i < aPos.GetSize(); ++i)
	{
		const int64_t	nStart	= std::clamp<int64_t>(aPos[i], INT32_MIN, UINT32_MAX) + nOffset;
		HsStatAddSegment(data, bDelay, nStart, nStart + nRange, aSegment);
	}
	return !aSegment.IsEmpty();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsStatBetweenLines
// [機能]	読み取り線の間の区間の並びを作る
// [引数]	data		: 対象のデータ
//			bDelay		: true:遅れの補正をする
//			aPos		: 読み取り線の位置
//			bAlternate	: true:1-2, 3-4, … の間だけ
//			aSegment	: 出力先
// [戻値]	true:区間がある、false:1つもない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsStatBetweenLines(const CHsDataMF& data, bool bDelay, const CHsInt64Array& aPos, bool bAlternate,
	CHsStatSegmentArray& aSegment)
{
	aSegment.RemoveAll();
	for (int64_t i = 0; i < aPos.GetSize() - 1; i += bAlternate ? 2 : 1)
	{
		HsStatAddSegment(data, bDelay, aPos[i], aPos[i + 1], aSegment);
	}
	return !aSegment.IsEmpty();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsStatSplitPositions
// [機能]	表示範囲を等間隔に区切る開始位置を作る
// [引数]	nDispStart	: 表示範囲の開始位置
//			nDispEnd	: 表示範囲の終了位置
//			nRange		: 区切る点数
//			aPos		: 開始位置の出力先
// [戻値]	true:成功、false:指定が正しくないか、1つもない
// [備考]	旧版と同じく、nDispEnd - nRange より手前から始まる分だけ。
//			区間にするには HsStatFromLines に渡す(旧版は読み取り線の場合のオフセットも加える)
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsStatSplitPositions(int64_t nDispStart, int64_t nDispEnd, int64_t nRange, CHsInt64Array& aPos)
{
	aPos.RemoveAll();
	// 旧版は nDispEnd < nRange だと符号なしの引き算があふれる。ここでは何も作らない
	if (nDispStart < 0 || nRange < 1 || nDispEnd < nRange || (nDispEnd - nRange - nDispStart) / nRange > MAX_POSITIONS)
	{
		return false;
	}
	for (int64_t i = nDispStart; i < nDispEnd - nRange; i += nRange)
	{
		if (aPos.Add(i) < 0)
		{
			return false;
		}
	}
	return !aPos.IsEmpty();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsStatMulti
// [機能]	複数区間(.mcc)の区間の並びを作る
// [引数]	data		: 対象のデータ
//			bDelay		: true:遅れの補正をする
//			info		: ファイルから読んだままの条件
//			aPos		: 基準の位置
//			aSegment	: 出力先
// [戻値]	true:区間がある、false:区分がない、多すぎる、または1つもない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsStatMulti(const CHsDataMF& data, bool bDelay, const CHsCalcRangeInfo& info, const CHsInt64Array& aPos,
	CHsStatSegmentArray& aSegment)
{
	aSegment.RemoveAll();
	if (!info.IsMulti())
	{
		return false;
	}
	// データ番号への換算は写しに対してする
	CHsCalcRangeInfo	work	= info;
	work.SetPos(data.GetSmpRateHz());
	const int	nCount	= work.GetMultiCount();
	if (aPos.GetSize() > MAX_CELLS / nCount)
	{
		return false;
	}
	// 基準の位置ごとに、全区分の区間を足す---------------------------------------------------------
	for (int64_t i = 0; i < aPos.GetSize(); ++i)
	{
		const int64_t	nPos	= std::clamp<int64_t>(aPos[i], INT32_MIN, UINT32_MAX) + work.m_naDelay[0];
		for (int j = 1; j <= nCount; ++j)
		{
			const int64_t	nStart	= nPos + work.m_naDelay[j];
			HsStatAddSegment(data, bDelay, nStart, nStart + work.m_naRange[j], aSegment);
		}
	}
	return !aSegment.IsEmpty();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsStatResult::FindColumn
// [機能]	今のチャンネル番号の列を探す
// [引数]	nCh	: 今のチャンネル番号
// [戻値]	列の番号。計算した後に増えたチャンネルなどは -1
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CHsStatResult::FindColumn(int nCh) const
{
	for (int i = 0; i < static_cast<int>(m_anChannelNo.GetSize()); ++i)
	{
		if (m_anChannelNo[i] == nCh)
		{
			return i;
		}
	}
	return -1;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsStatResult::ShiftChannels
// [機能]	データにチャンネルが挿入されたときに、列が指すチャンネル番号をずらす
// [引数]	nAt		: 挿入した位置
//			nCount	: 挿入した本数
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsStatResult::ShiftChannels(int nAt, int nCount)
{
	for (int64_t i = 0; i < m_anChannelNo.GetSize(); ++i)
	{
		if (m_anChannelNo[i] >= nAt)
		{
			m_anChannelNo[i] += nCount;
		}
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsStatResult::Init
// [機能]	チャンネルの情報を写し、値を 0 にする
// [引数]	data		: 対象のデータ
//			nSegments	: 区間の数
// [戻値]	true:成功、false:大きすぎる指定か、確保の失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsStatResult::Init(const CHsDataMF& data, int64_t nSegments)
{
	const int	nChannels	= data.GetChannels();
	if (nSegments < 0 || nChannels <= 0 || nSegments > MAX_CELLS / nChannels)
	{
		return false;
	}
	m_nSegments = 0;
	m_adValue.RemoveAll();
	m_adCond.RemoveAll();
	m_aChannel.RemoveAll();
	m_anChannelNo.RemoveAll();
	if (!m_adValue.SetSize(nSegments * nChannels * HS_STAT_KINDS) || !m_adCond.SetSize(nSegments * HS_STAT_CONDS))
	{
		return false;
	}
	for (int i = 0; i < nChannels; ++i)
	{
		if (m_aChannel.Add(data.GetChannel(i)) < 0 || m_anChannelNo.Add(i) < 0)
		{
			return false;
		}
	}
	m_strRateUnit	= HsSampleRateUnit(data);
	m_dTimeStep		= HsTimeStep(data);
	m_nSegments		= nSegments;
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsStatResult::Calc
// [機能]	1区間を計算して、nSegment 番目に入れる(旧 CalcAverage)
// [引数]	data		: 対象のデータ
//			nSegment	: 結果を入れる区間の番号
//			segment		: 計算する区間
//			bDelay		: true:遅れの補正をする
//			pProgress	: 進捗の通知先。nullptr なら通知しない
//			nDone		: 進捗の通算の入出力
//			nTotal		: 進捗の全体の量
//			stage		: 段に分けた進捗の位置
//			nThreads	: スレッド数。0 は自動
// [戻値]	計算の結果
// [備考]	範囲外の位置の扱いは GetData と同じ。チャンネルの組ごとに分けて並列にする
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsAnalResult CHsStatResult::Calc(const CHsDataMF& data, int64_t nSegment, const HsStatSegment& segment, bool bDelay,
	IHsProgress* pProgress, int64_t& nDone, int64_t nTotal, HsProgressStage stage, int nThreads,
	const CHsGroupViews* pViews)
{
	// 条件チェック=================================================================================
	const int		nChannels	= GetChannelCount();
	const int64_t	nRange		= std::max<int64_t>(segment.nRange, 0);
	// 旧版は範囲外の位置を最後の値として数える。終わらないほどの指定は断る
	if (nRange > RangeLimit(data))
	{
		return EHsAnalResult::BadArgument;
	}
	// 位置が大きすぎても、足し算があふれないようにする。データの終わりより先は、どこも最後の値になるので結果は変わらない
	const int64_t	nPos		= std::min(segment.nStart, INT64_MAX - nRange);

	// 呼び出し側が持たなければ、ここで作る
	CHsGroupViews	views;
	if (!pViews)
	{
		if (!views.Init(data))
		{
			return EHsAnalResult::NoMemory;
		}
		pViews = &views;
	}

	// 条件列=======================================================================================
	// 開始位置と点数は旧版では符号なし32bit
	const uint32_t	dwPos	= static_cast<uint32_t>(segment.nStart);
	const double	dRate	= data.GetRate();
	double*			pCond	= m_adCond.GetData() + nSegment * HS_STAT_CONDS;
	pCond[0]	= static_cast<double>(dwPos);
	pCond[1]	= static_cast<double>(nRange);
	pCond[2]	= static_cast<double>(dwPos) / dRate;
	pCond[3]	= static_cast<double>(nRange) / dRate;

	// 値の初期化===================================================================================
	CHsInt64Array	anCount;
	if (!anCount.SetSize(nChannels))
	{
		return EHsAnalResult::NoMemory;
	}
	double*	pValue	= m_adValue.GetData() + nSegment * nChannels * HS_STAT_KINDS;
	for (int x = 0; x < nChannels; ++x)
	{
		double*	p	= pValue + x * HS_STAT_KINDS;
		p[HS_STAT_AVG]		= 0.0;
		p[HS_STAT_STDEV]	= 0.0;
		p[HS_STAT_SUM]		= 0.0;
		p[HS_STAT_SUM2]		= 0.0;
		p[HS_STAT_MIN]		= DBL_MAX;
		p[HS_STAT_MAX]		= -DBL_MAX;
	}
	// 行のまとまりごとに集計=======================================================================
	// チャンネルは独立なので、隣り合う列の組に分けて並列にする
	const int	nUse	= HsPickThreads(nThreads, nRange * nChannels, WORK_PER_THREAD);
	const int	nGroups	= nUse <= 1 ? 1 : static_cast<int>(std::min<int64_t>(nChannels, static_cast<int64_t>(nUse) * 4));
	const int64_t	nStepSize	= std::max<int64_t>(1, data.GetStepSize());
	const int64_t	nBlock		= std::min(std::clamp<int64_t>(BLOCK_BYTES / nStepSize, 16, MAX_BLOCK), std::max<int64_t>(1, nRange));
	CHsDoubleArray	adBuffer;
	if (!adBuffer.SetSize(nBlock * std::min(nUse, nGroups)))
	{
		return EHsAnalResult::NoMemory;
	}
	int64_t*		pCount		= anCount.GetData();
	double*			pBuffer		= adBuffer.GetData();
	const int64_t	nInterval	= std::max<int64_t>(1, nTotal / 200);
	for (int64_t y = 0; y < nRange; )
	{
		// 進捗の通知と中止。1スレッドでは通知の位置ごと、複数ではまとまりごと----------------------
		if (pProgress && (nUse > 1 || nDone % nInterval == 0))
		{
			stage.nDone		= y + 1;
			stage.nTotal	= nRange;
			pProgress->OnStage(stage);
			if (!pProgress->OnProgress(nDone, nTotal))
			{
				return EHsAnalResult::Canceled;
			}
		}
		// まとまりの行数---------------------------------------------------------------------------
		int64_t	nRows	= nRange - y;
		if (pProgress)
		{
			const int64_t	nNext	= nInterval - nDone % nInterval;
			nRows = std::min(nRows, nUse <= 1 ? nNext : std::max(nNext, BATCH_BYTES / nStepSize));
		}
		// 全チャンネルの最小、最大、合計、二乗和---------------------------------------------------
		if (nGroups <= 1)
		{
			AccumulateRows(data, *pViews, 0, nChannels, nPos + y, nRows, bDelay, pValue, pCount, pBuffer, nBlock);
		}
		else
		{
			HsParallelInvoke(nGroups, std::min(nUse, nGroups), [&](int64_t g, int nThread)
			{
				AccumulateRows(data, *pViews, static_cast<int>(g * nChannels / nGroups), static_cast<int>((g + 1) * nChannels / nGroups),
					nPos + y, nRows, bDelay, pValue, pCount, pBuffer + nThread * nBlock, nBlock);
				return true;
			});
		}
		y		+= nRows;
		nDone	+= nRows;
	}
	// 平均と標準偏差===============================================================================
	for (int x = 0; x < nChannels; ++x)
	{
		double*			p	= pValue + x * HS_STAT_KINDS;
		const double	n	= static_cast<double>(anCount[x]);
		p[HS_STAT_AVG] = p[HS_STAT_SUM] / n;
		// 1点以下の標準偏差は -DBL_MAX にする
		if (anCount[x] > 1)
		{
			p[HS_STAT_STDEV] = std::sqrt((n * p[HS_STAT_SUM2] - p[HS_STAT_SUM] * p[HS_STAT_SUM]) / (n * (n - 1)));
		}
		else
		{
			p[HS_STAT_STDEV] = -DBL_MAX;
		}
	}
	return EHsAnalResult::Ok;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsCalcStat
// [機能]	区間の数だけ統計をとる
// [引数]	data		: 対象のデータ
//			aSegment	: 区間の並び
//			bDelay		: true:遅れの補正をする
//			result		: 結果の出力先
//			pProgress	: 進捗の通知先。nullptr なら通知しない
//			nThreads	: スレッド数。0 は自動
// [戻値]	計算の結果
// [備考]	Ok 以外では result を変えない。小さい区間が多いときは区間ごと、大きい区間はチャンネルごとに並列にする
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsAnalResult HsCalcStat(const CHsDataMF& data, const CHsStatSegmentArray& aSegment, bool bDelay, CHsStatResult& result,
	IHsProgress* pProgress, int nThreads)
{
	if (data.GetChannels() <= 0 || data.GetAbsSteps() <= 0 || aSegment.IsEmpty())
	{
		return EHsAnalResult::NoData;
	}
	CHsStatResult	work;
	if (!work.Init(data, aSegment.GetSize()))
	{
		return EHsAnalResult::NoMemory;
	}
	// 進捗の全体の量-------------------------------------------------------------------------------
	int64_t	nTotal	= 0;
	for (int64_t i = 0; i < aSegment.GetSize(); ++i)
	{
		nTotal += std::clamp<int64_t>(aSegment[i].nRange, 0, INT32_MAX);
	}
	// グループのデータは、区間ごとに作り直さない
	CHsGroupViews	views;
	if (!views.Init(data))
	{
		return EHsAnalResult::NoMemory;
	}
	// 区間ごとの計算-------------------------------------------------------------------------------
	const int64_t	nChannels	= data.GetChannels();
	const int		nUse		= HsPickThreads(nThreads, std::min(nTotal, INT64_MAX / nChannels) * nChannels, WORK_PER_THREAD);
	// まとめて並列にできる小さい区間か
	const auto		IsSmall		= [&aSegment, &data, nChannels](int64_t i)
	{
		const int64_t	nRange	= std::max<int64_t>(aSegment[i].nRange, 0);
		return nRange <= RangeLimit(data) && nRange < WORK_PER_THREAD * 2 / nChannels;
	};
	// まとめる行数の上限。中止を調べる間隔
	const int64_t	nBatchRows	= std::max(std::max<int64_t>(1, nTotal / 200),
		BATCH_BYTES / std::max<int64_t>(1, data.GetStepSize()));
	int64_t	nDone	= 0;
	for (int64_t i = 0; i < aSegment.GetSize(); )
	{
		// 小さい区間の続きをまとめる---------------------------------------------------------------
		int64_t	j		= i;
		int64_t	nRows	= 0;
		while (nUse > 1 && j < aSegment.GetSize() && nRows < nBatchRows && IsSmall(j))
		{
			nRows += std::max<int64_t>(aSegment[j].nRange, 0);
			++j;
		}
		if (j - i >= 2)
		{
			if (pProgress)
			{
				const int64_t	nRange	= std::max<int64_t>(aSegment[i].nRange, 0);
				pProgress->OnStage(HsProgressStage{ i, aSegment.GetSize(), {}, 1, nRange });
				if (!pProgress->OnProgress(nDone, nTotal))
				{
					return EHsAnalResult::Canceled;
				}
			}
			std::atomic<EHsAnalResult>	eError{ EHsAnalResult::Ok };
			HsParallelInvoke(j - i, nUse, [&](int64_t k, int)
			{
				int64_t				nUnused	= 0;
				const EHsAnalResult	eResult	= work.Calc(data, i + k, aSegment[i + k], bDelay, nullptr, nUnused, nTotal,
					{}, 1, &views);
				if (eResult != EHsAnalResult::Ok)
				{
					eError = eResult;
				}
				return eResult == EHsAnalResult::Ok;
			});
			if (eError != EHsAnalResult::Ok)
			{
				return eError;
			}
			nDone	+= nRows;
			i		= j;
			continue;
		}
		// 1区間ずつ(区間の中で並列にする)----------------------------------------------------------
		const EHsAnalResult	eResult	= work.Calc(data, i, aSegment[i], bDelay, pProgress, nDone, nTotal,
			HsProgressStage{ i, aSegment.GetSize() }, nUse, &views);
		if (eResult != EHsAnalResult::Ok)
		{
			return eResult;
		}
		++i;
	}
	if (pProgress && !pProgress->OnProgress(nTotal, nTotal))
	{
		return EHsAnalResult::Canceled;
	}
	result = std::move(work);
	return EHsAnalResult::Ok;
}
