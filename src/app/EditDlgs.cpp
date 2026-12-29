//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	EditDlgs.cpp
//	目的		:	データの編集の画面
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "EditDlgs.h"

#include <wx/button.h>
#include <wx/choice.h>
#include <wx/sizer.h>
#include <wx/stattext.h>

#include "Dialogs.h"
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
