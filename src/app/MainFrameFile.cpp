//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	MainFrameFile.cpp
//	目的		:	メインウィンドウのファイルを開く処理、履歴から開く処理、設定ファイルの読込
//	作成		:	2026/12/25	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "MainFrame.h"

#include <wx/dnd.h>
#include <wx/filedlg.h>
#include <wx/filename.h>
#include <wx/log.h>
#include <wx/stdpaths.h>
#include <wx/utils.h>

#include "DataFileText.h"
#include "Progress.h"
#include "StatusBar.h"
#include "UiHost.h"
#include "WxText.h"
#include "platform/HsPlatform.h"
#include "platform/HsPlatformApp.h"

namespace
{
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	CTmdDropTargetクラス、ウィンドウへのファイルのドロップを受け付ける
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CTmdDropTarget : public wxFileDropTarget
	{
	public:
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CTmdDropTarget::CTmdDropTarget
		// [機能]	ドロップを渡すウィンドウを覚える
		// [引数]	pFrame	: メインウィンドウ
		// [戻値]	なし
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		explicit CTmdDropTarget(CMainFrame* pFrame) : m_pFrame(pFrame) {}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CTmdDropTarget::OnDropFiles
		// [機能]	ドロップされたファイルのうち、先頭の1つを開くように予約する
		// [引数]	astrFiles	: ドロップされたファイルのパス
		// [戻値]	true:受け付けた、false:ファイルがない
		// [備考]	位置の引数は使わない
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		bool OnDropFiles(wxCoord WXUNUSED(x), wxCoord WXUNUSED(y), const wxArrayString& astrFiles) override
		{
			if (astrFiles.empty())
			{
				return false;
			}
			// ドロップの処理中にはダイアログを出さない
			const wxString	strPath	= astrFiles[0];
			CMainFrame*		pFrame	= m_pFrame;
			pFrame->CallAfter([pFrame, strPath] { pFrame->OpenDropped(strPath); });
			return true;
		}

	private:
		CMainFrame*	m_pFrame;
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	CCopyForLoadクラス、「開こうとしたファイルを読めない」ときに読む、一時フォルダーへの複写。破棄で消す
	// [備考]	旧版と同じくEXEのフォルダーの下に作る(書けなければOSの一時フォルダー)。元と同じ名前のファイルは置き換えない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CCopyForLoad
	{
	public:
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CCopyForLoad::~CCopyForLoad
		// [機能]	複写したファイルとフォルダーを消す
		// [引数]	なし
		// [戻値]	なし
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		~CCopyForLoad()
		{
			if (!m_strPath.empty())
			{
				const wxLogNull	noLog;
				wxFileName(m_strPath).SetPermissions(wxS_DEFAULT);		// 読み取り専用の属性も複写される
				wxRemoveFile(m_strPath);
				wxRmdir(m_strDir);
			}
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CCopyForLoad::Copy
		// [機能]	ファイルを一時フォルダーに複写する。フォルダーの候補を順に試す
		// [引数]	strSource	: 複写元のパス
		// [戻値]	true:成功、false:どの候補にも複写できない
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		bool Copy(const wxString& strSource)
		{
			const wxLogNull		noLog;		// 失敗は呼び出し元が知らせる
			const wxString		astrBase[]	=
			{
				wxFileName(wxStandardPaths::Get().GetExecutablePath()).GetPath(), wxFileName::GetTempDir(),
			};
			// 候補のフォルダーに順に複写する-------------------------------------------------------
			for (const wxString& strBase : astrBase)
			{
				m_strDir = strBase + wxFileName::GetPathSeparator() + wxString::Format("MuFTDR2_copy%lu", wxGetProcessId());
				if (!wxMkdir(m_strDir) && !wxDirExists(m_strDir))
				{
					continue;
				}
				const wxString	strPath	= m_strDir + wxFileName::GetPathSeparator() + wxFileName(strSource).GetFullName();
				if (wxCopyFile(strSource, strPath, true))
				{
					m_strPath = strPath;
					return true;
				}
				wxRmdir(m_strDir);
			}
			return false;
		}

		const wxString&	GetPath() const		{ return m_strPath;	}

	private:
		wxString	m_strDir;	// 複写先のフォルダー
		wxString	m_strPath;	// 複写したファイル。していなければ空
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CanRead
	// [機能]	ファイルを読み込み用に開けるか調べる
	// [引数]	strPath	: ファイルのパス
	// [戻値]	true:開ける、false:開けない
	// [備考]	ほかのアプリが書いている間などは開けない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool CanRead(const wxString& strPath)
	{
		FILE*	fp	= HsPlatformOpenFile(strPath.utf8_str(), "rb");
		if (fp)
		{
			fclose(fp);
		}
		return fp != nullptr;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::AcceptDrop
// [機能]	ウィンドウへのファイルのドロップを受け付けるようにする
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::AcceptDrop()
{
	SetDropTarget(new CTmdDropTarget(this));	// 破棄はwxが行う
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::IsOpenedFile
// [機能]	開いているファイルか調べる
// [引数]	strPath	: ファイルのパス
// [戻値]	true:今のデータのファイル、false:それ以外
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CMainFrame::IsOpenedFile(const wxString& strPath) const
{
	const wxString	strOpened	= wxString::FromUTF8(m_doc.GetPath().GetData());
	return m_doc.HasData() && !strOpened.empty() && wxFileName(strPath).SameAs(wxFileName(strOpened));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OpenFile
// [機能]	変更を確かめて、ファイルを開く
// [引数]	strPath	: ファイルのパス
// [戻値]	true:開いた(開いているファイルなら何もせず true)、false:開けない、取り消した、処理の途中
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CMainFrame::OpenFile(const wxString& strPath)
{
	if (IsLocked() || HsIsCopying())	// 進捗表示がイベントを処理する間の再入を防ぐ
	{
		return false;
	}
	if (IsOpenedFile(strPath))		// 旧版は、読み直さず今の内容のまま
	{
		return true;
	}
	return ConfirmSaveChanges() && LoadDataFile(strPath);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OpenFiles
// [機能]	順に全部開く(最後のものが残る)
// [引数]	astrPath	: ファイルのパス
// [戻値]	開けた最後のファイル。なければ空
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxString CMainFrame::OpenFiles(const wxArrayString& astrPath)
{
	wxString	strLast;
	for (const wxString& strPath : astrPath)
	{
		if (OpenFile(strPath))
		{
			strLast = strPath;
		}
	}
	return strLast;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OpenFromOtherInstance
// [機能]	2つ目の起動から渡されたファイルを開く。前面にも出る
// [引数]	strPath	: ファイルのパス。空なら、前面に出るだけ
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::OpenFromOtherInstance(const wxString& strPath)
{
	HsPlatformBringToFront(*this);
	// 設定の画面などを開いている間は、下でデータを入れ替えない
	if (HsPlatformIsBlocked(*this) || strPath.empty() || !wxFileName::FileExists(strPath))
	{
		return;
	}
	// 設定で指定があれば、開いているファイルは読み直す
	if (m_settings.m_bForceReload && IsOpenedFile(strPath))
	{
		if (!IsLocked() && !HsIsCopying() && ConfirmSaveChanges())
		{
			LoadDataFile(strPath);
		}
		return;
	}
	OpenFile(strPath);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OpenDropped
// [機能]	ドロップされたファイルを開く。前面にも出る
// [引数]	strPath	: ファイルのパス
// [戻値]	なし
// [備考]	Windowsは、設定の画面などを開いていて無効な窓にも、ドロップを届ける
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::OpenDropped(const wxString& strPath)
{
	HsPlatformBringToFront(*this);
	// 設定の画面などを開いている間は、下でデータを入れ替えない
	if (!HsPlatformIsBlocked(*this))
	{
		OpenFromUi(strPath);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::Reopen
// [機能]	「再度開く」のイベント
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::Reopen()
{
	// 再読込では、詳細グラフの設定と開始位置を変えない
	if (!m_doc.GetPath().IsEmpty() && !IsLocked() && !HsIsCopying() && ConfirmSaveChanges())
	{
		LoadDataFile(wxString::FromUTF8(m_doc.GetPath().GetData()), true);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OnOpen
// [機能]	「開く」のイベント。複数選んで開ける
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::OnOpen()
{
	wxFileDialog	dlg(this, U("データファイルを開く"), m_settings.DefaultDir(wxString()), wxString(),
		HsDataFileFilter(), wxFD_OPEN | wxFD_FILE_MUST_EXIST | wxFD_MULTIPLE);
	// 前回の形式を選ぶ-----------------------------------------------------------------------------
	// 種類の番号は1から。旧版は形式の並びが違う
	if (m_settings.m_nLoadFilter > 0 && m_settings.m_nLoadFilter <= HsGetImportFormatCount() + 3)
	{
		dlg.SetFilterIndex(m_settings.m_nLoadFilter - 1);
	}
	if (HsUi().ShowModal(dlg) != wxID_OK)
	{
		return;
	}
	// 開いて、形式とフォルダーを覚える-------------------------------------------------------------
	wxArrayString	astrPath;
	dlg.GetPaths(astrPath);
	const wxString	strLast	= astrPath.size() != 1 ? OpenFiles(astrPath)
		: OpenFromUi(astrPath[0]) ? astrPath[0] : wxString();
	if (!strLast.empty())
	{
		m_settings.m_nLoadFilter	= dlg.GetFilterIndex() + 1;
		m_settings.m_strLastLoad	= wxFileName(strLast).GetPath();
		m_settings.Save();
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::LoadDataFile
// [機能]	データを読み込み、画面、履歴、詳細グラフの設定を更新する
// [引数]	strPath	: ファイルのパス
//			bReload	: true:再読込(詳細グラフの設定と開始位置を変えない)
// [戻値]	true:成功、false:失敗か中止(理由は表示する)
// [備考]	変更の確認は呼び出し元で済ませる。前のデータは読込の前に消す
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CMainFrame::LoadDataFile(const wxString& strPath, bool bReload)
{
	// 読込の準備===================================================================================
	wxFileName	name(strPath);
	name.MakeAbsolute();
	const wxString	strFull	= name.GetFullPath();

	// 開き直しのときは、情報と結果のタブを変えない(旧版と同じ)
	const bool	bSameFile	= strFull == wxString::FromUTF8(m_doc.GetPath().GetData());
	const int	nInfoPage	= m_pInfo->GetPage();
	const int	nResultPage	= m_pResult->GetPage();
	const bool	bExists		= wxFileName::FileExists(strFull);
	const bool	bColumns	= GetView() == VIEW_GRAPH_COLUMNS;		// 横分割は、開いた後も続ける
	// 読込=========================================================================================
	const EHsImportResult	eResult	= ReadDataFile(strFull, bExists);

	// 失敗の通知===================================================================================
	if (eResult != EHsImportResult::Ok)		// 旧版は、中止も読込の失敗として知らせる
	{
		// 旧版の文面に、理由を添える
		const wxString	str	= !bExists ? U("開こうとしたファイルが存在しません") + "\n" + strFull
			: eResult == EHsImportResult::OpenError ? U("ファイルが開けません") + "\n" + strFull
			: wxString::Format(U("%s\nの読み込みに失敗しました"), strFull) + "\n" + HsLoadErrorText(eResult);
		if (!m_bOfferTextCfg || eResult != EHsImportResult::Unsupported || !CanMakeTextCfg(strFull))
		{
			HsUi().Message(this, str, wxICON_EXCLAMATION);
		}
		else if (HsUi().Confirm(this, str + U("\n\nこのファイルの読込設定を作りますか？")))
		{
			m_strTextCfg = strFull;		// 読込みの後で開く
		}
		return false;
	}
	// 画面と履歴の更新=============================================================================
	// ほかのファイルを開いたら1枚目に戻る。結果は OnDocChanged が戻す
	m_pInfo->SelectPage(bSameFile ? nInfoPage : INFO_FILE);
	if (bSameFile)
	{
		m_pResult->SelectPage(nResultPage);
	}
	const CHsDataMF&	data	= m_doc.GetData();
	SetTitle(name.GetFullName() + " - MuFTDR2");
	const CHsString&	strFormat	= m_doc.GetFormatName();
	SetStatusText(strFormat.IsEmpty() ? strFull : "[" + U(strFormat.GetData()) + "] " + strFull,
		STATUS_MESSAGE);
	ShowDataSize();
	m_settings.m_strLastLoad = name.GetPath();
	AddHistory(HISTORY_DATA, strFull);
	// 計算式でフィルターの結果を使えるように、フィルターを先にかける
	if (m_doc.Anal().bFilterLoad)
	{
		RunFilterList();
	}
	// 旧版は、読込の直後に再計算する
	// 再計算と詳細グラフ---------------------------------------------------------------------------
	if (m_doc.Anal().bRecalcLoad)
	{
		RunFormula();
	}
	if (!bReload)
	{
		ReloadExtGraphs();
	}
	if (bColumns)
	{
		SwitchView(HsHasStationPosition(m_doc.GetData()) ? VIEW_GRAPH_COLUMNS : VIEW_GRAPH);
		if (GetView() == VIEW_INFO)		// 横分割にできなかった
		{
			SwitchView(VIEW_GRAPH);
		}
	}
	// 途中で切れているデータの通知-----------------------------------------------------------------
	if (data.IsTruncated())
	{
		// TMD のほかは、途中の空行で読むのをやめた区切りテキスト
		HsUi().Message(this, wxString::Format(strFormat.IsEmpty()
			? U("途中で切れているため、読めた %lld ステップだけを表示します。")
			: U("途中に空の行があり、その後ろのデータは読んでいません。読めた %lld ステップだけを表示します。"),
			static_cast<long long>(data.GetAbsSteps())), wxICON_INFORMATION);
	}
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::ReadDataFile
// [機能]	前のデータを消して、データを読み込む
// [引数]	strFull	: ファイルの絶対パス
//			bExists	: true:ファイルがある
// [戻値]	読込の結果
// [備考]	終わるまで、処理中の印を立てる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsImportResult CMainFrame::ReadDataFile(const wxString& strFull, bool bExists)
{
	CBusyFlag	busy(m_bBusy);
	// 旧版(OnOpenDocument)は、先に前のデータを消して情報の画面にする。失敗や中止でも戻らない
	m_doc.Clear();
	SetTitle(U(UNTITLED));
	SetStatusText(U(IDLE_TEXT), STATUS_MESSAGE);
	SetStatusText(wxString(), STATUS_DATA_SIZE);
	SwitchView(VIEW_INFO);
	// 読込=========================================================================================
	// cfgは、データと同じフォルダーになければEXEのフォルダーから探す
	const wxString	strCfgDir	= wxFileName(wxStandardPaths::Get().GetExecutablePath()).GetPath();
	wxBusyCursor	cursor;
	CCopyForLoad	copy;
	// 「コピーしてから開く」と、ほかのアプリが使用中で開けないときは、複写を読む
	if (bExists && (m_bForceCopy || !CanRead(strFull)))
	{
		SetStatusText(m_bForceCopy ? U("ファイルを開く前に、複写中です。")
			: U("ファイルがロックされています。複写中です。"), STATUS_MESSAGE);
		m_pStatus->Update();
		const bool	bCopied	= copy.Copy(strFull);
		SetStatusText(U(IDLE_TEXT), STATUS_MESSAGE);
		if (!bCopied)
		{
			return EHsImportResult::OpenError;
		}
	}
	CProgressBox	progress(this, U("データファイルを開く"), U("ファイル読み込み中"), &CUiHost::OnLoadProgress);
	const wxScopedCharBuffer	read	= copy.GetPath().utf8_str();
	return m_doc.Load(strFull.utf8_str(), &progress, strCfgDir.utf8_str(),
		copy.GetPath().empty() ? nullptr : read.data());
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OpenHistory
// [機能]	履歴の項目を選んだ処理。種類に応じてファイルを読み込む
// [引数]	eKind	: 履歴の種類
//			nIndex	: 履歴の中の番号(0から)。範囲外なら何もしない
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::OpenHistory(EHsHistory eKind, size_t nIndex)
{
	if (nIndex >= m_settings.GetHistory(eKind).size())
	{
		return;
	}
	// ファイルがなければ、履歴から消す-------------------------------------------------------------
	const wxString	strPath	= m_settings.GetHistory(eKind)[nIndex];
	if (!wxFileName::FileExists(strPath))
	{
		RemoveHistory(eKind, nIndex);
		// 旧版と同じく、設定ファイルは何も表示せずに履歴から消す
		if (eKind == HISTORY_DATA)
		{
			HsUi().Message(this, U("開こうとしたファイルが存在しません") + "\n" + strPath, wxICON_EXCLAMATION);
		}
		return;
	}
	// 種類ごとの読込-------------------------------------------------------------------------------
	bool	bOk	= true;
	switch (eKind)
	{
	case HISTORY_DATA:
		// 旧版(MFC)は、開けなかったファイルを履歴から消す
		// 確認で取り消したときは、履歴に残す。保存で履歴の順が変わるので、名前で探して消す
		if (!IsLocked() && !HsIsCopying() && !IsOpenedFile(strPath) && ConfirmSaveChanges() && !LoadDataFile(strPath))
		{
			const int	nFound	= m_settings.GetHistory(eKind).Index(strPath, false);
			if (nFound != wxNOT_FOUND)
			{
				RemoveHistory(eKind, static_cast<size_t>(nFound));
			}
		}
		break;
	case HISTORY_GRP:
		OpenExtHistory(strPath);
		break;
	case HISTORY_FCF:
		LoadFormula(strPath);		// 旧版は、読めなくても何も表示しない
		break;
	case HISTORY_FLC:
		LoadFilterList(strPath);
		break;
	case HISTORY_CFG:
		bOk = ApplyCfgFile(strPath);
		break;
	case HISTORY_DVC:
		// 旧版は版を調べず、タグが1つもなければ、何も表示せずに履歴から消す
		if (!LoadDispTags(strPath))
		{
			RemoveHistory(eKind, nIndex);
		}
		break;
	case HISTORY_GDL:
		// 旧版は、内容を調べずに読んで、履歴の先頭にする
		if (m_doc.HasData())
		{
			CHsDispLimit	limit	= m_doc.GetDispLimit();
			limit.Load(strPath.utf8_str(), m_doc.GetData());
			m_doc.SetDispLimit(limit);
			AddHistory(HISTORY_GDL, strPath);
		}
		break;
	case HISTORY_ARC:
	case HISTORY_ARN:
	case HISTORY_ARM:
		bOk = LoadAutoCond(eKind, strPath);
		if (bOk)
		{
			AddHistory(eKind, strPath);
		}
		break;
	default:
		break;
	}
	// 読込の失敗の通知-----------------------------------------------------------------------------
	if (!bOk)
	{
		HsUi().Message(this, U("ファイルを読み込めません。") + "\n" + strPath, wxICON_EXCLAMATION);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::LoadAutoCond
// [機能]	履歴の自動追加の条件を読み込む
// [引数]	eKind	: 履歴の種類(HISTORY_ARC、ARM、ARN)
//			strPath	: ファイルのパス
// [戻値]	true:成功、false:読めない
// [備考]	旧版は、条件を読むだけで検索はしない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CMainFrame::LoadAutoCond(EHsHistory eKind, const wxString& strPath)
{
	if (eKind == HISTORY_ARM)
	{
		CHsAutoLineCondArray	aCond;
		const bool				bOk	= HsLoadAutoLineCondList(strPath.utf8_str(), m_doc.GetData(), aCond);
		if (bOk)
		{
			m_aAutoMulti = aCond;
		}
		return bOk;
	}
	const bool	bValue	= eKind == HISTORY_ARN;
	return HsLoadAutoLineCond(strPath.utf8_str(), m_doc.GetData(), bValue, bValue ? m_autoValueCond : m_autoCond);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::AddHistory
// [機能]	履歴の先頭に加えて、メニューバーの履歴を作り直す
// [引数]	eKind	: 履歴の種類
//			strPath	: ファイルのパス
// [戻値]	なし
// [備考]	設定も書き込む
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::AddHistory(EHsHistory eKind, const wxString& strPath)
{
	m_settings.AddHistory(eKind, strPath);
	RefreshHistoryMenus();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::RemoveHistory
// [機能]	履歴の項目を消して、メニューバーの履歴を作り直す
// [引数]	eKind	: 履歴の種類
//			nIndex	: 履歴の中の番号(0から)
// [戻値]	なし
// [備考]	設定も書き込む
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::RemoveHistory(EHsHistory eKind, size_t nIndex)
{
	m_settings.RemoveHistory(eKind, nIndex);
	RefreshHistoryMenus();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::ApplyCfgFile
// [機能]	グラフ設定ファイル(.cfg)を読んで、すぐに反映する
// [引数]	strPath	: ファイルのパス
// [戻値]	true:成功、false:データがないか、読めない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CMainFrame::ApplyCfgFile(const wxString& strPath)
{
	CHsLineChartCfgArray	cfg	= m_doc.GetCfg();
	if (!m_doc.HasData() || !cfg.LoadFile(strPath.utf8_str(), m_doc.GetData()))
	{
		return false;
	}
	// 横軸を固定する設定なら、今の横軸を残す
	if (cfg.m_bLockXScale)
	{
		cfg[HS_CHART_X] = m_doc.GetCfg()[HS_CHART_X];
	}
	m_doc.ApplyCfg(cfg);
	OnGraphCfgFile(strPath);
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::LoadDispLimit
// [機能]	表示制限のファイルを読んで反映し、履歴に加える
// [引数]	strPath	: ファイルのパス
// [戻値]	true:成功、false:データがないか、読めない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CMainFrame::LoadDispLimit(const wxString& strPath)
{
	CHsDispLimit	limit	= m_doc.GetDispLimit();
	if (!m_doc.HasData() || !limit.Load(strPath.utf8_str(), m_doc.GetData()))
	{
		return false;
	}
	m_doc.SetDispLimit(limit);
	AddHistory(HISTORY_GDL, strPath);
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::LoadDispTags
// [機能]	数値表示データの設定ファイルを読んで反映し、履歴に加える
// [引数]	strPath	: ファイルのパス
// [戻値]	true:成功、false:読めないか、タグが1つもない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CMainFrame::LoadDispTags(const wxString& strPath)
{
	CHsStringArray	aTags;
	if (!HsLoadDispConfig(strPath.utf8_str(), aTags, false) || aTags.GetSize() == 0)
	{
		return false;
	}
	SetDispTags(aTags);
	AddHistory(HISTORY_DVC, strPath);
	return true;
}
