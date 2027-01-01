#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	ExtGraphRenderer.h
//	目的		:	詳細グラフの描画と、図としてのコピー(詳細グラフ、通常グラフ)の画像の作成。
//					画面、印刷、コピーで同じ描画を使う。設定と文書は書き換えない
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include <wx/dc.h>
#include <wx/gdicmn.h>

#include "GraphRenderer.h"
#include "lib/HsGraph/HsExtGraph.h"
#include "platform/HsPlatformGraph.h"

//---------------------------------------------------------------------------------------------------------------------
//	目的:	詳細グラフの描画で、背景の塗り方
//---------------------------------------------------------------------------------------------------------------------
enum class EHsExtBackground
{
	Screen,		// 用紙の外は灰色、用紙は白
	None,		// 塗らない(印刷、コピー)
};

// rect に縦横比を保って左上に寄せて描き、用紙の矩形を返す。pData は nullptr でもよい
wxRect	RenderExtGraph(wxDC& dc, const wxRect& rect, const CHsExtGraph& graph, const CHsDataMF* pData,
			const CHsExtGraphContext& context, EHsExtBackground eBackground);

//---------------------------------------------------------------------------------------------------------------------
//	目的:	IHsExtGraphCanvas に描く、1ページの図の中身。画面、印刷、コピー、SVG で同じ中身を使う
//---------------------------------------------------------------------------------------------------------------------
class IHsPageContent
{
public:
	virtual ~IHsPageContent() = default;
	//	用紙の画素数を指定して描く。座標は用紙の左上が原点
	virtual void	Draw(IHsExtGraphCanvas& canvas, int nPageWidth, int nPageHeight) const = 0;
};

//	dc の origin を用紙の左上として、content を描く。背景は塗らない
void	HsRenderPage(wxDC& dc, const wxPoint& origin, int nPageWidth, int nPageHeight, const IHsPageContent& content);

//	content の図。大きさは sizeHm (0.01mm)、座標は詳細グラフの図と同じ。背景は塗らない
bool	CreatePagePicture(const IHsPageContent& content, const wxSize& sizeHm, CHsGraphPicture& picture);

//	詳細グラフの図。大きさは用紙、座標は 600dpi (Windows 以外は 150dpi)。
//	nDpi は座標の細かさを変えるときに指定する(旧版の 150dpi との照合)。0 は上の既定
bool	CreateExtGraphPicture(const CHsExtGraph& graph, const CHsDataMF* pData, const CHsExtGraphContext& context,
			CHsGraphPicture& picture, int nDpi = 0);

//	通常グラフの図。250×176mm、座標は 300dpi。背景と読み取り線はない。
//	option.nFontSize にはコピー用の文字の大きさを指定する。option.bBackground は使わない
bool	CreateGraphPicture(const CHsDataMF& data, const CHsLineChartCfgArray& cfg, int64_t nStart, int64_t nEnd,
			const SRenderOption& option, CHsGraphPicture& picture);
