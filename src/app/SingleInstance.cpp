//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	SingleInstance.cpp
//	目的		:	単一起動(wxServer/wxClient。WindowsではDDE)
//	作成		:	2026/12/24	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "SingleInstance.h"

#include <wx/ipc.h>
#include <wx/log.h>
#include <wx/snglinst.h>

#include "MainFrame.h"
#include "platform/HsPlatformApp.h"

namespace
{
	constexpr char	TOPIC[]	= "open";	// 接続の話題の名前

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	後の起動からの要求を受け取る接続
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CReceiver : public wxConnection
	{
	public:
		explicit CReceiver(CMainFrame& frame) : m_frame(frame) {}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CReceiver::OnExec
		// [機能]	後の起動から渡されたファイルを開く
		// [引数]	topic	: 接続の話題(使わない)
		//			data	: 先頭1文字の後に、開くファイルのパスが続く文字列
		// [戻値]	常に true
		// [備考]	相手を待たせないように、CallAfter で後で処理する
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		bool OnExec(const wxString& WXUNUSED(topic), const wxString& data) override
		{
			CMainFrame*		pFrame	= &m_frame;
			const wxString	strFile	= data.Mid(1);		// 先頭の1文字は、空の要求を送るためのもの
			pFrame->CallAfter([pFrame, strFile] { pFrame->OpenFromOtherInstance(strFile); });
			return true;
		}

	private:
		CMainFrame&	m_frame;	// 要求を渡すメインウィンドウ
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	後の起動からの接続を受け付けるサーバー
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CServer : public wxServer
	{
	public:
		explicit CServer(CMainFrame& frame) : m_frame(frame) {}

		// 話題が合えば接続を作る
		wxConnectionBase* OnAcceptConnection(const wxString& topic) override
		{
			return topic == TOPIC ? new CReceiver(m_frame) : nullptr;		// 切断で破棄される
		}

	private:
		CMainFrame&	m_frame;	// 要求を渡すメインウィンドウ
	};
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsSingleInstance::CHsSingleInstance
// [機能]	キーから識別名を作り、先の起動を調べる準備をする
// [引数]	strKey	: 同じアプリとみなすキー。大文字と小文字は区別しない
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsSingleInstance::CHsSingleInstance(const wxString& strKey)
{
	// 識別名は長さと文字に制限があるので、ハッシュ値にする(FNV-1a)
	uint64_t					nHash		= 14695981039346656037ULL;
	const wxString				strLower	= strKey.Lower();			// utf8 はこの中を指すので、変数に残す
	const wxScopedCharBuffer	utf8		= strLower.utf8_str();
	for (size_t i = 0; i < utf8.length(); ++i)
	{
		nHash = (nHash ^ static_cast<unsigned char>(utf8[i])) * 1099511628211ULL;
	}
	m_strService	= wxString::Format("MuFTDR2-%016llx", static_cast<unsigned long long>(nHash));
	m_pChecker		= std::make_unique<wxSingleInstanceChecker>(m_strService);
}

CHsSingleInstance::~CHsSingleInstance() = default;

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsSingleInstance::SendToRunning
// [機能]	先の起動があれば、前面に出させて開くファイルを渡す
// [引数]	strFile	: 開くファイルのパス。空でもよい
// [戻値]	true:渡せた、false:先の起動がないか、つながらない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsSingleInstance::SendToRunning(const wxString& strFile)
{
	if (!m_pChecker->IsAnotherRunning())
	{
		return false;
	}
	// 先の起動への接続-----------------------------------------------------------------------------
	const wxLogNull		noLog;		// つながらなければ、そのまま起動する
	wxClient			client;
	const std::unique_ptr<wxConnectionBase>	pConnection(client.MakeConnection("localhost", HsPlatformServiceName(m_strService), TOPIC));
	if (!pConnection)
	{
		return false;
	}
	// 前面に出る許可を与えてから送る---------------------------------------------------------------
	HsPlatformAllowForeground();
	const bool	bSent	= pConnection->Execute("=" + strFile);
	pConnection->Disconnect();
	return bSent;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsSingleInstance::Listen
// [機能]	後の起動からの受け付けを始める
// [引数]	frame	: 開く要求を渡すメインウィンドウ
// [戻値]	なし
// [備考]	サーバーを作れなければ、受け付けない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsSingleInstance::Listen(CMainFrame& frame)
{
	const wxLogNull	noLog;
	m_pServer = std::make_unique<CServer>(frame);
	if (!m_pServer->Create(HsPlatformServiceName(m_strService)))
	{
		m_pServer.reset();
	}
}
