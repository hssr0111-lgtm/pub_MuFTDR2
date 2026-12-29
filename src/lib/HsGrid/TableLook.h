#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	TableLook.h
//	目的		:	表の見た目と編集中のキー(旧版の CGridCtrl に合わせる)
//	作成		:	2026/12/24	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <wx/grid.h>

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsLookGridクラスの宣言、先頭の行と列を見出しにする表
//			見出し、現在セル、編集中のキーを旧版の CGridCtrl に合わせる
// [備考]	現在セルは、利用者がセルを指すまで無い
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsLookGrid : public wxGrid
{
public:
	// 表の部品を作る
	explicit CHsLookGrid(wxWindow* pParent);

	void		SetFixed(int nRows, int nCols)		{ m_nFixedRows = nRows; m_nFixedCols = nCols;	}				// 見出しの行と列の数を設定する
	int			GetFixedRows() const				{ return m_nFixedRows;	}										// 見出しの行の数
	int			GetFixedCols() const				{ return m_nFixedCols;	}										// 見出しの列の数
	bool		IsFixedCell(int nRow, int nCol) const	{ return nRow < m_nFixedRows || nCol < m_nFixedCols;	}	// 見出しのセルか

	bool		HasCursor() const					{ return m_bCursor;		}	// 現在セルを表示しているか
	void		SetCursorShown(bool bShow);										// 現在セルの表示を切り替える
	//	現在セルの行と列の見出しと、現在セルを描き直す
	void		RefreshCursorMarks();

	//	文字の左右の余白(空白1文字の幅)
	int			GetTextMargin(wxReadOnlyDC& dc) const;
	//	チェックの四角(クリックを受ける範囲)
	wxRect		GetCheckRect(wxReadOnlyDC& dc, const wxRect& rectCell) const;

	//	編集を確定して、キーの向きの隣のセルへ移り、続けて編集する(旧版と同じ)
	void		MoveEdit(int nKey);

	//	属性に設定する。呼び出し側が DecRef する
	static wxGridCellRenderer*	NewRenderer(bool bCheck);
	wxGridCellEditor*			NewEditor();

protected:
	// 現在セルの枠を描く
	void		DrawCellHighlight(wxDC& dc, const wxGridCellAttr* pAttr) override;

private:
	int			m_nFixedRows	= 0;		// 見出しの行の数
	int			m_nFixedCols	= 0;		// 見出しの列の数
	bool		m_bCursor		= false;	// 現在セルを表示している
};
