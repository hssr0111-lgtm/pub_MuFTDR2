#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ・計算）
//	ファイル名	:	HsChartScale.h
//	目的		:	折れ線グラフの軸の自動調整(旧版の CGraphView の処理)
//	作成		:	2026/12/25	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include "lib/HsMeas/HsDataMF.h"
#include "lib/HsMeas/HsLineChartCfg.h"

//	系列の下限、上限、目盛りの間隔を、位置 nStart 以上 nEnd 未満のデータに合うきりのよい値にする。戻値は変更の有無。
//	pSelect は系列ごとの HS_CHART_SERIES 個の選択。nullptr なら表示中の系列
bool	HsAutoScale(CHsLineChartCfgArray& aCfg, const CHsDataMF& data, int64_t nStart, int64_t nEnd,
			const bool* pSelect = nullptr, bool bCorrect = true);
