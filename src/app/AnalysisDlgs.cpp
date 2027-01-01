//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	AnalysisDlgs.cpp
//	目的		:	解析の設定画面。項目と動作は旧版と同じ
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "AnalysisDlgs.h"

#include <algorithm>
#include <cfloat>
#include <climits>
#include <cstdlib>

#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/choice.h>
#include <wx/filename.h>
#include <wx/grid.h>
#include <wx/listbox.h>
#include <wx/sizer.h>
#include <wx/statbox.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>

#include "Dialogs.h"
#include "GraphRenderer.h"
#include "SelectTagDlg.h"
#include "UiHost.h"
#include "WxText.h"
#include "core/HsFilterList.h"
#include "core/HsTableText.h"
#include "lib/HsMeas/HsValueText.h"

namespace
{
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	ファイル選択の画面の絞り込み
	//-----------------------------------------------------------------------------------------------------------------
	constexpr char	FCF_FILTER[]	= "演算処理設定ファイル(*.fcf)|*.fcf|All Files(*.*)|*.*";
	constexpr char	MCC_FILTER[]	= "複数区間解析条件ファイル(*.MCC)|*.MCC|All Files(*.*)|*.*";
	constexpr char	MHC_FILTER[]	= "２次元頻度解析設定ファイル(*.mhc)|*.mhc|All Files(*.*)|*.*";

	// 演算処理の式の欄のスタイル
	constexpr long	FORMULA_EDIT_STYLE	= wxTE_MULTILINE | wxTE_DONTWRAP | wxTE_NOHIDESEL;

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	NameTag
	// [機能]	チャンネルの「データ名(タグ)」の文字列を作る
	// [引数]	channel	: チャンネル
	// [戻値]	作った文字列
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString NameTag(const CHsScaleData& channel)
	{
		return ToWx(channel.GetDataName()) + "(" + ToWx(channel.GetTagName()) + ")";
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	NewChannelChoice
	// [機能]	チャンネルを項目に持つ選択欄を作る
	// [引数]	pParent		: 親のウィンドウ
	//			nId			: 部品のID
	//			data		: 対象のデータ
	//			pszFormat	: nullptr でなければ、項目の後ろに [単位] を付ける。文字列の内容は使わない
	// [戻値]	作った選択欄。親が破棄する
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxChoice* NewChannelChoice(wxWindow* pParent, int nId, const CHsDataMF& data, const char* pszFormat)
	{
		wxArrayString	astrItem;
		for (int i = 0; i < data.GetChannels(); ++i)
		{
			const CHsScaleData&	channel	= data.GetChannel(i);
			astrItem.Add(pszFormat ? NameTag(channel) + "[" + ToWx(channel.GetUnit()) + "]" : NameTag(channel));
		}
		return new wxChoice(pParent, nId, wxDefaultPosition, wxDefaultSize, astrItem);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	NewHeader
	// [機能]	見出しの右にボタンを並べた行を作る
	// [引数]	pParent		: 親のウィンドウ
	//			pszLabel	: 見出し(UTF-8)
	//			aButton		: ボタンの番号と表示名
	//			nWidth		: ボタンの幅(ダイアログ単位)
	// [戻値]	作ったサイザー
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxBoxSizer* NewHeader(wxWindow* pParent, const char* pszLabel,
		std::initializer_list<std::pair<int, const char*>> aButton, int nWidth)
	{
		wxBoxSizer*	pRow	= new wxBoxSizer(wxHORIZONTAL);
		pRow->Add(new wxStaticText(pParent, wxID_ANY, U(pszLabel)), 0, wxALIGN_CENTRE_VERTICAL);
		pRow->AddStretchSpacer();
		for (const auto& button : aButton)
		{
			pRow->Add(HsNewDluButton(pParent, button.first, button.second, nWidth), 0, wxLEFT, HsDlu(pParent, 4).x);
		}
		return pRow;
	}
}

//---------------------------------------------------------------------------------------------------------------------
//	出力データ
//---------------------------------------------------------------------------------------------------------------------

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	COutputDataDlg::COutputDataDlg
// [機能]	「出力データ設定」の画面を作る
// [引数]	pParent	: 親のウィンドウ
//			data	: 欄に最初に表示する内容
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
COutputDataDlg::COutputDataDlg(wxWindow* pParent, const SOutputData& data)
	: wxDialog(pParent, wxID_ANY, U("出力データ設定"))
{
	HsInitDialog(*this);
	// タグ、名称、単位の欄=========================================================================
	const wxString	astrValue[3]	= { data.strTag, data.strName, data.strUnit };
	for (int i = 0; i < 3; ++i)
	{
		m_apEdit[i] = new wxTextCtrl(this, ID_TAG + i, astrValue[i], wxDefaultPosition, HsDlu(this, i == 1 ? 146 : 73));
	}
	// 下限、上限、小数点の欄=======================================================================
	const double	adValue[3]	= { data.dZero, data.dFull, static_cast<double>(data.nDigit) };
	for (int i = 0; i < 3; ++i)
	{
		CHsNumberText*	pEdit	= new CHsNumberText(this, ID_TAG + 3 + i, i < 2 ? -1 : 0, HsDlu(this, i < 2 ? 46 : 33));
		if (i < 2)
		{
			// 下限と上限は float の範囲、小数点は -1 から 10
			pEdit->SetRange(-FLT_MAX, FLT_MAX);
		}
		else
		{
			pEdit->SetRange(-1, 10);
		}
		pEdit->SetNumber(adValue[i]);
		// 旧版は、入力欄を離れると範囲に入れて表示し直す
		pEdit->Bind(wxEVT_KILL_FOCUS, [this](wxFocusEvent& event)
		{
			for (CHsNumberText* p : m_apNum)
			{
				p->SetNumber(p->GetNumber());
			}
			event.Skip();
		});
		m_apNum[i] = pEdit;
	}
	// 見出しと欄の配置=============================================================================
	wxFlexGridSizer*	pBody	= new wxFlexGridSizer(2, FromDIP(4), FromDIP(4));
	// 見出しを1つ加える
	const auto	Label	= [this, pBody](const char* pszLabel)
	{
		pBody->Add(HsNewLabel(this, pszLabel, 26), 0, wxALIGN_CENTRE_VERTICAL);
	};
	// 見出しと欄の1行を加える
	const auto	Row	= [pBody, &Label](const char* pszLabel, wxWindow* pWnd)
	{
		Label(pszLabel);
		pBody->Add(pWnd);
	};
	Row("タグ名", m_apEdit[0]);
	Row("名称", m_apEdit[1]);
	Row("単位", m_apEdit[2]);
	// 範囲は、下限と上限を「～」でつないで1行にする------------------------------------------------
	wxBoxSizer*	pRange	= new wxBoxSizer(wxHORIZONTAL);
	pRange->Add(m_apNum[0]);
	pRange->Add(new wxStaticText(this, wxID_ANY, U("～"), wxDefaultPosition, HsDlu(this, 13),
		wxALIGN_CENTRE_HORIZONTAL | wxST_NO_AUTORESIZE), 0, wxALIGN_CENTRE_VERTICAL);
	pRange->Add(m_apNum[1]);
	Label("範囲");
	pBody->Add(pRange);
	Row("小数点", m_apNum[2]);
	// ボタン=======================================================================================
	wxButton*	pOk		= HsNewDluButton(this, wxID_OK, "OK");
	pOk->SetDefault();
	wxButton*	pCancel	= HsNewDluButton(this, wxID_CANCEL, "ｷｬﾝｾﾙ");
	HsFinishDialog(*this, pBody, HsSpreadButtons({ pOk, pCancel }));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	COutputDataDlg::GetData
// [機能]	画面の内容を取り出す
// [引数]	なし
// [戻値]	出力データの1項目
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
SOutputData COutputDataDlg::GetData() const
{
	SOutputData	data;
	data.strTag		= m_apEdit[0]->GetValue();
	data.strName	= m_apEdit[1]->GetValue();
	data.strUnit	= m_apEdit[2]->GetValue();
	data.dZero		= m_apNum[0]->GetNumber();
	data.dFull		= m_apNum[1]->GetNumber();
	data.nDigit		= m_apNum[2]->GetInt();
	return data;
}

//---------------------------------------------------------------------------------------------------------------------
//	データ選択
//---------------------------------------------------------------------------------------------------------------------

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSelectDataDlg::CSelectDataDlg
// [機能]	「データ選択」の画面を作る。先頭はサンプリング周波数で、続けて全チャンネルを並べる
// [引数]	pParent	: 親のウィンドウ
//			data	: 対象のデータ
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CSelectDataDlg::CSelectDataDlg(wxWindow* pParent, const CHsDataMF& data)
	: wxDialog(pParent, wxID_ANY, U("データ選択"), wxDefaultPosition, wxDefaultSize,
		wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER)
	, m_data(data)
{
	HsInitDialog(*this);
	// 一覧の項目===================================================================================
	wxArrayString	astrItem;
	astrItem.Add(U("サンプリング周波数[Hz]"));
	for (int i = 0; i < data.GetChannels(); ++i)
	{
		astrItem.Add(NameTag(data.GetChannel(i)));
	}
	m_pList = new wxListBox(this, ID_LIST, wxDefaultPosition, HsDlu(this, 217, 182), astrItem);
	// ダブルクリックは OK と同じ
	m_pList->Bind(wxEVT_LISTBOX_DCLICK, [this](wxCommandEvent&) { EndModal(wxID_OK); });
	wxBoxSizer*	pBody	= new wxBoxSizer(wxVERTICAL);
	pBody->Add(m_pList, 1, wxEXPAND);
	wxButton*	pOk		= HsNewDluButton(this, wxID_OK, "OK");
	pOk->SetDefault();
	wxButton*	pCancel	= HsNewDluButton(this, wxID_CANCEL, "ｷｬﾝｾﾙ");
	HsFinishDialog(*this, pBody, HsSpreadButtons({ pOk, pCancel }));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSelectDataDlg::GetText
// [機能]	式に入れる文字列を返す
// [引数]	なし
// [戻値]	選んだチャンネルのタグ名。先頭の項目と、何も選ばないときは Sys_SmpRateHz
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxString CSelectDataDlg::GetText() const
{
	const int	nSel	= m_pList->GetSelection();
	return (nSel > 0 && nSel <= m_data.GetChannels()) ? ToWx(m_data.GetChannel(nSel - 1).GetTagName())
		: wxString("Sys_SmpRateHz");
}

//---------------------------------------------------------------------------------------------------------------------
//	演算データ設定
//---------------------------------------------------------------------------------------------------------------------

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CFormulaDlg::CFormulaDlg
// [機能]	「演算データ設定」の画面を作る
// [引数]	pParent		: 親のウィンドウ
//			anal		: 今の解析の条件。演算処理の設定を写して編集する
//			data		: 対象のデータ
//			settings	: アプリの設定と履歴
//			strDataDir	: 読込の画面の最初のフォルダー
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CFormulaDlg::CFormulaDlg(wxWindow* pParent, const CAnalysisState& anal, const CHsDataMF& data, CAppSettings& settings,
	const wxString& strDataDir)
	: wxDialog(pParent, wxID_ANY, U("演算データ設定"), wxDefaultPosition, wxDefaultSize,
		wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER)
	, m_data(data)
	, m_settings(settings)
	, m_strDataDir(strDataDir)
	, m_strPath(anal.strFormulaPath)
{
	// 計算ステップと再計算の指定===================================================================
	HsInitDialog(*this);
	m_work.CopySettings(anal.formula);
	wxBoxSizer*	pBody	= new wxBoxSizer(wxVERTICAL);
	pBody->Add(CreateTopRow(anal), 0, wxBOTTOM, FromDIP(4));

	// 出力データ、事前計算、時系列計算の欄=========================================================
	pBody->Add(CreateMiddle(), 1, wxEXPAND);
	CreateCalcArea(pBody);

	// 下のボタンと内容の表示=======================================================================
	wxSizer*	pButtons	= CreateButtons();
	ShowControls();
	HsFinishDialog(*this, pBody, pButtons);
	BindEvents();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CFormulaDlg::CreateTopRow
// [機能]	計算ステップと再計算の指定の行を作る
// [引数]	anal	: 今の解析の条件
// [戻値]	並べたサイザー
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxSizer* CFormulaDlg::CreateTopRow(const CAnalysisState& anal)
{
	wxBoxSizer*	pTop	= new wxBoxSizer(wxHORIZONTAL);
	pTop->Add(new wxStaticText(this, wxID_ANY, U("計算ステップ")), 0, wxALIGN_CENTRE_VERTICAL | wxRIGHT, FromDIP(3));
	m_pStep			= new wxTextCtrl(this, ID_STEP, wxString(), wxDefaultPosition, HsDlu(this, 32), wxTE_RIGHT);
	HsDigitsOnly(m_pStep);
	pTop->Add(m_pStep);
	// 旧版は、文字が左でチェックが右
	m_pRecalcAuto	= new wxCheckBox(this, ID_RECALC_AUTO, U("OK時に再計算"), wxDefaultPosition, wxDefaultSize,
		wxALIGN_RIGHT);
	m_pRecalcLoad	= new wxCheckBox(this, ID_RECALC_LOAD, U("データ読込時に再計算"), wxDefaultPosition, wxDefaultSize,
		wxALIGN_RIGHT);
	m_pRecalcAuto->SetValue(anal.bRecalcAuto);
	m_pRecalcLoad->SetValue(anal.bRecalcLoad);
	pTop->Add(m_pRecalcAuto, 0, wxALIGN_CENTRE_VERTICAL | wxLEFT, HsDlu(this, 22).x);
	pTop->Add(m_pRecalcLoad, 0, wxALIGN_CENTRE_VERTICAL | wxLEFT, HsDlu(this, 6).x);
	return pTop;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CFormulaDlg::CreateMiddle
// [機能]	左に出力データ、右に事前計算の欄を作る
// [引数]	なし
// [戻値]	並べたサイザー
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxSizer* CFormulaDlg::CreateMiddle()
{
	// 左に出力データ、右に事前計算-----------------------------------------------------------------
	wxBoxSizer*	pLeft	= new wxBoxSizer(wxVERTICAL);
	pLeft->Add(NewHeader(this, "出力データ", { { ID_EDIT, "編集" }, { ID_ADD, "追加" }, { ID_DEL, "削除" } }, 27), 0,
		wxEXPAND);
	m_pOutputs		= new wxListBox(this, ID_OUTPUTS, wxDefaultPosition, HsDlu(this, 135, 90), 0, nullptr,
		wxLB_HSCROLL);
	pLeft->Add(m_pOutputs, 1, wxEXPAND);
	wxBoxSizer*	pRight	= new wxBoxSizer(wxVERTICAL);
	pRight->Add(NewHeader(this, "事前計算", { { ID_INSERT_PRE, "データ挿入" } }, 50), 0, wxEXPAND);
	m_pPre			= new wxTextCtrl(this, ID_PRE, wxString(), wxDefaultPosition, HsDlu(this, 139, 90),
		FORMULA_EDIT_STYLE);
	pRight->Add(m_pPre, 1, wxEXPAND);
	wxBoxSizer*	pMiddle	= new wxBoxSizer(wxHORIZONTAL);
	pMiddle->Add(pLeft, 135, wxEXPAND);
	pMiddle->Add(pRight, 139, wxEXPAND | wxLEFT, HsDlu(this, 3).x);
	return pMiddle;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CFormulaDlg::CreateCalcArea
// [機能]	時系列計算の見出しと式の欄を作り、pBody に加える
// [引数]	pBody	: 加えるサイザー
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CFormulaDlg::CreateCalcArea(wxBoxSizer* pBody)
{
	// 下に時系列計算-------------------------------------------------------------------------------
	pBody->Add(NewHeader(this, "時系列計算", { { ID_INSERT_CALC, "データ挿入" } }, 50), 0, wxEXPAND | wxTOP,
		FromDIP(2));
	m_pCalc			= new wxTextCtrl(this, ID_CALC, wxString(), wxDefaultPosition, HsDlu(this, 277, 96),
		FORMULA_EDIT_STYLE);
	pBody->Add(m_pCalc, 1, wxEXPAND);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CFormulaDlg::CreateButtons
// [機能]	OK、読込、保存、取消のボタンの列を作る
// [引数]	なし
// [戻値]	並べたサイザー
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxSizer* CFormulaDlg::CreateButtons()
{
	wxButton*	pOk		= HsNewDluButton(this, wxID_OK, "OK");
	pOk->SetDefault();
	wxButton*	pLoad	= HsNewDluButton(this, ID_LOAD, "読込");
	wxButton*	pSave	= HsNewDluButton(this, ID_SAVE, "保存");
	wxButton*	pCancel	= HsNewDluButton(this, wxID_CANCEL, "ｷｬﾝｾﾙ");
	return HsSpreadButtons({ pOk, pLoad, pSave, pCancel });
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CFormulaDlg::BindEvents
// [機能]	ボタンと一覧のイベントを登録する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CFormulaDlg::BindEvents()
{
	// 入力が正しくないときは、OK で閉じない
	Bind(wxEVT_BUTTON, [this](wxCommandEvent& event) { if (ReadControls()) { event.Skip(); } }, wxID_OK);
	Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { OnEditOutput(false); }, ID_EDIT);
	Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { OnEditOutput(true); }, ID_ADD);
	Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { OnDeleteOutput(); }, ID_DEL);
	Bind(wxEVT_LISTBOX_DCLICK, [this](wxCommandEvent&) { OnEditOutput(false); }, ID_OUTPUTS);
	Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { OnInsert(*m_pPre); }, ID_INSERT_PRE);
	Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { OnInsert(*m_pCalc); }, ID_INSERT_CALC);
	// 設定の読込と保存-----------------------------------------------------------------------------
	Bind(wxEVT_BUTTON, &CFormulaDlg::OnLoad, this, ID_LOAD);
	Bind(wxEVT_BUTTON, &CFormulaDlg::OnSave, this, ID_SAVE);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CFormulaDlg::OnLoad
// [機能]	「読込」のボタン。選んだ演算処理の設定ファイルを読む
// [引数]	event	: 使わない
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CFormulaDlg::OnLoad(wxCommandEvent&)
{
	const wxString	strPath	= HsAskFile(this, "演算処理設定の読み込み", FCF_FILTER, m_strDataDir, false, "fcf");
	if (!strPath.empty())
	{
		LoadFile(strPath);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CFormulaDlg::OnSave
// [機能]	「保存」のボタン。演算処理の設定をファイルに書く
// [引数]	event	: 使わない
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CFormulaDlg::OnSave(wxCommandEvent&)
{
	const wxFileName	name(ToWx(m_strPath));
	const wxString		strDir	= name.GetPath().empty() ? m_settings.DefaultDir(wxString()) : name.GetPath();
	const wxString		strPath	= HsAskFile(this, "演算処理設定の保存", FCF_FILTER, strDir, true, "fcf",
		name.GetFullName());
	if (!strPath.empty() && !SaveFile(strPath))
	{
		HsUi().Message(this, U("保存できません。") + "\n" + strPath, wxICON_EXCLAMATION);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CFormulaDlg::ShowControls
// [機能]	編集中の設定 m_work を画面に表示する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CFormulaDlg::ShowControls()
{
	CHsString	str;
	m_work.GetPreFormaula(str);
	wxString	strPre	= ToWx(str);
	// 入力欄の改行は LF にそろえる
	strPre.Replace("\r\n", "\n");
	m_pPre->ChangeValue(strPre);
	m_work.GetFormaula(str);
	wxString	strCalc	= ToWx(str);
	strCalc.Replace("\r\n", "\n");
	m_pCalc->ChangeValue(strCalc);
	m_pStep->ChangeValue(wxString::Format("%u", m_work.GetStep()));
	ShowOutputs();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CFormulaDlg::ShowOutputs
// [機能]	出力データの一覧を作り直す。選択は、項目があれば残す
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CFormulaDlg::ShowOutputs()
{
	const int	nSel	= m_pOutputs->GetSelection();
	m_pOutputs->Clear();
	for (int i = 0; i < m_work.GetOutputCount(); ++i)
	{
		const CHsScaleData&	output	= m_work.GetOutput(i);
		m_pOutputs->Append(ToWx(output.GetDataName()) + "[" + ToWx(output.GetTagName()) + "]");
	}
	if (nSel >= 0 && nSel < m_work.GetOutputCount())
	{
		m_pOutputs->SetSelection(nSel);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CFormulaDlg::ReadControls
// [機能]	入力欄の内容を m_work に取り込む
// [引数]	なし
// [戻値]	true:取り込んだ、false:計算ステップが正しくない
// [備考]	false のときは、理由を知らせる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CFormulaDlg::ReadControls()
{
	// 計算ステップは 1 以上 UINT_MAX 以下の整数
	unsigned long long	nStep	= 0;
	wxString			str		= m_pStep->GetValue();
	if (!str.Trim().Trim(false).ToULongLong(&nStep) || nStep < 1 || nStep > UINT_MAX || str.StartsWith("-"))
	{
		HsUi().Message(this, U("1 から 4294967295 の間の整数を入力してください。"), wxICON_EXCLAMATION);
		return false;
	}
	m_work.SetStep(static_cast<uint32_t>(nStep));
	m_work.SetPreFormaula(m_pPre->GetValue().utf8_str());
	m_work.SetFormaula(m_pCalc->GetValue().utf8_str());
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CFormulaDlg::Apply
// [機能]	画面の内容を anal に写す。OK で閉じたときに呼ぶ
// [引数]	anal	: 写し先の解析の条件
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CFormulaDlg::Apply(CAnalysisState& anal) const
{
	anal.formula.CopySettings(m_work);
	anal.strFormulaPath	= m_strPath;
	anal.bRecalcAuto	= m_pRecalcAuto->GetValue();
	anal.bRecalcLoad	= m_pRecalcLoad->GetValue();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CFormulaDlg::LoadFile
// [機能]	演算処理の設定ファイルを読んで表示し、履歴に加える
// [引数]	strPath	: 読むファイル
// [戻値]	true:読めた、false:読めない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CFormulaDlg::LoadFile(const wxString& strPath)
{
	// 旧版は、読めなくても内容を消して履歴に加える
	const bool	bOk	= m_work.Load(strPath.utf8_str());
	m_strPath = strPath.utf8_str().data();
	ShowControls();
	m_settings.AddHistory(HISTORY_FCF, strPath);
	return bOk;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CFormulaDlg::SaveFile
// [機能]	画面の内容を演算処理の設定ファイルに書いて、履歴に加える
// [引数]	strPath	: 書くファイル
// [戻値]	true:書いた、または入力の誤りを知らせて書かなかった。false:書けない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CFormulaDlg::SaveFile(const wxString& strPath)
{
	if (!ReadControls())
	{
		return true;		// 理由は知らせた
	}
	if (!m_work.Save(strPath.utf8_str()))
	{
		return false;
	}
	m_strPath = strPath.utf8_str().data();
	m_settings.AddHistory(HISTORY_FCF, strPath);
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CFormulaDlg::OnEditOutput
// [機能]	出力データの設定画面を出して、選んでいる出力データを置き換えるか、末尾に追加する
// [引数]	bAdd	: true:追加、false:選んでいる項目の編集
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CFormulaDlg::OnEditOutput(bool bAdd)
{
	// 編集する項目の確認===========================================================================
	const int	nSel	= m_pOutputs->GetSelection();
	if (!bAdd && (nSel < 0 || nSel >= m_work.GetOutputCount()))
	{
		HsUi().Message(this, U("編集するデータを選択して下さい"), wxICON_EXCLAMATION);
		return;
	}
	// 設定の画面===================================================================================
	// 出力データを画面の項目に写す
	const auto	Get	= [](const CHsScaleData& src)
	{
		SOutputData	data;
		data.strTag		= ToWx(src.GetTagName());
		data.strName	= ToWx(src.GetDataName());
		data.strUnit	= ToWx(src.GetUnit());
		data.dZero		= src.GetZero();
		data.dFull		= src.GetFull();
		data.nDigit		= src.GetDigit();
		return data;
	};
	COutputDataDlg	dlg(this, bAdd ? SOutputData() : Get(m_work.GetOutput(nSel)));
	if (HsUi().ShowModal(dlg) != wxID_OK)
	{
		return;
	}
	// 入力の確認===================================================================================
	const SOutputData	data	= dlg.GetData();
	// 画面の項目を出力データとして加える
	const auto	Add	= [](CHsFormulaAnal& anal, const SOutputData& d)
	{
		anal.AddOutput(d.strTag.utf8_str(), d.strName.utf8_str(), d.strUnit.utf8_str(), d.dZero, d.dFull, d.nDigit);
	};
	// 長すぎる文字列は空になる。タグと名称が空なら何も変えない(旧版と同じ)
	CHsFormulaAnal	check;
	Add(check, data);
	if (check.GetOutput(0).GetTagName().IsEmpty() || check.GetOutput(0).GetDataName().IsEmpty())
	{
		return;
	}
	// 出力データを作り直す=========================================================================
	CHsFormulaAnal	old;
	old.CopySettings(m_work);
	m_work.ClearOutput();
	for (int i = 0; i < old.GetOutputCount(); ++i)
	{
		Add(m_work, (!bAdd && i == nSel) ? data : Get(old.GetOutput(i)));
	}
	if (bAdd)
	{
		Add(m_work, data);
	}
	ShowOutputs();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CFormulaDlg::OnDeleteOutput
// [機能]	選んでいる出力データを削除する
// [引数]	なし
// [戻値]	なし
// [備考]	選んでいなければ知らせる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CFormulaDlg::OnDeleteOutput()
{
	const int	nSel	= m_pOutputs->GetSelection();
	if (nSel < 0 || nSel >= m_work.GetOutputCount())
	{
		HsUi().Message(this, U("削除するデータを選択して下さい"), wxICON_EXCLAMATION);
		return;
	}
	// 削除する項目を除いて、出力データを作り直す
	CHsFormulaAnal	old;
	old.CopySettings(m_work);
	m_work.ClearOutput();
	for (int i = 0; i < old.GetOutputCount(); ++i)
	{
		if (i != nSel)
		{
			const CHsScaleData&	src	= old.GetOutput(i);
			m_work.AddOutput(src.GetTagName(), src.GetDataName(), src.GetUnit(), src.GetZero(), src.GetFull(), src.GetDigit());
		}
	}
	ShowOutputs();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CFormulaDlg::OnInsert
// [機能]	データを選んで、式の入力欄の選択範囲を置き換える
// [引数]	edit	: 挿入先の入力欄
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CFormulaDlg::OnInsert(wxTextCtrl& edit)
{
	CSelectDataDlg	dlg(this, m_data);
	if (HsUi().ShowModal(dlg) != wxID_OK)
	{
		return;
	}
	long	nFrom	= 0;
	long	nTo		= 0;
	edit.GetSelection(&nFrom, &nTo);
	edit.Replace(nFrom, nTo, dlg.GetText());
	edit.SetFocus();
}

//---------------------------------------------------------------------------------------------------------------------
//	複数区間解析条件
//---------------------------------------------------------------------------------------------------------------------

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMultiRangeDlg::CMultiRangeDlg
// [機能]	「複数区間解析条件設定」の画面を作る
// [引数]	pParent		: 親のウィンドウ
//			info		: 今の条件
//			strDataDir	: 設定読込の画面の最初のフォルダー
//			strLastLoad	: 設定保存の画面の最初のフォルダー
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CMultiRangeDlg::CMultiRangeDlg(wxWindow* pParent, const CHsCalcRangeInfo& info, const wxString& strDataDir,
	const wxString& strLastLoad)
	: wxDialog(pParent, wxID_ANY, U("複数区間解析条件設定"), wxDefaultPosition, wxDefaultSize,
		wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX)
	, m_info(info)
	, m_strDataDir(strDataDir)
	, m_strLastLoad(strLastLoad)
{
	HsInitDialog(*this);
	// 欄、表、下のボタン===========================================================================
	wxSizer*	pHead	= CreateHead();
	CreateGrid();
	wxBoxSizer*	pBody	= new wxBoxSizer(wxHORIZONTAL);
	pBody->Add(pHead, 0, wxRIGHT, HsDlu(this, 3).x);
	pBody->Add(m_pGrid, 1, wxEXPAND);
	wxSizer*	pButtons	= CreateButtons();
	ShowControls();
	HsFinishDialog(*this, pBody, pButtons);
	BindEvents();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMultiRangeDlg::CreateHead
// [機能]	設定単位、基準点オフセット、分割数の欄を作る
// [引数]	なし
// [戻値]	並べたサイザー
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxSizer* CMultiRangeDlg::CreateHead()
{
	const char* const	apszUnit[]	= { "Data(No)", "nsec", "usec.", "msec.", "秒", "分", "時", "日", "週" };
	wxArrayString	astrUnit;
	for (const char* psz : apszUnit)
	{
		astrUnit.Add(U(psz));
	}
	wxFlexGridSizer*	pHead	= new wxFlexGridSizer(2, FromDIP(6), FromDIP(2));
	const auto	Label	= [this, pHead](const char* pszLabel)
	{
		pHead->Add(HsNewLabel(this, pszLabel, 49), 0, wxALIGN_CENTRE_VERTICAL);
	};
	Label("設定単位");
	m_pUnit		= new wxChoice(this, ID_UNIT, wxDefaultPosition, HsDlu(this, 42), astrUnit);
	pHead->Add(m_pUnit, 0, wxEXPAND);
	Label("基準点オフセット");
	m_pOffset	= new CHsNumberText(this, ID_OFFSET, -1, HsDlu(this, 42));
	m_pOffset->SetRange(-FLT_MAX, FLT_MAX);
	pHead->Add(m_pOffset, 0, wxEXPAND);
	Label("分割数");
	m_pCount	= new CHsNumberText(this, ID_COUNT, 0, HsDlu(this, 42), wxTE_PROCESS_ENTER);
	m_pCount->SetRange(0, INT_MAX);
	HsDigitsOnly(m_pCount);
	pHead->Add(m_pCount, 0, wxEXPAND);
	return pHead;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMultiRangeDlg::CreateGrid
// [機能]	区間の表を作る
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMultiRangeDlg::CreateGrid()
{
	m_pGrid		= new CHsDlgGrid(this, ID_GRID);
	m_pGrid->SetInitialSize(HsDlu(this, 120, 129));
	m_pGrid->Make(0, 3);
	m_pGrid->HideRowLabels();
	m_pGrid->SetColLabelValue(0, "IDX");
	m_pGrid->SetColLabelValue(1, U("オフセット"));
	m_pGrid->SetColLabelValue(2, U("計算範囲"));
	m_pGrid->SetFixedColumn(0);
	m_pGrid->SetColAlign(1, wxALIGN_RIGHT);
	m_pGrid->SetColAlign(2, wxALIGN_RIGHT);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMultiRangeDlg::CreateButtons
// [機能]	OK、設定保存、設定読込、取消のボタンの列を作る
// [引数]	なし
// [戻値]	並べたサイザー
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxSizer* CMultiRangeDlg::CreateButtons()
{
	// 旧版は、大きさを変えても左下に寄せたまま
	wxBoxSizer*	pButtons	= new wxBoxSizer(wxHORIZONTAL);
	const auto	Button	= [this, pButtons](int nId, const char* psz)
	{
		wxButton*	pButton	= HsNewDluButton(this, nId, psz);
		pButtons->Add(pButton, 0, wxRIGHT, HsDlu(this, 4).x);
		return pButton;
	};
	Button(wxID_OK, "OK")->SetDefault();
	Button(ID_SAVE, "設定保存");
	Button(ID_LOAD, "設定読込");
	Button(wxID_CANCEL, "ｷｬﾝｾﾙ");
	pButtons->AddStretchSpacer();
	return pButtons;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMultiRangeDlg::BindEvents
// [機能]	表、欄、ボタンのイベントを登録する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMultiRangeDlg::BindEvents()
{
	// 分割数と表の値の取り込み---------------------------------------------------------------------
	m_pCount->Bind(wxEVT_KILL_FOCUS, [this](wxFocusEvent& event) { ApplyCount(); event.Skip(); });
	m_pCount->Bind(wxEVT_TEXT_ENTER, [this](wxCommandEvent&) { ApplyCount(); });
	m_pGrid->Bind(wxEVT_GRID_CELL_CHANGED, [this](wxGridEvent& event)
	{
		SetCell(event.GetRow(), event.GetCol());
		event.Skip();
	});
	// OK、設定保存、設定読込-----------------------------------------------------------------------
	Bind(wxEVT_BUTTON, [this](wxCommandEvent& event) { m_pGrid->SaveEditControlValue(); ReadControls(); event.Skip(); },
		wxID_OK);
	Bind(wxEVT_BUTTON, &CMultiRangeDlg::OnSave, this, ID_SAVE);
	Bind(wxEVT_BUTTON, &CMultiRangeDlg::OnLoad, this, ID_LOAD);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMultiRangeDlg::OnSave
// [機能]	「設定保存」のボタン。条件ファイルを選んで書く
// [引数]	event	: 使わない
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMultiRangeDlg::OnSave(wxCommandEvent&)
{
	const wxString	strPath	= HsAskFile(this, "複数区間解析条件ファイルを保存", MCC_FILTER, m_strLastLoad, true, "MCC");
	if (!strPath.empty() && !SaveFile(strPath))
	{
		HsUi().Message(this, U("保存できません。") + "\n" + strPath, wxICON_EXCLAMATION);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMultiRangeDlg::OnLoad
// [機能]	「設定読込」のボタン。条件ファイルを選んで読む
// [引数]	event	: 使わない
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMultiRangeDlg::OnLoad(wxCommandEvent&)
{
	const wxString	strPath	= HsAskFile(this, "複数区間解析条件ファイルを開く", MCC_FILTER, m_strDataDir, false, "MCC");
	if (!strPath.empty())
	{
		LoadFile(strPath);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMultiRangeDlg::ShowControls
// [機能]	m_info の内容を画面に表示する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMultiRangeDlg::ShowControls()
{
	// 設定単位の一覧の番号は、m_nRangeType に 1 を足した値
	const int	nUnit	= m_info.m_nRangeType + 1;
	m_pUnit->SetSelection(nUnit >= 0 && nUnit < static_cast<int>(m_pUnit->GetCount()) ? nUnit : 0);
	m_pOffset->SetNumber(m_info.m_daDelay[0]);
	m_pCount->SetNumber(m_info.GetMultiCount());
	ShowGrid();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMultiRangeDlg::ShowGrid
// [機能]	m_info の区間の値で、表を作り直す
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMultiRangeDlg::ShowGrid()
{
	const wxGridUpdateLocker	lock(m_pGrid);		// 行ごとに描き直さない
	if (m_pGrid->GetNumberRows() > 0)
	{
		m_pGrid->DeleteRows(0, m_pGrid->GetNumberRows());
	}
	const int	nCount	= m_info.GetMultiCount();
	if (nCount <= 0)
	{
		m_pGrid->FitColumns();
		return;
	}
	// 配列の先頭は基準点の分なので、区間の値は 1 番から
	m_pGrid->AppendRows(nCount);
	for (int i = 0; i < nCount; ++i)
	{
		m_pGrid->SetCellValue(i, 0, wxString::Format("%d", i + 1));
		m_pGrid->SetCellValue(i, 1, wxString::Format("%.15g", m_info.m_daDelay[i + 1]));
		m_pGrid->SetCellValue(i, 2, wxString::Format("%.15g", m_info.m_daRange[i + 1]));
	}
	m_pGrid->FitColumns();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMultiRangeDlg::SetCell
// [機能]	表の1セルの値を m_info に取り込む
// [引数]	nRow	: 行(0から)
//			nCol	: 列。1:オフセット、2:計算範囲
// [戻値]	なし
// [備考]	範囲外の行と列は何もしない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMultiRangeDlg::SetCell(int nRow, int nCol)
{
	if (nRow < 0 || nRow >= m_info.GetMultiCount() || nCol < 1 || nCol > 2)
	{
		return;
	}
	// 旧版は atof。数値で始まらなければ 0
	const double	d	= std::strtod(m_pGrid->GetCellValue(nRow, nCol).utf8_str(), nullptr);
	(nCol == 1 ? m_info.m_daDelay : m_info.m_daRange)[nRow + 1] = d;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMultiRangeDlg::ReadControls
// [機能]	画面の内容を m_info に取り込む
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMultiRangeDlg::ReadControls()
{
	m_info.m_nRangeType	= m_pUnit->GetSelection() - 1;
	m_info.m_daDelay[0]	= m_pOffset->GetNumber();
	ApplyCount();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMultiRangeDlg::ApplyCount
// [機能]	分割数の欄の値を表に反映する
// [引数]	なし
// [戻値]	なし
// [備考]	分割数が変わらなければ何もしない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMultiRangeDlg::ApplyCount()
{
	const int	nNew	= m_pCount->GetInt();
	if (nNew != m_info.GetMultiCount())
	{
		m_pGrid->SaveEditControlValue();
		m_info.SetMultiCount(nNew);
		m_pCount->SetNumber(m_info.GetMultiCount());
		ShowGrid();
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMultiRangeDlg::LoadFile
// [機能]	条件ファイルを読んで表示する
// [引数]	strPath	: 読むファイル
// [戻値]	true:読めた、false:読めない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CMultiRangeDlg::LoadFile(const wxString& strPath)
{
	const bool	bOk	= m_info.Load(strPath.utf8_str(), true);
	ShowControls();
	return bOk;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMultiRangeDlg::SaveFile
// [機能]	画面の内容を取り込んで、条件ファイルに書く
// [引数]	strPath	: 書くファイル
// [戻値]	true:書いた、false:書けない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CMultiRangeDlg::SaveFile(const wxString& strPath)
{
	ReadControls();
	return m_info.Save(strPath.utf8_str());
}

//---------------------------------------------------------------------------------------------------------------------
//	フィルタ
//---------------------------------------------------------------------------------------------------------------------
namespace
{
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	IsSmooth
	// [機能]	点数を指定する平滑化の種類かを調べる
	// [引数]	eType	: フィルターの種類
	// [戻値]	true:移動平均か中央値平均
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool IsSmooth(EHsFilterType eType)
	{
		return eType == EHsFilterType::MovingAvg || eType == EHsFilterType::Median;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	NewFilterRow
	// [機能]	フィルタ設定の画面の行を作って、pBody に加える
	// [引数]	pDlg	: 画面
	//			pBody	: 行を加えるサイザー
	//			nAbove	: 上の間隔(ダイアログ単位)
	// [戻値]	作った行
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxBoxSizer* NewFilterRow(wxWindow* pDlg, wxBoxSizer* pBody, int nAbove)
	{
		wxBoxSizer*	pRow	= new wxBoxSizer(wxHORIZONTAL);
		pBody->Add(pRow, 0, wxEXPAND | wxTOP, HsDlu(pDlg, -1, nAbove).y);
		return pRow;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	PutFilterItem
	// [機能]	フィルタ設定の画面の行に部品を加える。隠した部品の場所は空けておく
	// [引数]	pDlg	: 画面
	//			pRow	: 行
	//			pWnd	: 加える部品
	//			nGap	: 左の間隔(ダイアログ単位)
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void PutFilterItem(wxWindow* pDlg, wxBoxSizer* pRow, wxWindow* pWnd, int nGap = 0)
	{
		pRow->Add(pWnd, 0, wxALIGN_CENTRE_VERTICAL | wxLEFT | wxRESERVE_SPACE_EVEN_IF_HIDDEN, HsDlu(pDlg, nGap).x);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CFilterDlg::CFilterDlg
// [機能]	「フィルタ設定」の画面を作る
// [引数]	pParent	: 親のウィンドウ
//			data	: 対象のデータ
//			setting	: 前回の値
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CFilterDlg::CFilterDlg(wxWindow* pParent, const CHsDataMF& data, const HsFilterSetting& setting)
	: wxDialog(pParent, wxID_ANY, U("フィルタ設定"))
	, m_data(data)
	, m_setting(setting)
{
	HsInitDialog(*this);
	// 行ごとの部品=================================================================================
	wxBoxSizer*	pBody	= new wxBoxSizer(wxVERTICAL);
	CreateTypeRow(pBody);
	CreateValueRows(pBody);
	CreateItemRow(pBody);
	CreateNameRows(pBody);

	// ボタンと内容の表示===========================================================================
	wxSizer*	pButtons	= CreateButtons();
	OnType();
	OnItem();
	HsFinishDialog(*this, pBody, pButtons);
	BindEvents();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CFilterDlg::CreateTypeRow
// [機能]	種類と全域適用の行を作る
// [引数]	pBody	: 行を加えるサイザー
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CFilterDlg::CreateTypeRow(wxBoxSizer* pBody)
{
	wxArrayString	astrType;
	for (int i = 0; i < HS_FILTER_TYPES; ++i)
	{
		astrType.Add(U(HsFilterTypeName(static_cast<EHsFilterType>(i))));
	}
	wxBoxSizer*	pRow	= NewFilterRow(this, pBody, 0);
	PutFilterItem(this, pRow, HsNewLabel(this, "種類", 22));
	m_pType	= new wxChoice(this, ID_TYPE, wxDefaultPosition, HsDlu(this, 103), astrType);
	m_pType->SetSelection(static_cast<int>(m_setting.eType));
	PutFilterItem(this, pRow, m_pType, 3);
	pRow->AddStretchSpacer();
	m_pAll	= new wxCheckBox(this, ID_ALL, U("全域適用"), wxDefaultPosition, wxDefaultSize, wxALIGN_RIGHT);
	m_pAll->SetValue(m_setting.bAllRange);
	PutFilterItem(this, pRow, m_pAll);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CFilterDlg::CreateValueRows
// [機能]	値の欄の2行を作る
// [引数]	pBody	: 行を加えるサイザー
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CFilterDlg::CreateValueRows(wxBoxSizer* pBody)
{
	for (int i = 0; i < 2; ++i)
	{
		wxBoxSizer*	pRow = NewFilterRow(this, pBody, i == 0 ? 5 : 2);
		m_apLabel[i] = HsNewLabel(this, "", 80);
		PutFilterItem(this, pRow, m_apLabel[i]);
		m_apValue[i] = new CHsNumberText(this, ID_VALUE1 + i, -1, HsDlu(this, 43));
		PutFilterItem(this, pRow, m_apValue[i], 3);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CFilterDlg::CreateItemRow
// [機能]	対象の項目の行を作る
// [引数]	pBody	: 行を加えるサイザー
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CFilterDlg::CreateItemRow(wxBoxSizer* pBody)
{
	wxBoxSizer*	pRow	= NewFilterRow(this, pBody, 3);
	PutFilterItem(this, pRow, HsNewLabel(this, "項目", 22));
	m_pItem		= NewChannelChoice(this, ID_ITEM, m_data, "[]");
	m_pItem->SetInitialSize(HsDlu(this, 114));
	m_pItem->SetSelection(m_setting.nChannel >= 0 && m_setting.nChannel < m_data.GetChannels()
		? m_setting.nChannel : wxNOT_FOUND);
	PutFilterItem(this, pRow, m_pItem, 3);
	PutFilterItem(this, pRow, HsNewDluButton(this, ID_SELECT, "選択", 22), 1);
	m_pSource	= new wxStaticText(this, wxID_ANY, wxString(), wxDefaultPosition, HsDlu(this, 102, 13),
		wxST_NO_AUTORESIZE | wxBORDER_SIMPLE);
	PutFilterItem(this, pRow, m_pSource, 4);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CFilterDlg::CreateNameRows
// [機能]	結果の名称とタグの行を作る
// [引数]	pBody	: 行を加えるサイザー
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CFilterDlg::CreateNameRows(wxBoxSizer* pBody)
{
	wxBoxSizer*	pRow	= NewFilterRow(this, pBody, 3);
	pRow->AddStretchSpacer();
	pRow->Add(new wxStaticText(this, wxID_ANY, U("データタグ↓"), wxDefaultPosition, HsDlu(this, 102),
		wxALIGN_CENTRE_HORIZONTAL | wxST_NO_AUTORESIZE));
	pRow = NewFilterRow(this, pBody, 4);
	PutFilterItem(this, pRow, HsNewLabel(this, "名称", 22));
	m_pName		= new wxTextCtrl(this, ID_NAME, wxString(), wxDefaultPosition, HsDlu(this, 138));
	PutFilterItem(this, pRow, m_pName, 3);
	m_pTag		= new wxTextCtrl(this, ID_TAG, wxString(), wxDefaultPosition, HsDlu(this, 102));
	PutFilterItem(this, pRow, m_pTag, 3);
	m_pName->SetMaxLength(64);
	m_pTag->SetMaxLength(32);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CFilterDlg::CreateButtons
// [機能]	OK と取消のボタンの列を作る
// [引数]	なし
// [戻値]	並べたサイザー
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxSizer* CFilterDlg::CreateButtons()
{
	wxButton*	pOk	= HsNewDluButton(this, wxID_OK, "OK");
	pOk->SetDefault();
	m_pOk = pOk;
	wxButton*	pCancel	= HsNewDluButton(this, wxID_CANCEL, "ｷｬﾝｾﾙ");
	return HsSpreadButtons({ pOk, pCancel });
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CFilterDlg::BindEvents
// [機能]	選択とボタンのイベントを登録する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CFilterDlg::BindEvents()
{
	m_pType->Bind(wxEVT_CHOICE, [this](wxCommandEvent&)
	{
		ReadValues();		// 切り替える前の種類の値として取り込む
		m_setting.eType = static_cast<EHsFilterType>(m_pType->GetSelection());
		OnType();
		Layout();
		GetSizer()->SetSizeHints(this);
	});
	// 項目の変更と、データ選択の画面---------------------------------------------------------------
	m_pItem->Bind(wxEVT_CHOICE, [this](wxCommandEvent&)
	{
		ReadValues();		// 旧版は、項目を変えたときも値を範囲に入れて表示し直す
		ShowValues();
		OnItem();
	});
	Bind(wxEVT_BUTTON, &CFilterDlg::OnSelectItem, this, ID_SELECT);
	// OK で内容を取り込む--------------------------------------------------------------------------
	Bind(wxEVT_BUTTON, [this](wxCommandEvent& event)
	{
		ReadValues();
		m_setting.nChannel	= GetSourceChannel();
		m_setting.bAllRange	= m_pAll->GetValue();
		event.Skip();
	}, wxID_OK);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CFilterDlg::OnSelectItem
// [機能]	「選択」のボタン。データ選択の画面で対象の項目を選ぶ
// [引数]	event	: 使わない
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CFilterDlg::OnSelectItem(wxCommandEvent&)
{
	CSelectTagDlg	dlg(this, m_data, GetSourceChannel());
	if (HsUi().ShowModal(dlg) == wxID_OK)
	{
		m_pItem->SetSelection(dlg.GetChannel());
		ReadValues();
		ShowValues();
		OnItem();
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CFilterDlg::GetNewTag
// [機能]	結果のチャンネルのタグ名を返す
// [引数]	なし
// [戻値]	タグの欄の内容
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxString CFilterDlg::GetNewTag() const
{
	return m_pTag->GetValue();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CFilterDlg::UseForList
// [機能]	フィルター設定の条件の入力に使う画面にする
// [引数]	aCond	: フィルター設定の条件
//			nCount	: この条件より前にある条件の数
//			pEdit	: 画面に表示する条件。nullptr なら初期値のまま
// [戻値]	なし
// [備考]	条件はいつも全域にかけるので、「全域適用」を隠す
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CFilterDlg::UseForList(const CHsFilterCondArray& aCond, int64_t nCount, const HsFilterCond* pEdit)
{
	m_pAll->Hide();
	// 前の条件の結果を、項目の後ろに加える---------------------------------------------------------
	for (int64_t i = 0; i < nCount; ++i)
	{
		const HsFilterCond&	cond	= aCond[i];
		const wxString		strTag	= ToWx(cond.strTag);
		if (m_data.Tag2Index(cond.strTag) >= 0 || m_astrExtra.Index(strTag) != wxNOT_FOUND)
		{
			continue;
		}
		const int	nExtra	= m_astrExtra.Index(ToWx(cond.strSource));
		m_anExtra.Add(nExtra != wxNOT_FOUND ? m_anExtra[static_cast<size_t>(nExtra)] : m_data.Tag2Index(cond.strSource));
		m_astrExtra.Add(strTag);
		m_pItem->Append(wxString::Format(U("前の条件の結果(%s)"), strTag));
	}
	// 条件の内容を表示する-------------------------------------------------------------------------
	if (pEdit)
	{
		const int	nExtra	= m_astrExtra.Index(ToWx(pEdit->strSource));
		if (nExtra != wxNOT_FOUND)
		{
			m_pItem->SetSelection(m_data.GetChannels() + nExtra);
		}
		ShowValues();
		OnItem();
		m_pTag->ChangeValue(ToWx(pEdit->strTag));
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CFilterDlg::GetSourceChannel
// [機能]	選んでいる項目の、元になるチャンネルの番号を返す
// [引数]	なし
// [戻値]	番号。前の条件の結果なら、その元のチャンネル。わからなければ -1
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CFilterDlg::GetSourceChannel() const
{
	const int	nSel	= m_pItem->GetSelection();
	const int	nExtra	= nSel - m_data.GetChannels();
	return nExtra >= 0 ? m_anExtra[static_cast<size_t>(nExtra)] : nSel;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CFilterDlg::GetSourceTag
// [機能]	選んでいる項目のタグ名を返す
// [引数]	なし
// [戻値]	タグ名。選んでいなければ空
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxString CFilterDlg::GetSourceTag() const
{
	const int	nSel	= m_pItem->GetSelection();
	const int	nExtra	= nSel - m_data.GetChannels();
	return nExtra >= 0 ? m_astrExtra[static_cast<size_t>(nExtra)]
		: nSel >= 0 ? ToWx(m_data.GetChannel(nSel).GetTagName()) : wxString();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CFilterDlg::OnType
// [機能]	フィルターの種類に合わせて、欄の見出しと表示を切り替える
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CFilterDlg::OnType()
{
	// 種類ごとの、値の欄の見出し
	const char*	apszLabel[2]	= { "平均個数", "" };
	switch (m_setting.eType)
	{
	case EHsFilterType::LowPass:
	case EHsFilterType::HighPass:		apszLabel[0] = "カットオフ周波数 Hz";	break;
	case EHsFilterType::BandPass:		// どちらの欄が大きくてもよい
		apszLabel[0] = "カットオフ周波数(上) Hz";
		apszLabel[1] = "カットオフ周波数(下) Hz";
		break;
	case EHsFilterType::Differential:	apszLabel[0] = "乗数";	break;
	case EHsFilterType::Integral:		apszLabel[0] = "除数";	break;
	default:							break;
	}
	// 2つ目の欄は FFT(バンドパス)だけ
	const bool	bSecond	= m_setting.eType == EHsFilterType::BandPass;
	m_apLabel[0]->SetLabel(U(apszLabel[0]));
	m_apLabel[1]->SetLabel(U(apszLabel[1]));
	m_apLabel[1]->Show(bSecond);
	m_apValue[1]->Show(bSecond);
	ShowValues();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CFilterDlg::ReadValues
// [機能]	入力欄の値を、表示している種類の値として取り込む
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CFilterDlg::ReadValues()
{
	if (IsSmooth(m_setting.eType))
	{
		m_setting.nAvgCount	= m_apValue[0]->GetInt();
		return;
	}
	for (int i = 0; i < 2; ++i)
	{
		if (i == 0 || m_setting.eType == EHsFilterType::BandPass)
		{
			// 初期値のままなら、決めていないことにする。別のデータでは、その周波数の初期値を出す
			const double	dValue	= m_apValue[i]->GetNumber();
			m_setting.aadValue[static_cast<int>(m_setting.eType)][i] = dValue == m_adInitial[i] ? 0.0 : dValue;
		}
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CFilterDlg::ShowValues
// [機能]	表示している種類の値と、入力の範囲を欄に設定する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CFilterDlg::ShowValues()
{
	// 平滑化は点数。下限は移動平均が 2、中央値平均が 3
	if (IsSmooth(m_setting.eType))
	{
		m_apValue[0]->SetDecimal(0);
		m_apValue[0]->SetRange(m_setting.eType == EHsFilterType::MovingAvg ? 2.0 : 3.0,
			static_cast<double>(std::min<int64_t>(m_data.GetAbsSteps(), INT_MAX)));
		m_apValue[0]->SetNumber(m_setting.nAvgCount);
		return;
	}
	// その他は正の実数。決めていない値は、項目の周波数に合う初期値にする
	m_setting.nChannel = GetSourceChannel();
	for (int i = 0; i < 2; ++i)
	{
		m_adInitial[i] = HsDefaultFilterValue(m_setting.eType, i, HsChannelRateHz(m_data, m_setting.nChannel));
		m_apValue[i]->SetDecimal(-1);
		m_apValue[i]->SetRange(DBL_EPSILON, DBL_MAX);
		m_apValue[i]->SetNumber(m_setting.GetValue(m_data, i));
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CFilterDlg::OnItem
// [機能]	対象の項目に合わせて、タグ名の表示、結果の名称とタグを更新する
// [引数]	なし
// [戻値]	なし
// [備考]	項目を選んでいないか、接点のデータなら、OK を使えなくする
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CFilterDlg::OnItem()
{
	const int	nCh		= m_pItem->GetSelection();
	const bool	bValid	= nCh >= 0 && nCh < m_data.GetChannels();
	bool		bBit	= false;
	wxString	strTag;
	wxString	strName;
	if (bValid)
	{
		const CHsScaleData&	channel	= m_data.GetChannel(nCh);
		bBit	= channel.IsBitData();
		strTag	= ToWx(channel.GetTagName());
		strName	= ToWx(channel.GetDataName()) + U("-平滑化");		// 旧版は、結果の名称に使わない
		m_pTag->ChangeValue(ToWx(HsDefaultFilterTag(channel)));
	}
	else if (nCh >= m_data.GetChannels())		// 前の条件の結果
	{
		strTag = GetSourceTag();
		m_pTag->ChangeValue(strTag + "_FLT");
	}
	m_pSource->SetLabelText(strTag);
	m_pName->ChangeValue(strName);
	m_pOk->Enable(nCh >= 0 && !bBit);
}

//---------------------------------------------------------------------------------------------------------------------
//	2次元頻度
//---------------------------------------------------------------------------------------------------------------------

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHist2DDlg::CHist2DDlg
// [機能]	「２次元頻度解析設定」の画面を作る
// [引数]	pParent		: 親のウィンドウ
//			data		: 対象のデータ
//			x			: X軸の条件の初期値
//			y			: Y軸の条件の初期値
//			nStart		: 解析の範囲の最初の位置
//			nEnd		: 解析の範囲の終わりの位置(この位置は含まない)
//			strLastLoad	: 設定の読込と保存の画面の最初のフォルダー
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHist2DDlg::CHist2DDlg(wxWindow* pParent, const CHsDataMF& data, const HsHist2DAxis& x, const HsHist2DAxis& y,
	int64_t nStart, int64_t nEnd, const wxString& strLastLoad)
	// 旧版は、タイトルバーに×がない(Esc では閉じる)
	: wxDialog(pParent, wxID_ANY, U("２次元頻度解析設定"), wxDefaultPosition, wxDefaultSize, wxCAPTION)
	, m_data(data)
	, m_nStart(nStart)
	, m_nEnd(nEnd)
	, m_strLastLoad(strLastLoad)
{
	HsInitDialog(*this);
	m_aAxis[0] = x;
	m_aAxis[1] = y;
	// X軸とY軸の枠=================================================================================
	wxBoxSizer*	pBody	= new wxBoxSizer(wxVERTICAL);
	for (int a = 0; a < 2; ++a)
	{
		pBody->Add(CreateAxisGroup(a), 0, wxEXPAND | wxBOTTOM, FromDIP(4));
		BindAxisEvents(a);
	}

	// 解析の範囲の表示=============================================================================
	pBody->Add(CreateRangeInfo(), 0, wxLEFT, HsDlu(this, 7).x);

	// 下のボタン===================================================================================
	wxSizer*	pButtons	= CreateButtons();
	// 軸の条件を画面に表示する=====================================================================
	for (int a = 0; a < 2; ++a)
	{
		if (m_aAxis[a].nChannel < 0 || m_aAxis[a].nChannel >= data.GetChannels())
		{
			m_aAxis[a].nChannel = -1;		// 何も選んでいない(旧版の初期値)
		}
		HsHist2DCalcBins(m_aAxis[a]);
	}
	ShowControls();
	HsFinishDialog(*this, pBody, pButtons);
	BindEvents();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHist2DDlg::CreateAxisGroup
// [機能]	1つの軸の枠と、項目、範囲、ビンの部品を作る
// [引数]	a	: 0:X軸、1:Y軸
// [戻値]	枠のサイザー
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxSizer* CHist2DDlg::CreateAxisGroup(int a)
{
	SControls&		ctrl	= m_aCtrl[a];
	const int		nBase	= a * (ID_AXIS - ID_ITEM);
	wxStaticBoxSizer*	pGroup	= new wxStaticBoxSizer(wxVERTICAL, this, U(a == 0 ? "X軸データ" : "Y軸データ"));
	wxWindow*		pBox	= pGroup->GetStaticBox();
	// 部品を作る関数と、行に並べる関数-------------------------------------------------------------
	const auto	Edit	= [pBox, nBase](int nId, int nDecimal = -1)
	{
		return new CHsNumberText(pBox, nId + nBase, nDecimal, HsDlu(pBox, 40));
	};
	const auto	Value	= [pBox]
	{
		return new wxStaticText(pBox, wxID_ANY, wxString(), wxDefaultPosition, HsDlu(pBox, 40, 12),
			wxALIGN_RIGHT | wxST_NO_AUTORESIZE | wxBORDER_SUNKEN);
	};
	wxBoxSizer*	pRow	= nullptr;
	const auto	NewRow	= [this, pGroup, &pRow]
	{
		pRow = new wxBoxSizer(wxHORIZONTAL);
		pGroup->Add(pRow, 0, wxLEFT | wxRIGHT | wxBOTTOM, HsDlu(this, 4).x);
	};
	const auto	Put	= [this, &pRow](wxWindow* pWnd, int nGap = 0)
	{
		pRow->Add(pWnd, 0, wxALIGN_CENTRE_VERTICAL | wxLEFT, HsDlu(this, nGap).x);
	};
	const auto	Sep	= [pBox](int nWidth)
	{
		return new wxStaticText(pBox, wxID_ANY, U("～"), wxDefaultPosition, HsDlu(pBox, nWidth),
			wxALIGN_CENTRE_HORIZONTAL | wxST_NO_AUTORESIZE);
	};

	// 項目、範囲と最小最大、ビン幅とビン数の行-----------------------------------------------------
	NewRow();
	Put(HsNewLabel(pBox, "項目", 34));
	ctrl.pItem	= NewChannelChoice(pBox, ID_ITEM + nBase, m_data, nullptr);
	ctrl.pItem->SetInitialSize(HsDlu(pBox, 174));
	Put(ctrl.pItem, 4);
	Put(HsNewDluButton(pBox, ID_SELECT + nBase, "選択", 22), 2);
	NewRow();
	Put(HsNewLabel(pBox, "範囲", 34));
	ctrl.pFrom	= Edit(ID_FROM);
	Put(ctrl.pFrom, 4);
	Put(Sep(11));
	ctrl.pTo	= Edit(ID_TO);
	Put(ctrl.pTo);
	ctrl.pMin	= Value();
	Put(ctrl.pMin, 15);
	Put(Sep(12));
	ctrl.pMax	= Value();
	Put(ctrl.pMax);
	NewRow();
	Put(HsNewLabel(pBox, "ビン幅", 34));
	ctrl.pTick	= Edit(ID_TICK);
	Put(ctrl.pTick, 4);
	Put(HsNewLabel(pBox, "ビン数", 24), 1);
	ctrl.pBins	= Edit(ID_BINS, 0);
	Put(ctrl.pBins, 4);
	return pGroup;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHist2DDlg::BindAxisEvents
// [機能]	1つの軸の入力と選択のイベントを登録する
// [引数]	a	: 0:X軸、1:Y軸
// [戻値]	なし
// [備考]	CreateAxisGroup の後に呼ぶ
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHist2DDlg::BindAxisEvents(int a)
{
	SControls&	ctrl	= m_aCtrl[a];
	const int	nBase	= a * (ID_AXIS - ID_ITEM);
	for (wxTextCtrl* pEdit : { ctrl.pFrom, ctrl.pTo, ctrl.pTick })
	{
		// Skip して、入力欄の範囲の検査も行う
		pEdit->Bind(wxEVT_TEXT, [this](wxCommandEvent& event) { OnValue(false); event.Skip(); });
	}
	ctrl.pBins->Bind(wxEVT_TEXT, [this](wxCommandEvent& event) { OnValue(true); event.Skip(); });
	ctrl.pItem->Bind(wxEVT_CHOICE, [this, a](wxCommandEvent&)
	{
		m_aCtrl[a].pMin->SetLabel(wxString());
		m_aCtrl[a].pMax->SetLabel(wxString());
		m_aAxis[a].nChannel = m_aCtrl[a].pItem->GetSelection();
		Validate2D();
	});
	Bind(wxEVT_BUTTON, [this, a](wxCommandEvent&)
	{
		CSelectTagDlg	dlg(this, m_data, m_aCtrl[a].pItem->GetSelection());
		if (HsUi().ShowModal(dlg) == wxID_OK)
		{
			m_aCtrl[a].pItem->SetSelection(dlg.GetChannel());
			m_aAxis[a].nChannel = dlg.GetChannel();
			Validate2D();		// 旧版は、最小と最大の表示を残す
		}
	}, ID_SELECT + nBase);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHist2DDlg::CreateRangeInfo
// [機能]	解析の範囲の開始、終了、個数の表示を作る
// [引数]	なし
// [戻値]	並べたサイザー
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxSizer* CHist2DDlg::CreateRangeInfo()
{
	// 解析の範囲
	const wxString	strUnit	= ToWx(HsSampleRateUnit(m_data));
	// 位置を「時刻 単位(番号)」の文字列にする
	const auto	Time	= [this, &strUnit](int64_t nPos)
	{
		return HsTimeText(m_data, nPos) + " " + strUnit + wxString::Format("(%lld)", static_cast<long long>(nPos));
	};
	// 旧版の凹んだ枠の欄。長い値は幅を広げる
	const auto	Box	= [this](const wxString& str)
	{
		wxStaticText*	pText	= new wxStaticText(this, wxID_ANY, str, wxDefaultPosition, wxDefaultSize,
			wxALIGN_RIGHT | wxBORDER_SUNKEN);
		const wxSize	size	= HsDlu(this, 63, 12);
		pText->SetMinSize(wxSize(std::max(size.x, pText->GetBestSize().x), size.y));
		return pText;
	};
	// 開始、終了、個数
	wxFlexGridSizer*	pRange	= new wxFlexGridSizer(4, FromDIP(4), 0);
	pRange->Add(HsNewLabel(this, "解析範囲", 34), 0, wxRIGHT, HsDlu(this, 4).x);
	pRange->Add(Box(Time(m_nStart)));
	pRange->Add(new wxStaticText(this, wxID_ANY, U("～"), wxDefaultPosition, HsDlu(this, 14),
		wxALIGN_CENTRE_HORIZONTAL | wxST_NO_AUTORESIZE));
	pRange->Add(Box(Time(m_nEnd)));
	pRange->Add(HsNewLabel(this, "解析個数", 34), 0, wxRIGHT, HsDlu(this, 4).x);
	pRange->Add(Box(Time(m_nEnd - m_nStart)));
	return pRange;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHist2DDlg::CreateButtons
// [機能]	実行、設定読込、設定保存、範囲検索、取消のボタンの列を作る
// [引数]	なし
// [戻値]	並べたサイザー
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxSizer* CHist2DDlg::CreateButtons()
{
	wxButton*	pRun	= HsNewDluButton(this, wxID_OK, "実行");
	pRun->SetDefault();
	m_pOk = pRun;
	wxButton*	pLoad	= HsNewDluButton(this, ID_LOAD, "設定読込", 43);
	wxButton*	pSave	= HsNewDluButton(this, ID_SAVE, "設定保存", 43);
	wxButton*	pCheck	= HsNewDluButton(this, ID_CHECK, "範囲検索", 43);
	wxButton*	pCancel	= HsNewDluButton(this, wxID_CANCEL, "ｷｬﾝｾﾙ");
	return HsSpreadButtons({ pRun, pLoad, pSave, pCheck, pCancel });
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHist2DDlg::BindEvents
// [機能]	設定読込、設定保存、範囲検索のイベントを登録する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHist2DDlg::BindEvents()
{
	Bind(wxEVT_BUTTON, &CHist2DDlg::OnLoad, this, ID_LOAD);
	Bind(wxEVT_BUTTON, &CHist2DDlg::OnSave, this, ID_SAVE);
	Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { CheckRange(); }, ID_CHECK);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHist2DDlg::OnLoad
// [機能]	「設定読込」のボタン。設定ファイルを選んで読む
// [引数]	event	: 使わない
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHist2DDlg::OnLoad(wxCommandEvent&)
{
	const wxString	strPath	= HsAskFile(this, "演算処理設定の読み込み", MHC_FILTER, m_strLastLoad, false, "mhc");
	if (!strPath.empty() && !LoadFile(strPath))
	{
		HsUi().Message(this, U("ファイルを開けません。") + "\n" + strPath, wxICON_EXCLAMATION);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHist2DDlg::OnSave
// [機能]	「設定保存」のボタン。設定ファイルを選んで書く
// [引数]	event	: 使わない
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHist2DDlg::OnSave(wxCommandEvent&)
{
	const wxString	strPath	= HsAskFile(this, "演算処理設定の保存", MHC_FILTER, m_strLastLoad, true, "mhc");
	if (!strPath.empty() && !SaveFile(strPath))
	{
		HsUi().Message(this, U("保存できません。") + "\n" + strPath, wxICON_EXCLAMATION);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHist2DDlg::ShowControls
// [機能]	2軸の条件と、欄の入力の範囲を画面に設定する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHist2DDlg::ShowControls()
{
	for (int a = 0; a < 2; ++a)
	{
		const HsHist2DAxis&	axis	= m_aAxis[a];
		SControls&			ctrl	= m_aCtrl[a];
		ctrl.pItem->SetSelection(axis.nChannel);
		ctrl.pFrom->SetRange(-DBL_MAX, axis.dTo);
		ctrl.pFrom->SetNumber(axis.dFrom);
		ctrl.pTo->SetRange(axis.dFrom, DBL_MAX);
		ctrl.pTo->SetNumber(axis.dTo);
		ctrl.pTick->SetRange(DBL_EPSILON, axis.dTo - axis.dFrom);
		ctrl.pTick->SetNumber(axis.dTick);
		ctrl.pBins->SetRange(1, INT_MAX);
		ctrl.pBins->SetNumber(axis.nBins);
	}
	Validate2D();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHist2DDlg::ReadAxis
// [機能]	欄の値を範囲に収めて取り込む
// [引数]	nAxis	: 0:X軸、1:Y軸
// [戻値]	なし
// [備考]	触っていない欄は、今の値を保つ。ビン数から決めた幅を表示の桁で読み直すと、ビン数が増えるため
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHist2DDlg::ReadAxis(int nAxis)
{
	HsHist2DAxis&	axis	= m_aAxis[nAxis];
	SControls&		ctrl	= m_aCtrl[nAxis];
	axis.nChannel	= ctrl.pItem->GetSelection();
	ctrl.pFrom->SetRange(-DBL_MAX, axis.dTo);
	axis.dFrom		= ctrl.pFrom->GetNumber(axis.dFrom);
	ctrl.pTo->SetRange(axis.dFrom, DBL_MAX);
	axis.dTo		= ctrl.pTo->GetNumber(axis.dTo);
	ctrl.pFrom->SetRange(-DBL_MAX, axis.dTo);		// 次の入力の検査は、今の上限で行う
	ctrl.pTick->SetRange(DBL_EPSILON, axis.dTo - axis.dFrom);
	axis.dTick		= ctrl.pTick->GetNumber(axis.dTick);
	ctrl.pBins->SetRange(1, INT_MAX);
	axis.nBins		= ctrl.pBins->GetInt();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHist2DDlg::OnValue
// [機能]	欄を変えたときに、両軸の条件を取り込んで、ビン幅かビン数を計算し直す
// [引数]	bBins	: true:ビン数を変えた(ビン幅を計算する)、false:その他(ビン数を計算する)
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHist2DDlg::OnValue(bool bBins)
{
	// 旧版は、どの欄を変えても両方の軸を計算し直す
	for (int a = 0; a < 2; ++a)
	{
		ReadAxis(a);
		HsHist2DAxis&	axis	= m_aAxis[a];
		if (!(axis.dTo > axis.dFrom))
		{
			continue;
		}
		if (bBins)
		{
			HsHist2DCalcTick(axis);
			m_aCtrl[a].pTick->SetRange(DBL_EPSILON, axis.dTo - axis.dFrom);
			m_aCtrl[a].pTick->SetNumber(axis.dTick);
		}
		else
		{
			HsHist2DCalcBins(axis);
			m_aCtrl[a].pBins->SetNumber(axis.nBins);
		}
	}
	Validate2D();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHist2DDlg::Validate2D
// [機能]	条件がそろっているときだけ、実行ボタンを使えるようにする
// [引数]	なし
// [戻値]	なし
// [備考]	2軸で違う項目を選び、範囲、ビン幅、ビン数が正であること
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHist2DDlg::Validate2D()
{
	bool	bOk	= m_aCtrl[0].pItem->GetSelection() >= 0 && m_aCtrl[1].pItem->GetSelection() >= 0
		&& m_aCtrl[0].pItem->GetSelection() != m_aCtrl[1].pItem->GetSelection();
	for (const HsHist2DAxis& axis : m_aAxis)
	{
		bOk = bOk && axis.dTo > axis.dFrom && axis.dTick > 0.0 && axis.nBins > 0;
	}
	if (m_pOk)
	{
		m_pOk->Enable(bOk);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHist2DDlg::CheckRange
// [機能]	軸の項目ごとに、解析の範囲の最小と最大を調べて表示する
// [引数]	なし
// [戻値]	なし
// [備考]	遅れの補正をした値を使う。集計と同じく無効な点は除き、有効な点がなければ表示を消す
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHist2DDlg::CheckRange()
{
	for (int a = 0; a < 2; ++a)
	{
		SControls&	ctrl	= m_aCtrl[a];
		const int	nCh		= ctrl.pItem->GetSelection();
		// 項目を選んでいない軸は、表示を消す
		if (nCh < 0 || nCh >= m_data.GetChannels())
		{
			ctrl.pMin->SetLabel(wxString());
			ctrl.pMax->SetLabel(wxString());
			continue;
		}
		// 範囲の有効な点を調べる
		double	dMin	= DBL_MAX;
		double	dMax	= -DBL_MAX;
		for (int64_t i = m_nStart; i < m_nEnd; ++i)
		{
			double	dV	= 0.0;
			if (m_data.GetData(nCh, i, dV, true))
			{
				dMin	= std::min(dMin, dV);
				dMax	= std::max(dMax, dV);
			}
		}
		if (dMin > dMax)
		{
			ctrl.pMin->SetLabel(wxString());
			ctrl.pMax->SetLabel(wxString());
			continue;
		}
		// 項目の小数点の桁で表示する
		const int	nDigit	= m_data.GetChannel(nCh).GetDigit();
		ctrl.pMin->SetLabel(ToWx(HsFormatByDigit(nDigit, dMin)));
		ctrl.pMax->SetLabel(ToWx(HsFormatByDigit(nDigit, dMax)));
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHist2DDlg::GetMinText
// [機能]	最小の表示の文字列を返す
// [引数]	nAxis	: 0:X軸、1:Y軸
// [戻値]	表示している文字列
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxString CHist2DDlg::GetMinText(int nAxis) const
{
	return m_aCtrl[nAxis].pMin->GetLabel();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHist2DDlg::GetMaxText
// [機能]	最大の表示の文字列を返す
// [引数]	nAxis	: 0:X軸、1:Y軸
// [戻値]	表示している文字列
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxString CHist2DDlg::GetMaxText(int nAxis) const
{
	return m_aCtrl[nAxis].pMax->GetLabel();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHist2DDlg::LoadFile
// [機能]	2次元頻度の設定ファイルを読んで表示する
// [引数]	strPath	: 読むファイル
// [戻値]	true:読めた、false:ファイルがないか読めない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHist2DDlg::LoadFile(const wxString& strPath)
{
	if (!wxFileName::FileExists(strPath) || !HsHist2DLoad(strPath.utf8_str(), m_data, m_aAxis[0], m_aAxis[1]))
	{
		return false;
	}
	ShowControls();
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHist2DDlg::SaveFile
// [機能]	2次元頻度の設定ファイルを書く
// [引数]	strPath	: 書くファイル
// [戻値]	true:書いた、false:項目を選んでいないか、書けない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHist2DDlg::SaveFile(const wxString& strPath)
{
	// 旧版は、項目を選んでいないと異常終了する
	if (m_aAxis[0].nChannel < 0 || m_aAxis[1].nChannel < 0)
	{
		return false;
	}
	return HsHist2DSave(strPath.utf8_str(), m_data, m_aAxis[0], m_aAxis[1]);
}
