//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	test_ui_columns.cpp
//	目的		:	地震用の横分割と、グラフ表示設定の「地震」タブの画面の試験。
//					引数 --png <フォルダー> で画面の画像を保存する。環境変数 HS_TEST_SEISMIC_DATA に
//					観測点のあるデータを指定すると、画像はそのデータで作る
//	作成		:	2027/01/01	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <vector>

#include <wx/checkbox.h>
#include <wx/choice.h>
#include <wx/listctrl.h>
#include <wx/notebook.h>
#include <wx/utils.h>

#include "HsTest.h"
#include "HsTestTmd.h"
#include "HsTestUi.h"
#include "SeismicLayoutPanel.h"
#include "GraphRenderer.h"
#include "SetupGraphDlg.h"
#include "lib/HsMeas/HsExtInfo.h"
#include "lib/HsMeas/HsSaveTmd.h"
#include "lib/HsMeas/HsValueText.h"

namespace fs = std::filesystem;

namespace
{
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	画面の試験で CUiHost の代わりをする。設定の画面は、閉じる前に fnDialog で操作する
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CTestUi : public CUiHost
	{
	public:
		void Message(wxWindow*, const wxString& str, long) override		{ astrMessage.Add(str);	}
		bool Confirm(wxWindow*, const wxString&) override				{ return true;			}
		int AskSave(wxWindow*, const wxString&) override				{ return wxNO;			}
		wxString AskFile(wxWindow*, const wxString&, const wxString&, const wxString&, const wxString& strName,
			bool) override
		{
			strAskName = strName;
			return strAsk;
		}
		int ShowModal(wxDialog& dlg) override
		{
			++nDialog;
			if (fnDialog)
			{
				fnDialog(static_cast<CSetupGraphDlg&>(dlg));
			}
			return wxID_CANCEL;
		}

		wxArrayString							astrMessage;
		wxString								strAsk, strAskName;
		std::function<void(CSetupGraphDlg&)>	fnDialog;
		int										nDialog = 0;
	};

	CTestUi		s_ui;
	fs::path	s_dir;

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MakeData
	// [機能]	nSites 地点の3成分の TMD を作る。100Hz、60秒。地点 i の震央距離は 15(i+1) km
	// [引数]	pszName	: ファイル名
	//			nSites	: 地点の数。0 なら拡張情報のない3チャンネル
	// [戻値]	ファイル名
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString MakeData(const char* pszName, int nSites)
	{
		constexpr int					STEPS	= 6000;
		std::vector<HSS_TMD_DATAINFO>	info;
		std::vector<std::string>		aTag;
		for (int s = 0; s < std::max(nSites, 1); ++s)
		{
			for (const char c : { 'Z', 'N', 'E' })
			{
				char	szTag[32];
				std::snprintf(szTag, sizeof(szTag), nSites ? "XX_S%02d_00_HN%c" : "CH%d%c", s, c);
				aTag.push_back(szTag);
				HSS_TMD_DATAINFO	item	= HsTestInfo(aTag.back().c_str(), -1000.0f, 1000.0f);
				item.fSlope		= 1.0f;
				item.fOffset	= -1000.0f;
				std::strncpy(item.szUnit, nSites ? "gal" : "V", sizeof(item.szUnit) - 1);
				info.push_back(item);
			}
		}
		std::vector<uint16_t>	values;
		for (int t = 0; t < STEPS; ++t)
		{
			for (size_t c = 0; c < info.size(); ++c)
			{
				const double	dDist	= 15.0 * static_cast<double>(c / 3 + 1);
				const double	d		= t / 100.0 - 5.0 - dDist / 6.0;
				const double	dAmp	= d > 0.0 ? 800.0 * std::exp(-d / 10.0) / (1.0 + 0.2 * (c / 3)) : 0.0;
				values.push_back(static_cast<uint16_t>(std::lround(1000.0 + dAmp * std::sin(9.0 * d + c))));
			}
		}
		CHsDataMF	data;
		HS_CHECK(HsTestLoadU16(data, s_dir, info, values, 100.0f, HS_TMD_TIME_SEC));
		data.SetStartTimeText("2027/01/01-09:00:00");
		for (size_t c = 0; c < info.size() && nSites > 0; ++c)
		{
			CHsExtInfo	ext;
			char		szSite[32];
			std::snprintf(szSite, sizeof(szSite), "地点%02d", static_cast<int>(c / 3));
			ext.SetText("site", szSite);
			ext.SetReal("dist_km", 15.0 * static_cast<double>(c / 3 + 1));
			ext.SetText("ev_time", "2027-01-01T00:00:05");
			ext.SetReal("ev_depth", 10.0);
			ext.SetInt("utc_offset", 540);
			HS_CHECK(data.SetChannelExt(static_cast<int>(c), ext));
		}
		const wxString	strPath	= ToWx(s_dir / pszName);
		HsTmdSaveOption	option;
		option.nCompress = HS_TMD_COMPRESS_BLOSC2;		// 拡張情報が残る形式
		HS_CHECK(HsSaveTmd(data, strPath.utf8_str(), option) == EHsSaveResult::Ok);
		return strPath;
	}

	// 画面の部品へイベントを送る
	void Send(wxWindow* pWindow, wxEventType eType, int nId)
	{
		wxCommandEvent	event(eType, nId);
		event.SetEventObject(pWindow);
		pWindow->GetEventHandler()->ProcessEvent(event);
	}
	void Push(wxWindow& parent, int nId)
	{
		wxWindow*	pButton	= parent.FindWindow(nId);
		HS_CHECK(pButton && pButton->IsEnabled());
		if (pButton)
		{
			Send(pButton, wxEVT_BUTTON, nId);
		}
	}
	void Choose(CSeismicLayoutPanel& panel, int nId, int nSelect)
	{
		wxChoice*	pChoice	= wxStaticCast(panel.FindWindow(nId), wxChoice);
		pChoice->SetSelection(nSelect);
		Send(pChoice, wxEVT_CHOICE, nId);
	}
	void Check(CSeismicLayoutPanel& panel, int nId, bool bCheck)
	{
		wxCheckBox*	pCheck	= wxStaticCast(panel.FindWindow(nId), wxCheckBox);
		pCheck->SetValue(bCheck);
		Send(pCheck, wxEVT_CHECKBOX, nId);
	}
	void SetText(CSeismicLayoutPanel& panel, int nId, const char* psz)
	{
		wxStaticCast(panel.FindWindow(nId), wxTextCtrl)->SetValue(psz);
	}
	// 一覧の行の操作
	void Activate(CSeismicLayoutPanel& panel, long nRow)
	{
		wxListEvent	event(wxEVT_LIST_ITEM_ACTIVATED, ID_LAYOUT_LIST);
		event.m_itemIndex = nRow;
		event.SetEventObject(&panel.GetList());
		panel.GetList().GetEventHandler()->ProcessEvent(event);
	}
	void Space(CSeismicLayoutPanel& panel)
	{
		wxKeyEvent	event(wxEVT_KEY_DOWN);
		event.m_keyCode = WXK_SPACE;
		event.SetEventObject(&panel.GetList());
		panel.GetList().GetEventHandler()->ProcessEvent(event);
		Pump();
	}
	void ClickColumn(CSeismicLayoutPanel& panel, int nColumn)
	{
		wxListEvent	event(wxEVT_LIST_COL_CLICK, ID_LAYOUT_LIST);
		event.m_col = nColumn;
		event.SetEventObject(&panel.GetList());
		panel.GetList().GetEventHandler()->ProcessEvent(event);
	}

	// 表示している列の数
	int ShownColumns(CMainFrame& frame)
	{
		int	n	= 0;
		for (int g = GRAPH_COL1; g <= GRAPH_COL4; ++g)
		{
			n += frame.GetGraph(g).IsShown();
		}
		return n;
	}

	// グラフ表示設定を開いて操作する
	void Setup(CMainFrame& frame, std::function<void(CSetupGraphDlg&)> fn)
	{
		const int	nBefore	= s_ui.nDialog;
		s_ui.fnDialog = std::move(fn);
		Menu(frame, ID_VIEW_SETUP);
		s_ui.fnDialog = nullptr;
		HS_CHECK(s_ui.nDialog == nBefore + 1);
		Pump();
	}

	// 地点のないデータでは、使えないことと、設定の画面にタブがないこと
	void TestPlain(CMainFrame& frame, const wxString& strPlain)
	{
		HS_CHECK(!Enabled(frame, ID_VIEW_GRAPH_COLUMNS));
		HS_CHECK(frame.OpenFile(strPlain));
		HS_CHECK(!Enabled(frame, ID_VIEW_GRAPH_COLUMNS));
		Menu(frame, ID_VIEW_GRAPH_COLUMNS);
		HS_CHECK(frame.GetView() == VIEW_INFO);
		Menu(frame, ID_VIEW_GRAPH);
		Setup(frame, [](CSetupGraphDlg& dlg)
		{
			HS_CHECK(dlg.GetBook() == nullptr && dlg.GetSeismicPanel() == nullptr);
			Capture(dlg, "dlg_plain_after");
		});
	}

	// 切り替え、範囲の同期、F6
	void TestView(CMainFrame& frame, const wxString& strData)
	{
		HS_CHECK(frame.OpenFile(strData));
		HS_CHECK(Enabled(frame, ID_VIEW_GRAPH_COLUMNS));
		Menu(frame, ID_VIEW_GRAPH_COLUMNS);
		Pump();
		HS_CHECK(frame.GetView() == VIEW_GRAPH_COLUMNS && Checked(frame, ID_VIEW_GRAPH_COLUMNS));
		HS_CHECK(frame.GetDoc().GetActiveGraph() == GRAPH_COL1 && ShownColumns(frame) == 1);
		HS_CHECK(Enabled(frame, ID_LINE_ADD) && Enabled(frame, ID_COPY_PICTURE) && Enabled(frame, ID_PRINT));
		// 25 地点ずつなので、60 地点は左右の列に分かれる
		HS_CHECK(frame.GetDoc().GetSeismicInfo().nPages == 1 || frame.GetDoc().GetSeismicInfo().nColumns == 2);
		frame.GetDoc().SetRange(1000, 3000);
		for (int g = GRAPH_COL1; g <= GRAPH_COL4; ++g)
		{
			HS_CHECK(frame.GetDoc().GetStart(g) == 1000 && frame.GetDoc().GetEnd(g) == 3000);
		}
		Menu(frame, ID_VIEW_ALL);
		HS_CHECK(frame.GetDoc().GetStart(GRAPH_COL4) == 0 && frame.GetDoc().GetEnd(GRAPH_COL4) == 5999);
	}

	// 「地震」タブ
	void TestTab(CMainFrame& frame)
	{
		Setup(frame, [&frame](CSetupGraphDlg& dlg)
		{
			CMuFTDRDoc&		doc		= frame.GetDoc();
			HS_CHECK(dlg.GetBook() && dlg.GetBook()->GetSelection() == 1);
			HS_CHECK(!dlg.FindWindow(CSetupGraphDlg::ID_GRID));		// 「グラフ」タブは、表示するときに作る
			CSeismicLayoutPanel&	panel	= *dlg.GetSeismicPanel();
			wxListCtrl&		list	= panel.GetList();
			HS_CHECK(panel.IsLoaded() && list.GetItemCount() == 12);
			HS_CHECK(list.GetItemText(0) == "XX.S00" && list.GetItemText(0, 2) == "15.0" && list.IsItemChecked(0));
			HS_CHECK(panel.GetPageText() == wxString::Format(U("ページ %d / %d"), 1, 1));
			// 設定を変えると、反映しなくてもページ数を表示し直す
			Choose(panel, ID_LAYOUT_COLUMNS, 3);
			SetText(panel, ID_LAYOUT_ROWS, "2");
			HS_CHECK(panel.GetPageText() == wxString::Format(U("ページ %d / %d"), 1, 2));
			HS_CHECK(doc.GetSeismicInfo().nColumns == 1);
			Push(dlg, wxID_APPLY);
			Pump();
			HS_CHECK(doc.GetSeismicInfo().nColumns == 4 && ShownColumns(frame) == 4
				&& frame.GetView() == VIEW_GRAPH_COLUMNS);
			// F6 で次の列へ。右の端の次は左の列
			for (const int nGraph : { GRAPH_COL2, GRAPH_COL3, GRAPH_COL4, GRAPH_COL1, GRAPH_COL2, GRAPH_COL3 })
			{
				Menu(frame, ID_NEXT_PANE);
				HS_CHECK(doc.GetActiveGraph() == nGraph);
			}
			// ページを移ると、すぐ反映する。なくなった列を操作中なら、左の列にする
			Push(panel, ID_LAYOUT_NEXT);
			Pump();
			HS_CHECK(doc.GetSeismicInfo().nPage == 1 && ShownColumns(frame) == 2);
			HS_CHECK(doc.GetActiveGraph() == GRAPH_COL1);
			HS_CHECK(!panel.FindWindow(ID_LAYOUT_NEXT)->IsEnabled());
			Push(panel, ID_LAYOUT_PREV);
			HS_CHECK(doc.GetSeismicInfo().nPage == 0);
			Activate(panel, 11);
			HS_CHECK(doc.GetSeismicInfo().nPage == 1);
			Activate(panel, 0);
			HS_CHECK(doc.GetSeismicInfo().nPage == 0);
			// 並べ替え。距離の逆の順
			ClickColumn(panel, 2);
			HS_CHECK(list.GetItemText(0) == "XX.S11" && panel.GetRowPoint(0) == 11);
			ClickColumn(panel, 2);
			HS_CHECK(list.GetItemText(0) == "XX.S00");
			// Space で、選んだ行のチェックを切り替える
			for (const long nRow : { 0L, 1L })
			{
				list.SetItemState(nRow, wxLIST_STATE_SELECTED, wxLIST_STATE_SELECTED);
			}
			Space(panel);
			HS_CHECK(!list.IsItemChecked(0) && !list.IsItemChecked(1) && list.IsItemChecked(2));
			Push(dlg, wxID_APPLY);
			HS_CHECK(doc.GetSeismicOption().astrHidden.GetSize() == 2 && doc.GetSeismicInfo().nPoints == 10);
			Push(panel, ID_LAYOUT_NONE);
			HS_CHECK(panel.GetPageText() == wxString::Format(U("ページ %d / %d"), 0, 0));
			Push(panel, ID_LAYOUT_ALL);
			HS_CHECK(list.IsItemChecked(0));
			// 比例の配置では、高さの比と、全地点をまとめる並べ方は使えない
			Choose(panel, ID_LAYOUT_ARRANGE, 2);
			Check(panel, ID_LAYOUT_PROPORTIONAL, true);
			wxChoice*	pArrange	= wxStaticCast(panel.FindWindow(ID_LAYOUT_ARRANGE), wxChoice);
			const int	nAcc		= static_cast<int>(EHsLayoutItem::AccUD);
			HS_CHECK(pArrange->GetCount() == 2 && pArrange->GetSelection() == 0);
			HS_CHECK(!panel.FindWindow(ID_LAYOUT_HEIGHT + nAcc)->IsEnabled());
			HS_CHECK(panel.FindWindow(ID_LAYOUT_WAVE)->IsEnabled() && panel.FindWindow(ID_LAYOUT_TRAVEL)->IsEnabled());
			Check(panel, ID_LAYOUT_PROPORTIONAL, false);
			HS_CHECK(pArrange->GetCount() == 3 && panel.FindWindow(ID_LAYOUT_HEIGHT + nAcc)->IsEnabled());
			// 60 本の上限で地点数を減らしたら知らせる
			for (const EHsLayoutItem eItem : { EHsLayoutItem::RecNS, EHsLayoutItem::RecEW, EHsLayoutItem::AccNS })
			{
				if (panel.FindWindow(ID_LAYOUT_ITEM + static_cast<int>(eItem)))
				{
					Check(panel, ID_LAYOUT_ITEM + static_cast<int>(eItem), true);
				}
			}
			SetText(panel, ID_LAYOUT_ROWS, "60");
			HS_CHECK(panel.GetPageText().Contains("\n"));
			// CSV。今の並びで全地点
			ClickColumn(panel, 2);
			const fs::path	csv	= s_dir / "points.csv";
			s_ui.strAsk = ToWx(csv);
			Push(panel, ID_LAYOUT_CSV);
			const std::string	str	= ReadAll(csv);
			HS_CHECK(s_ui.strAskName == U("quake_地点.csv"));
			HS_CHECK(str.compare(0, 3, "\xEF\xBB\xBF") == 0);
			HS_CHECK(std::count(str.begin(), str.end(), '\n') == 13 && std::count(str.begin(), str.end(), '\r') == 13);
			HS_CHECK(str.find("XX.S11") < str.find("XX.S00"));
			// 「グラフ」タブは、反映した列の設定を読み直している
			Choose(panel, ID_LAYOUT_COLUMNS, 1);
			SetText(panel, ID_LAYOUT_ROWS, "25");
			Push(dlg, wxID_APPLY);
			dlg.GetBook()->SetSelection(0);
			const int	nRevision	= static_cast<int>(doc.GetRevision(GRAPH_COL1));
			Push(dlg, wxID_APPLY);
			HS_CHECK(static_cast<int>(doc.GetRevision(GRAPH_COL1)) > nRevision);
			HS_CHECK(doc.GetCfg(GRAPH_COL1)[1].m_bDisp);
		});
		HS_CHECK(frame.GetDoc().GetSeismicOption().nColumns == 2);
		// 1面のグラフから開くと「グラフ」タブ。「地震」タブは、表示するときに一覧を作る
		Menu(frame, ID_VIEW_GRAPH);
		Setup(frame, [&frame](CSetupGraphDlg& dlg)
		{
			HS_CHECK(dlg.GetBook()->GetSelection() == 0 && !dlg.GetSeismicPanel());
			const wxSize	size	= dlg.GetSize();
			dlg.GetBook()->SetSelection(1);
			Pump();
			HS_CHECK(dlg.GetSize().x == size.x);		// 切り替えで幅が変わらない
			HS_CHECK(dlg.GetSeismicPanel() && dlg.GetSeismicPanel()->IsLoaded());
			Push(dlg, wxID_APPLY);
			HS_CHECK(frame.GetView() == VIEW_GRAPH_COLUMNS);
		});
	}

	// 項目の線の色の指定と、面をまたいで共通の色
	void TestColours(CMainFrame& frame)
	{
		CMuFTDRDoc&	doc		= frame.GetDoc();
		constexpr int	nAcc	= static_cast<int>(EHsLayoutItem::AccUD);
		Menu(frame, ID_VIEW_GRAPH_COLUMNS);
		const CHsLineChartCfgArray	old	= doc.GetCfg(GRAPH_COL1);
		Setup(frame, [&](CSetupGraphDlg& dlg)
		{
			CSeismicLayoutPanel&	panel	= *dlg.GetSeismicPanel();
			wxWindow*				pColour	= panel.FindWindow(ID_LAYOUT_COLOUR + nAcc);
			HS_CHECK(!pColour->IsShown());
			Check(panel, ID_LAYOUT_COLOUR_MODE + nAcc, true);
			HS_CHECK(pColour->IsShown() && pColour->IsEnabled());
			pColour->SetBackgroundColour(wxColour(0x12, 0x34, 0x56));
			Push(dlg, wxID_APPLY);
			for (int i = 1; i <= HS_CHART_SERIES; ++i)
			{
				const CHsLineChartCfg&	series	= doc.GetCfg(GRAPH_COL1)[i];
				HS_CHECK(!series.m_bDisp || series.m_nChannel != doc.GetSeismicPoints()[0].anCh[nAcc]
					|| series.m_dwColor == 0x123456);
			}
			Capture(dlg, "dlg_seismic_colour");
		});
		Setup(frame, [&](CSetupGraphDlg& dlg)
		{
			Check(*dlg.GetSeismicPanel(), ID_LAYOUT_COLOUR_MODE + nAcc, false);
			Push(dlg, wxID_APPLY);
			HS_CHECK(!doc.GetSeismicOption().abColor[nAcc] && doc.GetCfg(GRAPH_COL1)[1].m_dwColor != 0x123456);
		});
		// どの列で変えても、全部の列と1面のグラフの色が変わる。2面は変わらない
		const uint32_t	dwUpper	= doc.GetCfg(GRAPH_UPPER).m_dwColorReadLine;
		for (const int nActive : { static_cast<int>(GRAPH_COL2), static_cast<int>(GRAPH_SINGLE) })
		{
			doc.SetActiveGraph(nActive);
			CHsLineChartCfgArray	cfg	= doc.GetCfg();
			const uint32_t			dw	= 0x010203 + static_cast<uint32_t>(nActive);
			cfg.m_dwColorReadLine	= dw;
			cfg.m_dwColorBG			= 0xFFFFF0;
			doc.ApplyCfg(cfg);
			for (const int g : { static_cast<int>(GRAPH_SINGLE), static_cast<int>(GRAPH_COL1), static_cast<int>(GRAPH_COL4) })
			{
				HS_CHECK(doc.GetCfg(g).m_dwColorReadLine == dw && doc.GetCfg(g).m_dwColorBG == 0xFFFFF0);
			}
		}
		HS_CHECK(doc.GetCfg(GRAPH_UPPER).m_dwColorReadLine == dwUpper);
		CHsLineChartCfgArray	cfg	= doc.GetCfg();
		cfg.m_dwColorReadLine	= old.m_dwColorReadLine;
		cfg.m_dwColorBG			= old.m_dwColorBG;
		doc.ApplyCfg(cfg);
		doc.SetActiveGraph(GRAPH_COL1);
	}

	// 時間軸を P波の到着にそろえる。震源のないデータでは選べない
	void TestAlign(CMainFrame& frame)
	{
		CMuFTDRDoc&	doc	= frame.GetDoc();
		Menu(frame, ID_VIEW_GRAPH_COLUMNS);
		Setup(frame, [](CSetupGraphDlg& dlg)
		{
			CSeismicLayoutPanel&	panel	= *dlg.GetSeismicPanel();
			HS_CHECK(panel.FindWindow(ID_LAYOUT_TIME)->IsEnabled());
			Choose(panel, ID_LAYOUT_TIME, 1);
			SetText(panel, ID_LAYOUT_ROWS, "25");
			Push(dlg, wxID_APPLY);
		});
		Pump();
		HS_CHECK(doc.GetSeismicOption().eTime == EHsLayoutTime::PWave);
		const HsSeismicOverlay*	pOverlay	= doc.GetSeismicOverlay(GRAPH_COL1);
		HS_CHECK(pOverlay && pOverlay->bAligned);
		const CHsLineChartCfgArray&	cfg	= doc.GetCfg(GRAPH_COL1);
		int64_t						nMax	= 0;		// 1地点の項目は続いて並び、先頭の地点は動かない
		for (int i = 1; i <= HS_CHART_SERIES; ++i)
		{
			nMax = cfg[i].m_bDisp ? std::max(nMax, cfg[i].m_nShift) : nMax;
		}
		HS_CHECK(cfg[1].m_nShift == 0 && nMax > 0);
		if (!pOverlay)
		{
			return;
		}
		// 吹き出しの値は、ずらした位置の値。時刻は P波の到着からの秒
		CGraphView&			view	= frame.GetGraph(GRAPH_COL1);
		const wxRect		rc		= view.GetLayout().rcPlot;
		const double		dScale	= view.GetContentScaleFactor();
		wxMouseEvent		down(wxEVT_LEFT_DOWN);
		down.m_x = static_cast<int>(std::lround((rc.x + rc.width / 2) / dScale));
		down.m_y = static_cast<int>(std::lround((rc.y + rc.height / 2) / dScale));
		down.SetEventObject(&view);
		view.GetEventHandler()->ProcessEvent(down);
		const wxArrayString	astr	= view.GetBalloon();
		const int64_t		nPos	= view.GetLayout().map.ToPos(view.ToPixel(down.m_x));
		HS_CHECK(astr.size() >= 3 && astr[0] == wxString::Format(U("P波の到着から %s"),
			HsAlignedText(doc.GetData(), nPos, pOverlay->dRefPos)));
		const CHsDataMF&	data	= doc.GetData();
		for (int i = 1; i <= 2 && i < static_cast<int>(astr.size()); ++i)
		{
			const CHsString	strValue	= HsFormatData(data, cfg[i].m_nChannel, nPos + cfg[i].m_nShift,
				doc.IsDelayEnabled(), "");
			HS_CHECK(astr[i].Contains(" = " + ToWx(strValue) + "gal"));
		}
		view.CloseBalloon();
		wxMouseEvent	up(wxEVT_LEFT_UP);
		up.SetEventObject(&view);
		view.GetEventHandler()->ProcessEvent(up);
		// 「グラフ」タブで項目を変えない反映では、ずらし量は残る
		int			nLine	= 1;
		while (nLine < HS_CHART_SERIES && cfg[nLine].m_nShift != nMax)
		{
			++nLine;
		}
		Setup(frame, [](CSetupGraphDlg& dlg)
		{
			dlg.GetBook()->SetSelection(0);
			Push(dlg, wxID_APPLY);
		});
		HS_CHECK(doc.GetCfg(GRAPH_COL1)[nLine].m_nShift == nMax);
	}

	// 別のファイルを開く、データを編集する
	void TestData(CMainFrame& frame, const wxString& strData, const wxString& strPlain)
	{
		CMuFTDRDoc&	doc	= frame.GetDoc();
		Menu(frame, ID_VIEW_GRAPH_COLUMNS);
		HS_CHECK(frame.OpenFile(strData));
		Pump();
		HS_CHECK(frame.GetView() == VIEW_GRAPH_COLUMNS && doc.IsSeismicArranged());
		// 表示中の編集は、すぐ配置し直す
		HS_CHECK(doc.DeleteRange(0, 99, nullptr) == EHsEditResult::Ok);
		Pump();
		HS_CHECK(doc.IsSeismicArranged() && !doc.IsSeismicStale());
		// 表示していなければ、次に切り替えたとき
		Menu(frame, ID_VIEW_GRAPH);
		HS_CHECK(doc.DeleteRange(0, 99, nullptr) == EHsEditResult::Ok);
		HS_CHECK(doc.IsSeismicStale());
		Menu(frame, ID_VIEW_GRAPH_COLUMNS);
		HS_CHECK(!doc.IsSeismicStale());
		HS_CHECK(frame.OpenFile(strPlain));
		Pump();
		HS_CHECK(frame.GetView() == VIEW_GRAPH && doc.GetActiveGraph() == GRAPH_SINGLE);
		HS_CHECK(frame.OpenFile(strData));
		HS_CHECK(frame.GetView() == VIEW_INFO);
	}

	// 画像。データは環境変数で指定したものか、人工のもの
	void Images(CMainFrame& frame, const wxString& strData)
	{
		wxString	strImage;
		if (!wxGetEnv("HS_TEST_SEISMIC_DATA", &strImage))
		{
			strImage = strData;
		}
		frame.GetDoc().SetSeismicOption(HsSeismicLayoutOption());		// 前の試験の指定を残さない
		HS_CHECK(frame.OpenFile(strImage));
		frame.SetMaxSize(wxSize(8000, 5000));
		const auto	Snap	= [&frame](const char* pszName, const wxSize& size)
		{
			frame.SetSize(size);
			frame.Layout();
			Pump();
			Capture(frame, pszName);
		};
		Menu(frame, ID_VIEW_GRAPH);
		Snap("view_single", wxSize(1600, 950));
		Menu(frame, ID_VIEW_GRAPH_COLUMNS);
		const auto	Apply	= [&frame, &Snap](int nColumns, bool bProp, int nRows, const char* pszName, const wxSize& size,
			bool bDialog, int nTime = 0)
		{
			Setup(frame, [&](CSetupGraphDlg& dlg)
			{
				CSeismicLayoutPanel&	panel	= *dlg.GetSeismicPanel();
				Check(panel, ID_LAYOUT_PROPORTIONAL, bProp);
				Choose(panel, ID_LAYOUT_TIME, nTime);
				Choose(panel, ID_LAYOUT_COLUMNS, nColumns - 1);
				SetText(panel, ID_LAYOUT_ROWS, std::to_string(nRows).c_str());
				Push(dlg, wxID_APPLY);
				if (bDialog)
				{
					Capture(dlg, "dlg_seismic");
					dlg.GetBook()->SetSelection(0);
					Capture(dlg, "dlg_graph");
					dlg.GetBook()->SetSelection(1);
					dlg.SetSize(wxSize(1700, 1500));
					dlg.Layout();
					Capture(dlg, "dlg_seismic_large");
				}
			});
			Snap(pszName, size);
		};
		Menu(frame, ID_VIEW_GRAPH_COLUMNS);
		Apply(2, false, 25, "columns2", wxSize(1600, 950), true);
		Apply(1, false, 25, "columns1", wxSize(1600, 950), false);
		Apply(4, false, 16, "columns4", wxSize(1600, 950), false);
		Apply(4, false, 16, "columns4_4k", wxSize(3840, 2160), false);
		Apply(2, true, 25, "proportional2", wxSize(1600, 950), false);
		Apply(2, false, 25, "aligned2", wxSize(1600, 950), false, 1);
		Apply(2, true, 25, "aligned_proportional2", wxSize(1600, 950), false, 1);
		// 走時の前後を拡大する
		frame.GetDoc().SetRange(0, frame.GetDoc().GetData().GetSteps() / 2);
		Snap("aligned_proportional2_zoom", wxSize(1600, 950));
		Apply(2, false, 25, "aligned2_zoom", wxSize(1600, 950), false, 1);
		frame.GetDoc().SetRange(0, frame.GetDoc().GetData().GetSteps() - 1);
		Apply(2, false, 25, "columns2_after", wxSize(1600, 950), false);
	}

	void RunTests()
	{
		s_dir = fs::temp_directory_path() / HsTestTempName(u8"hs_ui_columns_");
		fs::remove_all(s_dir);
		fs::create_directories(s_dir / "ini");
		const fs::path	ini			= s_dir / "ini" / "MuFTDR.ini";
		const wxString	strPlain	= MakeData("plain.tmd", 0);
		const wxString	strData		= MakeData("quake.tmd", 12);
		CMainFrame*	pFrame	= new CMainFrame(ToWx(ini));
		CMainFrame&	frame	= *pFrame;
		frame.SetClientSize(wxSize(1000, 650));
		frame.Move(-30000, -30000);
		frame.ShowWithoutActivating();
		Pump();

		TestPlain(frame, strPlain);
		TestView(frame, strData);
		TestTab(frame);
		TestColours(frame);
		TestAlign(frame);
		TestData(frame, strData, strPlain);
		if (!g_strHsTestPng.empty())
		{
			Images(frame, strData);
		}
		// 指定は INI に残る
		constexpr int	nAcc	= static_cast<int>(EHsLayoutItem::AccUD);
		HS_CHECK(frame.OpenFile(strData));
		Menu(frame, ID_VIEW_GRAPH_COLUMNS);
		Setup(frame, [](CSetupGraphDlg& dlg)
		{
			Check(*dlg.GetSeismicPanel(), ID_LAYOUT_COLOUR_MODE + nAcc, true);
			dlg.GetSeismicPanel()->FindWindow(ID_LAYOUT_COLOUR + nAcc)->SetBackgroundColour(wxColour(0x00, 0xAB, 0xCD));
			Push(dlg, wxID_APPLY);
		});
		const HsSeismicLayoutOption	option	= frame.GetDoc().GetSeismicOption();
		frame.Close(true);		// 指定は終了のときに保存する
		Pump();
		const CAppSettings	settings(ToWx(ini));
		HS_CHECK(settings.m_seismicLayout.nColumns == option.nColumns && settings.m_seismicLayout.nRows == option.nRows
			&& settings.m_seismicLayout.bProportional == option.bProportional
			&& settings.m_seismicLayout.eArrange == option.eArrange && settings.m_seismicLayout.eTime == option.eTime
			&& settings.m_seismicLayout.abColor[nAcc] && settings.m_seismicLayout.adwColor[nAcc] == 0x00ABCD
			&& !settings.m_seismicLayout.abColor[0]
			&& option.eTime == (g_strHsTestPng.empty() ? EHsLayoutTime::PWave : EHsLayoutTime::Record));
		HS_CHECK(ReadAll(ini).find("[Seismic Layout]") != std::string::npos);
		// 項目の文字列が短いか、節がない INI は、足りない所を既定値にする
		const fs::path	iniShort	= s_dir / "ini" / "short.ini";
		std::ofstream(iniShort) << "[Seismic Layout]\nItems=01\nHeights=3\nColumns=9\n";
		const CAppSettings			partial(ToWx(iniShort));
		const CAppSettings			none(ToWx(s_dir / "ini" / "none.ini"));
		const HsSeismicLayoutOption	standard;
		HS_CHECK(partial.m_seismicLayout.abItem[1] && partial.m_seismicLayout.anHeight[0] == 3
			&& partial.m_seismicLayout.nColumns == standard.nColumns);
		for (int n = 0; n < HS_LAYOUT_ITEMS; ++n)
		{
			HS_CHECK(none.m_seismicLayout.abItem[n] == standard.abItem[n]
				&& none.m_seismicLayout.anHeight[n] == standard.anHeight[n]);
			HS_CHECK(n < 2 || partial.m_seismicLayout.abItem[n] == standard.abItem[n]);
		}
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
