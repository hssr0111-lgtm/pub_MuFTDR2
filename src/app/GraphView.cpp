//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	GraphView.cpp
//	目的		:	グラフのウィンドウ
//	作成		:	2026/12/22	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "GraphView.h"

#include <algorithm>
#include <cmath>

#include <wx/dcbuffer.h>
#include <wx/dcmemory.h>
#include <wx/frame.h>
#include <wx/settings.h>
#include <wx/stopwatch.h>
#include <wx/toplevel.h>
#include <wx/utils.h>

#include "lib/HsMisc/BalloonTip.h"
#include "UiHost.h"
#include "WxText.h"
#include "lib/HsMeas/HsValueText.h"
#include "platform/HsPlatformGraph.h"

namespace
{
	constexpr int64_t	SCROLL_MAX		= 1000000000;	// スクロールバーの目盛の上限
	constexpr int		PAGE_DIV		= 4;			// 1ページは表示範囲の 1/4
	constexpr int		WHEEL_DIV		= 10;			// ホイールは表示範囲の 1/10
	constexpr int		MIN_SELECT		= 3;			// 拡大できる最小のサンプル数
	constexpr int		KEY_PAGE_STEP	= 10;			// PageUp/Down の移動量
	constexpr int		LINE_HIT		= 10;			// 読み取り線をつかめる距離
	constexpr int		LINE_STEP_SHIFT	= 10;			// Shift + 矢印で線を動かす量
	constexpr int		MARKER_WIDTH	= 10;			// 操作中の面の印の幅
	constexpr int		BALLOON_MOVE	= 4;			// これより動くと吹き出しを閉じる
	constexpr int		KEY_POPUP		= 5;			// キーボードの右クリックメニューの位置
	constexpr double	SLOW_DRAW_MS	= 500.0;		// これ以上かかる見込みなら待ちカーソル
	constexpr char		INVALID_TEXT[]		= "欠測";
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CGraphView::CGraphView
// [機能]	グラフのウィンドウを作り、イベントを結び付ける
// [引数]	pParent		: 親ウィンドウ
//			doc			: 表示する文書
//			settings	: 画面の設定
//			nGraph		: 表示する面(文書の GRAPH_*)
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CGraphView::CGraphView(wxWindow* pParent, CMuFTDRDoc& doc, const CAppSettings& settings, int nGraph)
	: wxWindow(pParent, wxID_ANY, wxDefaultPosition, wxDefaultSize,
		wxHSCROLL | wxWANTS_CHARS | wxFULL_REPAINT_ON_RESIZE
		| (nGraph == GRAPH_SINGLE ? 0 : wxBORDER_SUNKEN))		// 旧版の2面は、面ごとにくぼんだ縁
	, m_doc(doc)
	, m_settings(settings)
	, m_nGraph(nGraph)
{
	SetBackgroundStyle(wxBG_STYLE_PAINT);
	Bind(wxEVT_PAINT, &CGraphView::OnPaint, this);
	Bind(wxEVT_SIZE, &CGraphView::OnSize, this);
	Bind(wxEVT_DPI_CHANGED, &CGraphView::OnDpiChanged, this);
	// スクロールバーの操作は、全部の種類を同じ関数で受ける
	for (const wxEventTypeTag<wxScrollWinEvent>& type : { wxEVT_SCROLLWIN_TOP, wxEVT_SCROLLWIN_BOTTOM,
		wxEVT_SCROLLWIN_LINEUP, wxEVT_SCROLLWIN_LINEDOWN, wxEVT_SCROLLWIN_PAGEUP, wxEVT_SCROLLWIN_PAGEDOWN,
		wxEVT_SCROLLWIN_THUMBTRACK, wxEVT_SCROLLWIN_THUMBRELEASE })
	{
		Bind(type, &CGraphView::OnScroll, this);
	}
	Bind(wxEVT_MOUSEWHEEL, &CGraphView::OnWheel, this);
	Bind(wxEVT_KEY_DOWN, &CGraphView::OnKeyDown, this);
	Bind(wxEVT_LEFT_DOWN, &CGraphView::OnLeftDown, this);
	Bind(wxEVT_LEFT_UP, &CGraphView::OnLeftUp, this);
	Bind(wxEVT_RIGHT_DOWN, &CGraphView::OnRightDown, this);
	Bind(wxEVT_RIGHT_UP, &CGraphView::OnRightUp, this);
	Bind(wxEVT_MOTION, &CGraphView::OnMotion, this);
	Bind(wxEVT_LEAVE_WINDOW, &CGraphView::OnLeave, this);
	Bind(wxEVT_MOUSE_CAPTURE_LOST, &CGraphView::OnCaptureLost, this);
	Bind(wxEVT_CONTEXT_MENU, &CGraphView::OnContextMenu, this);
	Bind(wxEVT_SET_FOCUS, &CGraphView::OnSetFocus, this);
	Bind(wxEVT_KILL_FOCUS, &CGraphView::OnKillFocus, this);
	UpdateScrollbar();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CGraphView::UpdateView
// [機能]	曲線が変わった後に呼び、スクロールバーを合わせて描き直す
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CGraphView::UpdateView()
{
	UpdateScrollbar();
	Refresh(false);		// 曲線は、番号が変わっていれば描くときに描き直す
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CGraphView::GetMarkerWidth
// [機能]	2面の表示で左端に描く、操作中の面の印の幅を返す
// [引数]	なし
// [戻値]	幅(DIP を画素にした値)。1面は 0
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CGraphView::GetMarkerWidth() const
{
	return m_nGraph == GRAPH_SINGLE ? 0 : FromDIP(MARKER_WIDTH);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CGraphView::Activate
// [機能]	この面を操作中にする
// [引数]	bFocus	: true:2面の表示ではフォーカスも移す
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CGraphView::Activate(bool bFocus)
{
	m_doc.SetActiveGraph(m_nGraph);
	if (bFocus && m_nGraph != GRAPH_SINGLE && !HasFocus())
	{
		SetFocus();
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CGraphView::OnSetFocus
// [機能]	フォーカスを受けたら、この面を操作中にする
// [引数]	event	: フォーカスのイベント
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CGraphView::OnSetFocus(wxFocusEvent& event)
{
	event.Skip();
	// 隠れている画面にフォーカスが戻っても、操作中の面は変えない
	for (const wxWindow* pWindow = this; pWindow && !pWindow->IsTopLevel(); pWindow = pWindow->GetParent())
	{
		if (!pWindow->IsShown())
		{
			return;
		}
	}
	Activate(false);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CGraphView::DrawMarker
// [機能]	操作中の面の印を描く
// [引数]	dc	: 描画先
// [戻値]	なし
// [備考]	旧版と同じく、操作中の面は押されたボタンの見た目にする
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CGraphView::DrawMarker(wxDC& dc)
{
	const wxRect	rc(0, 0, GetMarkerWidth(), GetClientSize().y);
	if (rc.width > 0 && rc.height > 0)
	{
		HsPlatformDrawPushButton(dc, rc, IsMarkerPressed());
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CGraphView::EnsureBitmap
// [機能]	曲線のビットマップと座標を最新にする
// [引数]	なし
// [戻値]	なし
// [備考]	大きさ、DPI、文書の図の番号、文字の大きさが変わったときだけ描き直す
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CGraphView::EnsureBitmap()
{
	const double	dScale	= GetContentScaleFactor();
	const wxSize	client	= GetClientSize();
	const wxSize	size(static_cast<int>(std::lround(client.x * dScale)), static_cast<int>(std::lround(client.y * dScale)));
	const int		nDpi	= static_cast<int>(std::lround(GetDPI().y * dScale));
	if (size.x <= 0 || size.y <= 0)
	{
		return;
	}
	if (m_bDirty || !m_bitmap.IsOk() || m_bitmap.GetWidth() != size.x || m_bitmap.GetHeight() != size.y
		|| m_nDrawnDpi != nDpi || m_nDrawnRevision != m_doc.GetRevision(m_nGraph)
		|| m_nDrawnFontSize != m_settings.m_nFontSize)
	{
		RebuildBitmap(size, dScale, nDpi);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CGraphView::OnPaint
// [機能]	ビットマップを描き、読み取り線、拡大の枠、操作中の面の印を重ねる
// [引数]	event	: 描画のイベント
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CGraphView::OnPaint(wxPaintEvent& WXUNUSED(event))
{
	wxAutoBufferedPaintDC	dc(this);
	EnsureBitmap();
	if (!m_bitmap.IsOk())
	{
		return;
	}
	dc.DrawBitmap(m_bitmap, 0, 0);		// 印の部分は、後で DrawMarker が塗る

	// ここから上描きの層
	const double	dScale	= GetContentScaleFactor();
	const auto		ToDip	= [dScale](int n) { return static_cast<int>(std::lround(n / dScale)); };

	// 読み取り線-----------------------------------------------------------------------------------
	const CHsReadLine&	lines	= m_doc.GetLines();
	if (m_layout.map.nWidth > 0 && lines.GetSize() > 0)
	{
		dc.SetPen(wxPen(HsToColour(Cfg().m_dwColorReadLine), 1));
		const int	nBottom	= ToDip(m_layout.rcPlot.y + m_layout.rcPlot.height);
		int			xLast	= INT_MIN;
		for (int64_t i = 0; i < lines.GetSize(); ++i)
		{
			const int64_t	nPos	= lines.GetAt(i);
			if (nPos < Start() || nPos > End())
			{
				continue;
			}
			const int	x	= ToDip(LineX(nPos));
			if (x != xLast)		// 線が多いとき、同じ画素は描き直さない
			{
				dc.DrawLine(x, ToDip(m_layout.rcPlot.y), x, nBottom);
				xLast = x;
			}
		}
	}
	// 拡大の枠-------------------------------------------------------------------------------------
	if (m_eDrag == DRAG_ZOOM)
	{
		// 旧版と同じく、始点とマウスを対角にした点線の四角。下の色を反転して描く
		const wxPoint	pt0(ToDip(std::min(m_xDragStart, m_xDragNow)), ToDip(std::min(m_yDragStart, m_yDragNow)));
		const wxPoint	pt1(ToDip(std::max(m_xDragStart, m_xDragNow)), ToDip(std::max(m_yDragStart, m_yDragNow)));
		dc.SetBrush(*wxTRANSPARENT_BRUSH);
		dc.SetPen(wxPen(*wxWHITE, 1, wxPENSTYLE_DOT));		// Linux の反転は、白で描いたときに働く
		dc.SetLogicalFunction(wxINVERT);
		dc.DrawRectangle(wxRect(pt0, pt1));
		dc.SetLogicalFunction(wxCOPY);
	}
	DrawMarker(dc);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CGraphView::RebuildBitmap
// [機能]	曲線をビットマップに描き直す
// [引数]	size	: ビットマップの大きさ(物理ピクセル)
//			dScale	: DIP に対する拡大率
//			nDpi	: 描画の解像度
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CGraphView::RebuildBitmap(const wxSize& size, double dScale, int nDpi)
{
	wxStopWatch	watch;
	if (!m_bitmap.Create(size.x, size.y, 24))
	{
		return;
	}
	// 描画の条件を作る-----------------------------------------------------------------------------
	{
		wxMemoryDC		dc(m_bitmap);
		SRenderOption	option;
		option.pLimit		= &m_doc.GetDispLimit();
		option.bDelay		= m_doc.IsDelayEnabled();
		option.nFontSize	= m_settings.m_nFontSize;
		option.bLabelAtEdge	= true;
		option.pOverlay		= m_doc.GetSeismicOverlay(m_nGraph);
		option.pDateStyle	= &m_settings.m_dateStyle;
		// 時間がかかる見込みなら、待ちカーソルにする-----------------------------------------------
		const int	nLeft	= ToPixel(GetMarkerWidth());
		const bool	bSlow	= m_nDrawCount > 0
			&& m_dDrawMsPerSample * static_cast<double>(End() - Start()) >= SLOW_DRAW_MS;
		if (bSlow)
		{
			wxBeginBusyCursor();
		}
		m_layout = Render(dc, wxRect(nLeft, 0, size.x - nLeft, size.y), nDpi, m_doc.GetData(), Cfg(), Start(), End(),
			option);
		if (bSlow)
		{
			wxEndBusyCursor();
		}
	}
	// 描いたときの状態を覚える---------------------------------------------------------------------
	m_bitmap.SetScaleFactor(dScale);
	m_bDirty			= false;
	m_nDrawnDpi			= nDpi;
	m_nDrawnRevision	= m_doc.GetRevision(m_nGraph);
	m_nDrawnFontSize	= m_settings.m_nFontSize;
	++m_nRenderCount;
	// 描画時間の平均を求め、ステータスバーに出す---------------------------------------------------
	if (m_doc.HasData())
	{
		const double	dMs	= watch.TimeInMicro().ToDouble() / 1000.0;
		const double	dPer	= dMs / static_cast<double>(std::max<int64_t>(1, End() - Start()));
		m_dDrawMsPerSample	= (m_dDrawMsPerSample * m_nDrawCount + dPer) / (m_nDrawCount + 1);
		++m_nDrawCount;
		CallAfter([this, dMs] { SetStatus(STATUS_DRAW_TIME, wxString::FromUTF8("描画 ") + wxString::Format("%.1f ms", dMs)); });
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CGraphView::SetStatus
// [機能]	親のフレームのステータスバーの欄に文字を出す
// [引数]	nField	: 欄の番号(STATUS_～)
//			str		: 文字
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CGraphView::SetStatus(int nField, const wxString& str)
{
	wxFrame*	pFrame	= wxDynamicCast(wxGetTopLevelParent(this), wxFrame);
	if (pFrame && pFrame->GetStatusBar())
	{
		pFrame->SetStatusText(str, nField);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CGraphView::ShowMessage
// [機能]	ステータスバーのメッセージ欄に出し、RestoreMessage で元の文字に戻せるようにする
// [引数]	str	: 文字
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CGraphView::ShowMessage(const wxString& str)
{
	wxFrame*	pFrame	= wxDynamicCast(wxGetTopLevelParent(this), wxFrame);
	if (!pFrame || !pFrame->GetStatusBar())
	{
		return;
	}
	const wxString	strNow	= pFrame->GetStatusBar()->GetStatusText(STATUS_MESSAGE);
	if (!m_bMessage || strNow != m_strMessage)		// ほかから書かれた文字を、戻す先にする
	{
		m_strMessageOld = strNow;
	}
	m_bMessage		= true;
	m_strMessage	= str;
	pFrame->SetStatusText(str, STATUS_MESSAGE);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CGraphView::RestoreMessage
// [機能]	メッセージ欄を、出す前の文字に戻す
// [引数]	なし
// [戻値]	なし
// [備考]	ほかから書き換えられていれば戻さない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CGraphView::RestoreMessage()
{
	wxFrame*	pFrame	= wxDynamicCast(wxGetTopLevelParent(this), wxFrame);
	if (m_bMessage && pFrame && pFrame->GetStatusBar()
		&& pFrame->GetStatusBar()->GetStatusText(STATUS_MESSAGE) == m_strMessage)
	{
		pFrame->SetStatusText(m_strMessageOld, STATUS_MESSAGE);
	}
	m_bMessage = false;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CGraphView::SendToParent
// [機能]	親へイベント(wxEVT_MENU)を送る
// [引数]	nId	: イベントの ID(ID_GRAPH_～)
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CGraphView::SendToParent(int nId)
{
	wxCommandEvent	event(wxEVT_MENU, nId);
	event.SetEventObject(this);
	ProcessWindowEvent(event);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CGraphView::OnSize
// [機能]	大きさが変わったら描き直す
// [引数]	event	: 大きさのイベント
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CGraphView::OnSize(wxSizeEvent& event)
{
	m_dDrawMsPerSample	= 0.0;		// 旧版と同じく、大きさが変われば描画時間を測り直す
	m_nDrawCount		= 0;
	Refresh(false);
	event.Skip();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CGraphView::OnDpiChanged
// [機能]	DPI が変わったら曲線を描き直す
// [引数]	event	: DPI のイベント
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CGraphView::OnDpiChanged(wxDPIChangedEvent& event)
{
	m_bDirty = true;
	Refresh(false);
	event.Skip();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CGraphView::UpdateScrollbar
// [機能]	表示範囲に合わせて、横のスクロールバーを設定する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CGraphView::UpdateScrollbar()
{
	const int64_t	nLast	= m_doc.GetLast();
	const int64_t	nWidth	= End() - Start();
	// 全体を表示中は隠す---------------------------------------------------------------------------
	if (!m_doc.HasData() || nWidth >= nLast)
	{
		m_nScrollUnit = 1;
		SetScrollbar(wxHORIZONTAL, 0, 0, 0);	// 旧版と同じく、全体を表示中は隠す
		return;
	}
	// 目盛の数が上限を超えないように、1目盛のサンプル数を決める------------------------------------
	m_nScrollUnit = (nLast + SCROLL_MAX - 1) / SCROLL_MAX;
	const int	nRange	= static_cast<int>(nLast / m_nScrollUnit);
	const int	nThumb	= std::clamp(static_cast<int>(nWidth / m_nScrollUnit), 1, std::max(1, nRange - 1));
	// 末尾が端数になる分は、右端の目盛にする
	const int	nPos	= (End() >= nLast) ? nRange - nThumb
		: static_cast<int>(std::min<int64_t>(Start() / m_nScrollUnit, nRange - nThumb));
	SetScrollbar(wxHORIZONTAL, nPos, nThumb, nRange);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CGraphView::ScrollTo
// [機能]	この面を操作中にして、表示の開始位置を変える
// [引数]	nStart		: 開始位置(データ番号)
//			bRemember	: true:「前の表示」に残す
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CGraphView::ScrollTo(int64_t nStart, bool bRemember)
{
	Activate(false);
	const uint64_t	nRevision	= m_doc.GetRevision(m_nGraph);
	m_doc.ScrollTo(nStart, bRemember);
	if (m_doc.GetRevision(m_nGraph) != nRevision)
	{
		Update();		// ドラッグや押し続けの間も描き直す
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CGraphView::OnScroll
// [機能]	スクロールバーの操作で表示を移動する
// [引数]	event	: スクロールのイベント
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CGraphView::OnScroll(wxScrollWinEvent& event)
{
	Activate(true);
	if (event.GetOrientation() != wxHORIZONTAL || !m_doc.HasData())
	{
		event.Skip();
		return;
	}
	CloseBalloon();
	const wxEventType	type	= event.GetEventType();
	const int64_t		nStart	= Start();
	const int64_t		nPage	= std::max<int64_t>(1, (End() - nStart) / PAGE_DIV);
	// つまみのドラッグ-----------------------------------------------------------------------------
	if (type == wxEVT_SCROLLWIN_THUMBTRACK || type == wxEVT_SCROLLWIN_THUMBRELEASE)
	{
		const int	nPos	= event.GetPosition();
		const bool	bAtEnd	= nPos >= GetScrollRange(wxHORIZONTAL) - GetScrollThumb(wxHORIZONTAL);
		// 「前の表示」はドラッグを始める前の範囲にする
		ScrollTo(bAtEnd ? m_doc.GetLast() : nPos * m_nScrollUnit, !m_bTracking);
		m_bTracking = type == wxEVT_SCROLLWIN_THUMBTRACK;
		return;
	}
	// 端、1件、1ページの移動-----------------------------------------------------------------------
	m_bTracking = false;
	if (type == wxEVT_SCROLLWIN_LINEUP)				ScrollTo(nStart - 1);
	else if (type == wxEVT_SCROLLWIN_LINEDOWN)		ScrollTo(nStart + 1);
	else if (type == wxEVT_SCROLLWIN_PAGEUP)		ScrollTo(nStart - nPage);
	else if (type == wxEVT_SCROLLWIN_PAGEDOWN)		ScrollTo(nStart + nPage);
	else if (type == wxEVT_SCROLLWIN_TOP)			ScrollTo(0);
	else if (type == wxEVT_SCROLLWIN_BOTTOM)		ScrollTo(m_doc.GetLast());
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CGraphView::OnWheel
// [機能]	ホイールで表示を移動する。Ctrl を押していれば表示範囲の分を移動する
// [引数]	event	: ホイールのイベント
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CGraphView::OnWheel(wxMouseEvent& event)
{
	Activate(true);
	if (!m_doc.HasData() || event.GetWheelAxis() != wxMOUSE_WHEEL_VERTICAL || event.GetWheelDelta() == 0
		|| m_eDrag != DRAG_NONE)
	{
		event.Skip();
		return;
	}
	CloseBalloon();
	// 1回分の移動量と向き--------------------------------------------------------------------------
	const int64_t	nWidth	= End() - Start();
	const int64_t	nPage	= std::max<int64_t>(1, event.ControlDown() ? nWidth : nWidth / WHEEL_DIV);
	const int64_t	nTurn	= -static_cast<int64_t>(event.GetWheelRotation());
	// 向き、Ctrl、データが変わったら、ためた端数は捨てる
	if (event.ControlDown() != m_bWheelCtrl || m_doc.GetDataSerial() != m_nWheelSerial
		|| (nTurn > 0 && m_nWheelRest < 0) || (nTurn < 0 && m_nWheelRest > 0))
	{
		m_nWheelRest	= 0;
		m_bWheelCtrl	= event.ControlDown();
		m_nWheelSerial	= m_doc.GetDataSerial();
	}
	// 端数をためて、移動する-----------------------------------------------------------------------
	// 1回分に満たない回転は、サンプル数の端数としてためる
	m_nWheelRest += nTurn * nPage;
	const int64_t	nMove	= m_nWheelRest / event.GetWheelDelta();
	m_nWheelRest %= event.GetWheelDelta();
	if (nMove != 0)
	{
		ScrollTo(Start() + nMove);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CGraphView::OnKeyDown
// [機能]	キーで表示の移動、ドラッグの取消、読み取り線の操作をする
// [引数]	event	: キーのイベント
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CGraphView::OnKeyDown(wxKeyEvent& event)
{
	Activate(false);
	const int	nKey	= event.GetKeyCode();
	// Esc はドラッグの取消-------------------------------------------------------------------------
	if (nKey == WXK_ESCAPE && m_eDrag != DRAG_NONE)
	{
		CancelDrag(true);
		return;
	}
	if (nKey != WXK_SPACE && nKey != WXK_SHIFT && nKey != WXK_CONTROL)
	{
		CloseBalloon();
	}
	// Shift、Ctrl はカーソルの形を変える-----------------------------------------------------------
	if (nKey == WXK_SHIFT || nKey == WXK_CONTROL)
	{
		UpdateCursorShape(true);
	}
	if (!m_doc.HasData() || event.AltDown() || m_eDrag != DRAG_NONE)
	{
		event.Skip();
		return;
	}
	if (OnLineKey(event))
	{
		return;
	}
	// 表示の移動-----------------------------------------------------------------------------------
	const int64_t	nStart	= Start();
	const int64_t	nPage	= (End() - nStart) / PAGE_DIV;
	const bool		bShift	= event.ShiftDown();
	switch (nKey)
	{
	case WXK_LEFT:		ScrollTo(nStart - (bShift ? nPage : 1));				break;
	case WXK_RIGHT:		ScrollTo(nStart + (bShift ? nPage : 1));				break;
	// PageUp が先へ、PageDown が前へ(旧版の割当)
	case WXK_PAGEUP:	ScrollTo(nStart + (bShift ? nPage : KEY_PAGE_STEP));	break;
	case WXK_PAGEDOWN:	ScrollTo(nStart - (bShift ? nPage : KEY_PAGE_STEP));	break;
	case WXK_HOME:		ScrollTo(0);											break;
	case WXK_END:		ScrollTo(m_doc.GetLast());								break;
	default:			event.Skip();											break;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CGraphView::OnLineKey
// [機能]	マウスが線の上にあるときの、左右キー、Space、PageUp/Down の操作をする
// [引数]	event	: キーのイベント
// [戻値]	true:処理した、false:表示の移動に使う
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CGraphView::OnLineKey(wxKeyEvent& event)
{
	const int	nKey	= event.GetKeyCode();
	if ((nKey != WXK_LEFT && nKey != WXK_RIGHT && nKey != WXK_SPACE && nKey != WXK_PAGEUP && nKey != WXK_PAGEDOWN)
		|| !m_bMouseIn)
	{
		return false;
	}
	const int64_t	nLine	= HitLine(m_ptMouse, false);
	if (nLine < 0)
	{
		return false;
	}
	if (nKey == WXK_PAGEUP || nKey == WXK_PAGEDOWN)		// 旧版と同じく、線の上では何もしない
	{
		return true;
	}
	CHsReadLine&	lines	= m_doc.GetLines();
	// Space は値の吹き出しを出す-------------------------------------------------------------------
	if (nKey == WXK_SPACE)
	{
		ShowBalloon(m_ptMouse, lines.GetAt(nLine), false);
		return true;
	}
	// 左右キーは線を動かす-------------------------------------------------------------------------
	const int64_t	nStep	= event.ShiftDown() ? LINE_STEP_SHIFT : 1;
	if (lines.Move(nLine, nKey == WXK_LEFT ? -nStep : nStep, m_doc.GetData().GetSteps()))
	{
		const int64_t	nPos	= lines.GetAt(nLine);
		Refresh(false);
		NotifyLinesDone();
		ShowLineValues(nPos);
		// マウスも線に合わせて動かす。表示範囲の外へは動かさない
		if (nPos >= Start() && nPos <= End())
		{
			m_ptMouse.x = LineX(nPos);
			const double	dScale	= GetContentScaleFactor();
			HsUi().WarpPointer(*this, wxPoint(static_cast<int>(std::lround(m_ptMouse.x / dScale)),
				static_cast<int>(std::lround(m_ptMouse.y / dScale))));
		}
	}
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CGraphView::ToPixel
// [機能]	ウィンドウ座標をビットマップの画素にする
// [引数]	x	: ウィンドウ座標
// [戻値]	画素
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CGraphView::ToPixel(int x) const
{
	return static_cast<int>(std::lround(x * GetContentScaleFactor()));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CGraphView::LineX
// [機能]	データ番号の位置の X 座標を返す
// [引数]	nPos	: データ番号
// [戻値]	X 座標(ビットマップの画素)
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CGraphView::LineX(int64_t nPos) const
{
	return static_cast<int>(std::lround(m_layout.map.ToX(nPos)));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CGraphView::HitLine
// [機能]	pt の近くの読み取り線を探す
// [引数]	pt			: 位置(ビットマップの画素)
//			bFromLast	: true:末尾の線を優先する
// [戻値]	線の番号。なければ -1
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int64_t CGraphView::HitLine(const wxPoint& pt, bool bFromLast)
{
	EnsureBitmap();
	const wxRect&	rc	= m_layout.rcPlot;
	if (m_layout.map.nWidth <= 0 || pt.y < rc.y || pt.y >= rc.y + rc.height - 1)
	{
		return -1;
	}
	// 表示範囲の中の線のうち、距離が LINE_HIT 以内の最初の線---------------------------------------
	const CHsReadLine&	lines	= m_doc.GetLines();
	const int			nHit	= FromDIP(LINE_HIT);
	const int64_t		nCount	= lines.GetSize();
	for (int64_t n = 0; n < nCount; ++n)
	{
		const int64_t	i		= bFromLast ? nCount - 1 - n : n;
		const int64_t	nPos	= lines.GetAt(i);
		if (nPos < Start() || nPos > End())
		{
			continue;
		}
		const int	dx	= pt.x - LineX(nPos);
		if (dx >= -nHit && dx < nHit)
		{
			return i;
		}
	}
	return -1;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CGraphView::NotifyLinesDone
// [機能]	線の操作が終わったことを、文書と親へ知らせる
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CGraphView::NotifyLinesDone()
{
	m_doc.NotifyLines();
	SendToParent(ID_GRAPH_LINES_DONE);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CGraphView::AddLineAtCenter
// [機能]	表示範囲の中央に読み取り線を加える
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CGraphView::AddLineAtCenter()
{
	if (m_doc.HasData())
	{
		CloseBalloon();
		m_doc.GetLines().AddCenter(Start(), End());
		NotifyLinesDone();
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CGraphView::DeleteLinesAt
// [機能]	pt の近くの読み取り線を全部消す
// [引数]	pt	: 位置(ビットマップの画素)
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CGraphView::DeleteLinesAt(const wxPoint& pt)
{
	bool	bDeleted	= false;
	for (int64_t i = HitLine(pt, true); i >= 0; i = HitLine(pt, true))
	{
		m_doc.GetLines().RemoveAt(i);
		bDeleted = true;
	}
	if (bDeleted)
	{
		NotifyLinesDone();
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CGraphView::DeleteLinesAtCursor
// [機能]	マウスの位置の読み取り線を消す。マウスが外か、ドラッグ中は何もしない
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CGraphView::DeleteLinesAtCursor()
{
	if (m_bMouseIn && m_eDrag == DRAG_NONE)
	{
		DeleteLinesAt(m_ptMouse);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CGraphView::DeleteLinesAtContext
// [機能]	最後に右クリックした位置の読み取り線を消す
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CGraphView::DeleteLinesAtContext()
{
	DeleteLinesAt(m_ptContext);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CGraphView::DeleteAllLines
// [機能]	確認の上で、全ての読み取り線を消す
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CGraphView::DeleteAllLines()
{
	if (m_doc.GetLines().GetSize() == 0)
	{
		return;
	}
	// Shift を押していれば確認しない
	if (!HsUi().IsShiftDown() && !HsUi().Confirm(this, wxString::FromUTF8("全ての読み取り線を削除しますか？")))
	{
		return;
	}
	m_doc.GetLines().RemoveAll();
	NotifyLinesDone();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CGraphView::JumpLine
// [機能]	表示範囲の先か前にある読み取り線へ移る
// [引数]	bNext	: true:先の線、false:前の線
//			eType	: 移った線を表示範囲のどこに置くか
//			nOffset	: eType に応じた位置の指定値
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CGraphView::JumpLine(bool bNext, EHsJumpType eType, int64_t nOffset)
{
	if (!m_doc.HasData())
	{
		return;
	}
	CloseBalloon();
	// 移る線を決める-------------------------------------------------------------------------------
	const CHsReadLine&	lines	= m_doc.GetLines();
	const int64_t		nStart	= Start();
	const int64_t		nEnd	= End();
	// 続けて押したときは、最後に移った線の隣へ進む。旧版は表示の位置だけで探すので、データの端で表示が止まると、
	// 先に線が残っていても同じ線を選び続けて進まなかった
	const int64_t	nLast	= eType == m_eJumpType && nOffset == m_nJumpOffset ? GetJumpedLine() : -1;
	int64_t			nLine	= -1;
	if (nLast >= 0)
	{
		nLine = bNext ? nLast + 1 : nLast - 1;
		if (nLine >= lines.GetSize())
		{
			nLine = -1;
		}
	}
	else
	{
		nLine = bNext ? lines.FindNext(nStart, nEnd, eType, nOffset) : lines.FindPrev(nStart, nEnd, eType, nOffset);
	}
	// 線がなければ知らせる-------------------------------------------------------------------------
	if (nLine < 0)
	{
		ShowMessage(wxString::FromUTF8(bNext ? "この先に読み取り線はありません" : "この前に読み取り線はありません"));
		return;
	}
	// 移動して、移った線を覚える-------------------------------------------------------------------
	const int64_t	nPos	= lines.GetAt(nLine);
	ScrollTo(CHsReadLine::CalcDispStart(nPos, nStart, nEnd, m_doc.GetData().GetSteps(), eType, nOffset));
	m_nJumpPos		= nPos;
	m_nJumpRevision	= m_doc.GetRevision(m_nGraph);
	m_eJumpType		= eType;
	m_nJumpOffset	= nOffset;
	ShowLineValues(nPos);		// 表示が動かないときも、どの線に移ったか分かるようにする
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CGraphView::GetJumpedLine
// [機能]	JumpLine で最後に移った線の番号を返す
// [引数]	なし
// [戻値]	線の番号。表示範囲や設定を変えるか、線を消すか動かした後は -1
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int64_t CGraphView::GetJumpedLine() const
{
	if (m_nJumpPos < 0 || m_nJumpRevision != m_doc.GetRevision(m_nGraph))
	{
		return -1;
	}
	const CHsReadLine&	lines	= m_doc.GetLines();
	for (int64_t i = 0; i < lines.GetSize(); ++i)
	{
		if (lines.GetAt(i) == m_nJumpPos)
		{
			return i;
		}
	}
	return -1;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CGraphView::PositionText
// [機能]	位置を「日時  時刻 単位[番号]」の文字にする
// [引数]	nPos	: データ番号
// [戻値]	文字列
// [備考]	P波の到着にそろえた列は、到着からの秒だけ(線ごとに記録時刻と番号が違う)
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxString CGraphView::PositionText(int64_t nPos) const
{
	const HsSeismicOverlay*	pOverlay	= m_doc.GetSeismicOverlay(m_nGraph);
	if (pOverlay && pOverlay->bAligned)
	{
		return wxString::Format(U("P波の到着から %s  "), HsAlignedText(m_doc.GetData(), nPos, pOverlay->dRefPos));
	}
	return HsPositionText(m_doc.GetData(), nPos, &m_settings.m_dateStyle);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CGraphView::ValueText
// [機能]	画面の位置に描いている、系列の値の文字にする
// [引数]	series	: 系列の設定
//			nPos	: 画面の位置
// [戻値]	文字列。そろえるためにずらした先がデータの外なら、無効値の文字
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxString CGraphView::ValueText(const CHsLineChartCfg& series, int64_t nPos) const
{
	const CHsDataMF&	data	= m_doc.GetData();
	const int64_t		nData	= nPos + series.m_nShift;
	if (series.m_nShift != 0 && (nData < 0 || nData >= data.GetSteps()))
	{
		return wxString::FromUTF8(INVALID_TEXT);
	}
	return ToWx(HsFormatData(data, series.m_nChannel, nData, m_doc.IsDelayEnabled(), INVALID_TEXT));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CGraphView::ShowLineValues
// [機能]	線の位置の時刻と、表示中の系列の値をステータスバーに出す
// [引数]	nPos	: データ番号
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CGraphView::ShowLineValues(int64_t nPos)
{
	const CHsDataMF&			data	= m_doc.GetData();
	const CHsLineChartCfgArray&	cfg		= Cfg();
	wxString					str		= PositionText(nPos);
	for (int i = 1; i < cfg.GetSize(); ++i)
	{
		const int	nCh	= cfg[i].m_nChannel;
		if (cfg[i].m_bDisp && nCh >= 0 && nCh < data.GetChannels())
		{
			str += ToWx(data.GetChannel(nCh).GetDataName()) + "=" + ValueText(cfg[i], nPos) + " ";
		}
	}
	ShowMessage(str);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CGraphView::ShowBalloon
// [機能]	データ番号、時刻、各系列の値の吹き出しを出す
// [引数]	pt				: 出す位置(ビットマップの画素)
//			nPos			: データ番号
//			bCloseOnLeftUp	: true:左ボタンを離すと閉じる
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CGraphView::ShowBalloon(const wxPoint& pt, int64_t nPos, bool bCloseOnLeftUp)
{
	const CHsDataMF&			data	= m_doc.GetData();
	const CHsLineChartCfgArray&	cfg		= Cfg();
	// データ番号と開始からの時間-------------------------------------------------------------------
	m_astrBalloon.clear();
	const HsSeismicOverlay*	pOverlay	= m_doc.GetSeismicOverlay(m_nGraph);
	if (pOverlay && pOverlay->bAligned)
	{
		// 線ごとに記録時刻と番号が違うので、P波の到着からの秒だけを出す
		m_astrBalloon.Add(wxString::Format(U("P波の到着から %s"), HsAlignedText(data, nPos, pOverlay->dRefPos)));
	}
	else
	{
		m_astrBalloon.Add(wxString::Format("Data Index = %lld", static_cast<long long>(nPos)));
		m_astrBalloon.Add(HsTimeText(data, nPos) + " " + ToWx(data.GetTimeUnit(HS_TIME_MODE_DEFAULT)) + " from Start");

		// 開始日時が正しければ、日時も出す---------------------------------------------------------
		const CHsString	strDate	= HsFormatDateTime(data, nPos, m_settings.m_dateStyle);
		if (!strDate.IsEmpty())
		{
			m_astrBalloon.Add(ToWx(strDate));
		}
	}
	// 系列ごとの値---------------------------------------------------------------------------------
	for (int i = 1; i < cfg.GetSize(); ++i)
	{
		const int	nCh	= cfg[i].m_nChannel;
		if (!cfg[i].m_bDisp || nCh < 0 || nCh >= data.GetChannels())
		{
			continue;
		}
		const CHsScaleData&	channel	= data.GetChannel(nCh);
		const wxString		strName	= ToWx(channel.GetDataName());
		const wxString		strTag	= ToWx(channel.GetTagName());
		wxString			str;
		switch (cfg.m_nLegendMode)
		{
		case 1:		str = strName + "(" + strTag + ")";		break;
		case 2:		str = strTag;							break;
		case 3:		str = strTag + "(" + strName + ")";		break;
		default:	str = strName;							break;
		}
		m_astrBalloon.Add(str + " = " + ValueText(cfg[i], nPos) + ToWx(channel.GetUnit()));
	}
	// 画面に出ているときは、吹き出しの窓を出す-----------------------------------------------------
	m_ptBalloon			= pt;
	m_bBalloonOnLeftUp	= bCloseOnLeftUp;
	if (!IsShownOnScreen())
	{
		return;
	}
	if (!m_pBalloon)
	{
		m_pBalloon = new CBalloonTip(this);
		for (const wxEventTypeTag<wxMouseEvent>& type : { wxEVT_MOTION, wxEVT_LEFT_DOWN, wxEVT_LEFT_UP,
			wxEVT_MIDDLE_DOWN, wxEVT_RIGHT_DOWN, wxEVT_RIGHT_UP })
		{
			m_pBalloon->Bind(type, &CGraphView::OnBalloonMouse, this);
		}
	}
	const double	dScale	= GetContentScaleFactor();
	m_pBalloon->Popup(m_astrBalloon, ClientToScreen(wxPoint(static_cast<int>(std::lround(pt.x / dScale)),
		static_cast<int>(std::lround(pt.y / dScale)))));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CGraphView::GetBalloonWindow
// [機能]	吹き出しの窓を返す
// [引数]	なし
// [戻値]	窓。出したことがなければ nullptr
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxWindow* CGraphView::GetBalloonWindow() const
{
	return m_pBalloon;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CGraphView::IsFarFromBalloon
// [機能]	pt が、吹き出しを出した位置から BALLOON_MOVE より動いたかを調べる
// [引数]	pt	: 位置(ビットマップの画素)
// [戻値]	true:動いた
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CGraphView::IsFarFromBalloon(const wxPoint& pt) const
{
	const int	nMove	= FromDIP(BALLOON_MOVE);
	return std::abs(pt.x - m_ptBalloon.x) > nMove || std::abs(pt.y - m_ptBalloon.y) > nMove;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CGraphView::OnBalloonMouse
// [機能]	吹き出しの上の操作。旧版と同じく、ボタン操作と、少しを超える移動で閉じる
// [引数]	event	: マウスのイベント
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CGraphView::OnBalloonMouse(wxMouseEvent& event)
{
	event.Skip();
	if (event.GetEventType() == wxEVT_MOTION)
	{
		const wxPoint	pt	= ScreenToClient(m_pBalloon->ClientToScreen(event.GetPosition()));
		if (!IsFarFromBalloon(wxPoint(ToPixel(pt.x), ToPixel(pt.y))))
		{
			return;
		}
	}
	CloseBalloon();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CGraphView::OnKillFocus
// [機能]	フォーカスを失ったら吹き出しを閉じる。左ボタンを押している間の吹き出しは残す
// [引数]	event	: フォーカスのイベント
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CGraphView::OnKillFocus(wxFocusEvent& event)
{
	event.Skip();
	if (!m_bBalloonOnLeftUp)
	{
		CloseBalloon();
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CGraphView::CloseBalloon
// [機能]	吹き出しを閉じる
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CGraphView::CloseBalloon()
{
	if (!m_astrBalloon.empty())
	{
		m_astrBalloon.clear();
		if (m_pBalloon)
		{
			m_pBalloon->Hide();
		}
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CGraphView::OnLeftDown
// [機能]	左ボタンで、拡大の範囲指定、線のドラッグ、値の吹き出しのどれかを始める
// [引数]	event	: マウスのイベント
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CGraphView::OnLeftDown(wxMouseEvent& event)
{
	Activate(false);
	SetFocus();
	CloseBalloon();
	const wxPoint	pt(ToPixel(event.GetX()), ToPixel(event.GetY()));
	m_ptMouse	= pt;
	m_bMouseIn	= true;
	if (!m_doc.HasData() || m_eDrag != DRAG_NONE)
	{
		return;
	}
	EnsureBitmap();
	const bool	bInGraph	= pt.y < m_layout.rcComment.y;
	// Shift か下部の帯なら、拡大の範囲指定---------------------------------------------------------
	if (event.ShiftDown() || !bInGraph)
	{
		m_eDrag			= DRAG_ZOOM;
		m_xDragStart	= pt.x;
		m_xDragNow		= pt.x;
		m_yDragStart	= pt.y;
		m_yDragNow		= pt.y;
		CaptureMouse();
		Refresh(false);
		return;
	}
	// 線の上なら、線のドラッグ---------------------------------------------------------------------
	const int64_t	nLine	= HitLine(pt, true);
	if (nLine >= 0)
	{
		m_eDrag			= DRAG_LINE;
		m_nDragLine		= nLine;
		m_nDragOrgPos	= m_doc.GetLines().GetAt(nLine);
		m_xDragOrgLine	= LineX(m_nDragOrgPos);
		m_xDragStart	= pt.x;
		CaptureMouse();
		SetCursor(wxCursor(wxCURSOR_SIZEWE));
		ShowLineValues(m_nDragOrgPos);
		return;
	}
	// それ以外は、値の吹き出し---------------------------------------------------------------------
	if (pt.x < m_layout.rcPlot.x)		// 印の上は、面を選ぶだけ
	{
		return;
	}
	CaptureMouse();		// 押している間だけ値を表示する
	ShowBalloon(pt, m_layout.map.ToPos(pt.x), true);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CGraphView::MoveDragLine
// [機能]	ドラッグ中の線を、マウスの移動量だけ動かす
// [引数]	x	: マウスの X 座標(ビットマップの画素)
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CGraphView::MoveDragLine(int x)
{
	if (m_nDragLine < 0 || m_nDragLine >= m_doc.GetLines().GetSize())
	{
		return;
	}
	const int	nLeft	= m_layout.map.nLeft;
	const int	xLine	= std::clamp(m_xDragOrgLine + x - m_xDragStart, nLeft, nLeft + std::max(m_layout.map.nWidth - 1, 0));
	const int64_t	nPos	= m_layout.map.ToPos(xLine);
	m_doc.GetLines().SetPosition(m_nDragLine, nPos);
	ShowLineValues(nPos);
	Refresh(false);
	SendToParent(ID_GRAPH_LINES_MOVING);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CGraphView::EndLineDrag
// [機能]	線のドラッグを終える
// [引数]	bCanceled	: true:取消(元の位置に戻す)
// [戻値]	なし
// [備考]	旧版と同じく、動かさなくても、取消でも、線の位置は画素の単位に丸まる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CGraphView::EndLineDrag(bool bCanceled)
{
	if (bCanceled)
	{
		m_xDragNow = m_xDragStart;
		MoveDragLine(m_xDragStart);
		m_doc.NotifyLines();
	}
	else
	{
		MoveDragLine(m_xDragNow);
		m_doc.GetLines().Sort();
		NotifyLinesDone();
	}
	m_nDragLine = -1;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CGraphView::OnLeftUp
// [機能]	左ボタンを離したら、ドラッグを確定する
// [引数]	event	: マウスのイベント
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CGraphView::OnLeftUp(wxMouseEvent& event)
{
	const wxPoint	pt(ToPixel(event.GetX()), ToPixel(event.GetY()));
	const EDrag		eDrag	= m_eDrag;
	m_eDrag = DRAG_NONE;
	if (HasCapture())
	{
		ReleaseMouse();
	}
	if (m_bBalloonOnLeftUp)
	{
		CloseBalloon();
	}
	// 線のドラッグの確定---------------------------------------------------------------------------
	if (eDrag == DRAG_LINE)
	{
		// 動かしていなければ、つかんだ線の位置を丸めるだけにする
		m_xDragNow = pt.x;
		EndLineDrag(false);
	}
	// 拡大の範囲の確定-----------------------------------------------------------------------------
	else if (eDrag == DRAG_ZOOM)
	{
		m_xDragNow = pt.x;
		const int64_t	nFrom	= m_layout.map.ToPos(std::min(m_xDragStart, m_xDragNow));
		const int64_t	nTo		= m_layout.map.ToPos(std::max(m_xDragStart, m_xDragNow));
		Refresh(false);
		if (nTo - nFrom >= MIN_SELECT)
		{
			Activate(false);
			m_doc.SetRange(nFrom, nTo);
		}
	}
	// ドラッグの間に外へ出て離したときは、出たときの通知がない
	if (!GetClientRect().Contains(event.GetPosition()))
	{
		m_bMouseIn = false;
		RestoreMessage();
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CGraphView::CancelDrag
// [機能]	ドラッグを取り消す
// [引数]	bKeepButton	: true:左ボタンを押したままの取消
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CGraphView::CancelDrag(bool bKeepButton)
{
	const EDrag	eDrag	= m_eDrag;
	m_eDrag = DRAG_NONE;
	if (HasCapture())
	{
		ReleaseMouse();
	}
	if (eDrag == DRAG_LINE)
	{
		EndLineDrag(true);
		// 旧版は、取消の後もボタンを離すまで値を表示する
		if (bKeepButton && m_bMouseIn && m_ptMouse.y < m_layout.rcComment.y)
		{
			ShowBalloon(m_ptMouse, m_layout.map.ToPos(m_ptMouse.x), true);
		}
	}
	Refresh(false);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CGraphView::OnRightDown
// [機能]	右ボタンで、ドラッグを取り消す
// [引数]	event	: マウスのイベント
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CGraphView::OnRightDown(wxMouseEvent& event)
{
	Activate(true);
	CloseBalloon();
	if (m_eDrag != DRAG_NONE)
	{
		m_bSkipRightUp = true;		// 取消に使った右クリックでは、メニューを出さない
		CancelDrag(true);
		return;
	}
	event.Skip();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CGraphView::OnRightUp
// [機能]	取消に使った右クリックでは、後の処理(メニュー)を止める
// [引数]	event	: マウスのイベント
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CGraphView::OnRightUp(wxMouseEvent& event)
{
	if (m_bSkipRightUp)
	{
		m_bSkipRightUp = false;
		return;
	}
	event.Skip();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CGraphView::OnCaptureLost
// [機能]	マウスの占有を失ったら、ドラッグを取り消す
// [引数]	event	: マウスの占有を失ったイベント
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CGraphView::OnCaptureLost(wxMouseCaptureLostEvent& WXUNUSED(event))
{
	const EDrag	eDrag	= m_eDrag;
	m_eDrag = DRAG_NONE;
	if (eDrag == DRAG_LINE)
	{
		EndLineDrag(true);
	}
	CloseBalloon();
	Refresh(false);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CGraphView::UpdateCursorShape
// [機能]	線の上なら、左右の矢印のカーソルにする
// [引数]	bModifier	: true:Shift か Ctrl を押している(標準のカーソルにする)
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CGraphView::UpdateCursorShape(bool bModifier)
{
	const bool	bOnLine	= !bModifier && m_bMouseIn && m_doc.HasData() && HitLine(m_ptMouse, true) >= 0;
	SetCursor(bOnLine ? wxCursor(wxCURSOR_SIZEWE) : wxNullCursor);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CGraphView::OnMotion
// [機能]	マウスの移動で、ドラッグの更新、カーソルの形、位置や値の表示をする
// [引数]	event	: マウスのイベント
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CGraphView::OnMotion(wxMouseEvent& event)
{
	event.Skip();
	const wxPoint	pt(ToPixel(event.GetX()), ToPixel(event.GetY()));
	const bool		bMoved	= pt != m_ptMouse;
	m_ptMouse	= pt;
	m_bMouseIn	= true;
	// 離れた吹き出しは閉じる-----------------------------------------------------------------------
	if (!m_bBalloonOnLeftUp && IsFarFromBalloon(pt))
	{
		CloseBalloon();
	}
	// ドラッグの更新-------------------------------------------------------------------------------
	if (m_eDrag == DRAG_ZOOM)
	{
		m_xDragNow = pt.x;
		m_yDragNow = pt.y;
		Refresh(false);
	}
	else if (m_eDrag == DRAG_LINE)
	{
		m_xDragNow = pt.x;
		if (bMoved)
		{
			MoveDragLine(pt.x);
		}
		return;
	}
	if (!m_doc.HasData())
	{
		return;
	}
	EnsureBitmap();
	if (m_layout.map.nWidth <= 0)
	{
		return;
	}
	// カーソルとステータスバー---------------------------------------------------------------------
	const bool	bModifier	= event.ShiftDown() || event.ControlDown();
	UpdateCursorShape(bModifier);
	// 線の上では線の値、それ以外は位置
	const int64_t	nLine	= bModifier ? -1 : HitLine(pt, true);
	if (nLine >= 0)
	{
		ShowLineValues(m_doc.GetLines().GetAt(nLine));
	}
	else
	{
		ShowMessage(PositionText(m_layout.map.ToPos(pt.x)));
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CGraphView::OnLeave
// [機能]	マウスが外へ出たら、メッセージ欄を戻し、吹き出しを閉じる
// [引数]	event	: マウスのイベント
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CGraphView::OnLeave(wxMouseEvent& event)
{
	if (m_eDrag == DRAG_NONE)
	{
		m_bMouseIn = false;
		RestoreMessage();
		// 吹き出しの上に移っただけなら閉じない
		wxPoint	pt;
		if (!m_bBalloonOnLeftUp && HsUi().GetMousePos(*this, pt) && IsFarFromBalloon(wxPoint(ToPixel(pt.x), ToPixel(pt.y))))
		{
			CloseBalloon();
		}
	}
	event.Skip();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CGraphView::OnContextMenu
// [機能]	ドラッグ中なら取り消し、そうでなければ右クリックメニューを出すように親へ知らせる
// [引数]	event	: コンテキストメニューのイベント
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CGraphView::OnContextMenu(wxContextMenuEvent& event)
{
	Activate(true);
	if (m_eDrag != DRAG_NONE)
	{
		CancelDrag(false);
		return;
	}
	CloseBalloon();
	// メニューの位置と、操作の対象の位置を覚える---------------------------------------------------
	m_ptPopup = wxDefaultPosition;
	if (event.GetPosition() == wxDefaultPosition)		// キーボードからの操作
	{
		m_ptContext	= m_ptMouse;
		m_ptPopup	= FromDIP(wxPoint(KEY_POPUP, KEY_POPUP));
	}
	else
	{
		const wxPoint	pt	= ScreenToClient(event.GetPosition());
		m_ptContext = wxPoint(ToPixel(pt.x), ToPixel(pt.y));
	}
	SendToParent(ID_GRAPH_POPUP);
}
