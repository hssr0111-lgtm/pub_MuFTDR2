//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	Progress.cpp
//	目的		:	時間のかかる処理の進捗と中止
//	作成		:	2026/12/24	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "Progress.h"

#include <algorithm>

#include <wx/button.h>
#include <wx/dcclient.h>
#include <wx/dialog.h>
#include <wx/evtloop.h>
#include <wx/panel.h>
#include <wx/settings.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/utils.h>

#include "WxText.h"

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsProgressBarクラスの宣言、進捗の棒
// [備考]	旧版の棒(視覚効果のない PBS_SMOOTH)に合わせ、凹んだ枠の中を、選択の色で切れ目なく塗る
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsProgressBar : public wxPanel
{
public:
	explicit CHsProgressBar(wxWindow* pParent)
		: wxPanel(pParent, wxID_ANY, wxDefaultPosition, wxDefaultSize, wxBORDER_STATIC)
	{
		SetBackgroundStyle(wxBG_STYLE_PAINT);
		Bind(wxEVT_PAINT, &CHsProgressBar::OnPaint, this);
	}

	// 塗る割合(0～1)を設定する
	void SetRatio(double dRatio)
	{
		m_dRatio = std::clamp(dRatio, 0.0, 1.0);
		Refresh(false);
	}

private:
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CHsProgressBar::OnPaint
	// [機能]	割合の分だけ棒を塗る
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void OnPaint(wxPaintEvent&)
	{
		wxPaintDC		dc(this);
		const wxSize	size	= GetClientSize();
		dc.SetBackground(wxBrush(wxSystemSettings::GetColour(wxSYS_COLOUR_BTNFACE)));
		dc.Clear();
		dc.SetPen(*wxTRANSPARENT_PEN);
		dc.SetBrush(wxBrush(wxSystemSettings::GetColour(wxSYS_COLOUR_HIGHLIGHT)));
		dc.DrawRectangle(0, 0, static_cast<int>(size.x * m_dRatio), size.y);
	}

	double	m_dRatio	= 0.0;	// 塗る割合(0～1)
};

namespace
{
	constexpr int	DELAY_MS	= 100;		// これより早く終わる処理では窓を出さない(一瞬の点滅を避ける)
	constexpr int	UPDATE_MS	= 60;		// 描き直しの間隔

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Percent
	// [機能]	進み具合を百分率にする
	// [引数]	nDone	: 済んだ量
	//			nTotal	: 全体の量
	// [戻値]	0～100。全体が 0 以下なら 0
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int Percent(int64_t nDone, int64_t nTotal)
	{
		return nTotal > 0 ? static_cast<int>(std::clamp(100.0 * static_cast<double>(nDone) / static_cast<double>(nTotal),
			0.0, 100.0)) : 0;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsProgressWnd::CHsProgressWnd
// [機能]	進捗の窓を作って表示し、他の窓を操作できないようにする
// [引数]	pParent		: 親ウィンドウ
//			strTitle	: 題名
//			nRows		: 段の数(1～MAX_ROWS)
//			bPercent	: true:経過時間に1段目の%を付ける(旧版の1段の窓)
//			nTextLen	: 状況の文の幅(文字数)
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsProgressWnd::CHsProgressWnd(wxWindow* pParent, const wxString& strTitle, int nRows, bool bPercent, int nTextLen)
	: m_nRows(std::clamp(nRows, 1, MAX_ROWS)), m_bPercent(bPercent)
{
	// 窓と経過時間---------------------------------------------------------------------------------
	// 旧版と同じく、閉じるボタンのない窓にする
	m_pDialog = new wxDialog(pParent, wxID_ANY, strTitle, wxDefaultPosition, wxDefaultSize, wxCAPTION);
	const int	nChar	= m_pDialog->GetCharWidth();
	const int	nLine	= m_pDialog->GetCharHeight();
	const int	nGap	= nLine / 2;
	wxBoxSizer*	pSizer	= new wxBoxSizer(wxVERTICAL);
	m_pTime = new wxStaticText(m_pDialog, wxID_ANY, U("経過時間 : "));
	pSizer->Add(m_pTime, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, nChar);
	// 段ごとの文と棒-------------------------------------------------------------------------------
	for (int i = 0; i < m_nRows; ++i)
	{
		SRow&		row		= m_aRow[i];
		wxBoxSizer*	pLine	= new wxBoxSizer(wxHORIZONTAL);
		row.m_pText = new wxStaticText(m_pDialog, wxID_ANY, wxString(), wxDefaultPosition,
			wxSize(nChar * nTextLen, -1), wxST_NO_AUTORESIZE | wxST_ELLIPSIZE_MIDDLE);
		row.m_pStat = new wxStaticText(m_pDialog, wxID_ANY, wxString(), wxDefaultPosition,
			wxSize(m_pDialog->GetTextExtent("000000000 / 000000000 (100%)").x, -1),
			wxALIGN_RIGHT | wxST_NO_AUTORESIZE);
		row.m_pBar = new CHsProgressBar(m_pDialog);
		row.m_pBar->SetMinSize(wxSize(-1, nLine * 3 / 2));
		pLine->Add(row.m_pText, 1, wxALIGN_BOTTOM);
		pLine->Add(row.m_pStat, 0, wxALIGN_BOTTOM | wxLEFT, nChar);
		pSizer->Add(pLine, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, nChar);
		pSizer->Add(row.m_pBar, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, nChar);
	}
	// 中止ボタンと閉じる操作-----------------------------------------------------------------------
	// wxID_CANCEL は Esc でも押される
	wxButton*	pCancel	= new wxButton(m_pDialog, wxID_CANCEL, U("中止"));
	pCancel->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { m_bCanceled = true; });
	m_pDialog->Bind(wxEVT_CLOSE_WINDOW, [this](wxCloseEvent& event)
	{
		m_bCanceled = true;
		event.Veto();
	});
	pSizer->Add(pCancel, 0, wxALIGN_CENTER_HORIZONTAL | wxALL, nGap);
	// 表示-----------------------------------------------------------------------------------------
	m_pDialog->SetSizerAndFit(pSizer);
	m_pDialog->CentreOnParent();
	// 他の窓は操作できないようにする
	m_pDisabler.reset(new wxWindowDisabler(m_pDialog));
	m_pDialog->Show();
	pCancel->SetFocus();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsProgressWnd::~CHsProgressWnd
// [機能]	親を操作できる状態に戻してから、窓を閉じる
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsProgressWnd::~CHsProgressWnd()
{
	m_pDisabler.reset();
	// Destroy() は後回しになり、次のメッセージの間も窓が残るので delete する
	delete m_pDialog;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsProgressWnd::IsUpdateTime
// [機能]	描き直す時刻かを調べる。行の内容はこのときだけ設定すればよい
// [引数]	なし
// [戻値]	true:前の描き直しから UPDATE_MS 以上たった
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsProgressWnd::IsUpdateTime() const
{
	return m_refresh.Time() >= UPDATE_MS;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsProgressWnd::SetRow
// [機能]	段の文と進み具合を設定する
// [引数]	nRow	: 段の番号。範囲外は何もしない
//			strText	: 状況の文
//			nDone	: 済んだ量
//			nTotal	: 全体の量
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsProgressWnd::SetRow(int nRow, const wxString& strText, int64_t nDone, int64_t nTotal)
{
	if (nRow < 0 || nRow >= m_nRows)
	{
		return;
	}
	const SRow&	row			= m_aRow[nRow];
	const int	nPercent	= Percent(nDone, nTotal);
	if (row.m_pText->GetLabel() != strText)
	{
		row.m_pText->SetLabelText(strText);
	}
	row.m_pStat->SetLabel(wxString::Format("%lld / %lld (%d%%)", static_cast<long long>(nDone),
		static_cast<long long>(nTotal), nPercent));
	row.m_pBar->SetRatio(nTotal > 0 ? static_cast<double>(nDone) / static_cast<double>(nTotal) : 0.0);
	if (nRow == 0)
	{
		m_nPercent = nPercent;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsProgressWnd::Refresh
// [機能]	経過時間を更新して描き直し、中止ボタンなどの入力を受け付ける
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsProgressWnd::Refresh()
{
	wxString	strTime	= wxString::Format(U("経過時間 : %.1f sec"), m_watch.Time() / 1000.0);
	if (m_bPercent)
	{
		strTime += wxString::Format(" (%d%%)", m_nPercent);
	}
	m_pTime->SetLabel(strTime);
	m_pDialog->Update();
	wxEventLoopBase*	pLoop	= wxEventLoopBase::GetActive();
	if (pLoop && !pLoop->IsYielding())
	{
		pLoop->YieldFor(wxEVT_CATEGORY_UI | wxEVT_CATEGORY_USER_INPUT);
	}
	m_refresh.Start();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsConfirmExpand
// [機能]	周波数ごとの表を引き伸ばす前に、大きさを示して続けるか聞く
// [引数]	pParent		: 画面の親
//			nNow		: 今のデータの大きさ [byte]
//			nExpanded	: 引き伸ばした後の大きさ [byte]
//			bSave		: true:保存のための引き伸ばし
// [戻値]	true:続ける
// [備考]	既定は「いいえ」
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsConfirmExpand(wxWindow* pParent, int64_t nNow, int64_t nExpanded, bool bSave)
{
	constexpr double	MB	= 1024.0 * 1024.0;
	wxString	str	= U("周波数の違うデータや欠測を省いたデータを、一番高い周波数の表に引き伸ばします。") + "\n"
		+ wxString::Format(U("データの大きさ: %.1f MB → %.1f MB"), static_cast<double>(nNow) / MB,
			static_cast<double>(nExpanded) / MB);
	if (bSave)
	{
		str += "\n" + U("BLOSC2 圧縮で間引かずに保存すれば、小さいまま保存できます。");
	}
	return HsUi().ConfirmNo(pParent, str + "\n" + U("続けますか？"));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CProgressBox::OnProgress
// [機能]	進捗の窓を必要になったときに作り、進み具合を表示する
// [引数]	nDone	: 済んだ量
//			nTotal	: 全体の量
// [戻値]	true:続ける、false:中止
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CProgressBox::OnProgress(int64_t nDone, int64_t nTotal)
{
	// 中止の確認-----------------------------------------------------------------------------------
	if (!(HsUi().*m_fnHook)(nDone, nTotal) || (m_pWnd && m_pWnd->IsCanceled()))
	{
		return false;
	}
	// 窓を作るか、描き直す時刻まで待つ-------------------------------------------------------------
	const bool	bNew	= !m_pWnd;
	if (bNew)
	{
		if (m_watch.Time() < (m_nDelay < 0 ? DELAY_MS : m_nDelay) || nDone >= nTotal)
		{
			return true;
		}
		const int	nRows	= m_bStage ? 1 + (m_stage.nJobs > 1 ? 1 : 0) + (m_stage.nPhase > 0 ? 1 : 0) : 1;
		m_pWnd.reset(new CHsProgressWnd(m_pParent, m_strTitle, nRows, !m_bStage, 45));
	}
	else if (!m_pWnd->IsUpdateTime())
	{
		return true;
	}
	// 段の内容の表示-------------------------------------------------------------------------------
	if (!m_bStage)
	{
		m_pWnd->SetRow(0, m_strText, nDone, nTotal);
	}
	else
	{
		int	nRow	= 0;
		if (m_stage.nJobs > 1)
		{
			m_pWnd->SetRow(nRow++, wxString::Format(U("%d番目のデータ処理中"), static_cast<int>(m_stage.nJob + 1)),
				m_stage.nJob + 1, m_stage.nJobs);
		}
		if (m_stage.nPhase > 0)
		{
			const char*	pszPhase	= m_stage.nPhase == HS_PHASE_AVERAGE ? "平均計算中" : "積分計算中";
			m_pWnd->SetRow(nRow++, U(pszPhase), m_stage.nPhase, HS_PHASE_COUNT);
		}
		m_pWnd->SetRow(nRow, m_strText, m_stage.nDone, m_stage.nTotal);
	}
	m_pWnd->Refresh();
	return !m_pWnd->IsCanceled();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CBatchProgress::OnProgress
// [機能]	全体とファイルの進み具合を表示する
// [引数]	nDone	: 下の段の済んだ量
//			nTotal	: 下の段の全体の量
// [戻値]	true:続ける、false:中止
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CBatchProgress::OnProgress(int64_t nDone, int64_t nTotal)
{
	if (m_bCanceled || !HsUi().OnBatchProgress(nDone, nTotal) || (m_pWnd && m_pWnd->IsCanceled()))
	{
		m_bCanceled = true;
		return false;
	}
	// 窓を作るか、描き直す時刻まで待つ-------------------------------------------------------------
	if (!m_pWnd)
	{
		if (m_watch.Time() < DELAY_MS)
		{
			return true;
		}
		m_pWnd.reset(new CHsProgressWnd(m_pParent, m_strTitle, 2, false, 70));
	}
	else if (!m_bChanged && !m_pWnd->IsUpdateTime())
	{
		return true;
	}
	// 2つの段の表示--------------------------------------------------------------------------------
	m_bChanged = false;
	m_pWnd->SetRow(0, m_strFile, static_cast<int64_t>(m_nIndex) + 1, static_cast<int64_t>(m_nFiles));
	m_pWnd->SetRow(1, m_strStep, nDone, nTotal);
	m_pWnd->Refresh();
	m_bCanceled = m_pWnd->IsCanceled();
	return !m_bCanceled;
}
