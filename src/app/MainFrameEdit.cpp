//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	MainFrameEdit.cpp
//	目的		:	メインウィンドウのデータの編集
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "MainFrame.h"

#include <wx/stopwatch.h>
#include <wx/utils.h>

#include "Dialogs.h"
#include "EditDlgs.h"
#include "MargeDlg.h"
#include "Progress.h"
#include "UiHost.h"
#include "WxText.h"

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::ReportEditError
// [機能]	データの編集の失敗の理由を表示する
// [引数]	eResult	: 編集の結果
// [戻値]	なし
// [備考]	成功、対象なし、中止は何も表示しない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::ReportEditError(EHsEditResult eResult)
{
	const char*	psz	= "処理できませんでした。";
	switch (eResult)
	{
	case EHsEditResult::Ok:
	case EHsEditResult::NothingToDo:
	case EHsEditResult::Canceled:		return;
	case EHsEditResult::NoMemory:		psz = "メモリが足りません。";										break;
	case EHsEditResult::TooLarge:		psz = "データが大きすぎます。";										break;
	case EHsEditResult::SplitBitGroup:	psz = "接点データの組の途中には挿入できません。";					break;
	case EHsEditResult::AllRemoved:		psz = "すべてのデータが除かれるため、除去できません。";				break;
	default:							break;
	}
	HsUi().Message(this, U(psz), wxICON_EXCLAMATION);
}

//---------------------------------------------------------------------------------------------------------------------
//	ファイルのマージ
//---------------------------------------------------------------------------------------------------------------------

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OnMargeFile
// [機能]	「ファイルのマージ」のイベント。別のファイルのチャンネルを、読み取り線の位置を合わせて追加する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::OnMargeFile()
{
	// 追加データと位置の指定-----------------------------------------------------------------------
	CommitEdits();
	CBusyFlag	busy(m_bBusy);
	CMargeDlg	dlg(this, m_doc.GetData(), m_settings);
	if (HsUi().ShowModal(dlg) != wxID_OK || !dlg.HasAddData())		// 旧版は、追加データがなければ取消と同じ
	{
		return;
	}
	// マージ---------------------------------------------------------------------------------------
	HsMargeResult	result;
	{
		wxBusyCursor	cursor;
		CProgressBox	progress(this, U("データをマージ中"),
			wxString::Format(U("%s へデータ結合中"), wxString::FromUTF8(m_doc.GetPath().GetData())), &CUiHost::OnEditProgress);
		result = m_doc.Marge(dlg.GetAddData(), dlg.GetGraph().GetLine(0), dlg.GetGraph().GetLine(1), &progress);
	}
	// 失敗の通知-----------------------------------------------------------------------------------
	switch (result.eResult)
	{
	case EHsEditResult::Ok:
		break;
	case EHsEditResult::NothingToDo:
		HsUi().Message(this, U("追加するチャンネルがありません。追加データのTAGは、すべて現在のデータにあります。"),
			wxICON_INFORMATION);
		return;
	case EHsEditResult::OutOfRange:
		HsUi().Message(this, U("読み取り線の位置がデータの範囲外です。"), wxICON_EXCLAMATION);
		return;
	default:
		ReportEditError(result.eResult);
		return;
	}
	// 追加した数の通知-----------------------------------------------------------------------------
	SwitchView(VIEW_INFO);
	wxString	str	= wxString::Format(U("%d チャンネルを追加しました。"), result.nAdded);
	if (result.nSameTag > 0)
	{
		str += "\n" + wxString::Format(U("同じTAGがある %d チャンネルは追加していません。"), result.nSameTag);
	}
	HsUi().Message(this, str, wxICON_INFORMATION);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::CanDeleteRange
// [機能]	表示範囲の削除が選べるか調べる
// [引数]	なし
// [戻値]	true:選べる、false:選べない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CMainFrame::CanDeleteRange() const
{
	// 旧版と同じく、全域表示では選べない。
	// 全点が除かれる範囲でも選べる(選んだときに、除けないことを知らせる)
	return m_doc.GetData().GetSteps() > m_doc.GetEnd() - m_doc.GetStart() + 1
		&& CHsDataEdit::CheckDeleteRange(m_doc.GetData(), m_doc.GetStart(), m_doc.GetEnd())
			!= EHsEditResult::OutOfRange;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OnDeleteRange
// [機能]	「現在表示範囲を削除」のイベント
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::OnDeleteRange()
{
	CommitEdits();
	CBusyFlag		busy(m_bBusy);
	// 削除できるかのチェックと確認-----------------------------------------------------------------
	const int64_t	nStart	= m_doc.GetStart();
	const int64_t	nEnd	= m_doc.GetEnd();
	const EHsEditResult	eCheck	= CHsDataEdit::CheckDeleteRange(m_doc.GetData(), nStart, nEnd);
	if (eCheck == EHsEditResult::AllRemoved)
	{
		ReportEditError(eCheck);
		return;
	}
	if (eCheck != EHsEditResult::Ok
		|| !HsUi().ConfirmNo(this, U("現在の表示範囲を削除します\nよろしいですか？")))
	{
		return;
	}
	// 削除-----------------------------------------------------------------------------------------
	EHsEditResult	eResult;
	{
		wxBusyCursor	cursor;
		CProgressBox	progress(this, U("表示範囲の削除"), wxString(), &CUiHost::OnEditProgress);
		eResult = m_doc.DeleteRange(nStart, nEnd, &progress);
	}
	ReportEditError(eResult);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OnAddBlank
// [機能]	「ブランクデータを追加」のイベント
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::OnAddBlank()
{
	// ステップ数の入力と確認-----------------------------------------------------------------------
	CommitEdits();
	CBusyFlag					busy(m_bBusy);
	const CNumberDlg::SField	field	= { "追加するステップ数", 0, 0, INT32_MAX };
	CNumberDlg					dlg(this, "ブランクステップを追加する", &field, 1, "OK", "ｷｬﾝｾﾙ", true);
	if (HsUi().ShowModal(dlg) != wxID_OK)
	{
		return;
	}
	const int	nSteps	= dlg.GetValue(0);
	if (nSteps < 1
		|| !HsUi().ConfirmNo(this, wxString::Format(U("%dステップのブランクデータを追加します。よろしいですか？"), nSteps)))
	{
		return;
	}
	// 追加-----------------------------------------------------------------------------------------
	EHsEditResult	eResult;
	{
		wxBusyCursor	cursor;
		CProgressBox	progress(this, U("ブランクデータの追加"), wxString(), &CUiHost::OnEditProgress);
		eResult = m_doc.AppendBlank(nSteps, &progress);
	}
	ReportEditError(eResult);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OnAddChannel
// [機能]	「データチャンネルを追加」のイベント
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::OnAddChannel()
{
	// 条件の入力-----------------------------------------------------------------------------------
	CommitEdits();
	CBusyFlag			busy(m_bBusy);
	CInsertChannelDlg	dlg(this, m_doc.GetData());
	if (HsUi().ShowModal(dlg) != wxID_OK)
	{
		return;
	}
	// 追加-----------------------------------------------------------------------------------------
	const int		nChannels	= m_doc.GetData().GetChannels();
	EHsEditResult	eResult;
	{
		wxBusyCursor	cursor;
		CProgressBox	progress(this, U("チャンネルデータの追加"), U("データ追加中"), &CUiHost::OnEditProgress);
		eResult = m_doc.InsertChannels(dlg.GetAfter(), dlg.GetType(), dlg.GetCount(), &progress);
	}
	// 覚えているチャンネル番号を、挿入した分だけずらす---------------------------------------------
	if (eResult == EHsEditResult::Ok)
	{
		const int	nAt		= CHsDataEdit::InsertPos(dlg.GetAfter(), nChannels);
		const auto	Shift	= [&](int& nCh) { nCh = HsShiftChannel(nCh, nAt, dlg.GetCount(), nChannels); };
		Shift(m_nNoDataCh);
		Shift(m_autoCond.nItem);
		Shift(m_autoValueCond.nItem);
		for (int64_t i = 0; i < m_aAutoMulti.GetSize(); ++i)
		{
			Shift(m_aAutoMulti[i].nItem);
		}
	}
	ReportEditError(eResult);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OnRemoveNoData
// [機能]	「欠測データ除去」のイベント
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::OnRemoveNoData()
{
	// 条件の入力-----------------------------------------------------------------------------------
	CommitEdits();
	CBusyFlag	busy(m_bBusy);
	CNoDataDlg	dlg(this, m_doc.GetData(), m_nNoDataCh, m_dNoData);
	if (HsUi().ShowModal(dlg) != wxID_OK)
	{
		return;
	}
	m_nNoDataCh	= dlg.GetChannel();
	m_dNoData	= dlg.GetThreshold();
	if (m_nNoDataCh < 0)		// 旧版は、未選択なら何もしない
	{
		return;
	}
	// 除去-----------------------------------------------------------------------------------------
	wxStopWatch		watch;
	EHsEditResult	eResult;
	{
		wxBusyCursor	cursor;
		CProgressBox	progress(this, U("欠測データの削除"), wxString(), &CUiHost::OnEditProgress);
		eResult = m_doc.RemoveNoData(m_nNoDataCh, m_dNoData, &progress);
	}
	if (eResult == EHsEditResult::Ok)
	{
		SetStatusText(wxString::Format(U("欠測データ削除所要時間=%gsec."), watch.Time() / 1000.0), STATUS_MESSAGE);
	}
	ReportEditError(eResult);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::GetExtChannel
// [機能]	拡張情報の対象のチャンネルを返す
// [引数]	なし
// [戻値]	チャンネル番号。情報の画面のチャンネル情報の表でなければ、また見出しやデータの範囲外なら -1
// [備考]	複数を選んでいるときは最初の1つ
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CMainFrame::GetExtChannel()
{
	if (GetView() != VIEW_INFO || m_pInfo->GetPage() != INFO_CHANNEL)
	{
		return -1;
	}
	// 表の行 0 は見出し
	const int64_t	nCh	= m_pInfo->GetGrid(INFO_CHANNEL).GetCurrentRow() - 1;
	return nCh >= 0 && nCh < m_doc.GetData().GetChannels() ? static_cast<int>(nCh) : -1;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OnChannelExt
// [機能]	「拡張情報」のイベント
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::OnChannelExt()
{
	CommitEdits();
	const int	nCh	= GetExtChannel();
	if (nCh < 0)
	{
		return;
	}
	CBusyFlag			busy(m_bBusy);
	const CHsScaleData&	channel	= m_doc.GetData().GetChannel(nCh);
	CExtInfoDlg			dlg(this, wxString::FromUTF8(channel.GetTagName().GetData()), channel.GetExt());
	if (HsUi().ShowModal(dlg) == wxID_OK)
	{
		m_doc.SetChannelExt(nCh, dlg.GetExt());
		m_pSeismic->Invalidate();		// 位置や震源が変わると、観測点も変わる
	}
}
