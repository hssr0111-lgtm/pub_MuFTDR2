//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	EventListDlg.cpp
//	目的		:	イベント一覧の条件の設定画面
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "EventListDlg.h"

#include <algorithm>
#include <climits>

#include <wx/button.h>
#include <wx/choice.h>
#include <wx/sizer.h>
#include <wx/stattext.h>

#include "Dialogs.h"
#include "WxText.h"

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CEventListDlg::CEventListDlg
// [機能]	「イベント一覧」の条件の画面を作る
// [引数]	pParent	: 親のウィンドウ
//			data	: 対象のデータ
//			cond	: 前回の条件
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CEventListDlg::CEventListDlg(wxWindow* pParent, const CHsDataMF& data, const HsEventCond& cond)
	: wxDialog(pParent, wxID_ANY, U("イベント一覧"))
{
	HsInitDialog(*this);
	wxFlexGridSizer*	pBody	= new wxFlexGridSizer(2, FromDIP(6), FromDIP(8));
	pBody->AddGrowableCol(1);
	const auto	Add	= [this, pBody](const char* pszLabel, wxWindow* pWnd)
	{
		pBody->Add(HsNewLabel(this, pszLabel), 0, wxALIGN_CENTRE_VERTICAL);
		pBody->Add(pWnd, 0, wxALIGN_CENTRE_VERTICAL);
	};

	// 区間の決め方と項目===========================================================================
	wxArrayString	astrKind;
	astrKind.Add(U("欠測で区切る"));
	astrKind.Add(U("読み取り線から次の線まで"));
	astrKind.Add(U("読み取り線の組（1～2本目、3～4本目、…）"));
	m_pKind = new wxChoice(this, ID_KIND, wxDefaultPosition, wxDefaultSize, astrKind);
	m_pKind->SetSelection(static_cast<int>(cond.eKind));
	Add("区間の決め方", m_pKind);
	wxArrayString	astrChannel;
	for (int i = 0; i < data.GetChannels(); ++i)
	{
		const CHsScaleData&	channel	= data.GetChannel(i);
		astrChannel.Add(ToWx(channel.GetDataName()) + "(" + ToWx(channel.GetTagName()) + ")");
	}
	m_pChannel = new wxChoice(this, ID_CHANNEL, wxDefaultPosition, wxDefaultSize, astrChannel);
	m_pChannel->SetSelection(cond.nChannel >= 0 && cond.nChannel < data.GetChannels() ? cond.nChannel : 0);
	Add("項目", m_pChannel);

	// 長さ=========================================================================================
	const auto	Number	= [this](int nId, int64_t nValue)
	{
		CHsNumberText*	pEdit	= new CHsNumberText(this, nId, 0, HsDlu(this, 50));
		pEdit->SetRange(1, INT_MAX);
		pEdit->SetNumber(HsClampInt(std::max<int64_t>(nValue, 1)));
		return pEdit;
	};
	m_pMissing		= Number(ID_MISSING, cond.nMissing);
	Add("欠測の長さ[点]", m_pMissing);
	m_pMinLength	= Number(ID_MIN_LENGTH, cond.nMinLength);
	Add("最小の長さ[点]", m_pMinLength);

	// ボタンと配置=================================================================================
	wxButton*	pOk		= HsNewDluButton(this, wxID_OK, "実行", 35);
	pOk->SetDefault();
	wxButton*	pCancel	= HsNewDluButton(this, wxID_CANCEL, "中止", 35);
	m_pKind->Bind(wxEVT_CHOICE, [this](wxCommandEvent&) { UpdateEnable(); });
	UpdateEnable();
	HsFinishDialog(*this, pBody, HsSpreadButtons({ pOk, pCancel }));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CEventListDlg::GetCond
// [機能]	画面の条件を返す
// [引数]	なし
// [戻値]	条件
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
HsEventCond CEventListDlg::GetCond() const
{
	HsEventCond	cond;
	cond.eKind		= static_cast<EHsEventKind>(std::max(m_pKind->GetSelection(), 0));
	cond.nChannel	= std::max(m_pChannel->GetSelection(), 0);
	cond.nMissing	= std::max(m_pMissing->GetInt(), 1);
	cond.nMinLength	= std::max(m_pMinLength->GetInt(), 1);
	return cond;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CEventListDlg::UpdateEnable
// [機能]	欠測の長さは、欠測で区切るときだけ入力できる
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CEventListDlg::UpdateEnable()
{
	m_pMissing->Enable(m_pKind->GetSelection() == static_cast<int>(EHsEventKind::Missing));
}
