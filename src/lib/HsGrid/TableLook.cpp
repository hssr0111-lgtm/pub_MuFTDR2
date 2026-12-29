//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	TableLook.cpp
//	目的		:	表の見た目と編集中のキー
//	作成		:	2026/12/24	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "lib/HsGrid/TableLook.h"

#include <algorithm>

#include <wx/dc.h>
#include <wx/renderer.h>
#include <wx/settings.h>
#include <wx/textctrl.h>

namespace
{
	constexpr int	CHECK_DIP	= 17;		// 旧版の四角の大きさ(スクロールバーの幅)

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SysColour
	// [機能]	システムの色を取得する
	// [引数]	nIndex	: システムの色の番号
	// [戻値]	色
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxColour SysColour(wxSystemColour nIndex)
	{
		return wxSystemSettings::GetColour(nIndex);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	HLine
	// [機能]	水平の線を引く。端の点も描く
	// [引数]	dc	: 描画先
	//			x0	: 左端のX座標 [px]
	//			x1	: 右端のX座標 [px]
	//			y	: Y座標 [px]
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void HLine(wxDC& dc, int x0, int x1, int y)	{ dc.DrawLine(x0, y, x1 + 1, y);	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	VLine
	// [機能]	垂直の線を引く。端の点も描く
	// [引数]	dc	: 描画先
	//			x	: X座標 [px]
	//			y0	: 上端のY座標 [px]
	//			y1	: 下端のY座標 [px]
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void VLine(wxDC& dc, int x, int y0, int y1)	{ dc.DrawLine(x, y0, x, y1 + 1);	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	セルの描画。見出しの立体の枠、罫線、チェックボックス、文字を描く
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CHsCellRenderer : public wxGridCellRenderer
	{
	public:
		// 描くのがチェックボックスかを指定して作る
		explicit CHsCellRenderer(bool bCheck) : m_bCheck(bCheck) {}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CHsCellRenderer::Draw
		// [機能]	セルを1つ描く
		// [引数]	grid		: 表の部品(CHsLookGrid であること)
		//			attr		: セルの属性
		//			dc			: 描画先
		//			rect		: セルの範囲 [px]
		//			nRow		: グリッドの行番号
		//			nCol		: 列番号
		//			bSelected	: true:選択中
		// [戻値]	なし
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void Draw(wxGrid& grid, wxGridCellAttr& attr, wxDC& dc, const wxRect& rect, int nRow, int nCol,
			bool bSelected) override
		{
			const CHsLookGrid&	look	= static_cast<const CHsLookGrid&>(grid);
			const bool			bFixed	= look.IsFixedCell(nRow, nCol);
			// 背景---------------------------------------------------------------------------------
			// 選択の色は、表にフォーカスがなくても同じ
			dc.SetPen(*wxTRANSPARENT_PEN);
			dc.SetBrush(bSelected ? SysColour(wxSYS_COLOUR_HIGHLIGHT) : attr.GetBackgroundColour());
			dc.DrawRectangle(rect);

			// 見出しは立体の枠、ほかは右と下の罫線-------------------------------------------------
			wxRect	rectIn	= rect;
			if (bFixed)
			{
				// 現在セルと同じ行と列の見出しは、へこんだ枠
				const bool	bMark	= look.HasCursor()
					&& (nRow == look.GetGridCursorRow() || nCol == look.GetGridCursorCol());
				const wxPen	penTop(SysColour(bMark ? wxSYS_COLOUR_3DDKSHADOW : wxSYS_COLOUR_3DHIGHLIGHT));
				const wxPen	penBottom(SysColour(bMark ? wxSYS_COLOUR_3DLIGHT : wxSYS_COLOUR_3DDKSHADOW));
				dc.SetPen(penTop);
				HLine(dc, rect.x, rect.GetRight(), rect.y);
				VLine(dc, rect.x, rect.y, rect.GetBottom());
				dc.SetPen(penBottom);
				VLine(dc, rect.GetRight(), rect.y, rect.GetBottom());
				HLine(dc, rect.x, rect.GetRight(), rect.GetBottom());
				rectIn.Deflate(1);
			}
			else
			{
				dc.SetPen(wxPen(grid.GetGridLineColour()));
				VLine(dc, rect.GetRight(), rect.y, rect.GetBottom());
				HLine(dc, rect.x, rect.GetRight(), rect.GetBottom());
				rectIn.width--;
				rectIn.height--;
			}

			// チェックボックス---------------------------------------------------------------------
			if (m_bCheck)
			{
				const wxRect	box		= look.GetCheckRect(dc, rect);
				wxWindow*		pWnd	= grid.GetGridWindow();
				const wxSize	size	= wxRendererNative::Get().GetCheckBoxSize(pWnd);
				wxRect			rectBox(size);
				wxRendererNative::Get().DrawCheckBox(pWnd, dc, rectBox.CentreIn(box),
					grid.GetCellValue(nRow, nCol) == "1" ? wxCONTROL_CHECKED : 0);
				return;
			}
			// 文字の揃えと色を決めて描く-----------------------------------------------------------
			const wxString	str	= grid.GetCellValue(nRow, nCol);
			if (str.empty())
			{
				return;
			}
			int	nHorz	= wxALIGN_LEFT;
			int	nVert	= wxALIGN_CENTRE;
			attr.GetAlignment(&nHorz, &nVert);
			if (bFixed && str.Find('\n') != wxNOT_FOUND)
			{
				nVert = wxALIGN_TOP;		// 多段の見出しは上詰め
			}
			dc.SetFont(attr.GetFont());
			dc.SetTextForeground(bSelected ? SysColour(wxSYS_COLOUR_HIGHLIGHTTEXT) : attr.GetTextColour());
			dc.SetBackgroundMode(wxBRUSHSTYLE_TRANSPARENT);
			const int	nMargin	= look.GetTextMargin(dc);
			rectIn.x += nMargin - 1;			// DrawTextRectangle が1ドット内側に描く
			rectIn.width -= 2 * (nMargin - 1);
			const wxDCClipper	clip(dc, rect);
			grid.DrawTextRectangle(dc, str, rectIn, nHorz, nVert);
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CHsCellRenderer::GetPreferredSize
		// [機能]	文字列に余白を加えた大きさを求める
		// [引数]	grid	: 表の部品(CHsLookGrid であること)
		//			attr	: セルの属性
		//			dc		: 大きさを測る描画先
		//			nRow	: グリッドの行番号
		//			nCol	: 列番号
		// [戻値]	大きさ [px]
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		wxSize GetPreferredSize(wxGrid& grid, wxGridCellAttr& attr, wxReadOnlyDC& dc, int nRow, int nCol) override
		{
			dc.SetFont(attr.GetFont());
			wxCoord	w = 0, h = 0;
			dc.GetMultiLineTextExtent(grid.GetCellValue(nRow, nCol), &w, &h);
			const int	nMargin	= static_cast<const CHsLookGrid&>(grid).GetTextMargin(dc);
			return wxSize(w + 4 * nMargin, h + 2 * nMargin);
		}

		// 同じ設定の描画の部品を作る
		wxGridCellRenderer* Clone() const override	{ return new CHsCellRenderer(m_bCheck);	}

	private:
		bool	m_bCheck;	// チェックボックスを描く
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	セルの文字の編集。矢印キーで確定して隣へ移る
	//			文字の入力やキーで始めた編集は矢印だけで移り、クリックで始めた編集は Ctrl と一緒のときだけ移る
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CHsCellEditor : public wxGridCellTextEditor
	{
	public:
		// 編集を確定して移るときに使う表を指定して作る
		explicit CHsCellEditor(CHsLookGrid* pGrid) : m_pGrid(pGrid) {}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CHsCellEditor::Create
		// [機能]	入力欄を作り、キーのイベントを登録する
		// [引数]	pParent		: 親ウィンドウ
		//			nId			: 入力欄の ID
		//			pHandler	: 入力欄に足すイベントの処理先
		// [戻値]	なし
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void Create(wxWindow* pParent, wxWindowID nId, wxEvtHandler* pHandler) override
		{
			wxGridCellTextEditor::Create(pParent, nId, pHandler);
			GetWindow()->Bind(wxEVT_KEY_DOWN, &CHsCellEditor::OnKey, this);
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CHsCellEditor::BeginEdit
		// [機能]	編集を始める。クリックで始めた印は消しておく
		// [引数]	nRow	: グリッドの行番号
		//			nCol	: 列番号
		//			pGrid	: 表の部品
		// [戻値]	なし
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void BeginEdit(int nRow, int nCol, wxGrid* pGrid) override
		{
			m_bByClick = false;
			wxGridCellTextEditor::BeginEdit(nRow, nCol, pGrid);
		}
		void StartingClick() override				{ m_bByClick = true;	}					// クリックで始めた編集
		wxGridCellEditor* Clone() const override	{ return new CHsCellEditor(m_pGrid);	}	// 同じ設定の編集の部品を作る

	private:
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CHsCellEditor::OnKey
		// [機能]	矢印と PageUp、PageDown で、編集を確定して隣へ移る
		// [引数]	event	: キーのイベント
		// [戻値]	なし
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void OnKey(wxKeyEvent& event)
		{
			const int	nKey	= event.GetKeyCode();
			const bool	bArrow	= nKey == WXK_LEFT || nKey == WXK_RIGHT || nKey == WXK_UP || nKey == WXK_DOWN
				|| nKey == WXK_PAGEUP || nKey == WXK_PAGEDOWN;
			if (bArrow && (!m_bByClick || event.ControlDown()))
			{
				m_pGrid->MoveEdit(nKey);
				return;
			}
			event.Skip();
		}

		CHsLookGrid*	m_pGrid;				// 編集している表
		bool			m_bByClick	= false;	// クリックで始めた編集か
	};
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsLookGrid::CHsLookGrid
// [機能]	表の部品を作る
// [引数]	pParent	: 親ウィンドウ
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsLookGrid::CHsLookGrid(wxWindow* pParent)
	: wxGrid(pParent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxWANTS_CHARS | wxBORDER_SUNKEN)
{
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsLookGrid::NewRenderer
// [機能]	セルの描画の部品を作る
// [引数]	bCheck	: true:チェックボックス
// [戻値]	描画の部品。属性に設定するか、DecRef する
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxGridCellRenderer* CHsLookGrid::NewRenderer(bool bCheck)
{
	return new CHsCellRenderer(bCheck);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsLookGrid::NewEditor
// [機能]	セルの編集の部品を作る
// [引数]	なし
// [戻値]	編集の部品。属性に設定するか、DecRef する
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxGridCellEditor* CHsLookGrid::NewEditor()
{
	return new CHsCellEditor(this);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsLookGrid::GetTextMargin
// [機能]	文字の左右の余白を求める(空白1文字の幅)
// [引数]	dc	: 幅を測る描画先
// [戻値]	余白 [px]。2 以上
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CHsLookGrid::GetTextMargin(wxReadOnlyDC& dc) const
{
	return std::max<int>(dc.GetTextExtent(" ").x, 2);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsLookGrid::GetCheckRect
// [機能]	チェックの四角(クリックを受ける範囲)を求める
// [引数]	dc			: 余白を測る描画先
//			rectCell	: セルの範囲
// [戻値]	四角の範囲 [px]
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxRect CHsLookGrid::GetCheckRect(wxReadOnlyDC& dc, const wxRect& rectCell) const
{
	const int	nSize	= FromDIP(CHECK_DIP);
	return wxRect(rectCell.x + GetTextMargin(dc), rectCell.y + (rectCell.height - nSize) / 2, nSize, nSize);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsLookGrid::SetCursorShown
// [機能]	現在セルの表示を切り替える
// [引数]	bShow	: true:表示する
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsLookGrid::SetCursorShown(bool bShow)
{
	if (m_bCursor != bShow)
	{
		m_bCursor = bShow;
		RefreshCursorMarks();
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsLookGrid::RefreshCursorMarks
// [機能]	現在セルと、その行と列の見出しを描き直す
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsLookGrid::RefreshCursorMarks()
{
	const int	nRow	= GetGridCursorRow();
	const int	nCol	= GetGridCursorCol();
	if (nRow < 0 || nCol < 0 || nRow >= GetNumberRows() || nCol >= GetNumberCols())
	{
		return;
	}
	RefreshBlock(nRow, nCol, nRow, nCol);
	for (int i = 0; i < std::min(m_nFixedRows, GetNumberRows()); ++i)
	{
		RefreshBlock(i, nCol, i, nCol);
	}
	for (int i = 0; i < std::min(m_nFixedCols, GetNumberCols()); ++i)
	{
		RefreshBlock(nRow, i, nRow, i);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsLookGrid::DrawCellHighlight
// [機能]	現在セルに1ドットの枠を描く。表にフォーカスがなくても表示する
// [引数]	dc	: 描画先
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsLookGrid::DrawCellHighlight(wxDC& dc, const wxGridCellAttr*)
{
	const int	nRow	= GetGridCursorRow();
	const int	nCol	= GetGridCursorCol();
	if (!m_bCursor || GetColWidth(nCol) <= 0 || GetRowHeight(nRow) <= 0)
	{
		return;
	}
	wxRect	rect	= CellToRect(nRow, nCol);
	rect.width--;
	rect.height--;
	dc.SetPen(wxPen(SysColour(IsInSelection(nRow, nCol) ? wxSYS_COLOUR_HIGHLIGHTTEXT : wxSYS_COLOUR_WINDOWTEXT)));
	dc.SetBrush(*wxTRANSPARENT_BRUSH);
	dc.DrawRectangle(rect);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsLookGrid::MoveEdit
// [機能]	編集を確定して、キーの向きの隣のセルへ移り、続けて編集する(旧版と同じ)
// [引数]	nKey	: キーコード(矢印、PageUp、PageDown)
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsLookGrid::MoveEdit(int nKey)
{
	// 編集の確定-----------------------------------------------------------------------------------
	if (IsCellEditControlEnabled())
	{
		DisableCellEditControl();
	}
	// 移る先を決める。見出しと表の外へは出ない-----------------------------------------------------
	const int	nPage	= std::max(GetGridWindow()->GetClientSize().y / std::max(GetDefaultRowSize(), 1) - 1, 1);
	int			nRow	= GetGridCursorRow();
	int			nCol	= GetGridCursorCol();
	switch (nKey)
	{
	case WXK_UP:		--nRow;			break;
	case WXK_DOWN:		++nRow;			break;
	case WXK_LEFT:		--nCol;			break;
	case WXK_RIGHT:		++nCol;			break;
	case WXK_PAGEUP:	nRow -= nPage;	break;
	case WXK_PAGEDOWN:	nRow += nPage;	break;
	default:			break;
	}
	nRow	= std::clamp(nRow, std::min(m_nFixedRows, GetNumberRows() - 1), GetNumberRows() - 1);
	nCol	= std::clamp(nCol, std::min(m_nFixedCols, GetNumberCols() - 1), GetNumberCols() - 1);
	// 移って編集を始める---------------------------------------------------------------------------
	MakeCellVisible(nRow, nCol);
	SetGridCursor(nRow, nCol);
	SetFocus();
	// 前の入力欄のキーの処理とフォーカスの移動が終わってから、続けて編集する
	CallAfter([this]
	{
		if (!IsCellEditControlEnabled() && CanEnableCellControl())
		{
			EnableCellEditControl();
		}
	});
}
