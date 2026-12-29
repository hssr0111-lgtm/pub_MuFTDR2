//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	test_ui_input.cpp
//	目的		:	利用者と同じ入力での画面の試験。ほかの画面の試験はコマンドを直接送るので、ツールバーのボタン、
//					メニューの項目、ショートカットキーと、コマンドのつながりは確かめられない。ここでは、ツールバーの
//					クリックとキーをWindowsのメッセージとして送り、ツールバーの見た目は描いた画素で確かめる。
//					専用のデスクトップで動かすので、利用者のマウス、キー、画面には触れない。
//					hs_ui_input --png <出力フォルダー> でツールバーの画像を保存する
//	作成		:	2026/12/24	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <algorithm>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include <wx/app.h>
#include <wx/bitmap.h>
#include <wx/dcmemory.h>
#include <wx/evtloop.h>
#include <wx/image.h>
#include <wx/menu.h>
#include <wx/toolbar.h>
#ifdef _WIN32
#include <wx/msw/wrapwin.h>
#endif
#include <commctrl.h>

#include "HsTest.h"
#include "HsTestTmd.h"
#include "HsTestUi.h"
#include "MainFrame.h"
#include "UiHost.h"

namespace fs = std::filesystem;

namespace
{
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	画面の試験で CUiHost の代わりをする
	//			確認には肯定で答え（保存の確認は「いいえ」）、ダイアログはキャンセルにする
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CTestUi : public CUiHost
	{
	public:
		// 出したメッセージを出力する
		void Message(wxWindow*, const wxString& str, long) override		{ std::printf("message: %s\n", static_cast<const char*>(str.utf8_str()));	}
		bool Confirm(wxWindow*, const wxString&) override				{ return true;	}
		bool ConfirmNo(wxWindow*, const wxString&) override				{ return true;	}
		int AskSave(wxWindow*, const wxString&) override				{ return wxNO;	}
		// クリップボードへの出力は行わず、回数を数える
		bool SetClipboard(const wxString&) override						{ ++nClip; return true;	}
		bool SetClipboardPicture(wxWindow*, const CHsGraphPicture&) override	{ ++nClip; return true;	}
		void WarpPointer(wxWindow&, const wxPoint&) override			{}
		// ダイアログは表示せず、回数を数える
		int ShowModal(wxDialog&) override								{ ++nModal; return wxID_CANCEL;	}
		void ShowPopup(wxWindow&, wxMenu&) override						{}

		int		nClip = 0, nModal = 0;	// クリップボードへの出力の回数、ダイアログの回数
	};

	CTestUi		s_ui;		// 画面の代わり
	fs::path	s_dir;		// 試験用の一時フォルダー

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	PumpLoop
	// [機能]	本物と同じイベントループで、たまったメッセージと空き時間の処理をすべて行う
	//			wxYield は入力のメッセージを処理しないので使わない
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void PumpLoop()
	{
		wxGUIEventLoop				loop;
		const wxEventLoopActivator	activate(&loop);
		for (int i = 0; i < 3; ++i)
		{
			while (loop.Pending())
			{
				loop.Dispatch();
			}
			wxTheApp->ProcessPendingEvents();
			loop.ProcessIdle();
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	UpdateBar
	// [機能]	たまった処理を済ませて、ツールバーの状態を更新する
	// [引数]	frame	: メインフレーム
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void UpdateBar(CMainFrame& frame)
	{
		PumpLoop();
		frame.GetToolBar()->UpdateWindowUI(wxUPDATE_UI_FROMIDLE);
		PumpLoop();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	BarHwnd
	// [機能]	ツールバーのウィンドウハンドルを返す
	// [引数]	frame	: メインフレーム
	// [戻値]	ウィンドウハンドル
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	HWND BarHwnd(CMainFrame& frame)
	{
		return static_cast<HWND>(frame.GetToolBar()->GetHandle());
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ToolRect
	// [機能]	ツールバーのボタンの矩形を返す
	// [引数]	frame	: メインフレーム
	//			nId		: コマンドの ID
	// [戻値]	ツールバー内の座標の矩形
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	RECT ToolRect(CMainFrame& frame, int nId)
	{
		RECT	rc	= {};
		::SendMessageW(BarHwnd(frame), TB_GETRECT, static_cast<WPARAM>(nId), reinterpret_cast<LPARAM>(&rc));
		return rc;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Click
	// [機能]	ツールバーのボタンを押して離す
	// [引数]	frame	: メインフレーム
	//			nId		: コマンドの ID
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Click(CMainFrame& frame, int nId)
	{
		UpdateBar(frame);
		// ボタンの中央にマウスのメッセージを送る---------------------------------------------------
		const RECT	rc	= ToolRect(frame, nId);
		HS_CHECK(rc.right > rc.left);
		const LPARAM	lPos	= MAKELPARAM((rc.left + rc.right) / 2, (rc.top + rc.bottom) / 2);
		// 続けて送る。間を空けると、本物のマウスが外にあるので押した状態が取り消される
		::SendMessageW(BarHwnd(frame), WM_LBUTTONDOWN, MK_LBUTTON, lPos);
		::SendMessageW(BarHwnd(frame), WM_LBUTTONUP, 0, lPos);
		UpdateBar(frame);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Press
	// [機能]	フォーカスのあるウィンドウへキーを送る
	//			ショートカットの判定はスレッドのキーの状態を見るので、状態も設定する
	// [引数]	frame	: メインフレーム
	//			nKey	: 仮想キーコード
	//			bCtrl	: true:Ctrl を押した状態
	//			bAlt	: true:Alt を押した状態
	//			bShift	: true:Shift を押した状態
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Press(CMainFrame& frame, int nKey, bool bCtrl, bool bAlt, bool bShift = false)
	{
		UpdateBar(frame);
		// 修飾キーの状態の設定---------------------------------------------------------------------
		BYTE	abOld[256]	= {};
		::GetKeyboardState(abOld);
		BYTE	abKey[256]	= {};
		abKey[VK_CONTROL]	= bCtrl ? 0x80 : 0;
		abKey[VK_MENU]		= bAlt ? 0x80 : 0;
		abKey[VK_SHIFT]		= bShift ? 0x80 : 0;
		::SetKeyboardState(abKey);
		// キーのメッセージを送る。左右の矢印は拡張キー---------------------------------------------
		const bool		bExt	= nKey == VK_LEFT || nKey == VK_RIGHT;
		const LPARAM	lKey	= 1 | (static_cast<LPARAM>(::MapVirtualKeyW(static_cast<UINT>(nKey), MAPVK_VK_TO_VSC)) << 16)
			| (bExt ? 1 << 24 : 0) | (bAlt ? 1 << 29 : 0);
		HWND	hWnd	= ::GetFocus();
		HS_CHECK(hWnd != nullptr);
		::PostMessageW(hWnd, bAlt ? WM_SYSKEYDOWN : WM_KEYDOWN, static_cast<WPARAM>(nKey), lKey);
		PumpLoop();
		::SetKeyboardState(abOld);
		UpdateBar(frame);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CommandEnabled
	// [機能]	コマンドが使えるか（画面の状態から決まる値）を調べる
	// [引数]	frame	: メインフレーム
	//			nId		: コマンドの ID
	// [戻値]	true:使える、false:使えない
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool CommandEnabled(CMainFrame& frame, int nId)
	{
		wxUpdateUIEvent	event(nId);
		frame.GetEventHandler()->ProcessEvent(event);
		return !event.GetSetEnabled() || event.GetEnabled();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ToolEnabled
	// [機能]	ツールバーのボタンが使える表示かを調べる
	// [引数]	frame	: メインフレーム
	//			nId		: コマンドの ID
	// [戻値]	true:使える、false:使えない
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool ToolEnabled(CMainFrame& frame, int nId)
	{
		return ::SendMessageW(BarHwnd(frame), TB_ISBUTTONENABLED, static_cast<WPARAM>(nId), 0) != 0;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ToolChecked
	// [機能]	ツールバーのボタンが選択中かを調べる
	// [引数]	frame	: メインフレーム
	//			nId		: コマンドの ID
	// [戻値]	true:選択中、false:選択していない
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool ToolChecked(CMainFrame& frame, int nId)
	{
		return ::SendMessageW(BarHwnd(frame), TB_ISBUTTONCHECKED, static_cast<WPARAM>(nId), 0) != 0;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	WindowImage
	// [機能]	ウィンドウに描かれた内容を画像にする
	// [引数]	window	: 対象のウィンドウ
	// [戻値]	画像
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxImage WindowImage(wxWindow& window)
	{
		const wxSize	size	= window.GetSize();
		wxBitmap		bitmap(size.x, size.y, 24);
		{
			wxMemoryDC	dc(bitmap);
			::PrintWindow(static_cast<HWND>(window.GetHandle()), static_cast<HDC>(dc.GetHDC()), 0);
		}
		return bitmap.ConvertToImage();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SaveWindow
	// [機能]	ウィンドウの画像を PNG で保存する。出力フォルダーの指定がなければ何もしない
	// [引数]	window	: 対象のウィンドウ
	//			pszName	: ファイル名（拡張子なし）
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void SaveWindow(wxWindow& window, const char* pszName)
	{
		if (!g_strHsTestPng.empty())
		{
			WindowImage(window).SaveFile(g_strHsTestPng + "/" + pszName + ".png", wxBITMAP_TYPE_PNG);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	BarImage
	// [機能]	ツールバーの画像を返す
	// [引数]	frame	: メインフレーム
	// [戻値]	画像
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxImage BarImage(CMainFrame& frame)
	{
		return WindowImage(*frame.GetToolBar());
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ColorPixels
	// [機能]	ボタンの中の、色のはっきりした画素（RGB の最大と最小の差が 120 を超える）の数を数える
	// [引数]	image	: ツールバーの画像
	//			rc		: ボタンの矩形。縁の2画素は除く
	// [戻値]	画素の数
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int ColorPixels(const wxImage& image, const RECT& rc)
	{
		int	nCount	= 0;
		for (int y = std::max<int>(rc.top + 2, 0); y < std::min<int>(rc.bottom - 2, image.GetHeight()); ++y)
		{
			for (int x = std::max<int>(rc.left + 2, 0); x < std::min<int>(rc.right - 2, image.GetWidth()); ++x)
			{
				const int	r = image.GetRed(x, y), g = image.GetGreen(x, y), b = image.GetBlue(x, y);
				nCount += std::max({ r, g, b }) - std::min({ r, g, b }) > 120;
			}
		}
		return nCount;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Darkest
	// [機能]	ボタンの中で最も暗い画素の明るさを返す。使えないボタンは、黒い部分も薄くなる
	// [引数]	image	: ツールバーの画像
	//			rc		: ボタンの矩形。縁の2画素は除く
	// [戻値]	明るさ（RGB の平均、0～255）
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int Darkest(const wxImage& image, const RECT& rc)
	{
		int	nMin	= 255;
		for (int y = std::max<int>(rc.top + 2, 0); y < std::min<int>(rc.bottom - 2, image.GetHeight()); ++y)
		{
			for (int x = std::max<int>(rc.left + 2, 0); x < std::min<int>(rc.right - 2, image.GetWidth()); ++x)
			{
				nMin = std::min(nMin, (image.GetRed(x, y) + image.GetGreen(x, y) + image.GetBlue(x, y)) / 3);
			}
		}
		return nMin;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SaveBar
	// [機能]	ツールバーの画像を保存する
	// [引数]	frame	: メインフレーム
	//			pszName	: ファイル名（拡張子なし）
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void SaveBar(CMainFrame& frame, const char* pszName)
	{
		SaveWindow(*frame.GetToolBar(), pszName);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MakeTmd
	// [機能]	試験用の計測データ（4チャンネル、10000ステップ）を一時フォルダーに作る
	// [引数]	なし
	// [戻値]	作ったファイル（t.tmd）のパス
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString MakeTmd()
	{
		constexpr int					STEPS	= 10000;
		std::vector<HSS_TMD_DATAINFO>	info;
		for (const char* pszTag : { "A", "B", "C", "D" })
		{
			info.push_back(HsTestInfo(pszTag, 0.0f, 1.0f));
			info.back().fMax	= 65535.0f;
			info.back().fFull	= 65535.0f;
		}
		std::vector<uint16_t>	data;
		for (int i = 0; i < STEPS * 4; ++i)
		{
			data.push_back(static_cast<uint16_t>(i / 4 % 1000));
		}
		CHsDataMF	mf;
		HS_CHECK(HsTestLoadU16(mf, s_dir, info, data));
		return wxString((s_dir / "t.tmd").wstring());
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Lines
	// [機能]	読み取り線の位置の一覧を返す
	// [引数]	frame	: メインフレーム
	// [戻値]	位置の一覧
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::vector<int64_t> Lines(CMainFrame& frame)
	{
		std::vector<int64_t>	v;
		for (int64_t i = 0; i < frame.GetDoc().GetLines().GetSize(); ++i)
		{
			v.push_back(frame.GetDoc().GetLines().GetAt(i));
		}
		return v;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestLineJump
	// [機能]	読み取り線を引いて、前後の線へ移れることを確かめる。ボタンとキーの両方、移動先の表示位置の3種類
	// [引数]	frame	: メインフレーム
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestLineJump(CMainFrame& frame)
	{
		CMuFTDRDoc&	doc	= frame.GetDoc();
		Click(frame, ID_VIEW_GRAPH);
		HS_CHECK(frame.GetView() == VIEW_GRAPH);
		HS_CHECK(!ToolEnabled(frame, ID_LINE_PREV) && !ToolEnabled(frame, ID_LINE_NEXT));
		// 読み取り線を3本引く----------------------------------------------------------------------
		for (const int64_t nCenter : { 2000, 5000, 8000 })
		{
			doc.SetRange(nCenter - 500, nCenter + 500);
			Click(frame, ID_LINE_ADD);
		}
		HS_CHECK(Lines(frame) == std::vector<int64_t>({ 2000, 5000, 8000 }));
		HS_CHECK(ToolEnabled(frame, ID_LINE_PREV) && ToolEnabled(frame, ID_LINE_NEXT));
		// 1回目はボタン、2回目はキー（Ctrl+左右の矢印）--------------------------------------------
		for (const bool bKey : { false, true })
		{
			const auto	Jump	= [&](bool bNext)
			{
				bKey ? Press(frame, bNext ? VK_RIGHT : VK_LEFT, true, false) : Click(frame, bNext ? ID_LINE_NEXT : ID_LINE_PREV);
				std::printf("  %s %s -> %lld\n", bKey ? "key" : "tool", bNext ? "next" : "prev", static_cast<long long>(doc.GetStart()));
				return doc.GetStart();
			};
			// 中央に合わせる移動-------------------------------------------------------------------
			doc.SetRange(0, 1000);
			HS_CHECK(Jump(true) == 1500);
			HS_CHECK(Jump(true) == 4500);
			HS_CHECK(Jump(true) == 7500);
			HS_CHECK(Jump(false) == 4500);
			HS_CHECK(Jump(false) == 1500);
			// 左端、右端に合わせる移動-------------------------------------------------------------
			Click(frame, ID_LINE_JUMP_LEFT);
			HS_CHECK(ToolChecked(frame, ID_LINE_JUMP_LEFT) && !ToolChecked(frame, ID_LINE_JUMP_CENTER));
			doc.SetRange(0, 1000);
			HS_CHECK(Jump(true) == 2000);
			Click(frame, ID_LINE_JUMP_RIGHT);
			doc.SetRange(0, 1000);
			HS_CHECK(Jump(true) == 1000);
			HS_CHECK(Jump(true) == 4000);
			Click(frame, ID_LINE_JUMP_CENTER);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestLineJumpRapid
	// [機能]	移動のボタンを素早く続けて押しても、1回ごとに次の線へ移ることを確かめる
	//			2回目、4回目…は、Windows がダブルクリックとして送る
	// [引数]	frame	: メインフレーム
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestLineJumpRapid(CMainFrame& frame)
	{
		CMuFTDRDoc&	doc	= frame.GetDoc();
		Click(frame, ID_VIEW_GRAPH);
		Click(frame, ID_LINE_JUMP_CENTER);
		// 読み取り線を8本引く----------------------------------------------------------------------
		doc.GetLines().RemoveAll();
		for (int i = 0; i < 8; ++i)
		{
			doc.SetRange(1000 * i + 800, 1000 * i + 1200);
			Click(frame, ID_LINE_ADD);
		}
		for (const int nMode : { 0, 1, 2 })		// 0: 間を空ける 1: ダブルクリック 2: ダブルクリックを処理の前にためる
		{
			doc.SetRange(0, 400);
			UpdateBar(frame);
			const RECT		rc		= ToolRect(frame, ID_LINE_NEXT);
			const LPARAM	lPos	= MAKELPARAM((rc.left + rc.right) / 2, (rc.top + rc.bottom) / 2);
			// 8回押す------------------------------------------------------------------------------
			for (int i = 0; i < 8; ++i)
			{
				const UINT	nDown	= nMode > 0 && i % 2 ? WM_LBUTTONDBLCLK : WM_LBUTTONDOWN;
				if (nMode == 2)
				{
					::PostMessageW(BarHwnd(frame), nDown, MK_LBUTTON, lPos);
					::PostMessageW(BarHwnd(frame), WM_LBUTTONUP, 0, lPos);
					continue;
				}
				::SendMessageW(BarHwnd(frame), nDown, MK_LBUTTON, lPos);
				if (nMode == 0)		// 押している間に、画面の更新とマウスの動きがある
				{
					::Sleep(60);
					PumpLoop();
					::SendMessageW(BarHwnd(frame), WM_MOUSEMOVE, MK_LBUTTON, lPos);
				}
				::SendMessageW(BarHwnd(frame), WM_LBUTTONUP, 0, lPos);
				UpdateBar(frame);
				HS_CHECK(doc.GetStart() + 200 == 1000 * (i + 1));
			}
			UpdateBar(frame);
			HS_CHECK(doc.GetStart() + 200 == 8000);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CheckLineWidth
	// [機能]	移動の後も、読み取り線がどれも1画素の幅で描かれていることを確かめる
	// [引数]	frame	: メインフレーム
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void CheckLineWidth(CMainFrame& frame)
	{
		// 高さの 1/3 の行で、線の色の画素の位置を集める--------------------------------------------
		CMuFTDRDoc&		doc		= frame.GetDoc();
		CGraphView&		graph	= frame.GetGraph();
		const uint32_t	dw		= doc.GetCfg().m_dwColorReadLine;
		graph.Update();
		const wxImage	image	= WindowImage(graph);
		const int		y		= image.GetHeight() / 3;
		std::vector<int>	anX, anWant;
		for (int x = 0; x < image.GetWidth(); ++x)
		{
			if (image.GetRed(x, y) == (dw >> 16 & 0xFF) && image.GetGreen(x, y) == (dw >> 8 & 0xFF)
				&& image.GetBlue(x, y) == (dw & 0xFF))
			{
				anX.push_back(x);
			}
		}
		// 表示範囲の読み取り線があるはずの位置-----------------------------------------------------
		for (const int64_t nPos : Lines(frame))
		{
			const int	x	= graph.LineX(nPos);
			if (nPos >= doc.GetStart() && nPos <= doc.GetEnd() && x < image.GetWidth()
				&& (anWant.empty() || anWant.back() != x))
			{
				anWant.push_back(x);
			}
		}
		// 比較-------------------------------------------------------------------------------------
		if (anX != anWant)
		{
			std::printf("  range %lld-%lld: %zu pixels, %zu lines\n", static_cast<long long>(doc.GetStart()),
				static_cast<long long>(doc.GetEnd()), anX.size(), anWant.size());
		}
		HS_CHECK(anX == anWant);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestLineJumpEvery
	// [機能]	どの表示範囲で押し始めても、続けて押せば、その向きのすべての線へ1本ずつ移ることを確かめる
	// [引数]	frame	: メインフレーム
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestLineJumpEvery(CMainFrame& frame)
	{
		CMuFTDRDoc&			doc		= frame.GetDoc();
		CGraphView&			graph	= frame.GetGraph();
		// 読み取り線を引く-------------------------------------------------------------------------
		const std::vector<int64_t>	anLine	= { 300, 700, 701, 1500, 4000, 7000, 8800, 9400, 9900 };
		doc.GetLines().RemoveAll();
		for (const int64_t nPos : anLine)
		{
			HS_CHECK(doc.GetLines().Add(nPos));
		}
		doc.NotifyLines();
		int	nPress	= 0;
		// 移動先の表示位置、表示の幅、開始位置、向きのすべての組み合わせ---------------------------
		for (const int nType : { ID_LINE_JUMP_LEFT, ID_LINE_JUMP_CENTER, ID_LINE_JUMP_RIGHT })
		{
			Click(frame, nType);
			for (const int64_t nWidth : { 500, 3000, 7000, 9999 })
			{
				for (int64_t nStart = 0; nStart + nWidth <= doc.GetLast(); nStart += 1300)
				{
					for (const bool bNext : { true, false })
					{
						doc.SetRange(5, 6);				// 前の回の線を忘れさせる
						doc.SetRange(nStart, nStart + nWidth);
						HS_CHECK(graph.GetJumpedLine() < 0);
						// 直前に移った線の番号
						int64_t	nLast	= -1;
						for (size_t i = 0; i <= anLine.size(); ++i)
						{
							Menu(frame, bNext ? ID_LINE_NEXT : ID_LINE_PREV);
							++nPress;
							const int64_t	nNow	= graph.GetJumpedLine();
							if (nNow < 0)				// 押した位置から先に、線が1本もない
							{
								break;
							}
							if (nLast >= 0 && nNow == nLast)	// 端の線まで来た
							{
								HS_CHECK(nNow == (bNext ? static_cast<int64_t>(anLine.size()) - 1 : 0));
								break;
							}
							HS_CHECK(nLast < 0 || nNow == nLast + (bNext ? 1 : -1));
							const int64_t	nPos	= doc.GetLines().GetAt(nNow);
							HS_CHECK(nPos >= doc.GetStart() && nPos <= doc.GetEnd() && doc.GetEnd() - doc.GetStart() == nWidth);
							nLast = nNow;
						}
					}
				}
			}
		}
		std::printf("  %d presses\n", nPress);
		// 移った線を消すと、表示の位置から探し直す=================================================
		Click(frame, ID_LINE_JUMP_CENTER);
		doc.SetRange(8000, doc.GetLast());
		Click(frame, ID_LINE_NEXT);
		Click(frame, ID_LINE_NEXT);
		HS_CHECK(graph.GetJumpedLine() == 8);
		SaveWindow(graph, "jump");
		// 移動の後の線の幅-------------------------------------------------------------------------
		for (const int nType : { ID_LINE_JUMP_LEFT, ID_LINE_JUMP_CENTER, ID_LINE_JUMP_RIGHT })
		{
			Click(frame, nType);
			doc.SetRange(1000, 4000);
			CheckLineWidth(frame);
			for (const int nId : { ID_LINE_NEXT, ID_LINE_NEXT, ID_LINE_NEXT, ID_LINE_PREV, ID_LINE_PREV })
			{
				Click(frame, nId);
				CheckLineWidth(frame);
			}
		}
		// 移った線の削除---------------------------------------------------------------------------
		Click(frame, ID_LINE_JUMP_CENTER);
		doc.SetRange(8000, doc.GetLast());
		Click(frame, ID_LINE_NEXT);
		Click(frame, ID_LINE_NEXT);
		doc.GetLines().RemoveAt(8);
		doc.NotifyLines();
		HS_CHECK(graph.GetJumpedLine() < 0);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestLineJumpEdge
	// [機能]	移動では表示の幅を変えないので、全域表示では動かず、データの端では端で止まることを確かめる（旧版と同じ）
	// [引数]	frame	: メインフレーム
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestLineJumpEdge(CMainFrame& frame)
	{
		CMuFTDRDoc&	doc	= frame.GetDoc();
		doc.GetLines().RemoveAll();
		for (const int64_t nPos : { 2000, 5000, 8000 })
		{
			HS_CHECK(doc.GetLines().Add(nPos));
		}
		doc.NotifyLines();
		for (const int nView : { ID_VIEW_GRAPH, ID_VIEW_GRAPH_DUAL })
		{
			Click(frame, nView);
			Click(frame, ID_LINE_JUMP_CENTER);
			Click(frame, ID_VIEW_ALL);
			// 全域表示では動かない-----------------------------------------------------------------
			for (const int nId : { ID_LINE_NEXT, ID_LINE_PREV })
			{
				Click(frame, nId);
				HS_CHECK(doc.GetStart() == 0 && doc.GetEnd() == doc.GetLast());
			}
			// データの端で止まる-------------------------------------------------------------------
			doc.SetRange(1000, 9000);
			Click(frame, ID_LINE_NEXT);
			HS_CHECK(doc.GetEnd() == doc.GetLast() && doc.GetEnd() - doc.GetStart() == 8000);
			doc.SetRange(4000, 5000);
			Click(frame, ID_LINE_NEXT);
			HS_CHECK(doc.GetStart() == 4500 && doc.GetEnd() == 5500);
		}
		Click(frame, ID_VIEW_GRAPH);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestDisabledLook
	// [機能]	使えないボタンは、選択中のものも含めて灰色になることを確かめる
	// [引数]	frame	: メインフレーム
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestDisabledLook(CMainFrame& frame)
	{
		static const int	anJump[]	= { ID_LINE_JUMP_LEFT, ID_LINE_JUMP_CENTER, ID_LINE_JUMP_RIGHT };
		for (const int nActive : anJump)
		{
			// グラフの画面では、色が付いて使える---------------------------------------------------
			Click(frame, ID_VIEW_GRAPH);
			Click(frame, nActive);
			const wxImage	graph	= BarImage(frame);
			SaveBar(frame, "graph");
			for (const int nId : anJump)
			{
				HS_CHECK(ToolEnabled(frame, nId) && ToolChecked(frame, nId) == (nId == nActive));
				HS_CHECK(ColorPixels(graph, ToolRect(frame, nId)) > 10);
			}
			// 情報の画面では、灰色になる-----------------------------------------------------------
			Click(frame, ID_VIEW_INFO);
			HS_CHECK(frame.GetView() == VIEW_INFO);
			const wxImage	info	= BarImage(frame);
			SaveBar(frame, "info");
			for (const int nId : anJump)
			{
				std::printf("  active %d, tool %d: enabled %d checked %d color %d\n", nActive - anJump[0], nId - anJump[0],
					ToolEnabled(frame, nId), ToolChecked(frame, nId), ColorPixels(info, ToolRect(frame, nId)));
				HS_CHECK(!ToolEnabled(frame, nId) && ColorPixels(info, ToolRect(frame, nId)) == 0);
			}
			// 戻ると元の選択に戻る
			Click(frame, ID_VIEW_GRAPH);
			HS_CHECK(ToolChecked(frame, nActive));
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CollectAccel
	// [機能]	ショートカットキーのあるメニューの項目を、下の階層まで集める
	// [引数]	menu	: 調べるメニュー
	//			items	: 集めた項目
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void CollectAccel(const wxMenu& menu, std::vector<wxMenuItem*>& items)
	{
		for (wxMenuItem* pItem : menu.GetMenuItems())
		{
			if (pItem->IsSubMenu())
			{
				CollectAccel(*pItem->GetSubMenu(), items);
			}
			else if (!pItem->IsSeparator() && std::unique_ptr<wxAcceleratorEntry>(pItem->GetAccel()))
			{
				items.push_back(pItem);
			}
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestAllCommands
	// [機能]	すべてのボタンとショートカットキーが、画面ごとに正しいコマンドにつながることを確かめる
	//			コマンドは実行せずに記録する
	// [引数]	frame	: メインフレーム
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestAllCommands(CMainFrame& frame)
	{
		static const struct { int nId; EViewType eView; const char* pszName; }	aView[]	=
		{
			{ ID_VIEW_INFO, VIEW_INFO, "view_info" }, { ID_VIEW_GRAPH, VIEW_GRAPH, "view_graph" },
			{ ID_VIEW_RESULT, VIEW_RESULT, "view_result" }, { ID_VIEW_GRAPH_DUAL, VIEW_GRAPH_DUAL, "view_dual" },
			{ ID_VIEW_GRAPH_EXT, VIEW_GRAPH_EXT, "view_ext" }, { ID_VIEW_GRAPH_LINE_EXT, VIEW_GRAPH_LINE_EXT, "view_line_ext" },
		};
		// 画面ごとの確認===========================================================================
		for (const auto& view : aView)
		{
			Click(frame, view.nId);
			HS_CHECK(frame.GetView() == view.eView);
			UpdateBar(frame);
			SaveBar(frame, view.pszName);
			// 送られたコマンドの記録を始める-------------------------------------------------------
			const wxImage		image	= BarImage(frame);
			std::vector<int>	anGot;
			const auto			Record	= [&anGot](wxCommandEvent& event) { anGot.push_back(event.GetId());	};
			frame.Bind(wxEVT_MENU, Record);

			// ツールバーの全部のボタン-------------------------------------------------------------
			int			nOn = 0, nOff = 0, nKey = 0;
			wxToolBar*	pBar	= frame.GetToolBar();
			for (size_t i = 0; i < pBar->GetToolsCount(); ++i)
			{
				const wxToolBarToolBase*	pTool	= pBar->GetToolByPos(static_cast<int>(i));
				if (pTool->IsSeparator())
				{
					continue;
				}
				const int	nId			= pTool->GetId();
				const bool	bEnabled	= CommandEnabled(frame, nId);
				const int	nColor		= ColorPixels(image, ToolRect(frame, nId));
				const int	nDark		= Darkest(image, ToolRect(frame, nId));
				anGot.clear();
				Click(frame, nId);
				// 使えるボタンは黒い部分があり、押すとコマンドが1回出る。使えないボタンは色がなく薄い
				const bool	bOk	= ToolEnabled(frame, nId) == bEnabled && (bEnabled ? nDark < 130 : nColor == 0 && nDark >= 130)
					&& anGot == (bEnabled ? std::vector<int>({ nId }) : std::vector<int>());
				if (!bOk)
				{
					std::printf("  %s: tool %d enabled %d color %d dark %d events %zu\n", view.pszName, nId, bEnabled, nColor, nDark, anGot.size());
				}
				HS_CHECK(bOk);
				++(bEnabled ? nOn : nOff);
			}

			// ショートカットキーのある項目を集める-------------------------------------------------
			std::vector<wxMenuItem*>	items;
			for (size_t i = 0; i < frame.GetMenuBar()->GetMenuCount(); ++i)
			{
				CollectAccel(*frame.GetMenuBar()->GetMenu(i), items);
			}
			// キーを送る---------------------------------------------------------------------------
			for (const wxMenuItem* pItem : items)
			{
				const std::unique_ptr<wxAcceleratorEntry>	pAcc(pItem->GetAccel());
				const int	nWx		= pAcc->GetKeyCode();
				// wxWidgets のキーコードから仮想キーコードへ
				const int	nVk		= nWx == WXK_LEFT ? VK_LEFT : nWx == WXK_RIGHT ? VK_RIGHT
					: nWx >= WXK_F1 && nWx <= WXK_F12 ? VK_F1 + nWx - WXK_F1 : nWx < 128 ? nWx : 0;
				const int	nFlags	= pAcc->GetFlags();
				const bool	bEnabled	= CommandEnabled(frame, pItem->GetId());
				anGot.clear();
				HS_CHECK(nVk != 0);
				Press(frame, nVk, (nFlags & wxACCEL_CTRL) != 0, (nFlags & wxACCEL_ALT) != 0, (nFlags & wxACCEL_SHIFT) != 0);
				const bool	bOk	= anGot == (bEnabled ? std::vector<int>({ pItem->GetId() }) : std::vector<int>());
				if (!bOk)
				{
					std::printf("  %s: key '%s' enabled %d events %zu first %d (item %d)\n", view.pszName,
						static_cast<const char*>(pItem->GetItemLabel().utf8_str()), bEnabled, anGot.size(),
						anGot.empty() ? 0 : anGot[0], pItem->GetId());
				}
				HS_CHECK(bOk);
				++nKey;
			}
			std::printf("  %s: %d tools on, %d off, %d keys\n", view.pszName, nOn, nOff, nKey);
			HS_CHECK(nOn > 5 && nKey > 10);
			frame.Unbind(wxEVT_MENU, Record);
			UpdateBar(frame);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	RunTests
	// [機能]	一時フォルダーとメインフレームを作り、全部の試験を順に実行して、後で消す
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void RunTests()
	{
		s_dir = fs::temp_directory_path() / ("hs_ui_input_" + std::to_string(::GetCurrentProcessId()));
		fs::create_directories(s_dir);
		CMainFrame*	pFrame	= new CMainFrame(wxString((s_dir / "a.ini").wstring()));
		pFrame->SetSize(0, 0, 1250, 850);
		pFrame->Show();
		pFrame->Raise();
		pFrame->SetFocus();
		PumpLoop();
		HS_CHECK(pFrame->OpenFile(MakeTmd()));
		PumpLoop();
		std::printf("-- LineJump\n");
		TestLineJump(*pFrame);
		std::printf("-- LineJumpRapid\n");
		TestLineJumpRapid(*pFrame);
		std::printf("-- LineJumpEvery\n");
		TestLineJumpEvery(*pFrame);
		std::printf("-- LineJumpEdge\n");
		TestLineJumpEdge(*pFrame);
		std::printf("-- DisabledLook\n");
		TestDisabledLook(*pFrame);
		std::printf("-- AllCommands\n");
		TestAllCommands(*pFrame);
		pFrame->Destroy();
		PumpLoop();
		std::error_code	ec;
		fs::remove_all(s_dir, ec);
	}
}

// 試験用のアプリケーションを登録する(HsTestUi.h)
wxIMPLEMENT_APP_NO_MAIN(CHsTestApp);

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	main
// [機能]	wxWidgets を初期化し、画面の代わりを設定して試験を実行する
// [引数]	argc	: 引数の数
//			argv	: 引数。--png <フォルダー> でツールバーの画像を保存する
// [戻値]	0:全部成功、1:失敗あり、または初期化の失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int main(int argc, char** argv)
{
	return HsTestGuiMain(argc, argv, s_ui, RunTests, true);
}
