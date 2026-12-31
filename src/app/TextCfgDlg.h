#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	TextCfgDlg.h
//	目的		:	区切りテキストの読込設定(MF_TXT.cfg)を作る画面
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <wx/dialog.h>

#include "import/HsTextCfg.h"

class CHsDlgGrid;
class CHsNumberText;
class wxButton;
class wxCheckBox;
class wxChoice;
class wxRadioButton;
class wxSpinCtrl;
class wxStaticText;
class wxTextCtrl;

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CTextCfgDlgクラスの宣言、読込設定を作る画面
// [備考]	「保存して開く」で保存して wxID_OK で閉じる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CTextCfgDlg : public wxDialog
{
public:
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	画面の部品のID
	//-----------------------------------------------------------------------------------------------------------------
	enum
	{
		ID_PREVIEW	= wxID_HIGHEST + 1100,
		ID_DELIM,
		ID_TAG_LINE,
		ID_DATA_LINE,
		ID_TIME,
		ID_DAY_DELIM,
		ID_PERIOD,
		ID_FREQ,
		ID_UNIT,
		ID_MISSING,
		ID_NAME,
		ID_COLUMNS,
		ID_RESULT,
		ID_SAVE_DATA,
		ID_SAVE_PLUGIN,
		ID_TRY,
	};

	// strExeDir は、プラグインの cfg を探す基準のフォルダー(実行ファイルのフォルダー)
	CTextCfgDlg(wxWindow* pParent, const wxString& strPath, const CHsTextSample& sample, const wxString& strExeDir);

	// 画面の設定
	const HsTextCfg&	GetCfg() const		{ return m_cfg;			}
	// 保存した cfg のパス。保存していなければ空
	const wxString&		GetSaved() const	{ return m_strSaved;	}
	// 保存せずに、実際の読込みで読んで結果を欄に出す。読めれば true
	bool				Try();
	// 保存する。保存できなければ false
	bool				Save();

private:
	void		CreateControls();
	// 推定し直して、画面に反映する
	void		Reguess();
	// 画面の内容を画面の部品に出す
	void		ShowCfg();
	void		ShowPreview();
	void		ShowColumns();
	void		ShowPeriod();
	// 編集中の欄を確定して、画面の周期と名前を cfg に入れる。誤りがあれば知らせて false
	bool		ReadControls();
	void		OnCellChanged(int nRow, int nCol);
	// プラグインのフォルダーの cfg のパス
	wxString	PluginCfgPath() const;

	wxString			m_strPath;				// 対象のファイル
	wxString			m_strExeDir;			// 実行ファイルのフォルダー
	CHsTextSample		m_sample;				// ファイルの先頭の行
	HsTextHint			m_hint;					// 利用者が決めた条件
	HsTextCfg			m_cfg;					// 読込設定
	wxString			m_strSaved;				// 保存した cfg
	// 子ウィンドウはwxが破棄する
	CHsDlgGrid*			m_pPreview		= nullptr;
	CHsDlgGrid*			m_pColumns		= nullptr;
	wxChoice*			m_pDelim		= nullptr;
	wxSpinCtrl*			m_pTagLine		= nullptr;
	wxSpinCtrl*			m_pDataLine		= nullptr;
	wxChoice*			m_pTime			= nullptr;
	wxChoice*			m_pDayDelim		= nullptr;
	wxChoice*			m_pPeriod		= nullptr;
	CHsNumberText*		m_pFreq			= nullptr;
	wxChoice*			m_pUnit			= nullptr;
	wxStaticText*		m_pEstimate		= nullptr;
	wxCheckBox*			m_pMissing		= nullptr;
	wxTextCtrl*			m_pName			= nullptr;
	wxTextCtrl*			m_pResult		= nullptr;
	wxRadioButton*		m_pSaveData		= nullptr;
	wxRadioButton*		m_pSavePlugin	= nullptr;
};
