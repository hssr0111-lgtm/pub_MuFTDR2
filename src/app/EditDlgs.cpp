//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	EditDlgs.cpp
//	目的		:	データの編集の画面と、チャンネルの拡張情報の画面
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "EditDlgs.h"

#include <wx/button.h>
#include <wx/choice.h>
#include <wx/grid.h>
#include <wx/sizer.h>
#include <wx/stattext.h>

#include "Dialogs.h"
#include "DlgGrid.h"
#include "SelectTagDlg.h"
#include "UiHost.h"
#include "WxText.h"

namespace
{
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	NewChannelChoice
	// [機能]	全チャンネルを「TAG(名称)」で並べた一覧を作る
	// [引数]	pParent	: 親ウィンドウ
	//			nId		: 部品の ID
	//			data	: 対象のデータ
	// [戻値]	作った一覧
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxChoice* NewChannelChoice(wxWindow* pParent, wxWindowID nId, const CHsDataMF& data)
	{
		wxArrayString	astr;
		for (int i = 0; i < data.GetChannels(); ++i)
		{
			const CHsScaleData&	ch	= data.GetChannel(i);
			astr.Add(wxString::FromUTF8(ch.GetTagName().GetData()) + "("
				+ wxString::FromUTF8(ch.GetDataName().GetData()) + ")");
		}
		return new wxChoice(pParent, nId, wxDefaultPosition, HsDlu(pParent, 131), astr);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	AddRow
	// [機能]	表に、見出し、部品、ボタンの1行を加える
	// [引数]	pGrid		: 3列の並べ方
	//			pParent		: 親ウィンドウ
	//			pszLabel	: 見出し(UTF-8)
	//			pControl	: 部品
	//			pButton		: 右端のボタン。nullptr なら空ける
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void AddRow(wxFlexGridSizer* pGrid, wxWindow* pParent, const char* pszLabel, wxWindow* pControl,
		wxWindow* pButton = nullptr)
	{
		pGrid->Add(HsNewLabel(pParent, pszLabel, 46), 0, wxALIGN_CENTRE_VERTICAL);
		pGrid->Add(pControl, 0, wxALIGN_CENTRE_VERTICAL);
		if (pButton)
		{
			pGrid->Add(pButton, 0, wxALIGN_CENTRE_VERTICAL);
		}
		else
		{
			pGrid->AddSpacer(0);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	OkCancel
	// [機能]	「OK」と「ｷｬﾝｾﾙ」のボタンの並びを作る。「OK」を既定のボタンにする
	// [引数]	pDlg	: ボタンを置くダイアログ
	// [戻値]	ボタンの並び
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxSizer* OkCancel(wxDialog* pDlg)
	{
		wxButton*	pOk		= HsNewDluButton(pDlg, wxID_OK, "OK");
		pOk->SetDefault();
		return HsSpreadButtons({ pOk, HsNewDluButton(pDlg, wxID_CANCEL, "ｷｬﾝｾﾙ") });
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	一覧に出すデータ型と表示名
	//-----------------------------------------------------------------------------------------------------------------
	const struct
	{
		int				nType;
		const char*		pszName;
	}	TYPES[]	=
	{
		{ HS_TMD_TYPE_U16,		"0:unsigned short(U16)"	},
		{ HS_TMD_TYPE_S16,		"1:signed short(S16)"	},
		{ HS_TMD_TYPE_U32,		"2:unsigned long(U32)"	},
		{ HS_TMD_TYPE_S32,		"3:signed long(S32)"	},
		{ HS_TMD_TYPE_R32,		"6:float(R32)"			},
		{ HS_TMD_TYPE_R64,		"7:double(R64)"			},
		{ HS_TMD_TYPE_TIME,		"13:time_t(T32)"		},
		{ HS_TMD_TYPE_TIME2,	"14:EXCEL TIME(T64)"	},
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	IsNarrowOrBit
	// [機能]	データ型が 8bit の整数か接点かを調べる
	// [引数]	nType	: データ型(HS_TMD_TYPE_～)
	// [戻値]	true:8bit か接点
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool IsNarrowOrBit(int nType)
	{
		return nType == HS_TMD_TYPE_U8 || nType == HS_TMD_TYPE_S8 || nType == HS_TMD_TYPE_B8
			|| nType == HS_TMD_TYPE_B16 || nType == HS_TMD_TYPE_B32;
	}
}

//---------------------------------------------------------------------------------------------------------------------
//	チャンネルの挿入
//---------------------------------------------------------------------------------------------------------------------

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CInsertChannelDlg::CInsertChannelDlg
// [機能]	データチャンネルの追加の画面を作る
// [引数]	pParent	: 親ウィンドウ
//			data	: 対象のデータ
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CInsertChannelDlg::CInsertChannelDlg(wxWindow* pParent, const CHsDataMF& data)
	: wxDialog(pParent, wxID_ANY, U("チャンネルデータ追加"))
	, m_data(data)
{
	HsInitDialog(*this);
	// 一覧に出す文字-------------------------------------------------------------------------------
	wxArrayString	astrPos;
	astrPos.Add(U("データの先頭"));
	astrPos.Add(U("データの最後"));
	astrPos.Add(U("選択データの後"));
	wxArrayString	astrType;
	for (const auto& type : TYPES)
	{
		astrType.Add(type.pszName);
	}

	// 挿入場所と基準チャンネル---------------------------------------------------------------------
	wxFlexGridSizer*	pGrid	= new wxFlexGridSizer(3, FromDIP(6), FromDIP(3));
	m_pPos	= new wxChoice(this, ID_POS, wxDefaultPosition, HsDlu(this, 131), astrPos);
	m_pPos->SetSelection(0);
	AddRow(pGrid, this, "挿入場所", m_pPos);
	m_pBase	= NewChannelChoice(this, ID_BASE, data);
	AddRow(pGrid, this, "基準チャンネル", m_pBase, HsNewDluButton(this, ID_SEL, "選択", 22));
	// データ型と挿入数-----------------------------------------------------------------------------
	m_pType	= new wxChoice(this, ID_TYPE, wxDefaultPosition, HsDlu(this, 131), astrType);
	m_pType->SetSelection(0);
	AddRow(pGrid, this, "データ型", m_pType);
	// 範囲は OK で調べる(旧版の DDV_MinMaxInt)
	m_pCount = new CHsNumberText(this, ID_COUNT, 0, HsDlu(this, 32));
	m_pCount->SetNumber(1);
	HsDigitsOnly(m_pCount);
	AddRow(pGrid, this, "挿入数", m_pCount);
	UpdateControls();
	HsFinishDialog(*this, pGrid, OkCancel(this));

	// 操作のイベント===============================================================================
	m_pPos->Bind(wxEVT_CHOICE, [this](wxCommandEvent&) { UpdateControls(); });
	m_pBase->Bind(wxEVT_CHOICE, [this](wxCommandEvent&) { OnBase(); });
	Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { OnSelect(); }, ID_SEL);
	Bind(wxEVT_BUTTON, [this](wxCommandEvent& event) { if (CheckCount()) { event.Skip(); } }, wxID_OK);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CInsertChannelDlg::CheckCount
// [機能]	挿入数を調べる。1～999 の整数でなければ知らせて、入力欄を選ぶ
// [引数]	なし
// [戻値]	true:正しい、false:誤り
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CInsertChannelDlg::CheckCount()
{
	long	nCount	= 0;
	// 整数でないか、範囲の外なら知らせる-----------------------------------------------------------
	if (!m_pCount->GetValue().ToLong(&nCount))
	{
		HsUi().Message(this, U("整数を入力してください。"), wxICON_EXCLAMATION);
	}
	else if (nCount < 1 || nCount > 999)
	{
		HsUi().Message(this, U("1 から 999 までの整数を入力してください。"), wxICON_EXCLAMATION);
	}
	else
	{
		return true;
	}
	m_pCount->SetFocus();
	m_pCount->SelectAll();
	return false;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CInsertChannelDlg::UpdateControls
// [機能]	基準チャンネルは「選択データの後」のときだけ使えるようにする
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CInsertChannelDlg::UpdateControls()
{
	const bool	bAfter	= m_pPos->GetSelection() == 2;
	m_pBase->Enable(bAfter);
	FindWindow(ID_SEL)->Enable(bAfter);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CInsertChannelDlg::OnBase
// [機能]	基準チャンネルの一覧の選択を確かめる
// [引数]	なし
// [戻値]	なし
// [備考]	旧版と同じく、一覧からは8bitと接点を選べない(「選択」の画面からは選べる)
//			選べないものは、前の選択に戻す
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CInsertChannelDlg::OnBase()
{
	const int	nSel	= m_pBase->GetSelection();
	if (nSel >= 0 && nSel < m_data.GetChannels() && IsNarrowOrBit(m_data.GetChannel(nSel).GetDataType()))
	{
		m_pBase->SetSelection(m_nBase);
		return;
	}
	m_nBase = nSel;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CInsertChannelDlg::OnSelect
// [機能]	チャンネルを選ぶ画面を開き、選んだものを基準チャンネルにする
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CInsertChannelDlg::OnSelect()
{
	CSelectTagDlg	dlg(this, m_data, m_pBase->GetSelection());
	if (HsUi().ShowModal(dlg) == wxID_OK)
	{
		m_pBase->SetSelection(dlg.GetChannel());
		m_nBase = dlg.GetChannel();
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CInsertChannelDlg::GetAfter
// [機能]	どのチャンネルの後に挿入するかを返す
// [引数]	なし
// [戻値]	チャンネル番号。-1 は先頭
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CInsertChannelDlg::GetAfter() const
{
	switch (m_pPos->GetSelection())
	{
	case 1:		return m_data.GetChannels() - 1;
	case 2:		return m_pBase->GetSelection();		// 未選択は -1 で先頭
	default:	return -1;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CInsertChannelDlg::GetType
// [機能]	選んだデータ型を返す
// [引数]	なし
// [戻値]	データ型(HS_TMD_TYPE_～)。未選択なら U16
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CInsertChannelDlg::GetType() const
{
	const int	nSel	= m_pType->GetSelection();
	return nSel >= 0 ? TYPES[nSel].nType : HS_TMD_TYPE_U16;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CInsertChannelDlg::GetCount
// [機能]	挿入するチャンネルの数を返す
// [引数]	なし
// [戻値]	挿入数
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CInsertChannelDlg::GetCount() const
{
	return m_pCount->GetInt();
}

//---------------------------------------------------------------------------------------------------------------------
//	欠測データ除去
//---------------------------------------------------------------------------------------------------------------------

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CNoDataDlg::CNoDataDlg
// [機能]	欠測データ除去の条件の画面を作る
// [引数]	pParent		: 親ウィンドウ
//			data		: 対象のデータ
//			nChannel	: 基準チャンネルの前回の値。-1 など範囲の外は未選択
//			dThreshold	: 閾値の初期値
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CNoDataDlg::CNoDataDlg(wxWindow* pParent, const CHsDataMF& data, int nChannel, double dThreshold)
	: wxDialog(pParent, wxID_ANY, U("欠測データ削除条件"))
	, m_data(data)
{
	HsInitDialog(*this);
	wxFlexGridSizer*	pGrid	= new wxFlexGridSizer(3, FromDIP(6), FromDIP(3));
	// 基準チャンネル-------------------------------------------------------------------------------
	m_pBase			= NewChannelChoice(this, ID_BASE, data);
	m_pBase->SetSelection(nChannel >= 0 && nChannel < data.GetChannels() ? nChannel : wxNOT_FOUND);
	AddRow(pGrid, this, "基準チャンネル", m_pBase, HsNewDluButton(this, ID_SEL, "選択", 22));
	// 閾値-----------------------------------------------------------------------------------------
	m_pThreshold	= new CHsNumberText(this, ID_THRESHOLD, -1, HsDlu(this, 50));
	m_pThreshold->SetPrecision(15);
	m_pThreshold->SetNumber(dThreshold);
	AddRow(pGrid, this, "閾値（以下）", m_pThreshold);
	HsFinishDialog(*this, pGrid, OkCancel(this));
	Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { OnSelect(); }, ID_SEL);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CNoDataDlg::OnSelect
// [機能]	チャンネルを選ぶ画面を開き、選んだものを基準チャンネルにする
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CNoDataDlg::OnSelect()
{
	CSelectTagDlg	dlg(this, m_data, m_pBase->GetSelection());
	if (HsUi().ShowModal(dlg) == wxID_OK)
	{
		m_pBase->SetSelection(dlg.GetChannel());
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CNoDataDlg::GetChannel
// [機能]	選んだ基準チャンネルを返す
// [引数]	なし
// [戻値]	チャンネル番号。-1 は未選択
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CNoDataDlg::GetChannel() const			{ return m_pBase->GetSelection();		}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CNoDataDlg::GetThreshold
// [機能]	入力した閾値を返す
// [引数]	なし
// [戻値]	閾値
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
double CNoDataDlg::GetThreshold() const		{ return m_pThreshold->GetNumber();		}

namespace
{
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	拡張情報の型の表示名。HS_EXT_TYPE_REAL からの順
	//-----------------------------------------------------------------------------------------------------------------
	const char* const	EXT_TYPES[]		= { "実数", "整数", "文字列" };
	constexpr int		EXT_TYPE_COUNT	= 3;

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ExtValueText
	// [機能]	拡張情報の値を、表に出す文字にする
	// [引数]	ext		: 拡張情報
	//			nIndex	: 項目の番号
	// [戻値]	文字。知らない型は空
	// [備考]	実数は、読み直して同じ値になる桁数にする
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString ExtValueText(const CHsExtInfo& ext, int nIndex)
	{
		const CHsString	strName	= ext.GetName(nIndex);
		CHsString		strText;
		int64_t			nValue	= 0;
		double			dValue	= 0.0;
		switch (ext.GetType(nIndex))
		{
		case HS_EXT_TYPE_REAL:
			{
				ext.GetReal(strName, dValue);
				wxString	str		= wxString::Format("%.15g", dValue);
				double		dBack	= 0.0;
				if (!str.ToCDouble(&dBack) || dBack != dValue)
				{
					str = wxString::Format("%.17g", dValue);
				}
				return str;
			}
		case HS_EXT_TYPE_INT:
			ext.GetInt(strName, nValue);
			return wxString::Format("%lld", static_cast<long long>(nValue));
		case HS_EXT_TYPE_TEXT:
			ext.GetText(strName, strText);
			return wxString::FromUTF8(strText.GetData());
		default:
			return wxString();
		}
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CExtInfoDlg::CExtInfoDlg
// [機能]	拡張情報の画面を作る
// [引数]	pParent	: 親ウィンドウ
//			strTag	: タイトルに出すタグ名
//			ext		: 今の拡張情報
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CExtInfoDlg::CExtInfoDlg(wxWindow* pParent, const wxString& strTag, const CHsExtInfo& ext)
	: wxDialog(pParent, wxID_ANY, wxString::Format(U("拡張情報 - %s"), strTag), wxDefaultPosition, wxDefaultSize,
		wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER)
	, m_source(ext)
	, m_result(ext)
{
	HsInitDialog(*this);
	// 表===========================================================================================
	m_pGrid = new CHsDlgGrid(this, ID_GRID);
	m_pGrid->Make(ext.GetCount(), COLS);
	m_pGrid->HideRowLabels();
	const char* const	apszHeader[COLS]	= { "名前", "型", "値" };
	for (int i = 0; i < COLS; ++i)
	{
		m_pGrid->SetColLabelValue(i, U(apszHeader[i]));
	}
	wxArrayString	astrType;
	for (const char* psz : EXT_TYPES)
	{
		astrType.Add(U(psz));
	}
	m_pGrid->SetChoiceColumn(COL_TYPE, astrType);
	m_pGrid->SetTextColumn(COL_NAME);
	m_pGrid->SetTextColumn(COL_VALUE);
	// 内容の表示-----------------------------------------------------------------------------------
	for (int y = 0; y < ext.GetCount(); ++y)
	{
		const int	nType	= ext.GetType(y);
		const bool	bKnown	= nType >= HS_EXT_TYPE_REAL && nType <= HS_EXT_TYPE_TEXT;
		m_anSource.Add(y);
		m_pGrid->SetCellValue(y, COL_NAME, wxString::FromUTF8(ext.GetName(y).GetData()));
		m_pGrid->SetCellValue(y, COL_TYPE, U(bKnown ? EXT_TYPES[nType - HS_EXT_TYPE_REAL] : "(不明)"));
		m_pGrid->SetCellValue(y, COL_VALUE, ExtValueText(ext, y));
		for (int x = 0; !bKnown && x < COLS; ++x)
		{
			m_pGrid->EnableCell(y, x, false);
		}
	}
	m_pGrid->FitColumns();
	m_pGrid->SetColSize(COL_NAME, std::max(m_pGrid->GetColSize(COL_NAME), FromDIP(100)));
	m_pGrid->SetColSize(COL_VALUE, std::max(m_pGrid->GetColSize(COL_VALUE), FromDIP(200)));
	m_pGrid->SetMinSize(FromDIP(wxSize(400, 220)));

	// 配置とボタン=================================================================================
	wxBoxSizer*	pBody	= new wxBoxSizer(wxVERTICAL);
	pBody->Add(m_pGrid, 1, wxEXPAND);
	pBody->Add(new wxStaticText(this, wxID_ANY, U("拡張情報は、BLOSC2 の TMD にだけ保存されます。")), 0, wxTOP, FromDIP(6));
	wxButton*	pOk		= HsNewDluButton(this, wxID_OK, "OK");
	pOk->SetDefault();
	HsFinishDialog(*this, pBody, HsSpreadButtons({ HsNewDluButton(this, ID_ADD, "行の追加", 43),
		HsNewDluButton(this, ID_DELETE, "行の削除", 43), pOk, HsNewDluButton(this, wxID_CANCEL, "ｷｬﾝｾﾙ") }));

	// 操作のイベント===============================================================================
	Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { OnAdd(); }, ID_ADD);
	Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { OnDelete(); }, ID_DELETE);
	Bind(wxEVT_BUTTON, [this](wxCommandEvent& event) { if (ReadGrid()) { event.Skip(); } }, wxID_OK);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CExtInfoDlg::OnAdd
// [機能]	末尾に空の行を加える。型は実数
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CExtInfoDlg::OnAdd()
{
	m_pGrid->DisableCellEditControl();
	const int	nRow	= m_pGrid->GetNumberRows();
	if (m_anSource.Add(-1) < 0 || !m_pGrid->AppendRows(1))
	{
		return;
	}
	m_pGrid->SetCellValue(nRow, COL_TYPE, U(EXT_TYPES[0]));
	m_pGrid->SetGridCursor(nRow, COL_NAME);
	m_pGrid->MakeCellVisible(nRow, COL_NAME);
	m_pGrid->SetFocus();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CExtInfoDlg::OnDelete
// [機能]	選んでいる行(なければ現在のセルの行)を削除する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CExtInfoDlg::OnDelete()
{
	m_pGrid->DisableCellEditControl();
	// 削除する行に印を付ける
	CHsBoolArray	abDelete;
	if (!abDelete.SetSize(m_pGrid->GetNumberRows()))
	{
		return;
	}
	bool	bSelected	= false;
	for (const wxGridBlockCoords& block : m_pGrid->GetSelectedBlocks())
	{
		for (int y = block.GetTopRow(); y <= block.GetBottomRow() && y < abDelete.GetSize(); ++y)
		{
			abDelete[y]	= 1;
			bSelected	= true;
		}
	}
	const int	nCursor	= m_pGrid->GetGridCursorRow();
	if (!bSelected && nCursor >= 0 && nCursor < abDelete.GetSize())
	{
		abDelete[nCursor] = 1;
	}
	m_pGrid->ClearSelection();
	for (int y = static_cast<int>(abDelete.GetSize()) - 1; y >= 0; --y)
	{
		if (abDelete[y])
		{
			m_pGrid->DeleteRows(y);
			m_anSource.RemoveAt(y);
		}
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CExtInfoDlg::Reject
// [機能]	入力の誤りを知らせて、そのセルを選ぶ
// [引数]	nRow		: 行
//			nCol		: 列
//			pszMessage	: 知らせる文(UTF-8)
// [戻値]	false
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CExtInfoDlg::Reject(int nRow, int nCol, const char* pszMessage)
{
	HsUi().Message(this, wxString::Format(U("%d 行目: %s"), nRow + 1, U(pszMessage)), wxICON_EXCLAMATION);
	m_pGrid->SetGridCursor(nRow, nCol);
	m_pGrid->MakeCellVisible(nRow, nCol);
	m_pGrid->SetFocus();
	return false;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CExtInfoDlg::ReadGrid
// [機能]	表の内容を調べて、確定した内容にする
// [引数]	なし
// [戻値]	true:正しい、false:誤り(知らせた)
// [備考]	名前と値が両方空の行は、ないものとする。変えていない行は、値のバイト列をそのまま使う
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CExtInfoDlg::ReadGrid()
{
	m_pGrid->DisableCellEditControl();		// 入力中のセルを確定する
	CHsExtInfo	result;
	for (int y = 0; y < m_pGrid->GetNumberRows() && y < m_anSource.GetSize(); ++y)
	{
		const wxString				strName		= m_pGrid->GetCellValue(y, COL_NAME);
		const wxScopedCharBuffer	name		= strName.utf8_str();		// strName の内容を指すことがある
		const wxString				strType		= m_pGrid->GetCellValue(y, COL_TYPE);
		wxString					strValue	= m_pGrid->GetCellValue(y, COL_VALUE);
		const int					nSource		= m_anSource[y];
		if (name.length() == 0 && strValue.empty())
		{
			continue;
		}
		int	nType	= 0;
		for (int i = 0; i < EXT_TYPE_COUNT; ++i)
		{
			if (strType == U(EXT_TYPES[i]))
			{
				nType = HS_EXT_TYPE_REAL + i;
			}
		}
		// 変えていない行と、知らない型の行は、そのまま写す------------------------------------------
		const bool	bSame	= nSource >= 0 && m_source.GetName(nSource) == name.data()
			&& (nType == 0 || nType == m_source.GetType(nSource)) && strValue == ExtValueText(m_source, nSource);
		if (!bSame && !CHsExtInfo::IsValidName(name.data()))
		{
			return Reject(y, COL_NAME, "名前は、半角の英数字と _ の 1～31 文字にしてください。");
		}
		if (result.Find(name.data()) >= 0)
		{
			return Reject(y, COL_NAME, "同じ名前があります(大文字と小文字は区別しません)。");
		}
		bool	bOk	= false;
		if (bSame)
		{
			bOk = result.CopyItem(m_source, nSource);
		}
		else if (nType == HS_EXT_TYPE_REAL)
		{
			double	dValue	= 0.0;
			if (!strValue.Trim(true).Trim(false).ToCDouble(&dValue))
			{
				return Reject(y, COL_VALUE, "実数を入力してください。");
			}
			bOk = result.SetReal(name.data(), dValue);
		}
		else if (nType == HS_EXT_TYPE_INT)
		{
			long long	nValue	= 0;
			if (!strValue.Trim(true).Trim(false).ToLongLong(&nValue))
			{
				return Reject(y, COL_VALUE, "整数を入力してください。");
			}
			bOk = result.SetInt(name.data(), nValue);
		}
		else if (nType == HS_EXT_TYPE_TEXT)
		{
			const wxScopedCharBuffer	value	= strValue.utf8_str();
			if (value.length() > static_cast<size_t>(HS_EXT_TEXT_MAX))
			{
				return Reject(y, COL_VALUE, "文字列は、UTF-8 で 4,095 byte までにしてください。");
			}
			bOk = result.SetText(name.data(), value.data());
		}
		else
		{
			return Reject(y, COL_TYPE, "型を選んでください。");
		}
		if (!bOk)
		{
			return Reject(y, COL_VALUE, "設定できませんでした。");
		}
	}
	// 1チャンネル分の大きさの上限------------------------------------------------------------------
	CHsByteArray	abRegion;
	if (!result.Encode(abRegion, INT64_MAX) || abRegion.GetSize() > HS_EXT_REGION_MAX)
	{
		HsUi().Message(this, U("拡張情報が大きすぎます。項目を減らしてください。"), wxICON_EXCLAMATION);
		return false;
	}
	m_result = result;
	return true;
}
