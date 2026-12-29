//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	PrintTable.cpp
//	目的		:	表の印刷
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "PrintTable.h"

#include <algorithm>

#include <wx/brush.h>
#include <wx/datetime.h>
#include <wx/font.h>
#include <wx/grid.h>
#include <wx/pen.h>
#include <wx/settings.h>

#include "GraphRenderer.h"
#include "TableGrid.h"

namespace
{
	constexpr int		UNITS_PER_INCH	= 72;		// 表の1単位は 1/72 インチ
	constexpr int		CELL_FONT		= 12;		// 画面の文字(96dpiで9ポイント)
	constexpr int		PAGE_FONT		= 10;		// ヘッダー、フッター、余白の基準
	constexpr int		CELL_PAD		= 3;
	constexpr size_t	MAX_TEXT		= 1000;		// 1つのセルに描く文字数
	constexpr int		MARGIN_X		= 4;		// 余白(文字数)
	constexpr int		MARGIN_Y		= 1;		// 余白(行数)
	constexpr int		HEADER_LINES	= 2;		// ヘッダーの高さ(行数)
	constexpr int		FOOTER_LINES	= 2;		// フッターの高さ(行数)
	constexpr int		GAP_LINES		= 1;		// 表とヘッダー、フッターの間(行数)

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SetPrintFont
	// [機能]	画素数を指定した画面の標準のフォントを DC に設定する
	// [引数]	dc		: 描画先
	//			nPixel	: 文字の大きさ(画素)
	//			bBold	: true:太字
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void SetPrintFont(wxDC& dc, int nPixel, bool bBold)
	{
		wxFont	font	= wxSystemSettings::GetFont(wxSYS_DEFAULT_GUI_FONT);
		if (bBold)
		{
			font.MakeBold();
		}
		HsSetPixelFont(dc, font, nPixel);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	CGridPrintTableクラスの宣言、画面の表を印刷する表として読む
	// [備考]	grid は残っていること
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CGridPrintTable : public IHsPrintTable
	{
	public:
		explicit CGridPrintTable(CTableGrid& grid) : m_grid(grid) {}

		int64_t GetRows() const override	{ return Source() ? Source()->GetRows() : 0;		}
		int GetCols() const override		{ return Source() ? Source()->GetCols() : 0;		}
		int GetFixedRows() const override	{ return Source() ? Source()->GetFixedRows() : 0;	}
		int GetFixedCols() const override	{ return Source() ? Source()->GetFixedCols() : 0;	}

		wxString GetText(int64_t nRow, int nCol) const override
		{
			return Source() ? wxString::FromUTF8(Source()->GetText(nRow, nCol).GetData()) : wxString();
		}
		EHsAlign GetAlign(int64_t nRow, int nCol) const override
		{
			return Source() ? Source()->GetAlign(nRow, nCol) : EHsAlign::Left;
		}
		int GetColWidth(int nCol) const override
		{
			wxGrid&	grid	= m_grid.GetGrid();
			return nCol >= 0 && nCol < grid.GetNumberCols() ? m_grid.ToDIP(grid.GetColSize(nCol)) : 0;
		}
		int GetRowHeight(int64_t nRow) const override
		{
			return m_grid.ToDIP(m_grid.GetPrintRowHeight(nRow));
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CGridPrintTable::GetBackColour
		// [機能]	印刷するセルの背景色を求める
		// [引数]	nRow	: 行番号(表の全行の中)
		//			nCol	: 列番号
		// [戻値]	色。塗らないセルは無効な色
		// [備考]	見出しは網掛け。ほかは、画面で色を付けたセル(編集できないセル)だけ塗る
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		wxColour GetBackColour(int64_t nRow, int nCol) const override
		{
			if (nRow < GetFixedRows() || nCol < GetFixedCols())
			{
				return wxColour(212, 212, 212);
			}
			// 画面に出している行だけ、画面のセルの色を調べる---------------------------------------
			wxGrid&			grid	= m_grid.GetGrid();
			const int64_t	nGrid	= nRow - m_grid.GetOffset();
			if (nGrid < GetFixedRows() || nGrid >= grid.GetNumberRows() || nCol >= grid.GetNumberCols())
			{
				return wxColour();
			}
			const wxColour	colour	= grid.GetCellBackgroundColour(static_cast<int>(nGrid), nCol);
			// 紙の色は、画面の色と別に決める
			return colour == wxSystemSettings::GetColour(wxSYS_COLOUR_3DFACE) ? wxColour(236, 236, 236) : wxColour();
		}

	private:
		const CHsTableText* Source() const	{ return m_grid.GetSource();	}

		CTableGrid&	m_grid;
	};
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsNewGridPrintTable
// [機能]	画面の表を読む IHsPrintTable を作る
// [引数]	grid	: 画面の表。残っていること
// [戻値]	作ったオブジェクト。呼び出し元が破棄する
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
IHsPrintTable* HsNewGridPrintTable(CTableGrid& grid)
{
	return new CGridPrintTable(grid);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsTablePrintout::CHsTablePrintout
// [機能]	表の印刷を作る
// [引数]	pTable		: 印刷する表。所有権を受け取る
//			strTitle	: ヘッダーの中央に書く題名
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsTablePrintout::CHsTablePrintout(IHsPrintTable* pTable, const wxString& strTitle)
	: CHsTablePrintout(wxSharedPtr<IHsPrintTable>(pTable), strTitle)
{
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsTablePrintout::CHsTablePrintout
// [機能]	表を共有する印刷を作り、日時を覚える
// [引数]	table		: 印刷する表
//			strTitle	: 題名
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsTablePrintout::CHsTablePrintout(const wxSharedPtr<IHsPrintTable>& table, const wxString& strTitle)
	: CHsPrintout(strTitle), m_table(table), m_strDate(wxDateTime::Now().Format("%Y/%m/%d %H:%M:%S"))
{
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsTablePrintout::Clone
// [機能]	同じ表と題名の新しい印刷を作る
// [引数]	なし
// [戻値]	作った印刷。呼び出し元が破棄する
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsPrintout* CHsTablePrintout::Clone() const
{
	return new CHsTablePrintout(m_table, GetTitle());
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsTablePrintout::ToDot
// [機能]	1/72 インチの単位の長さを、プリンターの画素にする
// [引数]	nUnit	: 長さ
// [戻値]	画素数。0 以上、INT32_MAX / 4 以下
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CHsTablePrintout::ToDot(int nUnit) const
{
	const int64_t	n	= (static_cast<int64_t>(nUnit) * m_nPpi + UNITS_PER_INCH / 2) / UNITS_PER_INCH;
	return static_cast<int>(std::clamp<int64_t>(n, 0, INT32_MAX / 4));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsTablePrintout::Prepare
// [機能]	余白、表を描く範囲、繰り返す行と列、ページの分け方を決める
// [引数]	dc			: 描画先
//			sizePage	: ページの大きさ(画素)
//			sizePpi		: 解像度
// [戻値]	ページ数。大きすぎる場合は INT64_MAX
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int64_t CHsTablePrintout::Prepare(wxDC& dc, const wxSize& sizePage, const wxSize& sizePpi)
{
	const IHsPrintTable&	table	= *m_table;
	// 基準の文字の大きさ---------------------------------------------------------------------------
	m_nPpi = std::max(sizePpi.y, 1);
	SetPrintFont(dc, ToDot(PAGE_FONT), false);
	const wxString	strSample	= "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";
	m_sizeChar.x	= std::max(dc.GetTextExtent(strSample).x / static_cast<int>(strSample.length()), 1);
	m_sizeChar.y	= std::max(dc.GetCharHeight(), 1);

	// 余白の内側と、表を描く範囲-------------------------------------------------------------------
	const int	cx	= m_sizeChar.x;
	const int	cy	= m_sizeChar.y;
	m_rcContent	= wxRect(MARGIN_X * cx, MARGIN_Y * cy, std::max(sizePage.x - 2 * MARGIN_X * cx, 1),
		std::max(sizePage.y - 2 * MARGIN_Y * cy, 1));
	m_rcBody	= wxRect(m_rcContent.x, m_rcContent.y + (HEADER_LINES + GAP_LINES) * cy, m_rcContent.width,
		std::max(m_rcContent.height - (HEADER_LINES + FOOTER_LINES + 2 * GAP_LINES) * cy, 1));

	// 繰り返す行-----------------------------------------------------------------------------------
	// 見出しだけで用紙が埋まるときは、繰り返さない
	const int64_t	nRows	= table.GetRows();
	const int		nCols	= table.GetCols();
	m_nFixedRows	= static_cast<int>(std::min<int64_t>(table.GetFixedRows(), nRows));
	int64_t	nFixedHeight	= 0;
	for (int i = 0; i < m_nFixedRows && nFixedHeight < m_rcBody.height; ++i)
	{
		nFixedHeight += ToDot(table.GetRowHeight(i));
	}
	if (nFixedHeight >= m_rcBody.height)
	{
		m_nFixedRows	= 0;
		nFixedHeight	= 0;
	}
	// 行の高さと縦のページ数-----------------------------------------------------------------------
	const int64_t	nFirstData	= std::min<int64_t>(table.GetFixedRows(), std::max<int64_t>(nRows - 1, 0));
	m_nRowHeight	= std::max(ToDot(table.GetRowHeight(nFirstData)), 1);
	m_nRowsPerPage	= std::max<int64_t>((m_rcBody.height - nFixedHeight) / m_nRowHeight, 1);
	const int64_t	nData	= std::max<int64_t>(nRows - m_nFixedRows, 0);
	m_nRowPages		= std::max<int64_t>(nData / m_nRowsPerPage + (nData % m_nRowsPerPage != 0 ? 1 : 0), 1);

	// 繰り返す列-----------------------------------------------------------------------------------
	m_nFixedCols	= std::min(table.GetFixedCols(), nCols);
	int64_t	nFixedWidth	= 0;
	for (int i = 0; i < m_nFixedCols && nFixedWidth < m_rcBody.width; ++i)
	{
		nFixedWidth += ToDot(table.GetColWidth(i));
	}
	if (nFixedWidth >= m_rcBody.width)
	{
		m_nFixedCols	= 0;
		nFixedWidth		= 0;
	}
	// 横のページの区切り---------------------------------------------------------------------------
	m_anColPage.clear();
	m_anColPage.push_back(m_nFixedCols);
	int64_t	nWidth	= 0;
	for (int i = m_nFixedCols; i < nCols; ++i)
	{
		const int	w	= ToDot(table.GetColWidth(i));
		if (w > 0 && nWidth > 0 && nWidth + w > m_rcBody.width - nFixedWidth)
		{
			m_anColPage.push_back(i);
			nWidth = 0;
		}
		nWidth += w;
	}

	// ページ数-------------------------------------------------------------------------------------
	const int64_t	nColPages	= static_cast<int64_t>(m_anColPage.size());
	return m_nRowPages > INT64_MAX / nColPages ? INT64_MAX : m_nRowPages * nColPages;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsTablePrintout::GetPageCells
// [機能]	ページに描く見出しでない行と列の範囲を求める
// [引数]	nPage		: ページ番号(1から)
//			nFrom		: 最初の行の出力先
//			nTo			: 終わりの行の出力先(含まない)
//			nColFrom	: 最初の列の出力先
//			nColTo		: 終わりの列の出力先(含まない)
// [戻値]	なし
// [備考]	ページの順は旧版と同じく、同じ行の横のページを続ける
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsTablePrintout::GetPageCells(int64_t nPage, int64_t& nFrom, int64_t& nTo, int& nColFrom, int& nColTo) const
{
	const int64_t	nColPages	= std::max<int64_t>(static_cast<int64_t>(m_anColPage.size()), 1);
	const int64_t	nIndex		= std::max<int64_t>(nPage - 1, 0);
	const int64_t	nRows		= m_table->GetRows();
	const size_t	nColPage	= static_cast<size_t>(nIndex % nColPages);
	nFrom		= std::min(m_nFixedRows + (nIndex / nColPages) * m_nRowsPerPage, nRows);
	nTo			= std::min(nFrom + m_nRowsPerPage, nRows);
	nColFrom	= m_anColPage.empty() ? 0 : m_anColPage[nColPage];
	nColTo		= nColPage + 1 < m_anColPage.size() ? m_anColPage[nColPage + 1] : m_table->GetCols();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsTablePrintout::DrawCell
// [機能]	1つのセルの背景、罫線、文字を描く
// [引数]	dc		: 描画先
//			nRow	: 行番号
//			nCol	: 列番号
//			rect	: セルの矩形(画素)
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsTablePrintout::DrawCell(wxDC& dc, int64_t nRow, int nCol, const wxRect& rect) const
{
	const wxColour	back	= m_table->GetBackColour(nRow, nCol);
	dc.SetBrush(back.IsOk() ? wxBrush(back) : *wxTRANSPARENT_BRUSH);
	dc.DrawRectangle(rect.x, rect.y, rect.width + 1, rect.height + 1);		// 罫線は隣のセルと重ねる

	// 文字列。長すぎる分は切る---------------------------------------------------------------------
	wxString	str	= m_table->GetText(nRow, nCol);
	if (str.empty())
	{
		return;
	}
	if (str.length() > MAX_TEXT)
	{
		str.Truncate(MAX_TEXT);
	}
	// 寄せ方とはみ出しの判定-----------------------------------------------------------------------
	const int		nPad	= ToDot(CELL_PAD);
	const wxRect	rcText(rect.x + nPad, rect.y, std::max(rect.width - 2 * nPad, 0), rect.height);
	const EHsAlign	eAlign	= m_table->GetAlign(nRow, nCol);
	const int		nAlign	= (eAlign == EHsAlign::Right ? wxALIGN_RIGHT
		: eAlign == EHsAlign::Center ? wxALIGN_CENTRE_HORIZONTAL : wxALIGN_LEFT) | wxALIGN_CENTRE_VERTICAL;
	wxCoord	w	= 0;
	wxCoord	h	= 0;
	dc.GetMultiLineTextExtent(str, &w, &h);
	// はみ出すときは、セルで切り取る
	const bool	bClip	= w > rcText.width || h > rcText.height;
	if (bClip)
	{
		dc.SetClippingRegion(rect);
	}
	dc.DrawLabel(str, rcText, nAlign);
	if (bClip)
	{
		dc.DestroyClippingRegion();
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsTablePrintout::DrawPage
// [機能]	ヘッダー、フッター、表の1ページ分を描く
// [引数]	dc		: 描画先
//			nPage	: ページ番号(1から)
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsTablePrintout::DrawPage(wxDC& dc, int64_t nPage, const wxSize&, const wxSize&)
{
	const IHsPrintTable&	table	= *m_table;
	const int		cy		= m_sizeChar.y;
	const wxPen		pen(*wxBLACK, std::max(m_nPpi / 200, 1));
	dc.SetBackgroundMode(wxBRUSHSTYLE_TRANSPARENT);
	dc.SetTextForeground(*wxBLACK);
	dc.SetPen(pen);

	// ヘッダーとフッター
	SetPrintFont(dc, ToDot(PAGE_FONT), true);
	const wxRect	rcHeader(m_rcContent.x, m_rcContent.y, m_rcContent.width, HEADER_LINES * cy);
	dc.DrawLabel(GetTitle(), rcHeader, wxALIGN_CENTRE);
	dc.DrawLabel("MuFTDR2", rcHeader, wxALIGN_RIGHT | wxALIGN_CENTRE_VERTICAL);
	dc.DrawLine(rcHeader.x, rcHeader.y + rcHeader.height, rcHeader.x + rcHeader.width, rcHeader.y + rcHeader.height);
	const wxRect	rcFooter(m_rcContent.x, m_rcContent.y + m_rcContent.height - FOOTER_LINES * cy, m_rcContent.width,
		FOOTER_LINES * cy);
	dc.DrawLine(rcFooter.x, rcFooter.y, rcFooter.x + rcFooter.width, rcFooter.y);
	dc.DrawLabel(wxString::Format("Page %lld of %lld", static_cast<long long>(nPage),
		static_cast<long long>(GetPageCount())), rcFooter, wxALIGN_LEFT | wxALIGN_CENTRE_VERTICAL);
	dc.DrawLabel(m_strDate, rcFooter, wxALIGN_RIGHT | wxALIGN_CENTRE_VERTICAL);

	int64_t	nFrom = 0, nTo = 0;
	int		nColFrom = 0, nColTo = 0;
	GetPageCells(nPage, nFrom, nTo, nColFrom, nColTo);
	SetPrintFont(dc, ToDot(CELL_FONT), false);
	const int	nRight	= m_rcBody.x + m_rcBody.width;
	const int	nBottom	= m_rcBody.y + m_rcBody.height;
	int			y		= m_rcBody.y;
	// 1行を描く。下にはみ出す分は切る
	const auto	DrawRow	= [&](int64_t nRow, int nHeight)
	{
		nHeight = std::min(nHeight, nBottom - y);
		if (nHeight <= 0)
		{
			return;
		}
		int			x		= m_rcBody.x;
		const auto	Columns	= [&](int nFirst, int nEnd)
		{
			for (int nCol = nFirst; nCol < nEnd && x < nRight; ++nCol)
			{
				const int	w	= std::min(ToDot(table.GetColWidth(nCol)), nRight - x);
				if (w > 0)
				{
					DrawCell(dc, nRow, nCol, wxRect(x, y, w, nHeight));
					x += w;
				}
			}
		};
		Columns(0, m_nFixedCols);
		Columns(nColFrom, nColTo);
		y += nHeight;
	};
	// 見出しの行と、このページの行-----------------------------------------------------------------
	for (int i = 0; i < m_nFixedRows; ++i)
	{
		DrawRow(i, ToDot(table.GetRowHeight(i)));
	}
	for (int64_t nRow = nFrom; nRow < nTo; ++nRow)
	{
		DrawRow(nRow, m_nRowHeight);
	}
}
