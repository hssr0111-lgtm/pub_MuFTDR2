//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ・計算）
//	ファイル名	:	HsChartScale.cpp
//	目的		:	折れ線グラフの軸の自動調整(旧版の CGraphView の処理)
//	作成		:	2026/12/25	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "core/HsChartScale.h"

#include <algorithm>

#include "core/HsDecimate.h"

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsAutoScale
// [機能]	系列の下限と上限を、表示している区間のデータに合わせる(旧版の式)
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
	bool	bChanged	= false;
	for (int i = 1; i <= HS_CHART_SERIES && i < aCfg.GetSize(); ++i)
	{
		CHsLineChartCfg&	cfg		= aCfg[i];
		const bool			bTarget	= pSelect ? pSelect[i - 1] : cfg.m_bDisp;
		HsPlotColumn		col		= {};
		// 区間全体を1列に間引いて、最小値と最大値を得る--------------------------------------------
		if (!bTarget || !HsDecimate(data, cfg.m_nChannel, nStart, nEnd, 1, &col, nullptr, bCorrect) || col.nValid == 0)
		{
			continue;
		}
		if (CHsLineChartCfgArray::CalcAutoRange(col.dMin, col.dMax, cfg.m_dFrom, cfg.m_dTo))
		{
			bChanged = true;
		}
	}
	return bChanged;
}
