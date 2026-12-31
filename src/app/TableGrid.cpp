//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	TableGrid.cpp
//	目的		:	表の表示とコピー
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "TableGrid.h"

#include <algorithm>
#include <new>
#include <iterator>

#include <wx/button.h>
#include <wx/dcclient.h>
#include <wx/frame.h>
#include <wx/settings.h>
#include <wx/utils.h>
#include <wx/progdlg.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/stopwatch.h>
#include <wx/toplevel.h>
#include <wx/vector.h>

#include "lib/HsGrid/TableLook.h"
#include "UiHost.h"
#include "WxText.h"

namespace
{
	constexpr int	COPY_ROWS		= 200;		// 経過を知らせる間隔
	constexpr int	PROGRESS_MS		= 500;		// コピーの進行の画面を出すまでの時間 [ms]
	constexpr int	SAMPLE_HEAD		= 50;		// 列幅を調べる行
	constexpr int	SAMPLE_TAIL		= 10;		// 列幅を調べる末尾の行の数
	constexpr int	SAMPLE_COLS		= 500;		// これより右の列は同じ幅にする

	// コピーの途中か
	bool	s_bCopying	= false;

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	このオブジェクトがある間を「コピー中」にする
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	struct SCopyGuard
	{
		SCopyGuard()	{ s_bCopying = true;	}
		~SCopyGuard()	{ s_bCopying = false;	}
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	表の文字列の幅を測る
	//			数値などの ASCII だけの文字列は、1文字ずつの幅を覚えて足す
	// [備考]	セルごとに GDI で測ると遅く、同時に動くプロセスがあると桁違いに遅くなる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CTextWidth
	{
	public:
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CTextWidth::CTextWidth
		// [機能]	幅を覚える表を空にする
		// [引数]	dc	: 幅を測る描画先。フォントを設定しておくこと
		// [戻値]	なし
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		explicit CTextWidth(wxReadOnlyDC& dc) : m_dc(dc)
		{
			std::fill(std::begin(m_anChar), std::end(m_anChar), -1);
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CTextWidth::Get
		// [機能]	文字列の表示の幅を求める
		// [引数]	str	: 文字列
		// [戻値]	幅 [px]
		// [備考]	表示できる ASCII 以外の文字があれば、文字列全体を複数行として測る
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		int Get(const wxString& str)
		{
			int	nWidth	= 0;
			for (const wxUniChar c : str)
			{
				const unsigned	n	= c.GetValue();
				if (n < 0x20 || n > 0x7E)
				{
					wxCoord	w = 0, h = 0;
					m_dc.GetMultiLineTextExtent(str, &w, &h);
					return w;
				}
				if (m_anChar[n] < 0)
				{
					m_anChar[n] = m_dc.GetTextExtent(wxString(c)).x;
				}
				nWidth += m_anChar[n];
			}
			return nWidth;
		}

	private:
		wxReadOnlyDC&	m_dc;	// 幅を測る描画先
		int		m_anChar[128];	// ASCII の文字ごとの幅 [px]。-1 は未測定
	};
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsTableText を wxGrid に見せるテーブル
//			表の行は、グリッドの行(見出し)、またはグリッドの行 + 窓の先頭(データ)
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsGridAdapter : public wxGridTableBase
{
public:
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CHsGridAdapter::CHsGridAdapter
	// [機能]	共通で使うセルの属性を作る
	//			属性は、揃え3種 × (通常、灰色、灰色で編集不可) と、チェックボックス
	// [引数]	pGrid	: 表の部品。編集の部品を作るのに使う
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	explicit CHsGridAdapter(CHsLookGrid* pGrid)
	{
		wxGridCellRenderer*	pRenderer	= CHsLookGrid::NewRenderer(false);
		wxGridCellEditor*	pEditor		= pGrid->NewEditor();
		// 揃えと色の組の属性-----------------------------------------------------------------------
		for (int i = 0; i < ATTRS; ++i)
		{
			wxGridCellAttr*	pAttr	= new wxGridCellAttr;
			const int		anAlign[3]	= { wxALIGN_LEFT, wxALIGN_CENTRE, wxALIGN_RIGHT };
			pAttr->SetAlignment(i == ATTR_CHECK ? wxALIGN_CENTRE : anAlign[i % 3], wxALIGN_CENTRE);
			pAttr->SetOverflow(false);
			// 表の地は灰色にするので、通常のセルも色を指定する
			pAttr->SetBackgroundColour(wxSystemSettings::GetColour(
				i != ATTR_CHECK && i / 3 >= 1 ? wxSYS_COLOUR_3DFACE : wxSYS_COLOUR_WINDOW));
			if (i != ATTR_CHECK && i / 3 >= 2)
			{
				pAttr->SetReadOnly();
			}
			if (i != ATTR_CHECK)
			{
				pRenderer->IncRef();
				pAttr->SetRenderer(pRenderer);
				pEditor->IncRef();
				pAttr->SetEditor(pEditor);
			}
			m_apAttr[i] = pAttr;
		}
		// 共有した参照を手放し、チェックボックスの属性を仕上げる-----------------------------------
		pRenderer->DecRef();
		pEditor->DecRef();
		m_apAttr[ATTR_CHECK]->SetRenderer(CHsLookGrid::NewRenderer(true));		// 属性が破棄する
		m_apAttr[ATTR_CHECK]->SetReadOnly();		// 切り替えはクリックと Space で行う
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CHsGridAdapter::~CHsGridAdapter
	// [機能]	セルの属性の参照を手放す
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	~CHsGridAdapter() override
	{
		for (wxGridCellAttr* pAttr : m_apAttr)
		{
			pAttr->DecRef();
		}
	}

	// グリッドに持たせる行数と列数、編集の相手
	int			GetNumberRows() override		{ return m_nRows;	}
	int			GetNumberCols() override		{ return m_nCols;	}
	bool		IsEmptyCell(int, int) override	{ return false;		}
	void		SetEditor(IHsTableEditor* pEditor)	{ m_pEditor = pEditor;	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CHsGridAdapter::SetValue
	// [機能]	編集した値を編集の相手へ渡す。編集できないセルは何もしない
	// [引数]	nRow	: グリッドの行番号
	//			nCol	: 列番号
	//			str		: 入力した文字列
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void SetValue(int nRow, int nCol, const wxString& str) override
	{
		if (m_pEditor && m_pTable && m_pEditor->IsEditable(TableRow(nRow), nCol))
		{
			m_pEditor->SetText(TableRow(nRow), nCol, str);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CHsGridAdapter::GetValue
	// [機能]	セルに表示する文字列を取得する
	// [引数]	nRow	: グリッドの行番号
	//			nCol	: 列番号
	// [戻値]	表の文字列。チェックボックスのセルは "1" か "0"。表がなければ空
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString GetValue(int nRow, int nCol) override
	{
		if (!m_pTable)
		{
			return wxString();
		}
		const int64_t	n	= TableRow(nRow);
		if (m_pEditor && m_pEditor->IsCheck(n, nCol))
		{
			return m_pEditor->IsChecked(n, nCol) ? "1" : "0";
		}
		return ToWx(m_pTable->GetText(n, nCol));
	}

	bool CanHaveAttributes() override		{ return true;	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CHsGridAdapter::GetAttr
	// [機能]	セルの属性を選ぶ
	// [引数]	nRow	: グリッドの行番号
	//			nCol	: 列番号
	// [戻値]	参照を1つ増やした属性。範囲外なら nullptr
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxGridCellAttr* GetAttr(int nRow, int nCol, wxGridCellAttr::wxAttrKind) override
	{
		if (!m_pTable || nRow < 0 || nCol < 0 || nRow >= m_nRows || nCol >= m_nCols)
		{
			return nullptr;
		}
		// 揃えで基本の番号を決める-----------------------------------------------------------------
		const int64_t	n		= TableRow(nRow);
		const EHsAlign	eAlign	= m_pTable->GetAlign(n, nCol);
		int				nAttr	= eAlign == EHsAlign::Left ? 0 : eAlign == EHsAlign::Center ? 1 : 2;
		// 見出し、チェックボックス、編集不可の区別-------------------------------------------------
		if (nRow < m_pTable->GetFixedRows() || nCol < m_pTable->GetFixedCols())
		{
			nAttr += m_pEditor ? 6 : 3;
		}
		else if (m_pEditor && m_pEditor->IsCheck(n, nCol))
		{
			nAttr = ATTR_CHECK;
		}
		else if (m_pEditor && !m_pEditor->IsBlank() && !m_pEditor->IsEditable(n, nCol))
		{
			nAttr += 6;
		}
		m_apAttr[nAttr]->IncRef();
		return m_apAttr[nAttr];
	}

	// グリッドの行番号を表の行番号にする。見出しの行はそのまま
	int64_t TableRow(int nRow) const
	{
		return (m_pTable && nRow >= m_pTable->GetFixedRows()) ? nRow + m_nOffset : nRow;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CHsGridAdapter::Reset
	// [機能]	表と行数、列数の変化をグリッドに知らせる
	// [引数]	pTable	: 表示する表。nullptr なら表なし
	//			nOffset	: 表示の窓の先頭(データ部の行番号)
	//			nRows	: グリッドの行数
	//			nCols	: グリッドの列数
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Reset(const CHsTableText* pTable, int64_t nOffset, int nRows, int nCols)
	{
		m_pTable	= pTable;
		m_nOffset	= nOffset;
		wxGrid*	pGrid	= GetView();
		// 通知を送る補助---------------------------------------------------------------------------
		const auto	Send	= [this, pGrid](int nId, int nPos, int nCount)
		{
			if (pGrid)
			{
				wxGridTableMessage	msg(this, nId, nPos, nCount);
				pGrid->ProcessTableMessage(msg);
			}
		};
		const int	nOldRows	= m_nRows;
		const int	nOldCols	= m_nCols;
		// 減った行と列を知らせる-------------------------------------------------------------------
		if (nRows < nOldRows)
		{
			m_nRows = nRows;
			Send(wxGRIDTABLE_NOTIFY_ROWS_DELETED, nRows, nOldRows - nRows);
		}
		if (nCols < nOldCols)
		{
			m_nCols = nCols;
			Send(wxGRIDTABLE_NOTIFY_COLS_DELETED, nCols, nOldCols - nCols);
		}
		// 増えた行と列を知らせる-------------------------------------------------------------------
		if (nRows > nOldRows)
		{
			m_nRows = nRows;
			if (pGrid)
			{
				wxGridTableMessage	msg(this, wxGRIDTABLE_NOTIFY_ROWS_APPENDED, nRows - nOldRows);
				pGrid->ProcessTableMessage(msg);
			}
		}
		if (nCols > nOldCols)
		{
			m_nCols = nCols;
			if (pGrid)
			{
				wxGridTableMessage	msg(this, wxGRIDTABLE_NOTIFY_COLS_APPENDED, nCols - nOldCols);
				pGrid->ProcessTableMessage(msg);
			}
		}
	}

private:
	static constexpr int	ATTR_CHECK	= 9;	// チェックボックスの属性の番号
	static constexpr int	ATTRS		= 10;	// 属性の数

	const CHsTableText*	m_pTable	= nullptr;	// 表示する表(所有しない)
	IHsTableEditor*		m_pEditor	= nullptr;	// 編集の相手(所有しない)
	wxGridCellAttr*		m_apAttr[ATTRS]	= {};	// 共通で使うセルの属性
	int64_t				m_nOffset	= 0;		// 表示の窓の先頭(データ部の行番号)
	int					m_nRows		= 0;		// グリッドの行数
	int					m_nCols		= 0;		// グリッドの列数
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsIsCopying
// [機能]	コピーの途中かどうかを調べる
// [引数]	なし
// [戻値]	true:途中
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsIsCopying()
{
	return s_bCopying;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsCopyTable
// [機能]	表の一部を文字列にする。経過を知らせ、中止できる
// [引数]	pParent	: 進行の画面とメッセージの親
//			table	: 対象の表
//			nRow0	: 最初の行。0 より小さければ 0
//			nCol0	: 最初の列
//			nRow1	: 最後の行(この行を含む)。表の最後までに丸める
//			nCol1	: 最後の列(この列を含む)
//			strOut	: 結果を末尾に足す文字列
// [戻値]	true:成功、false:中止またはメモリ不足
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsCopyTable(wxWindow* pParent, const CHsTableText& table, int64_t nRow0, int nCol0, int64_t nRow1, int nCol1,
	wxString& strOut)
{
	nRow0	= std::max<int64_t>(nRow0, 0);
	nRow1	= std::min(nRow1, table.GetRows() - 1);
	const int64_t	nTotal	= std::max<int64_t>(nRow1 - nRow0 + 1, 0);

	wxFrame*					pFrame	= wxDynamicCast(wxGetTopLevelParent(pParent), wxFrame);
	wxScopedPtr<wxProgressDialog>	pDialog;
	wxStopWatch					watch;
	const SCopyGuard			guard;
	// 一定の行数ずつ文字列にする===================================================================
	try
	{
		for (int64_t nRow = nRow0; nRow <= nRow1; nRow += COPY_ROWS)
		{
			// 経過を知らせる。時間がかかり、残りが半分より多ければ進行の画面を出す-----------------
			const int64_t	nDone		= nRow - nRow0;
			const int		nPercent	= static_cast<int>(static_cast<double>(nDone) * 100.0 / static_cast<double>(nTotal));
			if (!HsUi().OnCopyProgress(nDone, nTotal))
			{
				return false;
			}
			if (!pDialog && watch.Time() >= PROGRESS_MS && nDone * 2 < nTotal)
			{
				pDialog.reset(new wxProgressDialog("MuFTDR2", wxString::FromUTF8("コピーしています"), 100, pParent,
					wxPD_APP_MODAL | wxPD_CAN_ABORT | wxPD_AUTO_HIDE));
			}
			// ステータスバーと進行の画面の更新-----------------------------------------------------
			if (pDialog)
			{
				if (pFrame && pFrame->GetStatusBar())
				{
					pFrame->SetStatusText(wxString::Format("Copy to Clipboard %lld / %lld(%d%%)",
						static_cast<long long>(nDone), static_cast<long long>(nTotal), nPercent));
				}
				if (!pDialog->Update(std::min(nPercent, 99)))
				{
					return false;
				}
			}
			// 行の固まりを足し、行の区切りをそろえる-----------------------------------------------
			const int64_t	nLast	= std::min<int64_t>(nRow + COPY_ROWS - 1, nRow1);
			const CHsString	str		= table.GetCopyText(nRow, nCol0, nLast, nCol1);
			strOut += ToWx(str);
			if (nLast < nRow1 && (strOut.empty() || strOut.Last() != '\n'))
			{
				strOut += '\n';
			}
		}
	}
	// メモリ不足は知らせて中止する=================================================================
	catch (const std::bad_alloc&)
	{
		strOut.clear();
		HsUi().Message(pParent, wxString::FromUTF8("メモリが足りないためコピーできません。"), wxICON_EXCLAMATION);
		return false;
	}
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CTableGrid::CTableGrid
// [機能]	行の移動のボタンと表の部品を作り、イベントを登録する
// [引数]	pParent	: 親ウィンドウ
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CTableGrid::CTableGrid(wxWindow* pParent)
	: wxPanel(pParent)
{
	// 行の移動のボタンの欄。行が窓に収まる間は隠す=================================================
	m_pNav = new wxPanel(this);
	wxBoxSizer*	pRow	= new wxBoxSizer(wxHORIZONTAL);
	const auto	Button	= [this, pRow](const char* pszText, int nStep)
	{
		wxButton*	pButton	= new wxButton(m_pNav, wxID_ANY, wxString::FromUTF8(pszText));
		pRow->Add(pButton, 0, wxRIGHT, FromDIP(4));
		// nStep: -2 先頭、-1 前、1 次、2 末尾
		pButton->Bind(wxEVT_BUTTON, [this, nStep](wxCommandEvent&)
		{
			ShowFrom(nStep == -2 ? 0 : nStep == 2 ? INT64_MAX / 2 : m_nOffset + nStep * m_nWindowRows);
		});
	};
	Button("先頭の行", -2);
	Button("前の行", -1);
	Button("次の行", 1);
	Button("末尾の行", 2);
	m_pNavText = new wxStaticText(m_pNav, wxID_ANY, wxString());
	pRow->Add(m_pNavText, 1, wxALIGN_CENTRE_VERTICAL | wxLEFT, FromDIP(8));
	m_pNav->SetSizer(pRow);
	m_pNav->Hide();

	// 表の部品=====================================================================================
	m_pGrid		= new CHsLookGrid(this);
	m_pAdapter	= new CHsGridAdapter(m_pGrid);
	m_nPrintRow	= m_pGrid->GetDefaultRowSize();
	m_pGrid->SetTable(m_pAdapter, true);
	m_pGrid->HideRowLabels();
	m_pGrid->HideColLabels();
	m_pGrid->EnableEditing(false);
	m_pGrid->EnableDragRowSize(false);
	m_pGrid->SetDefaultCellOverflow(false);
	m_pGrid->SetColMinimalAcceptableWidth(0);
	// 旧版の色と線---------------------------------------------------------------------------------
	// 旧版の色。表のない所は濃い灰色。線はセルが描く
	m_pGrid->EnableGridLines(false);
	m_pGrid->SetGridLineColour(wxColour(192, 192, 192));
	m_pGrid->SetDefaultCellBackgroundColour(wxSystemSettings::GetColour(wxSYS_COLOUR_3DSHADOW));
	m_pGrid->SetGridFrozenBorderColour(wxSystemSettings::GetColour(wxSYS_COLOUR_3DDKSHADOW));
	m_pGrid->SetGridFrozenBorderPenWidth(1);
	m_pGrid->DisableOverlaySelection();

	// 配置とイベントの登録=========================================================================
	wxBoxSizer*	pTop	= new wxBoxSizer(wxVERTICAL);
	pTop->Add(m_pNav, 0, wxEXPAND | wxALL, FromDIP(4));
	pTop->Add(m_pGrid, 1, wxEXPAND);
	SetSizer(pTop);

	m_pGrid->Bind(wxEVT_GRID_SELECT_CELL, &CTableGrid::OnSelectCell, this);
	m_pGrid->Bind(wxEVT_GRID_CELL_LEFT_CLICK, &CTableGrid::OnLeftClick, this);
	m_pGrid->Bind(wxEVT_GRID_CELL_RIGHT_CLICK, &CTableGrid::OnRightClick, this);
	m_pGrid->Bind(wxEVT_GRID_COL_SIZE, &CTableGrid::OnColSize, this);
	m_pGrid->Bind(wxEVT_KEY_DOWN, &CTableGrid::OnKey, this);
	// 編集を終えたセルは、選択した表示に戻す
	m_pGrid->Bind(wxEVT_GRID_EDITOR_HIDDEN, [this](wxGridEvent& event) { event.Skip(); SelectCurrent(); });
	BindMouse();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CTableGrid::GetGrid
// [機能]	中の wxGrid を取得する
// [引数]	なし
// [戻値]	表の部品
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxGrid& CTableGrid::GetGrid()
{
	return *m_pGrid;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CTableGrid::SetStyle
// [機能]	ページごとの表示と操作の指定を設定する
// [引数]	nStyle	: AUTO_HEADER_ROWS などのビットの組合せ
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CTableGrid::SetStyle(unsigned nStyle)
{
	m_nStyle = nStyle;
	m_pGrid->SetSelectionMode((nStyle & NO_SELECT) ? wxGrid::wxGridSelectNone : wxGrid::wxGridSelectCells);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CTableGrid::SelectCurrent
// [機能]	現在セルを選択にする。選択できないときは何もしない
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CTableGrid::SelectCurrent()
{
	const int	nRow	= m_pGrid->GetGridCursorRow();
	const int	nCol	= m_pGrid->GetGridCursorCol();
	if (!(m_nStyle & NO_SELECT) && m_pGrid->HasCursor() && nRow >= 0 && nCol >= 0)
	{
		m_pGrid->SelectBlock(nRow, nCol, nRow, nCol);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CTableGrid::OnSelectCell
// [機能]	現在セルが移るときの処理。移ったセルは選択になる
//			旧版と同じく、現在セルは見出しへ移らない
// [引数]	event	: セルの選択のイベント
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CTableGrid::OnSelectCell(wxGridEvent& event)
{
	const int	nRow	= event.GetRow();
	const int	nCol	= event.GetCol();
	const int	nRows	= m_pGrid->GetNumberRows();
	const int	nCols	= m_pGrid->GetNumberCols();
	// 見出しへの移動は止め、一番近いデータのセルへ移す---------------------------------------------
	if (m_pGrid->IsFixedCell(nRow, nCol))
	{
		event.Veto();
		const int	nToRow	= std::max(nRow, m_pGrid->GetFixedRows());
		const int	nToCol	= std::max(nCol, m_pGrid->GetFixedCols());
		if (nToRow < nRows && nToCol < nCols && !m_pGrid->IsFixedCell(nToRow, nToCol))
		{
			m_pGrid->MakeCellVisible(nToRow, nToCol);
			m_pGrid->SetGridCursor(nToRow, nToCol);
		}
		return;
	}
	// 選択と、前の行と列の見出しの描き直し---------------------------------------------------------
	event.Skip();
	m_pGrid->RefreshCursorMarks();		// 前の行と列
	m_pGrid->SetCursorShown(true);
	// Ctrl を押したクリックは、wx が選択を足し引きする
	const bool	bCtrlClick	= wxGetMouseState().LeftIsDown() && wxGetMouseState().ControlDown();
	if (!(m_nStyle & NO_SELECT) && !bCtrlClick)
	{
		m_pGrid->SelectBlock(nRow, nCol, nRow, nCol);
	}
	// 移った先の行と列の見出しの描き直し-----------------------------------------------------------
	for (int i = 0; i < std::min(m_pGrid->GetFixedRows(), nRows); ++i)
	{
		m_pGrid->RefreshBlock(i, nCol, i, nCol);
	}
	for (int i = 0; i < std::min(m_pGrid->GetFixedCols(), nCols); ++i)
	{
		m_pGrid->RefreshBlock(nRow, i, nRow, i);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CTableGrid::ColumnEdgeAt
// [機能]	列の境目がある位置なら、その列を調べる
// [引数]	x	: 表全体の座標でのX座標 [px]
// [戻値]	境目の左の列番号。境目でなければ -1
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CTableGrid::ColumnEdgeAt(int x) const
{
	const int	nZone	= FromDIP(WXGRID_LABEL_EDGE_ZONE);
	const int	nCol	= m_pGrid->XToCol(x, true);
	if (nCol == wxNOT_FOUND)
	{
		return -1;
	}
	for (int i = std::max(nCol - 1, 0); i <= nCol; ++i)
	{
		const wxRect	rect	= m_pGrid->CellToRect(0, i);
		if (std::abs(x - (rect.x + rect.width)) <= nZone)
		{
			return i;
		}
	}
	return -1;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CTableGrid::SelectHeader
// [機能]	見出しの操作で、列、行、全部を選ぶ
// [引数]	nRow	: 対象の行。見出しの行なら列の選択
//			nCol	: 対象の列。見出しの列なら行の選択
//			bAdd	: true:今の選択に足す
// [戻値]	なし
// [備考]	列の選択は、ドラッグの起点の列から nCol まで
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CTableGrid::SelectHeader(int nRow, int nCol, bool bAdd)
{
	const bool	bTop	= nRow < m_pGrid->GetFixedRows();
	const bool	bLeft	= nCol < m_pGrid->GetFixedCols();
	if (!bAdd)
	{
		m_pGrid->ClearSelection();
	}
	if (bTop && bLeft)
	{
		m_pGrid->SelectAll();
	}
	else if (bTop)
	{
		m_pGrid->SelectBlock(0, std::min(nCol, m_nDragCol), m_pGrid->GetNumberRows() - 1,
			std::max(nCol, m_nDragCol), bAdd);
	}
	else
	{
		m_pGrid->SelectBlock(nRow, 0, nRow, m_pGrid->GetNumberCols() - 1, bAdd);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CTableGrid::OnLeftClick
// [機能]	左クリックの処理。見出しは行と列の選択、チェックボックスは切り替え
// [引数]	event	: セルのクリックのイベント
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CTableGrid::OnLeftClick(wxGridEvent& event)
{
	const int	nRow	= event.GetRow();
	const int	nCol	= event.GetCol();
	m_nDragCol = m_nDragRow = -1;
	// クリックした窓から、表全体の座標を求める-----------------------------------------------------
	// 通知の座標は、表の部品の中の座標。窓は、セルのある窓
	const bool		bRowFrozen	= nRow < m_pGrid->GetNumberFrozenRows();
	const bool		bColFrozen	= nCol < m_pGrid->GetNumberFrozenCols();
	wxWindow*		pWnd		= m_pGrid->GetGridWindow();
	if (bRowFrozen || bColFrozen)
	{
		pWnd = bRowFrozen && bColFrozen ? m_pGrid->GetFrozenCornerGridWindow()
			: bRowFrozen ? m_pGrid->GetFrozenRowGridWindow() : m_pGrid->GetFrozenColGridWindow();
	}
	const wxPoint	pos	= ToTablePos(pWnd, event.GetPosition());
	// 見出しのクリック。ドラッグの起点を覚えて選ぶ-------------------------------------------------
	if (m_pGrid->IsFixedCell(nRow, nCol))
	{
		// 見出しの列の境目は、幅を変える操作(wx が処理する)
		if (nRow < m_pGrid->GetFixedRows() && ColumnEdgeAt(pos.x) >= 0)
		{
			event.Skip();
			return;
		}
		CommitEdit();
		m_pGrid->SetFocus();
		m_pGrid->SetCursorShown(false);		// 旧版は、現在セルがなくなる
		if (nRow < m_pGrid->GetFixedRows() && nCol >= m_pGrid->GetFixedCols())
		{
			m_nDragCol = nCol;
		}
		else if (nCol < m_pGrid->GetFixedCols() && nRow >= m_pGrid->GetFixedRows())
		{
			m_nDragRow = nRow;
		}
		SelectHeader(nRow, nCol, event.ControlDown());
		return;
	}
	// データのセル。チェックボックスの切り替え-----------------------------------------------------
	event.Skip();
	const int64_t	nLine	= m_pAdapter->TableRow(nRow);
	if (m_pEditor && m_pEditor->IsCheck(nLine, nCol))
	{
		// 四角の中のクリックだけで切り替える
		wxClientDC	dc(m_pGrid->GetGridWindow());
		dc.SetFont(m_pGrid->GetDefaultCellFont());
		if (m_pGrid->GetCheckRect(dc, m_pGrid->CellToRect(nRow, nCol)).Contains(pos))
		{
			Toggle(nLine, nCol);
		}
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CTableGrid::OnRightClick
// [機能]	右クリックしたセルを現在セルにする。選択は変えない
//			見出しの上なら一番近いデータのセル
// [引数]	event	: セルの右クリックのイベント
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CTableGrid::OnRightClick(wxGridEvent& event)
{
	event.Skip();		// メニューを出す
	CommitEdit();
	const int	nRow	= std::max(event.GetRow(), m_pGrid->GetFixedRows());
	const int	nCol	= std::max(event.GetCol(), m_pGrid->GetFixedCols());
	if (nRow >= m_pGrid->GetNumberRows() || nCol >= m_pGrid->GetNumberCols())
	{
		return;
	}
	// 現在セルを移すと選択が消えるので、控えて戻す-------------------------------------------------
	const wxGridBlocks		blocks	= m_pGrid->GetSelectedBlocks();
	wxGridBlockCoordsVector	aBlock;
	for (const wxGridBlockCoords& block : blocks)
	{
		aBlock.push_back(block);
	}
	m_pGrid->SetGridCursor(nRow, nCol);
	m_pGrid->ClearSelection();
	for (const wxGridBlockCoords& block : aBlock)
	{
		m_pGrid->SelectBlock(block.GetTopRow(), block.GetLeftCol(), block.GetBottomRow(), block.GetRightCol(), true);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CTableGrid::OnColSize
// [機能]	利用者が変えた列幅を覚える
// [引数]	event	: 列幅の変更のイベント
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CTableGrid::OnColSize(wxGridSizeEvent& event)
{
	event.Skip();
	const int	nCol	= event.GetRowOrCol();
	// 列の数が変わったら、覚えた幅を捨てる---------------------------------------------------------
	if (m_nUserCols != m_pGrid->GetNumberCols())
	{
		m_anUserCol.clear();
		m_anUserWidth.clear();
		m_nUserCols = m_pGrid->GetNumberCols();
	}
	// 列の幅を追加するか、書き換える---------------------------------------------------------------
	const int	n	= m_anUserCol.Index(nCol);
	if (n == wxNOT_FOUND)
	{
		m_anUserCol.Add(nCol);
		m_anUserWidth.Add(m_pGrid->GetColSize(nCol));
	}
	else
	{
		m_anUserWidth[static_cast<size_t>(n)] = m_pGrid->GetColSize(nCol);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CTableGrid::BindMouse
// [機能]	表の中の窓(固定の行と列は別の窓)のマウスのイベントを登録する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CTableGrid::BindMouse()
{
	for (wxWindow* pWnd : { m_pGrid->GetGridWindow(), m_pGrid->GetFrozenCornerGridWindow(),
		m_pGrid->GetFrozenRowGridWindow(), m_pGrid->GetFrozenColGridWindow() })
	{
		if (pWnd)
		{
			for (const wxEventTypeTag<wxMouseEvent>& type : { wxEVT_MOTION, wxEVT_LEFT_UP, wxEVT_LEFT_DCLICK })
			{
				pWnd->Unbind(type, &CTableGrid::OnMouse, this);		// 窓が残っていた場合
				pWnd->Bind(type, &CTableGrid::OnMouse, this);
			}
		}
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CTableGrid::ToTablePos
// [機能]	表の部品の中の座標を、表の全体の座標にする
//			固定の行と列の窓は、その向きにはスクロールしない
// [引数]	pWnd	: その位置の窓
//			posGrid	: 表の部品の中の座標 [px]
// [戻値]	表の全体の座標 [px]
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxPoint CTableGrid::ToTablePos(const wxWindow* pWnd, const wxPoint& posGrid) const
{
	wxPoint			pos		= m_pGrid->CalcUnscrolledPosition(posGrid);
	if (pWnd == m_pGrid->GetFrozenCornerGridWindow() || pWnd == m_pGrid->GetFrozenColGridWindow())
	{
		pos.x = posGrid.x;
	}
	if (pWnd == m_pGrid->GetFrozenCornerGridWindow() || pWnd == m_pGrid->GetFrozenRowGridWindow())
	{
		pos.y = posGrid.y;
	}
	return pos;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CTableGrid::OnMouse
// [機能]	列幅の自動調整、列の選択のドラッグ、列幅の変更の可否を処理する
// [引数]	event	: マウスのイベント
// [戻値]	なし
// [備考]	wx より先に呼ばれる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CTableGrid::OnMouse(wxMouseEvent& event)
{
	wxWindow*		pWnd	= static_cast<wxWindow*>(event.GetEventObject());
	const wxPoint	pos		= ToTablePos(pWnd, pWnd->GetPosition() + event.GetPosition());
	const int		nRow	= m_pGrid->YToRow(pos.y, true);
	const bool		bHeader	= nRow != wxNOT_FOUND && nRow < m_pGrid->GetFixedRows();
	// ダブルクリック-------------------------------------------------------------------------------
	if (event.LeftDClick())
	{
		// 見出しの列の境目のダブルクリックで、その列を自動調整する
		const int	nCol	= bHeader ? ColumnEdgeAt(pos.x) : -1;
		if (nCol >= 0)
		{
			wxClientDC	dc(m_pGrid);
			dc.SetFont(m_pGrid->GetDefaultCellFont());
			m_pGrid->SetColSize(nCol, GetColTextWidth(nCol, dc));
			return;
		}
	}
	// ボタンを離したら、ドラッグを終える-----------------------------------------------------------
	else if (event.LeftUp())
	{
		m_nDragCol = m_nDragRow = -1;
	}
	// ドラッグで列の選択を広げる-------------------------------------------------------------------
	else if (event.Dragging() && event.LeftIsDown() && (m_nDragCol >= 0 || m_nDragRow >= 0))
	{
		const int	nCol	= m_pGrid->XToCol(pos.x, true);
		if (m_nDragCol >= 0 && nCol >= m_pGrid->GetFixedCols())
		{
			SelectHeader(0, nCol, false);
		}
		return;
	}
	// 移動だけのときは、列幅を変えられる場所を切り替える-------------------------------------------
	else if (event.Moving())
	{
		m_nDragCol = m_nDragRow = -1;
		// 列幅は、見出しの行の境目だけで変える
		m_pGrid->EnableDragGridSize(bHeader);
	}
	event.Skip();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CTableGrid::SetSource
// [機能]	表示する表を入れ替える
// [引数]	pTable	: 表示する表。所有権を受け取る
// [戻値]	なし
// [備考]	参照先が変わったら呼び直すこと
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CTableGrid::SetSource(CHsTableText* pTable)
{
	wxScopedPtr<CHsTableText>	pOld(m_pTable.release());		// グリッドが新しい表を参照するまで残す
	m_pTable.reset(pTable);
	ResetGrid();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CTableGrid::SetWindowRows
// [機能]	一度に表示するデータの行数を変え、先頭から表示し直す
// [引数]	nRows	: 行数。1 より小さければ 1
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CTableGrid::SetWindowRows(int64_t nRows)
{
	m_nWindowRows = std::max<int64_t>(nRows, 1);
	m_nOffset = 0;
	ResetGrid();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CTableGrid::ShowFrom
// [機能]	指定の行から表示する
// [引数]	nOffset	: 表示の窓の先頭(データ部の行番号)。範囲外は丸める
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CTableGrid::ShowFrom(int64_t nOffset)
{
	m_nOffset = nOffset;
	ResetGrid();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CTableGrid::ResetGrid
// [機能]	表と表示の窓に合わせて、グリッドの行と列を作り直す
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CTableGrid::ResetGrid()
{
	// 窓の位置と、グリッドの行数、列数を決める-----------------------------------------------------
	const int64_t	nFixedRows	= m_pTable ? m_pTable->GetFixedRows() : 0;
	const int		nFixedCols	= m_pTable ? m_pTable->GetFixedCols() : 0;
	const int64_t	nData		= m_pTable ? std::max<int64_t>(m_pTable->GetRows() - nFixedRows, 0) : 0;
	m_nOffset	= std::clamp<int64_t>(m_nOffset, 0, std::max<int64_t>(nData - m_nWindowRows, 0));
	const int		nRows		= m_pTable
		? static_cast<int>(std::min(m_pTable->GetRows(), nFixedRows + std::min(nData, m_nWindowRows))) : 0;
	const int		nCols		= m_pTable ? m_pTable->GetCols() : 0;

	// 固定と選択を解除してから、行数と列数を知らせる-----------------------------------------------
	wxGridUpdateLocker	lock(m_pGrid);
	if (m_pGrid->IsCellEditControlEnabled())
	{
		m_pGrid->DisableCellEditControl();
	}
	m_pGrid->FreezeTo(0, 0);
	m_pGrid->ClearSelection();
	m_pGrid->SetCursorShown(false);
	m_pGrid->SetFixed(0, 0);
	m_pAdapter->Reset(m_pTable.get(), m_nOffset, nRows, nCols);
	m_pGrid->SetFixed(static_cast<int>(nFixedRows), nFixedCols);
	// 行の高さと列の幅-----------------------------------------------------------------------------
	SetRowHeights();
	FitColumns();
	// 見出しの行と列の固定-------------------------------------------------------------------------
	if (nRows > nFixedRows && nCols > nFixedCols)
	{
		m_pGrid->FreezeTo(static_cast<int>(nFixedRows), nFixedCols);
		BindMouse();
		// 矢印キーの起点。表示はしない
		m_pGrid->SetGridCursor(static_cast<int>(nFixedRows), nFixedCols);
		m_pGrid->SetCursorShown(false);
		m_pGrid->ClearSelection();
	}
	// 移動のボタンと描き直し-----------------------------------------------------------------------
	UpdateNav();
	m_pGrid->ForceRefresh();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CTableGrid::SetEditor
// [機能]	編集の相手を設定する
// [引数]	pEditor	: 編集の相手(所有しない)。nullptr なら編集不可
// [戻値]	なし
// [備考]	SetSource の前に呼ぶ
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CTableGrid::SetEditor(IHsTableEditor* pEditor)
{
	m_pEditor = pEditor;
	m_pAdapter->SetEditor(pEditor);
	m_pGrid->EnableEditing(pEditor != nullptr);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CTableGrid::Toggle
// [機能]	編集できるチェックボックスのセルを切り替える
// [引数]	nRow	: 表の行番号
//			nCol	: 列番号
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CTableGrid::Toggle(int64_t nRow, int nCol)
{
	if (m_pEditor && m_pEditor->IsCheck(nRow, nCol) && m_pEditor->IsEditable(nRow, nCol))
	{
		m_pEditor->SetText(nRow, nCol, m_pEditor->IsChecked(nRow, nCol) ? "" : "1");
		m_pGrid->ForceRefresh();
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CTableGrid::CommitEdit
// [機能]	編集中のセルを確定する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CTableGrid::CommitEdit()
{
	if (m_pGrid->IsCellEditControlEnabled())
	{
		m_pGrid->DisableCellEditControl();
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CTableGrid::Reread
// [機能]	表の内容を読み直す。選択は保つ
// [引数]	なし
// [戻値]	なし
// [備考]	表の行数と列数が変わらないときに使う
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CTableGrid::Reread()
{
	SetRowHeights();
	FitColumns();
	m_pGrid->ForceRefresh();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CTableGrid::SetCell
// [機能]	1つのセルに値を入れる。値が変わるときだけ編集の相手へ渡す
// [引数]	nRow	: 表の行番号
//			nCol	: 列番号
//			str		: 文字列
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CTableGrid::SetCell(int64_t nRow, int nCol, const wxString& str)
{
	if (m_pEditor->IsCheck(nRow, nCol))
	{
		// チェックは "0" と "1" だけを受ける(旧版のセルの文字列)
		if ((str == "0" || str == "1") && (str == "1") != m_pEditor->IsChecked(nRow, nCol))
		{
			m_pEditor->SetText(nRow, nCol, str == "1" ? "1" : "");
		}
	}
	else if (m_pEditor->IsEditable(nRow, nCol) && str != ToWx(m_pTable->GetText(nRow, nCol)))
	{
		m_pEditor->SetText(nRow, nCol, str);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CTableGrid::Paste
// [機能]	選択の左上(なければカーソル)から貼り付ける
//			行は改行、列はタブかカンマで分ける(旧版と同じ)
// [引数]	strText	: 貼り付ける文字列
// [戻値]	true:貼り付けた、false:貼り付けられない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CTableGrid::Paste(const wxString& strText)
{
	if (!m_pEditor || !m_pTable || strText.empty())
	{
		return false;
	}
	// 貼り付けの起点を決める-----------------------------------------------------------------------
	CommitEdit();
	int64_t	nRow0 = 0, nRow1 = 0;
	int		nCol0 = 0, nCol1 = 0;
	if (!GetSelection(nRow0, nCol0, nRow1, nCol1))
	{
		const bool	bCursor	= m_pGrid->HasCursor();
		nRow0 = bCursor ? m_pAdapter->TableRow(m_pGrid->GetGridCursorRow()) : m_pTable->GetFixedRows();
		nCol0 = bCursor ? m_pGrid->GetGridCursorCol() : m_pTable->GetFixedCols();
	}
	if (nRow0 >= m_pTable->GetRows() || nCol0 >= m_pTable->GetCols() || !m_pEditor->IsEditable(nRow0, nCol0))
	{
		return false;
	}
	// 1行ずつ、1欄ずつセルに入れる。表からはみ出す分は捨てる---------------------------------------
	int64_t	nLastRow	= nRow0;
	int		nLastCol	= nCol0;
	size_t	nTop		= 0;
	for (int64_t nRow = nRow0; nTop <= strText.length(); ++nRow)
	{
		const size_t	nEnd	= strText.find('\n', nTop);
		wxString		strLine	= strText.substr(nTop, nEnd == wxString::npos ? wxString::npos : nEnd - nTop);
		for (int nCol = nCol0; !strLine.empty(); ++nCol)
		{
			const size_t	n		= strLine.find_first_of("\t,");
			wxString		strCell	= strLine.substr(0, n);
			if (nRow < m_pTable->GetRows() && nCol < m_pTable->GetCols())
			{
				SetCell(nRow, nCol, strCell.Trim(true).Trim(false));
				nLastRow = std::max(nLastRow, nRow);
				nLastCol = std::max(nLastCol, nCol);
			}
			strLine = n == wxString::npos ? wxString() : strLine.substr(n + 1);
		}
		if (nEnd == wxString::npos)
		{
			break;
		}
		nTop = nEnd + 1;
	}
	// 貼り付けた範囲を選ぶ-------------------------------------------------------------------------
	const int	nOffset	= static_cast<int>(m_nOffset);
	m_pGrid->SelectBlock(static_cast<int>(nRow0) - nOffset, nCol0, static_cast<int>(nLastRow) - nOffset, nLastCol);
	m_pGrid->ForceRefresh();
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CTableGrid::ClearCells
// [機能]	選択している編集できるセルを空にする
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CTableGrid::ClearCells()
{
	int64_t	nRow0 = 0, nRow1 = 0;
	int		nCol0 = 0, nCol1 = 0;
	if (!m_pEditor || !GetSelection(nRow0, nCol0, nRow1, nCol1))
	{
		return;
	}
	CommitEdit();
	// 選択を囲む範囲を順に調べる-------------------------------------------------------------------
	for (int64_t nRow = nRow0; nRow <= nRow1; ++nRow)
	{
		for (int nCol = nCol0; nCol <= nCol1; ++nCol)
		{
			const int	nGridRow	= static_cast<int>(nRow - (nRow >= m_pTable->GetFixedRows() ? m_nOffset : 0));
			// 離れた範囲を選んでいるときは、間のセルを消さない
			if (m_pGrid->GetSelectedBlocks().begin() == m_pGrid->GetSelectedBlocks().end()
				|| m_pGrid->IsInSelection(nGridRow, nCol))
			{
				SetCell(nRow, nCol, wxString());
			}
		}
	}
	m_pGrid->ForceRefresh();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CTableGrid::OnKey
// [機能]	表のキー操作を処理する
// [引数]	event	: キーのイベント
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CTableGrid::OnKey(wxKeyEvent& event)
{
	const int	nKey	= event.GetKeyCode();
	const bool	bReturn	= nKey == WXK_RETURN || nKey == WXK_NUMPAD_ENTER;
	// Tab キー=====================================================================================
	if (nKey == WXK_TAB)
	{
		// Tab はセルの移動に使わず、次の部品へ移る。編集中だけは隣のセルの編集に移る(旧版と同じ)
		if (m_pGrid->IsCellEditControlShown())
		{
			m_pGrid->MoveEdit(event.ShiftDown() ? WXK_LEFT : WXK_RIGHT);
		}
		else
		{
			m_pGrid->Navigate(event.ShiftDown() ? wxNavigationKeyEvent::IsBackward : wxNavigationKeyEvent::IsForward);
		}
		return;
	}
	// 編集中のキー=================================================================================
	if (m_pGrid->IsCellEditControlShown())
	{
		if (bReturn && !event.ControlDown())
		{
			m_pGrid->DisableCellEditControl();		// 現在セルは動かない
			return;
		}
		event.Skip();
		return;
	}
	// 選択と移動のキー=============================================================================
	const bool	bArrow	= nKey == WXK_LEFT || nKey == WXK_RIGHT || nKey == WXK_UP || nKey == WXK_DOWN;
	const bool	bMove	= bArrow || nKey == WXK_HOME || nKey == WXK_END || nKey == WXK_PAGEUP || nKey == WXK_PAGEDOWN;
	if (nKey == 'A' && event.ControlDown())
	{
		m_pGrid->SelectAll();
	}
	else if ((bMove || (nKey == WXK_SPACE && event.GetModifiers() != wxMOD_NONE)) && !m_pGrid->HasCursor())
	{
		// 現在セルがなければ何もしない(旧版と同じ)
	}
	else if (event.ShiftDown() && (nKey == WXK_UP || nKey == WXK_LEFT))
	{
		// 矢印で選択を見出しへ広げない
		bool	bEdge	= false;
		for (const wxGridBlockCoords& block : m_pGrid->GetSelectedBlocks())
		{
			bEdge = nKey == WXK_UP
				? block.GetTopRow() == m_pGrid->GetFixedRows() && block.GetBottomRow() == m_pGrid->GetGridCursorRow()
				: block.GetLeftCol() == m_pGrid->GetFixedCols() && block.GetRightCol() == m_pGrid->GetGridCursorCol();
		}
		if (!bEdge)
		{
			event.Skip();
		}
	}
	// 編集の開始とチェックの切り替え===============================================================
	else if (bReturn)
	{
		// 現在セルは動かさず、編集できるセルなら編集を始める
		if (m_pGrid->HasCursor() && m_pGrid->CanEnableCellControl())
		{
			m_pGrid->EnableCellEditControl();
		}
	}
	else if (nKey == WXK_SPACE && !event.HasAnyModifiers())
	{
		const int	nCol	= m_pGrid->GetGridCursorCol();
		if (m_pEditor && m_pGrid->HasCursor() && m_pEditor->IsCheck(m_pAdapter->TableRow(m_pGrid->GetGridCursorRow()), nCol))
		{
			Toggle(m_pAdapter->TableRow(m_pGrid->GetGridCursorRow()), nCol);
		}
		else if (m_pEditor)
		{
			event.Skip();		// 空白の入力
		}
	}
	// 削除、切り取り、貼り付け=====================================================================
	else if (m_pEditor && nKey == WXK_DELETE && !event.ControlDown() && !event.ShiftDown())
	{
		ClearCells();
	}
	else if (m_pEditor && nKey == 'X' && event.ControlDown())
	{
		if (CopySelection())
		{
			ClearCells();
		}
	}
	else if (m_pEditor && ((nKey == 'V' && event.ControlDown()) || (nKey == WXK_INSERT && event.ShiftDown())))
	{
		wxString	str;
		if (HsUi().GetClipboard(str))
		{
			Paste(str);
		}
	}
	else
	{
		event.Skip();
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CTableGrid::SetRowHeights
// [機能]	行の高さを設定する
// [引数]	なし
// [戻値]	なし
// [備考]	旧版は、自動調整する行が文字の高さと余白、ほかは文字の高さの1.5倍
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CTableGrid::SetRowHeights()
{
	// 文字の高さから、見出しとデータの行の高さを決める---------------------------------------------
	wxClientDC	dc(m_pGrid);
	dc.SetFont(m_pGrid->GetDefaultCellFont());
	const int	nChar	= dc.GetCharHeight();
	const int	nAuto	= nChar + 2 * m_pGrid->GetTextMargin(dc);
	const int	nNormal	= nChar * 3 / 2;
	const int	nData	= (m_nStyle & AUTO_DATA_ROWS) ? nAuto : nNormal;
	const int	nHeader	= (m_nStyle & AUTO_HEADER_ROWS) ? nAuto : nNormal;
	if (m_pGrid->GetDefaultRowSize() != nData)
	{
		m_pGrid->SetDefaultRowSize(nData, true);
	}
	if (!m_pTable)
	{
		return;
	}
	// 改行を含む見出しの行は高くする---------------------------------------------------------------
	for (int nRow = 0; nRow < std::min(m_pTable->GetFixedRows(), m_pGrid->GetNumberRows()); ++nRow)
	{
		int	nLines	= 1;
		for (int nCol = 0; nCol < std::min(m_pGrid->GetNumberCols(), SAMPLE_COLS); ++nCol)
		{
			nLines = std::max(nLines, static_cast<int>(ToWx(m_pTable->GetText(nRow, nCol)).Freq('\n')) + 1);
		}
		const int	nHeight	= nLines > 1 ? nLines * nChar + FromDIP(6) : nHeader;
		if (m_pGrid->GetRowSize(nRow) != nHeight)
		{
			m_pGrid->SetRowSize(nRow, nHeight);
		}
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CTableGrid::GetPrintRowHeight
// [機能]	印刷に使う行の高さを取得する
// [引数]	nGridRow	: グリッドの行番号
// [戻値]	改行を含む見出しの行は画面の高さ、ほかは wxGrid の元の高さ [px]
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CTableGrid::GetPrintRowHeight(int64_t nGridRow) const
{
	if (m_pTable && nGridRow >= 0 && nGridRow < std::min(m_pTable->GetFixedRows(), m_pGrid->GetNumberRows()))
	{
		const int	nRow	= static_cast<int>(nGridRow);
		for (int nCol = 0; nCol < std::min(m_pGrid->GetNumberCols(), SAMPLE_COLS); ++nCol)
		{
			if (ToWx(m_pTable->GetText(nRow, nCol)).Find('\n') != wxNOT_FOUND)
			{
				return m_pGrid->GetRowSize(nRow);
			}
		}
	}
	return m_nPrintRow;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CTableGrid::GetColTextWidth
// [機能]	見出しと、先頭と末尾の一部の行の文字から列の幅を決める
// [引数]	nCol	: 列番号
//			dc		: 幅を測る描画先
// [戻値]	列の幅 [px]。余白を含み、下限と上限がある
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CTableGrid::GetColTextWidth(int nCol, wxReadOnlyDC& dc)
{
	CTextWidth		width(dc);
	const int		nPad	= FromDIP(12);
	const int64_t	nRows	= m_pTable->GetRows();
	int				nWidth	= FromDIP(30);
	const auto	Measure	= [&](int64_t nRow)
	{
		nWidth = std::max(nWidth, width.Get(ToWx(m_pTable->GetText(nRow, nCol))) + nPad);
	};
	for (int64_t nRow = 0; nRow < std::min<int64_t>(nRows, SAMPLE_HEAD); ++nRow)
	{
		Measure(nRow);
	}
	for (int64_t nRow = std::max<int64_t>(SAMPLE_HEAD, nRows - SAMPLE_TAIL); nRow < nRows; ++nRow)
	{
		Measure(nRow);
	}
	return std::min(nWidth, FromDIP(600));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CTableGrid::FitColumns
// [機能]	指定に応じて列の幅を設定する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CTableGrid::FitColumns()
{
	if (!m_pTable || m_pGrid->GetNumberCols() == 0)
	{
		return;
	}
	wxClientDC	dc(m_pGrid);
	dc.SetFont(m_pGrid->GetDefaultCellFont());
	// 全部を同じ幅にするかと、幅を調べる列の数を決める---------------------------------------------
	const int		nCols		= m_pGrid->GetNumberCols();
	// 旧版の既定の幅。日時などの長い値がある表は、入る幅に広げる
	const int		nDefault	= std::max(dc.GetTextExtent(" XXXXXXXXXXXX ").x,
		dc.GetTextExtent(ToWx(m_pTable->GetWidthSample())).x + FromDIP(12));
	const bool		bAllSame	= (m_nStyle & EMPTY_DEFAULT_WIDTH) && m_pTable->GetRows() <= m_pTable->GetFixedRows();
	const bool		bDataSame	= (m_nStyle & DEFAULT_DATA_WIDTH) != 0;
	const int		nFit		= bAllSame ? 0 : std::min(nCols, bDataSame ? m_pTable->GetFixedCols() : SAMPLE_COLS);
	wxVector<int>	anWidth;
	for (int nCol = 0; nCol < nFit; ++nCol)
	{
		anWidth.push_back(GetColTextWidth(nCol, dc));
	}
	// 列が多いときは、まとめて同じ幅にする---------------------------------------------------------
	// 列が多いときは、まとめて同じ幅にする。1列ずつ設定すると列数の2乗の時間がかかる
	m_pGrid->SetDefaultColSize(bAllSame || bDataSame || anWidth.empty() ? nDefault : anWidth.back(), true);
	for (int nCol = 0; nCol < static_cast<int>(anWidth.size()); ++nCol)
	{
		m_pGrid->SetColSize(nCol, anWidth[static_cast<size_t>(nCol)]);
	}
	// 利用者が変えた列幅を戻す---------------------------------------------------------------------
	if ((m_nStyle & KEEP_WIDTHS) && m_nUserCols == nCols)
	{
		for (size_t i = 0; i < m_anUserCol.size(); ++i)
		{
			m_pGrid->SetColSize(m_anUserCol[i], m_anUserWidth[i]);
		}
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CTableGrid::UpdateNav
// [機能]	行が窓に収まらないときだけ、移動のボタンと表示中の行の説明を出す
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CTableGrid::UpdateNav()
{
	const int64_t	nData	= m_pTable ? std::max<int64_t>(m_pTable->GetRows() - m_pTable->GetFixedRows(), 0) : 0;
	const bool		bShow	= nData > m_nWindowRows;
	if (bShow)
	{
		m_pNavText->SetLabel(wxString::Format(wxString::FromUTF8("%lld ～ %lld 行目を表示(全 %lld 行)"),
			static_cast<long long>(m_nOffset + 1), static_cast<long long>(m_nOffset + m_nWindowRows),
			static_cast<long long>(nData)));
	}
	if (m_pNav->IsShown() != bShow)
	{
		m_pNav->Show(bShow);
		Layout();
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CTableGrid::GetSelection
// [機能]	選択しているセルを囲む範囲を取得する
// [引数]	nRow0	: 最初の行(表の行番号)の格納先
//			nCol0	: 最初の列の格納先
//			nRow1	: 最後の行(表の行番号)の格納先
//			nCol1	: 最後の列の格納先
// [戻値]	true:選択あり、false:選択なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CTableGrid::GetSelection(int64_t& nRow0, int& nCol0, int64_t& nRow1, int& nCol1) const
{
	if (!m_pTable || m_pGrid->GetNumberRows() == 0 || m_pGrid->GetNumberCols() == 0)
	{
		return false;
	}
	int	r0 = -1, c0 = -1, r1 = -1, c1 = -1;
	for (const wxGridBlockCoords& block : m_pGrid->GetSelectedBlocks())
	{
		r0 = r0 < 0 ? block.GetTopRow() : std::min(r0, block.GetTopRow());
		c0 = c0 < 0 ? block.GetLeftCol() : std::min(c0, block.GetLeftCol());
		r1 = std::max(r1, block.GetBottomRow());
		c1 = std::max(c1, block.GetRightCol());
	}
	if (r0 < 0)
	{
		return false;
	}
	nRow0	= m_pAdapter->TableRow(r0);
	nRow1	= m_pAdapter->TableRow(r1);
	nCol0	= c0;
	nCol1	= c1;
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CTableGrid::GetCurrentRow
// [機能]	操作の対象の行を返す
// [引数]	なし
// [戻値]	表の行番号。選択の最初の行、選択がなければ現在のセルの行。どちらもなければ -1
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int64_t CTableGrid::GetCurrentRow() const
{
	int64_t	nRow0 = 0, nRow1 = 0;
	int		nCol0 = 0, nCol1 = 0;
	if (GetSelection(nRow0, nCol0, nRow1, nCol1))
	{
		// 列の見出しで選ぶと見出しの行も含むので、データの行にする
		const int	nFixed	= m_pTable->GetFixedRows();
		return nRow0 < nFixed && nRow1 >= nFixed ? nFixed : nRow0;
	}
	if (!m_pTable || !m_pGrid->HasCursor() || m_pGrid->GetGridCursorRow() >= m_pGrid->GetNumberRows())
	{
		return -1;
	}
	return m_pAdapter->TableRow(m_pGrid->GetGridCursorRow());
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CTableGrid::Copy
// [機能]	範囲をクリップボードへコピーする
// [引数]	nRow0	: 最初の行
//			nCol0	: 最初の列
//			nRow1	: 最後の行
//			nCol1	: 最後の列
// [戻値]	true:成功、false:中止か失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CTableGrid::Copy(int64_t nRow0, int nCol0, int64_t nRow1, int nCol1)
{
	wxString	str;
	return HsCopyTable(this, *m_pTable, nRow0, nCol0, nRow1, nCol1, str) && HsUi().SetClipboard(str);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CTableGrid::CopySelection
// [機能]	選択セルをクリップボードへコピーする
// [引数]	なし
// [戻値]	true:成功、false:選択がないか、中止か失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CTableGrid::CopySelection()
{
	int64_t	nRow0 = 0, nRow1 = 0;
	int		nCol0 = 0, nCol1 = 0;
	return GetSelection(nRow0, nCol0, nRow1, nCol1) && Copy(nRow0, nCol0, nRow1, nCol1);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CTableGrid::CopyAll
// [機能]	表全体をクリップボードへコピーする
// [引数]	bFixed	: true:行列名を含む
// [戻値]	true:成功、false:表がないか、中止か失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CTableGrid::CopyAll(bool bFixed)
{
	if (!m_pTable)
	{
		return false;
	}
	return Copy(bFixed ? 0 : m_pTable->GetFixedRows(), bFixed ? 0 : m_pTable->GetFixedCols(),
		m_pTable->GetRows() - 1, m_pTable->GetCols() - 1);
}
