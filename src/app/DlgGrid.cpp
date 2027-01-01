//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	DlgGrid.cpp
//	目的		:	ダイアログの中の表
//	作成		:	2026/12/24	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "DlgGrid.h"

#include <algorithm>
#include <cmath>

#include <wx/combobox.h>
#include <wx/dc.h>
#include <wx/dcclient.h>
#include <wx/generic/grideditors.h>
#include <wx/renderer.h>
#include <wx/settings.h>

#include "Dialogs.h"
#include "UiHost.h"

wxDEFINE_EVENT(wxEVT_HS_GRID_COLOUR_CLICK, wxGridEvent);
wxDEFINE_EVENT(wxEVT_HS_GRID_COLOUR_PASTE, wxGridEvent);

namespace
{
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SysColour
	// [機能]	システムの色を取得する
	// [引数]	eColour	: 色の種類
	// [戻値]	色
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxColour SysColour(wxSystemColour eColour)
	{
		return wxSystemSettings::GetColour(eColour);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	DrawEdge
	// [機能]	旧版の固定セルの立体の枠を描く。上と左が明るく、下と右が暗い
	// [引数]	dc		: 描画先
	//			rect	: 枠を付ける範囲
	//			bSunken	: true:くぼんだ枠(明暗を逆にする)
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void DrawEdge(wxDC& dc, const wxRect& rect, bool bSunken = false)
	{
		const wxColour	light	= SysColour(wxSYS_COLOUR_3DHIGHLIGHT);
		const wxColour	dark	= SysColour(wxSYS_COLOUR_3DDKSHADOW);
		dc.SetPen(wxPen(bSunken ? dark : light));
		dc.DrawLine(rect.GetLeft(), rect.GetTop(), rect.GetRight(), rect.GetTop());
		dc.DrawLine(rect.GetLeft(), rect.GetTop(), rect.GetLeft(), rect.GetBottom());
		dc.SetPen(wxPen(bSunken ? light : dark));
		dc.DrawLine(rect.GetLeft(), rect.GetBottom(), rect.GetRight() + 1, rect.GetBottom());
		dc.DrawLine(rect.GetRight(), rect.GetTop(), rect.GetRight(), rect.GetBottom() + 1);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	CHsNumberCellEditorクラスの宣言、数値のセルエディター
	//			部品は旧版と同じ CHsNumberText
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CHsNumberCellEditor : public wxGridCellTextEditor
	{
	public:
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CHsNumberCellEditor::CHsNumberCellEditor
		// [機能]	入力の制限を保持する
		// [引数]	nDecimal	: 0:整数、-1:実数
		//			dMin		: 下限。dMin >= dMax なら範囲の制限をしない
		//			dMax		: 上限
		// [戻値]	なし
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		CHsNumberCellEditor(int nDecimal, double dMin, double dMax)
			: m_nDecimal(nDecimal), m_dMin(dMin), m_dMax(dMax)
		{
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CHsNumberCellEditor::Create
		// [機能]	入力の部品(CHsNumberText)を作る
		// [引数]	pParent		: 親ウィンドウ
		//			nId			: 部品の ID
		//			pHandler	: 部品に積むイベントハンドラー
		// [戻値]	なし
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void Create(wxWindow* pParent, wxWindowID nId, wxEvtHandler* pHandler) override
		{
			CHsNumberText*	pText	= new CHsNumberText(pParent, nId, m_nDecimal, wxDefaultSize,
				wxTE_PROCESS_ENTER | wxTE_PROCESS_TAB | wxNO_BORDER);
			// 有効桁と範囲を設定してから、セルエディターに登録する---------------------------------
			pText->SetPrecision(10);
			pText->SetRange(m_dMin, m_dMax);
			m_control = pText;
			wxGridCellEditor::Create(pParent, nId, pHandler);
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CHsNumberCellEditor::Clone
		// [機能]	同じ制限のセルエディターを作る
		// [引数]	なし
		// [戻値]	新しいセルエディター
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		wxGridCellEditor* Clone() const override
		{
			return new CHsNumberCellEditor(m_nDecimal, m_dMin, m_dMax);
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CHsNumberCellEditor::IsAcceptedKey
		// [機能]	編集を始めるキーを、数字、符号、小数点(テンキーを含む)に限る
		// [引数]	event	: キーのイベント
		// [戻値]	true:このキーで編集を始める
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		bool IsAcceptedKey(wxKeyEvent& event) override
		{
			const int	nKey	= event.GetUnicodeKey() != WXK_NONE ? event.GetUnicodeKey() : event.GetKeyCode();
			return wxGridCellTextEditor::IsAcceptedKey(event)
				&& ((nKey >= '0' && nKey <= '9') || nKey == '-' || nKey == '+' || nKey == '.'
					|| (nKey >= WXK_NUMPAD0 && nKey <= WXK_NUMPAD9));
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CHsNumberCellEditor::BeginEdit
		// [機能]	編集を始める
		// [引数]	nRow	: 行
		//			nCol	: 列
		//			pGrid	: 表
		// [戻値]	なし
		// [備考]	範囲の外の値が入っているセルは、編集を始めただけでは変えない
		//			値を読み込む間だけ、範囲の制限を外す
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void BeginEdit(int nRow, int nCol, wxGrid* pGrid) override
		{
			CHsNumberText*	pText	= static_cast<CHsNumberText*>(m_control);
			pText->SetRange(0.0, -1.0);
			wxGridCellTextEditor::BeginEdit(nRow, nCol, pGrid);
			pText->SetRange(m_dMin, m_dMax);
			m_strStart = pText->GetValue();
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CHsNumberCellEditor::EndEdit
		// [機能]	編集を終える。下限より小さい値は下限にする(上限は入力中に制限する)
		// [引数]	nRow	: 行
		//			nCol	: 列
		//			pGrid	: 表
		//			strOld	: 編集前の値
		//			pstrNew	: 新しい値の格納先
		// [戻値]	true:値が変わった
		// [備考]	数値でないものはそのままにして、OK で知らせる
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		bool EndEdit(int nRow, int nCol, const wxGrid* pGrid, const wxString& strOld, wxString* pstrNew) override
		{
			CHsNumberText*	pText	= static_cast<CHsNumberText*>(m_control);
			double			d		= 0.0;
			if (m_dMin < m_dMax && pText->GetValue() != m_strStart && pText->GetValue().ToCDouble(&d)
				&& (d < m_dMin || d > m_dMax))
			{
				pText->SetNumber(d);
			}
			return wxGridCellTextEditor::EndEdit(nRow, nCol, pGrid, strOld, pstrNew);
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CHsNumberCellEditor::Accepts
		// [機能]	手で入力できる値かを調べる(貼り付け用)
		// [引数]	str	: 文字列
		// [戻値]	true:数値で、整数の列なら整数、範囲の指定があれば範囲の中
		// [備考]	使える文字は、数字、符号、小数点、指数の e(表示した値を貼り戻せるように受け付ける)
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		bool Accepts(const wxString& str) const
		{
			const char* const	pszChars	= m_nDecimal == 0 ? "0123456789+-" : "0123456789+-.eE";
			double				d			= 0.0;
			if (str.empty() || str.find_first_not_of(pszChars) != wxString::npos || !str.ToCDouble(&d) || !std::isfinite(d))
			{
				return false;
			}
			return !(m_dMin < m_dMax) || (d >= m_dMin && d <= m_dMax);
		}

	private:
		int			m_nDecimal;	// 0:整数、-1:実数
		double		m_dMin;		// 下限
		double		m_dMax;		// 上限
		wxString	m_strStart;	// 編集を始めたときの文字
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	CHsChoiceCellEditorクラスの宣言、セル内のドロップダウンのセルエディター
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CHsChoiceCellEditor : public wxGridCellChoiceEditor
	{
	public:
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CHsChoiceCellEditor::CHsChoiceCellEditor
		// [機能]	選択肢を保持する
		// [引数]	astrItem	: 選択肢
		// [戻値]	なし
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		explicit CHsChoiceCellEditor(const wxArrayString& astrItem)
			: wxGridCellChoiceEditor(astrItem), m_astrItem(astrItem)
		{
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CHsChoiceCellEditor::Create
		// [機能]	コンボボックスを作り、選んだら確定する処理を付ける
		// [引数]	pParent		: 親ウィンドウ
		//			nId			: 部品の ID
		//			pHandler	: 部品に積むイベントハンドラー
		// [戻値]	なし
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void Create(wxWindow* pParent, wxWindowID nId, wxEvtHandler* pHandler) override
		{
			wxGridCellChoiceEditor::Create(pParent, nId, pHandler);
			// 旧版と同じく、選んだらすぐに確定する
			wxWindow*	pCombo	= m_control;
			wxGrid*		pGrid	= wxDynamicCast(pParent->GetParent(), wxGrid);
			// 選択のイベントの中で部品を閉じないように、CallAfter で後から閉じる-------------------
			pCombo->Bind(wxEVT_COMBOBOX, [pGrid](wxCommandEvent& event)
			{
				event.Skip();
				if (pGrid)
				{
					pGrid->CallAfter([pGrid]
					{
						if (pGrid->IsCellEditControlShown())
						{
							pGrid->DisableCellEditControl();
						}
					});
				}
			});
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CHsChoiceCellEditor::Clone
		// [機能]	同じ選択肢のセルエディターを作る
		// [引数]	なし
		// [戻値]	新しいセルエディター
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		wxGridCellEditor* Clone() const override
		{
			return new CHsChoiceCellEditor(m_astrItem);
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CHsChoiceCellEditor::BeginEdit
		// [機能]	編集を始める
		// [引数]	nRow	: 行
		//			nCol	: 列
		//			pGrid	: 表
		// [戻値]	なし
		// [備考]	選択肢にない値(空欄)は、選ばない状態にする。開いて閉じただけで先頭にならないようにする
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void BeginEdit(int nRow, int nCol, wxGrid* pGrid) override
		{
			const wxString	str	= pGrid->GetTable()->GetValue(nRow, nCol);
			wxGridCellChoiceEditor::BeginEdit(nRow, nCol, pGrid);
			if (m_astrItem.Index(str) == wxNOT_FOUND)
			{
				static_cast<wxComboBox*>(m_control)->SetSelection(wxNOT_FOUND);
			}
		}

		// 選択肢にある文字か(貼り付け用)
		bool Accepts(const wxString& str) const		{ return m_astrItem.Index(str, true) != wxNOT_FOUND;	}

	private:
		wxArrayString	m_astrItem;	// 選択肢
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	CHsFixedCellRendererクラスの宣言、旧版の固定の列の描画
	//			選択中も色を変えない
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CHsFixedCellRenderer : public wxGridCellStringRenderer
	{
	public:
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CHsFixedCellRenderer::Draw
		// [機能]	選択していない状態の文字を描き、立体の枠を付ける
		// [引数]	grid	: 表
		//			attr	: セルの属性
		//			dc		: 描画先
		//			rect	: セルの範囲
		//			nRow	: 行
		//			nCol	: 列
		// [戻値]	なし
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void Draw(wxGrid& grid, wxGridCellAttr& attr, wxDC& dc, const wxRect& rect, int nRow, int nCol,
			bool WXUNUSED(bSelected)) override
		{
			wxGridCellStringRenderer::Draw(grid, attr, dc, rect, nRow, nCol, false);
			DrawEdge(dc, rect);
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CHsFixedCellRenderer::Clone
		// [機能]	同じ描画の部品を作る
		// [引数]	なし
		// [戻値]	新しい描画の部品
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		wxGridCellRenderer* Clone() const override
		{
			return new CHsFixedCellRenderer;
		}
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	CHsChoiceCellRendererクラスの宣言、文字と、右端の下向きのボタンの描画
	//			入力不可のセルにはボタンを出さない
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CHsChoiceCellRenderer : public wxGridCellStringRenderer
	{
	public:
		// nButton はボタンの幅
		explicit CHsChoiceCellRenderer(int nButton) : m_nButton(nButton) {}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CHsChoiceCellRenderer::Draw
		// [機能]	ドロップダウンのセルを描く
		// [引数]	grid		: 表
		//			attr		: セルの属性
		//			dc			: 描画先
		//			rect		: セルの範囲
		//			nRow		: 行
		//			nCol		: 列
		//			bSelected	: true:選択中
		// [戻値]	なし
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void Draw(wxGrid& grid, wxGridCellAttr& attr, wxDC& dc, const wxRect& rect, int nRow, int nCol,
			bool bSelected) override
		{
			// 入力不可のセルは、文字だけを描く-----------------------------------------------------
			if (grid.IsReadOnly(nRow, nCol))
			{
				wxGridCellStringRenderer::Draw(grid, attr, dc, rect, nRow, nCol, bSelected);
				return;
			}
			// ボタンの幅を除いた範囲に文字を描く---------------------------------------------------
			wxRect	rcText	= rect;
			rcText.width = std::max(0, rect.width - m_nButton);
			wxGridCellStringRenderer::Draw(grid, attr, dc, rcText, nRow, nCol, bSelected);
			// 右端にボタンの面、枠、下向きの三角を描く---------------------------------------------
			const wxRect	rcButton(rcText.GetRight() + 1, rect.y, rect.width - rcText.width, rect.height);
			dc.SetPen(*wxTRANSPARENT_PEN);
			dc.SetBrush(wxBrush(SysColour(wxSYS_COLOUR_3DFACE)));
			dc.DrawRectangle(rcButton);
			DrawEdge(dc, rcButton);
			wxRendererNative::Get().DrawDropArrow(&grid, dc, rcButton, 0);
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CHsChoiceCellRenderer::Clone
		// [機能]	同じ描画の部品を作る
		// [引数]	なし
		// [戻値]	新しい描画の部品
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		wxGridCellRenderer* Clone() const override
		{
			return new CHsChoiceCellRenderer(m_nButton);
		}

	private:
		int		m_nButton;	// ボタンの幅
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	CHsColourCellRendererクラスの宣言、くぼんだ枠の色の見本の描画
	//			色はセルの背景色。値が空でなければ、周りを入力不可の色にする
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CHsColourCellRenderer : public wxGridCellRenderer
	{
	public:
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CHsColourCellRenderer::Draw
		// [機能]	色の見本を描く
		// [引数]	grid	: 表
		//			attr	: セルの属性(背景色が見本の色)
		//			dc		: 描画先
		//			rect	: セルの範囲
		//			nRow	: 行
		//			nCol	: 列
		// [戻値]	なし
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void Draw(wxGrid& grid, wxGridCellAttr& attr, wxDC& dc, const wxRect& rect, int nRow, int nCol,
			bool WXUNUSED(bSelected)) override
		{
			// 周りを塗る---------------------------------------------------------------------------
			dc.SetPen(*wxTRANSPARENT_PEN);
			dc.SetBrush(wxBrush(SysColour(grid.GetCellValue(nRow, nCol).empty() ? wxSYS_COLOUR_WINDOW
				: wxSYS_COLOUR_3DFACE)));
			dc.DrawRectangle(rect);
			// 内側を見本の色で塗り、くぼんだ枠を付ける---------------------------------------------
			wxRect			rcColour	= rect;
			rcColour.Deflate(grid.FromDIP(2));
			dc.SetBrush(wxBrush(attr.GetBackgroundColour()));
			dc.DrawRectangle(rcColour);
			DrawEdge(dc, rcColour, true);
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CHsColourCellRenderer::GetBestSize
		// [機能]	色の見本の望ましい大きさを返す
		// [引数]	grid	: 表
		// [戻値]	大きさ(32x18 を DPI に合わせた値)
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		wxSize GetBestSize(wxGrid& grid, wxGridCellAttr&, wxDC&, int, int) override
		{
			return grid.FromDIP(wxSize(32, 18));
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CHsColourCellRenderer::Clone
		// [機能]	同じ描画の部品を作る
		// [引数]	なし
		// [戻値]	新しい描画の部品
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		wxGridCellRenderer* Clone() const override
		{
			return new CHsColourCellRenderer;
		}
	};
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDlgGrid::CHsDlgGrid
// [機能]	表の部品を作る。行と列は Make で作る
// [引数]	pParent	: 親ウィンドウ
//			nId		: 部品の ID
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsDlgGrid::CHsDlgGrid(wxWindow* pParent, wxWindowID nId)
	: wxGrid(pParent, nId, wxDefaultPosition, wxDefaultSize, wxWANTS_CHARS | wxBORDER_SUNKEN)
{
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDlgGrid::Make
// [機能]	行と列を作り、旧版の表と同じ見た目と操作にする
// [引数]	nRows	: 行の数
//			nCols	: 列の数
// [戻値]	なし
// [備考]	CreateGrid の代わりに呼ぶ
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsDlgGrid::Make(int nRows, int nCols)
{
	// 組の番号と選択肢の幅は、なしで始める---------------------------------------------------------
	CreateGrid(nRows, nCols);
	m_anGroup.Add(-1, nCols);
	m_anItemWidth.Add(-1, nCols);
	m_anKeepComma.Add(0, nCols);

	// 文字と、行と見出しの高さ---------------------------------------------------------------------
	// 旧版の表はメッセージの文字
	const wxFont	font	= wxSystemSettings::GetFont(wxSYS_DEFAULT_GUI_FONT);
	SetDefaultCellFont(font);
	SetLabelFont(font);
	int	nHeight	= 0;
	GetTextExtent("Ag", nullptr, &nHeight, nullptr, nullptr, &font);
	SetDefaultRowSize(nHeight + FromDIP(5), true);
	SetColLabelSize(GetDefaultRowSize());

	// 線と背景の色---------------------------------------------------------------------------------
	SetGridLineColour(wxColour(192, 192, 192));
	SetCellHighlightPenWidth(1);
	SetCellHighlightROPenWidth(1);
	// 余白の色は既定のセルの背景色なので、セルの白は列の属性で指定する
	SetDefaultCellBackgroundColour(SysColour(wxSYS_COLOUR_3DSHADOW));
	SetLabelBackgroundColour(SysColour(wxSYS_COLOUR_3DSHADOW));
	SetDefaultCellAlignment(wxALIGN_LEFT, wxALIGN_CENTRE);
	for (int nCol = 0; nCol < nCols; ++nCol)
	{
		SetColumnAttr(nCol, wxALIGN_LEFT, nullptr, nullptr);
	}
	// 操作のイベント===============================================================================
	DisableDragRowSize();
	// 行がなく現在セルのないときは、選択を広げるキーを wxGrid に渡さない(範囲外のセルを選ぼうとする)
	Bind(wxEVT_KEY_DOWN, [this](wxKeyEvent& event)
	{
		const int	nKey	= event.GetKeyCode();
		const bool	bExtend	= nKey == WXK_SPACE ? event.GetModifiers() != wxMOD_NONE
			: event.ShiftDown() && (nKey == WXK_HOME || nKey == WXK_END);
		event.Skip(!bExtend || (GetGridCursorRow() >= 0 && GetGridCursorCol() >= 0));
	});
	Bind(wxEVT_GRID_CELL_LEFT_CLICK, &CHsDlgGrid::OnCellClick, this);
	GetGridWindow()->Bind(wxEVT_LEFT_UP, &CHsDlgGrid::OnGridLeftUp, this);
	// wxGrid の組込みのコピーより先に処理する
	Bind(wxEVT_KEY_DOWN, &CHsDlgGrid::OnClipKey, this);
	// 2段の見出しは、幅を変えた列より左も描き直す
	Bind(wxEVT_GRID_COL_SIZE, [this](wxGridSizeEvent& event)
	{
		GetGridColLabelWindow()->Refresh();
		event.Skip();
	});
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDlgGrid::SetColCount
// [機能]	列の数を変える。増えた列は文字の列
// [引数]	nCols	: 変えた後の列の数
// [戻値]	なし
// [備考]	組がある表には使わない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsDlgGrid::SetColCount(int nCols)
{
	const int	nOld	= GetNumberCols();
	// 列を減らす-----------------------------------------------------------------------------------
	if (nCols < nOld)
	{
		DeleteCols(nCols, nOld - nCols);
		m_anGroup.RemoveAt(nCols, nOld - nCols);
		m_anItemWidth.RemoveAt(nCols, nOld - nCols);
		m_anKeepComma.RemoveAt(nCols, nOld - nCols);
	}
	else if (nCols > nOld)
	{
		// 増やした列は、属性を設定する
		AppendCols(nCols - nOld);
		m_anGroup.Add(-1, nCols - nOld);
		m_anItemWidth.Add(-1, nCols - nOld);
		m_anKeepComma.Add(0, nCols - nOld);
		for (int nCol = nOld; nCol < nCols; ++nCol)
		{
			SetColumnAttr(nCol, wxALIGN_LEFT, nullptr, nullptr);
		}
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDlgGrid::SetColumnAttr
// [機能]	列の寄せ、描画、編集の部品を属性として設定する。背景は白
// [引数]	nCol		: 列
//			nAlign		: 横の寄せ
//			pRenderer	: 描画の部品。nullptr は指定しない
//			pEditor		: 編集の部品。nullptr は指定しない
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsDlgGrid::SetColumnAttr(int nCol, int nAlign, wxGridCellRenderer* pRenderer, wxGridCellEditor* pEditor)
{
	wxGridCellAttr*	pAttr	= new wxGridCellAttr;		// 破棄はwxGridが行う
	pAttr->SetBackgroundColour(SysColour(wxSYS_COLOUR_WINDOW));
	pAttr->SetAlignment(nAlign, wxALIGN_CENTRE);
	if (pRenderer)
	{
		pAttr->SetRenderer(pRenderer);
	}
	if (pEditor)
	{
		pAttr->SetEditor(pEditor);
	}
	SetColAttr(nCol, pAttr);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDlgGrid::SetGroup
// [機能]	nFirst から nCount 列の上に、共通の見出しを付ける。下の段は各列の見出し
// [引数]	nFirst		: 最初の列
//			nCount		: 列の数
//			strTitle	: 共通の見出し
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsDlgGrid::SetGroup(int nFirst, int nCount, const wxString& strTitle)
{
	for (int i = nFirst; i < nFirst + nCount; ++i)
	{
		m_anGroup[i] = static_cast<int>(m_astrGroup.size());
	}
	m_astrGroup.Add(strTitle);
	SetColLabelSize(GetDefaultRowSize() * 2);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDlgGrid::SetColAlign
// [機能]	列の文字の横の寄せを指定する
// [引数]	nCol	: 列
//			nAlign	: 横の寄せ
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsDlgGrid::SetColAlign(int nCol, int nAlign)
{
	SetColumnAttr(nCol, nAlign, nullptr, nullptr);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDlgGrid::SetFixedColumn
// [機能]	列を、見出しと同じ見た目の、入力できない列にする(旧版の固定の列)
// [引数]	nCol	: 列
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsDlgGrid::SetFixedColumn(int nCol)
{
	wxGridCellAttr*	pAttr	= new wxGridCellAttr;		// 破棄はwxGridが行う
	pAttr->SetBackgroundColour(SysColour(wxSYS_COLOUR_3DFACE));
	pAttr->SetAlignment(wxALIGN_RIGHT, wxALIGN_CENTRE);
	pAttr->SetRenderer(new CHsFixedCellRenderer);
	pAttr->SetReadOnly();
	SetColAttr(nCol, pAttr);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDlgGrid::SetNumberColumn
// [機能]	数値の列にする。入力できる文字と範囲を制限する(旧版の CHsGridCellNumeric)
// [引数]	nCol		: 列
//			nDecimal	: 0:整数、-1:実数
//			dMin		: 下限。下限 >= 上限なら範囲の制限をしない
//			dMax		: 上限
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsDlgGrid::SetNumberColumn(int nCol, int nDecimal, double dMin, double dMax)
{
	SetColumnAttr(nCol, wxALIGN_RIGHT, nullptr, new CHsNumberCellEditor(nDecimal, dMin, dMax));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDlgGrid::ButtonWidth
// [機能]	ドロップダウンのボタンの幅を返す
// [引数]	なし
// [戻値]	縦スクロールバーの幅 [pixel]
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CHsDlgGrid::ButtonWidth() const
{
	return wxSystemSettings::GetMetric(wxSYS_VSCROLL_X, this);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDlgGrid::SetChoiceColumn
// [機能]	セル内のドロップダウンの列にする。選ぶと wxEVT_GRID_CELL_CHANGED が出る
// [引数]	nCol		: 列
//			astrItem	: 選択肢
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsDlgGrid::SetChoiceColumn(int nCol, const wxArrayString& astrItem)
{
	// 列の幅を合わせるため、一番長い選択肢の幅を測る-----------------------------------------------
	wxClientDC	dc(this);		// 選択肢が多いと、1つずつ GetTextExtent で測るのは遅い
	dc.SetFont(GetDefaultCellFont());
	int			nWidth	= 0;
	for (const wxString& str : astrItem)
	{
		nWidth = std::max(nWidth, dc.GetTextExtent(str).x);
	}
	m_anItemWidth[nCol] = nWidth;
	SetColumnAttr(nCol, wxALIGN_LEFT, new CHsChoiceCellRenderer(ButtonWidth()), new CHsChoiceCellEditor(astrItem));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDlgGrid::SetColourColumn
// [機能]	色の列にする。値は持たず、SetColourCell で塗る
// [引数]	nCol	: 列
// [戻値]	なし
// [備考]	押されたときの処理は呼び出し側
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsDlgGrid::SetColourColumn(int nCol)
{
	SetColumnAttr(nCol, wxALIGN_LEFT, new CHsColourCellRenderer, nullptr);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDlgGrid::SetColourCell
// [機能]	色の列のセルを塗る。色はセルの背景色で持つ
// [引数]	nRow	: 行
//			nCol	: 列
//			colour	: 色
//			bEnable	: false なら、周りを入力不可の色にする(値を "-" にする)
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsDlgGrid::SetColourCell(int nRow, int nCol, const wxColour& colour, bool bEnable)
{
	SetReadOnly(nRow, nCol);
	SetCellValue(nRow, nCol, bEnable ? wxString() : wxString("-"));
	SetCellBackgroundColour(nRow, nCol, colour);
	// wxGrid は直前に調べたセルの属性を覚えているので、捨てて次の読み取りに反映する
	RefreshAttr(nRow, nCol);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDlgGrid::EnableCell
// [機能]	セルの入力の可否を切り替える
// [引数]	nRow	: 行
//			nCol	: 列
//			bEnable	: false:入力不可(読み取り専用で灰色)、true:戻す
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsDlgGrid::EnableCell(int nRow, int nCol, bool bEnable)
{
	SetReadOnly(nRow, nCol, !bEnable);
	SetCellBackgroundColour(nRow, nCol, SysColour(bEnable ? wxSYS_COLOUR_WINDOW : wxSYS_COLOUR_3DFACE));
	RefreshAttr(nRow, nCol);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDlgGrid::FitColumns
// [機能]	列の幅を、見出し、値、選択肢の長いものに合わせる
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsDlgGrid::FitColumns()
{
	wxClientDC	dc(this);		// 行が多いと、1つずつ GetTextExtent で測るのは遅い
	dc.SetFont(GetDefaultCellFont());
	const auto	Width	= [&dc](const wxString& str) { return dc.GetTextExtent(str).x;	};
	const int	nMargin	= FromDIP(10);
	// 列ごとに、見出しと全部の行の値の幅を調べる---------------------------------------------------
	for (int nCol = 0; nCol < GetNumberCols(); ++nCol)
	{
		int	nWidth	= Width(GetColLabelValue(nCol));
		for (int nRow = 0; nRow < GetNumberRows(); ++nRow)
		{
			nWidth = std::max(nWidth, Width(GetCellValue(nRow, nCol)));
		}
		// ドロップダウンの列は、ボタンの幅を足す---------------------------------------------------
		if (m_anItemWidth[nCol] >= 0)
		{
			nWidth = std::max(nWidth, m_anItemWidth[nCol]) + ButtonWidth();
		}
		SetColSize(nCol, std::max(nWidth + nMargin, FromDIP(30)));
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDlgGrid::DrawHeader
// [機能]	見出し1個分の面、立体の枠、文字を描く
// [引数]	dc		: 描画先
//			rect	: 描く範囲
//			strText	: 文字
//			nAlign	: 文字の横の寄せ
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsDlgGrid::DrawHeader(wxDC& dc, const wxRect& rect, const wxString& strText, int nAlign)
{
	dc.SetPen(*wxTRANSPARENT_PEN);
	dc.SetBrush(wxBrush(SysColour(wxSYS_COLOUR_3DFACE)));
	dc.DrawRectangle(rect);
	DrawEdge(dc, rect);
	wxDCClipper	clip(dc, rect);
	dc.SetFont(GetLabelFont());
	dc.SetTextForeground(GetLabelTextColour());
	dc.DrawLabel(strText, rect.Deflate(FromDIP(3), 0), nAlign | wxALIGN_CENTRE_VERTICAL);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDlgGrid::DrawColLabel
// [機能]	列の見出しを描く。組の列は、上の段に共通の見出し、下の段に列の見出しを描く
// [引数]	dc		: 描画先
//			nCol	: 列
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsDlgGrid::DrawColLabel(wxDC& dc, int nCol)
{
	if (GetColWidth(nCol) <= 0 || GetColLabelSize() <= 0)
	{
		return;
	}
	wxRect		rect(GetColLeft(nCol), 0, GetColWidth(nCol), GetColLabelSize());
	const int	nGroup	= m_anGroup[nCol];
	if (nGroup >= 0)
	{
		// 同じ組の左右の列を合わせて、上の段の範囲を求める-----------------------------------------
		wxRect	rcGroup(rect.x, 0, rect.width, rect.height / 2);
		for (int i = nCol - 1; i >= 0 && m_anGroup[i] == nGroup; --i)
		{
			rcGroup.x		-= GetColWidth(i);
			rcGroup.width	+= GetColWidth(i);
		}
		for (int i = nCol + 1; i < GetNumberCols() && m_anGroup[i] == nGroup; ++i)
		{
			rcGroup.width	+= GetColWidth(i);
		}
		DrawHeader(dc, rcGroup, m_astrGroup[nGroup], wxALIGN_CENTRE_HORIZONTAL);
		// 下の段は、上の段の残りの高さ
		rect.y		= rcGroup.height;
		rect.height	-= rcGroup.height;
	}
	DrawHeader(dc, rect, GetColLabelValue(nCol), wxALIGN_CENTRE_HORIZONTAL);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDlgGrid::DrawRowLabel
// [機能]	行の見出しを、右寄せで描く
// [引数]	dc		: 描画先
//			nRow	: 行
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsDlgGrid::DrawRowLabel(wxDC& dc, int nRow)
{
	if (GetRowHeight(nRow) <= 0 || GetRowLabelSize() <= 0)
	{
		return;
	}
	DrawHeader(dc, wxRect(0, GetRowTop(nRow), GetRowLabelSize(), GetRowHeight(nRow)), GetRowLabelValue(nRow),
		wxALIGN_RIGHT);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDlgGrid::DrawCornerLabel
// [機能]	左上の角の見出しを描く
// [引数]	dc	: 描画先
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsDlgGrid::DrawCornerLabel(wxDC& dc)
{
	DrawHeader(dc, wxRect(0, 0, GetRowLabelSize(), GetColLabelSize()), GetCornerLabelValue(),
		wxALIGN_CENTRE_HORIZONTAL);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDlgGrid::OnCellClick
// [機能]	ドロップダウンのボタンは、1回押すと一覧を開く。色のセルは、離したときのために覚える
//			Ctrl+クリックで選び始めるときは、現在のセルも選択に入れる(旧版と同じく、飛び飛びに選べるようにする)
// [引数]	event	: セルの左クリックのイベント
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsDlgGrid::OnCellClick(wxGridEvent& event)
{
	event.Skip();
	const int	nRow	= event.GetRow();
	const int	nCol	= event.GetCol();
	m_nPressRow = -1;
	// 飛び飛びの選択の始まり-----------------------------------------------------------------------
	if (event.ControlDown() && !event.ShiftDown() && IsEditable() && GetGridCursorRow() >= 0 && GetGridCursorCol() >= 0
		&& GetSelectedBlocks().begin() == GetSelectedBlocks().end()
		&& (GetGridCursorRow() != nRow || GetGridCursorCol() != nCol))
	{
		SelectBlock(GetGridCursorRow(), GetGridCursorCol(), GetGridCursorRow(), GetGridCursorCol(), true);
	}
	// 色のセル。ドラッグで複数のセルを選べるように、選択の処理は wxGrid に任せる
	if (!event.ControlDown() && !event.ShiftDown() && IsColourCell(nRow, nCol))
	{
		m_nPressRow = nRow;
		m_nPressCol = nCol;
	}
	// ドロップダウンでない、または入力できないセルは対象外-----------------------------------------
	if (m_anItemWidth[nCol] < 0 || IsReadOnly(nRow, nCol) || !IsEditable())
	{
		return;
	}
	// ボタンの外なら対象外-------------------------------------------------------------------------
	const wxRect	rect	= CellToRect(nRow, nCol);
	// 通知の座標は、行見出しの幅を足した値
	const int		nX		= CalcUnscrolledPosition(event.GetPosition()).x - GetRowLabelSize();
	if (nX <= rect.GetRight() - ButtonWidth() || nX > rect.GetRight())
	{
		return;
	}
	// 既定の処理を止め、セルを選んでから後で編集を始める-------------------------------------------
	event.Skip(false);
	SetGridCursor(nRow, nCol);
	CallAfter([this, nRow, nCol]
	{
		if (GetGridCursorRow() == nRow && GetGridCursorCol() == nCol)
		{
			EnableCellEditControl();
			if (IsCellEditControlShown())
			{
				wxGridCellEditor*	pEditor	= GetCellEditor(nRow, nCol);
				if (wxComboBox* pCombo = wxDynamicCast(pEditor->GetWindow(), wxComboBox))
				{
					pCombo->Popup();
				}
				pEditor->DecRef();
			}
		}
	});
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDlgGrid::OnGridLeftUp
// [機能]	色のセルを押して同じセルで離したら、wxEVT_HS_GRID_COLOUR_CLICK を出す
// [引数]	event	: 表の本体の左ボタンを離したイベント
// [戻値]	なし
// [備考]	色の選択の画面は、表のマウスの処理が終わってから開くように CallAfter で知らせる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsDlgGrid::OnGridLeftUp(wxMouseEvent& event)
{
	event.Skip();
	const int	nRow	= m_nPressRow;
	const int	nCol	= m_nPressCol;
	m_nPressRow = -1;
	if (nRow < 0 || nRow >= GetNumberRows())
	{
		return;
	}
	const wxPoint	pt	= CalcUnscrolledPosition(event.GetPosition());
	if (YToRow(pt.y) != nRow || XToCol(pt.x) != nCol)
	{
		return;		// ドラッグして別のセルで離した
	}
	CallAfter([this, nRow, nCol]
	{
		wxGridEvent	click(GetId(), wxEVT_HS_GRID_COLOUR_CLICK, this, nRow, nCol);
		ProcessWindowEvent(click);
	});
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDlgGrid::OnClipKey
// [機能]	Ctrl+C と Ctrl+Insert でコピー、Ctrl+V と Shift+Insert で貼り付け、Delete で消去、
//			Ctrl+X と Shift+Delete で切り取る
// [引数]	event	: キーのイベント
// [戻値]	なし
// [備考]	セルの編集中は、入力欄の文字の操作にする。入力できない表の Delete は何もしない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsDlgGrid::OnClipKey(wxKeyEvent& event)
{
	const int	nKey	= event.GetKeyCode();
	const int	nMod	= event.GetModifiers();
	const bool	bInsert	= nKey == WXK_INSERT || nKey == WXK_NUMPAD_INSERT;
	const bool	bDelete	= nKey == WXK_DELETE || nKey == WXK_NUMPAD_DELETE;
	if (IsCellEditControlShown())
	{
		event.Skip();
	}
	else if (nMod == wxMOD_CONTROL && (nKey == 'C' || bInsert))
	{
		CopyCells();
	}
	else if ((nMod == wxMOD_CONTROL && nKey == 'V') || (nMod == wxMOD_SHIFT && bInsert))
	{
		PasteCells();
	}
	else if ((nMod == wxMOD_CONTROL && nKey == 'X') || (nMod == wxMOD_SHIFT && bDelete))
	{
		CutCells();
	}
	else if (nMod == wxMOD_NONE && bDelete && IsEditable())
	{
		ClearCells();
	}
	else
	{
		event.Skip();
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDlgGrid::SetTextColumn
// [機能]	貼り付けでカンマを区切りにしない列を指定する
// [引数]	nCol	: 列
// [戻値]	なし
// [備考]	指定しない文字の列は、旧版と同じくタブとカンマで区切る
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsDlgGrid::SetTextColumn(int nCol)
{
	m_anKeepComma[nCol] = 1;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDlgGrid::IsColourCell
// [機能]	色の見本のセルかを調べる
// [引数]	nRow	: 行
//			nCol	: 列
// [戻値]	true:色のセル
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsDlgGrid::IsColourCell(int nRow, int nCol) const
{
	wxGridCellRenderer*	pRenderer	= GetCellRenderer(nRow, nCol);
	const bool			bColour		= dynamic_cast<CHsColourCellRenderer*>(pRenderer) != nullptr;
	pRenderer->DecRef();
	return bColour;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDlgGrid::IsCheckCell
// [機能]	チェックのセルかを調べる
// [引数]	nRow	: 行
//			nCol	: 列
// [戻値]	true:チェックのセル
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsDlgGrid::IsCheckCell(int nRow, int nCol) const
{
	wxGridCellEditor*	pEditor	= GetCellEditor(nRow, nCol);
	const bool			bCheck	= dynamic_cast<wxGridCellBoolEditor*>(pEditor) != nullptr;
	pEditor->DecRef();
	return bCheck;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDlgGrid::CellText
// [機能]	コピーする文字を返す
// [引数]	nRow	: 行
//			nCol	: 列
// [戻値]	色のセルは %08x(00BBGGRR)、チェックは 0 か 1、ほかはセルの文字
// [備考]	旧版の表と同じ形
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxString CHsDlgGrid::CellText(int nRow, int nCol) const
{
	if (IsColourCell(nRow, nCol))
	{
		const wxColour	colour	= GetCellBackgroundColour(nRow, nCol);
		return wxString::Format("%08x",
			static_cast<unsigned>(colour.Red() | (colour.Green() << 8) | (colour.Blue() << 16)));
	}
	const wxString	str	= GetCellValue(nRow, nCol);
	return IsCheckCell(nRow, nCol) ? wxString(str == "1" ? "1" : "0") : str;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDlgGrid::Accepts
// [機能]	貼り付ける文字が、そのセルの列に合うかを調べる
// [引数]	nRow	: 行
//			nCol	: 列
//			str	: 前後の空白を除いた文字
// [戻値]	true:合う
// [備考]	入力の可否は調べない。文字の列は何でも合う
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsDlgGrid::Accepts(int nRow, int nCol, const wxString& str) const
{
	if (IsColourCell(nRow, nCol))
	{
		return str.length() == 8 && str.find_first_not_of("0123456789abcdefABCDEF") == wxString::npos;
	}
	if (IsCheckCell(nRow, nCol))
	{
		return str == "0" || str == "1";
	}
	wxGridCellEditor*	pEditor	= GetCellEditor(nRow, nCol);
	bool				bOk		= true;
	if (const CHsNumberCellEditor* pNumber = dynamic_cast<CHsNumberCellEditor*>(pEditor))
	{
		bOk = pNumber->Accepts(str);
	}
	else if (const CHsChoiceCellEditor* pChoice = dynamic_cast<CHsChoiceCellEditor*>(pEditor))
	{
		bOk = pChoice->Accepts(str);
	}
	pEditor->DecRef();
	return bOk;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDlgGrid::FieldLength
// [機能]	タブで区切った欄のうち、このセルに入れる部分の長さを返す
// [引数]	nRow		: 行
//			nCol		: 列
//			strField	: タブで区切った欄
// [戻値]	長さ。欄の長さより短ければ、その位置のカンマで区切る
// [備考]	旧版はタブとカンマで区切る。項目名などの中のカンマで壊れないように、SetTextColumn の列は欄の全部を、
//			ほかの数値、選択肢、色、チェックの列は、列に合う一番長い部分を使う
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
size_t CHsDlgGrid::FieldLength(int nRow, int nCol, const wxString& strField) const
{
	if (m_anKeepComma[nCol])
	{
		return strField.length();
	}
	// 文字の列は、最初のカンマで区切る-------------------------------------------------------------
	wxGridCellEditor*	pEditor	= GetCellEditor(nRow, nCol);
	const bool			bTyped	= dynamic_cast<CHsNumberCellEditor*>(pEditor) || dynamic_cast<CHsChoiceCellEditor*>(pEditor)
		|| dynamic_cast<wxGridCellBoolEditor*>(pEditor) || IsColourCell(nRow, nCol);
	pEditor->DecRef();
	// 型のある列は、後ろのカンマから順に試す-------------------------------------------------------
	for (size_t n = strField.length(); bTyped;)
	{
		if (Accepts(nRow, nCol, strField.substr(0, n).Trim(true).Trim(false)))
		{
			return n;
		}
		n = n > 0 ? strField.rfind(',', n - 1) : wxString::npos;
		if (n == wxString::npos)
		{
			break;
		}
	}
	const size_t	nComma	= strField.find(',');
	return nComma == wxString::npos ? strField.length() : nComma;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDlgGrid::PutCell
// [機能]	貼り付けか消去の値を1つのセルに入れる。手で入力したときと同じイベントを出す
// [引数]	nRow	: 行
//			nCol	: 列
//			str		: 前後の空白を除いた文字
//			bClear	: true は消去(str は空)
// [戻値]	なし
// [備考]	入力できないセルと、列に合わない値は飛ばす。値が変わらなければ何もしない。
//			消去は、色、チェック、選択肢のセルを飛ばす。数値のセルは、手で空にして確定したときと同じく空にする
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsDlgGrid::PutCell(int nRow, int nCol, const wxString& str, bool bClear)
{
	const bool	bColour	= IsColourCell(nRow, nCol);
	bool		bOk		= false;
	if (bClear)
	{
		wxGridCellEditor*	pEditor	= GetCellEditor(nRow, nCol);
		bOk = !bColour && !IsCheckCell(nRow, nCol) && !dynamic_cast<CHsChoiceCellEditor*>(pEditor);
		pEditor->DecRef();
	}
	else
	{
		bOk = Accepts(nRow, nCol, str);
	}
	// 色のセルは常に読み取り専用なので、入力の可否は値で調べる(SetColourCell)
	if ((bColour ? !GetCellValue(nRow, nCol).empty() : IsReadOnly(nRow, nCol)) || !bOk)
	{
		return;
	}
	// 色。背景色を変えて、呼び出し側に知らせる-----------------------------------------------------
	if (bColour)
	{
		unsigned long	dw	= 0;
		str.ToULong(&dw, 16);
		const wxColour	colour(dw & 0xFF, (dw >> 8) & 0xFF, (dw >> 16) & 0xFF);
		if (colour != GetCellBackgroundColour(nRow, nCol))
		{
			SetCellBackgroundColour(nRow, nCol, colour);
			RefreshAttr(nRow, nCol);
			wxGridEvent	event(GetId(), wxEVT_HS_GRID_COLOUR_PASTE, this, nRow, nCol);
			ProcessWindowEvent(event);
		}
		return;
	}
	// ほかの値。wxGrid の編集の確定と同じ順にする--------------------------------------------------
	const wxString	strOld	= GetCellValue(nRow, nCol);
	const wxString	strNew	= IsCheckCell(nRow, nCol) && str == "0" ? wxString() : str;
	if (strNew == strOld)
	{
		return;
	}
	wxGridEvent	changing(GetId(), wxEVT_GRID_CELL_CHANGING, this, nRow, nCol);
	changing.SetString(strNew);
	ProcessWindowEvent(changing);
	if (!changing.IsAllowed())
	{
		return;
	}
	SetCellValue(nRow, nCol, strNew);
	wxGridEvent	changed(GetId(), wxEVT_GRID_CELL_CHANGED, this, nRow, nCol);
	changed.SetString(strOld);
	ProcessWindowEvent(changed);
	if (!changed.IsAllowed())
	{
		SetCellValue(nRow, nCol, strOld);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDlgGrid::CopyCells
// [機能]	選択の範囲(なければ現在のセル)を、列はタブ、行は CRLF で区切ってクリップボードへ写す
// [引数]	なし
// [戻値]	true:写した、false:写すセルがないか失敗
// [備考]	飛び飛びの選択は、全体を囲む範囲を写し、選んでいないセルは空にする(旧版)
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsDlgGrid::CopyCells()
{
	// 選択を囲む範囲-------------------------------------------------------------------------------
	int		nTop		= GetNumberRows();
	int		nLeft		= GetNumberCols();
	int		nBottom		= -1;
	int		nRight		= -1;
	for (const wxGridBlockCoords& block : GetSelectedBlocks())
	{
		nTop	= std::min(nTop, block.GetTopRow());
		nLeft	= std::min(nLeft, block.GetLeftCol());
		nBottom	= std::max(nBottom, block.GetBottomRow());
		nRight	= std::max(nRight, block.GetRightCol());
	}
	const bool	bSelected	= nBottom >= 0;
	if (!bSelected)
	{
		nTop	= nBottom	= GetGridCursorRow();
		nLeft	= nRight	= GetGridCursorCol();
	}
	if (nTop < 0 || nLeft < 0 || nBottom >= GetNumberRows())
	{
		return false;
	}
	// 文字にする-----------------------------------------------------------------------------------
	wxString	str;
	for (int nRow = nTop; nRow <= nBottom; ++nRow)
	{
		str += nRow > nTop ? "\r\n" : "";
		for (int nCol = nLeft; nCol <= nRight; ++nCol)
		{
			str += nCol > nLeft ? "\t" : "";
			if (!bSelected || IsInSelection(nRow, nCol))
			{
				str += CellText(nRow, nCol);
			}
		}
	}
	return HsUi().SetClipboard(str);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDlgGrid::PasteCells
// [機能]	クリップボードの文字列を、選択の左上(なければ現在のセル)から貼り付ける
// [引数]	なし
// [戻値]	true:貼り付けた、false:入力できる表でないか、貼るものがない
// [備考]	行は改行、列は FieldLength の規則で分け、表からはみ出す分は捨てる。行の中は左から入れるので、
//			「表示」のチェックで使えるようになった右の欄にも入る。1つのセルの内容を、複数のセルを選んで貼ると、
//			選んだ全部のセルに入れる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsDlgGrid::PasteCells()
{
	wxString	str;
	if (!IsEditable() || !HsUi().GetClipboard(str))
	{
		return false;
	}
	str.Replace("\r\n", "\n");
	if (str.EndsWith("\n"))
	{
		str.RemoveLast();
	}
	// 貼り付ける位置と、選んでいるセルの数---------------------------------------------------------
	int		nTop		= GetNumberRows();
	int		nLeft		= GetNumberCols();
	int		nBottom		= -1;
	int		nRight		= -1;
	for (const wxGridBlockCoords& block : GetSelectedBlocks())
	{
		nTop	= std::min(nTop, block.GetTopRow());
		nLeft	= std::min(nLeft, block.GetLeftCol());
		nBottom	= std::max(nBottom, block.GetBottomRow());
		nRight	= std::max(nRight, block.GetRightCol());
	}
	int	nSelected	= 0;
	for (int nRow = nTop; nRow <= nBottom && nSelected < 2; ++nRow)
	{
		for (int nCol = nLeft; nCol <= nRight && nSelected < 2; ++nCol)
		{
			nSelected += IsInSelection(nRow, nCol) ? 1 : 0;
		}
	}
	if (nBottom < 0)
	{
		nTop	= GetGridCursorRow();
		nLeft	= GetGridCursorCol();
	}
	if (str.empty() || nTop < 0 || nLeft < 0 || nTop >= GetNumberRows())
	{
		return false;
	}
	// 1つの内容を、選んだ全部のセルに入れる--------------------------------------------------------
	if (nSelected > 1 && str.find_first_of("\t\n") == wxString::npos && FieldLength(nTop, nLeft, str) == str.length())
	{
		const wxString	strCell	= wxString(str).Trim(true).Trim(false);
		for (int nRow = nTop; nRow <= nBottom; ++nRow)
		{
			for (int nCol = nLeft; nCol <= nRight; ++nCol)
			{
				if (IsInSelection(nRow, nCol))
				{
					PutCell(nRow, nCol, strCell);
				}
			}
		}
		ForceRefresh();
		return true;
	}
	// 左上から元の形で入れる。表からはみ出す分は捨てる---------------------------------------------
	int		nLastRow	= nTop;
	int		nLastCol	= nLeft;
	size_t	nStart		= 0;
	for (int nRow = nTop; nRow < GetNumberRows() && nStart <= str.length(); ++nRow)
	{
		const size_t	nEnd	= str.find('\n', nStart);
		wxString		strLine	= str.substr(nStart, nEnd == wxString::npos ? wxString::npos : nEnd - nStart);
		for (int nCol = nLeft; nCol < GetNumberCols() && !strLine.empty(); ++nCol)
		{
			const size_t	nTab		= strLine.find('\t');
			const wxString	strField	= strLine.substr(0, nTab);
			const size_t	nLength		= FieldLength(nRow, nCol, strField);
			PutCell(nRow, nCol, strField.substr(0, nLength).Trim(true).Trim(false));
			nLastRow	= std::max(nLastRow, nRow);
			nLastCol	= std::max(nLastCol, nCol);
			// 区切ったカンマかタブの次へ
			const size_t	nUsed	= nLength < strField.length() ? nLength : nTab;
			strLine = nUsed == wxString::npos ? wxString() : strLine.substr(nUsed + 1);
		}
		if (nEnd == wxString::npos)
		{
			break;
		}
		nStart = nEnd + 1;
	}
	// 貼り付けた範囲を選ぶ-------------------------------------------------------------------------
	SelectBlock(nTop, nLeft, nLastRow, nLastCol);
	ForceRefresh();
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDlgGrid::ClearCells
// [機能]	選択の範囲(なければ現在のセル)の、文字と数値のセルを空にする
// [引数]	なし
// [戻値]	true:消去の対象を調べた、false:入力できる表でないか、セルがない
// [備考]	飛ばすセルは PutCell。変わったセルごとに、手で入力したときと同じイベントを出す
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsDlgGrid::ClearCells()
{
	if (!IsEditable())
	{
		return false;
	}
	const wxGridBlocks	blocks	= GetSelectedBlocks();
	if (blocks.begin() == blocks.end())
	{
		const int	nRow	= GetGridCursorRow();
		const int	nCol	= GetGridCursorCol();
		if (nRow < 0 || nCol < 0)
		{
			return false;
		}
		PutCell(nRow, nCol, wxString(), true);
	}
	else
	{
		// 重なる範囲の2回目は、値が変わらないので何もしない
		for (const wxGridBlockCoords& block : blocks)
		{
			for (int nRow = block.GetTopRow(); nRow <= block.GetBottomRow(); ++nRow)
			{
				for (int nCol = block.GetLeftCol(); nCol <= block.GetRightCol(); ++nCol)
				{
					PutCell(nRow, nCol, wxString(), true);
				}
			}
		}
	}
	ForceRefresh();
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDlgGrid::CutCells
// [機能]	選択の範囲(なければ現在のセル)をクリップボードへ写して、消去する
// [引数]	なし
// [戻値]	true:写した、false:写せなかった(消去もしない)
// [備考]	入力できない表は、写すだけ
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsDlgGrid::CutCells()
{
	if (!CopyCells())
	{
		return false;
	}
	ClearCells();
	return true;
}
