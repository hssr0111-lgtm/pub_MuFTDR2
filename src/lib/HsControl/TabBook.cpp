//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	TabBook.cpp
//	目的		:	旧版の形のタブ
//	作成		:	2026/12/24	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "lib/HsControl/TabBook.h"

#include <algorithm>

#include <wx/arrstr.h>
#include <wx/control.h>
#include <wx/dcbuffer.h>
#include <wx/dcclient.h>
#include <wx/renderer.h>
#include <wx/settings.h>
#include <wx/simplebook.h>
#include <wx/sizer.h>
#include <wx/vector.h>

namespace
{
	constexpr int	RAISE		= 2;		// 選んでいるタブが、ほかより外へ出る幅
	constexpr int	LINE		= 2;		// 立体の枠の幅
	constexpr int	PAGE_GAP	= 5;		// 枠からページまで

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
	// [関数]	Line
	// [機能]	システムの色で、終点を含む線を引く
	// [引数]	dc		: 描画先
	//			nColour	: システムの色の番号
	//			x0		: 始点のX座標 [px]
	//			y0		: 始点のY座標 [px]
	//			x1		: 終点のX座標 [px]
	//			y1		: 終点のY座標 [px]
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Line(wxDC& dc, wxSystemColour nColour, int x0, int y0, int x1, int y1)
	{
		dc.SetPen(wxPen(SysColour(nColour)));
		dc.DrawLine(x0, y0, x1, y1);
		dc.DrawPoint(x1, y1);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	タブの帯。ページの切替は CHsTabBook に伝える
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsTabStrip : public wxControl
{
public:
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CHsTabStrip::CHsTabStrip
	// [機能]	帯を作り、描画と操作のイベントを登録する
	// [引数]	pBook	: 親のタブ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	CHsTabStrip(CHsTabBook* pBook)
		: wxControl(pBook, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_NONE | wxWANTS_CHARS)
		, m_pBook(pBook)
	{
		SetBackgroundStyle(wxBG_STYLE_PAINT);
		Bind(wxEVT_PAINT, &CHsTabStrip::OnPaint, this);
		Bind(wxEVT_SIZE, [this](wxSizeEvent& event) { event.Skip(); Arrange(); });
		Bind(wxEVT_LEFT_DOWN, &CHsTabStrip::OnClick, this);
		Bind(wxEVT_KEY_DOWN, &CHsTabStrip::OnKey, this);
		Bind(wxEVT_SET_FOCUS, [this](wxFocusEvent& event) { event.Skip(); Refresh(); });
		Bind(wxEVT_KILL_FOCUS, [this](wxFocusEvent& event) { event.Skip(); Refresh(); });
	}

	// タブを末尾に加えて並べ直す
	void Add(const wxString& strTitle)
	{
		m_astrTitle.Add(strTitle);
		m_aRect.push_back(wxRect());
		Arrange();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CHsTabStrip::Arrange
	// [機能]	タブの位置を決め、段の数に合わせて帯の高さを変える
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Arrange()
	{
		if (m_astrTitle.empty())
		{
			return;
		}
		wxClientDC	dc(this);
		dc.SetFont(GetFont());
		// タブの幅の基準と高さ---------------------------------------------------------------------
		const int	nRaise	= FromDIP(RAISE);
		const int	nWidth	= std::max(GetClientSize().x - 2 * nRaise, 1);
		const int	nHeight	= dc.GetCharHeight() + FromDIP(5);

		// 左から詰め、幅を超えたら次の段にする-----------------------------------------------------
		wxVector<int>	anRow;		// タブの段
		int				nRow	= 0;
		int				x		= 0;
		for (size_t i = 0; i < m_astrTitle.size(); ++i)
		{
			const int	w	= dc.GetTextExtent(m_astrTitle[i]).x + FromDIP(13);
			if (x > 0 && x + w > nWidth && GetClientSize().x > 0)
			{
				++nRow;
				x = 0;
			}
			m_aRect[i] = wxRect(x, 0, w, nHeight);
			anRow.push_back(nRow);
			x += w;
		}
		const int	nRows	= nRow + 1;
		// 複数段のときは、各段を幅いっぱいに広げる
		if (nRows > 1)
		{
			// 段ごとに、余った幅をタブに配る-------------------------------------------------------
			for (int r = 0; r < nRows; ++r)
			{
				int	nUsed = 0, nCount = 0;
				for (size_t i = 0; i < anRow.size(); ++i)
				{
					if (anRow[i] == r)
					{
						nUsed += m_aRect[i].width;
						++nCount;
					}
				}
				const int	nSpare	= std::max(nWidth - nUsed, 0);
				int			n		= 0;
				int			nLeft	= 0;
				for (size_t i = 0; i < anRow.size(); ++i)
				{
					if (anRow[i] == r)
					{
						const int	nAdd	= nSpare * (n + 1) / nCount - nSpare * n / nCount;
						m_aRect[i].x = nLeft;
						m_aRect[i].width += nAdd;
						nLeft += m_aRect[i].width;
						++n;
					}
				}
			}
		}
		// 選んでいるタブの段は、ページのすぐ上にする
		// 選んでいるタブの段を一番下にして、縦の位置を決める---------------------------------------
		const int	nSel		= std::max(m_pBook->GetSelection(), 0);
		const int	nSelRow		= anRow[static_cast<size_t>(nSel)];
		for (size_t i = 0; i < anRow.size(); ++i)
		{
			const int	nOrder	= (anRow[i] - nSelRow + nRows - 1) % nRows;		// 上から何段目か
			m_aRect[i].x += nRaise;
			m_aRect[i].y = nRaise + nOrder * nHeight;
		}
		// 帯の高さが変わったら、親の配置をやり直す-------------------------------------------------
		const int	nTotal	= nRaise + nRows * nHeight + FromDIP(LINE);
		if (nTotal != m_nHeight)
		{
			m_nHeight = nTotal;
			SetMinSize(wxSize(-1, nTotal));
			// 大きさの通知の中では、並べ直せない
			m_pBook->CallAfter([pBook = m_pBook] { pBook->Layout(); });
		}
		Refresh();
	}

private:
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CHsTabStrip::DrawTab
	// [機能]	タブを1つ描く
	// [引数]	dc			: 描画先
	//			i			: タブの番号(0から)
	//			bSelected	: true:選んでいるタブ。周りへ広げて描く
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void DrawTab(wxDC& dc, size_t i, bool bSelected)
	{
		const int	nRaise	= FromDIP(RAISE);
		wxRect		rect	= m_aRect[i];
		if (bSelected)
		{
			rect.x -= nRaise;
			rect.y -= nRaise;
			rect.width += 2 * nRaise;
			rect.height += nRaise + 1;		// 下の枠の線を消してページにつなげる
		}
		// 背景-------------------------------------------------------------------------------------
		dc.SetPen(*wxTRANSPARENT_PEN);
		dc.SetBrush(SysColour(wxSYS_COLOUR_3DFACE));
		dc.DrawRectangle(rect);
		// 左、上、右の立体の枠---------------------------------------------------------------------
		const int	x0	= rect.x;
		const int	y0	= rect.y;
		const int	x1	= rect.GetRight();
		const int	y1	= rect.GetBottom();
		Line(dc, wxSYS_COLOUR_3DHIGHLIGHT, x0, y0 + 2, x0, y1);
		Line(dc, wxSYS_COLOUR_3DHIGHLIGHT, x0 + 1, y0 + 1, x0 + 1, y0 + 1);
		Line(dc, wxSYS_COLOUR_3DHIGHLIGHT, x0 + 2, y0, x1 - 2, y0);
		Line(dc, wxSYS_COLOUR_3DSHADOW, x1 - 1, y0 + 2, x1 - 1, y1);
		Line(dc, wxSYS_COLOUR_3DDKSHADOW, x1 - 1, y0 + 1, x1 - 1, y0 + 1);
		Line(dc, wxSYS_COLOUR_3DDKSHADOW, x1, y0 + 2, x1, y1);

		// 文字は左寄せ。選んでいないタブは少し下げる
		const int	x	= rect.x + FromDIP(bSelected ? 7 : 4);
		const int	y	= m_aRect[i].y + FromDIP(bSelected ? 0 : 2);
		dc.SetTextForeground(SysColour(wxSYS_COLOUR_BTNTEXT));
		dc.DrawText(m_astrTitle[i], x, y);
		if (bSelected && HasFocus())
		{
			wxRect	rectFocus(m_aRect[i]);
			rectFocus.Deflate(FromDIP(2), 1);
			wxRendererNative::Get().DrawFocusRect(this, dc, rectFocus);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CHsTabStrip::OnPaint
	// [機能]	帯の全体を描く。選んでいるタブは最後に重ねる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void OnPaint(wxPaintEvent&)
	{
		wxAutoBufferedPaintDC	dc(this);
		dc.SetBackground(wxBrush(SysColour(wxSYS_COLOUR_3DFACE)));
		dc.Clear();
		dc.SetFont(GetFont());
		const wxSize	size	= GetClientSize();
		const int		nLine	= FromDIP(LINE);
		// ページの枠の上の線
		for (int i = 0; i < nLine; ++i)
		{
			Line(dc, i == 0 ? wxSYS_COLOUR_3DHIGHLIGHT : wxSYS_COLOUR_3DLIGHT, 0, size.y - nLine + i,
				size.x - 1, size.y - nLine + i);
		}
		// 縦の位置の順に並べる---------------------------------------------------------------------
		const int	nSel	= m_pBook->GetSelection();
		// 上の段から描く
		wxVector<size_t>	anOrder;
		for (size_t i = 0; i < m_aRect.size(); ++i)
		{
			size_t	n	= anOrder.size();
			while (n > 0 && m_aRect[anOrder[n - 1]].y > m_aRect[i].y)
			{
				--n;
			}
			anOrder.insert(anOrder.begin() + n, i);
		}
		// 選んでいないタブ、選んでいるタブの順に描く-----------------------------------------------
		for (const size_t i : anOrder)
		{
			if (static_cast<int>(i) != nSel)
			{
				DrawTab(dc, i, false);
			}
		}
		if (nSel >= 0 && nSel < static_cast<int>(m_aRect.size()))
		{
			DrawTab(dc, static_cast<size_t>(nSel), true);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CHsTabStrip::OnClick
	// [機能]	押した位置のタブを選ぶ
	// [引数]	event	: マウスのイベント
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void OnClick(wxMouseEvent& event)
	{
		for (size_t i = 0; i < m_aRect.size(); ++i)
		{
			if (m_aRect[i].Contains(event.GetPosition()))
			{
				m_pBook->SetSelection(i);
				break;
			}
		}
		SetFocus();		// ページの切替で移ったフォーカスを戻す(旧版はタブに残る)
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CHsTabStrip::OnKey
	// [機能]	矢印キーで隣のタブへ移る。端は反対側へ回る
	//			Tab キーはフォーカスを移す
	// [引数]	event	: キーのイベント
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void OnKey(wxKeyEvent& event)
	{
		switch (event.GetKeyCode())
		{
		case WXK_RIGHT:
		case WXK_DOWN:
			m_pBook->Advance(1);
			break;
		case WXK_LEFT:
		case WXK_UP:
			m_pBook->Advance(-1);
			break;
		case WXK_TAB:
			Navigate(event.ShiftDown() ? wxNavigationKeyEvent::IsBackward : wxNavigationKeyEvent::IsForward);
			return;
		default:
			event.Skip();
			return;
		}
		SetFocus();
	}

	CHsTabBook*			m_pBook;			// 親のタブ
	wxArrayString		m_astrTitle;		// タブの見出し
	wxVector<wxRect>	m_aRect;			// タブの位置 [px]
	int					m_nHeight	= 0;	// 帯の高さ [px]。0 は未決定
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsTabBook::CHsTabBook
// [機能]	タブの帯とページの入れ物を作って縦に並べる
// [引数]	pParent	: 親ウィンドウ
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsTabBook::CHsTabBook(wxWindow* pParent)
	: wxPanel(pParent)
{
	m_pStrip	= new CHsTabStrip(this);
	m_pPages	= new wxSimplebook(this, wxID_ANY);
	wxBoxSizer*	pTop	= new wxBoxSizer(wxVERTICAL);
	pTop->Add(m_pStrip, 0, wxEXPAND);
	pTop->Add(m_pPages, 1, wxEXPAND | wxALL, FromDIP(PAGE_GAP));
	SetSizer(pTop);
	Bind(wxEVT_PAINT, &CHsTabBook::OnPaint, this);
	Bind(wxEVT_SIZE, [this](wxSizeEvent& event) { event.Skip(); Refresh(); });
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsTabBook::GetPageParent
// [機能]	ページの親にするウィンドウを取得する
// [引数]	なし
// [戻値]	ページの入れ物
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxWindow* CHsTabBook::GetPageParent() const
{
	return m_pPages;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsTabBook::AddPage
// [機能]	ページとタブを末尾に加える
// [引数]	pPage		: ページ。GetPageParent() の子として作ったもの
//			strTitle	: タブの見出し
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsTabBook::AddPage(wxWindow* pPage, const wxString& strTitle)
{
	m_pPages->AddPage(pPage, strTitle);
	m_pStrip->Add(strTitle);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsTabBook::GetSelection
// [機能]	選んでいるページの番号を取得する
// [引数]	なし
// [戻値]	ページ番号(0から)
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CHsTabBook::GetSelection() const
{
	return m_pPages->GetSelection();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsTabBook::GetPageCount
// [機能]	ページの数を取得する
// [引数]	なし
// [戻値]	ページの数
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
size_t CHsTabBook::GetPageCount() const
{
	return m_pPages->GetPageCount();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsTabBook::SetSelection
// [機能]	ページを切り替え、切替の通知を出す
// [引数]	nPage	: ページ番号(0から)
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsTabBook::SetSelection(size_t nPage)
{
	m_pPages->SetSelection(nPage);
	m_pStrip->Arrange();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsTabBook::ChangeSelection
// [機能]	ページを切り替える。通知は出さない
// [引数]	nPage	: ページ番号(0から)
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsTabBook::ChangeSelection(size_t nPage)
{
	m_pPages->ChangeSelection(nPage);
	m_pStrip->Arrange();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsTabBook::Advance
// [機能]	指定の数だけ先のページへ移る。端は反対側へ回る
// [引数]	nStep	: 進む数。負は前へ戻る
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsTabBook::Advance(int nStep)
{
	const int	nCount	= static_cast<int>(GetPageCount());
	if (nCount > 0)
	{
		SetSelection(static_cast<size_t>((GetSelection() + nStep % nCount + nCount) % nCount));
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsTabBook::OnPaint
// [機能]	ページの枠の左、右、下の線を描く(上は帯が描く)
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsTabBook::OnPaint(wxPaintEvent&)
{
	wxPaintDC		dc(this);
	const wxSize	size	= GetClientSize();
	const int		nTop	= m_pStrip->GetRect().GetBottom() + 1;
	for (int i = 0; i < FromDIP(LINE); ++i)
	{
		const bool	bOuter	= i == 0;
		Line(dc, bOuter ? wxSYS_COLOUR_3DHIGHLIGHT : wxSYS_COLOUR_3DLIGHT, i, nTop, i, size.y - 1 - i);
		Line(dc, bOuter ? wxSYS_COLOUR_3DDKSHADOW : wxSYS_COLOUR_3DSHADOW, size.x - 1 - i, nTop, size.x - 1 - i,
			size.y - 1 - i);
		Line(dc, bOuter ? wxSYS_COLOUR_3DDKSHADOW : wxSYS_COLOUR_3DSHADOW, i, size.y - 1 - i, size.x - 1 - i,
			size.y - 1 - i);
	}
}
