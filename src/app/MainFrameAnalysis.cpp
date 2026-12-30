//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	MainFrameAnalysis.cpp
//	目的		:	解析のメニューの処理(演算処理、統計、複数区間解析、積算、フィルター、2次元頻度)
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "MainFrame.h"

#include <algorithm>

#include <wx/filefn.h>
#include <wx/stopwatch.h>
#include <wx/utils.h>

#include "AnalysisDlgs.h"
#include "Dialogs.h"
#include "FilterListDlg.h"
#include "Progress.h"
#include "UiHost.h"
#include "WxText.h"
#include "core/HsAnalTable.h"
#include "lib/base/HsConv.h"

namespace
{
	constexpr char	FCF_FILTER[]	= "演算処理設定ファイル(*.fcf)|*.fcf|All Files(*.*)|*.*";		// 演算処理の条件の選択のフィルター
	constexpr char	MCC_FILTER[]	= "複数区間解析条件ファイル(*.MCC)|*.MCC|All Files(*.*)|*.*";	// 複数区間解析の条件の選択のフィルター
	constexpr char	IDC_FILTER[]	= "積算条件ファイル(*.IDC)|*.IDC|All Files(*.*)|*.*";			// 積算の条件の選択のフィルター
	constexpr char	STAT_PROGRESS[]	= "データ平均計算中";											// 統計の進捗表示の表題
}

//---------------------------------------------------------------------------------------------------------------------
//	演算処理
//---------------------------------------------------------------------------------------------------------------------

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::LoadFormula
// [機能]	演算処理の条件を読み込み、履歴に加える
// [引数]	strPath	: ファイルのパス
// [戻値]	true:成功、false:読めない
// [備考]	旧版は、読めなくても内容を消して履歴に加える
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CMainFrame::LoadFormula(const wxString& strPath)
{
	const bool	bOk	= m_doc.Anal().formula.Load(strPath.utf8_str());
	m_doc.Anal().strFormulaPath = strPath.utf8_str().data();
	AddHistory(HISTORY_FCF, strPath);
	return bOk;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OnOpenFormula
// [機能]	「演算処理設定を開く」のイベント
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::OnOpenFormula()
{
	const wxString	strPath	= HsAskFile(this, "演算条件ファイルを開く", FCF_FILTER, DataDir(), false, "fcf");
	if (!strPath.empty())
	{
		LoadFormula(strPath);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OnSetupFormula
// [機能]	「演算処理設定を編集」のイベント。自動で再計算する設定なら、演算する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::OnSetupFormula()
{
	CFormulaDlg	dlg(this, m_doc.Anal(), m_doc.GetData(), m_settings, DataDir());
	const bool	bOk	= HsUi().ShowModal(dlg) == wxID_OK;
	RefreshHistoryMenus();		// 画面の中で読み書きしたファイル
	if (!bOk)
	{
		return;
	}
	dlg.Apply(m_doc.Anal());
	if (m_doc.Anal().bRecalcAuto)
	{
		RunFormula();
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::RunFormula
// [機能]	演算処理。式がなければ何もしない
// [引数]	なし
// [戻値]	なし
// [備考]	グラフ1面で「表示範囲のみ演算」のときは、表示範囲だけを演算する
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::RunFormula()
{
	const CAnalysisState&	anal	= m_doc.Anal();
	if (m_bBusy || !anal.formula.IsValid())
	{
		return;
	}
	// 演算する範囲---------------------------------------------------------------------------------
	int64_t	nStart	= 0;
	int64_t	nEnd	= m_doc.GetData().GetSteps();
	if (GetView() == VIEW_GRAPH && anal.bCalcInRange)
	{
		nStart	= m_doc.GetStart();
		nEnd	= m_doc.GetEnd();		// 旧版の範囲は、終わりの位置を含まない
	}
	// 演算と結果の通知-----------------------------------------------------------------------------
	wxStopWatch		watch;
	EHsCalcResult	eResult;
	{
		CBusyFlag		busy(m_bBusy);
		wxBusyCursor	cursor;
		CProgressBox	progress(this, U("演算処理"), wxString(), &CUiHost::OnAnalProgress);
		eResult = m_doc.RunFormula(nStart, nEnd, &progress);
	}
	if (eResult == EHsCalcResult::Canceled)		// 旧版は、中止も失敗として知らせる
	{
		SetStatusText(U("演算処理を中止しました"), STATUS_MESSAGE);
		return;
	}
	if (eResult != EHsCalcResult::Ok)
	{
		wxString		strText	= U("演算処理に失敗しました\n演算式、データを確認して下さい");
		const CHsString&	strError	= anal.formula.GetErrorText();
		// 式の誤りなら、誤りの内容とその式を添える
		if (eResult == EHsCalcResult::PreFormulaError || eResult == EHsCalcResult::FormulaError)
		{
			strText += "\n\n" + wxString::FromUTF8(strError.GetData());
		}
		HsUi().Message(this, strText, wxICON_EXCLAMATION);
	}
	SetStatusText(wxString::Format(U("演算所要時間=%gsec."), watch.Time() / 1000.0), STATUS_MESSAGE);
}

//---------------------------------------------------------------------------------------------------------------------
//	統計
//---------------------------------------------------------------------------------------------------------------------

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::RunStat
// [機能]	区間の統計を取る
// [引数]	aSegment	: 統計を取る区間
// [戻値]	結果。メモリー不足はここで通知する
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsAnalResult CMainFrame::RunStat(const CHsStatSegmentArray& aSegment)
{
	EHsAnalResult	eResult;
	{
		CBusyFlag		busy(m_bBusy);
		wxBusyCursor	cursor;
		CProgressBox	progress(this, U(STAT_PROGRESS), wxString(), &CUiHost::OnAnalProgress);
		eResult = m_doc.RunStat(aSegment, &progress);
	}
	if (eResult == EHsAnalResult::NoMemory)
	{
		HsUi().Message(this, U("メモリが足りません。"), wxICON_EXCLAMATION);
	}
	else if (eResult == EHsAnalResult::Canceled)
	{
		// 前の結果を保つ。部分トレンドのステップは変わっていることがある
		m_pResult->UpdatePage(RESULT_CLIP_TREND);
		m_pResult->UpdatePage(RESULT_CLIP_TREND_SEL);
	}
	return eResult;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OnStat
// [機能]	「統計処理」のイベント。条件を聞き、各読み取り線からの区間の統計を取る
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::OnStat()
{
	// 後端の読み取り線の位置-----------------------------------------------------------------------
	CHsInt64Array	aPos;
	m_doc.GetLinePositions(aPos);
	if (aPos.IsEmpty())
	{
		return;
	}
	int64_t	nPos	= 0;
	for (int64_t i = 0; i < aPos.GetSize(); ++i)
	{
		nPos = std::max(nPos, aPos[i]);
	}
	// 条件の入力-----------------------------------------------------------------------------------
	CAnalysisState&	anal	= m_doc.Anal();
	const int		nMax	= HsClampInt(m_doc.GetData().GetSteps());
	const CNumberDlg::SField	aField[]	=
	{
		{ "オフセット(データNo.)",		anal.nAvgOffset,	HsClampInt(-nPos),	HsClampInt(nMax - nPos)	},
		{ "統計レンジ(データNo.)",		anal.nAvgRange,		0,					nMax					},
		{ "トレンドステップ(データNo.)",	anal.nAvgStep,		1,					std::max(1, nMax)		},
	};
	CNumberDlg	dlg(this, "データ平均条件設定", aField, 3);
	if (HsUi().ShowModal(dlg) != wxID_OK)
	{
		return;
	}
	anal.nAvgOffset	= dlg.GetValue(0);
	anal.nAvgRange	= dlg.GetValue(1);
	anal.nAvgStep	= dlg.GetValue(2);
	// 範囲のチェックと実行-------------------------------------------------------------------------
	const int64_t	nStart	= nPos + anal.nAvgOffset;
	const int64_t	nEnd	= nStart + anal.nAvgRange;
	if (nStart < 0 || nStart > nMax || nEnd < 0 || nEnd > nMax || nStart > nEnd)
	{
		HsUi().Message(this, U("設定範囲がデータ範囲を越えています"), wxICON_EXCLAMATION);
		return;
	}
	m_doc.SetClipStep(anal.nAvgStep);
	CHsStatSegmentArray	aSegment;
	HsStatFromLines(m_doc.GetData(), m_doc.IsDelayEnabled(), aPos, anal.nAvgOffset, anal.nAvgRange, aSegment);
	RunStat(aSegment);
	m_pResult->SelectPage(RESULT_AVG);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OnClipData
// [機能]	「データクリップ」のイベント。読み取り線の位置からの範囲を部分トレンドにする
// [引数]	なし
// [戻値]	なし
// [備考]	旧版の OnRunClipData。読み取り線が1本のときだけ
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::OnClipData()
{
	CHsInt64Array	aPos;
	m_doc.GetLinePositions(aPos);
	if (aPos.GetSize() != 1)
	{
		return;
	}
	const int64_t	nPos	= aPos[0];
	// 条件の入力-----------------------------------------------------------------------------------
	CAnalysisState&	anal	= m_doc.Anal();
	const int		nMax	= HsClampInt(m_doc.GetData().GetSteps());
	const CNumberDlg::SField	aField[]	=
	{
		{ "オフセット(データNo.)",					anal.nClipOffset,	HsClampInt(-nPos),	HsClampInt(nMax - nPos)	},
		{ "クリップレンジ(データNo.、0で最後まで)",	anal.nClipRange,	0,					nMax					},
		{ "トレンドステップ(データNo.)",				anal.nClipStep,		1,					nMax					},
	};
	CNumberDlg	dlg(this, "データクリップ条件設定", aField, 3);
	if (HsUi().ShowModal(dlg) != wxID_OK)
	{
		return;
	}
	anal.nClipOffset	= dlg.GetValue(0);
	anal.nClipRange		= dlg.GetValue(1);
	anal.nClipStep		= dlg.GetValue(2);
	// 範囲のチェックと実行-------------------------------------------------------------------------
	const int64_t	nStart	= nPos + anal.nClipOffset;
	const int64_t	nEnd	= nStart + anal.nClipRange;
	if (nStart < 0 || nStart > nMax || nEnd < 0 || nEnd > nMax || nStart > nEnd)
	{
		HsUi().Message(this, U("設定範囲がデータ範囲を越えています"), wxICON_EXCLAMATION);
		return;
	}
	m_doc.ClipData(nStart, anal.nClipRange, anal.nClipStep);
	m_pResult->SelectPage(RESULT_CLIP_TREND);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OnStatBetween
// [機能]	「読み取り線間統計処理」のイベント
// [引数]	なし
// [戻値]	なし
// [備考]	読み取り線が2本以上のときだけ
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::OnStatBetween()
{
	CHsInt64Array	aPos;
	m_doc.GetLinePositions(aPos);
	if (aPos.GetSize() < 2)
	{
		return;
	}
	// トレンドステップの入力-----------------------------------------------------------------------
	const CNumberDlg::SField	field	=
	{
		"トレンドステップ(データNo.)", HsClampInt(m_doc.GetClipStep()), 1,
		std::max(1, HsClampInt(m_doc.GetData().GetSteps()))
	};
	CNumberDlg	dlg(this, "データクリップ条件設定（読み取り線間統計処理）", &field, 1);
	if (HsUi().ShowModal(dlg) != wxID_OK)
	{
		return;
	}
	// 区間を作って統計を取る-----------------------------------------------------------------------
	m_doc.SetClipStep(dlg.GetValue(0));
	CHsStatSegmentArray	aSegment;
	HsStatBetweenLines(m_doc.GetData(), m_doc.IsDelayEnabled(), aPos, m_doc.Anal().bAlternate, aSegment);
	RunStat(aSegment);
	m_pResult->SelectPage(RESULT_AVG);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OnStatRange
// [機能]	「表示範囲において等間隔で統計処理」のイベント
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::OnStatRange()
{
	// 統計間隔の入力-------------------------------------------------------------------------------
	CAnalysisState&	anal	= m_doc.Anal();
	const CNumberDlg::SField	field	=
	{
		"統計間隔(データNo.)", anal.nAvgRange, 1, std::max(1, HsClampInt(m_doc.GetData().GetSteps()))
	};
	CNumberDlg	dlg(this, "統計処理条件設定（表示範囲を等間隔）", &field, 1);
	if (HsUi().ShowModal(dlg) != wxID_OK)
	{
		return;
	}
	// 区間を作って統計を取る-----------------------------------------------------------------------
	anal.nAvgRange = std::max(dlg.GetValue(0), 1);
	CHsInt64Array		aPos;
	CHsStatSegmentArray	aSegment;
	HsStatSplitPositions(m_doc.GetStart(), m_doc.GetEnd(), anal.nAvgRange, aPos);
	HsStatFromLines(m_doc.GetData(), m_doc.IsDelayEnabled(), aPos, anal.nAvgOffset, anal.nAvgRange, aSegment);
	// 旧版は、データ横表示を解除する
	m_settings.m_bHorizontal = false;
	RunStat(aSegment);
	m_pResult->UpdateStatPages();
	m_pResult->SelectPage(RESULT_AVG);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OnCopyStat
// [機能]	「統計データ全コピー」のイベント。条件を聞き、統計の結果をクリップボードに入れる
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::OnCopyStat()
{
	// 条件の入力-----------------------------------------------------------------------------------
	CAnalysisState&	anal	= m_doc.Anal();
	const CNumberDlg::SField	aField[]	=
	{
		{ "項目数",			anal.nCopyTypes,	3,	4		},
		{ "項目間行数",		anal.nCopySkip,		1,	10000	},
	};
	CNumberDlg	dlg(this, "統計演算結果一括コピー", aField, 2, "OK", "ｷｬﾝｾﾙ");
	if (HsUi().ShowModal(dlg) != wxID_OK)
	{
		return;
	}
	anal.nCopyTypes	= dlg.GetValue(0);
	anal.nCopySkip	= dlg.GetValue(1);
	// 文字列を作ってコピー-------------------------------------------------------------------------
	wxStopWatch		watch;
	wxBusyCursor	busy;
	CHsIntArray		anChannel;
	if (anal.bShowSelected)
	{
		HsTagsToChannels(m_doc.GetData(), m_doc.GetDispTags(), anChannel);
	}
	const CHsString	str	= HsStatAllCopyText(anal.stat, anal.nCopyTypes, anal.nCopySkip, m_bIncludeFixed, anChannel,
		&m_doc.GetData(), &m_settings.m_dateStyle);
	if (HsUi().SetClipboard(wxString::FromUTF8(str.GetData())))
	{
		SetStatusText(wxString::Format("%gsec", watch.Time() / 1000.0), STATUS_MESSAGE);
	}
}

//---------------------------------------------------------------------------------------------------------------------
//	複数区間解析
//---------------------------------------------------------------------------------------------------------------------

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OnOpenMulti
// [機能]	「複数区間解析条件を開く」のイベント
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::OnOpenMulti()
{
	const wxString	strPath	= HsAskFile(this, "複数区間解析条件ファイルを開く", MCC_FILTER, DataDir(), false, "MCC");
	if (!strPath.empty())
	{
		m_doc.Anal().multi.Load(strPath.utf8_str(), true);		// 旧版は、失敗を知らせない
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OnEditMulti
// [機能]	「複数区間解析条件を編集」のイベント
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::OnEditMulti()
{
	CMultiRangeDlg	dlg(this, m_doc.Anal().multi, DataDir(), m_settings.m_strLastLoad);
	if (HsUi().ShowModal(dlg) == wxID_OK)
	{
		m_doc.Anal().multi = dlg.GetInfo();
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OnRunMulti
// [機能]	「複数区間解析」のイベント。読み取り線の位置を基準に、条件の区間の統計を取る
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::OnRunMulti()
{
	CHsInt64Array	aPos;
	m_doc.GetLinePositions(aPos);
	if (aPos.IsEmpty() || !m_doc.Anal().multi.IsMulti())
	{
		return;
	}
	CHsStatSegmentArray	aSegment;
	HsStatMulti(m_doc.GetData(), m_doc.IsDelayEnabled(), m_doc.Anal().multi, aPos, aSegment);
	if (RunStat(aSegment) == EHsAnalResult::Ok)
	{
		m_pResult->SelectPage(RESULT_AVG);
	}
}

//---------------------------------------------------------------------------------------------------------------------
//	積算
//---------------------------------------------------------------------------------------------------------------------

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OnOpenInteg
// [機能]	「積算条件を開く」のイベント
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::OnOpenInteg()
{
	const wxString	strPath	= HsAskFile(this, "積算条件ファイルを開く", IDC_FILTER, DataDir(), false, "IDC");
	if (!strPath.empty())
	{
		m_doc.Anal().idc.Load(strPath.utf8_str());		// 旧版は、失敗を知らせず、前の条件も消える
		m_doc.Anal().bIntegCalculated = false;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OnCloseInteg
// [機能]	「積算条件を閉じる」のイベント
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::OnCloseInteg()
{
	m_doc.Anal().idc.Init();
	m_doc.Anal().bIntegCalculated = false;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OnRunInteg
// [機能]	「積算計算」のイベント
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::OnRunInteg()
{
	CHsString		strError;
	EHsAnalResult	eResult;
	{
		CBusyFlag		busy(m_bBusy);
		wxBusyCursor	cursor;
		CProgressBox	progress(this, U("データ積分計算中"), wxString(), &CUiHost::OnAnalProgress);
		eResult = m_doc.RunIntegrate(&progress, strError);
	}
	// 結果の表示と失敗の通知-----------------------------------------------------------------------
	if (eResult == EHsAnalResult::Ok)
	{
		m_pResult->SelectPage(RESULT_AVG);		// 旧版は、積算ではなく平均のページにする
	}
	else if (eResult == EHsAnalResult::NoMemory)
	{
		HsUi().Message(this, U("メモリが足りません。"), wxICON_EXCLAMATION);
	}
	else if (eResult != EHsAnalResult::Canceled && !strError.IsEmpty())
	{
		HsUi().Message(this, wxString::FromUTF8(strError.GetData()), wxICON_EXCLAMATION);
	}
}

//---------------------------------------------------------------------------------------------------------------------
//	フィルター、2次元頻度
//---------------------------------------------------------------------------------------------------------------------

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OnFilter
// [機能]	「フィルタリング」のイベント。条件を聞き、フィルターをかける
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::OnFilter()
{
	// 条件の入力-----------------------------------------------------------------------------------
	const CHsDataMF&	data	= m_doc.GetData();
	CFilterDlg			dlg(this, data, m_doc.Anal().filter);
	if (HsUi().ShowModal(dlg) != wxID_OK)
	{
		return;
	}
	m_doc.Anal().filter = dlg.GetSetting();
	const HsFilterSetting&	setting	= m_doc.Anal().filter;
	// チャンネルとタグのチェック-------------------------------------------------------------------
	if (setting.nChannel < 0 || setting.nChannel >= data.GetChannels())
	{
		HsUi().Message(this, U("不正なチャンネルが選択されています"), wxICON_EXCLAMATION);
		return;
	}
	const wxString				strTag	= dlg.GetNewTag();
	const wxScopedCharBuffer	tag		= strTag.utf8_str();	// strTag の中を指すことがある
	if (data.Tag2Index(tag) < 0 && CHsConv::Utf8ToSjis(CHsString(tag.data())).GetLength() > 31)
	{
		HsUi().Message(this, U("タグは、Shift_JISで31byteまでにしてください。"), wxICON_EXCLAMATION);
		return;
	}
	// フィルターの条件-----------------------------------------------------------------------------
	HsFilterParam	param;
	param.eType		= setting.eType;
	param.nChannel	= setting.nChannel;
	param.nStart	= setting.bAllRange ? 0 : m_doc.GetStart();
	param.nEnd		= setting.bAllRange ? 0 : m_doc.GetEnd();		// 0 は最後まで
	param.nAvgCount	= setting.nAvgCount;
	param.dValue1	= setting.GetValue(data, 0);
	param.dValue2	= setting.GetValue(data, 1);
	// 実行-----------------------------------------------------------------------------------------
	EHsAnalResult	eResult;
	{
		CBusyFlag		busy(m_bBusy);
		wxBusyCursor	cursor;
		CProgressBox	progress(this, U("フィルタリング処理中"), U("演算中"), &CUiHost::OnAnalProgress);
		eResult = m_doc.ApplyFilter(param, tag, &progress);
	}
	if (eResult == EHsAnalResult::NoMemory)
	{
		HsUi().Message(this, U("メモリが足りません。"), wxICON_EXCLAMATION);
	}
	else if (eResult != EHsAnalResult::Ok && eResult != EHsAnalResult::Canceled)		// 旧版は何も表示しない
	{
		HsUi().Message(this, U("この条件ではフィルターをかけられません。"), wxICON_EXCLAMATION);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::LoadFilterList
// [機能]	フィルター設定を読み込み、履歴に加える
// [引数]	strPath	: ファイルのパス
// [戻値]	true:成功、false:読めない
// [備考]	読めないときは知らせて、今の条件を残す
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CMainFrame::LoadFilterList(const wxString& strPath)
{
	CHsString	strReason;
	if (!HsLoadFilterList(strPath.utf8_str(), m_doc.Anal().filterList, &strReason))
	{
		HsUi().Message(this, U("フィルター設定を読めません。") + ToWx(strReason) + "\n" + strPath, wxICON_EXCLAMATION);
		return false;
	}
	m_doc.Anal().strFilterPath = strPath.utf8_str().data();
	AddHistory(HISTORY_FLC, strPath);
	SaveFilterList();
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::RestoreFilterList
// [機能]	前回のフィルターの条件と、実行の指定を戻す
// [引数]	なし
// [戻値]	なし
// [備考]	条件は、設定ファイルと同じ場所の .flc に入っている。なければ空のまま
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::RestoreFilterList()
{
	CAnalysisState&	anal	= m_doc.Anal();
	const wxString	strPath	= m_settings.GetFilterListPath();
	if (!strPath.empty() && wxFileExists(strPath) && HsLoadFilterList(strPath.utf8_str(), anal.filterList))
	{
		anal.strFilterPath	= m_settings.m_strFilterFile.utf8_str().data();
		anal.bFilterAuto	= m_settings.m_bFilterAuto;
		anal.bFilterLoad	= m_settings.m_bFilterLoad;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::SaveFilterList
// [機能]	フィルターの条件と実行の指定を、次の起動のために保存する
// [引数]	なし
// [戻値]	なし
// [備考]	条件がなければファイルを消す。書けない場所では何もしない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::SaveFilterList()
{
	const CAnalysisState&	anal	= m_doc.Anal();
	const wxString			strPath	= m_settings.GetFilterListPath();
	if (strPath.empty())
	{
		return;
	}
	if (!anal.filterList.IsEmpty())
	{
		HsSaveFilterList(strPath.utf8_str(), anal.filterList);
	}
	else if (wxFileExists(strPath))
	{
		wxRemoveFile(strPath);
	}
	m_settings.m_strFilterFile	= ToWx(anal.strFilterPath);
	m_settings.m_bFilterAuto	= anal.bFilterAuto;
	m_settings.m_bFilterLoad	= anal.bFilterLoad;
	m_settings.Save();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::ToggleFilterOnLoad
// [機能]	「読み込み時に自動実行」を切り替えて、保存する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::ToggleFilterOnLoad()
{
	m_doc.Anal().bFilterLoad = !m_doc.Anal().bFilterLoad;
	SaveFilterList();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OnOpenFilterList
// [機能]	「フィルター設定を開く」のイベント
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::OnOpenFilterList()
{
	const wxString	strPath	= HsAskFile(this, "フィルター設定ファイルを開く", FLC_FILTER, DataDir(), false, "flc");
	if (!strPath.empty())
	{
		LoadFilterList(strPath);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OnSetupFilterList
// [機能]	「フィルター設定を編集」のイベント。OK時に実行する設定なら、フィルターをかける
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::OnSetupFilterList()
{
	CFilterListDlg	dlg(this, m_doc.Anal(), m_doc.GetData(), m_settings, DataDir());
	const bool		bOk	= HsUi().ShowModal(dlg) == wxID_OK;
	RefreshHistoryMenus();		// 画面の中で読み書きしたファイル
	if (!bOk)
	{
		return;
	}
	dlg.Apply(m_doc.Anal());
	SaveFilterList();
	if (m_doc.Anal().bFilterAuto)
	{
		RunFilterList();
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::RunFilterList
// [機能]	フィルター設定の条件を、上から順にデータの全体にかける
// [引数]	なし
// [戻値]	なし
// [備考]	かけられない条件は飛ばして続け、最後にまとめて知らせる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::RunFilterList()
{
	if (m_bBusy || !m_doc.HasData() || m_doc.Anal().filterList.IsEmpty())
	{
		return;
	}
	CHsString	strError;
	wxStopWatch	watch;
	{
		CBusyFlag		busy(m_bBusy);
		wxBusyCursor	cursor;
		CProgressBox	progress(this, U("フィルタリング処理中"), U("演算中"), &CUiHost::OnAnalProgress);
		m_doc.RunFilterList(&progress, strError);
	}
	if (!strError.IsEmpty())
	{
		HsUi().Message(this, U("かけられないフィルターがありました") + "\n\n" + ToWx(strError), wxICON_EXCLAMATION);
	}
	SetStatusText(wxString::Format(U("フィルター所要時間=%gsec."), watch.Time() / 1000.0), STATUS_MESSAGE);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OnHist2D
// [機能]	「2次元頻度解析」のイベント。表示範囲を対象にする
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::OnHist2D()
{
	// 条件の入力-----------------------------------------------------------------------------------
	CAnalysisState&	anal	= m_doc.Anal();
	const int64_t	nStart	= m_doc.GetStart();
	const int64_t	nEnd	= m_doc.GetEnd();		// 終わりの位置は含まない
	CHist2DDlg		dlg(this, m_doc.GetData(), anal.histX, anal.histY, nStart, nEnd, m_settings.m_strLastLoad);
	if (HsUi().ShowModal(dlg) != wxID_OK)
	{
		return;
	}
	// 解析と結果の表示-----------------------------------------------------------------------------
	anal.histX	= dlg.GetAxisX();
	anal.histY	= dlg.GetAxisY();
	EHsAnalResult	eResult;
	{
		CBusyFlag		busy(m_bBusy);
		wxBusyCursor	cursor;
		CProgressBox	progress(this, U("２次元ヒストグラム解析中"), wxString(), &CUiHost::OnAnalProgress);
		eResult = m_doc.RunHist(nStart, nEnd, &progress);
	}
	if (eResult == EHsAnalResult::NoMemory)
	{
		HsUi().Message(this, U("メモリが足りません。"), wxICON_EXCLAMATION);
	}
	m_pResult->SelectPage(RESULT_HIST2D);
}
