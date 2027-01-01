//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	MainFrameTextCfg.cpp
//	目的		:	メインウィンドウの、テキストの読込設定を作る処理
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "MainFrame.h"

#include <cstring>

#include <wx/filename.h>
#include <wx/stdpaths.h>

#include "Progress.h"
#include "TextCfgDlg.h"
#include "UiHost.h"
#include "WxText.h"
#include "import/HsImport.h"

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OpenFromUi
// [機能]	画面から選んだ1つのファイルを開く。テキストが読めなければ、読込設定の作成を勧める
// [引数]	strPath	: ファイルのパス
// [戻値]	true:開いた
// [備考]	コマンドライン、一括処理、追加とマージでは使わない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CMainFrame::OpenFromUi(const wxString& strPath)
{
	m_strTextCfg.clear();
	m_bOfferTextCfg = true;
	const bool	bOpened	= OpenFile(strPath);
	m_bOfferTextCfg = false;
	if (bOpened || m_strTextCfg.empty())
	{
		return bOpened;
	}
	const wxString	strTarget	= m_strTextCfg;
	m_strTextCfg.clear();
	return RunTextCfg(strTarget);
}

// 拡張子がテキストで、内容を読めて、区切りテキストのプラグインがあるか
bool CMainFrame::CanMakeTextCfg(const wxString& strPath) const
{
	const wxString	strExt	= wxFileName(strPath).GetExt().Lower();
	if (strExt != "csv" && strExt != "txt" && strExt != "tsv" && strExt != "dat")
	{
		return false;
	}
	CHsTextSample	sample;
	for (int i = 0; i < HsGetImportFormatCount(); ++i)
	{
		if (std::strcmp(HsGetImportFormat(i)->pszId, "MF_TXT") == 0)
		{
			return sample.Load(strPath.utf8_str()) == EHsTextLoad::Ok;
		}
	}
	return false;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OnTextCfg
// [機能]	「CSV の読込設定を作る」のイベント
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::OnTextCfg()
{
	if (IsLocked() || HsIsCopying())
	{
		return;
	}
	const wxString	strPath	= HsUi().AskFile(this, U("読込設定を作るファイル"),
		U("テキスト(*.csv;*.txt;*.tsv;*.dat)|*.csv;*.txt;*.tsv;*.dat|All Files(*.*)|*.*"),
		m_settings.DefaultDir(wxString()), wxString(), false);
	if (!strPath.empty())
	{
		RunTextCfg(strPath);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::RunTextCfg
// [機能]	読込設定を作る画面を開き、保存したらファイルを開く
// [引数]	strPath	: ファイルのパス
// [戻値]	true:開いた
// [備考]	開く前の変更の確認は、「開く」と同じ。開いているファイルも読み直す
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CMainFrame::RunTextCfg(const wxString& strPath)
{
	if (IsLocked() || HsIsCopying())
	{
		return false;
	}
	wxFileName	name(strPath);
	name.MakeAbsolute();
	const wxString	strFull	= name.GetFullPath();
	CHsTextSample		sample;
	const EHsTextLoad	eLoad	= sample.Load(strFull.utf8_str());
	if (eLoad != EHsTextLoad::Ok)
	{
		HsUi().Message(this, wxString::Format(eLoad == EHsTextLoad::Binary ? U("%s\nはテキストではありません。")
			: eLoad == EHsTextLoad::Empty ? U("%s\nは空のファイルです。") : U("%s\nを開けません。"), strFull), wxICON_EXCLAMATION);
		return false;
	}
	CTextCfgDlg	dlg(this, strFull, sample, wxFileName(wxStandardPaths::Get().GetExecutablePath()).GetPath());
	if (HsUi().ShowModal(dlg) != wxID_OK)
	{
		return false;
	}
	return ConfirmSaveChanges() && LoadDataFile(strFull);
}
