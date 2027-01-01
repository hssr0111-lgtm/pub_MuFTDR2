//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	SetupGraphDlg.cpp
//	目的		:	グラフ表示設定
//	作成		:	2026/12/22	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "SetupGraphDlg.h"
#include "UiHost.h"

#include <algorithm>
#include <cfloat>
#include <cmath>

#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/choice.h>
#include <wx/colordlg.h>
#include <wx/combobox.h>
#include <wx/filename.h>
#include <wx/msgdlg.h>
#include <wx/notebook.h>
#include <wx/sizer.h>
#include <wx/stattext.h>

#include "Dialogs.h"
#include "DistanceLayoutDlg.h"
#include "DlgGrid.h"
#include "GraphRenderer.h"
#include "SeismicLayoutPanel.h"
#include "SelectTagDlg.h"
#include "WxText.h"
#include "core/HsChartScale.h"
#include "doc/MuFTDRDoc.h"
#include "lib/HsMeas/HsTmdFormat.h"

namespace
{
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	線ごとの表の列番号
	//-----------------------------------------------------------------------------------------------------------------
	enum
	{
		COL_DISP,	// 表示
		COL_ITEM,	// 項目
		COL_COLOR,	// 線色
		COL_WIDTH,	// 線幅
		COL_FROM,	// 下限値
		COL_TO,		// 上限値
		COL_TICK,	// 刻み
		COL_POS,	// 場所 [%]
		COL_HEIGHT,	// 高さ [%]
		COLUMNS,	// 列の数
	};

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	X軸の単位の値と、選択欄に出す名前。並びは2つの配列で対応させる
	//			旧版の8個と、後ろに新版で足した3個
	//-----------------------------------------------------------------------------------------------------------------
	constexpr int	UNITS[]	=
	{
		HS_TIME_MODE_PERCENT, HS_TIME_MODE_DATANUM, HS_TMD_TIME_MSEC, HS_TMD_TIME_SEC, HS_TMD_TIME_MIN,
		HS_TMD_TIME_HOUR, HS_TMD_TIME_DAY, HS_TMD_TIME_WEEK,
		HS_TMD_TIME_NSEC, HS_TMD_TIME_USEC, HS_TIME_MODE_DEFAULT,
	};
	const char* const	UNIT_NAMES[]	=
		{ "0:Data(%)", "1:Data(No)", "2:msec.", "3:秒", "4:分", "5:時", "6:日", "7:週", "nsec.", "μsec.", "データ依存" };

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ToText
	// [機能]	数値を入力欄に表示する文字列にする(旧版の表示)
	// [引数]	dValue	: 値
	//			nDigit	: 小数点の桁。負は指定なし、10 を超える指定は 10 にする
	// [戻値]	表示する文字列
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString ToText(double dValue, int nDigit)
	{
		return nDigit < 0 ? wxString::Format("%.10g", dValue)
			: wxString::Format("%.*f", std::min(nDigit, 10), dValue);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Tidy
	// [機能]	入力された数値の文字列の桁をそろえる
	//			桁をそろえても値が変わらないときだけ書き換える
	// [引数]	str		: 入力された文字列
	//			nDigit	: 小数点の桁。負は指定なし
	// [戻値]	桁をそろえた文字列。そろえられないときは str のまま
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString Tidy(const wxString& str, int nDigit)
	{
		double	d	= 0.0;
		double	e	= 0.0;
		if (str.ToCDouble(&d) && ToText(d, nDigit).ToCDouble(&e) && d == e)
		{
			return ToText(d, nDigit);
		}
		return str;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ReadDouble
	// [機能]	入力欄の文字列を実数として読み取る
	// [引数]	strText	: 入力欄の文字列
	//			nDigit	: 表示に使った小数点の桁
	//			dValue	: 入力は表示した元の値、出力は読み取った値
	// [戻値]	true:成功、false:数値でないか有限でない(dValue は変えない)
	// [備考]	表示したままの文字列なら、桁落ちを避けるため値を変えない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool ReadDouble(const wxString& strText, int nDigit, double& dValue)
	{
		if (strText == ToText(dValue, nDigit))
		{
			return true;
		}
		double		d	= 0.0;
		wxString	str	= strText;
		str.Trim().Trim(false);
		if (!str.ToCDouble(&d) || !std::isfinite(d))
		{
			return false;
		}
		dValue = d;
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ReadInt
	// [機能]	入力欄の文字列を範囲内の整数として読み取る
	// [引数]	strText	: 入力欄の文字列。前後の空白は無視する
	//			nMin	: 下限(この値を含む)
	//			nMax	: 上限(この値を含む)
	//			nValue	: 読み取った値の格納先
	// [戻値]	true:成功、false:整数でないか範囲外(nValue は変えない)
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool ReadInt(const wxString& strText, int nMin, int nMax, int& nValue)
	{
		wxString	str	= strText;
		str.Trim().Trim(false);
		long	n	= 0;
		if (!str.ToLong(&n) || n < nMin || n > nMax)
		{
			return false;
		}
		nValue = static_cast<int>(n);
		return true;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupGraphDlg::CSetupGraphDlg
// [機能]	画面を組み立てて現在の設定を表示し、操作のイベントを登録する
// [引数]	pParent	: 親ウィンドウ
//			data	: 対象のデータ
//			cfg		: 現在のグラフ表示設定。写しを持つ
//			target	: 設定を受け取る側
// [戻値]	なし
// [備考]	観測点の位置のあるデータは、「グラフ」と「地震」の2つのタブにする。横分割から開いたら「地震」を先に出す
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CSetupGraphDlg::CSetupGraphDlg(wxWindow* pParent, const CHsDataMF& data, const CHsLineChartCfgArray& cfg,
	IGraphCfgTarget& target)
	: wxDialog(pParent, wxID_ANY, U("グラフ表示設定"), wxDefaultPosition, wxDefaultSize,
		wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX)
	, m_data(data)
	, m_cfg(cfg)
	, m_target(target)
{
	HsInitDialog(*this);
	CMuFTDRDoc*	pDoc	= HsHasStationPosition(m_data) ? m_target.GetSeismicDoc() : nullptr;
	m_pPage = this;
	if (pDoc)
	{
		// 部品を作るのに時間がかかるので、タブの中身は表示するときに作る
		const bool	bColumn	= HsIsColumnGraph(pDoc->GetActiveGraph());
		m_pBook			= new wxNotebook(this, wxID_ANY);
		m_pPage			= new wxPanel(m_pBook);
		m_pSeismicPage	= new wxPanel(m_pBook);
		m_pBook->AddPage(m_pPage, U("グラフ"));
		m_pBook->AddPage(m_pSeismicPage, U("地震"));
		m_pBook->ChangeSelection(bColumn ? 1 : 0);
		if (bColumn)
		{
			ShowSeismicTab();
		}
		else
		{
			CreateGraphPage();
			// 切り替えで画面の大きさが変わらないように、「地震」タブの大きさを先に取っておく
			m_pSeismicPage->SetMinSize(HsDlu(this, 608, 317));
		}
		wxButton*	pOk			= new wxButton(this, wxID_OK, "OK");
		pOk->SetDefault();
		wxBoxSizer*	pButtons	= new wxBoxSizer(wxHORIZONTAL);
		pButtons->Add(pOk, 0, wxALIGN_CENTRE_VERTICAL);
		pButtons->AddStretchSpacer();
		pButtons->Add(new wxButton(this, wxID_APPLY, U("適用(&A)")), 0, wxALIGN_CENTRE_VERTICAL);
		pButtons->Add(HsNewButton(this, wxID_CANCEL, "ｷｬﾝｾﾙ"), 0, wxALIGN_CENTRE_VERTICAL | wxLEFT, FromDIP(8));
		wxBoxSizer*	pTop		= new wxBoxSizer(wxVERTICAL);
		pTop->Add(m_pBook, 1, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, FromDIP(8));
		pTop->Add(pButtons, 0, wxEXPAND | wxALL, FromDIP(8));
		SetSizerAndFit(pTop);
	}
	else
	{
		CreateGraphPage();
		GetSizer()->SetSizeHints(this);
	}
	CentreOnParent();
	FindWindow(wxID_OK)->SetFocus();		// 開いた直後の Enter で閉じられるようにする

	// イベントの登録===============================================================================
	Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { OnAllRange(); }, ID_ALL_RANGE);
	Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { if (Apply()) { EndModal(wxID_OK); } }, wxID_OK);
	Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { Apply(); }, wxID_APPLY);
	Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { OnAutoScale(); }, ID_AUTOSCALE);
	if (m_pBook)
	{
		m_pBook->Bind(wxEVT_NOTEBOOK_PAGE_CHANGED, [this](wxBookCtrlEvent& event)
		{
			if (event.GetEventObject() == m_pBook)
			{
				ShowTab(event.GetSelection());
			}
			event.Skip();
		});
		Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { ApplySeismic(); }, ID_LAYOUT_APPLY);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupGraphDlg::CreateGraphPage
// [機能]	線ごとの表と下の欄を m_pPage に作り、m_cfg を表示して、操作のイベントを登録する
// [引数]	なし
// [戻値]	なし
// [備考]	タブがあるときは、「グラフ」タブを初めて表示するときに呼ぶ
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSetupGraphDlg::CreateGraphPage()
{
	// 表と下の欄の配置=============================================================================
	CreateGrid();

	// 下の欄は、大きさを変えても左下に置いたまま(旧版)
	wxBoxSizer*	pLower	= new wxBoxSizer(wxVERTICAL);
	pLower->Add(CreateAxisControls(), 0);
	pLower->Add(CreateStyleControls(), 0, wxTOP, FromDIP(6));

	// 新版で足した操作の行-------------------------------------------------------------------------
	// 新版で足した操作は、旧版の配置を崩さないように1行にまとめる
	wxBoxSizer*	pExtra	= new wxBoxSizer(wxHORIZONTAL);
	m_pClip = new wxCheckBox(m_pPage, wxID_ANY, U("表示範囲でクリップ(&C)"));
	pExtra->Add(m_pClip, 0, wxALIGN_CENTRE_VERTICAL);
	wxButton*	pSelect	= new wxButton(m_pPage, ID_SELECT_TAG, U("項目の選択(&I)..."));
	pExtra->Add(pSelect, 0, wxALIGN_CENTRE_VERTICAL | wxLEFT, FromDIP(12));
	pExtra->Add(new wxButton(m_pPage, ID_AUTOSCALE, U("オートスケール(&S)")), 0, wxALIGN_CENTRE_VERTICAL | wxLEFT, FromDIP(6));
	wxButton*	pDistance	= new wxButton(m_pPage, ID_DISTANCE, U("距離順(&D)..."));
	pDistance->Enable(HsHasStationPosition(m_data));		// 観測点の位置か距離のないデータでは使えない
	pExtra->Add(pDistance, 0, wxALIGN_CENTRE_VERTICAL | wxLEFT, FromDIP(6));
	if (!m_pBook)
	{
		pExtra->Add(new wxButton(this, wxID_APPLY, U("適用(&A)")), 0, wxALIGN_CENTRE_VERTICAL | wxLEFT, FromDIP(6));
	}
	pLower->Add(pExtra, 0, wxALIGN_CENTRE_HORIZONTAL | wxTOP, FromDIP(6));

	// OK、横軸固定、設定ファイル、キャンセルの行---------------------------------------------------
	// タブがあるときは、横軸固定と設定ファイルは「グラフ」タブに置き、OK、適用、キャンセルを下の行にする
	wxBoxSizer*	pBottom	= new wxBoxSizer(wxHORIZONTAL);
	if (!m_pBook)
	{
		wxButton*	pOk	= new wxButton(this, wxID_OK, "OK");
		pOk->SetDefault();
		pBottom->Add(pOk, 0, wxALIGN_CENTRE_VERTICAL);
	}
	m_pLockX = new wxCheckBox(m_pPage, ID_LOCK_X, U("横軸固定"), wxDefaultPosition, wxDefaultSize, wxALIGN_RIGHT);
	pBottom->Add(m_pLockX, 0, wxALIGN_CENTRE_VERTICAL | wxLEFT, m_pBook ? 0 : ConvertDialogToPixels(wxSize(26, 0)).x);
	wxButton*	pLoad	= HsNewButton(m_pPage, ID_LOAD, "設定読込");
	wxButton*	pSave	= HsNewButton(m_pPage, ID_SAVE, "設定保存");
	pBottom->Add(pLoad, 0, wxALIGN_CENTRE_VERTICAL | wxLEFT, ConvertDialogToPixels(wxSize(24, 0)).x);
	pBottom->Add(pSave, 0, wxALIGN_CENTRE_VERTICAL | wxLEFT, ConvertDialogToPixels(wxSize(7, 0)).x);
	if (!m_pBook)
	{
		pBottom->AddSpacer(FromDIP(12));
		pBottom->AddStretchSpacer();
		pBottom->Add(HsNewButton(this, wxID_CANCEL, "ｷｬﾝｾﾙ"), 0, wxALIGN_CENTRE_VERTICAL);
	}
	pLower->Add(pBottom, 0, wxEXPAND | wxTOP, FromDIP(8));
	pLower->SetMinSize(ConvertDialogToPixels(wxSize(369, 0)).x, -1);

	// 全体の配置と現在の設定の表示-----------------------------------------------------------------
	wxBoxSizer*	pTop	= new wxBoxSizer(wxVERTICAL);
	pTop->Add(m_pGrid, 1, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, FromDIP(10));
	pTop->Add(pLower, 0, wxALL, FromDIP(10));
	m_pPage->SetSizer(pTop);
	LoadControls();

	// イベントの登録===============================================================================
	if (m_pBook)
	{
		m_pGrid->Bind(wxEVT_SIZE, [this](wxSizeEvent& event)
		{
			FitGrid();
			event.Skip();
		});
	}
	pSelect->Bind(wxEVT_BUTTON, &CSetupGraphDlg::OnSelectButton, this);
	pLoad->Bind(wxEVT_BUTTON, [this](wxCommandEvent&)
	{
		const wxString	strPath	= m_target.AskGraphCfgPath(this, false);
		if (!strPath.empty() && !LoadCfgFile(strPath))
		{
			Fail(U("ファイルを開けません。") + "\n" + strPath);
		}
	});
	pSave->Bind(wxEVT_BUTTON, [this](wxCommandEvent&)
	{
		const wxString	strPath	= m_target.AskGraphCfgPath(this, true);
		if (!strPath.empty() && !SaveCfgFile(strPath))
		{
			Fail(U("保存できません。") + "\n" + strPath);
		}
	});
	// 表の操作。項目の欄の右ボタンは項目の選択-----------------------------------------------------
	m_pGrid->Bind(wxEVT_GRID_CELL_LEFT_CLICK, &CSetupGraphDlg::OnCellClick, this);
	m_pGrid->Bind(wxEVT_GRID_CELL_RIGHT_CLICK, [this](wxGridEvent& event)
	{
		if (event.GetCol() == COL_ITEM)
		{
			m_pGrid->SetGridCursor(event.GetRow(), event.GetCol());
			SelectTag(event.GetRow());
		}
	});
	m_pGrid->Bind(wxEVT_GRID_CELL_CHANGED, &CSetupGraphDlg::OnCellChanged, this);
	// 線色の欄は1回押すと色の選択を開く(旧版)。「表示」がオフの行は開かない
	m_pGrid->Bind(wxEVT_HS_GRID_COLOUR_CLICK, [this](wxGridEvent& event)
	{
		if (!m_pGrid->IsReadOnly(event.GetRow(), COL_ITEM))
		{
			SelectColor(event.GetRow());
		}
	});
	m_pGrid->Bind(wxEVT_HS_GRID_COLOUR_PASTE, [this](wxGridEvent& event)
	{
		m_cfg[event.GetRow() + 1].m_dwColor = HsToRgb(m_pGrid->GetCellBackgroundColour(event.GetRow(), COL_COLOR));
	});
	// 時間軸の欄とボタン---------------------------------------------------------------------------
	m_pUnit->Bind(wxEVT_CHOICE, &CSetupGraphDlg::OnUnitChanged, this);
	m_pFrom->Bind(wxEVT_TEXT, [this](wxCommandEvent&) { ShowRange(); });
	m_pTo->Bind(wxEVT_TEXT, [this](wxCommandEvent&) { ShowRange(); });
	m_pRange->Bind(wxEVT_TEXT, [this](wxCommandEvent&) { OnRangeText(); });
	pDistance->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { OnDistance(); });
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupGraphDlg::CreateAxisControls
// [機能]	時間軸の行を作る。上に見出し、左に「時間軸」
// [引数]	なし
// [戻値]	作ったサイザー
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxSizer* CSetupGraphDlg::CreateAxisControls()
{
	wxFlexGridSizer*	pGrid	= new wxFlexGridSizer(2, 9, FromDIP(2), FromDIP(4));
	const auto			Label	= [this, pGrid](const char* pszText)
	{
		pGrid->Add(new wxStaticText(m_pPage, wxID_ANY, U(pszText)), 0, wxALIGN_CENTRE);
	};
	// 上の段の見出し-------------------------------------------------------------------------------
	Label("");
	Label("開始位置");
	Label("");
	Label("終了位置");
	Label("レンジ");
	Label("設定単位");
	Label("");
	Label("刻み間隔");
	Label("項目名表示");

	// 下の段の入力欄を作る補助---------------------------------------------------------------------
	const auto	Edit	= [this](int nId, int nWidth)
	{
		return new CHsNumberText(m_pPage, nId, -1, wxSize(ConvertDialogToPixels(wxSize(nWidth, 12)).x, -1));
	};
	const auto	Add		= [pGrid](wxWindow* pWindow)
	{
		pGrid->Add(pWindow, 0, wxALIGN_CENTRE_VERTICAL);
	};
	// 開始位置、終了位置、レンジ-------------------------------------------------------------------
	Label("時間軸");
	m_pFrom = Edit(ID_FROM, 39);
	Add(m_pFrom);
	Label("～");
	m_pTo = Edit(ID_TO, 39);
	Add(m_pTo);
	m_pRange = Edit(ID_RANGE, 39);
	Add(m_pRange);
	// 単位の選択と全域-----------------------------------------------------------------------------
	wxArrayString	astrUnit;
	for (const char* psz : UNIT_NAMES)
	{
		astrUnit.Add(U(psz));
	}
	m_pUnit = new wxChoice(m_pPage, ID_UNIT, wxDefaultPosition, wxDefaultSize, astrUnit);
	Add(m_pUnit);
	Add(new wxButton(m_pPage, ID_ALL_RANGE, U("全域"), wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT));
	// 刻み間隔と項目名表示-------------------------------------------------------------------------
	m_pTick = Edit(ID_TICK, 36);
	Add(m_pTick);
	wxArrayString	astrLegend;
	for (const char* psz : { "データ名のみ", "データ名(タグ名)", "タグ名のみ", "タグ名(データ名)" })
	{
		astrLegend.Add(U(psz));
	}
	m_pLegend = new wxChoice(m_pPage, ID_LEGEND, wxDefaultPosition, wxDefaultSize, astrLegend);
	Add(m_pLegend);
	return pGrid;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupGraphDlg::CreateStyleControls
// [機能]	色のボタンと文字の大きさの欄の行を作る
// [引数]	なし
// [戻値]	作ったサイザー
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxSizer* CSetupGraphDlg::CreateStyleControls()
{
	wxBoxSizer*	pRow	= new wxBoxSizer(wxHORIZONTAL);
	const auto	Label	= [this, pRow](const char* pszText, int nGap)
	{
		pRow->Add(new wxStaticText(m_pPage, wxID_ANY, U(pszText)), 0, wxALIGN_CENTRE_VERTICAL | wxLEFT, FromDIP(nGap));
	};
	// 色のボタン。押すと色の選択の画面を開く-------------------------------------------------------
	const char* const	apszColour[COLOURS]	= { "背景", "テキスト", "グリッド", "読み取り線" };
	for (int i = 0; i < COLOURS; ++i)
	{
		Label(apszColour[i], i == 0 ? 0 : 10);
		m_apColour[i] = new wxButton(m_pPage, ID_COLOUR + i, HsBlankLabel(), wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
		m_apColour[i]->SetMinSize(ConvertDialogToPixels(wxSize(14, 13)));
		m_apColour[i]->SetMaxSize(ConvertDialogToPixels(wxSize(14, 13)));
		pRow->Add(m_apColour[i], 0, wxALIGN_CENTRE_VERTICAL | wxLEFT, FromDIP(4));
		m_apColour[i]->Bind(wxEVT_BUTTON, [this, i](wxCommandEvent&)
		{
			uint32_t	dw	= HsToRgb(m_apColour[i]->GetBackgroundColour());
			if (AskColour(dw))
			{
				ShowColour(i, dw);
			}
		});
	}

	// 文字の大きさの欄。値は 1/10ポイントをポイントにして表示する----------------------------------
	const auto	AddFontSize	= [this, pRow, &Label](const char* pszLabel, int nSize, int nGap)
	{
		Label(pszLabel, nGap);
		wxComboBox*	pCombo	= new wxComboBox(m_pPage, wxID_ANY, wxString(), wxDefaultPosition,
			wxSize(ConvertDialogToPixels(wxSize(29, 12)).x, -1));
		for (const int nPoint : { 9, 10, 11, 12, 14, 16, 18, 20, 22, 24, 26, 28, 30 })
		{
			pCombo->Append(wxString::Format("%d", nPoint));
		}
		pCombo->SetValue(wxString::Format("%g", nSize / 10.0));
#ifdef __WXGTK__
		pCombo->SetMinSize(wxSize(pCombo->GetSizeFromTextSize(pCombo->GetTextExtent("00.0").x).x, -1));		// 矢印と余白が広い
#endif
		pRow->Add(pCombo, 0, wxALIGN_CENTRE_VERTICAL | wxLEFT, FromDIP(4));
		return pCombo;
	};
	m_pFontSize			= AddFontSize("文字サイズ　画面", m_target.GetGraphFontSize(), 12);
	m_pPrintFontSize	= AddFontSize("印刷時", m_target.GetPrintFontSize(), 6);
	m_pClipFontSize		= AddFontSize("複写時", m_target.GetClipFontSize(), 6);
	return pRow;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupGraphDlg::ItemText
// [機能]	項目の欄に表示する「番号:データ名(タグ名)」を作る
// [引数]	nChannel	: チャンネル番号(0から)
// [戻値]	表示する文字列。範囲外の番号は空
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxString CSetupGraphDlg::ItemText(int nChannel) const
{
	if (nChannel < 0 || nChannel >= m_data.GetChannels())
	{
		return wxString();
	}
	const CHsScaleData&	channel	= m_data.GetChannel(nChannel);
	return wxString::Format("%d:", nChannel + 1) + ToWx(channel.GetDataName()) + "(" + ToWx(channel.GetTagName()) + ")";
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupGraphDlg::CreateGrid
// [機能]	線ごとの表を作り、見出しと列の入力の種類を設定する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSetupGraphDlg::CreateGrid()
{
	m_pGrid = new CHsDlgGrid(m_pPage, ID_GRID);
	m_pGrid->Make(HS_CHART_SERIES, COLUMNS);
	// 見出し---------------------------------------------------------------------------------------
	const char*	const	apszTitle[COLUMNS]	=
		{ "表示", "項目", "線色", "線幅", "下限値", "上限値", "刻み", "場所", "高さ" };
	for (int i = 0; i < COLUMNS; ++i)
	{
		m_pGrid->SetColLabelValue(i, U(apszTitle[i]));
	}
	m_pGrid->SetCornerLabelValue("IDX");
	m_pGrid->SetGroup(COL_COLOR, 2, U("線"));
	m_pGrid->SetGroup(COL_FROM, 3, U("表示"));
	m_pGrid->SetGroup(COL_POS, 2, U("位置 %"));

	// 列ごとの入力の種類と範囲---------------------------------------------------------------------
	m_pGrid->SetColAlign(COL_DISP, wxALIGN_CENTRE);
	wxArrayString	astrItem;
	for (int i = 0; i < m_data.GetChannels(); ++i)
	{
		astrItem.Add(ItemText(i));
	}
	m_pGrid->SetChoiceColumn(COL_ITEM, astrItem);
	m_pGrid->SetColourColumn(COL_COLOR);
	m_pGrid->SetNumberColumn(COL_WIDTH, 0, 1, 10);
	m_pGrid->SetNumberColumn(COL_FROM, -1, -DBL_MAX, DBL_MAX);
	m_pGrid->SetNumberColumn(COL_TO, -1, -DBL_MAX, DBL_MAX);
	m_pGrid->SetNumberColumn(COL_TICK, -1, -DBL_MAX, DBL_MAX);
	m_pGrid->SetNumberColumn(COL_POS, 0, 0, 100);
	m_pGrid->SetNumberColumn(COL_HEIGHT, 0, 0, 100);
	// 行の見出しと「表示」のチェック欄-------------------------------------------------------------
	for (int nRow = 0; nRow < HS_CHART_SERIES; ++nRow)
	{
		m_pGrid->SetRowLabelValue(nRow, wxString::Format("%d", nRow + 1));
		m_pGrid->SetCellRenderer(nRow, COL_DISP, new wxGridCellBoolRenderer);	// 破棄はwxGridが行う
		m_pGrid->SetCellEditor(nRow, COL_DISP, new wxGridCellBoolEditor);
	}
	m_pGrid->SetRowLabelSize(FromDIP(30));
	m_pGrid->SetMinSize(ConvertDialogToPixels(wxSize(369, 179)));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupGraphDlg::FitGrid
// [機能]	表の列の幅を内容に合わせる
// [引数]	なし
// [戻値]	なし
// [備考]	タブがあると画面は「地震」タブの幅になるので、表の余りは「項目」の列に足す
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSetupGraphDlg::FitGrid()
{
	m_pGrid->FitColumns();
	if (!m_pBook)
	{
		return;
	}
	int	nExtra	= m_pGrid->GetClientSize().x - m_pGrid->GetRowLabelSize();
	for (int i = 0; i < COLUMNS; ++i)
	{
		nExtra -= m_pGrid->GetColSize(i);
	}
	if (nExtra > 0)
	{
		m_pGrid->SetColSize(COL_ITEM, m_pGrid->GetColSize(COL_ITEM) + nExtra);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupGraphDlg::LoadControls
// [機能]	m_cfg の内容を画面の全部の欄に表示する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSetupGraphDlg::LoadControls()
{
	const CHsLineChartCfg&	cfgX	= m_cfg[HS_CHART_X];
	const auto*				pUnit	= std::find(std::begin(UNITS), std::end(UNITS), cfgX.m_nChannel);
	m_pUnit->SetSelection(pUnit == std::end(UNITS) ? wxNOT_FOUND : static_cast<int>(pUnit - std::begin(UNITS)));
	ShowAxisX();
	m_pLegend->SetSelection(m_cfg.m_nLegendMode);
	ShowColour(0, m_cfg.m_dwColorBG);
	ShowColour(1, m_cfg.m_dwColorText);
	ShowColour(2, m_cfg.m_dwColorGrid);
	ShowColour(3, m_cfg.m_dwColorReadLine);
	m_pClip->SetValue(m_cfg.m_bClip);
	m_pLockX->SetValue(m_cfg.m_bLockXScale);
	for (int nRow = 0; nRow < HS_CHART_SERIES; ++nRow)
	{
		ShowSeries(nRow);
	}
	FitGrid();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupGraphDlg::ShowColour
// [機能]	色のボタンに色を付ける
// [引数]	i		: ボタンの番号(0:背景、1:テキスト、2:グリッド、3:読み取り線)
//			dwColor	: 0xRRGGBB の色
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSetupGraphDlg::ShowColour(int i, uint32_t dwColor)
{
	m_apColour[i]->SetBackgroundColour(HsToColour(dwColor));
	m_apColour[i]->Refresh();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupGraphDlg::AxisDigit
// [機能]	時間軸の値の小数点の桁を求める(旧版)
//			単位1あたりのデータ数に合わせて、3 まで
// [引数]	なし
// [戻値]	小数点の桁(0～3)
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CSetupGraphDlg::AxisDigit() const
{
	const int	nMode	= m_cfg[HS_CHART_X].m_nChannel;
	if (nMode == HS_TIME_MODE_DATANUM)
	{
		return 0;
	}
	const int64_t	nPerUnit	= m_data.GetPos(nMode, 1.0) - m_data.GetPos(nMode, 0.0);
	return nPerUnit > 0 ? std::clamp(static_cast<int>(std::log10(nPerUnit * 10.0 - 1.0)), 0, 3) : 0;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupGraphDlg::AxisMax
// [機能]	現在の単位での時間軸の終端を求める
// [引数]	なし
// [戻値]	単位が % なら 100、データ番号ならステップ数、それ以外は全ステップの時間
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
double CSetupGraphDlg::AxisMax() const
{
	const int	nMode	= m_cfg[HS_CHART_X].m_nChannel;
	if (nMode == HS_TIME_MODE_PERCENT)
	{
		return 100.0;
	}
	return nMode == HS_TIME_MODE_DATANUM ? static_cast<double>(m_data.GetSteps())
		: m_data.GetTime(nMode, m_data.GetSteps());
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupGraphDlg::ShowAxisX
// [機能]	時間軸の開始位置、終了位置、刻み間隔、レンジを表示する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSetupGraphDlg::ShowAxisX()
{
	const CHsLineChartCfg&	cfgX	= m_cfg[HS_CHART_X];
	const int				nDigit	= AxisDigit();
	m_pFrom->ChangeValue(ToText(cfgX.m_dFrom, nDigit));
	m_pTo->ChangeValue(ToText(cfgX.m_dTo, nDigit));
	m_pTick->ChangeValue(ToText(cfgX.m_dTick, nDigit));
	ShowRange();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupGraphDlg::ShowRange
// [機能]	レンジ(終了位置 - 開始位置)を表示する
// [引数]	なし
// [戻値]	なし
// [備考]	開始位置か終了位置が数値でなければ、レンジの欄は変えない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSetupGraphDlg::ShowRange()
{
	const CHsLineChartCfg&	cfgX	= m_cfg[HS_CHART_X];
	const int				nDigit	= AxisDigit();
	double					dFrom	= cfgX.m_dFrom;
	double					dTo		= cfgX.m_dTo;
	if (ReadDouble(m_pFrom->GetValue(), nDigit, dFrom) && ReadDouble(m_pTo->GetValue(), nDigit, dTo))
	{
		m_pRange->ChangeValue(ToText(dTo - dFrom, nDigit));
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupGraphDlg::OnRangeText
// [機能]	レンジを変えたら終了位置を合わせる。終端は超えない
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSetupGraphDlg::OnRangeText()
{
	const int	nDigit	= AxisDigit();
	double		dFrom	= m_cfg[HS_CHART_X].m_dFrom;
	double		dRange	= 0.0;
	if (ReadDouble(m_pFrom->GetValue(), nDigit, dFrom) && m_pRange->GetValue().ToCDouble(&dRange))
	{
		m_pTo->ChangeValue(ToText(std::min(dFrom + dRange, AxisMax()), nDigit));
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupGraphDlg::OnAllRange
// [機能]	時間軸をデータの全域にする
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSetupGraphDlg::OnAllRange()
{
	CHsLineChartCfg&	cfgX	= m_cfg[HS_CHART_X];
	const int			nDigit	= AxisDigit();
	// 刻みは入力中の値を残す
	ReadDouble(m_pTick->GetValue(), nDigit, cfgX.m_dTick);
	cfgX.m_dFrom	= m_data.GetTime(cfgX.m_nChannel, 0);
	cfgX.m_dTo		= m_data.GetTime(cfgX.m_nChannel, m_data.GetSteps());
	ShowAxisX();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupGraphDlg::OnAutoScale
// [機能]	「オートスケール」のイベント。表示する線の下限値、上限値、刻みをデータに合わせて、適用する
// [引数]	なし
// [戻値]	なし
// [備考]	対象は、画面に入力されている時間軸の範囲
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSetupGraphDlg::OnAutoScale()
{
	CHsLineChartCfgArray	cfg;
	if (!ReadControls(cfg))
	{
		return;
	}
	const CHsLineChartCfg&	cfgX	= cfg[HS_CHART_X];
	if (!HsAutoScale(cfg, m_data, m_data.GetPos(cfgX.m_nChannel, cfgX.m_dFrom), m_data.GetPos(cfgX.m_nChannel, cfgX.m_dTo),
		nullptr, m_target.IsGraphDelayCorrected()))
	{
		Fail(U("時間軸の範囲に、有効なデータがありません。"));
		return;
	}
	m_cfg = cfg;
	for (int nRow = 0; nRow < HS_CHART_SERIES; ++nRow)
	{
		ShowSeries(nRow);
	}
	FitGrid();
	m_pGrid->ForceRefresh();
	Apply();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupGraphDlg::OnDistance
// [機能]	「距離順」のイベント。指定を聞いて、線を震央距離の順に並べた内容を画面に入れる
// [引数]	なし
// [戻値]	なし
// [備考]	反映は「適用」か「OK」で行う。自動で並べる指定などは、聞いた画面の「OK」で受け取る側へ渡す
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSetupGraphDlg::OnDistance()
{
	// 入力中の線幅などを残すため、先に画面を読み取る
	CHsLineChartCfgArray	cfg;
	if (!ReadControls(cfg))
	{
		return;
	}
	CDistanceLayoutDlg	dlg(this, m_data, m_target.GetDistanceOption());
	if (HsUi().ShowModal(dlg) != wxID_OK)
	{
		return;
	}
	const HsDistanceOption	option	= dlg.GetOption();
	m_target.SetDistanceOption(option);
	if (HsLayoutByDistance(m_data, cfg, dlg.GetEpicenter(), option.eTarget, option.nMaxLines) == 0)
	{
		return;
	}
	m_cfg = cfg;
	for (int nRow = 0; nRow < HS_CHART_SERIES; ++nRow)
	{
		ShowSeries(nRow);
	}
	FitGrid();
	m_pGrid->ForceRefresh();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupGraphDlg::ShowSeries
// [機能]	線の設定を表の1行に表示する
// [引数]	nRow	: 行番号(0から)。m_cfg の nRow + 1 番目に対応する
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSetupGraphDlg::ShowSeries(int nRow)
{
	const CHsLineChartCfg&	series	= m_cfg[nRow + 1];
	m_pGrid->SetCellValue(nRow, COL_DISP, series.m_bDisp ? "1" : "");
	m_pGrid->SetCellValue(nRow, COL_ITEM, ItemText(series.m_nChannel));
	m_pGrid->SetCellValue(nRow, COL_WIDTH, wxString::Format("%d", series.m_nLineWidth));
	m_pGrid->SetCellValue(nRow, COL_FROM, ToText(series.m_dFrom, series.m_nDigit));
	m_pGrid->SetCellValue(nRow, COL_TO, ToText(series.m_dTo, series.m_nDigit));
	m_pGrid->SetCellValue(nRow, COL_TICK, ToText(series.m_dTick, series.m_nDigit));
	m_pGrid->SetCellValue(nRow, COL_POS, wxString::Format("%d", series.m_nDispST));
	m_pGrid->SetCellValue(nRow, COL_HEIGHT, wxString::Format("%d", series.m_nDispRNG));
	EnableRow(nRow, series.m_bDisp);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupGraphDlg::EnableRow
// [機能]	行の入力の可否を切り替える
//			「表示」がオフの行は、項目から右を入力不可にする(旧版)
// [引数]	nRow	: 行番号
//			bEnable	: true:入力可
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSetupGraphDlg::EnableRow(int nRow, bool bEnable)
{
	for (int nCol = COL_ITEM; nCol < COLUMNS; ++nCol)
	{
		if (nCol != COL_COLOR)
		{
			m_pGrid->EnableCell(nRow, nCol, bEnable);
		}
	}
	m_pGrid->SetColourCell(nRow, COL_COLOR, HsToColour(m_cfg[nRow + 1].m_dwColor), bEnable);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupGraphDlg::Fail
// [機能]	誤りの内容を知らせる
// [引数]	strMessage	: 表示する文章
// [戻値]	常に false
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CSetupGraphDlg::Fail(const wxString& strMessage)
{
	HsUi().Message(this, strMessage, wxICON_EXCLAMATION);
	return false;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupGraphDlg::ReadSeries
// [機能]	表の1行を線の設定に読み取る
//			誤りがあれば、その欄へ移動して知らせる
// [引数]	nRow	: 行番号
//			series	: 入力は元の設定、出力は読み取った設定
// [戻値]	true:成功、false:誤りがある
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CSetupGraphDlg::ReadSeries(int nRow, CHsLineChartCfg& series)
{
	struct SField
	{
		int			nColumn;
		bool		bOk;
		const char*	pszName;
	};
	// 欄ごとの読み取りと範囲の確認-----------------------------------------------------------------
	const auto	Cell	= [this, nRow](int nColumn) { return m_pGrid->GetCellValue(nRow, nColumn); };
	series.m_bDisp = Cell(COL_DISP) == "1";
	const int		nOldPos		= series.m_nDispST;
	const int		nOldHeight	= series.m_nDispRNG;
	const SField	aField[]	=
	{
		{ COL_WIDTH,	ReadInt(Cell(COL_WIDTH), 1, 100, series.m_nLineWidth),	"線幅は 1～100 の整数を指定してください。" },
		{ COL_FROM,		ReadDouble(Cell(COL_FROM), series.m_nDigit, series.m_dFrom),	"下限値は数値を指定してください。" },
		{ COL_TO,		ReadDouble(Cell(COL_TO), series.m_nDigit, series.m_dTo),		"上限値は数値を指定してください。" },
		{ COL_TICK,		ReadDouble(Cell(COL_TICK), series.m_nDigit, series.m_dTick),	"刻みは数値を指定してください。" },
		{ COL_POS,		ReadInt(Cell(COL_POS), 0, 100, series.m_nDispST),		"場所は 0～100 の整数を指定してください。" },
		{ COL_HEIGHT,	ReadInt(Cell(COL_HEIGHT), 1, 100, series.m_nDispRNG),	"高さは 1～100 の整数を指定してください。" },
	};
	// 位置か高さを書き換えたら、細かい位置は使わない
	if (series.m_nDispST != nOldPos || series.m_nDispRNG != nOldHeight)
	{
		series.m_dDispST	= -1.0;
		series.m_dDispRNG	= -1.0;
	}
	// 最初の誤りを探す-----------------------------------------------------------------------------
	const char*	pszError	= nullptr;
	int			nColumn		= 0;
	for (const SField& field : aField)
	{
		if (!field.bOk)
		{
			pszError	= field.pszName;
			nColumn		= field.nColumn;
			break;
		}
	}
	if (!pszError && series.m_bDisp && series.m_dFrom == series.m_dTo)
	{
		pszError	= "下限値と上限値は違う値を指定してください。";
		nColumn		= COL_TO;
	}
	// 誤った欄へ移動して知らせる-------------------------------------------------------------------
	if (!pszError)
	{
		return true;
	}
	m_pGrid->GoToCell(nRow, nColumn);
	m_pGrid->SetFocus();
	return Fail(wxString::Format(U("%d行目: %s"), nRow + 1, U(pszError)));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupGraphDlg::CommitEditor
// [機能]	表の編集中の値を確定する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSetupGraphDlg::CommitEditor()
{
	if (m_pGrid->IsCellEditControlEnabled())
	{
		m_pGrid->DisableCellEditControl();		// 編集中の値を確定する
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupGraphDlg::ReadAxisX
// [機能]	時間軸の入力欄(開始位置、終了位置、刻み間隔)を読み取る
// [引数]	cfgX	: 入力は元の設定、出力は読み取った設定。数値の欄だけ書き換える
// [戻値]	true:成功、false:数値でない欄がある
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CSetupGraphDlg::ReadAxisX(CHsLineChartCfg& cfgX) const
{
	const int	nDigit	= AxisDigit();
	const bool	bFrom	= ReadDouble(m_pFrom->GetValue(), nDigit, cfgX.m_dFrom);
	const bool	bTo		= ReadDouble(m_pTo->GetValue(), nDigit, cfgX.m_dTo);
	const bool	bTick	= ReadDouble(m_pTick->GetValue(), nDigit, cfgX.m_dTick);
	return bFrom && bTo && bTick;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupGraphDlg::ReadControls
// [機能]	画面全体の内容を設定に読み取る
// [引数]	cfg	: 読み取った設定の格納先
// [戻値]	true:成功、false:誤りがある(知らせた後)
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CSetupGraphDlg::ReadControls(CHsLineChartCfgArray& cfg)
{
	CommitEditor();
	cfg = m_cfg;
	// 時間軸---------------------------------------------------------------------------------------
	CHsLineChartCfg&		cfgX	= cfg[HS_CHART_X];
	if (!ReadAxisX(cfgX))
	{
		return Fail(U("時間軸の開始位置、終了位置、刻み間隔には数値を指定してください。"));
	}
	if (!(cfgX.m_dFrom < cfgX.m_dTo))
	{
		return Fail(U("時間軸の終了位置は開始位置より大きくしてください。"));
	}
	// 全体の設定-----------------------------------------------------------------------------------
	cfg.m_nLegendMode		= m_pLegend->GetSelection();
	cfg.m_dwColorBG			= HsToRgb(m_apColour[0]->GetBackgroundColour());
	cfg.m_dwColorText		= HsToRgb(m_apColour[1]->GetBackgroundColour());
	cfg.m_dwColorGrid		= HsToRgb(m_apColour[2]->GetBackgroundColour());
	cfg.m_dwColorReadLine	= HsToRgb(m_apColour[3]->GetBackgroundColour());
	cfg.m_bClip				= m_pClip->GetValue();
	cfg.m_bLockXScale		= m_pLockX->GetValue();
	// 線ごとの設定---------------------------------------------------------------------------------
	for (int nRow = 0; nRow < HS_CHART_SERIES; ++nRow)
	{
		if (!ReadSeries(nRow, cfg[nRow + 1]))
		{
			return false;
		}
	}
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupGraphDlg::Apply
// [機能]	画面の内容を確認し、受け取る側へ文字の大きさと設定を渡す
// [引数]	なし
// [戻値]	true:反映した、false:誤りがある
// [備考]	「地震」タブを表示中なら、その内容を反映する
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CSetupGraphDlg::Apply()
{
	if (m_pBook && m_pBook->GetSelection() == 1)
	{
		return ApplySeismic();
	}
	CHsLineChartCfgArray	cfg;
	// 画面、印刷、複写の順。単位は 1/10ポイント
	wxComboBox* const	apCombo[]	= { m_pFontSize, m_pPrintFontSize, m_pClipFontSize };
	int					anSize[3]	= {};
	// 文字の大きさの読み取り-----------------------------------------------------------------------
	for (int i = 0; i < 3; ++i)
	{
		double	dPoint	= 0.0;
		if (!apCombo[i]->GetValue().ToDouble(&dPoint) || !(dPoint >= 1.0 && dPoint <= 100.0))
		{
			return Fail(U("文字の大きさは 1～100 を指定してください。"));
		}
		anSize[i] = static_cast<int>(dPoint * 10.0 + 0.5);
	}
	// 設定の読み取りと反映-------------------------------------------------------------------------
	if (!ReadControls(cfg))
	{
		return false;
	}
	m_cfg = cfg;
	m_target.SetGraphFontSize(anSize[0]);
	m_target.SetPrintFontSize(anSize[1]);
	m_target.SetClipFontSize(anSize[2]);
	m_target.ApplyGraphCfg(m_cfg);
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupGraphDlg::ShowSeismicTab
// [機能]	「地震」タブの部品と一覧を、まだなら作る
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSetupGraphDlg::ShowSeismicTab()
{
	if (!m_pSeismic)
	{
		m_pSeismic = new CSeismicLayoutPanel(m_pSeismicPage, *m_target.GetSeismicDoc());
		wxBoxSizer*	pSizer	= new wxBoxSizer(wxVERTICAL);
		pSizer->Add(m_pSeismic, 1, wxEXPAND);
		m_pSeismicPage->SetSizer(pSizer);
	}
	m_pSeismic->Load();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupGraphDlg::ShowTab
// [機能]	表示したタブの中身を、まだなら作る。入りきらなければ画面を広げる
// [引数]	nPage	: タブの番号(0:グラフ、1:地震)
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSetupGraphDlg::ShowTab(int nPage)
{
	const bool	bNew	= nPage == 1 ? !m_pSeismic : !m_pGrid;
	if (nPage == 1)
	{
		ShowSeismicTab();
	}
	else if (bNew)
	{
		CreateGraphPage();
	}
	if (bNew)
	{
		const wxSize	size	= GetSize();
		m_pBook->InvalidateBestSize();
		GetSizer()->SetSizeHints(this);		// 最小の大きさを求め直す。画面もその大きさになる
		wxSize			sizeNew	= GetSize();
		sizeNew.IncTo(size);
		SetSize(sizeNew);
		m_pBook->GetPage(nPage)->Layout();
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupGraphDlg::ApplySeismic
// [機能]	「地震」タブの指定を受け取る側へ渡し、「グラフ」タブを列の設定で読み直す
// [引数]	なし
// [戻値]	true:反映した(一覧がなければ何もせず true)、false:失敗か中止
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CSetupGraphDlg::ApplySeismic()
{
	if (!m_pSeismic || !m_pSeismic->IsLoaded())
	{
		return true;
	}
	wxWindow*	pFocus	= wxWindow::FindFocus();
	const bool	bOk		= m_target.ApplySeismic(m_pSeismic->GetOption(), this);
	if (bOk)
	{
		m_pSeismic->OnApplied();
		m_cfg = m_target.GetSeismicDoc()->GetCfg();
		if (m_pGrid)
		{
			LoadControls();
			m_pGrid->ForceRefresh();
		}
	}
	// 画面を切り替えるとグラフがフォーカスを取るので、戻す
	if (pFocus && wxGetTopLevelParent(pFocus) == this)
	{
		pFocus->SetFocus();
	}
	return bOk;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupGraphDlg::LoadCfgFile
// [機能]	設定ファイルの内容を画面に取り込む。反映は「OK」か「適用」で行う
// [引数]	strPath	: 設定ファイルのパス
// [戻値]	true:成功、false:ファイルがないか読めない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CSetupGraphDlg::LoadCfgFile(const wxString& strPath)
{
	// 読込みの前に、画面の横軸固定と時間軸の入力を控える-------------------------------------------
	CommitEditor();
	CHsLineChartCfgArray	cfg	= m_cfg;
	cfg.m_bLockXScale = m_pLockX->GetValue();
	CHsLineChartCfg			cfgX	= m_cfg[HS_CHART_X];
	ReadAxisX(cfgX);
	if (!wxFileName::FileExists(strPath) || !cfg.LoadFile(strPath.utf8_str(), m_data))
	{
		return false;
	}
	if (cfg.m_bLockXScale)
	{
		cfg[HS_CHART_X] = cfgX;		// 横軸固定なら、画面のX軸を残す
	}
	m_cfg = cfg;
	LoadControls();
	m_target.OnGraphCfgFile(strPath);
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupGraphDlg::SaveCfgFile
// [機能]	画面の内容を設定ファイルに書き出す
// [引数]	strPath	: 設定ファイルのパス
// [戻値]	false:書き出せない。それ以外は true
// [備考]	画面の内容に誤りがあるときは、知らせた後で true を返す
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CSetupGraphDlg::SaveCfgFile(const wxString& strPath)
{
	CHsLineChartCfgArray	cfg;
	if (!ReadControls(cfg))
	{
		return true;		// 理由は知らせた
	}
	if (!cfg.SaveFile(strPath.utf8_str(), m_data))
	{
		return false;
	}
	m_target.OnGraphCfgFile(strPath);
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupGraphDlg::SetItem
// [機能]	行の項目を入れ替える
//			下限、上限、刻みは、チャンネルの 0% と 100% を含むきりのよい値にする。「表示」は変えない
// [引数]	nRow		: 行番号
//			nChannel	: チャンネル番号。範囲外なら何もしない
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSetupGraphDlg::SetItem(int nRow, int nChannel)
{
	if (nChannel < 0 || nChannel >= m_data.GetChannels())
	{
		return;
	}
	const CHsScaleData&	channel	= m_data.GetChannel(nChannel);
	CHsLineChartCfg&	series	= m_cfg[nRow + 1];
	if (series.m_nChannel != nChannel)
	{
		series.m_nShift = 0;		// 別の地点かもしれないので、そろえない
	}
	series.m_nChannel	= nChannel;
	series.m_strTag		= channel.GetTagName();
	series.SetChannelRange(channel);
	// この行の他の欄に入力中の値は残し、項目と範囲だけを入れ替える
	m_pGrid->SetCellValue(nRow, COL_ITEM, ItemText(nChannel));
	m_pGrid->SetCellValue(nRow, COL_FROM, ToText(series.m_dFrom, series.m_nDigit));
	m_pGrid->SetCellValue(nRow, COL_TO, ToText(series.m_dTo, series.m_nDigit));
	m_pGrid->SetCellValue(nRow, COL_TICK, ToText(series.m_dTick, series.m_nDigit));
	FitGrid();
	m_pGrid->ForceRefresh();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupGraphDlg::SelectTag
// [機能]	項目の選択の画面を開き、選んだチャンネルを行に設定する
// [引数]	nRow	: 行番号。範囲外なら何もしない
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSetupGraphDlg::SelectTag(int nRow)
{
	if (nRow < 0 || nRow >= HS_CHART_SERIES)
	{
		return;
	}
	CommitEditor();
	CSelectTagDlg	dlg(this, m_data, m_cfg[nRow + 1].m_nChannel);
	if (HsUi().ShowModal(dlg) == wxID_OK)
	{
		SetItem(nRow, dlg.GetChannel());
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupGraphDlg::AskColour
// [機能]	旧版の Windows 標準の色の画面で色を選ぶ
// [引数]	dwColor	: 入力は現在の色、出力は選んだ色(0xRRGGBB)
// [戻値]	true:選んだ、false:取消
// [備考]	作った色はこの画面を閉じるまで残す
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CSetupGraphDlg::AskColour(uint32_t& dwColor)
{
	m_colours.SetColour(HsToColour(dwColor));
	m_colours.SetChooseFull(false);
	wxColourDialog	dlg(this, &m_colours);
	if (HsUi().ShowModal(dlg) != wxID_OK)
	{
		return false;
	}
	m_colours	= dlg.GetColourData();
	dwColor		= HsToRgb(m_colours.GetColour());
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupGraphDlg::SelectColor
// [機能]	行の線色を選んで設定する
// [引数]	nRow	: 行番号
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSetupGraphDlg::SelectColor(int nRow)
{
	CommitEditor();
	uint32_t	dw	= m_cfg[nRow + 1].m_dwColor;
	if (AskColour(dw))
	{
		m_cfg[nRow + 1].m_dwColor = dw;
		m_pGrid->SetColourCell(nRow, COL_COLOR, HsToColour(dw), !m_pGrid->IsReadOnly(nRow, COL_ITEM));
		m_pGrid->ForceRefresh();
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupGraphDlg::OnCellClick
// [機能]	「表示」のチェックは1回押すと切り替える(旧版)。色の欄は wxEVT_HS_GRID_COLOUR_CLICK で扱う
// [引数]	event	: 表のクリックのイベント
// [戻値]	なし
// [備考]	Shift と Ctrl を押したときは、範囲の選択なので何もしない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSetupGraphDlg::OnCellClick(wxGridEvent& event)
{
	// チェックは1回で切り替わる(旧版)。wxは、現在のセルを押したときだけ切り替える
	if (event.GetCol() == COL_DISP && !event.ShiftDown() && !event.ControlDown())
	{
		m_pGrid->SetGridCursor(event.GetRow(), COL_DISP);
	}
	event.Skip();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupGraphDlg::OnCellChanged
// [機能]	表の欄を変えた後の処理。「表示」は入力の可否、項目は範囲の初期値、数値は桁そろえ
// [引数]	event	: 表の変更のイベント
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSetupGraphDlg::OnCellChanged(wxGridEvent& event)
{
	event.Skip();
	const int	nRow	= event.GetRow();
	const int	nCol	= event.GetCol();
	const wxString	str	= m_pGrid->GetCellValue(nRow, nCol);
	if (nCol == COL_DISP)
	{
		EnableRow(nRow, str == "1");
		m_pGrid->ForceRefresh();
	}
	else if (nCol == COL_ITEM)
	{
		for (int i = 0; i < m_data.GetChannels(); ++i)
		{
			if (ItemText(i) == str)
			{
				SetItem(nRow, i);
				break;
			}
		}
	}
	else if (nCol == COL_FROM || nCol == COL_TO || nCol == COL_TICK)
	{
		m_pGrid->SetCellValue(nRow, nCol, Tidy(str, m_cfg[nRow + 1].m_nDigit));
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupGraphDlg::OnSelectButton
// [機能]	「項目の選択」ボタン。カーソルのある行の項目を選ぶ
// [引数]	event	: ボタンのイベント
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSetupGraphDlg::OnSelectButton(wxCommandEvent& WXUNUSED(event))
{
	SelectTag(m_pGrid->GetGridCursorRow());
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupGraphDlg::OnUnitChanged
// [機能]	時間軸の単位を変える。入力中の値も新しい単位にする
// [引数]	event	: 選択のイベント
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSetupGraphDlg::OnUnitChanged(wxCommandEvent& WXUNUSED(event))
{
	const int	nSel	= m_pUnit->GetSelection();
	if (nSel < 0 || nSel >= static_cast<int>(WXSIZEOF(UNITS)))
	{
		return;
	}
	CHsLineChartCfg&	cfgX	= m_cfg[HS_CHART_X];
	const int			nOld	= cfgX.m_nChannel;
	const int			nNew	= UNITS[nSel];
	CHsLineChartCfg		value	= cfgX;
	// ステップの位置を介して単位を換算する---------------------------------------------------------
	if (ReadAxisX(value))
	{
		// m_cfg は文書との比較に使うので、単位と値をそろえて書き換える
		cfgX.m_dFrom	= m_data.GetTime(nNew, m_data.GetPos(nOld, value.m_dFrom));
		cfgX.m_dTo		= m_data.GetTime(nNew, m_data.GetPos(nOld, value.m_dTo));
		cfgX.m_dTick	= m_data.GetTime(nNew, m_data.GetPos(nOld, value.m_dTick));
	}
	cfgX.m_nChannel = nNew;
	ShowAxisX();
}
