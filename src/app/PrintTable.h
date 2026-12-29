#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	PrintTable.h
//	目的		:	表の印刷(情報の画面と結果の画面)。旧版のグリッドの印刷と同じく、縮小せず、
//					行と列でページを分け、見出しの行と列を各ページに繰り返す
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include <wx/colour.h>
#include <wx/sharedptr.h>
#include <wx/vector.h>

#include "Printing.h"
#include "core/HsTableText.h"

class CTableGrid;

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	IHsPrintTableクラスの宣言、印刷する表の内容を読むインターフェース
// [備考]	幅と高さは画面の画素(96dpi)の単位で、印刷では1単位を1/72インチにする
//			内容は、印刷とプレビューの間、変えないこと
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class IHsPrintTable
{
public:
	virtual ~IHsPrintTable() = default;

	virtual int64_t		GetRows() const = 0;			// 行の数
	virtual int			GetCols() const = 0;			// 列の数
	virtual int			GetFixedRows() const = 0;		// 見出しの行と列の数
	virtual int			GetFixedCols() const = 0;
	virtual wxString	GetText(int64_t nRow, int nCol) const = 0;	// セルの文字列
	virtual EHsAlign	GetAlign(int64_t nRow, int nCol) const = 0;	// セルの文字の寄せ方
	virtual int			GetColWidth(int nCol) const = 0;		// 0 の列は印刷しない
	//	見出しでない行は、すべて同じ高さ(最初の行の高さ)として扱う
	virtual int			GetRowHeight(int64_t nRow) const = 0;
	//	塗らないセルは無効な色
	virtual wxColour	GetBackColour(int64_t nRow, int nCol) const = 0;
};

//	画面の表(表の全行。画面に出している一部の行に限らない)。呼び出し元が破棄する。grid は残っていること
IHsPrintTable*	HsNewGridPrintTable(CTableGrid& grid);

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsTablePrintoutクラスの宣言、表を行と列でページに分けて印刷する
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsTablePrintout : public CHsPrintout
{
public:
	//	pTable の所有権を受け取る。strTitle はヘッダーの中央に書く
	CHsTablePrintout(IHsPrintTable* pTable, const wxString& strTitle);

	// 同じ内容の新しい印刷を作る
	CHsPrintout*	Clone() const override;

	//	用意した後の、縦と横のページの数
	int64_t			GetRowPages() const		{ return m_nRowPages;	}
	int				GetColPages() const		{ return static_cast<int>(m_anColPage.size());	}
	//	nPage に描く見出しでない行 [nFrom, nTo) と列 [nColFrom, nColTo)
	void			GetPageCells(int64_t nPage, int64_t& nFrom, int64_t& nTo, int& nColFrom, int& nColTo) const;

protected:
	// ページの分け方を決めて、ページ数を返す
	int64_t			Prepare(wxDC& dc, const wxSize& sizePage, const wxSize& sizePpi) override;
	// 1ページを描く
	void			DrawPage(wxDC& dc, int64_t nPage, const wxSize& sizePage, const wxSize& sizePpi) override;

private:
	// 表を共有して作る(Clone 用)
	CHsTablePrintout(const wxSharedPtr<IHsPrintTable>& table, const wxString& strTitle);

	int				ToDot(int nUnit) const;	// 画面の画素の単位をプリンターの画素にする
	// 1つのセルの背景、罫線、文字を描く
	void			DrawCell(wxDC& dc, int64_t nRow, int nCol, const wxRect& rect) const;

	wxSharedPtr<IHsPrintTable>	m_table;		// 印刷する表。複製した印刷と共有する
	wxString					m_strDate;		// 全ページで同じ日時

	// 以下は Prepare で決める。長さは画素
	int				m_nPpi			= 72;		// 縦の解像度
	wxSize			m_sizeChar;					// ヘッダーの文字の平均の幅と高さ
	wxRect			m_rcContent;				// 余白の内側
	wxRect			m_rcBody;					// 表を描く範囲
	int				m_nFixedRows	= 0;		// 繰り返す行の数
	int				m_nFixedCols	= 0;		// 繰り返す列の数
	int				m_nRowHeight	= 1;		// 表の行の高さ
	int64_t			m_nRowsPerPage	= 1;		// 1ページの行の数(繰り返す行を除く)
	int64_t			m_nRowPages		= 1;		// 縦のページの数
	wxVector<int>	m_anColPage;				// 横の各ページの最初の列
};
