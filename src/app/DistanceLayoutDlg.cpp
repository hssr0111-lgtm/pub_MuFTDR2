//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	DistanceLayoutDlg.cpp
//	目的		:	距離順の配置の指定
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "DistanceLayoutDlg.h"

#include <algorithm>
#include <cmath>

#include <wx/checkbox.h>
#include <wx/choice.h>
#include <wx/sizer.h>
#include <wx/stattext.h>

#include "Dialogs.h"
#include "UiHost.h"
#include "WxText.h"

namespace
{
	// 対象の名前。並びは EHsLayoutTarget の順
	const char* const	TARGET_NAMES[]	=
	{
		"上下 (Z)", "南北 (N)", "東西 (E)", "1 成分", "2 成分", "3 成分", "X 成分", "Y 成分",
		"加速度(上下)", "変位(上下)", "合成加速度", "震度",
	};
	static_assert(sizeof(TARGET_NAMES) / sizeof(TARGET_NAMES[0]) == static_cast<size_t>(EHsLayoutTarget::Count));

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FirstReal
	// [機能]	拡張情報の実数の値を、値を持つ最初のチャンネルから読む
	// [引数]	data	: データ
	//			pszName	: 名前
	//			dValue	: 値の格納先
	// [戻値]	true:あった
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool FirstReal(const CHsDataMF& data, const char* pszName, double& dValue)
	{
		for (int i = 0; i < data.GetChannels(); ++i)
		{
			if (data.GetChannel(i).GetExt().GetReal(pszName, dValue))
			{
				return true;
			}
		}
		return false;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	EventText
	// [機能]	震源の名前とマグニチュードの表示を作る
	// [引数]	data	: データ
	// [戻値]	表示する文字列。どちらもなければ空
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString EventText(const CHsDataMF& data)
	{
		wxString	str;
		CHsString	strName;
		for (int i = 0; i < data.GetChannels(); ++i)
		{
			if (data.GetChannel(i).GetExt().GetText("ev_name", strName))
			{
				str = ToWx(strName);
				break;
			}
		}
		double	dMag	= 0.0;
		if (FirstReal(data, "ev_mag", dMag))
		{
			str += (str.empty() ? wxString() : wxString("  ")) + wxString::Format("M%.1f", dMag);
		}
		return str;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CDistanceLayoutDlg::CDistanceLayoutDlg
// [機能]	画面を組み立てて、震源の位置と今の指定を表示する
// [引数]	pParent	: 親ウィンドウ
//			data	: 対象のデータ
//			option	: 今の指定
// [戻値]	なし
// [備考]	震源の欄の初めの値は、拡張情報の ev_lat と ev_lon
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CDistanceLayoutDlg::CDistanceLayoutDlg(wxWindow* pParent, const CHsDataMF& data, const HsDistanceOption& option)
	: wxDialog(pParent, wxID_ANY, U("距離順に並べる"))
	, m_data(data)
	, m_option(option)
{
	HsInitDialog(*this);
	double	dLat	= 0.0;
	double	dLon	= 0.0;
	if (FirstReal(data, "ev_lat", dLat) && FirstReal(data, "ev_lon", dLon))
	{
		m_strLat	= wxString::Format("%.10g", dLat);
		m_strLon	= wxString::Format("%.10g", dLon);
	}

	// 項目名と入力欄===============================================================================
	wxFlexGridSizer*	pGrid	= new wxFlexGridSizer(2, FromDIP(6), FromDIP(8));
	// 名札は欄より先に作る(Alt キーで欄へ移るため)
	const auto			Edit	= [this, pGrid](const char* pszLabel, int nId, const wxString& strValue)
	{
		pGrid->Add(new wxStaticText(this, wxID_ANY, U(pszLabel)), 0, wxALIGN_CENTRE_VERTICAL);
		wxTextCtrl*	pEdit	= new wxTextCtrl(this, nId, strValue, wxDefaultPosition, HsDlu(this, 60));
		pGrid->Add(pEdit);
		return pEdit;
	};
	m_pLat = Edit("震源の緯度(&Y)", ID_LAT, m_strLat);
	m_pLon = Edit("震源の経度(&K)", ID_LON, m_strLon);

	pGrid->Add(new wxStaticText(this, wxID_ANY, U("対象(&T)")), 0, wxALIGN_CENTRE_VERTICAL);
	wxArrayString	astrTarget;
	for (const char* psz : TARGET_NAMES)
	{
		astrTarget.Add(U(psz));
	}
	m_pTarget = new wxChoice(this, ID_TARGET, wxDefaultPosition, wxDefaultSize, astrTarget);
	m_pTarget->SetSelection(static_cast<int>(m_option.eTarget));
	pGrid->Add(m_pTarget, 0, wxEXPAND);

	pGrid->Add(new wxStaticText(this, wxID_ANY, U("最大の本数(&N)")), 0, wxALIGN_CENTRE_VERTICAL);
	m_pLines = new CHsNumberText(this, ID_LINES, 0, HsDlu(this, 30));
	m_pLines->SetRange(1, HS_LAYOUT_LINES_MAX);
	m_pLines->SetNumber(m_option.nMaxLines);
	pGrid->Add(m_pLines);

	// 震源の名前、説明、自動で並べる指定-----------------------------------------------------------
	wxBoxSizer*	pBody	= new wxBoxSizer(wxVERTICAL);
	const wxString	strEvent	= EventText(data);
	if (!strEvent.empty())
	{
		// 名前の中の & は、そのまま表示する
		pBody->Add(new wxStaticText(this, wxID_ANY, wxControl::EscapeMnemonics(wxString::Format(U("震源: %s"), strEvent))), 0,
			wxBOTTOM, FromDIP(8));
	}
	pBody->Add(pGrid);
	pBody->Add(new wxStaticText(this, wxID_ANY, U("緯度、経度が初めの値のままか空なら、記録の震央距離を使う。")), 0,
		wxTOP, FromDIP(6));
	m_pAuto = new wxCheckBox(this, ID_AUTO, U("読み込んだときに自動で並べる(&U)"));
	m_pAuto->SetValue(m_option.bAuto);
	pBody->Add(m_pAuto, 0, wxTOP, FromDIP(8));

	// ボタンと配置=================================================================================
	wxButton*	pOk		= HsNewDluButton(this, wxID_OK, "OK");
	pOk->SetDefault();
	wxButton*	pCancel	= HsNewDluButton(this, wxID_CANCEL, "ｷｬﾝｾﾙ");
	HsFinishDialog(*this, pBody, HsSpreadButtons({ pOk, pCancel }));
	Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { if (ReadControls()) { EndModal(wxID_OK); } }, wxID_OK);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CDistanceLayoutDlg::ReadControls
// [機能]	欄を読み取り、指定と震源を決める
// [引数]	なし
// [戻値]	true:成功、false:誤りがあるか、並べられる観測点がない(知らせた後)
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CDistanceLayoutDlg::ReadControls()
{
	const auto	Fail	= [this](const char* pszMessage)
	{
		HsUi().Message(this, U(pszMessage), wxICON_EXCLAMATION);
		return false;
	};
	// 震源の位置-----------------------------------------------------------------------------------
	wxString	strLat	= m_pLat->GetValue();
	wxString	strLon	= m_pLon->GetValue();
	const bool	bSame	= strLat == m_strLat && strLon == m_strLon;
	strLat.Trim().Trim(false);
	strLon.Trim().Trim(false);
	m_bEpicenter = !bSame && !(strLat.empty() && strLon.empty());
	if (m_bEpicenter && (!strLat.ToCDouble(&m_epicenter.dLat) || !strLon.ToCDouble(&m_epicenter.dLon)
		|| !(std::fabs(m_epicenter.dLat) <= 90.0) || !(std::fabs(m_epicenter.dLon) <= 360.0)))
	{
		return Fail("緯度は -90～90、経度は -360～360 の数値を指定してください。");
	}
	// 対象と本数-----------------------------------------------------------------------------------
	const int	nTarget	= m_pTarget->GetSelection();
	if (nTarget >= 0 && nTarget < static_cast<int>(EHsLayoutTarget::Count))
	{
		m_option.eTarget = static_cast<EHsLayoutTarget>(nTarget);
	}
	m_option.nMaxLines	= std::clamp(m_pLines->GetInt(), 1, HS_LAYOUT_LINES_MAX);
	m_option.bAuto		= m_pAuto->GetValue();
	// 並べられる観測点があるか---------------------------------------------------------------------
	CHsLineChartCfgArray	cfg;
	if (HsLayoutByDistance(m_data, cfg, GetEpicenter(), m_option.eTarget, m_option.nMaxLines) == 0)
	{
		return Fail(m_bEpicenter ? "対象のチャンネルで、観測点の緯度、経度を持つものがありません。"
			: "対象のチャンネルで、震央距離を持つものがありません。");
	}
	return true;
}
