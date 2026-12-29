//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	StatusBar.cpp
//	目的		:	ステータスバー
//	作成		:	2026/12/24	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "StatusBar.h"

#include <algorithm>

#include <wx/log.h>
#include <wx/stattext.h>
#include <wx/utils.h>

#include "GraphView.h"
#include "platform/HsPlatformApp.h"

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsStatusBar::CHsStatusBar
// [機能]	欄と CAP、NUM の部品を作り、500 ミリ秒ごとの更新を始める
// [引数]	pParent	: 親ウィンドウ
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsStatusBar::CHsStatusBar(wxWindow* pParent)
	: wxStatusBar(pParent, wxID_ANY)
	, m_timer(this)
{
	SetFieldsCount(STATUS_FIELDS);
	m_pCap = new wxStaticText(this, wxID_ANY, "CAP");
	m_pNum = new wxStaticText(this, wxID_ANY, "NUM");
	SetWide(false);
	Bind(wxEVT_SIZE, [this](wxSizeEvent& event) { PlaceKeys(); event.Skip(); });
	Bind(wxEVT_TIMER, [this](wxTimerEvent&) { UpdateIndicators(); });
	UpdateIndicators();
	m_timer.Start(500);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsStatusBar::SetWide
// [機能]	メッセージの欄だけを全幅にするか、全部の欄を表示するかを切り替える
// [引数]	bWide	: true:全幅にする
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsStatusBar::SetWide(bool bWide)
{
	// 幅を 0 にした欄にも文字の端が残るため、広げる間は空にする
	if (bWide != m_bWide)
	{
		for (int i = STATUS_MESSAGE + 1; i < STATUS_FIELDS; ++i)
		{
			if (bWide)
			{
				PushStatusText(wxString(), i);
			}
			else
			{
				PopStatusText(i);
			}
		}
	}
	m_bWide = bWide;
	// 右端の欄は、大きさを変えるつまみの分を含む
	// 欄の幅の設定---------------------------------------------------------------------------------
	int	anWidth[STATUS_FIELDS]	= { -1, FromDIP(110), FromDIP(190), FromDIP(36), FromDIP(40), FromDIP(80), FromDIP(76) };
#ifdef __WXGTK__
	anWidth[STATUS_DATE]	= std::max(anWidth[STATUS_DATE], GetTextExtent(HsPlatformDateText()).x + FromDIP(12));
	anWidth[STATUS_TIME]	= std::max(anWidth[STATUS_TIME], GetTextExtent(HsPlatformTimeText()).x + FromDIP(36));
#endif
	if (bWide)
	{
		for (int i = STATUS_MESSAGE + 1; i < STATUS_FIELDS; ++i)
		{
			anWidth[i] = 0;
		}
	}
	SetStatusWidths(STATUS_FIELDS, anWidth);
	m_pCap->Show(!bWide);
	m_pNum->Show(!bWide);
	PlaceKeys();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsStatusBar::PlaceKeys
// [機能]	CAP と NUM の部品を、欄の位置に合わせて置く
// [引数]	なし
// [戻値]	なし
// [備考]	wxStatusBar は sizer を持てないので、位置を直接指定する
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsStatusBar::PlaceKeys()
{
	if (m_bWide)		// 欄がない
	{
		return;
	}
	const wxLogNull		noLog;		// 大きさが決まる前は、欄の位置を取れない
	wxStaticText* const	apText[]	= { m_pCap, m_pNum };
	const int			anField[]	= { STATUS_CAP, STATUS_NUM };
	for (int i = 0; i < 2; ++i)
	{
		wxRect	rect;
		if (GetFieldRect(anField[i], rect))
		{
			apText[i]->SetSize(wxRect(wxPoint(), apText[i]->GetBestSize()).CentreIn(rect));
		}
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsStatusBar::UpdateIndicators
// [機能]	キーの状態と日付、時刻を表示に反映する
// [引数]	なし
// [戻値]	なし
// [備考]	全幅の表示中は、日付と時刻を書き換えない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsStatusBar::UpdateIndicators()
{
	m_pCap->Enable(wxGetKeyState(WXK_CAPITAL));
	m_pNum->Enable(wxGetKeyState(WXK_NUMLOCK));
	if (!m_bWide)
	{
		SetStatusText(HsPlatformDateText(), STATUS_DATE);
		SetStatusText(HsPlatformTimeText(), STATUS_TIME);
	}
}
