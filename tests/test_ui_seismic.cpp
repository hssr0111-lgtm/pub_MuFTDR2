//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	test_ui_seismic.cpp
//	目的		:	地震波形の画面の試験。引数 --png <フォルダー> で画面の画像を保存する
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include <wx/checkbox.h>
#include <wx/choice.h>
#include <wx/listctrl.h>
#include <wx/menu.h>
#include <wx/print.h>
#include <wx/splitter.h>

#include "ExtGraphSvg.h"
#include "HsTest.h"
#include "HsTestTmd.h"
#include "HsTestUi.h"
#include "Printing.h"
#include "SeismicView.h"
#include "lib/HsMeas/HsExtInfo.h"
#include "lib/HsMeas/HsSaveTmd.h"

namespace fs = std::filesystem;

namespace
{
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	画面の試験で CUiHost の代わりをする。コピー、印刷、ファイルの選択、右クリックを記録する
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CTestUi : public CUiHost
	{
	public:
		void Message(wxWindow*, const wxString& str, long) override		{ astrMessage.Add(str);	}
		bool Confirm(wxWindow*, const wxString&) override				{ return true;			}
		int AskSave(wxWindow*, const wxString&) override				{ return wxNO;			}
		bool SetClipboard(const wxString&) override						{ ++nText; return true;	}
		bool IsPrinterReady(const wxPrintData&) override				{ return true;			}
		bool SetClipboardPicture(wxWindow*, const CHsGraphPicture& picture) override
		{
			++nPicture;
			nVector		= HsTestVector(picture).GetSize();
			return true;
		}
		bool ShowPrintDialog(wxWindow*, wxPrintDialogData& data) override
		{
			eOrientation = data.GetPrintData().GetOrientation();
			return true;
		}
		wxPrinterError RunPrinter(wxWindow*, wxPrintout& printout, wxPrintDialogData&) override
		{
			++nRun;
			Draw(static_cast<CHsPrintout&>(printout));
			return wxPRINTER_NO_ERROR;
		}
		void ShowPreview(wxWindow*, wxPrintPreview* pPreview, const wxString&) override
		{
			++nPreview;
			Draw(*static_cast<CHsPrintout*>(pPreview->GetPrintout()));
			delete pPreview;
		}
		wxString AskFile(wxWindow*, const wxString&, const wxString&, const wxString&, const wxString& strName,
			bool) override
		{
			strAskName = strName;
			return strAsk;
		}
		void ShowPopup(wxWindow&, wxMenu& menu) override
		{
			astrPopup.Clear();
			for (const wxMenuItem* pItem : menu.GetMenuItems())
			{
				if (!pItem->IsSeparator())
				{
					astrPopup.Add(pItem->GetItemLabelText());
				}
			}
		}

		// 印刷物の1ページ目を、A4 横の比の画像に描く
		void Draw(CHsPrintout& printout)
		{
			const wxSize	size(1188, 840);
			wxBitmap		bitmap(size.x, size.y, 24);
			{
				wxMemoryDC	dc(bitmap);
				dc.SetBackground(*wxWHITE_BRUSH);
				dc.Clear();
				printout.SetPPIScreen(96, 96);
				printout.SetPPIPrinter(100, 100);
				printout.SetPageSizePixels(size.x, size.y);
				printout.SetDC(&dc);
				printout.OnPreparePrinting();
				HS_CHECK(printout.OnPrintPage(1));
				printout.SetDC(nullptr);
				nPages = printout.GetPageCount();
			}
			bDrawn = HsCountInk(bitmap.ConvertToImage()) > 1000;
		}
		static int HsCountInk(const wxImage& image)
		{
			int	n	= 0;
			for (int y = 0; y < image.GetHeight(); ++y)
			{
				for (int x = 0; x < image.GetWidth(); ++x)
				{
					n += image.GetRed(x, y) < 200 || image.GetGreen(x, y) < 200 || image.GetBlue(x, y) < 200;
				}
			}
			return n;
		}

		wxArrayString	astrMessage, astrPopup;
		wxString		strAsk, strAskName;
		int64_t			nVector = 0, nPages = 0;
		int				nPicture = 0, nText = 0, nRun = 0, nPreview = 0;
		int				eOrientation = 0;
		bool			bDrawn = false;
	};

	CTestUi		s_ui;
	fs::path	s_dir;

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	1観測点の指定
	//-----------------------------------------------------------------------------------------------------------------
	struct SSite
	{
		const char*	pszHead;		// TAG の先頭(網_観測点_位置_チャンネル2文字)
		const char*	pszSite;		// 地点名
		const char*	pszUnit;		// 単位
		double		dLat;			// 緯度(震源は北緯36度)
		double		dScale;			// 振幅の倍率
		int			nClip;			// 振り切れの点数
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MakeData
	// [機能]	震源と観測点の情報を付けた、人工の地震の波形の TMD を作る。100Hz、120秒
	// [引数]	pszName	: ファイル名
	//			aSite	: 観測点。空なら拡張情報のない3チャンネル
	// [戻値]	ファイル名
	// [備考]	P波は発生から dist/6 秒、S波は dist/3.5 秒後に始まる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString MakeData(const char* pszName, const std::vector<SSite>& aSite, int STEPS = 12000)
	{
		std::vector<HSS_TMD_DATAINFO>	info;
		std::vector<std::string>		aTag;
		const size_t					nSites	= std::max<size_t>(aSite.size(), 1);
		for (size_t s = 0; s < nSites; ++s)
		{
			for (const char c : { 'N', 'E', 'Z' })
			{
				aTag.push_back(aSite.empty() ? std::string("CH") + c : std::string(aSite[s].pszHead) + c);
				HSS_TMD_DATAINFO	item	= HsTestInfo(aTag.back().c_str());
				item.fSlope		= 1e-5f;
				item.fOffset	= -0.32768f;
				std::strncpy(item.szUnit, aSite.empty() ? "V" : aSite[s].pszUnit, sizeof(item.szUnit) - 1);
				info.push_back(item);
			}
		}
		std::vector<uint16_t>	values(info.size() * STEPS);
		uint32_t				dwSeed	= 12345;
		for (int i = 0; i < STEPS; ++i)
		{
			for (size_t c = 0; c < info.size(); ++c)
			{
				const SSite*	pSite	= aSite.empty() ? nullptr : &aSite[c / 3];
				const double	dDist	= pSite ? (pSite->dLat - 36.0) * 111.0 : 60.0;
				const double	dP		= i / 100.0 - 20.0 - dDist / 6.0;
				const double	dS		= i / 100.0 - 20.0 - dDist / 3.5;
				dwSeed = dwSeed * 1103515245u + 12345u;
				const double	dNoise	= static_cast<double>((dwSeed >> 16) & 1023) / 512.0 - 1.0;
				double			d		= 20.0 * dNoise;
				if (dP > 0.0)
				{
					d += 1500.0 * std::exp(-dP / 9.0) * std::min(dP, 1.0)
						* (std::sin(dP * 2 * 3.14159 * (3.0 + c % 3)) + 0.7 * dNoise) * (c % 3 == 2 ? 1.0 : 0.4);
				}
				if (dS > 0.0)
				{
					d += 9000.0 * std::exp(-dS / 14.0) * std::min(dS / 2.0, 1.0)
						* (std::sin(dS * 2 * 3.14159 * (1.1 + 0.4 * (c % 3))) + 0.5 * dNoise
						+ 0.6 * std::sin(dS * 2 * 3.14159 * 0.3 + c)) * (c % 3 == 2 ? 0.35 : 1.0);
				}
				d *= pSite ? pSite->dScale : 1.0;
				values[i * info.size() + c] = static_cast<uint16_t>(std::clamp(32768.0 + d, 0.0, 65535.0));
			}
		}
		CHsDataMF	data;
		HS_CHECK(HsTestLoadU16(data, s_dir, info, values, 100.0f, HS_TMD_TIME_SEC));
		data.SetStartTimeText("2019/01/03-09:10:00");
		data.SetComment(0, "開始 2019/01/03 09:10:00 (UTC)");
		for (size_t c = 0; c < info.size() && !aSite.empty(); ++c)
		{
			const SSite&	site	= aSite[c / 3];
			CHsExtInfo		ext;
			ext.SetReal("lat", site.dLat);
			ext.SetReal("lon", 140.0);
			ext.SetText("site", site.pszSite);
			ext.SetText("ev_time", "2019-01-03T09:10:20");
			ext.SetReal("ev_lat", 36.0);
			ext.SetReal("ev_lon", 140.0);
			ext.SetReal("ev_depth", 10.0);
			ext.SetReal("ev_mag", 5.1);
			ext.SetText("ev_name", "試験地方");
			if (site.nClip > 0 && c % 3 == 0)
			{
				ext.SetInt("clip_n", site.nClip);
			}
			HS_CHECK(data.SetChannelExt(static_cast<int>(c), ext));
		}
		const wxString	strPath	= ToWx(s_dir / pszName);
		HsTmdSaveOption	option;
		option.nCompress = HS_TMD_COMPRESS_BLOSC2;		// 拡張情報が残る形式
		HS_CHECK(HsSaveTmd(data, strPath.utf8_str(), option) == EHsSaveResult::Ok);
		return strPath;
	}

	// 一覧の1欄
	wxString Cell(CSeismicView& view, long nRow, int nColumn)
	{
		return view.GetList().GetItemText(nRow, nColumn);
	}

	// 一覧の行を選ぶ
	void SelectRow(CSeismicView& view, long nRow)
	{
		view.GetList().SetItemState(nRow, wxLIST_STATE_SELECTED | wxLIST_STATE_FOCUSED,
			wxLIST_STATE_SELECTED | wxLIST_STATE_FOCUSED);
		Pump();
	}

	// 見出しを押す
	void ClickColumn(CSeismicView& view, int nColumn)
	{
		wxListEvent	event(wxEVT_LIST_COL_CLICK, ID_SEISMIC_LIST);
		event.m_col = nColumn;
		event.SetEventObject(&view.GetList());
		view.GetList().GetEventHandler()->ProcessEvent(event);
		Pump();
	}

	// 条件の選択を変える
	void Choose(CSeismicView& view, int nId, int nSelect)
	{
		wxChoice*	pChoice	= wxStaticCast(view.FindWindow(nId), wxChoice);
		pChoice->SetSelection(nSelect);
		wxCommandEvent	event(wxEVT_CHOICE, nId);
		event.SetEventObject(pChoice);
		pChoice->GetEventHandler()->ProcessEvent(event);
		Pump();
	}

	// 画像の保存。指定の大きさの画面と、図だけの画像
	void Snap(CMainFrame& frame, const char* pszName, const wxSize& size)
	{
		frame.SetSize(size);
		frame.Layout();
		Pump();
		Capture(frame, pszName);
	}

	// 数値の欄に入力する。確定はしない
	void Type(CSeismicView& view, int nId, const char* psz)
	{
		wxStaticCast(view.FindWindow(nId), wxTextCtrl)->ChangeValue(psz);
	}

	// 欄で Enter を押す
	void PressEnter(CSeismicView& view, int nId)
	{
		wxWindow*		pEdit	= view.FindWindow(nId);
		wxCommandEvent	event(wxEVT_TEXT_ENTER, nId);
		event.SetEventObject(pEdit);
		pEdit->GetEventHandler()->ProcessEvent(event);
		Pump();
	}

	// 欄からフォーカスが離れる
	void LeaveField(CSeismicView& view, int nId)
	{
		wxWindow*		pEdit	= view.FindWindow(nId);
		wxFocusEvent	event(wxEVT_KILL_FOCUS, nId);
		event.SetEventObject(pEdit);
		pEdit->GetEventHandler()->ProcessEvent(event);
		Pump();
	}

	// INI に指定の内容を書いて読む
	CAppSettings ReadIni(const char* pszBody)
	{
		const fs::path	path	= s_dir / "ini" / "range.ini";
		{
			std::ofstream	out(path, std::ios::binary);
			out << "[Seismic View]\r\n" << pszBody;
		}
		return CAppSettings(ToWx(path));
	}

	// P波の前後の範囲と、横軸
	void TestWindow(CMainFrame& frame, CSeismicView& view)
	{
		const auto	Enable	= [&view](int nId) { return view.FindWindow(nId)->IsEnabled(); };
		SelectRow(view, 0);
		HS_CHECK(!Enable(ID_SEISMIC_PRE) && !Enable(ID_SEISMIC_POST));
		const HsWaveStation&	station	= view.GetContent().station;
		// 人工の波形の P波は、発生(20秒)から 距離/6 秒後
		HS_CHECK(station.eArrival == EHsArrival::Picked && std::fabs(station.dPPos - (20.0 + 33.3 / 6.0)) < 0.5);
		int	nCalc	= view.GetCalcCount();
		Choose(view, ID_SEISMIC_RANGE, 3);
		HS_CHECK(view.GetCalcCount() == ++nCalc && view.HasFigure());
		HS_CHECK(Enable(ID_SEISMIC_PRE) && Enable(ID_SEISMIC_POST));
		const HsWaveResult&	result	= view.GetContent().result;
		HS_CHECK(std::fabs(result.dAxisStart - (station.dPPos - 10.0)) < 1e-9
			&& std::fabs(result.dAxisEnd - (station.dPPos + 60.0)) < 1e-9);
		// 入力しただけでは計算しない。Enter で反映し、同じ値では計算しない
		Type(view, ID_SEISMIC_PRE, "5");
		Pump();
		HS_CHECK(view.GetCalcCount() == nCalc);
		PressEnter(view, ID_SEISMIC_PRE);
		HS_CHECK(view.GetCalcCount() == ++nCalc && std::fabs(result.dAxisStart - (station.dPPos - 5.0)) < 1e-9);
		PressEnter(view, ID_SEISMIC_PRE);
		LeaveField(view, ID_SEISMIC_PRE);
		LeaveField(view, ID_SEISMIC_POST);
		HS_CHECK(view.GetCalcCount() == nCalc);
		// フォーカスが離れても反映する。下限より小さい値は下限にする
		Type(view, ID_SEISMIC_POST, "30");
		LeaveField(view, ID_SEISMIC_POST);
		HS_CHECK(view.GetCalcCount() == ++nCalc && std::fabs(result.dAxisEnd - (station.dPPos + 30.0)) < 1e-9);
		Type(view, ID_SEISMIC_POST, "0");
		PressEnter(view, ID_SEISMIC_POST);
		HS_CHECK(view.GetCalcCount() == ++nCalc
			&& wxStaticCast(view.FindWindow(ID_SEISMIC_POST), wxTextCtrl)->GetValue() == "0.1");
		Type(view, ID_SEISMIC_POST, "30");
		PressEnter(view, ID_SEISMIC_POST);
		++nCalc;
		// データの開始より前も、左端の日時を書く(開始は 09:10:00)
		Type(view, ID_SEISMIC_PRE, "120");
		PressEnter(view, ID_SEISMIC_PRE);
		HS_CHECK(view.GetCalcCount() == ++nCalc && view.HasFigure() && result.dAxisStart < 0.0);
		const HsSeismicCaption&	caption	= view.GetContent().caption;
		HS_CHECK(caption.strStart.Find("09:08:") >= 0 && caption.strZero.Find("09:10:2") >= 0
			&& caption.nStartMinute == 9 * 60 + 8);
		Type(view, ID_SEISMIC_PRE, "5");
		PressEnter(view, ID_SEISMIC_PRE);
		++nCalc;
		// 横軸は、描き直すだけ
		view.GetFigure().EnsureBitmap();
		const int	nRender	= view.GetFigure().GetRenderCount();
		Choose(view, ID_SEISMIC_AXIS, 1);
		view.GetFigure().EnsureBitmap();
		HS_CHECK(view.GetCalcCount() == nCalc && caption.eAxis == EHsWaveAxis::Clock
			&& view.GetFigure().GetRenderCount() > nRender);
		if (!g_strHsTestPng.empty())
		{
			Snap(frame, "screen_pwave_clock", wxSize(1280, 800));
			view.GetFigure().GetBitmap().SaveFile(g_strHsTestPng + "/figure_pwave_clock.png", wxBITMAP_TYPE_PNG);
		}
		Choose(view, ID_SEISMIC_AXIS, 0);
		HS_CHECK(view.GetCalcCount() == nCalc && caption.eAxis == EHsWaveAxis::Elapsed);
		if (!g_strHsTestPng.empty())
		{
			Snap(frame, "screen_pwave", wxSize(1280, 800));
			view.GetFigure().GetBitmap().SaveFile(g_strHsTestPng + "/figure_pwave.png", wxBITMAP_TYPE_PNG);
			// P、S が範囲の前
			Choose(view, ID_SEISMIC_RANGE, 1);
			frame.GetDoc().SetRange(4000, 12000);
			Pump();
			view.GetFigure().EnsureBitmap();
			view.GetFigure().GetBitmap().SaveFile(g_strHsTestPng + "/figure_marks_before.png", wxBITMAP_TYPE_PNG);
			frame.GetDoc().SetRange(0, 1500);
			Pump();
			view.GetFigure().EnsureBitmap();
			view.GetFigure().GetBitmap().SaveFile(g_strHsTestPng + "/figure_marks_after.png", wxBITMAP_TYPE_PNG);
			frame.GetDoc().SetRange(0, 12000);
			Choose(view, ID_SEISMIC_RANGE, 3);
			// 狭い画面
			Snap(frame, "screen_pwave_small", wxSize(900, 600));
			Snap(frame, "screen_pwave", wxSize(1280, 800));
		}
	}

	void RunTests()
	{
		s_dir = fs::temp_directory_path() / HsTestTempName(u8"hs_ui_seismic_");
		fs::remove_all(s_dir);
		fs::create_directories(s_dir / "ini");
		const fs::path	ini			= s_dir / "ini" / "MuFTDR.ini";
		const wxString	strPlain	= MakeData("plain.tmd", {});
		const wxString	strData		= MakeData("quake.tmd", {
			{ "XX_CCC_00_HN", "遠い観測点", "m/s2", 37.2, 0.15, 0 },
			{ "XX_AAA_00_HN", "近い観測点", "m/s2", 36.3, 1.0, 7 },
			{ "XX_BBB__HH", "中くらい", "m/s", 36.7, 0.02, 0 },
		});
		CMainFrame*	pFrame	= new CMainFrame(ToWx(ini));
		CMainFrame&	frame	= *pFrame;
		frame.SetClientSize(wxSize(1000, 650));
		frame.Move(-30000, -30000);
		frame.ShowWithoutActivating();
		Pump();
		CSeismicView&	view	= frame.GetSeismic();
		// 使える条件-------------------------------------------------------------------------------
		HS_CHECK(!Enabled(frame, ID_VIEW_SEISMIC));
		Menu(frame, ID_VIEW_SEISMIC);
		HS_CHECK(frame.GetView() == VIEW_INFO);
		HS_CHECK(frame.OpenFile(strPlain));
		HS_CHECK(!Enabled(frame, ID_VIEW_SEISMIC));
		Menu(frame, ID_VIEW_SEISMIC);
		HS_CHECK(frame.GetView() != VIEW_SEISMIC && !Enabled(frame, ID_EXT_SAVE_SVG));
		HS_CHECK(frame.OpenFile(strData));
		const int	nSearch	= view.GetSearchCount();
		for (int i = 0; i < 5; ++i)
		{
			HS_CHECK(Enabled(frame, ID_VIEW_SEISMIC));
		}
		HS_CHECK(view.GetSearchCount() <= nSearch + 1 && view.GetCalcCount() == 0);
		// 表示-------------------------------------------------------------------------------------
		Menu(frame, ID_VIEW_SEISMIC);
		Pump();
		HS_CHECK(frame.GetView() == VIEW_SEISMIC && Checked(frame, ID_VIEW_SEISMIC));
		HS_CHECK(view.HasFigure() && view.GetCalcCount() == 1);
		HS_CHECK(view.GetList().GetItemCount() == 3);
		HS_CHECK(Cell(view, 0, 0) == "XX.AAA.00.HN" && Cell(view, 1, 0) == "XX.BBB..HH" && Cell(view, 2, 0) == "XX.CCC.00.HN");
		HS_CHECK(Cell(view, 0, 1) == U("近い観測点") && Cell(view, 0, 3) == "100" && Cell(view, 0, 4) == U("加速度計"));
		HS_CHECK(Cell(view, 1, 4) == U("速度計") && Cell(view, 0, 5) == "7" && Cell(view, 1, 5).empty());
		HS_CHECK(!Cell(view, 0, 2).empty());
		HS_CHECK(view.GetContent().station.strCode.Compare("XX.AAA.00.HN") == 0);
		HS_CHECK(view.GetContent().caption.strStart.Find("2019") >= 0);
		// 大きさを変えても、計算し直さず、描き直す-----------------------------------------------
		view.GetFigure().EnsureBitmap();
		const int	nRender	= view.GetFigure().GetRenderCount();
		view.GetFigure().EnsureBitmap();
		HS_CHECK(view.GetFigure().GetRenderCount() == nRender);
		frame.SetClientSize(wxSize(1200, 800));
		Pump();
		view.GetFigure().EnsureBitmap();
		HS_CHECK(view.GetFigure().GetRenderCount() > nRender && view.GetCalcCount() == 1);
		HS_CHECK(CTestUi::HsCountInk(view.GetFigure().GetBitmap().ConvertToImage()) > 1000);
		// 選択と並べ替え---------------------------------------------------------------------------
		SelectRow(view, 1);
		HS_CHECK(view.GetCalcCount() == 2 && view.GetContent().station.strCode.Compare("XX.BBB..HH") == 0);
		ClickColumn(view, 0);
		ClickColumn(view, 0);
		HS_CHECK(Cell(view, 0, 0) == "XX.CCC.00.HN" && Cell(view, 2, 0) == "XX.AAA.00.HN");
		HS_CHECK(view.GetList().GetItemState(1, wxLIST_STATE_SELECTED) != 0 && view.GetCalcCount() == 2);
		ClickColumn(view, 2);
		HS_CHECK(Cell(view, 0, 0) == "XX.AAA.00.HN" && view.GetCalcCount() == 2);
		SelectRow(view, 0);
		HS_CHECK(view.GetCalcCount() == 3);
		// 条件-------------------------------------------------------------------------------------
		Choose(view, ID_SEISMIC_SMOOTH, 4);
		HS_CHECK(view.GetCalcCount() == 4 && view.GetContent().caption.dSmoothHz == 0.0);
		Choose(view, ID_SEISMIC_LOWCUT, 1);		// 気象庁の図に合わせる
		HS_CHECK(view.GetCalcCount() == 5 && view.GetContent().result.bJma);
		Choose(view, ID_SEISMIC_RANGE, 2);
		HS_CHECK(view.GetCalcCount() == 6 && std::fabs(view.GetContent().result.dStartSec) < 1e-9);
		// グラフの表示範囲。範囲を変えると、次の表示で計算し直す
		Choose(view, ID_SEISMIC_RANGE, 1);
		const int	nCalc	= view.GetCalcCount();
		frame.GetDoc().SetRange(2000, 8000);
		Pump();
		HS_CHECK(view.GetCalcCount() == nCalc + 1 && std::fabs(view.GetContent().result.dStartSec - 20.0) < 0.02);
		Menu(frame, ID_VIEW_GRAPH);
		frame.GetDoc().SetRange(3000, 9000);
		Pump();
		HS_CHECK(view.GetCalcCount() == nCalc + 1);		// 見えていなければ計算しない
		Menu(frame, ID_VIEW_SEISMIC);
		HS_CHECK(view.GetCalcCount() == nCalc + 2);
		Menu(frame, ID_VIEW_GRAPH);
		Menu(frame, ID_VIEW_SEISMIC);
		HS_CHECK(view.GetCalcCount() == nCalc + 2);		// 変わっていなければそのまま
		wxCheckBox*	pRotate	= wxStaticCast(view.FindWindow(ID_SEISMIC_ROTATE), wxCheckBox);
		pRotate->SetValue(false);
		wxCommandEvent	check(wxEVT_CHECKBOX, ID_SEISMIC_ROTATE);
		check.SetEventObject(pRotate);
		pRotate->GetEventHandler()->ProcessEvent(check);
		HS_CHECK(view.GetCalcCount() == nCalc + 3);
		pRotate->SetValue(true);
		pRotate->GetEventHandler()->ProcessEvent(check);
		Choose(view, ID_SEISMIC_RANGE, 0);
		const double	adSmooth[]	= { 0.1, 0.2, 0.3, 0.4 };
		for (int i = 0; i < 4; ++i)
		{
			Choose(view, ID_SEISMIC_SMOOTH, 3 - i);
			HS_CHECK(view.GetContent().caption.dSmoothHz == adSmooth[i]);
		}
		Choose(view, ID_SEISMIC_LOWCUT, 0);		// 自動は、JMA でなければ 100秒
		HS_CHECK(view.HasFigure() && !view.GetContent().result.bJma);
		Choose(view, ID_SEISMIC_LOWCUT, 6);		// 100秒
		HS_CHECK(view.HasFigure() && !view.GetContent().result.bJma);
		TestWindow(frame, view);
		Choose(view, ID_SEISMIC_RANGE, 0);
		// コピー、SVG、印刷------------------------------------------------------------------------
		HS_CHECK(Enabled(frame, ID_COPY_PICTURE) && Enabled(frame, ID_EXT_SAVE_SVG) && Enabled(frame, ID_PRINT)
			&& Enabled(frame, ID_PRINT_PREVIEW) && !Enabled(frame, ID_COPY_ALL));
		Menu(frame, ID_COPY_PICTURE);
		HS_CHECK(s_ui.nPicture == 1 && s_ui.nVector > 1000);
		Menu(frame, wxID_COPY);
		HS_CHECK(s_ui.nPicture == 2 && s_ui.nText == 0);
		const fs::path	svg	= s_dir / "figure.svg";
		Menu(frame, ID_EXT_SAVE_SVG);
		HS_CHECK(!fs::exists(svg) && s_ui.strAskName == "quake_XX.AAA.00.HN.svg");
		s_ui.strAsk = ToWx(svg);
		Menu(frame, ID_EXT_SAVE_SVG);
		CHsByteArray	abSvg;
		HS_CHECK(CreatePageSvg(view.GetContent(), HS_SEISMIC_PAGE_WIDTH, HS_SEISMIC_PAGE_HEIGHT, abSvg));
		HS_CHECK(ReadAll(svg) == std::string(reinterpret_cast<const char*>(abSvg.GetData()),
			static_cast<size_t>(abSvg.GetSize())));
		Menu(frame, ID_PRINT);
		HS_CHECK(s_ui.nRun == 1 && s_ui.nPages == 1 && s_ui.bDrawn && s_ui.eOrientation == wxLANDSCAPE);
		s_ui.bDrawn = false;
		Menu(frame, ID_PRINT_PREVIEW);
		HS_CHECK(s_ui.nPreview == 1 && s_ui.bDrawn);
		// 右クリック
		wxContextMenuEvent	context(wxEVT_CONTEXT_MENU, view.GetFigure().GetId());
		context.SetEventObject(&view.GetFigure());
		view.GetFigure().GetEventHandler()->ProcessEvent(context);
		Pump();
		HS_CHECK(s_ui.astrPopup.GetCount() >= 6 && s_ui.astrPopup.Index(U("SVGとして保存...")) != wxNOT_FOUND);
		// 画像-------------------------------------------------------------------------------------
		if (!g_strHsTestPng.empty())
		{
			std::printf("dpi scale %g\n", frame.GetContentScaleFactor() * frame.GetDPIScaleFactor());
			Snap(frame, "screen_1280", wxSize(1280, 800));
			view.GetFigure().GetBitmap().SaveFile(g_strHsTestPng + "/figure_in_1280.png", wxBITMAP_TYPE_PNG);
			Snap(frame, "screen_1900", wxSize(1900, 1060));
			view.GetFigure().GetBitmap().SaveFile(g_strHsTestPng + "/figure_in_1900.png", wxBITMAP_TYPE_PNG);
			wxBitmap	bitmap(1782, 1260, 24);
			{
				wxMemoryDC	dc(bitmap);
				dc.SetBackground(*wxWHITE_BRUSH);
				dc.Clear();
				HsRenderPage(dc, wxPoint(0, 0), 1782, 1260, view.GetContent());
			}
			bitmap.SaveFile(g_strHsTestPng + "/figure_page.png", wxBITMAP_TYPE_PNG);
			s_ui.strAsk = g_strHsTestPng + "/figure.svg";
			Menu(frame, ID_EXT_SAVE_SVG);
			SelectRow(view, 1);
			view.GetFigure().GetBitmap().SaveFile(g_strHsTestPng + "/figure_velocity.png", wxBITMAP_TYPE_PNG);
			Choose(view, ID_SEISMIC_RANGE, 2);
			Snap(frame, "screen_small", wxSize(900, 600));
			Choose(view, ID_SEISMIC_RANGE, 0);
		}
		// 長すぎる範囲は、図の代わりに理由を出す---------------------------------------------------
		const wxString	strLong	= MakeData("long.tmd", { { "XX_AAA_00_HN", "長い記録", "m/s2", 36.3, 1.0, 0 } },
			static_cast<int>(HS_WAVE_MAX_POINTS) + 1000);
		HS_CHECK(frame.OpenFile(strLong));
		Menu(frame, ID_VIEW_SEISMIC);
		Choose(view, ID_SEISMIC_RANGE, 2);
		HS_CHECK(frame.GetView() == VIEW_SEISMIC && !view.HasFigure());
		HS_CHECK(view.GetErrorText().Contains(U("範囲が長すぎます")));
		HS_CHECK(!Enabled(frame, ID_COPY_PICTURE) && !Enabled(frame, ID_EXT_SAVE_SVG) && !Enabled(frame, ID_PRINT)
			&& !Enabled(frame, ID_PRINT_PREVIEW));
		view.GetFigure().EnsureBitmap();
		Snap(frame, "screen_too_long", wxSize(1280, 800));
		Choose(view, ID_SEISMIC_RANGE, 1);
		frame.GetDoc().SetRange(0, 6000);
		Pump();
		HS_CHECK(view.HasFigure());
		Choose(view, ID_SEISMIC_RANGE, 0);
		HS_CHECK(frame.OpenFile(strData));
		Menu(frame, ID_VIEW_SEISMIC);
		// データが変わったとき---------------------------------------------------------------------
		SelectRow(view, 1);
		const int	nBefore	= view.GetSearchCount();
		for (int c = 0; c < frame.GetDoc().GetData().GetChannels(); ++c)
		{
			if (c % 3 == 0)
			{
				frame.GetDoc().EditChannelInfo(c, EHsChannelItem::Unit, "V");
				Pump();
			}
		}
		HS_CHECK(view.GetSearchCount() > nBefore && frame.GetView() == VIEW_GRAPH && !Enabled(frame, ID_VIEW_SEISMIC));
		HS_CHECK(frame.OpenFile(strPlain));
		HS_CHECK(frame.GetView() != VIEW_SEISMIC && !Enabled(frame, ID_VIEW_SEISMIC));
		HS_CHECK(frame.OpenFile(strData));
		Menu(frame, ID_VIEW_SEISMIC);
		HS_CHECK(frame.GetView() == VIEW_SEISMIC && view.HasFigure() && view.GetList().GetItemCount() == 3);
		HS_CHECK(frame.OpenFile(strPlain));
		HS_CHECK(frame.GetView() != VIEW_SEISMIC);
		// 条件は INI に残る------------------------------------------------------------------------
		frame.Destroy();
		Pump();
		const CAppSettings	settings(ToWx(ini));
		HS_CHECK(settings.m_seismic.dSmoothHz == 0.4 && settings.m_seismic.dLowCutSec == 100.0
			&& settings.m_seismic.eInteg == EHsWaveInteg::LowCut
			&& settings.m_seismic.eRange == EHsWaveRange::Auto && settings.m_seismic.bRotate);
		HS_CHECK(settings.m_seismic.dPreSec == 5.0 && settings.m_seismic.dPostSec == 30.0
			&& settings.m_eWaveAxis == EHsWaveAxis::Elapsed);
		// 使える値は読み、範囲外は既定のまま
		const CAppSettings	good	= ReadIni("Range=3\r\nPreSec=0\r\nPostSec=0.1\r\nTimeAxis=1\r\n");
		HS_CHECK(good.m_seismic.eRange == EHsWaveRange::PWave && good.m_seismic.dPreSec == 0.0
			&& good.m_seismic.dPostSec == 0.1 && good.m_eWaveAxis == EHsWaveAxis::Clock);
		for (const char* psz : { "Range=4\r\nPreSec=-1\r\nPostSec=0\r\nTimeAxis=2\r\n",
			"Range=-1\r\nPreSec=3601\r\nPostSec=36001\r\nTimeAxis=-1\r\n" })
		{
			const CAppSettings	bad	= ReadIni(psz);
			HS_CHECK(bad.m_seismic.eRange == EHsWaveRange::Auto && bad.m_seismic.dPreSec == 10.0
				&& bad.m_seismic.dPostSec == 60.0 && bad.m_eWaveAxis == EHsWaveAxis::Elapsed);
		}
		HS_CHECK(ReadAll(ini).find("[Seismic View]") != std::string::npos);
		HS_CHECK(s_ui.astrMessage.IsEmpty());
		std::error_code	ec;
		fs::remove_all(s_dir, ec);
	}
}

wxIMPLEMENT_APP_NO_MAIN(CHsTestApp);

int main(int argc, char** argv)
{
	return HsTestGuiMain(argc, argv, s_ui, RunTests);
}
