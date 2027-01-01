#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	HsTestUi.h
//	目的		:	画面の試験で共用する、起動の手順とメインウィンドウの操作
//	作成		:	2026/12/25	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include <wx/app.h>
#include <wx/bitmap.h>
#include <wx/checkbox.h>
#include <wx/button.h>
#include <wx/dcmemory.h>
#include <wx/image.h>
#include <wx/log.h>
#include <wx/radiobut.h>
#include <wx/stattext.h>
#ifdef _WIN32
#include <wx/msw/wrapwin.h>
#endif

#include "HsTest.h"
#include "HsTestGui.h"
#ifndef _WIN32
#include "HsTestLinux.h"
#endif
#include "MainFrame.h"
#include "UiHost.h"
#include "WxText.h"
#include "platform/HsPlatformGraph.h"

// 画像を保存するときにウィンドウを置く位置。Windows は利用者の画面の外、Linux は仮想の画面の中
#ifdef _WIN32
inline const wxPoint	HS_TEST_SHOW_POS(-30000, -30000);
#else
inline const wxPoint	HS_TEST_SHOW_POS(0, 0);
#endif

// 画像の保存先。空なら保存しない
inline wxString	g_strHsTestPng;

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	Menu
// [機能]	メニューのコマンドをメインウィンドウへ送る
// [引数]	frame	: メインウィンドウ
//			nId		: コマンドの ID
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
inline void Menu(CMainFrame& frame, int nId)
{
	wxCommandEvent	event(wxEVT_MENU, nId);
	event.SetEventObject(&frame);
	frame.GetEventHandler()->ProcessEvent(event);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	Enabled
// [機能]	コマンドが使える状態かを、更新イベントで調べる
// [引数]	frame	: メインウィンドウ
//			nId		: コマンドの ID
// [戻値]	true:使える(指定がない場合を含む)、false:使えない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
inline bool Enabled(CMainFrame& frame, int nId)
{
	wxUpdateUIEvent	event(nId);
	frame.GetEventHandler()->ProcessEvent(event);
	return !event.GetSetEnabled() || event.GetEnabled();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	Checked
// [機能]	コマンドに印が付いているかを、更新イベントで調べる
// [引数]	frame	: メインウィンドウ
//			nId		: コマンドの ID
// [戻値]	true:印あり、false:印なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
inline bool Checked(CMainFrame& frame, int nId)
{
	wxUpdateUIEvent	event(nId);
	frame.GetEventHandler()->ProcessEvent(event);
	return event.GetSetChecked() && event.GetChecked();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	Pump
// [機能]	保留中のイベントを処理する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
inline void Pump()
{
	wxTheApp->ProcessPendingEvents();
	wxYield();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	ToWx
// [機能]	パスを wxString にする
// [引数]	path	: パス
// [戻値]	変換した文字列
// [備考]	CHsString の変換は WxText.h にある
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
inline wxString ToWx(const std::filesystem::path& path)
{
	return wxString(path.wstring());
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	ToPath
// [機能]	wxString をパスにする
// [引数]	str	: ファイル名
// [戻値]	パス
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
inline std::filesystem::path ToPath(const wxString& str)
{
	return std::filesystem::path(str.ToStdWstring());
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	ReadAll
// [機能]	ファイルの中身を全部読む
// [引数]	path	: 読むファイル
// [戻値]	ファイルの内容（バイト列）。開けなければ空
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
inline std::string ReadAll(const std::filesystem::path& path)
{
	std::ifstream	file(path, std::ios::binary);
	return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	Load
// [機能]	ファイルを読み込む
// [引数]	data	: 読み込み先
//			strPath	: ファイル名
// [戻値]	true:成功、false:失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
inline bool Load(CHsDataMF& data, const wxString& strPath)
{
	return data.Load(strPath.utf8_str()) == EHsLoadResult::Ok;
}

// 図のうちベクターの内容。Windows は EMF、Linux は SVG
#ifdef _WIN32
inline const CHsByteArray& HsTestVector(const CHsGraphPicture& picture)	{ return picture.abEmf;	}
#else
inline const CHsByteArray& HsTestVector(const CHsGraphPicture& picture)	{ return picture.abSvg;	}
#endif

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsTestSettle
// [機能]	画面の描画が終わるまで待つ
// [引数]	なし
// [戻値]	なし
// [備考]	GTK は次の画面の更新まで描画を遅らせる。Windows は待たない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
inline void HsTestSettle()
{
#ifndef _WIN32
	for (int i = 0; i < 4; ++i)
	{
		wxMilliSleep(12);
		wxYield();
	}
#endif
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsTestShow
// [機能]	Linux で、ウィンドウを表示してキー入力を受ける状態にする
// [引数]	win	: ウィンドウ
// [戻値]	なし
// [備考]	GTK は、表示していないウィンドウではマウスを捕らえられない。Windows は隠したままでよい
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
inline void HsTestShow([[maybe_unused]] wxTopLevelWindow& win)
{
#ifndef _WIN32
	win.Move(HS_TEST_SHOW_POS);
	win.ShowWithoutActivating();
	HsTestSettle();
	HsTestActivate(win);
	HsTestSettle();
#endif
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsTestClip
// [機能]	文字が部品に収まっていない所を出力する
// [引数]	win		: 調べるウィンドウ。中の部品も調べる
// [戻値]	なし
// [備考]	言語を指定したとき(HsTestGuiMain)だけ使う。訳の長さを確かめるため
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
inline void HsTestClip(wxWindow& win)
{
	for (wxWindow* pChild : win.GetChildren())
	{
		if (!pChild->IsShownOnScreen())
		{
			continue;
		}
		const bool	bText	= wxDynamicCast(pChild, wxStaticText) || wxDynamicCast(pChild, wxButton)
			|| wxDynamicCast(pChild, wxCheckBox) || wxDynamicCast(pChild, wxRadioButton);
		const int	nWidth	= bText ? pChild->GetTextExtent(wxControl::RemoveMnemonics(pChild->GetLabel())).x : 0;
		const wxRect	rect	= pChild->GetRect();
		// 改行のある文は、全体の幅が分からないので、はみ出しだけを見る
		if (bText && ((nWidth > rect.width && !pChild->GetLabel().Contains("\n")) || rect.GetRight() >= win.GetClientSize().x + 1))
		{
			std::printf("CLIP %s: %s (%d > %d)\n", static_cast<const char*>(wxGetTopLevelParent(&win)->GetLabel().utf8_str()),
				static_cast<const char*>(pChild->GetLabel().utf8_str()), nWidth, rect.width);
		}
		HsTestClip(*pChild);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsTestSnap
// [機能]	表示中のウィンドウの内容をビットマップに写す
// [引数]	win		: 対象のウィンドウ
//			dc		: 写す先
// [戻値]	なし
// [備考]	Linux では画面から写すので、ウィンドウは画面の中にあること
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
inline void HsTestSnap(wxWindow& win, wxMemoryDC& dc)
{
	if (HsTr("保存") != std::string("保存"))
	{
		HsTestClip(win);
	}
#ifdef _WIN32
	::PrintWindow(static_cast<HWND>(win.GetHandle()), static_cast<HDC>(dc.GetHDC()), 0);
#else
	HsTestSettle();
	HsTestDraw(win, dc);
#endif
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	Capture
// [機能]	ウィンドウを画面の外に表示して、画像を PNG で保存する
// [引数]	win		: 対象のウィンドウ
//			pszName	: 拡張子を除くファイル名
// [戻値]	なし
// [備考]	g_strHsTestPng が空なら何もしない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
inline void Capture(wxTopLevelWindow& win, const char* pszName)
{
	if (g_strHsTestPng.empty())
	{
		return;
	}
	const wxPoint	ptShow	= HS_TEST_SHOW_POS;
	win.Move(ptShow);
	win.ShowWithoutActivating();
	win.Move(ptShow);
	Pump();
	win.Layout();
	win.Refresh();
	win.Update();
	Pump();
	// ウィンドウの内容をビットマップに写して保存---------------------------------------------------
	const wxSize	size	= win.GetSize();
	wxBitmap		bitmap(size.x, size.y, 24);
	{
		wxMemoryDC	dc(bitmap);
		HsTestSnap(win, dc);
	}
	bitmap.SaveFile(g_strHsTestPng + "/" + pszName + ".png", wxBITMAP_TYPE_PNG);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsTestOnAssert
// [機能]	wxWidgets のアサートを、試験の失敗として数えて出力する
// [引数]	file	: ファイル名
//			line	: 行番号
//			cond	: 条件式
//			msg		: メッセージ
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
inline void HsTestOnAssert(const wxString& file, int line, const wxString&, const wxString& cond, const wxString& msg)
{
	++g_nHsTestFail;
	std::printf("ASSERT %s:%d: %s %s\n", static_cast<const char*>(file.utf8_str()), line,
		static_cast<const char*>(cond.utf8_str()), static_cast<const char*>(msg.utf8_str()));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsTestAppクラスの宣言、試験用のアプリケーション。起動時の処理は何もしない
// [備考]	wxIMPLEMENT_APP_NO_MAIN(CHsTestApp) は試験の .cpp に書く
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsTestApp : public wxApp
{
public:
	bool OnInit() override	{ return true;	}
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsTestGuiMain
// [機能]	wxWidgets を初期化し、画面の代わりを設定して試験を実行する
// [引数]	argc				: main の引数の数
//			argv				: main の引数。--png <フォルダー> で画像を保存する
//			ui					: 画面の代わり
//			pRun				: 試験の本体
//			bAlwaysOwnDesktop	: true:画像を保存するときも専用のデスクトップで動かす
//			pfnAssert			: アサートの処理
// [戻値]	0:全部成功、1:失敗あり、または初期化の失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
inline int HsTestGuiMain(int argc, char** argv, CUiHost& ui, void (*pRun)(), bool bAlwaysOwnDesktop = false,
	wxAssertHandler_t pfnAssert = HsTestOnAssert)
{
	std::setvbuf(stdout, nullptr, _IONBF, 0);
	// 引数の解析-----------------------------------------------------------------------------------
	if (argc >= 3 && std::strcmp(argv[1], "--png") == 0)
	{
		g_strHsTestPng = wxString(argv[2]);
	}
	// 環境変数 HS_TEST_LANG に言語ファイルがあれば、その言語で動かす。訳した画面の画像を見るためで、
	// 日本語の文を調べる試験は失敗する。指定がなければ、PC の言語によらず日本語
	if (const char* psz = std::getenv("HS_TEST_LANG"))
	{
		HS_CHECK(HsLoadLanguage(psz));
	}
	// wxWidgets の初期化---------------------------------------------------------------------------
	int	nArgc	= 1;
	const CHsTestGuiLock	guiLock(bAlwaysOwnDesktop || g_strHsTestPng.empty());
	if (!wxEntryStart(nArgc, argv))
	{
		return 1;
	}
	wxSetAssertHandler(pfnAssert);
	delete wxLog::SetActiveTarget(new wxLogStderr);
	wxImage::AddHandler(new wxPNGHandler);
	wxTheApp->CallOnInit();
	wxTheApp->SetExitOnFrameDelete(false);
	// 試験の実行と後始末---------------------------------------------------------------------------
	HS_CHECK(HsTestLoadPlugins());
	HsSetUi(&ui);
	pRun();
	HsSetUi(nullptr);
	wxTheApp->OnExit();
	wxEntryCleanup();
	std::printf("%d checks, %d failed\n", g_nHsTestCount, g_nHsTestFail);
	return g_nHsTestFail == 0 ? 0 : 1;
}
