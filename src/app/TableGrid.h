#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	TableGrid.h
//	目的		:	CHsTableText を wxGrid に表示する。行が多いときは、一部の行だけを窓にして順に表示する。
//					あわせて、表の内容のコピーもここで行う
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include <wx/dynarray.h>
#include <wx/event.h>
#include <wx/panel.h>
#include <wx/scopedptr.h>
#include <wx/string.h>

#include "core/HsTableText.h"

class CHsGridAdapter;
class CHsLookGrid;
class wxButton;
class wxGrid;
class wxGridEvent;
class wxGridSizeEvent;
class wxReadOnlyDC;
class wxStaticText;

// 表の一部(両端を含む)をコピーする。経過を知らせ、中止できる。中止と失敗は false
bool	HsCopyTable(wxWindow* pParent, const CHsTableText& table, int64_t nRow0, int nCol0, int64_t nRow1, int nCol1,
			wxString& strOut);

// コピーの途中かどうか。途中ではデータを入れ替えないこと
bool	HsIsCopying();

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	表の編集のインターフェース。行は表の行番号
// [備考]	チェックボックスの有無などは、実装しなければすべて「なし」になる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class IHsTableEditor
{
public:
	virtual ~IHsTableEditor() = default;
	virtual bool	IsEditable(int64_t nRow, int nCol) const = 0;	// セルを編集できるか
	//	データがない。編集できないセルの色を付けない
	virtual bool	IsBlank() const						{ return false;	}
	//	チェックボックスのセルは、貼り付けでは "0" と "1" だけを受け、削除では変わらない
	virtual bool	IsCheck(int64_t, int) const			{ return false;	}
	virtual bool	IsChecked(int64_t, int) const		{ return false;	}	// チェックが入っているか
	//	編集できるセルだけに呼ぶ。チェックボックスは "1" か空
	virtual void	SetText(int64_t nRow, int nCol, const wxString& str) = 0;
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CTableGridクラスの宣言、CHsTableText を表示する表
//			行が多いときは、一部の行だけを窓にして表示し、ボタンで移動する
//			表示、選択、コピー、編集、貼り付けを受け持つ
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CTableGrid : public wxPanel
{
public:
	//	一度に wxGrid に持たせるデータの行数。行数×行の高さが int を超えないようにする
	static constexpr int64_t	WINDOW_ROWS	= 1000000;

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	ページごとの表示と操作の指定(旧版の各ページの設定)。ビットの組合せで指定する
	//-----------------------------------------------------------------------------------------------------------------
	enum
	{
		AUTO_HEADER_ROWS	= 1,		// 見出しの行は、文字の高さに合わせた低い行
		AUTO_DATA_ROWS		= 2,		// データの行も
		NO_SELECT			= 4,		// セルを選択できない
		KEEP_WIDTHS			= 8,		// 利用者が変えた列幅を、読み直しても残す
		DEFAULT_DATA_WIDTH	= 16,		// 値の列は、自動調整せず同じ幅にする
		EMPTY_DEFAULT_WIDTH	= 32,		// データの行がなければ、全部の列を同じ幅にする
	};

	// 表と移動のボタンを作る
	explicit CTableGrid(wxWindow* pParent);

	//	SetSource の前に呼ぶ
	void					SetStyle(unsigned nStyle);	// ページごとの表示と操作の指定を設定する
	//	印刷に使う行の高さ(画面の行の高さを変える前と同じ)
	int						GetPrintRowHeight(int64_t nGridRow) const;
	//	pTable の所有権を受け取る。参照先が変わったら呼び直すこと
	void					SetSource(CHsTableText* pTable);
	const CHsTableText*		GetSource() const				{ return m_pTable.get();	}
	wxGrid&					GetGrid();	// 中の wxGrid を取得する

	//	表示の窓の先頭(データ部の行番号)
	void					ShowFrom(int64_t nOffset);
	int64_t					GetOffset() const				{ return m_nOffset;			}
	void					SetWindowRows(int64_t nRows);	// 一度に表示する行数を変えて、先頭に戻す

	//	選択しているセル(表の行番号)。なければ false
	bool					GetSelection(int64_t& nRow0, int& nCol0, int64_t& nRow1, int& nCol1) const;
	//	選択の最初の行(選択がなければ現在のセルの行)を、表の行番号で返す。どちらもなければ -1
	int64_t					GetCurrentRow() const;
	//	選択セル、または表全体をクリップボードへ。bFixed は行列名を含むか
	bool					CopySelection();
	bool					CopyAll(bool bFixed);

	//	pEditor は所有しない。SetSource の前に呼ぶ
	void					SetEditor(IHsTableEditor* pEditor);
	//	編集中のセルを確定する
	void					CommitEdit();
	//	表の内容を読み直す。選択は保つ。表の行数と列数が変わらないときに使う
	void					Reread();
	//	選択の左上(なければカーソル)から貼り付ける。行は改行、列はタブかカンマで分ける(旧版と同じ)
	bool					Paste(const wxString& strText);
	//	選択している編集できるセルを空にする
	void					ClearCells();
	void					Toggle(int64_t nRow, int nCol);	// チェックボックスのセルを切り替える

private:
	void					ResetGrid();												// 行数と列数を合わせて表示し直す
	void					FitColumns();												// 列幅を調整する
	void					SetRowHeights();											// 行の高さを設定する
	int						GetColTextWidth(int nCol, wxReadOnlyDC& dc);				// 列の文字列に合わせた幅
	void					UpdateNav();												// 行の移動のボタンと説明の表示を更新する
	bool					Copy(int64_t nRow0, int nCol0, int64_t nRow1, int nCol1);	// 範囲をクリップボードへコピーする
	void					SetCell(int64_t nRow, int nCol, const wxString& str);		// 貼り付けと削除で1つのセルに値を入れる
	// キーと表のイベント
	void					OnKey(wxKeyEvent& event);
	void					OnSelectCell(wxGridEvent& event);
	void					OnLeftClick(wxGridEvent& event);
	void					OnRightClick(wxGridEvent& event);
	void					OnColSize(wxGridSizeEvent& event);
	//	表の中の窓(固定の行と列は別の窓)のマウス
	void					BindMouse();
	wxPoint		ToTablePos(const wxWindow* pWnd, const wxPoint& posGrid) const;
	void					OnMouse(wxMouseEvent& event);
	//	列の境目がある位置なら、その列。なければ -1
	int						ColumnEdgeAt(int x) const;
	// 見出しを選ぶ
	void					SelectHeader(int nRow, int nCol, bool bAdd);
	void					SelectCurrent();	// 現在セルを選択にする

	wxScopedPtr<CHsTableText>	m_pTable;	// 表示する表。このクラスが所有する
	// 子ウィンドウとテーブルはwxが破棄する
	CHsGridAdapter*				m_pAdapter		= nullptr;		// グリッドが参照するテーブル
	CHsLookGrid*				m_pGrid			= nullptr;		// 表の部品
	wxPanel*					m_pNav			= nullptr;		// 行の移動のボタンの欄
	wxStaticText*				m_pNavText		= nullptr;		// 表示中の行の説明
	int64_t						m_nOffset		= 0;			// 表示の窓の先頭(データ部の行番号)
	int64_t						m_nWindowRows	= WINDOW_ROWS;	// 一度に表示するデータの行数
	unsigned					m_nStyle		= 0;			// ページごとの表示と操作の指定
	int							m_nPrintRow		= 0;		// wxGrid の元の行の高さ
	//	列の見出しのドラッグ(-1 はなし)と、見出しを選んだ起点
	int							m_nDragCol		= -1;
	int							m_nDragRow		= -1;	// 行の見出しのドラッグの起点の行(-1 はなし)
	//	利用者が変えた列幅
	wxArrayInt					m_anUserCol;				// 利用者が幅を変えた列
	wxArrayInt					m_anUserWidth;				// その列の幅 [px]
	int							m_nUserCols		= 0;		// 幅を覚えたときの列の数
	IHsTableEditor*				m_pEditor		= nullptr;	// 所有しない
};
