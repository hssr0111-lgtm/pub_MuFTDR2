//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	PrintPreview.cpp
//	目的		:	メインウィンドウの中に出す印刷プレビュー
//	作成		:	2026/12/24	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "PrintPreview.h"

#include <algorithm>
#include <cmath>

#include <wx/app.h>
#include <wx/button.h>
#include <wx/dcbuffer.h>
#include <wx/dcmemory.h>
#include <wx/frame.h>
#include <wx/menu.h>
#include <wx/settings.h>
#include <wx/sizer.h>
#include <wx/statusbr.h>
#include <wx/toolbar.h>
#include <wx/weakref.h>

#include "WxText.h"
#include "platform/HsPlatformGraph.h"

namespace
{
	constexpr int	MARGIN	= 8;		// 用紙の周りの余白(MFC の PREVIEW_MARGIN)

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Round
	// [機能]	四捨五入して整数にする
	// [引数]	d	: 値
	// [戻値]	整数
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int Round(double d)
	{
		return static_cast<int>(std::lround(d));
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsPreviewPanel::CHsPreviewPanel
// [機能]	ボタンと用紙を描く部分を作り、ページ数を調べてから、frame の通常の画面と入れ替える
// [引数]	frame		: 表示先のウィンドウ
//			pPreview	: プレビュー。破棄を引き受ける
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsPreviewPanel::CHsPreviewPanel(wxFrame& frame, wxPrintPreview* pPreview)
	: wxPanel(&frame, wxID_ANY)
	, m_frame(frame), m_pPreview(pPreview)
{
	m_pPreview->SetFrame(&frame);		// 「印刷」の画面の親
	SetFont(wxFont(wxFontInfo(9).FaceName(HsPlatformFontFace("MS UI Gothic"))));

	// 旧版(MFC)の上のボタン列
	m_pPrint	= NewButton(wxID_PREVIEW_PRINT, "印刷(&P)...");
	m_pNext		= NewButton(wxID_PREVIEW_NEXT, "次ﾍﾟｰｼﾞ(&N)");
	m_pPrev		= NewButton(wxID_PREVIEW_PREVIOUS, "前ﾍﾟｰｼﾞ(&V)");
	m_pTwo		= NewButton(ID_PAGES, "2 ﾍﾟｰｼﾞ(&T)");
	m_pZoomIn	= NewButton(wxID_PREVIEW_ZOOM_IN, "拡大(&I)");
	m_pZoomOut	= NewButton(wxID_PREVIEW_ZOOM_OUT, "縮小(&O)");
	wxButton*	pClose	= NewButton(wxID_PREVIEW_CLOSE, "閉じる(&C)");
	// ボタン列-------------------------------------------------------------------------------------
	const wxSize	gap	= ConvertDialogToPixels(wxSize(2, 2));
	wxBoxSizer*	pBar	= new wxBoxSizer(wxHORIZONTAL);
	for (wxButton* pButton : { m_pPrint, m_pNext, m_pPrev, m_pTwo, m_pZoomIn, m_pZoomOut, pClose })
	{
		pBar->Add(pButton, 0, wxLEFT, gap.x);
	}

	// 用紙を描く部分-------------------------------------------------------------------------------
	m_pCanvas = new wxWindow(this, wxID_ANY, wxDefaultPosition, wxDefaultSize,
		wxVSCROLL | wxHSCROLL | wxBORDER_SUNKEN | wxWANTS_CHARS);
	m_pCanvas->SetBackgroundStyle(wxBG_STYLE_PAINT);
	m_pCanvas->SetScrollbar(wxHORIZONTAL, 0, 0, 0);
	m_pCanvas->SetScrollbar(wxVERTICAL, 0, 0, 0);
	wxBoxSizer*	pSizer	= new wxBoxSizer(wxVERTICAL);
	pSizer->Add(pBar, 0, wxTOP | wxBOTTOM, gap.y);
	pSizer->Add(m_pCanvas, 1, wxEXPAND);
	SetSizer(pSizer);

	// ボタン、キー、描画のイベント-----------------------------------------------------------------
	m_pPrint->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { Print(); });
	m_pNext->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { TurnPage(1); });
	m_pPrev->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { TurnPage(-1); });
	m_pTwo->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { TogglePages(); });
	m_pZoomIn->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { SetZoom(static_cast<EZoom>(std::min(m_eZoom + 1, +ZOOM_IN))); });
	m_pZoomOut->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { SetZoom(static_cast<EZoom>(std::max(m_eZoom - 1, +ZOOM_OUT))); });
	pClose->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { ClosePreview(); });
	Bind(wxEVT_CHAR_HOOK, &CHsPreviewPanel::OnKey, this);
	m_pCanvas->Bind(wxEVT_PAINT, &CHsPreviewPanel::OnPaint, this);
	m_pCanvas->Bind(wxEVT_SIZE, [this](wxSizeEvent&)
	{
		UpdateScrollbars();
		m_pCanvas->Refresh(false);
	});
	// スクロールのイベント-------------------------------------------------------------------------
	for (const auto& tag : { wxEVT_SCROLLWIN_TOP, wxEVT_SCROLLWIN_BOTTOM, wxEVT_SCROLLWIN_LINEUP,
		wxEVT_SCROLLWIN_LINEDOWN, wxEVT_SCROLLWIN_PAGEUP, wxEVT_SCROLLWIN_PAGEDOWN, wxEVT_SCROLLWIN_THUMBTRACK,
		wxEVT_SCROLLWIN_THUMBRELEASE })
	{
		m_pCanvas->Bind(tag, &CHsPreviewPanel::OnScroll, this);
	}
	// 用紙のクリックで1段ずつ拡大し、最大の次は全体に戻る。虫眼鏡はまだ拡大できる用紙の上
	m_pCanvas->Bind(wxEVT_LEFT_DOWN, [this](wxMouseEvent& event)
	{
		m_pCanvas->SetFocus();
		const int	nSlot	= FindPaper(event.GetPosition());
		if (nSlot < 0)
		{
			return;
		}
		const SPaper		paper	= Paper(nSlot, m_eZoom);
		const wxPoint		pt		= event.GetPosition() - Origin() - paper.rect.GetPosition();
		SetZoom(m_eZoom == ZOOM_IN ? ZOOM_OUT : static_cast<EZoom>(m_eZoom + 1), nSlot,
			wxPoint2DDouble(pt.x / paper.dScale, pt.y / paper.dScale));
	});
	m_pCanvas->Bind(wxEVT_MOTION, [this](wxMouseEvent& event)
	{
		m_pCanvas->SetCursor(m_eZoom != ZOOM_IN && FindPaper(event.GetPosition()) >= 0
			? wxCursor(wxCURSOR_MAGNIFIER) : *wxSTANDARD_CURSOR);
	});

	// ページの範囲の取得---------------------------------------------------------------------------
	// ページ数は、用意をしてから分かる
	wxPrintout*	pPrintout	= m_pPreview->GetPrintout();
	{
		wxBitmap	bitmap(1, 1, 24);
		wxMemoryDC	dc(bitmap);
		pPrintout->SetDC(&dc);
		pPrintout->OnPreparePrinting();
		int	nFrom	= 1;
		int	nTo		= 1;
		pPrintout->GetPageInfo(&m_nMin, &m_nMax, &nFrom, &nTo);
		pPrintout->SetDC(nullptr);
	}
	// 画面の切替え---------------------------------------------------------------------------------
	m_nPage = m_nMin;

	HideFrame();
	UpdateView();
	m_pPrint->SetFocus();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsPreviewPanel::~CHsPreviewPanel
// [機能]	frame から外したままのメニューバーを破棄する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsPreviewPanel::~CHsPreviewPanel()
{
	if (!m_bRestored)		// 画面を開いたまま frame が破棄されるとき
	{
		delete m_pMenu;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsPreviewPanel::NewButton
// [機能]	旧版の大きさに合わせたボタンを作る
// [引数]	nId			: ボタンの番号
//			pszLabel	: 表示名(UTF-8)
// [戻値]	作ったボタン
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxButton* CHsPreviewPanel::NewButton(int nId, const char* pszLabel)
{
	wxButton*	pButton	= new wxButton(this, nId, U(pszLabel), wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
	const wxSize	size	= ConvertDialogToPixels(wxSize(46, 12));
	pButton->SetMinSize(wxSize(size.x, std::max(size.y, pButton->GetCharHeight() + FromDIP(6))));
	return pButton;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsPreviewPanel::HideFrame
// [機能]	frame のメニュー、ツールバー、通常の画面を隠し、この画面を出す
// [引数]	なし
// [戻値]	なし
// [備考]	元に戻すための情報を覚えておく
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsPreviewPanel::HideFrame()
{
	if (wxStatusBar* pStatus = m_frame.GetStatusBar())
	{
		m_strStatus = pStatus->GetStatusText(0);
	}
	// メニューとツールバー-------------------------------------------------------------------------
	m_pMenu = m_frame.GetMenuBar();
	m_frame.SetMenuBar(nullptr);
	if (wxToolBar* pToolBar = m_frame.GetToolBar())
	{
		m_bToolBar = pToolBar->IsShown();
		pToolBar->Show(false);
	}
	// 通常の子ウィンドウ---------------------------------------------------------------------------
	for (wxWindow* pChild : m_frame.GetChildren())
	{
		if (pChild != this && pChild->IsShown() && !pChild->IsTopLevel() && pChild != m_frame.GetStatusBar()
			&& pChild != m_frame.GetToolBar())
		{
			pChild->Show(false);
			m_hidden.Append(pChild);
		}
	}
	if (wxSizer* pSizer = m_frame.GetSizer())
	{
		pSizer->Add(this, 1, wxEXPAND);
	}
	m_frame.SendSizeEvent();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsPreviewPanel::RestoreFrame
// [機能]	この画面を隠し、frame を開く前の状態に戻す。戻すのは1回だけ
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsPreviewPanel::RestoreFrame()
{
	if (m_bRestored)
	{
		return;
	}
	m_bRestored = true;
	Show(false);
	if (wxSizer* pSizer = m_frame.GetSizer())
	{
		pSizer->Detach(this);
	}
	// 隠したもの、ツールバー、メニュー、ステータスバー---------------------------------------------
	for (wxWindow* pChild : m_hidden)
	{
		pChild->Show(true);
	}
	m_hidden.Clear();
	if (wxToolBar* pToolBar = m_frame.GetToolBar())
	{
		pToolBar->Show(m_bToolBar);
	}
	m_frame.SetMenuBar(m_pMenu);
	m_pMenu = nullptr;
	if (m_frame.GetStatusBar())
	{
		m_frame.SetStatusText(m_strStatus, 0);
	}
	m_frame.SendSizeEvent();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsPreviewPanel::ClosePreview
// [機能]	画面を元に戻し、この画面の破棄を予約する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsPreviewPanel::ClosePreview()
{
	if (m_bClosed)
	{
		return;
	}
	m_bClosed = true;
	RestoreFrame();
	// ボタンの処理の中なので、後で破棄する
	const wxWeakRef<CHsPreviewPanel>	self(this);
	wxTheApp->CallAfter([self]
	{
		if (self)
		{
			delete self.get();
		}
	});
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsPreviewPanel::Print
// [機能]	印刷の画面を出して印刷し、プレビューを閉じる
// [引数]	なし
// [戻値]	なし
// [備考]	旧版は、プレビューを閉じてから印刷の画面を出す。印刷が終わるまでは、開いている扱いにする
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsPreviewPanel::Print()
{
	RestoreFrame();
	m_pPreview->Print(true);
	ClosePreview();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsPreviewPanel::UsePageSetting
// [機能]	2ページ表示の設定を反映し、書き戻し先を覚える
// [引数]	nPages	: 1か2。変えると書き戻す。この画面より長く残ること
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsPreviewPanel::UsePageSetting(int& nPages)
{
	m_pnSetting	= &nPages;
	m_nPages	= nPages == 2 ? 2 : 1;
	UpdateView();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsPreviewPanel::TogglePages
// [機能]	1ページと2ページの表示を切り替える
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsPreviewPanel::TogglePages()
{
	m_nPages = 3 - m_nPages;
	if (m_pnSetting)
	{
		*m_pnSetting = m_nPages;
	}
	UpdateView();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsPreviewPanel::TurnPage
// [機能]	ページを送る。最初と最後のページは超えない
// [引数]	nDelta	: 送るページ数。負は戻る
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsPreviewPanel::TurnPage(int nDelta)
{
	m_nPage = std::clamp(m_nPage + nDelta, m_nMin, std::max(m_nMin, m_nMax));
	UpdateView();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsPreviewPanel::SetZoom
// [機能]	表示の倍率を変える。拡大するときは、指定の点を中央にする
// [引数]	eZoom	: 倍率
//			nSlot	: 画面の何枚目か
//			pt		: 用紙の左上からの位置(実寸)
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsPreviewPanel::SetZoom(EZoom eZoom, int nSlot, const wxPoint2DDouble& pt)
{
	if (eZoom == m_eZoom)
	{
		return;
	}
	// 表示するページと倍率-------------------------------------------------------------------------
	if (m_eZoom == ZOOM_OUT)		// 拡大は1ページ。クリックしたページにする
	{
		m_nPage = std::min(m_nPage + nSlot, std::max(m_nMin, m_nMax));
	}
	m_eZoom		= eZoom;
	m_scroll	= wxPoint();
	UpdateScrollbars();
	// 指定の点が中央になるスクロール位置-----------------------------------------------------------
	if (eZoom != ZOOM_OUT)
	{
		const SPaper	paper	= Paper(0, eZoom);
		const wxSize	client	= m_pCanvas->GetClientSize();
		m_scroll = wxPoint(paper.rect.x + Round(pt.m_x * paper.dScale) - client.x / 2,
			paper.rect.y + Round(pt.m_y * paper.dScale) - client.y / 2);
	}
	UpdateView();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsPreviewPanel::Paper
// [機能]	画面の nSlot 枚目の用紙の位置、印字できる範囲、比を求める
// [引数]	nSlot	: 画面の何枚目か(0 か 1)
//			eZoom	: 倍率
// [戻値]	用紙の位置。拡大のときはスクロールを含まない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsPreviewPanel::SPaper CHsPreviewPanel::Paper(int nSlot, EZoom eZoom) const
{
	// 用紙と画面の解像度から、画面の上の実寸を求める-----------------------------------------------
	wxPrintout*	pPrintout	= m_pPreview->GetPrintout();
	wxSize		sizePage, sizePpi;
	pPrintout->GetPageSizePixels(&sizePage.x, &sizePage.y);
	pPrintout->GetPPIPrinter(&sizePpi.x, &sizePpi.y);
	const wxRect	rcDevice	= pPrintout->GetPaperRectPixels();	// 原点は印字できる範囲の左上
	const wxSize	dpi			= GetDPI();
	const double	dKx			= static_cast<double>(dpi.x) / std::max(sizePpi.x, 1);
	const double	dKy			= static_cast<double>(dpi.y) / std::max(sizePpi.y, 1);
	const double	dW			= std::max(rcDevice.width * dKx, 1.0);	// 画面の上の実寸
	const double	dH			= std::max(rcDevice.height * dKy, 1.0);

	// 全体表示の比。MFC の CalcPageDisplaySize と同じ
	const int		nMargin		= FromDIP(MARGIN);
	wxSize			window		= m_pCanvas->GetClientSize();
	const int		nSecond		= (window.x - nMargin) / 2;
	const int		nShown		= eZoom == ZOOM_OUT ? m_nPages : 1;
	window.x = nShown == 2 ? (window.x - 3 * nMargin) / 2 : window.x - 2 * nMargin;
	window.y -= 2 * nMargin;
	const double	dFit		= std::max(std::min(window.x / dW, window.y / dH), 0.01);

	// 拡大は実寸、中間は全体との平均。画面より小さい紙は、全体より大きくする
	double	dScale	= dFit;
	if (eZoom == ZOOM_IN)
	{
		dScale = dFit < 1.0 ? 1.0 : 2.0 * dFit - 1.0;
	}
	else if (eZoom == ZOOM_MIDDLE)
	{
		dScale = dFit < 1.0 ? (dFit + 1.0) / 2.0 : (3.0 * dFit - 1.0) / 2.0;
	}

	// 用紙の位置-----------------------------------------------------------------------------------
	SPaper	paper;
	paper.dScale	= dScale;
	paper.rect		= wxRect(nMargin, nMargin, Round(dW * dScale) + 3, Round(dH * dScale) + 3);
	if (eZoom == ZOOM_OUT)
	{
		paper.rect.Offset((window.x - paper.rect.width) / 2 - 1, (window.y - paper.rect.height) / 2 - 1);
		if (nSlot == 1)
		{
			paper.rect.Offset(nSecond, 0);
		}
	}
	// 印字できる範囲は、枠の内側を基準にする
	paper.page = wxRect(paper.rect.x + 1 - Round(rcDevice.x * dKx * dScale),
		paper.rect.y + 1 - Round(rcDevice.y * dKy * dScale),
		std::max(Round(sizePage.x * dKx * dScale), 1), std::max(Round(sizePage.y * dKy * dScale), 1));
	return paper;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsPreviewPanel::Origin
// [機能]	画面の上の用紙の位置のずれ(スクロールと中央寄せ)を求める
// [引数]	なし
// [戻値]	ずれ(画素)。全体表示は 0
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxPoint CHsPreviewPanel::Origin() const
{
	if (m_eZoom == ZOOM_OUT)
	{
		return wxPoint();
	}
	const SPaper	paper	= Paper(0, m_eZoom);
	const wxSize	client	= m_pCanvas->GetClientSize();
	const wxSize	total	= paper.rect.GetSize() + wxSize(2 * FromDIP(MARGIN), 2 * FromDIP(MARGIN));
	return wxPoint(total.x < client.x ? (client.x - total.x) / 2 : -m_scroll.x,
		total.y < client.y ? (client.y - total.y) / 2 : -m_scroll.y);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsPreviewPanel::FindPaper
// [機能]	指定の点にある用紙を探す
// [引数]	pt	: 用紙を描く部分の座標
// [戻値]	画面の何枚目か。なければ -1
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CHsPreviewPanel::FindPaper(const wxPoint& pt) const
{
	for (int i = 0; i < GetShownPages(); ++i)
	{
		wxRect	rect	= Paper(i, m_eZoom).rect;
		rect.Offset(Origin());
		if (rect.Contains(pt))
		{
			return i;
		}
	}
	return -1;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsPreviewPanel::UpdateScrollbars
// [機能]	スクロール位置を範囲に収め、スクロールバーを設定する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsPreviewPanel::UpdateScrollbars()
{
	if (m_eZoom == ZOOM_OUT)
	{
		// 全体表示の縦のスクロールバーは、ページの番号
		m_pCanvas->SetScrollbar(wxHORIZONTAL, 0, 0, 0);
		if (m_nMax > m_nMin)
		{
			m_pCanvas->SetScrollbar(wxVERTICAL, m_nPage - m_nMin, 1, m_nMax - m_nMin + 1);
		}
		else
		{
			m_pCanvas->SetScrollbar(wxVERTICAL, 0, 0, 0);
		}
		return;
	}
	// 拡大中は、用紙の大きさに合わせる-------------------------------------------------------------
	const wxSize	total	= Paper(0, m_eZoom).rect.GetSize() + wxSize(2 * FromDIP(MARGIN), 2 * FromDIP(MARGIN));
	const wxSize	client	= m_pCanvas->GetClientSize();
	m_scroll.x = std::clamp(m_scroll.x, 0, std::max(total.x - client.x, 0));
	m_scroll.y = std::clamp(m_scroll.y, 0, std::max(total.y - client.y, 0));
	m_pCanvas->SetScrollbar(wxHORIZONTAL, m_scroll.x, client.x, total.x);
	m_pCanvas->SetScrollbar(wxVERTICAL, m_scroll.y, client.y, total.y);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsPreviewPanel::UpdateView
// [機能]	ボタン、スクロールバー、ステータスバーを合わせて描き直す
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsPreviewPanel::UpdateView()
{
	// ボタンの状態---------------------------------------------------------------------------------
	m_pNext->Enable(m_nPage + GetShownPages() - 1 < m_nMax);
	m_pPrev->Enable(m_nPage > m_nMin);
	m_pTwo->SetLabel(U(m_nPages == 1 ? "2 ﾍﾟｰｼﾞ(&T)" : "1 ﾍﾟｰｼﾞ(&T)"));
	m_pTwo->Enable(m_eZoom == ZOOM_OUT && (m_nMax > 1 || m_nPages > 1));
	m_pZoomIn->Enable(m_eZoom != ZOOM_IN);
	m_pZoomOut->Enable(m_eZoom != ZOOM_OUT);
	// 使えなくなったボタンに入力が残ると、キーが効かない
	const wxWindow*	pFocus	= wxWindow::FindFocus();
	if (pFocus && pFocus->GetParent() == this && !pFocus->IsEnabled())
	{
		m_pCanvas->SetFocus();
	}
	// スクロールバーとステータスバー---------------------------------------------------------------
	UpdateScrollbars();
	if (m_frame.GetStatusBar() && !m_bRestored)
	{
		m_frame.SetStatusText(GetShownPages() == 2 && m_nPage < m_nMax
			? wxString::Format(U("ﾍﾟｰｼﾞ %d-%d"), m_nPage, m_nPage + 1) : wxString::Format(U("ﾍﾟｰｼﾞ %d"), m_nPage), 0);
	}
	m_pCanvas->Refresh(false);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsPreviewPanel::Render
// [機能]	画面の大きさの画像に、印刷と同じ手順でページを描く
// [引数]	nPage	: ページ番号
//			size	: 画像の大きさ
// [戻値]	画像。作成に失敗すると無効な画像
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxBitmap CHsPreviewPanel::Render(int nPage, const wxSize& size)
{
	wxBitmap	bitmap(size, 24);
	if (!bitmap.IsOk())
	{
		return bitmap;
	}
	wxMemoryDC	dc(bitmap);
	dc.SetBackground(*wxWHITE_BRUSH);
	dc.Clear();
	wxPrintout*	pPrintout	= m_pPreview->GetPrintout();
	pPrintout->SetDC(&dc);
	pPrintout->OnBeginPrinting();
	if (pPrintout->OnBeginDocument(m_nMin, m_nMax))
	{
		pPrintout->OnPrintPage(nPage);
		pPrintout->OnEndDocument();
	}
	pPrintout->OnEndPrinting();
	pPrintout->SetDC(nullptr);
	return bitmap;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsPreviewPanel::OnPaint
// [機能]	背景と用紙を描く。ページの画像は、変わったときだけ描き直す
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsPreviewPanel::OnPaint(wxPaintEvent&)
{
	wxAutoBufferedPaintDC	dc(m_pCanvas);
	dc.SetBackground(wxBrush(wxSystemSettings::GetColour(wxSYS_COLOUR_APPWORKSPACE)));
	dc.Clear();
	if (m_bClosed || m_bRestored)
	{
		return;
	}
	dc.SetPen(*wxTRANSPARENT_PEN);
	const wxPoint	origin	= Origin();
	// 用紙を1枚ずつ--------------------------------------------------------------------------------
	for (int i = 0; i < GetShownPages(); ++i)
	{
		SPaper	paper	= Paper(i, m_eZoom);
		paper.rect.Offset(origin);
		paper.page.Offset(origin);
		// 影、外枠、白い紙
		dc.SetBrush(wxBrush(wxSystemSettings::GetColour(wxSYS_COLOUR_BTNSHADOW)));
		dc.DrawRectangle(paper.rect.x + 3, paper.rect.y + 3, paper.rect.width, paper.rect.height);
		dc.SetBrush(wxBrush(wxSystemSettings::GetColour(wxSYS_COLOUR_WINDOWFRAME)));
		dc.DrawRectangle(paper.rect);
		dc.SetBrush(*wxWHITE_BRUSH);
		dc.DrawRectangle(paper.rect.x + 1, paper.rect.y + 1, paper.rect.width - 3, paper.rect.height - 3);
		const int	nPage	= m_nPage + i;
		if (nPage > m_nMax)		// 2ページ表示の最後は、白紙を並べる
		{
			continue;
		}
		// ページの画像-----------------------------------------------------------------------------
		SCache&	cache	= m_aCache[i];
		if (cache.nPage != nPage || !cache.bitmap.IsOk() || cache.bitmap.GetSize() != paper.page.GetSize())
		{
			wxBusyCursor	cursor;
			cache.bitmap	= Render(nPage, paper.page.GetSize());
			cache.nPage		= nPage;
		}
		if (cache.bitmap.IsOk())
		{
			dc.DrawBitmap(cache.bitmap, paper.page.GetPosition());
		}
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsPreviewPanel::OnScroll
// [機能]	全体表示ではページを送り、拡大中は表示をずらす
// [引数]	event	: スクロールのイベント
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsPreviewPanel::OnScroll(wxScrollWinEvent& event)
{
	const wxEventType	type	= event.GetEventType();
	const bool			bVert	= event.GetOrientation() == wxVERTICAL;
	const int			nPos	= m_pCanvas->GetScrollPos(event.GetOrientation());
	const int			nRange	= m_pCanvas->GetScrollRange(event.GetOrientation());
	const bool			bPages	= m_eZoom == ZOOM_OUT;
	const wxSize		client	= m_pCanvas->GetClientSize();
	// 1ページ分と1行分の移動量---------------------------------------------------------------------
	const int			nPageBy	= bPages ? (m_nMax - m_nMin + 9) / 10 : (bVert ? client.y : client.x);
	const int			nLineBy	= bPages ? 1 : (bVert ? client.y : client.x) / 10;
	int					nNew	= nPos;
	// 操作ごとの新しい位置-------------------------------------------------------------------------
	if (type == wxEVT_SCROLLWIN_TOP)				nNew = 0;
	else if (type == wxEVT_SCROLLWIN_BOTTOM)		nNew = nRange;
	else if (type == wxEVT_SCROLLWIN_LINEUP)		nNew -= nLineBy;
	else if (type == wxEVT_SCROLLWIN_LINEDOWN)		nNew += nLineBy;
	else if (type == wxEVT_SCROLLWIN_PAGEUP)		nNew -= nPageBy;
	else if (type == wxEVT_SCROLLWIN_PAGEDOWN)		nNew += nPageBy;
	else											nNew = event.GetPosition();
	// 反映-----------------------------------------------------------------------------------------
	if (bPages)
	{
		if (bVert)
		{
			TurnPage(nNew + m_nMin - m_nPage);
		}
		return;
	}
	(bVert ? m_scroll.y : m_scroll.x) = nNew;
	UpdateScrollbars();
	m_pCanvas->Refresh(false);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsPreviewPanel::OnKey
// [機能]	PageUp、PageDown でページを送り、Esc で閉じる(MFC のプレビューのキー)
// [引数]	event	: キーのイベント。他のキーは次へ渡す
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsPreviewPanel::OnKey(wxKeyEvent& event)
{
	if (event.GetModifiers() == wxMOD_NONE)
	{
		switch (event.GetKeyCode())
		{
		case WXK_PAGEDOWN:
			if (m_pNext->IsEnabled())
			{
				TurnPage(1);
			}
			return;
		case WXK_PAGEUP:
			if (m_pPrev->IsEnabled())
			{
				TurnPage(-1);
			}
			return;
		case WXK_ESCAPE:
			ClosePreview();
			return;
		}
	}
	event.Skip();
}
