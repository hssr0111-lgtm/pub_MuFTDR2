#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	GraphRenderer.h
//	目的		:	グラフの描画。画面と印刷で共用する。文書は書き換えない
//	作成		:	2026/12/22	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include <wx/colour.h>
#include <wx/dc.h>
#include <wx/font.h>
#include <wx/gdicmn.h>
#include <wx/string.h>

#include "core/HsDispLimit.h"
#include "core/HsSeismicLayout.h"
#include "lib/HsMeas/HsDataMF.h"
#include "lib/HsMeas/HsDateTime.h"
#include "lib/HsMeas/HsLineChartCfg.h"

//---------------------------------------------------------------------------------------------------------------------
//	目的:	X座標とデータ番号の変換。描画とマウス操作の両方がこれを使う
//---------------------------------------------------------------------------------------------------------------------
struct CPlotXMap
{
	int			nLeft	= 0;		// 描画範囲の左端の X 座標
	int			nWidth	= 0;		// 画素数。nEnd は右端の画素になる
	int64_t		nStart	= 0;		// 表示する最初のデータ番号
	int64_t		nEnd	= 0;		// 表示する最後のデータ番号

	double		ToX(int64_t nPos) const;	// データ番号を X 座標にする
	int64_t		ToPos(int x) const;		// nStart ～ nEnd に丸める
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	描画した配置。マウス操作や読み取り線の描画が使う
//---------------------------------------------------------------------------------------------------------------------
struct SGraphLayout
{
	wxRect		rcPlot;				// 曲線を描く矩形
	wxRect		rcComment;			// 下部の番号と時刻の帯
	CPlotXMap	map;				// X座標とデータ番号の変換
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsToColour
// [機能]	0xRRGGBB の色を wxColour にする
// [引数]	dwRgb	: 0xRRGGBB の色
// [戻値]	色
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
inline wxColour HsToColour(uint32_t dwRgb)
{
	return wxColour((dwRgb >> 16) & 0xFF, (dwRgb >> 8) & 0xFF, dwRgb & 0xFF);
}

// 逆に、色を 0xRRGGBB の値にする
inline uint32_t HsToRgb(const wxColour& color)
{
	return (static_cast<uint32_t>(color.Red()) << 16) | (static_cast<uint32_t>(color.Green()) << 8) | color.Blue();
}

//---------------------------------------------------------------------------------------------------------------------
//	目的:	描画の条件
//---------------------------------------------------------------------------------------------------------------------
struct SRenderOption
{
	const CHsDispLimit*	pLimit		= nullptr;		// 表示制限
	bool				bDelay		= true;			// 遅れ時間の補正
	int					nFontSize	= 90;			// 文字の大きさ(1/10ポイント)
	bool				bBackground	= true;			// 背景色で塗る。図のコピーと印刷では塗らない
	wxString			strBottom;						// 下部の帯の中央に書く文字列(印刷のファイル名)
	bool				bKeepEnd	= false;			// nEnd がデータより後でも横軸の端にする(全域印刷)
	bool				bLabelAtEdge	= false;		// 左下と右下の文字を枠の端にそろえる(画面)
	const CHsDateTimeStyle*	pDateStyle	= nullptr;		// 左下と右下に日時も書くときの形式
	const HsSeismicOverlay*	pOverlay	= nullptr;		// 横分割の、距離の目盛りと P波・S波の線
};

// 文字の高さ(文字そのものの高さ)を、描画先の画素数で指定する。
// wxのメモリーDCとプリンターDCは、設定した大きさを96dpi相当に換算し直すので、その分を戻す
void HsSetPixelFont(wxDC& dc, wxFont font, int nPixel);

//	位置の経過時間の文字列(%g)。隣の点と区別できる桁数にする
wxString	HsTimeText(const CHsDataMF& data, int64_t nPos);
//	P波の到着にそろえた位置の、到着からの秒(「-12.34 s」)。dRefPos は到着の画面の位置 [s]
wxString	HsAlignedText(const CHsDataMF& data, int64_t nPos, double dRefPos);
//	「日時  経過時間 単位[番号]」。pStyle がないか、日時が作れなければ日時を省く
wxString	HsPositionText(const CHsDataMF& data, int64_t nPos, const CHsDateTimeStyle* pStyle);
//	下部の帯の左右の端に「番号(経過時間 単位)」を書き、入れば後ろに日時を足す。中央には strCenter を書く。
//	rect は帯の左端、上端、幅で、nSide は端からの空き
void		HsDrawPositionLabels(wxDC& dc, const CHsDataMF& data, int64_t nStart, int64_t nEnd,
				const CHsDateTimeStyle* pStyle, const wxRect& rect, int nSide, const wxString& strCenter = wxString());

// rect と dpi は物理ピクセルが基準。nStart ～ nEnd (両端を含む) を描く
SGraphLayout Render(wxDC& dc, const wxRect& rect, int nDpi, const CHsDataMF& data,
	const CHsLineChartCfgArray& cfg, int64_t nStart, int64_t nEnd, const SRenderOption& option = SRenderOption());
