//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	MargeDlg.cpp
//	目的		:	ファイルのマージの画面
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "MargeDlg.h"

#include <algorithm>
#include <utility>

#include <wx/button.h>
#include <wx/choice.h>
#include <wx/filename.h>
#include <wx/sizer.h>
#include <wx/statbox.h>
#include <wx/stattext.h>
#include <wx/stdpaths.h>
#include <wx/utils.h>

#include "AppSettings.h"
#include "DataFileText.h"
#include "Dialogs.h"
#include "GraphRenderer.h"
#include "Progress.h"
#include "SelectTagDlg.h"
#include "UiHost.h"
#include "WxText.h"
#include "import/HsImport.h"
#include "lib/HsMeas/HsDataEdit.h"
#include "lib/HsMeas/HsValueText.h"

namespace
{
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ItemText
	// [機能]	チャンネルの一覧に出す「名称(TAG) [単位]」の文字列を作る
	// [引数]	data	: データ
	//			nCh		: チャンネル番号(0から)
	// [戻値]	表示する文字列
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString ItemText(const CHsDataMF& data, int nCh)
	{
		const CHsScaleData&	ch	= data.GetChannel(nCh);
		return ToWx(ch.GetDataName()) + "(" + ToWx(ch.GetTagName()) + ") [" + ToWx(ch.GetUnit()) + "]";
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	横軸の単位と、一覧に出す名前
	//-----------------------------------------------------------------------------------------------------------------
	const struct
	{
		int				nMode;
		const char*		pszName;
	}	UNITS[]	=
	{
		{ HS_TIME_MODE_PERCENT,	"Data(%)"	},
		{ HS_TIME_MODE_DATANUM,	"Data(No)"	},
		{ HS_TMD_TIME_MSEC,		"msec."		},
		{ HS_TMD_TIME_SEC,		"sec."		},
		{ HS_TMD_TIME_MIN,		"min."		},
		{ HS_TMD_TIME_HOUR,		"hour"		},
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	PosOf
	// [機能]	横軸の値を、データの位置に直す
	// [引数]	data	: データ
	//			nMode	: 横軸の単位
	//			dValue	: 横軸の値
	// [戻値]	データの位置
	// [備考]	旧版の設定画面と同じく、データ番号は点数で切らない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int64_t PosOf(const CHsDataMF& data, int nMode, double dValue)
	{
		if (nMode == HS_TIME_MODE_DATANUM)
		{
			return dValue > 0.0 ? static_cast<int64_t>(std::min(dValue, 4294967295.0)) : 0;
		}
		return data.GetPos(nMode, dValue);
	}
}

//---------------------------------------------------------------------------------------------------------------------
//	マージ
//---------------------------------------------------------------------------------------------------------------------

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMargeDlg::CMargeDlg
// [機能]	画面を作り、現在データを表示する
// [引数]	pParent		: 親の画面
//			org			: 現在データ
//			settings	: アプリの設定
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CMargeDlg::CMargeDlg(wxWindow* pParent, const CHsDataMF& org, CAppSettings& settings)
	: wxDialog(pParent, wxID_ANY, U("ファイルマージ"), wxDefaultPosition, wxDefaultSize,
		wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX)
	, m_org(org)
	, m_settings(settings)
{
	HsInitDialog(*this);
	// データの枠とボタン===========================================================================
	wxBoxSizer*	pBoxes	= new wxBoxSizer(wxVERTICAL);
	pBoxes->Add(CreateDataBox(0), 0, wxEXPAND);
	pBoxes->Add(CreateDataBox(1), 0, wxEXPAND | wxTOP, FromDIP(4));

	// 旧版の位置。ｷｬﾝｾﾙは右上、実行はその下の中ほど
	wxBoxSizer*	pButtons	= new wxBoxSizer(wxVERTICAL);
	wxButton*	pCancel		= HsNewDluButton(this, wxID_CANCEL, "ｷｬﾝｾﾙ");
	wxButton*	pOk			= HsNewDluButton(this, wxID_OK, "実行");
	pOk->SetDefault();
	pButtons->Add(pCancel);
	pButtons->AddSpacer(HsDlu(this, -1, 56).y);
	pButtons->Add(pOk);

	wxBoxSizer*	pUpper	= new wxBoxSizer(wxHORIZONTAL);
	pUpper->Add(pBoxes, 1, wxEXPAND);
	pUpper->Add(pButtons, 0, wxLEFT, HsDlu(this, 2).x);

	// グラフと全体の配置===========================================================================
	m_pGraph = new CMargeGraph(this, ID_GRAPH);
	m_pGraph->SetMinSize(HsDlu(this, 408, 100));

	wxBoxSizer*	pTop	= new wxBoxSizer(wxVERTICAL);
	pTop->Add(pUpper, 0, wxEXPAND | wxALL, FromDIP(8));
	pTop->Add(m_pGraph, 1, wxEXPAND | wxLEFT | wxRIGHT | wxBOTTOM, FromDIP(8));
	SetSizerAndFit(pTop);
	// 旧版の画面の大きさ
	wxSize		size	= GetClientSize();
	size.IncTo(HsDlu(this, 422, 333));
	SetClientSize(size);
	CentreOnParent();

	// 通知の接続と初期表示=========================================================================
	m_pGraph->Bind(HS_EVT_MARGE_LINE, [this](wxCommandEvent& event) { ShowLine(event.GetInt()); });
	m_pGraph->Bind(HS_EVT_MARGE_SETUP, [this](wxCommandEvent&) { OnGraphSetup(); });

	SetText(ID_NAME, ToWx(org.GetFileName()));
	SetText(ID_FREQ, wxString::Format("%g", org.GetSmpRateHz()));
	SetText(ID_CHANNELS, wxString::Format("%d", org.GetChannels()));
	SetText(ID_STEPS, wxString::Format("%lld", static_cast<long long>(org.GetAbsSteps())));
	for (const int nId : { ID_FREQ, ID_CHANNELS, ID_STEPS })
	{
		SetText(nId + 1, "0");		// 追加データはまだない
	}
	FillChoice(0);
	m_apChoice[0]->SetSelection(0);

	m_pGraph->SetDateStyle(&m_settings.m_dateStyle);
	m_pGraph->SetData(0, &m_org);
	m_pGraph->SetData(1, &m_add);
	// 旧版は、単位が Data(%) のまま、右端に時間の値を入れる。100(サンプリングの単位)より短いデータは、
	// 最初は先頭の一部だけが映る
	m_pGraph->SetAxis(HS_TIME_MODE_PERCENT, 0.0, m_org.GetTime(HS_TIME_MODE_DEFAULT, m_org.GetSteps()));
	ShowLine(0);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMargeDlg::CreateDataBox
// [機能]	1つ分のデータの項目の枠を作る
// [引数]	i	: 0:現在データ、1:追加データ
// [戻値]	枠のサイザー
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxSizer* CMargeDlg::CreateDataBox(int i)
{
	wxStaticBoxSizer*	pBox	= new wxStaticBoxSizer(wxVERTICAL, this, U(i == 0 ? "現在データ" : "追加データ"));
	wxWindow*			pParent	= pBox->GetStaticBox();
	// 部品を並べる補助の関数-----------------------------------------------------------------------
	// 寸法は旧版のダイアログ単位
	const auto	Label	= [&](wxSizer* pRow, const char* psz, int nWidth)
	{
		pRow->Add(HsNewLabel(pParent, psz, nWidth), 0, wxALIGN_CENTRE_VERTICAL | wxRIGHT, HsDlu(pParent, 2).x);
	};
	const auto	Field	= [&](wxSizer* pRow, int nId, int nWidth, long nStyle, int nStretch = 0)
	{
		wxStaticText*	pText	= new wxStaticText(pParent, nId + i, wxString(), wxDefaultPosition,
			HsDlu(pParent, nWidth, 12), nStyle | wxST_NO_AUTORESIZE | wxBORDER_SUNKEN);
		pRow->Add(pText, nStretch, wxALIGN_CENTRE_VERTICAL);
	};
	const auto	Button	= [&](wxSizer* pRow, int nId, const char* psz, int nWidth, int nGap = 3)
	{
		wxButton*	pButton	= HsNewDluButton(pParent, nId, psz, nWidth);
		pRow->Add(pButton, 0, wxALIGN_CENTRE_VERTICAL | wxLEFT, HsDlu(pParent, nGap).x);
		return pButton;
	};

	// ファイル名と周波数の行-----------------------------------------------------------------------
	wxBoxSizer*	pFile	= new wxBoxSizer(wxHORIZONTAL);
	Label(pFile, "ファイル名", 34);
	Field(pFile, ID_NAME, 120, wxST_ELLIPSIZE_MIDDLE, 1);
	if (i == 1)
	{
		Button(pFile, ID_FILE, "選択", 23)->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { OnFile(); });
	}
	pFile->AddSpacer(HsDlu(pParent, 3).x);
	Label(pFile, "収録周波数(Hz)", 56);
	Field(pFile, ID_FREQ, 36, wxALIGN_RIGHT);		// 旧版の幅(29)では、0.999287 などの左端が切れる

	// チャンネルの行-------------------------------------------------------------------------------
	wxBoxSizer*	pChannel	= new wxBoxSizer(wxHORIZONTAL);
	Label(pChannel, "表示チャンネル", 50);
	m_apChoice[i] = new wxChoice(pParent, ID_CH + i, wxDefaultPosition, HsDlu(pParent, 131));
	m_apChoice[i]->Bind(wxEVT_CHOICE, [this, i](wxCommandEvent&) { OnChannel(i); });
	pChannel->Add(m_apChoice[i], 1, wxALIGN_CENTRE_VERTICAL);
	Button(pChannel, ID_SEL + i, "選択", 22, 2)->Bind(wxEVT_BUTTON, [this, i](wxCommandEvent&) { OnSelect(i); });
	pChannel->AddSpacer(HsDlu(pParent, 4).x);
	Label(pChannel, "チャンネル数", 40);
	Field(pChannel, ID_CHANNELS, 25, wxALIGN_RIGHT);
	pChannel->AddSpacer(HsDlu(pParent, 3).x);
	Label(pChannel, "データ数", 29);
	Field(pChannel, ID_STEPS, 37, wxALIGN_RIGHT);

	// 読み取り線の行-------------------------------------------------------------------------------
	wxBoxSizer*	pLine	= new wxBoxSizer(wxHORIZONTAL);
	Field(pLine, ID_TIME, 150, wxALIGN_RIGHT);		// 日時と経過時間が入る幅
	pLine->AddSpacer(HsDlu(pParent, 4).x);
	Field(pLine, ID_VALUE, 66, wxALIGN_RIGHT);
	pLine->AddSpacer(HsDlu(pParent, 4).x);
	const struct { int nId; const char* pszText; int nStep; int nGap; }	moves[]	=
	{
		{ ID_PV10, "<<", -10, 0 }, { ID_PV1, "<", -1, 2 }, { ID_FW1, ">", 1, 6 }, { ID_FW10, ">>", 10, 2 },
	};
	for (const auto& move : moves)
	{
		const int	nStep	= move.nStep;
		Button(pLine, move.nId + i, move.pszText, 11, move.nGap)
			->Bind(wxEVT_BUTTON, [this, i, nStep](wxCommandEvent&) { m_pGraph->MoveLine(i, nStep); });
	}

	// 枠への配置-----------------------------------------------------------------------------------
	const int	nEdge	= HsDlu(pParent, 4).x;
	pBox->Add(pFile, 0, wxEXPAND | wxLEFT | wxRIGHT, nEdge);
	pBox->Add(pChannel, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, FromDIP(3));
	pBox->Add(pLine, 0, wxALL, FromDIP(3));
	return pBox;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMargeDlg::SetText
// [機能]	項目の文字列を設定する。項目がなければ何もしない
// [引数]	nId	: 項目のID
//			str	: 文字列
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMargeDlg::SetText(int nId, const wxString& str)
{
	if (wxWindow* pText = FindWindow(nId))
	{
		pText->SetLabel(str);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMargeDlg::FillChoice
// [機能]	チャンネルの一覧を作り直す
// [引数]	i	: 0:現在データ、1:追加データ
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMargeDlg::FillChoice(int i)
{
	const CHsDataMF&	data	= Data(i);
	wxArrayString		astr;
	for (int n = 0; n < data.GetChannels(); ++n)
	{
		astr.Add(ItemText(data, n));
	}
	m_apChoice[i]->Set(astr);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMargeDlg::ShowLine
// [機能]	読み取り線の時刻と値を表示する。線がデータの外なら空にする
// [引数]	i	: 0:現在データ、1:追加データ
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMargeDlg::ShowLine(int i)
{
	const CHsDataMF&	data	= Data(i);
	const int64_t		nPos	= m_pGraph->GetLine(i);
	wxString			strTime, strValue;
	if (nPos < data.GetSteps())
	{
		strTime = HsPositionText(data, nPos, &m_settings.m_dateStyle);
		const int	nCh	= m_pGraph->GetSeries(i).nChannel;
		if (nCh >= 0 && nCh < data.GetChannels())
		{
			// 旧版は、有効範囲の外でも値を表示する
			strValue = ToWx(HsFormatByDigit(data.GetChannel(nCh).GetDigit(), data.GetData(nCh, nPos)));
		}
	}
	SetText(ID_TIME + i, strTime);
	SetText(ID_VALUE + i, strValue);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMargeDlg::OnFile
// [機能]	追加データの「選択」のイベント。ファイルを読み、周波数を現在データに合わせる
// [引数]	なし
// [戻値]	なし
// [備考]	失敗と中止では、前の追加データを保つ
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMargeDlg::OnFile()
{
	// ファイルの選択-------------------------------------------------------------------------------
	const wxString	strChosen	= HsUi().AskFile(this, U("追加ファイルの選択"), HsDataFileFilter(), m_settings.m_strLastLoad,
		wxString(), false);
	if (strChosen.empty())
	{
		return;
	}
	wxFileName	name(strChosen);
	name.MakeAbsolute();
	const wxString	strPath	= name.GetFullPath();

	// 読込-----------------------------------------------------------------------------------------
	CHsDataMF		add;
	EHsImportResult	eLoad;
	{
		wxBusyCursor	cursor;
		CProgressBox	progress(this, U("追加ファイルを読み込み中"), U("ファイル読み込み中"), &CUiHost::OnLoadProgress);
		const wxString	strCfgDir	= wxFileName(wxStandardPaths::Get().GetExecutablePath()).GetPath();
		eLoad = HsImportFile(strPath.utf8_str(), add, &progress, strCfgDir.utf8_str());
	}
	if (eLoad != EHsImportResult::Ok)		// 旧版は、中止も読込の失敗として知らせる
	{
		HsUi().Message(this, HsLoadErrorText(eLoad) + "\n" + strPath, wxICON_EXCLAMATION);
		return;
	}
	// 周波数の変換---------------------------------------------------------------------------------
	// 旧版は、表示の欄には変換の前の値を出す
	const int		nChannels	= add.GetChannels();
	const long long	nSteps		= static_cast<long long>(add.GetAbsSteps());
	const float		fFreq		= add.GetSmpRateHz();
	const bool		bTruncated	= add.IsTruncated();
	const bool		bConvert	= fFreq != m_org.GetSmpRateHz();
	if (bConvert)
	{
		if (add.IsGrouped() && !HsConfirmExpand(this, add.GetRawSize(), add.GetExpandedSize(), false))
		{
			return;
		}
		EHsEditResult	eResult;
		{
			wxBusyCursor	cursor;
			CProgressBox	progress(this, U("周波数の変換中"), wxString(), &CUiHost::OnEditProgress);
			progress.ApproveExpand();	// 上で確認した
			eResult = CHsDataEdit::ChangeFreq(add, m_org.GetSmpRateHz(), &progress);
		}
		if (eResult != EHsEditResult::Ok)
		{
			if (eResult != EHsEditResult::Canceled)
			{
				HsUi().Message(this, U("追加データの収録周波数を変換できません。") + "\n" + strPath, wxICON_EXCLAMATION);
			}
			return;
		}
	}
	// 追加データの表示-----------------------------------------------------------------------------
	m_add = std::move(add);
	m_settings.m_strLastLoad = name.GetPath();
	m_settings.Save();

	SetText(ID_NAME + 1, strPath);
	SetText(ID_FREQ + 1, wxString::Format("%g", fFreq));
	SetText(ID_CHANNELS + 1, wxString::Format("%d", nChannels));
	SetText(ID_STEPS + 1, wxString::Format("%lld", nSteps));

	// チャンネルの選択とグラフの更新---------------------------------------------------------------
	// 現在データの表示チャンネルと同じ TAG を選ぶ。なければ未選択
	const int	nOrg	= m_pGraph->GetSeries(0).nChannel;
	int			nAdd	= m_pGraph->GetSeries(1).nChannel;
	if (nOrg >= 0 && nOrg < m_org.GetChannels())
	{
		nAdd = m_add.Tag2Index(m_org.GetChannel(nOrg).GetTagName().GetData());
	}
	if (nAdd < 0 || nAdd >= m_add.GetChannels())
	{
		nAdd = -1;
	}
	FillChoice(1);
	m_apChoice[1]->SetSelection(nAdd);
	// 旧版は、両方の Y 軸を 0%点～100%点に戻す
	m_pGraph->SetData(1, &m_add);
	m_pGraph->SetChannel(1, nAdd);
	m_pGraph->SetChannel(0, nOrg);
	m_pGraph->ResetView();
	ShowLine(0);
	ShowLine(1);

	// 通知-----------------------------------------------------------------------------------------
	if (bTruncated)
	{
		HsUi().Message(this, wxString::Format(U("途中で切れているため、読めた %lld ステップを使います。"), nSteps),
			wxICON_INFORMATION);
	}
	if (bConvert)
	{
		HsUi().Message(this, wxString::Format(
			U("追加データの収録周波数を %g Hz から %g Hz に変換しました。\nデータ数は %lld から %lld になります。"),
			fFreq, m_org.GetSmpRateHz(), nSteps, static_cast<long long>(m_add.GetAbsSteps())), wxICON_INFORMATION);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMargeDlg::OnChannel
// [機能]	表示チャンネルを変えたときのイベント
// [引数]	i	: 0:現在データ、1:追加データ
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMargeDlg::OnChannel(int i)
{
	m_pGraph->SetChannel(i, m_apChoice[i]->GetSelection());
	m_pGraph->ResetView();
	ShowLine(i);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMargeDlg::OnSelect
// [機能]	「選択」(チャンネル)のイベント。タグの選択の画面で表示チャンネルを選ぶ
// [引数]	i	: 0:現在データ、1:追加データ
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMargeDlg::OnSelect(int i)
{
	const CHsDataMF&	data	= Data(i);
	if (data.GetChannels() <= 0)
	{
		return;
	}
	CSelectTagDlg	dlg(this, data, m_apChoice[i]->GetSelection());
	if (HsUi().ShowModal(dlg) != wxID_OK)
	{
		return;
	}
	m_apChoice[i]->SetSelection(dlg.GetChannel());
	OnChannel(i);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMargeDlg::OnGraphSetup
// [機能]	グラフ表示設定の画面を開き、OK なら反映する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMargeDlg::OnGraphSetup()
{
	CMargeGraphSetupDlg	dlg(this, m_org, m_add, *m_pGraph);
	if (HsUi().ShowModal(dlg) == wxID_OK)
	{
		dlg.Apply(*m_pGraph);
	}
}

//---------------------------------------------------------------------------------------------------------------------
//	グラフ表示設定
//---------------------------------------------------------------------------------------------------------------------

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMargeGraphSetupDlg::CMargeGraphSetupDlg
// [機能]	グラフ表示設定の画面を作り、今の設定を表示する
// [引数]	pParent	: 親の画面
//			org		: 現在データ
//			add		: 追加データ
//			graph	: 設定を読むグラフ
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CMargeGraphSetupDlg::CMargeGraphSetupDlg(wxWindow* pParent, const CHsDataMF& org, const CHsDataMF& add,
	const CMargeGraph& graph)
	: wxDialog(pParent, wxID_ANY, U("グラフ表示設定"))
	, m_axis(graph.GetAxisData() ? *graph.GetAxisData() : org)
{
	HsInitDialog(*this);
	wxBoxSizer*	pBody	= new wxBoxSizer(wxVERTICAL);
	const auto	Number	= [](wxWindow* pParentWin, int nId)
	{
		CHsNumberText*	pEdit	= new CHsNumberText(pParentWin, nId, -1, HsDlu(pParentWin, 36));
		pEdit->SetPrecision(15);
		return pEdit;
	};
	// データごとの項目、軸の範囲、色---------------------------------------------------------------
	for (int i = 0; i < 2; ++i)
	{
		const CHsDataMF&	data	= i == 0 ? org : add;
		m_aSeries[i] = graph.GetSeries(i);
		wxStaticBoxSizer*	pBox	= new wxStaticBoxSizer(wxHORIZONTAL, this, U(i == 0 ? "元データ" : "追加データ"));
		wxWindow*			pParentWin	= pBox->GetStaticBox();
		const int			nCh		= m_aSeries[i].nChannel;
		wxStaticText*		pItem	= new wxStaticText(pParentWin, ID_ITEM + i,
			nCh >= 0 && nCh < data.GetChannels() ? ItemText(data, nCh) : wxString(), wxDefaultPosition,
			HsDlu(pParentWin, 173, 14), wxST_NO_AUTORESIZE | wxST_ELLIPSIZE_END | wxBORDER_SUNKEN);
		m_apFrom[i]		= Number(pParentWin, ID_Y_FROM + i);
		m_apTo[i]		= Number(pParentWin, ID_Y_TO + i);
		m_apColor[i]	= new CHsColorButton(pParentWin, ID_COLOR + i, HsToColour(m_aSeries[i].dwColor));
		m_apFrom[i]->SetNumber(m_aSeries[i].dFrom);
		m_apTo[i]->SetNumber(m_aSeries[i].dTo);
		pBox->Add(pItem, 1, wxALIGN_CENTRE_VERTICAL | wxALL, FromDIP(4));
		pBox->Add(m_apFrom[i], 0, wxALIGN_CENTRE_VERTICAL);
		pBox->Add(new wxStaticText(pParentWin, wxID_ANY, U("～")), 0, wxALIGN_CENTRE_VERTICAL | wxLEFT | wxRIGHT,
			FromDIP(4));
		pBox->Add(m_apTo[i], 0, wxALIGN_CENTRE_VERTICAL);
		pBox->Add(m_apColor[i], 0, wxALIGN_CENTRE_VERTICAL | wxALL, FromDIP(4));
		if (data.GetSteps() <= 0)
		{
			m_apFrom[i]->Disable();
			m_apTo[i]->Disable();
		}
		pBody->Add(pBox, 0, wxEXPAND | wxBOTTOM, FromDIP(4));
	}

	// 時間軸---------------------------------------------------------------------------------------
	wxBoxSizer*	pAxis	= new wxBoxSizer(wxHORIZONTAL);
	pAxis->Add(new wxStaticText(this, wxID_ANY, U("時間軸"), wxDefaultPosition,
		wxSize(HsFitWidth(this, "時間軸", HsDlu(this, 28).x, FromDIP(2)), -1)), 0, wxALIGN_CENTRE_VERTICAL | wxRIGHT, FromDIP(6));
	m_pXFrom	= Number(this, ID_X_FROM);
	m_pXTo		= Number(this, ID_X_TO);
	wxArrayString	astrUnit;
	for (const auto& unit : UNITS)
	{
		astrUnit.Add(U(unit.pszName));
	}
	m_pUnit = new wxChoice(this, ID_X_UNIT, wxDefaultPosition, HsDlu(this, 70), astrUnit);
	wxButton*	pAll	= HsNewDluButton(this, ID_ALL, "全域", 28);
	pAxis->Add(m_pXFrom, 0, wxALIGN_CENTRE_VERTICAL);
	pAxis->Add(new wxStaticText(this, wxID_ANY, U("～")), 0, wxALIGN_CENTRE_VERTICAL | wxLEFT | wxRIGHT, FromDIP(4));
	pAxis->Add(m_pXTo, 0, wxALIGN_CENTRE_VERTICAL);
	pAxis->Add(m_pUnit, 0, wxALIGN_CENTRE_VERTICAL | wxLEFT, FromDIP(6));
	pAxis->Add(pAll, 0, wxALIGN_CENTRE_VERTICAL | wxLEFT, FromDIP(6));
	pBody->Add(pAxis, 0, wxTOP, FromDIP(4));

	// 今の単位を選んで値を表示---------------------------------------------------------------------
	int	nSel	= 0;
	for (int i = 0; i < static_cast<int>(std::size(UNITS)); ++i)
	{
		if (UNITS[i].nMode == graph.GetTimeMode())
		{
			nSel = i;
		}
	}
	m_pUnit->SetSelection(nSel);
	// 旧版と同じく、データ番号を通して表示する
	const int	nMode	= UNITS[nSel].nMode;
	ShowAxis(nMode, PosOf(m_axis, nMode, graph.GetTimeFrom()), PosOf(m_axis, nMode, graph.GetTimeTo()));
	m_pUnit->Bind(wxEVT_CHOICE, [this](wxCommandEvent&) { OnUnit(); });
	pAll->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { OnAll(); });

	// ボタンと配置---------------------------------------------------------------------------------
	wxButton*	pOk		= HsNewDluButton(this, wxID_OK, "OK");
	pOk->SetDefault();
	wxButton*	pCancel	= HsNewDluButton(this, wxID_CANCEL, "ｷｬﾝｾﾙ");
	HsFinishDialog(*this, pBody, HsSpreadButtons({ pOk, pCancel }));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMargeGraphSetupDlg::GetMode
// [機能]	選んでいる横軸の単位を返す
// [引数]	なし
// [戻値]	単位。選択がなければ Data(%)
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CMargeGraphSetupDlg::GetMode() const
{
	const int	n	= m_pUnit->GetSelection();
	return n >= 0 && n < static_cast<int>(std::size(UNITS)) ? UNITS[n].nMode : HS_TIME_MODE_PERCENT;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMargeGraphSetupDlg::ShowAxis
// [機能]	横軸の値を、単位を変えて表示する
// [引数]	nMode	: 表示する単位
//			nStart	: 開始の位置
//			nEnd	: 終了の位置
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMargeGraphSetupDlg::ShowAxis(int nMode, int64_t nStart, int64_t nEnd)
{
	m_nMode = nMode;
	m_pXFrom->SetNumber(m_axis.GetTime(nMode, nStart));
	m_pXTo->SetNumber(m_axis.GetTime(nMode, nEnd));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMargeGraphSetupDlg::OnUnit
// [機能]	単位を変えたときのイベント。同じ位置を新しい単位で表示する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMargeGraphSetupDlg::OnUnit()
{
	const int64_t	nStart	= PosOf(m_axis, m_nMode, m_pXFrom->GetNumber());
	const int64_t	nEnd	= PosOf(m_axis, m_nMode, m_pXTo->GetNumber());
	ShowAxis(GetMode(), nStart, nEnd);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMargeGraphSetupDlg::OnAll
// [機能]	「全域」のイベント
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMargeGraphSetupDlg::OnAll()
{
	ShowAxis(GetMode(), 0, m_axis.GetSteps());
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMargeGraphSetupDlg::Apply
// [機能]	OK で閉じた内容をグラフに反映する
// [引数]	graph	: 反映先
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMargeGraphSetupDlg::Apply(CMargeGraph& graph) const
{
	for (int i = 0; i < 2; ++i)
	{
		SMargeSeries	series	= m_aSeries[i];
		series.dFrom	= m_apFrom[i]->GetNumber();
		series.dTo		= m_apTo[i]->GetNumber();
		const wxColour	colour	= m_apColor[i]->GetColour();
		series.dwColor	= (static_cast<uint32_t>(colour.Red()) << 16) | (static_cast<uint32_t>(colour.Green()) << 8)
			| colour.Blue();
		graph.SetSeries(i, series);
	}
	graph.SetAxis(GetMode(), m_pXFrom->GetNumber(), m_pXTo->GetNumber());
}
