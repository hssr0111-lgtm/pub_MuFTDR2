//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	SetupExtGraphDlg.cpp
//	目的		:	詳細グラフの表示設定
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "SetupExtGraphDlg.h"

#include <algorithm>
#include <cfloat>
#include <climits>
#include <cmath>

#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/choice.h>
#include <wx/msgdlg.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>

#include "Dialogs.h"
#include "DlgGrid.h"
#include "SelectTagDlg.h"
#include "UiHost.h"
#include "WxText.h"
#include "lib/HsMeas/HsTmdFormat.h"

namespace
{
	// 設定単位の選択肢の並び
	constexpr int	UNITS[]	=
	{
		HS_TIME_MODE_PERCENT, HS_TIME_MODE_DATANUM, HS_TMD_TIME_MSEC, HS_TMD_TIME_SEC, HS_TMD_TIME_MIN,
		HS_TMD_TIME_HOUR, HS_TMD_TIME_DAY, HS_TMD_TIME_WEEK,
	};
	const char* const	UNIT_NAMES[]	= { "0:Data(%)", "1:Data(No)", "2:msec.", "3:秒", "4:分", "5:時", "6:日", "7:週" };

	const char* const	LAYER_TITLES[CSetupExtGraphDlg::LAYER_COLS]	=
		{ "位置", "高さ", "軸タイトル", "開始点", "終了点", "刻み", "小刻み数", "数値形式", "小数桁", "タイトルフォント", "数値フォント" };
	const char* const	SERIES_TITLES[CSetupExtGraphDlg::SERIES_FIELDS]	=
		{ "項目", "読取線", "軸", "スロープ", "オフセット", "線色", "線幅", "凡例" };

	const char* const	FORMAT_NAMES[]	= { "標準", "桁をそろえる", "指数" };	// HS_EXT_TICK_～ の順
	const char* const	DECIMAL_AUTO	= "自動";
	constexpr int		MAX_TICK_DECIMAL	= 15;		// 選べる小数の桁の上限

	const char* const	PAPER_NAMES[HS_EXT_PAPERS]	= { "A4 横", "A4 縦", "レター横", "レター縦" };

	constexpr int	MAX_MINOR_TICKS	= 32767;	// 小刻み数の上限
	constexpr int	MAX_LINE_WIDTH	= 1000;		// 線幅の上限

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ToText
	// [機能]	数値を表やメッセージの文字列にする(有効 10 桁)
	// [引数]	dValue	: 値
	// [戻値]	文字列
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString ToText(double dValue)
	{
		return wxString::Format("%.10g", dValue);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FontText
	// [機能]	フォントを「名前,ポイント数」の文字列にする
	// [引数]	font	: フォント
	// [戻値]	文字列
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString FontText(const CHsGraphFont& font)
	{
		return ToWx(font.strFace) + wxString::Format(",%.1f", font.nHeight / 10.0);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ParseDouble
	// [機能]	文字列を有限の実数にする。前後の空白は除く
	// [引数]	strText	: 文字列
	//			dValue	: 出力先。失敗のときは変えない
	// [戻値]	true:成功
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool ParseDouble(const wxString& strText, double& dValue)
	{
		wxString	str	= strText;
		str.Trim().Trim(false);
		double	d	= 0.0;
		if (!str.ToCDouble(&d) || !std::isfinite(d))
		{
			return false;
		}
		dValue = d;
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ParseInt
	// [機能]	文字列を範囲内の整数にする。前後の空白は除く
	// [引数]	strText	: 文字列
	//			nMin	: 下限
	//			nMax	: 上限
	//			nValue	: 出力先。失敗のときは変えない
	// [戻値]	true:成功
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool ParseInt(const wxString& strText, int nMin, int nMax, int& nValue)
	{
		wxString	str	= strText;
		str.Trim().Trim(false);
		wxLongLong_t	n	= 0;
		if (!str.ToLongLong(&n) || n < nMin || n > nMax)
		{
			return false;
		}
		nValue = static_cast<int>(n);
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	IsOneLine
	// [機能]	.grp の1行に入る文字列か(タブと改行がないか)を調べる
	// [引数]	str	: 文字列
	// [戻値]	true:入る
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool IsOneLine(const wxString& str)
	{
		return str.find_first_of("\t\r\n") == wxString::npos;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FixInc
	// [機能]	刻みの 0 は範囲全体にし、符号を範囲の向きに合わせる
	// [引数]	axis	: 軸
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void FixInc(CHsExtGraphAxis& axis)
	{
		if (axis.dInc > -DBL_EPSILON && axis.dInc < DBL_EPSILON)
		{
			axis.dInc = axis.dTo - axis.dFrom;
		}
		if ((axis.dTo < axis.dFrom && axis.dInc > 0) || (axis.dTo > axis.dFrom && axis.dInc < 0))
		{
			axis.dInc = -axis.dInc;
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	AddButton
	// [機能]	ボタンを作ってサイザーに加える
	// [引数]	pParent		: 親ウィンドウ
	//			pSizer		: 加えるサイザー
	//			nId			: ボタンの番号
	//			pszLabel	: 表示名(UTF-8)
	//			nGap		: 左の間隔(DIP)
	// [戻値]	作ったボタン
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxButton* AddButton(wxWindow* pParent, wxSizer* pSizer, int nId, const char* pszLabel, int nGap = 6)
	{
		wxButton*	pButton	= new wxButton(pParent, nId, U(pszLabel), wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
		pSizer->Add(pButton, 0, wxALIGN_CENTRE_VERTICAL | wxLEFT, pParent->FromDIP(nGap));
		return pButton;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	AddLabel
	// [機能]	文字を作ってサイザーに加える
	// [引数]	pParent		: 親ウィンドウ
	//			pSizer		: 加えるサイザー
	//			pszLabel	: 文字(UTF-8)
	//			nGap		: 左右の間隔(DIP)。0 は 4
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void AddLabel(wxWindow* pParent, wxSizer* pSizer, const char* pszLabel, int nGap = 0)
	{
		pSizer->Add(new wxStaticText(pParent, wxID_ANY, U(pszLabel)), 0, wxALIGN_CENTRE_VERTICAL | wxLEFT | wxRIGHT,
			pParent->FromDIP(nGap ? nGap : 4));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SetRows
	// [機能]	表の行数を合わせ、編集中でない状態にする
	// [引数]	grid	: 表
	//			nRows	: 行数
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void SetRows(wxGrid& grid, int nRows)
	{
		if (grid.GetNumberRows() > 0)
		{
			grid.DeleteRows(0, grid.GetNumberRows());
		}
		if (nRows > 0)
		{
			grid.AppendRows(nRows);
		}
	}
}

//---------------------------------------------------------------------------------------------------------------------
//	軸線の設定
//---------------------------------------------------------------------------------------------------------------------

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CExtAxisStyleDlg::CExtAxisStyleDlg
// [機能]	軸線の設定の画面を作る
// [引数]	pParent	: 親ウィンドウ
//			style	: 今の設定
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CExtAxisStyleDlg::CExtAxisStyleDlg(wxWindow* pParent, const CHsExtGraphStyle& style)
	: wxDialog(pParent, wxID_ANY, U("軸スタイルの設定"))
	, m_style(style)
{
	HsInitDialog(*this);
	// 入力欄(値は 1/100mm)-------------------------------------------------------------------------
	const char* const	apszLabel[FIELDS]	=
		{ "軸線幅[mm]", "大刻み幅[mm]", "大刻み長さ[mm]", "小刻み幅[mm]", "小刻み長さ[mm]" };
	const int			anValue[FIELDS]		=
		{ style.nAxisWidth, style.nMajorWidth, style.nMajorLength, style.nMinorWidth, style.nMinorLength };

	wxFlexGridSizer*	pGrid	= new wxFlexGridSizer(2, FromDIP(6), FromDIP(8));
	for (int i = 0; i < FIELDS; ++i)
	{
		m_astrShown[i]	= wxString::Format("%.1f", anValue[i] / 100.0);
		m_apField[i]	= new wxTextCtrl(this, ID_FIELD + i, m_astrShown[i], wxDefaultPosition, FromDIP(wxSize(80, -1)),
			wxTE_RIGHT);
		pGrid->Add(new wxStaticText(this, wxID_ANY, U(apszLabel[i])), 0, wxALIGN_CENTRE_VERTICAL);
		pGrid->Add(m_apField[i], 0);
	}
	// 色のボタン-----------------------------------------------------------------------------------
	pGrid->Add(new wxStaticText(this, wxID_ANY, U("軸の色")), 0, wxALIGN_CENTRE_VERTICAL);
	m_pColor = new wxButton(this, ID_COLOR, HsBlankLabel(), wxDefaultPosition, FromDIP(wxSize(80, -1)));
	m_pColor->SetBackgroundColour(wxColour((style.dwColor >> 16) & 0xFF, (style.dwColor >> 8) & 0xFF,
		style.dwColor & 0xFF));
	pGrid->Add(m_pColor, 0);

	wxButton*	pOk	= new wxButton(this, wxID_OK, "OK");
	pOk->SetDefault();
	HsFinishDialog(*this, pGrid, HsSpreadButtons({ pOk, HsNewButton(this, wxID_CANCEL, "ｷｬﾝｾﾙ") }));

	// イベント-------------------------------------------------------------------------------------
	m_pColor->Bind(wxEVT_BUTTON, [this](wxCommandEvent&)
	{
		if (HsUi().AskColour(this, m_style.dwColor))
		{
			m_pColor->SetBackgroundColour(wxColour((m_style.dwColor >> 16) & 0xFF, (m_style.dwColor >> 8) & 0xFF,
				m_style.dwColor & 0xFF));
			m_pColor->Refresh();
		}
	});
	Bind(wxEVT_BUTTON, [this](wxCommandEvent& event) { if (ReadControls()) { event.Skip(); } }, wxID_OK);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CExtAxisStyleDlg::ReadControls
// [機能]	入力欄の値を m_style に取り込む。誤りがあれば知らせて、何も変えない
// [引数]	なし
// [戻値]	true:成功
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CExtAxisStyleDlg::ReadControls()
{
	int*				apValue[FIELDS]	=
		{ &m_style.nAxisWidth, &m_style.nMajorWidth, &m_style.nMajorLength, &m_style.nMinorWidth, &m_style.nMinorLength };
	CHsExtGraphStyle	old				= m_style;
	// 入力欄ごとの取り込み-------------------------------------------------------------------------
	for (int i = 0; i < FIELDS; ++i)
	{
		const wxString	str	= m_apField[i]->GetValue();
		if (str == m_astrShown[i])
		{
			continue;		// 0.1mm より細かい元の値を保つ
		}
		double	d	= 0.0;
		if (ParseDouble(str, d))
		{
			d = wxString::Format("%.1f", d).ToDouble(&d) ? d : 0.0;		// 小数は1桁
		}
		else
		{
			d = 0.0;
		}
		// 範囲は 0.1～10.0mm
		if (!(d >= 0.1 && d <= 10.0))
		{
			m_style = old;
			m_apField[i]->SetFocus();
			HsUi().Message(this, wxString::Format(U("%d番目の欄には 0.1～10.0 を指定してください。"), i + 1),
				wxICON_EXCLAMATION);
			return false;
		}
		*apValue[i] = static_cast<int>(d * 100.0);
	}
	return true;
}

//---------------------------------------------------------------------------------------------------------------------
//	表示設定
//---------------------------------------------------------------------------------------------------------------------

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupExtGraphDlg::CSetupExtGraphDlg
// [機能]	層の表、時間軸などの操作、データの表を作り、設定を表示する
// [引数]	pParent		: 親ウィンドウ
//			data		: データ(1点以上)
//			graph		: 今の設定
//			nViewMode	: グラフの表示の種類(HS_EXT_VIEW_～)
//			nTimeMode	: 時間軸の単位
//			nStart		: 時間軸の開始位置(データ番号)
//			target		: 設定ファイルを扱う相手
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CSetupExtGraphDlg::CSetupExtGraphDlg(wxWindow* pParent, const CHsDataMF& data, const CHsExtGraph& graph, int nViewMode,
	int nTimeMode, int64_t nStart, IExtGraphCfgTarget& target)
	: wxDialog(pParent, wxID_ANY, U("拡張グラフ表示設定"), wxDefaultPosition, wxDefaultSize,
		wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX)
	, m_data(data)
	, m_target(target)
	, m_graph(graph)
	, m_nViewMode(nViewMode)
	, m_nTimeMode(nTimeMode)
	, m_nStart(std::clamp<int64_t>(nStart, 0, data.GetSteps()))
{
	// データの表に出す欄---------------------------------------------------------------------------
	for (int i = 0; i < SERIES_FIELDS; ++i)
	{
		if (i != SERIES_LINE || nViewMode == HS_EXT_VIEW_READLINE)
		{
			m_anColumn.Add(i);
		}
	}
	HsInitDialog(*this);
	m_bBuilding = true;
	CreateLayerGrid();
	wxSizer*	pMiddle	= CreateMiddle();
	wxSizer*	pExtra	= CreateExtraButtons();
	CreateSeriesGrid();
	wxButton*	pOk		= nullptr;
	wxSizer*	pBottom	= CreateBottom(pOk);

	// 配置-----------------------------------------------------------------------------------------
	const int	nGap	= FromDIP(8);
	wxBoxSizer*	pTop	= new wxBoxSizer(wxVERTICAL);
	pTop->Add(m_pLayers, 1, wxEXPAND | wxALL, nGap);
	pTop->Add(pMiddle, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, nGap);
	pTop->Add(pExtra, 0, wxALIGN_CENTRE_HORIZONTAL | wxLEFT | wxRIGHT | wxBOTTOM, nGap);
	pTop->Add(m_pSeries, 1, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, nGap);
	pTop->Add(pBottom, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, nGap);
	ShowAll();
	SetSizerAndFit(pTop);
	CentreOnParent();
	pOk->SetFocus();
	BindEvents();
	m_bBuilding = false;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupExtGraphDlg::CreateMiddle
// [機能]	中段を作る。左に時間軸と凡例フォント、右に追加と削除を2段に重ねる(旧版)
// [引数]	なし
// [戻値]	並べたサイザー
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxSizer* CSetupExtGraphDlg::CreateMiddle()
{
	wxSizer*	pRow1	= CreateTimeRow();
	wxSizer*	pRow2	= CreateLegendRow();
	wxBoxSizer*	pLeft	= new wxBoxSizer(wxVERTICAL);
	pLeft->Add(pRow1, 0, wxBOTTOM, FromDIP(4));
	pLeft->Add(pRow2, 0, wxBOTTOM, FromDIP(4));
	pLeft->Add(CreatePaperRow(), 0);
	wxSizer*	pAdd	= CreateAddButtons();
	wxBoxSizer*	pMiddle	= new wxBoxSizer(wxHORIZONTAL);
	pMiddle->Add(pLeft, 0, wxALIGN_CENTRE_VERTICAL);
	pMiddle->AddSpacer(FromDIP(12));
	pMiddle->AddStretchSpacer();
	pMiddle->Add(pAdd, 0, wxALIGN_CENTRE_VERTICAL);
	return pMiddle;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupExtGraphDlg::CreateTimeRow
// [機能]	時間軸開始位置の欄と設定単位の選択の行を作る
// [引数]	なし
// [戻値]	並べたサイザー
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxSizer* CSetupExtGraphDlg::CreateTimeRow()
{
	wxBoxSizer*	pRow1	= new wxBoxSizer(wxHORIZONTAL);
	AddLabel(this, pRow1, "時間軸開始位置");
	m_pFrom = new wxTextCtrl(this, ID_FROM, wxString(), wxDefaultPosition, ConvertDialogToPixels(wxSize(29, 12)),
		wxTE_RIGHT);
	pRow1->Add(m_pFrom, 0, wxALIGN_CENTRE_VERTICAL);
	AddLabel(this, pRow1, "設定単位", 8);
	wxArrayString	astrUnit;
	int				nUnit	= wxNOT_FOUND;
	// 設定単位の選択肢-----------------------------------------------------------------------------
	for (int i = 0; i < static_cast<int>(WXSIZEOF(UNITS)); ++i)
	{
		astrUnit.Add(U(UNIT_NAMES[i]));
		if (UNITS[i] == m_nTimeMode)
		{
			nUnit = i;
		}
	}
	m_pUnit = new wxChoice(this, ID_UNIT, wxDefaultPosition, wxDefaultSize, astrUnit);
	m_pUnit->SetSelection(nUnit);		// 選択肢にない単位は、空欄にして保つ
	pRow1->Add(m_pUnit, 0, wxALIGN_CENTRE_VERTICAL);
	return pRow1;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupExtGraphDlg::CreateLegendRow
// [機能]	凡例フォントと軸線設定のボタンの行を作る
// [引数]	なし
// [戻値]	並べたサイザー
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxSizer* CSetupExtGraphDlg::CreateLegendRow()
{
	wxBoxSizer*	pRow2	= new wxBoxSizer(wxHORIZONTAL);
	AddLabel(this, pRow2, "凡例フォント");
	m_pLegendFont = new wxButton(this, ID_LEGEND_FONT, HsBlankLabel(), wxDefaultPosition,
		wxSize(ConvertDialogToPixels(wxSize(95, 14)).x, -1));
	pRow2->Add(m_pLegendFont, 0, wxALIGN_CENTRE_VERTICAL);
	AddButton(this, pRow2, ID_AXIS_STYLE, "軸線設定", 12);
	return pRow2;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupExtGraphDlg::CreatePaperRow
// [機能]	用紙の選択の行を作る
// [引数]	なし
// [戻値]	並べたサイザー
// [備考]	選択肢は ShowPaper で入れる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxSizer* CSetupExtGraphDlg::CreatePaperRow()
{
	wxBoxSizer*	pRow	= new wxBoxSizer(wxHORIZONTAL);
	AddLabel(this, pRow, "用紙");
	m_pPaper = new wxChoice(this, ID_PAPER, wxDefaultPosition, wxSize(ConvertDialogToPixels(wxSize(95, 14)).x, -1));
	pRow->Add(m_pPaper, 0, wxALIGN_CENTRE_VERTICAL | wxRIGHT, FromDIP(8));
	m_pAlignTitles = new wxCheckBox(this, ID_ALIGN_TITLES, U("縦軸の項目名をそろえる"));
	pRow->Add(m_pAlignTitles, 0, wxALIGN_CENTRE_VERTICAL);
	return pRow;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupExtGraphDlg::ShowPaper
// [機能]	今の用紙を表示する
// [引数]	なし
// [戻値]	なし
// [備考]	どの用紙でもない大きさは、「そのまま(幅×高さ mm)」を加えて選ぶ
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSetupExtGraphDlg::ShowPaper()
{
	wxArrayString	astrPaper;
	for (const char* pszName : PAPER_NAMES)
	{
		astrPaper.Add(U(pszName));
	}
	int	nSel	= m_graph.GetPaper();
	if (nSel < 0)
	{
		int	nWidth	= 0;
		int	nHeight	= 0;
		m_graph.GetPageHm(nWidth, nHeight);
		astrPaper.Add(wxString::Format(U("そのまま（%g×%g mm）"), nWidth / 100.0, nHeight / 100.0));
		nSel = HS_EXT_PAPERS;
	}
	m_pPaper->Set(astrPaper);
	m_pPaper->SetSelection(nSel);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupExtGraphDlg::OnPaper
// [機能]	選んだ用紙にする
// [引数]	なし
// [戻値]	なし
// [備考]	「そのまま」を選んだときは変えない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSetupExtGraphDlg::OnPaper()
{
	m_graph.SetPaper(m_pPaper->GetSelection());
	ShowPaper();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupExtGraphDlg::LoadBuiltinSettings
// [機能]	「既定に戻す」のボタン。内蔵の設定を画面に取り込む
// [引数]	なし
// [戻値]	なし
// [備考]	「OK」を押すまで反映しない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSetupExtGraphDlg::LoadBuiltinSettings()
{
	CommitEditors();
	CHsExtGraph	graph		= m_graph;
	int			nTimeMode	= m_nTimeMode;
	if (!graph.LoadBuiltin(m_nViewMode, nTimeMode))
	{
		return;
	}
	TakeSettings(graph, nTimeMode);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupExtGraphDlg::CreateAddButtons
// [機能]	レイヤとデータの追加と削除のボタンを作る
// [引数]	なし
// [戻値]	並べたサイザー
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxSizer* CSetupExtGraphDlg::CreateAddButtons()
{
	wxFlexGridSizer*	pAdd	= new wxFlexGridSizer(3, FromDIP(4), FromDIP(4));
	const auto			AddRow	= [this, pAdd](const char* pszLabel, int nAdd, int nDel)
	{
		pAdd->Add(new wxStaticText(this, wxID_ANY, U(pszLabel)), 0, wxALIGN_CENTRE_VERTICAL | wxALIGN_RIGHT);
		pAdd->Add(new wxButton(this, nAdd, U("追加"), wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT));
		pAdd->Add(new wxButton(this, nDel, U("削除"), wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT));
	};
	AddRow("レイヤ", ID_ADD_LAYER, ID_DEL_LAYER);
	AddRow("データ", ID_ADD_DATA, ID_DEL_DATA);
	return pAdd;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupExtGraphDlg::CreateExtraButtons
// [機能]	フォント、項目、線色を選ぶボタンの行を作る
// [引数]	なし
// [戻値]	並べたサイザー
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxSizer* CSetupExtGraphDlg::CreateExtraButtons()
{
	// 新版で足した操作は、旧版の配置を崩さないように1行にまとめる
	wxBoxSizer*	pExtra	= new wxBoxSizer(wxHORIZONTAL);
	AddButton(this, pExtra, ID_LABEL_FONT, "タイトルフォント...", 0);
	AddButton(this, pExtra, ID_TICK_FONT, "数値フォント...");
	AddButton(this, pExtra, ID_SELECT_TAG, "項目の選択...");
	AddButton(this, pExtra, ID_SELECT_COLOR, "線色...");
	return pExtra;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupExtGraphDlg::CreateBottom
// [機能]	OK、設定読込、設定保存、取消のボタンの列を作る
// [引数]	pOk	: 出力先。作った OK ボタン
// [戻値]	並べたサイザー
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxSizer* CSetupExtGraphDlg::CreateBottom(wxButton*& pOk)
{
	pOk		= new wxButton(this, wxID_OK, "OK");
	pOk->SetDefault();
	wxBoxSizer*	pFiles	= new wxBoxSizer(wxHORIZONTAL);
	pFiles->Add(HsNewButton(this, ID_LOAD, "設定読込"), 0, wxRIGHT, FromDIP(8));
	pFiles->Add(HsNewButton(this, ID_SAVE, "設定保存"), 0, wxRIGHT, FromDIP(8));
	pFiles->Add(HsNewButton(this, ID_DEFAULT, "既定に戻す"), 0);
	wxBoxSizer*	pBottom	= new wxBoxSizer(wxHORIZONTAL);
	pBottom->Add(pOk, 0, wxALIGN_CENTRE_VERTICAL);
	pBottom->AddSpacer(FromDIP(12));
	pBottom->AddStretchSpacer();
	pBottom->Add(pFiles, 0, wxALIGN_CENTRE_VERTICAL);
	pBottom->AddStretchSpacer();
	pBottom->AddSpacer(FromDIP(12));
	pBottom->Add(HsNewButton(this, wxID_CANCEL, "ｷｬﾝｾﾙ"), 0, wxALIGN_CENTRE_VERTICAL);
	return pBottom;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupExtGraphDlg::BindEvents
// [機能]	ボタン、入力欄、表のイベントを登録する
// [引数]	なし
// [戻値]	なし
// [備考]	登録の順番は、部品の操作の受け方に関わる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSetupExtGraphDlg::BindEvents()
{
	// ボタンの処理---------------------------------------------------------------------------------
	const auto	Button	= [this](int nId, void (CSetupExtGraphDlg::*pFunc)())
	{
		Bind(wxEVT_BUTTON, [this, pFunc](wxCommandEvent&) { (this->*pFunc)(); }, nId);
	};
	Button(ID_ADD_LAYER, &CSetupExtGraphDlg::AddLayer);
	Button(ID_DEL_LAYER, &CSetupExtGraphDlg::DeleteLayer);
	Button(ID_ADD_DATA, &CSetupExtGraphDlg::AddSeries);
	Button(ID_DEL_DATA, &CSetupExtGraphDlg::DeleteSeries);
	Button(ID_LEGEND_FONT, &CSetupExtGraphDlg::SelectLegendFont);
	Button(ID_AXIS_STYLE, &CSetupExtGraphDlg::SetAxisStyle);
	Button(ID_DEFAULT, &CSetupExtGraphDlg::LoadBuiltinSettings);
	m_pPaper->Bind(wxEVT_CHOICE, [this](wxCommandEvent&) { OnPaper(); });
	m_pAlignTitles->Bind(wxEVT_CHECKBOX, [this](wxCommandEvent&) { m_graph.m_bAlignYTitles = m_pAlignTitles->IsChecked(); });
	Bind(wxEVT_BUTTON, [this](wxCommandEvent&)
	{
		SelectFont(m_pLayers->GetGridCursorRow(), LAYER_LABEL_FONT);
	}, ID_LABEL_FONT);
	Bind(wxEVT_BUTTON, [this](wxCommandEvent&)
	{
		SelectFont(m_pLayers->GetGridCursorRow(), LAYER_TICK_FONT);
	}, ID_TICK_FONT);
	Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { SelectTag(m_pSeries->GetGridCursorRow()); }, ID_SELECT_TAG);
	Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { SelectColor(m_pSeries->GetGridCursorRow()); }, ID_SELECT_COLOR);
	// 設定の読込と保存-----------------------------------------------------------------------------
	Bind(wxEVT_BUTTON, &CSetupExtGraphDlg::OnLoad, this, ID_LOAD);
	Bind(wxEVT_BUTTON, &CSetupExtGraphDlg::OnSave, this, ID_SAVE);
	Bind(wxEVT_BUTTON, [this](wxCommandEvent& event) { if (ReadControls()) { event.Skip(); } }, wxID_OK);
	// 入力欄と表の変更-----------------------------------------------------------------------------
	m_pFrom->Bind(wxEVT_TEXT, [this](wxCommandEvent&) { OnFromText(); });
	m_pUnit->Bind(wxEVT_CHOICE, [this](wxCommandEvent&) { OnUnit(); });
	m_pLayers->Bind(wxEVT_GRID_CELL_CHANGED, &CSetupExtGraphDlg::OnLayerChanged, this);
	m_pSeries->Bind(wxEVT_GRID_CELL_CHANGED, &CSetupExtGraphDlg::OnSeriesChanged, this);
	BindGridEvents();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupExtGraphDlg::BindGridEvents
// [機能]	2つの表の、行の選択とセルのクリックのイベントを登録する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSetupExtGraphDlg::BindGridEvents()
{
	// 利用者が選んだ行-----------------------------------------------------------------------------
	m_pLayers->Bind(wxEVT_GRID_SELECT_CELL, [this](wxGridEvent& event)
	{
		if (!m_bBuilding)
		{
			m_nLayerRow = event.GetRow();
		}
		event.Skip();
	});
	// フォント、色、項目の欄の操作-----------------------------------------------------------------
	m_pLayers->Bind(wxEVT_GRID_CELL_LEFT_CLICK, [this](wxGridEvent& event)
	{
		m_nLayerRow = event.GetRow();
		event.Skip();
	});
	m_pLayers->Bind(wxEVT_GRID_CELL_LEFT_DCLICK, &CSetupExtGraphDlg::OnLayerDClick, this);
	m_pSeries->Bind(wxEVT_GRID_SELECT_CELL, [this](wxGridEvent& event)
	{
		if (!m_bBuilding)
		{
			m_nSeriesRow = event.GetRow();
		}
		event.Skip();
	});
	m_pSeries->Bind(wxEVT_GRID_CELL_LEFT_CLICK, &CSetupExtGraphDlg::OnSeriesClick, this);
	// 色の欄は1回押すと選ぶ(旧版)
	m_pSeries->Bind(wxEVT_HS_GRID_COLOUR_CLICK, [this](wxGridEvent& event) { SelectColor(event.GetRow()); });
	m_pSeries->Bind(wxEVT_HS_GRID_COLOUR_PASTE, [this](wxGridEvent& event)
	{
		const wxColour	colour	= m_pSeries->GetCellBackgroundColour(event.GetRow(), event.GetCol());
		m_graph.m_aSeries[event.GetRow()].dwColor = (static_cast<uint32_t>(colour.Red()) << 16)
			| (static_cast<uint32_t>(colour.Green()) << 8) | colour.Blue();
	});
	// 旧版は項目の欄の右クリックで選択の画面を開く
	m_pSeries->Bind(wxEVT_GRID_CELL_RIGHT_CLICK, [this](wxGridEvent& event)
	{
		if (event.GetCol() == GetSeriesColumn(SERIES_ITEM))
		{
			m_pSeries->SetGridCursor(event.GetRow(), event.GetCol());
			SelectTag(event.GetRow());
		}
	});
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupExtGraphDlg::OnLoad
// [機能]	「設定読込」のボタン。選んだ .grp ファイルを読み込む
// [引数]	event	: 使わない
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSetupExtGraphDlg::OnLoad(wxCommandEvent&)
{
	const wxString	strPath	= m_target.AskExtGraphPath(this, false);
	if (!strPath.empty() && !LoadGrpFile(strPath))
	{
		Fail(U("設定を読み込めません。") + "\n" + strPath);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupExtGraphDlg::OnSave
// [機能]	「設定保存」のボタン。入力を取り込んで .grp ファイルに書く
// [引数]	event	: 使わない
// [戻値]	なし
// [備考]	入力に誤りがあれば、ファイルを選ぶ画面を開かない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSetupExtGraphDlg::OnSave(wxCommandEvent&)
{
	if (!ReadControls())
	{
		return;
	}
	const wxString	strPath	= m_target.AskExtGraphPath(this, true);
	if (!strPath.empty() && !SaveGrpFile(strPath))
	{
		Fail(U("保存できません。") + "\n" + strPath);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupExtGraphDlg::OnLayerDClick
// [機能]	層の表のダブルクリック。フォントの欄なら選択の画面を開く
// [引数]	event	: 表のイベント
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSetupExtGraphDlg::OnLayerDClick(wxGridEvent& event)
{
	if (event.GetCol() == LAYER_LABEL_FONT || event.GetCol() == LAYER_TICK_FONT)
	{
		SelectFont(event.GetRow(), event.GetCol());
	}
	else
	{
		event.Skip();
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupExtGraphDlg::OnSeriesClick
// [機能]	データの表のクリック。行を覚える
// [引数]	event	: 表のイベント
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSetupExtGraphDlg::OnSeriesClick(wxGridEvent& event)
{
	m_nSeriesRow = event.GetRow();
	event.Skip();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupExtGraphDlg::CreateLayerGrid
// [機能]	層の表を作り、列の入力の種類を設定する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSetupExtGraphDlg::CreateLayerGrid()
{
	m_pLayers = new CHsDlgGrid(this, ID_LAYER_GRID);
	m_pLayers->Make(0, LAYER_COLS);
	for (int i = 0; i < LAYER_COLS; ++i)
	{
		m_pLayers->SetColLabelValue(i, U(LAYER_TITLES[i]));
	}
	m_pLayers->SetCornerLabelValue("No.");
	// 数値の列-------------------------------------------------------------------------------------
	for (const int nCol : { LAYER_POS, LAYER_HEIGHT })
	{
		m_pLayers->SetNumberColumn(nCol, 0, 0, 100);
	}
	for (const int nCol : { LAYER_FROM, LAYER_TO, LAYER_INC })
	{
		m_pLayers->SetNumberColumn(nCol, -1, -DBL_MAX, DBL_MAX);
	}
	m_pLayers->SetNumberColumn(LAYER_MINOR, 0, 0, MAX_MINOR_TICKS);
	m_pLayers->SetTextColumn(LAYER_TITLE);
	// 数値の形式と小数桁の列は選択-----------------------------------------------------------------
	wxArrayString	astrFormat;
	for (const char* pszName : FORMAT_NAMES)
	{
		astrFormat.Add(U(pszName));
	}
	m_pLayers->SetChoiceColumn(LAYER_FORMAT, astrFormat);
	wxArrayString	astrDecimal;
	astrDecimal.Add(U(DECIMAL_AUTO));
	for (int i = 0; i <= MAX_TICK_DECIMAL; ++i)
	{
		astrDecimal.Add(wxString::Format("%d", i));
	}
	m_pLayers->SetChoiceColumn(LAYER_DECIMAL, astrDecimal);
	m_pLayers->SetRowLabelSize(HsFitWidth(m_pLayers, "X軸", FromDIP(30), FromDIP(8)));
	m_pLayers->SetMinSize(ConvertDialogToPixels(wxSize(356, 98)));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupExtGraphDlg::CreateSeriesGrid
// [機能]	データの表を作り、欄ごとの入力の種類を設定する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSetupExtGraphDlg::CreateSeriesGrid()
{
	m_pSeries = new CHsDlgGrid(this, ID_SERIES_GRID);
	m_pSeries->Make(0, static_cast<int>(m_anColumn.size()));
	m_pSeries->SetCornerLabelValue("No.");
	// 項目の選択肢---------------------------------------------------------------------------------
	wxArrayString	astrItem;
	for (int i = 0; i < m_data.GetChannels(); ++i)
	{
		astrItem.Add(ItemText(i));
	}
	// 列の設定-------------------------------------------------------------------------------------
	for (size_t i = 0; i < m_anColumn.size(); ++i)
	{
		const int	nCol	= static_cast<int>(i);
		m_pSeries->SetColLabelValue(nCol, U(SERIES_TITLES[m_anColumn[i]]));
		switch (m_anColumn[i])
		{
		case SERIES_ITEM:		m_pSeries->SetChoiceColumn(nCol, astrItem);							break;
		case SERIES_LINE:		m_pSeries->SetNumberColumn(nCol, 0, -1, INT_MAX);					break;
		case SERIES_SLOPE:
		case SERIES_OFFSET:		m_pSeries->SetNumberColumn(nCol, -1, -DBL_MAX, DBL_MAX);			break;
		case SERIES_COLOR:		m_pSeries->SetColourColumn(nCol);									break;
		case SERIES_WIDTH:		m_pSeries->SetNumberColumn(nCol, 0, 1, MAX_LINE_WIDTH);				break;
		default:																					break;
		}
	}
	m_pSeries->SetTextColumn(GetSeriesColumn(SERIES_COMMENT));
	m_pSeries->SetRowLabelSize(FromDIP(30));
	m_pSeries->SetMinSize(ConvertDialogToPixels(wxSize(356, 96)));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupExtGraphDlg::ShowAll
// [機能]	開始位置、凡例フォント、2つの表を表示し直す
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSetupExtGraphDlg::ShowAll()
{
	ShowFrom();
	ShowLegendFont();
	ShowPaper();
	m_pAlignTitles->SetValue(m_graph.m_bAlignYTitles);
	ShowLayers();
	ShowSeries();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupExtGraphDlg::LayerText
// [機能]	層の表のセルに表示する文字列を作る
// [引数]	graph	: 設定
//			nRow	: 行。0 は X軸、1 以降は層
//			nCol	: 列(LAYER_～)
// [戻値]	文字列
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxString CSetupExtGraphDlg::LayerText(const CHsExtGraph& graph, int nRow, int nCol) const
{
	const bool				bX		= nRow == 0;
	const CHsExtGraphLayer&	layer	= graph.m_aLayer[bX ? 0 : nRow - 1];
	const CHsExtGraphAxis&	axis	= bX ? graph.m_axisX : layer.axisY;
	switch (nCol)
	{
	case LAYER_POS:			return ToText(bX ? layer.dLeft : layer.dTop);
	case LAYER_HEIGHT:		return ToText(bX ? layer.dWidth : layer.dHeight);
	case LAYER_TITLE:		return ToWx(axis.strLabel);
	case LAYER_FROM:		return ToText(axis.dFrom);
	case LAYER_TO:			return ToText(axis.dTo);
	case LAYER_INC:			return ToText(axis.dInc);
	case LAYER_MINOR:		return wxString::Format("%d", axis.nMinorTicks);
	case LAYER_FORMAT:
		return U(FORMAT_NAMES[std::clamp(axis.nTickFormat, HS_EXT_TICK_STANDARD, HS_EXT_TICK_EXPONENT)]);
	case LAYER_DECIMAL:		return axis.nDecPlace < 0 ? U(DECIMAL_AUTO) : wxString::Format("%d", axis.nDecPlace);
	case LAYER_LABEL_FONT:	return FontText(axis.fontLabel);
	default:				return FontText(axis.fontTick);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupExtGraphDlg::ItemText
// [機能]	チャンネルの「番号:データ名(タグ名)」を作る
// [引数]	nChannel	: チャンネル番号
// [戻値]	文字列。範囲外は空
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxString CSetupExtGraphDlg::ItemText(int nChannel) const
{
	if (nChannel < 0 || nChannel >= m_data.GetChannels())
	{
		return wxString();
	}
	const CHsScaleData&	channel	= m_data.GetChannel(nChannel);
	return wxString::Format("%d:", nChannel + 1) + ToWx(channel.GetDataName()) + "(" + ToWx(channel.GetTagName()) + ")";
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupExtGraphDlg::SeriesText
// [機能]	データの表のセルに表示する文字列を作る
// [引数]	graph	: 設定
//			nRow	: 行
//			nField	: 欄(SERIES_～)
// [戻値]	文字列。色の欄は空
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxString CSetupExtGraphDlg::SeriesText(const CHsExtGraph& graph, int nRow, int nField) const
{
	const CHsExtGraphSeries&	series	= graph.m_aSeries[nRow];
	switch (nField)
	{
	case SERIES_ITEM:		return ItemText(m_data.Tag2Index(series.strTag));
	case SERIES_LINE:		return wxString::Format("%d", series.nReadLine);
	case SERIES_LAYER:
		return series.nLayer >= 0 && series.nLayer < graph.m_aLayer.GetSize()
			? wxString::Format("%d", series.nLayer + 1) : wxString();
	case SERIES_SLOPE:		return ToText(series.dSlope);
	case SERIES_OFFSET:		return ToText(series.dOffset);
	case SERIES_WIDTH:		return wxString::Format("%d", series.nLineWidth);
	case SERIES_COMMENT:	return ToWx(series.strComment);
	default:				return wxString();
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupExtGraphDlg::ShowLayers
// [機能]	層の表を m_graph の内容で作り直し、選んでいた行に戻す
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSetupExtGraphDlg::ShowLayers()
{
	const bool	bBuilding	= m_bBuilding;
	m_bBuilding = true;
	const int	nCol	= std::max(0, m_pLayers->GetGridCursorCol());
	const int	nRows	= static_cast<int>(m_graph.m_aLayer.GetSize()) + 1;
	wxGridUpdateLocker	lock(m_pLayers);
	SetRows(*m_pLayers, nRows);
	// 行ごとの表示。フォントの欄は直接入力できない-------------------------------------------------
	for (int nRow = 0; nRow < nRows; ++nRow)
	{
		m_pLayers->SetRowLabelValue(nRow, nRow == 0 ? U("X軸") : wxString::Format("%d", nRow));
		for (int i = 0; i < LAYER_COLS; ++i)
		{
			m_pLayers->SetCellValue(nRow, i, LayerText(m_graph, nRow, i));
			if (i == LAYER_LABEL_FONT || i == LAYER_TICK_FONT)
			{
				m_pLayers->SetReadOnly(nRow, i);
			}
		}
	}
	// 列幅と選択位置-------------------------------------------------------------------------------
	m_pLayers->FitColumns();
	const int	nTitle	= GetTextExtent(wxString('0', 20)).x;
	if (m_pLayers->GetColSize(LAYER_TITLE) < nTitle)
	{
		m_pLayers->SetColSize(LAYER_TITLE, nTitle);
	}
	if (m_nLayerRow >= nRows)
	{
		m_nLayerRow = nRows - 1;
	}
	m_pLayers->SetGridCursor(std::max(0, m_nLayerRow), nCol);
	m_bBuilding = bBuilding;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupExtGraphDlg::ShowSeries
// [機能]	データの表を m_graph の内容で作り直し、選んでいた行に戻す
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSetupExtGraphDlg::ShowSeries()
{
	const bool	bBuilding	= m_bBuilding;
	m_bBuilding = true;
	const int	nCol	= std::max(0, m_pSeries->GetGridCursorCol());
	const int	nRows	= static_cast<int>(m_graph.m_aSeries.GetSize());
	const int	nLayers	= static_cast<int>(m_graph.m_aLayer.GetSize());
	wxGridUpdateLocker	lock(m_pSeries);
	SetRows(*m_pSeries, nRows);
	// 層の番号の選択肢-----------------------------------------------------------------------------
	wxArrayString	astrLayer;
	for (int i = 1; i <= nLayers; ++i)
	{
		astrLayer.Add(wxString::Format("%d", i));
	}
	m_pSeries->SetChoiceColumn(GetSeriesColumn(SERIES_LAYER), astrLayer);
	// 行ごとの表示---------------------------------------------------------------------------------
	for (int nRow = 0; nRow < nRows; ++nRow)
	{
		m_pSeries->SetRowLabelValue(nRow, wxString::Format("%d", nRow + 1));
		for (size_t i = 0; i < m_anColumn.size(); ++i)
		{
			const int	nColumn	= static_cast<int>(i);
			const int	nField	= m_anColumn[i];
			if (nField == SERIES_COLOR)
			{
				const uint32_t	dw	= m_graph.m_aSeries[nRow].dwColor;
				m_pSeries->SetColourCell(nRow, nColumn, wxColour((dw >> 16) & 0xFF, (dw >> 8) & 0xFF, dw & 0xFF));
			}
			else
			{
				m_pSeries->SetCellValue(nRow, nColumn, SeriesText(m_graph, nRow, nField));
			}
		}
	}
	// 列幅と選択位置-------------------------------------------------------------------------------
	m_pSeries->FitColumns();
	const int	nComment	= GetTextExtent(wxString('0', 20)).x;
	if (m_pSeries->GetColSize(GetSeriesColumn(SERIES_COMMENT)) < nComment)
	{
		m_pSeries->SetColSize(GetSeriesColumn(SERIES_COMMENT), nComment);
	}
	if (m_nSeriesRow >= nRows)
	{
		m_nSeriesRow = nRows - 1;
	}
	if (nRows > 0)
	{
		m_pSeries->SetGridCursor(std::max(0, m_nSeriesRow), nCol);
	}
	m_bBuilding = bBuilding;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupExtGraphDlg::ShowLegendFont
// [機能]	凡例フォントのボタンに、今のフォントを表示する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSetupExtGraphDlg::ShowLegendFont()
{
	m_pLegendFont->SetLabel("[" + ToWx(m_graph.m_fontLegend.strFace) + "] - "
		+ wxString::Format("%g pt", m_graph.m_fontLegend.nHeight / 10.0));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupExtGraphDlg::MaxFrom
// [機能]	時間軸開始位置の上限を、今の単位で求める
// [引数]	なし
// [戻値]	上限
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
double CSetupExtGraphDlg::MaxFrom() const
{
	if (m_nTimeMode == HS_TIME_MODE_PERCENT)
	{
		return 100.0;
	}
	if (m_nTimeMode == HS_TIME_MODE_DATANUM)
	{
		return static_cast<double>(m_data.GetSteps());
	}
	return m_data.GetTime(m_nTimeMode, m_data.GetSteps());
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupExtGraphDlg::ShowFrom
// [機能]	時間軸開始位置を今の単位で表示し、表示した内容を覚える
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSetupExtGraphDlg::ShowFrom()
{
	// 小数の桁は、単位1あたりのデータ数に合わせる
	int	nDigit	= 0;
	if (m_nTimeMode != HS_TIME_MODE_DATANUM)
	{
		const int64_t	nPerUnit	= m_data.GetPos(m_nTimeMode, 1.0) - m_data.GetPos(m_nTimeMode, 0.0);
		if (nPerUnit > 0)
		{
			nDigit = std::clamp(static_cast<int>(std::log10(nPerUnit * 10.0 - 1.0)), 0, 10);
		}
	}
	// 文字列にする---------------------------------------------------------------------------------
	const double	dFrom	= m_nTimeMode == HS_TIME_MODE_DATANUM ? static_cast<double>(m_nStart)
		: m_data.GetTime(m_nTimeMode, m_nStart);
	m_strShownFrom	= wxString::Format("%.*f", nDigit, dFrom);
	m_nShownStart	= m_nStart;
	m_pFrom->ChangeValue(m_strShownFrom);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupExtGraphDlg::OnFromText
// [機能]	開始位置の欄の入力をデータ番号にする。受け付けない入力の間は変えない
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSetupExtGraphDlg::OnFromText()
{
	const wxString	str		= m_pFrom->GetValue();
	double			dFrom	= 0.0;
	// 表示したままの文字列なら、表示したときの位置に戻す
	if (str == m_strShownFrom)
	{
		m_nStart = m_nShownStart;
	}
	else if (ParseDouble(str, dFrom) && dFrom >= 0.0 && dFrom <= MaxFrom())
	{
		m_nStart = m_data.GetPos(m_nTimeMode, dFrom);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupExtGraphDlg::OnUnit
// [機能]	設定単位を替えて、開始位置を表示し直す
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSetupExtGraphDlg::OnUnit()
{
	const int	nSel	= m_pUnit->GetSelection();
	if (nSel >= 0 && nSel < static_cast<int>(WXSIZEOF(UNITS)))
	{
		m_nTimeMode = UNITS[nSel];
		ShowFrom();
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupExtGraphDlg::ApplyLayerCell
// [機能]	層の表の1つのセルを graph に取り込む
// [引数]	nRow		: 行。0 は X軸
//			nCol		: 列(LAYER_～)
//			str			: セルの文字列
//			graph		: 取り込み先
//			strError	: 誤りのとき、入力の条件の出力先
// [戻値]	true:成功、false:受け付けない入力
// [備考]	文字列が表示したままなら何もしない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CSetupExtGraphDlg::ApplyLayerCell(int nRow, int nCol, const wxString& str, CHsExtGraph& graph,
	wxString& strError) const
{
	if (str == LayerText(m_graph, nRow, nCol))
	{
		return true;
	}
	const bool			bX		= nRow == 0;
	CHsExtGraphLayer&	layer	= graph.m_aLayer[bX ? 0 : nRow - 1];
	CHsExtGraphAxis&	axis	= bX ? graph.m_axisX : layer.axisY;
	int					n		= 0;
	double				d		= 0.0;
	// 列ごとの取り込み-----------------------------------------------------------------------------
	switch (nCol)
	{
	// 位置と高さ(層の行は上端と高さ)
	case LAYER_POS:
	case LAYER_HEIGHT:
		if (!ParseInt(str, 0, 100, n))
		{
			strError = U("0～100 の整数");
			return false;
		}
		if (!bX)
		{
			(nCol == LAYER_POS ? layer.dTop : layer.dHeight) = n;
			break;
		}
		for (int64_t i = 0; i < graph.m_aLayer.GetSize(); ++i)		// X軸の行は全層の左端と幅
		{
			(nCol == LAYER_POS ? graph.m_aLayer[i].dLeft : graph.m_aLayer[i].dWidth) = n;
		}
		break;
	// 軸タイトル
	case LAYER_TITLE:
		if (!IsOneLine(str))
		{
			strError = U("タブと改行のない文字列");
			return false;
		}
		axis.strLabel = str.utf8_str().data();
		break;
	// 軸の範囲と刻み
	case LAYER_FROM:
	case LAYER_TO:
	case LAYER_INC:
		if (!ParseDouble(str, d))
		{
			strError = U("数値");
			return false;
		}
		(nCol == LAYER_FROM ? axis.dFrom : nCol == LAYER_TO ? axis.dTo : axis.dInc) = d;
		break;
	// 小刻み数
	case LAYER_MINOR:
		if (!ParseInt(str, 0, MAX_MINOR_TICKS, n))
		{
			strError = U("0～32767 の整数");
			return false;
		}
		axis.nMinorTicks = n;
		break;
	// 数値の形式
	case LAYER_FORMAT:
		while (n <= HS_EXT_TICK_EXPONENT && str != U(FORMAT_NAMES[n]))
		{
			++n;
		}
		if (n > HS_EXT_TICK_EXPONENT)
		{
			strError = U("「標準」「桁をそろえる」「指数」のどれか");
			return false;
		}
		axis.nTickFormat = n;
		break;
	// 小数の桁
	case LAYER_DECIMAL:
		if (str == U(DECIMAL_AUTO))
		{
			axis.nDecPlace = -1;
			break;
		}
		if (!ParseInt(str, 0, MAX_TICK_DECIMAL, n))
		{
			strError = U("「自動」か 0～15 の整数");
			return false;
		}
		axis.nDecPlace = n;
		break;
	default:
		break;
	}
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupExtGraphDlg::ApplySeriesCell
// [機能]	データの表の1つのセルを graph に取り込む
// [引数]	nRow		: 行
//			nField		: 欄(SERIES_～)
//			str			: セルの文字列
//			graph		: 取り込み先
//			strError	: 誤りのとき、入力の条件の出力先
// [戻値]	true:成功、false:受け付けない入力
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CSetupExtGraphDlg::ApplySeriesCell(int nRow, int nField, const wxString& str, CHsExtGraph& graph,
	wxString& strError) const
{
	// 項目と色は、選んだときに反映している
	if (nField == SERIES_ITEM || nField == SERIES_COLOR || str == SeriesText(m_graph, nRow, nField))
	{
		return true;
	}
	CHsExtGraphSeries&	series	= graph.m_aSeries[nRow];
	const int			nLayers	= static_cast<int>(graph.m_aLayer.GetSize());
	// 欄ごとの取り込み-----------------------------------------------------------------------------
	switch (nField)
	{
	// 読み取り線の番号。-1 も受け付ける
	case SERIES_LINE:
		if (!ParseInt(str, -1, INT_MAX, series.nReadLine))
		{
			strError = U("-1 以上の整数");
			return false;
		}
		break;
	// 軸(層の番号)。空欄は層なし(-1)
	case SERIES_LAYER:
	{
		int	n	= 0;
		if (!str.empty() && !ParseInt(str, 1, nLayers, n))
		{
			strError = wxString::Format(U("1～%d の層の番号"), nLayers);
			return false;
		}
		series.nLayer = n - 1;
		break;
	}
	// スロープとオフセット
	case SERIES_SLOPE:
	case SERIES_OFFSET:
		if (!ParseDouble(str, nField == SERIES_SLOPE ? series.dSlope : series.dOffset))
		{
			strError = U("数値");
			return false;
		}
		break;
	// 線幅
	case SERIES_WIDTH:
		if (!ParseInt(str, 1, MAX_LINE_WIDTH, series.nLineWidth))
		{
			strError = U("1～1000 の整数");
			return false;
		}
		break;
	// 凡例の文字列
	case SERIES_COMMENT:
		if (!IsOneLine(str))
		{
			strError = U("タブと改行のない文字列");
			return false;
		}
		series.strComment = str.utf8_str().data();
		break;
	default:
		break;
	}
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupExtGraphDlg::OnSeriesChanged
// [機能]	項目の欄の文字から、系列のタグを決める
// [引数]	event	: セルの変更のイベント
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSetupExtGraphDlg::OnSeriesChanged(wxGridEvent& event)
{
	event.Skip();
	const int	nRow	= event.GetRow();
	if (event.GetCol() != GetSeriesColumn(SERIES_ITEM) || nRow < 0 || nRow >= m_graph.m_aSeries.GetSize())
	{
		return;
	}
	const wxString	str	= m_pSeries->GetCellValue(nRow, event.GetCol());
	for (int i = 0; i < m_data.GetChannels(); ++i)
	{
		if (ItemText(i) == str)
		{
			m_graph.m_aSeries[nRow].strTag = m_data.GetChannel(i).GetTagName();
			break;
		}
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupExtGraphDlg::ReadLayerRow
// [機能]	層の表の1行を graph に取り込み、変わっていれば刻みを合わせる
// [引数]	nRow		: 行。0 は X軸
//			graph		: 取り込み先
//			nCol		: 誤りのとき、その列の出力先
//			strError	: 誤りのとき、入力の条件の出力先
// [戻値]	true:成功
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CSetupExtGraphDlg::ReadLayerRow(int nRow, CHsExtGraph& graph, int& nCol, wxString& strError) const
{
	bool	bChanged	= false;
	for (nCol = 0; nCol < LAYER_COLS; ++nCol)
	{
		const wxString	str	= m_pLayers->GetCellValue(nRow, nCol);
		if (str == LayerText(m_graph, nRow, nCol))
		{
			continue;
		}
		if (!ApplyLayerCell(nRow, nCol, str, graph, strError))
		{
			return false;
		}
		bChanged = true;
	}
	if (bChanged)
	{
		FixInc(nRow == 0 ? graph.m_axisX : graph.m_aLayer[nRow - 1].axisY);
	}
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupExtGraphDlg::CommitEditors
// [機能]	2つの表の編集中の値を確定する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSetupExtGraphDlg::CommitEditors()
{
	for (wxGrid* pGrid : { m_pLayers, m_pSeries })
	{
		if (pGrid->IsCellEditControlEnabled())
		{
			pGrid->DisableCellEditControl();		// 編集中の値を確定する
		}
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupExtGraphDlg::Fail
// [機能]	警告を出して false を返す
// [引数]	strMessage	: メッセージ
// [戻値]	常に false
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CSetupExtGraphDlg::Fail(const wxString& strMessage)
{
	HsUi().Message(this, strMessage, wxICON_EXCLAMATION);
	return false;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupExtGraphDlg::ReadControls
// [機能]	開始位置の欄と2つの表を m_graph に取り込む
// [引数]	なし
// [戻値]	true:成功、false:誤りがあり、知らせて何も変えていない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CSetupExtGraphDlg::ReadControls()
{
	CommitEditors();
	// 開始位置の確認-------------------------------------------------------------------------------
	const wxString	strFrom	= m_pFrom->GetValue();
	double			dFrom	= 0.0;
	if (strFrom != m_strShownFrom && !(ParseDouble(strFrom, dFrom) && dFrom >= 0.0 && dFrom <= MaxFrom()))
	{
		m_pFrom->SetFocus();
		return Fail(wxString::Format(U("時間軸開始位置には 0～%s を指定してください。"), ToText(MaxFrom())));
	}
	CHsExtGraph	graph	= m_graph;
	wxString	strError;
	// 層の表---------------------------------------------------------------------------------------
	for (int nRow = 0; nRow < m_pLayers->GetNumberRows(); ++nRow)
	{
		int	nCol	= 0;
		if (!ReadLayerRow(nRow, graph, nCol, strError))
		{
			m_pLayers->GoToCell(nRow, nCol);
			m_pLayers->SetFocus();
			const wxString	strTitle	= U(LAYER_TITLES[nCol]);
			return Fail(nRow == 0
				? wxString::Format(U("層の表のX軸の行の「%s」には %s を指定してください。"), strTitle, strError)
				: wxString::Format(U("層の表の%d行目の「%s」には %s を指定してください。"), nRow, strTitle, strError));
		}
	}
	// データの表-----------------------------------------------------------------------------------
	for (int nRow = 0; nRow < m_pSeries->GetNumberRows(); ++nRow)
	{
		for (size_t i = 0; i < m_anColumn.size(); ++i)
		{
			const int	nCol	= static_cast<int>(i);
			if (!ApplySeriesCell(nRow, m_anColumn[i], m_pSeries->GetCellValue(nRow, nCol), graph, strError))
			{
				m_pSeries->GoToCell(nRow, nCol);
				m_pSeries->SetFocus();
				return Fail(wxString::Format(U("データの表の%d行目の「%s」には %s を指定してください。"), nRow + 1,
					U(SERIES_TITLES[m_anColumn[i]]), strError));
			}
		}
	}
	m_graph = graph;
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupExtGraphDlg::OnLayerChanged
// [機能]	層の行を変えると、すぐに刻みを合わせて表示する(旧版と同じ)
// [引数]	event	: セルの変更のイベント
// [戻値]	なし
// [備考]	誤りのある行は「OK」で知らせる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSetupExtGraphDlg::OnLayerChanged(wxGridEvent& event)
{
	const int	nRow	= event.GetRow();
	CHsExtGraph	graph	= m_graph;
	wxString	strError;
	int			nCol	= 0;
	if (nRow >= 0 && ReadLayerRow(nRow, graph, nCol, strError))
	{
		m_graph = graph;
		for (int i = 0; i < LAYER_COLS; ++i)
		{
			m_pLayers->SetCellValue(nRow, i, LayerText(m_graph, nRow, i));
		}
		m_pLayers->ForceRefresh();
	}
	event.Skip();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupExtGraphDlg::SelectFont
// [機能]	軸のタイトルか数値のフォントを選ぶ
// [引数]	nRow	: 行。0 は X軸
//			nCol	: LAYER_LABEL_FONT か LAYER_TICK_FONT
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSetupExtGraphDlg::SelectFont(int nRow, int nCol)
{
	CommitEditors();
	if (nRow < 0 || nRow >= m_pLayers->GetNumberRows())
	{
		return;
	}
	CHsExtGraphAxis&	axis	= nRow == 0 ? m_graph.m_axisX : m_graph.m_aLayer[nRow - 1].axisY;
	CHsGraphFont		font	= nCol == LAYER_LABEL_FONT ? axis.fontLabel : axis.fontTick;
	if (HsUi().AskFont(this, font, false))
	{
		(nCol == LAYER_LABEL_FONT ? axis.fontLabel : axis.fontTick) = font;
		m_pLayers->SetCellValue(nRow, nCol, FontText(font));		// 他の欄の入力は残す
		m_pLayers->ForceRefresh();
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupExtGraphDlg::SelectLegendFont
// [機能]	凡例フォントを選ぶ
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSetupExtGraphDlg::SelectLegendFont()
{
	if (HsUi().AskFont(this, m_graph.m_fontLegend, true))
	{
		ShowLegendFont();
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupExtGraphDlg::SelectTag
// [機能]	チャンネルを選ぶ画面で、系列の項目を替える
// [引数]	nRow	: データの表の行
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSetupExtGraphDlg::SelectTag(int nRow)
{
	CommitEditors();
	if (nRow < 0 || nRow >= m_graph.m_aSeries.GetSize())
	{
		return;
	}
	CSelectTagDlg	dlg(this, m_data, m_data.Tag2Index(m_graph.m_aSeries[nRow].strTag));
	if (HsUi().ShowModal(dlg) != wxID_OK || dlg.GetChannel() < 0 || dlg.GetChannel() >= m_data.GetChannels())
	{
		return;
	}
	m_graph.m_aSeries[nRow].strTag = m_data.GetChannel(dlg.GetChannel()).GetTagName();
	m_pSeries->SetCellValue(nRow, GetSeriesColumn(SERIES_ITEM), ItemText(dlg.GetChannel()));
	m_pSeries->ForceRefresh();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupExtGraphDlg::SelectColor
// [機能]	系列の線の色を選ぶ
// [引数]	nRow	: データの表の行
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSetupExtGraphDlg::SelectColor(int nRow)
{
	CommitEditors();
	if (nRow < 0 || nRow >= m_graph.m_aSeries.GetSize())
	{
		return;
	}
	uint32_t	dw	= m_graph.m_aSeries[nRow].dwColor;
	if (HsUi().AskColour(this, dw))
	{
		m_graph.m_aSeries[nRow].dwColor = dw;
		m_pSeries->SetColourCell(nRow, GetSeriesColumn(SERIES_COLOR),
			wxColour((dw >> 16) & 0xFF, (dw >> 8) & 0xFF, dw & 0xFF));
		m_pSeries->ForceRefresh();
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupExtGraphDlg::SetAxisStyle
// [機能]	軸線の設定の画面を開き、OK なら反映する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSetupExtGraphDlg::SetAxisStyle()
{
	CommitEditors();
	CExtAxisStyleDlg	dlg(this, m_graph.m_style);
	if (HsUi().ShowModal(dlg) == wxID_OK)
	{
		m_graph.m_style = dlg.GetStyle();
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupExtGraphDlg::AddLayer
// [機能]	選んでいる層を複写して次に入れる
// [引数]	なし
// [戻値]	なし
// [備考]	X軸の行か、選んでいなければ、末尾の層を複写して末尾に入れる。データの表の層の番号はずらさない(旧版と同じ)
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSetupExtGraphDlg::AddLayer()
{
	if (!ReadControls() || m_graph.m_aLayer.GetSize() >= HS_EXT_MAX_LAYERS)
	{
		return;
	}
	const int64_t		nSel	= m_nLayerRow - 1;
	CHsExtGraphLayer	layer	= m_graph.m_aLayer[nSel >= 0 ? nSel : m_graph.m_aLayer.GetUpperBound()];
	layer.axisY.strLabel = "Title";
	if (nSel >= 0)
	{
		m_graph.m_aLayer.InsertAt(nSel + 1, layer);
	}
	else
	{
		m_graph.m_aLayer.Add(layer);
	}
	ShowLayers();
	ShowSeries();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupExtGraphDlg::DeleteLayer
// [機能]	選んでいる層を削除する。X軸の行と、最後の1層は削除しない
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSetupExtGraphDlg::DeleteLayer()
{
	if (m_nLayerRow <= 0 || m_graph.m_aLayer.GetSize() < 2 || !ReadControls())
	{
		return;
	}
	m_graph.m_aLayer.RemoveAt(m_nLayerRow - 1);
	ShowLayers();
	ShowSeries();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupExtGraphDlg::AddSeries
// [機能]	選んでいる行の次に系列を入れる。選んでいなければ末尾
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSetupExtGraphDlg::AddSeries()
{
	if (!ReadControls() || m_graph.m_aSeries.GetSize() >= HS_EXT_MAX_SERIES)
	{
		return;
	}
	const CHsExtGraphSeries	series;
	if (m_nSeriesRow >= 0 && m_nSeriesRow < m_graph.m_aSeries.GetSize())
	{
		m_graph.m_aSeries.InsertAt(m_nSeriesRow + 1, series);
	}
	else
	{
		m_graph.m_aSeries.Add(series);
	}
	ShowSeries();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupExtGraphDlg::DeleteSeries
// [機能]	選んでいる系列を削除する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSetupExtGraphDlg::DeleteSeries()
{
	if (m_nSeriesRow < 0 || m_nSeriesRow >= m_graph.m_aSeries.GetSize() || !ReadControls())
	{
		return;
	}
	m_graph.m_aSeries.RemoveAt(m_nSeriesRow);
	ShowSeries();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupExtGraphDlg::LoadGrpFile
// [機能]	設定ファイル(.grp)の内容を画面に取り込む
// [引数]	strPath	: ファイル名
// [戻値]	true:成功、false:読めない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CSetupExtGraphDlg::LoadGrpFile(const wxString& strPath)
{
	CommitEditors();
	CHsExtGraph	graph	= m_graph;
	int			nMode	= m_nTimeMode;
	if (!graph.LoadFile(strPath.utf8_str(), m_nViewMode, nMode))
	{
		return false;
	}
	TakeSettings(graph, nMode);
	m_target.OnExtGraphFile(strPath, true);
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupExtGraphDlg::TakeSettings
// [機能]	読み込んだ設定を画面に取り込む
// [引数]	graph	: 読み込んだ設定
//			nMode	: 読み込んだ X軸の単位
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSetupExtGraphDlg::TakeSettings(const CHsExtGraph& graph, int nMode)
{
	m_graph = graph;
	// 単位が変わったときの開始位置と選択-----------------------------------------------------------
	if (nMode != m_nTimeMode)
	{
		// 旧版と同じく、開始位置の数値はそのままで、新しい単位の値にする
		double	dFrom	= 0.0;
		if (!ParseDouble(m_pFrom->GetValue(), dFrom))
		{
			dFrom = 0.0;
		}
		m_nTimeMode	= nMode;
		m_nStart	= m_data.GetPos(nMode, std::clamp(dFrom, 0.0, MaxFrom()));
		int	nUnit	= wxNOT_FOUND;
		for (int i = 0; i < static_cast<int>(WXSIZEOF(UNITS)); ++i)
		{
			if (UNITS[i] == nMode)
			{
				nUnit = i;
			}
		}
		m_pUnit->SetSelection(nUnit);
	}
	ShowAll();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSetupExtGraphDlg::SaveGrpFile
// [機能]	画面の内容を設定ファイル(.grp)に保存する
// [引数]	strPath	: ファイル名
// [戻値]	false:書けない。true:保存したか、入力の誤りを知らせた
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CSetupExtGraphDlg::SaveGrpFile(const wxString& strPath)
{
	if (!ReadControls())
	{
		return true;		// 理由は知らせた
	}
	if (!m_graph.SaveFile(strPath.utf8_str(), m_nTimeMode, true))
	{
		return false;
	}
	m_target.OnExtGraphFile(strPath, false);
	return true;
}
