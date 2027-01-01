//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	SpectrumDlg.cpp
//	目的		:	スペクトルの画面
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "SpectrumDlg.h"

#include <algorithm>

#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/choice.h>
#include <wx/panel.h>
#include <wx/scrolwin.h>
#include <wx/filename.h>
#include <wx/sizer.h>
#include <wx/splitter.h>
#include <wx/stattext.h>
#include <wx/utils.h>
#include <wx/wrapsizer.h>

#include "AppSettings.h"
#include "Dialogs.h"
#include "Progress.h"
#include "SpectrumGraph.h"
#include "SpectrumPictureDlg.h"
#include "TableGrid.h"
#include "UiHost.h"
#include "WxText.h"
#include "lib/base/HsFile.h"
#include "platform/HsPlatformGraph.h"

namespace
{
	constexpr long	PROGRESS_DELAY	= 1000;		// これより早く終わる計算では、進捗の窓を出さない [ms]
	constexpr int	LIST_WIDTH		= 230;		// 線の一覧の幅の既定 [DIP]
	constexpr int	LIST_MIN		= 100;		// 図と一覧の幅の下限 [DIP]
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSpectrumDlg::CountLines
// [機能]	操作中の面に表示している線の数を返す
// [引数]	doc	: 文書
// [戻値]	本数
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CSpectrumDlg::CountLines(const CMuFTDRDoc& doc)
{
	const CHsLineChartCfgArray&	cfg		= doc.GetCfg();
	int							nCount	= 0;
	for (int i = 1; i < cfg.GetSize(); ++i)
	{
		if (cfg[i].m_bDisp && cfg[i].m_nChannel >= 0 && cfg[i].m_nChannel < doc.GetData().GetChannels())
		{
			++nCount;
		}
	}
	return nCount;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSpectrumDlg::CSpectrumDlg
// [機能]	画面を作る
// [引数]	pParent	: 親のウィンドウ
//			doc		: 文書
//			setting	: 前回の条件
//			nListWidth	: 線の一覧の幅 [DIP]。0 は既定
//			settings	: アプリの設定
// [戻値]	なし
// [備考]	計算は Calculate で行う
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CSpectrumDlg::CSpectrumDlg(wxWindow* pParent, const CMuFTDRDoc& doc, const HsSpectrumSetting& setting,
	int nListWidth, CAppSettings& settings)
	: wxDialog(pParent, wxID_ANY, U("スペクトル"), wxDefaultPosition, wxDefaultSize,
		wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX)
	, m_doc(doc)
	, m_appSettings(settings)
	, m_setting(setting)
{
	HsInitDialog(*this);
	// 対象の線=====================================================================================
	const CHsLineChartCfgArray&	cfg	= doc.GetCfg();
	for (int i = 1; i < cfg.GetSize() && m_anChannel.GetSize() < HS_SPEC_LINES_MAX; ++i)
	{
		if (cfg[i].m_bDisp && cfg[i].m_nChannel >= 0 && cfg[i].m_nChannel < doc.GetData().GetChannels())
		{
			m_anChannel.Add(cfg[i].m_nChannel);
			m_adwColor.Add(cfg[i].m_dwColor);
		}
	}
	doc.GetLinePositions(m_anLinePos);
	m_anLinePos.QuickSort();
	if (m_anLinePos.GetSize() < 2 && m_setting.eRange == EHsSpecRange::Lines)
	{
		m_setting.eRange = EHsSpecRange::View;
	}

	// 条件=========================================================================================
	wxWrapSizer*	pCond	= new wxWrapSizer(wxHORIZONTAL);
	const auto		Choice	= [this, pCond](int nId, const char* pszLabel, const wxArrayString& astr)
	{
		wxBoxSizer*	pPair	= new wxBoxSizer(wxHORIZONTAL);
		pPair->Add(HsNewLabel(this, pszLabel), 0, wxALIGN_CENTRE_VERTICAL | wxRIGHT, FromDIP(4));
		wxChoice*	pChoice	= new wxChoice(this, nId, wxDefaultPosition, wxDefaultSize, astr);
		pPair->Add(pChoice, 0, wxALIGN_CENTRE_VERTICAL);
		pCond->Add(pPair, 0, wxRIGHT | wxBOTTOM, FromDIP(12));
		return pChoice;
	};
	wxArrayString	astr;
	astr.Add(U("表示範囲"));
	astr.Add(U("全体"));
	if (m_anLinePos.GetSize() >= 2)
	{
		astr.Add(U("最初と最後の読み取り線の間"));
	}
	m_pRange = Choice(ID_RANGE, "範囲", astr);
	astr.Clear();
	astr.Add(U("自動"));
	for (int n = HS_SPEC_FFT_MIN; n <= HS_SPEC_FFT_MAX; n *= 2)
	{
		astr.Add(wxString::Format("%d", n));
	}
	m_pFft = Choice(ID_FFT, "FFTの点数", astr);
	astr.Clear();
	astr.Add(U("ハン"));
	astr.Add(U("なし"));
	astr.Add(U("フラットトップ"));
	m_pWindow = Choice(ID_WINDOW, "窓", astr);
	astr.Clear();
	astr.Add(U("振幅"));
	astr.Add(U("パワースペクトル密度の平方根"));
	astr.Add(U("パワースペクトル密度"));
	m_pQuantity = Choice(ID_QUANTITY, "縦軸", astr);
	m_pLogX = new wxCheckBox(this, ID_LOG_X, U("横軸を対数"));
	m_pLogY = new wxCheckBox(this, ID_LOG_Y, U("縦軸を対数"));
	for (wxCheckBox* pCheck : { m_pLogX, m_pLogY })
	{
		pCond->Add(pCheck, 0, wxALIGN_CENTRE_VERTICAL | wxRIGHT | wxBOTTOM, FromDIP(12));
	}

	// 図と線の一覧=================================================================================
	m_pSplitter = new wxSplitterWindow(this, ID_SPLITTER, wxDefaultPosition, wxDefaultSize, wxSP_3DSASH);
	wxPanel*	pLeftPanel	= new wxPanel(m_pSplitter);
	m_pGraph = new CSpectrumGraph(pLeftPanel, ID_GRAPH, SSpectrumColors{ cfg.m_dwColorBG, cfg.m_dwColorText, cfg.m_dwColorGrid });
	m_pGraph->SetMinSize(FromDIP(wxSize(300, 300)));
	m_pHover = new wxStaticText(pLeftPanel, ID_HOVER, " ", wxDefaultPosition, wxDefaultSize,
		wxST_NO_AUTORESIZE | wxST_ELLIPSIZE_END);
	wxBoxSizer*	pLeft	= new wxBoxSizer(wxVERTICAL);
	pLeft->Add(m_pGraph, 1, wxEXPAND);
	pLeft->Add(m_pHover, 0, wxEXPAND | wxTOP, FromDIP(4));
	pLeftPanel->SetSizer(pLeft);
	wxScrolledWindow*	pList	= new wxScrolledWindow(m_pSplitter, wxID_ANY, wxDefaultPosition, wxDefaultSize,
		wxBORDER_THEME);
	CreateLines(pList);
	// 一覧の幅は境目のドラッグで変えられる。画面の大きさを変えたときは、一覧の幅を保つ
	m_pSplitter->SetMinimumPaneSize(FromDIP(LIST_MIN));
	m_pSplitter->SetSashGravity(1.0);
	m_pSplitter->SplitVertically(pLeftPanel, pList);
	m_pSplitter->SetMinSize(FromDIP(wxSize(560, 330)));
	m_pSplitter->Bind(wxEVT_SPLITTER_DOUBLECLICKED, [](wxSplitterEvent& event) { event.Veto(); });

	// ボタンと配置=================================================================================
	wxBoxSizer*	pButtons	= new wxBoxSizer(wxHORIZONTAL);
	pButtons->Add(HsNewDluButton(this, ID_PICTURE_SETTING, "図の設定...", 60), 0, wxRIGHT, FromDIP(8));
	pButtons->AddStretchSpacer();
	pButtons->Add(HsNewDluButton(this, ID_COPY_LIST, "一覧をコピー", 60), 0, wxRIGHT, FromDIP(8));
	pButtons->Add(HsNewDluButton(this, ID_COPY_VALUE, "数値をコピー", 60), 0, wxRIGHT, FromDIP(8));
	pButtons->Add(HsNewDluButton(this, ID_COPY_GRAPH, "図をコピー", 60), 0, wxRIGHT, FromDIP(8));
	pButtons->Add(HsNewDluButton(this, ID_SAVE_SVG, "SVGで保存...", 60), 0, wxRIGHT, FromDIP(8));
	wxButton*	pClose	= HsNewDluButton(this, wxID_CANCEL, "閉じる", 50);
	pClose->SetDefault();
	pButtons->Add(pClose);
	wxBoxSizer*	pTop	= new wxBoxSizer(wxVERTICAL);
	pTop->Add(pCond, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, FromDIP(10));
	pTop->Add(m_pSplitter, 1, wxEXPAND | wxLEFT | wxRIGHT, FromDIP(10));
	pTop->Add(pButtons, 0, wxEXPAND | wxALL, FromDIP(10));
	SetSizer(pTop);
	pTop->SetSizeHints(this);
	SetClientSize(FromDIP(wxSize(960, 600)));
	Layout();
	m_pSplitter->SetSashPosition(m_pSplitter->GetClientSize().x - m_pSplitter->GetSashSize()
		- FromDIP(nListWidth > 0 ? nListWidth : LIST_WIDTH));
	CentreOnParent();

	// イベント=====================================================================================
	for (const int nId : { ID_RANGE, ID_FFT, ID_WINDOW })
	{
		Bind(wxEVT_CHOICE, &CSpectrumDlg::OnCondition, this, nId);
	}
	Bind(wxEVT_CHOICE, &CSpectrumDlg::OnStyle, this, ID_QUANTITY);
	Bind(wxEVT_CHECKBOX, &CSpectrumDlg::OnStyle, this, ID_LOG_X);
	Bind(wxEVT_CHECKBOX, &CSpectrumDlg::OnStyle, this, ID_LOG_Y);
	Bind(wxEVT_BUTTON, &CSpectrumDlg::OnCopyValue, this, ID_COPY_VALUE);
	Bind(wxEVT_BUTTON, &CSpectrumDlg::OnCopyList, this, ID_COPY_LIST);
	Bind(wxEVT_BUTTON, &CSpectrumDlg::OnPictureSetting, this, ID_PICTURE_SETTING);
	Bind(wxEVT_BUTTON, &CSpectrumDlg::OnCopyGraph, this, ID_COPY_GRAPH);
	Bind(wxEVT_BUTTON, &CSpectrumDlg::OnSaveSvg, this, ID_SAVE_SVG);
	m_pGraph->Bind(HS_EVT_SPEC_VIEW, [this](wxCommandEvent&)
	{
		m_pHover->SetLabelText(" ");	// 前の表示の値は消す
		UpdateInfo();
	});
	m_pGraph->Bind(HS_EVT_SPEC_HOVER, [this](wxCommandEvent& event)
	{
		m_pHover->SetLabelText(event.GetString().empty() ? wxString(" ") : event.GetString());
	});
	ShowSetting();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSpectrumDlg::CreateLines
// [機能]	線ごとの色、表示のチェック、説明を並べる
// [引数]	pList	: スクロールする欄
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSpectrumDlg::CreateLines(wxWindow* pList)
{
	wxBoxSizer*	pSizer	= new wxBoxSizer(wxVERTICAL);
	for (int i = 0; i < m_anChannel.GetSize(); ++i)
	{
		wxPanel*	pColour	= new wxPanel(pList, wxID_ANY, wxDefaultPosition, FromDIP(wxSize(12, 12)), wxBORDER_SIMPLE);
		pColour->SetBackgroundColour(wxColour((m_adwColor[i] >> 16) & 0xFF, (m_adwColor[i] >> 8) & 0xFF,
			m_adwColor[i] & 0xFF));
		wxCheckBox*	pCheck	= new wxCheckBox(pList, ID_LINE_FIRST + i, wxControl::EscapeMnemonics(
			ToWx(m_doc.GetData().GetChannel(m_anChannel[i]).GetDataName())));
		pCheck->SetValue(true);
		pCheck->Bind(wxEVT_CHECKBOX, [this, i](wxCommandEvent& event) { m_pGraph->SetShow(i, event.IsChecked()); });
		wxBoxSizer*	pHead	= new wxBoxSizer(wxHORIZONTAL);
		pHead->Add(pColour, 0, wxALIGN_CENTRE_VERTICAL | wxRIGHT, FromDIP(4));
		pHead->Add(pCheck, 0, wxALIGN_CENTRE_VERTICAL);
		pSizer->Add(pHead, 0, wxLEFT | wxRIGHT | wxTOP, FromDIP(4));
		pSizer->Add(new wxStaticText(pList, ID_INFO_FIRST + i, " \n "), 0, wxLEFT | wxRIGHT, FromDIP(20));
	}
	if (CountLines(m_doc) > HS_SPEC_LINES_MAX)
	{
		pSizer->Add(HsNewLabel(pList, "線は40本までです"), 0, wxALL, FromDIP(4));
	}
	pList->SetSizer(pSizer);
	static_cast<wxScrolledWindow*>(pList)->SetScrollRate(FromDIP(8), FromDIP(8));
}

void CSpectrumDlg::ShowSetting()
{
	int	nFft	= 0;
	for (int n = HS_SPEC_FFT_MIN, i = 1; n <= HS_SPEC_FFT_MAX; n *= 2, ++i)
	{
		if (n == m_setting.nFft)
		{
			nFft = i;
		}
	}
	m_pRange->SetSelection(static_cast<int>(m_setting.eRange));
	m_pFft->SetSelection(nFft);
	m_pWindow->SetSelection(static_cast<int>(m_setting.eWindow));
	m_pQuantity->SetSelection(static_cast<int>(m_setting.eQuantity));
	m_pLogX->SetValue(m_setting.bLogX);
	m_pLogY->SetValue(m_setting.bLogY);
	m_pGraph->SetStyle(m_setting.eQuantity, m_setting.bLogX, m_setting.bLogY);
}

HsSpectrumSetting CSpectrumDlg::ReadSetting() const
{
	HsSpectrumSetting	setting;
	setting.eRange		= static_cast<EHsSpecRange>(std::max(m_pRange->GetSelection(), 0));
	setting.nFft		= m_pFft->GetSelection() > 0 ? HS_SPEC_FFT_MIN << (m_pFft->GetSelection() - 1) : HS_SPEC_FFT_AUTO;
	setting.eWindow		= static_cast<EHsSpecWindow>(std::max(m_pWindow->GetSelection(), 0));
	setting.eQuantity	= static_cast<EHsSpecQuantity>(std::max(m_pQuantity->GetSelection(), 0));
	setting.bLogX		= m_pLogX->GetValue();
	setting.bLogY		= m_pLogY->GetValue();
	return setting;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSpectrumDlg::Calculate
// [機能]	今の条件で計算して、表示する
// [引数]	pParent	: 進捗の窓とメッセージの親
// [戻値]	true:計算した
// [備考]	中止とメモリの不足では、前の結果を保つ
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CSpectrumDlg::Calculate(wxWindow* pParent)
{
	int64_t	nStart	= 0;
	int64_t	nCount	= m_doc.GetData().GetSteps();
	if (m_setting.eRange == EHsSpecRange::View)
	{
		nStart	= m_doc.GetStart();
		nCount	= m_doc.GetEnd() - nStart + 1;
	}
	else if (m_setting.eRange == EHsSpecRange::Lines)
	{
		// 終わりの線の位置は含まない(統計と同じ)
		nStart	= m_anLinePos[0];
		nCount	= m_anLinePos[m_anLinePos.GetUpperBound()] - nStart;
	}
	EHsAnalResult	eResult;
	{
		CBusyFlag		busy(m_bBusy);
		wxBusyCursor	cursor;
		CProgressBox	progress(pParent, U("スペクトル計算中"), wxString(), &CUiHost::OnAnalProgress);
		progress.SetDelay(PROGRESS_DELAY);
		eResult = HsCalcSpectrum(m_doc.GetData(), m_anChannel, nStart, nCount, m_setting.nFft, m_setting.eWindow,
			m_doc.IsDelayEnabled(), m_result, &progress);
	}
	if (eResult == EHsAnalResult::NoData)
	{
		// 範囲に点がなければ、全部の線を計算できないことにする
		m_result.aLine.RemoveAll();
		eResult = EHsAnalResult::Ok;
	}
	if (eResult == EHsAnalResult::NoMemory)
	{
		HsUi().Message(pParent, U("メモリが足りません。"), wxICON_EXCLAMATION);
	}
	if (eResult != EHsAnalResult::Ok)
	{
		return false;
	}
	ShowResult();
	return true;
}

void CSpectrumDlg::ShowResult()
{
	CHsBoolArray	aShow;
	for (int i = 0; i < m_anChannel.GetSize(); ++i)
	{
		aShow.Add(static_cast<wxCheckBox*>(FindWindow(ID_LINE_FIRST + i))->GetValue() ? 1 : 0);
	}
	// 図の上の条件
	wxString	strCaption	= m_pRange->GetString(static_cast<int>(m_setting.eRange));
	int		nFft	= 0;
	bool	bSame	= true;
	for (int i = 0; i < m_result.aLine.GetSize(); ++i)
	{
		const CHsSpectrumLine&	line	= m_result.aLine[i];
		if (line.IsValid())
		{
			bSame	= bSame && (nFft == 0 || nFft == line.nFft);
			nFft	= line.nFft;
		}
	}
	const wxString	strFft	= (bSame && nFft > 0) ? wxString::Format(U("%d点"), nFft)
		: m_pFft->GetString(m_pFft->GetSelection());
	strCaption = m_setting.eWindow == EHsSpecWindow::Rect
		? wxString::Format(U("%s　FFT %s　窓なし"), strCaption, strFft)
		: wxString::Format(U("%s　FFT %s　%s窓"), strCaption, strFft,
			m_pWindow->GetString(static_cast<int>(m_setting.eWindow)));
	m_pGraph->SetCaption(strCaption);
	m_pGraph->SetResult(&m_result, m_adwColor, aShow);
	m_pHover->SetLabelText(" ");
	UpdateInfo();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSpectrumDlg::UpdateInfo
// [機能]	線ごとの、表示範囲の中の最大の周波数と、使った区切りの数を書く
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSpectrumDlg::UpdateInfo()
{
	double	dLo	= 0.0;
	double	dHi	= 0.0;
	m_pGraph->GetXRange(dLo, dHi);
	for (int i = 0; i < m_anChannel.GetSize(); ++i)
	{
		wxString	str;
		if (i >= m_result.aLine.GetSize())
		{
			str = U("計算できない（点数が足りない）\n ");
		}
		else
		{
			const CHsSpectrumLine&	line	= m_result.aLine[i];
			const long long			nUsed	= line.nUsed;
			const long long			nSkip	= line.nSkipped;
			if (!line.IsValid())
			{
				str = nSkip > 0 ? wxString::Format(U("計算できない（欠測で除外 %lld）\n "), nSkip)
					: wxString(U("計算できない（点数が足りない）\n "));
			}
			else
			{
				const int64_t	k	= line.FindPeak(dLo, dHi);
				str = k < 0 ? wxString(U("最大 なし"))
					: wxString::Format(U("最大 %.6g Hz（周期 %.4g s）"), line.GetFreq(k), 1.0 / line.GetFreq(k));
				str += wxString::Format(U("\n区切り %lld、欠測で除外 %lld"), nUsed, nSkip);
			}
		}
		FindWindow(ID_INFO_FIRST + i)->SetLabel(str);
	}
	wxScrolledWindow*	pList	= static_cast<wxScrolledWindow*>(FindWindow(ID_INFO_FIRST)->GetParent());
	pList->FitInside();
}

void CSpectrumDlg::OnCondition(wxCommandEvent&)
{
	if (m_bBusy)
	{
		return;
	}
	const HsSpectrumSetting	old	= m_setting;
	m_setting = ReadSetting();
	if (!Calculate(this))
	{
		m_setting = old;
		ShowSetting();
	}
}

void CSpectrumDlg::OnStyle(wxCommandEvent&)
{
	m_setting = ReadSetting();
	m_pGraph->SetStyle(m_setting.eQuantity, m_setting.bLogX, m_setting.bLogY);
	m_pHover->SetLabelText(" ");
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSpectrumDlg::OnCopyValue
// [機能]	表示している線の、周波数と値の表をコピーする
// [引数]	event	: ボタンのイベント
// [戻値]	なし
// [備考]	周波数の範囲の拡大には関係なく、全部の周波数
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSpectrumDlg::OnCopyValue(wxCommandEvent&)
{
	CHsIntArray	anLine;
	for (int i = 0; i < m_result.aLine.GetSize(); ++i)
	{
		if (m_result.aLine[i].IsValid() && static_cast<wxCheckBox*>(FindWindow(ID_LINE_FIRST + i))->GetValue())
		{
			anLine.Add(i);
		}
	}
	const CHsSpectrumTable	table(m_result, anLine, m_setting.eQuantity);
	if (table.GetCols() == 0)
	{
		HsUi().Message(this, U("コピーする線がありません。"), wxICON_EXCLAMATION);
		return;
	}
	CopyTable(table);
}

void CSpectrumDlg::CopyTable(const CHsTableText& table)
{
	wxString	str;
	if (HsCopyTable(this, table, 0, 0, table.GetRows() - 1, table.GetCols() - 1, str) && !HsUi().SetClipboard(str))
	{
		HsUi().Message(this, U("コピーできませんでした。"), wxICON_EXCLAMATION);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSpectrumDlg::OnCopyList
// [機能]	一覧の内容の表をコピーする
// [引数]	event	: ボタンのイベント
// [戻値]	なし
// [備考]	チェックを付けた線だけ。最大は、表示している周波数の範囲の中
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSpectrumDlg::OnCopyList(wxCommandEvent&)
{
	CHsIntArray	anLine;
	for (int i = 0; i < m_result.aLine.GetSize(); ++i)
	{
		if (static_cast<wxCheckBox*>(FindWindow(ID_LINE_FIRST + i))->GetValue())
		{
			anLine.Add(i);
		}
	}
	if (anLine.IsEmpty())
	{
		HsUi().Message(this, U("コピーする線がありません。"), wxICON_EXCLAMATION);
		return;
	}
	double	dLo	= 0.0;
	double	dHi	= 0.0;
	m_pGraph->GetXRange(dLo, dHi);
	CopyTable(CHsSpectrumListTable(m_result, anLine, dLo, dHi));
}

void CSpectrumDlg::OnPictureSetting(wxCommandEvent&)
{
	CSpectrumPictureDlg	dlg(this, m_appSettings.m_spectrumPic);
	if (HsUi().ShowModal(dlg) == wxID_OK)
	{
		m_appSettings.m_spectrumPic = dlg.GetStyle();
		m_appSettings.Save();
	}
}

void CSpectrumDlg::OnCopyGraph(wxCommandEvent&)
{
	CHsGraphPicture	picture;
	if (!m_pGraph->CreatePicture(picture, m_appSettings.m_spectrumPic) || !HsUi().SetClipboardPicture(this, picture))
	{
		HsUi().Message(this, U("図をコピーできませんでした。"), wxICON_EXCLAMATION);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSpectrumDlg::OnSaveSvg
// [機能]	図を SVG のファイルに保存する
// [引数]	event	: ボタンのイベント
// [戻値]	なし
// [備考]	最初の名前は「データの名前_spectrum.svg」、フォルダーはデータと同じ
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSpectrumDlg::OnSaveSvg(wxCommandEvent&)
{
	const wxFileName	name(ToWx(m_doc.GetPath()));
	const wxString		strPath	= HsAskFile(this, "図を SVG で保存", "SVG(*.svg)|*.svg", name.GetPath(), true, "svg",
		name.GetName() + "_spectrum.svg");
	if (strPath.empty())
	{
		return;
	}
	CHsByteArray	abSvg;
	CHsSafeFile		safe;
	if (!m_pGraph->CreateSvg(abSvg, m_appSettings.m_spectrumPic) || !safe.Open(strPath.utf8_str())
		|| !safe.File().Write(abSvg.GetData(), abSvg.GetSize()) || safe.Commit() != EHsCommitResult::Ok)
	{
		HsUi().Message(this, wxString::Format(U("%s\nに保存できませんでした。"), strPath), wxICON_EXCLAMATION);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSpectrumDlg::GetListWidth
// [機能]	線の一覧の幅を返す
// [引数]	なし
// [戻値]	幅 [DIP]
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CSpectrumDlg::GetListWidth() const
{
	return ToDIP(m_pSplitter->GetWindow2()->GetSize().x);
}
