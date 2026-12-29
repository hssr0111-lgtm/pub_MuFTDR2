#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	DlgGrid.h
//	目的		:	ダイアログの中の表。旧版の表(MFCGridCtrl)と同じ見た目と、セルの入力の部品
//	作成		:	2026/12/24	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <wx/arrstr.h>
#include <wx/dynarray.h>
#include <wx/grid.h>

//	色の列のセルを、Shift と Ctrl を押さずに押して、同じセルで離した。呼び出し側は色の選択を開く
wxDECLARE_EVENT(wxEVT_HS_GRID_COLOUR_CLICK, wxGridEvent);
//	貼り付けで色のセルの色が変わった。新しい色はセルの背景色で、呼び出し側は設定の値に写す
wxDECLARE_EVENT(wxEVT_HS_GRID_COLOUR_PASTE, wxGridEvent);

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsDlgGridクラスの宣言、ダイアログの中の表
//			見出しは普通の文字の立体の枠で、現在の行と列を強調しない。余白は濃い灰色
//			列の見出しは、SetGroup で2段にできる(組に入らない列は2段分の高さになる)
//			Ctrl+C(Ctrl+Insert)でコピー、Ctrl+V(Shift+Insert)で貼り付ける
//			Delete で文字と数値のセルを消去し、Ctrl+X(Shift+Delete)で切り取る
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsDlgGrid : public wxGrid
{
public:
	// コンストラクター
	CHsDlgGrid(wxWindow* pParent, wxWindowID nId);

	//	CreateGrid の代わりに呼ぶ。行は後から増減してよい
	void	Make(int nRows, int nCols);
	//	列の数を変える。増えた列は文字の列。組がある表には使わない
	void	SetColCount(int nCols);
	//	nFirst から nCount 列の上に、共通の見出しを付ける。下の段は各列の見出し
	void	SetGroup(int nFirst, int nCount, const wxString& strTitle);

	void	SetColAlign(int nCol, int nAlign);	// 列の文字の横の寄せ(wxALIGN_LEFT など)を指定する
	//	見出しと同じ見た目の、入力できない列(旧版の固定の列)
	void	SetFixedColumn(int nCol);
	//	数値の列。入力できる文字と範囲を制限する(旧版の CHsGridCellNumeric)。
	//	nDecimal は 0(整数) か -1(実数)。下限 >= 上限なら範囲の制限をしない
	void	SetNumberColumn(int nCol, int nDecimal, double dMin = 0.0, double dMax = -1.0);
	//	セル内のドロップダウンの列。選ぶと wxEVT_GRID_CELL_CHANGED が出る
	void	SetChoiceColumn(int nCol, const wxArrayString& astrItem);
	//	色の列。値は持たず、SetColourCell で塗る。押されたときの処理は呼び出し側
	void	SetColourColumn(int nCol);
	//	色はセルの背景色で持つ。bEnable が false なら、周りを入力不可の色にする
	void	SetColourCell(int nRow, int nCol, const wxColour& colour, bool bEnable = true);
	//	入力不可(読み取り専用で灰色)にする。戻すときは true
	void	EnableCell(int nRow, int nCol, bool bEnable);

	//	文字の列のうち、貼り付けでカンマを区切りにしない列(名前や説明の列)
	void	SetTextColumn(int nCol);

	//	列の幅を、見出し、値、選択肢の長いものに合わせる
	void	FitColumns();

	//	選択の範囲(なければ現在のセル)をクリップボードへ写す。写すものがなければ false
	bool	CopyCells();
	//	クリップボードの文字列を貼り付ける。入力できる表でないか、貼るものがなければ false
	bool	PasteCells();
	//	選択の範囲(なければ現在のセル)の文字と数値のセルを空にする。入力できる表でないか、セルがなければ false
	bool	ClearCells();
	//	コピーして、写せたら ClearCells で消去する。写せなければ false
	bool	CutCells();

protected:
	// 列の見出し、行の見出し、左上の角を、立体の枠で描く
	void	DrawColLabel(wxDC& dc, int nCol) override;
	void	DrawRowLabel(wxDC& dc, int nRow) override;
	void	DrawCornerLabel(wxDC& dc) override;

private:
	int		ButtonWidth() const;																			// ドロップダウンのボタンの幅
	void	DrawHeader(wxDC& dc, const wxRect& rect, const wxString& strText, int nAlign);					// 見出し1個分の枠と文字を描く
	void	SetColumnAttr(int nCol, int nAlign, wxGridCellRenderer* pRenderer, wxGridCellEditor* pEditor);	// 列の寄せ、描画、編集の部品を属性として設定する
	// ドロップダウンのボタンと、色のセルを押したときのイベント
	void	OnCellClick(wxGridEvent& event);
	// 色のセルを離したときのイベント
	void	OnGridLeftUp(wxMouseEvent& event);
	// コピー、貼り付け、消去、切り取りのキー
	void	OnClipKey(wxKeyEvent& event);

	bool		IsColourCell(int nRow, int nCol) const;								// 色の見本のセルか
	bool		IsCheckCell(int nRow, int nCol) const;								// チェックのセルか
	wxString	CellText(int nRow, int nCol) const;									// コピーする文字
	bool		Accepts(int nRow, int nCol, const wxString& str) const;				// 貼り付ける文字が列に合うか
	size_t		FieldLength(int nRow, int nCol, const wxString& strField) const;		// タブで区切った欄のうち、このセルの分の長さ
	// 貼り付けの値を1つのセルに入れる。bClear は消去(str は空)
	void		PutCell(int nRow, int nCol, const wxString& str, bool bClear = false);

	wxArrayString	m_astrGroup;		// 組の見出し
	wxArrayInt		m_anGroup;			// 列ごとの組の番号。組でなければ -1
	wxArrayInt		m_anItemWidth;		// 列ごとの一番長い選択肢の幅。ドロップダウンでなければ -1
	wxArrayInt		m_anKeepComma;		// 列ごとの指定。1 なら貼り付けでカンマを区切りにしない
	int				m_nPressRow	= -1;	// 押したままの色のセルの行。なければ -1
	int				m_nPressCol	= -1;	// 押したままの色のセルの列
};
