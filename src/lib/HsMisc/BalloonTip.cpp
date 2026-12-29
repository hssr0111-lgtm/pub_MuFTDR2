//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	BalloonTip.cpp
//	目的		:	吹き出し
//	作成		:	2026/12/24	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "lib/HsMisc/BalloonTip.h"

#include <algorithm>
#include <cmath>

#include <wx/artprov.h>
#include <wx/dcclient.h>
#include <wx/dcmemory.h>
#include <wx/display.h>
#include <wx/math.h>
#include <wx/region.h>
#include <wx/settings.h>
#include <wx/vector.h>

namespace
{
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	旧版の寸法
	//-----------------------------------------------------------------------------------------------------------------
	constexpr int	TAIL		= 20;		// しっぽの高さと幅
	constexpr int	MARGIN		= 8;		// 本体の縁と内容の間
	constexpr int	RADIUS		= 12;		// 角の丸み
	constexpr int	ICON		= 20;		// 情報アイコンの大きさ
	constexpr int	ARC_STEP	= 8;		// 角の丸みを折れ線にする数

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	AddArc
	// [機能]	四分円を折れ線の点にして加える
	// [引数]	points	: 点の追加先
	//			x		: 中心の横の位置
	//			y		: 中心の縦の位置
	//			r		: 半径
	//			nStart	: 開始の角度 [度]。そこから90度分
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void AddArc(wxVector<wxPoint>& points, int x, int y, int r, int nStart)
	{
		for (int i = 0; i <= ARC_STEP; ++i)
		{
			const double	d	= wxDegToRad(nStart + 90.0 * i / ARC_STEP);
			points.push_back(wxPoint(x + wxRound(r * std::cos(d)), y + wxRound(r * std::sin(d))));
		}
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPlaceBalloon
// [機能]	吹き出しの向きと位置を決める
// [引数]	ptAnchor	: 指す点(画面の座標)
//			rcScreen	: 画面の範囲
//			size		: 吹き出しの窓の大きさ
//			nTail		: しっぽの高さと幅
//			nMargin		: 付け根を窓の端から離す量
// [戻値]	置き場所
// [備考]	旧版と同じく、指す点が画面のどの四分の一にあるかで向きを決め、本体が画面からはみ出さない位置にする
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
SHsBalloonPlace HsPlaceBalloon(const wxPoint& ptAnchor, const wxRect& rcScreen, const wxSize& size, int nTail,
	int nMargin)
{
	SHsBalloonPlace	place;
	// 指す点の位置から、しっぽの向きと形を決める===================================================
	const bool		bLeft	= ptAnchor.x < rcScreen.x + rcScreen.width / 2;
	place.bTailTop	= ptAnchor.y < rcScreen.y + rcScreen.height / 2;
	const auto		Inside	= [&](int x) { return std::clamp(x, nMargin, std::max(nMargin, size.x - nMargin)); };
	const int		xQuad	= (size.x - nTail) / 4 * (bLeft ? 1 : 3);
	place.xBase0	= Inside(xQuad);
	place.xBase1	= Inside(xQuad + nTail);
	place.xTip		= bLeft ? place.xBase0 : place.xBase1;
	place.yTip		= place.bTailTop ? 1 : size.y - 2;
	place.ptOrigin	= wxPoint(ptAnchor.x - place.xTip, ptAnchor.y - place.yTip);

	// 左右にはみ出す分は本体をずらし、しっぽの先は指す点に残す
	const int	nRight	= rcScreen.x + rcScreen.width;
	int			nAdjust	= 0;
	if (place.ptOrigin.x < rcScreen.x)					nAdjust = rcScreen.x - place.ptOrigin.x;
	else if (place.ptOrigin.x + size.x > nRight)		nAdjust = nRight - (place.ptOrigin.x + size.x);
	place.ptOrigin.x	+= nAdjust;
	place.xTip			= std::clamp(place.xTip - nAdjust, 0, std::max(0, size.x - 1));
	// 上下は本体が収まればよい
	const int	nBottom	= rcScreen.y + rcScreen.height;
	if (place.ptOrigin.y + nTail < rcScreen.y)				place.ptOrigin.y = rcScreen.y - nTail;
	else if (place.ptOrigin.y + size.y - nTail > nBottom)	place.ptOrigin.y = nBottom - size.y + nTail;
	return place;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CBalloonTip::CBalloonTip
// [機能]	吹き出しの窓を作る
// [引数]	pParent	: 親のウィンドウ
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CBalloonTip::CBalloonTip(wxWindow* pParent)
	: wxFrame(pParent, wxID_ANY, wxString(), wxDefaultPosition, wxSize(1, 1),
		wxFRAME_TOOL_WINDOW | wxFRAME_NO_TASKBAR | wxFRAME_FLOAT_ON_PARENT | wxFRAME_SHAPED | wxBORDER_NONE)
{
	SetBackgroundStyle(wxBG_STYLE_PAINT);
	Bind(wxEVT_PAINT, &CBalloonTip::OnPaint, this);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CBalloonTip::Popup
// [機能]	内容を描いて、指す点に吹き出しを出す
// [引数]	astr		: 表示する文字。1行目が題名、残りが本文。空なら何もしない
//			ptAnchor	: 指す点(画面の座標)
// [戻値]	なし
// [備考]	フォーカスは奪わない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CBalloonTip::Popup(const wxArrayString& astr, const wxPoint& ptAnchor)
{
	if (astr.empty())
	{
		return;
	}
	// フォント、寸法、アイコン=====================================================================
	const wxFont	fontBody	= GetParent()->GetFont();
	const wxFont	fontTitle	= fontBody.Bold();
	const int		nMargin		= FromDIP(MARGIN);
	const int		nTail		= FromDIP(TAIL);
	const wxBitmap	bmpIcon		= wxArtProvider::GetBitmapBundle(wxART_INFORMATION, wxART_OTHER,
		wxSize(ICON, ICON)).GetBitmap(FromDIP(wxSize(ICON, ICON)));

	// 文字の大きさから、吹き出しの大きさを決める===================================================
	wxClientDC	dcMeasure(this);
	dcMeasure.SetFont(fontTitle);
	const wxSize	sizeTitle	= dcMeasure.GetTextExtent(astr[0]);
	dcMeasure.SetFont(fontBody);
	const int		nLine		= dcMeasure.GetCharHeight();
	int				nBody		= 0;
	for (size_t i = 1; i < astr.size(); ++i)
	{
		nBody = std::max(nBody, dcMeasure.GetTextExtent(astr[i]).x);
	}
	const int		nIconWidth	= bmpIcon.IsOk() ? bmpIcon.GetWidth() : 0;
	const int		nHeader		= std::max(bmpIcon.IsOk() ? bmpIcon.GetHeight() : 0, sizeTitle.y);
	const wxSize	client(std::max(nIconWidth + nMargin + sizeTitle.x, nBody),
		nHeader + nMargin + nLine * static_cast<int>(astr.size() - 1));
	const wxSize	size(client.x + nMargin * 2, client.y + nTail + nMargin * 2);

	// 指す点がある画面の中で、置き場所を決める=====================================================
	int	nDisplay	= wxDisplay::GetFromPoint(ptAnchor);
	if (nDisplay == wxNOT_FOUND)
	{
		nDisplay = 0;
	}
	const wxRect			rcScreen	= wxDisplay(static_cast<unsigned>(nDisplay)).GetClientArea();
	const SHsBalloonPlace	place		= HsPlaceBalloon(ptAnchor, rcScreen, size, nTail, nMargin);

	// 本体としっぽをつないだ輪郭
	// 輪郭の点を作る===============================================================================
	const int	yTop	= place.bTailTop ? nTail : 0;
	const int	yEnd	= size.y - 1 - (place.bTailTop ? 0 : nTail);
	const int	xEnd	= size.x - 1;
	const int	r		= std::min({ FromDIP(RADIUS), xEnd / 2, (yEnd - yTop) / 2 });
	wxVector<wxPoint>	points;
	AddArc(points, r, yTop + r, r, 180);
	// 上向きのしっぽは、上の辺の途中に入れる-------------------------------------------------------
	if (place.bTailTop)
	{
		points.push_back(wxPoint(place.xBase0, yTop));
		points.push_back(wxPoint(place.xTip, place.yTip));
		points.push_back(wxPoint(place.xBase1, yTop));
	}
	AddArc(points, xEnd - r, yTop + r, r, 270);
	AddArc(points, xEnd - r, yEnd - r, r, 0);
	// 下向きのしっぽは、下の辺の途中に入れる-------------------------------------------------------
	if (!place.bTailTop)
	{
		points.push_back(wxPoint(place.xBase1, yEnd));
		points.push_back(wxPoint(place.xTip, place.yTip));
		points.push_back(wxPoint(place.xBase0, yEnd));
	}
	AddArc(points, r, yEnd - r, r, 90);

	const wxColour	colText	= wxSystemSettings::GetColour(wxSYS_COLOUR_INFOTEXT);
	const wxColour	colBack	= wxSystemSettings::GetColour(wxSYS_COLOUR_INFOBK);
	// 同じ輪郭から、窓の形を作る
	// 窓の形と内容を描く===========================================================================
	wxBitmap	bmpShape(size.x, size.y, 24);
	{
		wxMemoryDC	dc(bmpShape);
		dc.SetBackground(*wxBLACK_BRUSH);
		dc.Clear();
		dc.SetPen(*wxWHITE_PEN);
		dc.SetBrush(*wxWHITE_BRUSH);
		dc.DrawPolygon(static_cast<int>(points.size()), &points[0], 0, 0, wxWINDING_RULE);
	}
	// 内容。地、アイコン、題名、本文の順-----------------------------------------------------------
	m_bitmap.Create(size.x, size.y, 24);
	{
		wxMemoryDC	dc(m_bitmap);
		dc.SetPen(wxPen(colText, 1));
		dc.SetBrush(wxBrush(colBack));
		dc.DrawPolygon(static_cast<int>(points.size()), &points[0], 0, 0, wxWINDING_RULE);
		const int	x	= nMargin;
		const int	y	= yTop + nMargin;
		if (bmpIcon.IsOk())
		{
			dc.DrawBitmap(bmpIcon, x, y, true);
		}
		dc.SetTextForeground(colText);
		dc.SetFont(fontTitle);
		// 題名はアイコンの右の中央
		dc.DrawText(astr[0], x + nIconWidth + (client.x - nIconWidth - sizeTitle.x) / 2, y);
		dc.SetFont(fontBody);
		for (size_t i = 1; i < astr.size(); ++i)
		{
			dc.DrawText(astr[i], x, y + nHeader + nMargin + nLine * static_cast<int>(i - 1));
		}
	}
	// 窓の位置と形を設定して表示する===============================================================
	SetSize(wxRect(place.ptOrigin, size));
	SetShape(wxRegion(bmpShape, *wxBLACK));
	ShowWithoutActivating();
	Refresh(false);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CBalloonTip::OnPaint
// [機能]	描いておいた内容を窓に写す
// [引数]	event	: 描画のイベント。使わない
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CBalloonTip::OnPaint(wxPaintEvent& WXUNUSED(event))
{
	wxPaintDC	dc(this);
	if (m_bitmap.IsOk())
	{
		dc.DrawBitmap(m_bitmap, 0, 0);
	}
}
