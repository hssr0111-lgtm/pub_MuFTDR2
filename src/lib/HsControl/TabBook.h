#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	TabBook.h
//	目的		:	旧版の形のタブ(CHsTabCtrl)。幅が足りなければ複数段になる
//	作成		:	2026/12/24	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <wx/panel.h>

class CHsTabStrip;
class wxSimplebook;

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsTabBookクラスの宣言、旧版の形のタブとページの切替
//			タブの帯(CHsTabStrip)と wxSimplebook を縦に並べる
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsTabBook : public wxPanel
{
public:
	// タブの帯とページの入れ物を作る
	explicit CHsTabBook(wxWindow* pParent);

	//	ページは GetPageParent() の子として作る
	wxWindow*	GetPageParent() const;
	void		AddPage(wxWindow* pPage, const wxString& strTitle);	// ページを末尾に加える
	int			GetSelection() const;								// 選んでいるページの番号
	size_t		GetPageCount() const;								// ページの数
	//	ページの切替の通知(wxEVT_BOOKCTRL_PAGE_CHANGED)を出す
	void		SetSelection(size_t nPage);
	//	通知を出さない
	void		ChangeSelection(size_t nPage);
	//	nStep だけ先のページ。端は反対側へ回る
	void		Advance(int nStep);

private:
	void		OnPaint(wxPaintEvent& event);	// ページの枠を描く

	// 子ウィンドウはwxが破棄する
	CHsTabStrip*	m_pStrip	= nullptr;	// タブの帯
	wxSimplebook*	m_pPages	= nullptr;	// ページの入れ物
};
