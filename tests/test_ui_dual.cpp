//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	test_ui_dual.cpp
//	目的		:	グラフ2面表示の画面の試験。
//					hs_ui_dual --png <出力フォルダー> で画面の画像を保存する(画面の外にウィンドウを出す)
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>

#include <wx/app.h>
#include <wx/bitmap.h>
#include <wx/dcmemory.h>
#include <wx/image.h>
#include <wx/menu.h>
#include <wx/splitter.h>
#ifdef _WIN32
#include <wx/msw/wrapwin.h>
#endif

#include "HsTest.h"
#include "HsTestTmd.h"
#include "HsTestUi.h"
#include "MainFrame.h"
#include "UiHost.h"

namespace fs = std::filesystem;

namespace
{
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	2面表示の試験用の CUiHost。確認には「はい」、保存の問いには「いいえ」と答え、
	//			メッセージ、コピー、右クリックメニューの出た面を記録する
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CTestUi : public CUiHost
	{
	public:
		void Message(wxWindow*, const wxString& str, long) override		{ astrMessage.Add(str);	}
		bool Confirm(wxWindow*, const wxString&) override				{ return true;			}
		int AskSave(wxWindow*, const wxString&) override				{ return wxNO;			}
		bool SetClipboard(const wxString& str) override					{ strClip = str; return true;	}
		void WarpPointer(wxWindow&, const wxPoint&) override			{}
		bool IsAltDown() override										{ return bAlt;			}
		bool IsShiftDown() override										{ return false;			}
		bool GetMousePos(wxWindow& win, wxPoint& pt) override			{ pMouseWindow = &win; pt = ptMouse; return true;	}
		void ShowPopup(wxWindow& win, wxMenu&) override					{ pPopup = &win;		}

		wxArrayString	astrMessage;				// 出たメッセージ
		wxString		strClip;					// コピーした文字
		wxPoint			ptMouse;					// 試験が指定するマウス位置
		wxWindow*		pMouseWindow	= nullptr;	// マウス位置を聞かれたウィンドウ
		wxWindow*		pPopup			= nullptr;	// 右クリックメニューを出そうとしたウィンドウ
		bool			bAlt			= false;	// Alt を押した状態
	};

	CTestUi		s_ui;
	fs::path	s_dir;			// 一時フォルダー

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MakeTmd
	// [機能]	試験用のデータ(16ビット符号なし、チャンネル A, B, C)を一時フォルダーに作る
	// [引数]	pszName	: 一時フォルダーの下に作るフォルダーの名前
	//			nSteps	: ステップ数
	// [戻値]	作ったデータ(t.tmd)のパス
	// [備考]	値は、A が i%1000、B が 500、C が (i/10+200)%1000(i はステップ)
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString MakeTmd(const char* pszName, int nSteps)
	{
		std::vector<HSS_TMD_DATAINFO>	info;
		for (const char* pszTag : { "A", "B", "C" })
		{
			info.push_back(HsTestInfo(pszTag, 0.0f, 1000.0f));
		}
		// 全ステップの値とファイルの書き出し-------------------------------------------------------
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
	// [関数]	Mouse
	// [機能]	ウィンドウへマウスのイベントを直接送る
	// [引数]	win		: 送り先
	//			type	: イベントの種類
	//			x, y	: 位置(ウィンドウ座標)
	//			bShift	: Shift を押した状態
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Mouse(wxWindow& win, wxEventType type, int x, int y, bool bShift = false)
	{
		wxMouseEvent	event(type);
		event.SetEventObject(&win);
		event.SetPosition(wxPoint(x, y));
		event.SetShiftDown(bShift);
		win.GetEventHandler()->ProcessEvent(event);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Click
	// [機能]	左ボタンのクリックを送る
	// [引数]	win		: 送り先
	//			x, y	: 位置(ウィンドウ座標)
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Click(wxWindow& win, int x, int y)
	{
		Mouse(win, wxEVT_LEFT_DOWN, x, y);
		Mouse(win, wxEVT_LEFT_UP, x, y);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Wheel
	// [機能]	縦ホイールのイベントを送る
	// [引数]	win			: 送り先
	//			nRotation	: 回転量。1回分は 120
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Wheel(wxWindow& win, int nRotation)
	{
		wxMouseEvent	event(wxEVT_MOUSEWHEEL);
		event.SetEventObject(&win);
		event.m_wheelRotation	= nRotation;
		event.m_wheelDelta		= 120;
		event.m_wheelAxis		= wxMOUSE_WHEEL_VERTICAL;
		win.GetEventHandler()->ProcessEvent(event);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Key
	// [機能]	キーを押すイベントを送る
	// [引数]	win		: 送り先
	//			nKey	: キーコード
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Key(wxWindow& win, int nKey)
	{
		wxKeyEvent	event(wxEVT_KEY_DOWN);
		event.SetEventObject(&win);
		event.m_keyCode = nKey;
		win.GetEventHandler()->ProcessEvent(event);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Scroll
	// [機能]	横スクロールバーのイベントを送る
	// [引数]	win		: 送り先
	//			type	: イベントの種類
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Scroll(wxWindow& win, wxEventType type)
	{
		wxScrollWinEvent	event(type, 0, wxHORIZONTAL);
		event.SetEventObject(&win);
		win.GetEventHandler()->ProcessEvent(event);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Paint
	// [機能]	表示中の面を描かせる
	// [引数]	frame	: メインウィンドウ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Paint(CMainFrame& frame)
	{
		Pump();
		for (int i = GRAPH_SINGLE; i <= GRAPH_LOWER; ++i)
		{
			if (frame.GetGraph(i).IsShownOnScreen())
			{
				frame.GetGraph(i).Update();
			}
		}
		Pump();
		HsTestSettle();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Grab
	// [機能]	ウィンドウの画像を取り出す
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
	// [機能]	ウィンドウの画像を PNG で保存する
	// [引数]	win		: 対象のウィンドウ
	//			pszName	: 拡張子を除くファイル名
	// [戻値]	なし
	// [備考]	--png の指定がなければ何もしない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void CaptureInPlace(wxWindow& win, const char* pszName)
	{
		if (g_strHsTestPng.empty())
		{
			return;
		}
		win.Refresh();
		Pump();
		Grab(win).SaveFile(g_strHsTestPng + "/" + pszName + ".png", wxBITMAP_TYPE_PNG);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ClientOrigin
	// [機能]	Grab の画像の中の、クライアント領域の左上を求める
	// [引数]	win	: 対象のウィンドウ
	// [戻値]	画像内の座標
	// [備考]	2面はくぼんだ縁の分だけ内側になる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxPoint ClientOrigin(wxWindow& win)
	{
		return win.ClientToScreen(wxPoint(0, 0)) - win.GetParent()->ClientToScreen(win.GetPosition());
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	HasLinePixel
	// [機能]	面の読み取り線の位置に、線の色があるかを調べる
	// [引数]	graph	: 面
	//			nPos	: 読み取り線の位置(データNo.)
	//			dwColor	: 線の色
	// [戻値]	true:高さの半分を超える画素が線の色
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool HasLinePixel(CGraphView& graph, int64_t nPos, uint32_t dwColor)
	{
		// 描いた画像の取り出し---------------------------------------------------------------------
		graph.Refresh(false);
		graph.Update();
		const wxImage	image	= Grab(graph);
		const wxPoint	ptOrigin	= ClientOrigin(graph);
		const int		x		= ptOrigin.x + graph.LineX(nPos);
		const int		yEnd	= graph.GetLayout().rcPlot.height - 2;
		// 線の位置の縦の画素を数える---------------------------------------------------------------
		int				nHit	= 0;
		for (int y = 1; y < yEnd && ptOrigin.y + y < image.GetHeight(); ++y)
		{
			const int	yImage	= ptOrigin.y + y;
			if (x >= 0 && x < image.GetWidth() && wxColour(image.GetRed(x, yImage), image.GetGreen(x, yImage), image.GetBlue(x, yImage))
				== HsToColour(dwColor))
			{
				++nHit;
			}
		}
		return nHit > yEnd / 2;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MarkerPixel
	// [機能]	面の左の縁(操作中の面の印)の画素の色を調べる
	// [引数]	graph	: 面
	// [戻値]	色
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxColour MarkerPixel(CGraphView& graph)
	{
		graph.Refresh(false);
		graph.Update();
		const wxImage	image	= Grab(graph);
		// 押した形と押していない形は、面の色が同じで縁が違うので、左の縁を見る
		const wxPoint	ptOrigin	= ClientOrigin(graph);
#ifdef _WIN32
		const int		x		= ptOrigin.x;
#else
		const int		x		= ptOrigin.x + graph.GetMarkerWidth() - 1;		// 左の縁には GTK が枠を重ねるので、右の縁を見る
#endif
		const int		y		= image.GetHeight() / 3;
		return wxColour(image.GetRed(x, y), image.GetGreen(x, y), image.GetBlue(x, y));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SetSeries
	// [機能]	全部の面に系列 3 本を設定する。読み取り線の色を 0xFF00FF にし、軸のホールドを外す
	// [引数]	frame	: メインウィンドウ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void SetSeries(CMainFrame& frame)
	{
		CMuFTDRDoc&	doc	= frame.GetDoc();
		for (int n = 0; n < GRAPH_COUNT; ++n)
		{
			doc.SetActiveGraph(n);
			CHsLineChartCfgArray	cfg	= doc.GetCfg();
			for (int i = 1; i <= 3; ++i)
			{
				cfg[i].m_bDisp		= true;
				cfg[i].m_nChannel	= i - 1;
				cfg[i].m_dFrom		= 0.0;
				cfg[i].m_dTo		= 1000.0;
			}
			cfg.m_dwColorReadLine = 0xFF00FF;
			doc.ApplyCfg(cfg);
		}
		doc.SetActiveGraph(GRAPH_SINGLE);
		doc.SetLockScale(false);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Range
	// [機能]	面の表示範囲が指定どおりかを調べる
	// [引数]	doc		: 文書
	//			nGraph	: 面の番号
	//			nStart	: 開始位置
	//			nEnd	: 終了位置
	// [戻値]	true:一致
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool Range(const CMuFTDRDoc& doc, int nGraph, int64_t nStart, int64_t nEnd)
	{
		return doc.GetStart(nGraph) == nStart && doc.GetEnd(nGraph) == nEnd;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	AxisMatches
	// [機能]	全部の面で、表示範囲がデータの中にあり、X軸の値が表示範囲に合っているかを調べる
	// [引数]	doc	: 文書
	// [戻値]	true:合っている
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool AxisMatches(const CMuFTDRDoc& doc)
	{
		for (int n = 0; n < GRAPH_COUNT; ++n)
		{
			const CHsLineChartCfg&	cfgX	= doc.GetCfg(n)[HS_CHART_X];
			if (doc.GetStart(n) < 0 || doc.GetEnd(n) > doc.GetLast() || doc.GetStart(n) > doc.GetEnd(n)
				|| cfgX.m_dFrom != doc.GetData().GetTime(cfgX.m_nChannel, doc.GetStart(n))
				|| cfgX.m_dTo != doc.GetData().GetTime(cfgX.m_nChannel, doc.GetEnd(n)))
			{
				return false;
			}
		}
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Channels
	// [機能]	面の系列 1～3 のチャンネル番号を取り出す
	// [引数]	doc		: 文書
	//			nGraph	: 面の番号
	// [戻値]	チャンネル番号
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::vector<int> Channels(const CMuFTDRDoc& doc, int nGraph)
	{
		std::vector<int>	v;
		for (int i = 1; i <= 3; ++i)
		{
			v.push_back(doc.GetCfg(nGraph)[i].m_nChannel);
		}
		return v;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestSwitch
	// [機能]	2面表示への切替えと、直後の状態を確かめる
	// [引数]	frame	: メインウィンドウ
	//			strFile	: 開くデータ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestSwitch(CMainFrame& frame, const wxString& strFile)
	{
		CMuFTDRDoc&	doc	= frame.GetDoc();
		// データのないときは切り替えられない-------------------------------------------------------
		const wxMenuItem*	pItem	= frame.GetMenuBar()->FindItem(ID_VIEW_GRAPH_DUAL);
		HS_CHECK(pItem != nullptr && !pItem->GetItemLabel().Contains("\t"));
		HS_CHECK(!Enabled(frame, ID_VIEW_GRAPH_DUAL));
		Menu(frame, ID_VIEW_GRAPH_DUAL);
		HS_CHECK(frame.GetView() == VIEW_INFO);

		// 開いて切り替える-------------------------------------------------------------------------
		HS_CHECK(frame.OpenFile(strFile));
		HS_CHECK(Enabled(frame, ID_VIEW_GRAPH_DUAL));
		Menu(frame, ID_VIEW_GRAPH_DUAL);
		HS_CHECK(frame.GetView() == VIEW_GRAPH_DUAL && doc.GetActiveGraph() == GRAPH_UPPER);
		HS_CHECK(&frame.GetGraph() == &frame.GetGraph(GRAPH_UPPER));
		HS_CHECK(wxWindow::FindFocus() == &frame.GetGraph(GRAPH_UPPER));
		// 上下は半分ずつ---------------------------------------------------------------------------
		wxSplitterWindow&	splitter	= frame.GetSplitter();
		const int	nUpper	= frame.GetGraph(GRAPH_UPPER).GetSize().y;
		const int	nLower	= frame.GetGraph(GRAPH_LOWER).GetSize().y;
		HS_CHECK(splitter.IsSplit() && nUpper > 100 && std::abs(nUpper - nLower) <= 2);
		SetSeries(frame);
		doc.SetActiveGraph(GRAPH_UPPER);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestIndependent
	// [機能]	表示範囲、前の表示、設定、コマンドが面ごとに効くことと、操作した面が操作中になることを
	//			確かめる
	// [引数]	frame	: メインウィンドウ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestIndependent(CMainFrame& frame)
	{
		CMuFTDRDoc&	doc		= frame.GetDoc();
		CGraphView&	upper	= frame.GetGraph(GRAPH_UPPER);
		CGraphView&	lower	= frame.GetGraph(GRAPH_LOWER);
		const int	y		= 40;

		// 拡大と「前の表示」=======================================================================
		Mouse(upper, wxEVT_LEFT_DOWN, 100, y, true);
		Mouse(upper, wxEVT_MOTION, 300, y, true);
		Mouse(upper, wxEVT_LEFT_UP, 300, y, true);
		const SGraphLayout	layout	= upper.GetLayout();
		const int64_t		nFrom	= doc.GetStart(GRAPH_UPPER);
		const int64_t		nTo		= doc.GetEnd(GRAPH_UPPER);
		HS_CHECK(layout.map.nLeft == upper.ToPixel(upper.GetMarkerWidth()) && upper.GetMarkerWidth() > 0);
		HS_CHECK(nFrom > 0 && nTo < 9999 && Range(doc, GRAPH_LOWER, 0, 9999) && Range(doc, GRAPH_SINGLE, 0, 9999));
		HS_CHECK(!Enabled(frame, ID_STAT) && Enabled(frame, ID_VIEW_PREVIOUS));

		// クリックで操作中になる。下には前の範囲がない---------------------------------------------
		Click(lower, lower.GetSize().x / 2, y);
		HS_CHECK(doc.GetActiveGraph() == GRAPH_LOWER && !Enabled(frame, ID_VIEW_PREVIOUS));
		doc.SetRange(5000, 7000);
		HS_CHECK(Range(doc, GRAPH_LOWER, 5000, 7000) && Range(doc, GRAPH_UPPER, nFrom, nTo) && AxisMatches(doc));
		Menu(frame, ID_VIEW_ALL);
		HS_CHECK(Range(doc, GRAPH_LOWER, 0, 9999) && Range(doc, GRAPH_UPPER, nFrom, nTo));
		Menu(frame, ID_VIEW_PREVIOUS);
		HS_CHECK(Range(doc, GRAPH_LOWER, 5000, 7000) && Range(doc, GRAPH_UPPER, nFrom, nTo));
		Click(upper, upper.GetSize().x / 2, y);
		Menu(frame, ID_VIEW_PREVIOUS);
		HS_CHECK(Range(doc, GRAPH_UPPER, 0, 9999) && Range(doc, GRAPH_LOWER, 5000, 7000));

		// 右クリック、ホイール、キー、スクロールバー、フォーカスは、その面を操作中にしてから効く
		doc.SetRange(1000, 2000);
		Mouse(lower, wxEVT_RIGHT_DOWN, 200, y);
		HS_CHECK(doc.GetActiveGraph() == GRAPH_LOWER);
		s_ui.pPopup = nullptr;
		wxContextMenuEvent	context(wxEVT_CONTEXT_MENU, lower.GetId(), lower.ClientToScreen(wxPoint(200, y)));
		context.SetEventObject(&lower);
		upper.SetFocus();
		lower.GetEventHandler()->ProcessEvent(context);
		HS_CHECK(doc.GetActiveGraph() == GRAPH_LOWER && s_ui.pPopup == &lower);
		upper.SetFocus();
		HS_CHECK(doc.GetActiveGraph() == GRAPH_UPPER);
		Wheel(lower, -120);
		HS_CHECK(doc.GetActiveGraph() == GRAPH_LOWER && wxWindow::FindFocus() == &lower);
		HS_CHECK(Range(doc, GRAPH_LOWER, 5200, 7200) && Range(doc, GRAPH_UPPER, 1000, 2000));
		Key(upper, WXK_HOME);
		HS_CHECK(doc.GetActiveGraph() == GRAPH_UPPER && Range(doc, GRAPH_UPPER, 0, 1000)
			&& Range(doc, GRAPH_LOWER, 5200, 7200));
		Scroll(lower, wxEVT_SCROLLWIN_BOTTOM);
		HS_CHECK(doc.GetActiveGraph() == GRAPH_LOWER && Range(doc, GRAPH_LOWER, 7999, 9999)
			&& Range(doc, GRAPH_UPPER, 0, 1000));
		HS_CHECK(upper.GetScrollThumb(wxHORIZONTAL) == 1000 && lower.GetScrollThumb(wxHORIZONTAL) == 2000);
		HS_CHECK(upper.GetScrollPos(wxHORIZONTAL) == 0 && lower.GetScrollPos(wxHORIZONTAL) == 7999);

		// 設定と自動調整は面ごと。軸の固定は共通===================================================
		CHsLineChartCfgArray	cfg	= doc.GetCfg();
		cfg[1].m_dTo	= 2000.0;
		cfg.m_dwColorBG	= 0x102030;
		doc.ApplyCfg(cfg);
		HS_CHECK(doc.GetCfg(GRAPH_LOWER)[1].m_dTo == 2000.0 && doc.GetCfg(GRAPH_UPPER)[1].m_dTo == 1000.0);
		HS_CHECK(doc.GetCfg(GRAPH_UPPER).m_dwColorBG != 0x102030 && doc.GetCfg(GRAPH_SINGLE).m_dwColorBG != 0x102030);
		for (int n = 0; n < GRAPH_COUNT; ++n)
		{
			HS_CHECK(doc.GetCfg(n).m_bLockScale);
		}
		Menu(frame, ID_VIEW_LOCK_SCALE);
		for (int n = 0; n < GRAPH_COUNT; ++n)
		{
			HS_CHECK(!doc.GetCfg(n).m_bLockScale);
		}
		bool	abSelect[HS_CHART_SERIES]	= { true, true, true };
		frame.AutoScale(abSelect);
		HS_CHECK(doc.GetCfg(GRAPH_LOWER)[1].m_dTo != 2000.0 && doc.GetCfg(GRAPH_UPPER)[1].m_dTo == 1000.0
			&& doc.GetCfg(GRAPH_SINGLE)[1].m_dTo == 1000.0);

		// グラフのコマンドは2面でも使え、操作中の面に効く==========================================
		for (const int nId : { static_cast<int>(ID_LINE_ADD), static_cast<int>(ID_VIEW_SETUP), static_cast<int>(ID_VIEW_ALL),
			static_cast<int>(ID_VIEW_AUTOSCALE), static_cast<int>(ID_CLIP_RANGE), static_cast<int>(ID_FILTER),
			static_cast<int>(ID_SAVE_DISPLAY), static_cast<int>(wxID_COPY), static_cast<int>(ID_FORMULA_IN_RANGE),
			static_cast<int>(ID_AUTOLINE), static_cast<int>(ID_DELETE_RANGE), static_cast<int>(ID_INCLUDE_FIXED) })
		{
			HS_CHECK(Enabled(frame, nId));
		}
		HS_CHECK(!Enabled(frame, ID_COPY_ALL));
		// コピーは操作中の面の範囲-----------------------------------------------------------------
		doc.SetActiveGraph(GRAPH_UPPER);
		doc.SetRange(100, 104);
		s_ui.strClip.clear();
		Menu(frame, wxID_COPY);
		const wxString	strUpper	= s_ui.strClip;
		doc.SetActiveGraph(GRAPH_LOWER);
		doc.SetRange(300, 304);
		Menu(frame, wxID_COPY);
		HS_CHECK(!strUpper.empty() && !s_ui.strClip.empty() && strUpper != s_ui.strClip);
		// クリップは操作中の面の範囲---------------------------------------------------------------
		frame.ClipDispRange(1);
		HS_CHECK(doc.GetClipStart() == 300 && doc.GetClipEnd() == 304);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestLines
	// [機能]	読み取り線が両方の面に出て、どちらの面からも動かせて消せることを確かめる
	// [引数]	frame	: メインウィンドウ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestLines(CMainFrame& frame)
	{
		CMuFTDRDoc&	doc		= frame.GetDoc();
		CGraphView&	upper	= frame.GetGraph(GRAPH_UPPER);
		CGraphView&	lower	= frame.GetGraph(GRAPH_LOWER);
		// 面ごとに違う範囲にして線を追加-----------------------------------------------------------
		doc.SetActiveGraph(GRAPH_UPPER);
		doc.SetRange(0, 2000);
		doc.SetActiveGraph(GRAPH_LOWER);
		doc.SetRange(500, 1500);
		doc.GetLines().RemoveAll();
		doc.SetActiveGraph(GRAPH_UPPER);
		Menu(frame, ID_LINE_ADD);		// 操作中の面の中央
		HS_CHECK(doc.GetLines().GetSize() == 1 && doc.GetLines().GetAt(0) == 1000);
		Paint(frame);
		HS_CHECK(HasLinePixel(upper, 1000, 0xFF00FF) && HasLinePixel(lower, 1000, 0xFF00FF));

		// 下の面で線を動かす。上の範囲は変わらない-------------------------------------------------
		const int	x	= lower.LineX(1000);
		Mouse(lower, wxEVT_LEFT_DOWN, x, 40);
		Mouse(lower, wxEVT_MOTION, x + 100, 40);
		Mouse(lower, wxEVT_LEFT_UP, x + 100, 40);
		const int64_t	nPos	= doc.GetLines().GetAt(0);
		HS_CHECK(doc.GetActiveGraph() == GRAPH_LOWER && nPos > 1000 && Range(doc, GRAPH_UPPER, 0, 2000)
			&& Range(doc, GRAPH_LOWER, 500, 1500));
		HS_CHECK(HasLinePixel(upper, nPos, 0xFF00FF) && HasLinePixel(lower, nPos, 0xFF00FF));

		// Alt+D は操作中の面のマウスの位置。自動追加の現在位置も操作中の面-------------------------
		s_ui.bAlt = true;
		Mouse(upper, wxEVT_LEFT_DOWN, upper.LineX(1800), 40);
		Mouse(upper, wxEVT_LEFT_UP, upper.LineX(1800), 40);
		Mouse(upper, wxEVT_MOTION, upper.LineX(nPos), 40);
		Menu(frame, ID_LINE_DELETE);
		s_ui.bAlt = false;
		HS_CHECK(doc.GetLines().GetSize() == 0);
		HS_CHECK(!HasLinePixel(upper, nPos, 0xFF00FF) && !HasLinePixel(lower, nPos, 0xFF00FF));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestRenderCount
	// [機能]	描き直しは、変わった面だけであることを確かめる
	// [引数]	frame	: メインウィンドウ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestRenderCount(CMainFrame& frame)
	{
		CMuFTDRDoc&	doc		= frame.GetDoc();
		CGraphView&	single	= frame.GetGraph(GRAPH_SINGLE);
		CGraphView&	upper	= frame.GetGraph(GRAPH_UPPER);
		CGraphView&	lower	= frame.GetGraph(GRAPH_LOWER);
		// 今の描画の回数---------------------------------------------------------------------------
		doc.SetActiveGraph(GRAPH_UPPER);
		Paint(frame);
		const int	nSingle	= single.GetRenderCount();
		int			nUpper	= upper.GetRenderCount();
		int			nLower	= lower.GetRenderCount();
		const auto	Same	= [&]
		{
			return single.GetRenderCount() == nSingle && upper.GetRenderCount() == nUpper
				&& lower.GetRenderCount() == nLower;
		};

		// 操作中の面の変更と読み取り線は、曲線を描き直さない=======================================
		const bool	bModified	= doc.IsModified();
		Click(lower, 0, 40);
		Paint(frame);
		upper.SetFocus();
		Paint(frame);
		doc.GetLines().AddCenter(doc.GetStart(), doc.GetEnd());
		doc.NotifyLines();
		Paint(frame);
		HS_CHECK(Same() && doc.IsModified() == bModified);

		// 1つの面だけの変更------------------------------------------------------------------------
		doc.SetRange(100, 900);
		Paint(frame);
		++nUpper;
		HS_CHECK(Same());
		Wheel(lower, -120);
		Paint(frame);
		++nLower;
		HS_CHECK(Same());
		// 全部に効く変更---------------------------------------------------------------------------
		Menu(frame, ID_VIEW_IGNORE_DELAY);
		Paint(frame);
		++nUpper;
		++nLower;
		HS_CHECK(Same());
		Menu(frame, ID_VIEW_IGNORE_DELAY);
		Paint(frame);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestKeepState
	// [機能]	操作中の面の印、吹き出し、画面を切り替えた後の状態、分割の高さを確かめる
	// [引数]	frame	: メインウィンドウ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestKeepState(CMainFrame& frame)
	{
		CMuFTDRDoc&	doc		= frame.GetDoc();
		CGraphView&	upper	= frame.GetGraph(GRAPH_UPPER);
		CGraphView&	lower	= frame.GetGraph(GRAPH_LOWER);
		wxSplitterWindow&	splitter	= frame.GetSplitter();
		// 操作中の面の印===========================================================================
		doc.SetActiveGraph(GRAPH_UPPER);
		Paint(frame);
		HS_CHECK(upper.IsMarkerPressed() && !lower.IsMarkerPressed() && frame.GetGraph(GRAPH_SINGLE).GetMarkerWidth() == 0);
		const wxColour	clrOn	= MarkerPixel(upper);
		const wxColour	clrOff	= MarkerPixel(lower);
		HS_CHECK(clrOn != clrOff);
		Click(lower, 0, 40);		// 印の上のクリックは、面を選ぶだけ
		HS_CHECK(doc.GetActiveGraph() == GRAPH_LOWER && lower.GetBalloon().empty() && !lower.HasCapture());
		HS_CHECK(MarkerPixel(upper) == clrOff && MarkerPixel(lower) == clrOn);

		// バルーンは、ほかの面を操作すると閉じる===================================================
		Mouse(upper, wxEVT_LEFT_DOWN, upper.GetSize().x / 2, 40);
		HS_CHECK(!upper.GetBalloon().empty());
		Mouse(upper, wxEVT_LEFT_UP, upper.GetSize().x / 2, 40);
		doc.GetLines().RemoveAll();
		doc.GetLines().AddCenter(doc.GetStart(GRAPH_UPPER), doc.GetEnd(GRAPH_UPPER));
		const int	xLine	= upper.LineX(doc.GetLines().GetAt(0));
		Mouse(upper, wxEVT_MOTION, xLine, 40);
		Key(upper, WXK_SPACE);
		HS_CHECK(!upper.GetBalloon().empty());
		Click(lower, 0, 40);
		HS_CHECK(upper.GetBalloon().empty());
		doc.GetLines().RemoveAll();
		doc.NotifyLines();

		// 分割の位置を変え、範囲を覚える-----------------------------------------------------------
		splitter.SetSashPosition(150);
		splitter.UpdateSize();
		Pump();
		const int64_t	nStart1	= doc.GetStart(GRAPH_UPPER);
		const int64_t	nStart2	= doc.GetStart(GRAPH_LOWER);
		const int64_t	nEnd2	= doc.GetEnd(GRAPH_LOWER);

		// 同じ画面を選び直しても、操作中の面は変えない=============================================
		Menu(frame, ID_VIEW_GRAPH_DUAL);
		HS_CHECK(doc.GetActiveGraph() == GRAPH_LOWER);
		// 情報と結果の画面では、最後の番号のまま---------------------------------------------------
		Menu(frame, ID_VIEW_RESULT);
		Pump();
		HS_CHECK(doc.GetActiveGraph() == GRAPH_LOWER && !Enabled(frame, ID_VIEW_ALL));
		Menu(frame, ID_VIEW_INFO);
		Pump();
		HS_CHECK(doc.GetActiveGraph() == GRAPH_LOWER);
		// 1面と2面の切替え-------------------------------------------------------------------------
		Menu(frame, ID_VIEW_GRAPH);
		HS_CHECK(frame.GetView() == VIEW_GRAPH && doc.GetActiveGraph() == GRAPH_SINGLE
			&& wxWindow::FindFocus() == &frame.GetGraph(GRAPH_SINGLE));
		HS_CHECK(Range(doc, GRAPH_SINGLE, 0, 9999) && doc.GetStart() == 0);
		Menu(frame, ID_VIEW_INFO);
		HS_CHECK(doc.GetActiveGraph() == GRAPH_SINGLE);
		Menu(frame, ID_VIEW_GRAPH_DUAL);
		Pump();
		HS_CHECK(doc.GetActiveGraph() == GRAPH_UPPER && wxWindow::FindFocus() == &upper);
		HS_CHECK(doc.GetStart(GRAPH_UPPER) == nStart1 && Range(doc, GRAPH_LOWER, nStart2, nEnd2));
		HS_CHECK(splitter.GetSashPosition() == 150);

		// ウィンドウの高さを変えると、上の高さは保つ===============================================
		const wxSize	size	= frame.GetClientSize();
		for (const int nDelta : { 120, -100 })
		{
			frame.SetClientSize(size.x, size.y + nDelta);
			Pump();
			HS_CHECK(splitter.GetSashPosition() == 150 && upper.GetSize().y == 150);
		}
		frame.SetClientSize(size);
		Pump();

		// 面は消えない-----------------------------------------------------------------------------
		wxSplitterEvent	event(wxEVT_SPLITTER_DOUBLECLICKED, &splitter);
		event.SetEventObject(&splitter);
		splitter.GetEventHandler()->ProcessEvent(event);
		HS_CHECK(!event.IsAllowed() && splitter.IsSplit() && splitter.GetMinimumPaneSize() > 0);

		// 極端に小さくしても落ちない。戻すと両方の面が使える=======================================
		for (const wxSize& tiny : { wxSize(size.x, 60), wxSize(12, size.y), wxSize(1, 1) })
		{
			frame.SetClientSize(tiny);
			Paint(frame);
			upper.EnsureBitmap();
			lower.EnsureBitmap();
			Click(lower, 2, 2);
			Wheel(upper, -120);
			HS_CHECK(splitter.IsSplit());
		}
		frame.SetClientSize(size);
		Paint(frame);
		HS_CHECK(splitter.IsSplit() && upper.GetSize().y > 0 && lower.GetSize().y > 0 && lower.GetLayout().map.nWidth > 300);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestEdits
	// [機能]	データの編集と開き直しの後、3つの面がどれも正しい範囲と番号になることを確かめる
	// [引数]	frame	: メインウィンドウ
	//			strFile	: 開くデータ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestEdits(CMainFrame& frame, const wxString& strFile)
	{
		CMuFTDRDoc&	doc	= frame.GetDoc();
		// 面ごとに違う表示範囲にする
		const auto	SetRanges	= [&doc]
		{
			doc.SetActiveGraph(GRAPH_SINGLE);
			doc.SetRange(9000, 9999);
			doc.SetActiveGraph(GRAPH_UPPER);
			doc.SetRange(100, 300);
			doc.SetActiveGraph(GRAPH_LOWER);
			doc.SetRange(0, 8000);
		};
		HS_CHECK(frame.OpenFile(strFile));
		Menu(frame, ID_VIEW_GRAPH_DUAL);
		SetSeries(frame);
		// 1面と上は秒、下は%のまま。%の面は、編集の後も割合を保つ(旧版と同じ)======================
		for (const int n : { GRAPH_SINGLE, GRAPH_UPPER })
		{
			doc.SetActiveGraph(n);
			CHsLineChartCfgArray	cfg	= doc.GetCfg();
			cfg[HS_CHART_X].m_nChannel	= HS_TMD_TIME_SEC;
			cfg[HS_CHART_X].m_dFrom		= 0.0;
			cfg[HS_CHART_X].m_dTo		= doc.GetData().GetTime(HS_TMD_TIME_SEC, doc.GetLast());
			doc.ApplyCfg(cfg);
		}
		doc.SetLockScale(false);
		HS_CHECK(doc.GetCfg(GRAPH_LOWER)[HS_CHART_X].m_nChannel == HS_TIME_MODE_PERCENT);
		SetRanges();

		// チャンネルの挿入。番号は3つともずれる====================================================
		HS_CHECK(doc.InsertChannels(-1, HS_TMD_TYPE_U16, 2, nullptr) == EHsEditResult::Ok);
		for (int n = 0; n < GRAPH_COUNT; ++n)
		{
			HS_CHECK((Channels(doc, n) == std::vector<int>{ 2, 3, 4 }));
		}
		HS_CHECK(Range(doc, GRAPH_SINGLE, 9000, 9999) && Range(doc, GRAPH_UPPER, 100, 300) && Range(doc, GRAPH_LOWER, 0, 8000));
		Paint(frame);

		// 範囲の削除。点数に合わせて丸める=========================================================
		HS_CHECK(doc.DeleteRange(1000, 8999, nullptr) == EHsEditResult::Ok);
		HS_CHECK(doc.GetData().GetSteps() == 2000 && AxisMatches(doc));
		HS_CHECK(Range(doc, GRAPH_SINGLE, 1000, 1999) && Range(doc, GRAPH_UPPER, 100, 300)
			&& Range(doc, GRAPH_LOWER, 0, 1600));
		Paint(frame);

		// 追加=====================================================================================
		const double	dPercent	= doc.GetCfg(GRAPH_LOWER)[HS_CHART_X].m_dTo;
		HS_CHECK(doc.AppendBlank(3000, nullptr) == EHsEditResult::Ok);
		HS_CHECK(doc.GetLast() == 4999 && AxisMatches(doc));
		HS_CHECK(Range(doc, GRAPH_SINGLE, 1000, 1999) && Range(doc, GRAPH_UPPER, 100, 300)
			&& Range(doc, GRAPH_LOWER, 0, doc.GetData().GetPos(HS_TIME_MODE_PERCENT, dPercent)));
		HS_CHECK(doc.GetEnd(GRAPH_LOWER) > 3900);
		Paint(frame);

		// 換算の変更で、軸の範囲を3つとも戻す。固定中は戻さない====================================
		doc.SetLockScale(true);
		doc.EditChannelInfo(2, EHsChannelItem::Full, "700");
		for (int n = 0; n < GRAPH_COUNT; ++n)
		{
			HS_CHECK(doc.GetCfg(n)[1].m_dTo == 1000.0);
		}
		doc.SetLockScale(false);
		doc.EditChannelInfo(2, EHsChannelItem::Full, "600");
		for (int n = 0; n < GRAPH_COUNT; ++n)
		{
			HS_CHECK(doc.GetCfg(n)[1].m_dTo == 600.0);
		}
		Paint(frame);

		// 開き直し。範囲は全体になり、前の範囲はなくなる===========================================
		doc.SetModified(false);
		frame.GetDoc().Clear();		// 同じファイルは読み直さないので、閉じてから開く
		HS_CHECK(frame.OpenFile(strFile));
		for (int n = 0; n < GRAPH_COUNT; ++n)
		{
			doc.SetActiveGraph(n);
			HS_CHECK(Range(doc, n, 0, 9999) && !doc.CanRestore());
			HS_CHECK(doc.GetCfg(n)[HS_CHART_X].m_dFrom == 0.0);
		}
		// 軸の固定中は、面ごとの時間の範囲を引き継ぐ-----------------------------------------------
		SetRanges();
		doc.SetLockScale(true);
		frame.GetDoc().Clear();		// 同じファイルは読み直さないので、閉じてから開く
		HS_CHECK(frame.OpenFile(strFile));
		HS_CHECK(Range(doc, GRAPH_SINGLE, 9000, 9999) && Range(doc, GRAPH_UPPER, 100, 300)
			&& Range(doc, GRAPH_LOWER, 0, 8000));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestNoData
	// [機能]	2面表示のままデータを閉じた後に、操作しても問題がないことを確かめる
	// [引数]	frame	: メインウィンドウ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestNoData(CMainFrame& frame)
	{
		CMuFTDRDoc&	doc	= frame.GetDoc();
		Menu(frame, ID_VIEW_GRAPH_DUAL);
		Paint(frame);
		doc.Clear();
		Paint(frame);
		for (int n = 0; n < GRAPH_COUNT; ++n)
		{
			HS_CHECK(Range(doc, n, 0, 0));
		}
		HS_CHECK(!Enabled(frame, ID_VIEW_GRAPH_DUAL) && !Enabled(frame, ID_LINE_ADD) && !Enabled(frame, ID_VIEW_ALL));
		// データのない面の操作---------------------------------------------------------------------
		CGraphView&	lower	= frame.GetGraph(GRAPH_LOWER);
		Click(lower, lower.GetSize().x / 2, 40);
		Wheel(lower, -120);
		Key(lower, WXK_HOME);
		Scroll(lower, wxEVT_SCROLLWIN_BOTTOM);
		Paint(frame);
		HS_CHECK(doc.GetActiveGraph() == GRAPH_LOWER && lower.IsMarkerPressed() && Range(doc, GRAPH_LOWER, 0, 0));
		CaptureInPlace(frame, "dual_empty");
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CaptureDual
	// [機能]	2面と1面の画面の画像を保存する
	// [引数]	frame	: メインウィンドウ
	//			strFile	: 開くデータ
	// [戻値]	なし
	// [備考]	--png の指定がなければ何もしない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void CaptureDual(CMainFrame& frame, const wxString& strFile)
	{
		if (g_strHsTestPng.empty())
		{
			return;
		}
		CMuFTDRDoc&	doc	= frame.GetDoc();
		HS_CHECK(frame.OpenFile(strFile));
		Menu(frame, ID_VIEW_GRAPH_DUAL);
		SetSeries(frame);
		doc.SetActiveGraph(GRAPH_LOWER);
		doc.SetRange(1000, 3000);
		doc.GetLines().AddCenter(1000, 3000);
		doc.NotifyLines();
		Paint(frame);
		CaptureInPlace(frame, "dual");
		Menu(frame, ID_VIEW_GRAPH);
		Paint(frame);
		CaptureInPlace(frame, "single");
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	RunTests
	// [機能]	一時フォルダーにデータを作り、2面表示の試験を順に実行する
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void RunTests()
	{
		// データとウィンドウの用意-----------------------------------------------------------------
		s_dir = fs::temp_directory_path() / HsTestTempName(u8"hs_ui_dual_");
		fs::remove_all(s_dir);
		fs::create_directories(s_dir);
		const wxString	strFile	= MakeTmd("main", 10000);
		CMainFrame*	pFrame	= new CMainFrame(wxString());
		pFrame->SetClientSize(pFrame->FromDIP(wxSize(900, 600)));
		// 描画を確かめるので、画面の外に表示する---------------------------------------------------
		pFrame->Move(-30000, -30000);
		pFrame->ShowWithoutActivating();
		HsTestShow(*pFrame);
		Pump();
		// 試験の実行-------------------------------------------------------------------------------
		std::printf("-- Switch\n");
		TestSwitch(*pFrame, strFile);
		std::printf("-- Independent\n");
		TestIndependent(*pFrame);
		std::printf("-- Lines\n");
		TestLines(*pFrame);
		std::printf("-- RenderCount\n");
		TestRenderCount(*pFrame);
		std::printf("-- KeepState\n");
		TestKeepState(*pFrame);
		std::printf("-- Edits\n");
		TestEdits(*pFrame, strFile);
		CaptureDual(*pFrame, strFile);
		std::printf("-- NoData\n");
		TestNoData(*pFrame);
		// 後始末-----------------------------------------------------------------------------------
		HS_CHECK(s_ui.astrMessage.empty());
		pFrame->Destroy();
		Pump();
		std::error_code	ec;
		fs::remove_all(s_dir, ec);
	}
}

// 試験用のアプリケーションを登録する(HsTestUi.h)
wxIMPLEMENT_APP_NO_MAIN(CHsTestApp);

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	main
// [機能]	wxWidgets を初期化して2面表示の試験を実行する
// [引数]	argc	: 引数の数
//			argv	: 引数。--png <出力フォルダー> で画像を保存する
// [戻値]	0:全部成功、1:失敗あり、または初期化の失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int main(int argc, char** argv)
{
	return HsTestGuiMain(argc, argv, s_ui, RunTests);
}
