#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	StatusBar.h
//	目的		:	ステータスバー。欄の番号は GraphView.h の STATUS_*。CAP、NUM、日付、時刻は自分で更新する
//	作成		:	2026/12/24	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <wx/statusbr.h>
#include <wx/timer.h>

class wxStaticText;

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsStatusBarクラスの宣言、CAP、NUM、日付、時刻を自分で更新するステータスバー
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsStatusBar : public wxStatusBar
{
public:
	// 欄と部品を作り、更新のタイマーを始める
	explicit CHsStatusBar(wxWindow* pParent);

	//	メニューの説明を出す間は、メッセージの欄だけを全幅にする(旧版)
	void	SetWide(bool bWide);
	bool	IsWide() const			{ return m_bWide;	}	// 全幅の表示中か

private:
	void	UpdateIndicators();	// CAP、NUM、日付、時刻を更新する
	void	PlaceKeys();		// CAP と NUM の部品を欄の位置に置く

	wxTimer			m_timer;				// 表示の更新のタイマー
	wxStaticText*	m_pCap	= nullptr;		// 切れているときは灰色
	wxStaticText*	m_pNum	= nullptr;		// NumLock の表示。切れているときは灰色
	bool			m_bWide	= false;		// メッセージの欄を全幅にしている
};
