//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	MainFrameLine.cpp
//	目的		:	メインウィンドウの読み取り線の読込と保存、追加、移動の設定、自動追加
//	作成		:	2026/12/25	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "MainFrame.h"

#include <algorithm>
#include <cmath>

#include <wx/utils.h>

#include "AutoLineDlgs.h"
#include "Dialogs.h"
#include "Progress.h"
#include "UiHost.h"
#include "WxText.h"

namespace
{
	constexpr char	RLP_FILTER[]	= "読み取り線設定ファイル(*.rlp)|*.rlp|All Files(*.*)|*.*";	// 読み取り線の選択のフィルター
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::LoadReadLines
// [機能]	読み取り線のファイルを読み込んで反映する
// [引数]	strPath	: ファイルのパス
// [戻値]	true:成功、false:データがないか、読めない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CMainFrame::LoadReadLines(const wxString& strPath)
{
	if (!m_doc.HasData() || !m_doc.GetLines().Load(strPath.utf8_str(), m_doc.GetData().GetSteps()))
	{
		return false;
	}
	m_doc.NotifyLines();
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::SaveReadLines
// [機能]	読み取り線をファイルに保存する
// [引数]	strPath	: ファイルのパス
// [戻値]	true:成功、false:失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CMainFrame::SaveReadLines(const wxString& strPath)
{
	return m_doc.GetLines().Save(strPath.utf8_str());
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OnOpenLines
// [機能]	「読み取り線を開く」のイベント
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::OnOpenLines()
{
	const wxString	strPath	= HsAskFile(this, "読み取り線を開く", RLP_FILTER, DataDir(), false, "rlp");
	if (!strPath.empty() && !LoadReadLines(strPath))
	{
		HsUi().Message(this, U("ファイルを開けません。") + "\n" + strPath, wxICON_EXCLAMATION);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OnSaveLines
// [機能]	「読み取り線保存」のイベント
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::OnSaveLines()
{
	const wxString	strPath	= HsAskFile(this, "読み取り線を保存する", RLP_FILTER, DataDir(), true, "rlp");
	if (!strPath.empty() && !SaveReadLines(strPath))
	{
		HsUi().Message(this, U("保存できません。") + "\n" + strPath, wxICON_EXCLAMATION);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::AddMultiLines
// [機能]	先頭の読み取り線を基準に、等間隔で読み取り線を追加する
// [引数]	nOffset	: 基準の線からのずれ[ステップ]
//			nRange	: 追加する範囲[ステップ]。0は最後まで
//			nStep	: 間隔[ステップ]
// [戻値]	true:追加した、false:線がないか、範囲がデータを越える
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CMainFrame::AddMultiLines(int64_t nOffset, int64_t nRange, int64_t nStep)
{
	CHsReadLine&	lines	= m_doc.GetLines();
	const int64_t	nSteps	= m_doc.GetData().GetSteps();
	if (lines.GetSize() == 0 || !CHsReadLine::CheckRange(lines.GetAt(0), nOffset, nRange, nSteps)
		|| !lines.AddMulti(nOffset, nRange, nStep, nSteps))
	{
		HsUi().Message(this, U("設定範囲がデータ範囲を越えています"), wxICON_EXCLAMATION);
		return false;
	}
	m_doc.NotifyLines();
	m_pResult->SelectPage(RESULT_READ_LINE);
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OnAddMulti
// [機能]	「等間隔で追加」のイベント。値を聞いて追加する
// [引数]	なし
// [戻値]	なし
// [備考]	読み取り線がなければ何もしない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::OnAddMulti()
{
	if (m_doc.GetLines().GetSize() == 0)
	{
		return;
	}
	// 入力欄と範囲---------------------------------------------------------------------------------
	const int64_t	nPos	= m_doc.GetLines().GetAt(0);
	const int		nMax	= HsClampInt(m_doc.GetData().GetSteps());
	const CNumberDlg::SField	aField[]	=
	{
		{ "オフセット(データNo.)",			m_nAddOffset,	HsClampInt(-nPos),	HsClampInt(nMax - nPos)	},
		{ "追加範囲(データNo.、0で最後まで)",	m_nAddRange,	0,					nMax					},
		{ "追加間隔(データNo.)",				m_nAddStep,		1,					nMax					},
	};
	CNumberDlg	dlg(this, "複数データ読取り間隔設定", aField, 3);
	if (HsUi().ShowModal(dlg) != wxID_OK)
	{
		return;
	}
	m_nAddOffset	= dlg.GetValue(0);
	m_nAddRange		= dlg.GetValue(1);
	m_nAddStep		= std::max(dlg.GetValue(2), 1);
	AddMultiLines(m_nAddOffset, m_nAddRange, m_nAddStep);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::SetJump
// [機能]	読み取り線の移動の設定を変える
// [引数]	eType	: 移動先の画面内の位置
//			nOffset	: オフセット
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::SetJump(EHsJumpType eType, int64_t nOffset)
{
	m_eJumpType		= eType;
	m_nJumpOffset	= nOffset;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OnJumpSetup
// [機能]	「読み取り線移動設定」のイベント
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::OnJumpSetup()
{
	CJumpDlg	dlg(this, static_cast<int>(m_eJumpType), m_nJumpOffset);
	if (HsUi().ShowModal(dlg) == wxID_OK)
	{
		SetJump(static_cast<EHsJumpType>(dlg.GetType()), dlg.GetOffset());
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::GetAutoLineStart
// [機能]	検索や削除を始める位置を求める
// [引数]	bFromCursor	: true:マウスの位置から、false:先頭から
//			nFrom		: 開始位置(ステップ)の格納先
// [戻値]	true:成功、false:「現在位置」が必要でマウスがグラフの外
// [備考]	旧版と同じく、OK を押した後のマウスの位置を使う
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CMainFrame::GetAutoLineStart(bool bFromCursor, int64_t& nFrom)
{
	nFrom = 0;
	if (!bFromCursor)
	{
		return true;
	}
	wxPoint			pt;
	CGraphView&		graph	= GetGraph();
	const wxSize	size	= graph.GetClientSize();
	if (!HsUi().GetMousePos(graph, pt) || size.x <= 0 || !wxRect(size).Contains(pt))
	{
		return false;
	}
	// 画面の横の位置を、表示範囲のステップに直す
	const double	dRange	= static_cast<double>(m_doc.GetEnd() - m_doc.GetStart());
	nFrom = m_doc.GetStart() + std::llround(static_cast<double>(pt.x) * dRange / size.x);
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::ShowAutoLines
// [機能]	追加した読み取り線を画面に反映して、読み取り線のページを出す
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::ShowAutoLines()
{
	m_doc.NotifyLines();
	m_pResult->SelectPage(RESULT_READ_LINE);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::DeleteAutoLines
// [機能]	指定位置より後の読み取り線を消して、画面に反映する
// [引数]	nFrom	: 開始位置(ステップ)
// [戻値]	なし
// [備考]	消す線がなければ何もしない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::DeleteAutoLines(int64_t nFrom)
{
	if (HsDeleteReadLinesAfter(m_doc.GetLines(), nFrom))
	{
		ShowAutoLines();
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::ShowAutoLineResult
// [機能]	自動追加の検索の結果に応じて、追加した線を反映するか、知らせる
// [引数]	eResult	: 検索の結果
// [戻値]	なし
// [備考]	成功とメモリー不足以外は何もしない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::ShowAutoLineResult(EHsAutoLineResult eResult)
{
	if (eResult == EHsAutoLineResult::NoMemory)
	{
		HsUi().Message(this, U("メモリが足りません。"), wxICON_EXCLAMATION);
	}
	else if (eResult == EHsAutoLineResult::Ok)
	{
		ShowAutoLines();
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OnAutoLine
// [機能]	「自動追加」「自動追加(指定値)」のイベント
// [引数]	bValue	: true:指定値の検索
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::OnAutoLine(bool bValue)
{
	// 条件の入力-----------------------------------------------------------------------------------
	CommitEdits();
	CBusyFlag		busy(m_bBusy);
	HsAutoLineCond&	cond	= bValue ? m_autoValueCond : m_autoCond;
	CAutoLineDlg	dlg(this, m_doc.GetData(), cond, bValue, m_settings);
	const bool		bOk		= HsUi().ShowModal(dlg) == wxID_OK;
	RefreshHistoryMenus();		// 画面の中で読み書きしたファイル
	if (!bOk)
	{
		return;
	}
	// 開始位置-------------------------------------------------------------------------------------
	cond = dlg.GetCond();
	const bool	bDelete	= dlg.IsDeleteAfter();
	int64_t		nFrom	= 0;
	if (!GetAutoLineStart(cond.bFromCursor || bDelete, nFrom))
	{
		return;
	}
	// 指定位置より後の削除-------------------------------------------------------------------------
	if (bDelete)
	{
		DeleteAutoLines(nFrom);
		return;
	}
	// 検索と追加-----------------------------------------------------------------------------------
	CHsReadLine&		lines	= m_doc.GetLines();
	EHsAutoLineResult	eResult;
	{
		wxBusyCursor	cursor;
		CProgressBox	progress(this, U("検索中"), wxString(), &CUiHost::OnEditProgress);
		eResult = bValue
			? HsAutoLineSearchValue(m_doc.GetData(), cond, nFrom, m_doc.IsDelayEnabled(), lines, &progress)
			: HsAutoLineSearch(m_doc.GetData(), cond, nFrom, m_doc.IsDelayEnabled(), lines, &progress);
	}
	ShowAutoLineResult(eResult);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OnAutoLineMulti
// [機能]	「自動追加(連続)」のイベント
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::OnAutoLineMulti()
{
	// 条件の入力-----------------------------------------------------------------------------------
	CommitEdits();
	CBusyFlag			busy(m_bBusy);
	CAutoLineMultiDlg	dlg(this, m_doc.GetData(), m_aAutoMulti, m_settings);
	const bool			bOk	= HsUi().ShowModal(dlg) == wxID_OK;
	RefreshHistoryMenus();
	if (!bOk)
	{
		return;
	}
	// 開始位置-------------------------------------------------------------------------------------
	dlg.GetConds(m_aAutoMulti);
	const bool	bDelete	= dlg.IsDeleteAfter();
	int64_t		nFrom	= 0;
	if (m_aAutoMulti.GetSize() == 0 || !GetAutoLineStart(m_aAutoMulti[0].bFromCursor || bDelete, nFrom))
	{
		return;
	}
	// 指定位置より後の削除-------------------------------------------------------------------------
	if (bDelete)
	{
		DeleteAutoLines(nFrom);
		return;
	}
	// 検索と追加-----------------------------------------------------------------------------------
	CHsReadLine&		lines	= m_doc.GetLines();
	EHsAutoLineResult	eResult;
	{
		wxBusyCursor	cursor;
		CProgressBox	progress(this, U("検索中"), wxString(), &CUiHost::OnEditProgress);
		eResult = HsAutoLineSearchMulti(m_doc.GetData(), m_aAutoMulti, nFrom, m_doc.IsDelayEnabled(), lines, &progress);
	}
	ShowAutoLineResult(eResult);
}
