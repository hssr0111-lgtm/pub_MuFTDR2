//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	Dialogs.cpp
//	目的		:	設定画面
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "Dialogs.h"

#include <algorithm>
#include <cfloat>
#include <climits>
#include <cmath>
#include <cstdlib>

#include <wx/button.h>
#include <wx/checklst.h>
#include <wx/choice.h>
#include <wx/dynarray.h>
#include <wx/filefn.h>
#include <wx/filename.h>
#include <wx/listbox.h>
#include <wx/popupwin.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>

#include "SelectTagDlg.h"
#include "UiHost.h"
#include "WxText.h"
#include "core/HsTableText.h"
#include "platform/HsPlatformGraph.h"

namespace
{
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	DataName
	// [機能]	チャンネルのデータ名を返す
	// [引数]	data	: 対象のデータ
	//			nCh		: チャンネル番号
	// [戻値]	データ名
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString DataName(const CHsDataMF& data, int nCh)
	{
		return ToWx(data.GetChannel(nCh).GetDataName());
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ChannelText
	// [機能]	チャンネルの「番号:データ名(タグ)」の文字列を作る
	// [引数]	data	: 対象のデータ
	//			nCh		: チャンネル番号
	// [戻値]	作った文字列。番号は nCh + 1
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString ChannelText(const CHsDataMF& data, int nCh)
	{
		return wxString::Format("%d:%s(%s)", nCh + 1, DataName(data, nCh), ToWx(data.GetChannel(nCh).GetTagName()));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FindTag
	// [機能]	タグのチャンネルを探す
	// [引数]	data	: 対象のデータ
	//			strTag	: タグ名
	// [戻値]	チャンネル番号。なければ -1
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int FindTag(const CHsDataMF& data, const CHsString& strTag)
	{
		CHsStringArray	aTags;
		CHsIntArray		anCh;
		aTags.Add(strTag);
		HsTagsToChannels(data, aTags, anCh);
		return anCh.GetSize() > 0 ? anCh.GetAt(0) : -1;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	NewInt
	// [機能]	範囲と初期値を持つ整数の入力欄を作る
	// [引数]	pParent	: 親のウィンドウ
	//			nMin	: 下限
	//			nMax	: 上限
	//			nValue	: 初期値
	//			nWidth	: 幅(ダイアログ単位)
	// [戻値]	作った入力欄。親が破棄する
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	CHsNumberText* NewInt(wxWindow* pParent, int nMin, int nMax, int nValue, int nWidth)
	{
		CHsNumberText*	pEdit	= new CHsNumberText(pParent, wxID_ANY, 0, HsDlu(pParent, nWidth));
		pEdit->SetRange(nMin, nMax);
		pEdit->SetNumber(nValue);
		return pEdit;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Finish
	// [機能]	本体とボタンを配置して画面の大きさを決め、親の中央に置く
	// [引数]	dlg			: 対象の画面
	//			pBody		: 本体の配置
	//			pButtons	: ボタンの配置
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Finish(wxDialog& dlg, wxSizer* pBody, wxSizer* pButtons)
	{
		// wxの標準ボタンは英語なので、日本語にする
		wxWindow*	pCancel	= dlg.FindWindow(wxID_CANCEL);
		if (pCancel && pCancel->GetLabel().EndsWith("Cancel"))
		{
			pCancel->SetLabel(U("ｷｬﾝｾﾙ"));
		}
		wxBoxSizer*	pTop	= new wxBoxSizer(wxVERTICAL);
		pTop->Add(pBody, 1, wxEXPAND | wxALL, dlg.FromDIP(10));
		pTop->Add(pButtons, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, dlg.FromDIP(10));
		// タイトルが切れない幅にする
		const int	nTitle	= dlg.GetTextExtent(dlg.GetTitle()).x + dlg.FromDIP(90);
		if (pTop->CalcMin().x < nTitle)
		{
			pTop->SetMinSize(nTitle, -1);
		}
		dlg.SetSizerAndFit(pTop);
		dlg.CentreOnParent();
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsAskFile
// [機能]	ファイル選択の画面を出す
// [引数]	pParent		: 親のウィンドウ
//			pszTitle	: 題名(UTF-8)
//			pszFilter	: 絞り込み(UTF-8)
//			strDir		: 最初のフォルダー
//			bSave		: true:保存、false:読込
//			pszExt		: 拡張子(点なし)
//			strName		: 最初のファイル名
// [戻値]	選んだパス。取消は空
// [備考]	保存で拡張子のない名前には、pszExt を付ける
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxString HsAskFile(wxWindow* pParent, const char* pszTitle, const char* pszFilter, const wxString& strDir, bool bSave,
	const char* pszExt, const wxString& strName)
{
	wxString	strPath	= HsUi().AskFile(pParent, U(pszTitle), U(pszFilter), strDir, strName, bSave);
	if (!strPath.empty() && bSave && !wxFileName(strPath).HasExt())
	{
		strPath += wxString(".") + pszExt;
	}
	return strPath;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsInitDialog
// [機能]	画面の文字を、旧版のダイアログの文字(ＭＳ Ｐゴシック 9ポイント)にする
// [引数]	dlg	: 対象の画面
// [戻値]	なし
// [備考]	子の部品を作る前に呼ぶ
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void HsInitDialog(wxDialog& dlg)
{
	dlg.SetFont(wxFont(wxFontInfo(9).FaceName(HsPlatformFontFace(wxString::FromUTF8("ＭＳ Ｐゴシック")))));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsDlu
// [機能]	旧版の .rc の寸法(ダイアログ単位)を、pWnd の文字の大きさに合わせた長さにする
// [引数]	pWnd	: 基準のウィンドウ
//			nWidth	: 幅(ダイアログ単位)。-1 はそのまま
//			nHeight	: 高さ(ダイアログ単位)。-1 はそのまま
// [戻値]	ピクセルの大きさ
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxSize HsDlu(const wxWindow* pWnd, int nWidth, int nHeight)
{
	return pWnd->ConvertDialogToPixels(wxSize(nWidth, nHeight));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsFitWidth
// [機能]	文字が入る幅を返す
// [引数]	pWnd		: 文字の大きさの基準のウィンドウ
//			pszLabel	: 文字(UTF-8)。訳してから測る
//			nWidth		: もとの幅(ピクセル)
//			nMargin		: 文字のほかに要る幅(ピクセル)
// [戻値]	幅。もとの幅に入れば、もとの幅
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int HsFitWidth(const wxWindow* pWnd, const char* pszLabel, int nWidth, int nMargin)
{
	return std::max(nWidth, pWnd->GetTextExtent(wxControl::RemoveMnemonics(U(pszLabel))).x + nMargin);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsNewDluButton
// [機能]	旧版の大きさのボタンを作る
// [引数]	pParent		: 親のウィンドウ
//			nId			: ボタンのID
//			pszLabel	: ボタンの文字(UTF-8)
//			nWidth		: 幅(ダイアログ単位)
// [戻値]	作ったボタン。親が破棄する
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxButton* HsNewDluButton(wxWindow* pParent, int nId, const char* pszLabel, int nWidth)
{
	wxButton*	pButton	= new wxButton(pParent, nId, U(pszLabel), wxDefaultPosition, HsDlu(pParent, nWidth, 14));
	wxSize		size	= HsDlu(pParent, nWidth, 14);
#ifdef __WXGTK__
	constexpr int	MARGIN	= 36;		// 左右の余白が広く、狭いと文字が消える
#else
	constexpr int	MARGIN	= 8;
#endif
	size.x = HsFitWidth(pButton, pszLabel, size.x, pParent->FromDIP(MARGIN));
	pButton->SetMinSize(size);
	return pButton;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsNewLabel
// [機能]	旧版の右詰めの項目名(RTEXT)を作る
// [引数]	pParent		: 親のウィンドウ
//			pszLabel	: 項目名(UTF-8)
//			nWidth		: 幅(ダイアログ単位)。-1 は文字の幅
// [戻値]	作った項目名。親が破棄する
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxStaticText* HsNewLabel(wxWindow* pParent, const char* pszLabel, int nWidth)
{
	wxStaticText*	pText	= new wxStaticText(pParent, wxID_ANY, U(pszLabel), wxDefaultPosition, wxDefaultSize,
		wxALIGN_RIGHT | wxST_NO_AUTORESIZE);
	if (nWidth >= 0)
	{
		// 旧版の幅に収まらない文字は、幅を広げる。ちょうどの幅では最後の文字が折り返されることがある
		const wxSize	size(std::max(HsDlu(pParent, nWidth).x, pText->GetBestSize().x + pParent->FromDIP(3)), pText->GetBestSize().y);
		pText->SetInitialSize(size);
	}
	return pText;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsDigitsOnly
// [機能]	入力欄に数字だけを打てるようにする(旧版の ES_NUMBER)
// [引数]	pEdit	: 対象の入力欄
// [戻値]	なし
// [備考]	制御キーと移動、削除のキーは通す
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void HsDigitsOnly(wxTextCtrl* pEdit)
{
	pEdit->Bind(wxEVT_CHAR, [](wxKeyEvent& event)
	{
		const int	nKey	= event.GetKeyCode();
		if (event.ControlDown() || nKey < WXK_SPACE || nKey == WXK_DELETE || nKey >= WXK_START
			|| (nKey >= '0' && nKey <= '9'))
		{
			event.Skip();
		}
	});
}

namespace
{
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	旧版の色の一覧(Lib の CHsColorPopup)
	//			8色ずつ並ぶ
	//-----------------------------------------------------------------------------------------------------------------
	const struct
	{
		unsigned long	dwRgb;		// 色。0xRRGGBB
		const char*		pszName;	// 色の名前。ツールチップに出す
	}	COLOURS[]	=
	{
		{ 0x000000, "Black" },			{ 0xA52A00, "Brown" },			{ 0x004040, "Dark Olive Green" },
		{ 0x005500, "Dark Green" },		{ 0x00005E, "Dark Teal" },		{ 0x00008B, "Dark blue" },
		{ 0x4B0082, "Indigo" },			{ 0x282828, "Dark grey" },
		{ 0x8B0000, "Dark red" },		{ 0xFF6820, "Orange" },			{ 0x8B8B00, "Dark yellow" },
		{ 0x009300, "Green" },			{ 0x388E8E, "Teal" },			{ 0x0000FF, "Blue" },
		{ 0x7B7BC0, "Blue-grey" },		{ 0x666666, "Grey - 40" },
		{ 0xFF0000, "Red" },			{ 0xFFAD5B, "Light orange" },	{ 0x32CD32, "Lime" },
		{ 0x3CB371, "Sea green" },		{ 0x7FFFD4, "Aqua" },			{ 0x7D9EC0, "Light blue" },
		{ 0x800080, "Violet" },			{ 0x7F7F7F, "Grey - 50" },
		{ 0xFFC0CB, "Pink" },			{ 0xFFD700, "Gold" },			{ 0xFFFF00, "Yellow" },
		{ 0x00FF00, "Bright green" },	{ 0x40E0D0, "Turquoise" },		{ 0xC0FFFF, "Skyblue" },
		{ 0x480048, "Plum" },			{ 0xC0C0C0, "Light grey" },
		{ 0xFFE4E1, "Rose" },			{ 0xD2B48C, "Tan" },			{ 0xFFFFE0, "Light yellow" },
		{ 0x98FB98, "Pale green" },		{ 0xAFEEEE, "Pale turquoise" },	{ 0x68838B, "Pale blue" },
		{ 0xE6E6FA, "Lavender" },		{ 0xFFFFFF, "White" },
	};
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsColorButton::CHsColorButton
// [機能]	色のボタンを作る
// [引数]	pParent	: 親のウィンドウ
//			nId		: ボタンのID
//			colour	: 最初の色
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsColorButton::CHsColorButton(wxWindow* pParent, wxWindowID nId, const wxColour& colour)
	: wxButton(pParent, nId, "C", wxDefaultPosition, HsDlu(pParent, 13, 14))
	, m_colour(colour)
{
	SetMinSize(HsDlu(pParent, 13, 14));
	Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { ShowPopup(); });
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsColorButton::SetColour
// [機能]	選んでいる色を設定する
// [引数]	colour	: 色
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsColorButton::SetColour(const wxColour& colour)
{
	m_colour = colour;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsColorButton::ShowPopup
// [機能]	ボタンの位置に40色の一覧を出す
// [引数]	なし
// [戻値]	なし
// [備考]	一覧は最初に出すときに作る
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsColorButton::ShowPopup()
{
	// 一覧を作る===================================================================================
	if (!m_pPopup)
	{
		m_pPopup = new wxPopupTransientWindow(this, wxBORDER_SIMPLE);
		wxGridSizer*	pGrid	= new wxGridSizer(8, FromDIP(2), FromDIP(2));
		// 色ごとの四角。クリックで色を選んで閉じる
		for (const auto& entry : COLOURS)
		{
			const wxColour	colour((entry.dwRgb >> 16) & 0xFF, (entry.dwRgb >> 8) & 0xFF, entry.dwRgb & 0xFF);
			wxWindow*		pCell	= new wxWindow(m_pPopup, wxID_ANY, wxDefaultPosition, FromDIP(wxSize(16, 16)),
				wxBORDER_SIMPLE);
			pCell->SetBackgroundColour(colour);
			pCell->SetToolTip(entry.pszName);
			pCell->Bind(wxEVT_LEFT_UP, [this, colour](wxMouseEvent&)
			{
				SetColour(colour);
				m_pPopup->Dismiss();
			});
			pGrid->Add(pCell);
		}
		wxBoxSizer*	pTop	= new wxBoxSizer(wxVERTICAL);
		pTop->Add(pGrid, 0, wxALL, FromDIP(3));
		m_pPopup->SetSizerAndFit(pTop);
	}
	// 一覧を出す===================================================================================
	m_pPopup->Position(ClientToScreen(wxPoint(0, 0)), GetSize());
	m_pPopup->Popup();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsNewButton
// [機能]	標準の大きさのボタンを作る
// [引数]	pParent		: 親のウィンドウ
//			nId			: ボタンのID
//			pszLabel	: ボタンの文字(UTF-8)
// [戻値]	作ったボタン。親が破棄する
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxButton* HsNewButton(wxWindow* pParent, int nId, const char* pszLabel)
{
	return new wxButton(pParent, nId, U(pszLabel));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsSpreadButtons
// [機能]	ボタンを、左端から右端まで等間隔に並べる(旧版の下段)
// [引数]	apButton	: 並べるボタン。先頭が左端、最後が右端
// [戻値]	作った配置
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxSizer* HsSpreadButtons(std::initializer_list<wxWindow*> apButton)
{
	wxBoxSizer*	pSizer	= new wxBoxSizer(wxHORIZONTAL);
	bool		bFirst	= true;
	for (wxWindow* pButton : apButton)
	{
		if (!bFirst)
		{
			pSizer->AddSpacer(pButton->FromDIP(6));
			pSizer->AddStretchSpacer();
		}
		pSizer->Add(pButton, 0, wxALIGN_CENTRE_VERTICAL);
		bFirst = false;
	}
	return pSizer;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsNumberText::CHsNumberText
// [機能]	右詰めの数値の入力欄を作る
// [引数]	pParent		: 親のウィンドウ
//			nId			: 部品のID
//			nDecimal	: 0:整数、-1:実数
//			size		: 大きさ
//			nStyle		: 追加するスタイル
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsNumberText::CHsNumberText(wxWindow* pParent, wxWindowID nId, int nDecimal, const wxSize& size, long nStyle)
	: wxTextCtrl(pParent, nId, wxString(), wxDefaultPosition, size, nStyle | wxTE_RIGHT)
	, m_nDecimal(nDecimal)
{
	Bind(wxEVT_CHAR, &CHsNumberText::OnChar, this);
	Bind(wxEVT_KEY_DOWN, &CHsNumberText::OnKeyDown, this);
	Bind(wxEVT_TEXT, &CHsNumberText::OnText, this);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsNumberText::Parse
// [機能]	欄の文字列を数値にする
// [引数]	なし
// [戻値]	先頭の数値。数値でなければ 0
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
double CHsNumberText::Parse() const
{
	const double	d	= std::strtod(GetValue().utf8_str(), nullptr);
	return std::isnan(d) ? 0.0 : d;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsNumberText::Format
// [機能]	値を表示の文字列にする
// [引数]	d	: 値
// [戻値]	整数は小数点以下の桁数指定、実数は有効桁数指定(%g)の文字列
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxString CHsNumberText::Format(double d) const
{
	return m_nDecimal < 0 ? wxString::Format("%.*g", m_nPrecision, d) : wxString::Format("%.*f", m_nDecimal, d);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsNumberText::SetNumber
// [機能]	値を範囲に入れて表示する
// [引数]	dValue	: 値
// [戻値]	なし
// [備考]	入力中の検査は起きない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsNumberText::SetNumber(double dValue)
{
	if (HasRange())
	{
		dValue = std::clamp(dValue, m_dMin, m_dMax);
	}
	ChangeValue(Format(dValue));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsNumberText::GetNumber
// [機能]	欄の値を、範囲に入れて返す
// [引数]	なし
// [戻値]	値
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
double CHsNumberText::GetNumber() const
{
	const double	d	= Parse();
	return HasRange() ? std::clamp(d, m_dMin, m_dMax) : d;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsNumberText::GetNumber
// [機能]	欄の値を、範囲に入れて返す。欄が dShown を表示したままなら、dShown を使う
// [引数]	dShown	: 今の値
// [戻値]	値
// [備考]	表示は有効桁数で丸めているので、触っていない欄を読み直すと、値が少し変わるため
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
double CHsNumberText::GetNumber(double dShown) const
{
	if (GetValue() != Format(dShown))
	{
		return GetNumber();
	}
	return HasRange() ? std::clamp(dShown, m_dMin, m_dMax) : dShown;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsNumberText::GetInt
// [機能]	欄の値を整数にして返す
// [引数]	なし
// [戻値]	int の範囲に収めた値
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CHsNumberText::GetInt() const
{
	return static_cast<int>(std::clamp(GetNumber(), static_cast<double>(INT_MIN), static_cast<double>(INT_MAX)));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsNumberText::ShowRangeError
// [機能]	範囲外の入力を、範囲を示して知らせる
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsNumberText::ShowRangeError()
{
	HsUi().Message(this, U("範囲外の入力です") + "\n" + Format(m_dMin) + " - " + Format(m_dMax), wxICON_EXCLAMATION);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsNumberText::OnChar
// [機能]	入力できる文字の制限と、符号の切替え(旧版の OnChar)
// [引数]	event	: 文字のイベント
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsNumberText::OnChar(wxKeyEvent& event)
{
	// 数字と制御キーは、そのまま入力する===========================================================
	const int	nKey	= event.GetKeyCode();
	if (event.ControlDown() || nKey < WXK_SPACE || nKey == WXK_DELETE || nKey >= WXK_START || (nKey >= '0' && nKey <= '9'))
	{
		event.Skip();
		return;
	}
	long	nFrom	= 0;
	long	nTo		= 0;
	GetSelection(&nFrom, &nTo);
	const wxString	str	= GetValue();
	// 小数点は、実数の欄で1つだけ==================================================================
	if (nKey == '.' && m_nDecimal != 0)
	{
		if (!str.Contains(".") || GetStringSelection().Contains("."))
		{
			event.Skip();
		}
		return;
	}
	// 符号。下限が 0 以上なら受け付けない==========================================================
	if (nKey != '-' && nKey != '+')
	{
		return;
	}
	if (HasRange() && m_dMin >= 0.0)
	{
		ShowRangeError();
		return;
	}
	// 先頭の - は、そのまま入力する
	if (nKey == '-' && nFrom == 0)
	{
		event.Skip();		// 範囲は OnText で調べる
		return;
	}
	if (nKey == '+' && !str.StartsWith("-"))
	{
		return;
	}
	// その他の位置では、値の符号を反転する=========================================================
	const double	d	= -Parse();
	if (!IsInRange(d))
	{
		ShowRangeError();
		return;
	}
	SetNumber(d);
	const long	nMove	= d < 0.0 ? 1 : (nFrom > 0 ? -1 : 0);
	SetSelection(nFrom + nMove, nTo + nMove);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsNumberText::OnKeyDown
// [機能]	下限より小さいまま移動キーを押すと下限にする(旧版の OnKeyDown)
// [引数]	event	: キーのイベント
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsNumberText::OnKeyDown(wxKeyEvent& event)
{
	const int	nKey	= event.GetKeyCode();
	if ((nKey == WXK_LEFT || nKey == WXK_RIGHT || nKey == WXK_HOME || nKey == WXK_END)
		&& HasRange() && Parse() < m_dMin)
	{
		long	nFrom	= 0;
		long	nTo		= 0;
		GetSelection(&nFrom, &nTo);
		SetNumber(m_dMin);
		SetSelection(nFrom, nTo);
		ShowRangeError();
		return;
	}
	event.Skip();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsNumberText::OnText
// [機能]	入力中に上限を超えたら、上限にして知らせる
// [引数]	event	: 文字の変化のイベント
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsNumberText::OnText(wxCommandEvent& event)
{
	event.Skip();
	if (HasRange() && Parse() > m_dMax)
	{
		SetNumber(m_dMax);
		SetInsertionPointEnd();
		ShowRangeError();
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMeasFreqDlg::CMeasFreqDlg
// [機能]	「計測周波数の設定」の画面を作る
// [引数]	pParent	: 親のウィンドウ
//			nType	: 計測単位(HS_TMD_TIME_NSEC から DAY)
//			fRate	: 今の周波数
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CMeasFreqDlg::CMeasFreqDlg(wxWindow* pParent, int nType, float fRate)
	: wxDialog(pParent, wxID_ANY, U("計測周波数の設定"))
	, m_fRate(fRate)
{
	HsInitDialog(*this);
	// 計測単位と周波数の欄=========================================================================
	const wxString	astrUnit[]	=
	{
		"0:nsec.", U("1:μsec."), "2:msec.", "3:sec.", "4:min", "5:hour", "6:day"
	};
	wxFlexGridSizer*	pBody	= new wxFlexGridSizer(2, FromDIP(4), FromDIP(4));
	pBody->Add(HsNewLabel(this, "計測単位", 36), 0, wxALIGN_CENTRE_VERTICAL);
	m_pUnit	= new wxChoice(this, ID_UNIT, wxDefaultPosition, HsDlu(this, 54), 7, astrUnit);
	m_pUnit->SetSelection(nType >= 0 && nType < 7 ? nType : wxNOT_FOUND);
	pBody->Add(m_pUnit, 0, wxEXPAND);
	pBody->Add(HsNewLabel(this, "周波数", 36), 0, wxALIGN_CENTRE_VERTICAL);
	m_pFreq	= new wxTextCtrl(this, ID_FREQ, wxString::Format("%g", fRate), wxDefaultPosition, HsDlu(this, 54),
		wxTE_RIGHT);
	pBody->Add(m_pFreq, 0, wxEXPAND);

	// ボタンと配置=================================================================================
	wxButton*	pOk		= HsNewDluButton(this, wxID_OK, "OK");
	pOk->SetDefault();
	wxButton*	pCancel	= HsNewDluButton(this, wxID_CANCEL, "ｷｬﾝｾﾙ");
	Finish(*this, pBody, HsSpreadButtons({ pOk, pCancel }));
	// 不正な値のときは閉じない
	Bind(wxEVT_BUTTON, [this](wxCommandEvent& event) { if (ReadRate()) { event.Skip(); } }, wxID_OK);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMeasFreqDlg::GetType
// [機能]	選んでいる計測単位を返す
// [引数]	なし
// [戻値]	計測単位の番号
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CMeasFreqDlg::GetType() const
{
	return m_pUnit->GetSelection();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMeasFreqDlg::ReadRate
// [機能]	周波数の欄を取り込む
// [引数]	なし
// [戻値]	true:取り込んだ、false:数値でないか範囲外
// [備考]	false のときは、理由を知らせる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CMeasFreqDlg::ReadRate()
{
	double	d	= 0.0;
	if (!m_pFreq->GetValue().ToDouble(&d))
	{
		HsUi().Message(this, U("数字を入力してください。"), wxICON_EXCLAMATION);
		return false;
	}
	if (!(d >= FLT_EPSILON && d <= FLT_MAX))
	{
		HsUi().Message(this, wxString::Format(U("%g から %g までの数字を入力してください。"),
			static_cast<double>(FLT_EPSILON), static_cast<double>(FLT_MAX)), wxICON_EXCLAMATION);
		return false;
	}
	m_fRate = static_cast<float>(d);
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CAutoScaleDlg::CAutoScaleDlg
// [機能]	「スケールの自動設定」の画面を作る
// [引数]	pParent		: 親のウィンドウ
//			data		: 対象のデータ
//			cfg			: グラフの軸の設定。先頭の次から系列の順
//			abSelect	: チェックの初期値(HS_CHART_SERIES 個)
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CAutoScaleDlg::CAutoScaleDlg(wxWindow* pParent, const CHsDataMF& data, const CHsLineChartCfgArray& cfg,
	const bool* abSelect)
	: wxDialog(pParent, wxID_ANY, U("スケールの自動設定"), wxDefaultPosition, wxDefaultSize,
		wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX)
{
	HsInitDialog(*this);
	// 系列の番号とデータ名の一覧===================================================================
	wxArrayString	astrItem;
	for (int i = 0; i < HS_CHART_SERIES; ++i)
	{
		const int	nCh	= (i + 1 < cfg.GetSize()) ? cfg[i + 1].m_nChannel : -1;
		astrItem.Add(wxString::Format("%d:", i + 1)
			+ ((nCh >= 0 && nCh < data.GetChannels()) ? DataName(data, nCh) : wxString()));
	}
	// チェックの一覧===============================================================================
	wxStaticText*	pTitle	= new wxStaticText(this, wxID_ANY, U("自動調整項目"));
	// 複数の行を選んで、まとめて切り替えられる
	m_pList = new wxCheckListBox(this, wxID_ANY, wxDefaultPosition, HsDlu(this, 149, 166), astrItem, wxLB_EXTENDED);
	for (int i = 0; i < HS_CHART_SERIES; ++i)
	{
		m_pList->Check(static_cast<unsigned>(i), abSelect[i]);
	}
	wxBoxSizer*	pBody	= new wxBoxSizer(wxVERTICAL);
	pBody->Add(pTitle, 0, wxALIGN_CENTRE_HORIZONTAL | wxBOTTOM, FromDIP(2));
	pBody->Add(m_pList, 1, wxEXPAND);
	// ボタンと配置=================================================================================
	wxButton*	pOk		= HsNewDluButton(this, wxID_OK, "OK");
	pOk->SetDefault();
	wxButton*	pCancel	= HsNewDluButton(this, wxID_CANCEL, "ｷｬﾝｾﾙ");
	Finish(*this, pBody, HsSpreadButtons({ pOk, pCancel }));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CAutoScaleDlg::GetSelect
// [機能]	チェックの状態を返す
// [引数]	abSelect	: チェックの状態を返す(HS_CHART_SERIES 個)
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CAutoScaleDlg::GetSelect(bool* abSelect) const
{
	for (int i = 0; i < HS_CHART_SERIES; ++i)
	{
		abSelect[i] = m_pList->IsChecked(static_cast<unsigned>(i));
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CJumpDlg::CJumpDlg
// [機能]	「読み取り線移動の設定」の画面を作る
// [引数]	pParent	: 親のウィンドウ
//			nType	: 移動のタイプ(0:画面中央、1:画面先頭、2:画面後方、3:自由オフセット)
//			nOffset	: 自由オフセットの値
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CJumpDlg::CJumpDlg(wxWindow* pParent, int nType, int64_t nOffset)
	: wxDialog(pParent, wxID_ANY, U("読み取り線移動の設定"))
{
	HsInitDialog(*this);
	// タイプとオフセットの欄=======================================================================
	const wxString	astrType[]	= { U("画面中央"), U("画面先頭"), U("画面後方"), U("自由オフセット") };
	wxFlexGridSizer*	pBody	= new wxFlexGridSizer(2, FromDIP(8), FromDIP(4));
	pBody->Add(new wxStaticText(this, wxID_ANY, U("タイプ")), 0, wxALIGN_CENTRE_VERTICAL);
	m_pType		= new wxChoice(this, wxID_ANY, wxDefaultPosition, HsDlu(this, 75), 4, astrType);
	m_pType->SetSelection(nType >= 0 && nType < 4 ? nType : 0);
	pBody->Add(m_pType);
	pBody->Add(new wxStaticText(this, wxID_ANY, U("オフセット")), 0, wxALIGN_CENTRE_VERTICAL);
	m_pOffset	= NewInt(this, INT_MIN, INT_MAX, static_cast<int>(nOffset), 40);
	// オフセットは、自由オフセットのときだけ入力できる
	m_pOffset->Enable(nType == 3);
	pBody->Add(m_pOffset);
	m_pType->Bind(wxEVT_CHOICE, [this](wxCommandEvent&) { m_pOffset->Enable(m_pType->GetSelection() == 3); });

	// ボタンと配置=================================================================================
	wxButton*	pOk		= HsNewDluButton(this, wxID_OK, "OK");
	pOk->SetDefault();
	wxButton*	pCancel	= HsNewDluButton(this, wxID_CANCEL, "ｷｬﾝｾﾙ");
	Finish(*this, pBody, HsSpreadButtons({ pOk, pCancel }));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CJumpDlg::GetType
// [機能]	選んでいる移動のタイプを返す
// [引数]	なし
// [戻値]	タイプの番号
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CJumpDlg::GetType() const
{
	return m_pType->GetSelection();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CJumpDlg::GetOffset
// [機能]	オフセットの欄の値を返す
// [引数]	なし
// [戻値]	オフセット
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int64_t CJumpDlg::GetOffset() const
{
	return m_pOffset->GetInt();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CNumberDlg::CNumberDlg
// [機能]	整数をいくつか入力する画面を作る
// [引数]	pParent		: 親のウィンドウ
//			pszTitle	: 題名(UTF-8)
//			pField		: 入力欄の定義の配列
//			nFields		: 入力欄の数。MAX_FIELDS を超える分は作らない
//			pszOk		: 実行のボタンの文字
//			pszCancel	: 中止のボタンの文字
//			bAbove		: true:項目名を欄の上に置く
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CNumberDlg::CNumberDlg(wxWindow* pParent, const char* pszTitle, const SField* pField, int nFields,
	const char* pszOk, const char* pszCancel, bool bAbove)
	: wxDialog(pParent, wxID_ANY, U(pszTitle))
{
	HsInitDialog(*this);
	// 項目名と入力欄===============================================================================
	wxFlexGridSizer*	pBody	= new wxFlexGridSizer(bAbove ? 1 : 2, FromDIP(6), FromDIP(8));
	pBody->AddGrowableCol(bAbove ? 0 : 1);
	for (int i = 0; i < nFields && i < MAX_FIELDS; ++i)
	{
		pBody->Add(new wxStaticText(this, wxID_ANY, U(pField[i].pszLabel)), 0, wxALIGN_CENTRE_VERTICAL);
		m_apEdit[i] = NewInt(this, pField[i].nMin, pField[i].nMax, pField[i].nValue, bAbove ? 100 : 50);
		pBody->Add(m_apEdit[i], 0, bAbove ? int(wxEXPAND) : int(wxALIGN_RIGHT));
	}
	// ボタンと配置=================================================================================
	wxButton*	pOk		= HsNewDluButton(this, wxID_OK, pszOk, 35);
	pOk->SetDefault();
	wxButton*	pCancel	= HsNewDluButton(this, wxID_CANCEL, pszCancel, 35);
	Finish(*this, pBody, HsSpreadButtons({ pOk, pCancel }));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CNumberDlg::GetValue
// [機能]	入力欄の値を返す
// [引数]	i	: 欄の番号(0から)
// [戻値]	値。欄がなければ 0
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CNumberDlg::GetValue(int i) const
{
	return (i >= 0 && i < MAX_FIELDS && m_apEdit[i]) ? m_apEdit[i]->GetInt() : 0;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CNumberDlg::SetValue
// [機能]	入力欄に値を設定する
// [引数]	i		: 欄の番号(0から)。欄がなければ何もしない
//			nValue	: 値
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CNumberDlg::SetValue(int i, int nValue)
{
	if (i >= 0 && i < MAX_FIELDS && m_apEdit[i])
	{
		m_apEdit[i]->SetNumber(nValue);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsFinishDialog
// [機能]	ボタンと余白を付けて画面の大きさを決め、親の中央に置く
// [引数]	dlg			: 対象の画面
//			pBody		: 本体の配置
//			pButtons	: ボタンの配置
// [戻値]	なし
// [備考]	標準の取消ボタンは旧版の表記にする
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void HsFinishDialog(wxDialog& dlg, wxSizer* pBody, wxSizer* pButtons)
{
	Finish(dlg, pBody, pButtons);
}

namespace
{
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	ファイル選択の画面の絞り込み
	//-----------------------------------------------------------------------------------------------------------------
	constexpr char	GDL_FILTER[]	= "グラフ表示制限設定ファイル(*.gdl)|*.gdl|All Files(*.*)|*.*";
	constexpr char	DVC_FILTER[]	= "数値表示設定ファイル(*.dvc)|*.dvc|All Files(*.*)|*.*";
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CDispLimitDlg::CDispLimitDlg
// [機能]	「表示制限条件設定」の画面を作る
// [引数]	pParent		: 親のウィンドウ
//			data		: 対象のデータ
//			limit		: 今の条件
//			settings	: アプリの設定と履歴
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CDispLimitDlg::CDispLimitDlg(wxWindow* pParent, const CHsDataMF& data, const CHsDispLimit& limit, CAppSettings& settings)
	: wxDialog(pParent, wxID_ANY, U("表示制限条件設定"))
	, m_data(data)
	, m_limit(limit)
	, m_settings(settings)
{
	HsInitDialog(*this);
	// 条件データ、条件、閾値の欄===================================================================
	wxArrayString	astrItem;
	for (int i = 0; i < data.GetChannels(); ++i)
	{
		astrItem.Add(ChannelText(data, i));
	}
	wxFlexGridSizer*	pBody	= new wxFlexGridSizer(3, FromDIP(4), FromDIP(4));
	const auto	Label	= [this, pBody](const char* psz)
	{
		pBody->Add(HsNewLabel(this, psz, 38), 0, wxALIGN_CENTRE_VERTICAL);
	};
	Label("条件データ");
	m_pItem = new wxChoice(this, wxID_ANY, wxDefaultPosition, HsDlu(this, 150), astrItem);
	pBody->Add(m_pItem, 0, wxALIGN_CENTRE_VERTICAL);
	wxButton*	pSelect	= HsNewDluButton(this, wxID_ANY, "選択", 22);
	pBody->Add(pSelect);
	Label("条件");
	const wxString	astrCond[]	= { U("＝"), U("≦"), U("＜"), U("＞"), U("≧") };
	m_pCond			= new wxChoice(this, wxID_ANY, wxDefaultPosition, HsDlu(this, 74), 5, astrCond);
	pBody->Add(m_pCond);
	pBody->AddSpacer(0);
	Label("閾値");
	m_pThreshold	= new wxTextCtrl(this, wxID_ANY, wxString(), wxDefaultPosition, HsDlu(this, 74));
	pBody->Add(m_pThreshold);
	pBody->AddSpacer(0);

	// ボタンと内容の表示===========================================================================
	wxButton*	pOk		= HsNewDluButton(this, wxID_OK, "OK");
	pOk->SetDefault();
	wxButton*	pLoad	= HsNewDluButton(this, wxID_ANY, "設定読込", 43);
	wxButton*	pSave	= HsNewDluButton(this, wxID_ANY, "設定保存", 43);
	wxButton*	pCancel	= HsNewDluButton(this, wxID_CANCEL, "ｷｬﾝｾﾙ");
	ShowControls();
	Finish(*this, pBody, HsSpreadButtons({ pOk, pLoad, pSave, pCancel }));

	// ボタンのイベントの登録=======================================================================
	pSelect->Bind(wxEVT_BUTTON, [this](wxCommandEvent&)
	{
		CSelectTagDlg	dlg(this, m_data, m_pItem->GetSelection());
		if (HsUi().ShowModal(dlg) == wxID_OK)
		{
			m_pItem->SetSelection(dlg.GetChannel());
		}
	});
	// 設定読込-------------------------------------------------------------------------------------
	pLoad->Bind(wxEVT_BUTTON, [this](wxCommandEvent&)
	{
		const wxString	strPath	= HsAskFile(this, "グラフ表示制限設定の読み込み", GDL_FILTER,
			m_settings.DefaultDir(wxString()), false, "gdl");
		if (!strPath.empty() && !LoadFile(strPath))
		{
			HsUi().Message(this, U("ファイルを開けません。") + "\n" + strPath, wxICON_EXCLAMATION);
		}
	});
	// 設定保存-------------------------------------------------------------------------------------
	pSave->Bind(wxEVT_BUTTON, [this](wxCommandEvent&)
	{
		const wxString	strPath	= HsAskFile(this, "グラフ表示制限設定の保存", GDL_FILTER,
			m_settings.DefaultDir(wxString()), true, "gdl");
		if (!strPath.empty() && !SaveFile(strPath))
		{
			HsUi().Message(this, U("保存できません。") + "\n" + strPath, wxICON_EXCLAMATION);
		}
	});
	// 閾値が正しくないときは、OK で閉じない
	Bind(wxEVT_BUTTON, [this](wxCommandEvent& event) { if (ReadControls()) { event.Skip(); } }, wxID_OK);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CDispLimitDlg::ShowControls
// [機能]	条件 m_limit を画面に表示する
// [引数]	なし
// [戻値]	なし
// [備考]	範囲外の条件は「＞」にする
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CDispLimitDlg::ShowControls()
{
	m_pItem->SetSelection(FindTag(m_data, m_limit.m_strTag));
	m_pCond->SetSelection(m_limit.m_nCond >= 0 && m_limit.m_nCond < 5 ? m_limit.m_nCond : 3);
	m_pThreshold->ChangeValue(wxString::Format("%.10g", m_limit.m_dThreshold));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CDispLimitDlg::ReadControls
// [機能]	画面の内容を m_limit に取り込む
// [引数]	なし
// [戻値]	true:取り込んだ、false:閾値が数値でない
// [備考]	false のときは知らせる。項目を選んでいなければ、項目は変えない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CDispLimitDlg::ReadControls()
{
	double		dThreshold	= 0.0;
	wxString	str			= m_pThreshold->GetValue();
	str.Trim().Trim(false);
	if (!str.ToDouble(&dThreshold))
	{
		HsUi().Message(this, U("閾値には数値を指定してください。"), wxICON_EXCLAMATION);
		return false;
	}
	const int	nItem	= m_pItem->GetSelection();
	if (nItem >= 0 && nItem < m_data.GetChannels())
	{
		m_limit.m_strTag	= m_data.GetChannel(nItem).GetTagName();
		m_limit.m_nItem		= nItem;
	}
	m_limit.m_nCond			= m_pCond->GetSelection();
	m_limit.m_dThreshold	= dThreshold;
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CDispLimitDlg::LoadFile
// [機能]	表示制限の設定ファイルを読んで表示し、履歴に加える
// [引数]	strPath	: 読むファイル
// [戻値]	true:読めた、false:ファイルがないか読めない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CDispLimitDlg::LoadFile(const wxString& strPath)
{
	CHsDispLimit	limit	= m_limit;
	if (!wxFileName::FileExists(strPath) || !limit.Load(strPath.utf8_str(), m_data))
	{
		return false;
	}
	m_limit = limit;
	ShowControls();
	m_settings.AddHistory(HISTORY_GDL, strPath);
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CDispLimitDlg::SaveFile
// [機能]	画面の条件を表示制限の設定ファイルに書いて、履歴に加える
// [引数]	strPath	: 書くファイル
// [戻値]	true:書いた、または入力の誤りを知らせて書かなかった。false:書けない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CDispLimitDlg::SaveFile(const wxString& strPath)
{
	if (!ReadControls())
	{
		return true;		// 理由は知らせた
	}
	// 旧版は、ファイルを消してから書く
	if (wxFileName::FileExists(strPath) && !wxRemoveFile(strPath))
	{
		return false;
	}
	CHsDispLimit	limit	= m_limit;
	if (!limit.Save(strPath.utf8_str(), m_data))
	{
		return false;
	}
	m_settings.AddHistory(HISTORY_GDL, strPath);
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CDispChDlg::CDispChDlg
// [機能]	「数値表示データを設定」の画面を作る
// [引数]	pParent		: 親のウィンドウ
//			data		: 対象のデータ
//			aTags		: 今の表示チャンネルのタグ
//			settings	: アプリの設定と履歴
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CDispChDlg::CDispChDlg(wxWindow* pParent, const CHsDataMF& data, const CHsStringArray& aTags, CAppSettings& settings)
	: wxDialog(pParent, wxID_ANY, U("数値表示データを設定"), wxDefaultPosition, wxDefaultSize,
		wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX)
	, m_data(data)
	, m_astrTag(aTags)		// データにないタグも残す
	, m_settings(settings)
{
	HsInitDialog(*this);
	// 左の一覧(全チャンネル)=======================================================================
	// 旧版は、大きさを変えても、一覧の幅とボタンの左からの位置は変わらない
	const long	nStyle	= wxLB_EXTENDED | wxLB_ALWAYS_SB | wxLB_HSCROLL;
	m_pSrc = new wxListBox(this, ID_SRC, wxDefaultPosition, HsDlu(this, 142, 217), 0, nullptr, nStyle);
	for (int i = 0; i < data.GetChannels(); ++i)
	{
		m_pSrc->Append(wxString::Format("%d:%s", i + 1, ChannelName(i)));
	}

	// 中央の移動のボタンと、右の一覧===============================================================
	wxBoxSizer*	pMiddle	= new wxBoxSizer(wxVERTICAL);
	const auto	Button	= [this, pMiddle](int nId, const char* psz, int nLeft, int nWidth, int nBelow)
	{
		pMiddle->Add(HsNewDluButton(this, nId, psz, nWidth), 0, wxLEFT, HsDlu(this, nLeft).x);
		pMiddle->AddSpacer(HsDlu(this, -1, nBelow).y);
	};
	Button(ID_UP, "▲", 22, 15, 4);
	Button(ID_DOWN, "▼", 22, 15, 42);
	Button(ID_SEL, ">>", 8, 23, 18);
	Button(ID_RESEL, "<<", 8, 23, 0);
	pMiddle->SetMinSize(HsDlu(this, 40).x, -1);
	m_pDst = new wxListBox(this, ID_DST, wxDefaultPosition, HsDlu(this, 142, 217), 0, nullptr, nStyle);
	ShowDst();

	// 一覧の配置===================================================================================
	wxBoxSizer*	pBody	= new wxBoxSizer(wxHORIZONTAL);
	pBody->Add(m_pSrc, 0, wxEXPAND);
	pBody->Add(pMiddle, 0);
	pBody->Add(m_pDst, 0, wxEXPAND);

	// 下のボタン===================================================================================
	wxBoxSizer*	pBottom	= new wxBoxSizer(wxHORIZONTAL);
	wxButton*	pOk		= HsNewDluButton(this, wxID_OK, "OK");
	wxButton*	pLoad	= HsNewDluButton(this, wxID_ANY, "設定読込");
	wxButton*	pSave	= HsNewDluButton(this, wxID_ANY, "設定保存");
	wxButton*	pCancel	= HsNewDluButton(this, wxID_CANCEL, "ｷｬﾝｾﾙ");
	pBottom->Add(pOk);
	pBottom->AddSpacer(HsDlu(this, 49).x);
	pBottom->Add(pLoad);
	pBottom->AddSpacer(HsDlu(this, 27).x);
	pBottom->Add(pSave);
	pBottom->AddSpacer(HsDlu(this, 48).x);
	pBottom->Add(pCancel);
	pOk->SetDefault();

	// 画面の大きさと位置===========================================================================
	wxBoxSizer*	pTop	= new wxBoxSizer(wxVERTICAL);
	pTop->Add(pBody, 1, wxALL, FromDIP(10));
	pTop->Add(pBottom, 0, wxLEFT | wxRIGHT | wxBOTTOM, FromDIP(10));
	SetSizerAndFit(pTop);
	CentreOnParent();

	// 一覧とボタンのイベントの登録=================================================================
	for (const int nId : { ID_SEL, ID_RESEL, ID_UP, ID_DOWN })
	{
		EnableButton(nId, false);
	}
	m_pSrc->Bind(wxEVT_LISTBOX, [this](wxCommandEvent&)
	{
		wxArrayInt	anSel;
		EnableButton(ID_SEL, m_pSrc->GetSelections(anSel) > 0);
	});
	m_pDst->Bind(wxEVT_LISTBOX, [this](wxCommandEvent&)
	{
		wxArrayInt	anSel;
		EnableButton(ID_RESEL, m_pDst->GetSelections(anSel) > 0);
		UpdateMoveButtons();
	});
	// 移動のボタン---------------------------------------------------------------------------------
	Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { OnSel(); }, ID_SEL);
	Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { OnResel(); }, ID_RESEL);
	Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { OnUp(); }, ID_UP);
	Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { OnDown(); }, ID_DOWN);
	// 設定読込と設定保存---------------------------------------------------------------------------
	pLoad->Bind(wxEVT_BUTTON, [this](wxCommandEvent&)
	{
		const wxString	strPath	= HsAskFile(this, "数値表示設定の読み込み", DVC_FILTER,
			m_settings.DefaultDir(ToWx(m_data.GetFileName())), false, "dvc");
		if (!strPath.empty())
		{
			LoadFile(strPath);		// 旧版は、読めなくても何も表示しない
		}
	});
	pSave->Bind(wxEVT_BUTTON, [this](wxCommandEvent&)
	{
		const wxString	strPath	= HsAskFile(this, "数値表示設定の保存", DVC_FILTER,
			m_settings.DefaultDir(ToWx(m_data.GetFileName())), true, "dvc");
		if (!strPath.empty() && !SaveFile(strPath))
		{
			HsUi().Message(this, U("保存できません。") + "\n" + strPath, wxICON_EXCLAMATION);
		}
	});
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CDispChDlg::EnableButton
// [機能]	IDのボタンの有効と無効を切り替える
// [引数]	nId		: ボタンのID
//			bEnable	: true:有効
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CDispChDlg::EnableButton(int nId, bool bEnable)
{
	if (wxWindow* pWnd = FindWindow(nId))
	{
		pWnd->Enable(bEnable);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CDispChDlg::ChannelName
// [機能]	チャンネルの「データ名 (タグ)」の文字列を作る
// [引数]	nCh	: チャンネル番号
// [戻値]	作った文字列。範囲外は空
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxString CDispChDlg::ChannelName(int nCh) const
{
	if (nCh < 0 || nCh >= m_data.GetChannels())
	{
		return wxString();
	}
	return DataName(m_data, nCh) + " (" + ToWx(m_data.GetChannel(nCh).GetTagName()) + ")";
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CDispChDlg::ShowDst
// [機能]	右の一覧を作り直す
// [引数]	なし
// [戻値]	なし
// [備考]	番号は並びの順(旧版と同じ)
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CDispChDlg::ShowDst()
{
	m_pDst->Clear();
	for (int i = 0; i < m_astrTag.GetSize(); ++i)
	{
		m_pDst->Append(wxString::Format("%d:%s", i + 1, ChannelName(FindTag(m_data, m_astrTag.GetAt(i)))));
	}
}

namespace
{
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	DeselectAll
	// [機能]	一覧の選択をすべて外す
	// [引数]	list	: 対象の一覧
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void DeselectAll(wxListBox& list)
	{
		for (int i = 0; i < static_cast<int>(list.GetCount()); ++i)
		{
			list.Deselect(i);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Selected
	// [機能]	一覧で選んでいる行の番号を、小さい順に返す
	// [引数]	list	: 対象の一覧
	// [戻値]	行の番号
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxArrayInt Selected(const wxListBox& list)
	{
		wxArrayInt	anSel;
		list.GetSelections(anSel);
		anSel.Sort([](int* a, int* b) { return *a - *b; });
		return anSel;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CDispChDlg::OnSel
// [機能]	左で選んでいるチャンネルを、右に加える
// [引数]	なし
// [戻値]	なし
// [備考]	右で最後に選んでいる項目の後(選択がなければ末尾)に加える
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CDispChDlg::OnSel()
{
	const wxArrayInt	anSrc	= Selected(*m_pSrc);
	if (anSrc.empty())
	{
		return;
	}
	// 挿入する位置に順に加える=====================================================================
	const wxArrayInt	anDst	= Selected(*m_pDst);
	const int			nPos	= anDst.empty() ? static_cast<int>(m_astrTag.GetSize()) : anDst.Last() + 1;
	for (size_t i = 0; i < anSrc.size(); ++i)
	{
		const int	nAt		= nPos + static_cast<int>(i);
		const int	nCh		= anSrc[i];
		m_astrTag.InsertAt(nAt, m_data.GetChannel(nCh).GetTagName());
		// 旧版は、加えた項目にはチャンネルの番号を付ける
		m_pDst->Insert(wxString::Format("%d:%s", nCh + 1, ChannelName(nCh)), static_cast<unsigned>(nAt));
	}
	// 加えた項目を選んで、ボタンを更新する=========================================================
	DeselectAll(*m_pSrc);
	DeselectAll(*m_pDst);
	for (size_t i = 0; i < anSrc.size(); ++i)
	{
		m_pDst->SetSelection(nPos + static_cast<int>(i));
	}
	EnableButton(ID_SEL, false);
	EnableButton(ID_RESEL, true);
	UpdateMoveButtons();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CDispChDlg::OnResel
// [機能]	右で選んでいる項目を外す
// [引数]	なし
// [戻値]	なし
// [備考]	外したチャンネルは左で選ぶ
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CDispChDlg::OnResel()
{
	const wxArrayInt	anDst	= Selected(*m_pDst);
	if (anDst.empty())
	{
		return;
	}
	// 後ろから外して、チャンネル番号を覚える=======================================================
	wxArrayInt	anSrc;
	for (size_t i = anDst.size(); i > 0; --i)
	{
		const int	nPos	= anDst[i - 1];
		const int	nCh		= FindTag(m_data, m_astrTag.GetAt(nPos));
		m_astrTag.RemoveAt(nPos);
		m_pDst->Delete(static_cast<unsigned>(nPos));
		if (nCh >= 0)
		{
			anSrc.Add(nCh);
		}
	}
	// 左の選択とボタンの更新=======================================================================
	DeselectAll(*m_pSrc);
	for (size_t i = 0; i < anSrc.size(); ++i)
	{
		m_pSrc->SetSelection(anSrc[i]);
	}
	DeselectAll(*m_pDst);
	EnableButton(ID_SEL, true);
	EnableButton(ID_RESEL, false);
	EnableButton(ID_UP, false);
	EnableButton(ID_DOWN, false);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CDispChDlg::CanUp
// [機能]	選んでいる項目を上へ動かせるかを調べる
// [引数]	なし
// [戻値]	true:動かせる
// [備考]	すべて選んでいるときと、端の項目を選んでいるときは動かせない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CDispChDlg::CanUp() const
{
	const wxArrayInt	anSel	= Selected(*m_pDst);
	return !anSel.empty() && anSel.size() < m_pDst->GetCount() && anSel[0] >= 1;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CDispChDlg::CanDown
// [機能]	選んでいる項目を下へ動かせるかを調べる
// [引数]	なし
// [戻値]	true:動かせる
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CDispChDlg::CanDown() const
{
	const wxArrayInt	anSel	= Selected(*m_pDst);
	return !anSel.empty() && anSel.size() < m_pDst->GetCount()
		&& anSel.Last() <= static_cast<int>(m_pDst->GetCount()) - 2;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CDispChDlg::UpdateMoveButtons
// [機能]	上下のボタンの有効と無効を切り替える
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CDispChDlg::UpdateMoveButtons()
{
	EnableButton(ID_UP, CanUp());
	EnableButton(ID_DOWN, CanDown());
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CDispChDlg::OnUp
// [機能]	右で選んでいる項目を、1つ上へ動かす
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CDispChDlg::OnUp()
{
	if (!CanUp())
	{
		return;
	}
	const wxArrayInt	anSel	= Selected(*m_pDst);
	DeselectAll(*m_pDst);
	// 上の項目から順に動かし、一覧とタグの両方を入れ替える
	for (size_t i = 0; i < anSel.size(); ++i)
	{
		const int		nPos	= anSel[i];
		const wxString	strList	= m_pDst->GetString(static_cast<unsigned>(nPos));
		const CHsString	strTag	= m_astrTag.GetAt(nPos);
		m_pDst->Delete(static_cast<unsigned>(nPos));
		m_pDst->Insert(strList, static_cast<unsigned>(nPos - 1));
		m_astrTag.RemoveAt(nPos);
		m_astrTag.InsertAt(nPos - 1, strTag);
		m_pDst->SetSelection(nPos - 1);
	}
	UpdateMoveButtons();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CDispChDlg::OnDown
// [機能]	右で選んでいる項目を、1つ下へ動かす
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CDispChDlg::OnDown()
{
	if (!CanDown())
	{
		return;
	}
	const wxArrayInt	anSel	= Selected(*m_pDst);
	DeselectAll(*m_pDst);
	// 下の項目から順に動かす
	for (size_t i = anSel.size(); i > 0; --i)
	{
		const int		nPos	= anSel[i - 1];
		const wxString	strList	= m_pDst->GetString(static_cast<unsigned>(nPos));
		const CHsString	strTag	= m_astrTag.GetAt(nPos);
		m_pDst->Delete(static_cast<unsigned>(nPos));
		m_pDst->Insert(strList, static_cast<unsigned>(nPos + 1));
		m_astrTag.RemoveAt(nPos);
		m_astrTag.InsertAt(nPos + 1, strTag);
		m_pDst->SetSelection(nPos + 1);
	}
	UpdateMoveButtons();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CDispChDlg::LoadFile
// [機能]	数値表示の設定ファイルを読んで表示し、履歴に加える
// [引数]	strPath	: 読むファイル
// [戻値]	true:読めた、false:読めないか、「ver1」の設定ファイルでない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CDispChDlg::LoadFile(const wxString& strPath)
{
	CHsStringArray	aTags;
	if (!HsLoadDispConfig(strPath.utf8_str(), aTags))
	{
		return false;
	}
	m_astrTag = aTags;
	ShowDst();
	m_settings.AddHistory(HISTORY_DVC, strPath);
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CDispChDlg::SaveFile
// [機能]	右の一覧を数値表示の設定ファイルに書いて、履歴に加える
// [引数]	strPath	: 書くファイル
// [戻値]	true:書いた、false:書けない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CDispChDlg::SaveFile(const wxString& strPath)
{
	if (!HsSaveDispConfig(strPath.utf8_str(), m_astrTag))
	{
		return false;
	}
	m_settings.AddHistory(HISTORY_DVC, strPath);
	return true;
}
