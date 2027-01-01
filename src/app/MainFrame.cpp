//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	MainFrame.cpp
//	目的		:	メインウィンドウ
//	作成		:	2026/12/22	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "MainFrame.h"

#include <algorithm>

#include <wx/display.h>
#include <wx/filename.h>
#include <wx/grid.h>
#include <wx/icon.h>
#include <wx/iconbndl.h>
#include <wx/listctrl.h>
#include <wx/panel.h>
#include <wx/simplebook.h>
#include <wx/sizer.h>
#include <wx/splitter.h>
#include <wx/stdpaths.h>
#include <wx/stopwatch.h>
#include <wx/textentry.h>
#include <wx/toolbar.h>
#include <wx/utils.h>

#include "AboutDlg.h"
#include "CommandBar.h"
#include "Dialogs.h"
#include "Language.h"
#include "PrintPreview.h"
#include "Progress.h"
#include "StatusBar.h"
#include "UiHost.h"
#include "WxText.h"
#include "import/HsImport.h"
#include "platform/HsPlatformApp.h"

namespace
{
	constexpr char	CFG_FILTER[]	= "グラフ設定ファイル(*.cfg)|*.cfg|All Files(*.*)|*.*";		// グラフ設定の選択のフィルター
	constexpr int	MIN_PANE		= 60;		// 2面の片方の最小の高さ
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::CMainFrame
// [機能]	メニュー、ツールバー、ステータスバー、各画面を作り、設定に従ってウィンドウを戻す
// [引数]	strIniPath	: 設定ファイルのパス。空なら、設定を読み書きしない
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CMainFrame::CMainFrame(const wxString& strIniPath)
	: wxFrame(nullptr, wxID_ANY, U(UNTITLED))
	, m_settings(strIniPath)
{
	// UTC で記録された形式の日時は、設定の時間帯にして読む
	HsImportSetTimeZone(m_settings.m_strTimeZone.utf8_str());
	HsImportSetOrder(SplitPluginOrder(m_settings.m_strPluginOrder));
	m_doc.SetDistanceOption(m_settings.m_distance);
	m_doc.SetSeismicOption(m_settings.m_seismicLayout);
	RestoreFilterList();

	// アイコン、メニュー、ツールバー、ステータスバー-----------------------------------------------
	// .ico の16画素と32画素は絵が違うので、両方を渡す
	wxIconBundle	icons;
	for (const int nSize : { 16, 32 })
	{
		icons.AddIcon(HsPlatformAppIcon(nSize));
	}
	SetIcons(icons);
	CreateMenu();
	HsCreateToolBar(*this);
	m_pStatus = new CHsStatusBar(this);		// 破棄はwxが行う
	SetStatusBar(m_pStatus);
	SetStatusText(U(IDLE_TEXT));

	// 各画面の作成---------------------------------------------------------------------------------
	m_pBook		= new wxSimplebook(this, wxID_ANY);
	m_pInfo		= new CInfoView(m_pBook, m_doc, m_bAdvanced);
	m_pResult	= new CResultView(m_pBook, m_doc, m_settings.m_bHorizontal, m_settings.m_dateStyle);
	m_apGraph[GRAPH_SINGLE]	= new CGraphView(m_pBook, m_doc, m_settings);
	// 2面。分割線はドラッグで動かせるが、面は消せない。高さを変えたときは上の高さを保つ
	m_pSplitter	= new wxSplitterWindow(m_pBook, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxSP_3D);		// 旧版と同じく、ドラッグ中は線だけが動く
	m_apGraph[GRAPH_UPPER]	= new CGraphView(m_pSplitter, m_doc, m_settings, GRAPH_UPPER);
	m_apGraph[GRAPH_LOWER]	= new CGraphView(m_pSplitter, m_doc, m_settings, GRAPH_LOWER);
	m_pSplitter->SetMinimumPaneSize(FromDIP(MIN_PANE));
	m_pSplitter->SetSashGravity(0.0);
	m_pSplitter->SplitHorizontally(m_apGraph[GRAPH_UPPER], m_apGraph[GRAPH_LOWER]);
	m_pSplitter->Bind(wxEVT_SPLITTER_DOUBLECLICKED, [](wxSplitterEvent& event) { event.Veto(); });
	// 横分割。列は等しい幅で、使う列だけを表示する
	m_pColumns	= new wxPanel(m_pBook);
	wxBoxSizer*	pColumns	= new wxBoxSizer(wxHORIZONTAL);
	for (int g = GRAPH_COL1; g <= GRAPH_COL4; ++g)
	{
		m_apGraph[g] = new CGraphView(m_pColumns, m_doc, m_settings, g);
		pColumns->Add(m_apGraph[g], 1, wxEXPAND);
	}
	m_pColumns->SetSizer(pColumns);
	CreateExtGraphs(strIniPath);
	m_pSeismic	= new CSeismicView(m_pBook, m_doc, m_settings);
	// ページの登録---------------------------------------------------------------------------------
	m_pBook->AddPage(m_pInfo, U("情報"));		// EViewType の順
	m_pBook->AddPage(m_pResult, U("結果"));
	m_pBook->AddPage(m_apGraph[GRAPH_SINGLE], U("グラフ"));
	m_pBook->AddPage(m_pSplitter, U("グラフ2面"));
	m_pBook->AddPage(m_apExtGraph[0], U("詳細グラフ"));
	m_pBook->AddPage(m_apExtGraph[1], U("読取り線詳細グラフ"));
	m_pBook->AddPage(m_pSeismic, U("地震波形"));
	m_pBook->AddPage(m_pColumns, U("グラフ横分割"));
	AcceptDrop();
	wxBoxSizer*	pSizer	= new wxBoxSizer(wxVERTICAL);
	pSizer->Add(m_pBook, 1, wxEXPAND);
	SetSizer(pSizer);

	// コマンドと通知の接続-------------------------------------------------------------------------
	BindCommands();
	BindWindowEvents();
	m_doc.SetListener(this);
	// 拡張編集モードでは、計測周波数のダブルクリックで設定画面を開く
	m_pInfo->GetGrid(INFO_FILE).GetGrid().Bind(wxEVT_GRID_CELL_LEFT_DCLICK, [this](wxGridEvent& event)
	{
		if (m_bAdvanced && !m_bBusy && m_doc.HasData() && event.GetRow() == static_cast<int>(EHsFileItem::Rate)
			&& event.GetCol() == 1)
		{
			SetupMeasFreq();
		}
		else
		{
			event.Skip();
		}
	});

	// イベント一覧の行のダブルクリックか Enter で、その区間をグラフに表示する
	wxGrid&	gridEvent	= m_pResult->GetGrid(RESULT_EVENT).GetGrid();
	gridEvent.Bind(wxEVT_GRID_CELL_LEFT_DCLICK, [this](wxGridEvent& event)
	{
		GoToEvent(event.GetRow() + m_pResult->GetGrid(RESULT_EVENT).GetOffset());
	});
	gridEvent.Bind(wxEVT_KEY_DOWN, [this](wxKeyEvent& event)
	{
		if ((event.GetKeyCode() == WXK_RETURN || event.GetKeyCode() == WXK_NUMPAD_ENTER) && !event.HasAnyModifiers())
		{
			GoToEvent(m_pResult->GetGrid(RESULT_EVENT).GetCurrentRow());
			return;
		}
		event.Skip();
	});

	// 大きさと位置---------------------------------------------------------------------------------
	SetClientSize(FromDIP(wxSize(960, 600)));
	Centre();
	m_rcNormal = GetRect();
	RestoreWindow();
	Layout();
	ReloadExtGraphs();		// 起動時
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::~CMainFrame
// [機能]	文書の通知先を外す
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CMainFrame::~CMainFrame()
{
	m_doc.SetListener(nullptr);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::RestoreWindow
// [機能]	前回の位置と大きさに戻す。画面の外になる場合は戻さない
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::RestoreWindow()
{
	wxRect	rect;
	bool	bMaximized	= false;
	if (!m_settings.m_bSaveWindow || !m_settings.GetWindowPos(rect, bMaximized))
	{
		return;
	}
	// タイトルバーの中央がどれかの画面にあること
	if (wxDisplay::GetFromPoint(wxPoint(rect.x + rect.width / 2, rect.y + FromDIP(10))) == wxNOT_FOUND)
	{
		return;
	}
	SetSize(rect);
	m_rcNormal = GetRect();
	if (bMaximized)
	{
		Maximize();
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::SaveSettings
// [機能]	ウィンドウの位置と大きさを含めて、設定を保存する
// [引数]	なし
// [戻値]	なし
// [備考]	最大化やアイコン化の間は、その前の位置と大きさを保存する
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::SaveSettings()
{
	if (m_settings.m_bSaveWindow)
	{
		const bool	bMaximized	= IsMaximized();
		if (!bMaximized && !IsIconized())
		{
			m_rcNormal = GetRect();
		}
		m_settings.SetWindowPos(m_rcNormal, bMaximized);
	}
	m_settings.Save();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::ToggleAdvancedEdit
// [機能]	拡張編集モードを切り替え、情報の画面を作り直す
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::ToggleAdvancedEdit()
{
	CommitEdits();
	m_bAdvanced = !m_bAdvanced;
	m_pInfo->UpdateTables();
	m_pInfo->Renew();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::ToggleSingle
// [機能]	単一起動の設定を切り替えて、保存する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::ToggleSingle()
{
	m_settings.m_bSingle = !m_settings.m_bSingle;
	m_settings.Save();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::ToggleToolBar
// [機能]	ツールバーの表示を切り替える
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::ToggleToolBar()
{
	GetToolBar()->Show(!GetToolBar()->IsShown());
	SendSizeEvent();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::ToggleStatusBar
// [機能]	ステータスバーの表示を切り替える
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::ToggleStatusBar()
{
	m_pStatus->Show(!m_pStatus->IsShown());
	SendSizeEvent();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::ShowNextPane
// [機能]	2面の、もう一方の面を操作中にする
// [引数]	なし
// [戻値]	なし
// [備考]	F6 のキー
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::ShowNextPane()
{
	int	nGraph	= m_doc.GetActiveGraph() == GRAPH_UPPER ? GRAPH_LOWER : GRAPH_UPPER;
	if (GetView() == VIEW_GRAPH_COLUMNS)
	{
		const int	nColumns	= std::max(m_doc.GetSeismicInfo().nColumns, 1);
		nGraph = GRAPH_COL1 + (m_doc.GetActiveGraph() - GRAPH_COL1 + 1) % nColumns;
	}
	m_doc.SetActiveGraph(nGraph);
	m_apGraph[nGraph]->SetFocus();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::ToggleDispLimit
// [機能]	グラフ表示制限の有効と無効を切り替える
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::ToggleDispLimit()
{
	CHsDispLimit	limit	= m_doc.GetDispLimit();
	limit.m_bEnable = !limit.m_bEnable;
	m_doc.SetDispLimit(limit);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::ToggleHorizontal
// [機能]	データ横表示を切り替えて、結果の表を作り直す
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::ToggleHorizontal()
{
	m_settings.m_bHorizontal = !m_settings.m_bHorizontal;
	m_pResult->UpdatePage(RESULT_READ_LINE);
	m_pResult->UpdateStatPages();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::ToggleShowSelected
// [機能]	統計データ選択表示を切り替える
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::ToggleShowSelected()
{
	m_doc.Anal().bShowSelected = !m_doc.Anal().bShowSelected;
	m_pResult->UpdateStatPages();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::BindWindowEvents
// [機能]	グラフの画面の通知、閉じる操作、右クリックメニュー、位置と大きさの記録に処理を割り当てる
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::BindWindowEvents()
{
	// グラフの画面からの通知
	Bind(wxEVT_MENU, [this](wxCommandEvent&) { ShowGraphPopup(); }, ID_GRAPH_POPUP);
	Bind(wxEVT_MENU, [this](wxCommandEvent&) { m_pResult->SelectPage(RESULT_READ_LINE); }, ID_GRAPH_LINES_DONE);
	Bind(wxEVT_MENU, [this](wxCommandEvent&) { RefreshGraphs(); }, ID_GRAPH_LINES_MOVING);
	Bind(wxEVT_CLOSE_WINDOW, [this](wxCloseEvent& event)
	{
		// 旧版(MFC)は、印刷プレビュー中の閉じる操作でプレビューだけを閉じる
		if (CHsPreviewPanel* pPreview = FindPreview(); pPreview && event.CanVeto())
		{
			if (!m_bBusy)
			{
				pPreview->ClosePreview();
			}
			event.Veto();
			return;
		}
		if (IsLocked() && event.CanVeto())		// 処理の途中は閉じない
		{
			event.Veto();
			return;
		}
		if (event.CanVeto() && !ConfirmSaveChanges())
		{
			event.Veto();
			return;
		}
		SaveSettings();
		event.Skip();
	});
	// 右クリックメニューと、位置と大きさの記録
	m_pResult->Bind(wxEVT_CONTEXT_MENU, [this](wxContextMenuEvent&) { ShowResultPopup(); });
	m_pInfo->Bind(wxEVT_CONTEXT_MENU, [this](wxContextMenuEvent&) { ShowInfoPopup(); });
	const auto	Remember	= [this](auto& event)
	{
		if (!IsMaximized() && !IsIconized())
		{
			m_rcNormal = GetRect();
		}
		event.Skip();
	};
	Bind(wxEVT_SIZE, Remember);
	Bind(wxEVT_MOVE, Remember);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::GetView
// [機能]	表示中の画面を返す
// [引数]	なし
// [戻値]	画面の種類。ページがなければ VIEW_INFO
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EViewType CMainFrame::GetView() const
{
	const int	nPage	= m_pBook ? m_pBook->GetSelection() : wxNOT_FOUND;		// ページの番号は EViewType
	return nPage == wxNOT_FOUND ? VIEW_INFO : static_cast<EViewType>(nPage);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::SwitchView
// [機能]	画面を切り替える
// [引数]	eView	: 表示する画面
// [戻値]	なし
// [備考]	データがないときは、情報の画面以外を選べない。地震波形は観測点がないと選べない。
//			横分割は、位置のある観測点がないか、配置できなければ切り替えない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::SwitchView(EViewType eView)
{
	if (eView != VIEW_INFO && !m_doc.HasData())
	{
		return;
	}
	if (eView == VIEW_SEISMIC && !m_pSeismic->HasStations())
	{
		return;
	}
	if (eView == VIEW_GRAPH_COLUMNS && (!HsHasStationPosition(m_doc.GetData()) || !ArrangeColumns(this)))
	{
		return;
	}
	// ページの切り替え-----------------------------------------------------------------------------
	const EViewType	eOld	= GetView();
	if (IsGraphView(eView))
	{
		m_nExtStart = -1;		// 詳細グラフの開始位置は、通常グラフに戻す
	}
	m_pBook->ChangeSelection(static_cast<size_t>(eView));
	if (IsExtView(eOld) != IsExtView(eView))
	{
		RefreshHistoryMenus();
	}
	// 2面の初回の分割------------------------------------------------------------------------------
	if (eView == VIEW_GRAPH_DUAL && !m_bSplitHalf)
	{
		// 初めて表示するときは、上下を半分ずつにする
		const int	nHeight	= m_pSplitter->GetClientSize().y - m_pSplitter->GetSashSize();
		if (nHeight > 0)
		{
			m_pSplitter->SetSashPosition(nHeight / 2);
			m_pSplitter->UpdateSize();
			m_bSplitHalf = true;
		}
	}
	// 表示した画面の更新とフォーカス---------------------------------------------------------------
	if (IsGraphView(eView))
	{
		// 旧版と同じく、切り替えたときは上の面(横分割は左の列)を操作中にする。同じ画面を選び直したときは変えない
		const int	nGraph	= eView == VIEW_GRAPH ? GRAPH_SINGLE
			: eOld == eView ? m_doc.GetActiveGraph() : eView == VIEW_GRAPH_COLUMNS ? GRAPH_COL1 : GRAPH_UPPER;
		m_doc.SetActiveGraph(nGraph);
		m_apGraph[nGraph]->SetFocus();
	}
	else if (IsExtView(eView))
	{
		CExtGraphView&	view	= *m_apExtGraph[eView == VIEW_GRAPH_LINE_EXT ? 1 : 0];
		view.UpdateView();
		view.SetFocus();
	}
	else if (eView == VIEW_SEISMIC)
	{
		m_pSeismic->UpdateView();
		m_pSeismic->GetList().SetFocus();
	}
	else
	{
		CTableView*	pTable	= eView == VIEW_INFO ? static_cast<CTableView*>(m_pInfo) : m_pResult;
		if (pTable->HasGrid())
		{
			pTable->GetActiveGrid().GetGrid().SetFocus();
		}
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::ShowDataSize
// [機能]	ステータスバーにチャンネル数とステップ数を表示する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::ShowDataSize()
{
	const CHsDataMF&	data	= m_doc.GetData();
	SetStatusText(wxString::Format(U("%d ch x %lld ステップ"), data.GetChannels(),
		static_cast<long long>(data.GetSteps())), STATUS_DATA_SIZE);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::UpdateTitle
// [機能]	タイトルの末尾の「 *」を、変更の有無に合わせて付け直す
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::UpdateTitle()
{
	wxString	str	= GetTitle();
	str.EndsWith(" *", &str);
	SetTitle(m_doc.IsModified() ? str + " *" : str);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::UpdateSeismic
// [機能]	地震波形の画面に、文書の変更を伝える
// [引数]	nWhat	: 変更の内容。DOC_* の組み合わせ
// [戻値]	なし
// [備考]	観測点は、次に使うときに探し直す。表示中でなければ計算しない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::UpdateSeismic(unsigned nWhat)
{
	const unsigned	nData	= DOC_DATA | DOC_VALUES | DOC_STEPS | DOC_EDIT;
	if (nWhat & nData)
	{
		m_pSeismic->Invalidate();
	}
	if (GetView() != VIEW_SEISMIC || !(nWhat & (nData | DOC_GRAPH)))
	{
		return;
	}
	if (m_pSeismic->HasStations())
	{
		m_pSeismic->UpdateView();
	}
	else
	{
		SwitchView(m_doc.HasData() ? VIEW_GRAPH : VIEW_INFO);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OnDocChanged
// [機能]	文書の変更の内容に応じて、各画面を描き直す
// [引数]	nWhat	: 変更の内容。DOC_* の組み合わせ
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::OnDocChanged(unsigned nWhat)
{
	if (nWhat & DOC_COLUMNS)
	{
		UpdateColumnViews();
	}
	UpdateViews(nWhat);
	FollowColumns(nWhat);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::FollowColumns
// [機能]	データを開き直したり点数やチャンネルを変えたりした後に、横分割の配置を合わせる
// [引数]	nWhat	: 変更の内容。DOC_* の組み合わせ
// [戻値]	なし
// [備考]	表示中でなければ、次に切り替えたときに配置し直す
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::FollowColumns(unsigned nWhat)
{
	if (!(nWhat & (DOC_DATA | DOC_VALUES | DOC_STEPS | DOC_EDIT)) || !m_doc.HasData())
	{
		return;
	}
	if (GetView() == VIEW_GRAPH_COLUMNS)
	{
		if ((!m_doc.IsSeismicArranged() || m_doc.IsSeismicStale()) && !ArrangeColumns(this))
		{
			if (!m_doc.IsSeismicArranged())
			{
				SwitchView(VIEW_GRAPH);
			}
		}
	}
	else if (!m_doc.IsSeismicArranged() && HsIsColumnGraph(m_doc.GetActiveGraph()))
	{
		m_doc.SetActiveGraph(GRAPH_SINGLE);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::ArrangeColumns
// [機能]	横分割を、まだ配置していないか古ければ、進捗を表示して配置する
// [引数]	pParent	: 進捗の窓の親
// [戻値]	true:配置した状態、false:中止か失敗(理由は知らせる)
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CMainFrame::ArrangeColumns(wxWindow* pParent)
{
	EHsAnalResult	eResult	= EHsAnalResult::Ok;
	{
		CBusyFlag		busy(m_bBusy);
		CProgressBox	progress(pParent, U("地震の横分割"), U("地点の最大値を計算中"), &CUiHost::OnAnalProgress);
		eResult = m_doc.EnsureSeismicColumns(&progress);
	}
	if (eResult == EHsAnalResult::NoData || eResult == EHsAnalResult::NoMemory)
	{
		HsUi().Message(pParent, eResult == EHsAnalResult::NoData ? U("横に分けて表示できる地点がありません。")
			: U("メモリが足りません。"), wxICON_EXCLAMATION);
	}
	return eResult == EHsAnalResult::Ok;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::ApplySeismic
// [機能]	指定で横分割を配置し直して、表示する
// [引数]	option	: 配置の指定
//			pParent	: 進捗の窓の親
// [戻値]	true:成功、false:中止か失敗(前の配置と指定のまま)
// [備考]	指定は INI にも残す
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CMainFrame::ApplySeismic(const HsSeismicLayoutOption& option, wxWindow* pParent)
{
	const HsSeismicLayoutOption	old	= m_doc.GetSeismicOption();
	m_doc.SetSeismicOption(option);
	EHsAnalResult	eResult	= EHsAnalResult::Ok;
	{
		CBusyFlag		busy(m_bBusy);
		CProgressBox	progress(pParent, U("地震の横分割"), U("地点の最大値を計算中"), &CUiHost::OnAnalProgress);
		eResult = m_doc.BuildSeismicColumns(&progress);
	}
	if (eResult != EHsAnalResult::Ok)
	{
		m_doc.SetSeismicOption(old);
		if (eResult != EHsAnalResult::Canceled)
		{
			HsUi().Message(pParent, eResult == EHsAnalResult::NoData ? U("横に分けて表示できる地点がありません。")
				: U("メモリが足りません。"), wxICON_EXCLAMATION);
		}
		return false;
	}
	m_settings.m_seismicLayout = m_doc.GetSeismicOption();
	SwitchView(VIEW_GRAPH_COLUMNS);
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::UpdateColumnViews
// [機能]	横分割の、使う列だけを表示する
// [引数]	なし
// [戻値]	なし
// [備考]	地点がなくても左の列は表示する
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::UpdateColumnViews()
{
	const int	nColumns	= std::max(m_doc.GetSeismicInfo().nColumns, 1);
	for (int g = GRAPH_COL1; g <= GRAPH_COL4; ++g)
	{
		m_apGraph[g]->Show(g - GRAPH_COL1 < nColumns);
	}
	m_pColumns->Layout();
	if (HsIsColumnGraph(m_doc.GetActiveGraph()) && m_doc.GetActiveGraph() - GRAPH_COL1 >= nColumns)
	{
		m_doc.SetActiveGraph(GRAPH_COL1);
		if (GetView() == VIEW_GRAPH_COLUMNS)
		{
			m_apGraph[GRAPH_COL1]->SetFocus();
		}
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::UpdateViews
// [機能]	文書の変更の内容に応じて、各画面を描き直す
// [引数]	nWhat	: 変更の内容。DOC_* の組み合わせ
// [戻値]	なし
// [備考]	DOC_DATA と DOC_VALUES は全体を更新して終わる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::UpdateViews(unsigned nWhat)
{
	if (nWhat & DOC_MODIFIED)
	{
		UpdateTitle();
	}
	UpdateSeismic(nWhat);
	// データを入れ替えた---------------------------------------------------------------------------
	if (nWhat & DOC_DATA)
	{
		m_pInfo->UpdateTables();
		m_pResult->UpdateTables();
		m_pResult->SelectPage(0);
		UpdateGraphs();
		UpdateExtGraphs(true);
		return;
	}
	// 値が変わった---------------------------------------------------------------------------------
	if (nWhat & DOC_VALUES)
	{
		ShowDataSize();		// 演算とフィルターはチャンネルを増やす
		m_pInfo->UpdateTables();
		m_pResult->UpdateTables();
		UpdateGraphs();
		UpdateExtGraphs(true);
		return;
	}
	// ステップ数と編集-----------------------------------------------------------------------------
	if (nWhat & DOC_STEPS)
	{
		ShowDataSize();
		m_pResult->UpdateTables();		// 行数が変わる
	}
	if (nWhat & DOC_EDIT)
	{
		m_pInfo->Reread();
	}
	// 解析の結果-----------------------------------------------------------------------------------
	if (nWhat & DOC_STAT)
	{
		m_pResult->UpdatePage(RESULT_CLIP_TREND);
		m_pResult->UpdatePage(RESULT_CLIP_TREND_SEL);
		m_pResult->UpdateStatPages();
	}
	if (nWhat & DOC_INTEG)
	{
		m_pResult->UpdatePage(RESULT_INTEG);
	}
	if (nWhat & DOC_HIST)
	{
		m_pResult->UpdatePage(RESULT_HIST2D);
	}
	// 日時の列は、開始日時の編集でも変わる
	if (nWhat & (DOC_EVENT | DOC_TABLE))
	{
		m_pResult->UpdatePage(RESULT_EVENT);
	}
	// 結果の表-------------------------------------------------------------------------------------
	if (nWhat & DOC_TABLE)
	{
		// 旧版は、積算と2次元頻度のページは描き直さない
		m_pResult->UpdateTrendPages();
		m_pResult->UpdatePage(RESULT_READ_LINE);
		m_pResult->UpdateStatPages();
	}
	else if (nWhat & DOC_LINES)
	{
		m_pResult->UpdatePage(RESULT_READ_LINE);
	}
	// グラフ---------------------------------------------------------------------------------------
	if (nWhat & DOC_GRAPH)
	{
		UpdateGraphs();
	}
	else if (nWhat & DOC_LINES)
	{
		RefreshGraphs();				// 曲線は描き直さない
	}
	// 詳細グラフ-----------------------------------------------------------------------------------
	// チャンネルの名前や点数の編集は図を描き直す。範囲と読み取り線は、変わっていれば描き直す
	if (nWhat & (DOC_STEPS | DOC_EDIT))
	{
		UpdateExtGraphs(true);
	}
	else if (nWhat & (DOC_GRAPH | DOC_LINES | DOC_ACTIVE))
	{
		UpdateExtGraphs();
	}
	// 操作中の面-----------------------------------------------------------------------------------
	if (nWhat & DOC_ACTIVE)
	{
		for (CGraphView* pGraph : m_apGraph)
		{
			if (pGraph->GetGraphIndex() != m_doc.GetActiveGraph())
			{
				pGraph->CloseBalloon();
			}
		}
		RefreshGraphs();				// 操作中の面の印
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::UpdateGraphs
// [機能]	全部の面のスクロールバーを合わせて描き直す
// [引数]	なし
// [戻値]	なし
// [備考]	隠れている面は、次に表示するときに描く
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::UpdateGraphs()
{
	for (CGraphView* pGraph : m_apGraph)
	{
		pGraph->UpdateView();
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::RefreshGraphs
// [機能]	全部の面を描き直す。曲線は、変わっていなければ前のものを使う
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::RefreshGraphs()
{
	for (CGraphView* pGraph : m_apGraph)
	{
		pGraph->Refresh(false);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::SetDispTags
// [機能]	数値を表示するタグを文書に設定する
// [引数]	aTags	: タグの一覧
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::SetDispTags(const CHsStringArray& aTags)
{
	m_doc.SetDispTags(aTags);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::ApplyGraphCfg
// [機能]	グラフ表示設定を文書に反映する
// [引数]	cfg	: 設定
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::ApplyGraphCfg(const CHsLineChartCfgArray& cfg)
{
	m_doc.ApplyCfg(cfg);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::SetGraphFontSize
// [機能]	グラフの文字の大きさを設定して描き直す
// [引数]	nSize	: 文字の大きさ
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::SetGraphFontSize(int nSize)
{
	m_settings.m_nFontSize = nSize;
	RefreshGraphs();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::DataDir
// [機能]	ファイル選択の最初のフォルダーを返す
// [引数]	なし
// [戻値]	フォルダーのパス
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxString CMainFrame::DataDir() const
{
	return m_settings.DefaultDir(wxString::FromUTF8(m_doc.GetPath().GetData()));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::AskGraphCfgPath
// [機能]	グラフ設定ファイルのパスを聞く
// [引数]	pParent	: ダイアログの親
//			bSave	: true:保存先、false:読み込むファイル
// [戻値]	選んだパス。取消は空
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxString CMainFrame::AskGraphCfgPath(wxWindow* pParent, bool bSave)
{
	return HsAskFile(pParent, bSave ? "グラフ設定の保存" : "グラフ設定の読み込み", CFG_FILTER, DataDir(), bSave, "cfg");
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OnGraphCfgFile
// [機能]	読み書きしたグラフ設定ファイルを履歴に加える
// [引数]	strPath	: ファイルのパス
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::OnGraphCfgFile(const wxString& strPath)
{
	AddHistory(HISTORY_CFG, strPath);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::AutoScale
// [機能]	選んだ対象にオートスケールをかけ、選択を覚える
// [引数]	abSelect	: 対象の選択(HS_CHART_SERIES 個)
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::AutoScale(const bool* abSelect)
{
	std::copy(abSelect, abSelect + HS_CHART_SERIES, m_abAutoScale);
	m_doc.AutoScale(m_abAutoScale);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OnAutoScale
// [機能]	「オートスケール」のイベント
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::OnAutoScale()
{
	CAutoScaleDlg	dlg(this, m_doc.GetData(), m_doc.GetCfg(), m_abAutoScale);
	if (HsUi().ShowModal(dlg) == wxID_OK)
	{
		bool	abSelect[HS_CHART_SERIES]	= {};
		dlg.GetSelect(abSelect);
		AutoScale(abSelect);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::ClipDispRange
// [機能]	現在の表示範囲をクリップ処理して、結果を表示する
// [引数]	nStep	: トレンドステップ
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::ClipDispRange(int64_t nStep)
{
	// 旧版の範囲は、終わりの位置を含まない
	m_doc.ClipData(m_doc.GetStart(), m_doc.GetEnd() - m_doc.GetStart(), nStep);
	m_pResult->SelectPage(RESULT_CLIP_TREND);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OnClipRange
// [機能]	「現在表示範囲をクリップ」のイベント。ステップを聞いて実行する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::OnClipRange()
{
	const CNumberDlg::SField	field	=
	{
		"トレンドステップ(データNo.)", HsClampInt(m_doc.GetClipStep()), 1,
		std::max(1, HsClampInt(m_doc.GetData().GetSteps()))
	};
	CNumberDlg	dlg(this, "データクリップ条件設定（表示範囲をクリップ処理）", &field, 1);
	if (HsUi().ShowModal(dlg) == wxID_OK)
	{
		ClipDispRange(dlg.GetValue(0));
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OnSetupLimit
// [機能]	「グラフ表示制限設定」のイベント
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::OnSetupLimit()
{
	if (!m_doc.HasData())
	{
		return;
	}
	CDispLimitDlg	dlg(this, m_doc.GetData(), m_doc.GetDispLimit(), m_settings);
	const bool		bOk	= HsUi().ShowModal(dlg) == wxID_OK;
	RefreshHistoryMenus();		// 画面の中で読み書きしたファイル
	if (bOk)
	{
		m_doc.SetDispLimit(dlg.GetLimit());
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OnSetupDispCh
// [機能]	「数値表示データ設定」のイベント
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::OnSetupDispCh()
{
	CDispChDlg	dlg(this, m_doc.GetData(), m_doc.GetDispTags(), m_settings);
	const bool	bOk	= HsUi().ShowModal(dlg) == wxID_OK;
	RefreshHistoryMenus();
	if (bOk)
	{
		SetDispTags(dlg.GetTags());
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OnSetup
// [機能]	「グラフ表示設定」のイベント。詳細グラフの画面では、詳細グラフの設定を開く
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::OnSetup()
{
	if (!m_doc.HasData())
	{
		return;
	}
	if (IsExtView(GetView()))
	{
		SetupExtGraph();
		return;
	}
	CSetupGraphDlg	dlg(this, m_doc.GetData(), m_doc.GetCfg(), *this);
	HsUi().ShowModal(dlg);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::Copy
// [機能]	現在の画面の「コピー」
// [引数]	なし
// [戻値]	なし
// [備考]	入力欄にフォーカスがあれば、その欄のコピーにする
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::Copy()
{
	// キー操作はメニューが先に受けるので、入力欄には渡し直す
	if (wxTextEntry* pText = dynamic_cast<wxTextEntry*>(wxWindow::FindFocus()))
	{
		pText->Copy();
		return;
	}
	// 詳細グラフ、地震波形、情報-------------------------------------------------------------------
	if (IsExtView(GetView()) || GetView() == VIEW_SEISMIC)
	{
		CopyPicture();
	}
	else if (GetView() == VIEW_INFO)
	{
		if (m_pInfo->HasGrid())
		{
			m_pInfo->GetActiveGrid().CopySelection();
		}
	}
	// 結果-----------------------------------------------------------------------------------------
	else if (GetView() == VIEW_RESULT)
	{
		// 選択がなければ全コピー
		int64_t	nRow0 = 0, nRow1 = 0;
		int		nCol0 = 0, nCol1 = 0;
		// 旧版は、積算と2次元頻度のページでは選択できず、常に全コピー
		const int	nPage	= m_pResult->GetPage();
		if (nPage != RESULT_INTEG && nPage != RESULT_HIST2D
			&& m_pResult->GetActiveGrid().GetSelection(nRow0, nCol0, nRow1, nCol1))
		{
			m_pResult->GetActiveGrid().CopySelection();
		}
		else
		{
			CopyAll();
		}
	}
	// 通常グラフ-----------------------------------------------------------------------------------
	else if (m_doc.HasData())
	{
		// 表示範囲の値。旧版と同じく、終わりの位置は含まない
		const CHsGraphValueTable	table(m_doc.GetData(), m_doc.GetCfg(), m_doc.GetStart(), m_doc.GetEnd(),
			m_doc.IsDelayEnabled());
		wxString	str;
		if (HsCopyTable(this, table, 0, 0, table.GetRows() - 1, table.GetCols() - 1, str))
		{
			HsUi().SetClipboard(str);
		}
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::CopyAll
// [機能]	情報か結果の画面の「全コピー」。結果の画面はかかった時間も表示する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::CopyAll()
{
	wxStopWatch	watch;
	if (GetView() == VIEW_INFO)
	{
		if (m_pInfo->HasGrid())
		{
			m_pInfo->GetActiveGrid().CopyAll(true);
		}
	}
	else if (GetView() == VIEW_RESULT && m_pResult->GetActiveGrid().CopyAll(m_bIncludeFixed))
	{
		SetStatusText(wxString::Format("%gsec", watch.Time() / 1000.0), STATUS_MESSAGE);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OnAbout
// [機能]	バージョン情報のイベント
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::OnAbout()
{
	CAboutDlg	dlg(this);
	HsUi().ShowModal(dlg);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OnPluginInfo
// [機能]	プラグイン情報のイベント
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::OnPluginInfo()
{
	CPluginInfoDlg	dlg(this);
	if (HsUi().ShowModal(dlg) != wxID_OK)
	{
		return;
	}
	const CHsStringArray	astrOrder	= dlg.GetOrder();
	HsImportSetOrder(astrOrder);		// 以後の読込みにすぐ効く
	m_settings.m_strPluginOrder = JoinPluginOrder(astrOrder);
	m_settings.Save();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OnHelp
// [機能]	説明(<EXEのフォルダー>\help\index.html。日本語でなければ help\en)を開く。なければ旧版と同じ <EXE名>.pdf。どちらもなければ知らせる
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::OnHelp()
{
	const wxString	strExe	= wxStandardPaths::Get().GetExecutablePath();
	const wxString	strHelp	= HsHelpFile(wxFileName(strExe).GetPath());
	wxFileName		pdf(strExe);
	pdf.SetExt("pdf");
	const wxString	strPath	= wxFileExists(strHelp) || !pdf.FileExists() ? strHelp : pdf.GetFullPath();
	if (!wxFileExists(strPath) || !HsUi().OpenDocument(strPath))
	{
		HsUi().Message(this, U("ヘルプのファイルがありません。") + "\n" + strPath, wxICON_EXCLAMATION);
	}
}
