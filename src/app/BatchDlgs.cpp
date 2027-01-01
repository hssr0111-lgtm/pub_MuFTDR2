//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	BatchDlgs.cpp
//	目的		:	一括処理の画面
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "BatchDlgs.h"

#include <algorithm>

#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/choice.h>
#include <wx/dnd.h>
#include <wx/grid.h>
#include <wx/listbox.h>
#include <wx/sizer.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>

#include "DataFileText.h"
#include "Dialogs.h"
#include "SelectTagDlg.h"
#include "UiHost.h"
#include "WxText.h"
#include "core/HsBatch.h"
#include "lib/HsMeas/HsValueText.h"

namespace
{
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	ファイル選択の画面の絞り込み
	//-----------------------------------------------------------------------------------------------------------------
	constexpr char	DPC_FILTER[]	= "データピックアップ設定(*.dpc)|*.dpc|All Files(*.*)|*.*";

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	CListDropTargetクラスの宣言、ドロップされたファイルを一覧に加える
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CListDropTarget : public wxFileDropTarget
	{
	public:
		// pPanel は、加える先の一覧
		explicit CListDropTarget(CFileListPanel* pPanel) : m_pPanel(pPanel) {}

		// ドロップされたファイルを一覧に加える
		bool OnDropFiles(wxCoord WXUNUSED(x), wxCoord WXUNUSED(y), const wxArrayString& astrFiles) override
		{
			m_pPanel->AddFiles(astrFiles);
			return true;
		}

	private:
		CFileListPanel*	m_pPanel;	// 加える先の一覧
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	NewFormat
	// [機能]	保存形式の選択欄を作る
	// [引数]	pParent	: 親のウィンドウ
	//			nId		: 部品のID
	// [戻値]	作った選択欄。初期値は BLOSC2。親が破棄する
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxChoice* NewFormat(wxWindow* pParent, wxWindowID nId)
	{
		wxArrayString	astr;
		astr.Add("BLOSC2");
		astr.Add(U("無圧縮"));
		astr.Add(U("圧縮(NIFSQ)"));
		wxChoice*	pChoice	= new wxChoice(pParent, nId, wxDefaultPosition, wxDefaultSize, astr);
		pChoice->SetSelection(0);
		return pChoice;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SelectedCompress
	// [機能]	NewFormat の選択欄で選んだ、圧縮の方式を返す
	// [引数]	choice	: 選択欄
	// [戻値]	HS_TMD_COMPRESS_xxx
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int32_t SelectedCompress(const wxChoice& choice)
	{
		switch (choice.GetSelection())
		{
		case 1:		return HS_TMD_COMPRESS_NONE;
		case 2:		return HS_TMD_COMPRESS_NIFSQ8;
		default:	return HS_TMD_COMPRESS_BLOSC2;
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	LabelWidth
	// [機能]	左の見出しの幅を返す
	// [引数]	pParent	: 親のウィンドウ
	// [戻値]	幅(ピクセル)
	// [備考]	見出しの幅をそろえるため、どの見出しも入る幅にする
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int LabelWidth(const wxWindow* pParent)
	{
		int	nWidth	= HsDlu(pParent, 35).x;
		for (const char* psz : { "保存先", "保存形式", "保存範囲" })
		{
			nWidth = HsFitWidth(pParent, psz, nWidth, pParent->FromDIP(4));
		}
		return nWidth;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Row
	// [機能]	左詰めの見出しと部品の1行を作る
	// [引数]	pParent		: 親のウィンドウ
	//			pszLabel	: 見出し(UTF-8)
	//			pControl	: 見出しの右の部品
	//			nProportion	: 部品を横に伸ばす割合。0 は伸ばさない
	// [戻値]	作った行
	// [備考]	旧版の配置。見出しの幅をそろえて、欄の左端を合わせる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxBoxSizer* Row(wxWindow* pParent, const char* pszLabel, wxWindow* pControl, int nProportion = 0)
	{
		wxBoxSizer*	pRow	= new wxBoxSizer(wxHORIZONTAL);
		pRow->Add(new wxStaticText(pParent, wxID_ANY, U(pszLabel), wxDefaultPosition, wxSize(LabelWidth(pParent), -1),
			wxST_NO_AUTORESIZE), 0, wxALIGN_CENTRE_VERTICAL);
		pRow->Add(pControl, nProportion, wxALIGN_CENTRE_VERTICAL);
		return pRow;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FolderRow
	// [機能]	保存先の表示と、フォルダーを選ぶボタンの行を作る
	// [引数]	pDlg		: 親の画面
	//			pText		: 作った保存先の欄を返す
	//			strDir		: 保存先の初期値
	//			nId			: ボタンのID
	//			pszTitle	: フォルダー選択の画面の題名(UTF-8)
	// [戻値]	作った行
	// [備考]	旧版と同じく、手では入力できない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxBoxSizer* FolderRow(wxDialog* pDlg, wxTextCtrl*& pText, const wxString& strDir, wxWindowID nId,
		const char* pszTitle)
	{
		pText = new wxTextCtrl(pDlg, wxID_ANY, strDir, wxDefaultPosition, wxDefaultSize, wxTE_READONLY);
		wxBoxSizer*	pRow	= Row(pDlg, "保存先", pText, 1);
		wxButton*	pButton	= HsNewDluButton(pDlg, nId, "...", 10);
		pRow->Add(pButton, 0, wxALIGN_CENTRE_VERTICAL | wxLEFT, HsDlu(pDlg, 1).x);
		wxTextCtrl*	pDir	= pText;
		pButton->Bind(wxEVT_BUTTON, [pDlg, pDir, pszTitle](wxCommandEvent&)
		{
			const wxString	str	= HsUi().AskFolder(pDlg, U(pszTitle), pDir->GetValue());
			if (!str.empty())
			{
				pDir->ChangeValue(str);
			}
		});
		return pRow;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Buttons
	// [機能]	画面の下段のボタンの行を作る
	// [引数]	pDlg	: 親の画面
	//			pszOk	: 実行のボタンの文字(UTF-8)
	//			pNext	: 実行の右隣に置く部品。nullptr ならなし
	// [戻値]	作った行
	// [備考]	実行が左端、ｷｬﾝｾﾙが右端
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxSizer* Buttons(wxDialog* pDlg, const char* pszOk, wxWindow* pNext = nullptr)
	{
		wxBoxSizer*	pRow	= new wxBoxSizer(wxHORIZONTAL);
		wxButton*	pOk		= HsNewDluButton(pDlg, wxID_OK, pszOk);
		pOk->SetDefault();
		pRow->Add(pOk, 0, wxALIGN_CENTRE_VERTICAL);
		if (pNext)
		{
			pRow->Add(pNext, 0, wxALIGN_CENTRE_VERTICAL | wxLEFT, HsDlu(pDlg, 15).x);
		}
		pRow->AddStretchSpacer();
		pRow->Add(HsNewDluButton(pDlg, wxID_CANCEL, "ｷｬﾝｾﾙ"), 0, wxALIGN_CENTRE_VERTICAL);
		return pRow;
	}

	// データ抽出の表の列数
	constexpr int	PICK_COLS	= 13;
}

//---------------------------------------------------------------------------------------------------------------------
//	ファイルの一覧
//---------------------------------------------------------------------------------------------------------------------

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CFileListPanel::CFileListPanel
// [機能]	ファイルの一覧と、下のボタンを作る
// [引数]	pParent	: 親のウィンドウ
//			strDir	: 追加の画面の最初のフォルダー
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CFileListPanel::CFileListPanel(wxWindow* pParent, const wxString& strDir)
	: wxPanel(pParent, wxID_ANY)
	, m_strDir(strDir)
{
	// 一覧。ドロップを受け付ける===================================================================
	m_pList = new wxListBox(this, ID_LIST, wxDefaultPosition, wxDefaultSize, 0, nullptr, wxLB_EXTENDED | wxLB_HSCROLL);
	m_pList->SetMinSize(HsDlu(this, 344, 137));
	m_pList->SetDropTarget(new CListDropTarget(this));		// 破棄はwxが行う
	m_pList->SetToolTip("Selected Files");

	// 下のボタン===================================================================================
	// 旧版は、一覧の下に同じ幅で並ぶ
	wxBoxSizer*	pButtons	= new wxBoxSizer(wxHORIZONTAL);
	const struct
	{
		int				nId;
		const char*		pszLabel;
		const char*		pszTip;
	}	aButton[]	= { { ID_UP, "上", "Move to Up" }, { ID_DOWN, "下", "move to Down" },
		{ ID_SORT, "ソート", "Sort Files" }, { ID_ADD, "追加", "Add Files" }, { ID_DEL, "削除", "Del Files" } };
	for (const auto& button : aButton)
	{
		wxButton*	pButton	= HsNewDluButton(this, button.nId, button.pszLabel);
		pButton->SetToolTip(button.pszTip);
		pButtons->Add(pButton, 1);
	}
	wxBoxSizer*	pTop	= new wxBoxSizer(wxVERTICAL);
	pTop->Add(m_pList, 1, wxEXPAND);
	pTop->Add(pButtons, 0, wxEXPAND);
	SetSizer(pTop);

	// ボタンのイベントの登録=======================================================================
	Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { OnAdd(); }, ID_ADD);
	Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { OnDelete(); }, ID_DEL);
	Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { OnSort(); }, ID_SORT);
	Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { Move(-1); }, ID_UP);
	Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { Move(1); }, ID_DOWN);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CFileListPanel::AddFiles
// [機能]	ファイルを一覧の末尾に加える
// [引数]	astrFiles	: 加えるファイル
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CFileListPanel::AddFiles(const wxArrayString& astrFiles)
{
	for (const wxString& str : astrFiles)
	{
		m_pList->Append(str);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CFileListPanel::GetFiles
// [機能]	一覧のファイルを返す
// [引数]	なし
// [戻値]	一覧の順のファイル
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxArrayString CFileListPanel::GetFiles() const
{
	return m_pList->GetStrings();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CFileListPanel::OnAdd
// [機能]	ファイルを選ぶ画面を出して、一覧に加える
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CFileListPanel::OnAdd()
{
	wxArrayString	astr;
	if (HsUi().AskFiles(this, U("変換ファイルを選択"), HsDataFileFilter(), m_strDir, astr))
	{
		AddFiles(astr);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CFileListPanel::OnDelete
// [機能]	選択している行を一覧から消す
// [引数]	なし
// [戻値]	なし
// [備考]	番号がずれないように、後ろから消す
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CFileListPanel::OnDelete()
{
	for (unsigned i = m_pList->GetCount(); i > 0; --i)
	{
		if (m_pList->IsSelected(static_cast<int>(i - 1)))
		{
			m_pList->Delete(i - 1);
		}
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CFileListPanel::OnSort
// [機能]	一覧を並べ替える
// [引数]	なし
// [戻値]	なし
// [備考]	押すたびに昇順と降順が入れ替わる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CFileListPanel::OnSort()
{
	wxArrayString	astr	= m_pList->GetStrings();
	astr.Sort(m_bReverse);
	m_bReverse = !m_bReverse;
	m_pList->Set(astr);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CFileListPanel::Move
// [機能]	選択している行を、1つ上か下へ動かす
// [引数]	nDir	: -1:上へ、1:下へ
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CFileListPanel::Move(int nDir)
{
	const int	nCount	= static_cast<int>(m_pList->GetCount());
	// 動かす方向の端から順に入れ替える。端に寄っている選択は動かさない
	for (int n = 0; n < nCount; ++n)
	{
		const int	i	= nDir < 0 ? n : nCount - 1 - n;
		const int	j	= i + nDir;
		if (j < 0 || j >= nCount || !m_pList->IsSelected(i) || m_pList->IsSelected(j))
		{
			continue;
		}
		const wxString	str	= m_pList->GetString(static_cast<unsigned>(i));
		m_pList->SetString(static_cast<unsigned>(i), m_pList->GetString(static_cast<unsigned>(j)));
		m_pList->SetString(static_cast<unsigned>(j), str);
		m_pList->Deselect(i);
		m_pList->SetSelection(j);
	}
}

//---------------------------------------------------------------------------------------------------------------------
//	一括変換
//---------------------------------------------------------------------------------------------------------------------

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CConvertDlg::CConvertDlg
// [機能]	一括変換の「変換ファイル選択」の画面を作る。最大化して開く
// [引数]	pParent	: 親のウィンドウ
//			strDir	: ファイル追加の最初のフォルダー
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CConvertDlg::CConvertDlg(wxWindow* pParent, const wxString& strDir)
	: wxDialog(pParent, wxID_ANY, U("変換ファイル選択"), wxDefaultPosition, wxDefaultSize,
		wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX)
{
	HsInitDialog(*this);
	m_pFiles	= new CFileListPanel(this, strDir);
	m_pFormat	= NewFormat(this, ID_FORMAT);
	wxBoxSizer*	pBody	= new wxBoxSizer(wxVERTICAL);
	pBody->Add(m_pFiles, 1, wxEXPAND);
	pBody->Add(Row(this, "保存形式", m_pFormat, 1), 0, wxEXPAND | wxTOP, FromDIP(10));
	HsFinishDialog(*this, pBody, Buttons(this, "変換実行"));
	Maximize();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CConvertDlg::GetCompressType
// [機能]	選んだ圧縮の方式を返す
// [引数]	なし
// [戻値]	HS_TMD_COMPRESS_xxx
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int32_t CConvertDlg::GetCompressType() const
{
	return SelectedCompress(*m_pFormat);
}

//---------------------------------------------------------------------------------------------------------------------
//	一括データ部分抽出
//---------------------------------------------------------------------------------------------------------------------

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CCutDlg::CCutDlg
// [機能]	「データ部分抽出ファイル選択」の画面を作る
// [引数]	pParent		: 親のウィンドウ
//			strDir		: ファイル追加の最初のフォルダー
//			strSaveDir	: 保存先の初期値
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CCutDlg::CCutDlg(wxWindow* pParent, const wxString& strDir, const wxString& strSaveDir)
	: wxDialog(pParent, wxID_ANY, U("データ部分抽出ファイル選択"), wxDefaultPosition, wxDefaultSize,
		wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX)
{
	HsInitDialog(*this);
	// 保存範囲の欄。開始位置と終了位置の見出しは、欄の上===========================================
	wxFlexGridSizer*	pRange	= new wxFlexGridSizer(5, FromDIP(2), 0);
	const auto	Head	= [this](const char* psz)
	{
		return new wxStaticText(this, wxID_ANY, U(psz), wxDefaultPosition, wxSize(HsFitWidth(this, psz, HsDlu(this, 39).x, FromDIP(4)), -1),
			wxALIGN_CENTRE_HORIZONTAL | wxST_NO_AUTORESIZE);
	};
	pRange->AddSpacer(0);
	pRange->Add(Head("開始位置"));
	pRange->AddSpacer(0);
	pRange->Add(Head("終了位置"));
	pRange->AddSpacer(0);
	pRange->Add(new wxStaticText(this, wxID_ANY, U("保存範囲"), wxDefaultPosition, wxSize(LabelWidth(this), -1),
		wxST_NO_AUTORESIZE), 0, wxALIGN_CENTRE_VERTICAL);
	// 範囲の初期値は 0 から 3600
	m_pFrom	= new CHsNumberText(this, ID_FROM, 0, HsDlu(this, 39));
	m_pTo	= new CHsNumberText(this, ID_TO, 0, HsDlu(this, 39));
	m_pFrom->SetRange(0, static_cast<double>(UINT32_MAX));
	m_pTo->SetRange(0, static_cast<double>(UINT32_MAX));
	m_pFrom->SetNumber(0);
	m_pTo->SetNumber(3600);
	pRange->Add(m_pFrom);
	pRange->Add(new wxStaticText(this, wxID_ANY, U("～"), wxDefaultPosition, HsDlu(this, 12),
		wxALIGN_CENTRE_HORIZONTAL | wxST_NO_AUTORESIZE), 0, wxALIGN_CENTRE_VERTICAL);
	pRange->Add(m_pTo);
	pRange->Add(new wxStaticText(this, wxID_ANY, U("設定はデータ個数")), 0, wxALIGN_CENTRE_VERTICAL | wxLEFT,
		HsDlu(this, 6).x);

	// 保存先、保存形式、ファイルの一覧=============================================================
	wxBoxSizer*	pBody	= new wxBoxSizer(wxVERTICAL);
	pBody->Add(pRange);
	pBody->Add(FolderRow(this, m_pDir, strSaveDir, ID_FOLDER, "部分抽出ファイル保存先を選択"), 0, wxEXPAND | wxTOP,
		FromDIP(4));
	m_pFormat	= NewFormat(this, ID_FORMAT);
	m_pFormat->SetInitialSize(HsDlu(this, 127));
	pBody->Add(Row(this, "保存形式", m_pFormat), 0, wxTOP, FromDIP(4));
	m_pFiles	= new CFileListPanel(this, strDir);
	pBody->Add(m_pFiles, 1, wxEXPAND | wxTOP, FromDIP(4));
	HsFinishDialog(*this, pBody, Buttons(this, "変換実行"));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CCutDlg::GetFrom
// [機能]	保存範囲の開始位置を返す
// [引数]	なし
// [戻値]	開始位置(データの個数)
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int64_t CCutDlg::GetFrom() const		{ return static_cast<int64_t>(m_pFrom->GetNumber());	}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CCutDlg::GetTo
// [機能]	保存範囲の終了位置を返す
// [引数]	なし
// [戻値]	終了位置(データの個数)
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int64_t CCutDlg::GetTo() const			{ return static_cast<int64_t>(m_pTo->GetNumber());		}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CCutDlg::GetSaveDir
// [機能]	保存先のフォルダーを返す
// [引数]	なし
// [戻値]	保存先の欄の内容
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxString CCutDlg::GetSaveDir() const	{ return m_pDir->GetValue();							}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CCutDlg::GetCompressType
// [機能]	選んだ圧縮の方式を返す
// [引数]	なし
// [戻値]	HS_TMD_COMPRESS_xxx
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int32_t CCutDlg::GetCompressType() const	{ return SelectedCompress(*m_pFormat);	}

//---------------------------------------------------------------------------------------------------------------------
//	一括データ抽出
//---------------------------------------------------------------------------------------------------------------------

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CPickupDlg::CPickupDlg
// [機能]	一括データ抽出の「データ抽出ファイル選択」の画面を作る
// [引数]	pParent		: 親のウィンドウ
//			data		: 開いている文書のデータ。チャンネルがなければ追加と挿入はできない
//			aCh			: 抽出するチャンネルの定義の初期値
//			strDir		: ファイル追加の最初のフォルダー
//			strSaveDir	: 保存先の初期値
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CPickupDlg::CPickupDlg(wxWindow* pParent, const CHsDataMF& data, const CHsScaleDataArray& aCh, const wxString& strDir,
	const wxString& strSaveDir)
	: wxDialog(pParent, wxID_ANY, U("データ抽出ファイル選択"), wxDefaultPosition, wxDefaultSize,
		wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX)
	, m_data(data)
	, m_aCh(aCh)
{
	HsInitDialog(*this);
	// ファイルの一覧と保存先=======================================================================
	m_pFiles	= new CFileListPanel(this, strDir);
	wxBoxSizer*	pBody	= new wxBoxSizer(wxVERTICAL);
	pBody->Add(m_pFiles, 0, wxEXPAND);
	pBody->Add(FolderRow(this, m_pDir, strSaveDir, ID_FOLDER, "抽出ファイル保存先を選択"), 0, wxEXPAND | wxTOP,
		FromDIP(8));
	// 抽出するチャンネルの表=======================================================================
	m_pGrid		= new CHsDlgGrid(this, ID_GRID);
	m_pGrid->Make(0, PICK_COLS);
	m_pGrid->SetSelectionMode(wxGrid::wxGridSelectRows);
	m_pGrid->EnableEditing(false);
	m_pGrid->HideRowLabels();
	const char* const	apszHeader[PICK_COLS]	=
	{
		"Ch", "データ名称", "データタグ", "単位", "型", "元データ\n0%点", "元データ\n100％点", "変換\nデータ\n0%点",
		"変換\nデータ\n100%点", "スロープ", "オフ\nセット", "小数点", "遅れ時間",
	};
	for (int i = 0; i < PICK_COLS; ++i)
	{
		m_pGrid->SetColLabelValue(i, U(apszHeader[i]));
	}
	m_pGrid->SetColLabelSize(m_pGrid->GetCharHeight() * 3 + FromDIP(10));
	m_pGrid->SetMinSize(HsDlu(this, 344, 120));
	m_pGrid->SetFixedColumn(0);

	// 保存形式と、表を操作するボタン===============================================================
	m_pFormat	= NewFormat(this, ID_FORMAT);
	m_pFormat->SetInitialSize(HsDlu(this, 127));
	wxBoxSizer*	pEdit	= Row(this, "保存形式", m_pFormat);
	pEdit->AddStretchSpacer();
	const struct
	{
		int				nId;
		const char*		pszLabel;
	}	aButton[]	= { { ID_ADD, "追加" }, { ID_INSERT, "挿入" }, { ID_DEL, "削除" }, { ID_LOAD, "設定読込" },
		{ ID_SAVE, "設定保存" } };
	for (const auto& button : aButton)
	{
		pEdit->Add(HsNewDluButton(this, button.nId, button.pszLabel, 33), 0, wxALIGN_CENTRE_VERTICAL | wxLEFT,
			HsDlu(this, 3).x);
	}
	FindWindow(ID_ADD)->Enable(data.GetChannels() > 0);
	FindWindow(ID_INSERT)->Enable(data.GetChannels() > 0);

	// 配置と内容の表示=============================================================================
	pBody->Add(m_pGrid, 1, wxEXPAND | wxTOP, FromDIP(2));
	pBody->Add(pEdit, 0, wxEXPAND | wxTOP, FromDIP(8));
	ShowChannels();
	HsFinishDialog(*this, pBody, Buttons(this, "変換実行"));

	// ボタンのイベントの登録=======================================================================
	Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { OnAdd(false); }, ID_ADD);
	Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { OnAdd(true); }, ID_INSERT);
	Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { OnDelete(); }, ID_DEL);
	Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { OnLoad(); }, ID_LOAD);
	Bind(wxEVT_BUTTON, [this](wxCommandEvent&) { OnSave(); }, ID_SAVE);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CPickupDlg::GetSaveDir
// [機能]	保存先のフォルダーを返す
// [引数]	なし
// [戻値]	保存先の欄の内容
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxString CPickupDlg::GetSaveDir() const		{ return m_pDir->GetValue();				}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CPickupDlg::GetCompressType
// [機能]	選んだ圧縮の方式を返す
// [引数]	なし
// [戻値]	HS_TMD_COMPRESS_xxx
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int32_t CPickupDlg::GetCompressType() const	{ return SelectedCompress(*m_pFormat);	}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CPickupDlg::SelectedRow
// [機能]	選択している最後の行を返す
// [引数]	なし
// [戻値]	行(0から)。なければ -1
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CPickupDlg::SelectedRow() const
{
	int	nRow	= -1;
	for (const wxGridBlockCoords& block : m_pGrid->GetSelectedRowBlocks())
	{
		nRow = std::max(nRow, block.GetBottomRow());
	}
	return nRow < static_cast<int>(m_aCh.GetSize()) ? nRow : -1;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CPickupDlg::OnAdd
// [機能]	データを選んで、抽出するチャンネルに加える
// [引数]	bInsert	: true:選択の最後の行の前に入れる、false:末尾に加える
// [戻値]	なし
// [備考]	同じタグがあれば何もしない(大文字と小文字は区別しない)
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CPickupDlg::OnAdd(bool bInsert)
{
	// 追加するチャンネルを選ぶ=====================================================================
	const int	nRow	= SelectedRow();
	if (m_data.GetChannels() <= 0 || (bInsert && nRow < 0))
	{
		return;
	}
	CSelectTagDlg	dlg(this, m_data, 0);
	if (HsUi().ShowModal(dlg) != wxID_OK || dlg.GetChannel() < 0 || dlg.GetChannel() >= m_data.GetChannels())
	{
		return;
	}
	// 同じタグがないか調べて加える=================================================================
	const CHsScaleData&	channel	= m_data.GetChannel(dlg.GetChannel());
	const wxString		strTag	= ToWx(channel.GetTagName());
	for (int64_t i = 0; i < m_aCh.GetSize(); ++i)
	{
		if (ToWx(m_aCh[i].GetTagName()).CmpNoCase(strTag) == 0)
		{
			return;
		}
	}
	if (bInsert)
	{
		m_aCh.InsertAt(nRow, channel);
	}
	else
	{
		m_aCh.Add(channel);
	}
	ShowChannels();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CPickupDlg::OnDelete
// [機能]	選択している行のチャンネルを消す
// [引数]	なし
// [戻値]	なし
// [備考]	旧版は、選択の最後の行だけを消す
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CPickupDlg::OnDelete()
{
	const int	nRow	= SelectedRow();
	if (nRow >= 0)
	{
		m_aCh.RemoveAt(nRow);
		ShowChannels();
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CPickupDlg::OnLoad
// [機能]	抽出の定義ファイル(.dpc)を読んで表示する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CPickupDlg::OnLoad()
{
	const wxString	strPath	= HsAskFile(this, "データピックアップ設定読み込み", DPC_FILTER, m_pDir->GetValue(), false, "dpc");
	// 旧版は、読めないファイルや種類の違うファイルは何も表示しない
	if (!strPath.empty() && HsLoadDpc(strPath.utf8_str(), m_aCh))
	{
		ShowChannels();
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CPickupDlg::OnSave
// [機能]	抽出の定義ファイル(.dpc)に書く
// [引数]	なし
// [戻値]	なし
// [備考]	書けないときと、Shift-JIS で表せない文字があったときは知らせる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CPickupDlg::OnSave()
{
	const wxString	strPath	= HsAskFile(this, "データピックアップ設定保存", DPC_FILTER, m_pDir->GetValue(), true, "dpc");
	if (strPath.empty())
	{
		return;
	}
	bool	bLossy	= false;
	if (!HsSaveDpc(strPath.utf8_str(), m_aCh, &bLossy))
	{
		HsUi().Message(this, U("保存できません。") + "\n" + strPath, wxICON_EXCLAMATION);
	}
	else if (bLossy)
	{
		HsUi().Message(this, U("Shift_JISで表せない文字は '?' にして保存しました。") + "\n" + strPath, wxICON_INFORMATION);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CPickupDlg::ShowChannels
// [機能]	m_aCh の内容で表を作り直す
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CPickupDlg::ShowChannels()
{
	const int	nRows	= static_cast<int>(m_aCh.GetSize());
	// 行を作り直す=================================================================================
	m_pGrid->BeginBatch();
	m_pGrid->ClearSelection();
	if (m_pGrid->GetNumberRows() > 0)
	{
		m_pGrid->DeleteRows(0, m_pGrid->GetNumberRows());
	}
	if (nRows > 0)
	{
		m_pGrid->AppendRows(nRows);
	}
	// 1行ずつ表示する==============================================================================
	for (int y = 0; y < nRows; ++y)
	{
		const CHsScaleData&	ch		= m_aCh[y];
		const auto			Number	= [](double d) { return wxString::Format("%g", d); };
		const wxString		astr[PICK_COLS]	=
		{
			wxString::Format("%d", y + 1), ToWx(ch.GetDataName()), ToWx(ch.GetTagName()), ToWx(ch.GetUnit()),
			HsTmdTypeName(ch.GetDataType()), Number(ch.GetMin()), Number(ch.GetMax()),
			ToWx(HsFormatByDigit(ch.GetDigit(), ch.GetZero())), ToWx(HsFormatByDigit(ch.GetDigit(), ch.GetFull())),
			Number(ch.GetSlope()), Number(ch.GetOffset()), wxString::Format("%d", ch.GetDigit()), Number(ch.GetDelay()),
		};
		// 名称、タグ、単位、型の列は左詰め、他は右詰め
		for (int x = 0; x < PICK_COLS; ++x)
		{
			m_pGrid->SetCellValue(y, x, astr[x]);
			m_pGrid->SetCellAlignment(y, x, x >= 1 && x <= 4 ? wxALIGN_LEFT : wxALIGN_RIGHT, wxALIGN_CENTRE);
		}
	}
	m_pGrid->AutoSizeColumns(false);
	m_pGrid->EndBatch();
}

//---------------------------------------------------------------------------------------------------------------------
//	一括ファイルの追加
//---------------------------------------------------------------------------------------------------------------------

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CAppendFilesDlg::CAppendFilesDlg
// [機能]	一括ファイルの追加の「複数ファイルの追加」の画面を作る。最大化して開く
// [引数]	pParent	: 親のウィンドウ
//			strDir	: ファイル追加の最初のフォルダー
//			bByTime	: true:時刻を合わせる追加の画面
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CAppendFilesDlg::CAppendFilesDlg(wxWindow* pParent, const wxString& strDir, bool bByTime)
	: wxDialog(pParent, wxID_ANY, U(bByTime ? "時刻を合わせて一括追加" : "複数ファイルの追加"), wxDefaultPosition, wxDefaultSize,
		wxDEFAULT_DIALOG_STYLE | wxRESIZE_BORDER | wxMAXIMIZE_BOX)
{
	HsInitDialog(*this);
	m_pFiles	= new CFileListPanel(this, strDir);
	wxBoxSizer*	pBody	= new wxBoxSizer(wxVERTICAL);
	pBody->Add(m_pFiles, 1, wxEXPAND);
	if (!bByTime)
	{
		m_pGap	= new wxCheckBox(this, ID_GAP, U("欠測補間あり"));
		m_pGap->SetValue(true);
	}
	HsFinishDialog(*this, pBody, Buttons(this, "OK", m_pGap));
	Maximize();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CAppendFilesDlg::IsFillGap
// [機能]	欠測補間をするかを返す
// [引数]	なし
// [戻値]	true:欠測補間あり
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CAppendFilesDlg::IsFillGap() const		{ return m_pGap->GetValue();	}
