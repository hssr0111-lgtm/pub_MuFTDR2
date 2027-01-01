#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	ExtGraphSvg.h
//	目的		:	詳細グラフを、論文の図として編集できる SVG にする
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "ExtGraphRenderer.h"
#include "lib/HsGraph/HsExtGraph.h"
#include "lib/base/HsArray.h"

//	content を nWidth×nHeight (0.01mm)の用紙の SVG にする。大きさが不正なら false で、abSvg は空
bool	CreatePageSvg(const IHsPageContent& content, int nWidth, int nHeight, CHsByteArray& abSvg);

//	大きさは用紙の mm、座標は 0.01mm。文字は <text>、1本の線は1つの <g>、背景は塗らない。
//	pData は nullptr でもよい。用紙の大きさが不正なら false で、abSvg は空
bool	CreateExtGraphSvg(const CHsExtGraph& graph, const CHsDataMF* pData, const CHsExtGraphContext& context,
			CHsByteArray& abSvg);
