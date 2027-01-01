//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	SeismicView.cpp
//	目的		:	地震波形の画面
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "SeismicView.h"

#include <algorithm>
#include <cmath>

#include <wx/checkbox.h>
#include <wx/choice.h>
#include <wx/dcbuffer.h>
#include <wx/dcmemory.h>
#include <wx/filefn.h>
#include <wx/filename.h>
#include <wx/listctrl.h>
#include <wx/settings.h>
#include <wx/sizer.h>
#include <wx/splitter.h>
#include <wx/stattext.h>
#include <wx/utils.h>

#include "WxText.h"
#include "lib/HsMeas/HsDateTime.h"
#include "lib/base/HsNumText.h"

namespace
{
	constexpr int	LIST_WIDTH	= 300;		// 左の幅の既定 [DIP]
	constexpr int	PANE_MIN	= 150;		// 左右の幅の下限 [DIP]
	constexpr int	SITE_WIDTH	= 80;		// 地点名の欄の幅の下限 [DIP]。長い名前があれば広げる
	constexpr int	SITE_MARGIN	= 16;		// 地点名の欄の、文字の左右の余白 [DIP]

	// 条件の選択肢
	// 積分で除く周期の選択肢。先頭の2つは自動と気象庁の方法
	constexpr int		INTEG_METHODS	= 2;
	constexpr double	LOWCUT[]	= { 5.0, 10.0, 20.0, 50.0, 100.0 };
	constexpr double	SMOOTH[]	= { 0.4, 0.3, 0.2, 0.1, 0.0 };

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	一覧の列
	//-----------------------------------------------------------------------------------------------------------------
	enum EColumn
	{
		COL_CODE,
		COL_SITE,
		COL_DIST,
		COL_RATE,
		COL_KIND,
		COL_CLIP,
	};

	// 選択肢の中で dValue に一番近い番号
	template <size_t N>
	int Nearest(const double (&adValue)[N], double dValue)
	{
		int	nFound	= 0;
		for (int i = 1; i < static_cast<int>(N); ++i)
		{
			if (std::fabs(adValue[i] - dValue) < std::fabs(adValue[nFound] - dValue))
			{
				nFound = i;
			}
		}
		return nFound;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ErrorText
	// [機能]	計算の失敗の理由を、図の場所に出す文字にする
	// [引数]	eResult	: 計算の戻値
	// [戻値]	理由の文章
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	const char* ErrorText(EHsAnalResult eResult)
	{
		switch (eResult)
		{
		case EHsAnalResult::NoData:
			return "この範囲には、計算できるデータがありません。";
		case EHsAnalResult::OutOfRange:
			return "範囲が長すぎます。グラフの表示範囲を狭めて、\n範囲を「グラフの表示範囲」にしてください。";
		case EHsAnalResult::NoMemory:
			return "メモリが足りないため計算できません。";
		case EHsAnalResult::Canceled:
			return "計算を中止しました。";
		default:
			return "この条件では計算できません。";
		}
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsSeismicPrintout::DrawPage
// [機能]	地震波形の図を、縦横比を保ってページに収めて描く
// [引数]	dc			: 描画先
//			sizePage	: ページの大きさ(画素)
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsSeismicPrintout::DrawPage(wxDC& dc, int64_t, const wxSize& sizePage, const wxSize&)
{
	const double	dRate	= std::min(static_cast<double>(sizePage.x) / HS_SEISMIC_PAGE_WIDTH,
		static_cast<double>(sizePage.y) / HS_SEISMIC_PAGE_HEIGHT);
	const int		nWidth	= static_cast<int>(HS_SEISMIC_PAGE_WIDTH * dRate);
	const int		nHeight	= static_cast<int>(HS_SEISMIC_PAGE_HEIGHT * dRate);
	HsRenderPage(dc, wxPoint((sizePage.x - nWidth) / 2, (sizePage.y - nHeight) / 2), nWidth, nHeight, m_content);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSeismicFigureWindow::CSeismicFigureWindow
// [機能]	図のウィンドウを作る
// [引数]	pParent	: 親ウィンドウ
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CSeismicFigureWindow::CSeismicFigureWindow(wxWindow* pParent)
	: wxWindow(pParent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxFULL_REPAINT_ON_RESIZE)
{
	SetBackgroundStyle(wxBG_STYLE_PAINT);
	Bind(wxEVT_PAINT, &CSeismicFigureWindow::OnPaint, this);
	Bind(wxEVT_SIZE, [this](wxSizeEvent& event) { Refresh(false); event.Skip(); });
	Bind(wxEVT_DPI_CHANGED, [this](wxDPIChangedEvent& event) { m_bDirty = true; Refresh(false); event.Skip(); });
	Bind(wxEVT_LEFT_DOWN, &CSeismicFigureWindow::OnMouseDown, this);
	Bind(wxEVT_RIGHT_DOWN, &CSeismicFigureWindow::OnMouseDown, this);
	Bind(wxEVT_CONTEXT_MENU, &CSeismicFigureWindow::OnContextMenu, this);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSeismicFigureWindow::SetContent
// [機能]	表示する図か文字を変える
// [引数]	pContent	: 図。nullptr なら strMessage を表示する
//			strMessage	: 図がないときの文字
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSeismicFigureWindow::SetContent(const CSeismicContent* pContent, const wxString& strMessage)
{
	m_pContent		= pContent;
	m_strMessage	= strMessage;
	m_bDirty		= true;
	Refresh(false);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSeismicFigureWindow::EnsureBitmap
// [機能]	図のビットマップを最新にする。内容か大きさが変わったときだけ描き直す
// [引数]	なし
// [戻値]	なし
// [備考]	図は中央に置き、用紙の外は灰色にする
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSeismicFigureWindow::EnsureBitmap()
{
	const double	dScale	= GetContentScaleFactor();
	const wxSize	client	= GetClientSize();
	const wxSize	size(static_cast<int>(std::lround(client.x * dScale)), static_cast<int>(std::lround(client.y * dScale)));
	if (size.x <= 0 || size.y <= 0)
	{
		return;
	}
	if (!m_bDirty && m_bitmap.IsOk() && m_bitmap.GetWidth() == size.x && m_bitmap.GetHeight() == size.y)
	{
		return;
	}
	if (!m_bitmap.Create(size.x, size.y, 24))
	{
		return;
	}
	{
		wxMemoryDC	dc(m_bitmap);
		dc.SetBackground(wxBrush(m_pContent ? wxColour(128, 128, 128) : *wxWHITE));
		dc.Clear();
		if (m_pContent)
		{
			// 用紙の画素数を、縦横比を保って決める
			const double	dRate	= std::min(static_cast<double>(size.x) / HS_SEISMIC_PAGE_WIDTH,
				static_cast<double>(size.y) / HS_SEISMIC_PAGE_HEIGHT);
			const int		nWidth	= static_cast<int>(HS_SEISMIC_PAGE_WIDTH * dRate);
			const int		nHeight	= static_cast<int>(HS_SEISMIC_PAGE_HEIGHT * dRate);
			const wxPoint	origin((size.x - nWidth) / 2, (size.y - nHeight) / 2);	// 中央に置く
			dc.SetPen(*wxTRANSPARENT_PEN);
			dc.SetBrush(*wxWHITE_BRUSH);
			dc.DrawRectangle(origin.x, origin.y, nWidth, nHeight);
			HsRenderPage(dc, origin, nWidth, nHeight, *m_pContent);
		}
		else
		{
			dc.SetFont(GetFont());
			dc.SetTextForeground(*wxBLACK);
			dc.DrawLabel(m_strMessage, wxRect(size), wxALIGN_CENTRE);
		}
	}
	m_bitmap.SetScaleFactor(dScale);
	m_bDirty = false;
	++m_nRenderCount;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSeismicFigureWindow::OnPaint
// [機能]	図のビットマップを画面に描く
// [引数]	event	: 描画のイベント
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSeismicFigureWindow::OnPaint(wxPaintEvent& WXUNUSED(event))
{
	wxAutoBufferedPaintDC	dc(this);
	EnsureBitmap();
	if (m_bitmap.IsOk())
	{
		dc.DrawBitmap(m_bitmap, 0, 0);
	}
}

// 押されたら、この窓にフォーカスを移す
void CSeismicFigureWindow::OnMouseDown(wxMouseEvent& event)
{
	SetFocus();
	event.Skip();
}

// 右クリックメニューを出すように、親へ知らせる(ID_SEISMIC_POPUP)
void CSeismicFigureWindow::OnContextMenu(wxContextMenuEvent& WXUNUSED(event))
{
	wxCommandEvent	command(wxEVT_MENU, ID_SEISMIC_POPUP);
	command.SetEventObject(this);
	ProcessWindowEvent(command);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSeismicView::CSeismicView
// [機能]	条件、観測点の一覧、図を作る
// [引数]	pParent		: 親ウィンドウ
//			doc			: 表示する文書
//			settings	: アプリの設定。条件はここに覚える
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CSeismicView::CSeismicView(wxWindow* pParent, const CMuFTDRDoc& doc, CAppSettings& settings)
	: wxPanel(pParent)
	, m_doc(doc)
	, m_settings(settings)
{
	m_content.strFace	= wxSystemSettings::GetFont(wxSYS_DEFAULT_GUI_FONT).GetFaceName().utf8_str().data();
	m_pSplitter			= new wxSplitterWindow(this, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxSP_3DSASH | wxSP_LIVE_UPDATE);
	wxPanel*	pLeft	= new wxPanel(m_pSplitter);
	m_pFigure			= new CSeismicFigureWindow(m_pSplitter);
	// 条件=========================================================================================
	wxFlexGridSizer*	pGrid	= new wxFlexGridSizer(2, FromDIP(6), FromDIP(8));
	pGrid->AddGrowableCol(1);
	const auto			Choice	= [pLeft, pGrid](int nId, const char* pszLabel, const wxArrayString& astr)
	{
		pGrid->Add(new wxStaticText(pLeft, wxID_ANY, U(pszLabel)), 0, wxALIGN_CENTRE_VERTICAL);
		wxChoice*	pChoice	= new wxChoice(pLeft, nId, wxDefaultPosition, wxDefaultSize, astr);
		pGrid->Add(pChoice, 0, wxEXPAND);
		return pChoice;
	};
	wxArrayString	astr;
	astr.Add(U("自動（P波の前から）"));
	astr.Add(U("グラフの表示範囲"));
	astr.Add(U("全体"));
	m_pRange = Choice(ID_SEISMIC_RANGE, "範囲", astr);
	astr.Clear();
	astr.Add(U("自動"));
	astr.Add(U("気象庁の図に合わせる"));
	for (const double d : LOWCUT)
	{
		astr.Add(wxString::Format(U("%g 秒より長い"), d));
	}
	m_pLowCut = Choice(ID_SEISMIC_LOWCUT, "積分で除く周期", astr);
	astr.Clear();
	for (const double d : SMOOTH)
	{
		astr.Add(d > 0.0 ? wxString::Format("%g Hz", d) : U("なし"));
	}
	m_pSmooth	= Choice(ID_SEISMIC_SMOOTH, "平滑化", astr);
	m_pRotate	= new wxCheckBox(pLeft, ID_SEISMIC_ROTATE, U("向きを南北・東西に直す"));
	// 一覧=========================================================================================
	m_pList = new wxListCtrl(pLeft, ID_SEISMIC_LIST, wxDefaultPosition, wxDefaultSize,
		wxLC_REPORT | wxLC_SINGLE_SEL | wxBORDER_THEME);
	const auto	Column	= [this](const char* pszTitle, int nWidth, wxListColumnFormat eFormat)
	{
		m_pList->AppendColumn(U(pszTitle), eFormat, FromDIP(nWidth));
	};
	Column("観測点", 114, wxLIST_FORMAT_LEFT);
	Column("地点名", SITE_WIDTH, wxLIST_FORMAT_LEFT);
	Column("距離 km", 56, wxLIST_FORMAT_RIGHT);
	Column("Hz", 36, wxLIST_FORMAT_RIGHT);
	Column("種類", 62, wxLIST_FORMAT_LEFT);
	Column("振り切れ", 58, wxLIST_FORMAT_RIGHT);
	// 配置=========================================================================================
	wxBoxSizer*	pSide	= new wxBoxSizer(wxVERTICAL);
	pSide->Add(pGrid, 0, wxEXPAND | wxALL, FromDIP(6));
	pSide->Add(m_pRotate, 0, wxLEFT | wxRIGHT | wxBOTTOM, FromDIP(6));
	pSide->Add(m_pList, 1, wxEXPAND);
	pLeft->SetSizer(pSide);
	m_pSplitter->SetMinimumPaneSize(FromDIP(PANE_MIN));
	m_pSplitter->SetSashGravity(0.0);
	m_pSplitter->SplitVertically(pLeft, m_pFigure, FromDIP(LIST_WIDTH));
	m_pSplitter->Bind(wxEVT_SPLITTER_DOUBLECLICKED, [](wxSplitterEvent& event) { event.Veto(); });
	wxBoxSizer*	pTop	= new wxBoxSizer(wxVERTICAL);
	pTop->Add(m_pSplitter, 1, wxEXPAND);
	SetSizer(pTop);
	ShowSetting();
	// イベント=====================================================================================
	for (const int nId : { ID_SEISMIC_RANGE, ID_SEISMIC_LOWCUT, ID_SEISMIC_SMOOTH })
	{
		Bind(wxEVT_CHOICE, &CSeismicView::OnSetting, this, nId);
	}
	Bind(wxEVT_CHECKBOX, &CSeismicView::OnSetting, this, ID_SEISMIC_ROTATE);
	m_pList->Bind(wxEVT_LIST_ITEM_SELECTED, &CSeismicView::OnSelect, this);
	m_pList->Bind(wxEVT_LIST_COL_CLICK, &CSeismicView::OnColumn, this);
}

// 条件のコントロールに、今の設定を表示する
void CSeismicView::ShowSetting()
{
	const HsWaveSetting&	setting	= m_settings.m_seismic;
	m_pRange->SetSelection(static_cast<int>(setting.eRange));
	m_pLowCut->SetSelection(setting.eInteg == EHsWaveInteg::LowCut ? INTEG_METHODS + Nearest(LOWCUT, setting.dLowCutSec)
		: static_cast<int>(setting.eInteg));
	m_pSmooth->SetSelection(Nearest(SMOOTH, setting.dSmoothHz));
	m_pRotate->SetValue(setting.bRotate);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSeismicView::OnSetting
// [機能]	条件を設定に覚えて、計算し直す
// [引数]	event	: 選択かチェックのイベント
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSeismicView::OnSetting(wxCommandEvent& WXUNUSED(event))
{
	HsWaveSetting&	setting	= m_settings.m_seismic;
	setting.eRange		= static_cast<EHsWaveRange>(std::clamp(m_pRange->GetSelection(), 0, 2));
	const int	nInteg	= std::max(m_pLowCut->GetSelection(), 0);
	setting.eInteg		= nInteg < INTEG_METHODS ? static_cast<EHsWaveInteg>(nInteg) : EHsWaveInteg::LowCut;
	if (nInteg >= INTEG_METHODS)
	{
		setting.dLowCutSec = LOWCUT[nInteg - INTEG_METHODS];
	}
	setting.dSmoothHz	= SMOOTH[std::max(m_pSmooth->GetSelection(), 0)];
	setting.bRotate		= m_pRotate->GetValue();
	m_bCalc = true;
	UpdateView();
}

// データが変わったことを知らせる
void CSeismicView::Invalidate()
{
	m_bSearch	= true;
	m_bCalc		= true;
}

// 観測点を、必要なら探し直す
void CSeismicView::FindStations()
{
	if (!m_bSearch)
	{
		return;
	}
	if (m_doc.HasData())
	{
		HsFindWaveStations(m_doc.GetData(), m_aStation);
		++m_nSearchCount;
	}
	else
	{
		m_aStation.RemoveAll();
	}
	m_bSearch	= false;
	m_bList		= true;
}

// 3成分のそろう観測点があるか
bool CSeismicView::HasStations()
{
	FindStations();
	return !m_aStation.IsEmpty();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSeismicView::UpdateView
// [機能]	一覧と図を、必要なら作り直す
// [引数]	なし
// [戻値]	なし
// [備考]	表示範囲を図にする指定では、範囲が変わっていれば計算し直す
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSeismicView::UpdateView()
{
	FindStations();
	if (m_bList)
	{
		FillList();
	}
	if (m_settings.m_seismic.eRange == EHsWaveRange::View
		&& (m_nViewStart != m_doc.GetStart() || m_nViewEnd != m_doc.GetEnd()))
	{
		m_bCalc = true;
	}
	if (m_bCalc)
	{
		Calculate();
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSeismicView::SortStations
// [機能]	一覧の行の順を作る
// [引数]	なし
// [戻値]	なし
// [備考]	同じ値は、見つけた順(震央距離の近い順)のままにする。距離の分からないものは後ろ
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSeismicView::SortStations()
{
	m_anOrder.RemoveAll();
	for (int i = 0; i < m_aStation.GetSize(); ++i)
	{
		m_anOrder.Add(i);
	}
	if (m_nSort < 0)
	{
		return;
	}
	const auto	Compare	= [this](int a, int b)
	{
		const HsWaveStation&	x	= m_aStation[a];
		const HsWaveStation&	y	= m_aStation[b];
		switch (m_nSort)
		{
		case COL_CODE:	return x.strCode.Compare(y.strCode);
		case COL_SITE:	return x.strSite.Compare(y.strSite);
		case COL_DIST:
		{
			const double	dX	= x.bEvent ? x.dDistKm : HUGE_VAL;
			const double	dY	= y.bEvent ? y.dDistKm : HUGE_VAL;
			return (dX > dY) - (dX < dY);
		}
		case COL_RATE:	return (x.dRate > y.dRate) - (x.dRate < y.dRate);
		case COL_KIND:	return static_cast<int>(x.bAccel) - static_cast<int>(y.bAccel);
		default:		return (x.nClip > y.nClip) - (x.nClip < y.nClip);
		}
	};
	std::stable_sort(m_anOrder.GetData(), m_anOrder.GetData() + m_anOrder.GetSize(), [this, &Compare](int a, int b)
	{
		return m_bAscending ? Compare(a, b) < 0 : Compare(b, a) < 0;
	});
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSeismicView::FillList
// [機能]	一覧を作り直す。同じコードの観測点があれば選んだままにし、なければ先頭を選ぶ
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSeismicView::FillList()
{
	SortStations();
	m_bFilling = true;
	m_pList->Freeze();
	m_pList->DeleteAllItems();
	int	nSiteWidth	= FromDIP(SITE_WIDTH);
	long	nSelect	= 0;
	for (long nRow = 0; nRow < static_cast<long>(m_anOrder.GetSize()); ++nRow)
	{
		const HsWaveStation&	station	= m_aStation[m_anOrder[nRow]];
		m_pList->InsertItem(nRow, ToWx(station.strCode));
		m_pList->SetItem(nRow, COL_SITE, ToWx(station.strSite));
		nSiteWidth = std::max(nSiteWidth, m_pList->GetTextExtent(ToWx(station.strSite)).x + FromDIP(SITE_MARGIN));
		if (station.bEvent)
		{
			m_pList->SetItem(nRow, COL_DIST, wxString::Format("%.1f", station.dDistKm));
		}
		m_pList->SetItem(nRow, COL_RATE, wxString::Format("%g", station.dRate));
		m_pList->SetItem(nRow, COL_KIND, U(station.bAccel ? "加速度計" : "速度計"));
		if (station.nClip > 0)
		{
			m_pList->SetItem(nRow, COL_CLIP, wxString::Format("%lld", static_cast<long long>(station.nClip)));
		}
		if (station.strCode.Compare(m_strSelected) == 0)
		{
			nSelect = nRow;
		}
	}
	m_pList->SetColumnWidth(COL_SITE, nSiteWidth);
	if (!m_anOrder.IsEmpty())
	{
		m_strSelected = m_aStation[m_anOrder[nSelect]].strCode;
		m_pList->SetItemState(nSelect, wxLIST_STATE_SELECTED | wxLIST_STATE_FOCUSED,
			wxLIST_STATE_SELECTED | wxLIST_STATE_FOCUSED);
		m_pList->EnsureVisible(nSelect);
	}
	m_pList->Thaw();
	m_bFilling	= false;
	m_bList		= false;
	m_bCalc		= true;
}

// 一覧の行の観測点の番号
int CSeismicView::GetRowStation(long nRow) const
{
	return nRow >= 0 && nRow < static_cast<long>(m_anOrder.GetSize()) ? m_anOrder[nRow] : -1;
}

// 選んだ観測点を計算する
void CSeismicView::OnSelect(wxListEvent& event)
{
	const int	nStation	= GetRowStation(event.GetIndex());
	if (m_bFilling || nStation < 0 || m_aStation[nStation].strCode.Compare(m_strSelected) == 0)
	{
		return;
	}
	m_strSelected	= m_aStation[nStation].strCode;
	m_bCalc			= true;
	UpdateView();
}

// 見出しで並べ替える。同じ見出しは、昇順と降順を入れ替える
void CSeismicView::OnColumn(wxListEvent& event)
{
	m_bAscending	= m_nSort == event.GetColumn() ? !m_bAscending : true;
	m_nSort			= event.GetColumn();
	const bool	bCalc	= m_bCalc;
	FillList();
	m_bCalc			= bCalc;		// 選んでいる観測点は変わらない
	UpdateView();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSeismicView::MakeCaption
// [機能]	波形の先頭の日時を作る
// [引数]	caption		: 格納先
//			dStartSec	: 波形の先頭(データの先頭からの秒)
// [戻値]	なし
// [備考]	計測開始日時がないデータは、先頭からの秒を書く
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSeismicView::MakeCaption(HsSeismicCaption& caption, double dStartSec) const
{
	const CHsDataMF&	data	= m_doc.GetData();
	double	dTime	= dStartSec;		// 0時からの秒
	int		nYear = 0, nMonth = 0, nDay = 0, nHour = 0, nMin = 0;
	double	dSec	= 0.0;
	int64_t	nNs		= 0;
	if (HsHasDateTime(data) && data.GetStartTime(nYear, nMonth, nDay, nHour, nMin, dSec)
		&& HsElapsedNs(data.GetRate(), data.GetRateType(), 1, nNs) && nNs > 0)
	{
		const int64_t	nPos	= std::llround(dStartSec * 1e9 / static_cast<double>(nNs));
		caption.strStart	= HsFormatDateTime(data, nPos, m_settings.m_dateStyle);
		dTime				+= nHour * 3600.0 + nMin * 60.0 + dSec;
	}
	else
	{
		caption.strStart.Format("開始から %s 秒", HsFormatG(dStartSec, 10).GetData());
	}
	dTime					= std::fmod(dTime, 86400.0);
	const double	dMinute	= std::floor((dTime + 1e-6) / 60.0);
	caption.nStartMinute	= static_cast<int>(dMinute) % 1440;
	caption.dStartOfMinute	= std::max(dTime - dMinute * 60.0, 0.0);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSeismicView::Calculate
// [機能]	選んでいる観測点を計算して、図を表示する
// [引数]	なし
// [戻値]	なし
// [備考]	失敗したら、理由を図の場所に出す
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSeismicView::Calculate()
{
	m_bCalc		= false;
	m_bFigure	= false;
	m_strError.clear();
	int	nStation	= -1;
	for (int i = 0; i < m_aStation.GetSize() && nStation < 0; ++i)
	{
		if (m_aStation[i].strCode.Compare(m_strSelected) == 0)
		{
			nStation = i;
		}
	}
	if (nStation >= 0)
	{
		wxBusyCursor	cursor;
		const HsWaveSetting&	setting	= m_settings.m_seismic;
		m_nViewStart	= m_doc.GetStart();
		m_nViewEnd		= m_doc.GetEnd();
		++m_nCalcCount;
		const EHsAnalResult	eResult	= HsCalcWave(m_doc.GetData(), m_aStation[nStation], setting, m_nViewStart,
			m_nViewEnd, m_content.result);
		if (eResult == EHsAnalResult::Ok)
		{
			m_content.station			= m_aStation[nStation];
			MakeCaption(m_content.caption, m_content.result.dStartSec);
			m_content.caption.dSmoothHz	= setting.dSmoothHz;
			m_bFigure					= true;
		}
		else
		{
			m_strError = U(ErrorText(eResult));
		}
	}
	if (!m_bFigure)
	{
		m_content.result = HsWaveResult();		// 使わない結果は残さない
	}
	m_pFigure->SetContent(m_bFigure ? &m_content : nullptr, m_strError);
}

// SVG の最初の名前
wxString CSeismicView::GetSvgName() const
{
	wxString	strCode	= ToWx(m_content.station.strCode);
	for (const wxUniChar c : wxFileName::GetForbiddenChars() + wxFileName::GetPathSeparators())
	{
		strCode.Replace(wxString(c), "_");
	}
	return wxFileName(ToWx(m_doc.GetPath())).GetName() + "_" + strCode + ".svg";
}
