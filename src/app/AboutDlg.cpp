//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	AboutDlg.cpp
//	目的		:	旧版の「バージョン情報」と「プラグイン情報」の画面
//	作成		:	2026/12/24	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "AboutDlg.h"

#include <wx/button.h>
#include <wx/filename.h>
#include <wx/listbox.h>
#include <wx/panel.h>
#include <wx/settings.h>
#include <wx/sizer.h>
#include <wx/statline.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>
#include <wx/utils.h>
#include <wx/version.h>

#include "Dialogs.h"
#include "WxText.h"
#include "import/HsImport.h"
#include "platform/HsPlatformApp.h"

namespace
{
	constexpr char	APP_VERSION[]	= "0.3.0";		// MuFTDR2.rc の VERSIONINFO と合わせる

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	KiloBytes
	// [機能]	バイト数を「～ KB」の文字列にする
	// [引数]	nBytes	: バイト数
	// [戻値]	1024で割って端数を切り捨てた値に KB を付けた文字列
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString KiloBytes(uint64_t nBytes)
	{
		return wxString::Format("%llu KB", static_cast<unsigned long long>(nBytes / 1024));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	NewLogo
	// [機能]	青地に黄色のロゴのパネルを作る
	// [引数]	pParent	: 親のウィンドウ
	// [戻値]	作ったパネル。親が破棄する
	// [備考]	色は旧版の固定の色
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxWindow* NewLogo(wxWindow* pParent)
	{
		wxPanel*	pPanel	= new wxPanel(pParent);
		pPanel->SetBackgroundColour(wxColour(0, 0, 255));
		wxBoxSizer*	pSizer	= new wxBoxSizer(wxVERTICAL);
		// ロゴの1行を加える(文字の大きさはポイント、nAlign は横の寄せ方)
		const auto	Add		= [pPanel, pSizer](const wxString& str, int nPoint, bool bBold, bool bItalic, int nAlign)
		{
			wxStaticText*	pText	= new wxStaticText(pPanel, wxID_ANY, str);
			wxFontInfo		info(nPoint);
			info.FaceName("Times New Roman").Bold(bBold).Italic(bItalic);
			pText->SetFont(wxFont(info));
			pText->SetForegroundColour(wxColour(255, 255, 0));
			pSizer->Add(pText, 0, nAlign | wxLEFT | wxRIGHT, pPanel->FromDIP(6));
		};
		// アプリ名、版、著作権の行=================================================================
		Add("Trangent Data Reader", 24, true, true, wxALIGN_CENTRE_HORIZONTAL);
		Add(wxString("Version ") + APP_VERSION, 18, true, true, wxALIGN_RIGHT);
		Add("Multi Format Trangent Data Reader", 11, false, false, wxALIGN_CENTRE_HORIZONTAL);
		Add("Copyright 2000-2014,2026", 13, true, false, wxALIGN_LEFT);
		Add("Hiroaki Watanabe", 12, true, true, wxALIGN_RIGHT);
		pPanel->SetSizer(pSizer);
		return pPanel;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CAboutDlg::CAboutDlg
// [機能]	「バージョン情報」の画面を作る。ロゴと、実行している環境の情報を表示する
// [引数]	pParent	: 親のウィンドウ
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CAboutDlg::CAboutDlg(wxWindow* pParent)
	: wxDialog(pParent, wxID_ANY, U("バージョン情報"))
{
	// ロゴと区切り線===============================================================================
	HsInitDialog(*this);
	wxBoxSizer*	pBody	= new wxBoxSizer(wxVERTICAL);
	pBody->Add(NewLogo(this), 0, wxEXPAND);
	pBody->Add(new wxStaticLine(this), 0, wxEXPAND | wxTOP | wxBOTTOM, FromDIP(6));

	// 環境の情報の表===============================================================================
	wxFlexGridSizer*	pGrid	= new wxFlexGridSizer(2, FromDIP(wxSize(16, 2)));
	// 項目名と値の1行を加える
	const auto			Row		= [this, pGrid](const wxString& strName, const wxString& strValue)
	{
		pGrid->Add(new wxStaticText(this, wxID_ANY, strName));
		pGrid->Add(new wxStaticText(this, wxID_ANY, strValue));
	};
	Row("CPU", HsPlatformCpuName());
	// 画面とメモリ---------------------------------------------------------------------------------
	const wxSize	screen	= wxGetDisplaySize();
	Row(U("ディスプレイ:"), wxString::Format("%d x %d pixels  %d Bit", screen.x, screen.y, wxDisplayDepth()));
	const SHsMemoryInfo	memory	= HsPlatformMemoryInfo();
	Row(U("物理メモリ:"), KiloBytes(memory.nPhysTotal) + U(" 中 ") + KiloBytes(memory.nPhysFree) + U(" 使用可能"));
	Row(U("仮想メモリ:"), KiloBytes(memory.nPageUsed) + U(" 使用中"));
	// ディスクの空き容量と wxWidgets の版----------------------------------------------------------
	// 旧版と同じく、現在のドライブ
	const wxString	strDir	= wxGetCwd();
	wxDiskspaceSize_t	nFree	= 0;
	wxString		strDisk;
	if (wxGetDiskSpace(strDir, nullptr, &nFree))
	{
		strDisk = KiloBytes(static_cast<uint64_t>(nFree.GetValue())) + U(" (ﾄﾞﾗｲﾌﾞ") + wxFileName(strDir).GetVolume()
			+ U(":)使用可能");
	}
	Row(U("空ディスク容量:"), strDisk);
	Row("wxWidgets:", wxString::Format("%d.%d.%d", wxMAJOR_VERSION, wxMINOR_VERSION, wxRELEASE_NUMBER));
	pBody->Add(pGrid);

	// 戻るボタン。Esc でも閉じる===================================================================
	wxButton*	pBack	= HsNewButton(this, wxID_OK, "戻る");
	pBack->SetDefault();
	SetEscapeId(wxID_OK);
	wxBoxSizer*	pButtons	= new wxBoxSizer(wxHORIZONTAL);
	pButtons->AddSpacer(FromDIP(16));
	pButtons->Add(pBack);
	HsFinishDialog(*this, pBody, pButtons);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CPluginInfoDlg::CPluginInfoDlg
// [機能]	「プラグイン情報」の画面を作る
// [引数]	pParent	: 親のウィンドウ
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CPluginInfoDlg::CPluginInfoDlg(wxWindow* pParent)
	: wxDialog(pParent, wxID_ANY, U("プラグイン情報"))
{
	HsInitDialog(*this);
	// 取込みの形式の一覧===========================================================================
	wxArrayString	astrId;
	for (int i = 0; i < HsGetImportFormatCount(); ++i)
	{
		astrId.Add(wxString::FromUTF8(HsGetImportFormat(i)->pszId));
	}
	// 一覧、説明の欄、終了ボタン-------------------------------------------------------------------
	m_pList = new wxListBox(this, ID_LIST, wxDefaultPosition, FromDIP(wxSize(120, 180)), astrId);
	m_pInfo = new wxTextCtrl(this, ID_INFO, wxString(), wxDefaultPosition, FromDIP(wxSize(280, 150)),
		wxTE_MULTILINE | wxTE_READONLY | wxTE_DONTWRAP);
	wxButton*	pClose	= HsNewButton(this, wxID_OK, "終了");
	pClose->SetDefault();
	SetEscapeId(wxID_OK);

	// 配置と、一覧の選択のイベントの登録===========================================================
	wxBoxSizer*	pRight	= new wxBoxSizer(wxVERTICAL);
	pRight->Add(m_pInfo, 1, wxEXPAND);
	pRight->Add(pClose, 0, wxALIGN_RIGHT | wxTOP, FromDIP(6));
	wxBoxSizer*	pBody	= new wxBoxSizer(wxHORIZONTAL);
	pBody->Add(m_pList, 0, wxEXPAND);
	pBody->Add(pRight, 1, wxEXPAND | wxLEFT, FromDIP(8));
	HsFinishDialog(*this, pBody, new wxBoxSizer(wxHORIZONTAL));
	m_pList->Bind(wxEVT_LISTBOX, [this](wxCommandEvent&) { ShowInfo(); });
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CPluginInfoDlg::ShowInfo
// [機能]	一覧で選んでいる取込みの形式の名称、ファイルタイプ、拡張子、版を表示する
// [引数]	なし
// [戻値]	なし
// [備考]	選択がなければ、表示を空にする
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CPluginInfoDlg::ShowInfo()
{
	const HsImportPlugin*	pFormat	= HsGetImportFormat(m_pList->GetSelection());
	wxString				str;
	if (pFormat)
	{
		str = wxString::FromUTF8(pFormat->pszId) + "\n"
			+ U("名称：") + wxString::FromUTF8(pFormat->pszName) + "\n"
			+ U("ファイルタイプ：") + U(pFormat->nText != 0 ? "テキスト" : "バイナリ") + "\n"
			+ U("拡張子：") + wxString::FromUTF8(pFormat->pszWild) + "\n"
			+ U("バージョン：") + wxString::FromUTF8(pFormat->pszVersion) + "\n";
	}
	m_pInfo->ChangeValue(str);
}
