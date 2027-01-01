//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	test_ui_m8.cpp
//	目的		:	メインウィンドウに組み込んだ詳細グラフ、印刷、図としてのコピーの画面の試験。
//					印刷、印刷の画面、クリップボードは HsUi() の差し替えで受け、実際には行わない。
//					hs_ui_m8 --png <出力フォルダー> で画面の画像を保存する(画面の外にウィンドウを出す)
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <wx/app.h>
#include <wx/button.h>
#include <wx/combobox.h>
#include <wx/dcmemory.h>
#include <wx/settings.h>
#include <wx/dnd.h>
#include <wx/grid.h>
#include <wx/image.h>
#include <wx/menu.h>
#include <wx/statusbr.h>
#include <wx/textctrl.h>
#include <wx/tooltip.h>
#ifdef _WIN32
#include <wx/msw/wrapwin.h>
#endif

#include "ExtGraphRenderer.h"
#include "ExtGraphSvg.h"
#include "HsTest.h"
#include "HsTestTmd.h"
#include "HsTestUi.h"
#include "MainFrame.h"
#include "PrintPreview.h"
#include "PrintTable.h"
#include "UiHost.h"
#include "platform/HsPlatformGraph.h"

namespace fs = std::filesystem;

namespace
{
	const wxSize	PAGE_SIZE(1650, 1150);		// A4横の印字範囲にほぼ相当
	constexpr int	PAGE_PPI	= 150;			// ページの解像度 [dpi]

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	DrawPage
	// [機能]	印刷物の1ページを、PAGE_SIZE のビットマップに描く
	// [引数]	printout	: 印刷物
	//			nPage		: ページ番号（1から）
	//			pnPages		: 全ページ数を返す。nullptr なら返さない
	// [戻値]	ページの画像
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxImage DrawPage(CHsPrintout& printout, int nPage, int* pnPages = nullptr)
	{
		wxBitmap	bitmap(PAGE_SIZE.x, PAGE_SIZE.y, 24);
		{
			wxMemoryDC	dc(bitmap);
			dc.SetBackground(*wxWHITE_BRUSH);
			dc.Clear();
			printout.SetPPIScreen(96, 96);
			printout.SetPPIPrinter(PAGE_PPI, PAGE_PPI);
			printout.SetPageSizePixels(PAGE_SIZE.x, PAGE_SIZE.y);
			printout.SetDC(&dc);
			printout.OnPreparePrinting();
			HS_CHECK(printout.OnPrintPage(nPage));
			printout.SetDC(nullptr);
		}
		if (pnPages)
		{
			*pnPages = static_cast<int>(printout.GetPageCount());
		}
		return bitmap.ConvertToImage();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Same
	// [機能]	2つの画像が同じかを調べる
	// [引数]	a	: 画像
	//			b	: 画像
	// [戻値]	true:大きさと画素が同じ、false:違う、または画像がない
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool Same(const wxImage& a, const wxImage& b)
	{
		return a.IsOk() && b.IsOk() && a.GetSize() == b.GetSize()
			&& std::memcmp(a.GetData(), b.GetData(), static_cast<size_t>(a.GetWidth()) * a.GetHeight() * 3) == 0;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Bytes
	// [機能]	CHsByteArray を std::vector に写す
	// [引数]	a	: バイト列
	// [戻値]	同じ内容の vector
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::vector<uint8_t> Bytes(const CHsByteArray& a)
	{
		std::vector<uint8_t>	v;
		for (int64_t i = 0; i < a.GetSize(); ++i)
		{
			v.push_back(a[i]);
		}
		return v;
	}

#ifdef _WIN32
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	PlayPicture
	// [機能]	拡張メタファイルを再生した画像を作る。記録の中の使わない領域は毎回同じとは限らないので、バイト列は比べない
	// [引数]	ab	: 拡張メタファイルの内容
	// [戻値]	再生した画像
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxImage PlayPicture(const std::vector<uint8_t>& ab)
	{
		wxBitmap	bitmap(1000, 700, 24);
		HENHMETAFILE	hEmf	= ::SetEnhMetaFileBits(static_cast<UINT>(ab.size()), ab.data());
		HS_CHECK(hEmf != nullptr);
		{
			wxMemoryDC	dc(bitmap);
			dc.SetBackground(*wxWHITE_BRUSH);
			dc.Clear();
			const RECT	rect	= { 0, 0, 1000, 700 };
			::PlayEnhMetaFile(static_cast<HDC>(dc.GetHDC()), hEmf, &rect);
		}
		::DeleteEnhMetaFile(hEmf);
		return bitmap.ConvertToImage();
	}
#endif

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SamePicture
	// [機能]	2つの図(Windows は拡張メタファイル、Linux は SVG)が、同じ絵になるかを調べる
	// [引数]	a	: 図の内容
	//			b	: 図の内容
	// [戻値]	true:同じ、false:違う、または空
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool SamePicture(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b)
	{
#ifdef _WIN32
		return !a.empty() && !b.empty() && Same(PlayPicture(a), PlayPicture(b));
#else
		return !a.empty() && a == b;		// SVG は、同じ図なら内容も同じ
#endif
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	画面の試験で CUiHost の代わりをする
	//			印刷、印刷の画面、クリップボード、ダイアログは実際には出さず、内容を記録して決めた答を返す
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CTestUi : public CUiHost
	{
	public:
		// 出したメッセージを記録する
		void Message(wxWindow*, const wxString& str, long) override		{ astrMessage.Add(str);	}
		bool Confirm(wxWindow*, const wxString&) override				{ return true;			}
		int AskSave(wxWindow*, const wxString&) override				{ return wxNO;			}
		// コピーした文字列を記録する
		bool SetClipboard(const wxString& str) override					{ strClip = str; return true;	}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CTestUi::SetClipboardPicture
		// [機能]	図のコピーの代わり。回数と、拡張メタファイルの内容を記録する
		// [引数]	picture	: コピーする図
		// [戻値]	常に true
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		bool SetClipboardPicture(wxWindow*, const CHsGraphPicture& picture) override
		{
			++nPicture;
			abPicture = Bytes(HsTestVector(picture));
			return true;
		}
		// プリンターの有無は bPrinter
		bool IsPrinterReady(const wxPrintData&) override				{ return bPrinter;		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CTestUi::ShowPrintDialog
		// [機能]	印刷の画面の代わり。用紙の向きを記録し、onPrintDialog があれば呼ぶ
		// [引数]	data	: 印刷の設定
		// [戻値]	bPrintOk の値。false は取消
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		bool ShowPrintDialog(wxWindow*, wxPrintDialogData& data) override
		{
			++nPrintDialog;
			eOrientation = data.GetPrintData().GetOrientation();
			if (onPrintDialog)
			{
				onPrintDialog();
			}
			return bPrintOk;
		}
		// ページ設定の画面の代わり。回数を数えて取消
		bool ShowPageSetup(wxWindow*, wxPageSetupDialogData&) override	{ ++nPageSetup; return false;	}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CTestUi::RunPrinter
		// [機能]	印刷の代わり。表題と、最初と最後のページの画像、ページ数を記録する
		// [引数]	printout	: 印刷物（CHsPrintout）
		// [戻値]	常に wxPRINTER_NO_ERROR
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		wxPrinterError RunPrinter(wxWindow*, wxPrintout& printout, wxPrintDialogData&) override
		{
			++nRun;
			CHsPrintout&	hs	= static_cast<CHsPrintout&>(printout);
			strRunTitle	= printout.GetTitle();
			imageFirst	= DrawPage(hs, 1, &nRunPages);
			imageLast	= DrawPage(hs, nRunPages);
			return wxPRINTER_NO_ERROR;
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CTestUi::ShowPreview
		// [機能]	印刷プレビューの代わり。bRealPreview なら実際の画面を出し、
		//			そうでなければ1ページ目とページ数を記録して破棄する
		// [引数]	pParent		: 親ウィンドウ
		//			pPreview	: プレビュー。出さないときはここで削除する
		//			strTitle	: 表題
		// [戻値]	なし
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void ShowPreview(wxWindow* pParent, wxPrintPreview* pPreview, const wxString& strTitle) override
		{
			++nPreview;
			strPreviewTitle = strTitle;
			if (bRealPreview)
			{
				CUiHost::ShowPreview(pParent, pPreview, strTitle);
				return;
			}
			auto*	pOut	= static_cast<CHsPrintout*>(pPreview->GetPrintout());
			imageFirst	= DrawPage(*pOut, 1, &nRunPages);
			delete pPreview;
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CTestUi::ShowModal
		// [機能]	ダイアログは表示せず、onModal に操作させる。なければキャンセル
		// [引数]	dlg	: ダイアログ
		// [戻値]	ダイアログの結果
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		int ShowModal(wxDialog& dlg) override
		{
			++nModal;
			return onModal ? onModal(dlg) : wxID_CANCEL;
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CTestUi::AskFile
		// [機能]	ファイルの選択の代わり。表題を記録して strAsk を返す
		// [引数]	strTitle	: 表題
		// [戻値]	strAsk の値
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		wxString AskFile(wxWindow*, const wxString& strTitle, const wxString&, const wxString&, const wxString&, bool) override
		{
			strAskTitle = strTitle;
			return strAsk;
		}
		// マウスは動かさず、キーは押していないことにする
		void WarpPointer(wxWindow&, const wxPoint&) override	{}
		bool IsAltDown() override								{ return false;	}
		bool IsShiftDown() override								{ return false;	}
		bool GetMousePos(wxWindow&, wxPoint& pt) override		{ pt = wxPoint(); return true;	}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CTestUi::ShowPopup
		// [機能]	メニューは出さず、出したウィンドウと項目の文字列を記録する
		// [引数]	win		: メニューを出すウィンドウ
		//			menu	: メニュー
		// [戻値]	なし
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void ShowPopup(wxWindow& win, wxMenu& menu) override
		{
			pPopup = &win;
			astrPopup.clear();
			for (const wxMenuItem* pItem : menu.GetMenuItems())
			{
				astrPopup.Add(pItem->IsSeparator() ? wxString("-") : pItem->GetItemLabel());
			}
		}

		wxArrayString					astrMessage, astrPopup;																// 出したメッセージ、直前のポップアップメニューの項目
		wxString						strClip, strRunTitle, strPreviewTitle, strAsk, strAskTitle;							// コピーした文字列、印刷の表題、プレビューの表題、ファイル選択の答と直前の表題
		std::function<int(wxDialog&)>	onModal;																			// ダイアログの操作。戻値が ShowModal の結果
		std::function<void()>			onPrintDialog;																		// 印刷の画面を出している間に呼ぶ処理
		std::vector<uint8_t>			abPicture;																			// 直前にコピーした図
		wxImage							imageFirst, imageLast;																// 直前の印刷の最初と最後のページ
		wxWindow*						pPopup			= nullptr;															// 直前にポップアップメニューを出したウィンドウ
		wxPrintOrientation				eOrientation	= wxPORTRAIT;														// 印刷の画面に渡された用紙の向き
		int								nPicture = 0, nPrintDialog = 0, nPageSetup = 0, nRun = 0, nPreview = 0, nModal = 0;	// 呼ばれた回数（図のコピー、印刷の画面、ページ設定、印刷、プレビュー、ダイアログ）
		int								nRunPages		= 0;																// 直前の印刷のページ数
		bool							bPrinter = true, bPrintOk = true, bRealPreview = false;								// プリンターの有無、印刷の画面の答、実際のプレビューを出すか
	};

	CTestUi		s_ui;			// 画面の代わり
	fs::path	s_dir;			// 一時フォルダー

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MakeTmd
	// [機能]	試験用の計測データ（3チャンネル A、B、C）を、一時フォルダーの下の新しいフォルダーに作る
	// [引数]	pszName	: フォルダー名
	//			nSteps	: ステップ数
	// [戻値]	作ったファイル（t.tmd）のパス
	// [備考]	チャンネル名は内蔵の default.grp に合わせなくてよい（系列がなくても軸は描く）
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString MakeTmd(const char* pszName, int nSteps)
	{
		std::vector<HSS_TMD_DATAINFO>	info;
		for (const char* pszTag : { "A", "B", "C" })
		{
			info.push_back(HsTestInfo(pszTag, 0.0f, 1000.0f));
		}
		std::vector<uint16_t>	data;
		data.reserve(static_cast<size_t>(nSteps) * 3);
		for (int i = 0; i < nSteps; ++i)
		{
			data.push_back(static_cast<uint16_t>(i % 1000));
			data.push_back(500);
			data.push_back(static_cast<uint16_t>((i / 10 + 200) % 1000));
		}
		const fs::path	dir	= s_dir / pszName;
		fs::create_directories(dir);
		CHsDataMF	mf;
		HS_CHECK(HsTestLoadU16(mf, dir, info, data));
		return ToWx(dir / "t.tmd");
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MakeGrp
	// [機能]	系列を1つ持つ .grp を一時フォルダーに作る
	// [引数]	pszName	: ファイル名。系列の凡例にも使う
	//			pszTag	: 系列のタグ名
	//			nUnit	: X軸の時刻の単位
	// [戻値]	作ったファイルのパス
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString MakeGrp(const char* pszName, const char* pszTag, int nUnit)
	{
		const fs::path	path	= s_dir / pszName;
		std::ofstream	file(path, std::ios::binary);
		file << "[Graph]\r\nNumber of Layer=1\r\n[Graph Data]\r\nChannel Num=1\r\n"
			<< "CH1=" << pszTag << "\t0\t40\t255:0:0\t" << pszName << "\t0\t1\t0\t0\r\n"
			<< "[X-Axis]\r\nX-Axis Type=" << nUnit << "\r\nFrom=0\r\nTo=100\r\nMajor Increment=20\r\n"
			<< "[Layer1]\r\nLeft Position=10\r\nTop Position=10\r\nWidth=80\r\nHeight=70\r\nFrom=0\r\nTo=1000\r\n"
			<< "Major Increment=200\r\n";
		file.close();
		return ToWx(path);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Button
	// [機能]	ボタンを押したのと同じイベントを送る。ボタンがなければ試験の失敗
	// [引数]	dlg	: ボタンの親
	//			nId	: ボタンの ID
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Button(wxWindow& dlg, int nId)
	{
		wxWindow*	pWnd	= dlg.FindWindow(nId);
		HS_CHECK(pWnd != nullptr);
		if (pWnd)
		{
			wxCommandEvent	event(wxEVT_BUTTON, nId);
			event.SetEventObject(pWnd);
			pWnd->GetEventHandler()->ProcessEvent(event);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Grab
	// [機能]	ウィンドウに描かれた内容を画像にする
	// [引数]	win	: 対象のウィンドウ
	// [戻値]	画像
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxImage Grab(wxWindow& win)
	{
		const wxSize	size	= win.GetSize();
		wxBitmap		bitmap(size.x, size.y, 24);
		{
			wxMemoryDC	dc(bitmap);
			HsTestSnap(win, dc);
		}
		return bitmap.ConvertToImage();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CaptureInPlace
	// [機能]	ウィンドウの画像を PNG で保存する。出力フォルダーの指定がなければ何もしない
	// [引数]	win		: 対象のウィンドウ
	//			pszName	: ファイル名（拡張子なし）
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void CaptureInPlace(wxWindow& win, const char* pszName)
	{
		if (!g_strHsTestPng.empty())
		{
			win.Refresh();
			Pump();
			Grab(win).SaveFile(g_strHsTestPng + "/" + pszName + ".png", wxBITMAP_TYPE_PNG);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Renders
	// [機能]	詳細グラフを描かせて、描き直した回数を返す
	// [引数]	view	: 詳細グラフのウィンドウ
	// [戻値]	描いた回数の累計
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int Renders(CExtGraphView& view)
	{
		Pump();
		if (view.IsShownOnScreen())
		{
			view.Update();
		}
		Pump();
		HsTestSettle();
		return view.GetRenderCount();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Labels
	// [機能]	メニューの項目の文字列を一覧にする
	// [引数]	menu	: メニュー
	// [戻値]	文字列の一覧。区切りは「-」
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::vector<wxString> Labels(const wxMenu& menu)
	{
		std::vector<wxString>	v;
		for (const wxMenuItem* pItem : menu.GetMenuItems())
		{
			v.push_back(pItem->IsSeparator() ? wxString("-") : pItem->GetItemLabel());
		}
		return v;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	HasRun
	// [機能]	labels の中で、aWant が連続して並ぶかを調べる
	// [引数]	labels	: メニューの項目の一覧
	//			aWant	: 並びを探す項目（UTF-8）
	// [戻値]	true:ある、false:ない
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool HasRun(const std::vector<wxString>& labels, const std::vector<const char*>& aWant)
	{
		std::vector<wxString>	want;
		for (const char* psz : aWant)
		{
			want.push_back(U(psz));
		}
		return std::search(labels.begin(), labels.end(), want.begin(), want.end()) != labels.end();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ExpectGraph
	// [機能]	通常グラフの印刷の期待値を作る
	// [引数]	doc			: 文書
	//			nGraph		: 面
	//			nFontSize	: 文字の大きさ
	//			bFull		: true:全域印刷
	//			pnPages		: 全ページ数を返す
	//			nPage		: 描くページ番号（1から）
	// [戻値]	ページの画像
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxImage ExpectGraph(const CMuFTDRDoc& doc, int nGraph, int nFontSize, bool bFull, int* pnPages, int nPage = 1)
	{
		SRenderOption	option;
		option.pLimit		= &doc.GetDispLimit();
		option.bDelay		= doc.IsDelayEnabled();
		option.nFontSize	= nFontSize;
		CHsGraphPrintout	printout(doc.GetData(), doc.GetCfg(nGraph), doc.GetStart(nGraph), doc.GetEnd(nGraph), option,
			wxString::FromUTF8(doc.GetPath().GetData()), bFull);
		DrawPage(printout, 1, pnPages);
		return DrawPage(printout, nPage);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ExpectGraphPicture
	// [機能]	通常グラフの図のコピーの期待値を作る
	// [引数]	doc			: 文書
	//			nGraph		: 面
	//			nFontSize	: 文字の大きさ
	// [戻値]	拡張メタファイルの内容
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::vector<uint8_t> ExpectGraphPicture(const CMuFTDRDoc& doc, int nGraph, int nFontSize)
	{
		SRenderOption	option;
		option.pLimit		= &doc.GetDispLimit();
		option.bDelay		= doc.IsDelayEnabled();
		option.nFontSize	= nFontSize;
		CHsGraphPicture	picture;
		HS_CHECK(CreateGraphPicture(doc.GetData(), doc.GetCfg(nGraph), doc.GetStart(nGraph), doc.GetEnd(nGraph), option,
			picture));
		return Bytes(HsTestVector(picture));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Context
	// [機能]	詳細グラフの描画の条件を取得して、開始位置を差し替える
	// [引数]	frame		: メインフレーム
	//			nViewMode	: 詳細グラフの種類
	//			nStart		: 開始位置
	// [戻値]	描画の条件
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	CHsExtGraphContext Context(CMainFrame& frame, int nViewMode, int64_t nStart)
	{
		CHsExtGraphContext	context	= frame.GetExtGraph(nViewMode).GetContext();
		context.nViewStart = nStart;
		return context;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestMenus
	// [機能]	試験の最初。メニューの項目の並び、データがないときの状態、起動時の設定を確かめる
	// [引数]	frame	: メインフレーム
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestMenus(CMainFrame& frame)
	{
		// ファイル、編集、表示のメニューの並び-----------------------------------------------------
		const wxMenuBar&	bar		= *frame.GetMenuBar();
		const auto			file	= Labels(*bar.GetMenu(0));
		const auto			edit	= Labels(*bar.GetMenu(1));
		const auto			view	= Labels(*bar.GetMenu(3));
		HS_CHECK(HasRun(file, { "一括ファイルの追加...", "時刻を合わせて一括追加...", "-", "印刷(&P)...\tCtrl+P", "印刷ﾌﾟﾚﾋﾞｭｰ(&V)",
			"ﾌﾟﾘﾝﾀの設定(&R)...", "全域印刷", "-", "単一起動", "-", "ｱﾌﾟﾘｹｰｼｮﾝの終了(&X)" }));
		HS_CHECK(HasRun(edit, { "統計データ全コピー(&W)\tCtrl+W", "図としてコピー\tCtrl+J", "-", "行列名を含む(&I)", "-",
			"貼り付け(&V)\tCtrl+V" }));
		HS_CHECK(HasRun(view, { "情報表示(&I)\tCtrl+I", "結果表示(&R)\tCtrl+R", "グラフ表示(&G)\tCtrl+G",
			"詳細グラフ表示(&G)\tCtrl+D", "読取り線詳細グラフ表示(&G)", "グラフ２面表示(&W)", "グラフ横分割(地震)\tCtrl+K", "地震波形表示", "-" }));

		// データがないとき-------------------------------------------------------------------------
		HS_CHECK(!Enabled(frame, ID_VIEW_GRAPH_EXT) && !Enabled(frame, ID_VIEW_GRAPH_LINE_EXT));
		HS_CHECK(!Enabled(frame, ID_PRINT_ALL) && !Enabled(frame, ID_COPY_PICTURE) && !Enabled(frame, ID_VIEW_SETUP));
		HS_CHECK(!Enabled(frame, ID_EXT_SAVE_SVG));
		HS_CHECK(Enabled(frame, ID_PRINT_SETUP));
		Menu(frame, ID_VIEW_GRAPH_EXT);
		HS_CHECK(frame.GetView() == VIEW_INFO);

		// 起動時の既定の .grp の読込と、プリンタの設定---------------------------------------------
		HS_CHECK(frame.GetExtStartOverride() == -1);
		HS_CHECK(frame.GetExtGraph(HS_EXT_VIEW_NORMAL).GetGraph().m_aLayer.GetSize() > 1);
		HS_CHECK(frame.GetExtGraph(HS_EXT_VIEW_READLINE).GetGraph().m_aLayer.GetSize() > 1);
		Menu(frame, ID_PRINT_SETUP);
		HS_CHECK(s_ui.nPageSetup == 1);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestEnable
	// [機能]	詳細グラフ、グラフ、結果の画面で、使えるコマンドと使えないコマンドを確かめる
	// [引数]	frame	: メインフレーム
	//			strFile	: 開くデータ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestEnable(CMainFrame& frame, const wxString& strFile)
	{
		HS_CHECK(frame.OpenFile(strFile));
		// 詳細グラフの2画面------------------------------------------------------------------------
		for (const EViewType eView : { VIEW_GRAPH_EXT, VIEW_GRAPH_LINE_EXT })
		{
			Menu(frame, eView == VIEW_GRAPH_EXT ? ID_VIEW_GRAPH_EXT : ID_VIEW_GRAPH_LINE_EXT);
			HS_CHECK(frame.GetView() == eView);
			for (const int nId : { static_cast<int>(ID_VIEW_SETUP), static_cast<int>(wxID_COPY), static_cast<int>(ID_COPY_PICTURE),
				static_cast<int>(ID_PRINT), static_cast<int>(ID_PRINT_PREVIEW), static_cast<int>(ID_LIMIT_SETUP),
				static_cast<int>(wxID_SAVE), static_cast<int>(ID_VIEW_GRAPH), static_cast<int>(ID_VIEW_HORIZONTAL),
				static_cast<int>(ID_EXT_SAVE_SVG) })
			{
				HS_CHECK(Enabled(frame, nId));
			}
			for (const int nId : { static_cast<int>(ID_PRINT_ALL), static_cast<int>(ID_COPY_ALL), static_cast<int>(ID_LINE_ADD),
				static_cast<int>(ID_VIEW_ALL), static_cast<int>(ID_VIEW_PREVIOUS), static_cast<int>(ID_VIEW_AUTOSCALE),
				static_cast<int>(ID_VIEW_LOCK_SCALE), static_cast<int>(ID_CLIP_RANGE), static_cast<int>(ID_STAT),
				static_cast<int>(ID_FILTER), static_cast<int>(ID_SAVE_DISPLAY), static_cast<int>(ID_DELETE_RANGE),
				static_cast<int>(ID_AUTOLINE) })
			{
				HS_CHECK(!Enabled(frame, nId));
			}
		}
		// ほかの画面-------------------------------------------------------------------------------
		Menu(frame, ID_VIEW_GRAPH);
		HS_CHECK(Enabled(frame, ID_PRINT_ALL) && Enabled(frame, ID_COPY_PICTURE) && Enabled(frame, ID_PRINT));
		HS_CHECK(!Enabled(frame, ID_EXT_SAVE_SVG));
		Menu(frame, ID_VIEW_RESULT);
		HS_CHECK(!Enabled(frame, ID_PRINT_ALL) && !Enabled(frame, ID_COPY_PICTURE) && Enabled(frame, ID_PRINT));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestStartAndRender
	// [機能]	詳細グラフの開始位置と、描き直しの条件を確かめる
	// [引数]	frame	: メインフレーム
	//			strFile	: 開き直すデータ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestStartAndRender(CMainFrame& frame, const wxString& strFile)
	{
		CMuFTDRDoc&		doc		= frame.GetDoc();
		CExtGraphView&	ext		= frame.GetExtGraph(HS_EXT_VIEW_NORMAL);
		CExtGraphView&	line	= frame.GetExtGraph(HS_EXT_VIEW_READLINE);

		// 起点は最後に操作した通常グラフの面
		Menu(frame, ID_VIEW_GRAPH_DUAL);
		doc.SetActiveGraph(GRAPH_LOWER);
		doc.SetRange(3000, 4000);
		Menu(frame, ID_VIEW_GRAPH_EXT);
		HS_CHECK(doc.GetActiveGraph() == GRAPH_LOWER && ext.GetContext().nViewStart == 3000);
		const int	n		= Renders(ext);
		const int	nLine	= Renders(line);
		HS_CHECK(Renders(ext) == n);
		CaptureInPlace(frame, "ext_default");

		// 隠れている間は描かない
		Menu(frame, ID_VIEW_GRAPH);
		doc.SetRange(100, 900);
		doc.GetLines().Add(500);
		doc.NotifyLines();
		HS_CHECK(Renders(ext) == n && Renders(line) == nLine);
		Menu(frame, ID_VIEW_GRAPH_EXT);
		HS_CHECK(Renders(ext) == n + 1 && ext.GetContext().nViewStart == 100);

		// 読み取り線は読取り線詳細グラフだけに効く。名前の編集は両方
		doc.GetLines().RemoveAll();
		doc.NotifyLines();
		HS_CHECK(Renders(ext) == n + 1);
		doc.EditChannelInfo(0, EHsChannelItem::DataName, "renamed");
		HS_CHECK(Renders(ext) == n + 2);
		Menu(frame, ID_VIEW_GRAPH_LINE_EXT);
		const int	m	= Renders(line);
		doc.GetLines().Add(700);
		doc.NotifyLines();
		HS_CHECK(Renders(line) == m + 1);
		doc.SetRange(200, 900);
		HS_CHECK(Renders(line) == m + 1);
		frame.RunFormula();		// 式がなければ何もしない
		HS_CHECK(Renders(line) == m + 1);
		doc.GetLines().RemoveAll();
		doc.NotifyLines();

		// 設定の画面で指定した開始位置は、通常グラフを表示するか、データを開き直すまで
		Menu(frame, ID_VIEW_GRAPH_EXT);
		// 設定の画面で開始位置を指定する操作を、onModal に設定する
		const auto	SetFrom	= [](const char* pszFrom)
		{
			s_ui.onModal = [pszFrom](wxDialog& d)
			{
				auto*	pDlg	= dynamic_cast<CSetupExtGraphDlg*>(&d);
				HS_CHECK(pDlg != nullptr);
				wxChoice*	pUnit	= static_cast<wxChoice*>(d.FindWindow(CSetupExtGraphDlg::ID_UNIT));
				pUnit->SetSelection(1);		// データ番号
				wxCommandEvent	event(wxEVT_CHOICE, CSetupExtGraphDlg::ID_UNIT);
				event.SetEventObject(pUnit);
				pUnit->GetEventHandler()->ProcessEvent(event);
				static_cast<wxTextCtrl*>(d.FindWindow(CSetupExtGraphDlg::ID_FROM))->SetValue(pszFrom);
				d.Move(-30000, -30000);
				d.ShowWithoutActivating();
				Button(d, wxID_OK);
				const bool	bClosed	= !d.IsShown();
				d.Hide();
				return bClosed ? wxID_OK : wxID_CANCEL;
			};
		};
		// 指定した開始位置が解除される条件=========================================================
		SetFrom("250");
		Menu(frame, ID_VIEW_SETUP);
		s_ui.onModal = nullptr;
		HS_CHECK(frame.GetExtStartOverride() == 250 && ext.GetContext().nViewStart == 250);
		HS_CHECK(line.GetContext().nTimeMode == HS_TIME_MODE_DATANUM);
		Menu(frame, ID_VIEW_RESULT);
		Menu(frame, ID_VIEW_GRAPH_EXT);
		HS_CHECK(frame.GetExtStartOverride() == 250);
		Menu(frame, ID_FILE_REOPEN);
		HS_CHECK(frame.GetView() == VIEW_INFO && frame.GetExtStartOverride() == 250);
		Menu(frame, ID_VIEW_GRAPH_DUAL);
		HS_CHECK(frame.GetExtStartOverride() == -1);
		Menu(frame, ID_VIEW_GRAPH_EXT);
		SetFrom("300");
		Menu(frame, ID_VIEW_SETUP);
		s_ui.onModal = nullptr;
		HS_CHECK(frame.GetExtStartOverride() == 300);
		frame.GetDoc().Clear();		// 同じファイルは読み直さないので、閉じてから開く
		HS_CHECK(frame.OpenFile(strFile) && frame.GetExtStartOverride() == -1);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestGrpAndSetup
	// [機能]	詳細グラフの設定の読込、履歴、右クリックメニュー、既定の .grp の読み直し、グラフの文字の大きさを確かめる
	// [引数]	frame	: メインフレーム
	//			strFile	: 開き直すデータ
	//			ini		: 設定ファイルのパス
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestGrpAndSetup(CMainFrame& frame, const wxString& strFile, const fs::path& ini)
	{
		CMuFTDRDoc&		doc		= frame.GetDoc();
		CExtGraphView&	ext		= frame.GetExtGraph(HS_EXT_VIEW_NORMAL);
		CExtGraphView&	line	= frame.GetExtGraph(HS_EXT_VIEW_READLINE);
		// 試験用の .grp と、系列のタグ、サブメニューを調べる処理-----------------------------------
		const wxString	strGrpA	= MakeGrp("a.grp", "A", 2);
		const wxString	strGrpC	= MakeGrp("c.grp", "C", 3);
		const auto		Tag		= [](const CExtGraphView& view)
		{
			return view.GetGraph().m_aSeries.IsEmpty() ? std::string()
				: std::string(view.GetGraph().m_aSeries[0].strTag.GetData());
		};
		const auto		SubLabels	= [&frame]
		{
			// 表示メニューの「グラフ表示設定」
			for (const wxMenuItem* pItem : frame.GetMenuBar()->GetMenu(3)->GetMenuItems())
			{
				if (pItem->GetSubMenu() && pItem->GetItemLabel() == U("グラフ表示設定"))
				{
					return Labels(*pItem->GetSubMenu());
				}
			}
			return std::vector<wxString>();
		};

		// 設定の画面の読込。通常グラフの軸の固定が有効になる
		Menu(frame, ID_VIEW_GRAPH_EXT);
		doc.SetLockScale(false);
		s_ui.strAsk		= strGrpA;
		s_ui.onModal	= [](wxDialog& d)
		{
			Button(d, CSetupExtGraphDlg::ID_LOAD);
			return wxID_CANCEL;
		};
		Menu(frame, ID_VIEW_SETUP);
		s_ui.onModal = nullptr;
		HS_CHECK(s_ui.strAskTitle == U("拡張グラフ設定の読み込み") && doc.GetCfg().m_bLockScale);
		HS_CHECK(Tag(ext) != "A");		// 取消
		HS_CHECK(frame.GetSettings().GetHistory(HISTORY_GRP).size() == 1);
		auto	labels	= SubLabels();
		HS_CHECK(labels.size() == 3 && labels.back().EndsWith("a.grp"));
		HS_CHECK(Enabled(frame, ID_HISTORY_FIRST + HISTORY_GRP * HISTORY_MAX));

		// 履歴から開く。軸の固定は変えない。単位はもう一方にも効く
		doc.SetLockScale(false);
		frame.GetSettings().AddHistory(HISTORY_GRP, strGrpC);
		frame.OpenHistory(HISTORY_GRP, 1);
		HS_CHECK(Tag(ext) == "A" && !doc.GetCfg().m_bLockScale);
		HS_CHECK(line.GetContext().nTimeMode == ext.GetContext().nTimeMode);
		HS_CHECK(frame.GetSettings().GetHistory(HISTORY_GRP)[0] == strGrpC);		// 順は変えない
		Renders(ext);
		CaptureInPlace(frame, "ext_grp");
		Menu(frame, ID_VIEW_GRAPH_LINE_EXT);
		frame.OpenHistory(HISTORY_GRP, 0);
		HS_CHECK(Tag(line) == "C" && Tag(ext) == "A");
		doc.GetLines().Add(200);
		doc.NotifyLines();
		Renders(line);
		CaptureInPlace(frame, "ext_line");
		doc.GetLines().RemoveAll();
		doc.NotifyLines();

		// 右クリックメニュー
		wxContextMenuEvent	context(wxEVT_CONTEXT_MENU, line.GetId());
		context.SetEventObject(&line);
		line.GetEventHandler()->ProcessEvent(context);
		HS_CHECK(s_ui.pPopup == &line && s_ui.astrPopup.size() == 8);
		HS_CHECK(HasRun(std::vector<wxString>(s_ui.astrPopup.begin(), s_ui.astrPopup.end()),
			{ "グラフ表示設定(&S)...\tAlt+S", "グラフ表示制限", "表示(&V)", "図としてコピー\tCtrl+J",
			"SVGとして保存...", "-" }));
		HS_CHECK(s_ui.astrPopup[6].EndsWith("c.grp") && s_ui.astrPopup[7].EndsWith("a.grp"));

		// 通常グラフでは .cfg の履歴
		Menu(frame, ID_VIEW_GRAPH);
		labels = SubLabels();
		HS_CHECK(labels.size() == 3 && labels[2] == U("最新のﾌｧｲﾙ"));		// 履歴がなければ灰色の項目
		HS_CHECK(!Enabled(frame, ID_HISTORY_FIRST + HISTORY_GRP * HISTORY_MAX));

		// ないファイルは何も表示せずに履歴から消す
		Menu(frame, ID_VIEW_GRAPH_EXT);
		fs::remove(s_dir / "c.grp");
		frame.OpenHistory(HISTORY_GRP, 0);
		HS_CHECK(frame.GetSettings().GetHistory(HISTORY_GRP).size() == 1 && Tag(ext) == "A" && s_ui.astrMessage.empty());
		HS_CHECK(SubLabels().size() == 3);

		// データを開くと、既定の .grp(INI のフォルダー)を読み直す
		fs::copy_file(s_dir / "a.grp", ini.parent_path() / "default.grp", fs::copy_options::overwrite_existing);
		const fs::path	other	= s_dir / "b.grp";
		MakeGrp("b.grp", "B", 2);
		HS_CHECK(ext.LoadGrp(ToWx(other)));
		Menu(frame, ID_FILE_REOPEN);
		HS_CHECK(Tag(ext) == "B");
		frame.GetDoc().Clear();		// 同じファイルは読み直さないので、閉じてから開く
		HS_CHECK(frame.OpenFile(strFile) && Tag(ext) == "A");

		// 通常グラフの設定の画面の文字の大きさ=====================================================
		Menu(frame, ID_VIEW_GRAPH);
		s_ui.onModal = [](wxDialog& d)
		{
			std::vector<wxComboBox*>	apCombo;
			for (wxWindow* pChild : d.GetChildren())
			{
				if (auto* pCombo = dynamic_cast<wxComboBox*>(pChild))
				{
					apCombo.push_back(pCombo);
				}
			}
			HS_CHECK(apCombo.size() == 3);
			if (apCombo.size() == 3)
			{
				HS_CHECK(apCombo[0]->GetValue() == "9" && apCombo[1]->GetValue() == "11" && apCombo[2]->GetValue() == "20");
				apCombo[0]->SetValue("10");
				apCombo[1]->SetValue("14");
				apCombo[2]->SetValue("24");
			}
			Button(d, wxID_APPLY);
			return wxID_CANCEL;
		};
		Menu(frame, ID_VIEW_SETUP);
		s_ui.onModal = nullptr;
		const CAppSettings&	settings	= frame.GetSettings();
		HS_CHECK(settings.m_nFontSize == 100 && settings.m_nPrintFontSize == 140 && settings.m_nClipFontSize == 240);

		// 項目のドロップダウンのボタンと「表示」のチェックは、1回押すと働く==========================
		s_ui.onModal = [](wxDialog& d)
		{
			wxGrid*	pGrid	= nullptr;
			for (wxWindow* pChild : d.GetChildren())
			{
				pGrid = pGrid ? pGrid : dynamic_cast<wxGrid*>(pChild);
			}
			HS_CHECK(pGrid && pGrid->GetRowLabelSize() > 0);
			if (!pGrid)
			{
				return wxID_CANCEL;
			}
			// 項目の列(ドロップダウンの付いた列)を探す
			int	nCol	= 0;
			while (nCol < pGrid->GetNumberCols() - 1 && !pGrid->GetCellValue(0, nCol).StartsWith("1:"))
			{
				++nCol;
			}
			// 通知を組み立てず、マウスの入力から通す(通知の座標は、行見出しの幅を含む)
			const auto	Click	= [pGrid](int nRow, int nCol, int nFromRight)
			{
				const wxRect	cell	= pGrid->CellToRect(nRow, nCol);
				for (const wxEventTypeTag<wxMouseEvent>& type : { wxEVT_LEFT_DOWN, wxEVT_LEFT_UP })
				{
					wxMouseEvent	event(type);
					event.SetPosition(wxPoint(cell.GetRight() - nFromRight, cell.y + cell.height / 2));
					event.SetEventObject(pGrid->GetGridWindow());
					pGrid->GetGridWindow()->GetEventHandler()->ProcessEvent(event);
				}
				Pump();
			};
			const int	nButton	= wxSystemSettings::GetMetric(wxSYS_VSCROLL_X, pGrid);
			pGrid->SetGridCursor(1, 0);
			Click(0, nCol, nButton + 8);		// ボタンの左の文字の上は、選ぶだけ
			HS_CHECK(!pGrid->IsCellEditControlShown() && pGrid->GetGridCursorRow() == 0 && pGrid->GetGridCursorCol() == nCol);
			pGrid->SetGridCursor(1, 0);
			Click(0, nCol, nButton / 2);
			HS_CHECK(pGrid->IsCellEditControlShown());
			pGrid->DisableCellEditControl();
			// 「表示」のチェックは、ほかのセルにいても1回で切り替わる(旧版と同じ)
			const int		nCheck	= nCol - 1;
			const wxString	strOld	= pGrid->GetCellValue(1, nCheck);
			Click(1, nCheck, pGrid->GetColSize(nCheck) / 2);
			HS_CHECK((pGrid->GetCellValue(1, nCheck) == "1") != (strOld == "1"));
			return wxID_CANCEL;
		};
		Menu(frame, ID_VIEW_SETUP);
		s_ui.onModal = nullptr;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestPrint
	// [機能]	印刷、全域印刷、図のコピー、表の印刷を確かめる。印刷の内容は期待値の画像と比べる
	// [引数]	frame	: メインフレーム
	//			strFile	: データのファイル名
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestPrint(CMainFrame& frame, const wxString& strFile)
	{
		CMuFTDRDoc&	doc		= frame.GetDoc();
		const int	nPrint	= frame.GetSettings().m_nPrintFontSize;
		const int	nClip	= frame.GetSettings().m_nClipFontSize;

		// 通常グラフ。操作中の面と全域印刷
		Menu(frame, ID_VIEW_GRAPH_DUAL);
		doc.SetActiveGraph(GRAPH_UPPER);
		doc.SetRange(0, 5000);
		doc.SetActiveGraph(GRAPH_LOWER);
		doc.SetRange(1000, 3000);
		s_ui.nRun = 0;
		Menu(frame, ID_PRINT);
		int	nPages	= 0;
		HS_CHECK(s_ui.nRun == 1 && s_ui.nRunPages == 1 && s_ui.eOrientation == wxLANDSCAPE);
		HS_CHECK(Same(s_ui.imageFirst, ExpectGraph(doc, GRAPH_LOWER, nPrint, false, &nPages)));
		HS_CHECK(!Same(s_ui.imageFirst, ExpectGraph(doc, GRAPH_UPPER, nPrint, false, &nPages)));
		HS_CHECK(!Same(s_ui.imageFirst, ExpectGraph(doc, GRAPH_LOWER, 90, false, &nPages)));

		HS_CHECK(!Checked(frame, ID_PRINT_ALL));
		Menu(frame, ID_PRINT_ALL);
		HS_CHECK(Checked(frame, ID_PRINT_ALL) && frame.IsPrintAll(GRAPH_LOWER) && !frame.IsPrintAll(GRAPH_UPPER)
			&& !frame.IsPrintAll(GRAPH_SINGLE));
		Menu(frame, ID_PRINT);
		const wxImage	full	= ExpectGraph(doc, GRAPH_LOWER, nPrint, true, &nPages);
		HS_CHECK(nPages == 5 && s_ui.nRunPages == 5 && Same(s_ui.imageFirst, full));
		HS_CHECK(Same(s_ui.imageLast, ExpectGraph(doc, GRAPH_LOWER, nPrint, true, &nPages, 5)));
		HS_CHECK(doc.GetStart(GRAPH_LOWER) == 1000 && doc.GetEnd(GRAPH_LOWER) == 3000);
		doc.SetActiveGraph(GRAPH_UPPER);
		HS_CHECK(!Checked(frame, ID_PRINT_ALL));
		doc.SetActiveGraph(GRAPH_LOWER);

		// 取消とプリンターなし
		s_ui.bPrintOk	= false;
		s_ui.nRun		= 0;
		Menu(frame, ID_PRINT);
		HS_CHECK(s_ui.nRun == 0 && s_ui.astrMessage.empty());
		s_ui.bPrintOk	= true;
		s_ui.bPrinter	= false;
		const int	nDialog	= s_ui.nPrintDialog;
		for (const int nId : { static_cast<int>(ID_PRINT), static_cast<int>(ID_PRINT_PREVIEW), static_cast<int>(ID_PRINT_SETUP) })
		{
			s_ui.astrMessage.clear();
			Menu(frame, nId);
			HS_CHECK(s_ui.astrMessage.size() == 1);
		}
		HS_CHECK(s_ui.nRun == 0 && s_ui.nPrintDialog == nDialog);
		s_ui.astrMessage.clear();
		s_ui.bPrinter = true;

		// 印刷の画面を出している間は、ファイルを開けず、閉じられない
		s_ui.onPrintDialog = [&]
		{
			HS_CHECK(!frame.OpenFile(strFile) && !Enabled(frame, wxID_OPEN) && !frame.Close());
		};
		s_ui.nRun = 0;
		Menu(frame, ID_PRINT);
		s_ui.onPrintDialog = nullptr;
		HS_CHECK(s_ui.nRun == 1 && doc.GetStart(GRAPH_LOWER) == 1000 && Enabled(frame, wxID_OPEN));

		// 図のコピー
		s_ui.nPicture = 0;
		Menu(frame, ID_COPY_PICTURE);
		HS_CHECK(s_ui.nPicture == 1 && SamePicture(s_ui.abPicture, ExpectGraphPicture(doc, GRAPH_LOWER, nClip)));
		HS_CHECK(!SamePicture(s_ui.abPicture, ExpectGraphPicture(doc, GRAPH_UPPER, nClip)));

		// 詳細グラフ。Ctrl+C も図のコピー
		for (const int nViewMode : { HS_EXT_VIEW_NORMAL, HS_EXT_VIEW_READLINE })
		{
			Menu(frame, nViewMode == HS_EXT_VIEW_NORMAL ? ID_VIEW_GRAPH_EXT : ID_VIEW_GRAPH_LINE_EXT);
			CExtGraphView&				view	= frame.GetExtGraph(nViewMode);
			const CHsExtGraphContext	context	= Context(frame, nViewMode, 1000);
			CHsExtGraphPrintout			expect(view.GetGraph(), &doc.GetData(), context,
				wxString::FromUTF8(doc.GetPath().GetData()));
			s_ui.nRun = 0;
			Menu(frame, ID_PRINT);
			HS_CHECK(s_ui.nRun == 1 && s_ui.nRunPages == 1 && s_ui.eOrientation == wxLANDSCAPE);
			HS_CHECK(Same(s_ui.imageFirst, DrawPage(expect, 1)));
			const int	nPreview	= s_ui.nPreview;
			Menu(frame, ID_PRINT_PREVIEW);
			HS_CHECK(s_ui.nPreview == nPreview + 1 && s_ui.strPreviewTitle == U("印刷プレビュー - t.tmd"));
			CHsGraphPicture	picture;
			HS_CHECK(CreateExtGraphPicture(view.GetGraph(), &doc.GetData(), context, picture));
			// SVG の保存。取消は何も書かない
			const fs::path	svg	= s_dir / "graph.svg";
			fs::remove(svg);
			s_ui.strAsk.clear();
			Menu(frame, ID_EXT_SAVE_SVG);
			HS_CHECK(!fs::exists(svg));
			s_ui.strAsk = ToWx(svg);
			Menu(frame, ID_EXT_SAVE_SVG);
			CHsByteArray	abSvg;
			HS_CHECK(CreateExtGraphSvg(view.GetGraph(), &doc.GetData(), context, abSvg));
			HS_CHECK(ReadAll(svg) == std::string(reinterpret_cast<const char*>(abSvg.GetData()),
				static_cast<size_t>(abSvg.GetSize())));
			s_ui.strAsk.clear();
			for (const int nId : { static_cast<int>(ID_COPY_PICTURE), static_cast<int>(wxID_COPY) })
			{
				s_ui.nPicture = 0;
				s_ui.strClip.clear();
				Menu(frame, nId);
				HS_CHECK(s_ui.nPicture == 1 && s_ui.strClip.empty() && SamePicture(s_ui.abPicture, Bytes(HsTestVector(picture))));
			}
		}

		// 結果の表と情報の表。表のページだけ印刷する
		Menu(frame, ID_VIEW_RESULT);
		std::unique_ptr<CHsPrintout>	pResult(frame.NewPrintout());
		HS_CHECK(dynamic_cast<CHsTablePrintout*>(pResult.get()) != nullptr && !pResult->ForcesLandscape());
		s_ui.nRun = 0;
		Menu(frame, ID_PRINT);
		HS_CHECK(s_ui.nRun == 1 && s_ui.eOrientation == wxLANDSCAPE);		// 用紙の向きは起動時の設定のまま
		Menu(frame, ID_VIEW_INFO);
		for (const int nPage : { INFO_FILE, INFO_CHANNEL, INFO_SAVE, INFO_SAVE_CHANNEL })
		{
			frame.GetInfo().SelectPage(nPage);
			HS_CHECK(Enabled(frame, ID_PRINT) == (nPage != INFO_SAVE));
			s_ui.nRun = 0;
			Menu(frame, ID_PRINT);
			HS_CHECK(s_ui.nRun == (nPage != INFO_SAVE ? 1 : 0));
		}

		// 編集中のセルは確定してから印刷する
		frame.GetInfo().SelectPage(INFO_CHANNEL);
		wxGrid&	grid	= frame.GetInfo().GetGrid(INFO_CHANNEL).GetGrid();
		bool	bEdited	= false;
		for (int nCol = 0; nCol < grid.GetNumberCols() && !bEdited; ++nCol)
		{
			grid.SetGridCursor(1, nCol);
			if (grid.IsReadOnly(1, nCol))
			{
				continue;
			}
			grid.EnableCellEditControl(true);
			wxGridCellEditor*	pEditor	= grid.GetCellEditor(1, nCol);
			wxTextCtrl*			pText	= wxDynamicCast(pEditor->GetWindow(), wxTextCtrl);
			pEditor->DecRef();
			if (pText)
			{
				pText->SetValue("edited");
				s_ui.nRun = 0;
				Menu(frame, ID_PRINT);
				HS_CHECK(s_ui.nRun == 1 && !grid.IsCellEditControlEnabled() && grid.GetCellValue(1, nCol) == "edited");
				bEdited = true;
			}
		}
		HS_CHECK(bEdited);
		doc.SetModified(false);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestPreviewWindow
	// [機能]	実際のプレビューの窓を確かめる。ボタン、ページ、拡大、開いている間の制限、閉じ方
	//			プリンターのない端末では省略する
	// [引数]	frame	: メインフレーム
	//			strFile	: データのファイル名
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestPreviewWindow(CMainFrame& frame, const wxString& strFile)
	{
		Menu(frame, ID_VIEW_GRAPH);
		s_ui.bRealPreview	= true;
		s_ui.astrMessage.clear();
		Menu(frame, ID_PRINT_PREVIEW);
		s_ui.bRealPreview	= false;
		// プレビューの部品を探す
		CHsPreviewPanel*	pPreview	= nullptr;
		for (wxWindow* pChild : frame.GetChildren())
		{
			if (auto* p = dynamic_cast<CHsPreviewPanel*>(pChild))
			{
				pPreview = p;
			}
		}
		if (!pPreview)
		{
			std::printf("skip: no printer\n");
			s_ui.astrMessage.clear();
			return;
		}
		Pump();
		// ボタンを探す、押す、ページの表示を読む処理-----------------------------------------------
		const auto	Button	= [&pPreview](int nId) { return static_cast<wxButton*>(pPreview->FindWindow(nId)); };
		const auto	Click	= [&](int nId)
		{
			wxCommandEvent	event(wxEVT_BUTTON, nId);
			Button(nId)->GetEventHandler()->ProcessEvent(event);
			Pump();
		};
		const auto	Status	= [&frame] { return frame.GetStatusBar()->GetStatusText(0); };
		// メインウィンドウの中に、旧版の文字のボタン
		HS_CHECK(!frame.GetMenuBar() && pPreview->GetSize() == frame.GetClientSize());
		const std::pair<int, const char*>	aName[]	=
		{
			{ wxID_PREVIEW_PRINT, "印刷(&P)..." }, { wxID_PREVIEW_NEXT, "次ﾍﾟｰｼﾞ(&N)" }, { wxID_PREVIEW_PREVIOUS, "前ﾍﾟｰｼﾞ(&V)" },
			{ CHsPreviewPanel::ID_PAGES, "2 ﾍﾟｰｼﾞ(&T)" }, { wxID_PREVIEW_ZOOM_IN, "拡大(&I)" },
			{ wxID_PREVIEW_ZOOM_OUT, "縮小(&O)" }, { wxID_PREVIEW_CLOSE, "閉じる(&C)" },
		};
		for (const auto& [nId, pszName] : aName)
		{
			HS_CHECK(Button(nId) && Button(nId)->GetLabel() == U(pszName));
		}
		HS_CHECK(Status() == U("ﾍﾟｰｼﾞ 1"));
		HS_CHECK(!Button(wxID_PREVIEW_PREVIOUS)->IsEnabled() && !Button(wxID_PREVIEW_ZOOM_OUT)->IsEnabled()
			&& Button(wxID_PREVIEW_ZOOM_IN)->IsEnabled());
		pPreview->GetCanvas().Update();
		CaptureInPlace(frame, "preview");

		// 拡大は3段。用紙のクリックでも拡大し、最大の次は全体に戻る
		const auto	Press	= [](wxWindow& window, int x, int y)
		{
			wxMouseEvent	event(wxEVT_LEFT_DOWN);
			event.SetPosition(wxPoint(x, y));
			window.GetEventHandler()->ProcessEvent(event);
		};
		// 拡大と縮小-------------------------------------------------------------------------------
		Click(wxID_PREVIEW_ZOOM_IN);
		HS_CHECK(pPreview->GetZoom() == CHsPreviewPanel::ZOOM_MIDDLE && !Button(CHsPreviewPanel::ID_PAGES)->IsEnabled());
		Click(wxID_PREVIEW_ZOOM_IN);
		HS_CHECK(pPreview->GetZoom() == CHsPreviewPanel::ZOOM_IN && !Button(wxID_PREVIEW_ZOOM_IN)->IsEnabled());
		const wxSize	size	= pPreview->GetCanvas().GetClientSize();
		Press(pPreview->GetCanvas(), size.x / 2, size.y / 2);
		HS_CHECK(pPreview->GetZoom() == CHsPreviewPanel::ZOOM_OUT);
		Press(pPreview->GetCanvas(), size.x / 2, size.y / 2);
		HS_CHECK(pPreview->GetZoom() == CHsPreviewPanel::ZOOM_MIDDLE);
		Click(wxID_PREVIEW_ZOOM_OUT);
		HS_CHECK(pPreview->GetZoom() == CHsPreviewPanel::ZOOM_OUT);

		// 開いている間は、データを変えない。ファイルのドロップも受けない
		const uint64_t	nSerial	= frame.GetDoc().GetDataSerial();
		HS_CHECK(!frame.OpenFile(strFile) && !Enabled(frame, wxID_OPEN));
		wxArrayString	astrDrop;
		astrDrop.Add(strFile);
		static_cast<wxFileDropTarget*>(frame.GetDropTarget())->OnDropFiles(0, 0, astrDrop);
		Pump();
		Menu(frame, ID_FILE_REOPEN);
		HS_CHECK(frame.GetDoc().GetDataSerial() == nSerial);

		// 窓を閉じる操作は、旧版と同じくプレビューだけを閉じる
		HS_CHECK(!frame.Close() && frame.GetMenuBar());
		Pump();
		HS_CHECK(Enabled(frame, wxID_OPEN) && frame.OpenFile(strFile));
		Pump();
		HS_CHECK(s_ui.astrMessage.empty());

		// Esc でも閉じる。「印刷」はプレビューを閉じてから印刷の手順を通る
		for (const bool bPrint : { false, true })
		{
			// 2回目は、何ページもある結果の表
			Menu(frame, bPrint ? ID_VIEW_RESULT : ID_VIEW_GRAPH);
			s_ui.bRealPreview	= true;
			Menu(frame, ID_PRINT_PREVIEW);
			s_ui.bRealPreview	= false;
			// 閉じた後の部品が残っていることがあるので、閉じていないものを探す
			pPreview = nullptr;
			for (wxWindow* pChild : frame.GetChildren())
			{
				auto*	p	= dynamic_cast<CHsPreviewPanel*>(pChild);
				if (p && !p->IsClosed())
				{
					pPreview = p;
				}
			}
			HS_CHECK(pPreview && !frame.GetMenuBar());
			if (!pPreview)
			{
				return;
			}
			const int	nDialog	= s_ui.nPrintDialog;
			if (bPrint)
			{
				// 2ページ表示は設定に覚える。次のページは1つずつ進む
				const auto	Status	= [&frame] { return frame.GetStatusBar()->GetStatusText(0); };
				HS_CHECK(Button(CHsPreviewPanel::ID_PAGES)->IsEnabled());
				Click(CHsPreviewPanel::ID_PAGES);
				HS_CHECK(pPreview->GetShownPages() == 2 && frame.GetSettings().m_nPreviewPages == 2
					&& Button(CHsPreviewPanel::ID_PAGES)->GetLabel() == U("1 ﾍﾟｰｼﾞ(&T)") && Status() == U("ﾍﾟｰｼﾞ 1-2"));
				Click(wxID_PREVIEW_NEXT);
				HS_CHECK(pPreview->GetCurrentPage() == 2 && Status() == U("ﾍﾟｰｼﾞ 2-3"));
				wxKeyEvent	key(wxEVT_CHAR_HOOK);
				key.m_keyCode = WXK_PAGEUP;
				pPreview->GetEventHandler()->ProcessEvent(key);
				HS_CHECK(pPreview->GetCurrentPage() == 1);
				Click(CHsPreviewPanel::ID_PAGES);
				HS_CHECK(pPreview->GetShownPages() == 1 && frame.GetSettings().m_nPreviewPages == 1
					&& Status() == U("ﾍﾟｰｼﾞ 1"));
				Click(wxID_PREVIEW_PRINT);
			}
			else
			{
				wxKeyEvent	key(wxEVT_CHAR_HOOK);
				key.m_keyCode = WXK_ESCAPE;
				pPreview->GetEventHandler()->ProcessEvent(key);
				Pump();
			}
			HS_CHECK(frame.GetMenuBar() && Enabled(frame, wxID_OPEN) && s_ui.nPrintDialog == nDialog + (bPrint ? 1 : 0));
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestIni
	// [機能]	INI の往復と、旧版のキーを確かめる
	// [引数]	ini		: 設定ファイルのパス
	//			strFile	: データのファイル名
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestIni(const fs::path& ini, const wxString& strFile)
	{
		// 保存された内容と読み直し-----------------------------------------------------------------
		const std::string	str	= ReadAll(ini);
		HS_CHECK(str.find("[Recent Extended Graph Condition File List]") != std::string::npos);
		HS_CHECK(str.find("Print=140") != std::string::npos && str.find("Clipboard=240") != std::string::npos
			&& str.find("Display=100") != std::string::npos);
		const CAppSettings	settings(ToWx(ini));
		HS_CHECK(settings.m_nPrintFontSize == 140 && settings.m_nClipFontSize == 240 && settings.m_nFontSize == 100);
		HS_CHECK(settings.GetHistory(HISTORY_GRP).size() == 1 && settings.GetHistory(HISTORY_GRP)[0].EndsWith("a.grp"));

		// 印刷プレビューのページ数は、旧版のキーに保存する
		const fs::path	two	= s_dir / "two.ini";
		std::ofstream(two, std::ios::binary) << "[Settings]\r\nPreviewPages=2\r\n";
		const CAppSettings	pages(ToWx(two));
		HS_CHECK(pages.m_nPreviewPages == 2 && settings.m_nPreviewPages == 1);
		HS_CHECK(pages.Save() && ReadAll(two).find("PreviewPages=2") != std::string::npos);

		// 範囲の外の大きさは使わない
		const fs::path	bad	= s_dir / "bad.ini";
		std::ofstream(bad, std::ios::binary) << "[Graph Font Size]\r\nPrint=5\r\nClipboard=2000\r\n";
		const CAppSettings	other(ToWx(bad));
		HS_CHECK(other.m_nPrintFontSize == 110 && other.m_nClipFontSize == 200);

		// 次の起動でも同じ。全域印刷は保存しない
		CMainFrame*	pFrame	= new CMainFrame(ToWx(ini));
		HS_CHECK(!pFrame->IsPrintAll(GRAPH_LOWER));
		HS_CHECK(pFrame->GetExtGraph(HS_EXT_VIEW_NORMAL).GetGraph().m_aSeries[0].strTag.Compare("A") == 0);
		HS_CHECK(pFrame->OpenFile(strFile));
		pFrame->Destroy();
		Pump();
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
		// 一時フォルダー、データ、メインフレームの準備---------------------------------------------
		s_dir = fs::temp_directory_path() / HsTestTempName(u8"hs_ui_m8_");
		fs::remove_all(s_dir);
		fs::create_directories(s_dir / "ini");
		const fs::path	ini		= s_dir / "ini" / "MuFTDR.ini";
		const wxString	strFile	= MakeTmd("main", 10000);
		CMainFrame*	pFrame	= new CMainFrame(ToWx(ini));
		pFrame->SetClientSize(pFrame->FromDIP(wxSize(900, 600)));
		pFrame->Move(-30000, -30000);
		pFrame->ShowWithoutActivating();
		Pump();
		// 画面の試験を順に実行---------------------------------------------------------------------
		std::printf("-- Menus\n");
		TestMenus(*pFrame);
		std::printf("-- Enable\n");
		TestEnable(*pFrame, strFile);
		std::printf("-- StartAndRender\n");
		TestStartAndRender(*pFrame, strFile);
		std::printf("-- GrpAndSetup\n");
		TestGrpAndSetup(*pFrame, strFile, ini);
		std::printf("-- Print\n");
		TestPrint(*pFrame, strFile);
		std::printf("-- PreviewWindow\n");
		TestPreviewWindow(*pFrame, strFile);
		// 設定を保存して閉じてから、INI を確かめる-------------------------------------------------
		pFrame->SaveSettings();
		pFrame->Destroy();
		Pump();
		std::printf("-- Ini\n");
		TestIni(ini, strFile);
		HS_CHECK(s_ui.astrMessage.empty());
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
//			argv	: 引数。--png <フォルダー> で画面の画像を保存する
// [戻値]	0:全部成功、1:失敗あり、または初期化の失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int main(int argc, char** argv)
{
	return HsTestGuiMain(argc, argv, s_ui, RunTests);
}
