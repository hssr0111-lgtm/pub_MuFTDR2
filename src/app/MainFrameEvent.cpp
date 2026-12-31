//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	MainFrameEvent.cpp
//	目的		:	イベント一覧の処理(作成、行の区間の表示、前後のイベントへの移動)
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "MainFrame.h"

#include <wx/utils.h>

#include "EventListDlg.h"
#include "Progress.h"
#include "UiHost.h"
#include "WxText.h"

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OnEventList
// [機能]	「イベント一覧」のイベント。条件を聞いて一覧を作り、結果の画面のページを出す
// [引数]	なし
// [戻値]	なし
// [備考]	中止や失敗では、前の一覧を保つ
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::OnEventList()
{
	if (m_bBusy || !m_doc.HasData())
	{
		return;
	}
	// 条件の入力-----------------------------------------------------------------------------------
	CAnalysisState&	anal	= m_doc.Anal();
	CEventListDlg	dlg(this, m_doc.GetData(), anal.eventCond);
	if (HsUi().ShowModal(dlg) != wxID_OK)
	{
		return;
	}
	anal.eventCond = dlg.GetCond();
	// 一覧の作成-----------------------------------------------------------------------------------
	EHsAnalResult	eResult;
	{
		CBusyFlag		busy(m_bBusy);
		wxBusyCursor	cursor;
		CProgressBox	progress(this, U("イベント一覧作成中"), wxString(), &CUiHost::OnAnalProgress);
		eResult = m_doc.RunEventList(&progress);
	}
	if (eResult == EHsAnalResult::NoMemory)
	{
		HsUi().Message(this, U("メモリが足りません。"), wxICON_EXCLAMATION);
	}
	if (eResult != EHsAnalResult::Ok)
	{
		return;
	}
	m_pResult->SelectPage(RESULT_EVENT);
	SwitchView(VIEW_RESULT);
	const int64_t	nCount	= anal.event.aEvent.GetSize();
	SetStatusText(wxString::Format(U("イベント %lld 件"), static_cast<long long>(nCount)), STATUS_MESSAGE);
	if (anal.event.bTruncated)
	{
		HsUi().Message(this, wxString::Format(U("イベントが %lld 件を超えたため、超えた分は捨てました。"),
			static_cast<long long>(nCount)), wxICON_EXCLAMATION);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::GoToEvent
// [機能]	一覧の表の行の区間を、グラフの画面に表示する
// [引数]	nRow	: 表の行番号(0 は見出し)
// [戻値]	なし
// [備考]	区間のない行は何もしない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::GoToEvent(int64_t nRow)
{
	if (IsLocked() || nRow < 1 || nRow > m_doc.Anal().event.aEvent.GetSize())
	{
		return;
	}
	SwitchView(VIEW_GRAPH);		// 表示範囲は、操作中の面を1面にしてから変える
	m_doc.ShowEvent(nRow - 1);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::JumpEvent
// [機能]	表示範囲の中央を基準に、前後のイベントへ移る
// [引数]	bNext	: true:次、false:前
// [戻値]	なし
// [備考]	なければ知らせる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::JumpEvent(bool bNext)
{
	const bool	bMoved	= m_doc.ShowEvent(m_doc.FindEvent(bNext));
	SetStatusText(bMoved ? wxString() : U(bNext ? "この先にイベントはありません" : "この前にイベントはありません"), STATUS_MESSAGE);
}
