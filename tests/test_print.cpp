//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	test_print.cpp
//	目的		:	印刷、プレビュー、図としてのコピーの試験。
//					プリンターへの印刷、印刷の画面の表示、クリップボードの書換えはしない(HsUi を差し替える)
//					--png <フォルダー> : 印刷の用紙の画像を書き出す
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <fstream>
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include <wx/dataobj.h>
#include <wx/clipbrd.h>
#include <wx/app.h>
#include <wx/bitmap.h>
#include <wx/dcmemory.h>
#include <wx/frame.h>
#include <wx/grid.h>
#include <wx/image.h>
#include <wx/log.h>
#include <wx/scopedptr.h>
#include <wx/settings.h>
#ifdef _WIN32
#include <wx/msw/wrapwin.h>
#endif

#include "GraphRenderer.h"
#include "HsTest.h"
#include "HsTestGui.h"
#include "HsTestTmd.h"
#include "HsTestUi.h"
#include "PrintTable.h"
#include "Printing.h"
#include "TableGrid.h"
#include "UiHost.h"
#include "platform/HsPlatformApp.h"

namespace fs = std::filesystem;

// ファイル名を取り出す試験に使うパス
#ifdef _WIN32
constexpr char	SAMPLE_PATH[]	= "C:\\data\\folder\\sample.tmd";
#else
constexpr char	SAMPLE_PATH[]	= "/data/folder/sample.tmd";
#endif

namespace
{
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	プリンターと画面に触れる操作を記録する、試験用の差し替え
	// [備考]	戻す結果は、下のメンバー変数で指定する
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CTestUi : public CUiHost
	{
	public:
		void Message(wxWindow*, const wxString& str, long) override		{ astrMessage.Add(str);	}
		bool IsPrinterReady(const wxPrintData& data) override
		{
			return bRealPrinter ? CUiHost::IsPrinterReady(data) : bReady;
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CTestUi::ShowPrintDialog
		// [機能]	印刷の画面を表示せず、渡された内容を記録して、指定した向きと部数に書き換える
		// [引数]	data	: 印刷の画面の内容
		// [戻値]	true:OK、false:取消(bDialogOk の値)
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		bool ShowPrintDialog(wxWindow*, wxPrintDialogData& data) override
		{
			++nDialog;
			eDialogOrientation	= data.GetPrintData().GetOrientation();
			nDialogMaxPage		= data.GetMaxPage();
			strDialogPrinter	= data.GetPrintData().GetPrinterName();
			if (bPortraitInDialog)
			{
				data.GetPrintData().SetOrientation(wxPORTRAIT);
			}
			data.GetPrintData().SetNoCopies(nDriverCopies);
			data.SetNoCopies(nAppCopies);
			return bDialogOk;
		}
		bool ShowPageSetup(wxWindow*, wxPageSetupDialogData& data) override
		{
			data.GetPrintData().SetOrientation(wxPORTRAIT);
			return bDialogOk;
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CTestUi::RunPrinter
		// [機能]	印刷せず、向きと部数を記録して、ページ数を求めるところまでを画像のDCで行う
		// [引数]	printout	: 印刷の内容
		//			data		: 印刷の設定
		// [戻値]	eError の値
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		wxPrinterError RunPrinter(wxWindow*, wxPrintout& printout, wxPrintDialogData& data) override
		{
			++nRun;
			eRunOrientation	= data.GetPrintData().GetOrientation();
			nRunCopies		= data.GetNoCopies();
			// 印刷の手順のうち、ページ数を求めるところまでを画像のDCで行う
			wxBitmap	bitmap(100, 100, 24);
			wxMemoryDC	dc(bitmap);
			printout.SetPPIPrinter(150, 150);
			printout.SetPageSizePixels(1650, 1150);
			printout.SetDC(&dc);
			printout.OnPreparePrinting();
			int	nMin = 0, nMax = 0, nFrom = 0, nTo = 0;
			printout.GetPageInfo(&nMin, &nMax, &nFrom, &nTo);
			nRunPages = nMax;
			printout.SetDC(nullptr);
			if (bPaperInRun)		// 印刷の途中で出る画面で、用紙を選んだことにする
			{
				data.GetPrintData().SetPaperId(wxPAPER_A3);
			}
			return eError;
		}
		void ShowPreview(wxWindow*, wxPrintPreview* pPreview, const wxString& strTitle) override
		{
			++nPreview;
			pLastPreview.reset(pPreview);
			strPreviewTitle = strTitle;
		}
		bool SetClipboardPicture(wxWindow*, const CHsGraphPicture& picture) override
		{
			++nClip;
			abClip = HsTestVector(picture);
			return bClipOk;
		}

		wxArrayString				astrMessage;																		// 表示したメッセージ
		wxScopedPtr<wxPrintPreview>	pLastPreview;																		// 最後に表示を求められたプレビュー
		wxString					strPreviewTitle;																	// プレビューの題名
		CHsByteArray				abClip;																				// 最後にコピーした図(EMF)
		wxPrinterError				eError				= wxPRINTER_NO_ERROR;											// 印刷の実行の結果にする値
		wxPrintOrientation			eDialogOrientation	= wxPORTRAIT;													// 印刷の画面に渡された向き
		wxPrintOrientation			eRunOrientation		= wxPORTRAIT;													// 印刷の実行に渡された向き
		int							nDialog = 0, nRun = 0, nPreview = 0, nClip = 0;										// 印刷の画面、印刷の実行、プレビュー、コピーの回数
		wxString					strDialogPrinter;																	// 印刷の画面に渡されたプリンターの名前
		int							nDialogMaxPage = 0, nRunCopies = 0, nRunPages = 0;									// 印刷の画面の最大ページ、実行の部数とページ数
		int							nDriverCopies = 1, nAppCopies = 1;													// 印刷の画面で設定する、プリンター側と画面側の部数
		bool						bReady = true, bRealPrinter = false, bDialogOk = true, bPortraitInDialog = false;	// プリンターの有無、実際の確認を使う、画面の結果、画面で縦にする
		bool						bPaperInRun = false;																// 印刷の途中の画面で用紙を選ぶ
		bool						bClipOk = true;																		// コピーの結果
	};

	CTestUi		s_ui;		// 差し替える画面の操作
	fs::path	s_dir;		// 作業用のフォルダー
	fs::path	s_dirPng;	// 画像を書き出すフォルダー、空なら書き出さない

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Utf8
	// [機能]	パスを UTF-8 の文字列にする
	// [引数]	path	: パス
	// [戻値]	UTF-8 の文字列
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string Utf8(const fs::path& path)
	{
		const std::u8string	str	= path.u8string();
		return std::string(str.begin(), str.end());
	}

	// 画像=========================================================================================
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	IsColour
	// [機能]	画素が指定した色かを調べる
	// [引数]	image	: 画像
	//			x		: 画素の横の位置
	//			y		: 画素の縦の位置
	//			r		: 赤(0～255)
	//			g		: 緑(0～255)
	//			b		: 青(0～255)
	// [戻値]	true:同じ色
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool IsColour(const wxImage& image, int x, int y, int r, int g, int b)
	{
		return image.GetRed(x, y) == r && image.GetGreen(x, y) == g && image.GetBlue(x, y) == b;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	IsWhite
	// [機能]	矩形の中がすべて白かを調べる
	// [引数]	image	: 画像
	//			rect	: 調べる範囲(画素)
	// [戻値]	true:すべて白
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool IsWhite(const wxImage& image, const wxRect& rect)
	{
		for (int y = rect.y; y < rect.y + rect.height; ++y)
		{
			for (int x = rect.x; x < rect.x + rect.width; ++x)
			{
				if (!IsColour(image, x, y, 255, 255, 255))
				{
					return false;
				}
			}
		}
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Bounds
	// [機能]	条件に合う画素を囲む矩形を求める
	// [引数]	area	: 調べる範囲
	//			pred	: 画素 (x, y) が条件に合うかを返す関数
	// [戻値]	囲む矩形、合う画素がなければ空
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxRect Bounds(const wxRect& area, const std::function<bool(int, int)>& pred)
	{
		int	x0 = INT32_MAX, y0 = INT32_MAX, x1 = -1, y1 = -1;
		for (int y = area.y; y < area.y + area.height; ++y)
		{
			for (int x = area.x; x < area.x + area.width; ++x)
			{
				if (pred(x, y))
				{
					x0 = std::min(x0, x);
					y0 = std::min(y0, y);
					x1 = std::max(x1, x);
					y1 = std::max(y1, y);
				}
			}
		}
		return x1 < 0 ? wxRect() : wxRect(x0, y0, x1 - x0 + 1, y1 - y0 + 1);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	RedBounds
	// [機能]	赤(255, 0, 0)の画素を囲む矩形を求める
	// [引数]	image	: 画像
	//			area	: 調べる範囲
	// [戻値]	囲む矩形、赤の画素がなければ空
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxRect RedBounds(const wxImage& image, const wxRect& area)
	{
		return Bounds(area, [&](int x, int y) { return IsColour(image, x, y, 255, 0, 0); });
	}

	// 印刷の手順を画像のDCで行う===================================================================
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	試験で使う用紙(大きさと解像度)
	//-----------------------------------------------------------------------------------------------------------------
	struct CPaper
	{
		wxSize	sizePage;	// 印字範囲の画素数
		int		nPpi;		// 解像度(dpi)

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CPaper::Attach
		// [機能]	印刷の内容に、用紙の解像度、大きさ、DC を設定する
		// [引数]	printout	: 印刷の内容
		//			dc			: 描く先
		// [戻値]	なし
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void Attach(wxPrintout& printout, wxDC& dc) const
		{
			printout.SetPPIScreen(96, 96);
			printout.SetPPIPrinter(nPpi, nPpi);
			printout.SetPageSizePixels(sizePage.x, sizePage.y);
			printout.SetDC(&dc);
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CPaper::Draw
		// [機能]	1ページを画像に描く
		// [引数]	printout	: 印刷の内容
		//			nPage		: ページ番号(1 から)
		// [戻値]	描いた画像
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		wxImage Draw(CHsPrintout& printout, int nPage) const
		{
			wxBitmap	bitmap(sizePage.x, sizePage.y, 24);
			{
				wxMemoryDC	dc(bitmap);
				dc.SetBackground(*wxWHITE_BRUSH);
				dc.Clear();
				Attach(printout, dc);
				printout.OnPreparePrinting();
				HS_CHECK(printout.OnPrintPage(nPage));
				printout.SetDC(nullptr);
			}
			return bitmap.ConvertToImage();
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CPaper::Prepare
		// [機能]	描かずに、印刷の準備(ページ分け)だけを行う
		// [引数]	printout	: 印刷の内容
		// [戻値]	なし
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void Prepare(CHsPrintout& printout) const
		{
			wxBitmap	bitmap(10, 10, 24);
			wxMemoryDC	dc(bitmap);
			Attach(printout, dc);
			printout.OnPreparePrinting();
			printout.SetDC(nullptr);
		}
	};

	const CPaper	A4_150	= { wxSize(1650, 1150), 150 };		// A4横の印字範囲にほぼ相当

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SavePng
	// [機能]	画像を PNG で書き出す。--png の指定がなければ何もしない
	// [引数]	image	: 画像
	//			pszName	: ファイル名
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void SavePng(const wxImage& image, const char* pszName)
	{
		if (!s_dirPng.empty())
		{
			HS_CHECK(image.SaveFile(wxString::FromUTF8(Utf8(s_dirPng / pszName).c_str()), wxBITMAP_TYPE_PNG));
		}
	}

	// 通常グラフ===================================================================================
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestPages
	// [機能]	通常グラフの印刷のページ数、各ページの範囲、用紙の中の矩形を確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestPages()
	{
		int64_t	nFrom = -1, nTo = -1;
		// 表示中の範囲と全域印刷-------------------------------------------------------------------
		HS_CHECK(HsGraphPrintPages(1001, 100, 400, false) == 1);
		HS_CHECK(HsGraphPrintRange(1001, 100, 400, false, 1, nFrom, nTo) && nFrom == 100 && nTo == 400);
		// 全域印刷はデータの先頭から。端数のページがある
		HS_CHECK(HsGraphPrintPages(1001, 100, 400, true) == 4);
		HS_CHECK(HsGraphPrintRange(1001, 100, 400, true, 1, nFrom, nTo) && nFrom == 0 && nTo == 300);
		HS_CHECK(HsGraphPrintRange(1001, 100, 400, true, 4, nFrom, nTo) && nFrom == 900 && nTo == 1200);
		HS_CHECK(!HsGraphPrintRange(1001, 100, 400, true, 5, nFrom, nTo));
		HS_CHECK(!HsGraphPrintRange(1001, 100, 400, true, 0, nFrom, nTo));
		HS_CHECK(HsGraphPrintPages(1001, 0, 250, true) == 4 && HsGraphPrintPages(1002, 0, 250, true) == 5);
		// 1ページで足りれば表示中の範囲------------------------------------------------------------
		HS_CHECK(HsGraphPrintPages(1001, 0, 1000, true) == 1);
		HS_CHECK(HsGraphPrintRange(1001, 0, 1000, true, 1, nFrom, nTo) && nFrom == 0 && nTo == 1000);
		// 幅0、データ1点、データなし---------------------------------------------------------------
		HS_CHECK(HsGraphPrintPages(1001, 5, 5, true) == 1);
		HS_CHECK(HsGraphPrintRange(1001, 5, 5, true, 1, nFrom, nTo) && nFrom == 5 && nTo == 5);
		HS_CHECK(HsGraphPrintPages(1, 0, 0, true) == 1 && HsGraphPrintPages(0, 0, 0, true) == 1);
		// 巨大なデータ-----------------------------------------------------------------------------
		constexpr int64_t	HUGE_STEPS	= 4000000000000000001;
		HS_CHECK(HsGraphPrintPages(HUGE_STEPS, 0, 1, true) == HUGE_STEPS - 1);
		HS_CHECK(HsGraphPrintRange(HUGE_STEPS, 0, 1, true, HUGE_STEPS - 1, nFrom, nTo) && nTo == HUGE_STEPS - 1);
		HS_CHECK(HsGraphPrintRect(wxSize(1650, 1150), 254) == wxRect(0, 100, 1650, 1050));
		HS_CHECK(HsGraphPrintRect(wxSize(100, 5), 600).height == 0);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	RedSeries
	// [機能]	2番目のチャンネルを 0～1000 の範囲にした表示の設定を作る
	// [引数]	mf	: データ
	// [戻値]	表示の設定
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	CHsLineChartCfgArray RedSeries(const CHsDataMF& mf)
	{
		CHsLineChartCfgArray	cfg;
		cfg.AssignChannels(mf);
		cfg[1].m_dFrom	= 0.0;
		cfg[1].m_dTo	= 1000.0;
		cfg[1].m_dTick	= 0.0;
		cfg.m_dwColorBG	= 0x0000FF;		// 印刷では塗らない
		return cfg;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	LoadSteps
	// [機能]	nBlock 点ごとに値の変わるデータを作って読む
	// [引数]	mf		: 読み込み先
	//			nSteps	: ステップ数
	//			nBlock	: 同じ値が続く点数
	// [戻値]	true:成功
	// [備考]	値は 200、400、600、800 で、800 より先は変わらない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool LoadSteps(CHsDataMF& mf, int nSteps, int nBlock)
	{
		std::vector<uint16_t>	data(static_cast<size_t>(nSteps));
		for (int i = 0; i < nSteps; ++i)
		{
			data[static_cast<size_t>(i)] = static_cast<uint16_t>(200 + 200 * std::min(i / nBlock, 3));
		}
		return HsTestLoadU16(mf, s_dir, { HsTestInfo("A") }, data);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FontPixel
	// [機能]	文字の高さの画素数を返す
	// [引数]	font	: フォント
	// [戻値]	画素数
	// [備考]	GTK の GetPixelSize は行の高さを返すので、ポイント数から求める
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int FontPixel(const wxFont& font)
	{
#ifdef _WIN32
		return std::abs(font.GetPixelSize().y);
#else
		return static_cast<int>(std::lround(font.GetFractionalPointSize() * wxGetDisplayPPI().y / 72.0));
#endif
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestPixelFont
	// [機能]	画面の倍率が100%を超えても、指定した画素数の文字になることを確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestPixelFont()
	{
		const wxFont	font	= wxSystemSettings::GetFont(wxSYS_DEFAULT_GUI_FONT);
		wxBitmap		bitmap(400, 200, 24);
		wxMemoryDC		dc(bitmap);
		for (const int nPixel : { 9, 12, 15, 18, 46, 92 })
		{
			HsSetPixelFont(dc, font, nPixel);
			HS_CHECK(FontPixel(dc.GetFont()) == nPixel);
			HsSetPixelFont(dc, font.Bold(), nPixel);
			HS_CHECK(FontPixel(dc.GetFont()) == nPixel);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestGraphPrint
	// [機能]	通常グラフの印刷の画像(余白、値の位置、ファイル名、複製、極端な指定)を確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestGraphPrint()
	{
		// 全点を描く場合と、間引く場合-------------------------------------------------------------
		for (const int nUnit : { 1, 100 })
		{
			CHsDataMF	mf;
			HS_CHECK(LoadSteps(mf, 1000 * nUnit + 1, 300 * nUnit));
			const CHsLineChartCfgArray	cfg	= RedSeries(mf);
			SRenderOption	option;
			option.nFontSize = HS_PRINT_FONT_SIZE;
			CHsGraphPrintout	printout(mf, cfg, 100 * nUnit, 400 * nUnit, option, SAMPLE_PATH, true);
			HS_CHECK(printout.GetTitle() == "sample.tmd" && printout.ForcesLandscape() && !printout.IsEmpty());
			// ページごとに、枠と値の位置を確認-----------------------------------------------------
			const wxRect	rect	= HsGraphPrintRect(A4_150.sizePage, A4_150.nPpi);
			HS_CHECK(rect.y == 59);
			for (int nPage = 1; nPage <= 4; ++nPage)
			{
				const wxImage	image	= A4_150.Draw(printout, nPage);
				HS_CHECK(printout.GetPageCount() == 4);
				// 上の余白は白、枠は余白の下。背景は塗らない
				HS_CHECK(IsWhite(image, wxRect(0, 0, rect.width, rect.y - 1)));
				HS_CHECK(IsColour(image, rect.width / 2, rect.y, 0, 0, 0));
				HS_CHECK(IsColour(image, rect.width / 2 + 3, rect.y + rect.height / 2, 255, 255, 255));
				// ページの値は1つ(境目の1点を除く)。高さで区別する
				const int		nProbe	= rect.width / 6;
				const wxRect	red		= RedBounds(image, wxRect(nProbe, rect.y, 2, rect.height));
				const double	dValue	= 200.0 * nPage;
				const double	dPlot	= rect.height - 30.0;		// 下部の文字の帯を除く高さ(およそ)
				HS_CHECK(red.height > 0 && std::abs(red.y - (rect.y + dPlot * (1.0 - dValue / 1000.0))) < 12);
				// 最後のページは、データの後ろを空ける
				const wxRect	all		= RedBounds(image, rect);
				const int		nRight	= all.x + all.width;
				if (nPage < 4)
				{
					HS_CHECK(nRight > rect.width - 4);
				}
				else
				{
					HS_CHECK(std::abs(nRight - rect.width / 3) < 6);
				}
				if (nUnit == 100 && nPage == 4)
				{
					SavePng(image, "graph_full_last_synthetic.png");
				}
			}
		}
		// 下部の中央にファイル名-------------------------------------------------------------------
		CHsDataMF	mf;
		HS_CHECK(LoadSteps(mf, 1001, 300));
		const CHsLineChartCfgArray	cfg	= RedSeries(mf);
		CHsGraphPrintout	with(mf, cfg, 0, 1000, SRenderOption(), "C:\\data\\sample.tmd", false);
		CHsGraphPrintout	without(mf, cfg, 0, 1000, SRenderOption(), wxString(), false);
		const wxImage	imageWith		= A4_150.Draw(with, 1);
		const wxImage	imageWithout	= A4_150.Draw(without, 1);
		const wxRect	diff	= Bounds(wxRect(A4_150.sizePage), [&](int x, int y)
		{
			return imageWith.GetRed(x, y) != imageWithout.GetRed(x, y);
		});
		HS_CHECK(diff.height > 0 && diff.y > A4_150.sizePage.y - 40);
		HS_CHECK(std::abs(diff.x + diff.width / 2 - A4_150.sizePage.x / 2) < 6);
		// 複製は同じ内容---------------------------------------------------------------------------
		const wxScopedPtr<CHsPrintout>	pClone(with.Clone());
		const wxImage	imageClone	= A4_150.Draw(*pClone, 1);
		HS_CHECK(std::memcmp(imageClone.GetData(), imageWith.GetData(), static_cast<size_t>(A4_150.sizePage.x) * A4_150.sizePage.y * 3) == 0);
		// データなし、範囲外の指定、極端な用紙-----------------------------------------------------
		const CHsDataMF		empty;
		CHsGraphPrintout	none(empty, cfg, 0, 100, SRenderOption(), wxString(), true);
		HS_CHECK(none.IsEmpty());
		A4_150.Draw(none, 1);
		CHsGraphPrintout	wide(mf, cfg, -100, 1000000, SRenderOption(), wxString(), true);
		A4_150.Draw(wide, 1);
		HS_CHECK(wide.GetPageCount() == 1);
		const CPaper	tiny	= { wxSize(3, 3), 1200 };
		tiny.Draw(wide, 1);
		CHsGraphPrintout	narrow(mf, cfg, 7, 7, SRenderOption(), wxString(), true);
		A4_150.Draw(narrow, 1);
		HS_CHECK(narrow.GetPageCount() == 1);
	}

	// 詳細グラフ===================================================================================
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	OneLayer
	// [機能]	1段、1系列の詳細グラフの定義を作る
	// [引数]	なし
	// [戻値]	詳細グラフの定義
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	CHsExtGraph OneLayer()
	{
		CHsExtGraph	graph;
		graph.m_aLayer.SetSize(1);
		CHsExtGraphSeries	series;
		series.strTag	= "A";
		series.nLayer	= 0;
		graph.m_aSeries.Add(series);
		graph.m_aLayer[0].dTop			= 10;
		graph.m_aLayer[0].dHeight		= 60;
		graph.m_axisX.dTo				= 1000.0;
		graph.m_axisX.dInc				= 100.0;
		graph.m_aLayer[0].axisY.dTo		= 1000.0;
		graph.m_aLayer[0].axisY.dInc	= 100.0;
		return graph;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestExtPrint
	// [機能]	詳細グラフの印刷が1ページで、用紙の矩形に直接描いた画像と同じになることを確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestExtPrint()
	{
		CHsDataMF	mf;
		HS_CHECK(LoadSteps(mf, 1001, 300));
		const CHsExtGraph	graph	= OneLayer();
		CHsExtGraphContext	context;
		CHsExtGraphPrintout	printout(graph, &mf, context, "C:\\data\\sample.tmd");
		HS_CHECK(printout.ForcesLandscape() && !printout.IsEmpty() && printout.GetDialogMaxPage() == 1);
		const wxImage	image	= A4_150.Draw(printout, 1);
		HS_CHECK(printout.GetPageCount() == 1 && !printout.HasPage(2));
		// 縦の用紙の図は縦向きに印刷する
		CHsExtGraph	tall	= graph;
		tall.SetPaper(1);
		const CHsExtGraphPrintout	portrait(tall, &mf, context, "C:\\data\\sample.tmd");
		HS_CHECK(!portrait.ForcesLandscape() && portrait.ForcesPortrait() && !printout.ForcesPortrait());
		const CHsPrintSettings	settings;
		HS_CHECK(settings.MakePrintData(false, true).GetOrientation() == wxPORTRAIT);
		HS_CHECK(settings.MakePrintData(true, false).GetOrientation() == wxLANDSCAPE);
		// 直接描いた画像と比べる-------------------------------------------------------------------
		// 配置は、用紙の矩形に RenderExtGraph で描いたものと同じ
		wxBitmap	bitmap(A4_150.sizePage.x, A4_150.sizePage.y, 24);
		{
			wxMemoryDC	dc(bitmap);
			dc.SetBackground(*wxWHITE_BRUSH);
			dc.Clear();
			RenderExtGraph(dc, wxRect(A4_150.sizePage), graph, &mf, context, EHsExtBackground::None);
		}
		const wxImage	expected	= bitmap.ConvertToImage();
		HS_CHECK(std::memcmp(image.GetData(), expected.GetData(), static_cast<size_t>(A4_150.sizePage.x) * A4_150.sizePage.y * 3) == 0);
		HS_CHECK(!IsWhite(image, wxRect(A4_150.sizePage)));
		CHsExtGraphPrintout	none(graph, nullptr, context, wxString());
		HS_CHECK(none.IsEmpty());
	}

	// 表===========================================================================================
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	表の内容の取り出しの記録
	//-----------------------------------------------------------------------------------------------------------------
	struct STableLog
	{
		std::vector<std::pair<int64_t, int>>	aCell;		// 文字を取り出したセル
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	行数と列数を指定できる、試験用の印刷する表
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CTestTable : public IHsPrintTable
	{
	public:
		CTestTable(int64_t nRows, int nCols, STableLog* pLog) : m_nRows(nRows), m_nCols(nCols), m_pLog(pLog) {}

		int64_t GetRows() const override	{ return m_nRows;					}
		int GetCols() const override		{ return m_nCols;					}
		int GetFixedRows() const override	{ return nFixedRows;				}
		int GetFixedCols() const override	{ return nFixedCols;				}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CTestTable::GetText
		// [機能]	セルの文字列を返し、取り出したセルを記録する
		// [引数]	nRow	: 行
		//			nCol	: 列
		// [戻値]	"r行 c列" の形の文字列、長い文字列に指定したセルは10万文字
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		wxString GetText(int64_t nRow, int nCol) const override
		{
			if (m_pLog)
			{
				m_pLog->aCell.push_back({ nRow, nCol });
			}
			if (nRow == nLongRow && nCol == nLongCol)
			{
				return wxString('W', 100000);
			}
			return wxString::Format("r%lld c%d", static_cast<long long>(nRow), nCol);
		}
		EHsAlign GetAlign(int64_t, int nCol) const override
		{
			return nCol % 3 == 0 ? EHsAlign::Left : nCol % 3 == 1 ? EHsAlign::Center : EHsAlign::Right;
		}
		int GetColWidth(int nCol) const override
		{
			return nCol == nZeroCol ? 0 : nCol == nWideCol ? 5000 : nWidth;
		}
		int GetRowHeight(int64_t nRow) const override		{ return nRow < nFixedRows ? 36 : 20;	}
		wxColour GetBackColour(int64_t nRow, int nCol) const override
		{
			return nRow < nFixedRows || nCol < nFixedCols ? wxColour(212, 212, 212) : wxColour();
		}

		int		nFixedRows = 1, nFixedCols = 1, nWidth = 100;	// 見出しの行数、見出しの列数、列の幅
		int		nZeroCol = -1, nWideCol = -1, nLongCol = -1;	// 幅0の列、幅の広い列、長い文字列の列(-1 はなし)
		int64_t	nLongRow = -1;									// 長い文字列の行(-1 はなし)

	private:
		int64_t		m_nRows;	// 行数
		int			m_nCols;	// 列数
		STableLog*	m_pLog;		// 取り出したセルの記録先、nullptr なら記録しない
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CheckCoverage
	// [機能]	全ページの範囲が、見出し以外の行と列を重なりなく埋めることを確かめる
	// [引数]	printout	: ページ分けを済ませた表の印刷
	//			nRows		: 表の行数
	//			nCols		: 表の列数
	//			nFixedRows	: 見出しの行数
	//			nFixedCols	: 見出しの列数
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void CheckCoverage(CHsTablePrintout& printout, int64_t nRows, int nCols, int nFixedRows, int nFixedCols)
	{
		const int64_t	nRowPages	= printout.GetRowPages();
		const int		nColPages	= printout.GetColPages();
		HS_CHECK(printout.GetPageCount() == nRowPages * nColPages);
		int64_t	nRow	= nFixedRows;
		int		nCol	= nFixedCols;
		for (int64_t nPage = 1; nPage <= printout.GetPageCount(); ++nPage)
		{
			int64_t	nFrom = 0, nTo = 0;
			int		nColFrom = 0, nColTo = 0;
			printout.GetPageCells(nPage, nFrom, nTo, nColFrom, nColTo);
			const bool	bFirstCol	= (nPage - 1) % nColPages == 0;
			HS_CHECK(nColFrom == (bFirstCol ? nFixedCols : nCol));
			nCol = nColTo;
			if (nPage % nColPages == 0)
			{
				HS_CHECK(nColTo == nCols && nFrom == nRow);
				nRow = nTo;
			}
			else
			{
				HS_CHECK(nFrom == nRow);
			}
		}
		HS_CHECK(nRow == std::max<int64_t>(nRows, nFixedRows));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestTablePrint
	// [機能]	表の印刷の改ページ、見出しの繰返し、極端な表を確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestTablePrint()
	{
		const CPaper	paper	= { wxSize(800, 600), 72 };		// 表の1単位が1画素
		// 行と列の改ページと、見出しの繰返し-------------------------------------------------------
		{
			STableLog	log;
			CTestTable*	pTable	= new CTestTable(101, 20, &log);
			pTable->nZeroCol	= 3;
			pTable->nWideCol	= 9;
			CHsTablePrintout	printout(pTable, "title");
			paper.Prepare(printout);
			HS_CHECK(log.aCell.empty());		// ページ数は文字を取り出さずに求める
			HS_CHECK(printout.GetRowPages() > 1 && printout.GetColPages() > 3);
			CheckCoverage(printout, 101, 20, 1, 1);
			// ページごとに、取り出したセルと余白を確認---------------------------------------------
			for (int64_t nPage = 1; nPage <= printout.GetPageCount(); ++nPage)
			{
				log.aCell.clear();
				const wxImage	image	= paper.Draw(printout, static_cast<int>(nPage));
				int64_t	nFrom = 0, nTo = 0;
				int		nColFrom = 0, nColTo = 0;
				printout.GetPageCells(nPage, nFrom, nTo, nColFrom, nColTo);
				bool	bHeader = false, bFixed = false, bZero = false, bOutside = false;
				for (const auto& [nRow, nCol] : log.aCell)
				{
					bHeader		= bHeader || nRow == 0;
					bFixed		= bFixed || nCol == 0;
					bZero		= bZero || nCol == 3;
					bOutside	= bOutside || (nRow != 0 && (nRow < nFrom || nRow >= nTo))
						|| (nCol != 0 && (nCol < nColFrom || nCol >= nColTo));
				}
				HS_CHECK(bHeader && bFixed && !bZero && !bOutside);
				// 余白には描かない
				HS_CHECK(IsWhite(image, wxRect(0, 0, 10, 600)) && IsWhite(image, wxRect(790, 0, 10, 600)));
				HS_CHECK(IsWhite(image, wxRect(0, 0, 800, 5)) && IsWhite(image, wxRect(0, 595, 800, 5)));
			}
		}
		// 空の表-----------------------------------------------------------------------------------
		for (const auto& [nRows, nCols] : { std::pair<int64_t, int>{ 0, 0 }, { 1, 5 }, { 0, 5 }, { 5, 0 }, { 5, 1 } })
		{
			CHsTablePrintout	printout(new CTestTable(nRows, nCols, nullptr), "empty");
			paper.Draw(printout, 1);
			HS_CHECK(printout.GetPageCount() == 1);
		}
		// 長い文字列は、セルの外に出ない-----------------------------------------------------------
		{
			CTestTable*	pTable	= new CTestTable(3, 3, nullptr);
			pTable->nLongRow	= 2;
			pTable->nLongCol	= 2;
			CHsTablePrintout	printout(pTable, "long");
			const wxImage	image	= paper.Draw(printout, 1);
			const wxRect	ink		= Bounds(wxRect(400, 100, 400, 200), [&](int x, int y) { return image.GetRed(x, y) < 200; });
			HS_CHECK(ink.IsEmpty() || ink.x + ink.width < 450);
		}
		// 見出しが用紙より大きければ繰り返さない。1行、1列で用紙を超えても1ページに1つ-------------
		{
			CTestTable*	pTable	= new CTestTable(10, 5, nullptr);
			pTable->nWidth		= 2000;
			CHsTablePrintout	printout(pTable, "wide");
			paper.Draw(printout, 1);
			HS_CHECK(printout.GetColPages() == 5);
			const CPaper	low		= { wxSize(800, 60), 72 };
			CHsTablePrintout	lowTable(new CTestTable(10, 3, nullptr), "low");
			low.Draw(lowTable, 1);
			HS_CHECK(lowTable.GetRowPages() == 10);
		}
		// 100万行。ページ数は計算で求め、描くページの分だけ取り出す--------------------------------
		{
			STableLog	log;
			CHsTablePrintout	printout(new CTestTable(1000001, 6, &log), "million");
			paper.Prepare(printout);
			HS_CHECK(log.aCell.empty() && printout.GetPageCount() > 10000 && !printout.IsTooLarge());
			paper.Draw(printout, static_cast<int>(printout.GetPageCount()));
			HS_CHECK(!log.aCell.empty() && log.aCell.size() < 500);
		}
		// ページが多すぎる-------------------------------------------------------------------------
		{
			CHsTablePrintout	printout(new CTestTable(int64_t(1) << 60, 2000, nullptr), "huge");
			paper.Prepare(printout);
			HS_CHECK(printout.IsTooLarge() && printout.HasPage(1) && !printout.HasPage(2));
			int	nMin = 0, nMax = 0, nFrom = 0, nTo = 0;
			printout.GetPageInfo(&nMin, &nMax, &nFrom, &nTo);
			HS_CHECK(nMax == 1);
			HS_CHECK(!printout.OnBeginDocument(1, 1));
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestGridTable
	// [機能]	画面の表を印刷する表に変換した結果を確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestGridTable()
	{
		CHsDataMF	mf;
		HS_CHECK(LoadSteps(mf, 1001, 300));
		// 画面の表を作る---------------------------------------------------------------------------
		wxFrame*	pFrame	= new wxFrame(nullptr, wxID_ANY, "grid");
		CTableGrid*	pGrid	= new CTableGrid(pFrame);
		pGrid->SetWindowRows(100);
		pGrid->SetSource(new CHsTrendTable(mf, CHsIntArray(), false));
		// 行数、見出し、文字列、幅の引き継ぎ-------------------------------------------------------
		{
			const wxScopedPtr<IHsPrintTable>	pTable(HsNewGridPrintTable(*pGrid));
			HS_CHECK(pTable->GetRows() == 1004 && pTable->GetCols() == 2);		// 画面の窓より後の行も含む
			HS_CHECK(pTable->GetFixedRows() == 3 && pTable->GetFixedCols() == 1);
			HS_CHECK(pTable->GetText(1003, 1) == "800");
			HS_CHECK(pTable->GetColWidth(1) == pGrid->ToDIP(pGrid->GetGrid().GetColSize(1)) && pTable->GetColWidth(9) == 0);
			HS_CHECK(pTable->GetRowHeight(3) > 0 && pTable->GetBackColour(0, 0).IsOk() && !pTable->GetBackColour(5, 1).IsOk());
		}
		// 2ページ分を描く--------------------------------------------------------------------------
		CHsTablePrintout	printout(HsNewGridPrintTable(*pGrid), "trend");
		const wxImage	image1	= A4_150.Draw(printout, 1);
		HS_CHECK(printout.GetRowPages() > 1 && printout.GetColPages() == 1);
		const wxImage	image2	= A4_150.Draw(printout, 2);
		SavePng(image1, "table_page1.png");
		SavePng(image2, "table_page2.png");
		pFrame->Destroy();
	}

	// 印刷を始める手順=============================================================================
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestCommands
	// [機能]	プリンタの設定、印刷、部数、取消と失敗の扱いを確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestCommands()
	{
		CHsDataMF	mf;
		HS_CHECK(LoadSteps(mf, 1001, 300));
		const CHsLineChartCfgArray	cfg	= RedSeries(mf);
		CHsGraphPrintout	graph(mf, cfg, 0, 300, SRenderOption(), "a.tmd", true);
		CHsTablePrintout	table(new CTestTable(10, 3, nullptr), "table");
		CHsPrintSettings	settings;
		HS_CHECK(settings.GetPrintData().GetPaperId() == wxPAPER_A4);
		HS_CHECK(settings.GetPrintData().GetOrientation() == wxLANDSCAPE);
		// 起動して最初の印刷。名前が空のままだと、Windowsの印刷の画面が A4 横の設定を使わない------
		s_ui.bDialogOk = false;
		HS_CHECK(!HsPrint(nullptr, table, settings) && s_ui.eDialogOrientation == wxLANDSCAPE);
		HS_CHECK(s_ui.strDialogPrinter == HsPlatformDefaultPrinter());
		HS_CHECK(settings.GetPrintData().GetPrinterName().empty());		// 取消は、設定に残さない
		// プリンタの設定。取消は変えない-----------------------------------------------------------
		s_ui.bDialogOk = false;
		HS_CHECK(!HsPrinterSetup(nullptr, settings) && settings.GetPrintData().GetOrientation() == wxLANDSCAPE);
		s_ui.bDialogOk = true;
		HS_CHECK(HsPrinterSetup(nullptr, settings) && settings.GetPrintData().GetOrientation() == wxPORTRAIT);

		// グラフは、設定や画面で縦にしても横。設定は変えない---------------------------------------
		s_ui.bPortraitInDialog = true;
		HS_CHECK(HsPrint(nullptr, graph, settings));
		HS_CHECK(s_ui.eDialogOrientation == wxLANDSCAPE && s_ui.eRunOrientation == wxLANDSCAPE);
		HS_CHECK(s_ui.nDialogMaxPage == 4 && s_ui.nRunPages == 4);
		HS_CHECK(settings.GetPrintData().GetOrientation() == wxPORTRAIT);
		s_ui.bPortraitInDialog = false;
#ifndef _WIN32
		// GTK の設定の画面は印刷の途中に出る。選んだ用紙は残し、強制した向きは残さない--------------
		s_ui.bPaperInRun = true;
		HS_CHECK(HsPrint(nullptr, graph, settings) && settings.GetPrintData().GetPaperId() == wxPAPER_A3);
		HS_CHECK(settings.GetPrintData().GetOrientation() == wxPORTRAIT);
		s_ui.bPaperInRun = false;
#endif
		// 表は設定の向き
		HS_CHECK(HsPrint(nullptr, table, settings) && s_ui.eRunOrientation == wxPORTRAIT);
		// 部数は、プリンターが処理しないときだけ繰り返す-------------------------------------------
		s_ui.nDriverCopies	= 3;
		s_ui.nAppCopies		= 3;
		HS_CHECK(HsPrint(nullptr, table, settings) && s_ui.nRunCopies == 1);
		s_ui.nDriverCopies	= 1;
		HS_CHECK(HsPrint(nullptr, table, settings) && s_ui.nRunCopies == 3);
		s_ui.nAppCopies		= 1;

		// 取消、中止は知らせない。失敗は知らせる---------------------------------------------------
		const int	nRun	= s_ui.nRun;
		s_ui.bDialogOk = false;
		HS_CHECK(!HsPrint(nullptr, table, settings) && s_ui.nRun == nRun && s_ui.astrMessage.empty());
		s_ui.bDialogOk = true;
		s_ui.eError = wxPRINTER_CANCELLED;
		HS_CHECK(!HsPrint(nullptr, table, settings) && s_ui.astrMessage.empty());
		s_ui.eError = wxPRINTER_ERROR;
		HS_CHECK(!HsPrint(nullptr, table, settings) && s_ui.astrMessage.size() == 1);
		s_ui.eError = wxPRINTER_NO_ERROR;
		CHsTablePrintout	huge(new CTestTable(int64_t(1) << 40, 2, nullptr), "huge");
		HS_CHECK(!HsPrint(nullptr, huge, settings) && s_ui.astrMessage.size() == 2);

		// プリンターがない-------------------------------------------------------------------------
		s_ui.bReady = false;
		const int	nDialog	= s_ui.nDialog;
		HS_CHECK(!HsPrint(nullptr, graph, settings) && !HsPrintPreview(nullptr, graph, settings));
		HS_CHECK(!HsPrinterSetup(nullptr, settings));
		HS_CHECK(s_ui.astrMessage.size() == 5 && s_ui.nDialog == nDialog && s_ui.nPreview == 0);
		s_ui.bReady = true;
		s_ui.astrMessage.clear();

		// データがなければ何もしない---------------------------------------------------------------
		const CHsDataMF		empty;
		CHsGraphPrintout	none(empty, cfg, 0, 0, SRenderOption(), wxString(), false);
		HS_CHECK(!HsPrint(nullptr, none, settings) && !HsPrintPreview(nullptr, none, settings));
		HS_CHECK(s_ui.astrMessage.empty() && s_ui.nDialog == nDialog);
	}

	// 実際のプレビュー(プリンターがある環境だけ。印刷はしない)=====================================
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	PreviewPage
	// [機能]	プレビューの画面と同じ手順で1ページ目を描き、印字範囲を切り出す
	// [引数]	preview	: プレビュー
	//			nZoom	: 倍率(%)
	// [戻値]	印字範囲の画像、位置が求まらなければ全体の画像
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxImage PreviewPage(wxPrintPreview& preview, int nZoom)
	{
		// 画像に描く-------------------------------------------------------------------------------
		preview.SetZoom(nZoom);
		wxPreviewCanvas*	pCanvas	= preview.GetCanvas();
		HS_CHECK(preview.RenderPage(1));
		wxBitmap	bitmap(3000, 2200, 24);
		{
			wxMemoryDC	dc(bitmap);
			dc.SetBackground(*wxWHITE_BRUSH);
			dc.Clear();
			preview.PaintPage(pCanvas, dc);
		}
		const wxImage	image	= bitmap.ConvertToImage();
		// 用紙の外枠(黒)の左上から、用紙と印字範囲の位置を求める-----------------------------------
		wxPoint	ptPaper(-1, -1);
		for (int i = 0; i < 40000 && ptPaper.x < 0; ++i)
		{
			if (IsColour(image, i % 200, i / 200, 0, 0, 0))
			{
				ptPaper = wxPoint(i % 200 + 1, i / 200 + 1);
			}
		}
		HS_CHECK(ptPaper.x > 0);
		wxSize	sizePage, sizePpi, sizeScreen;
		preview.GetPrintout()->GetPageSizePixels(&sizePage.x, &sizePage.y);
		preview.GetPrintout()->GetPPIPrinter(&sizePpi.x, &sizePpi.y);
		preview.GetPrintout()->GetPPIScreen(&sizeScreen.x, &sizeScreen.y);
		const wxRect	rcDevice	= preview.GetPrintout()->GetPaperRectPixels();
		const double	dZoom		= nZoom / 100.0 * pCanvas->FromDIP(1000) / 1000.0;
		const double	dScaleX		= dZoom * sizeScreen.x / sizePpi.x;
		const double	dScaleY		= dZoom * sizeScreen.y / sizePpi.y;
		const wxRect	rcPage(ptPaper.x - static_cast<int>(dScaleX * rcDevice.x),
			ptPaper.y - static_cast<int>(dScaleY * rcDevice.y),
			static_cast<int>(dScaleX * sizePage.x), static_cast<int>(dScaleY * sizePage.y));
		const bool	bInside	= rcPage.width > 100 && wxRect(image.GetSize()).Contains(rcPage);
		HS_CHECK(bInside);
		return bInside ? image.GetSubImage(rcPage) : image;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestPreview
	// [機能]	プレビューの描画が、倍率や紙への印刷と同じ配置になることを確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	プリンターがない環境では省略する
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestPreview()
	{
		CHsDataMF	mf;
		HS_CHECK(LoadSteps(mf, 1001, 1001));		// 全域が値200の水平な線
		const CHsLineChartCfgArray	cfg	= RedSeries(mf);
		SRenderOption	option;
		option.nFontSize = 400;
		CHsGraphPrintout	graph(mf, cfg, 0, 1000, option, "a.tmd", false);
		CHsPrintSettings	settings;
		// 実際のプリンターを確認する---------------------------------------------------------------
		s_ui.bRealPrinter	= true;
		if (!s_ui.IsPrinterReady(settings.GetPrintData()))
		{
			std::printf("skip: no printer for preview\n");
			s_ui.bRealPrinter = false;
			return;
		}
		HS_CHECK(HsPrintPreview(nullptr, graph, settings));
		HS_CHECK(s_ui.nPreview == 1 && s_ui.pLastPreview);
		// プレビューの枠を作る---------------------------------------------------------------------
		if (s_ui.pLastPreview)
		{
			wxPrintPreview*	pPreview	= s_ui.pLastPreview.release();
			wxFrame*		pOwner		= new wxFrame(nullptr, wxID_ANY, "owner");
			wxPreviewFrame*	pFrame		= new wxPreviewFrame(pPreview, pOwner, "test", wxDefaultPosition, wxSize(800, 600));
			pFrame->InitializeWithModality(wxPreviewFrame_NonModal);
			HS_CHECK(pPreview->GetFrame() == pFrame);
			// 「印刷」は、こちらの手順を通る
			const int	nRun	= s_ui.nRun;
			HS_CHECK(pPreview->Print(true) && s_ui.nRun == nRun + 1 && s_ui.eRunOrientation == wxLANDSCAPE);
			// 倍率を変えて、線と文字の位置の比を比べる---------------------------------------------
			double	adRed[2]	= {};
			double	adText[2]	= {};
			const int	anZoom[2]	= { 60, 200 };
			for (int i = 0; i < 2; ++i)
			{
				const wxImage	image	= PreviewPage(*pPreview, anZoom[i]);
#ifdef _WIN32
				constexpr int	DARK	= 160;
				constexpr int	RED		= 100;
#else
				constexpr int	DARK	= 215;		// 縮めた細い線は、縁をぼかすので薄くなる
				constexpr int	RED		= 215;
#endif
				const auto		IsDark	= [&](int x, int y) { return image.GetRed(x, y) < DARK && image.GetGreen(x, y) < DARK; };
				const auto		IsRed	= [&](int x, int y) { return image.GetRed(x, y) > 200 && image.GetGreen(x, y) < RED; };
				const wxRect	frame	= Bounds(wxRect(image.GetSize()), IsDark);
				const wxRect	red		= Bounds(wxRect(image.GetSize()), IsRed);
				// 左下の番号と時刻の文字の上端
				const wxRect	text	= Bounds(wxRect(frame.x + 4, frame.y + frame.height * 9 / 10,
					frame.width / 4, frame.height / 10 - 3), IsDark);
				HS_CHECK(frame.width > 0 && red.width > frame.width * 9 / 10 && text.height > 0);
				adRed[i]	= static_cast<double>(red.y - frame.y) / frame.height;
				adText[i]	= static_cast<double>(text.height) / frame.height;
				SavePng(image, i == 0 ? "preview_60.png" : "preview_200.png");
			}
			HS_CHECK(std::abs(adRed[0] - adRed[1]) < 0.01);
			HS_CHECK(std::abs(adText[0] - adText[1]) < 0.01);
			// 紙への印刷に相当する描画(同じ解像度の画像)とも同じ比---------------------------------
			wxSize	sizePage, sizePpi;
			pPreview->GetPrintout()->GetPageSizePixels(&sizePage.x, &sizePage.y);
			pPreview->GetPrintout()->GetPPIPrinter(&sizePpi.x, &sizePpi.y);
			if (static_cast<int64_t>(sizePage.x) * sizePage.y < 100000000)
			{
				const CPaper	paper	= { sizePage, sizePpi.y };
				const wxImage	image	= paper.Draw(graph, 1);
				const wxRect	frame	= Bounds(wxRect(sizePage), [&](int x, int y) { return IsColour(image, x, y, 0, 0, 0); });
				const wxRect	red		= RedBounds(image, wxRect(sizePage));
				const wxRect	text	= Bounds(wxRect(frame.x + sizePpi.x / 50, frame.y + frame.height * 9 / 10,
					frame.width / 4, frame.height / 10 - sizePpi.x / 50), [&](int x, int y) { return image.GetRed(x, y) < 160; });
				HS_CHECK(std::abs(static_cast<double>(red.y - frame.y) / frame.height - adRed[1]) < 0.01);
				HS_CHECK(std::abs(static_cast<double>(text.height) / frame.height - adText[1]) < 0.01);
			}
			pFrame->Destroy();
			pOwner->Destroy();
		}
		s_ui.bRealPrinter = false;
	}

	// 図としてのコピー=============================================================================
#ifdef _WIN32
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Header
	// [機能]	図の EMF のヘッダーを取り出す
	// [引数]	abEmf	: EMF の内容
	// [戻値]	EMF のヘッダー、失敗は 0 で埋めた値
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	ENHMETAHEADER Header(const CHsByteArray& abEmf)
	{
		CHsGraphPicture	picture;
		picture.abEmf = abEmf;
		ENHMETAHEADER	header	= {};
		void*	hPicture	= HsPlatformCreatePictureHandle(picture);
		HS_CHECK(hPicture != nullptr);
		if (hPicture)
		{
			::GetEnhMetaFileHeader(static_cast<HENHMETAFILE>(hPicture), sizeof(header), &header);
			HsPlatformDeletePictureHandle(hPicture);
		}
		return header;
	}
#else
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SvgHas
	// [機能]	図の SVG に、指定の文字列があるかを調べる
	// [引数]	abSvg	: SVG の内容
	//			psz		: 探す文字列
	// [戻値]	true:ある、false:ない
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool SvgHas(const CHsByteArray& abSvg, const char* psz)
	{
		return std::string(reinterpret_cast<const char*>(abSvg.GetData()), static_cast<size_t>(abSvg.GetSize())).find(psz) != std::string::npos;
	}
#endif

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestCopy
	// [機能]	グラフと詳細グラフの図としてのコピーの大きさと、失敗の知らせを確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestCopy()
	{
		CHsDataMF	mf;
		HS_CHECK(LoadSteps(mf, 1001, 300));
		SRenderOption	option;
		option.nFontSize = HS_CLIP_FONT_SIZE;
		s_ui.astrMessage.clear();
		HS_CHECK(HsCopyGraphPicture(nullptr, mf, RedSeries(mf), 0, 1000, option) && s_ui.nClip == 1);
#ifdef _WIN32
		ENHMETAHEADER	header	= Header(s_ui.abClip);
		HS_CHECK(header.szlMillimeters.cx == 250 && header.szlMillimeters.cy == 176);
		HS_CHECK(header.szlDevice.cx == 2952 && header.szlDevice.cy == 2078);
#else
		HS_CHECK(SvgHas(s_ui.abClip, "viewBox=\"0 0 2953 2079\"") && SvgHas(s_ui.abClip, "width=\"25.00cm\" height=\"17.60cm\""));
#endif
		HS_CHECK(HsCopyExtGraphPicture(nullptr, OneLayer(), &mf, CHsExtGraphContext()) && s_ui.nClip == 2);
#ifdef _WIN32
		header = Header(s_ui.abClip);
		HS_CHECK(header.szlMillimeters.cx == 297 && header.szlDevice.cx == 7015);
#else
		HS_CHECK(SvgHas(s_ui.abClip, "viewBox=\"0 0 1754 1240\"") && SvgHas(s_ui.abClip, "width=\"29.70cm\" height=\"21.00cm\""));
#endif
		HS_CHECK(s_ui.astrMessage.empty());
		s_ui.bClipOk = false;
		HS_CHECK(!HsCopyGraphPicture(nullptr, mf, RedSeries(mf), 0, 1000, option) && s_ui.astrMessage.size() == 1);
		s_ui.bClipOk = true;
		HS_CHECK(HsPlatformCreatePictureHandle(CHsGraphPicture()) == nullptr);
#ifndef _WIN32
		// 実際のクリップボードに、SVG と画像の両方が入る--------------------------------------------
		wxFrame*		pOwner	= new wxFrame(nullptr, wxID_ANY, "owner");
		CHsGraphPicture	picture;
		HS_CHECK(CreateGraphPicture(mf, RedSeries(mf), 0, 1000, option, picture) && HsPlatformSetClipboardPicture(*pOwner, picture));
		HS_CHECK(wxTheClipboard->Open());
		wxCustomDataObject	svg(wxDataFormat("image/svg+xml"));
		wxBitmapDataObject	image;
		HS_CHECK(wxTheClipboard->GetData(svg) && svg.GetSize() == static_cast<size_t>(picture.abSvg.GetSize())
			&& std::memcmp(svg.GetData(), picture.abSvg.GetData(), svg.GetSize()) == 0);
		HS_CHECK(wxTheClipboard->GetData(image) && image.GetBitmap().GetSize() == picture.bitmap.GetSize());
		wxTheClipboard->Close();
		pOwner->Destroy();
#endif
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	OnAssert
	// [機能]	wxWidgets のアサートを試験の失敗に数える
	// [引数]	file	: ファイル名
	//			line	: 行番号
	//			cond	: 条件の文字列
	//			msg		: メッセージ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void OnAssert(const wxString& file, int line, const wxString&, const wxString& cond, const wxString& msg)
	{
		++g_nHsTestCount;
		++g_nHsTestFail;
		std::printf("ASSERT %s:%d: %s %s\n", static_cast<const char*>(file.utf8_str()), line,
			static_cast<const char*>(cond.utf8_str()), static_cast<const char*>(msg.utf8_str()));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SavePdf
	// [機能]	実際の印刷の処理で、PDF に書き出す
	// [引数]	printout	: 印刷する内容
	//			pszName		: ファイル名
	// [戻値]	なし
	// [備考]	Linux だけ。Windows は何もしない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void SavePdf([[maybe_unused]] wxPrintout& printout, [[maybe_unused]] const char* pszName)
	{
#ifndef _WIN32
		HS_CHECK(HsTestPrintPdf(printout, wxString::FromUTF8(Utf8(s_dirPng / pszName).c_str())));
#endif
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SaveSvg
	// [機能]	図の SVG をファイルに書き出す
	// [引数]	picture	: 図
	//			pszName	: ファイル名
	// [戻値]	なし
	// [備考]	Linux だけ。Windows の図には SVG がない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void SaveSvg([[maybe_unused]] const CHsGraphPicture& picture, [[maybe_unused]] const char* pszName)
	{
#ifndef _WIN32
		std::ofstream	file(s_dirPng / pszName, std::ios::binary);
		file.write(reinterpret_cast<const char*>(picture.abSvg.GetData()), static_cast<std::streamsize>(picture.abSvg.GetSize()));
		HS_CHECK(file.good());
#endif
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SaveSamples
	// [機能]	実データの用紙の画像を書き出す(--png のときだけ呼ぶ)
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void SaveSamples()
	{
		// データを読む-----------------------------------------------------------------------------
		const fs::path	dirData	= fs::path(HS_SAMPLE_DIR) / "DATA";
		CHsDataMF	mf;
		if (mf.Load(Utf8(dirData / "4WD.tmd").c_str()) != EHsLoadResult::Ok)
		{
			std::printf("sample data not found\n");
			return;
		}
		// 通常グラフ(1ページと、全域印刷の最後のページ)--------------------------------------------
		CHsLineChartCfgArray	cfg;
		cfg.AssignChannels(mf);
		SRenderOption	option;
		option.nFontSize = HS_PRINT_FONT_SIZE;
		const wxString	strPath	= wxString::FromUTF8(Utf8(dirData / "4WD.tmd").c_str());
		const int64_t	nLast	= mf.GetSteps() - 1;
		CHsGraphPrintout	one(mf, cfg, 0, nLast, option, strPath, false);
		SavePng(A4_150.Draw(one, 1), "graph.png");
		SavePdf(one, "graph.pdf");
		CHsGraphPicture	pictureOne;
		option.nFontSize = HS_CLIP_FONT_SIZE;
		HS_CHECK(CreateGraphPicture(mf, cfg, 0, nLast, option, pictureOne));
		SaveSvg(pictureOne, "graph.svg");
		option.nFontSize = HS_PRINT_FONT_SIZE;
		CHsGraphPrintout	full(mf, cfg, 0, nLast * 2 / 7, option, strPath, true);
		A4_150.Prepare(full);
		SavePng(A4_150.Draw(full, static_cast<int>(full.GetPageCount())), "graph_full_last.png");
		// 詳細グラフ-------------------------------------------------------------------------------
		CHsExtGraph	graph;
		int			nTime	= HS_TIME_MODE_PERCENT;
		if (graph.LoadFile(Utf8(dirData / "4WD.grp").c_str(), 0, nTime))
		{
			CHsExtGraphContext	context;
			context.nTimeMode = nTime;
			CHsExtGraphPrintout	ext(graph, &mf, context, strPath);
			SavePng(A4_150.Draw(ext, 1), "extgraph.png");
			SavePdf(ext, "extgraph.pdf");
			CHsGraphPicture	picture;
			HS_CHECK(CreateExtGraphPicture(graph, &mf, context, picture));
			SaveSvg(picture, "extgraph.svg");
		}
		// チャンネル情報の表-----------------------------------------------------------------------
		wxFrame*	pFrame	= new wxFrame(nullptr, wxID_ANY, "grid");
		CTableGrid*	pGrid	= new CTableGrid(pFrame);
		pGrid->SetSource(new CHsChannelInfoTable(mf));
		CHsTablePrintout	table(HsNewGridPrintTable(*pGrid), wxString::FromUTF8("4WD.tmd - MuFTDR2"));
		SavePng(A4_150.Draw(table, 1), "table_info_page1.png");
		SavePdf(table, "table_info.pdf");
		if (table.GetPageCount() > 1)
		{
			SavePng(A4_150.Draw(table, 2), "table_info_page2.png");
		}
		pFrame->Destroy();
	}

}

// 試験用のアプリケーションを登録する(HsTestUi.h)
wxIMPLEMENT_APP_NO_MAIN(CHsTestApp);

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	main
// [機能]	印刷の試験を実行する
// [引数]	argc	: 引数の数
//			argv	: 引数。--png <フォルダー> で用紙の画像を書き出す
// [戻値]	0:成功、1:失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int main(int argc, char** argv)
{
	std::setvbuf(stdout, nullptr, _IONBF, 0);
	if (argc >= 3 && std::strcmp(argv[1], "--png") == 0)
	{
		s_dirPng = fs::path(argv[2]);
		fs::create_directories(s_dirPng);
	}
	// wxWidgets を開始して、画面の操作を差し替える-------------------------------------------------
	int	nArgc	= 1;
	const CHsTestGuiLock	guiLock(true);
	if (!wxEntryStart(nArgc, argv))
	{
		return 1;
	}
	wxSetAssertHandler(OnAssert);
	delete wxLog::SetActiveTarget(new wxLogStderr);
	wxImage::AddHandler(new wxPNGHandler);
	wxTheApp->CallOnInit();
	wxTheApp->SetExitOnFrameDelete(false);
	HsSetUi(&s_ui);
	s_dir = fs::temp_directory_path() / HsTestTempName(u8"HS試験_print_");
	fs::create_directories(s_dir);

	// 試験-----------------------------------------------------------------------------------------
	TestPages();
	TestPixelFont();
	TestGraphPrint();
	TestExtPrint();
	TestTablePrint();
	TestGridTable();
	TestCommands();
	TestPreview();
	TestCopy();
	if (!s_dirPng.empty())
	{
		SaveSamples();
	}

	// 後始末---------------------------------------------------------------------------------------
	s_ui.pLastPreview.reset();
	std::error_code	ec;
	fs::remove_all(s_dir, ec);
	HsSetUi(nullptr);
	wxTheApp->OnExit();
	wxEntryCleanup();
	std::printf("%d/%d tests passed\n", g_nHsTestCount - g_nHsTestFail, g_nHsTestCount);
	return g_nHsTestFail == 0 ? 0 : 1;
}
