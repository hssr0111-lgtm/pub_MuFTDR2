//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	AutoLineDlgs.cpp
//	目的		:	読み取り線の自動追加の画面
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "AutoLineDlgs.h"

#include <algorithm>
#include <climits>
#include <cstdlib>

#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/choice.h>
#include <wx/filename.h>
#include <wx/grid.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/stdpaths.h>

#include "Dialogs.h"
#include "SelectTagDlg.h"
#include "UiHost.h"
#include "WxText.h"

namespace
{
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	ファイル選択の画面の絞り込みと題名、条件の表示名
	//-----------------------------------------------------------------------------------------------------------------
	constexpr char	ARC_FILTER[]	= "自動読み取り線追加設定ファイル(*.arc)|*.arc|All Files(*.*)|*.*";
	constexpr char	ARN_FILTER[]	= "自動読み取り線追加設定ファイル(*.arn)|*.arn|All Files(*.*)|*.*";
	constexpr char	LOAD_TITLE[]	= "自動読み取り線追加設定の読み込み";
	constexpr char	SAVE_TITLE[]	= "自動読み取り線追加設定の保存";

	const char* const	CONDS[3]		= { "閾値をまたぐ点", "閾値を越える点", "閾値を下回る点" };
	const char* const	VALUE_CONDS[3]	= { "前後", "先頭", "終点" };
	const char* const	GAP_CONDS[3]	= { "欠測の前後", "欠測の後ろ（データの開始）", "欠測の前（データの終わり）" };

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ItemNames
	// [機能]	チャンネルの「番号:名称(TAG)」の一覧を作る
	// [引数]	data	: 対象のデータ
	// [戻値]	一覧。番号は 1 から
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxArrayString ItemNames(const CHsDataMF& data)
	{
		wxArrayString	astr;
		for (int i = 0; i < data.GetChannels(); ++i)
		{
			const CHsScaleData&	ch	= data.GetChannel(i);
			astr.Add(wxString::Format("%d:", i + 1) + wxString::FromUTF8(ch.GetDataName().GetData()) + "("
				+ wxString::FromUTF8(ch.GetTagName().GetData()) + ")");
		}
		return astr;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CondDir
	// [機能]	条件ファイルの画面の最初のフォルダーを返す
	// [引数]	settings	: アプリの設定
	// [戻値]	最後に読んだフォルダー。なければEXEのフォルダー
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString CondDir(const CAppSettings& settings)
	{
		return !settings.m_strLastLoad.empty() ? settings.m_strLastLoad
			: wxFileName(wxStandardPaths::Get().GetExecutablePath()).GetPath();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	NewNumber
	// [機能]	この画面の数値の入力欄を作る
	// [引数]	pParent		: 親のウィンドウ
	//			nId			: 部品のID
	//			nDecimal	: 小数点以下の桁数
	// [戻値]	作った入力欄。親が破棄する
	// [備考]	旧版のこの画面だけ左詰め
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	CHsNumberText* NewNumber(wxWindow* pParent, wxWindowID nId, int nDecimal)
	{
		CHsNumberText*	pEdit	= new CHsNumberText(pParent, nId, nDecimal, HsDlu(pParent, 74));
		pEdit->SetPrecision(15);
		pEdit->SetWindowStyleFlag(pEdit->GetWindowStyleFlag() & ~wxTE_RIGHT);		// 旧版のこの画面だけ左詰め
		return pEdit;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	NewCheck
	// [機能]	文字が左でチェックが右(旧版と同じ)のチェックボックスを作る
	// [引数]	pParent		: 親のウィンドウ
	//			nId			: 部品のID
	//			pszLabel	: 表示する文字(UTF-8)
	//			nWidth		: 幅(ダイアログ単位)
	// [戻値]	作ったチェックボックス。親が破棄する
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxCheckBox* NewCheck(wxWindow* pParent, wxWindowID nId, const char* pszLabel, int nWidth)
	{
		return new wxCheckBox(pParent, nId, U(pszLabel), wxDefaultPosition,
			wxSize(HsFitWidth(pParent, pszLabel, HsDlu(pParent, nWidth).x, pParent->FromDIP(16)), -1), wxALIGN_RIGHT);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ToDouble
	// [機能]	文字列を実数にする
	// [引数]	str	: 文字列
	// [戻値]	先頭の数値。数値で始まらなければ 0
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double ToDouble(const wxString& str)
	{
		return std::strtod(str.utf8_str(), nullptr);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ToInt
	// [機能]	文字列を整数にする
	// [引数]	str	: 文字列
	// [戻値]	先頭の10進の整数。数値で始まらなければ 0
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int ToInt(const wxString& str)
	{
		return static_cast<int>(std::strtol(str.utf8_str(), nullptr, 10));
	}
}

//---------------------------------------------------------------------------------------------------------------------
//	自動追加、自動追加(指定値)
//---------------------------------------------------------------------------------------------------------------------

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CAutoLineDlg::CAutoLineDlg
// [機能]	自動追加の画面を作る
// [引数]	pParent		: 親のウィンドウ
//			data		: 対象のデータ
//			cond		: 条件の初期値
//			bValue		: true:指定値、false:指定条件
//			settings	: アプリの設定と履歴
// [戻値]	なし
// [備考]	条件のTAGのチャンネルがあれば選んで開く
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CAutoLineDlg::CAutoLineDlg(wxWindow* pParent, const CHsDataMF& data, const HsAutoLineCond& cond, bool bValue,
	CAppSettings& settings)
	: wxDialog(pParent, wxID_ANY, U(bValue ? "指定値の前後に読み取り線を自動追加" : "自動データ読み取り線追加"))
	, m_data(data)
	, m_settings(settings)
	, m_bValue(bValue)
	, m_cond(cond)
{
	HsResolveAutoLineTag(data, m_cond);
	HsInitDialog(*this);

	// 条件の欄=====================================================================================
	wxBoxSizer*	pBody	= new wxBoxSizer(wxVERTICAL);
	m_pBody				= pBody;
	const int	nLabel	= bValue ? 44 : 38;		// 見出しの幅。「欠測の長さ」が入る幅にそろえる
	// 見出し、部品、右のボタンを1行にして加える
	const auto	Add		= [this, pBody, nLabel](const char* pszLabel, wxWindow* pControl, wxWindow* pButton = nullptr)
	{
		wxBoxSizer*	pRow	= new wxBoxSizer(wxHORIZONTAL);
		if (pszLabel)
		{
			pRow->Add(HsNewLabel(this, pszLabel, nLabel), 0, wxALIGN_CENTRE_VERTICAL | wxRIGHT, HsDlu(this, 5).x);
		}
		pRow->Add(pControl, 0, wxALIGN_CENTRE_VERTICAL);
		if (pButton)
		{
			pRow->Add(pButton, 0, wxALIGN_CENTRE_VERTICAL | wxLEFT, HsDlu(this, 3).x);
		}
		pBody->Add(pRow, 0, wxBOTTOM, HsDlu(this, -1, 2).y);
		return pRow;
	};
	// 条件データと条件-----------------------------------------------------------------------------
	const wxArrayString	astrItem	= ItemNames(data);
	m_pItem	= new wxChoice(this, ID_ITEM, wxDefaultPosition, HsDlu(this, bValue ? 168 : 150), astrItem);
	Add("条件データ", m_pItem, HsNewDluButton(this, ID_SEL, "選択", 22));
	wxArrayString	astrCond;
	for (int i = 0; i < 3; ++i)
	{
		astrCond.Add(U(bValue ? GAP_CONDS[i] : CONDS[i]));
	}
	m_pCond			= new wxChoice(this, ID_COND, wxDefaultPosition, HsDlu(this, 74), astrCond);
	m_pCond->SetMinSize(wxSize(std::max(HsDlu(this, 74).x, m_pCond->GetBestSize().x), -1));
	if (bValue)
	{
		// 長い方の選択肢が入る幅にしてから、指定値の選択肢にする
		for (int i = 0; i < 3; ++i)
		{
			m_pCond->SetString(static_cast<unsigned>(i), U(VALUE_CONDS[i]));
		}
	}
	Add("条件", m_pCond);
	// 閾値と継続条件。指定値では指定値と誤差-------------------------------------------------------
	m_pThreshold	= NewNumber(this, ID_THRESHOLD, -1);
	if (bValue)
	{
		m_pMissing = new wxCheckBox(this, ID_MISSING, U("欠測"));
	}
	Add(bValue ? "指定値" : "閾値", m_pThreshold, m_pMissing);
	m_pParam		= NewNumber(this, ID_PARAM, bValue ? -1 : 0);
	if (!bValue)
	{
		m_pParam->SetRange(1, INT_MAX);
	}
	m_pParamRow		= Add(bValue ? "誤差" : "継続条件", m_pParam);
	if (bValue)
	{
		m_pLength		= NewNumber(this, ID_LENGTH, 0);
		m_pLength->SetRange(1, INT_MAX);
		m_pLengthRow	= Add("欠測の長さ", m_pLength);
	}
	// 検索の指定とチェック-------------------------------------------------------------------------
	m_pFromCursor	= NewCheck(this, ID_FROM_CURSOR, "現在位置から検索", 79);
	Add(nullptr, m_pFromCursor);
	m_pNum			= NewNumber(this, ID_NUM, 0);
	m_pNum->SetRange(0, INT_MAX);
	Add("検索数", m_pNum);
	m_pAdd			= NewCheck(this, ID_ADD, "読みとり線を追加", 79);
	Add(nullptr, m_pAdd);
	m_pDelAfter		= NewCheck(this, ID_DEL_AFTER, "現在位置以降の削除", 79);
	Add(nullptr, m_pDelAfter);
	ShowCond();

	// 下のボタン===================================================================================
	wxButton*	pOk		= HsNewDluButton(this, wxID_OK, "OK");
	pOk->SetDefault();
	wxButton*	pLoad	= HsNewDluButton(this, ID_LOAD, "設定読込", 43);
	wxButton*	pSave	= HsNewDluButton(this, ID_SAVE, "設定保存", 43);
	wxButton*	pCancel	= HsNewDluButton(this, wxID_CANCEL, "ｷｬﾝｾﾙ");
	HsFinishDialog(*this, pBody, HsSpreadButtons({ pOk, pLoad, pSave, pCancel }));

	// 選択とボタンのイベントの登録=================================================================
	m_pItem->Bind(wxEVT_CHOICE, [this](wxCommandEvent&)
	{
		const int	nSel	= m_pItem->GetSelection();
		if (nSel >= 0 && nSel < m_data.GetChannels())
		{
			m_cond.strTag = m_data.GetChannel(nSel).GetTagName();
		}
	});
	m_pDelAfter->Bind(wxEVT_CHECKBOX, [this](wxCommandEvent&) { UpdateControls(); });
	if (m_pMissing)
	{
		m_pMissing->Bind(wxEVT_CHECKBOX, [this](wxCommandEvent&) { ShowMissing(); });
	}
	Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { OnSelect(); }, ID_SEL);
	// 設定読込-------------------------------------------------------------------------------------
	Bind(wxEVT_BUTTON, [this](wxCommandEvent&)
	{
		const wxString	strPath	= HsAskFile(this, LOAD_TITLE, m_bValue ? ARN_FILTER : ARC_FILTER, CondDir(m_settings),
			false, m_bValue ? "arn" : "arc");
		if (!strPath.empty() && !LoadFile(strPath))
		{
			HsUi().Message(this, U("ファイルを読み込めません。") + "\n" + strPath, wxICON_EXCLAMATION);
		}
	}, ID_LOAD);
	// 設定保存-------------------------------------------------------------------------------------
	Bind(wxEVT_BUTTON, [this](wxCommandEvent&)
	{
		const wxString	strPath	= HsAskFile(this, SAVE_TITLE, m_bValue ? ARN_FILTER : ARC_FILTER, CondDir(m_settings),
			true, m_bValue ? "arn" : "arc");
		if (!strPath.empty() && !SaveFile(strPath))
		{
			HsUi().Message(this, U("保存できません。") + "\n" + strPath, wxICON_EXCLAMATION);
		}
	}, ID_SAVE);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CAutoLineDlg::ShowCond
// [機能]	条件 m_cond を画面に表示する
// [引数]	なし
// [戻値]	なし
// [備考]	範囲外の項目と条件は、選択なしにする
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CAutoLineDlg::ShowCond()
{
	m_pItem->SetSelection(m_cond.nItem >= 0 && m_cond.nItem < m_data.GetChannels() ? m_cond.nItem : wxNOT_FOUND);
	m_pCond->SetSelection(m_cond.nCond >= 0 && m_cond.nCond < 3 ? m_cond.nCond : wxNOT_FOUND);
	m_pThreshold->SetNumber(m_cond.dThreshold);
	m_pParam->SetNumber(m_bValue ? m_cond.dBand : static_cast<double>(m_cond.nContinue));
	m_pNum->SetNumber(m_cond.nSearchNum);
	m_pFromCursor->SetValue(m_cond.bFromCursor);
	m_pAdd->SetValue(m_cond.bAdd);
	if (m_bValue)
	{
		m_pMissing->SetValue(m_cond.bMissing);
		m_pLength->SetNumber(m_cond.nMissing);
		ShowMissing();
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CAutoLineDlg::GetCond
// [機能]	画面の内容を条件にして返す
// [引数]	なし
// [戻値]	画面の条件
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
HsAutoLineCond CAutoLineDlg::GetCond() const
{
	HsAutoLineCond	cond	= m_cond;
	cond.nItem			= m_pItem->GetSelection();
	cond.nCond			= m_pCond->GetSelection();
	cond.dThreshold		= m_pThreshold->GetNumber();
	if (m_bValue)
	{
		cond.dBand		= m_pParam->GetNumber();
		cond.bMissing	= m_pMissing->GetValue();
		cond.nMissing	= std::max(1, m_pLength->GetInt());
	}
	else
	{
		cond.nContinue = static_cast<uint32_t>(m_pParam->GetInt());
	}
	cond.nSearchNum		= m_pNum->GetInt();
	cond.bFromCursor	= m_pFromCursor->GetValue();
	cond.bAdd			= m_pAdd->GetValue();
	return cond;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CAutoLineDlg::IsDeleteAfter
// [機能]	「現在位置以降の削除」のチェックの状態を返す
// [引数]	なし
// [戻値]	true:チェックあり
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CAutoLineDlg::IsDeleteAfter() const
{
	return m_pDelAfter->GetValue();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CAutoLineDlg::OnSelect
// [機能]	データ選択の画面を出して、条件のデータを選ぶ
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CAutoLineDlg::OnSelect()
{
	CSelectTagDlg	dlg(this, m_data, m_pItem->GetSelection());
	if (HsUi().ShowModal(dlg) == wxID_OK && dlg.GetChannel() >= 0 && dlg.GetChannel() < m_data.GetChannels())
	{
		m_pItem->SetSelection(dlg.GetChannel());
		m_cond.strTag = m_data.GetChannel(dlg.GetChannel()).GetTagName();
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CAutoLineDlg::UpdateControls
// [機能]	「現在位置以降の削除」と「欠測」に合わせて、欄の有効と無効を切り替える
// [引数]	なし
// [戻値]	なし
// [備考]	「現在位置以降の削除」では、他の欄は使わない。「欠測」では、指定値を使わない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CAutoLineDlg::UpdateControls()
{
	const bool	bEnable	= !m_pDelAfter->GetValue();
	for (const int nId : { int(ID_ITEM), int(ID_SEL), int(ID_COND), int(ID_THRESHOLD), int(ID_PARAM), int(ID_FROM_CURSOR),
		int(ID_NUM), int(ID_ADD) })
	{
		FindWindow(nId)->Enable(bEnable);
	}
	if (m_bValue)
	{
		m_pMissing->Enable(bEnable);
		m_pLength->Enable(bEnable);
		m_pThreshold->Enable(bEnable && !m_pMissing->GetValue());
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CAutoLineDlg::ShowMissing
// [機能]	「欠測」に合わせて、条件の選択肢と、誤差か欠測の長さの行を切り替える
// [引数]	なし
// [戻値]	なし
// [備考]	指定値の画面だけ。選択の番号は保つ
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CAutoLineDlg::ShowMissing()
{
	const bool	bMissing	= m_pMissing->GetValue();
	const int	nSel		= m_pCond->GetSelection();
	for (int i = 0; i < 3; ++i)
	{
		m_pCond->SetString(static_cast<unsigned>(i), U(bMissing ? GAP_CONDS[i] : VALUE_CONDS[i]));
	}
	m_pCond->SetSelection(nSel);
	m_pBody->Show(m_pParamRow, !bMissing, true);
	m_pBody->Show(m_pLengthRow, bMissing, true);
	UpdateControls();
	Layout();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CAutoLineDlg::LoadFile
// [機能]	条件ファイルを読んで表示し、履歴に加える
// [引数]	strPath	: 読むファイル
// [戻値]	true:読めた、false:読めない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CAutoLineDlg::LoadFile(const wxString& strPath)
{
	if (!HsLoadAutoLineCond(strPath.utf8_str(), m_data, m_bValue, m_cond))
	{
		return false;
	}
	ShowCond();
	m_settings.AddHistory(m_bValue ? HISTORY_ARN : HISTORY_ARC, strPath);
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CAutoLineDlg::SaveFile
// [機能]	画面の条件を条件ファイルに書いて、履歴に加える
// [引数]	strPath	: 書くファイル
// [戻値]	true:書いた、false:書けない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CAutoLineDlg::SaveFile(const wxString& strPath)
{
	m_cond = GetCond();
	if (!HsSaveAutoLineCond(strPath.utf8_str(), m_data, m_bValue, m_cond))
	{
		return false;
	}
	m_settings.AddHistory(m_bValue ? HISTORY_ARN : HISTORY_ARC, strPath);
	return true;
}

//---------------------------------------------------------------------------------------------------------------------
//	自動追加(連続)
//---------------------------------------------------------------------------------------------------------------------

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CAutoLineMultiDlg::CAutoLineMultiDlg
// [機能]	「連続自動読み取り線追加」の画面を作る
// [引数]	pParent		: 親のウィンドウ
//			data		: 対象のデータ
//			aCond		: 条件の初期値
//			settings	: アプリの設定と履歴
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CAutoLineMultiDlg::CAutoLineMultiDlg(wxWindow* pParent, const CHsDataMF& data, const CHsAutoLineCondArray& aCond,
	CAppSettings& settings)
	: wxDialog(pParent, wxID_ANY, U("連続自動読み取り線追加"), wxDefaultPosition, wxDefaultSize,
		wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX)
	, m_data(data)
	, m_settings(settings)
	, m_aCond(aCond)
{
	// 条件がなければ1行作り、TAGからチャンネルを決める=============================================
	if (m_aCond.GetSize() == 0)
	{
		m_aCond.Add(HsAutoLineCond());
	}
	for (int64_t i = 0; i < m_aCond.GetSize(); ++i)
	{
		HsResolveAutoLineTag(data, m_aCond[i]);
	}
	HsInitDialog(*this);

	// 上のチェックボックス=========================================================================
	m_pFromCursor	= NewCheck(this, ID_FROM_CURSOR, "現在位置から検索", 70);
	m_pAdd			= NewCheck(this, ID_ADD, "読みとり線を追加", 64);
	m_pDelAfter		= NewCheck(this, ID_DEL_AFTER, "現在位置以降の削除", 79);
	wxBoxSizer*	pChecks	= new wxBoxSizer(wxHORIZONTAL);
	pChecks->Add(m_pFromCursor);
	pChecks->Add(m_pAdd, 0, wxLEFT, HsDlu(this, 7).x);
	pChecks->Add(m_pDelAfter, 0, wxLEFT, HsDlu(this, 9).x);

	// 条件の表=====================================================================================
	m_pGrid = new CHsDlgGrid(this, ID_GRID);
	m_pGrid->Make(0, COLS);
	m_pGrid->HideRowLabels();
	const char* const	apszHeader[COLS]	= { "", "項目", "条件", "閾値", "継続条件", "検索数" };
	for (int i = 0; i < COLS; ++i)
	{
		m_pGrid->SetColLabelValue(i, U(apszHeader[i]));
	}
	wxArrayString	astrCond;
	for (const char* psz : CONDS)
	{
		astrCond.Add(U(psz));
	}
	// 列の種類-------------------------------------------------------------------------------------
	m_pGrid->SetFixedColumn(COL_NO);
	m_pGrid->SetChoiceColumn(COL_ITEM, ItemNames(data));
	m_pGrid->SetChoiceColumn(COL_COND, astrCond);
	m_pGrid->SetNumberColumn(COL_THRESHOLD, -1);
	m_pGrid->SetNumberColumn(COL_CONTINUE, 0);
	m_pGrid->SetNumberColumn(COL_NUM, 0);
	m_pGrid->SetMinSize(FromDIP(wxSize(538, 275)));

	// 配置とボタン=================================================================================
	wxBoxSizer*	pBody	= new wxBoxSizer(wxVERTICAL);
	pBody->Add(pChecks);
	pBody->Add(m_pGrid, 1, wxEXPAND | wxTOP, FromDIP(8));

	wxButton*	pOk		= HsNewDluButton(this, wxID_OK, "OK");
	pOk->SetDefault();
	wxSizer*	pButtons	= HsSpreadButtons({ pOk,
		HsNewDluButton(this, ID_ADD_ROW, "設定追加", 43), HsNewDluButton(this, ID_DEL_ROW, "設定削除", 43),
		HsNewDluButton(this, ID_LOAD, "設定読込", 43), HsNewDluButton(this, ID_SAVE, "設定保存", 43),
		HsNewDluButton(this, wxID_CANCEL, "ｷｬﾝｾﾙ") });

	// 内容の表示===================================================================================
	m_pFromCursor->SetValue(m_aCond[0].bFromCursor);
	m_pAdd->SetValue(m_aCond[0].bAdd);
	ShowRows();
	HsFinishDialog(*this, pBody, pButtons);

	// 表とボタンのイベントの登録===================================================================
	m_pGrid->Bind(wxEVT_GRID_CELL_RIGHT_CLICK, [this](wxGridEvent& event)
	{
		if (event.GetCol() == COL_ITEM)
		{
			OnSelectItem(event.GetRow());
		}
	});
	Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { OnAddRow(); }, ID_ADD_ROW);
	Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { OnDeleteRow(); }, ID_DEL_ROW);
	// 設定読込と設定保存---------------------------------------------------------------------------
	Bind(wxEVT_BUTTON, [this](wxCommandEvent&)
	{
		const wxString	strPath	= HsAskFile(this, LOAD_TITLE, ARC_FILTER, CondDir(m_settings), false, "arc");
		if (!strPath.empty() && !LoadFile(strPath))
		{
			HsUi().Message(this, U("ファイルを読み込めません。") + "\n" + strPath, wxICON_EXCLAMATION);
		}
	}, ID_LOAD);
	Bind(wxEVT_BUTTON, [this](wxCommandEvent&)
	{
		const wxString	strPath	= HsAskFile(this, SAVE_TITLE, ARC_FILTER, CondDir(m_settings), true, "arc");
		if (!strPath.empty() && !SaveFile(strPath))
		{
			HsUi().Message(this, U("保存できません。") + "\n" + strPath, wxICON_EXCLAMATION);
		}
	}, ID_SAVE);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CAutoLineMultiDlg::ShowRows
// [機能]	m_aCond の内容で表を作り直す
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CAutoLineMultiDlg::ShowRows()
{
	const wxArrayString	astrItem	= ItemNames(m_data);
	const int			nRows	= static_cast<int>(m_aCond.GetSize());
	m_pGrid->BeginBatch();
	// 行を作り直す=================================================================================
	if (m_pGrid->GetNumberRows() > 0)
	{
		m_pGrid->DeleteRows(0, m_pGrid->GetNumberRows());
	}
	m_pGrid->AppendRows(nRows);
	// 1行ずつ条件を表示する。範囲外の項目と条件は空のまま==========================================
	for (int y = 0; y < nRows; ++y)
	{
		const HsAutoLineCond&	cond	= m_aCond[y];
		m_pGrid->SetCellValue(y, COL_NO, wxString::Format("%d", y + 1));
		if (cond.nItem >= 0 && cond.nItem < m_data.GetChannels())
		{
			m_pGrid->SetCellValue(y, COL_ITEM, astrItem[static_cast<size_t>(cond.nItem)]);
		}
		if (cond.nCond >= 0 && cond.nCond < 3)
		{
			m_pGrid->SetCellValue(y, COL_COND, U(CONDS[cond.nCond]));
		}
		m_pGrid->SetCellValue(y, COL_THRESHOLD, wxString::Format("%.15g", cond.dThreshold));
		m_pGrid->SetCellValue(y, COL_CONTINUE, wxString::Format("%u", cond.nContinue));
		m_pGrid->SetCellValue(y, COL_NUM, wxString::Format("%d", cond.nSearchNum));
	}
	m_pGrid->FitColumns();
	m_pGrid->EndBatch();
	UpdateControls();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CAutoLineMultiDlg::ReadRows
// [機能]	表の内容を m_aCond に取り込む
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CAutoLineMultiDlg::ReadRows()
{
	// 入力中のセルを確定する=======================================================================
	if (m_pGrid->IsCellEditControlEnabled())
	{
		m_pGrid->DisableCellEditControl();
	}
	const wxArrayString	astrItem	= ItemNames(m_data);
	// 1行ずつ条件に取り込む========================================================================
	for (int y = 0; y < m_pGrid->GetNumberRows() && y < m_aCond.GetSize(); ++y)
	{
		HsAutoLineCond&	cond	= m_aCond[y];
		const int		nItem	= astrItem.Index(m_pGrid->GetCellValue(y, COL_ITEM));
		cond.nItem = nItem;
		if (nItem >= 0)
		{
			cond.strTag = m_data.GetChannel(nItem).GetTagName();
		}
		// 条件は、表示名が一致するものの番号にする-------------------------------------------------
		const wxString	strCond	= m_pGrid->GetCellValue(y, COL_COND);
		for (int i = 0; i < 3; ++i)
		{
			if (strCond == U(CONDS[i]))
			{
				cond.nCond = i;
			}
		}
		cond.dThreshold	= ToDouble(m_pGrid->GetCellValue(y, COL_THRESHOLD));
		cond.nContinue	= static_cast<uint32_t>(ToInt(m_pGrid->GetCellValue(y, COL_CONTINUE)));
		cond.nSearchNum	= ToInt(m_pGrid->GetCellValue(y, COL_NUM));
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CAutoLineMultiDlg::GetConds
// [機能]	画面の内容を条件の並びにして返す
// [引数]	aCond	: 条件の並びを返す
// [戻値]	なし
// [備考]	「現在位置から検索」は画面の値を全行に使い、「追加」は1行目だけ画面の値で、2行目以降はオンにする
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CAutoLineMultiDlg::GetConds(CHsAutoLineCondArray& aCond) const
{
	CAutoLineMultiDlg*	pThis	= const_cast<CAutoLineMultiDlg*>(this);		// 入力中のセルを確定する
	pThis->ReadRows();
	aCond = m_aCond;
	for (int64_t i = 0; i < aCond.GetSize(); ++i)
	{
		aCond[i].bFromCursor	= m_pFromCursor->GetValue();
		aCond[i].bAdd			= i > 0 || m_pAdd->GetValue();
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CAutoLineMultiDlg::IsDeleteAfter
// [機能]	「現在位置以降の削除」のチェックの状態を返す
// [引数]	なし
// [戻値]	true:チェックあり
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CAutoLineMultiDlg::IsDeleteAfter() const
{
	return m_pDelAfter->GetValue();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CAutoLineMultiDlg::OnAddRow
// [機能]	条件を1行追加する
// [引数]	なし
// [戻値]	なし
// [備考]	旧版と同じく、最後の行を写して足す
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CAutoLineMultiDlg::OnAddRow()
{
	ReadRows();
	const HsAutoLineCond	last	= m_aCond[m_aCond.GetSize() - 1];
	m_aCond.Add(last);
	ShowRows();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CAutoLineMultiDlg::OnDeleteRow
// [機能]	カーソルの行の条件を削除する
// [引数]	なし
// [戻値]	なし
// [備考]	最後の1行は削除しない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CAutoLineMultiDlg::OnDeleteRow()
{
	ReadRows();
	const int	nRow	= m_pGrid->GetGridCursorRow();
	if (m_aCond.GetSize() < 2 || nRow < 0 || nRow >= m_aCond.GetSize())
	{
		return;
	}
	m_aCond.RemoveAt(nRow);
	ShowRows();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CAutoLineMultiDlg::OnSelectItem
// [機能]	項目の欄の右クリックで、項目の選択の画面を開く
// [引数]	nRow	: 行(0から)。範囲外なら何もしない
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CAutoLineMultiDlg::OnSelectItem(int nRow)
{
	if (nRow < 0 || nRow >= m_aCond.GetSize())
	{
		return;
	}
	ReadRows();
	CSelectTagDlg	dlg(this, m_data, m_aCond[nRow].nItem);
	if (HsUi().ShowModal(dlg) == wxID_OK && dlg.GetChannel() >= 0 && dlg.GetChannel() < m_data.GetChannels())
	{
		m_aCond[nRow].nItem		= dlg.GetChannel();
		m_aCond[nRow].strTag	= m_data.GetChannel(dlg.GetChannel()).GetTagName();
		ShowRows();
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CAutoLineMultiDlg::UpdateControls
// [機能]	行が2つ以上のときだけ、「設定削除」を使えるようにする
// [引数]	なし
// [戻値]	なし
// [備考]	旧版は、「現在位置以降の削除」でも、表と他の欄は使える
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CAutoLineMultiDlg::UpdateControls()
{
	if (wxWindow* pButton = FindWindow(ID_DEL_ROW))
	{
		pButton->Enable(m_aCond.GetSize() >= 2);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CAutoLineMultiDlg::LoadFile
// [機能]	条件ファイルを読んで表示し、履歴に加える
// [引数]	strPath	: 読むファイル
// [戻値]	true:読めた、false:読めないか、条件がない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CAutoLineMultiDlg::LoadFile(const wxString& strPath)
{
	CHsAutoLineCondArray	aCond;
	if (!HsLoadAutoLineCondList(strPath.utf8_str(), m_data, aCond) || aCond.GetSize() == 0)
	{
		return false;
	}
	m_aCond = aCond;
	m_pFromCursor->SetValue(m_aCond[0].bFromCursor);
	m_pAdd->SetValue(m_aCond[0].bAdd);
	ShowRows();
	m_settings.AddHistory(HISTORY_ARM, strPath);
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CAutoLineMultiDlg::SaveFile
// [機能]	画面の条件を条件ファイルに書いて、履歴に加える
// [引数]	strPath	: 書くファイル
// [戻値]	true:書いた、false:書けない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CAutoLineMultiDlg::SaveFile(const wxString& strPath)
{
	CHsAutoLineCondArray	aCond;
	GetConds(aCond);
	if (!HsSaveAutoLineCondList(strPath.utf8_str(), m_data, aCond))
	{
		return false;
	}
	m_settings.AddHistory(HISTORY_ARM, strPath);
	return true;
}
