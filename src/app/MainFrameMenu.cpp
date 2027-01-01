//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	MainFrameMenu.cpp
//	目的		:	メインウィンドウのメニューバー、右クリックメニュー、履歴のメニュー
//	作成		:	2026/12/25	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "MainFrame.h"

#include <wx/filename.h>
#include <wx/menu.h>
#include <wx/utils.h>

#include "CommandBar.h"
#include "Language.h"
#include "StatusBar.h"
#include "UiHost.h"
#include "WxText.h"

namespace
{
	constexpr size_t	HISTORY_PATH_LEN	= 30;	// 履歴に出すパスの長さ(旧版)

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ShortPath
	// [機能]	長いパスは、先頭と末尾を残して省略する(MFCの履歴の表示)
	// [引数]	strPath			: ファイルのパス
	//			strCurrentDir	: 現在のフォルダー。同じならファイル名だけにする
	// [戻値]	表示する文字列
	// [備考]	HISTORY_PATH_LEN 文字以下か、フォルダーの階層が2未満なら、そのまま返す
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString ShortPath(const wxString& strPath, const wxString& strCurrentDir)
	{
		const wxFileName	name(strPath);
		if (!strCurrentDir.empty() && name.GetPath().IsSameAs(strCurrentDir, false))
		{
			return name.GetFullName();
		}
		if (strPath.length() <= HISTORY_PATH_LEN || name.GetDirCount() < 2)
		{
			return strPath;
		}
		// 後ろのフォルダーから、長さに収まるだけ残す-----------------------------------------------
		const wxString		strSep	= wxFileName::GetPathSeparator();
		const wxString		strHead	= (name.HasVolume() ? name.GetVolume() + ":" : wxString()) + strSep + "...";
		const wxArrayString&	astrDir	= name.GetDirs();
		wxString			strTail	= strSep + name.GetFullName();
		for (size_t i = astrDir.size() - 1; i > 0
			&& strHead.length() + strSep.length() + astrDir[i].length() + strTail.length() <= HISTORY_PATH_LEN; --i)
		{
			strTail = strSep + astrDir[i] + strTail;
		}
		return strHead + strTail;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::CreateMenu
// [機能]	メニューバーを作る
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::CreateMenu()
{
	// 履歴のサブメニュー---------------------------------------------------------------------------
	for (int n = 0; n < HISTORY_COUNT; ++n)
	{
		// .grp の履歴は「グラフ表示設定」のサブメニューに出す
		m_apHistoryMenu[n] = n == HISTORY_GRP ? nullptr : CreateHistoryMenu(static_cast<EHsHistory>(n));
	}

	// ファイル=====================================================================================
	wxMenu*	pFile	= new wxMenu;
	pFile->Append(wxID_OPEN, U("開く(&O)...\tCtrl+O"));
	pFile->Append(ID_FILE_REOPEN, U("再度開く(&R)...\tAlt+R"));
	pFile->AppendCheckItem(ID_FORCE_COPY, U("コピーしてから開く"));
	pFile->Append(ID_TEXT_CFG, U("CSV の読込設定を作る(&V)..."));
	pFile->AppendSeparator();
	AppendSaveItems(*pFile);
	pFile->Append(ID_BATCH_CONVERT, U("一括変換(&C)..."));
	pFile->Append(ID_BATCH_PICKUP, U("一括データ抽出..."));
	pFile->Append(ID_BATCH_CUT, U("一括データ部分抽出..."));
	pFile->AppendSubMenu(m_apHistoryMenu[HISTORY_DATA], U("最新のﾌｧｲﾙ"));
	pFile->Append(ID_MARGE_FILE, U("ファイルのマージ..."));
	pFile->Append(ID_APPEND_FILE, U("ファイルの追加..."));
	pFile->Append(ID_APPEND_FILES, U("一括ファイルの追加..."));
	pFile->Append(ID_APPEND_BY_TIME, U("時刻を合わせて一括追加..."));
	pFile->AppendSeparator();
	AppendPrintItems(*pFile);
	pFile->AppendSeparator();
	pFile->AppendCheckItem(ID_SINGLE_RUNNING, U("単一起動"));
	pFile->AppendSeparator();
	pFile->Append(wxID_EXIT, U("ｱﾌﾟﾘｹｰｼｮﾝの終了(&X)"));

	// 編集=========================================================================================
	wxMenu*	pEdit	= new wxMenu;
	pEdit->Append(wxID_COPY, U("コピー(&C)\tCtrl+C"));
	pEdit->Append(ID_COPY_ALL, U("全コピー(&A)"));
	pEdit->Append(ID_COPY_STAT, U("統計データ全コピー(&W)\tCtrl+W"));
	pEdit->Append(ID_COPY_PICTURE, U("図としてコピー\tCtrl+J"));
	pEdit->AppendSeparator();
	pEdit->AppendCheckItem(ID_INCLUDE_FIXED, U("行列名を含む(&I)"));
	pEdit->AppendSeparator();
	pEdit->Append(wxID_PASTE, U("貼り付け(&V)\tCtrl+V"));
	pEdit->AppendSeparator();
	pEdit->AppendCheckItem(ID_ADVANCED_EDIT, U("拡張編集モード"));

	// データ=======================================================================================
	wxMenu*	pOther	= CreateOtherMenu();
	wxMenu*	pData	= new wxMenu;
	pData->AppendSubMenu(CreateLineMenu(true), U("読み取り線"));
	pData->AppendSubMenu(CreateStatMenu(), U("解析"));
	pData->AppendSubMenu(m_apHistoryMenu[HISTORY_FLC], U("フィルター設定"));
	pData->AppendSubMenu(m_apHistoryMenu[HISTORY_FCF], U("演算処理"));
	pData->AppendSubMenu(CreateMultiMenu(), U("複数区間解析"));
	pData->AppendSubMenu(CreateIntegMenu(true, true), U("特殊積算"));
	pData->AppendSubMenu(pOther, U("その他"));

	// 表示=========================================================================================
	wxMenu*	pView	= new wxMenu;
	pView->AppendCheckItem(ID_VIEW_TOOLBAR, U("ﾂｰﾙ ﾊﾞｰ(&T)"));
	pView->AppendCheckItem(ID_VIEW_STATUSBAR, U("ｽﾃｰﾀｽ ﾊﾞｰ(&S)"));
	pView->AppendSeparator();
	AppendViewItems(*pView, "グラフ２面表示(&W)");
	pView->AppendSeparator();
	pView->AppendSubMenu(m_apHistoryMenu[HISTORY_CFG], U("グラフ表示設定"));
	pView->AppendSubMenu(m_apHistoryMenu[HISTORY_GDL], U("グラフ表示制限"));
	pView->Append(ID_VIEW_PREVIOUS, U("前の表示に戻す"));
	pView->Append(ID_VIEW_ALL, U("全域表示"));
	pView->AppendCheckItem(ID_VIEW_LOCK_SCALE, U("軸スケールをホールド"));
	pView->Append(ID_VIEW_AUTOSCALE, U("オートスケール..."));
	pView->AppendSeparator();
	pView->AppendCheckItem(ID_VIEW_HORIZONTAL, U("データ横表示"));
	pView->AppendCheckItem(ID_VIEW_SHOW_SELECTED, U("統計データ選択表示"));
	pView->AppendSubMenu(m_apHistoryMenu[HISTORY_DVC], U("数値表示データ設定"));
	pView->AppendSeparator();
	pView->AppendCheckItem(ID_VIEW_IGNORE_DELAY, U("遅れ時間を無視"));
	pView->AppendSeparator();
	pView->AppendSubMenu(CreateLanguageMenu(), U("言語 (Language)"));

	// ヘルプ=======================================================================================
	wxMenu*	pHelp	= new wxMenu;
	pHelp->Append(ID_HELP_MANUAL, U("ヘルプ(&H)\tF1"));
	pHelp->Append(wxID_ABOUT, U("ﾊﾞｰｼﾞｮﾝ情報(MuFTDR2) (&A)..."));
	pHelp->Append(ID_PLUGIN_INFO, U("プラグイン情報(P)"));

	// メニューバーの組み立て-----------------------------------------------------------------------
	wxMenuBar*	pBar	= new wxMenuBar;
	for (wxMenu* pMenu : { pFile, pEdit, pData, pView, pHelp })
	{
		HsDecorateMenu(*pMenu);
	}
	pBar->Append(pFile, U("ﾌｧｲﾙ(&F)"));
	pBar->Append(pEdit, U("編集(&E)"));
	pBar->Append(pData, U("データ(&D)"));
	pBar->Append(pView, U("表示(&V)"));
	pBar->Append(pHelp, U("ﾍﾙﾌﾟ(&H)"));
	SetMenuBar(pBar);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::CreateLanguageMenu
// [機能]	表示の言語を選ぶメニューを作る
// [引数]	なし
// [戻値]	作ったメニュー(呼び出し元が持つ)
// [備考]	選んだ言語は設定に残し、次の起動から使う。開いている画面の文は変わらない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxMenu* CMainFrame::CreateLanguageMenu()
{
	wxArrayString	astrCode;
	wxArrayString	astrName;
	HsListLanguages(HsLanguageDir(), astrCode, astrName);
	wxMenu*			pMenu	= new wxMenu;
	const int		nFound	= astrCode.Index(m_settings.m_strLanguage);
	const int		nNow	= nFound == wxNOT_FOUND ? 0 : nFound;
	for (size_t i = 0; i < astrName.size(); ++i)
	{
		pMenu->AppendRadioItem(ID_LANGUAGE_FIRST + static_cast<int>(i), astrName[i]);
	}
	pMenu->Check(ID_LANGUAGE_FIRST + nNow, true);
	pMenu->Bind(wxEVT_MENU, [this, astrCode](wxCommandEvent& event)
	{
		const wxString&	strCode	= astrCode[static_cast<size_t>(event.GetId() - ID_LANGUAGE_FIRST)];
		if (strCode != m_settings.m_strLanguage)
		{
			m_settings.m_strLanguage = strCode;
			m_settings.Save();
			HsUi().Message(this, U("言語は、次に起動したときから変わります。\n(The language changes the next time you start MuFTDR2.)"),
				wxICON_INFORMATION);
		}
	}, ID_LANGUAGE_FIRST, ID_LANGUAGE_FIRST + static_cast<int>(astrCode.size()) - 1);
	return pMenu;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::CreateLineMenu
// [機能]	「読み取り線」のメニューを作る
// [引数]	bBar	: true:メニューバー用(履歴は m_apHistoryMenu を使う)、false:右クリック用
// [戻値]	作ったメニュー(呼び出し元が持つ)
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxMenu* CMainFrame::CreateLineMenu(bool bBar)
{
	// 移動先の位置のサブメニュー-------------------------------------------------------------------
	wxMenu*	pJump	= new wxMenu;
	pJump->AppendCheckItem(ID_LINE_JUMP_LEFT, U("先頭"));
	pJump->AppendCheckItem(ID_LINE_JUMP_CENTER, U("中央"));
	pJump->AppendCheckItem(ID_LINE_JUMP_RIGHT, U("後端"));

	// 追加と自動追加-------------------------------------------------------------------------------
	wxMenu*	pMenu	= new wxMenu;
	pMenu->Append(ID_LINE_ADD, U("追加(&R)\tAlt+B"));
	pMenu->Append(ID_LINE_ADD_MULTI, U("等間隔で追加(&M)..."));
	const auto	History	= [this, bBar](EHsHistory eKind)
	{
		return bBar ? m_apHistoryMenu[eKind] : CreateHistoryMenu(eKind);
	};
	pMenu->AppendSubMenu(History(HISTORY_ARC), U("自動追加"));
	pMenu->AppendSubMenu(History(HISTORY_ARM), U("自動追加(連続)"));
	pMenu->AppendSubMenu(History(HISTORY_ARN), U("自動追加(指定値)"));
	pMenu->AppendSeparator();
	// 移動-----------------------------------------------------------------------------------------
	pMenu->Append(ID_LINE_JUMP_SETUP, U("読み取り線移動設定..."));
	// 旧版は、右クリックではサブメニューを「前へ」と「次へ」の間に置く
	if (bBar)
	{
		pMenu->AppendSubMenu(pJump, U("読み取り線移動設定"));
	}
	pMenu->Append(ID_LINE_PREV, U("前の読みとり線へ移動\tCtrl+Left"));
	if (!bBar)
	{
		pMenu->AppendSubMenu(pJump, U("読み取り線移動設定"));
	}
	pMenu->Append(ID_LINE_NEXT, U("次の読みとり線へ移動\tCtrl+Right"));
	pMenu->AppendSeparator();
	// 保存と削除-----------------------------------------------------------------------------------
	pMenu->Append(ID_LINE_SAVE, U("読み取り線保存..."));
	pMenu->Append(ID_LINE_OPEN, U("読み取り線を開く..."));
	pMenu->AppendSeparator();
	pMenu->Append(ID_LINE_DELETE, U("削除(&D)\tAlt+D"));
	pMenu->Append(ID_LINE_DELETE_ALL, U("全削除(&F)"));
	return pMenu;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::AppendHistory
// [機能]	履歴の項目をメニューに追加する。履歴がなければ灰色の項目を1つ入れる
// [引数]	menu	: 追加先
//			eKind	: 履歴の種類
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::AppendHistory(wxMenu& menu, EHsHistory eKind)
{
	const wxArrayString&	list	= m_settings.GetHistory(eKind);
	if (list.empty())
	{
		menu.Append(ID_HISTORY_EMPTY, U("最新のﾌｧｲﾙ"))->Enable(false);
		return;
	}
	// 長いパスは省略して追加する-------------------------------------------------------------------
	const wxString	strPath		= wxString::FromUTF8(m_doc.GetPath().GetData());
	const wxString	strCurrent	= strPath.empty() ? wxGetCwd() : wxFileName(strPath).GetPath();
	for (size_t i = 0; i < list.size() && i < static_cast<size_t>(HISTORY_MAX); ++i)
	{
		wxString	str	= ShortPath(list[i], strCurrent);
		str.Replace("&", "&&");
		// 番号のキーで選べる(10番目は0)
		const int		n			= static_cast<int>(i) + 1;
		const wxString	strNumber	= n < 10 ? wxString::Format("&%d ", n) : n == 10 ? wxString("1&0 ")
										: wxString::Format("%d ", n);
		menu.Append(HsHistoryId(eKind, static_cast<int>(i)), strNumber + str);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::CreateHistoryMenu
// [機能]	設定の画面を開く項目と履歴を持つサブメニューを作る
// [引数]	eKind	: 履歴の種類
// [戻値]	作ったメニュー(呼び出し元が持つ)
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxMenu* CMainFrame::CreateHistoryMenu(EHsHistory eKind)
{
	wxMenu*	pMenu	= new wxMenu;
	// 種類ごとの先頭の項目-------------------------------------------------------------------------
	switch (eKind)
	{
	case HISTORY_CFG:
		pMenu->Append(ID_VIEW_SETUP, U("グラフ表示設定(&S)...\tAlt+S"));
		pMenu->AppendSeparator();
		break;
	case HISTORY_DVC:
		pMenu->Append(ID_DISPCH_SETUP, U("数値表示データ設定..."));
		pMenu->AppendSeparator();
		break;
	case HISTORY_GDL:
		pMenu->AppendCheckItem(ID_LIMIT_ENABLE, U("グラフ表示制限"));
		pMenu->Append(ID_LIMIT_SETUP, U("グラフ表示制限設定..."));
		pMenu->AppendSeparator();
		break;
	case HISTORY_FCF:
		AppendFormulaItems(*pMenu, true);
		break;
	case HISTORY_FLC:
		AppendFilterItems(*pMenu);
		break;
	case HISTORY_ARC:
		pMenu->Append(ID_AUTOLINE, U("自動追加(&A)...\tAlt+A"));
		pMenu->AppendSeparator();
		break;
	case HISTORY_ARM:
		pMenu->Append(ID_AUTOLINE_MULTI, U("自動追加(連続)...\tAlt+M"));
		pMenu->AppendSeparator();
		break;
	case HISTORY_ARN:
		pMenu->Append(ID_AUTOLINE_VALUE, U("自動追加(指定値)...\tAlt+V"));
		pMenu->AppendSeparator();
		break;
	default:
		break;
	}
	// 履歴の項目-----------------------------------------------------------------------------------
	AppendHistory(*pMenu, eKind);
	return pMenu;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::RefreshHistoryMenus
// [機能]	メニューバーの履歴の項目を作り直す
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::RefreshHistoryMenus()
{
	for (int n = 0; n < HISTORY_COUNT; ++n)
	{
		wxMenu*	pMenu	= m_apHistoryMenu[n];
		if (!pMenu)
		{
			continue;
		}
		// 今の履歴の項目を消す---------------------------------------------------------------------
		if (pMenu->FindChildItem(ID_HISTORY_EMPTY))
		{
			pMenu->Destroy(ID_HISTORY_EMPTY);
		}
		// 今の画面の履歴を追加する-----------------------------------------------------------------
		// 「グラフ表示設定」の履歴は、詳細グラフの画面では .grp
		const EHsHistory	eShow	= n == HISTORY_CFG && IsExtView(GetView()) ? HISTORY_GRP : static_cast<EHsHistory>(n);
		for (int i = 0; i < HISTORY_MAX; ++i)
		{
			for (const EHsHistory eKind : { static_cast<EHsHistory>(n), n == HISTORY_CFG ? HISTORY_GRP : static_cast<EHsHistory>(n) })
			{
				const int	nId	= HsHistoryId(eKind, i);
				if (pMenu->FindChildItem(nId))
				{
					pMenu->Destroy(nId);
				}
			}
		}
		AppendHistory(*pMenu, eShow);
		HsDecorateMenu(*pMenu);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::AppendSaveItems
// [機能]	保存の項目をメニューに追加する
// [引数]	menu	: 追加先
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::AppendSaveItems(wxMenu& menu)
{
	menu.Append(ID_SAVE_TEXT, U("テキストファイルで保存(&S)"));
	menu.Append(wxID_SAVE, U("保存(&S)\tCtrl+S"));
	menu.Append(wxID_SAVEAS, U("名前を付けて保存(&A)..."));
	menu.Append(ID_SAVE_DISPLAY, U("表示範囲を保存..."));
	menu.Append(ID_EXT_SAVE_SVG, U("SVGとして保存..."));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::CreateOtherMenu
// [機能]	「その他」のメニューを作る
// [引数]	なし
// [戻値]	作ったメニュー(呼び出し元が持つ)
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxMenu* CMainFrame::CreateOtherMenu()
{
	wxMenu*	pOther	= new wxMenu;
	pOther->Append(ID_CLIP_RANGE, U("現在表示範囲をクリップ\tAlt+T"));
	pOther->AppendSeparator();
	pOther->Append(ID_SET_SAVE_RANGE, U("現在表示範囲を保存設定"));
	pOther->Append(ID_SAVE_DISPLAY, U("現在表示範囲を保存..."));
	pOther->AppendSeparator();
	pOther->Append(ID_DELETE_RANGE, U("現在表示範囲を削除"));
	pOther->AppendSeparator();
	AppendEditItems(*pOther);
	return pOther;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::AppendEditItems
// [機能]	データの追加と除去の項目をメニューに追加する
// [引数]	menu	: 追加先
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::AppendEditItems(wxMenu& menu)
{
	menu.Append(ID_ADD_BLANK, U("ブランクデータを追加..."));
	menu.Append(ID_ADD_CHANNEL, U("データチャンネルを追加..."));
	menu.AppendSeparator();
	menu.Append(ID_REMOVE_NODATA, U("欠測データ除去"));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::CreateFileMenu
// [機能]	右クリックの「ファイル」のサブメニューを作る
// [引数]	なし
// [戻値]	作ったメニュー(呼び出し元が持つ)
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxMenu* CMainFrame::CreateFileMenu()
{
	wxMenu*	pFile	= new wxMenu;
	pFile->Append(wxID_OPEN, U("開く(&O)...\tCtrl+O"));
	pFile->Append(ID_FILE_REOPEN, U("再度開く(&R)...\tAlt+R"));
	pFile->AppendCheckItem(ID_FORCE_COPY, U("コピーしてから開く"));
	pFile->Append(ID_TEXT_CFG, U("CSV の読込設定を作る(&V)..."));
	pFile->AppendSeparator();
	AppendSaveItems(*pFile);
	pFile->Append(ID_BATCH_CONVERT, U("一括変換(&C)..."));
	pFile->AppendSubMenu(CreateHistoryMenu(HISTORY_DATA), U("最新のﾌｧｲﾙ"));
	pFile->Append(ID_MARGE_FILE, U("ファイルのマージ..."));
	pFile->Append(ID_APPEND_FILE, U("ファイルの追加..."));
	pFile->Append(ID_APPEND_FILES, U("一括ファイルの追加..."));
	pFile->Append(ID_APPEND_BY_TIME, U("時刻を合わせて一括追加..."));
	pFile->AppendSeparator();
	AppendPrintItems(*pFile);
	pFile->AppendSeparator();
	pFile->AppendCheckItem(ID_SINGLE_RUNNING, U("単一起動"));
	return pFile;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::CreateViewMenu
// [機能]	右クリックの「表示」のサブメニューを作る
// [引数]	なし
// [戻値]	作ったメニュー(呼び出し元が持つ)
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxMenu* CMainFrame::CreateViewMenu()
{
	wxMenu*	pView	= new wxMenu;
	AppendViewItems(*pView, "グラフ２面表示(&D)");
	return pView;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::ShowPopup
// [機能]	アイコンと説明文を付けて、右クリックメニューを出す
// [引数]	window	: メニューを出す窓
//			menu	: 出すメニュー
// [戻値]	なし
// [備考]	メニューを出している間は、ステータスバーの説明の欄を全幅にする
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::ShowPopup(wxWindow& window, wxMenu& menu)
{
	HsDecorateMenu(menu);
	// 右クリックメニューの通知は、出した窓にだけ届く
	const auto	OnHighlight	= [this](wxMenuEvent& event)
	{
		m_pStatus->SetWide(true);
		DoGiveHelp(event.GetMenuItem() ? event.GetMenuItem()->GetHelp() : wxString(), true);
	};
	window.Bind(wxEVT_MENU_HIGHLIGHT, OnHighlight);
	HsUi().ShowPopup(window, menu);
	window.Unbind(wxEVT_MENU_HIGHLIGHT, OnHighlight);
	if (m_pStatus->IsWide())
	{
		m_pStatus->SetWide(false);
		DoGiveHelp(wxString(), false);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::ShowGraphPopup
// [機能]	グラフの画面の右クリックメニューを出す
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::ShowGraphPopup()
{
	wxMenu	menu;
	// 表示とコピー---------------------------------------------------------------------------------
	menu.AppendSubMenu(CreateHistoryMenu(HISTORY_CFG), U("グラフ表示設定"));
	menu.AppendSubMenu(CreateHistoryMenu(HISTORY_GDL), U("グラフ表示制限"));
	menu.Append(ID_VIEW_PREVIOUS, U("前の表示に戻す"));
	menu.Append(ID_VIEW_ALL, U("全域表示"));
	menu.AppendCheckItem(ID_VIEW_LOCK_SCALE, U("軸スケールをホールド"));
	menu.Append(ID_VIEW_AUTOSCALE, U("オートスケール..."));
	menu.AppendSeparator();
	menu.Append(wxID_COPY, U("数値としてコピー(&C)\tCtrl+C"));
	menu.Append(ID_COPY_PICTURE, U("図としてコピー\tCtrl+J"));
	menu.Insert(menu.GetMenuItemCount(), ID_COPY_STAT, U("統計データ全コピー(&W)\tCtrl+W"));
	menu.AppendCheckItem(ID_INCLUDE_FIXED, U("行列名を含む(&I)"));
	menu.AppendSeparator();

	// サブメニュー---------------------------------------------------------------------------------
	menu.AppendSubMenu(CreateFileMenu(), U("ﾌｧｲﾙ(&F)"));
	menu.AppendSubMenu(CreateViewMenu(), U("表示(&V)"));
	menu.AppendSubMenu(CreateLineMenu(false), U("読み取り線"));
	// 旧版の右クリックの「解析」は、演算処理、複数区間解析、積算も並べる
	wxMenu*	pAnal	= CreateStatMenu();
	pAnal->AppendSubMenu(CreateHistoryMenu(HISTORY_FLC), U("フィルター設定"));
	pAnal->AppendSeparator();
	AppendFormulaItems(*pAnal, true);
	AppendMultiItems(*pAnal);
	pAnal->AppendSeparator();
	AppendIntegItems(*pAnal, true, false);
	pAnal->AppendSeparator();
	AppendHistory(*pAnal, HISTORY_FCF);
	menu.AppendSubMenu(pAnal, U("解析"));
	menu.AppendSubMenu(CreateOtherMenu(), U("その他"));
	HsUi().SetPopupPosition(GetGraph().GetPopupPosition());
	ShowPopup(GetGraph(), menu);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::ShowResultPopup
// [機能]	結果の画面の右クリックメニューを出す。処理の途中は出さない
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::ShowResultPopup()
{
	if (m_bBusy)
	{
		return;
	}
	wxMenu	menu;
	menu.Append(wxID_COPY, U("コピー(&C)\tCtrl+C"));
	menu.Append(ID_COPY_ALL, U("全コピー(&A)"));
	menu.Append(ID_COPY_STAT, U("統計データ全コピー(&W)\tCtrl+W"));
	menu.AppendCheckItem(ID_INCLUDE_FIXED, U("行列名を含む(&I)"));
	menu.AppendCheckItem(ID_VIEW_HORIZONTAL, U("データ横表示"));
	menu.AppendCheckItem(ID_VIEW_SHOW_SELECTED, U("統計データ選択表示"));
	menu.AppendSubMenu(CreateHistoryMenu(HISTORY_DVC), U("数値表示データ設定"));
	menu.AppendSeparator();
	menu.AppendSubMenu(CreateFileMenu(), U("ﾌｧｲﾙ(&F)"));
	menu.AppendSubMenu(CreateViewMenu(), U("表示(&V)"));
	wxMenu*	pCalc	= new wxMenu;
	AppendFormulaItems(*pCalc, false);
	AppendHistory(*pCalc, HISTORY_FCF);
	menu.AppendSubMenu(CreateHistoryMenu(HISTORY_FLC), U("フィルター設定"));
	menu.AppendSubMenu(pCalc, U("演算処理"));
	menu.AppendSubMenu(CreateIntegMenu(false), U("特殊積算"));
	wxMenu*	pOther	= new wxMenu;
	AppendEditItems(*pOther);
	menu.AppendSubMenu(pOther, U("その他"));
	ShowPopup(*m_pResult, menu);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::ShowInfoPopup
// [機能]	情報の画面の右クリックメニューを出す。処理の途中は出さない
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::ShowInfoPopup()
{
	if (m_bBusy)
	{
		return;
	}
	wxMenu	menu;
	// チャンネル情報の表では、拡張情報の項目を先頭に出す
	if (m_pInfo->GetPage() == INFO_CHANNEL)
	{
		menu.Append(ID_CHANNEL_EXT, U("拡張情報..."));
		menu.AppendSeparator();
	}
	menu.AppendSubMenu(CreateFileMenu(), U("ﾌｧｲﾙ(&F)"));
	wxMenu*	pEdit	= new wxMenu;
	pEdit->Append(wxID_COPY, U("コピー(&C)\tCtrl+C"));
	pEdit->Append(ID_COPY_ALL, U("全コピー(&A)"));
	pEdit->Append(wxID_PASTE, U("貼り付け(&V)\tCtrl+V"));
	menu.AppendSubMenu(pEdit, U("編集"));
	menu.AppendSubMenu(CreateViewMenu(), U("表示(&V)"));
	wxMenu*	pCalc	= new wxMenu;
	AppendFormulaItems(*pCalc, false);
	AppendHistory(*pCalc, HISTORY_FCF);
	menu.AppendSubMenu(CreateHistoryMenu(HISTORY_FLC), U("フィルター設定"));
	menu.AppendSubMenu(pCalc, U("演算処理"));
	menu.AppendSubMenu(CreateIntegMenu(false), U("特殊積算"));
	wxMenu*	pOther	= new wxMenu;
	AppendEditItems(*pOther);
	menu.AppendSubMenu(pOther, U("その他"));
	ShowPopup(*m_pInfo, menu);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::ShowExtGraphPopup
// [機能]	詳細グラフの右クリックメニューを出す。処理の途中は出さない
// [引数]	view	: 右クリックした詳細グラフ
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::ShowExtGraphPopup(CExtGraphView& view)
{
	if (IsLocked())
	{
		return;
	}
	wxMenu	menu;
	menu.Append(ID_VIEW_SETUP, U("グラフ表示設定(&S)...\tAlt+S"));
	menu.AppendSubMenu(CreateHistoryMenu(HISTORY_GDL), U("グラフ表示制限"));
	menu.AppendSubMenu(CreateViewMenu(), U("表示(&V)"));
	menu.Append(ID_COPY_PICTURE, U("図としてコピー\tCtrl+J"));
	menu.Append(ID_EXT_SAVE_SVG, U("SVGとして保存..."));
	menu.AppendSeparator();
	AppendHistory(menu, HISTORY_GRP);
	ShowPopup(view, menu);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::ShowSeismicPopup
// [機能]	地震波形の図の右クリックメニューを出す。処理の途中は出さない
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::ShowSeismicPopup()
{
	if (IsLocked())
	{
		return;
	}
	wxMenu	menu;
	menu.Append(ID_COPY_PICTURE, U("図としてコピー\tCtrl+J"));
	menu.Append(ID_EXT_SAVE_SVG, U("SVGとして保存..."));
	menu.Append(ID_PRINT, U("印刷(&P)...\tCtrl+P"));
	menu.Append(ID_PRINT_PREVIEW, U("印刷ﾌﾟﾚﾋﾞｭｰ(&V)"));
	menu.AppendSeparator();
	menu.AppendSubMenu(CreateFileMenu(), U("ﾌｧｲﾙ(&F)"));
	menu.AppendSubMenu(CreateViewMenu(), U("表示(&V)"));
	ShowPopup(m_pSeismic->GetFigure(), menu);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::AppendViewItems
// [機能]	画面の切り替えの項目をメニューに追加する
// [引数]	menu	: 追加先
//			pszDual	: 2面表示の文言。旧版はメニューにより違う
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::AppendViewItems(wxMenu& menu, const char* pszDual)
{
	menu.AppendCheckItem(ID_VIEW_INFO, U("情報表示(&I)\tCtrl+I"));
	menu.AppendCheckItem(ID_VIEW_RESULT, U("結果表示(&R)\tCtrl+R"));
	menu.AppendCheckItem(ID_VIEW_GRAPH, U("グラフ表示(&G)\tCtrl+G"));
	menu.AppendCheckItem(ID_VIEW_GRAPH_EXT, U("詳細グラフ表示(&G)\tCtrl+D"));
	menu.AppendCheckItem(ID_VIEW_GRAPH_LINE_EXT, U("読取り線詳細グラフ表示(&G)"));
	menu.AppendCheckItem(ID_VIEW_GRAPH_DUAL, U(pszDual));
	menu.AppendCheckItem(ID_VIEW_GRAPH_COLUMNS, U("グラフ横分割(地震)\tCtrl+K"));
	menu.AppendCheckItem(ID_VIEW_SEISMIC, U("地震波形表示"));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::AppendPrintItems
// [機能]	印刷の項目をメニューに追加する
// [引数]	menu	: 追加先
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::AppendPrintItems(wxMenu& menu)
{
	menu.Append(ID_PRINT, U("印刷(&P)...\tCtrl+P"));
	menu.Append(ID_PRINT_PREVIEW, U("印刷ﾌﾟﾚﾋﾞｭｰ(&V)"));
	menu.Append(ID_PRINT_SETUP, U("ﾌﾟﾘﾝﾀの設定(&R)..."));
	menu.AppendCheckItem(ID_PRINT_ALL, U("全域印刷"));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::AppendFormulaItems
// [機能]	演算処理の項目をメニューに追加する
// [引数]	menu		: 追加先
//			bCalcRange	: true:「表示範囲のみ演算」も入れる
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::AppendFormulaItems(wxMenu& menu, bool bCalcRange)
{
	menu.AppendCheckItem(ID_FORMULA_OPEN, U("演算処理設定を開く..."));
	menu.Append(ID_FORMULA_SETUP, U("演算処理設定を編集..."));
	menu.Append(ID_FORMULA_RUN, U("演算処理\tAlt+C"));
	menu.AppendCheckItem(ID_FORMULA_RECALC, U("読み込み時に再計算"));
	if (bCalcRange)
	{
		menu.AppendCheckItem(ID_FORMULA_IN_RANGE, U("表示範囲のみ演算"));
	}
	menu.AppendSeparator();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::AppendFilterItems
// [機能]	フィルター設定の項目をメニューに追加する
// [引数]	menu	: 追加先
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::AppendFilterItems(wxMenu& menu)
{
	menu.AppendCheckItem(ID_FILTER_OPEN, U("フィルター設定を開く..."));
	menu.Append(ID_FILTER_SETUP, U("フィルター設定を編集..."));
	menu.Append(ID_FILTER_RUN, U("フィルター設定を実行"));
	menu.AppendCheckItem(ID_FILTER_ON_LOAD, U("読み込み時に自動実行"));
	menu.AppendSeparator();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::AppendMultiItems
// [機能]	複数区間解析の項目をメニューに追加する
// [引数]	menu	: 追加先
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::AppendMultiItems(wxMenu& menu)
{
	menu.AppendCheckItem(ID_MULTI_OPEN, U("複数区間解析条件を開く..."));
	menu.Append(ID_MULTI_EDIT, U("複数区間解析条件を編集..."));
	menu.Append(ID_MULTI_RUN, U("複数区間解析"));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::AppendIntegItems
// [機能]	積算の項目をメニューに追加する
// [引数]	menu	: 追加先
//			bRun	: true:「積算計算」も入れる
//			bBar	: true:メニューバー用(旧版は「開く」の表記が違う)
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::AppendIntegItems(wxMenu& menu, bool bRun, bool bBar)
{
	// 条件を読み込み済みならチェックする
	menu.AppendCheckItem(ID_INTEG_OPEN, bBar ? U("積算条件を開く(&O)") : U("積算条件を開く(&O)..."));
	menu.Append(ID_INTEG_CLOSE, U("積算条件を閉じる(&C)"));
	if (bRun)
	{
		menu.Append(ID_INTEG_RUN, U("積算計算(&R)\tAlt+W"));
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::CreateStatMenu
// [機能]	解析のメニューを作る
// [引数]	なし
// [戻値]	作ったメニュー(呼び出し元が持つ)
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxMenu* CMainFrame::CreateStatMenu()
{
	wxMenu*	pMenu	= new wxMenu;
	pMenu->Append(ID_CLIP_DATA, U("データクリップ(&C)..."));
	pMenu->Append(ID_STAT, U("統計処理(&A)...\tAlt+Z"));
	pMenu->Append(ID_STAT_BETWEEN, U("読み取り線間統計処理(&R)\tAlt+X"));
	pMenu->AppendCheckItem(ID_STAT_ALTERNATE, U("読み取り線間統計処理を交互に"));
	pMenu->Append(ID_STAT_RANGE, U("表示範囲において等間隔で統計処理..."));
	pMenu->Append(ID_FILTER, U("フィルタリング(&F)...\tAlt+F"));
	pMenu->Append(ID_HIST2D, U("２次元頻度解析..."));
	pMenu->Append(ID_SPECTRUM, U("スペクトル...\tAlt+P"));
	pMenu->AppendSeparator();
	pMenu->Append(ID_EVENT_LIST, U("イベント一覧..."));
	pMenu->Append(ID_EVENT_PREV, U("前のイベント\tF7"));
	pMenu->Append(ID_EVENT_NEXT, U("次のイベント\tF8"));
	return pMenu;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::CreateMultiMenu
// [機能]	複数区間解析のメニューを作る
// [引数]	なし
// [戻値]	作ったメニュー(呼び出し元が持つ)
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxMenu* CMainFrame::CreateMultiMenu()
{
	wxMenu*	pMenu	= new wxMenu;
	AppendMultiItems(*pMenu);
	return pMenu;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::CreateIntegMenu
// [機能]	特殊積算のメニューを作る
// [引数]	bRun	: true:「積算計算」も入れる
//			bBar	: true:メニューバー用
// [戻値]	作ったメニュー(呼び出し元が持つ)
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxMenu* CMainFrame::CreateIntegMenu(bool bRun, bool bBar)
{
	wxMenu*	pMenu	= new wxMenu;
	AppendIntegItems(*pMenu, bRun, bBar);
	return pMenu;
}
