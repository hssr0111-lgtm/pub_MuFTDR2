//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	SpectrumPictureDlg.cpp
//	目的		:	スペクトルの図の設定の画面
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "SpectrumPictureDlg.h"

#include <wx/button.h>
#include <wx/settings.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>

#include "Dialogs.h"
#include "UiHost.h"
#include "WxText.h"

namespace
{
	// 4組のフォントと3つの線の幅。画面の並びの順
	CHsGraphFont SSpectrumPictureStyle::* const	FONTS[]		=
	{
		&SSpectrumPictureStyle::fontValue, &SSpectrumPictureStyle::fontLabel,
		&SSpectrumPictureStyle::fontLegend, &SSpectrumPictureStyle::fontCaption,
	};
	double SSpectrumPictureStyle::* const		WIDTHS[]	=
	{
		&SSpectrumPictureStyle::dLineWidth, &SSpectrumPictureStyle::dFrameWidth, &SSpectrumPictureStyle::dGridWidth,
	};

	// 「書体,大きさ」と、太字、斜体
	wxString FontText(const CHsGraphFont& font)
	{
		const wxString	strFace	= font.strFace.IsEmpty()
			? wxSystemSettings::GetFont(wxSYS_DEFAULT_GUI_FONT).GetFaceName() : ToWx(font.strFace);
		wxString	str	= strFace + wxString::Format(",%.1f", font.nHeight / 10.0);
		if (font.nWeight >= 600)
		{
			str += U(" 太字");
		}
		if (font.byItalic != 0)
		{
			str += U(" 斜体");
		}
		return str;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSpectrumPictureDlg::CSpectrumPictureDlg
// [機能]	画面を作る
// [引数]	pParent	: 親のウィンドウ
//			style	: 今の書式
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CSpectrumPictureDlg::CSpectrumPictureDlg(wxWindow* pParent, const SSpectrumPictureStyle& style)
	: wxDialog(pParent, wxID_ANY, U("図の設定"))
	, m_style(style)
{
	HsInitDialog(*this);
	wxFlexGridSizer*	pGrid	= new wxFlexGridSizer(3, FromDIP(6), FromDIP(8));
	pGrid->AddGrowableCol(1);
	const char* const	apszFont[]	= { "軸の数値", "軸の項目名", "凡例", "条件の文字" };
	for (int i = 0; i < 4; ++i)
	{
		pGrid->Add(HsNewLabel(this, apszFont[i]), 0, wxALIGN_CENTRE_VERTICAL);
		m_apText[i] = new wxStaticText(this, ID_VALUE_TEXT + i, wxString(), wxDefaultPosition,
			FromDIP(wxSize(200, -1)), wxST_NO_AUTORESIZE | wxST_ELLIPSIZE_END);
		pGrid->Add(m_apText[i], 0, wxEXPAND | wxALIGN_CENTRE_VERTICAL);
		pGrid->Add(HsNewButton(this, ID_VALUE_FONT + i, "変更..."), 0, wxALIGN_CENTRE_VERTICAL);
		Bind(wxEVT_BUTTON, [this, i](wxCommandEvent&) { SelectFont(m_style.*FONTS[i]); }, ID_VALUE_FONT + i);
	}
	const char* const	apszWidth[]	= { "スペクトルの線の幅", "枠の幅", "目盛り線の幅" };
	for (int i = 0; i < 3; ++i)
	{
		pGrid->Add(HsNewLabel(this, apszWidth[i]), 0, wxALIGN_CENTRE_VERTICAL);
		wxBoxSizer*	pWidth	= new wxBoxSizer(wxHORIZONTAL);
		m_apWidth[i] = new wxTextCtrl(this, ID_LINE_WIDTH + i, wxString(), wxDefaultPosition, FromDIP(wxSize(60, -1)));
		pWidth->Add(m_apWidth[i], 0, wxALIGN_CENTRE_VERTICAL | wxRIGHT, FromDIP(4));
		pWidth->Add(HsNewLabel(this, "pt（0.25～10）"), 0, wxALIGN_CENTRE_VERTICAL);
		pGrid->Add(pWidth, 0, wxALIGN_CENTRE_VERTICAL);
		pGrid->AddSpacer(0);
	}

	wxBoxSizer*	pButtons	= new wxBoxSizer(wxHORIZONTAL);
	pButtons->Add(HsNewDluButton(this, ID_DEFAULT, "既定に戻す", 60));
	pButtons->AddStretchSpacer();
	wxButton*	pOk	= HsNewDluButton(this, wxID_OK, "OK", 50);
	pOk->SetDefault();
	pButtons->Add(pOk, 0, wxRIGHT, FromDIP(8));
	pButtons->Add(HsNewDluButton(this, wxID_CANCEL, "キャンセル", 50));

	wxBoxSizer*	pTop	= new wxBoxSizer(wxVERTICAL);
	pTop->Add(HsNewLabel(this, "図のコピーと SVG の保存だけに効きます。"), 0, wxALL, FromDIP(10));
	pTop->Add(pGrid, 0, wxEXPAND | wxLEFT | wxRIGHT, FromDIP(10));
	pTop->Add(pButtons, 0, wxEXPAND | wxALL, FromDIP(10));
	SetSizerAndFit(pTop);
	CentreOnParent();

	Bind(wxEVT_BUTTON, [this](wxCommandEvent&)
	{
		m_style = SSpectrumPictureStyle();
		ShowFonts();
		ShowWidths();
	}, ID_DEFAULT);
	Bind(wxEVT_BUTTON, &CSpectrumPictureDlg::OnOk, this, wxID_OK);
	ShowFonts();
	ShowWidths();
}

void CSpectrumPictureDlg::ShowFonts()
{
	for (int i = 0; i < 4; ++i)
	{
		m_apText[i]->SetLabelText(FontText(m_style.*FONTS[i]));
	}
}

void CSpectrumPictureDlg::ShowWidths()
{
	for (int i = 0; i < 3; ++i)
	{
		m_apWidth[i]->ChangeValue(wxString::FromCDouble(m_style.*WIDTHS[i]));
	}
}

void CSpectrumPictureDlg::SelectFont(CHsGraphFont& font)
{
	// 書体を指定していなければ、今の書体を選択の画面の初期値にする
	CHsGraphFont	chosen	= font;
	if (chosen.strFace.IsEmpty())
	{
		chosen.strFace = wxSystemSettings::GetFont(wxSYS_DEFAULT_GUI_FONT).GetFaceName().utf8_str().data();
	}
	if (HsUi().AskFont(this, chosen, false))
	{
		font = chosen;
		ShowFonts();
	}
}

void CSpectrumPictureDlg::OnOk(wxCommandEvent& event)
{
	for (int i = 0; i < 3; ++i)
	{
		wxString	str		= m_apWidth[i]->GetValue();
		str.Trim().Trim(false);
		double		dWidth	= 0.0;
		if (!str.ToCDouble(&dWidth) || !(dWidth >= SPECTRUM_LINE_MIN && dWidth <= SPECTRUM_LINE_MAX))
		{
			HsUi().Message(this, U("線の幅は 0.25～10 の数値を入力してください。"), wxICON_EXCLAMATION);
			m_apWidth[i]->SetFocus();
			return;
		}
		m_style.*WIDTHS[i] = dWidth;
	}
	event.Skip();
}
