//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	TextCfgDlg.cpp
//	目的		:	区切りテキストの読込設定(MF_TXT.cfg)を作る画面
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "TextCfgDlg.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/choice.h>
#include <wx/dir.h>
#include <wx/display.h>
#include <wx/ffile.h>
#include <wx/filename.h>
#include <wx/log.h>
#include <wx/radiobut.h>
#include <wx/sizer.h>
#include <wx/spinctrl.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>
#include <wx/utils.h>

#include "Dialogs.h"
#include "DataFileText.h"
#include "DlgGrid.h"
#include "UiHost.h"
#include "WxText.h"
#include "import/HsImport.h"
#include "lib/HsMeas/HsTmdFormat.h"
#include "lib/base/HsFile.h"

namespace
{
	constexpr int		PREVIEW_LINES	= 50;				// 表に出す行
	constexpr int		PREVIEW_COLS	= 100;				// 表に出す列の上限
	constexpr int64_t	TRY_BYTES		= 8 * 1024 * 1024;	// 試しに読む大きさの上限
	constexpr int64_t	CFG_BYTES		= 4 * 1024 * 1024;	// cfg の大きさの上限(読込みと同じ)

	// 列の設定の表の列
	enum EColumn
	{
		COL_HEAD,
		COL_NAME,
		COL_TAG,
		COL_UNIT,
		COL_TYPE,
		COL_MIN,
		COL_MAX,
		COL_DIGIT,
		COL_NOTE,
		COL_COUNT
	};

	constexpr const char*	DELIMS[]		= { ",", "\t", ";", " " };
	constexpr const char*	DAY_DELIMS[]	= { "/", "-", "." };
	constexpr int			TYPES[]			=
	{
		HS_TMD_TYPE_R32, HS_TMD_TYPE_R64, HS_TMD_TYPE_S32, HS_TMD_TYPE_U32, HS_TMD_TYPE_S16, HS_TMD_TYPE_U16,
		HS_TMD_TYPE_TIME, HS_TMD_TYPE_TIME2,
	};
	constexpr const char*	TYPE_NAMES[]	=
	{
		"float", "double", "int32", "uint32", "int16", "uint16", "日時", "日時(Excel)",
	};

	// 型の名前
	wxString TypeName(int nType)
	{
		for (size_t i = 0; i < std::size(TYPES); ++i)
		{
			if (TYPES[i] == nType)
			{
				return U(TYPE_NAMES[i]);
			}
		}
		return wxString::Format("%d", nType);
	}

	// 数値の表示
	wxString Number(double d)
	{
		return wxString::Format("%.9g", d);
	}

	// 周波数の表示
	wxString FreqText(double dHz)
	{
		if (dHz >= 1.0)
		{
			return wxString::Format(U("%.6g Hz"), dHz);
		}
		return wxString::Format(U("%.6g 秒ごと"), 1.0 / dHz);
	}

	// 列の注意の文
	wxString NoteText(const HsTextColumn& col)
	{
		switch (col.eKind)
		{
		case EHsTextColumn::Joined:	return U("日時の一部");
		case EHsTextColumn::NoHead:	return U("見出しが空のため読まない");
		case EHsTextColumn::Time:	return col.dwNote & HS_TEXT_NOTE_NO_DEF ? U("日時（設定を書けない見出し）") : U("日時");
		case EHsTextColumn::Value:	break;
		}
		wxArrayString	astr;
		if (col.dwNote & HS_TEXT_NOTE_TEXT)			{ astr.Add(U("数値ではない（0 になる）"));					}
		if (col.dwNote & HS_TEXT_NOTE_SOME_TEXT)	{ astr.Add(U("数値でない欄は 0"));							}
		if (col.dwNote & HS_TEXT_NOTE_COMMA)		{ astr.Add(U("小数点のカンマは読めない"));					}
		if (col.dwNote & HS_TEXT_NOTE_SAME_HEAD)	{ astr.Add(U("同じ見出しの列は同じ設定"));					}
		if (col.dwNote & HS_TEXT_NOTE_NO_DEF)		{ astr.Add(U("見出しに ; // = があるため設定は反映されない"));	}
		return wxJoin(astr, ' ', '\0');
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	試しに読むための一時フォルダー。作ったファイルと一緒に消す
	//-----------------------------------------------------------------------------------------------------------------
	class CTempDir
	{
	public:
		CTempDir() = default;
		CTempDir(const CTempDir&)				= delete;
		CTempDir& operator=(const CTempDir&)	= delete;

		~CTempDir()
		{
			const wxLogNull	noLog;
			for (const wxString& str : m_astrFile)
			{
				wxRemoveFile(str);
			}
			if (!m_strDir.empty())
			{
				wxRmdir(m_strDir);
			}
		}

		bool	Create()
		{
			const wxLogNull	noLog;
			static int		s_nSeq	= 0;
			for (int i = 0; i < 100; ++i)
			{
				const wxString	str	= wxFileName::GetTempDir() + wxFileName::GetPathSeparator()
					+ wxString::Format("MuFTDR2_textcfg%lu_%d", wxGetProcessId(), ++s_nSeq);
				if (wxMkdir(str))
				{
					m_strDir = str;
					return true;
				}
			}
			return false;
		}

		// フォルダーの中のファイルのパス。消すファイルとして覚える
		wxString	Add(const char* pszName)
		{
			m_astrFile.Add(m_strDir + wxFileName::GetPathSeparator() + pszName);
			return m_astrFile.Last();
		}

	private:
		wxString		m_strDir;
		wxArrayString	m_astrFile;
	};

	// ファイルの先頭(大きければ、最後の改行まで)を写す。bPartial は一部だけを写したか
	bool CopyHead(const wxString& strFrom, const wxString& strTo, bool& bPartial)
	{
		const wxLogNull	noLog;
		CHsFile			from;
		if (!from.OpenRead(strFrom.utf8_str()))
		{
			return false;
		}
		const int64_t	nSize	= from.GetSize();
		bPartial = nSize > TRY_BYTES;
		CHsByteArray	ab;
		if (nSize < 0 || !ab.SetSize(std::min(nSize, TRY_BYTES))
			|| (!ab.IsEmpty() && from.Read(ab.GetData(), ab.GetSize()) != ab.GetSize()))
		{
			return false;
		}
		int64_t	nLen	= ab.GetSize();
		while (bPartial && nLen > 0 && ab[nLen - 1] != '\n')
		{
			--nLen;
		}
		wxFFile	to(strTo, "wb");
		return to.IsOpened() && to.Write(ab.GetData(), static_cast<size_t>(nLen)) == static_cast<size_t>(nLen)
			&& to.Close();
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CTextCfgDlg::CTextCfgDlg
// [機能]	読込設定を作る画面を作り、ファイルの内容から推定して入れる
// [引数]	pParent		: 親のウィンドウ
//			strPath		: 対象のファイル
//			sample		: ファイルの先頭の行
//			strExeDir	: 実行ファイルのフォルダー
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CTextCfgDlg::CTextCfgDlg(wxWindow* pParent, const wxString& strPath, const CHsTextSample& sample,
	const wxString& strExeDir)
	: wxDialog(pParent, wxID_ANY, wxString::Format(U("読込設定の作成 - %s"), wxFileName(strPath).GetFullName()), wxDefaultPosition,
		wxDefaultSize, wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX)
	, m_strPath(strPath)
	, m_strExeDir(strExeDir)
	, m_sample(sample)
{
	m_cfg.strName = HsTextMakeName(strPath.utf8_str());
	HsInitDialog(*this);
	CreateControls();
	Reguess();

	// 画面に収まる大きさにして、中央に置く
	const int	nDisplay	= wxDisplay::GetFromWindow(pParent ? pParent : static_cast<wxWindow*>(this));
	const wxRect	rcArea	= wxDisplay(static_cast<unsigned>(std::max(nDisplay, 0))).GetClientArea();
	const wxSize	want	= FromDIP(wxSize(900, 700));
	SetSize(std::min(want.x, rcArea.width), std::min(want.y, rcArea.height));
	Layout();
	CentreOnParent();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CTextCfgDlg::CreateControls
// [機能]	部品を作って並べる
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CTextCfgDlg::CreateControls()
{
	const int	nGap	= FromDIP(6);
	wxBoxSizer*	pTop	= new wxBoxSizer(wxVERTICAL);
	// 先頭の行=====================================================================================
	pTop->Add(new wxStaticText(this, wxID_ANY, U("ファイルの先頭（黄: 見出しの行、緑: データの始まる行）")), 0,
		wxLEFT | wxTOP | wxRIGHT, nGap);
	m_pPreview = new CHsDlgGrid(this, ID_PREVIEW);
	m_pPreview->Make(0, 1);
	m_pPreview->EnableEditing(false);
	m_pPreview->SetMinSize(FromDIP(wxSize(200, 90)));
	pTop->Add(m_pPreview, 3, wxEXPAND | wxALL, nGap);

	// 条件=========================================================================================
	wxFlexGridSizer*	pCond	= new wxFlexGridSizer(4, FromDIP(4), nGap);
	const auto	Add	= [this, pCond](const char* pszLabel, wxWindow* pWnd)
	{
		pCond->Add(HsNewLabel(this, pszLabel), 0, wxALIGN_CENTRE_VERTICAL | wxALIGN_RIGHT);
		pCond->Add(pWnd, 0, wxALIGN_CENTRE_VERTICAL);
	};
	const auto	Choice	= [this](int nId, std::initializer_list<const char*> apsz)
	{
		wxArrayString	astr;
		for (const char* psz : apsz)
		{
			astr.Add(U(psz));
		}
		return new wxChoice(this, nId, wxDefaultPosition, wxDefaultSize, astr);
	};
	const auto	Spin	= [this](int nId, int nMin)
	{
		return new wxSpinCtrl(this, nId, wxString(), wxDefaultPosition, FromDIP(wxSize(80, -1)),
			wxSP_ARROW_KEYS | wxTE_PROCESS_ENTER, nMin, std::max(m_sample.GetLines(), 1), nMin);
	};
	m_pDelim	= Choice(ID_DELIM, { "カンマ", "タブ", "セミコロン", "空白" });
	Add("区切り", m_pDelim);
	m_pTime		= Choice(ID_TIME, { "日時なし", "日時が1列目", "日付と時刻が1、2列目", "UNIX 時刻（秒）", "Excel の日時" });
	Add("日時の形", m_pTime);
	m_pTagLine	= Spin(ID_TAG_LINE, 0);
	Add("見出しの行（0: なし）", m_pTagLine);
	m_pDayDelim	= Choice(ID_DAY_DELIM, { "/", "-", "." });
	Add("日付の区切り", m_pDayDelim);
	m_pDataLine	= Spin(ID_DATA_LINE, 1);
	Add("データの始まる行", m_pDataLine);
	wxPanel*	pPeriod	= new wxPanel(this);
	m_pPeriod	= new wxChoice(pPeriod, ID_PERIOD);
	m_pPeriod->Append(U("自動"));
	m_pPeriod->Append(U("指定"));
	m_pFreq		= new CHsNumberText(pPeriod, ID_FREQ, -1, FromDIP(wxSize(80, -1)));
	m_pFreq->SetPrecision(9);
	m_pUnit		= new wxChoice(pPeriod, ID_UNIT);
	for (const char* psz : { "点/秒", "点/分", "点/時", "点/日" })
	{
		m_pUnit->Append(U(psz));
	}
	wxBoxSizer*	pRow	= new wxBoxSizer(wxHORIZONTAL);
	pRow->Add(m_pPeriod, 0, wxRIGHT, nGap);
	pRow->Add(m_pFreq, 0, wxRIGHT, nGap);
	pRow->Add(m_pUnit);
	pPeriod->SetSizer(pRow);
	Add("周期", pPeriod);
	m_pName		= new wxTextCtrl(this, ID_NAME, ToWx(m_cfg.strName), wxDefaultPosition, FromDIP(wxSize(200, -1)));
	Add("設定の名前", m_pName);
	m_pEstimate	= new wxStaticText(this, wxID_ANY, wxString());
	Add("", m_pEstimate);
	pTop->Add(pCond, 0, wxLEFT | wxRIGHT, nGap);
	m_pMissing	= new wxCheckBox(this, ID_MISSING, U("空の欄を欠測にする"));
	m_pMissing->SetValue(m_cfg.bMissing);
	pTop->Add(m_pMissing, 0, wxALL, nGap);

	// 列の設定=====================================================================================
	m_pColumns	= new CHsDlgGrid(this, ID_COLUMNS);
	m_pColumns->Make(0, COL_COUNT);
	const char*	apszHead[COL_COUNT]	= { "見出し", "名前", "TAG", "単位", "型", "下限", "上限", "桁", "備考" };
	for (int i = 0; i < COL_COUNT; ++i)
	{
		m_pColumns->SetColLabelValue(i, U(apszHead[i]));
	}
	wxArrayString	astrType;
	for (const char* psz : TYPE_NAMES)
	{
		astrType.Add(U(psz));
	}
	m_pColumns->SetFixedColumn(COL_HEAD);
	m_pColumns->SetTextColumn(COL_NAME);
	m_pColumns->SetTextColumn(COL_UNIT);
	m_pColumns->SetChoiceColumn(COL_TYPE, astrType);
	m_pColumns->SetNumberColumn(COL_MIN, -1);
	m_pColumns->SetNumberColumn(COL_MAX, -1);
	m_pColumns->SetNumberColumn(COL_DIGIT, 0, -1, 15);
	m_pColumns->SetFixedColumn(COL_NOTE);
	m_pColumns->SetMinSize(FromDIP(wxSize(200, 100)));
	pTop->Add(m_pColumns, 4, wxEXPAND | wxLEFT | wxRIGHT, nGap);

	// 結果、保存先、ボタン=========================================================================
	m_pResult	= new wxTextCtrl(this, ID_RESULT, wxString(), wxDefaultPosition, FromDIP(wxSize(-1, 80)),
		wxTE_MULTILINE | wxTE_READONLY | wxTE_DONTWRAP);
	pTop->Add(m_pResult, 0, wxEXPAND | wxALL, nGap);
	const bool	bDataCfg	= wxFileName::FileExists(wxFileName(m_strPath).GetPathWithSep() + "MF_TXT.cfg");
	m_pSaveData		= new wxRadioButton(this, ID_SAVE_DATA, U("データと同じフォルダーの MF_TXT.cfg"),
		wxDefaultPosition, wxDefaultSize, wxRB_GROUP);
	m_pSavePlugin	= new wxRadioButton(this, ID_SAVE_PLUGIN, U("プラグインのフォルダーの MF_TXT.cfg"));
	wxBoxSizer*	pSave	= new wxBoxSizer(wxHORIZONTAL);
	pSave->Add(new wxStaticText(this, wxID_ANY, U("保存先:")), 0, wxALIGN_CENTRE_VERTICAL | wxRIGHT, nGap);
	pSave->Add(m_pSaveData, 0, wxALIGN_CENTRE_VERTICAL | wxRIGHT, nGap * 2);
	pSave->Add(m_pSavePlugin, 0, wxALIGN_CENTRE_VERTICAL);
	pTop->Add(pSave, 0, wxLEFT | wxRIGHT, nGap);
	pTop->Add(new wxStaticText(this, wxID_ANY, bDataCfg
		? U("データのフォルダーに MF_TXT.cfg があるので、プラグインのフォルダーの設定は使われません。")
		: U("データのフォルダーに新しく作ると、そのフォルダーではプラグインのフォルダーの MF_TXT.cfg は使われません。")),
		0, wxALL, nGap);
	m_pSaveData->SetValue(bDataCfg);
	m_pSavePlugin->SetValue(!bDataCfg);
	m_pSavePlugin->Enable(!bDataCfg);

	wxBoxSizer*	pButtons	= new wxBoxSizer(wxHORIZONTAL);
	wxButton*	pTry		= HsNewButton(this, ID_TRY, "試しに読む");
	wxButton*	pOk			= HsNewButton(this, wxID_OK, "保存して開く");
	wxButton*	pCancel		= HsNewButton(this, wxID_CANCEL, "中止");
	pButtons->Add(pTry);
	pButtons->AddStretchSpacer();
	pButtons->Add(pOk, 0, wxRIGHT, nGap);
	pButtons->Add(pCancel);
	pTop->Add(pButtons, 0, wxEXPAND | wxALL, nGap);
	SetSizer(pTop);
	SetMinSize(FromDIP(wxSize(640, 560)));

	// イベント=====================================================================================
	m_pDelim->Bind(wxEVT_CHOICE, [this](wxCommandEvent&)
	{
		m_hint.strDelim		= DELIMS[std::max(m_pDelim->GetSelection(), 0)];
		Reguess();
	});
	const auto	OnLine	= [this]()
	{
		const int	nTag	= m_pTagLine->GetValue();
		const int	nData	= m_pDataLine->GetValue();
		if (nTag != m_cfg.nTagLine)
		{
			m_hint.nTagLine = nTag;
		}
		if (nData != m_cfg.nDataLine)
		{
			m_hint.nDataLine = nData;
		}
		if (nTag != m_cfg.nTagLine || nData != m_cfg.nDataLine)
		{
			Reguess();
		}
	};
	for (wxSpinCtrl* pSpin : { m_pTagLine, m_pDataLine })
	{
		pSpin->Bind(wxEVT_SPINCTRL, [OnLine](wxSpinEvent&) { OnLine(); });
		pSpin->Bind(wxEVT_TEXT_ENTER, [OnLine](wxCommandEvent&) { OnLine(); });
	}
	m_pTime->Bind(wxEVT_CHOICE, [this](wxCommandEvent&)
	{
		m_hint.nTime = m_pTime->GetSelection();
		Reguess();
	});
	m_pDayDelim->Bind(wxEVT_CHOICE, [this](wxCommandEvent&)
	{
		m_hint.strDayDelim = DAY_DELIMS[std::max(m_pDayDelim->GetSelection(), 0)];
		Reguess();
	});
	m_pPeriod->Bind(wxEVT_CHOICE, [this](wxCommandEvent&)
	{
		m_cfg.bFixed = m_pPeriod->GetSelection() == 1;
		if (m_cfg.bFixed)		// 推定した値を初めに入れる
		{
			double	d		= m_cfg.dAutoFreqHz > 0.0 ? m_cfg.dAutoFreqHz : 1.0;
			int		nUnit	= 0;
			const double	adSec[]	= { 1.0, 60.0, 3600.0, 86400.0 };
			while (nUnit < 3 && d * adSec[nUnit] < 0.9999)
			{
				++nUnit;
			}
			m_cfg.nFreqType	= HS_TMD_TIME_SEC + nUnit;
			m_cfg.dFreq		= d * adSec[nUnit];
		}
		ShowPeriod();
	});
	m_pColumns->Bind(wxEVT_GRID_CELL_CHANGED, [this](wxGridEvent& event)
	{
		OnCellChanged(event.GetRow(), event.GetCol());
		event.Skip();
	});
	pTry->Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { Try(); });
	pOk->Bind(wxEVT_BUTTON, [this](wxCommandEvent&)
	{
		if (Save())
		{
			EndModal(wxID_OK);
		}
	});
}

// 推定し直して、画面に反映する
void CTextCfgDlg::Reguess()
{
	HsTextGuess(m_sample, m_hint, m_cfg);
	ShowCfg();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CTextCfgDlg::ShowCfg
// [機能]	読込設定を画面の部品に出す
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CTextCfgDlg::ShowCfg()
{
	for (int i = 0; i < static_cast<int>(std::size(DELIMS)); ++i)
	{
		if (m_cfg.strDelim == CHsString(DELIMS[i]))
		{
			m_pDelim->SetSelection(i);
		}
	}
	for (int i = 0; i < static_cast<int>(std::size(DAY_DELIMS)); ++i)
	{
		if (m_cfg.strDayDelim == CHsString(DAY_DELIMS[i]))
		{
			m_pDayDelim->SetSelection(i);
		}
	}
	m_pTagLine->SetValue(m_cfg.nTagLine);
	m_pDataLine->SetValue(m_cfg.nDataLine);
	m_pTime->SetSelection(static_cast<int>(m_cfg.eTime));
	m_pDayDelim->Enable(m_cfg.eTime == EHsTextTime::One || m_cfg.eTime == EHsTextTime::Two);
	ShowPeriod();
	ShowPreview();
	ShowColumns();
	m_pResult->SetValue(m_cfg.bQuoteSplit
		? U("引用符の中の区切りの文字でも列を分けて読みます。上の表の列を確かめてください。") : wxString());
}

// 周期の欄と、推定の説明を出す
void CTextCfgDlg::ShowPeriod()
{
	m_pPeriod->SetSelection(m_cfg.bFixed ? 1 : 0);
	m_pFreq->Enable(m_cfg.bFixed);
	m_pUnit->Enable(m_cfg.bFixed);
	if (m_cfg.bFixed)
	{
		m_pFreq->SetNumber(m_cfg.dFreq);
		m_pUnit->SetSelection(std::clamp(m_cfg.nFreqType - HS_TMD_TIME_SEC, 0, 3));
	}
	else
	{
		m_pFreq->ChangeValue(wxString());
		m_pUnit->SetSelection(0);
	}
	wxString	str;
	if (m_cfg.eTime == EHsTextTime::None)
	{
		str = U("日時がないので、自動では 1 Hz とします。");
	}
	else if (m_cfg.dAutoFreqHz > 0.0)
	{
		str = wxString::Format(U("推定した周期: %s"), FreqText(m_cfg.dAutoFreqHz));
	}
	else
	{
		str = U("周期を推定できません。指定してください。");
	}
	m_pEstimate->SetLabel(str);
	Layout();
}

// ファイルの先頭の行を表に出す
void CTextCfgDlg::ShowPreview()
{
	const int	nRows	= std::min(m_sample.GetLines(), PREVIEW_LINES);
	int			nCols	= 1;
	CHsArray<CHsString>	aField;
	for (int r = 0; r < nRows; ++r)
	{
		m_sample.Split(r + 1, m_cfg.strDelim, aField);
		nCols = std::max(nCols, static_cast<int>(std::min<int64_t>(aField.GetSize(), PREVIEW_COLS)));
	}
	const wxGridUpdateLocker	lock(m_pPreview);
	if (m_pPreview->GetNumberRows() > 0)
	{
		m_pPreview->DeleteRows(0, m_pPreview->GetNumberRows());
	}
	m_pPreview->SetColCount(nCols);
	m_pPreview->AppendRows(nRows);
	for (int c = 0; c < nCols; ++c)
	{
		m_pPreview->SetColLabelValue(c, wxString::Format("%d", c + 1));
	}
	for (int r = 0; r < nRows; ++r)
	{
		m_pPreview->SetRowLabelValue(r, wxString::Format("%d", r + 1));
		m_sample.Split(r + 1, m_cfg.strDelim, aField);
		const wxColour	colour	= r + 1 == m_cfg.nTagLine ? wxColour(255, 240, 150)
			: r + 1 == m_cfg.nDataLine ? wxColour(190, 240, 190) : *wxWHITE;
		for (int c = 0; c < nCols; ++c)
		{
			m_pPreview->SetCellValue(r, c, c < aField.GetSize() ? ToWx(aField[c]) : wxString());
			m_pPreview->SetCellBackgroundColour(r, c, colour);
		}
	}
	m_pPreview->FitColumns();
	m_pPreview->ForceRefresh();
}

// 列の設定を表に出す
void CTextCfgDlg::ShowColumns()
{
	const wxGridUpdateLocker	lock(m_pColumns);
	m_pColumns->DisableCellEditControl();
	if (m_pColumns->GetNumberRows() > 0)
	{
		m_pColumns->DeleteRows(0, m_pColumns->GetNumberRows());
	}
	const int	nRows	= static_cast<int>(m_cfg.aCol.GetSize());
	m_pColumns->AppendRows(nRows);
	for (int r = 0; r < nRows; ++r)
	{
		const HsTextColumn&	col		= m_cfg.aCol[r];
		const bool			bValue	= col.eKind == EHsTextColumn::Value;
		const bool			bRead	= bValue || col.eKind == EHsTextColumn::Time;
		m_pColumns->SetRowLabelValue(r, wxString::Format("%d", r + 1));
		m_pColumns->SetCellValue(r, COL_HEAD, ToWx(col.strHead));
		m_pColumns->SetCellValue(r, COL_NOTE, NoteText(col));
		if (bRead)
		{
			m_pColumns->SetCellValue(r, COL_NAME, ToWx(col.strName));
			m_pColumns->SetCellValue(r, COL_TAG, ToWx(col.strTag));
			m_pColumns->SetCellValue(r, COL_UNIT, ToWx(col.strUnit));
			m_pColumns->SetCellValue(r, COL_TYPE, TypeName(col.nType));
			m_pColumns->SetCellValue(r, COL_MIN, Number(col.dMin));
			m_pColumns->SetCellValue(r, COL_MAX, Number(col.dMax));
			m_pColumns->SetCellValue(r, COL_DIGIT, wxString::Format("%d", col.nDigit));
		}
		// 日時の列は名前だけを直せる
		for (int c = COL_NAME; c <= COL_DIGIT; ++c)
		{
			m_pColumns->EnableCell(r, c, bValue || (bRead && c == COL_NAME));
		}
	}
	m_pColumns->FitColumns();
	m_pColumns->ForceRefresh();
}

// 利用者が直した欄を設定に入れて、直した印を付ける
void CTextCfgDlg::OnCellChanged(int nRow, int nCol)
{
	if (nRow < 0 || nRow >= m_cfg.aCol.GetSize())
	{
		return;
	}
	HsTextColumn&	col	= m_cfg.aCol[nRow];
	const wxString	str	= m_pColumns->GetCellValue(nRow, nCol);
	const auto		Text	= [&str]() { return CHsString(str.utf8_str().data()); };
	double			d	= 0.0;
	long			n	= 0;
	switch (nCol)
	{
	case COL_NAME:	col.strName = Text();	col.dwEdit |= HS_TEXT_EDIT_NAME;	break;
	case COL_TAG:	col.strTag	= Text();	col.dwEdit |= HS_TEXT_EDIT_TAG;		break;
	case COL_UNIT:	col.strUnit = Text();	col.dwEdit |= HS_TEXT_EDIT_UNIT;	break;
	case COL_TYPE:
		for (size_t i = 0; i < std::size(TYPES); ++i)
		{
			if (str == U(TYPE_NAMES[i]))
			{
				col.nType	= TYPES[i];
				col.dwEdit	|= HS_TEXT_EDIT_TYPE;
			}
		}
		break;
	case COL_MIN:
		if (str.ToDouble(&d))	{ col.dMin = d;	col.dwEdit |= HS_TEXT_EDIT_MIN;		}
		break;
	case COL_MAX:
		if (str.ToDouble(&d))	{ col.dMax = d;	col.dwEdit |= HS_TEXT_EDIT_MAX;		}
		break;
	case COL_DIGIT:
		if (str.ToLong(&n))		{ col.nDigit = static_cast<int>(std::clamp(n, -1L, 15L));	col.dwEdit |= HS_TEXT_EDIT_DIGIT;	}
		break;
	default:
		break;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CTextCfgDlg::ReadControls
// [機能]	編集中の欄を確定し、周期、空欄の扱い、名前を設定に入れて確かめる
// [引数]	なし
// [戻値]	false:誤りがある(知らせる)
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CTextCfgDlg::ReadControls()
{
	if (m_pColumns->IsCellEditControlEnabled())
	{
		m_pColumns->SaveEditControlValue();
		m_pColumns->DisableCellEditControl();
	}
	m_cfg.bMissing = m_pMissing->GetValue();
	if (m_cfg.bFixed)
	{
		m_cfg.dFreq		= m_pFreq->GetNumber();
		m_cfg.nFreqType	= HS_TMD_TIME_SEC + std::max(m_pUnit->GetSelection(), 0);
		if (!(m_cfg.dFreq > 0.0) || !std::isfinite(m_cfg.dFreq))
		{
			HsUi().Message(this, U("周期の点数は、0 より大きい値にしてください。"), wxICON_EXCLAMATION);
			return false;
		}
	}
	wxString	strName	= m_pName->GetValue();
	strName.Trim().Trim(false);
	if (strName.empty() || strName.find_first_of("[];=\t") != wxString::npos || strName.Contains("//"))
	{
		HsUi().Message(this, U("設定の名前を入れてください。[ ] ; = // は使えません。"), wxICON_EXCLAMATION);
		return false;
	}
	m_cfg.strName = strName.utf8_str().data();
	for (int64_t i = 0; i < m_cfg.aCol.GetSize(); ++i)
	{
		const HsTextColumn&	col	= m_cfg.aCol[i];
		if (col.eKind == EHsTextColumn::Value && !(col.dMin < col.dMax))
		{
			HsUi().Message(this, wxString::Format(U("%d 列目の下限は、上限より小さくしてください。"),
				static_cast<int>(i + 1)), wxICON_EXCLAMATION);
			return false;
		}
		if (col.eKind == EHsTextColumn::Value)
		{
			const wxString	strTag	= ToWx(col.strTag);
			bool			bOk		= !strTag.empty() && strTag.length() <= 32 && strTag != "TIME";
			for (const wxUniChar c : strTag)
			{
				bOk = bOk && c.IsAscii() && (wxIsalnum(c) || c == '_');
			}
			for (int64_t j = 0; j < i; ++j)
			{
				bOk = bOk && (m_cfg.aCol[j].eKind != EHsTextColumn::Value || m_cfg.aCol[j].strTag != col.strTag
					|| (col.dwNote & HS_TEXT_NOTE_SAME_HEAD));
			}
			if (!bOk)
			{
				HsUi().Message(this, wxString::Format(
					U("%d 列目の TAG は、ほかと重ならない 32 文字までの英数字と _ にしてください（TIME は使えません）。"),
					static_cast<int>(i + 1)), wxICON_EXCLAMATION);
				return false;
			}
		}
	}
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CTextCfgDlg::Try
// [機能]	一時フォルダーに cfg とデータの写しを作り、実際の読込みで読んで結果を出す
// [引数]	なし
// [戻値]	true:読めた
// [備考]	データのフォルダーには何も書かない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CTextCfgDlg::Try()
{
	if (!ReadControls())
	{
		return false;
	}
	bool	bPlugin	= false;
	for (int i = 0; i < HsGetImportFormatCount(); ++i)
	{
		bPlugin = bPlugin || std::strcmp(HsGetImportFormat(i)->pszId, "MF_TXT") == 0;
	}
	if (!bPlugin)
	{
		m_pResult->SetValue(U("MF_TXT のプラグインがありません。plugins フォルダーを確認してください。"));
		return false;
	}
	const wxBusyCursor	cursor;
	CTempDir			temp;
	bool				bPartial	= false;
	wxString			strData;
	bool				bReady		= temp.Create();
	if (bReady)
	{
		const wxString		strCfg	= temp.Add("MF_TXT.cfg");
		const CHsString		strText	= HsTextMakeSection(m_sample, m_cfg);
		wxFFile				file(strCfg, "wb");
		const size_t		nLen	= static_cast<size_t>(strText.GetLength());
		bReady	= file.IsOpened() && file.Write(strText.GetData(), nLen) == nLen && file.Close();
		strData	= temp.Add("data.csv");
		bReady	= bReady && CopyHead(m_strPath, strData, bPartial);
	}
	if (!bReady)
	{
		m_pResult->SetValue(U("一時フォルダーに書けないので、試せません。"));
		return false;
	}
	CHsDataMF				data;
	const HsImportPlugin*	pFormat	= nullptr;
	const EHsImportResult	eResult	= HsImportFile(strData.utf8_str(), data, nullptr, nullptr, &pFormat);
	if (eResult != EHsImportResult::Ok || !pFormat || std::strcmp(pFormat->pszId, "MF_TXT") != 0)
	{
		wxString	str	= U("読めませんでした。\n");
		str += m_cfg.bBadTime
			? U("データの始まる行の日時が読めません（年は 1970～2037）。日時の形と行を確かめてください。")
			: eResult == EHsImportResult::Ok ? U("ほかの形式として読まれます。")
			: U("区切り、見出しの行、データの始まる行、日時の形を確かめてください。");
		m_pResult->SetValue(str);
		return false;
	}
	// 結果-----------------------------------------------------------------------------------------
	wxString	str	= m_cfg.bBadTime ? U("注意: 日時が読めていません。日時の形と行を確かめてください。\n") : wxString();
	str += wxString::Format(bPartial ? U("読めました: %lld 点（先頭の部分だけ）、周期 %s、開始 %s、%d チャンネル\n")
		: U("読めました: %lld 点、周期 %s、開始 %s、%d チャンネル\n"), static_cast<long long>(data.GetAbsSteps()),
		FreqText(data.GetSmpRateHz()), ToWx(data.GetStartTimeText()), data.GetChannels());
	if (data.IsTruncated())
	{
		str += U("途中に空の行があり、その後ろは読みません。\n");
	}
	bool	bValue	= false;
	for (int c = 0; c < data.GetChannels(); ++c)
	{
		bValue = bValue || ToWx(data.GetChannel(c).GetTagName()) != "TIME";
	}
	if (!bValue)
	{
		str += U("値の列がありません。区切りと見出しの行を確かめてください。\n");
	}
	for (int64_t r = 0; bValue && r < std::min<int64_t>(data.GetAbsSteps(), 5); ++r)
	{
		str += wxString::Format("%lld:", static_cast<long long>(r + 1));
		for (int c = 0; c < std::min(data.GetChannels(), 30); ++c)
		{
			const CHsScaleData&	channel	= data.GetChannel(c);
			if (ToWx(channel.GetTagName()) == "TIME")
			{
				continue;
			}
			const double	d	= data.GetData(c, r);
			str += "  " + ToWx(channel.GetTagName()) + "="
				+ (std::isfinite(d) && channel.IsValidValue(d)
					? wxString::Format("%.*g", channel.GetDataType() == HS_TMD_TYPE_R32 ? 7 : 10, d) : U("欠測"));
		}
		str += "\n";
	}
	m_pResult->SetValue(str);
	return true;
}

// プラグインのフォルダーの cfg。実行ファイルのフォルダーにあれば、読込みはそちらを先に使う
wxString CTextCfgDlg::PluginCfgPath() const
{
	const wxString	strSep	= wxFileName::GetPathSeparator();
	const wxString	strExe	= m_strExeDir + strSep + "MF_TXT.cfg";
	return wxFileName::FileExists(strExe) ? strExe : m_strExeDir + strSep + "plugins" + strSep + "MF_TXT.cfg";
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CTextCfgDlg::Save
// [機能]	選んだ保存先の MF_TXT.cfg の先頭に区分を加える
// [引数]	なし
// [戻値]	false:保存しなかった(理由は知らせる)
// [備考]	別の名前で書いてから入れ替える
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CTextCfgDlg::Save()
{
	if (!ReadControls())
	{
		return false;
	}
	const bool		bPlugin	= m_pSavePlugin->GetValue();
	const wxString	strCfg	= bPlugin ? PluginCfgPath() : wxFileName(m_strPath).GetPathWithSep() + "MF_TXT.cfg";
	const auto		Fail	= [this](const wxString& str)
	{
		HsUi().Message(this, str, wxICON_EXCLAMATION);
		return false;
	};
	const wxString	strWrite	= wxString::Format(U("%s\nに書けません。"), strCfg) + (bPlugin
		? U("\n保存先に「データと同じフォルダー」を選んでください。") : wxString());
	if (m_cfg.bBadTime && !HsUi().Confirm(this,
		U("データの始まる行の日時が読めません。開始時刻と周期が正しくならないことがあります。\nこのまま保存しますか？")))
	{
		return false;
	}
	// 今の内容-------------------------------------------------------------------------------------
	const bool		bExists	= wxFileName::FileExists(strCfg);
	CHsByteArray	abOld;
	if (bExists)
	{
		CHsFile	file;
		if (!file.OpenRead(strCfg.utf8_str()) || file.GetSize() < 0 || file.GetSize() > CFG_BYTES
			|| !abOld.SetSize(file.GetSize())
			|| (!abOld.IsEmpty() && file.Read(abOld.GetData(), abOld.GetSize()) != abOld.GetSize()))
		{
			return Fail(wxString::Format(U("%s\nを読めないか、大きすぎます。"), strCfg));
		}
	}
	// 区分を加える---------------------------------------------------------------------------------
	const CHsString	strSection	= HsTextMakeSection(m_sample, m_cfg);
	CHsByteArray	abNew;
	EHsTextEdit		eEdit		= HsTextEditCfg(abOld, bExists, strSection, false, abNew);
	if (eEdit == EHsTextEdit::Exists)
	{
		if (!HsUi().Confirm(this, wxString::Format(U("同じ名前の設定があります。置き換えますか？\n[%s]"), ToWx(m_cfg.strName))))
		{
			return false;
		}
		eEdit = HsTextEditCfg(abOld, bExists, strSection, true, abNew);
	}
	switch (eEdit)
	{
	case EHsTextEdit::Ok:
		break;
	case EHsTextEdit::CannotReplace:
		return Fail(U("この名前の設定は、ほかの設定と項目を共有しているので置き換えられません。別の名前にしてください。"));
	case EHsTextEdit::Unwritable:
		return Fail(U("今の MF_TXT.cfg は Shift_JIS で、書けない文字があるため保存できません。\n"
			"名前や見出しを直すか、MF_TXT.cfg を UTF-8 にしてください。"));
	case EHsTextEdit::BadFile:
		return Fail(wxString::Format(U("%s\nはテキストではないので、変えません。"), strCfg));
	default:
		return Fail(U("メモリが足りません。"));
	}
	if (abNew.GetSize() > CFG_BYTES)
	{
		return Fail(U("MF_TXT.cfg が大きくなりすぎるので、保存できません。"));
	}
	// 書込み---------------------------------------------------------------------------------------
	CHsSafeFile	safe;
	if (!safe.Open(strCfg.utf8_str()) || !safe.File().Write(abNew.GetData(), abNew.GetSize())
		|| safe.Commit() != EHsCommitResult::Ok)
	{
		return Fail(strWrite);
	}
	m_strSaved = strCfg;
	return true;
}
