//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	SelectTagDlg.cpp
//	目的		:	表示するチャンネルを選ぶ
//	作成		:	2026/12/22	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "SelectTagDlg.h"

#include <algorithm>

#include <wx/button.h>
#include <wx/choice.h>
#include <wx/sizer.h>
#include <wx/spinctrl.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>

#include "AppSettings.h"
#include "Dialogs.h"
#include "DlgGrid.h"
#include "WxText.h"

namespace
{
	constexpr int	MAX_COLUMNS	= 20;	// 列数の上限
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSelectTagDlg::CSelectTagDlg
// [機能]	チャンネルの表と操作の部品を作り、指定のチャンネルを選んで最大化する
// [引数]	pParent		: 親ウィンドウ
//			data		: データ
//			nChannel	: 最初に選ぶチャンネル。範囲外は先頭
//			bMulti		: true:複数のチャンネルを選べる
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CSelectTagDlg::CSelectTagDlg(wxWindow* pParent, const CHsDataMF& data, int nChannel, bool bMulti)
	: wxDialog(pParent, wxID_ANY, U("データ選択"), wxDefaultPosition, wxDefaultSize,
		wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX)
	, m_data(data)
	, m_bMulti(bMulti)
{
	HsInitDialog(*this);
	// 親をたどって、設定を読む---------------------------------------------------------------------
	for (wxWindow* p = pParent; p && !m_pSettings; p = p->GetParent())
	{
		if (IAppSettingsOwner* pOwner = dynamic_cast<IAppSettingsOwner*>(p))
		{
			m_pSettings	= &pOwner->GetSettings();
			m_nMode		= m_pSettings->m_nSelectTagMode;
			m_nColumns	= m_pSettings->m_nSelectTagColumns;
		}
	}
	m_nMode		= std::clamp(m_nMode, 0, 3);
	m_nColumns	= std::clamp(m_nColumns, 1, MAX_COLUMNS);

	// チャンネルの表と、下の操作の列---------------------------------------------------------------
	CreateGrid();
	wxButton*	pFind	= nullptr;
	wxSizer*	pRow	= CreateButtonRow(pFind);

	// 配置-----------------------------------------------------------------------------------------
	wxBoxSizer*	pTop	= new wxBoxSizer(wxVERTICAL);
	pTop->Add(m_pGrid, 1, wxEXPAND | wxALL, FromDIP(10));
	pTop->Add(pRow, 0, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, FromDIP(10));
	BuildGrid();
	SetSizerAndFit(pTop);
	CentreOnParent();
	Maximize();

	// 指定がなければ先頭
	Select(nChannel >= 0 && nChannel < m_data.GetChannels() ? nChannel : 0);
	m_pGrid->SetFocus();

	// イベント-------------------------------------------------------------------------------------
	BindEvents(*pFind);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSelectTagDlg::CreateGrid
// [機能]	チャンネルの表を作る
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSelectTagDlg::CreateGrid()
{
	m_pGrid = new CHsDlgGrid(this, ID_GRID);
	m_pGrid->Make(0, 1);
	m_pGrid->EnableEditing(false);
	m_pGrid->DisableOverlaySelection();
	m_pGrid->SetMinSize(ConvertDialogToPixels(wxSize(395, 203)));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSelectTagDlg::CreateButtonRow
// [機能]	表の下の、OK、検索、項目名表示、列数、取消の列を作る
// [引数]	pFind	: 出力先。作った「検索」ボタン
// [戻値]	並べたサイザー
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxSizer* CSelectTagDlg::CreateButtonRow(wxButton*& pFind)
{
	wxBoxSizer*	pRow	= new wxBoxSizer(wxHORIZONTAL);
	const auto	Add		= [this, pRow](wxWindow* pWindow, int nGap)
	{
		pRow->Add(pWindow, 0, wxALIGN_CENTRE_VERTICAL | wxLEFT, FromDIP(nGap));
	};
	const auto	Label	= [this, &Add](const char* pszText, int nGap)
	{
		Add(new wxStaticText(this, wxID_ANY, U(pszText)), nGap);
	};
	wxButton*	pOk		= new wxButton(this, wxID_OK, "OK");
	pOk->SetDefault();
	Add(pOk, 0);
	m_pFind = new wxTextCtrl(this, ID_FIND_TEXT, wxString(), wxDefaultPosition,
		ConvertDialogToPixels(wxSize(63, 14)));
	Add(m_pFind, 8);
	pFind	= new wxButton(this, ID_FIND, U("検索"), wxDefaultPosition, wxDefaultSize, wxBU_EXACTFIT);
	Add(pFind, 4);
	Label("項目名表示", 12);
	wxArrayString	astrMode;
	for (const char* psz : { "データ名のみ", "データ名(タグ名)", "タグ名のみ", "タグ名(データ名)" })
	{
		astrMode.Add(U(psz));
	}
	m_pMode = new wxChoice(this, ID_ITEM_MODE, wxDefaultPosition, wxDefaultSize, astrMode);
	m_pMode->SetSelection(m_nMode);
	Add(m_pMode, 4);
	Label("列数", 12);
	m_pColumns = new wxSpinCtrl(this, ID_COLUMNS, wxString(), wxDefaultPosition,
		ConvertDialogToPixels(wxSize(42, 14)), wxSP_ARROW_KEYS | wxALIGN_RIGHT, 1, MAX_COLUMNS, m_nColumns);
#ifdef __WXGTK__
	m_pColumns->SetMinSize(wxSize(m_pColumns->GetSizeFromTextSize(m_pColumns->GetTextExtent("000").x).x, -1));		// 増減のボタンが横に並ぶ
#endif
	Add(m_pColumns, 4);
	pRow->AddSpacer(FromDIP(12));
	pRow->AddStretchSpacer();
	Add(HsNewButton(this, wxID_CANCEL, "ｷｬﾝｾﾙ"), 0);
	return pRow;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSelectTagDlg::BindEvents
// [機能]	選択、表、ボタンのイベントを登録する
// [引数]	find	: 「検索」ボタン
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSelectTagDlg::BindEvents(wxButton& find)
{
	m_pMode->Bind(wxEVT_CHOICE, [this](wxCommandEvent&)
	{
		const int	nSel	= ChannelAt(m_pGrid->GetGridCursorRow(), m_pGrid->GetGridCursorCol());
		m_nMode = m_pMode->GetSelection();
		BuildGrid();
		Select(nSel);
	});
	m_pColumns->Bind(wxEVT_SPINCTRL, [this](wxSpinEvent&)
	{
		const int	nSel	= ChannelAt(m_pGrid->GetGridCursorRow(), m_pGrid->GetGridCursorCol());
		m_nColumns = m_pColumns->GetValue();
		BuildGrid();
		Select(nSel);
	});
	find.Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { Find(); });
	m_pGrid->Bind(wxEVT_GRID_SELECT_CELL, [this](wxGridEvent& event)
	{
		event.Skip();
		if (!m_bMulti)
		{
			m_pGrid->SelectBlock(event.GetRow(), event.GetCol(), event.GetRow(), event.GetCol());
		}
	});
	m_pGrid->Bind(wxEVT_GRID_CELL_LEFT_DCLICK, [this](wxGridEvent& event)
	{
		if (ChannelAt(event.GetRow(), event.GetCol()) >= 0)
		{
			m_pGrid->SetGridCursor(event.GetRow(), event.GetCol());
			Accept();
		}
	});
	// 表は Enter を次の行への移動に使うので、OK にする
	m_pGrid->Bind(wxEVT_KEY_DOWN, &CSelectTagDlg::OnGridKey, this);
	Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { Accept(); }, wxID_OK);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSelectTagDlg::OnGridKey
// [機能]	表のキー操作。Enter は OK、Esc は取消にする
// [引数]	event	: キーのイベント
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSelectTagDlg::OnGridKey(wxKeyEvent& event)
{
	if (event.GetKeyCode() == WXK_RETURN || event.GetKeyCode() == WXK_NUMPAD_ENTER)
	{
		Accept();
	}
	else if (event.GetKeyCode() == WXK_ESCAPE)
	{
		EndDialog(wxID_CANCEL);
	}
	else
	{
		event.Skip();
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSelectTagDlg::~CSelectTagDlg
// [機能]	項目名表示と列数を保存する。旧版と同じく、取消でも保存する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CSelectTagDlg::~CSelectTagDlg()
{
	if (m_pSettings)
	{
		m_pSettings->m_nSelectTagMode		= m_nMode;
		m_pSettings->m_nSelectTagColumns	= m_nColumns;
		m_pSettings->Save();
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSelectTagDlg::ItemText
// [機能]	セルに表示する「番号:名前」を作る
// [引数]	nChannel	: チャンネル番号
// [戻値]	文字列
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxString CSelectTagDlg::ItemText(int nChannel) const
{
	const CHsScaleData&	channel	= m_data.GetChannel(nChannel);
	const wxString		strName	= ToWx(channel.GetDataName());
	const wxString		strTag	= ToWx(channel.GetTagName());
	const wxString		str		= m_nMode == 0 ? strName : m_nMode == 1 ? strName + "(" + strTag + ")"
		: m_nMode == 2 ? strTag : strTag + "(" + strName + ")";
	return wxString::Format("%d:", nChannel + 1) + str;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSelectTagDlg::BuildGrid
// [機能]	一覧を作り直す。番号は列を上から下へ並べる
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSelectTagDlg::BuildGrid()
{
	const int	nItems	= m_data.GetChannels();
	// 行と列の数-----------------------------------------------------------------------------------
	// 旧版の行と列の数の決め方
	int			nRows	= (nItems + m_nColumns - 1) / m_nColumns;
	int			nCols	= m_nColumns;
	if (nRows * (nCols - 1) > nItems)
	{
		--nCols;
	}
	nCols = std::max(1, nCols);

	// 表の作り直し---------------------------------------------------------------------------------
	wxGridUpdateLocker	lock(m_pGrid);
	m_pGrid->ClearSelection();
	if (m_pGrid->GetNumberRows() > 0)
	{
		m_pGrid->DeleteRows(0, m_pGrid->GetNumberRows());
	}
	m_pGrid->SetColCount(nCols);
	m_pGrid->AppendRows(nRows);
	for (int nCol = 0; nCol < nCols; ++nCol)
	{
		m_pGrid->SetColLabelValue(nCol, wxString());
		for (int nRow = 0; nRow < nRows; ++nRow)
		{
			const int	nCh	= nRows * nCol + nRow;
			if (nCh < nItems)
			{
				m_pGrid->SetCellValue(nRow, nCol, ItemText(nCh));
			}
		}
	}
	for (int nRow = 0; nRow < nRows; ++nRow)
	{
		m_pGrid->SetRowLabelValue(nRow, wxString());
	}
	m_pGrid->SetRowLabelSize(FromDIP(24));
	m_pGrid->FitColumns();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSelectTagDlg::ChannelAt
// [機能]	セルのチャンネル番号を求める
// [引数]	nRow	: 行番号
//			nCol	: 列番号
// [戻値]	チャンネル番号。なければ -1
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CSelectTagDlg::ChannelAt(int nRow, int nCol) const
{
	if (nRow < 0 || nCol < 0)
	{
		return -1;
	}
	const int	nCh	= m_pGrid->GetNumberRows() * nCol + nRow;
	return nCh < m_data.GetChannels() ? nCh : -1;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSelectTagDlg::Select
// [機能]	チャンネルのセルへ移して選ぶ
// [引数]	nChannel	: チャンネル番号。範囲外は何もしない
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSelectTagDlg::Select(int nChannel)
{
	const int	nRows	= m_pGrid->GetNumberRows();
	if (nChannel < 0 || nChannel >= m_data.GetChannels() || nRows <= 0)
	{
		return;
	}
	const int	nRow	= nChannel % nRows;
	const int	nCol	= nChannel / nRows;
	m_pGrid->SetGridCursor(nRow, nCol);
	m_pGrid->SelectBlock(nRow, nCol, nRow, nCol);
	m_pGrid->MakeCellVisible(nRow, nCol);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSelectTagDlg::Find
// [機能]	タグが検索の文字列と同じチャンネルを選ぶ。なければ、今の次から巡回して、先頭が合うもの
// [引数]	なし
// [戻値]	なし
// [備考]	大文字と小文字の違いは、先頭の一致では区別しない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSelectTagDlg::Find()
{
	const wxString	strFind	= m_pFind->GetValue().Upper();
	if (strFind.empty())
	{
		return;
	}
	const int	nItems	= m_data.GetChannels();
	const int	nNow	= ChannelAt(m_pGrid->GetGridCursorRow(), m_pGrid->GetGridCursorCol());
	int			nFound	= m_data.Tag2Index(CHsString(m_pFind->GetValue().utf8_str()));
	for (int i = 1; i <= nItems && nFound < 0; ++i)
	{
		const int	nCh	= (std::max(nNow, -1) + i) % nItems;
		if (ToWx(m_data.GetChannel(nCh).GetTagName()).Upper().StartsWith(strFind))
		{
			nFound = nCh;
		}
	}
	Select(nFound);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSelectTagDlg::Accept
// [機能]	選んだチャンネルを覚えて、OK で閉じる。チャンネルのないセルなら閉じない
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSelectTagDlg::Accept()
{
	m_nChannel = ChannelAt(m_pGrid->GetGridCursorRow(), m_pGrid->GetGridCursorCol());
	m_anChannel.Clear();
	// 複数選択の一覧-------------------------------------------------------------------------------
	if (m_bMulti)
	{
		for (int i = 0; i < m_data.GetChannels(); ++i)
		{
			if (m_pGrid->IsInSelection(i % m_pGrid->GetNumberRows(), i / m_pGrid->GetNumberRows()))
			{
				m_anChannel.Add(i);
			}
		}
	}
	if (m_anChannel.empty() && m_nChannel >= 0)
	{
		m_anChannel.Add(m_nChannel);
	}
	if (m_nChannel >= 0)
	{
		EndModal(wxID_OK);
	}
}
