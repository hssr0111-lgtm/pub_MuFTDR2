//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	test_ui_save.cpp
//	目的		:	保存、情報ページの編集、変更の確認の画面の試験。
//					データは一時フォルダーに作るか複写して使う。利用者の環境は変えない。
//					hs_ui_save --png <出力フォルダー> で画面の画像を保存する
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include <wx/app.h>
#include <wx/bitmap.h>
#include <wx/button.h>
#include <wx/choice.h>
#include <wx/dcmemory.h>
#include <wx/grid.h>
#include <wx/image.h>
#include <wx/menu.h>
#include <wx/spinbutt.h>
#include <wx/textctrl.h>
#ifdef _WIN32
#include <wx/msw/wrapwin.h>
#endif

#include "Dialogs.h"
#include "HsTest.h"
#include "HsTestTmd.h"
#include "HsTestUi.h"
#include "InfoPages.h"
#include "MainFrame.h"
#include "lib/HsControl/TabBook.h"
#include "lib/HsGrid/TableLook.h"
#include "UiHost.h"
#include "lib/HsMeas/HsSaveText.h"

namespace
{
	namespace fs = std::filesystem;
	constexpr fs::perms	kWrite	= fs::perms::owner_write | fs::perms::group_write | fs::perms::others_write;	// 書込みの許可(外すと読取り専用になる)

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	利用者への確認と選択を、決めた値を返して記録する試験用のものに差し替える
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CTestUi : public CUiHost
	{
	public:
		void Message(wxWindow*, const wxString& str, long) override		{ astrMessage.Add(str);	}
		bool Confirm(wxWindow*, const wxString&) override				{ return true;			}
		bool ConfirmNo(wxWindow*, const wxString& str) override			{ astrConfirm.Add(str); return bYes;	}
		int AskSave(wxWindow*, const wxString&) override				{ ++nAskSave; return nAnswer;			}
		bool GetClipboard(wxString& str) override						{ str = strClip; return true;	}
		bool SetClipboard(const wxString& str) override					{ strClip = str; return true;	}
		bool OnLoadProgress(int64_t, int64_t) override					{ return true;	}
		bool OnSaveProgress(int64_t, int64_t) override					{ ++nProgress; return !bCancel;	}
		void ShowPopup(wxWindow&, wxMenu&) override						{}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CTestUi::AskSaveFile
		// [機能]	渡された値を記録して、指定しておいた保存先を返す
		// [引数]	strTitle	: 画面の題
		//			strDir		: 最初のフォルダー
		//			strName		: 最初のファイル名
		//			nFilter		: 最初のフィルターの番号。nChoose が 0 以上なら、その値に変える
		// [戻値]	strSavePath。空は取消
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		wxString AskSaveFile(wxWindow*, const wxString& strTitle, const wxString&, const wxString& strDir,
			const wxString& strName, int& nFilter) override
		{
			++nAskFile;
			strAskTitle		= strTitle;
			strAskDir		= strDir;
			strAskName		= strName;
			nAskFilter		= nFilter;
			if (nChoose >= 0)
			{
				nFilter = nChoose;
			}
			return strSavePath;
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CTestUi::ShowModal
		// [機能]	「計測周波数の設定」に値を入れて OK を押す
		// [引数]	dlg	: 開く画面
		// [戻値]	wxID_OK:閉じられた、wxID_CANCEL:部品がないか、知らせが出て閉じない
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		int ShowModal(wxDialog& dlg) override
		{
			++nModal;
			wxChoice*	pUnit	= static_cast<wxChoice*>(dlg.FindWindow(CMeasFreqDlg::ID_UNIT));
			wxTextCtrl*	pFreq	= static_cast<wxTextCtrl*>(dlg.FindWindow(CMeasFreqDlg::ID_FREQ));
			if (!pUnit || !pFreq)
			{
				return wxID_CANCEL;
			}
			const size_t	nBefore	= astrMessage.size();
			strShownFreq = pFreq->GetValue();
			pUnit->SetSelection(nUnit);
			pFreq->ChangeValue(strFreq);
			wxCommandEvent	event(wxEVT_BUTTON, wxID_OK);
			event.SetEventObject(dlg.FindWindow(wxID_OK));
			dlg.GetEventHandler()->ProcessEvent(event);
			// モーダルでないので戻値は設定されない。知らせがなければ閉じられた
			return astrMessage.size() == nBefore ? wxID_OK : wxID_CANCEL;
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CTestUi::Clear
		// [機能]	記録と指定の一部を初期値に戻す
		// [引数]	なし
		// [戻値]	なし
		// [備考]	nAnswer、bYes、strSavePath などは変えない
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void Clear()
		{
			astrMessage.clear();
			astrConfirm.clear();
			nAskSave = nAskFile = 0;
			bCancel = false;
			nChoose = -1;
		}

		wxArrayString	astrMessage, astrConfirm;																		// 出た知らせと、確認の文
		wxString		strClip, strSavePath, strAskTitle, strAskDir, strAskName, strFreq, strShownFreq;				// クリップボード、保存先、保存の画面に渡された値、周波数の入力値と表示値
		int				nAnswer = wxCANCEL, nAskSave = 0, nAskFile = 0, nAskFilter = -1, nChoose = -1, nProgress = 0;	// 保存の確認の答えと、各画面の回数など。nChoose は -1 なら変えない
		int				nModal = 0, nUnit = 3;																			// 周波数の画面の回数と、選ぶ単位の番号
		bool			bYes = false, bCancel = false;																	// はい・いいえの答えと、保存の中止
	};

	CTestUi		s_ui;
	fs::path	s_dir;			// 作業用の一時フォルダー
	int			s_nCopy	= 0;	// NewDir で作ったフォルダーの数

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	J
	// [機能]	UTF-8 の文字列を wxString にする
	// [引数]	psz	: UTF-8 の文字列
	// [戻値]	変換した文字列
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString J(const char* psz)				{ return wxString::FromUTF8(psz);					}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	NewDir
	// [機能]	一時フォルダーの中に、新しいフォルダーを作る
	// [引数]	なし
	// [戻値]	作ったフォルダー
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	fs::path NewDir()
	{
		const fs::path	dir	= s_dir / std::to_string(++s_nCopy);
		fs::create_directories(dir);
		return dir;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MakeTmd
	// [機能]	新しいフォルダーに、10Hz の試験用データ t.tmd を作る
	//			値は (i+ch*7)%1000。タグ名は T1、T2、…
	// [引数]	nChannels	: チャンネル数。3 以上
	//			nSteps		: ステップ数
	// [戻値]	作ったファイルのパス
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString MakeTmd(int nChannels, int nSteps)
	{
		std::vector<HSS_TMD_DATAINFO>	info;
		std::vector<std::string>		astrTag;
		for (int i = 0; i < nChannels; ++i)
		{
			astrTag.push_back("T" + std::to_string(i + 1));
		}
		for (int i = 0; i < nChannels; ++i)
		{
			info.push_back(HsTestInfo(astrTag[static_cast<size_t>(i)].c_str(), 0.0f, 1000.0f));
		}
		std::vector<uint16_t>	data;
		for (int i = 0; i < nSteps; ++i)
		{
			for (int c = 0; c < nChannels; ++c)
			{
				data.push_back(static_cast<uint16_t>((i + c * 7) % 1000));
			}
		}
		const fs::path	dir	= NewDir();
		CHsDataMF		mf;
		HS_CHECK(HsTestLoadU16(mf, dir, info, data));
		return ToWx(dir / "t.tmd");
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Bytes
	// [機能]	ファイルの全部を読む
	// [引数]	strPath	: ファイルのパス
	// [戻値]	ファイルの内容
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string Bytes(const wxString& strPath)
	{
		return ReadAll(ToPath(strPath));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Grid
	// [機能]	情報の画面の表を返す
	// [引数]	frame	: メイン画面
	//			nPage	: ページの番号(INFO_FILE など)
	// [戻値]	そのページの表
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxGrid& Grid(CMainFrame& frame, int nPage)
	{
		return frame.GetInfo().GetGrid(nPage).GetGrid();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Cell
	// [機能]	情報の画面の表のセルの文字を返す
	// [引数]	frame	: メイン画面
	//			nPage	: ページの番号
	//			nRow	: 行
	//			nCol	: 列
	// [戻値]	セルの文字
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString Cell(CMainFrame& frame, int nPage, int nRow, int nCol)
	{
		return Grid(frame, nPage).GetCellValue(nRow, nCol);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Edit
	// [機能]	セルの入力欄を開いて、値を入れて確定する
	// [引数]	frame	: メイン画面
	//			nPage	: ページの番号
	//			nRow	: 行
	//			nCol	: 列
	//			str		: 入れる文字列
	// [戻値]	true:成功、false:編集できないセルか、文字の入力欄でない
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool Edit(CMainFrame& frame, int nPage, int nRow, int nCol, const wxString& str)
	{
		// セルを選ぶ-------------------------------------------------------------------------------
		frame.GetInfo().SelectPage(nPage);
		wxGrid&	grid	= Grid(frame, nPage);
		grid.SetGridCursor(nRow, nCol);
		if (grid.IsReadOnly(nRow, nCol))
		{
			return false;
		}
		// 入力欄の取得-----------------------------------------------------------------------------
		grid.EnableCellEditControl(true);
		wxGridCellEditor*	pEditor	= grid.GetCellEditor(nRow, nCol);
		wxTextCtrl*			pText	= wxDynamicCast(pEditor->GetWindow(), wxTextCtrl);
		pEditor->DecRef();
		if (!pText)
		{
			return false;
		}
		// 値を入れて確定する-----------------------------------------------------------------------
		pText->SetValue(str);
		grid.DisableCellEditControl();
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	GridKey
	// [機能]	表にキーを押すイベントを送る
	// [引数]	frame	: メイン画面
	//			nPage	: ページの番号
	//			nKey	: キーコード
	//			bCtrl	: true:Ctrl を押している
	//			bShift	: true:Shift を押している
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void GridKey(CMainFrame& frame, int nPage, int nKey, bool bCtrl = false, bool bShift = false)
	{
		wxGrid&		grid	= Grid(frame, nPage);
		wxKeyEvent	event(wxEVT_KEY_DOWN);
		event.SetEventObject(&grid);
		event.m_keyCode = nKey;
		event.SetControlDown(bCtrl);
		event.SetShiftDown(bShift);
		grid.GetEventHandler()->ProcessEvent(event);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Field
	// [機能]	保存の情報ページの入力欄を返す
	// [引数]	frame	: メイン画面
	//			nId		: 部品の ID
	// [戻値]	入力欄
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxTextCtrl* Field(CMainFrame& frame, int nId)
	{
		return static_cast<wxTextCtrl*>(frame.GetInfo().GetSavePage().FindWindow(nId));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Enter
	// [機能]	保存の情報ページの入力欄に値を入れて、Enter を押す
	// [引数]	frame	: メイン画面
	//			nId		: 部品の ID
	//			str		: 入れる文字列
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Enter(CMainFrame& frame, int nId, const wxString& str)
	{
		wxTextCtrl*	pText	= Field(frame, nId);
		pText->SetValue(str);
		wxCommandEvent	event(wxEVT_TEXT_ENTER, nId);
		event.SetEventObject(pText);
		pText->GetEventHandler()->ProcessEvent(event);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Choose
	// [機能]	保存の情報ページの選択欄で、項目を選ぶ
	// [引数]	frame	: メイン画面
	//			nId		: 部品の ID
	//			nIndex	: 選ぶ項目の番号
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Choose(CMainFrame& frame, int nId, int nIndex)
	{
		wxChoice*	pChoice	= static_cast<wxChoice*>(frame.GetInfo().GetSavePage().FindWindow(nId));
		pChoice->SetSelection(nIndex);
		wxCommandEvent	event(wxEVT_CHOICE, nId);
		event.SetEventObject(pChoice);
		pChoice->GetEventHandler()->ProcessEvent(event);
	}

	// 試験=========================================================================================

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestSave
	// [機能]	保存の基本、確認、失敗を確かめる
	// [引数]	frame	: メイン画面
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestSave(CMainFrame& frame)
	{
		CMuFTDRDoc&	doc	= frame.GetDoc();
		// データがないときは、使えないコマンド-----------------------------------------------------
		for (const int nId : { int(wxID_SAVE), int(wxID_SAVEAS), int(ID_SAVE_TEXT), int(ID_SAVE_DISPLAY), int(ID_SET_SAVE_RANGE),
			int(wxID_PASTE) })
		{
			HS_CHECK(!Enabled(frame, nId));
		}
		// データを開いた後と、グラフの画面で使えるコマンド-----------------------------------------
		const wxString	strFile	= MakeTmd(3, 1000);
		HS_CHECK(frame.OpenFile(strFile));
		HS_CHECK(Enabled(frame, wxID_SAVE) && Enabled(frame, wxID_SAVEAS) && Enabled(frame, ID_SAVE_TEXT));
		HS_CHECK(!Enabled(frame, ID_SAVE_DISPLAY) && !Enabled(frame, ID_SET_SAVE_RANGE));
		frame.SwitchView(VIEW_GRAPH);
		HS_CHECK(Enabled(frame, ID_SAVE_DISPLAY) && Enabled(frame, ID_SET_SAVE_RANGE));
		frame.SwitchView(VIEW_INFO);

		// 失われるものがなければ、確認なしで置き換える。内容はコアの出力と同じ---------------------
		s_ui.Clear();
		const wxString	strExpect	= ToWx(NewDir() / "e.tmd");
		{
			CHsDataMF	data;
			HS_CHECK(Load(data, strFile));
			HS_CHECK(HsSaveTmd(data, strExpect.utf8_str(), HsTmdSaveOption()) == EHsSaveResult::Ok);
		}
		Menu(frame, wxID_SAVE);
		HS_CHECK(s_ui.astrConfirm.empty() && s_ui.astrMessage.empty() && s_ui.nAskFile == 0);
		HS_CHECK(Bytes(strFile) == Bytes(strExpect));

		// 範囲を絞ると確認する。断ると元のファイルは変わらない-------------------------------------
		const std::string	before	= Bytes(strFile);
		doc.SaveRange().SetDataRange(doc.GetData(), 100, 200);
		s_ui.bYes = false;
		HS_CHECK(!frame.Save());
		HS_CHECK(s_ui.astrConfirm.size() == 1 && s_ui.astrConfirm[0].Contains(J("範囲外のデータ")));
		HS_CHECK(Bytes(strFile) == before);
		// 「名前を付けて保存」で同じファイルを選んでも確認する
		s_ui.Clear();
		s_ui.strSavePath	= strFile;
		s_ui.nChoose		= 0;
		HS_CHECK(!frame.SaveAs());
		HS_CHECK(s_ui.strAskTitle == J("バイナリファイルで保存") && s_ui.strAskName == "t.tmd");
		HS_CHECK(s_ui.astrConfirm.size() == 1 && Bytes(strFile) == before);
		// 別のファイルなら確認しない。パス、タイトル、履歴、INI が変わる
		s_ui.Clear();
		const wxString	strPart	= ToWx(NewDir() / "part");
		s_ui.strSavePath	= strPart;
		s_ui.nChoose		= 2;
		HS_CHECK(frame.SaveAs());
		HS_CHECK(s_ui.astrConfirm.empty());
		HS_CHECK(ToWx(doc.GetPath()) == strPart + ".tmd");
		HS_CHECK(frame.GetTitle() == "part.tmd - MuFTDR2");
		HS_CHECK(doc.GetData().GetCompressType() == HS_TMD_COMPRESS_NIFSQ8);
		HS_CHECK(frame.GetSettings().m_nSaveFilter == 3);
		HS_CHECK(frame.GetSettings().GetHistory(HISTORY_DATA)[0] == strPart + ".tmd");
		CHsDataMF	part;
		HS_CHECK(Load(part, strPart + ".tmd") && part.GetAbsSteps() == 100 && part.GetCompressType() == HS_TMD_COMPRESS_NIFSQ8);
		// INI に書いた値を読み直す
		CAppSettings	settings(ToWx(s_dir / "test.ini"));
		HS_CHECK(settings.m_nSaveFilter == 3 && !settings.m_strLastSave.empty());

		// BLOSC2 と無圧縮。番号は INI に残り、「保存」でも方式と文字コードを保つ---------------------
		for (const int nChoose : { 0, 1 })
		{
			const EHsTmdMagic	eMagic		= nChoose == 0 ? EHsTmdMagic::Mk3 : EHsTmdMagic::Mk1;
			const int32_t		nCompress	= nChoose == 0 ? HS_TMD_COMPRESS_BLOSC2 : HS_TMD_COMPRESS_NONE;
			const wxString		strFast	= ToWx(NewDir() / "fast.tmd");
			HS_CHECK(frame.OpenFile(strFile));
			s_ui.Clear();
			s_ui.strSavePath	= strFast;
			s_ui.nChoose		= nChoose;
			HS_CHECK(frame.SaveAs() && s_ui.astrConfirm.empty() && s_ui.astrMessage.empty());
			HS_CHECK(frame.GetSettings().m_nSaveFilter == nChoose + 1);
			HS_CHECK(CAppSettings(ToWx(s_dir / "test.ini")).m_nSaveFilter == nChoose + 1);
			HS_CHECK(frame.OpenFile(strFast) && Edit(frame, INFO_FILE, 10, 1, "again"));
			HS_CHECK(frame.Save() && s_ui.astrMessage.empty());
			CHsDataMF	fast;
			HS_CHECK(Load(fast, strFast) && fast.GetCompressType() == nCompress && fast.GetMagicType() == eMagic);
			HS_CHECK(fast.GetRawSize() == doc.GetData().GetRawSize()
				&& std::memcmp(fast.GetRawData(), doc.GetData().GetRawData(), static_cast<size_t>(fast.GetRawSize())) == 0);
		}

		// 保存しないチャンネルがあるときも確認する-------------------------------------------------
		HS_CHECK(frame.OpenFile(strFile));
		doc.SetChannelSave(1, false);
		HS_CHECK(!doc.IsModified());
		s_ui.Clear();
		HS_CHECK(!frame.Save() && s_ui.astrConfirm.size() == 1 && s_ui.astrConfirm[0].Contains(J("保存しないチャンネル")));
		HS_CHECK(Bytes(strFile) == before);
		s_ui.Clear();
		s_ui.bYes = true;
		HS_CHECK(frame.Save());
		s_ui.bYes = false;
		CHsDataMF	two;
		HS_CHECK(Load(two, strFile) && two.GetChannels() == 2);

		// 失敗の理由。中止は失敗と区別する---------------------------------------------------------
		const wxString	strRo	= MakeTmd(3, 100);
		HS_CHECK(frame.OpenFile(strRo));
		const std::string	ro	= Bytes(strRo);
		// 読取り専用
		fs::permissions(ToPath(strRo), kWrite, fs::perm_options::remove);
		s_ui.Clear();
		HS_CHECK(!frame.Save() && s_ui.astrMessage.size() == 1 && s_ui.astrMessage[0].Contains(J("置き換えられません")));
		fs::permissions(ToPath(strRo), kWrite, fs::perm_options::add);
		HS_CHECK(Bytes(strRo) == ro);
		// 中止
		s_ui.Clear();
		s_ui.bCancel = true;
		HS_CHECK(!frame.Save() && s_ui.astrMessage.size() == 1 && s_ui.astrMessage[0].Contains(J("中止")));
		HS_CHECK(Bytes(strRo) == ro);
		// 保存するチャンネルがない
		s_ui.Clear();
		for (int i = 0; i < 3; ++i)
		{
			doc.SetChannelSave(i, false);
		}
		s_ui.bYes = true;
		HS_CHECK(!frame.Save() && s_ui.astrMessage.size() == 1 && s_ui.astrMessage[0].Contains(J("チャンネルがありません")));
		s_ui.bYes = false;
		HS_CHECK(Bytes(strRo) == ro);

		// 途中で切れたファイル---------------------------------------------------------------------
		const wxString	strCut	= MakeTmd(3, 100);
		fs::resize_file(ToPath(strCut), fs::file_size(ToPath(strCut)) - 30);
		s_ui.Clear();
		HS_CHECK(frame.OpenFile(strCut));
		const std::string	cut	= Bytes(strCut);
		s_ui.Clear();
		HS_CHECK(!frame.Save() && s_ui.astrConfirm.size() == 1 && s_ui.astrConfirm[0].Contains(J("途中で切れている")));
		HS_CHECK(Bytes(strCut) == cut);

		// 拡張子が tmd でなければ、BLOSC2 を選んだ「名前を付けて保存」になる------------------------
		const wxString	strDat	= ToWx(NewDir() / "a.dat");
		fs::copy_file(ToPath(strRo), ToPath(strDat));
		HS_CHECK(frame.OpenFile(strDat));
		s_ui.Clear();
		s_ui.strSavePath.clear();
		HS_CHECK(!frame.Save() && s_ui.nAskFile == 1 && s_ui.nAskFilter == 0);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestUtf8
	// [機能]	UTF-8 の文字と、保存で失われる文字の扱いを確かめる
	// [引数]	frame	: メイン画面
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestUtf8(CMainFrame& frame)
	{
		CMuFTDRDoc&		doc		= frame.GetDoc();
		const wxString	strFile	= MakeTmd(3, 100);
		HS_CHECK(frame.OpenFile(strFile));
		// 失われる文字があれば確認し、断ると保存しない---------------------------------------------
		HS_CHECK(Edit(frame, INFO_FILE, 9, 1, J("caf\xC3\xA9 計測")));
		HS_CHECK(doc.IsModified());
		const std::string	before	= Bytes(strFile);
		s_ui.Clear();
		s_ui.bYes = false;
		HS_CHECK(!frame.Save() && s_ui.astrConfirm.size() == 1 && s_ui.astrConfirm[0].Contains(J("コメント1")));
		HS_CHECK(Bytes(strFile) == before && doc.IsModified());

		// UTF-8 の形式で保存して開き直す-----------------------------------------------------------
		s_ui.Clear();
		const wxString	strUtf	= ToWx(NewDir() / "u.tmd");
		s_ui.strSavePath	= strUtf;
		s_ui.nChoose		= 0;
		HS_CHECK(frame.SaveAs() && s_ui.astrConfirm.empty() && !doc.IsModified());
		HS_CHECK(frame.GetSettings().m_nSaveFilter == 1);
		HS_CHECK(frame.OpenFile(strUtf));
		HS_CHECK(doc.GetData().GetMagicType() == EHsTmdMagic::Mk3);
		HS_CHECK(Cell(frame, INFO_FILE, 9, 1) == J("caf\xC3\xA9 計測"));
		// 「保存」は UTF-8 のまま------------------------------------------------------------------
		HS_CHECK(Edit(frame, INFO_FILE, 10, 1, J("二行目 \xC3\xA9")));
		s_ui.Clear();
		HS_CHECK(frame.Save() && s_ui.astrConfirm.empty());
		CHsDataMF	data;
		HS_CHECK(Load(data, strUtf) && data.GetMagicType() == EHsTmdMagic::Mk3);
		HS_CHECK(ToWx(data.GetComment(1)) == J("二行目 \xC3\xA9"));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestModified
	// [機能]	変更フラグと、変更を失う前の確認を確かめる
	// [引数]	frame	: メイン画面
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestModified(CMainFrame& frame)
	{
		CMuFTDRDoc&		doc		= frame.GetDoc();
		const wxString	strA	= MakeTmd(3, 100);
		const wxString	strB	= MakeTmd(3, 200);
		HS_CHECK(frame.OpenFile(strB));
		HS_CHECK(frame.OpenFile(strA));
		const std::string	before	= Bytes(strA);
		// 同じ内容の入力と、演算やページ3、4の設定では立てない-------------------------------------
		HS_CHECK(Edit(frame, INFO_CHANNEL, 1, 2, "T1"));
		doc.SetChannelSave(0, false);
		doc.SetChannelSave(0, true);
		Choose(frame, CSaveInfoPage::ID_DELIMITER, 0);
		Choose(frame, CSaveInfoPage::ID_DELIMITER, 1);
		HS_CHECK(!doc.IsModified() && !frame.GetTitle().EndsWith(" *"));
		HS_CHECK(Edit(frame, INFO_CHANNEL, 1, 2, "name"));
		HS_CHECK(doc.IsModified() && frame.GetTitle() == "t.tmd - MuFTDR2 *");

		// キャンセル-------------------------------------------------------------------------------
		s_ui.Clear();
		s_ui.nAnswer = wxCANCEL;
		HS_CHECK(!frame.OpenFile(strB) && s_ui.nAskSave == 1);
		HS_CHECK(ToWx(doc.GetPath()) == strA && doc.IsModified());
		Menu(frame, ID_FILE_REOPEN);
		HS_CHECK(s_ui.nAskSave == 2 && doc.IsModified());
		// 最近使ったファイルでは、取り消しても履歴に残る
		const size_t	nHistory	= frame.GetSettings().GetHistory(HISTORY_DATA).size();
		frame.OpenHistory(HISTORY_DATA, 1);
		HS_CHECK(s_ui.nAskSave == 3 && frame.GetSettings().GetHistory(HISTORY_DATA).size() == nHistory);
		// 終了
		HS_CHECK(!frame.Close() && s_ui.nAskSave == 4);
		// 保存の失敗と中止は、元の操作もやめる-----------------------------------------------------
		s_ui.nAnswer = wxYES;
		fs::permissions(ToPath(strA), kWrite, fs::perm_options::remove);
		HS_CHECK(!frame.OpenFile(strB) && ToWx(doc.GetPath()) == strA && doc.IsModified());
		fs::permissions(ToPath(strA), kWrite, fs::perm_options::add);
		s_ui.bCancel = true;
		HS_CHECK(!frame.OpenFile(strB) && doc.IsModified());
		s_ui.bCancel = false;
		HS_CHECK(Bytes(strA) == before);
		// 保存しない-------------------------------------------------------------------------------
		s_ui.nAnswer = wxNO;
		HS_CHECK(frame.OpenFile(strB) && !doc.IsModified() && frame.GetTitle() == "t.tmd - MuFTDR2");
		HS_CHECK(Bytes(strA) == before);
		// 保存する---------------------------------------------------------------------------------
		HS_CHECK(frame.OpenFile(strA));
		HS_CHECK(Edit(frame, INFO_FILE, 8, 1, "device"));
		s_ui.Clear();
		s_ui.nAnswer = wxYES;
		HS_CHECK(frame.OpenFile(strB) && s_ui.nAskSave == 1 && !doc.IsModified());
		CHsDataMF	data;
		HS_CHECK(Load(data, strA) && ToWx(data.GetDeviceName()) == "device");
		s_ui.nAnswer = wxCANCEL;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestEdit
	// [機能]	ページ1、2の編集、拡張編集モード、周波数の設定を確かめる
	// [引数]	frame	: メイン画面
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestEdit(CMainFrame& frame)
	{
		CMuFTDRDoc&		doc		= frame.GetDoc();
		const wxString	strFile	= MakeTmd(3, 1000);
		s_ui.nAnswer = wxNO;
		HS_CHECK(frame.OpenFile(strFile));
		s_ui.nAnswer = wxCANCEL;
		// ページ1は、7～12 行だけ編集できる--------------------------------------------------------
		for (int nRow = 1; nRow <= 6; ++nRow)
		{
			HS_CHECK(Grid(frame, INFO_FILE).IsReadOnly(nRow, 1));
		}
		for (int nRow = 7; nRow <= 12; ++nRow)
		{
			HS_CHECK(Edit(frame, INFO_FILE, nRow, 1, wxString::Format("v%d", nRow)));
			HS_CHECK(Cell(frame, INFO_FILE, nRow, 1) == wxString::Format("v%d", nRow));
		}
		HS_CHECK(ToWx(doc.GetData().GetStartTimeText()) == "v7" && ToWx(doc.GetData().GetComment(3)) == "v12");

		// ページ2の編集できる列と、データへの反映--------------------------------------------------
		frame.GetInfo().SelectPage(INFO_CHANNEL);
		HS_CHECK(Grid(frame, INFO_CHANNEL).IsReadOnly(1, 0) && Grid(frame, INFO_CHANNEL).IsReadOnly(1, 5));
		HS_CHECK(Grid(frame, INFO_CHANNEL).IsReadOnly(1, 10) && Grid(frame, INFO_CHANNEL).IsReadOnly(1, 11));
		const char*	apsz[]	= { nullptr, "dev", "data", "tag", "V", nullptr, "1", "1001", "5", "2005", nullptr, nullptr, "2", "0.5" };
		for (const int nCol : { 1, 2, 3, 4, 6, 7, 8, 9, 12, 13 })
		{
			HS_CHECK(Edit(frame, INFO_CHANNEL, 1, nCol, apsz[nCol]));
			HS_CHECK(Cell(frame, INFO_CHANNEL, 1, nCol) == apsz[nCol]);
		}
		const CHsScaleData&	ch	= doc.GetData().GetChannel(0);
		HS_CHECK(ch.GetMin() == 1.0f && ch.GetMax() == 1001.0f && ch.GetDigit() == 2 && ch.GetDelay() == 0.5f);
		HS_CHECK(doc.GetCfg()[1].m_dFrom == 0.0 && doc.GetCfg()[1].m_dTo == 2500.0 && doc.GetCfg()[1].m_nDigit == 2);
		HS_CHECK(doc.GetData().GetSteps() == 995);
		// 長すぎる文字列は無視する。数値でない入力は0
		HS_CHECK(Edit(frame, INFO_CHANNEL, 1, 4, "0123456789012345"));
		HS_CHECK(Cell(frame, INFO_CHANNEL, 1, 4) == "V");
		HS_CHECK(Edit(frame, INFO_CHANNEL, 2, 8, "abc") && doc.GetData().GetChannel(1).GetZero() == 0.0f);
		// 軸スケールをホールドしていれば、範囲は変えない
		doc.SetLockScale(true);
		HS_CHECK(Edit(frame, INFO_CHANNEL, 1, 9, "3000") && doc.GetCfg()[1].m_dTo == 2500.0);
		doc.SetLockScale(false);
		// ページを表示し直すと、軸の範囲が戻る(旧版と同じ)
		frame.GetInfo().SelectPage(INFO_FILE);
		frame.GetInfo().SelectPage(INFO_CHANNEL);
		HS_CHECK(doc.GetCfg()[1].m_dTo == 3000.0);

		// 拡張編集モード---------------------------------------------------------------------------
		Menu(frame, ID_ADVANCED_EDIT);
		HS_CHECK(frame.IsAdvancedEdit());
		HS_CHECK(Edit(frame, INFO_CHANNEL, 1, 10, "2") && Edit(frame, INFO_CHANNEL, 1, 11, "3"));
		HS_CHECK(doc.GetData().GetChannel(0).GetSlope() == 2.0f && doc.GetData().GetChannel(0).GetOffset() == 3.0f);
		Capture(frame, "info2_advanced");
		frame.GetInfo().SelectPage(INFO_FILE);
		Capture(frame, "info1_advanced");
		// 周波数のセルをダブルクリックすると設定画面-----------------------------------------------
		wxGrid&	grid	= Grid(frame, INFO_FILE);
		s_ui.nUnit		= 3;
		s_ui.strFreq	= "20";
		wxGridEvent	event(grid.GetId(), wxEVT_GRID_CELL_LEFT_DCLICK, &grid, 6, 1);
		grid.GetEventHandler()->ProcessEvent(event);
		HS_CHECK(s_ui.nModal == 1 && s_ui.strShownFreq == "10");
		HS_CHECK(doc.GetData().GetRate() == 20.0f && Cell(frame, INFO_FILE, 6, 1).StartsWith("20"));
		HS_CHECK(doc.GetData().GetSteps() == 990 && doc.GetEnd() <= doc.GetData().GetSteps());
		// 範囲外は閉じない
		s_ui.strFreq = "0";
		s_ui.Clear();
		grid.GetEventHandler()->ProcessEvent(event);
		HS_CHECK(s_ui.astrMessage.size() == 1 && doc.GetData().GetRate() == 20.0f);
		// 通常の編集モードに戻しても、周波数の設定画面は開く
		Menu(frame, ID_ADVANCED_EDIT);
		HS_CHECK(!frame.IsAdvancedEdit() && Grid(frame, INFO_CHANNEL).IsReadOnly(1, 10));
		grid.GetEventHandler()->ProcessEvent(event);
		HS_CHECK(s_ui.nModal == 2);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestPaste
	// [機能]	表への貼り付けと削除を確かめる
	// [引数]	frame	: メイン画面
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestPaste(CMainFrame& frame)
	{
		CMuFTDRDoc&		doc		= frame.GetDoc();
		const wxString	strFile	= MakeTmd(3, 100);
		s_ui.nAnswer = wxNO;
		HS_CHECK(frame.OpenFile(strFile));
		s_ui.nAnswer = wxCANCEL;
		frame.SwitchView(VIEW_INFO);
		frame.GetInfo().SelectPage(INFO_CHANNEL);
		wxGrid&	grid	= Grid(frame, INFO_CHANNEL);
		// タブとカンマで列を分ける。型の列は飛ばす-------------------------------------------------
		grid.ClearSelection();
		grid.SetGridCursor(1, 3);
		grid.SelectBlock(1, 3, 1, 3);
		s_ui.strClip = "tagA\t mm ,999,2\r\ntagB,kg";
		Menu(frame, wxID_PASTE);
		HS_CHECK(Cell(frame, INFO_CHANNEL, 1, 3) == "tagA" && Cell(frame, INFO_CHANNEL, 1, 4) == "mm");
		HS_CHECK(Cell(frame, INFO_CHANNEL, 1, 6) == "2");
		HS_CHECK(Cell(frame, INFO_CHANNEL, 2, 3) == "tagB" && Cell(frame, INFO_CHANNEL, 2, 4) == "kg");
		HS_CHECK(doc.IsModified());
		// Delete は空にする。数値は0---------------------------------------------------------------
		grid.SelectBlock(1, 3, 2, 6);
		GridKey(frame, INFO_CHANNEL, WXK_DELETE);
		HS_CHECK(Cell(frame, INFO_CHANNEL, 2, 3).empty() && Cell(frame, INFO_CHANNEL, 1, 6) == "0");
		HS_CHECK(!Cell(frame, INFO_CHANNEL, 1, 5).empty());
		// Ctrl+X はコピーしてから消す。Shift+Ins は貼り付け----------------------------------------
		grid.SelectBlock(3, 2, 3, 3);
		GridKey(frame, INFO_CHANNEL, 'X', true);
		HS_CHECK(s_ui.strClip.StartsWith("T3\tT3") && Cell(frame, INFO_CHANNEL, 3, 2).empty());
		grid.SelectBlock(3, 2, 3, 2);
		GridKey(frame, INFO_CHANNEL, WXK_INSERT, false, true);
		HS_CHECK(Cell(frame, INFO_CHANNEL, 3, 2) == "T3" && Cell(frame, INFO_CHANNEL, 3, 3) == "T3");
		// ページ1----------------------------------------------------------------------------------
		frame.GetInfo().SelectPage(INFO_FILE);
		wxGrid&	file	= Grid(frame, INFO_FILE);
		file.ClearSelection();
		file.SelectBlock(9, 1, 9, 1);
		s_ui.strClip = "one\ntwo\n\nfour";
		Menu(frame, wxID_PASTE);
		HS_CHECK(Cell(frame, INFO_FILE, 9, 1) == "one" && Cell(frame, INFO_FILE, 10, 1) == "two");
		HS_CHECK(Cell(frame, INFO_FILE, 12, 1) == "four");
		// 編集できないセルからは貼り付けない
		file.ClearSelection();
		file.SelectBlock(2, 1, 2, 1);
		Menu(frame, wxID_PASTE);
		HS_CHECK(Cell(frame, INFO_FILE, 9, 1) == "one");
		s_ui.nAnswer = wxNO;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestSaveInfo
	// [機能]	ページ3(保存の設定)と4(チャンネルごとの保存の設定)を確かめる
	// [引数]	frame	: メイン画面
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestSaveInfo(CMainFrame& frame)
	{
		CMuFTDRDoc&		doc		= frame.GetDoc();
		const wxString	strFile	= MakeTmd(3, 1000);
		s_ui.nAnswer = wxNO;
		HS_CHECK(frame.OpenFile(strFile));
		s_ui.nAnswer = wxCANCEL;
		frame.SwitchView(VIEW_INFO);
		frame.GetInfo().SelectPage(INFO_SAVE);
		// 表のないページのコピーと貼り付け---------------------------------------------------------
		Menu(frame, wxID_COPY);			// 表のないページ
		Menu(frame, ID_COPY_ALL);
		HS_CHECK(!Enabled(frame, wxID_PASTE) || dynamic_cast<wxTextEntry*>(wxWindow::FindFocus()));
		// 最初の状態-------------------------------------------------------------------------------
		using P3 = CSaveInfoPage;
		HS_CHECK(Field(frame, P3::ID_TEXT_PATH)->GetValue().EndsWith("t.csv"));
		for (int i = 0; i < 6; ++i)
		{
			HS_CHECK(!Field(frame, P3::ID_FROM + i)->IsEnabled());
		}
		HS_CHECK(Field(frame, P3::ID_STEP)->IsEnabled() && !Field(frame, P3::ID_STEP + 1)->IsEnabled());

		// データ数での指定。入力中に他の列を換算する-----------------------------------------------
		Choose(frame, P3::ID_RANGE_MODE, static_cast<int>(EHsRangeMode::DataNum));
		HS_CHECK(Field(frame, P3::ID_FROM + 1)->IsEnabled() && !Field(frame, P3::ID_FROM)->IsEnabled());
		Field(frame, P3::ID_FROM + 1)->SetValue("100");
		HS_CHECK(Field(frame, P3::ID_FROM + 2)->GetValue() == "10");
		Enter(frame, P3::ID_FROM + 1, "100");
		Enter(frame, P3::ID_TO + 1, "300");
		HS_CHECK(Field(frame, P3::ID_FROM + 2)->GetValue() == "10" && Field(frame, P3::ID_TO + 2)->GetValue() == "30");
		int64_t	nStart = 0, nEnd = 0;
		doc.SaveRange().GetPositions(doc.GetData(), nStart, nEnd);
		HS_CHECK(nStart == 100 && nEnd == 300);
		// ％での指定と、間隔、デリミタ、保存時間---------------------------------------------------
		Choose(frame, P3::ID_RANGE_MODE, static_cast<int>(EHsRangeMode::Percent));
		HS_CHECK(Field(frame, P3::ID_FROM)->IsEnabled());
		Enter(frame, P3::ID_FROM, "50");
		Enter(frame, P3::ID_TO, "200");		// ％の終了は100まで
		HS_CHECK(Field(frame, P3::ID_TO)->GetValue() == "100");
		Choose(frame, P3::ID_STEP_MODE, 1);
		HS_CHECK(!Field(frame, P3::ID_STEP)->IsEnabled() && Field(frame, P3::ID_STEP + 1)->IsEnabled());
		Enter(frame, P3::ID_STEP + 1, "0.5");
		HS_CHECK(doc.SaveRange().GetStep() == 5 && Field(frame, P3::ID_STEP)->GetValue() == "5");
		Choose(frame, P3::ID_DELIMITER, 0);
		Choose(frame, P3::ID_START_TIME, 1);
		HS_CHECK(doc.GetDelimiter() == 0 && doc.IsSaveFromZero() && !doc.IsModified());
		Capture(frame, "info3");
		Choose(frame, P3::ID_RANGE_MODE, static_cast<int>(EHsRangeMode::Time));
		Capture(frame, "info3_time");

		// 開き直すと範囲と間隔は初期値。デリミタと保存時間は保つ-----------------------------------
		frame.GetDoc().Clear();		// 同じファイルは読み直さないので、閉じてから開く
		HS_CHECK(frame.OpenFile(strFile));
		HS_CHECK(doc.SaveRange().GetRangeMode() == EHsRangeMode::All && doc.SaveRange().GetStep() == 1);
		HS_CHECK(doc.GetDelimiter() == 0 && doc.IsSaveFromZero());
		Choose(frame, P3::ID_DELIMITER, 1);
		Choose(frame, P3::ID_START_TIME, 0);

		// 現在表示範囲を保存設定-------------------------------------------------------------------
		frame.SwitchView(VIEW_GRAPH);
		doc.SetRange(100, 400);
		Menu(frame, ID_SET_SAVE_RANGE);
		doc.SaveRange().GetPositions(doc.GetData(), nStart, nEnd);
		HS_CHECK(doc.SaveRange().GetRangeMode() == EHsRangeMode::DataNum && nStart == 100 && nEnd == 401);		// 右端の点を含む
		// 遅れのあるデータ。範囲は遅れの分を広げるが、テキスト保存は画面に見えている範囲-----------
		doc.EditChannelInfo(1, EHsChannelItem::Delay, "0.5");
		doc.SetModified(false);
		HS_CHECK(doc.GetData().GetChannel(1).GetDelay() == 0.5f);
		doc.SetRange(100, 400);
		Menu(frame, ID_SET_SAVE_RANGE);
		doc.SaveRange().GetPositions(doc.GetData(), nStart, nEnd);
		HS_CHECK(nStart == 100 && nEnd == 406);
		doc.SaveRange().GetPositions(doc.GetData(), nStart, nEnd, true);
		HS_CHECK(nStart == 100 && nEnd == 401);
		s_ui.Clear();
		s_ui.bYes			= true;
		s_ui.strSavePath	= ToWx(NewDir() / "view.txt");
		Menu(frame, ID_SAVE_TEXT);
		{
			const std::string	text	= Bytes(s_ui.strSavePath);
			HS_CHECK(std::count(text.begin(), text.end(), '\n') == 3 + 301);		// 見出し3行と画面の301点
		}
		frame.SwitchView(VIEW_INFO);

		// ページ4----------------------------------------------------------------------------------
		frame.GetInfo().SelectPage(INFO_SAVE_CHANNEL);
		wxGrid&	grid	= Grid(frame, INFO_SAVE_CHANNEL);
		for (int nCol = 0; nCol < 8; ++nCol)
		{
			HS_CHECK(grid.IsReadOnly(1, nCol) == (nCol != 6 && nCol != 7));
		}
		HS_CHECK(Cell(frame, INFO_SAVE_CHANNEL, 1, 4) == "1");
		// チェックは左の四角の中のクリックだけで切り替わる(旧版と同じ)
		const wxRect	cell	= grid.CellToRect(2, 4);
		const wxPoint	at		= grid.CalcScrolledPosition(cell.GetPosition());
		const auto		Click	= [&grid, at, cell](int x)
		{
			wxGridEvent	click(grid.GetId(), wxEVT_GRID_CELL_LEFT_CLICK, &grid, 2, 4, at.x + x, at.y + cell.height / 2);
			grid.GetEventHandler()->ProcessEvent(click);
		};
		Click(cell.width - 2);
		HS_CHECK(doc.GetData().GetChannel(1).IsSave() && Cell(frame, INFO_SAVE_CHANNEL, 2, 4) == "1");
		Click(grid.FromDIP(12));
		HS_CHECK(!doc.GetData().GetChannel(1).IsSave() && Cell(frame, INFO_SAVE_CHANNEL, 2, 4) == "0");
		// 削除と、前後に付ける文字の編集-----------------------------------------------------------
		grid.SelectBlock(1, 4, 3, 4);		// チェックの列は削除で変わらない
		GridKey(frame, INFO_SAVE_CHANNEL, WXK_DELETE);
		HS_CHECK(doc.GetData().GetChannel(0).IsSave() && !doc.GetData().GetChannel(1).IsSave());
		HS_CHECK(Edit(frame, INFO_SAVE_CHANNEL, 1, 6, "<") && Edit(frame, INFO_SAVE_CHANNEL, 1, 7, J(">後")));
		HS_CHECK(ToWx(doc.GetData().GetChannel(0).GetPreString()) == "<");
		HS_CHECK(ToWx(doc.GetData().GetChannel(0).GetPostString()) == J(">後"));
		HS_CHECK(!doc.IsModified());
		Capture(frame, "info4");
		frame.GetInfo().SelectPage(INFO_FILE);
		Capture(frame, "info1");
		frame.GetInfo().SelectPage(INFO_CHANNEL);
		Capture(frame, "info2");
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ClickCell
	// [機能]	セルの中央のクリックを表に通知する
	//			通知の座標は、表の部品の中の座標(表はスクロールしていないこと)
	// [引数]	grid	: 対象の表
	//			type	: 通知の種類
	//			nRow	: 行
	//			nCol	: 列
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void ClickCell(wxGrid& grid, wxEventType type, int nRow, int nCol)
	{
		const wxRect	cell	= grid.CellToRect(nRow, nCol);
		const wxPoint	at(cell.x + cell.width / 2, cell.y + cell.height / 2);
		wxGridEvent		event(grid.GetId(), type, &grid, nRow, nCol, at.x, at.y);
		grid.GetEventHandler()->ProcessEvent(event);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Selected
	// [機能]	選択が、指定の矩形1つだけかを調べる
	// [引数]	grid	: 対象の表
	//			nRow0	: 上の行
	//			nCol0	: 左の列
	//			nRow1	: 下の行
	//			nCol1	: 右の列
	// [戻値]	true:一致
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool Selected(wxGrid& grid, int nRow0, int nCol0, int nRow1, int nCol1)
	{
		const wxGridBlocks	blocks	= grid.GetSelectedBlocks();
		auto				it		= blocks.begin();
		return it != blocks.end() && it->GetTopRow() == nRow0 && it->GetLeftCol() == nCol0
			&& it->GetBottomRow() == nRow1 && it->GetRightCol() == nCol1 && ++it == blocks.end();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestTableOperations
	// [機能]	表とタブの操作(旧版と同じ)を確かめる
	// [引数]	frame	: メイン画面
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestTableOperations(CMainFrame& frame)
	{
		const wxString	strFile	= MakeTmd(3, 100);
		s_ui.nAnswer = wxNO;
		HS_CHECK(frame.OpenFile(strFile));
		s_ui.nAnswer = wxCANCEL;
		frame.SwitchView(VIEW_INFO);
		frame.GetInfo().SelectPage(INFO_CHANNEL);
		wxGrid&			grid	= Grid(frame, INFO_CHANNEL);
		CHsLookGrid&	look	= static_cast<CHsLookGrid&>(grid);
		const int		nRows	= grid.GetNumberRows();
		const int		nCols	= grid.GetNumberCols();

		// 現在セルは選択になり、見出しへは移らない-------------------------------------------------
		grid.SetGridCursor(1, 1);
		HS_CHECK(look.HasCursor() && Selected(grid, 1, 1, 1, 1));
		GridKey(frame, INFO_CHANNEL, WXK_LEFT);
		GridKey(frame, INFO_CHANNEL, WXK_UP);
		HS_CHECK(grid.GetGridCursorRow() == 1 && grid.GetGridCursorCol() == 1);
		grid.SetGridCursor(2, 0);
		HS_CHECK(grid.GetGridCursorRow() == 2 && grid.GetGridCursorCol() == 1);
		// 右クリックは現在セルだけを移す
		grid.SetGridCursor(2, 2);
		ClickCell(grid, wxEVT_GRID_CELL_RIGHT_CLICK, 0, 0);
		HS_CHECK(grid.GetGridCursorRow() == 1 && grid.GetGridCursorCol() == 1 && Selected(grid, 2, 2, 2, 2));
		// 見出しのクリックは列、1行、全部を選び、現在セルがなくなる
		ClickCell(grid, wxEVT_GRID_CELL_LEFT_CLICK, 0, 2);
		HS_CHECK(!look.HasCursor() && Selected(grid, 0, 2, nRows - 1, 2));
		GridKey(frame, INFO_CHANNEL, WXK_DOWN);
		HS_CHECK(Selected(grid, 0, 2, nRows - 1, 2));
		ClickCell(grid, wxEVT_GRID_CELL_LEFT_CLICK, 2, 0);
		HS_CHECK(Selected(grid, 2, 0, 2, nCols - 1));
		ClickCell(grid, wxEVT_GRID_CELL_LEFT_CLICK, 0, 0);
		HS_CHECK(Selected(grid, 0, 0, nRows - 1, nCols - 1));

		// チェックは Space で切り替わる------------------------------------------------------------
		frame.GetInfo().SelectPage(INFO_SAVE_CHANNEL);
		Grid(frame, INFO_SAVE_CHANNEL).SetGridCursor(1, 4);
		GridKey(frame, INFO_SAVE_CHANNEL, WXK_SPACE);
		HS_CHECK(Cell(frame, INFO_SAVE_CHANNEL, 1, 4) == "0" && !frame.GetDoc().GetData().GetChannel(0).IsSave());
		GridKey(frame, INFO_SAVE_CHANNEL, WXK_SPACE);
		HS_CHECK(Cell(frame, INFO_SAVE_CHANNEL, 1, 4) == "1");

		// 上下ボタンは1だけ増減して確定し、範囲の外へは出ない--------------------------------------
		frame.GetInfo().SelectPage(INFO_SAVE);
		using P3 = CSaveInfoPage;
		Choose(frame, P3::ID_RANGE_MODE, static_cast<int>(EHsRangeMode::DataNum));
		const auto	Spin	= [&frame](int i, wxEventType type)
		{
			wxWindow*	pSpin	= frame.GetInfo().GetSavePage().FindWindow(P3::ID_SPIN + i);
			wxSpinEvent	event(type, P3::ID_SPIN + i);
			event.SetEventObject(pSpin);
			pSpin->GetEventHandler()->ProcessEvent(event);
		};
		Spin(1, wxEVT_SPIN_UP);
		HS_CHECK(Field(frame, P3::ID_FROM + 1)->GetValue() == "1");
		Spin(1, wxEVT_SPIN_DOWN);
		Spin(1, wxEVT_SPIN_DOWN);
		HS_CHECK(Field(frame, P3::ID_FROM + 1)->GetValue() == "0");
		int64_t	nStart = 0, nEnd = 0;
		Spin(1, wxEVT_SPIN_UP);
		frame.GetDoc().SaveRange().GetPositions(frame.GetDoc().GetData(), nStart, nEnd);
		HS_CHECK(nStart == 1);

		// タブは端から反対側へ回る。Ctrl+Tab でも切り替わる----------------------------------------
		CHsTabBook*	pBook	= nullptr;
		for (wxWindow* pWnd : frame.GetInfo().GetChildren())
		{
			if (CHsTabBook* p = dynamic_cast<CHsTabBook*>(pWnd))
			{
				pBook = p;
			}
		}
		HS_CHECK(pBook != nullptr);
		if (pBook)
		{
			frame.GetInfo().SelectPage(INFO_FILE);
			pBook->Advance(-1);
			HS_CHECK(frame.GetInfo().GetPage() == INFO_SAVE_CHANNEL);
			wxKeyEvent	event(wxEVT_CHAR_HOOK);
			event.SetEventObject(&frame.GetInfo());
			event.m_keyCode = WXK_TAB;
			event.SetControlDown(true);
			frame.GetInfo().GetEventHandler()->ProcessEvent(event);
			HS_CHECK(frame.GetInfo().GetPage() == INFO_FILE);
		}

		// 同じファイルの開き直しはタブを保ち、ほかのファイルは1枚目に戻る--------------------------
		frame.GetInfo().SelectPage(INFO_CHANNEL);
		s_ui.nAnswer = wxNO;
		HS_CHECK(frame.OpenFile(strFile));
		HS_CHECK(frame.GetInfo().GetPage() == INFO_CHANNEL);
		HS_CHECK(frame.OpenFile(MakeTmd(3, 100)));
		HS_CHECK(frame.GetInfo().GetPage() == INFO_FILE);
		s_ui.nAnswer = wxCANCEL;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestGolden
	// [機能]	保存の結果を、旧版の結果と照合する
	// [引数]	frame	: メイン画面
	// [戻値]	なし
	// [備考]	照合のデータ(HS_GOLDEN_DIR)がなければ省略する
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestGolden(CMainFrame& frame)
	{
		const fs::path	golden	= fs::path(std::u8string(reinterpret_cast<const char8_t*>(HS_GOLDEN_DIR)));
		if (!fs::exists(golden / "in" / "mix.tmd"))
		{
			std::printf("golden_save がないので照合を省略します\n");
			return;
		}
		// データの準備-----------------------------------------------------------------------------
		CMuFTDRDoc&		doc		= frame.GetDoc();
		const fs::path	dir		= NewDir();
		const fs::path	mix		= dir / "mix.tmd";
		fs::copy_file(golden / "in" / "mix.tmd", mix);
		s_ui.nAnswer = wxNO;
		const auto	Open	= [&] { HS_CHECK(frame.OpenFile(ToWx(mix))); frame.SwitchView(VIEW_INFO); };

		// 全部を保存すると、旧版の出力と同じ-------------------------------------------------------
		Open();
		s_ui.Clear();
		s_ui.strSavePath	= ToWx(dir / "all.tmd");
		s_ui.nChoose		= 1;
		HS_CHECK(frame.SaveAs());
		HS_CHECK(Bytes(s_ui.strSavePath) == ReadAll(golden / "savetmd" / "mix_0_0_0_1.tmd"));

		// 範囲、デリミタ、開始時間を指定したテキスト保存-------------------------------------------
		Open();
		Choose(frame, CSaveInfoPage::ID_RANGE_MODE, static_cast<int>(EHsRangeMode::DataNum));
		Enter(frame, CSaveInfoPage::ID_FROM + 1, "10");
		Enter(frame, CSaveInfoPage::ID_TO + 1, "60");
		Choose(frame, CSaveInfoPage::ID_DELIMITER, 0);
		Choose(frame, CSaveInfoPage::ID_START_TIME, 0);
		s_ui.Clear();
		s_ui.bYes			= true;
		s_ui.strSavePath	= ToWx(dir / "text.txt");
		Menu(frame, ID_SAVE_TEXT);
		HS_CHECK(s_ui.strAskTitle == J("テキストファイルで保存") && s_ui.strAskName == "mix.csv");
		// 旧版の結果との照合はコアの試験で済んでいる(型による表記の差がある)。ここはコアの出力と比べる
		{
			CHsDataMF			data;
			HsTextSaveOption	option;
			option.nStart		= 10;
			option.nEnd			= 60;
			option.eDelimiter	= EHsDelimiter::Tab;
			HS_CHECK(Load(data, ToWx(mix)));
			const wxString	strExpect	= ToWx(dir / "expect.txt");
			HS_CHECK(HsSaveText(data, strExpect.utf8_str(), option) == EHsSaveResult::Ok);
			HS_CHECK(Bytes(s_ui.strSavePath) == Bytes(strExpect));
		}
		HS_CHECK(doc.GetTextPath() == CHsString(s_ui.strSavePath.utf8_str()));
		Choose(frame, CSaveInfoPage::ID_DELIMITER, 1);

		// 表示範囲を保存---------------------------------------------------------------------------
		Open();
		frame.SwitchView(VIEW_GRAPH);
		doc.SetRange(100, 200);
		s_ui.Clear();
		s_ui.strSavePath	= ToWx(dir / "disp.tmd");
		s_ui.nChoose		= 0;
		const wxString	strTitle	= frame.GetTitle();
		Menu(frame, ID_SAVE_DISPLAY);
		HS_CHECK(s_ui.strAskTitle == J("表示範囲を保存"));
		// 旧版の出力(mix_mid)は右端の点がない。新版は1行多く、そのほかは同じ
		{
			CHsDataMF	old, saved, data;
			HS_CHECK(Load(old, ToWx(golden / "dispsave" / "mix_mid.tmd")) && Load(saved, s_ui.strSavePath) && Load(data, ToWx(mix)));
			HS_CHECK(old.GetAbsSteps() == 100 && saved.GetAbsSteps() == 101 && saved.GetStepSize() == old.GetStepSize()
				&& saved.GetChannels() == old.GetChannels() && saved.GetStartTimeText() == old.GetStartTimeText()
				&& std::memcmp(saved.GetRawData(), old.GetRawData(), static_cast<size_t>(old.GetRawSize())) == 0
				&& std::memcmp(saved.GetRawData() + old.GetRawSize(), data.GetRawData() + 200 * data.GetStepSize(),
					static_cast<size_t>(data.GetStepSize())) == 0);
		}
		HS_CHECK(ToWx(doc.GetPath()) == ToWx(mix) && frame.GetTitle() == strTitle && !doc.IsModified());
		HS_CHECK(Bytes(ToWx(mix)) == ReadAll(golden / "in" / "mix.tmd"));
		s_ui.bYes = false;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Screens
	// [機能]	画像の出力先の指定があれば、周波数の設定画面の画像を保存する
	// [引数]	frame	: メイン画面
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Screens(CMainFrame& frame)
	{
		if (g_strHsTestPng.empty())
		{
			return;
		}
		CMeasFreqDlg	freq(&frame, 3, 10.0f);
		Capture(freq, "measfreq");
		freq.Hide();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	RunTests
	// [機能]	一時フォルダーを作り、各試験を順に実行して後片付けする
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void RunTests()
	{
		// 一時フォルダー---------------------------------------------------------------------------
		s_dir = fs::temp_directory_path() / HsTestTempName(u8"hs_ui_save_");
		fs::remove_all(s_dir);
		fs::create_directories(s_dir);
		{
			CMainFrame*	pFrame	= new CMainFrame(ToWx(s_dir / "test.ini"));
			// データがなくても指定方法は選べる(旧版と同じ)
			HS_CHECK(pFrame->GetInfo().GetSavePage().FindWindow(CSaveInfoPage::ID_RANGE_MODE)->IsThisEnabled());
			HS_CHECK(pFrame->GetInfo().GetSavePage().FindWindow(CSaveInfoPage::ID_STEP_MODE)->IsThisEnabled());
			// 各試験-------------------------------------------------------------------------------
			TestSave(*pFrame);
			std::printf("-- TestUtf8\n"); TestUtf8(*pFrame);
			TestModified(*pFrame);
			TestEdit(*pFrame);
			TestPaste(*pFrame);
			TestSaveInfo(*pFrame);
			TestTableOperations(*pFrame);
			TestGolden(*pFrame);
			Screens(*pFrame);
			// 保存しないを選ぶと終了できる
			HS_CHECK(Edit(*pFrame, INFO_FILE, 8, 1, "x"));
			s_ui.nAnswer = wxNO;
			HS_CHECK(pFrame->Close());
			Pump();
		}
		std::error_code	ec;
		fs::remove_all(s_dir, ec);
	}
}

// 試験用のアプリケーションを登録する(HsTestUi.h)
wxIMPLEMENT_APP_NO_MAIN(CHsTestApp);

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	main
// [機能]	画面を準備して、試験を実行する
// [引数]	argc	: 引数の数
//			argv	: 引数の文字列。--png <フォルダー> で画面の画像を保存する
// [戻値]	0:失敗なし、1:失敗あり
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int main(int argc, char** argv)
{
	return HsTestGuiMain(argc, argv, s_ui, RunTests);
}
