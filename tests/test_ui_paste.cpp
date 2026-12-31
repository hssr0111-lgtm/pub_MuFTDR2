//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	test_ui_paste.cpp
//	目的		:	設定画面の表(CHsDlgGrid)のコピー、貼り付け、消去、切り取りの試験。クリップボードは試験の中の文字列に
//					差し替える
//	作成		:	2026/12/29	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <filesystem>
#include <functional>
#include <vector>

#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/choice.h>
#include <wx/frame.h>
#include <wx/textctrl.h>

#include "AppSettings.h"
#include "AutoLineDlgs.h"
#include "BatchDlgs.h"
#include "DlgGrid.h"
#include "DistanceLayoutDlg.h"
#include "HsTestStation.h"
#include "HsTestTmd.h"
#include "HsTestUi.h"
#include "SelectTagDlg.h"
#include "SetupExtGraphDlg.h"
#include "SetupGraphDlg.h"
#include "doc/MuFTDRDoc.h"

namespace fs = std::filesystem;

namespace
{
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	画面の試験で CUiHost の代わりをする。クリップボードは文字列、色の選択は回数を数える
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CTestUi : public CUiHost
	{
	public:
		void Message(wxWindow*, const wxString& str, long) override		{ astrMessage.Add(str);	}
		bool SetClipboard(const wxString& str) override					{ if (bClipFail) { return false; } strClip = str; return true;	}
		bool GetClipboard(wxString& str) override						{ str = strClip; return true;	}
		int ShowModal(wxDialog& dlg) override							{ return fnModal ? fnModal(dlg) : wxID_CANCEL;	}
		bool AskColour(wxWindow*, uint32_t&) override					{ ++nColour; return false;	}

		wxArrayString	astrMessage;		// 出したメッセージ
		wxString		strClip;			// クリップボードの代わり
		bool			bClipFail	= false;	// true:クリップボードへ写せない
		int				nColour	= 0;		// 色の選択を開いた回数(詳細グラフ)
		std::function<int(wxDialog&)>	fnModal;	// ダイアログの操作。なければ取消
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	グラフ表示設定の受け取る側の代わり。適用された設定を覚える
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CGraphTarget : public IGraphCfgTarget
	{
	public:
		void		ApplyGraphCfg(const CHsLineChartCfgArray& c) override	{ cfg = c; ++nApply;	}
		wxString	AskGraphCfgPath(wxWindow*, bool) override				{ return wxString();	}
		void		OnGraphCfgFile(const wxString&) override				{}
		int			GetGraphFontSize() const override						{ return 90;			}
		void		SetGraphFontSize(int) override							{}
		HsDistanceOption	GetDistanceOption() const override				{ return option;		}
		void		SetDistanceOption(const HsDistanceOption& o) override	{ option = o;			}

		HsDistanceOption		option;			// 距離順の配置の指定
		CHsLineChartCfgArray	cfg;			// 適用された設定
		int						nApply	= 0;	// 適用の回数
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	詳細グラフの設定の受け取る側の代わり。ファイルは扱わない
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CExtTarget : public IExtGraphCfgTarget
	{
	public:
		wxString	AskExtGraphPath(wxWindow*, bool) override		{ return wxString();	}
		void		OnExtGraphFile(const wxString&, bool) override	{}
	};

	CTestUi		s_ui;		// 画面の代わり
	fs::path	s_dir;		// 一時フォルダー

	// グラフ表示設定の表の列
	enum { DISP, ITEM, COLOR, WIDTH, FROM, TO, TICK, POS, HEIGHT };

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Button
	// [機能]	ボタンを押したのと同じイベントを送る
	// [引数]	dlg	: ボタンの親
	//			nId	: ボタンの ID
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Button(wxWindow& dlg, int nId)
	{
		wxCommandEvent	event(wxEVT_BUTTON, nId);
		event.SetEventObject(dlg.FindWindow(nId));
		dlg.FindWindow(nId)->GetEventHandler()->ProcessEvent(event);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Key
	// [機能]	キーを押したイベントを表へ送る
	// [引数]	grid		: 表
	//			nKey		: キー
	//			nModifiers	: 押している修飾キー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Key(wxGrid& grid, int nKey, int nModifiers = wxMOD_CONTROL)
	{
		wxKeyEvent	event(wxEVT_KEY_DOWN);
		event.SetEventObject(&grid);
		event.m_keyCode		= nKey;
		event.SetControlDown((nModifiers & wxMOD_CONTROL) != 0);
		event.SetShiftDown((nModifiers & wxMOD_SHIFT) != 0);
		grid.GetEventHandler()->ProcessEvent(event);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Paste
	// [機能]	クリップボードの文字列を決めて、Ctrl+V で貼り付ける
	// [引数]	grid	: 表
	//			str		: クリップボードの文字列
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Paste(wxGrid& grid, const wxString& str)
	{
		s_ui.strClip = str;
		Key(grid, 'V');
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Cursor
	// [機能]	現在のセルを移して、選択を解除する
	// [引数]	grid	: 表
	//			nRow	: 行
	//			nCol	: 列
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Cursor(wxGrid& grid, int nRow, int nCol)
	{
		grid.ClearSelection();
		grid.SetGridCursor(nRow, nCol);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Mouse
	// [機能]	表の本体へ、セルの中央の位置のマウスのイベントを送る
	// [引数]	grid		: 表
	//			type		: イベントの種類
	//			nRow		: 行
	//			nCol		: 列
	//			nModifiers	: 押しているキー
	// [戻値]	なし
	// [備考]	左ボタンは、離すイベントのほかは押したままにする
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Mouse(wxGrid& grid, wxEventType type, int nRow, int nCol, int nModifiers = wxMOD_NONE)
	{
		const wxRect	rect	= grid.CellToRect(nRow, nCol);
		const wxPoint	pt		= grid.CalcScrolledPosition(wxPoint(rect.x + rect.width / 2, rect.y + rect.height / 2));
		wxMouseEvent	event(type);
		event.SetEventObject(grid.GetGridWindow());
		event.SetPosition(pt);
		event.SetLeftDown(type != wxEVT_LEFT_UP);
		event.SetControlDown((nModifiers & wxMOD_CONTROL) != 0);
		event.SetShiftDown((nModifiers & wxMOD_SHIFT) != 0);
		grid.GetGridWindow()->GetEventHandler()->ProcessEvent(event);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Click
	// [機能]	セルを左ボタンで押して離し、後から呼ぶ処理も済ませる
	// [引数]	grid		: 表
	//			nRow		: 行
	//			nCol		: 列
	//			nModifiers	: 押している修飾キー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Click(wxGrid& grid, int nRow, int nCol, int nModifiers = wxMOD_NONE)
	{
		Mouse(grid, wxEVT_LEFT_DOWN, nRow, nCol, nModifiers);
		Mouse(grid, wxEVT_LEFT_UP, nRow, nCol, nModifiers);
		Pump();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Selected
	// [機能]	選んでいるセルを数える
	// [引数]	grid	: 表
	// [戻値]	セルの数
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int Selected(const wxGrid& grid)
	{
		int	n	= 0;
		for (int nRow = 0; nRow < grid.GetNumberRows(); ++nRow)
		{
			for (int nCol = 0; nCol < grid.GetNumberCols(); ++nCol)
			{
				n += grid.IsInSelection(nRow, nCol) ? 1 : 0;
			}
		}
		return n;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	LoadData
	// [機能]	4ch の小さいデータを作って読み込む。タグ名の1つはカンマを含む
	// [引数]	doc	: 読み込み先
	// [戻値]	true:成功
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool LoadData(CMuFTDRDoc& doc)
	{
		std::vector<HSS_TMD_DATAINFO>	info	= { HsTestInfo("A", 0.0f, 100.0f), HsTestInfo("B,x", 0.0f, 200.0f),
			HsTestInfo("C", 0.0f, 300.0f), HsTestInfo("D", 0.0f, 400.0f) };
		const std::vector<uint16_t>		data(100 * info.size(), 1);
		CHsDataMF						mf;
		return HsTestLoadU16(mf, s_dir, info, data)
			&& doc.Load(ToWx(s_dir / "t.tmd").utf8_str(), nullptr, ToWx(s_dir).utf8_str()) == EHsImportResult::Ok;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestSetupGraph
	// [機能]	グラフ表示設定の表で、コピー、貼り付け、まとめ貼り付け、色の選択の開き方を確かめる
	// [引数]	frame	: 親のフレーム
	//			doc		: データと設定
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestSetupGraph(wxFrame& frame, const CMuFTDRDoc& doc)
	{
		// 1～5行目は表示、6行目は非表示にする
		CHsLineChartCfgArray	cfg	= doc.GetCfg();
		for (int i = 1; i <= 8; ++i)
		{
			cfg[i].m_bDisp		= i <= 5;
			cfg[i].m_nChannel	= 0;
			cfg[i].m_dwColor	= 0x010203;
			cfg[i].m_nLineWidth	= 1;
			cfg[i].m_dFrom		= 0.0;
			cfg[i].m_dTo		= 100.0;
			cfg[i].m_nDispST	= 0;
			cfg[i].m_nDispRNG	= 100;
		}
		CGraphTarget	target;
		CSetupGraphDlg	dlg(&frame, doc.GetData(), cfg, target);
		HsTestShow(dlg);
		CHsDlgGrid&	grid	= static_cast<CHsDlgGrid&>(*dlg.FindWindow(CSetupGraphDlg::ID_GRID));
		const auto	Colour	= [&grid](int nRow) { return grid.GetCellBackgroundColour(nRow, COLOR);	};
		const auto	Value	= [&grid](int nRow, int nCol) { return grid.GetCellValue(nRow, nCol);	};

		// 色のコピーは 00BBGGRR の8桁。1色を選んだ複数の行へ、非表示の行は飛ばす------------------
		Cursor(grid, 0, COLOR);
		Key(grid, 'C');
		HS_CHECK(s_ui.strClip == "00030201");
		grid.SelectBlock(1, COLOR, 2, COLOR);
		grid.SelectBlock(5, COLOR, 5, COLOR, true);
		grid.SelectBlock(4, COLOR, 4, COLOR, true);
		const wxColour	colOld	= Colour(5);
		Paste(grid, "00ff8040");
		HS_CHECK(Colour(1) == wxColour(0x40, 0x80, 0xFF) && Colour(2) == Colour(1) && Colour(4) == Colour(1));
		HS_CHECK(Colour(3) != Colour(1) && Colour(5) == colOld);
		// 8桁の16進でないものは入らない
		Paste(grid, "ff");
		Paste(grid, "0000000g");
		HS_CHECK(Colour(1) == wxColour(0x40, 0x80, 0xFF));

		// 色と数値の複数列。範囲外、数値でない文字、選択肢にない項目は飛ばす------------------------
		Cursor(grid, 0, COLOR);
		Paste(grid, "000000ff\t5\t-10\t10\t5\t20\t30\r\n0000ff00\t11\tabc\t1e2\t\t101\t50.5\r\n");
		HS_CHECK(Colour(0) == wxColour(255, 0, 0) && Value(0, WIDTH) == "5" && Value(0, POS) == "20"
			&& Value(0, HEIGHT) == "30");
		double	d	= 0.0;
		HS_CHECK(Value(0, FROM).ToCDouble(&d) && d == -10.0 && Value(0, TO).ToCDouble(&d) && d == 10.0);
		HS_CHECK(Colour(1) == wxColour(0, 255, 0) && Value(1, WIDTH) == "1" && Value(1, FROM).ToCDouble(&d) && d == 0.0);
		HS_CHECK(Value(1, TO).ToCDouble(&d) && d == 100.0 && Value(1, POS) == "0" && Value(1, HEIGHT) == "100");
		HS_CHECK(grid.IsInSelection(1, HEIGHT) && grid.IsInSelection(0, COLOR) && Selected(grid) == 14);
		Cursor(grid, 2, ITEM);
		const wxString	strItem	= Value(2, ITEM);
		Paste(grid, "9:none");
		HS_CHECK(Value(2, ITEM) == strItem);

		// カンマは区切り(旧版)。ただし、項目名の中のカンマは壊さない--------------------------------
		const wxString	strComma	= "2:B,x(B,x)";
		Cursor(grid, 2, ITEM);
		Paste(grid, strComma);
		HS_CHECK(Value(2, ITEM) == strComma && Value(2, TO).ToCDouble(&d) && d == 200.0);
		Cursor(grid, 3, ITEM);
		Paste(grid, strComma + ",00000000,3");
		HS_CHECK(Value(3, ITEM) == strComma && Colour(3) == wxColour(0, 0, 0) && Value(3, WIDTH) == "3");

		// はみ出す分は捨てる--------------------------------------------------------------------------
		Cursor(grid, 4, HEIGHT);
		Paste(grid, "40\t7\t8\r\n50\r\n");		// 6行目は非表示なので入らない
		HS_CHECK(Value(4, HEIGHT) == "40" && Value(5, HEIGHT) == "100" && Selected(grid) == 2);
		Cursor(grid, grid.GetNumberRows() - 1, HEIGHT);
		Paste(grid, "1\t2\r\n3\r\n");
		HS_CHECK(grid.GetNumberCols() == 9 && grid.GetNumberRows() == HS_CHART_SERIES);

		// 「表示」を入れると、右の欄にも左から順に入る------------------------------------------------
		Cursor(grid, 5, DISP);
		HS_CHECK(grid.IsReadOnly(5, ITEM));
		Paste(grid, "1\t" + strComma + "\t00112233\t4\t1\t2");
		HS_CHECK(Value(5, DISP) == "1" && !grid.IsReadOnly(5, ITEM) && Value(5, ITEM) == strComma);
		HS_CHECK(Colour(5) == wxColour(0x33, 0x22, 0x11) && Value(5, WIDTH) == "4" && Value(5, TO).ToCDouble(&d) && d == 2.0);
		Key(grid, 'C', wxMOD_CONTROL);
		HS_CHECK(s_ui.strClip.StartsWith("1\t" + strComma + "\t00112233\t4\t"));
		Cursor(grid, 6, DISP);
		Key(grid, WXK_INSERT, wxMOD_CONTROL);
		HS_CHECK(s_ui.strClip == "0");
		Cursor(grid, 5, DISP);
		s_ui.strClip = "0";
		Key(grid, WXK_INSERT, wxMOD_SHIFT);
		HS_CHECK(Value(5, DISP).empty() && grid.IsReadOnly(5, ITEM));

		// 飛び飛びの選択のコピーは、選んでいないセルが空----------------------------------------------
		Cursor(grid, 0, WIDTH);
		grid.SelectBlock(0, WIDTH, 0, WIDTH);
		grid.SelectBlock(1, POS, 1, POS, true);
		Key(grid, 'C');
		HS_CHECK(s_ui.strClip == "5\t\t\t\t\r\n\t\t\t\t0");

		// セルの編集中は、表の貼り付けをしない--------------------------------------------------------
		Cursor(grid, 0, WIDTH);
		grid.EnableCellEditControl();
		HS_CHECK(grid.IsCellEditControlShown());
		Paste(grid, "7");
		HS_CHECK(Value(0, WIDTH) == "5");
		grid.DisableCellEditControl();

		// 色のセル。押して離すと選択の画面(取消で返る)、ドラッグと Shift、Ctrl は選択----------------
		int	nOpen	= 0;
		grid.Bind(wxEVT_HS_GRID_COLOUR_CLICK, [&nOpen](wxGridEvent&) { ++nOpen; });		// 画面は開かない
		Cursor(grid, 0, WIDTH);
		Click(grid, 0, COLOR);
		HS_CHECK(nOpen == 1);
		Cursor(grid, 0, WIDTH);
		Mouse(grid, wxEVT_LEFT_DOWN, 0, COLOR);
		Mouse(grid, wxEVT_MOTION, 1, COLOR);
		Mouse(grid, wxEVT_MOTION, 3, COLOR);
		Mouse(grid, wxEVT_LEFT_UP, 3, COLOR);
		Pump();
		HS_CHECK(nOpen == 1 && Selected(grid) == 4);
		Cursor(grid, 1, WIDTH);
		grid.SetGridCursor(1, COLOR);
		Click(grid, 3, COLOR, wxMOD_SHIFT);
		HS_CHECK(nOpen == 1 && Selected(grid) == 3);
		Cursor(grid, 0, COLOR);
		Click(grid, 2, COLOR, wxMOD_CONTROL);
		Click(grid, 4, COLOR, wxMOD_CONTROL);
		HS_CHECK(nOpen == 1 && Selected(grid) == 3 && grid.IsInSelection(0, COLOR) && !grid.IsInSelection(1, COLOR));
		Cursor(grid, 0, WIDTH);
		Key(grid, WXK_DOWN, wxMOD_SHIFT);
		Key(grid, WXK_DOWN, wxMOD_SHIFT);
		HS_CHECK(Selected(grid) == 3);

		// 適用で設定に入り、取消では渡らない----------------------------------------------------------
		Button(dlg, wxID_APPLY);
		HS_CHECK(target.nApply == 1 && s_ui.astrMessage.empty());
		HS_CHECK(target.cfg[1].m_dwColor == 0xFF0000 && target.cfg[2].m_dwColor == 0x00FF00);
		HS_CHECK(target.cfg[3].m_dwColor == 0x4080FF && target.cfg[5].m_dwColor == 0x4080FF);
		HS_CHECK(target.cfg[1].m_nLineWidth == 5 && target.cfg[1].m_dFrom == -10.0 && target.cfg[4].m_nLineWidth == 3);
		Cursor(grid, 0, COLOR);
		Paste(grid, "00ffffff");
		Button(dlg, wxID_CANCEL);
		HS_CHECK(target.nApply == 1 && target.cfg[1].m_dwColor == 0xFF0000 && cfg[1].m_dwColor == 0x010203);
		dlg.Hide();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestSetupExtGraph
	// [機能]	詳細グラフの設定の2つの表で、色の貼り付けと、文字の列のカンマを確かめる
	// [引数]	frame	: 親のフレーム
	//			doc		: データ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestSetupExtGraph(wxFrame& frame, const CMuFTDRDoc& doc)
	{
		using D = CSetupExtGraphDlg;
		CHsExtGraph	graph;
		int			nUnit	= 0;
		HS_CHECK(graph.LoadBuiltin(HS_EXT_VIEW_NORMAL, nUnit));
		CExtTarget	target;
		D			dlg(&frame, doc.GetData(), graph, HS_EXT_VIEW_NORMAL, nUnit, 0, target);
		HsTestShow(dlg);
		CHsDlgGrid&	layers	= static_cast<CHsDlgGrid&>(*dlg.FindWindow(D::ID_LAYER_GRID));
		CHsDlgGrid&	series	= static_cast<CHsDlgGrid&>(*dlg.FindWindow(D::ID_SERIES_GRID));
		const int	nColour	= dlg.GetSeriesColumn(D::SERIES_COLOR);
		HS_CHECK(series.GetNumberRows() >= 3 && layers.GetNumberRows() >= 2);

		// 色を複数の行へ
		Cursor(series, 0, nColour);
		series.SelectBlock(0, nColour, 2, nColour);
		Paste(series, "00ff8040\r\n");
		HS_CHECK(series.GetCellBackgroundColour(2, nColour) == wxColour(0x40, 0x80, 0xFF));
		// 凡例と軸タイトルのカンマは、区切りにしない
		Cursor(series, 0, dlg.GetSeriesColumn(D::SERIES_COMMENT));
		Paste(series, "a,b");
		Cursor(layers, 1, D::LAYER_TITLE);
		Paste(layers, "x,y\t-5\t15\t5");
		HS_CHECK(layers.GetCellValue(1, D::LAYER_TITLE) == "x,y");
		// フォントの欄(読み取り専用)は飛ばす
		const wxString	strFont	= layers.GetCellValue(1, D::LAYER_LABEL_FONT);
		Cursor(layers, 1, D::LAYER_LABEL_FONT);
		Paste(layers, "abc");
		HS_CHECK(layers.GetCellValue(1, D::LAYER_LABEL_FONT) == strFont);
		// 数値の形式と小数桁は、選択肢にある値だけを受け付ける
		Cursor(layers, 1, D::LAYER_FORMAT);
		Paste(layers, wxString::FromUTF8("指数\t3"));
		HS_CHECK(layers.GetCellValue(1, D::LAYER_FORMAT) == wxString::FromUTF8("指数") && layers.GetCellValue(1, D::LAYER_DECIMAL) == "3");
		Cursor(layers, 1, D::LAYER_FORMAT);
		Paste(layers, wxString::FromUTF8("x\t16"));
		HS_CHECK(layers.GetCellValue(1, D::LAYER_FORMAT) == wxString::FromUTF8("指数") && layers.GetCellValue(1, D::LAYER_DECIMAL) == "3");
		// 項目は選択肢から選んだときと同じく、タグが変わる
		Cursor(series, 1, dlg.GetSeriesColumn(D::SERIES_ITEM));
		Paste(series, "3:C(C)");
		// 色の欄は押して離すと色の選択を開く
		const int	nOpen	= s_ui.nColour;
		Click(series, 0, nColour);
		HS_CHECK(s_ui.nColour == nOpen + 1);
		Click(series, 1, nColour, wxMOD_SHIFT);
		HS_CHECK(s_ui.nColour == nOpen + 1);

		dlg.Move(-30000, -30000);
		dlg.ShowWithoutActivating();
		Button(dlg, wxID_OK);
		HS_CHECK(!dlg.IsShown() && s_ui.astrMessage.empty());
		const CHsExtGraph&	result	= dlg.GetGraph();
		HS_CHECK(result.m_aSeries[0].dwColor == 0x4080FF && result.m_aSeries[2].dwColor == 0x4080FF);
		HS_CHECK(result.m_aSeries[0].strComment == CHsString("a,b"));
		HS_CHECK(result.m_aSeries[1].strTag == CHsString("C"));
		HS_CHECK(result.m_aLayer[0].axisY.strLabel == CHsString("x,y") && result.m_aLayer[0].axisY.dFrom == -5.0
			&& result.m_aLayer[0].axisY.dTo == 15.0);
		dlg.Hide();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestReadOnlyGrid
	// [機能]	入力できない表は、貼り付けず、コピーはできることを確かめる
	// [引数]	frame	: 親のフレーム
	//			doc		: データ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestReadOnlyGrid(wxFrame& frame, const CMuFTDRDoc& doc)
	{
		CSelectTagDlg	dlg(&frame, doc.GetData(), 0);
		CHsDlgGrid&		grid	= static_cast<CHsDlgGrid&>(*dlg.FindWindow(CSelectTagDlg::ID_GRID));
		const wxString	str		= grid.GetCellValue(0, 0);
		Cursor(grid, 0, 0);
		Paste(grid, "zzz");
		HS_CHECK(grid.GetCellValue(0, 0) == str && !grid.PasteCells());
		Key(grid, 'C');
		HS_CHECK(s_ui.strClip == str);
		// Delete は何もせず、Ctrl+X と Shift+Delete はコピーだけ
		Key(grid, WXK_DELETE, wxMOD_NONE);
		HS_CHECK(grid.GetCellValue(0, 0) == str && !grid.ClearCells());
		s_ui.strClip.clear();
		Key(grid, 'X');
		HS_CHECK(s_ui.strClip == str && grid.GetCellValue(0, 0) == str);
		s_ui.strClip.clear();
		Key(grid, WXK_DELETE, wxMOD_SHIFT);
		HS_CHECK(s_ui.strClip == str && grid.GetCellValue(0, 0) == str);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestClearCut
	// [機能]	Delete の消去と、Ctrl+X、Shift+Delete の切り取りを確かめる
	// [引数]	frame	: 親のフレーム
	//			doc		: データと設定
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestClearCut(wxFrame& frame, const CMuFTDRDoc& doc)
	{
		// 1、2行目は表示、3行目は非表示
		CHsLineChartCfgArray	cfg	= doc.GetCfg();
		for (int i = 1; i <= 3; ++i)
		{
			cfg[i].m_bDisp		= i <= 2;
			cfg[i].m_nChannel	= 0;
			cfg[i].m_dwColor	= 0x010203;
			cfg[i].m_nLineWidth	= 3;
			cfg[i].m_dFrom		= 0.0;
			cfg[i].m_dTo		= 100.0;
			cfg[i].m_nDispST	= 0;
			cfg[i].m_nDispRNG	= 100;
		}
		CGraphTarget	target;
		CSetupGraphDlg	dlg(&frame, doc.GetData(), cfg, target);
		HsTestShow(dlg);
		CHsDlgGrid&	grid	= static_cast<CHsDlgGrid&>(*dlg.FindWindow(CSetupGraphDlg::ID_GRID));
		const auto	Value	= [&grid](int nRow, int nCol) { return grid.GetCellValue(nRow, nCol);	};
		int			nChanged	= 0;
		wxString	strOld;
		grid.Bind(wxEVT_GRID_CELL_CHANGED, [&](wxGridEvent& event)
		{
			++nChanged;
			strOld = event.GetString();
			event.Skip();
		});

		// 現在のセル。手で入力したときと同じイベントが出て、変わらなければ出ない----------------------
		Cursor(grid, 0, WIDTH);
		Key(grid, WXK_DELETE, wxMOD_NONE);
		HS_CHECK(Value(0, WIDTH).empty() && nChanged == 1 && strOld == "3");
		Key(grid, WXK_DELETE, wxMOD_NONE);
		HS_CHECK(nChanged == 1);
		Cursor(grid, 0, POS);
		Key(grid, WXK_NUMPAD_DELETE, wxMOD_NONE);
		HS_CHECK(Value(0, POS).empty() && nChanged == 2);
		// 手で空にして確定したときも、同じく空になる
		Cursor(grid, 0, HEIGHT);
		grid.EnableCellEditControl();
		wxTextCtrl*	pText	= nullptr;
		{
			wxGridCellEditor*	pEditor	= grid.GetCellEditor(0, HEIGHT);
			pText = wxDynamicCast(pEditor->GetWindow(), wxTextCtrl);
			pEditor->DecRef();
		}
		HS_CHECK(pText != nullptr);
		if (pText)
		{
			pText->ChangeValue(wxString());
		}
		// 編集中の Delete は、表の消去にしない
		Cursor(grid, 0, HEIGHT);
		grid.DisableCellEditControl();
		HS_CHECK(Value(0, HEIGHT).empty());
		Cursor(grid, 0, TO);
		grid.EnableCellEditControl();
		const wxString	strTo	= Value(0, TO);
		Key(grid, WXK_DELETE, wxMOD_NONE);
		HS_CHECK(!strTo.empty() && Value(0, TO) == strTo);
		grid.DisableCellEditControl();

		// 選択の範囲。チェック、選択肢、色、入力できない行は残す--------------------------------------
		const wxString	strItem		= Value(1, ITEM);
		const wxColour	colour		= grid.GetCellBackgroundColour(1, COLOR);
		const wxString	strHidden	= Value(2, WIDTH);
		grid.ClearSelection();
		grid.SelectBlock(1, DISP, 2, HEIGHT);
		nChanged = 0;
		Key(grid, WXK_DELETE, wxMOD_NONE);
		HS_CHECK(Value(1, DISP) == "1" && !strItem.empty() && Value(1, ITEM) == strItem);
		HS_CHECK(grid.GetCellBackgroundColour(1, COLOR) == colour);
		HS_CHECK(Value(1, WIDTH).empty() && Value(1, FROM).empty() && Value(1, TO).empty() && Value(1, TICK).empty()
			&& Value(1, POS).empty() && Value(1, HEIGHT).empty());
		HS_CHECK(!strHidden.empty() && Value(2, WIDTH) == strHidden && nChanged == 6);
		// 空の欄は、手で空にしたときと同じく適用で知らせる
		Button(dlg, wxID_APPLY);
		HS_CHECK(target.nApply == 0 && s_ui.astrMessage.size() == 1);
		s_ui.astrMessage.clear();

		// 切り取り。写せたときだけ消去する------------------------------------------------------------
		Cursor(grid, 1, WIDTH);
		Paste(grid, "4\t5\t6");
		grid.ClearSelection();
		grid.SelectBlock(1, WIDTH, 1, WIDTH);
		s_ui.bClipFail = true;
		Key(grid, 'X');
		HS_CHECK(Value(1, WIDTH) == "4" && !grid.CutCells() && Value(1, WIDTH) == "4");
		s_ui.bClipFail = false;
		Key(grid, 'X');
		HS_CHECK(s_ui.strClip == "4" && Value(1, WIDTH).empty());
		Cursor(grid, 1, FROM);
		double	d	= 0.0;
		Key(grid, WXK_DELETE, wxMOD_SHIFT);
		HS_CHECK(s_ui.strClip.ToCDouble(&d) && d == 5.0 && Value(1, FROM).empty());
		// 色はコピーするが、消さない
		Cursor(grid, 1, COLOR);
		Key(grid, 'X');
		HS_CHECK(s_ui.strClip == "00030201" && grid.GetCellBackgroundColour(1, COLOR) == colour);
		dlg.Hide();

		// 文字の列(詳細グラフの軸タイトルと凡例)----------------------------------------------------
		using D = CSetupExtGraphDlg;
		CHsExtGraph	graph;
		int			nUnit	= 0;
		HS_CHECK(graph.LoadBuiltin(HS_EXT_VIEW_NORMAL, nUnit));
		CExtTarget	extTarget;
		D			ext(&frame, doc.GetData(), graph, HS_EXT_VIEW_NORMAL, nUnit, 0, extTarget);
		HsTestShow(ext);
		CHsDlgGrid&	layers		= static_cast<CHsDlgGrid&>(*ext.FindWindow(D::ID_LAYER_GRID));
		CHsDlgGrid&	series		= static_cast<CHsDlgGrid&>(*ext.FindWindow(D::ID_SERIES_GRID));
		const int	nComment	= ext.GetSeriesColumn(D::SERIES_COMMENT);
		Cursor(layers, 1, D::LAYER_TITLE);
		Paste(layers, "title");
		Key(layers, 'X');
		HS_CHECK(s_ui.strClip == "title" && layers.GetCellValue(1, D::LAYER_TITLE).empty());
		Cursor(series, 0, nComment);
		Paste(series, "memo");
		Key(series, WXK_DELETE, wxMOD_NONE);
		HS_CHECK(series.GetCellValue(0, nComment).empty());
		ext.Move(-30000, -30000);
		ext.ShowWithoutActivating();
		Button(ext, wxID_OK);
		HS_CHECK(!ext.IsShown() && s_ui.astrMessage.empty());
		HS_CHECK(ext.GetGraph().m_aLayer[0].axisY.strLabel.IsEmpty() && ext.GetGraph().m_aSeries[0].strComment.IsEmpty());
		ext.Hide();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestOtherScreens
	// [機能]	連続自動追加の表は貼り付けた条件が取り込まれ、行を選ぶ一括データ抽出の表は変わらないことを確かめる
	// [引数]	frame	: 親のフレーム
	//			doc		: データ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestOtherScreens(wxFrame& frame, const CMuFTDRDoc& doc)
	{
		// 連続自動追加。IDX の列は飛ばし、整数の列は小数を受け付けない
		CAppSettings			settings(ToWx(s_dir / "test.ini"));
		CHsAutoLineCondArray	aCond;
		aCond.Add(HsAutoLineCond());
		aCond.Add(HsAutoLineCond());
		CAutoLineMultiDlg	line(&frame, doc.GetData(), aCond, settings);
		CHsDlgGrid&			grid	= static_cast<CHsDlgGrid&>(line.GetGrid());
		using L = CAutoLineMultiDlg;
		Cursor(grid, 0, L::COL_NO);
		Paste(grid, "9\t3:C(C)\t" + grid.GetCellValue(0, L::COL_COND) + "\t2.5\t1.5\t4");
		grid.ClearSelection();
		grid.SelectBlock(0, L::COL_NUM, 1, L::COL_NUM);
		Paste(grid, "6");
		CHsAutoLineCondArray	result;
		line.GetConds(result);
		HS_CHECK(grid.GetCellValue(0, L::COL_NO) == "1" && result[0].nItem == 2 && result[0].dThreshold == 2.5);
		HS_CHECK(result[0].nContinue == aCond[0].nContinue && result[0].nSearchNum == 6 && result[1].nSearchNum == 6);

		// 一括データ抽出。編集できない表なので貼り付けず、行のコピーはできる
		CHsScaleDataArray	aCh;
		aCh.Add(doc.GetData().GetChannel(0));
		CPickupDlg			pick(&frame, doc.GetData(), aCh, ToWx(s_dir), ToWx(s_dir));
		CHsDlgGrid&			list	= static_cast<CHsDlgGrid&>(pick.GetGrid());
		const wxString		strName	= list.GetCellValue(0, 1);
		list.SelectRow(0);
		Paste(list, "zzz");
		HS_CHECK(list.GetCellValue(0, 1) == strName);
		Key(list, 'C');
		HS_CHECK(s_ui.strClip.StartsWith("1\t" + strName + "\t"));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	RunModal
	// [機能]	ダイアログを実際にモーダルで開き、中で操作して「OK」を押す
	// [引数]	dlg		: ダイアログ
	//			fnSet	: 開いた後の操作
	// [戻値]	閉じたときの値。「OK」で閉じなければ wxID_CANCEL
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int RunModal(wxDialog& dlg, const std::function<void()>& fnSet)
	{
		dlg.CallAfter([&dlg, &fnSet]
		{
			fnSet();
			Button(dlg, wxID_OK);
			if (dlg.GetReturnCode() != wxID_OK)		// 閉じなかったときは取り消す
			{
				dlg.EndModal(wxID_CANCEL);
			}
		});
		dlg.Hide();		// 画像を保存した後でも、モーダルで開き直せるようにする
		return dlg.ShowModal();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestDistanceLayout
	// [機能]	「距離順」の画面、指定の INI への保存、ファイルを開いたときの自動の配置を確かめる
	// [引数]	frame	: 親のウィンドウ
	// [戻値]	なし
	// [備考]	--png の指定があれば、画面の画像を保存する
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestDistanceLayout(wxFrame& frame)
	{
		// 24 の観測点の合成データ。番号の若い観測点ほど遠い
		std::vector<std::string>	astrTag;
		for (int i = 0; i < 24; ++i)
		{
			astrTag.push_back("JP.S" + std::to_string(100 + i) + ".00.BHZ");
		}
		std::vector<HsTestStation>	aStation;
		for (int i = 0; i < 24; ++i)
		{
			aStation.push_back({ astrTag[static_cast<size_t>(i)].c_str(), 500.0 - 15.0 * i, 40.0 - 0.1 * i, 140.0 });
		}
		CHsDataMF	data;
		HS_CHECK(HsTestStationData(data, s_dir, aStation, true));
		const CHsLineChartCfgArray	base;
		{
			// 位置も距離もないデータでは使えない
			CHsDataMF	plain;
			HS_CHECK(HsTestStationData(plain, s_dir, { { "A", std::nan("") } }));
			CGraphTarget	target;
			CSetupGraphDlg	dlg(&frame, plain, base, target);
			HS_CHECK(!dlg.FindWindow(CSetupGraphDlg::ID_DISTANCE)->IsEnabled());
		}
		CGraphTarget	target;
		CSetupGraphDlg	dlg(&frame, data, base, target);
		HS_CHECK(dlg.FindWindow(CSetupGraphDlg::ID_DISTANCE)->IsEnabled());
		wxGrid&	grid	= static_cast<wxGrid&>(*dlg.FindWindow(CSetupGraphDlg::ID_GRID));
		Capture(dlg, "distance_setup_before");

		// 取消では何も変えない---------------------------------------------------------------------
		const wxString	strFirst	= grid.GetCellValue(0, ITEM);
		Button(dlg, CSetupGraphDlg::ID_DISTANCE);
		HS_CHECK(grid.GetCellValue(0, ITEM) == strFirst && target.option.nMaxLines == HS_LAYOUT_LINES_DEFAULT);

		// 初めの値のまま OK なら、記録の震央距離で並べる-------------------------------------------
		s_ui.fnModal = [](wxDialog& sub)
		{
			const auto	Text	= [&sub](int nId) { return static_cast<wxTextCtrl*>(sub.FindWindow(nId))->GetValue();	};
			HS_CHECK(Text(CDistanceLayoutDlg::ID_LAT) == "36" && Text(CDistanceLayoutDlg::ID_LON) == "140");
			HS_CHECK(static_cast<wxCheckBox*>(sub.FindWindow(CDistanceLayoutDlg::ID_AUTO))->GetValue());
			Capture(sub, "distance_dialog");
			return RunModal(sub, [] {});
		};
		Button(dlg, CSetupGraphDlg::ID_DISTANCE);
		HS_CHECK(grid.GetCellValue(0, ITEM).StartsWith("24:") && grid.GetCellValue(19, ITEM).StartsWith("5:"));
		HS_CHECK(grid.GetCellValue(0, POS) == "0" && grid.GetCellValue(19, POS) == "95"
			&& grid.GetCellValue(19, HEIGHT) == "5" && grid.GetCellValue(20, DISP).empty());
		HS_CHECK(target.nApply == 0);
		Capture(dlg, "distance_setup_after");

		// 緯度を変えると計算し直す。誤りは知らせて閉じない-----------------------------------------
		s_ui.astrMessage.clear();
		s_ui.fnModal = [](wxDialog& sub)
		{
			return RunModal(sub, [&sub]
			{
				static_cast<wxTextCtrl*>(sub.FindWindow(CDistanceLayoutDlg::ID_LAT))->SetValue("abc");
			});
		};
		Button(dlg, CSetupGraphDlg::ID_DISTANCE);
		HS_CHECK(s_ui.astrMessage.size() == 1 && grid.GetCellValue(0, ITEM).StartsWith("24:"));
		s_ui.astrMessage.clear();
		s_ui.fnModal = [](wxDialog& sub)
		{
			return RunModal(sub, [&sub]
			{
				static_cast<wxTextCtrl*>(sub.FindWindow(CDistanceLayoutDlg::ID_LAT))->SetValue("41");
				static_cast<wxTextCtrl*>(sub.FindWindow(CDistanceLayoutDlg::ID_LINES))->SetValue("3");
				static_cast<wxCheckBox*>(sub.FindWindow(CDistanceLayoutDlg::ID_AUTO))->SetValue(false);
			});
		};
		Button(dlg, CSetupGraphDlg::ID_DISTANCE);
		HS_CHECK(grid.GetCellValue(0, ITEM).StartsWith("1:") && grid.GetCellValue(2, ITEM).StartsWith("3:")
			&& grid.GetCellValue(3, DISP).empty());
		HS_CHECK(s_ui.astrMessage.empty() && target.option.nMaxLines == 3 && !target.option.bAuto);
		// 対象がなければ知らせる
		s_ui.fnModal = [](wxDialog& sub)
		{
			return RunModal(sub, [&sub]
			{
				static_cast<wxChoice*>(sub.FindWindow(CDistanceLayoutDlg::ID_TARGET))->SetSelection(
					static_cast<int>(EHsLayoutTarget::Intensity));
			});
		};
		Button(dlg, CSetupGraphDlg::ID_DISTANCE);
		HS_CHECK(s_ui.astrMessage.size() == 1 && target.option.eTarget == EHsLayoutTarget::CompZ);
		s_ui.fnModal = nullptr;
		s_ui.astrMessage.clear();
		// 「適用」で反映する
		Button(dlg, wxID_APPLY);
		HS_CHECK(target.nApply == 1 && target.cfg[1].m_strTag == "JP.S100.00.BHZ" && target.cfg[1].m_nDispRNG == 33);

		// 指定は INI に残る========================================================================
		const wxString	strIni	= ToWx(s_dir / "a.ini");
		{
			CAppSettings	settings(strIni);
			HS_CHECK(settings.m_distance.bAuto && settings.m_distance.nMaxLines == HS_LAYOUT_LINES_DEFAULT);
			settings.m_distance = { EHsLayoutTarget::Disp, 7, false };
			HS_CHECK(settings.Save());
		}
		{
			const CAppSettings	settings(strIni);
			HS_CHECK(settings.m_distance.eTarget == EHsLayoutTarget::Disp && settings.m_distance.nMaxLines == 7
				&& !settings.m_distance.bAuto);
		}

		// ファイルを開くと、距離順になる===========================================================
		const fs::path		path	= s_dir / "eq.tmd";
		HsTmdSaveOption		option;
		option.eMagic		= EHsTmdMagic::Mk3;
		option.nCompress	= HS_TMD_COMPRESS_BLOSC2;
		const std::u8string	str		= path.u8string();
		HS_CHECK(HsSaveTmd(data, std::string(str.begin(), str.end()).c_str(), option) == EHsSaveResult::Ok);
		CMainFrame*	pMain	= new CMainFrame(wxString());
		pMain->SetSize(1000, 750);
		HS_CHECK(pMain->OpenFile(ToWx(path)));
		const CMuFTDRDoc&	doc	= pMain->GetDoc();
		HS_CHECK(doc.GetCfg()[1].m_strTag == "JP.S123.00.BHZ" && doc.GetCfg()[20].m_bDisp && !doc.GetCfg()[21].m_bDisp);
		pMain->SwitchView(VIEW_GRAPH);
		Capture(*pMain, "distance_graph");
		pMain->SwitchView(VIEW_GRAPH_DUAL);
		Capture(*pMain, "distance_graph_dual");
		pMain->Destroy();
		Pump();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	RunTests
	// [機能]	一時フォルダーにデータを作り、全部の試験を行う
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void RunTests()
	{
		s_dir = fs::temp_directory_path() / HsTestTempName(u8"hs_ui_paste_");
		fs::remove_all(s_dir);
		fs::create_directories(s_dir);
		{
			CMuFTDRDoc	doc;
			HS_CHECK(LoadData(doc));
			if (doc.HasData())
			{
				wxFrame*	pFrame	= new wxFrame(nullptr, wxID_ANY, "test");
				TestSetupGraph(*pFrame, doc);
				TestSetupExtGraph(*pFrame, doc);
				TestReadOnlyGrid(*pFrame, doc);
				TestClearCut(*pFrame, doc);
				TestOtherScreens(*pFrame, doc);
				TestDistanceLayout(*pFrame);
				pFrame->Destroy();
			}
		}
		Pump();
		std::error_code	ec;
		fs::remove_all(s_dir, ec);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	OnAssert
	// [機能]	wxWidgets のアサートを試験の失敗として数え、内容を出力する
	// [引数]	file	: ファイル名
	//			line	: 行番号
	//			cond	: 条件式
	//			msg		: 説明
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void OnAssert(const wxString& file, int line, const wxString&, const wxString& cond, const wxString& msg)
	{
		++g_nHsTestFail;
		std::printf("NG assert %s:%d: %s %s\n", static_cast<const char*>(file.utf8_str()), line,
			static_cast<const char*>(cond.utf8_str()), static_cast<const char*>(msg.utf8_str()));
	}
}

// 試験用のアプリケーションを登録する(HsTestUi.h)
wxIMPLEMENT_APP_NO_MAIN(CHsTestApp);

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	main
// [機能]	wxWidgets を初期化し、画面の代わりを設定して試験を実行する
// [引数]	argc	: 引数の数
//			argv	: 引数
// [戻値]	0:全部成功、1:失敗あり、または初期化の失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int main(int argc, char** argv)
{
	return HsTestGuiMain(argc, argv, s_ui, RunTests, false, OnAssert);
}
