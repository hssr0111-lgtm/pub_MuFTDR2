//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	MainApp.cpp
//	目的		:	アプリケーションの入口
//	作成		:	2026/12/22	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <memory>

#include <wx/app.h>
#include <wx/datetime.h>
#include <wx/ffile.h>
#include <wx/filename.h>
#include <wx/stdpaths.h>

#include "ImportPlugins.h"
#include "MainFrame.h"
#include "SingleInstance.h"

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CMainAppクラス、wxのアプリケーション。引数の解析、単一起動の判定、ログ、メインウィンドウの生成
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CMainApp : public wxApp
{
public:
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CMainApp::OnInit
	// [機能]	起動時の処理。単一起動で先の起動にファイルを渡せたら終了し、そうでなければメインウィンドウを出す
	// [引数]	なし
	// [戻値]	true:起動を続ける、false:先の起動に渡したので終了する
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool OnInit() override
	// 引数と設定-----------------------------------------------------------------------------------
	{
		ParseArguments();		// 旧版と同じく、余分な引数と知らないスイッチは無視する(wxの解析はエラーで終了する)
		const wxString	strExe	= wxStandardPaths::Get().GetExecutablePath();
		// 単一起動は、EXEと -ini の指定が同じ起動どうし
		const wxString	strKey	= strExe + "|" + m_strIni;
		if (m_strIni.empty())		// <EXEのフォルダー>\<EXE名>.ini
		{
			wxFileName	name(strExe);
			name.SetExt("ini");
			m_strIni = name.GetFullPath();
		}
		const CAppSettings	settings(m_strIni);
		// 単一起動---------------------------------------------------------------------------------
		m_pSingle = std::make_unique<CHsSingleInstance>(strKey);
		if (settings.m_bSingle)
		{
			wxString	strSend	= m_strFile;
			if (!strSend.empty())		// 先の起動は、現在のフォルダーが違うことがある
			{
				wxFileName	name(strSend);
				name.MakeAbsolute();
				strSend = name.GetFullPath();
			}
			if (m_pSingle->SendToRunning(strSend))
			{
				m_pSingle.reset();
				return false;
			}
		}
		// ログの開始-------------------------------------------------------------------------------
		if (settings.m_bDebug)		// 旧版と同じく <EXEのフォルダー>\<EXE名>.log に追記する
		{
			wxFileName	name(strExe);
			name.SetExt("log");
			m_strLog = name.GetFullPath();
			WriteLog("Start MuFTDR2\n");
		}
		// 取込みのプラグインの読込み。画面が形式の一覧を使う前に行う-------------------------------
		wxArrayString	astrError;
		const int		nPlugins	= HsLoadImportPlugins(wxFileName(strExe).GetPathWithSep() + "plugins", astrError);
		if (!m_strLog.empty())
		{
			WriteLog(wxString::Format("Plugins: %d\n", nPlugins));
			for (const wxString& strError : astrError)
			{
				WriteLog("Plugin error: " + strError + "\n");
			}
		}
		// ウィンドウの表示-------------------------------------------------------------------------
		CMainFrame*	pFrame	= new CMainFrame(m_strIni);	// 破棄はwxが行う
		pFrame->Show();
		m_pSingle->Listen(*pFrame);		// 単一起動を切った起動も、後の起動からは受け付ける(旧版)
		// 指定のファイルは、ウィンドウを表示し終えてから開く
		if (!m_strFile.empty())
		{
			const wxString	strFile	= m_strFile;
			pFrame->CallAfter([pFrame, strFile] { pFrame->OpenFile(strFile); });
		}
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CMainApp::OnExit
	// [機能]	終了時の処理。単一起動の受け付けをやめ、ログに終了を書く
	// [引数]	なし
	// [戻値]	wxApp::OnExit の戻値
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int OnExit() override
	{
		m_pSingle.reset();
		if (!m_strLog.empty())
		{
			WriteLog("End MuFTDR2\n\n");
		}
		return wxApp::OnExit();
	}

private:
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CMainApp::WriteLog
	// [機能]	ログファイルに、日時を付けて1件追記する。開けなければ何もしない
	// [引数]	strText	: 書き込む文字列(改行を含める)
	// [戻値]	なし
	// [備考]	ファイルには UTF-8 で書く
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void WriteLog(const wxString& strText)
	{
		wxFFile	file(m_strLog, "a");
		if (file.IsOpened())
		{
			file.Write(wxDateTime::Now().Format("%Y/%m/%d-%H:%M:%S\t") + strText);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CMainApp::ParseArguments
	// [機能]	起動引数を解析し、m_strIni と m_strFile を設定する
	//			開くファイルを1つと、設定ファイルの場所(-ini=パス)を受け付ける
	// [引数]	なし
	// [戻値]	なし
	// [備考]	-ini は「-ini パス」「-ini=パス」「-ini:パス」の形。相対パスは絶対パスにする
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void ParseArguments()
	{
		const wxArrayString	astrArg	= argv.GetArguments();
		for (size_t i = 1; i < astrArg.size(); ++i)
		{
			const wxString&	strArg	= astrArg[i];
			wxString		strIni;
			// 「-ini パス」の形は、次の引数をパスとして読み飛ばす
			if (strArg == "-ini" && i + 1 < astrArg.size())
			{
				strIni = astrArg[++i];
			}
			if (!strIni.empty() || strArg.StartsWith("-ini=", &strIni) || strArg.StartsWith("-ini:", &strIni))
			{
				if (!strIni.empty())
				{
					wxFileName	name(strIni);
					name.MakeAbsolute();
					m_strIni = name.GetFullPath();
				}
			}
			else if (m_strFile.empty() && !strArg.empty() && !IsSwitch(strArg))
			{
				m_strFile = strArg;
			}
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CMainApp::IsSwitch
	// [機能]	スイッチの指定か調べる
	// [引数]	strArg	: 引数(空でないこと)
	// [戻値]	true:「-」で始まる(Windowsは「/」も)、false:それ以外
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	static bool IsSwitch(const wxString& strArg)
	{
#ifdef __WXMSW__
		if (strArg[0] == '/')
		{
			return true;
		}
#endif
		return strArg[0] == '-';
	}

	wxString	m_strFile;						// 起動時に開くファイル。なければ空
	wxString	m_strIni;						// 設定ファイル(INI)のパス
	wxString	m_strLog;						// 記録しないときは空
	std::unique_ptr<CHsSingleInstance>	m_pSingle;	// 単一起動の管理
};

wxIMPLEMENT_APP(CMainApp);
