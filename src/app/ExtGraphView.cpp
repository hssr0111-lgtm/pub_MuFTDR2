//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	ExtGraphView.cpp
//	目的		:	詳細グラフのウィンドウ
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "ExtGraphView.h"

#include <cmath>

#include <wx/dcbuffer.h>
#include <wx/dcmemory.h>
#include <wx/filename.h>
#include <wx/settings.h>
#include <wx/stdpaths.h>

#include "ExtGraphRenderer.h"
#include "SetupExtGraphDlg.h"
#include "UiHost.h"
#include "WxText.h"

namespace
{
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	JoinPath
	// [機能]	フォルダーとファイル名をつなぐ
	// [引数]	strDir	: フォルダー
	//			strName	: ファイル名
	// [戻値]	フルパス
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString JoinPath(const wxString& strDir, const wxString& strName)
	{
		return wxFileName(strDir, strName).GetFullPath();
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CExtGraphView::CExtGraphView
// [機能]	詳細グラフのウィンドウを作り、イベントを結び付ける
// [引数]	pParent			: 親ウィンドウ
//			nViewMode		: HS_EXT_VIEW_NORMAL か HS_EXT_VIEW_READLINE
//			doc				: 表示する文書
//			nTimeMode		: X軸の単位。2つの表示で共有し、呼び出し元が持つ
//			nStartOverride	: 設定の画面で指定した時間軸の開始位置(データ番号)。負なら文書の表示開始位置を使う
//			strIniPath		: INIのパス。空なら、既定の .grp はINIのフォルダーを探さず、保存もしない
//			strExeDir		: EXE のフォルダー。空なら実行中の EXE のフォルダー
// [戻値]	なし
// [備考]	nStartOverride は、呼び出し元が通常グラフを表示するときとデータを開くときに -1 にする
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CExtGraphView::CExtGraphView(wxWindow* pParent, int nViewMode, const CMuFTDRDoc& doc, int& nTimeMode,
	int64_t& nStartOverride, const wxString& strIniPath, const wxString& strExeDir)
	: wxWindow(pParent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxFULL_REPAINT_ON_RESIZE)
	, m_doc(doc)
	, m_nViewMode(nViewMode)
	, m_nTimeMode(nTimeMode)
	, m_nStartOverride(nStartOverride)
	, m_strIniDir(strIniPath.empty() ? wxString() : wxFileName(strIniPath).GetPath())
	, m_strExeDir(!strExeDir.empty() ? strExeDir
		: wxFileName(wxStandardPaths::Get().GetExecutablePath()).GetPath())
	, m_graph(wxSystemSettings::GetFont(wxSYS_DEFAULT_GUI_FONT).GetFaceName().utf8_str())
{
	SetBackgroundStyle(wxBG_STYLE_PAINT);
	Bind(wxEVT_PAINT, &CExtGraphView::OnPaint, this);
	Bind(wxEVT_SIZE, &CExtGraphView::OnSize, this);
	Bind(wxEVT_DPI_CHANGED, &CExtGraphView::OnDpiChanged, this);
	Bind(wxEVT_LEFT_DOWN, &CExtGraphView::OnMouseDown, this);
	Bind(wxEVT_RIGHT_DOWN, &CExtGraphView::OnMouseDown, this);
	Bind(wxEVT_CONTEXT_MENU, &CExtGraphView::OnContextMenu, this);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CExtGraphView::DefaultName
// [機能]	表示の種類に応じた、既定の .grp のファイル名を返す
// [引数]	なし
// [戻値]	ファイル名
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxString CExtGraphView::DefaultName() const
{
	return m_nViewMode == HS_EXT_VIEW_READLINE ? "default_ext2.grp" : "default.grp";
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CExtGraphView::ReloadDefault
// [機能]	既定の .grp を読み直す
// [引数]	なし
// [戻値]	なし
// [備考]	起動時と、データを開くたびに呼ぶ(再読込では呼ばない)
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CExtGraphView::ReloadDefault()
{
	// utf8_str() は元の文字列を参照することがあるので、文字列を残しておく
	const wxString	strIni	= m_strIniDir.empty() ? wxString() : JoinPath(m_strIniDir, DefaultName());
	const wxString	strExe	= JoinPath(m_strExeDir, DefaultName());
	const wxScopedCharBuffer	ini	= strIni.utf8_str();
	const wxScopedCharBuffer	exe	= strExe.utf8_str();
	m_graph.LoadDefault(m_strIniDir.empty() ? nullptr : ini.data(), exe.data(), m_nViewMode, m_nTimeMode);
	UpdateView(true);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CExtGraphView::LoadGrp
// [機能]	.grp を読んで反映する(履歴から開くとき)
// [引数]	strPath	: .grp のパス
// [戻値]	true:成功、false:読めない(何も変えない)
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CExtGraphView::LoadGrp(const wxString& strPath)
{
	if (!m_graph.LoadFile(strPath.utf8_str(), m_nViewMode, m_nTimeMode))
	{
		return false;
	}
	UpdateView(true);
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CExtGraphView::SaveDefault
// [機能]	既定の .grp をINIのフォルダーに書く。INIを使わないときは何もしない
// [引数]	なし
// [戻値]	true:成功か何もしない、false:書けない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CExtGraphView::SaveDefault() const
{
	return m_strIniDir.empty()
		|| m_graph.SaveFile(JoinPath(m_strIniDir, DefaultName()).utf8_str(), m_nTimeMode, false);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CExtGraphView::ShowSetupDialog
// [機能]	設定の画面を開き、OKなら反映して既定の .grp を保存する
// [引数]	target	: 設定の画面に渡す、設定の受け渡し先
// [戻値]	wxID_OK か wxID_CANCEL。データがなければ開かず wxID_CANCEL
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CExtGraphView::ShowSetupDialog(IExtGraphCfgTarget& target)
{
	// データと、今の開始位置-----------------------------------------------------------------------
	const CHsDataMF*	pData	= GetDrawData();
	if (!pData)
	{
		return wxID_CANCEL;
	}
	const int64_t		nStart	= m_nStartOverride >= 0 ? m_nStartOverride : m_doc.GetStart();
	// 親をこの窓にすると、閉じた後もこの窓に WS_EX_CONTROLPARENT が残る。子のコントロールがないので、
	// Tab や矢印のキーで移動先を探す処理(GetNextDlgTabItem)が終わらなくなる
	CSetupExtGraphDlg	dlg(wxGetTopLevelParent(this), *pData, m_graph, m_nViewMode, m_nTimeMode, nStart, target);
	if (HsUi().ShowModal(dlg) != wxID_OK)
	{
		return wxID_CANCEL;
	}
	// 設定を取り込む。開始位置は、変えたときだけ指定にする-----------------------------------------
	m_graph		= dlg.GetGraph();
	m_nTimeMode	= dlg.GetTimeMode();
	if (dlg.GetStartPos() != nStart)
	{
		m_nStartOverride = dlg.GetStartPos();
	}
	// 描き直して、既定の .grp を保存する-----------------------------------------------------------
	UpdateView(true);
	if (!SaveDefault())
	{
		HsUi().Message(this, U("既定の設定を保存できません。") + "\n"
			+ JoinPath(m_strIniDir, DefaultName()), wxICON_EXCLAMATION);
	}
	return wxID_OK;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CExtGraphView::GetDrawData
// [機能]	描く対象のデータを返す
// [引数]	なし
// [戻値]	文書のデータ。チャンネルかステップがなければ nullptr
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
const CHsDataMF* CExtGraphView::GetDrawData() const
{
	const CHsDataMF&	data	= m_doc.GetData();
	return data.GetChannels() > 0 && data.GetAbsSteps() > 0 ? &data : nullptr;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CExtGraphView::GetContext
// [機能]	描画に使う表示の状態を作る
// [引数]	なし
// [戻値]	表示の種類、X軸の単位、開始位置、読み取り線
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsExtGraphContext CExtGraphView::GetContext() const
{
	CHsExtGraphContext	context;
	context.nViewMode	= m_nViewMode;
	context.nTimeMode	= m_nTimeMode;
	context.nViewStart	= m_nStartOverride >= 0 ? m_nStartOverride : m_doc.GetStart();
	context.pReadLine	= &m_doc.GetLines();
	return context;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CExtGraphView::UpdateView
// [機能]	表示し直す
// [引数]	bData	: true:データの値や名前が変わったので、図を描き直す
// [戻値]	なし
// [備考]	大きさ、単位、起点、読み取り線の変化は、描くときに調べる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CExtGraphView::UpdateView(bool bData)
{
	if (bData)
	{
		m_bDirty = true;
	}
	Refresh(false);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CExtGraphView::IsStale
// [機能]	描いた内容から、単位、データの大きさ、起点、読み取り線が変わったかを調べる
// [引数]	なし
// [戻値]	true:描き直しが必要
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CExtGraphView::IsStale() const
{
	const CHsDataMF&	data	= m_doc.GetData();
	if (m_nDrawnUnit != m_nTimeMode || m_nDrawnSteps != data.GetAbsSteps() || m_nDrawnChannels != data.GetChannels())
	{
		return true;
	}
	// 通常の表示は、開始位置だけを比べる-----------------------------------------------------------
	const CHsExtGraphContext	context	= GetContext();
	if (m_nViewMode != HS_EXT_VIEW_READLINE)
	{
		return m_nDrawnStart != context.nViewStart;
	}
	// 読取り線の表示は、読み取り線の本数と位置を比べる---------------------------------------------
	const CHsReadLine&	lines	= m_doc.GetLines();
	if (lines.GetSize() != m_anDrawnLine.GetSize())
	{
		return true;
	}
	for (int64_t i = 0; i < lines.GetSize(); ++i)
	{
		if (lines.GetAt(i) != m_anDrawnLine[i])
		{
			return true;
		}
	}
	return false;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CExtGraphView::EnsureBitmap
// [機能]	図のビットマップを最新にする。必要なときだけ描き直す
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CExtGraphView::EnsureBitmap()
{
	// 高DPIでは、実際の pixel の大きさで作る-------------------------------------------------------
	const double	dScale	= GetContentScaleFactor();
	const wxSize	client	= GetClientSize();
	const wxSize	size(static_cast<int>(std::lround(client.x * dScale)), static_cast<int>(std::lround(client.y * dScale)));
	if (size.x <= 0 || size.y <= 0)
	{
		return;
	}
	// 変化がなければ何もしない---------------------------------------------------------------------
	if (!m_bDirty && m_bitmap.IsOk() && m_bitmap.GetWidth() == size.x && m_bitmap.GetHeight() == size.y && !IsStale())
	{
		return;
	}
	if (!m_bitmap.Create(size.x, size.y, 24))
	{
		return;
	}
	// 図を描く-------------------------------------------------------------------------------------
	const CHsExtGraphContext	context	= GetContext();
	{
		wxMemoryDC	dc(m_bitmap);
		RenderExtGraph(dc, wxRect(size), m_graph, GetDrawData(), context, EHsExtBackground::Screen);
	}
	// 描いたときの状態を覚える---------------------------------------------------------------------
	m_bitmap.SetScaleFactor(dScale);
	m_bDirty			= false;
	m_nDrawnUnit		= m_nTimeMode;
	m_nDrawnStart		= context.nViewStart;
	m_nDrawnSteps		= m_doc.GetData().GetAbsSteps();
	m_nDrawnChannels	= m_doc.GetData().GetChannels();
	m_anDrawnLine.RemoveAll();
	for (int64_t i = 0; i < m_doc.GetLines().GetSize(); ++i)
	{
		m_anDrawnLine.Add(m_doc.GetLines().GetAt(i));
	}
	++m_nRenderCount;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CExtGraphView::OnPaint
// [機能]	図のビットマップを画面に描く
// [引数]	event	: 描画のイベント
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CExtGraphView::OnPaint(wxPaintEvent& WXUNUSED(event))
{
	wxAutoBufferedPaintDC	dc(this);
	EnsureBitmap();
	if (m_bitmap.IsOk())
	{
		dc.DrawBitmap(m_bitmap, 0, 0);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CExtGraphView::OnSize
// [機能]	大きさが変わったら描き直す
// [引数]	event	: 大きさのイベント
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CExtGraphView::OnSize(wxSizeEvent& event)
{
	Refresh(false);
	event.Skip();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CExtGraphView::OnDpiChanged
// [機能]	DPI が変わったら図を描き直す
// [引数]	event	: DPI のイベント
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CExtGraphView::OnDpiChanged(wxDPIChangedEvent& event)
{
	UpdateView(true);
	event.Skip();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CExtGraphView::OnMouseDown
// [機能]	押されたら、この窓にフォーカスを移す
// [引数]	event	: マウスのイベント
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CExtGraphView::OnMouseDown(wxMouseEvent& event)
{
	SetFocus();
	event.Skip();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CExtGraphView::OnContextMenu
// [機能]	右クリックメニューを出すように、親へ知らせる(ID_EXTGRAPH_POPUP)
// [引数]	event	: コンテキストメニューのイベント
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CExtGraphView::OnContextMenu(wxContextMenuEvent& WXUNUSED(event))
{
	wxCommandEvent	command(wxEVT_MENU, ID_EXTGRAPH_POPUP);
	command.SetEventObject(this);
	ProcessWindowEvent(command);
}
