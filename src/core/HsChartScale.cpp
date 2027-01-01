//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ・計算）
//	ファイル名	:	HsChartScale.cpp
//	目的		:	折れ線グラフの軸の自動調整(旧版の CGraphView の処理)
//	作成		:	2026/12/25	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "core/HsChartScale.h"

#include <algorithm>

#include "core/HsDecimateMulti.h"
#include "lib/base/HsArray.h"

namespace
{
	constexpr int	RANGE_COLUMNS	= 4096;		// 区間を分ける数。並列に調べるためで、結果は変わらない

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MergeColumns
	// [機能]	列ごとの集計を、1つの最小と最大にまとめる
	// [引数]	pColumn		: 列ごとの集計
	//			nColumns	: 列の数
	// [戻値]	まとめた結果。平均は使わないので 0。有効な点がなければ nValid が 0
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	HsPlotColumn MergeColumns(const HsPlotColumn* pColumn, int nColumns)
	{
		HsPlotColumn	out	= {};
		for (int i = 0; i < nColumns; ++i)
		{
			const HsPlotColumn&	col	= pColumn[i];
			if (col.nValid > 0)
			{
				out.dMin	= out.nValid == 0 ? col.dMin : std::min(out.dMin, col.dMin);
				out.dMax	= out.nValid == 0 ? col.dMax : std::max(out.dMax, col.dMax);
				out.nValid	+= col.nValid;
			}
		}
		return out;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsAutoScale
// [機能]	系列の下限、上限、目盛りの間隔を、表示している区間のデータに合うきりのよい値にする
// [引数]	aCfg		: 合わせるグラフの設定
//			data		: 対象のデータ
//			nStart		: 区間の最初の位置
//			nEnd		: 区間の終わりの位置(この位置は含まない)。データの数を超える分は切り詰める
//			pSelect		: 系列ごとの HS_CHART_SERIES 個の選択。nullptr なら表示中の系列
//			bCorrect	: true:遅れの補正をする
// [戻値]	true:いずれかの系列の軸を変えた、false:変更なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsAutoScale(CHsLineChartCfgArray& aCfg, const CHsDataMF& data, int64_t nStart, int64_t nEnd, const bool* pSelect,
	bool bCorrect)
{
	nEnd = std::min(nEnd, data.GetSteps());
	// 対象の系列を、列に分けてまとめて調べる-------------------------------------------------------
	const int					nSeries		= static_cast<int>(std::min<int64_t>(HS_CHART_SERIES, aCfg.GetSize() - 1));
	const int					nColumns	= static_cast<int>(std::clamp<int64_t>(nEnd - nStart, 1, RANGE_COLUMNS));
	HsDecimateJob				aJob[HS_CHART_SERIES];
	int							nJobs		= 0;
	for (int i = 1; i <= nSeries; ++i)
	{
		if (pSelect ? pSelect[i - 1] : aCfg[i].m_bDisp)
		{
			aJob[nJobs].nShift	= aCfg[i].m_nShift;
			aJob[nJobs++].nCh	= aCfg[i].m_nChannel;
		}
	}
	CHsArray<HsPlotColumn>	aColumn;
	aColumn.SetSize(static_cast<int64_t>(nJobs) * nColumns);
	for (int i = 0; i < nJobs; ++i)
	{
		aJob[i].pOut = &aColumn[static_cast<int64_t>(i) * nColumns];
	}
	HsDecimateChannels(data, aJob, nJobs, nStart, nEnd, nColumns, nullptr, bCorrect);
	// 系列ごとに軸を決める-------------------------------------------------------------------------
	bool	bChanged	= false;
	int		nJob		= 0;
	for (int i = 1; i <= nSeries; ++i)
	{
		CHsLineChartCfg&	cfg	= aCfg[i];
		if (!(pSelect ? pSelect[i - 1] : cfg.m_bDisp))
		{
			continue;
		}
		const HsDecimateJob&	job	= aJob[nJob++];
		if (!job.bOk)
		{
			continue;
		}
		// 周波数の低いチャンネルで、区間に始まる行がなければ、表示中の行を使う(1列の間引きの動作)
		HsPlotColumn	col	= MergeColumns(job.pOut, nColumns);
		if (col.nValid == 0
			&& (!HsDecimate(data, cfg.m_nChannel, std::max<int64_t>(nStart + cfg.m_nShift, 0),
				std::min(nEnd + cfg.m_nShift, data.GetSteps()), 1, &col, nullptr, bCorrect) || col.nValid == 0))
		{
			continue;
		}
		if (cfg.FitRange(col.dMin, col.dMax, data.GetChannel(cfg.m_nChannel).GetDigit()))
		{
			bChanged = true;
		}
	}
	return bChanged;
}
