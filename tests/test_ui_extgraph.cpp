//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	test_ui_extgraph.cpp
//	目的		:	詳細グラフの表示ウィンドウと設定の画面の試験。画面は出さず、利用者の環境は変えない。
//					hs_ui_extgraph --png <出力フォルダー> で画面の画像を保存する(画面の外にウィンドウを出す)
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <filesystem>
#include <fstream>
#include <functional>
#include <initializer_list>
#include <string>

#ifdef _WIN32
#include <wx/msw/wrapwin.h>
#endif

#include <wx/app.h>
#include <wx/bitmap.h>
#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/choice.h>
#include <wx/dcmemory.h>
#include <wx/frame.h>
#include <wx/grid.h>
#include <wx/image.h>
#include <wx/textctrl.h>

#include "ExtGraphView.h"
#include "HsTest.h"
#include "DlgGrid.h"
#include "HsTestTmd.h"
#include "HsTestUi.h"
#include "SelectTagDlg.h"
#include "SetupExtGraphDlg.h"
#include "UiHost.h"
#include "doc/MuFTDRDoc.h"

namespace fs = std::filesystem;

namespace
{
	// 設定の画面のクラスの短い名前
	using D = CSetupExtGraphDlg;

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	画面の試験で CUiHost の代わりをする
	//			メッセージを記録し、ダイアログ、色、フォントの選択は試験が決めた答を返す
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CTestUi : public CUiHost
	{
	public:
		// 出したメッセージを記録する
		void Message(wxWindow*, const wxString& str, long) override		{ astrMessage.Add(str);	}
		// ダイアログは表示せず、onModal に操作させる。なければキャンセル
		int ShowModal(wxDialog& dlg) override
		{
			++nModal;
			return onModal ? onModal(dlg) : wxID_CANCEL;
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CTestUi::AskColour
		// [機能]	色の選択の代わり。呼ばれた回数を数えて dwAnswer を返す
		// [引数]	dwColor	: 選んだ色を返す
		// [戻値]	true:選んだ、false:取消（bCancel のとき）
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		bool AskColour(wxWindow*, uint32_t& dwColor) override
		{
			++nColour;
			if (bCancel)
			{
				return false;
			}
			dwColor = dwAnswer;
			return true;
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CTestUi::AskFont
		// [機能]	フォントの選択の代わり。渡されたフォントと指定を記録して、高さと書体名を変える
		// [引数]	font		: 初めのフォント。選んだ結果を返す
		//			bEffects	: 文字の飾りも指定できるか
		// [戻値]	true:選んだ、false:取消（bCancel のとき）
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		bool AskFont(wxWindow*, CHsGraphFont& font, bool bEffects) override
		{
			++nFont;
			bFontEffects	= bEffects;
			fontAsked		= font;
			if (bCancel)
			{
				return false;
			}
			font.nHeight	= nFontHeight;
			font.strFace	= "Arial";
			return true;
		}

		wxArrayString					astrMessage;							// 出したメッセージ
		std::function<int(wxDialog&)>	onModal;								// ダイアログの操作。戻値が ShowModal の結果
		CHsGraphFont					fontAsked;								// 直前のフォントの選択で渡されたフォント
		uint32_t						dwAnswer		= 0x123456;				// 色の選択の答
		int								nFontHeight		= 180;					// フォントの選択で返す高さ
		int								nModal = 0, nColour = 0, nFont = 0;		// 呼ばれた回数（ダイアログ、色、フォント）
		bool							bCancel = false, bFontEffects = false;	// true:色とフォントの選択を取り消す、直前のフォントの選択の bEffects
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	設定の画面の呼び出し元の代わり。ファイル名を返し、読み込んだファイルと保存したファイルを記録する
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CTestTarget : public IExtGraphCfgTarget
	{
	public:
		// 読込と保存のファイル名は strPath。空は取消
		wxString AskExtGraphPath(wxWindow*, bool) override		{ return strPath;	}
		// 読込と保存が済んだファイル名を記録する
		void OnExtGraphFile(const wxString& str, bool bLoaded) override
		{
			(bLoaded ? astrLoaded : astrSaved).Add(str);
		}

		wxString		strPath;				// AskExtGraphPath の答
		wxArrayString	astrLoaded, astrSaved;	// 読み込んだファイル、保存したファイル
	};

	CTestUi		s_ui;			// 画面の代わり
	CTestTarget	s_target;		// 呼び出し元の代わり
	fs::path	s_dir;			// 一時フォルダー

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Saved
	// [機能]	設定を .grp に書いた内容を返す。設定の比較に使う
	// [引数]	graph		: 詳細グラフの設定
	//			nTimeMode	: 時刻の単位
	// [戻値]	ファイルの内容
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string Saved(const CHsExtGraph& graph, int nTimeMode)
	{
		const fs::path	path	= s_dir / "cmp.grp";
		HS_CHECK(graph.SaveFile(ToWx(path).utf8_str(), nTimeMode, true));
		return ReadAll(path);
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
		wxCommandEvent	event(wxEVT_BUTTON, nId);
		wxWindow*		pWnd	= dlg.FindWindow(nId);
		HS_CHECK(pWnd != nullptr);
		if (pWnd)
		{
			event.SetEventObject(pWnd);
			pWnd->GetEventHandler()->ProcessEvent(event);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Ok
	// [機能]	OK を押す。閉じたかを調べるために、画面の外に表示してから押す
	// [引数]	dlg	: ダイアログ
	// [戻値]	true:閉じた、false:閉じない（入力の誤り）
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool Ok(wxDialog& dlg)
	{
		dlg.Move(-30000, -30000);
		dlg.ShowWithoutActivating();
		Button(dlg, wxID_OK);
		const bool	bClosed	= !dlg.IsShown();
		dlg.Hide();
		return bClosed;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Layers
	// [機能]	設定の画面の、層の表を返す
	// [引数]	dlg	: 設定のダイアログ
	// [戻値]	層の表
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxGrid& Layers(wxDialog& dlg)		{ return *static_cast<wxGrid*>(dlg.FindWindow(D::ID_LAYER_GRID));	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Series
	// [機能]	設定の画面の、系列の表を返す
	// [引数]	dlg	: 設定のダイアログ
	// [戻値]	系列の表
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxGrid& Series(wxDialog& dlg)		{ return *static_cast<wxGrid*>(dlg.FindWindow(D::ID_SERIES_GRID));	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	From
	// [機能]	設定の画面の、開始位置の欄を返す
	// [引数]	dlg	: 設定のダイアログ
	// [戻値]	開始位置の欄
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxTextCtrl& From(wxDialog& dlg)		{ return *static_cast<wxTextCtrl*>(dlg.FindWindow(D::ID_FROM));		}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Unit
	// [機能]	設定の画面の、単位の選択を返す
	// [引数]	dlg	: 設定のダイアログ
	// [戻値]	単位の選択
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxChoice& Unit(wxDialog& dlg)		{ return *static_cast<wxChoice*>(dlg.FindWindow(D::ID_UNIT));		}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	GridEvent
	// [機能]	表のイベントを送る
	// [引数]	grid	: 表
	//			type	: イベントの種類
	//			nRow	: 行
	//			nCol	: 列
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void GridEvent(wxGrid& grid, wxEventType type, int nRow, int nCol)
	{
		wxGridEvent	event(grid.GetId(), type, &grid, nRow, nCol);
		grid.GetEventHandler()->ProcessEvent(event);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Click
	// [機能]	セルにカーソルを移して、左クリックする
	// [引数]	grid	: 表
	//			nRow	: 行
	//			nCol	: 列
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Click(wxGrid& grid, int nRow, int nCol = 0)
	{
		grid.SetGridCursor(nRow, nCol);
		GridEvent(grid, wxEVT_GRID_CELL_LEFT_CLICK, nRow, nCol);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SelectUnit
	// [機能]	単位を選んで、変更のイベントを送る
	// [引数]	dlg		: 設定のダイアログ
	//			nSel	: 選択肢の番号
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void SelectUnit(wxDialog& dlg, int nSel)
	{
		Unit(dlg).SetSelection(nSel);
		wxCommandEvent	event(wxEVT_CHOICE, D::ID_UNIT);
		event.SetEventObject(&Unit(dlg));
		Unit(dlg).GetEventHandler()->ProcessEvent(event);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CaptureAndHide
	// [機能]	ウィンドウを画面の外に表示して、画像を PNG で保存してから隠す。出力フォルダーの指定がなければ何もしない
	// [引数]	win		: 撮るウィンドウ
	//			pszName	: ファイル名（拡張子なし）
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void CaptureAndHide(wxTopLevelWindow& win, const char* pszName)
	{
		if (g_strHsTestPng.empty())
		{
			return;
		}
		win.Move(-30000, -30000);
		win.ShowWithoutActivating();
		win.Move(-30000, -30000);
		Pump();
		win.Refresh();
		win.Update();
		Pump();
		// ウィンドウの内容をビットマップに写して保存-----------------------------------------------
		const wxSize	size	= win.GetSize();
		wxBitmap		bitmap(size.x, size.y, 24);
		{
			wxMemoryDC	dc(bitmap);
			HsTestSnap(win, dc);
		}
		bitmap.SaveFile(g_strHsTestPng + "/" + pszName + ".png", wxBITMAP_TYPE_PNG);
		win.Hide();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SaveBitmap
	// [機能]	ビットマップを PNG で保存する。出力フォルダーの指定がなければ何もしない
	// [引数]	bitmap	: 画像
	//			pszName	: ファイル名（拡張子なし）
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void SaveBitmap(const wxBitmap& bitmap, const char* pszName)
	{
		if (!g_strHsTestPng.empty())
		{
			bitmap.ConvertToImage().SaveFile(g_strHsTestPng + "/" + pszName + ".png", wxBITMAP_TYPE_PNG);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	LoadData
	// [機能]	試験のデータを文書に読み込む。サンプルがあれば 4WD、なければ 3ch の小さなデータ
	// [引数]	doc	: 読み込み先
	// [戻値]	true:成功、false:失敗
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool LoadData(CMuFTDRDoc& doc)
	{
		const fs::path	sample	= fs::path(HS_SAMPLE_DIR) / "DATA/4WD.tmd";
		if (fs::exists(sample))
		{
			return doc.Load(ToWx(sample).utf8_str(), nullptr, ToWx(s_dir).utf8_str()) == EHsImportResult::Ok;
		}
		// サンプルがないときのデータ作成（60000ステップ）------------------------------------------
		std::vector<HSS_TMD_DATAINFO>	info	= { HsTestInfo("A"), HsTestInfo("B"), HsTestInfo("C") };
		for (auto& i : info)
		{
			i.fMax = i.fFull = 65535.0f;
		}
		std::vector<uint16_t>	data;
		for (int i = 0; i < 60000 * 3; ++i)
		{
			data.push_back(static_cast<uint16_t>(i % 997));
		}
		const fs::path	dir	= s_dir / "small";
		fs::create_directories(dir);
		CHsDataMF	mf;
		return HsTestLoadU16(mf, dir, info, data)
			&& doc.Load(ToWx(dir / "t.tmd").utf8_str(), nullptr, ToWx(s_dir).utf8_str()) == EHsImportResult::Ok;
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	設定と単位の組
	//-----------------------------------------------------------------------------------------------------------------
	struct SGraphs
	{
		CHsExtGraph	graph;							// 詳細グラフの設定
		int			nUnit	= HS_TIME_MODE_PERCENT;	// 時刻の単位
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Builtin
	// [機能]	内蔵の設定を読み込む
	// [引数]	nViewMode	: 詳細グラフの種類（通常、読取り線）
	// [戻値]	設定と単位
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	SGraphs Builtin(int nViewMode)
	{
		SGraphs	g;
		HS_CHECK(g.graph.LoadBuiltin(nViewMode, g.nUnit));
		return g;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestInitial
	// [機能]	設定の画面の表の初期値が設定と合うことと、何も変えずに OK を押すと設定が変わらないことを確かめる
	// [引数]	frame		: 親のフレーム
	//			data		: 計測データ
	//			g			: 画面に渡す設定と単位
	//			nViewMode	: 詳細グラフの種類
	//			pszPng		: 画像のファイル名（拡張子なし）
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestInitial(wxFrame& frame, const CHsDataMF& data, const SGraphs& g, int nViewMode, const char* pszPng)
	{
		D	dlg(&frame, data, g.graph, nViewMode, g.nUnit, 100, s_target);
		const bool	bLine	= nViewMode == HS_EXT_VIEW_READLINE;
		wxGrid&		layers	= Layers(dlg);
		wxGrid&		series	= Series(dlg);
		// 行と列の数、見出し-----------------------------------------------------------------------
		HS_CHECK(layers.GetNumberRows() == g.graph.m_aLayer.GetSize() + 1 && layers.GetNumberCols() == D::LAYER_COLS);
		HS_CHECK(series.GetNumberRows() == g.graph.m_aSeries.GetSize() && series.GetNumberCols() == (bLine ? 8 : 7));
		HS_CHECK((dlg.GetSeriesColumn(D::SERIES_LINE) >= 0) == bLine);
		HS_CHECK(layers.GetRowLabelValue(0) == wxString::FromUTF8("X軸"));
		HS_CHECK(layers.GetColLabelValue(0) == wxString::FromUTF8("位置") && series.GetColLabelValue(0) == wxString::FromUTF8("項目"));
		// 層の表の値-------------------------------------------------------------------------------
		HS_CHECK(layers.GetCellValue(0, D::LAYER_POS) == wxString::Format("%.10g", g.graph.m_aLayer[0].dLeft));
		HS_CHECK(layers.GetCellValue(0, D::LAYER_HEIGHT) == wxString::Format("%.10g", g.graph.m_aLayer[0].dWidth));
		HS_CHECK(layers.GetCellValue(1, D::LAYER_POS) == wxString::Format("%.10g", g.graph.m_aLayer[0].dTop));
		HS_CHECK(layers.GetCellValue(0, D::LAYER_FROM) == wxString::Format("%.10g", g.graph.m_axisX.dFrom));
		HS_CHECK(layers.GetCellValue(1, D::LAYER_TO) == wxString::Format("%.10g", g.graph.m_aLayer[0].axisY.dTo));
		// 系列の表の値と色-------------------------------------------------------------------------
		for (int64_t i = 0; i < g.graph.m_aSeries.GetSize(); ++i)
		{
			const CHsExtGraphSeries&	s		= g.graph.m_aSeries[i];
			const int					nRow	= static_cast<int>(i);
			const int					nCh		= data.Tag2Index(s.strTag);
			HS_CHECK(series.GetCellValue(nRow, 0).empty() == (nCh < 0));
			HS_CHECK(nCh < 0 || series.GetCellValue(nRow, 0).StartsWith(wxString::Format("%d:", nCh + 1)));
			HS_CHECK(series.GetCellValue(nRow, dlg.GetSeriesColumn(D::SERIES_WIDTH)) == wxString::Format("%d", s.nLineWidth));
			const uint32_t	dw		= s.dwColor;
			HS_CHECK(series.GetCellBackgroundColour(nRow, dlg.GetSeriesColumn(D::SERIES_COLOR))
				== wxColour((dw >> 16) & 0xFF, (dw >> 8) & 0xFF, dw & 0xFF));
			if (bLine)
			{
				HS_CHECK(series.GetCellValue(nRow, dlg.GetSeriesColumn(D::SERIES_LINE)) == wxString::Format("%d", s.nReadLine));
			}
		}
		// 何も変えずに OK--------------------------------------------------------------------------
		CaptureAndHide(dlg, pszPng);
		const std::string	strBefore	= Saved(g.graph, g.nUnit);
		HS_CHECK(Ok(dlg));
		HS_CHECK(Saved(dlg.GetGraph(), dlg.GetTimeMode()) == strBefore && dlg.GetStartPos() == 100);
		HS_CHECK(s_ui.astrMessage.empty());
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestOddSettings
	// [機能]	画面の選択肢にない設定値が、触らなければ変わらないことを確かめる
	// [引数]	frame	: 親のフレーム
	//			data	: 計測データ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestOddSettings(wxFrame& frame, const CHsDataMF& data)
	{
		// 選択肢にない単位、範囲外の値、細かい軸線幅は、触らなければ変わらない
		SGraphs	g	= Builtin(HS_EXT_VIEW_NORMAL);
		g.nUnit						= HS_TIME_MODE_DEFAULT;
		g.graph.m_aLayer[0].dTop	= -12.5;
		g.graph.m_style.nAxisWidth	= 65;
		g.graph.m_aSeries[0].nLayer	= 50;
		g.graph.m_aSeries[0].strTag	= "no such tag";
		g.graph.m_aSeries[0].nLineWidth	= 5000;
		g.graph.m_aLayer[1].axisY.bMajorInside	= true;
		D	dlg(&frame, data, g.graph, HS_EXT_VIEW_NORMAL, g.nUnit, 0, s_target);
		HS_CHECK(Unit(dlg).GetSelection() == wxNOT_FOUND && Series(dlg).GetCellValue(0, 0).empty()
			&& Series(dlg).GetCellValue(0, dlg.GetSeriesColumn(D::SERIES_LAYER)).empty());
		s_ui.onModal = [](wxDialog& d) { return Ok(d) ? wxID_OK : wxID_CANCEL; };
		Button(dlg, D::ID_AXIS_STYLE);
		HS_CHECK(Ok(dlg) && Saved(dlg.GetGraph(), dlg.GetTimeMode()) == Saved(g.graph, g.nUnit));
		HS_CHECK(dlg.GetGraph().m_style.nAxisWidth == 65 && dlg.GetTimeMode() == HS_TIME_MODE_DEFAULT);
		s_ui.onModal = nullptr;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestEdit
	// [機能]	全列の編集、フォント、色、項目の選択が、OK の後の設定に反映されることを確かめる
	// [引数]	frame	: 親のフレーム
	//			data	: 計測データ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestEdit(wxFrame& frame, const CHsDataMF& data)
	{
		const SGraphs	g	= Builtin(HS_EXT_VIEW_READLINE);
		D				dlg(&frame, data, g.graph, HS_EXT_VIEW_READLINE, g.nUnit, 0, s_target);
		wxGrid&			layers	= Layers(dlg);
		wxGrid&			series	= Series(dlg);
		const int		nLayers	= static_cast<int>(g.graph.m_aLayer.GetSize());

		// 層の表の全列（X軸の行と、層の行）--------------------------------------------------------
		const char*	const	apszX[]	= { "7", "70", "time", "2", "42", "8", "3" };
		const char*	const	apszY[]	= { "11", "22", "load", "-5", "95", "25", "1" };
		for (int i = 0; i < 7; ++i)
		{
			layers.SetCellValue(0, i, apszX[i]);
			layers.SetCellValue(2, i, apszY[i]);
		}
		// フォントの指定と取消---------------------------------------------------------------------
		s_ui.nFontHeight = 190;
		GridEvent(layers, wxEVT_GRID_CELL_LEFT_DCLICK, 0, D::LAYER_LABEL_FONT);
		HS_CHECK(!s_ui.bFontEffects && s_ui.fontAsked.nHeight == g.graph.m_axisX.fontLabel.nHeight);
		HS_CHECK(layers.GetCellValue(0, D::LAYER_LABEL_FONT) == "Arial,19.0");
		s_ui.nFontHeight = 110;
		Click(layers, 2);
		Button(dlg, D::ID_TICK_FONT);
		HS_CHECK(layers.GetCellValue(2, D::LAYER_TICK_FONT) == "Arial,11.0");
		s_ui.bCancel = true;
		Button(dlg, D::ID_LABEL_FONT);
		s_ui.bCancel = false;
		s_ui.nFontHeight = 90;
		Button(dlg, D::ID_LEGEND_FONT);
		HS_CHECK(s_ui.bFontEffects);
		HS_CHECK(dlg.FindWindow(D::ID_LEGEND_FONT)->GetLabel() == "[Arial] - 9 pt");

		// 系列の表の各列---------------------------------------------------------------------------
		const auto	Col	= [&](int nField) { return dlg.GetSeriesColumn(nField); };
		series.SetCellValue(0, Col(D::SERIES_LINE), "-1");
		series.SetCellValue(0, Col(D::SERIES_LAYER), wxString::Format("%d", nLayers));
		series.SetCellValue(0, Col(D::SERIES_SLOPE), "0.5");
		series.SetCellValue(0, Col(D::SERIES_OFFSET), "-3");
		series.SetCellValue(0, Col(D::SERIES_WIDTH), "1000");
		series.SetCellValue(0, Col(D::SERIES_COMMENT), wxString::FromUTF8("凡例の文字"));
		// 色の欄は1回押すと選ぶ。項目と層はセル内のドロップダウン
		s_ui.dwAnswer = 0x102030;
		GridEvent(series, wxEVT_HS_GRID_COLOUR_CLICK, 0, Col(D::SERIES_COLOR));
		Pump();
		s_ui.dwAnswer = 0x405060;
		Click(series, 1);
		Button(dlg, D::ID_SELECT_COLOR);

		// 項目の選択の画面。2番目のチャンネルを選ぶ
		s_ui.onModal = [](wxDialog& d)
		{
			d.Maximize(false);
			d.Move(-30000, -30000);
			d.CallAfter([&d]
			{
				wxGrid*	pGrid	= static_cast<wxGrid*>(d.FindWindow(CSelectTagDlg::ID_GRID));
				pGrid->SetGridCursor(1 % pGrid->GetNumberRows(), 1 / pGrid->GetNumberRows());
				wxCommandEvent	event(wxEVT_BUTTON, wxID_OK);
				d.GetEventHandler()->ProcessEvent(event);
			});
			return d.ShowModal();
		};
		GridEvent(series, wxEVT_GRID_CELL_RIGHT_CLICK, 0, Col(D::SERIES_ITEM));
		HS_CHECK(series.GetCellValue(0, 0).StartsWith("2:"));
		Click(series, 2);
		Button(dlg, D::ID_SELECT_TAG);
		HS_CHECK(series.GetCellValue(2, 0).StartsWith("2:"));
		GridEvent(series, wxEVT_GRID_CELL_RIGHT_CLICK, 3, Col(D::SERIES_ITEM));
		HS_CHECK(series.GetCellValue(3, 0).StartsWith("2:"));
		s_ui.onModal = nullptr;
		// ドロップダウンで選んだ項目は、すぐにタグに反映する
		// ドロップダウンの項目の変更
		const wxString	strThird	= series.GetCellValue(0, 0);
		series.SetCellValue(4, 0, strThird);
		GridEvent(series, wxEVT_GRID_CELL_CHANGED, 4, Col(D::SERIES_ITEM));
		HS_CHECK(dlg.GetGraph().m_aSeries[4].strTag.Compare(data.GetChannel(1).GetTagName()) == 0);

		// OK の後の設定の確認======================================================================
		HS_CHECK(Ok(dlg) && s_ui.astrMessage.empty());
		const CHsExtGraph&		r	= dlg.GetGraph();
		const CHsExtGraphAxis&	x	= r.m_axisX;
		const CHsExtGraphAxis&	y	= r.m_aLayer[1].axisY;
		for (int i = 0; i < nLayers; ++i)
		{
			HS_CHECK(r.m_aLayer[i].dLeft == 7 && r.m_aLayer[i].dWidth == 70);
		}
		HS_CHECK(x.strLabel.Compare("time") == 0 && x.dFrom == 2 && x.dTo == 42 && x.dInc == 8 && x.nMinorTicks == 3);
		HS_CHECK(x.fontLabel.nHeight == 190 && x.fontLabel.strFace.Compare("Arial") == 0
			&& x.fontLabel.byQuality == g.graph.m_axisX.fontLabel.byQuality);
		HS_CHECK(r.m_aLayer[1].dTop == 11 && r.m_aLayer[1].dHeight == 22 && y.strLabel.Compare("load") == 0);
		HS_CHECK(y.dFrom == -5 && y.dTo == 95 && y.dInc == 25 && y.nMinorTicks == 1 && y.fontTick.nHeight == 110);
		HS_CHECK(y.fontLabel.nHeight == g.graph.m_aLayer[1].axisY.fontLabel.nHeight);
		HS_CHECK(r.m_fontLegend.nHeight == 90);
		HS_CHECK(r.m_aLayer[0].dTop == g.graph.m_aLayer[0].dTop);
		const CHsExtGraphSeries&	s	= r.m_aSeries[0];
		HS_CHECK(s.strTag.Compare(data.GetChannel(1).GetTagName()) == 0 && s.nReadLine == -1 && s.nLayer == nLayers - 1);
		HS_CHECK(s.dSlope == 0.5 && s.dOffset == -3 && s.nLineWidth == 1000 && s.dwColor == 0x102030);
		HS_CHECK(s.strComment.Compare("凡例の文字") == 0 && r.m_aSeries[1].dwColor == 0x405060);
		CaptureAndHide(dlg, "extgraph_dlg_edited");
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestTickFix
	// [機能]	層の行の From、To、刻みを変えると、刻みがすぐに合わせて直ることを確かめる
	// [引数]	frame	: 親のフレーム
	//			data	: 計測データ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestTickFix(wxFrame& frame, const CHsDataMF& data)
	{
		const SGraphs	g	= Builtin(HS_EXT_VIEW_NORMAL);
		D				dlg(&frame, data, g.graph, HS_EXT_VIEW_NORMAL, g.nUnit, 0, s_target);
		wxGrid&			layers	= Layers(dlg);
		layers.SetCellValue(1, D::LAYER_FROM, "10");
		layers.SetCellValue(1, D::LAYER_TO, "60");
		layers.SetCellValue(1, D::LAYER_INC, "0");
		GridEvent(layers, wxEVT_GRID_CELL_CHANGED, 1, D::LAYER_INC);
		HS_CHECK(layers.GetCellValue(1, D::LAYER_INC) == "50");
		layers.SetCellValue(1, D::LAYER_FROM, "100");
		GridEvent(layers, wxEVT_GRID_CELL_CHANGED, 1, D::LAYER_FROM);
		HS_CHECK(layers.GetCellValue(1, D::LAYER_INC) == "-50");
		layers.SetCellValue(1, D::LAYER_INC, "5");
		HS_CHECK(Ok(dlg) && dlg.GetGraph().m_aLayer[0].axisY.dInc == -5.0);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestAddDelete
	// [機能]	層と系列の追加と削除を確かめる
	// [引数]	frame	: 親のフレーム
	//			data	: 計測データ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestAddDelete(wxFrame& frame, const CHsDataMF& data)
	{
		SGraphs	g	= Builtin(HS_EXT_VIEW_NORMAL);
		D		dlg(&frame, data, g.graph, HS_EXT_VIEW_NORMAL, g.nUnit, 0, s_target);
		const CHsExtGraph&	r		= dlg.GetGraph();
		const int64_t		nLayer	= g.graph.m_aLayer.GetSize();
		const int64_t		nSeries	= g.graph.m_aSeries.GetSize();

		// 一度も選んでいなければ、削除は何もせず、追加は末尾
		Button(dlg, D::ID_DEL_LAYER);
		Button(dlg, D::ID_DEL_DATA);
		HS_CHECK(r.m_aLayer.GetSize() == nLayer && r.m_aSeries.GetSize() == nSeries);
		Button(dlg, D::ID_ADD_LAYER);
		HS_CHECK(r.m_aLayer.GetSize() == nLayer + 1 && r.m_aLayer[nLayer].axisY.strLabel.Compare("Title") == 0
			&& r.m_aLayer[nLayer].dTop == g.graph.m_aLayer[nLayer - 1].dTop);
		Button(dlg, D::ID_ADD_DATA);
		HS_CHECK(r.m_aSeries.GetSize() == nSeries + 1);
		const CHsExtGraphSeries&	added	= r.m_aSeries[nSeries];
		HS_CHECK(added.strTag.IsEmpty() && added.nLayer == -1 && added.nLineWidth == 40 && added.dwColor == 0
			&& added.dSlope == 1 && added.dOffset == 0 && added.nReadLine == 0);

		// 層の2行目（1番の層）の次に、その複写を入れる。系列の層の番号はずらさない-----------------
		Click(Layers(dlg), 1);
		Button(dlg, D::ID_ADD_LAYER);
		HS_CHECK(r.m_aLayer.GetSize() == nLayer + 2 && r.m_aLayer[1].dTop == g.graph.m_aLayer[0].dTop
			&& r.m_aLayer[1].axisY.strLabel.Compare("Title") == 0);
		HS_CHECK(r.m_aLayer[2].dTop == g.graph.m_aLayer[1].dTop);
		for (int64_t i = 0; i < nSeries; ++i)
		{
			HS_CHECK(r.m_aSeries[i].nLayer == g.graph.m_aSeries[i].nLayer);
		}
		// X軸の行は、末尾の複写を末尾に。削除はしない----------------------------------------------
		Click(Layers(dlg), 0);
		Button(dlg, D::ID_DEL_LAYER);
		HS_CHECK(r.m_aLayer.GetSize() == nLayer + 2);
		Button(dlg, D::ID_ADD_LAYER);
		HS_CHECK(r.m_aLayer.GetSize() == nLayer + 3);
		Click(Layers(dlg), 2);
		Button(dlg, D::ID_DEL_LAYER);
		HS_CHECK(r.m_aLayer.GetSize() == nLayer + 2 && r.m_aLayer[1].dTop == g.graph.m_aLayer[1].dTop);
		for (int i = 0; i < 200; ++i)
		{
			Click(Layers(dlg), 1);
			Button(dlg, D::ID_DEL_LAYER);
		}
		HS_CHECK(r.m_aLayer.GetSize() == 1);

		// 系列の追加と削除-------------------------------------------------------------------------
		Click(Series(dlg), 0);
		Button(dlg, D::ID_ADD_DATA);		// 選んでいる行の次
		HS_CHECK(r.m_aSeries[1].strTag.IsEmpty() && r.m_aSeries[0].strTag.Compare(g.graph.m_aSeries[0].strTag) == 0);
		Click(Series(dlg), 0);
		Button(dlg, D::ID_DEL_DATA);
		HS_CHECK(r.m_aSeries.GetSize() == nSeries + 1 && r.m_aSeries[0].strTag.IsEmpty());
		while (r.m_aSeries.GetSize() > 0)
		{
			Click(Series(dlg), 0);
			Button(dlg, D::ID_DEL_DATA);
		}
		Button(dlg, D::ID_DEL_DATA);
		Button(dlg, D::ID_SELECT_TAG);
		Button(dlg, D::ID_SELECT_COLOR);
		Button(dlg, D::ID_ADD_DATA);
		HS_CHECK(r.m_aSeries.GetSize() == 1 && Ok(dlg));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestAxisStyle
	// [機能]	軸線の設定の画面を確かめる。無効な入力は閉じず、正しい入力は 0.01mm に換算して反映する
	// [引数]	frame	: 親のフレーム
	//			data	: 計測データ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestAxisStyle(wxFrame& frame, const CHsDataMF& data)
	{
		const SGraphs	g	= Builtin(HS_EXT_VIEW_NORMAL);
		D				dlg(&frame, data, g.graph, HS_EXT_VIEW_NORMAL, g.nUnit, 0, s_target);
		s_ui.astrMessage.clear();
		// 軸線の設定の画面の操作
		s_ui.onModal = [&](wxDialog& d)
		{
			const auto	Field	= [&d](int i) { return static_cast<wxTextCtrl*>(d.FindWindow(CExtAxisStyleDlg::ID_FIELD + i)); };
			HS_CHECK(Field(0)->GetValue() == wxString::Format("%.1f", g.graph.m_style.nAxisWidth / 100.0));
			CaptureAndHide(d, "extgraph_axisstyle");
			// 範囲の外の値は閉じない
			for (const char* psz : { "0", "10.1", "abc", "" })
			{
				Field(2)->ChangeValue(psz);
				HS_CHECK(!Ok(d));
			}
			HS_CHECK(s_ui.astrMessage.size() == 4);
			const char*	const	apsz[5]	= { "0.1", "10", "4.1", "1.26", "0.3" };
			for (int i = 0; i < 5; ++i)
			{
				Field(i)->ChangeValue(apsz[i]);
			}
			s_ui.dwAnswer = 0xFF0080;
			Button(d, CExtAxisStyleDlg::ID_COLOR);
			return Ok(d) ? wxID_OK : wxID_CANCEL;
		};
		// 画面を開いて結果を確認-------------------------------------------------------------------
		Button(dlg, D::ID_AXIS_STYLE);
		s_ui.onModal = nullptr;
		s_ui.astrMessage.clear();
		HS_CHECK(Ok(dlg));
		const CHsExtGraphStyle&	st	= dlg.GetGraph().m_style;
		// 0.01mm への換算は切り捨て(旧版と同じ)
		HS_CHECK(st.nAxisWidth == 10 && st.nMajorWidth == 1000 && st.nMajorLength == static_cast<int>(4.1 * 100.0)
			&& st.nMinorWidth == 130 && st.nMinorLength == 30 && st.dwColor == 0xFF0080);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestUnit
	// [機能]	単位の選択肢と、開始位置の換算と入力の確認を確かめる
	// [引数]	frame	: 親のフレーム
	//			data	: 計測データ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestUnit(wxFrame& frame, const CHsDataMF& data)
	{
		const SGraphs	g	= Builtin(HS_EXT_VIEW_NORMAL);
		const int64_t	nStart	= data.GetSteps() / 4;
		D				dlg(&frame, data, g.graph, HS_EXT_VIEW_NORMAL, HS_TIME_MODE_PERCENT, nStart, s_target);
		const char*	const	apszUnit[]	= { "0:Data(%)", "1:Data(No)", "2:msec.", "3:秒", "4:分", "5:時", "6:日", "7:週" };
		const int			anUnit[]	= { -3, -2, 2, 3, 4, 5, 6, 7 };
		HS_CHECK(Unit(dlg).GetCount() == 8 && Unit(dlg).GetSelection() == 0);
		// 全部の単位に切り替える-------------------------------------------------------------------
		for (int i = 0; i < 8; ++i)
		{
			HS_CHECK(Unit(dlg).GetString(i) == wxString::FromUTF8(apszUnit[i]));
			SelectUnit(dlg, i);
			HS_CHECK(dlg.GetTimeMode() == anUnit[i] && dlg.GetStartPos() == nStart);
			double	d	= 0.0;
			HS_CHECK(From(dlg).GetValue().ToCDouble(&d));
		}
		// 開始位置の入力---------------------------------------------------------------------------
		SelectUnit(dlg, 1);
		HS_CHECK(From(dlg).GetValue() == wxString::Format("%lld", static_cast<long long>(nStart)));
		From(dlg).SetValue("1234");
		HS_CHECK(dlg.GetStartPos() == 1234);
		SelectUnit(dlg, 3);
		HS_CHECK(dlg.GetStartPos() == 1234);
		From(dlg).SetValue("2");
		HS_CHECK(dlg.GetStartPos() == data.GetPos(HS_TMD_TIME_SEC, 2.0) && Ok(dlg));
		// 無効な開始位置---------------------------------------------------------------------------
		s_ui.astrMessage.clear();
		for (const char* psz : { "-1", "1e12", "x", "" })
		{
			From(dlg).SetValue(psz);
			HS_CHECK(!Ok(dlg));
		}
		HS_CHECK(s_ui.astrMessage.size() == 4);
		s_ui.astrMessage.clear();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestInvalid
	// [機能]	表の無効な入力は、知らせてそのセルに戻り、画面を閉じないことを確かめる
	// [引数]	frame	: 親のフレーム
	//			data	: 計測データ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestInvalid(wxFrame& frame, const CHsDataMF& data)
	{
		const SGraphs	g	= Builtin(HS_EXT_VIEW_READLINE);
		D				dlg(&frame, data, g.graph, HS_EXT_VIEW_READLINE, g.nUnit, 0, s_target);
		// セルに無効な値を順に入れて OK を押し、元の値に戻す
		const auto		Try	= [&](wxGrid& grid, int nRow, int nCol, std::initializer_list<const char*> apsz)
		{
			const wxString	strOld	= grid.GetCellValue(nRow, nCol);
			for (const char* psz : apsz)
			{
				s_ui.astrMessage.clear();
				grid.SetCellValue(nRow, nCol, wxString::FromUTF8(psz));
				HS_CHECK(!Ok(dlg));
				HS_CHECK(s_ui.astrMessage.size() == 1 && grid.GetGridCursorRow() == nRow && grid.GetGridCursorCol() == nCol);
			}
			grid.SetCellValue(nRow, nCol, strOld);
		};
		// 各列の無効な値---------------------------------------------------------------------------
		wxGrid&	layers	= Layers(dlg);
		wxGrid&	series	= Series(dlg);
		Try(layers, 0, D::LAYER_POS, { "-1", "101", "1.5", "" });
		Try(layers, 2, D::LAYER_HEIGHT, { "101", "a" });
		Try(layers, 2, D::LAYER_TITLE, { "a\tb", "a\nb" });
		Try(layers, 1, D::LAYER_FROM, { "", "nan", "inf", "1x" });
		Try(layers, 1, D::LAYER_TO, { "1e999" });
		Try(layers, 0, D::LAYER_INC, { "abc" });
		Try(layers, 1, D::LAYER_MINOR, { "-1", "32768", "1.5" });
		Try(layers, 1, D::LAYER_FORMAT, { "", "x" });
		Try(layers, 0, D::LAYER_DECIMAL, { "16", "-1", "1.5", "" });
		const auto	Col	= [&](int nField) { return dlg.GetSeriesColumn(nField); };
		Try(series, 1, Col(D::SERIES_LINE), { "-2", "1.5", "99999999999" });
		Try(series, 1, Col(D::SERIES_LAYER), { "0", "100", "x" });
		Try(series, 1, Col(D::SERIES_SLOPE), { "x", "" });
		Try(series, 1, Col(D::SERIES_OFFSET), { "nan" });
		Try(series, 1, Col(D::SERIES_WIDTH), { "0", "1001", "" });
		Try(series, 1, Col(D::SERIES_COMMENT), { "a\tb" });
		// 誤りがある間は、追加、削除、保存もしない
		series.SetCellValue(1, Col(D::SERIES_WIDTH), "0");
		const int64_t	nLayer	= dlg.GetGraph().m_aLayer.GetSize();
		Button(dlg, D::ID_ADD_LAYER);
		s_target.strPath = ToWx(s_dir / "invalid.grp");
		Button(dlg, D::ID_SAVE);
		HS_CHECK(dlg.GetGraph().m_aLayer.GetSize() == nLayer && !fs::exists(s_dir / "invalid.grp"));
		series.SetCellValue(1, Col(D::SERIES_WIDTH), "1");
		// 刻みの 0 や From = To は旧版と同じく受け付ける
		layers.SetCellValue(1, D::LAYER_FROM, "5");
		layers.SetCellValue(1, D::LAYER_TO, "5");
		layers.SetCellValue(1, D::LAYER_INC, "0");
		series.SetCellValue(1, Col(D::SERIES_SLOPE), "0");
		HS_CHECK(Ok(dlg));
		s_ui.astrMessage.clear();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestPaperDefault
	// [機能]	用紙の選択と「既定に戻す」を確かめる
	// [引数]	frame	: 親ウィンドウ
	//			data	: データ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestPaperDefault(wxFrame& frame, const CHsDataMF& data)
	{
		const SGraphs	builtin	= Builtin(HS_EXT_VIEW_NORMAL);
		// どの用紙でもない大きさは「そのまま」で、触らなければ変わらない----------------------------
		SGraphs	g	= builtin;
		g.graph.m_nWidth = 1200;
		D		dlg(&frame, data, g.graph, HS_EXT_VIEW_NORMAL, g.nUnit, 0, s_target);
		wxChoice&	paper	= *static_cast<wxChoice*>(dlg.FindWindow(D::ID_PAPER));
		HS_CHECK(paper.GetCount() == HS_EXT_PAPERS + 1 && paper.GetSelection() == HS_EXT_PAPERS);
		HS_CHECK(Ok(dlg) && dlg.GetGraph().m_nWidth == 1200);
		// 用紙を選ぶ-------------------------------------------------------------------------------
		for (int i = HS_EXT_PAPERS - 1; i >= 0; --i)
		{
			paper.SetSelection(i);
			wxCommandEvent	event(wxEVT_CHOICE, D::ID_PAPER);
			event.SetEventObject(&paper);
			paper.GetEventHandler()->ProcessEvent(event);
			HS_CHECK(Ok(dlg) && dlg.GetGraph().GetPaper() == i && paper.GetSelection() == i);
		}
		HS_CHECK(paper.GetCount() == HS_EXT_PAPERS);
		// 縦軸の項目名をそろえる-------------------------------------------------------------------
		wxCheckBox&	align	= *static_cast<wxCheckBox*>(dlg.FindWindow(D::ID_ALIGN_TITLES));
		HS_CHECK(align.IsChecked());
		align.SetValue(false);
		wxCommandEvent	check(wxEVT_CHECKBOX, D::ID_ALIGN_TITLES);
		check.SetEventObject(&align);
		align.GetEventHandler()->ProcessEvent(check);
		HS_CHECK(Ok(dlg) && !dlg.GetGraph().m_bAlignYTitles);
		// 既定に戻す-------------------------------------------------------------------------------
		SGraphs	other	= Builtin(HS_EXT_VIEW_READLINE);
		other.graph.m_aSeries.SetSize(1);
		other.graph.m_axisX.dTo = 10.0;
		D		dlg2(&frame, data, other.graph, HS_EXT_VIEW_NORMAL, HS_TMD_TIME_SEC, 0, s_target);
		Button(dlg2, D::ID_DEFAULT);
		HS_CHECK(dlg2.GetTimeMode() == builtin.nUnit && Unit(dlg2).GetSelection() == 4);
		HS_CHECK(Series(dlg2).GetNumberRows() == builtin.graph.m_aSeries.GetSize());
		HS_CHECK(Ok(dlg2) && Saved(dlg2.GetGraph(), dlg2.GetTimeMode()) == Saved(builtin.graph, builtin.nUnit));
		// 数値の形式と小数桁-----------------------------------------------------------------------
		wxGrid&	layers	= Layers(dlg2);
		HS_CHECK(layers.GetCellValue(0, D::LAYER_FORMAT) == wxString::FromUTF8("標準"));
		HS_CHECK(layers.GetCellValue(1, D::LAYER_FORMAT) == wxString::FromUTF8("桁をそろえる"));
		HS_CHECK(layers.GetCellValue(1, D::LAYER_DECIMAL) == wxString::FromUTF8("自動"));
		layers.SetCellValue(0, D::LAYER_FORMAT, wxString::FromUTF8("指数"));
		layers.SetCellValue(0, D::LAYER_DECIMAL, "15");
		layers.SetCellValue(1, D::LAYER_FORMAT, wxString::FromUTF8("標準"));
		layers.SetCellValue(1, D::LAYER_DECIMAL, "0");
		HS_CHECK(Ok(dlg2));
		HS_CHECK(dlg2.GetGraph().m_axisX.nTickFormat == HS_EXT_TICK_EXPONENT && dlg2.GetGraph().m_axisX.nDecPlace == 15);
		HS_CHECK(dlg2.GetGraph().m_aLayer[0].axisY.nTickFormat == HS_EXT_TICK_STANDARD
			&& dlg2.GetGraph().m_aLayer[0].axisY.nDecPlace == 0);
		HS_CHECK(s_ui.astrMessage.empty());
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestLoadSave
	// [機能]	設定の読込と保存を確かめる。書けない文字、ファイルがない場合、取消も含む
	// [引数]	frame	: 親のフレーム
	//			data	: 計測データ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestLoadSave(wxFrame& frame, const CHsDataMF& data)
	{
		const SGraphs	g	= Builtin(HS_EXT_VIEW_NORMAL);
		D				dlg(&frame, data, g.graph, HS_EXT_VIEW_NORMAL, g.nUnit, 0, s_target);
		// 保存-------------------------------------------------------------------------------------
		s_target.astrLoaded.clear();
		s_target.astrSaved.clear();
		s_target.strPath = ToWx(s_dir / "saved.grp");
		Series(dlg).SetCellValue(0, dlg.GetSeriesColumn(D::SERIES_COMMENT), "edited");
		Button(dlg, D::ID_SAVE);
		HS_CHECK(s_target.astrSaved.size() == 1 && ReadAll(s_dir / "saved.grp").find("edited") != std::string::npos);
		HS_CHECK(ReadAll(s_dir / "saved.grp") == Saved(dlg.GetGraph(), dlg.GetTimeMode()));
		// Shift_JIS で書けない文字は知らせる。元のファイルは残る
		const std::string	strOld	= ReadAll(s_dir / "saved.grp");
		Series(dlg).SetCellValue(0, dlg.GetSeriesColumn(D::SERIES_COMMENT), wxString::FromUTF8("\xF0\x9F\x98\x80"));
		Button(dlg, D::ID_SAVE);
		HS_CHECK(s_ui.astrMessage.size() == 1 && ReadAll(s_dir / "saved.grp") == strOld && s_target.astrSaved.size() == 1);
		s_ui.astrMessage.clear();

		// 別の設定を読む。単位が変わると、開始位置の数値はそのままで新しい単位になる---------------
		SGraphs	other	= Builtin(HS_EXT_VIEW_READLINE);
		other.nUnit		= HS_TMD_TIME_SEC;
		HS_CHECK(other.graph.SaveFile(ToWx(s_dir / "other.grp").utf8_str(), other.nUnit, true));
		SelectUnit(dlg, 1);
		From(dlg).SetValue("30");
		s_target.strPath = ToWx(s_dir / "other.grp");
		Button(dlg, D::ID_LOAD);
		HS_CHECK(s_target.astrLoaded.size() == 1 && dlg.GetTimeMode() == HS_TMD_TIME_SEC && Unit(dlg).GetSelection() == 3);
		HS_CHECK(dlg.GetStartPos() == data.GetPos(HS_TMD_TIME_SEC, 30.0));
		HS_CHECK(Layers(dlg).GetNumberRows() == other.graph.m_aLayer.GetSize() + 1
			&& Series(dlg).GetNumberRows() == other.graph.m_aSeries.GetSize());

		// ないファイルと取消-----------------------------------------------------------------------
		s_target.strPath = ToWx(s_dir / "nothing.grp");
		Button(dlg, D::ID_LOAD);
		HS_CHECK(s_ui.astrMessage.size() == 1 && s_target.astrLoaded.size() == 1
			&& Series(dlg).GetNumberRows() == other.graph.m_aSeries.GetSize());
		s_ui.astrMessage.clear();
		s_target.strPath = wxString();
		Button(dlg, D::ID_LOAD);
		Button(dlg, D::ID_SAVE);
		HS_CHECK(s_ui.astrMessage.empty() && s_target.astrSaved.size() == 1);
		HS_CHECK(Ok(dlg));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestFontMerge
	// [機能]	HsMergeFont が、フォントの選択で変えた項目だけを反映することを確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestFontMerge()
	{
		// 元のフォントと、選択の画面の初期値-------------------------------------------------------
		CHsGraphFont	font;
		font.nHeight = -205;
		font.nWidth = 3;
		font.nEscapement = 900;
		font.nWeight = 0;
		font.byCharSet = 128;
		font.byQuality = 2;
		font.byPitchAndFamily = 50;
		font.strFace = "A";
		CHsGraphFont	initial	= font;
		initial.nHeight = 205;
		initial.nWeight = 400;
		initial.byCharSet = 1;
		initial.byPitchAndFamily = 0;
		// 何も変えなければ、そのまま
		const CHsGraphFont	org	= font;
		HsMergeFont(font, initial, initial);
		HS_CHECK(font.nHeight == -205 && font.nWeight == 0 && font.byCharSet == 128 && font.byPitchAndFamily == 50);
		// 変えた項目だけが反映される---------------------------------------------------------------
		CHsGraphFont	chosen	= initial;
		chosen.nHeight		= 120;
		chosen.nWeight		= 700;
		chosen.byItalic		= 255;
		chosen.strFace		= "B";
		chosen.byCharSet	= 0;
		chosen.byPitchAndFamily	= 34;
		HsMergeFont(font, initial, chosen);
		HS_CHECK(font.nHeight == 120 && font.nWeight == 700 && font.byItalic == 255 && font.strFace.Compare("B") == 0
			&& font.byCharSet == 0 && font.byPitchAndFamily == 34);
		HS_CHECK(font.nWidth == org.nWidth && font.nEscapement == org.nEscapement && font.byQuality == org.byQuality
			&& font.byUnderline == 0);
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	表示ウィンドウ1つ分の試験の道具。フレームに CExtGraphView を置き、破棄でフレームを閉じる
	//-----------------------------------------------------------------------------------------------------------------
	struct SView
	{
		wxFrame*		pFrame;							// 親のフレーム
		CExtGraphView*	pView;							// 表示ウィンドウ
		int				nUnit	= HS_TIME_MODE_PERCENT;	// ビューに参照で渡す時刻の単位
		int64_t			nStart	= -1;					// ビューに参照で渡す開始位置。-1 は文書の表示範囲

		// フレームとビューを作る
		SView(const CMuFTDRDoc& doc, int nViewMode, const wxString& strIni, const wxString& strExeDir)
		{
			pFrame	= new wxFrame(nullptr, wxID_ANY, "view");
			pView	= new CExtGraphView(pFrame, nViewMode, doc, nUnit, nStart, strIni, strExeDir);
			Resize(1188, 840);
		}
		// 窓は文書とこの構造体を参照するので、Destroy() で後に延ばさず、ここで消す
		~SView()	{ delete pFrame;	}
		// 大きさは画素
		void Resize(int x, int y)
		{
			const double	d	= pView->GetContentScaleFactor();
			pView->SetSize(0, 0, static_cast<int>(x / d + 0.5), static_cast<int>(y / d + 0.5));
		}
		int Draw()
		{
			pView->EnsureBitmap();
			return pView->GetRenderCount();
		}
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestView
	// [機能]	表示ウィンドウを確かめる。設定ファイルの優先順、描き直しの条件、右クリック、設定の画面、
	//			読取り線詳細グラフ、データなし
	// [引数]	doc	: データを読み込んだ文書
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestView(CMuFTDRDoc& doc)
	{
		const fs::path	exe	= s_dir / "exe";
		const fs::path	ini	= s_dir / "ini";
		fs::create_directories(exe);
		fs::create_directories(ini);
		SView	v(doc, HS_EXT_VIEW_NORMAL, ToWx(ini / "a.ini"), ToWx(exe));
		CExtGraphView&	view	= *v.pView;

		// 内蔵の設定と、default.grp の優先順-------------------------------------------------------
		view.ReloadDefault();
		SGraphs	builtin	= Builtin(HS_EXT_VIEW_NORMAL);
		HS_CHECK(view.GetGraph().m_aSeries.GetSize() == builtin.graph.m_aSeries.GetSize() && v.nUnit == builtin.nUnit);
		// EXE のフォルダー、INI のフォルダーの順に優先
		SGraphs	g	= builtin;
		g.graph.m_aSeries[0].strComment = "exe";
		HS_CHECK(g.graph.SaveFile(ToWx(exe / "default.grp").utf8_str(), g.nUnit, true));
		view.ReloadDefault();
		HS_CHECK(view.GetGraph().m_aSeries[0].strComment.Compare("exe") == 0);
		g.graph.m_aSeries[0].strComment = "ini";
		HS_CHECK(g.graph.SaveFile(ToWx(ini / "default.grp").utf8_str(), g.nUnit, true));
		view.ReloadDefault();
		HS_CHECK(view.GetGraph().m_aSeries[0].strComment.Compare("ini") == 0);

		// 描き直し。描いた回数で確かめる===========================================================
		int	n	= v.Draw();
		HS_CHECK(n >= 1 && v.Draw() == n && view.GetBitmap().GetWidth() > 0);
		view.UpdateView();
		HS_CHECK(v.Draw() == n);
		view.UpdateView(true);
		HS_CHECK(v.Draw() == ++n);
		v.nUnit = v.nUnit == HS_TMD_TIME_SEC ? HS_TMD_TIME_MIN : HS_TMD_TIME_SEC;
		HS_CHECK(v.Draw() == ++n && view.GetContext().nTimeMode == v.nUnit);
		doc.SetRange(500, 1500);
		HS_CHECK(v.Draw() == ++n && view.GetContext().nViewStart == 500);
		v.nStart = 900;
		HS_CHECK(view.GetContext().nViewStart == 900 && v.Draw() == ++n);
		v.nStart = -1;
		HS_CHECK(v.Draw() == ++n && view.GetContext().nViewStart == 500);
		doc.GetLines().Add(700);
		HS_CHECK(v.Draw() == n);			// 詳細グラフは読み取り線を使わない
		v.Resize(800, 600);
		HS_CHECK(v.Draw() == ++n);
		// 極端に小さい大きさでも落ちない
		for (const wxSize size : { wxSize(1, 1), wxSize(2, 2), wxSize(5, 400), wxSize(400, 3), wxSize(30, 20) })
		{
			v.Resize(size.x, size.y);
			v.Draw();
		}
		// 大きさ 0
		view.SetSize(0, 0);
		n = v.Draw();
		HS_CHECK(v.Draw() == n);
		v.Resize(1188, 840);
		doc.ShowAll();
		v.nUnit = builtin.nUnit;
		view.ReloadDefault();
		SaveBitmap(view.GetBitmap(), "extgraph_view");
		const fs::path	grp	= fs::path(HS_SAMPLE_DIR) / "DATA/4WD.grp";
		if (fs::exists(grp))
		{
			HS_CHECK(view.LoadGrp(ToWx(grp)));
			SaveBitmap(view.GetBitmap(), "extgraph_view_4wd");
			// 高い解像度の画面と同じ画素数
			v.Resize(2376, 1680);
			SaveBitmap(view.GetBitmap(), "extgraph_view_4wd_200");
			v.Resize(1188, 840);
		}

		// 右クリックは親へ知らせる。ファイルの読込-------------------------------------------------
		int	nPopup	= 0;
		v.pFrame->Bind(wxEVT_MENU, [&](wxCommandEvent&) { ++nPopup; }, ID_EXTGRAPH_POPUP);
		wxContextMenuEvent	menu(wxEVT_CONTEXT_MENU, view.GetId());
		menu.SetEventObject(&view);
		view.GetEventHandler()->ProcessEvent(menu);
		HS_CHECK(nPopup == 1);

		// 履歴から読む。読めないファイルでは変えない
		HS_CHECK(view.LoadGrp(ToWx(exe / "default.grp")) && view.GetGraph().m_aSeries[0].strComment.Compare("exe") == 0);
		n = v.Draw();
		HS_CHECK(!view.LoadGrp(ToWx(s_dir / "nothing.grp")) && v.Draw() == n);

		// 取消では、設定を読み込んでいても画面と既定の設定は変わらない=============================
		view.ReloadDefault();
		const std::string	strIni		= ReadAll(ini / "default.grp");
		const std::string	strGraph	= Saved(view.GetGraph(), v.nUnit);
		const int			nUnit		= v.nUnit;
		s_ui.onModal = [&](wxDialog& d)
		{
			s_target.strPath = ToWx(s_dir / "other.grp");
			Button(d, D::ID_LOAD);
			Layers(d).SetCellValue(1, D::LAYER_TITLE, "cancel");
			return wxID_CANCEL;
		};
		HS_CHECK(view.ShowSetupDialog(s_target) == wxID_CANCEL);
		HS_CHECK(Saved(view.GetGraph(), v.nUnit) == strGraph && v.nUnit == nUnit && v.nStart == -1
			&& ReadAll(ini / "default.grp") == strIni);

		// OK で反映して、INI のフォルダーに保存する
		s_ui.onModal = [](wxDialog& d)
		{
			Layers(d).SetCellValue(1, D::LAYER_TITLE, "applied");
			SelectUnit(d, 1);
			From(d).SetValue("250");
			return Ok(d) ? wxID_OK : wxID_CANCEL;
		};
		n = v.Draw();
		HS_CHECK(view.ShowSetupDialog(s_target) == wxID_OK);
		HS_CHECK(view.GetGraph().m_aLayer[0].axisY.strLabel.Compare("applied") == 0 && v.nUnit == HS_TIME_MODE_DATANUM
			&& v.nStart == 250 && view.GetContext().nViewStart == 250 && v.Draw() == n + 1);
		HS_CHECK(ReadAll(ini / "default.grp").find("applied") != std::string::npos);
		HS_CHECK(ReadAll(exe / "default.grp").find("applied") == std::string::npos);
		// 何も変えなければ、開始位置は文書のまま
		v.nStart = -1;
		s_ui.onModal = [](wxDialog& d) { return Ok(d) ? wxID_OK : wxID_CANCEL; };
		const std::string	strApplied	= ReadAll(ini / "default.grp");
		HS_CHECK(view.ShowSetupDialog(s_target) == wxID_OK && v.nStart == -1 && ReadAll(ini / "default.grp") == strApplied);

		// INI を使わないときは保存しない-----------------------------------------------------------
		SView	noIni(doc, HS_EXT_VIEW_NORMAL, wxString(), ToWx(exe));
		noIni.pView->ReloadDefault();
		HS_CHECK(noIni.pView->GetGraph().m_aSeries[0].strComment.Compare("exe") == 0);
		const std::string	strExe	= ReadAll(exe / "default.grp");
		s_ui.onModal = [](wxDialog& d)
		{
			Layers(d).SetCellValue(1, D::LAYER_TITLE, "noini");
			return Ok(d) ? wxID_OK : wxID_CANCEL;
		};
		HS_CHECK(noIni.pView->ShowSetupDialog(s_target) == wxID_OK && ReadAll(exe / "default.grp") == strExe);
		HS_CHECK(s_ui.astrMessage.empty());

		// 読取り線詳細グラフ=======================================================================
		SView	line(doc, HS_EXT_VIEW_READLINE, ToWx(ini / "a.ini"), ToWx(exe));
		line.pView->ReloadDefault();
		HS_CHECK(line.pView->GetGraph().m_aLayer.GetSize() == Builtin(HS_EXT_VIEW_READLINE).graph.m_aLayer.GetSize());
		doc.GetLines().RemoveAll();
		doc.GetLines().Add(doc.GetData().GetSteps() / 8);
		n = line.Draw();
		SaveBitmap(line.pView->GetBitmap(), "extgraph_view_readline1");
		doc.GetLines().Add(doc.GetData().GetSteps() / 2);
		HS_CHECK(line.Draw() == ++n);
		doc.GetLines().SetPosition(1, doc.GetData().GetSteps() / 3);
		HS_CHECK(line.Draw() == ++n);
		doc.SetRange(100, 200);
		line.nStart = 50;
		HS_CHECK(line.Draw() == n);		// 起点は読み取り線
		SaveBitmap(line.pView->GetBitmap(), "extgraph_view_readline2");
		s_ui.onModal = [](wxDialog& d) { return Ok(d) ? wxID_OK : wxID_CANCEL; };
		HS_CHECK(line.pView->ShowSetupDialog(s_target) == wxID_OK && fs::exists(ini / "default_ext2.grp"));
		s_ui.onModal = nullptr;

		// データがない=============================================================================
		CMuFTDRDoc	empty;
		SView		none(empty, HS_EXT_VIEW_NORMAL, wxString(), ToWx(exe));
		SView		noneLine(empty, HS_EXT_VIEW_READLINE, wxString(), ToWx(exe));
		HS_CHECK(none.pView->GetDrawData() == nullptr && none.Draw() == 1 && noneLine.Draw() == 1);
		none.pView->ReloadDefault();
		noneLine.pView->ReloadDefault();
		HS_CHECK(none.Draw() == 2 && noneLine.Draw() == 2);
		const int	nModal	= s_ui.nModal;
		HS_CHECK(none.pView->ShowSetupDialog(s_target) == wxID_CANCEL && s_ui.nModal == nModal);
		SaveBitmap(none.pView->GetBitmap(), "extgraph_view_nodata");
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	RunTests
	// [機能]	一時フォルダーを作り、全部の試験を順に実行して、後で消す
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void RunTests()
	{
		s_dir = fs::temp_directory_path() / HsTestTempName(u8"hs_ui_extgraph_");
		fs::remove_all(s_dir);
		fs::create_directories(s_dir);
		TestFontMerge();

		CMuFTDRDoc	doc;
		HS_CHECK(LoadData(doc));
		if (doc.HasData())
		{
			wxFrame*			pFrame	= new wxFrame(nullptr, wxID_ANY, "test");
			const CHsDataMF&	data	= doc.GetData();
			if (!g_strHsTestPng.empty())
			{
				std::printf("scale %g\n", pFrame->GetContentScaleFactor() * pFrame->GetDPIScaleFactor());
			}
			// 内蔵の設定と 4WD.grp の初期表示------------------------------------------------------
			TestInitial(*pFrame, data, Builtin(HS_EXT_VIEW_NORMAL), HS_EXT_VIEW_NORMAL, "extgraph_dlg_default");
			TestInitial(*pFrame, data, Builtin(HS_EXT_VIEW_READLINE), HS_EXT_VIEW_READLINE, "extgraph_dlg_ext2");
			const fs::path	grp	= fs::path(HS_SAMPLE_DIR) / "DATA/4WD.grp";
			if (fs::exists(grp))
			{
				SGraphs	g;
				HS_CHECK(g.graph.LoadFile(ToWx(grp).utf8_str(), HS_EXT_VIEW_NORMAL, g.nUnit));
				HS_CHECK(g.graph.m_aSeries.GetSize() == 10 && g.graph.m_aLayer.GetSize() == 6);
				TestInitial(*pFrame, data, g, HS_EXT_VIEW_NORMAL, "extgraph_dlg_4wd");
			}
			else
			{
				std::printf("skip: %s\n", "4WD.grp");
			}
			// 設定の画面の試験---------------------------------------------------------------------
			TestOddSettings(*pFrame, data);
			TestEdit(*pFrame, data);
			TestTickFix(*pFrame, data);
			TestAddDelete(*pFrame, data);
			TestAxisStyle(*pFrame, data);
			TestUnit(*pFrame, data);
			TestInvalid(*pFrame, data);
			TestLoadSave(*pFrame, data);
			TestPaperDefault(*pFrame, data);
			pFrame->Destroy();
			Pump();
			TestView(doc);
			HS_CHECK(wxTopLevelWindows.IsEmpty());		// 文書より長く残る窓がない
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
//			argv	: 引数。--png <フォルダー> で画面の画像を保存する
// [戻値]	0:全部成功、1:失敗あり、または初期化の失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int main(int argc, char** argv)
{
	return HsTestGuiMain(argc, argv, s_ui, RunTests, false, OnAssert);
}
