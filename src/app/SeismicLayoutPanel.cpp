//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	SeismicLayoutPanel.cpp
//	目的		:	グラフ表示設定の「地震」タブ
//	作成		:	2027/01/01	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "SeismicLayoutPanel.h"

#include <algorithm>
#include <cmath>

#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/choice.h>
#include <wx/colordlg.h>
#include <wx/filename.h>
#include <wx/listctrl.h>
#include <wx/sizer.h>
#include <wx/statbox.h>
#include <wx/stattext.h>

#include "Dialogs.h"
#include "GraphRenderer.h"
#include "Progress.h"
#include "UiHost.h"
#include "WxText.h"
#include "doc/MuFTDRDoc.h"
#include "lib/base/HsFile.h"

namespace
{
	// 項目の名前。並びは EHsLayoutItem の順
	const char* const	ITEM_NAMES[]	=
	{
		"記録 上下", "記録 南北", "記録 東西", "加速度 上下", "加速度 南北", "加速度 東西",
		"速度 上下", "速度 南北", "速度 東西", "変位 上下", "変位 南北", "変位 東西", "合成加速度", "震度",
	};
	static_assert(sizeof(ITEM_NAMES) / sizeof(ITEM_NAMES[0]) == HS_LAYOUT_ITEMS);

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	地点の一覧の列
	//-----------------------------------------------------------------------------------------------------------------
	enum
	{
		COL_CODE, COL_SITE, COL_DIST, COL_ACC, COL_VEL, COL_DISP, COL_INT, COLUMNS,
	};
	const char* const	COLUMN_NAMES[]	=
		{ "地点", "地点名", "距離 km", "最大加速度 gal", "最大速度 cm/s", "最大変位 cm", "震度" };
	constexpr int		COLUMN_WIDTH[]	= { 110, 160, 60, 104, 96, 88, 40 };

	// 一覧の数値の列の値。ないものは NaN
	double Number(const HsLayoutPoint& point, int nColumn)
	{
		switch (nColumn)
		{
		case COL_DIST:	return point.bDist ? point.dDistKm : std::nan("");
		case COL_ACC:	return point.dMaxAcc;
		case COL_VEL:	return point.dMaxVel;
		case COL_DISP:	return point.dMaxDisp;
		default:		return point.dIntensity;
		}
	}

	// CSV の1欄。区切りや引用符があれば引用符で囲む
	wxString Quote(const wxString& str)
	{
		if (str.find_first_of(",\"\r\n") == wxString::npos)
		{
			return str;
		}
		wxString	strQuoted	= str;
		strQuoted.Replace("\"", "\"\"");
		return "\"" + strQuoted + "\"";
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSeismicLayoutPanel::CSeismicLayoutPanel
// [機能]	一覧と指定の部品を作り、文書の指定を表示する
// [引数]	pParent	: 親ウィンドウ
//			doc		: 対象の文書
// [戻値]	なし
// [備考]	項目と震源の有無は、地点をまとめるだけで分かるので、最大値は Load まで求めない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CSeismicLayoutPanel::CSeismicLayoutPanel(wxWindow* pParent, CMuFTDRDoc& doc)
	: wxPanel(pParent)
	, m_doc(doc)
{
	bool	abHas[HS_LAYOUT_ITEMS]	= {};
	if (m_doc.FindSeismicPoints())
	{
		HsGetLayoutItems(m_doc.GetSeismicPoints(), abHas);
		m_bEvent = HsHasLayoutEvent(m_doc.GetSeismicPoints());
	}

	wxBoxSizer*	pTop	= new wxBoxSizer(wxHORIZONTAL);
	pTop->Add(CreateListSide(), 1, wxEXPAND | wxALL, FromDIP(6));
	pTop->Add(CreateOptionSide(abHas), 0, wxEXPAND | wxTOP | wxRIGHT | wxBOTTOM, FromDIP(6));
	SetSizer(pTop);
	m_nPage = m_doc.GetSeismicOption().nPage;
	UpdateControls();

	// イベント=====================================================================================
	Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { SetAllChecks(true); }, ID_LAYOUT_ALL);
	Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { SetAllChecks(false); }, ID_LAYOUT_NONE);
	Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { SaveCsv(); }, ID_LAYOUT_CSV);
	Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { MoveTo(m_nPage - 1); }, ID_LAYOUT_PREV);
	Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { MoveTo(m_nPage + 1); }, ID_LAYOUT_NEXT);
	const auto	Changed	= [this](wxCommandEvent&)
	{
		UpdateControls();
		UpdatePage();
	};
	Bind(wxEVT_CHECKBOX, Changed);
	Bind(wxEVT_CHOICE, Changed);
	Bind(wxEVT_TEXT, [this](wxCommandEvent&) { UpdatePage(); });
	Bind(wxEVT_BUTTON, [this](wxCommandEvent& event) { AskItemColour(event.GetId() - ID_LAYOUT_COLOUR); },
		ID_LAYOUT_COLOUR, ID_LAYOUT_COLOUR + HS_LAYOUT_ITEMS - 1);
	m_pList->Bind(wxEVT_LIST_COL_CLICK, &CSeismicLayoutPanel::OnColumn, this);
	m_pList->Bind(wxEVT_LIST_ITEM_ACTIVATED, &CSeismicLayoutPanel::OnActivate, this);
	m_pList->Bind(wxEVT_LIST_ITEM_CHECKED, &CSeismicLayoutPanel::OnCheck, this);
	m_pList->Bind(wxEVT_LIST_ITEM_UNCHECKED, &CSeismicLayoutPanel::OnCheck, this);
	m_pList->Bind(wxEVT_KEY_DOWN, &CSeismicLayoutPanel::OnKeyDown, this);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSeismicLayoutPanel::CreateListSide
// [機能]	地点の一覧と、その下のボタンを作る
// [引数]	なし
// [戻値]	作ったサイザー
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxSizer* CSeismicLayoutPanel::CreateListSide()
{
	m_pList = new wxListCtrl(this, ID_LAYOUT_LIST, wxDefaultPosition, wxDefaultSize, wxLC_REPORT | wxBORDER_THEME);
	m_pList->EnableCheckBoxes();
	int	nWidth	= 0;
	for (int i = 0; i < COLUMNS; ++i)
	{
		m_pList->AppendColumn(U(COLUMN_NAMES[i]), i <= COL_SITE ? wxLIST_FORMAT_LEFT : wxLIST_FORMAT_RIGHT,
			HsFitWidth(m_pList, COLUMN_NAMES[i], FromDIP(COLUMN_WIDTH[i]), FromDIP(12)));
		nWidth += m_pList->GetColumnWidth(i);
	}
	m_pList->SetMinSize(wxSize(nWidth + FromDIP(24), FromDIP(240)));		// 縦のスクロールバーと縁の分を足す

	wxBoxSizer*	pButtons	= new wxBoxSizer(wxHORIZONTAL);
	pButtons->Add(HsNewButton(this, ID_LAYOUT_ALL, "全部"), 0);
	pButtons->Add(HsNewButton(this, ID_LAYOUT_NONE, "解除"), 0, wxLEFT, FromDIP(6));
	pButtons->AddStretchSpacer();
	pButtons->Add(new wxButton(this, ID_LAYOUT_CSV, U("CSVに保存...")), 0);

	wxBoxSizer*	pSide	= new wxBoxSizer(wxVERTICAL);
	pSide->Add(m_pList, 1, wxEXPAND);
	pSide->Add(pButtons, 0, wxEXPAND | wxTOP, FromDIP(6));
	return pSide;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSeismicLayoutPanel::CreateOptionSide
// [機能]	項目の表、並べ方などの指定、ページの移動を作り、文書の指定を表示する
// [引数]	abHas	: データにある項目
// [戻値]	作ったサイザー
// [備考]	選んだ項目がデータになければ、ある最初の項目を選んだ表示にする
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxSizer* CSeismicLayoutPanel::CreateOptionSide(const bool (&abHas)[HS_LAYOUT_ITEMS])
{
	const HsSeismicLayoutOption&	option	= m_doc.GetSeismicOption();
	// 項目の表-------------------------------------------------------------------------------------
	wxFlexGridSizer*	pItems	= new wxFlexGridSizer(4, FromDIP(1), FromDIP(8));
	pItems->Add(new wxStaticText(this, wxID_ANY, U("項目")));
	pItems->Add(new wxStaticText(this, wxID_ANY, U("高さの比")));
	pItems->Add(new wxStaticText(this, wxID_ANY, U("線色")));
	pItems->AddSpacer(0);
	bool	bAny	= false;
	for (int n = 0; n < HS_LAYOUT_ITEMS; ++n)
	{
		bAny = bAny || (abHas[n] && option.abItem[n]);
	}
	for (int n = 0; n < HS_LAYOUT_ITEMS; ++n)
	{
		if (!abHas[n])
		{
			continue;
		}
		m_apItem[n] = new wxCheckBox(this, ID_LAYOUT_ITEM + n, U(ITEM_NAMES[n]));
		m_abInitial[n] = option.abItem[n] || !bAny;
		bAny = bAny || m_abInitial[n];
		m_apItem[n]->SetValue(m_abInitial[n]);
		// 項目の数だけ作るので、作るのが遅い選択欄(wxChoice)は使わない
		m_apHeight[n] = new CHsNumberText(this, ID_LAYOUT_HEIGHT + n, 0, HsDlu(this, 16));
		m_apHeight[n]->SetRange(0, HS_LAYOUT_WEIGHT_MAX);
		m_apHeight[n]->SetNumber(std::clamp(option.anHeight[n], 1, HS_LAYOUT_WEIGHT_MAX));
		pItems->Add(m_apItem[n], 0, wxALIGN_CENTRE_VERTICAL);
		pItems->Add(m_apHeight[n], 0, wxALIGN_CENTRE_VERTICAL);
		m_apColourMode[n] = new wxCheckBox(this, ID_LAYOUT_COLOUR_MODE + n, U("指定"));
		m_apColourMode[n]->SetValue(option.abColor[n]);
		pItems->Add(m_apColourMode[n], 0, wxALIGN_CENTRE_VERTICAL);
		m_apColour[n] = new wxButton(this, ID_LAYOUT_COLOUR + n, HsBlankLabel(), wxDefaultPosition, wxDefaultSize,
			wxBU_EXACTFIT);
		m_apColour[n]->SetMinSize(HsDlu(this, 14, 11));
		m_apColour[n]->SetMaxSize(HsDlu(this, 14, 11));
		m_apColour[n]->SetBackgroundColour(HsToColour(option.adwColor[n]));
		pItems->Add(m_apColour[n], 0, wxALIGN_CENTRE_VERTICAL | wxRESERVE_SPACE_EVEN_IF_HIDDEN);
	}
	// 並べ方などの指定-----------------------------------------------------------------------------
	wxFlexGridSizer*	pGrid	= new wxFlexGridSizer(2, FromDIP(4), FromDIP(8));
	const auto			Label	= [this, pGrid](const char* pszText)
	{
		pGrid->Add(new wxStaticText(this, wxID_ANY, U(pszText)), 0, wxALIGN_CENTRE_VERTICAL);
	};
	const auto	Choice	= [this, pGrid, &Label](const char* pszLabel, int nId, const wxArrayString& astr, int nSelect)
	{
		Label(pszLabel);
		wxChoice*	pChoice	= new wxChoice(this, nId, wxDefaultPosition, wxDefaultSize, astr);
		pChoice->SetSelection(nSelect);
		pGrid->Add(pChoice, 0, wxEXPAND);
		return pChoice;
	};
	wxArrayString	astr;
	astr.Add(U("地点を順に並べ、続きを次の列へ"));
	astr.Add(U("項目ごとに列を分ける"));
	astr.Add(U("項目ごとに全地点をまとめる"));
	m_pArrange = Choice("並べ方", ID_LAYOUT_ARRANGE, astr, static_cast<int>(option.eArrange));
	astr.Clear();
	astr.Add(U("距離の近い順"));
	astr.Add(U("震度の大きい順"));
	astr.Add(U("最大加速度の大きい順"));
	m_pOrder = Choice("順", ID_LAYOUT_ORDER, astr, static_cast<int>(option.eOrder));
	astr.Clear();
	astr.Add(U("全地点で同じ目盛り"));
	astr.Add(U("地点ごとに自動"));
	m_pScale = Choice("縦軸", ID_LAYOUT_SCALE, astr, static_cast<int>(option.eScale));
	astr.Clear();
	astr.Add(U("記録時刻どおり"));
	astr.Add(U("P波の到着にそろえる"));
	m_pTime = Choice("時間軸", ID_LAYOUT_TIME, astr, static_cast<int>(option.eTime));
	astr.Clear();
	for (int i = 1; i <= HS_LAYOUT_COLUMNS; ++i)
	{
		astr.Add(wxString::Format("%d", i));
	}
	m_pColumns = Choice("列数", ID_LAYOUT_COLUMNS, astr, std::clamp(option.nColumns, 1, HS_LAYOUT_COLUMNS) - 1);
	const auto	Number	= [this, pGrid, &Label](const char* pszLabel, int nId, int nMin, int nMax, int nValue)
	{
		Label(pszLabel);
		CHsNumberText*	pEdit	= new CHsNumberText(this, nId, 0, HsDlu(this, 30));
		pEdit->SetRange(nMin, nMax);
		pEdit->SetNumber(nValue);
		pGrid->Add(pEdit);
		return pEdit;
	};
	m_pRows = Number("1列の地点数", ID_LAYOUT_ROWS, 1, HS_LAYOUT_ROWS_MAX, option.nRows);
	m_pProportional = new wxCheckBox(this, ID_LAYOUT_PROPORTIONAL, U("距離に比例した位置"));
	m_pProportional->SetValue(option.bProportional);
	m_pTravel = new wxCheckBox(this, ID_LAYOUT_TRAVEL, U("P波・S波の線"));
	m_pTravel->SetValue(option.bTravel);
	// 下限は入力の途中の値を認めるので、範囲の下限は 0 にして、読むときに収める
	Label("波の高さ [%]");
	m_pWave = new CHsNumberText(this, ID_LAYOUT_WAVE, 0, HsDlu(this, 30));
	m_pWave->SetRange(0, HS_LAYOUT_WAVE_MAX);
	m_pWave->SetNumber(option.nWaveHeight);
	pGrid->Add(m_pWave);
	// ページ---------------------------------------------------------------------------------------
	wxBoxSizer*	pMove	= new wxBoxSizer(wxHORIZONTAL);
	m_pPrev = new wxButton(this, ID_LAYOUT_PREV, U("◀ 前"), wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
	m_pPage = new wxStaticText(this, wxID_ANY, wxString(), wxDefaultPosition, wxDefaultSize,
		wxALIGN_CENTRE_HORIZONTAL | wxST_NO_AUTORESIZE);
	m_pNext = new wxButton(this, ID_LAYOUT_NEXT, U("次 ▶"), wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
	pMove->Add(m_pPrev, 0, wxALIGN_CENTRE_VERTICAL);
	pMove->Add(m_pPage, 1, wxALIGN_CENTRE_VERTICAL);
	pMove->Add(m_pNext, 0, wxALIGN_CENTRE_VERTICAL);
	// ページの文は、地点数を減らした旨を足すと2行になる
	m_pPage->SetMinSize(wxSize(-1, m_pPage->GetCharHeight() * 2));

	wxBoxSizer*	pSide	= new wxBoxSizer(wxVERTICAL);
	pSide->Add(pItems, 0);
	pSide->AddSpacer(FromDIP(8));
	pSide->Add(pGrid, 0, wxEXPAND);
	pSide->Add(m_pProportional, 0, wxTOP, FromDIP(6));
	pSide->Add(m_pTravel, 0, wxTOP, FromDIP(6));
	pSide->AddStretchSpacer();
	pSide->Add(pMove, 0, wxEXPAND | wxTOP, FromDIP(8));
	return pSide;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSeismicLayoutPanel::Load
// [機能]	地点の最大値を求め、一覧を作る
// [引数]	なし
// [戻値]	true:一覧がある
// [備考]	中止や失敗では、次に表示するときにやり直す
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CSeismicLayoutPanel::Load()
{
	if (m_bLoaded)
	{
		return true;
	}
	EHsAnalResult	eResult	= EHsAnalResult::Ok;
	{
		CProgressBox	progress(wxGetTopLevelParent(this), U("地震の地点"), U("地点の最大値を計算中"),
			&CUiHost::OnAnalProgress);
		eResult = m_doc.LoadSeismicPoints(&progress);
	}
	if (eResult != EHsAnalResult::Ok)
	{
		if (eResult == EHsAnalResult::NoMemory)
		{
			HsUi().Message(this, U("メモリが足りません。"), wxICON_EXCLAMATION);
		}
		return false;
	}
	const CHsLayoutPointArray&	aPoint	= m_doc.GetSeismicPoints();
	const CHsStringArray&		astrHidden	= m_doc.GetSeismicOption().astrHidden;
	if (!m_abShow.SetSize(aPoint.GetSize()) || !m_anRow.SetSize(aPoint.GetSize()))
	{
		HsUi().Message(this, U("メモリが足りません。"), wxICON_EXCLAMATION);
		return false;
	}
	for (int i = 0; i < static_cast<int>(aPoint.GetSize()); ++i)
	{
		m_abShow[i]	= astrHidden.Find(aPoint[i].strCode) < 0;
		m_anRow[i]	= i;
	}
	m_bLoaded = true;
	SortPoints();
	FillList();
	UpdatePage();
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSeismicLayoutPanel::CellText
// [機能]	一覧の欄の文字を作る
// [引数]	nPoint	: 地点の番号
//			nColumn	: 列
// [戻値]	文字。値がなければ空
// [備考]	CSV にも同じ文字を書く
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxString CSeismicLayoutPanel::CellText(int nPoint, int nColumn) const
{
	const HsLayoutPoint&	point	= m_doc.GetSeismicPoints()[nPoint];
	if (nColumn == COL_CODE)
	{
		return ToWx(point.strCode);
	}
	if (nColumn == COL_SITE)
	{
		return ToWx(point.strSite);
	}
	const double	d	= Number(point, nColumn);
	if (std::isnan(d))
	{
		return wxString();
	}
	const int	nDigit	= nColumn == COL_VEL || nColumn == COL_DISP ? 2 : 1;
	return wxString::Format("%.*f", nDigit, d);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSeismicLayoutPanel::SortPoints
// [機能]	選んだ列で、一覧の行の順を作る
// [引数]	なし
// [戻値]	なし
// [備考]	値のない地点は、向きによらず後ろ。同じ値は地点の順
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSeismicLayoutPanel::SortPoints()
{
	const CHsLayoutPointArray&	aPoint	= m_doc.GetSeismicPoints();
	const int					nColumn	= m_nSort;
	const bool					bAsc	= m_bAscending;
	std::sort(m_anRow.GetData(), m_anRow.GetData() + m_anRow.GetSize(), [&aPoint, nColumn, bAsc](int a, int b)
	{
		int	n	= 0;
		if (nColumn <= COL_SITE)
		{
			n = nColumn == COL_CODE ? aPoint[a].strCode.CompareNoCase(aPoint[b].strCode)
				: aPoint[a].strSite.Compare(aPoint[b].strSite);
		}
		else
		{
			const double	va	= Number(aPoint[a], nColumn);
			const double	vb	= Number(aPoint[b], nColumn);
			if (std::isnan(va) != std::isnan(vb))
			{
				return std::isnan(vb);
			}
			n = va < vb ? -1 : va > vb ? 1 : 0;
		}
		return n != 0 ? (bAsc ? n < 0 : n > 0) : a < b;
	});
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSeismicLayoutPanel::FillList
// [機能]	今の順で一覧を作り直す
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSeismicLayoutPanel::FillList()
{
	m_bFilling = true;
	m_pList->Freeze();
	m_pList->DeleteAllItems();
	for (long nRow = 0; nRow < static_cast<long>(m_anRow.GetSize()); ++nRow)
	{
		const int	nPoint	= m_anRow[nRow];
		m_pList->InsertItem(nRow, CellText(nPoint, COL_CODE));
		for (int i = 1; i < COLUMNS; ++i)
		{
			m_pList->SetItem(nRow, i, CellText(nPoint, i));
		}
		m_pList->CheckItem(nRow, m_abShow[nPoint] != 0);
	}
	m_pList->Thaw();
	m_bFilling = false;
}

// 一覧の行の地点の番号。範囲外は -1
int CSeismicLayoutPanel::GetRowPoint(long nRow) const
{
	return nRow >= 0 && nRow < static_cast<long>(m_anRow.GetSize()) ? m_anRow[nRow] : -1;
}

wxString CSeismicLayoutPanel::GetPageText() const
{
	return m_pPage->GetLabel();
}

// 見出しを押したら、その列で並べ替える。同じ列は向きを変える
void CSeismicLayoutPanel::OnColumn(wxListEvent& event)
{
	const int	nColumn	= event.GetColumn();
	if (nColumn < 0 || nColumn >= COLUMNS || !m_bLoaded)
	{
		return;
	}
	m_bAscending	= nColumn != m_nSort || !m_bAscending;
	m_nSort			= nColumn;
	SortPoints();
	FillList();
}

// 行のダブルクリックか Enter で、その地点のあるページへ移る
void CSeismicLayoutPanel::OnActivate(wxListEvent& event)
{
	const int			nPoint	= GetRowPoint(event.GetIndex());
	HsSeismicLayoutInfo	info;
	if (nPoint < 0 || !Preview(GetOption(), info))
	{
		return;
	}
	const int	nPage	= info.PageOf(nPoint);
	if (nPage >= 0)
	{
		MoveTo(nPage);
	}
}

void CSeismicLayoutPanel::OnCheck(wxListEvent& event)
{
	const int	nPoint	= GetRowPoint(event.GetIndex());
	if (!m_bFilling && nPoint >= 0)
	{
		m_abShow[nPoint] = m_pList->IsItemChecked(event.GetIndex());
		UpdatePage();
	}
}

// Space で、選んだ行のチェックを切り替える。最初の行の状態の逆にそろえる
void CSeismicLayoutPanel::OnKeyDown(wxKeyEvent& event)
{
	long	nRow	= m_pList->GetNextItem(-1, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED);
	if (event.GetKeyCode() != WXK_SPACE || event.HasAnyModifiers() || nRow < 0)
	{
		event.Skip();
		return;
	}
	const bool	bCheck	= !m_pList->IsItemChecked(nRow);
	m_bFilling = true;
	for (; nRow >= 0; nRow = m_pList->GetNextItem(nRow, wxLIST_NEXT_ALL, wxLIST_STATE_SELECTED))
	{
		m_pList->CheckItem(nRow, bCheck);
		m_abShow[m_anRow[nRow]] = bCheck;
	}
	m_bFilling = false;
	UpdatePage();
}

void CSeismicLayoutPanel::SetAllChecks(bool bCheck)
{
	m_bFilling = true;
	for (long nRow = 0; nRow < m_pList->GetItemCount(); ++nRow)
	{
		m_pList->CheckItem(nRow, bCheck);
		m_abShow[m_anRow[nRow]] = bCheck;
	}
	m_bFilling = false;
	UpdatePage();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSeismicLayoutPanel::UpdateControls
// [機能]	使えない組み合わせの指定を無効にする
// [引数]	なし
// [戻値]	なし
// [備考]	距離に比例した位置では、高さの比は使わず、項目ごとに全地点をまとめる並べ方は選べない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSeismicLayoutPanel::UpdateControls()
{
	const bool	bProp	= m_pProportional->GetValue();
	for (int n = 0; n < HS_LAYOUT_ITEMS; ++n)
	{
		if (m_apHeight[n])
		{
			m_apHeight[n]->Enable(!bProp && m_apItem[n]->GetValue());
			m_apColourMode[n]->Enable(m_apItem[n]->GetValue());
			m_apColour[n]->Show(m_apColourMode[n]->GetValue());		// 自動の色は、ここでは分からない
			m_apColour[n]->Enable(m_apItem[n]->GetValue());
		}
	}
	constexpr int	BLOCK	= static_cast<int>(EHsLayoutArrange::Block);
	if (bProp && m_bBlock)
	{
		const bool	bSelected	= m_pArrange->GetSelection() == BLOCK;
		m_pArrange->Delete(BLOCK);
		if (bSelected)
		{
			m_pArrange->SetSelection(static_cast<int>(EHsLayoutArrange::Flow));
		}
		m_bBlock = false;
	}
	else if (!bProp && !m_bBlock)
	{
		m_pArrange->Append(U("項目ごとに全地点をまとめる"));
		m_bBlock = true;
	}
	m_pWave->Enable(bProp);
	m_pTravel->Enable(m_bEvent);
	m_pTime->Enable(m_bEvent);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSeismicLayoutPanel::GetOption
// [機能]	画面の内容を配置の指定にする
// [引数]	なし
// [戻値]	指定
// [備考]	項目のチェックを変えていなければ、覚えている指定のままにする(データにない項目への切り替えを残さない)
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
HsSeismicLayoutOption CSeismicLayoutPanel::GetOption() const
{
	HsSeismicLayoutOption	option	= m_doc.GetSeismicOption();
	bool					bChanged	= false;
	for (int n = 0; n < HS_LAYOUT_ITEMS; ++n)
	{
		if (m_apItem[n])
		{
			bChanged			= bChanged || m_apItem[n]->GetValue() != m_abInitial[n];
			option.anHeight[n]	= std::clamp(m_apHeight[n]->GetInt(), 1, HS_LAYOUT_WEIGHT_MAX);
			option.abColor[n]	= m_apColourMode[n]->GetValue();
			option.adwColor[n]	= HsToRgb(m_apColour[n]->GetBackgroundColour());
		}
	}
	for (int n = 0; n < HS_LAYOUT_ITEMS && bChanged; ++n)
	{
		option.abItem[n] = m_apItem[n] && m_apItem[n]->GetValue();
	}
	option.eArrange			= static_cast<EHsLayoutArrange>(m_pArrange->GetSelection());
	option.eOrder			= static_cast<EHsLayoutOrder>(m_pOrder->GetSelection());
	option.eScale			= static_cast<EHsLayoutScale>(m_pScale->GetSelection());
	option.eTime			= static_cast<EHsLayoutTime>(m_pTime->GetSelection());
	option.nColumns			= m_pColumns->GetSelection() + 1;
	option.nRows			= std::clamp(m_pRows->GetInt(), 1, HS_LAYOUT_ROWS_MAX);
	option.bProportional	= m_pProportional->GetValue();
	option.nWaveHeight		= std::clamp(m_pWave->GetInt(), HS_LAYOUT_WAVE_MIN, HS_LAYOUT_WAVE_MAX);
	option.bTravel			= m_pTravel->GetValue();
	option.nPage			= m_nPage;
	if (m_bLoaded)
	{
		const CHsLayoutPointArray&	aPoint	= m_doc.GetSeismicPoints();
		option.astrHidden.RemoveAll();
		for (int i = 0; i < static_cast<int>(aPoint.GetSize()); ++i)
		{
			if (!m_abShow[i])
			{
				option.astrHidden.Add(aPoint[i].strCode);
			}
		}
	}
	return option;
}

bool CSeismicLayoutPanel::Preview(const HsSeismicLayoutOption& option, HsSeismicLayoutInfo& info) const
{
	HsSeismicLayoutResult	result;
	if (!m_bLoaded || !HsBuildSeismicLayout(m_doc.GetData(), m_doc.GetSeismicPoints(), option,
		m_doc.GetCfg(GRAPH_SINGLE), result))
	{
		return false;
	}
	info = result.info;
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSeismicLayoutPanel::UpdatePage
// [機能]	今の指定のページ数を表示し、前後のボタンの有効と無効を切り替える
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSeismicLayoutPanel::UpdatePage()
{
	const HsSeismicLayoutOption	option	= GetOption();
	HsSeismicLayoutInfo			info;
	const bool					bOk		= Preview(option, info);
	wxString					str;
	if (bOk)
	{
		m_nPage = info.nPage;
		str = wxString::Format(U("ページ %d / %d"), info.nPages > 0 ? info.nPage + 1 : 0, info.nPages);
		if (info.nPoints > 0 && info.nRows < option.nRows)
		{
			str += "\n" + wxString::Format(U("（1列の地点数は %d に減らした）"), info.nRows);
		}
	}
	m_pPage->SetLabel(str);
	m_pPrev->Enable(bOk && info.nPage > 0);
	m_pNext->Enable(bOk && info.nPage + 1 < info.nPages);
	Layout();
}

// 項目の線の色を、色の選択の画面で選ぶ
void CSeismicLayoutPanel::AskItemColour(int nItem)
{
	m_colours.SetColour(m_apColour[nItem]->GetBackgroundColour());
	m_colours.SetChooseFull(false);
	wxColourDialog	dlg(wxGetTopLevelParent(this), &m_colours);
	if (HsUi().ShowModal(dlg) == wxID_OK)
	{
		m_colours = dlg.GetColourData();
		m_apColour[nItem]->SetBackgroundColour(m_colours.GetColour());
		m_apColour[nItem]->Refresh();
	}
}

void CSeismicLayoutPanel::MoveTo(int nPage)
{
	m_nPage = std::max(nPage, 0);
	SendApply();
}

void CSeismicLayoutPanel::SendApply()
{
	wxCommandEvent	event(wxEVT_BUTTON, ID_LAYOUT_APPLY);
	event.SetEventObject(this);
	ProcessWindowEvent(event);
}

void CSeismicLayoutPanel::OnApplied()
{
	m_nPage = m_doc.GetSeismicInfo().nPage;
	UpdatePage();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSeismicLayoutPanel::SaveCsv
// [機能]	今の一覧の並びで、全部の地点を CSV(UTF-8 BOM、CRLF)に保存する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSeismicLayoutPanel::SaveCsv()
{
	if (!m_bLoaded)
	{
		return;
	}
	const wxFileName	data(ToWx(m_doc.GetPath()));
	const wxString		strPath	= HsAskFile(wxGetTopLevelParent(this), "地点の一覧の保存",
		"CSVファイル(*.csv)|*.csv|All Files(*.*)|*.*", data.GetPath(), true, "csv", data.GetName() + U("_地点.csv"));
	if (strPath.empty())
	{
		return;
	}
	wxString	str;
	for (long nRow = -1; nRow < static_cast<long>(m_anRow.GetSize()); ++nRow)
	{
		for (int i = 0; i < COLUMNS; ++i)
		{
			str += i > 0 ? "," : "";
			str += Quote(nRow < 0 ? U(COLUMN_NAMES[i]) : CellText(m_anRow[nRow], i));
		}
		str += "\r\n";
	}
	const wxScopedCharBuffer	utf8	= str.utf8_str();
	const int64_t				nLength	= static_cast<int64_t>(utf8.length());
	CHsSafeFile					file;
	if (!file.Open(strPath.utf8_str()) || file.File().Write("\xEF\xBB\xBF", 3) != 3
		|| file.File().Write(utf8.data(), nLength) != nLength || file.Commit() != EHsCommitResult::Ok)
	{
		HsUi().Message(this, U("保存できません。") + "\n" + strPath, wxICON_EXCLAMATION);
	}
}
