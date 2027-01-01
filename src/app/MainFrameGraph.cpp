//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	MainFrameGraph.cpp
//	目的		:	メインウィンドウの詳細グラフ、印刷、図としてのコピー、SVG の保存(地震波形の画面を含む)
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "MainFrame.h"

#include <wx/filename.h>
#include <wx/scopedptr.h>
#include <wx/simplebook.h>

#include "Dialogs.h"
#include "ExtGraphSvg.h"
#include "PrintTable.h"
#include "PrintPreview.h"
#include "Progress.h"
#include "UiHost.h"
#include "WxText.h"
#include "lib/base/HsFile.h"

namespace
{
	constexpr char	GRP_FILTER[]	= "拡張グラフ設定ファイル(*.grp)|*.grp|All Files(*.*)|*.*";	// 詳細グラフの設定の選択のフィルター
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::CreateExtGraphs
// [機能]	詳細グラフと読取り線詳細グラフの画面を作る
// [引数]	strIniPath	: 設定ファイルのパス
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::CreateExtGraphs(const wxString& strIniPath)
{
	m_apExtGraph[0]	= new CExtGraphView(m_pBook, HS_EXT_VIEW_NORMAL, m_doc, m_nExtTimeMode, m_nExtStart, strIniPath);
	m_apExtGraph[1]	= new CExtGraphView(m_pBook, HS_EXT_VIEW_READLINE, m_doc, m_nExtTimeMode, m_nExtStart, strIniPath);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::UpdateExtGraphs
// [機能]	詳細グラフを表示し直す。隠れている画面は、次に表示するときに描く
// [引数]	bData	: true:データの値や名前が変わった
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::UpdateExtGraphs(bool bData)
{
	for (CExtGraphView* pView : m_apExtGraph)
	{
		pView->UpdateView(bData);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::ReloadExtGraphs
// [機能]	詳細グラフの開始位置の上書きをやめて、既定の .grp を読み直す
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::ReloadExtGraphs()
{
	m_nExtStart = -1;
	// X軸の単位は共有するので、後に読む読取り線の設定が残る
	for (CExtGraphView* pView : m_apExtGraph)
	{
		pView->ReloadDefault();
	}
	UpdateExtGraphs();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::SetupExtGraph
// [機能]	表示中の詳細グラフの設定を開く
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::SetupExtGraph()
{
	CBusyFlag		busy(m_bBusy);		// 画面を開いている間にデータが変わらないようにする
	CExtGraphView&	view	= *m_apExtGraph[GetView() == VIEW_GRAPH_LINE_EXT ? 1 : 0];
	view.ShowSetupDialog(*this);
	UpdateExtGraphs();					// 単位を共有するもう一方も
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OpenExtHistory
// [機能]	履歴の .grp を、表示中の詳細グラフに読み込む
// [引数]	strPath	: ファイルのパス
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::OpenExtHistory(const wxString& strPath)
{
	if (!IsExtView(GetView()))
	{
		return;
	}
	// 旧版は、読めなくても何も表示せず、履歴の順も変えない
	m_apExtGraph[GetView() == VIEW_GRAPH_LINE_EXT ? 1 : 0]->LoadGrp(strPath);
	UpdateExtGraphs();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::AskExtGraphPath
// [機能]	詳細グラフの設定ファイルのパスを聞く
// [引数]	pParent	: ダイアログの親
//			bSave	: true:保存先、false:読み込むファイル
// [戻値]	選んだパス。取消は空
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxString CMainFrame::AskExtGraphPath(wxWindow* pParent, bool bSave)
{
	return HsAskFile(pParent, bSave ? "拡張グラフ設定の保存" : "拡張グラフ設定の読み込み", GRP_FILTER, DataDir(), bSave,
		"grp");
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OnExtGraphFile
// [機能]	読み書きした詳細グラフの設定ファイルを履歴に加える
// [引数]	strPath	: ファイルのパス
//			bLoaded	: true:読み込んだ、false:保存した
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::OnExtGraphFile(const wxString& strPath, bool bLoaded)
{
	AddHistory(HISTORY_GRP, strPath);
	// 旧版は、設定の画面で読み込むと、通常グラフの軸の固定を有効にする
	if (bLoaded)
	{
		m_doc.SetLockScale(true);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::TogglePrintAll
// [機能]	操作中の面の全域印刷を切り替える
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::TogglePrintAll()
{
	bool&	bAll	= m_abPrintAll[m_doc.GetActiveGraph()];
	bAll = !bAll;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::FindPreview
// [機能]	開いている印刷プレビューを探す
// [引数]	なし
// [戻値]	プレビュー。なければ nullptr
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsPreviewPanel* CMainFrame::FindPreview() const
{
	for (wxWindow* pChild : GetChildren())
	{
		CHsPreviewPanel*	pPreview	= dynamic_cast<CHsPreviewPanel*>(pChild);
		if (pPreview && !pPreview->IsClosed())
		{
			return pPreview;
		}
	}
	return nullptr;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::NewPrintout
// [機能]	表示中の画面の印刷の内容を作る
// [引数]	なし
// [戻値]	印刷の内容。印刷するものがない画面は nullptr。呼び出し元が破棄する
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsPrintout* CMainFrame::NewPrintout()
{
	CommitEdits();		// 編集中のセルも印刷する
	const EViewType	eView	= GetView();
	// 情報と結果の表-------------------------------------------------------------------------------
	if (eView == VIEW_INFO || eView == VIEW_RESULT)
	{
		CTableView&	table	= eView == VIEW_INFO ? static_cast<CTableView&>(*m_pInfo) : *m_pResult;
		if (!table.HasGrid())
		{
			return nullptr;
		}
		wxString	strTitle	= GetTitle();
		strTitle.EndsWith(" *", &strTitle);
		return new CHsTablePrintout(HsNewGridPrintTable(table.GetActiveGrid()), strTitle);
	}
	// 詳細グラフ-----------------------------------------------------------------------------------
	if (!m_doc.HasData())
	{
		return nullptr;
	}
	const wxString	strPath	= wxString::FromUTF8(m_doc.GetPath().GetData());
	if (eView == VIEW_SEISMIC)
	{
		return m_pSeismic->HasFigure() ? new CHsSeismicPrintout(m_pSeismic->GetContent(), strPath) : nullptr;
	}
	if (IsExtView(eView))
	{
		const CExtGraphView&	view	= *m_apExtGraph[eView == VIEW_GRAPH_LINE_EXT ? 1 : 0];
		return new CHsExtGraphPrintout(view.GetGraph(), view.GetDrawData(), view.GetContext(), strPath);
	}
	// 通常グラフ-----------------------------------------------------------------------------------
	SRenderOption	option;
	option.pLimit		= &m_doc.GetDispLimit();
	option.bDelay		= m_doc.IsDelayEnabled();
	option.nFontSize	= m_settings.m_nPrintFontSize;
	option.pDateStyle	= &m_settings.m_dateStyle;
	option.pOverlay		= m_doc.GetSeismicOverlay(m_doc.GetActiveGraph());
	return new CHsGraphPrintout(m_doc.GetData(), m_doc.GetCfg(), m_doc.GetStart(), m_doc.GetEnd(), option, strPath,
		m_abPrintAll[m_doc.GetActiveGraph()]);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::Print
// [機能]	表示中の画面を印刷する
// [引数]	bPreview	: true:印刷プレビュー
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::Print(bool bPreview)
{
	if (IsLocked() || HsIsCopying())
	{
		return;
	}
	const wxScopedPtr<CHsPrintout>	pPrintout(NewPrintout());
	if (!pPrintout)
	{
		return;
	}
	CBusyFlag	busy(m_bBusy);		// 印刷の画面と進捗の表示がイベントを処理する間、データを変えない
	if (bPreview)
	{
		HsPrintPreview(this, *pPrintout, m_printSettings);
		if (CHsPreviewPanel* pPreview = FindPreview())
		{
			pPreview->UsePageSetting(m_settings.m_nPreviewPages);
		}
	}
	else
	{
		HsPrint(this, *pPrintout, m_printSettings);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::SetupPrinter
// [機能]	プリンターの設定の画面を開く
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::SetupPrinter()
{
	if (IsLocked())
	{
		return;
	}
	CBusyFlag	busy(m_bBusy);
	HsPrinterSetup(this, m_printSettings);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::CopyPicture
// [機能]	表示中のグラフを図としてクリップボードにコピーする
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::CopyPicture()
{
	const EViewType	eView	= GetView();
	if (!m_doc.HasData())
	{
		return;
	}
	// 地震波形-------------------------------------------------------------------------------------
	if (eView == VIEW_SEISMIC)
	{
		if (m_pSeismic->HasFigure())
		{
			HsCopyPagePicture(this, m_pSeismic->GetContent(),
				wxSize(HS_SEISMIC_PAGE_WIDTH, HS_SEISMIC_PAGE_HEIGHT));
		}
	}
	// 詳細グラフ-----------------------------------------------------------------------------------
	else if (IsExtView(eView))
	{
		const CExtGraphView&	view	= *m_apExtGraph[eView == VIEW_GRAPH_LINE_EXT ? 1 : 0];
		HsCopyExtGraphPicture(this, view.GetGraph(), view.GetDrawData(), view.GetContext());
	}
	// 通常グラフ-----------------------------------------------------------------------------------
	else if (IsGraphView(eView))
	{
		SRenderOption	option;
		option.pLimit		= &m_doc.GetDispLimit();
		option.bDelay		= m_doc.IsDelayEnabled();
		option.nFontSize	= m_settings.m_nClipFontSize;
		option.pOverlay		= m_doc.GetSeismicOverlay(m_doc.GetActiveGraph());
		HsCopyGraphPicture(this, m_doc.GetData(), m_doc.GetCfg(), m_doc.GetStart(), m_doc.GetEnd(), option);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::SaveSvg
// [機能]	表示中の詳細グラフか地震波形を SVG のファイルに保存する
// [引数]	なし
// [戻値]	なし
// [備考]	最初の名前は「データの名前_graph.svg」(地震波形は「データの名前_観測点.svg」)、フォルダーはデータと同じ。
//			失敗したときは前のファイルを残す
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::SaveSvg()
{
	const EViewType	eView	= GetView();
	const bool		bSeismic	= eView == VIEW_SEISMIC;
	if (!m_doc.HasData() || !(IsExtView(eView) || (bSeismic && m_pSeismic->HasFigure())))
	{
		return;
	}
	CBusyFlag			busy(m_bBusy);		// 画面を開いている間にデータが変わらないようにする
	const wxFileName	name(ToWx(m_doc.GetPath()));
	const wxString		strPath	= HsAskFile(this, "図を SVG で保存", "SVG(*.svg)|*.svg", name.GetPath(), true, "svg",
		bSeismic ? m_pSeismic->GetSvgName() : name.GetName() + "_graph.svg");
	if (strPath.empty())
	{
		return;
	}
	const CExtGraphView&	view	= *m_apExtGraph[eView == VIEW_GRAPH_LINE_EXT ? 1 : 0];
	CHsByteArray			abSvg;
	CHsSafeFile				safe;
	const bool				bMade	= bSeismic
		? CreatePageSvg(m_pSeismic->GetContent(), HS_SEISMIC_PAGE_WIDTH, HS_SEISMIC_PAGE_HEIGHT, abSvg)
		: CreateExtGraphSvg(view.GetGraph(), view.GetDrawData(), view.GetContext(), abSvg);
	if (!bMade || !safe.Open(strPath.utf8_str()) || !safe.File().Write(abSvg.GetData(), abSvg.GetSize())
		|| safe.Commit() != EHsCommitResult::Ok)
	{
		HsUi().Message(this, wxString::Format(U("%s\nに保存できませんでした。"), strPath), wxICON_EXCLAMATION);
	}
}
