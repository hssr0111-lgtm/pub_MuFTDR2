//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	FilterListDlg.cpp
//	目的		:	フィルターの条件の並びの設定画面
//	作成		:	2026/12/29	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "FilterListDlg.h"

#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/filename.h>
#include <wx/listbox.h>
#include <wx/sizer.h>
#include <wx/stattext.h>

#include "AnalysisDlgs.h"
#include "Dialogs.h"
#include "UiHost.h"
#include "WxText.h"

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CFilterListDlg::CFilterListDlg
// [機能]	「フィルター設定」の画面を作る
// [引数]	pParent		: 親のウィンドウ
//			anal		: 今の解析の条件
//			data		: 対象のデータ
//			settings	: アプリの設定と履歴
//			strDataDir	: 読込の画面の最初のフォルダー
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CFilterListDlg::CFilterListDlg(wxWindow* pParent, const CAnalysisState& anal, const CHsDataMF& data,
	CAppSettings& settings, const wxString& strDataDir)
	: wxDialog(pParent, wxID_ANY, U("フィルター設定"), wxDefaultPosition, wxDefaultSize,
		wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER)
	, m_data(data)
	, m_settings(settings)
	, m_strDataDir(strDataDir)
	, m_aCond(anal.filterList)
	, m_strPath(anal.strFilterPath)
	, m_last(anal.filter)
{
	HsInitDialog(*this);
	wxBoxSizer*	pBody	= new wxBoxSizer(wxVERTICAL);
	pBody->Add(CreateTopRow(anal), 0, wxEXPAND | wxBOTTOM, FromDIP(4));
	m_pList = new wxListBox(this, ID_LIST, wxDefaultPosition, HsDlu(this, 290, 110), 0, nullptr, wxLB_HSCROLL);
	pBody->Add(m_pList, 1, wxEXPAND);
	wxSizer*	pButtons	= CreateButtons();
	ShowList(0);
	HsFinishDialog(*this, pBody, pButtons);
	BindEvents();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CFilterListDlg::CreateTopRow
// [機能]	実行の指定と、一覧を変えるボタンの行を作る
// [引数]	anal	: 今の解析の条件
// [戻値]	並べたサイザー
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxSizer* CFilterListDlg::CreateTopRow(const CAnalysisState& anal)
{
	// 実行の指定----------------------------------------------------------------------------------
	wxBoxSizer*	pRun	= new wxBoxSizer(wxHORIZONTAL);
	m_pRunOk	= new wxCheckBox(this, ID_RUN_OK, U("OK時に実行"));
	m_pRunLoad	= new wxCheckBox(this, ID_RUN_LOAD, U("読み込み時に自動実行"));
	m_pRunOk->SetValue(anal.bFilterAuto);
	m_pRunLoad->SetValue(anal.bFilterLoad);
	pRun->Add(m_pRunOk, 0, wxALIGN_CENTRE_VERTICAL);
	pRun->Add(m_pRunLoad, 0, wxALIGN_CENTRE_VERTICAL | wxLEFT, HsDlu(this, 10).x);
	// 見出しとボタン------------------------------------------------------------------------------
	wxBoxSizer*	pRow	= new wxBoxSizer(wxHORIZONTAL);
	pRow->Add(new wxStaticText(this, wxID_ANY, U("条件（上から順に実行）")), 0, wxALIGN_CENTRE_VERTICAL);
	pRow->AddStretchSpacer();
	const std::pair<int, const char*>	aButton[]	=
	{
		{ ID_EDIT, "編集" }, { ID_ADD, "追加" }, { ID_DEL, "削除" }, { ID_UP, "上へ" }, { ID_DOWN, "下へ" },
	};
	for (const auto& [nId, pszLabel] : aButton)
	{
		pRow->Add(HsNewDluButton(this, nId, pszLabel, 27), 0, wxLEFT, HsDlu(this, 4).x);
	}
	wxBoxSizer*	pTop	= new wxBoxSizer(wxVERTICAL);
	pTop->Add(pRun, 0, wxBOTTOM, HsDlu(this, -1, 4).y);
	pTop->Add(pRow, 0, wxEXPAND);
	return pTop;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CFilterListDlg::CreateButtons
// [機能]	OK、読込、保存、取消のボタンの列を作る
// [引数]	なし
// [戻値]	並べたサイザー
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxSizer* CFilterListDlg::CreateButtons()
{
	wxButton*	pOk		= HsNewDluButton(this, wxID_OK, "OK");
	pOk->SetDefault();
	wxButton*	pLoad	= HsNewDluButton(this, ID_LOAD, "読込");
	wxButton*	pSave	= HsNewDluButton(this, ID_SAVE, "保存");
	wxButton*	pCancel	= HsNewDluButton(this, wxID_CANCEL, "ｷｬﾝｾﾙ");
	return HsSpreadButtons({ pOk, pLoad, pSave, pCancel });
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CFilterListDlg::BindEvents
// [機能]	ボタンと一覧のイベントを登録する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CFilterListDlg::BindEvents()
{
	Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { OnEdit(false); }, ID_EDIT);
	Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { OnEdit(true); }, ID_ADD);
	Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { OnDelete(); }, ID_DEL);
	Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { OnMove(-1); }, ID_UP);
	Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { OnMove(1); }, ID_DOWN);
	Bind(wxEVT_LISTBOX_DCLICK, [this](wxCommandEvent&) { OnEdit(false); }, ID_LIST);
	Bind(wxEVT_BUTTON, &CFilterListDlg::OnLoad, this, ID_LOAD);
	Bind(wxEVT_BUTTON, &CFilterListDlg::OnSave, this, ID_SAVE);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CFilterListDlg::ShowList
// [機能]	条件の一覧を作り直す
// [引数]	nSelect	: 選ぶ番号。範囲外なら選ばない
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CFilterListDlg::ShowList(int nSelect)
{
	m_pList->Clear();
	for (int64_t i = 0; i < m_aCond.GetSize(); ++i)
	{
		m_pList->Append(ToWx(HsFilterCondText(m_aCond[i])));
	}
	if (nSelect >= 0 && nSelect < m_aCond.GetSize())
	{
		m_pList->SetSelection(nSelect);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CFilterListDlg::OnEdit
// [機能]	「フィルタ設定」の画面を出して、選んでいる条件を置き換えるか、末尾に加える
// [引数]	bAdd	: true:追加、false:選んでいる条件の編集
// [戻値]	なし
// [備考]	対象はデータから選ぶので、データが要る
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CFilterListDlg::OnEdit(bool bAdd)
{
	// 編集する条件--------------------------------------------------------------------------------
	const int	nSel	= m_pList->GetSelection();
	if (!bAdd && nSel == wxNOT_FOUND)
	{
		HsUi().Message(this, U("編集する条件を選択して下さい"), wxICON_EXCLAMATION);
		return;
	}
	if (m_data.GetChannels() == 0)
	{
		HsUi().Message(this, U("条件の追加と編集は、データを開いてから行ってください"), wxICON_EXCLAMATION);
		return;
	}
	if (bAdd && m_aCond.GetSize() >= HS_FILTER_CONDS_MAX)
	{
		HsUi().Message(this, wxString::Format(U("条件は%d件までです"), HS_FILTER_CONDS_MAX), wxICON_EXCLAMATION);
		return;
	}
	// 条件を画面の値に写す------------------------------------------------------------------------
	HsFilterSetting	setting	= m_last;
	if (!bAdd)
	{
		const HsFilterCond&	cond	= m_aCond[nSel];
		setting.eType		= cond.eType;
		setting.nChannel	= m_data.Tag2Index(cond.strSource);
		setting.nAvgCount	= cond.nAvgCount;
		setting.aadValue[static_cast<int>(cond.eType)][0]	= cond.dValue1;
		setting.aadValue[static_cast<int>(cond.eType)][1]	= cond.dValue2;
	}
	CFilterDlg	dlg(this, m_data, setting);
	dlg.UseForList(m_aCond, bAdd ? m_aCond.GetSize() : nSel, bAdd ? nullptr : &m_aCond[nSel]);
	if (HsUi().ShowModal(dlg) != wxID_OK)
	{
		return;
	}
	// 画面の値を条件に写す------------------------------------------------------------------------
	setting = dlg.GetSetting();
	const wxString				strSource	= dlg.GetSourceTag();
	const wxString				strNew		= dlg.GetNewTag().Strip(wxString::both);
	const wxScopedCharBuffer	tag			= strNew.utf8_str();	// strNew の中を指すことがある
	if (strSource.empty() || strNew.empty())
	{
		HsUi().Message(this, U("対象の項目とデータタグを指定してください"), wxICON_EXCLAMATION);
		return;
	}
	if (!HsIsFilterTagLength(tag))
	{
		HsUi().Message(this, U("タグは、Shift_JISで31byteまでにしてください。"), wxICON_EXCLAMATION);
		return;
	}
	HsFilterCond	cond;
	cond.eType		= setting.eType;
	cond.strSource	= strSource.utf8_str().data();
	cond.strTag		= tag.data();
	cond.nAvgCount	= setting.nAvgCount;
	cond.dValue1	= setting.GetValue(m_data, 0);		// 初期値のままでも、今の値を残す
	cond.dValue2	= setting.GetValue(m_data, 1);
	if (bAdd)
	{
		m_last = setting;
		m_aCond.Add(cond);
	}
	else
	{
		m_aCond.SetAt(nSel, cond);
	}
	ShowList(bAdd ? static_cast<int>(m_aCond.GetUpperBound()) : nSel);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CFilterListDlg::OnDelete
// [機能]	選んでいる条件を削除する
// [引数]	なし
// [戻値]	なし
// [備考]	選んでいなければ知らせる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CFilterListDlg::OnDelete()
{
	const int	nSel	= m_pList->GetSelection();
	if (nSel == wxNOT_FOUND)
	{
		HsUi().Message(this, U("削除する条件を選択して下さい"), wxICON_EXCLAMATION);
		return;
	}
	m_aCond.RemoveAt(nSel);
	ShowList(nSel < m_aCond.GetSize() ? nSel : nSel - 1);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CFilterListDlg::OnMove
// [機能]	選んでいる条件の順番を変える
// [引数]	nMove	: 下に動かす数。負なら上に動かす
// [戻値]	なし
// [備考]	選んでいないか、端なら何もしない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CFilterListDlg::OnMove(int nMove)
{
	const int	nSel	= m_pList->GetSelection();
	const int	nTo		= nSel + nMove;
	if (nSel == wxNOT_FOUND || nTo < 0 || nTo >= m_aCond.GetSize())
	{
		return;
	}
	const HsFilterCond	cond	= m_aCond[nSel];
	m_aCond.SetAt(nSel, m_aCond[nTo]);
	m_aCond.SetAt(nTo, cond);
	ShowList(nTo);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CFilterListDlg::OnLoad
// [機能]	「読込」のボタン。選んだ設定ファイルを読む
// [引数]	event	: 使わない
// [戻値]	なし
// [備考]	読めないときは、今の条件を残す
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CFilterListDlg::OnLoad(wxCommandEvent&)
{
	const wxString	strPath	= HsAskFile(this, "フィルター設定の読み込み", FLC_FILTER, m_strDataDir, false, "flc");
	if (strPath.empty())
	{
		return;
	}
	CHsString	strReason;
	if (!HsLoadFilterList(strPath.utf8_str(), m_aCond, &strReason))
	{
		HsUi().Message(this, U("フィルター設定を読めません。") + ToWx(strReason) + "\n" + strPath, wxICON_EXCLAMATION);
		return;
	}
	m_strPath = strPath.utf8_str().data();
	m_settings.AddHistory(HISTORY_FLC, strPath);
	ShowList(0);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CFilterListDlg::OnSave
// [機能]	「保存」のボタン。条件の並びを設定ファイルに書く
// [引数]	event	: 使わない
// [戻値]	なし
// [備考]	条件がなければ知らせる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CFilterListDlg::OnSave(wxCommandEvent&)
{
	if (m_aCond.IsEmpty())
	{
		HsUi().Message(this, U("保存する条件がありません"), wxICON_EXCLAMATION);
		return;
	}
	const wxFileName	name(ToWx(m_strPath));
	const wxString		strDir	= name.GetPath().empty() ? m_settings.DefaultDir(wxString()) : name.GetPath();
	const wxString		strPath	= HsAskFile(this, "フィルター設定の保存", FLC_FILTER, strDir, true, "flc",
		name.GetFullName());
	if (strPath.empty())
	{
		return;
	}
	if (!HsSaveFilterList(strPath.utf8_str(), m_aCond))
	{
		HsUi().Message(this, U("保存できません。") + "\n" + strPath, wxICON_EXCLAMATION);
		return;
	}
	m_strPath = strPath.utf8_str().data();
	m_settings.AddHistory(HISTORY_FLC, strPath);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CFilterListDlg::Apply
// [機能]	画面の内容を anal に写す。OK で閉じたときに呼ぶ
// [引数]	anal	: 写し先の解析の条件
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CFilterListDlg::Apply(CAnalysisState& anal) const
{
	anal.filterList		= m_aCond;
	anal.strFilterPath	= m_strPath;
	anal.bFilterAuto	= m_pRunOk->GetValue();
	anal.bFilterLoad	= m_pRunLoad->GetValue();
}
