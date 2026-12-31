#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	SpectrumPictureDlg.h
//	目的		:	スペクトルの図の設定(コピーと SVG の書式)の画面
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <wx/dialog.h>

#include "AppSettings.h"

class wxStaticText;
class wxTextCtrl;

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CSpectrumPictureDlgクラスの宣言、フォントと線の幅を指定する画面
// [備考]	OK で閉じたら GetStyle で受け取る
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CSpectrumPictureDlg : public wxDialog
{
public:
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	画面の部品のID
	//-----------------------------------------------------------------------------------------------------------------
	enum
	{
		ID_VALUE_TEXT	= wxID_HIGHEST + 1100,
		ID_LABEL_TEXT,
		ID_LEGEND_TEXT,
		ID_CAPTION_TEXT,
		ID_VALUE_FONT,
		ID_LABEL_FONT,
		ID_LEGEND_FONT,
		ID_CAPTION_FONT,
		ID_LINE_WIDTH,
		ID_FRAME_WIDTH,
		ID_GRID_WIDTH,
		ID_DEFAULT,
	};

	CSpectrumPictureDlg(wxWindow* pParent, const SSpectrumPictureStyle& style);

	const SSpectrumPictureStyle&	GetStyle() const	{ return m_style;	}

private:
	void		ShowFonts();					// フォントの文字を入れる
	void		ShowWidths();					// 線の幅を欄に入れる
	void		SelectFont(CHsGraphFont& font);	// フォントを選ぶ
	void		OnOk(wxCommandEvent& event);

	SSpectrumPictureStyle	m_style;

	// 子ウィンドウはwxが破棄する
	wxStaticText*	m_apText[4]		= {};	// 軸の数値、項目名、凡例、条件の順
	wxTextCtrl*		m_apWidth[3]	= {};	// 線、枠、目盛りの順
};
