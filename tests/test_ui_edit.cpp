//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	test_ui_edit.cpp
//	目的		:	一括処理、ファイルの追加、データの編集、読み取り線の自動追加の画面の試験。
//					データは一時フォルダーに作るか複写して使う。利用者の環境は変えない。
//					hs_ui_edit --png <出力フォルダー> で画面の画像を保存する
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <algorithm>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <tuple>
#include <vector>

#include <wx/app.h>
#include <wx/bitmap.h>
#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/choice.h>
#include <wx/dcmemory.h>
#include <wx/grid.h>
#include <wx/image.h>
#include <wx/listbox.h>
#include <wx/menu.h>
#include <wx/textctrl.h>
#ifdef _WIN32
#include <wx/msw/wrapwin.h>
#endif

#include "AutoLineDlgs.h"
#include "BatchDlgs.h"
#include "Dialogs.h"
#include "EditDlgs.h"
#include "HsTest.h"
#include "HsTestAutoLine.h"
#include "HsTestTmd.h"
#include "HsTestUi.h"
#include "MainFrame.h"
#include "MargeDlg.h"
#include "SelectTagDlg.h"
#include "UiHost.h"
#include "core/HsBatch.h"

namespace
{
	namespace fs = std::filesystem;

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	画面の試験で CUiHost の代わりをする
	//			ダイアログや確認を画面に出さず、試験が決めた答を返して、呼ばれた内容を記録する
	// [備考]	modal にダイアログの操作を入れて使う
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CTestUi : public CUiHost
	{
	public:
		// 出したメッセージを記録する
		void Message(wxWindow*, const wxString& str, long) override		{ astrMessage.Add(str);	}
		// はい、いいえの確認は、常に「はい」
		bool Confirm(wxWindow*, const wxString&) override				{ return true;			}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CTestUi::ConfirmNo
		// [機能]	既定が「いいえ」の確認。文を記録し、answers の先頭から順に答える
		// [引数]	str	: 確認の文
		// [戻値]	answers の先頭の値。answers が空なら false
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		bool ConfirmNo(wxWindow*, const wxString& str) override
		{
			astrConfirm.Add(str);
			if (answers.empty())
			{
				return false;
			}
			const bool	b	= answers.front();
			answers.pop_front();
			return b;
		}
		// 保存の確認は、常に「いいえ」
		int AskSave(wxWindow*, const wxString&) override				{ return wxNO;	}
		bool GetClipboard(wxString&) override							{ return false;	}
		bool SetClipboard(const wxString&) override						{ return true;	}
		// メニューを出さずに、項目の ID を popupIds に集める
		void ShowPopup(wxWindow&, wxMenu& menu) override
		{
			popupIds.clear();
			Collect(menu);
		}
		// 編集の進み。回数を数え、bCancelEdit なら中止する
		bool OnEditProgress(int64_t, int64_t) override					{ ++nEditProgress; return !bCancelEdit;	}
		// 一括処理の進み。出力が nCancelAfterFiles 個できたら中止する（-1 は中止しない）
		bool OnBatchProgress(int64_t, int64_t) override
		{
			return nCancelAfterFiles < 0 || CountOutputs() < nCancelAfterFiles;
		}
		// マウスの位置は ptMouse。呼ばれた回数を数える
		bool GetMousePos(wxWindow&, wxPoint& pt) override				{ ++nMouse; pt = ptMouse; return true;	}
		// ファイルの複数選択は astrFiles を返す
		bool AskFiles(wxWindow*, const wxString&, const wxString&, const wxString&, wxArrayString& astr) override
		{
			astr = astrFiles;
			return true;
		}
		// ファイルの選択は strFile を返し、表題を記録する
		wxString AskFile(wxWindow*, const wxString& strTitle, const wxString&, const wxString&, const wxString&, bool) override
		{
			strAskTitle = strTitle;
			return strFile;
		}
		// フォルダーの選択は strFolder を返す
		wxString AskFolder(wxWindow*, const wxString&, const wxString&) override		{ return strFolder;	}
		// ダイアログは表示せず、modal に操作させる。modal がなければキャンセル
		int ShowModal(wxDialog& dlg) override
		{
			++nModal;
			return modal ? modal(dlg) : wxID_CANCEL;
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CTestUi::Collect
		// [機能]	メニューの項目の ID を、下の階層まで popupIds に集める
		// [引数]	menu	: 調べるメニュー
		// [戻値]	なし
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void Collect(wxMenu& menu)
		{
			for (wxMenuItem* pItem : menu.GetMenuItems())
			{
				popupIds.push_back(pItem->GetId());
				if (pItem->GetSubMenu())
				{
					Collect(*pItem->GetSubMenu());
				}
			}
		}
		// nId の項目が、直前のポップアップメニューにあるか
		bool InPopup(int nId) const		{ return std::find(popupIds.begin(), popupIds.end(), nId) != popupIds.end();	}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CTestUi::CountOutputs
		// [機能]	astrWatch のうち、できているファイルを数える
		// [引数]	なし
		// [戻値]	ファイルの数
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		int CountOutputs() const
		{
			int	n	= 0;
			for (const wxString& str : astrWatch)
			{
				n += wxFileExists(str) ? 1 : 0;
			}
			return n;
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CTestUi::Clear
		// [機能]	記録と答の設定を、初期の状態に戻す
		// [引数]	なし
		// [戻値]	なし
		// [備考]	astrFiles、strFile、strFolder、strAskTitle、popupIds、ptMouse は戻さない
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void Clear()
		{
			astrMessage.clear();
			astrConfirm.clear();
			answers.clear();
			astrWatch.clear();
			nModal = nEditProgress = nMouse = 0;
			bCancelEdit			= false;
			nCancelAfterFiles	= -1;
			modal				= nullptr;
		}

		wxArrayString					astrMessage, astrConfirm, astrFiles, astrWatch;						// 出したメッセージ、確認の文、複数選択の答、できたかを調べるファイル
		wxString						strFile, strFolder, strAskTitle;									// ファイルの選択の答、フォルダーの選択の答、直前のファイル選択の表題
		std::deque<bool>				answers;															// ConfirmNo の答。先頭から使う
		std::vector<int>				popupIds;															// 直前のポップアップメニューの項目の ID
		std::function<int(wxDialog&)>	modal;																// ダイアログの操作。戻値が ShowModal の結果
		wxPoint							ptMouse;															// GetMousePos で返す位置
		int								nModal = 0, nEditProgress = 0, nMouse = 0, nCancelAfterFiles = -1;	// 呼ばれた回数（ダイアログ、編集の進み、マウス位置）と、一括処理を中止する出力の数
		bool							bCancelEdit = false;												// true:編集を中止する
	};

	CTestUi		s_ui;			// 画面の代わり
	fs::path	s_dir;			// 試験用の一時フォルダー
	int			s_nCopy	= 0;	// NewDir で作ったフォルダーの数

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	J
	// [機能]	UTF-8 の日本語の文字列リテラルを wxString にする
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
	// [機能]	試験用の計測データ（U16、10Hz）を新しいフォルダーに作る
	//			タグ名は T1、T2 …、値は (i+ch*7)%1000（i はステップ、ch はチャンネル番号）
	// [引数]	nChannels	: チャンネル数（3以上）
	//			nSteps		: ステップ数
	// [戻値]	作ったファイル（t.tmd）のパス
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
	// [機能]	ファイルの中身を読む。出力の照合に使う
	// [引数]	strPath	: ファイル名
	// [戻値]	ファイルの内容。開けなければ空
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string Bytes(const wxString& strPath)
	{
		return ReadAll(ToPath(strPath));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	PickTag
	// [機能]	「データ選択」で nChannel を選んで OK を押す
	// [引数]	dlg			: データ選択のダイアログ
	//			nChannel	: チャンネル番号（一覧を列ごとに上から下へ数える）
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void PickTag(wxDialog& dlg, int nChannel)
	{
		wxGrid*	pGrid	= static_cast<wxGrid*>(dlg.FindWindow(CSelectTagDlg::ID_GRID));
		pGrid->SetGridCursor(nChannel % pGrid->GetNumberRows(), nChannel / pGrid->GetNumberRows());
		wxCommandEvent	event(wxEVT_BUTTON, wxID_OK);
		dlg.GetEventHandler()->ProcessEvent(event);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Golden
	// [機能]	共通の補助。旧版の出力などを置いた照合用のフォルダーを返す
	// [引数]	なし
	// [戻値]	HS_GOLDEN_DIR のパス
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	fs::path Golden()
	{
		return fs::path(std::u8string(reinterpret_cast<const char8_t*>(HS_GOLDEN_DIR)));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	HasGolden
	// [機能]	照合用のデータがあるかを調べる
	// [引数]	なし
	// [戻値]	true:ある、false:ない
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool HasGolden()
	{
		return fs::exists(Golden() / "in" / "mix.tmd");
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CopyIn
	// [機能]	照合用の元のデータを複写する。元のデータは必ず複写して使う
	// [引数]	pszName	: in フォルダーからのファイル名
	//			dir		: 複写先のフォルダー
	//			pszNew	: 複写先のファイル名。nullptr なら元の名前
	// [戻値]	複写先のパス
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString CopyIn(const char* pszName, const fs::path& dir, const char* pszNew = nullptr)
	{
		const fs::path	dst	= dir / (pszNew ? fs::path(pszNew) : fs::path(pszName).filename());
		fs::copy_file(Golden() / "in" / pszName, dst, fs::copy_options::overwrite_existing);
		return ToWx(dst);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Snapshot
	// [機能]	データの内容（点数、チャンネル、生値）を文字列にする。前後の比較に使う
	// [引数]	data	: 対象のデータ
	// [戻値]	点数、チャンネル数、ステップの大きさ、タグ名、全点の値を並べた文字列
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string Snapshot(const CHsDataMF& data)
	{
		// 点数と構成、タグ名
		std::string	str	= std::to_string(data.GetAbsSteps()) + " " + std::to_string(data.GetChannels()) + " "
			+ std::to_string(data.GetStepSize()) + " ";
		for (int i = 0; i < data.GetChannels(); ++i)
		{
			str += data.GetChannel(i).GetTagName().GetData();
			str += ",";
		}
		// 全ステップの値（遅れの補正はしない）
		for (int64_t i = 0; i < data.GetAbsSteps(); ++i)
		{
			for (int c = 0; c < data.GetChannels(); ++c)
			{
				double	d	= 0.0;
				data.GetData(c, i, d, false);
				str += std::to_string(d) + " ";
			}
		}
		return str;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Find
	// [機能]	ダイアログの部品を ID で探して、型 T にする
	// [引数]	dlg	: 探す親
	//			nId	: 部品の ID
	// [戻値]	部品
	// [備考]	型は確かめない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	template <class T>
	T* Find(wxWindow& dlg, int nId)
	{
		return static_cast<T*>(dlg.FindWindow(nId));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Click
	// [機能]	ボタンを押したのと同じイベントを送る
	// [引数]	win	: ボタンの親
	//			nId	: ボタンの ID
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Click(wxWindow& win, int nId)
	{
		wxWindow*		pButton	= win.FindWindow(nId);
		wxCommandEvent	event(wxEVT_BUTTON, nId);
		event.SetEventObject(pButton);
		pButton->GetEventHandler()->ProcessEvent(event);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Check
	// [機能]	チェックボックスの値を変えて、変更のイベントを送る
	// [引数]	dlg	: 親のダイアログ
	//			nId	: チェックボックスの ID
	//			b	: 設定する値
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Check(wxWindow& dlg, int nId, bool b)
	{
		wxCheckBox*	pBox	= Find<wxCheckBox>(dlg, nId);
		pBox->SetValue(b);
		wxCommandEvent	event(wxEVT_CHECKBOX, nId);
		event.SetEventObject(pBox);
		pBox->GetEventHandler()->ProcessEvent(event);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Shot
	// [機能]	画像を保存するときだけ、ダイアログを撮って隠す
	// [引数]	dlg		: ダイアログ
	//			pszName	: ファイル名（拡張子なし）
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Shot(wxDialog& dlg, const char* pszName)
	{
		if (!g_strHsTestPng.empty())
		{
			Capture(dlg, pszName);
			dlg.Hide();
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Files
	// [機能]	ファイル名の一覧を作る
	// [引数]	list	: ファイル名
	// [戻値]	wxArrayString の一覧
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxArrayString Files(std::initializer_list<wxString> list)
	{
		wxArrayString	astr;
		for (const wxString& str : list)
		{
			astr.Add(str);
		}
		return astr;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MakeBad
	// [機能]	計測データではないファイルを作る
	// [引数]	dir		: 作るフォルダー
	//			pszName	: ファイル名
	// [戻値]	作ったファイルのパス
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString MakeBad(const fs::path& dir, const char* pszName)
	{
		std::ofstream(dir / pszName, std::ios::binary) << "this is not a measurement file";
		return ToWx(dir / pszName);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Expect
	// [機能]	コアの読込みと保存を使って、変換の期待値を作る
	// [引数]	strInput	: 入力のファイル
	//			option		: 保存の指定
	// [戻値]	保存したファイルの内容
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string Expect(const wxString& strInput, const HsTmdSaveOption& option)
	{
		CHsDataMF		data;
		const wxString	strOut	= ToWx(NewDir() / "expect.tmd");
		HS_CHECK(Load(data, strInput));
		HS_CHECK(HsSaveTmd(data, strOut.utf8_str(), option) == EHsSaveResult::Ok);
		return Bytes(strOut);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestConvert
	// [機能]	一括処理の変換を確かめる。出力がコアの結果と同じこと、置き換えの確認、中止、ファイル一覧の操作
	// [引数]	frame	: メインフレーム
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestConvert(CMainFrame& frame)
	{
		// 開く文書と、入力の3ファイル（中の1つは壊れている）---------------------------------------
		CMuFTDRDoc&		doc		= frame.GetDoc();
		const fs::path	dir		= NewDir();
		const wxString	strOpen	= MakeTmd(3, 100);
		HS_CHECK(frame.OpenFile(strOpen));
		doc.GetLines().Add(10);
		const std::string	before	= Snapshot(doc.GetData());

		const wxString	strA	= MakeTmd(3, 300);
		const wxString	strBad	= MakeBad(dir, "bad.tmd");
		const wxString	strB	= MakeTmd(4, 200);
		int				nFormat		= 1;		// 無圧縮
		// 圧縮して変換-----------------------------------------------------------------------------
		s_ui.Clear();
		s_ui.modal = [&](wxDialog& dlg)
		{
			auto*	p	= dynamic_cast<CConvertDlg*>(&dlg);
			HS_CHECK(p && p->GetCompressType() == HS_TMD_COMPRESS_BLOSC2);		// 初期値は BLOSC2
			p->GetFilePanel().AddFiles(Files({ strA, strBad, strB }));
			Shot(dlg, "batch_convert");
			Find<wxChoice>(dlg, CConvertDlg::ID_FORMAT)->SetSelection(nFormat);
			return wxID_OK;
		};
		Menu(frame, ID_BATCH_CONVERT);
		HS_CHECK(s_ui.nModal == 1 && s_ui.astrConfirm.empty() && s_ui.astrMessage.size() == 1);
		HS_CHECK(s_ui.astrMessage[0].Contains(J("3 件中 2 件")) && s_ui.astrMessage[0].Contains("bad.tmd"));
		HS_CHECK(!s_ui.astrMessage[0].Contains(J("文字が失われた")));
		HS_CHECK(Bytes(strA + ".tmd") == Expect(strA, HsTmdSaveOption()));
		HS_CHECK(Bytes(strB + ".tmd") == Expect(strB, HsTmdSaveOption()));
		HS_CHECK(!wxFileExists(strBad + ".tmd"));
		// 開いている文書は変わらない
		HS_CHECK(Snapshot(doc.GetData()) == before && ToWx(doc.GetPath()) == strOpen && !doc.IsModified());
		HS_CHECK(doc.GetLines().GetSize() == 1);

		// 置き換えを断ると、何も書かない===========================================================
		const std::string	old	= Bytes(strA + ".tmd");
		nFormat = 2;
		s_ui.astrMessage.clear();
		Menu(frame, ID_BATCH_CONVERT);
		HS_CHECK(s_ui.astrConfirm.size() == 1 && s_ui.astrConfirm[0].Contains(J("(2 件)")));
		HS_CHECK(s_ui.astrMessage.empty() && Bytes(strA + ".tmd") == old);
		s_ui.answers = { true };
		Menu(frame, ID_BATCH_CONVERT);
		HsTmdSaveOption	option;
		option.nCompress = HS_TMD_COMPRESS_NIFSQ8;
		HS_CHECK(Bytes(strA + ".tmd") == Expect(strA, option));
		// BLOSC2
		nFormat = 0;
		s_ui.answers = { true };
		Menu(frame, ID_BATCH_CONVERT);
		option.nCompress = HS_TMD_COMPRESS_BLOSC2;
		HS_CHECK(Bytes(strA + ".tmd") == Expect(strA, option));

		// 中止したら残りを処理しない===============================================================
		fs::remove(ToPath(strA + ".tmd"));
		fs::remove(ToPath(strB + ".tmd"));
		s_ui.Clear();
		s_ui.astrWatch			= Files({ strA + ".tmd", strB + ".tmd" });
		s_ui.nCancelAfterFiles	= 1;
		s_ui.modal = [&](wxDialog& dlg)
		{
			dynamic_cast<CConvertDlg&>(dlg).GetFilePanel().AddFiles(Files({ strA, strB }));
			return wxID_OK;
		};
		Menu(frame, ID_BATCH_CONVERT);
		HS_CHECK(wxFileExists(strA + ".tmd") && !wxFileExists(strB + ".tmd"));
		HS_CHECK(s_ui.astrMessage.size() == 1 && s_ui.astrMessage[0].Contains(J("中止")));

		// 一覧の操作（追加、並べ替え、上下、削除）=================================================
		s_ui.Clear();
		s_ui.astrFiles = Files({ "c", "a", "b" });
		s_ui.modal = [&](wxDialog& dlg)
		{
			CFileListPanel&	panel	= dynamic_cast<CConvertDlg&>(dlg).GetFilePanel();
			const auto		Text	= [&panel] { return wxJoin(panel.GetFiles(), ',', '\0'); };
			Click(panel, CFileListPanel::ID_ADD);
			HS_CHECK(Text() == "c,a,b");
			Click(panel, CFileListPanel::ID_SORT);
			HS_CHECK(Text() == "a,b,c");
			Click(panel, CFileListPanel::ID_SORT);
			HS_CHECK(Text() == "c,b,a");
			panel.GetList().SetSelection(1);
			panel.GetList().SetSelection(2);
			Click(panel, CFileListPanel::ID_UP);
			HS_CHECK(Text() == "b,a,c");
			Click(panel, CFileListPanel::ID_UP);		// 端では動かない
			HS_CHECK(Text() == "b,a,c");
			Click(panel, CFileListPanel::ID_DOWN);
			HS_CHECK(Text() == "c,b,a");
			Click(panel, CFileListPanel::ID_DEL);
			HS_CHECK(Text() == "c");
			return wxID_CANCEL;
		};
		Menu(frame, ID_BATCH_CONVERT);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestCut
	// [機能]	一括処理の切り出しを、旧版の出力と照合する。開始が終了以上の場合は失敗になることも確かめる
	// [引数]	frame	: メインフレーム
	// [戻値]	なし
	// [備考]	照合用のデータがなければ何もしない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestCut(CMainFrame& frame)
	{
		if (!HasGolden())
		{
			return;
		}
		const fs::path	dir		= NewDir();
		const fs::path	out		= NewDir();
		const wxString	strMix	= CopyIn("mix.tmd", dir);
		const wxString	strOut	= ToWx(out / "mix.cut.tmd");
		int64_t			nFrom = 10, nTo = 20;
		int				nFormat	= 1;		// 無圧縮
		// 範囲と保存先を指定して実行---------------------------------------------------------------
		s_ui.Clear();
		s_ui.strFolder = ToWx(out);
		s_ui.modal = [&](wxDialog& dlg)
		{
			auto&	cut	= dynamic_cast<CCutDlg&>(dlg);
			cut.GetFilePanel().AddFiles(Files({ strMix, ToWx(dir / "none.tmd") }));
			Click(dlg, CCutDlg::ID_FOLDER);
			Shot(dlg, "batch_cut");
			Find<CHsNumberText>(dlg, CCutDlg::ID_FROM)->SetNumber(static_cast<double>(nFrom));
			Find<CHsNumberText>(dlg, CCutDlg::ID_TO)->SetNumber(static_cast<double>(nTo));
			Find<wxChoice>(dlg, CCutDlg::ID_FORMAT)->SetSelection(nFormat);
			return wxID_OK;
		};
		Menu(frame, ID_BATCH_CUT);
		// ないファイルは除く
		HS_CHECK(s_ui.astrMessage.size() == 1 && s_ui.astrMessage[0].Contains(J("1 件中 1 件")));
		HS_CHECK(Bytes(strOut) == ReadAll(Golden() / "cut" / "mix_10_20_0" / "mix.cut.tmd"));
		HS_CHECK(frame.GetSettings().m_strPickupSave == ToWx(out));
		// 形式を変えて、もう1度
		nFormat = 2;
		s_ui.answers = { true };
		Menu(frame, ID_BATCH_CUT);
		HS_CHECK(Bytes(strOut) == ReadAll(Golden() / "cut" / "mix_10_20_1" / "mix.cut.tmd"));
		// 開始が終了以上は、そのファイルの失敗
		nFrom = 20;
		nTo = 10;
		const std::string	old	= Bytes(strOut);
		s_ui.astrMessage.clear();
		s_ui.answers = { true };
		Menu(frame, ID_BATCH_CUT);
		HS_CHECK(s_ui.astrMessage.size() == 1 && s_ui.astrMessage[0].Contains(J("保存範囲にデータがありません")));
		HS_CHECK(Bytes(strOut) == old);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestPickup
	// [機能]	一括処理のピックアップを確かめる。設定ファイルの読込み、同じ出力名の確認、タグの追加と削除、
	//			文字が失われるときの通知
	// [引数]	frame	: メインフレーム
	// [戻値]	なし
	// [備考]	照合用のデータがなければ何もしない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestPickup(CMainFrame& frame)
	{
		if (!HasGolden())
		{
			return;
		}
		// 入力と出力先の準備-----------------------------------------------------------------------
		CMuFTDRDoc&		doc		= frame.GetDoc();
		const fs::path	dir		= NewDir();
		const fs::path	dir2	= NewDir();
		const fs::path	out		= NewDir();
		const wxString	strMix	= CopyIn("mix.tmd", dir);
		const wxString	strMix2	= CopyIn("mix.tmd", dir2);
		const wxString	strDpc	= CopyIn("p_conv.dpc", dir);
		const wxString	strOut	= ToWx(out / "mix.pu.tmd");
		int				nFormat	= 1;		// 無圧縮。このデータは1ステップが奇数byteで、NIFSQ は保存できない
		HS_CHECK(frame.OpenFile(strMix));
		const std::string	before	= Snapshot(doc.GetData());

		// 設定ファイル（.dpc）を読み込んで実行=====================================================
		s_ui.Clear();
		s_ui.strFile	= strDpc;
		s_ui.strFolder	= ToWx(out);
		s_ui.modal = [&](wxDialog& dlg)
		{
			auto*	p	= dynamic_cast<CPickupDlg*>(&dlg);
			if (!p)
			{
				return wxID_CANCEL;
			}
			p->GetFilePanel().AddFiles(Files({ strMix }));
			Click(dlg, CPickupDlg::ID_FOLDER);
			Click(dlg, CPickupDlg::ID_LOAD);
			HS_CHECK(p->GetChannels().GetSize() > 0 && p->GetGrid().GetNumberRows() == p->GetChannels().GetSize());
			Shot(dlg, "batch_pickup");
			Find<wxChoice>(dlg, CPickupDlg::ID_FORMAT)->SetSelection(nFormat);
			return wxID_OK;
		};
		Menu(frame, ID_BATCH_PICKUP);
		HS_CHECK(s_ui.strAskTitle == J("データピックアップ設定読み込み"));
		HS_CHECK(s_ui.astrMessage.size() == 1 && s_ui.astrMessage[0].Contains(J("1 件中 1 件")));
		// 出力の照合
		{
			// 旧版の結果とは U8 の変換だけが違う(test_save が照合する)ので、ここはコアの出力と比べる
			CHsDataMF		src, dst;
			CHsScaleDataArray		aCh;
			CHsStringArray			aMissing;
			const wxString	strExpect	= ToWx(NewDir() / "expect.tmd");
			HsTmdSaveOption	option;
			option.nCompress = HS_TMD_COMPRESS_NONE;
			HS_CHECK(Load(src, strMix) && HsLoadDpc(strDpc.utf8_str(), aCh));
			HS_CHECK(HsPickupData(src, aCh, dst, aMissing) == EHsPickupResult::Ok);
			HS_CHECK(HsSaveTmd(dst, strExpect.utf8_str(), option) == EHsSaveResult::Ok);
			HS_CHECK(Bytes(strOut) == Bytes(strExpect));
		}
		HS_CHECK(Snapshot(doc.GetData()) == before && !doc.IsModified());

		// 同じ出力名になる入力は、確認で示す。断ると書かない
		const std::string	old	= Bytes(strOut);
		fs::remove(ToPath(strOut));
		s_ui.Clear();
		s_ui.modal = [&](wxDialog& dlg)
		{
			dynamic_cast<CPickupDlg&>(dlg).GetFilePanel().AddFiles(Files({ strMix, strMix2 }));
			return wxID_OK;
		};
		Menu(frame, ID_BATCH_PICKUP);
		HS_CHECK(s_ui.astrConfirm.size() == 1 && s_ui.astrConfirm[0].Contains(J("同じです")));
		HS_CHECK(!wxFileExists(strOut) && s_ui.astrMessage.empty());

		// タグの追加、挿入、削除。設定は起動中は保つ。無いタグは知らせる。入力と出力が同じなら失敗
		const wxString	strSame	= CopyIn("mix.tmd", out, "x.pu.tmd");
		const wxString	strT	= MakeTmd(3, 50);
		HS_CHECK(frame.OpenFile(strT));
		// データ選択で選ぶチャンネル番号
		int	nTag	= 0;
		s_ui.Clear();
		s_ui.strFile = ToWx(out / "saved.dpc");
		// 一覧の削除、挿入、追加、設定の保存をしてから実行-----------------------------------------
		s_ui.modal = [&](wxDialog& dlg)
		{
			if (auto* pTag = dynamic_cast<CSelectTagDlg*>(&dlg))
			{
				// 確定は EndModal を呼ぶので、画面の外でモーダルにして、一覧で nTag を選ぶ
				pTag->Maximize(false);
				pTag->Move(-30000, -30000);
				pTag->CallAfter([pTag, &nTag] { PickTag(*pTag, nTag); });
				return pTag->ShowModal();
			}
			auto&		pick	= dynamic_cast<CPickupDlg&>(dlg);
			wxGrid&		grid	= pick.GetGrid();
			const int	nOld	= static_cast<int>(pick.GetChannels().GetSize());
			while (pick.GetChannels().GetSize() > 0)
			{
				grid.SelectRow(0);
				Click(dlg, CPickupDlg::ID_DEL);
			}
			HS_CHECK(nOld > 0);
			Click(dlg, CPickupDlg::ID_DEL);			// 選択がなければ何もしない
			nTag = 2;
			Click(dlg, CPickupDlg::ID_INSERT);		// 選択がなければ何もしない
			HS_CHECK(pick.GetChannels().GetSize() == 0);
			Click(dlg, CPickupDlg::ID_ADD);
			nTag = 0;
			grid.SelectRow(0);
			Click(dlg, CPickupDlg::ID_INSERT);
			Click(dlg, CPickupDlg::ID_ADD);			// 同じタグは無視
			HS_CHECK(pick.GetChannels().GetSize() == 2);
			HS_CHECK(grid.GetCellValue(0, 2) == "T1" && grid.GetCellValue(1, 2) == "T3" && grid.GetCellValue(0, 4) == "U16");
			Click(dlg, CPickupDlg::ID_SAVE);
			HS_CHECK(wxFileExists(s_ui.strFile));
			pick.GetFilePanel().AddFiles(Files({ strMix, strSame }));
			return static_cast<int>(wxID_OK);
		};
		// 実行の結果-------------------------------------------------------------------------------
		Menu(frame, ID_BATCH_PICKUP);
		HS_CHECK(s_ui.astrMessage.size() == 1 && s_ui.astrMessage[0].Contains(J("無かったタグ")));
		HS_CHECK(s_ui.astrMessage.size() == 1 && s_ui.astrMessage[0].Contains("T1, T3"));
		CHsDataMF	result;
		HS_CHECK(Load(result, strOut) && result.GetChannels() == 2);
		// x.pu.tmd の出力は x.pu.pu.tmd
		HS_CHECK(wxFileExists(ToWx(out / "x.pu.pu.tmd")));
		// ダイアログを開き直しても、選んだタグが残る
		s_ui.modal = [&](wxDialog& dlg)
		{
			HS_CHECK(dynamic_cast<CPickupDlg&>(dlg).GetChannels().GetSize() == 2);
			return wxID_CANCEL;
		};
		Menu(frame, ID_BATCH_PICKUP);

		// 出力の文字コードで表せない文字===========================================================
		// 出力の文字コード(Shift_JIS)で表せない文字があるファイルは、止めずに保存して、終わりに知らせる
		const wxString	strIn1	= MakeTmd(3, 20);
		const wxString	strIn2	= ToWx(NewDir() / "u.tmd");
		fs::copy_file(ToPath(MakeTmd(3, 30)), ToPath(strIn2));
		const fs::path	out2	= NewDir();
		const wxString	strName	= J("温度\xF0\x9F\x98\x80");
		doc.EditChannelInfo(0, EHsChannelItem::DataName, strName.utf8_str());
		HS_CHECK(ToWx(doc.GetData().GetChannel(0).GetDataName()) == strName);
		s_ui.Clear();
		s_ui.strFolder	= ToWx(out2);
		s_ui.modal = [&](wxDialog& dlg)
		{
			if (auto* pTag = dynamic_cast<CSelectTagDlg*>(&dlg))
			{
				pTag->Maximize(false);
				pTag->Move(-30000, -30000);
				pTag->CallAfter([pTag] { PickTag(*pTag, 0); });
				return pTag->ShowModal();
			}
			auto&	pick	= dynamic_cast<CPickupDlg&>(dlg);
			while (pick.GetChannels().GetSize() > 0)
			{
				pick.GetGrid().SelectRow(0);
				Click(dlg, CPickupDlg::ID_DEL);
			}
			Click(dlg, CPickupDlg::ID_ADD);
			HS_CHECK(pick.GetChannels().GetSize() == 1);
			Click(dlg, CPickupDlg::ID_FOLDER);
			Find<wxChoice>(dlg, CPickupDlg::ID_FORMAT)->SetSelection(1);		// 無圧縮は Shift_JIS
			pick.GetFilePanel().AddFiles(Files({ strIn1, strIn2 }));
			return static_cast<int>(wxID_OK);
		};
		Menu(frame, ID_BATCH_PICKUP);
		HS_CHECK(s_ui.astrConfirm.empty() && s_ui.astrMessage.size() == 1);
		HS_CHECK(s_ui.astrMessage.size() == 1 && s_ui.astrMessage[0].Contains(J("一部の文字が失われたファイル (2 件)"))
			&& s_ui.astrMessage[0].Contains(strIn1) && s_ui.astrMessage[0].Contains(strIn2)
			&& s_ui.astrMessage[0].Contains(J("2 件中 2 件")));
		CHsDataMF	lossy;
		HS_CHECK(Load(lossy, ToWx(out2 / "t.pu.tmd")) && ToWx(lossy.GetChannel(0).GetDataName()) == J("温度??"));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestAppend
	// [機能]	ファイルの追加（1つ、一括）を確かめる。条件の違うファイル、確認の拒否、中止、空きを埋める指定
	// [引数]	frame	: メインフレーム
	// [戻値]	なし
	// [備考]	照合用のデータがなければ何もしない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestAppend(CMainFrame& frame)
	{
		if (!HasGolden())
		{
			return;
		}
		CMuFTDRDoc&		doc		= frame.GetDoc();
		const fs::path	dir		= NewDir();
		const wxString	strBase	= CopyIn("ap0.tmd", dir);
		const wxString	strAdd	= CopyIn("ap_g11.tmd", dir);
		const wxString	strRate	= CopyIn("ap_rate.tmd", dir);
		const wxString	strTag	= CopyIn("ap_tag.tmd", dir);
		const wxString	strBad	= MakeBad(dir, "bad.tmd");
		// 期待値。コアの追加を nTimes 回した内容---------------------------------------------------
		const auto	Expected	= [&](bool bGap, int nTimes)
		{
			CHsDataMF	data, add;
			HS_CHECK(Load(data, strBase) && Load(add, strAdd));
			for (int i = 0; i < nTimes; ++i)
			{
				const int64_t	nGap	= bGap ? CHsDataEdit::CalcAppendGap(data, add) : 0;
				HS_CHECK(CHsDataEdit::Append(data, add, nGap) == EHsEditResult::Ok);
			}
			return Snapshot(data);
		};
		HS_CHECK(frame.OpenFile(strBase));
		const std::string	before	= Snapshot(doc.GetData());
		const auto	Unchanged	= [&] { return Snapshot(doc.GetData()) == before && !doc.IsModified(); };

		// 追加できないファイル（壊れている、サンプリング周期の違い、タグの違い）===================
		s_ui.Clear();
		s_ui.strFile = strBad;
		Menu(frame, ID_APPEND_FILE);
		HS_CHECK(s_ui.strAskTitle == J("追加するデータを開く") && s_ui.astrMessage.size() == 1 && Unchanged());
		s_ui.Clear();
		s_ui.strFile = strRate;
		Menu(frame, ID_APPEND_FILE);
		HS_CHECK(s_ui.astrMessage.size() == 1 && s_ui.astrMessage[0].StartsWith(J("ファイルの条件が異なるので追加できません")));
		HS_CHECK(s_ui.astrMessage[0].Contains("SmpRate=") && Unchanged());
		s_ui.Clear();
		s_ui.strFile = strTag;
		Menu(frame, ID_APPEND_FILE);
		HS_CHECK(s_ui.astrMessage.size() == 1 && s_ui.astrMessage[0].Contains("GetTagName=") && Unchanged());
		// 追加の確認を断る
		s_ui.Clear();
		s_ui.strFile = strAdd;
		s_ui.answers = { true, false };
		Menu(frame, ID_APPEND_FILE);
		HS_CHECK(s_ui.astrConfirm.size() == 2 && s_ui.astrConfirm[0].Contains(J("ブランクステップ")));
		HS_CHECK(s_ui.astrConfirm[1].Contains(strAdd) && Unchanged());
		// 中止
		s_ui.Clear();
		s_ui.answers		= { true, true };
		s_ui.bCancelEdit	= true;
		Menu(frame, ID_APPEND_FILE);
		HS_CHECK(s_ui.nEditProgress > 0 && Unchanged());
		// 空きを埋めて追加=========================================================================
		s_ui.Clear();
		s_ui.answers = { true, true };
		Menu(frame, ID_APPEND_FILE);
		HS_CHECK(doc.IsModified() && Snapshot(doc.GetData()) == Expected(true, 1));
		HS_CHECK(frame.GetTitle().EndsWith(" *"));
		// 空きの質問の「いいえ」は、埋めずに続ける
		frame.GetDoc().Clear();		// 同じファイルは読み直さないので、閉じてから開く
		HS_CHECK(frame.OpenFile(strBase));
		s_ui.Clear();
		s_ui.answers = { false, true };
		Menu(frame, ID_APPEND_FILE);
		HS_CHECK(Snapshot(doc.GetData()) == Expected(false, 1));

		// 一括の追加。失敗したら止め、追加した分は残す=============================================
		for (const bool bGap : { true, false })
		{
			frame.GetDoc().Clear();		// 同じファイルは読み直さないので、閉じてから開く
			HS_CHECK(frame.OpenFile(strBase));
			s_ui.Clear();
			s_ui.modal = [&](wxDialog& dlg)
			{
				auto&	append	= dynamic_cast<CAppendFilesDlg&>(dlg);
				HS_CHECK(append.IsFillGap());
				append.GetFilePanel().AddFiles(Files({ strAdd, strRate, strAdd }));
				if (bGap)
				{
					Shot(dlg, "append_files");
				}
				Find<wxCheckBox>(dlg, CAppendFilesDlg::ID_GAP)->SetValue(bGap);
				return wxID_OK;
			};
			Menu(frame, ID_APPEND_FILES);
			HS_CHECK(s_ui.astrConfirm.empty() && s_ui.astrMessage.size() == 1);
			HS_CHECK(s_ui.astrMessage[0] == strAdd + " OK\n" + strRate + " Fail\n");
			HS_CHECK(doc.IsModified() && Snapshot(doc.GetData()) == Expected(bGap, 1));
		}
		// 最初が読めなければ変わらない
		frame.GetDoc().Clear();		// 同じファイルは読み直さないので、閉じてから開く
		HS_CHECK(frame.OpenFile(strBase));
		s_ui.Clear();
		s_ui.modal = [&](wxDialog& dlg)
		{
			dynamic_cast<CAppendFilesDlg&>(dlg).GetFilePanel().AddFiles(Files({ strBad, strAdd }));
			return wxID_OK;
		};
		Menu(frame, ID_APPEND_FILES);
		HS_CHECK(s_ui.astrMessage.size() == 1 && Unchanged());
	}

	// 編集=========================================================================================
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ShowAllViews
	// [機能]	グラフ、結果、情報の全部の画面とページを表示する
	//			範囲外の線や減ったチャンネルがあっても表示できることを確かめる
	// [引数]	frame	: メインフレーム
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void ShowAllViews(CMainFrame& frame)
	{
		frame.SwitchView(VIEW_GRAPH);
		frame.GetGraph().UpdateView();
		frame.GetGraph().EnsureBitmap();
		frame.SwitchView(VIEW_RESULT);
		// 結果の各ページ。表は先頭の50行までの値を読む
		for (int nPage = 0; nPage <= RESULT_HIST2D; ++nPage)
		{
			frame.GetResult().SelectPage(nPage);
			Pump();
			if (frame.GetResult().HasGrid())
			{
				wxGrid&	grid	= frame.GetResult().GetActiveGrid().GetGrid();
				for (int y = 0; y < std::min(grid.GetNumberRows(), 50); ++y)
				{
					for (int x = 0; x < grid.GetNumberCols(); ++x)
					{
						grid.GetCellValue(y, x);
					}
				}
			}
		}
		// 情報の各ページ
		frame.SwitchView(VIEW_INFO);
		for (int nPage = 0; nPage <= INFO_SAVE_CHANNEL; ++nPage)
		{
			frame.GetInfo().SelectPage(nPage);
			Pump();
		}
		frame.GetInfo().SelectPage(INFO_FILE);
		frame.SwitchView(VIEW_GRAPH);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestEdit
	// [機能]	データの編集を確かめる。表示範囲の削除、ブランクの追加、チャンネルの追加、欠測データ除去、
	//			編集後の保存と表示範囲
	// [引数]	frame	: メインフレーム
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestEdit(CMainFrame& frame)
	{
		CMuFTDRDoc&		doc		= frame.GetDoc();
		const wxString	strFile	= MakeTmd(3, 1000);
		frame.GetDoc().Clear();		// 同じファイルは読み直さないので、閉じてから開く
		HS_CHECK(frame.OpenFile(strFile));
		// 表示範囲の削除===========================================================================
		frame.SwitchView(VIEW_INFO);
		HS_CHECK(!Enabled(frame, ID_DELETE_RANGE));		// グラフの画面だけ
		HS_CHECK(Enabled(frame, ID_ADD_BLANK) && Enabled(frame, ID_ADD_CHANNEL) && Enabled(frame, ID_REMOVE_NODATA));
		frame.SwitchView(VIEW_GRAPH);
		// 旧版と同じく、全域表示では選べない。選んでも何もしない
		HS_CHECK(!Enabled(frame, ID_DELETE_RANGE));
		s_ui.Clear();
		Menu(frame, ID_DELETE_RANGE);
		HS_CHECK(s_ui.astrConfirm.empty() && s_ui.astrMessage.empty() && !doc.IsModified());
		doc.SetRange(100, 300);
		doc.GetLines().Add(50);
		doc.GetLines().Add(990);
		for (const int64_t nLine : { 100, 200, 300, 301 })		// 左端、中、右端、直後
		{
			doc.GetLines().Add(nLine);
		}
		doc.ClipData(800, 200, 1);
		HS_CHECK(Enabled(frame, ID_DELETE_RANGE));
		const std::string	before	= Snapshot(doc.GetData());
		const auto	Unchanged	= [&] { return Snapshot(doc.GetData()) == before && !doc.IsModified(); };
		// 期待値。読み直したデータに fn の編集をした内容-------------------------------------------
		const auto	Expected	= [&](const std::function<EHsEditResult(CHsDataMF&)>& fn)
		{
			CHsDataMF	data;
			HS_CHECK(Load(data, strFile) && fn(data) == EHsEditResult::Ok);
			return Snapshot(data);
		};

		// 確認の拒否、中止、実行-------------------------------------------------------------------
		s_ui.Clear();
		Menu(frame, ID_DELETE_RANGE);
		HS_CHECK(s_ui.astrConfirm.size() == 1 && s_ui.astrConfirm[0] == J("現在の表示範囲を削除します\nよろしいですか？"));
		HS_CHECK(Unchanged());
		s_ui.answers		= { true };
		s_ui.bCancelEdit	= true;
		Menu(frame, ID_DELETE_RANGE);
		HS_CHECK(s_ui.nEditProgress > 0 && Unchanged() && s_ui.astrMessage.empty() && doc.GetLines().GetSize() == 6);
		s_ui.Clear();
		s_ui.answers = { true };
		Menu(frame, ID_DELETE_RANGE);
		HS_CHECK(doc.IsModified() && doc.GetData().GetSteps() == 799);
		HS_CHECK(Snapshot(doc.GetData()) == Expected([](CHsDataMF& d) { return CHsDataEdit::DeleteRange(d, 100, 300); }));
		// 表示範囲と読み取り線の追従---------------------------------------------------------------
		// 軸の単位が％(初期値)なので、同じ％で表示範囲を求め直す
		HS_CHECK(doc.GetStart() == 79 && doc.GetEnd() == 239 && doc.GetClipStart() == 799 && doc.GetClipEnd() == 799);
		HS_CHECK(doc.GetStart() >= 0 && doc.GetEnd() < doc.GetData().GetSteps());
		HS_CHECK(doc.GetLines().GetSize() == 3 && doc.GetLines().GetAt(0) == 50 && doc.GetLines().GetAt(1) == 100
			&& doc.GetLines().GetAt(2) == 789);
		ShowAllViews(frame);
		Menu(frame, ID_LINE_NEXT);
		Menu(frame, ID_LINE_PREV);

		// ブランクの追加===========================================================================
		frame.GetDoc().Clear();		// 同じファイルは読み直さないので、閉じてから開く
		HS_CHECK(frame.OpenFile(strFile));
		int	nSteps	= 0;
		s_ui.Clear();
		s_ui.modal = [&](wxDialog& dlg)
		{
			static_cast<CNumberDlg&>(dlg).SetValue(0, nSteps);
			if (nSteps > 0)
			{
				Shot(dlg, "blank");
			}
			return wxID_OK;
		};
		Menu(frame, ID_ADD_BLANK);
		HS_CHECK(s_ui.astrConfirm.empty() && Unchanged());
		nSteps = 25;
		Menu(frame, ID_ADD_BLANK);
		HS_CHECK(s_ui.astrConfirm.size() == 1 && s_ui.astrConfirm[0].StartsWith("25") && Unchanged());
		s_ui.answers = { true };
		Menu(frame, ID_ADD_BLANK);
		HS_CHECK(doc.IsModified() && Snapshot(doc.GetData()) == Expected([](CHsDataMF& d) { return CHsDataEdit::AppendBlank(d, 25); }));
		int64_t	nFrom = 0, nTo = 0;
		doc.SaveRange().GetPositions(doc.GetData(), nFrom, nTo);
		HS_CHECK(nFrom == 0 && nTo == 1025);

		// 範囲の削除は、遅れの補正の有無を引き継ぐ-------------------------------------------------
		for (const bool bDelay : { false, true })
		{
			frame.GetDoc().Clear();		// 同じファイルは読み直さないので、閉じてから開く
			const bool	bOpened	= frame.OpenFile(strFile);
			doc.EditChannelInfo(0, EHsChannelItem::Delay, "0.5");
			doc.SetModified(false);
			HS_CHECK(bOpened && doc.GetData().GetChannel(0).GetDelay() == 0.5f);
			doc.SetDelayEnabled(bDelay);
			CHsDataMF	want	= doc.GetData();
			HS_CHECK(CHsDataEdit::DeleteRange(want, 100, 300, nullptr, bDelay) == EHsEditResult::Ok);
			HS_CHECK(doc.DeleteRange(100, 300, nullptr) == EHsEditResult::Ok && Snapshot(doc.GetData()) == Snapshot(want));
		}

		// チャンネルの追加=========================================================================
		frame.GetDoc().Clear();		// 同じファイルは読み直さないので、閉じてから開く
		HS_CHECK(frame.OpenFile(strFile));
		int		nPos = 0, nBase = -1, nType = 0, nCount = 1;
		bool	bOk	= false;
		s_ui.Clear();
		s_ui.modal = [&](wxDialog& dlg)
		{
			Find<wxChoice>(dlg, CInsertChannelDlg::ID_POS)->SetSelection(nPos);
			wxCommandEvent	event(wxEVT_CHOICE, CInsertChannelDlg::ID_POS);
			wxWindow*		pPos	= dlg.FindWindow(CInsertChannelDlg::ID_POS);
			event.SetEventObject(pPos);
			pPos->GetEventHandler()->ProcessEvent(event);
			HS_CHECK(dlg.FindWindow(CInsertChannelDlg::ID_BASE)->IsEnabled() == (nPos == 2));
			Find<wxChoice>(dlg, CInsertChannelDlg::ID_BASE)->SetSelection(nBase);
			Find<wxChoice>(dlg, CInsertChannelDlg::ID_TYPE)->SetSelection(nType);
			Find<CHsNumberText>(dlg, CInsertChannelDlg::ID_COUNT)->SetNumber(nCount);
			Shot(dlg, "insert_channel");
			// 挿入数が範囲の外なら、OK で知らせて閉じない
			wxTextCtrl*	pCount	= Find<wxTextCtrl>(dlg, CInsertChannelDlg::ID_COUNT);
			const wxString	strCount	= pCount->GetValue();
			const size_t	nMessage	= s_ui.astrMessage.size();
			for (const char* psz : { "", "0", "1000" })
			{
				pCount->ChangeValue(psz);
				Click(dlg, wxID_OK);
			}
			HS_CHECK(s_ui.astrMessage.size() == nMessage + 3);
			HS_CHECK(s_ui.astrMessage.Last() == J("1 から 999 までの整数を入力してください。"));
			s_ui.astrMessage.RemoveAt(nMessage, 3);
			pCount->ChangeValue(strCount);
			return bOk ? wxID_OK : wxID_CANCEL;
		};
		Menu(frame, ID_ADD_CHANNEL);
		// キャンセル、中止、実行-------------------------------------------------------------------
		HS_CHECK(Unchanged());
		bOk = true;
		s_ui.bCancelEdit = true;
		Menu(frame, ID_ADD_CHANNEL);
		HS_CHECK(Unchanged());
		s_ui.bCancelEdit = false;
		nPos = 2;
		nBase = 0;
		nType = 4;
		nCount = 2;
		doc.GetLines().Add(10);
		doc.ClipData(0, 100, 1);
		Menu(frame, ID_ADD_CHANNEL);
		HS_CHECK(doc.IsModified() && doc.GetData().GetChannels() == 5);
		HS_CHECK(Snapshot(doc.GetData()) == Expected([](CHsDataMF& d) { return CHsDataEdit::InsertChannels(d, 0, HS_TMD_TYPE_R32, 2); }));
		ShowAllViews(frame);

		// 欠測データ除去。全点は除けない===========================================================
		frame.GetDoc().Clear();		// 同じファイルは読み直さないので、閉じてから開く
		HS_CHECK(frame.OpenFile(strFile));
		int		nCh		= -1;
		double	dTh		= 0.0;
		s_ui.Clear();
		s_ui.modal = [&](wxDialog& dlg)
		{
			Find<wxChoice>(dlg, CNoDataDlg::ID_BASE)->SetSelection(nCh);
			Find<CHsNumberText>(dlg, CNoDataDlg::ID_THRESHOLD)->SetNumber(dTh);
			Shot(dlg, "nodata");
			return wxID_OK;
		};
		// 基準の指定なし、全点を除く値、除く行のない値、中止---------------------------------------
		Menu(frame, ID_REMOVE_NODATA);
		HS_CHECK(Unchanged() && s_ui.astrMessage.empty());
		nCh = 0;
		dTh = 1.0e9;
		Menu(frame, ID_REMOVE_NODATA);
		HS_CHECK(Unchanged() && s_ui.astrMessage.size() == 1);
		dTh = -1.0;					// 除く行がなければ変更にしない
		Menu(frame, ID_REMOVE_NODATA);
		HS_CHECK(Unchanged());
		dTh = 500.0;
		s_ui.bCancelEdit = true;
		Menu(frame, ID_REMOVE_NODATA);
		HS_CHECK(Unchanged());
		s_ui.bCancelEdit = false;
		// 読み取り線と表示範囲を置いて実行---------------------------------------------------------
		doc.SetRange(900, 999);
		doc.GetLines().Add(950);
		doc.ClipData(900, 100, 1);
		// 残る行にある線は、それより前で除かれた行数だけ前へ。除かれる行にある線は消える
		int64_t	nRemovedBefore = 0, nRemovedLine = -1, nMoved = -1;
		for (int64_t i = 0; i < doc.GetData().GetAbsSteps(); ++i)
		{
			const bool	bKept	= doc.GetData().GetData(0, i, false) > 500.0;
			if (i == 950 && bKept)
			{
				nMoved = 950 - nRemovedBefore;
			}
			if (!bKept)
			{
				nRemovedBefore += i < 950;
				nRemovedLine = i;
			}
		}
		HS_CHECK(nRemovedLine >= 0);
		doc.GetLines().Add(nRemovedLine);
		Menu(frame, ID_REMOVE_NODATA);
		HS_CHECK(doc.GetLines().GetSize() == (nMoved >= 0 ? 1 : 0));
		HS_CHECK(nMoved < 0 || doc.GetLines().GetAt(0) == nMoved);
		HS_CHECK(doc.IsModified() && doc.GetData().GetSteps() < 1000 && doc.GetEnd() == doc.GetData().GetSteps() - 1);
		HS_CHECK(Snapshot(doc.GetData()) == Expected([](CHsDataMF& d) { return CHsDataEdit::RemoveNoData(d, 0, 500.0); }));
		ShowAllViews(frame);
		s_ui.modal = [&](wxDialog& dlg)		// 前回の値を保つ
		{
			HS_CHECK(Find<wxChoice>(dlg, CNoDataDlg::ID_BASE)->GetSelection() == 0);
			HS_CHECK(Find<CHsNumberText>(dlg, CNoDataDlg::ID_THRESHOLD)->GetNumber() == 500.0);
			return wxID_CANCEL;
		};
		Menu(frame, ID_REMOVE_NODATA);
		// 編集後の保存=============================================================================
		s_ui.Clear();
		HS_CHECK(frame.Save() && !doc.IsModified() && s_ui.astrConfirm.empty() && s_ui.astrMessage.empty());
		CHsDataMF	saved;
		HS_CHECK(Load(saved, strFile) && saved.GetAbsSteps() == doc.GetData().GetAbsSteps());

		// ％の軸では、％の範囲を保つ
		HS_CHECK(frame.OpenFile(MakeTmd(3, 1001)));
		CHsLineChartCfgArray	cfg	= doc.GetCfg();
		cfg[HS_CHART_X].m_nChannel	= HS_TIME_MODE_PERCENT;
		cfg[HS_CHART_X].m_dFrom		= 0.0;
		cfg[HS_CHART_X].m_dTo		= 100.0;
		doc.ApplyCfg(cfg);
		doc.SetRange(0, 500);
		HS_CHECK(doc.AppendBlank(1001, nullptr) == EHsEditResult::Ok);
		HS_CHECK(doc.GetStart() == 0 && doc.GetEnd() == 1001);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Split
	// [機能]	文字列を区切り文字で分ける
	// [引数]	str	: 文字列
	//			c	: 区切り文字
	// [戻値]	分けた要素
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::vector<std::string> Split(const std::string& str, char c = '\t')
	{
		std::vector<std::string>	a;
		size_t	nTop	= 0;
		for (size_t n = str.find(c); n != std::string::npos; n = str.find(c, nTop))
		{
			a.push_back(str.substr(nTop, n - nTop));
			nTop = n + 1;
		}
		a.push_back(str.substr(nTop));
		return a;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Rows
	// [機能]	タブ区切りのファイルを、行と欄に分けて読む
	// [引数]	path	: ファイル名
	// [戻値]	行ごとの欄の一覧。行末の CR は除く
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::vector<std::vector<std::string>> Rows(const fs::path& path)
	{
		std::vector<std::vector<std::string>>	rows;
		for (std::string line : Split(ReadAll(path), '\n'))
		{
			if (!line.empty() && line.back() == '\r')
			{
				line.pop_back();
			}
			rows.push_back(Split(line));
		}
		return rows;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Positions
	// [機能]	読み取り線の位置を「,」区切りの文字列にする
	// [引数]	doc	: 文書
	// [戻値]	位置の文字列。線がなければ空
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string Positions(const CMuFTDRDoc& doc)
	{
		std::string	str;
		for (int64_t i = 0; i < doc.GetLines().GetSize(); ++i)
		{
			str += (i > 0 ? "," : "") + std::to_string(doc.GetLines().GetAt(i));
		}
		return str;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ItemText
	// [機能]	条件の表の「項目」欄の文字列（番号:データ名(タグ名)）を作る
	// [引数]	data	: データ
	//			nCh		: チャンネル番号
	// [戻値]	欄の文字列
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString ItemText(const CHsDataMF& data, int nCh)
	{
		return wxString::Format("%d:", nCh + 1) + ToWx(data.GetChannel(nCh).GetDataName()) + "("
			+ ToWx(data.GetChannel(nCh).GetTagName()) + ")";
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	PointOf
	// [機能]	nFrom から検索させるときのマウスの位置を求める。位置が範囲に入るように、表示範囲も設定する
	// [引数]	frame	: メインフレーム
	//			nFrom	: 検索を始めるステップ
	// [戻値]	グラフの中の座標
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxPoint PointOf(CMainFrame& frame, int64_t nFrom)
	{
		CMuFTDRDoc&		doc		= frame.GetDoc();
		const int64_t	nRange	= std::min<int64_t>(100, doc.GetLast());
		doc.SetRange(std::min(nFrom, doc.GetLast() - nRange), std::min(nFrom, doc.GetLast() - nRange) + nRange);
		const wxSize	size	= frame.GetGraph().GetClientSize();
		const int64_t	nOffset	= nFrom - doc.GetStart();
		HS_CHECK(size.x > nRange && nOffset >= 0 && nOffset <= nRange);
		return wxPoint(static_cast<int>(std::min<int64_t>(size.x - 1, (nOffset * size.x + nRange / 2) / nRange)), size.y / 2);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestAutoLineMissing
	// [機能]	自動追加(指定値)の画面の「欠測」の切り替え、条件ファイル、検索を確かめる
	// [引数]	frame	: メインフレーム
	// [戻値]	なし
	// [備考]	値 0 を、有効範囲の下限より小さい欠測にする
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestAutoLineMissing(CMainFrame& frame)
	{
		CMuFTDRDoc&				doc		= frame.GetDoc();
		const fs::path			dir		= NewDir();
		HSS_TMD_DATAINFO		info	= HsTestInfo("A");
		info.fMinLimit	= 0.5f;
		info.fMaxLimit	= 100000.0f;
		std::vector<uint16_t>	values(600, 5);
		for (const auto& [nFrom, nTo] : { std::pair<int, int>{ 100, 200 }, { 300, 301 }, { 450, 600 } })
		{
			std::fill(values.begin() + nFrom, values.begin() + nTo, static_cast<uint16_t>(0));
		}
		CHsDataMF	data;
		HS_CHECK(HsTestLoadU16(data, dir, { info }, values));
		HS_CHECK(frame.OpenFile(ToWx(dir / "t.tmd")));
		frame.SwitchView(VIEW_GRAPH);
		const wxString	strOld	= ToWx(dir / "old.arn");
		const wxString	strGap	= ToWx(dir / "gap.arn");
		// 画面の切り替え===========================================================================
		s_ui.Clear();
		s_ui.modal = [&](wxDialog& dlg)
		{
			auto&			line		= dynamic_cast<CAutoLineDlg&>(dlg);
			wxChoice*		pCond		= Find<wxChoice>(dlg, CAutoLineDlg::ID_COND);
			wxWindow*		pThreshold	= dlg.FindWindow(CAutoLineDlg::ID_THRESHOLD);
			wxTextCtrl*		pParam		= Find<wxTextCtrl>(dlg, CAutoLineDlg::ID_PARAM);
			wxTextCtrl*		pLength		= Find<wxTextCtrl>(dlg, CAutoLineDlg::ID_LENGTH);
			Find<wxChoice>(dlg, CAutoLineDlg::ID_ITEM)->SetSelection(0);
			Check(dlg, CAutoLineDlg::ID_MISSING, false);
			Check(dlg, CAutoLineDlg::ID_DEL_AFTER, false);
			pCond->SetSelection(2);
			Find<wxTextCtrl>(dlg, CAutoLineDlg::ID_THRESHOLD)->ChangeValue("12");
			pParam->ChangeValue("3");
			HS_CHECK(pCond->GetString(1) == J("先頭") && pThreshold->IsEnabled() && pParam->IsShown() && !pLength->IsShown());
			s_ui.strFile = strOld;
			Click(dlg, CAutoLineDlg::ID_SAVE);
			Shot(dlg, "autoline_value_off");
			// オンにすると、選択肢と行が替わる。選択の番号は保つ
			Check(dlg, CAutoLineDlg::ID_MISSING, true);
			HS_CHECK(pCond->GetSelection() == 2 && pCond->GetString(2) == J("欠測の前（データの終わり）"));
			HS_CHECK(!pThreshold->IsEnabled() && !pParam->IsShown() && pLength->IsShown() && pLength->GetValue() == "1");
			HS_CHECK(pCond->GetSize().x >= pCond->GetBestSize().x);
			pLength->ChangeValue("2");
			Check(dlg, CAutoLineDlg::ID_MISSING, false);
			HS_CHECK(pParam->GetValue() == "3" && pParam->IsShown() && !pLength->IsShown() && pThreshold->IsEnabled());
			Check(dlg, CAutoLineDlg::ID_MISSING, true);
			HS_CHECK(pLength->GetValue() == "2");
			// 現在位置以降の削除
			Check(dlg, CAutoLineDlg::ID_DEL_AFTER, true);
			HS_CHECK(!pThreshold->IsEnabled() && !pLength->IsEnabled() && !dlg.FindWindow(CAutoLineDlg::ID_MISSING)->IsEnabled());
			Check(dlg, CAutoLineDlg::ID_DEL_AFTER, false);
			HS_CHECK(!pThreshold->IsEnabled() && pLength->IsEnabled() && dlg.FindWindow(CAutoLineDlg::ID_MISSING)->IsEnabled());
			s_ui.strFile = strGap;
			Click(dlg, CAutoLineDlg::ID_SAVE);
			// 欠測のキーのないファイルを読むとオフになる
			s_ui.strFile = strOld;
			Click(dlg, CAutoLineDlg::ID_LOAD);
			HS_CHECK(!line.GetCond().bMissing && line.GetCond().nMissing == 1 && pParam->IsShown() && pThreshold->IsEnabled()
				&& pCond->GetString(0) == J("前後"));
			s_ui.strFile = strGap;
			Click(dlg, CAutoLineDlg::ID_LOAD);
			HS_CHECK(line.GetCond().bMissing && line.GetCond().nMissing == 2 && line.GetCond().dBand == 3.0
				&& pLength->IsShown() && !pThreshold->IsEnabled() && pCond->GetString(0) == J("欠測の前後"));
			pCond->SetSelection(0);
			Check(dlg, CAutoLineDlg::ID_FROM_CURSOR, false);
			Check(dlg, CAutoLineDlg::ID_ADD, false);
			Find<wxTextCtrl>(dlg, CAutoLineDlg::ID_NUM)->ChangeValue("0");
			Shot(dlg, "autoline_missing");
			return wxID_OK;
		};
		Menu(frame, ID_AUTOLINE_VALUE);
		// 長さ 2 では、1点の欠測は無視する
		HS_CHECK(s_ui.nModal == 1 && Positions(doc) == "0,99,200,449");
		// 次に開くと、前の指定のまま
		s_ui.modal = [&](wxDialog& dlg)
		{
			HS_CHECK(dynamic_cast<CAutoLineDlg&>(dlg).GetCond().bMissing && dlg.FindWindow(CAutoLineDlg::ID_LENGTH)->IsShown());
			return wxID_CANCEL;
		};
		Menu(frame, ID_AUTOLINE_VALUE);
		// Alt+A の画面には、欠測の欄はない
		s_ui.modal = [&](wxDialog& dlg)
		{
			HS_CHECK(!dlg.FindWindow(CAutoLineDlg::ID_MISSING) && !dlg.FindWindow(CAutoLineDlg::ID_LENGTH));
			return wxID_CANCEL;
		};
		Menu(frame, ID_AUTOLINE);
		s_ui.Clear();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestAutoLine
	// [機能]	読み取り線の自動追加を、旧版の結果と照合する。条件ファイル、履歴、INI への保存も確かめる
	// [引数]	frame	: メインフレーム
	// [戻値]	なし
	// [備考]	照合用のデータがなければ何もしない。画面で指定できない条件と大部分の場合は、コアを直接実行する
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestAutoLine(CMainFrame& frame)
	{
		if (!HasGolden())
		{
			return;
		}
		CMuFTDRDoc&		doc		= frame.GetDoc();
		const fs::path	dir		= NewDir();
		HS_CHECK(frame.OpenFile(CopyIn("pattern.tmd", dir)));
		// 選べる画面の確認-------------------------------------------------------------------------
		frame.SwitchView(VIEW_INFO);
		HS_CHECK(!Enabled(frame, ID_AUTOLINE) && !Enabled(frame, ID_AUTOLINE_MULTI) && !Enabled(frame, ID_AUTOLINE_VALUE));
		frame.SwitchView(VIEW_GRAPH);
		HS_CHECK(Enabled(frame, ID_AUTOLINE) && Enabled(frame, ID_AUTOLINE_MULTI) && Enabled(frame, ID_AUTOLINE_VALUE));
		// 手順と結果の読込み-----------------------------------------------------------------------
		const auto	rows	= Rows(Golden() / "script.tsv");
		const auto	results	= Rows(Golden() / "auto.tsv");
		int			nCases = 0, nCompared = 0, nCore = 0, nAuto = 0;
		std::string	name;
		size_t		nResult	= 0;
		std::vector<std::vector<std::string>>	multi;
		// 結果の次の lines の行と、現在の読み取り線を比べる
		const auto	CheckLines	= [&]
		{
			while (nResult < results.size() && !(results[nResult].size() > 1 && results[nResult][0] == name
				&& results[nResult][1] == "lines"))
			{
				++nResult;
			}
			HS_CHECK(nResult < results.size());
			if (nResult < results.size())
			{
				const std::string	expect	= results[nResult].size() > 2 ? results[nResult][2] : "";
				if (Positions(doc) != expect)
				{
					std::printf("  %s: [%s] [%s]\n", name.c_str(), Positions(doc).c_str(), expect.c_str());
				}
				HS_CHECK(Positions(doc) == expect);
				++nResult;
				++nCompared;
			}
		};
		// 検索の結果が今の仕様どおりかを確かめて、線を旧版の結果にする。nNum は本数の列で、次が追加の列
		const auto	CheckCross	= [&](const std::vector<std::vector<std::string>>& aRow, size_t nNum, int64_t nFrom, const CHsReadLine& before)
		{
			CHsAutoLineCondArray	aCond;
			for (const auto& row : aRow)
			{
				HsAutoLineCond	x;
				x.nItem			= std::stoi(row[1]);
				x.nCond			= std::stoi(row[2]);
				x.dThreshold	= std::strtod(row[3].c_str(), nullptr);
				x.nContinue		= static_cast<uint32_t>(std::stoul(row[4]));
				x.nSearchNum	= std::stoi(row[nNum]);
				x.bAdd			= row[nNum + 1] == "1";
				aCond.Add(x);
			}
			HS_CHECK(HsTestCross(doc.GetData(), aCond, nFrom, doc.IsDelayEnabled(), before, doc.GetLines()));
		};
		// 手順に従った照合。case の行で区切り、名前が auto/ で始まるものだけ実行する===============
		bool	bUse	= false;
		for (const auto& c : rows)
		{
			if (c[0] == "case")
			{
				name	= c[1];
				bUse	= name.rfind("auto/", 0) == 0;
				if (bUse)
				{
					++nCases;
					doc.GetLines().RemoveAll();
					multi.clear();
					nResult = 0;
					if (!doc.IsDelayEnabled())
					{
						Menu(frame, ID_VIEW_IGNORE_DELAY);
					}
				}
				continue;
			}
			if (!bUse)
			{
				continue;
			}
			// データを開く-------------------------------------------------------------------------
			if (c[0] == "load")
			{
				// in/bundle/ は同梱のデータ。どれも複写して開く
				const bool		bBundle	= c[1].rfind("in/bundle/", 0) == 0;
				const fs::path	src		= bBundle
					? fs::path(std::u8string(reinterpret_cast<const char8_t*>(HS_SAMPLE_DIR))) / c[1].substr(10)
					: Golden() / "in" / c[1].substr(3);
				if (!fs::exists(src))
				{
					bUse = false;
					continue;
				}
				const fs::path	dst		= NewDir() / src.filename();
				fs::copy_file(src, dst);
				HS_CHECK(frame.OpenFile(ToWx(dst)));
				frame.SwitchView(VIEW_GRAPH);
			}
			// 遅れの補正と、最初の読み取り線の設定-------------------------------------------------
			else if (c[0] == "enable_delay")
			{
				if (doc.IsDelayEnabled() != (c[1] == "1"))
				{
					Menu(frame, ID_VIEW_IGNORE_DELAY);
				}
			}
			else if (c[0] == "preset")
			{
				doc.GetLines().RemoveAll();
				for (const std::string& str : Split(c.size() > 1 ? c[1] : std::string(), ','))
				{
					if (!str.empty())
					{
						doc.GetLines().Add(std::stoll(str));
					}
				}
			}
			// 1つの条件で検索（auto はレベル、auto4 は値の幅）-------------------------------------
			else if (c[0] == "auto" || c[0] == "auto4")
			{
				const bool		bValue	= c[0] == "auto4";
				const int		nItem	= std::stoi(c[1]);
				const int64_t	nFrom	= std::stoll(c[5]);
				const CHsReadLine	before	= doc.GetLines();
				// 画面で指定できない条件と、時間を抑えるために間引く分は、コアで実行して読み取り線の状態だけ合わせる
				if (++nAuto % 16 != 1 || nFrom < 0 || nFrom > doc.GetLast() || (!bValue && std::stoll(c[4]) < 1) || std::stoi(c[6]) < 0)
				{
					HsAutoLineCond	x;
					x.nItem			= nItem;
					x.nCond			= std::stoi(c[2]);
					x.dThreshold	= std::strtod(c[3].c_str(), nullptr);
					if (bValue)		x.dBand		= std::strtod(c[4].c_str(), nullptr);
					else			x.nContinue	= static_cast<uint32_t>(std::stoul(c[4]));
					x.nSearchNum	= std::stoi(c[6]);
					x.bAdd			= c[7] == "1";
					if (bValue)		HsAutoLineSearchValue(doc.GetData(), x, nFrom, doc.IsDelayEnabled(), doc.GetLines());
					else			HsAutoLineSearch(doc.GetData(), x, nFrom, doc.IsDelayEnabled(), doc.GetLines());
					if (!bValue)
					{
						CheckCross({ c }, 6, nFrom, before);
					}
					CheckLines();
					++nCore;
					continue;
				}
				// 画面から実行---------------------------------------------------------------------
				s_ui.Clear();
				s_ui.ptMouse	= PointOf(frame, nFrom);
				s_ui.modal = [&](wxDialog& dlg)
				{
					Find<wxChoice>(dlg, CAutoLineDlg::ID_ITEM)->SetSelection(
						nItem >= 0 && nItem < doc.GetData().GetChannels() ? nItem : wxNOT_FOUND);
					Find<wxChoice>(dlg, CAutoLineDlg::ID_COND)->SetSelection(std::stoi(c[2]));
					Find<wxTextCtrl>(dlg, CAutoLineDlg::ID_THRESHOLD)->ChangeValue(c[3]);
					Find<wxTextCtrl>(dlg, CAutoLineDlg::ID_PARAM)->ChangeValue(c[4]);
					Find<wxTextCtrl>(dlg, CAutoLineDlg::ID_NUM)->ChangeValue(c[6]);
					Check(dlg, CAutoLineDlg::ID_FROM_CURSOR, nFrom > 0);
					Check(dlg, CAutoLineDlg::ID_ADD, c[7] == "1");
					return wxID_OK;
				};
				Menu(frame, bValue ? ID_AUTOLINE_VALUE : ID_AUTOLINE);
				HS_CHECK(s_ui.nModal == 1 && s_ui.nMouse == (nFrom > 0 ? 1 : 0));
				if (!bValue)
				{
					CheckCross({ c }, 6, nFrom, before);
				}
				CheckLines();
			}
			// 複数の条件は、multi_add で集めて multi_run で実行------------------------------------
			else if (c[0] == "multi_add")
			{
				multi.push_back(c);
			}
			else if (c[0] == "multi_run")
			{
				const int64_t		nFrom	= std::stoll(c[1]);
				const CHsReadLine	before	= doc.GetLines();
				s_ui.Clear();
				s_ui.ptMouse	= PointOf(frame, nFrom);
				s_ui.modal = [&](wxDialog& dlg)
				{
					auto&	m		= dynamic_cast<CAutoLineMultiDlg&>(dlg);
					wxGrid&	grid	= m.GetGrid();
					while (grid.GetNumberRows() > static_cast<int>(multi.size()) && grid.GetNumberRows() > 1)
					{
						grid.SetGridCursor(grid.GetNumberRows() - 1, 0);
						Click(dlg, CAutoLineMultiDlg::ID_DEL_ROW);
					}
					while (grid.GetNumberRows() < static_cast<int>(multi.size()))
					{
						Click(dlg, CAutoLineMultiDlg::ID_ADD_ROW);
					}
					const char* const	CONDS[3]	= { "閾値をまたぐ点", "閾値を越える点", "閾値を下回る点" };
					for (int y = 0; y < static_cast<int>(multi.size()); ++y)
					{
						const auto&	row		= multi[static_cast<size_t>(y)];
						const int	nItem	= std::stoi(row[1]);
						grid.SetCellValue(y, CAutoLineMultiDlg::COL_ITEM,
							nItem >= 0 && nItem < doc.GetData().GetChannels() ? ItemText(doc.GetData(), nItem) : wxString());
						grid.SetCellValue(y, CAutoLineMultiDlg::COL_COND, J(CONDS[std::stoi(row[2])]));
						grid.SetCellValue(y, CAutoLineMultiDlg::COL_THRESHOLD, row[3]);
						grid.SetCellValue(y, CAutoLineMultiDlg::COL_CONTINUE, row[4]);
						grid.SetCellValue(y, CAutoLineMultiDlg::COL_NUM, row[5]);
					}
					Check(dlg, CAutoLineMultiDlg::ID_FROM_CURSOR, nFrom > 0);
					Check(dlg, CAutoLineMultiDlg::ID_ADD, !multi.empty() && multi[0][6] == "1");
					return wxID_OK;
				};
				Menu(frame, ID_AUTOLINE_MULTI);
				HS_CHECK(s_ui.nModal == 1);
				CheckCross(multi, 5, nFrom, before);
				CheckLines();
				multi.clear();
			}
			// 現在位置以降の削除-------------------------------------------------------------------
			else if (c[0] == "delafter")
			{
				const int64_t	nFrom	= std::stoll(c[1]);
				if (nFrom < 0 || nFrom > doc.GetLast())
				{
					bUse = false;
					continue;
				}
				s_ui.Clear();
				s_ui.ptMouse	= PointOf(frame, nFrom);
				s_ui.modal = [&](wxDialog& dlg)
				{
					Check(dlg, CAutoLineDlg::ID_DEL_AFTER, true);
					HS_CHECK(!dlg.FindWindow(CAutoLineDlg::ID_ITEM)->IsEnabled());
					return wxID_OK;
				};
				Menu(frame, ID_AUTOLINE);
				CheckLines();
			}
		}
		// 遅れの補正を戻して、照合の結果を確かめる
		if (!doc.IsDelayEnabled())
		{
			Menu(frame, ID_VIEW_IGNORE_DELAY);
		}
		HS_CHECK(frame.OpenFile(CopyIn("pattern.tmd", NewDir())));
		frame.SwitchView(VIEW_GRAPH);
		std::printf("golden auto: %d cases, %d results compared (%d by core)\n", nCases, nCompared, nCore);
		HS_CHECK(nCases > 0 && nCompared > 500);
		HS_CHECK(!doc.IsModified());

		// マウスがグラフの外なら何もしない。中止は線を変えない=====================================
		doc.GetLines().RemoveAll();
		doc.GetLines().Add(3);
		s_ui.Clear();
		s_ui.ptMouse = wxPoint(-5, 10);
		bool	bFromCursor	= true;
		s_ui.modal = [&](wxDialog& dlg)
		{
			Find<wxChoice>(dlg, CAutoLineDlg::ID_ITEM)->SetSelection(1);
			Find<wxChoice>(dlg, CAutoLineDlg::ID_COND)->SetSelection(0);
			Find<wxTextCtrl>(dlg, CAutoLineDlg::ID_THRESHOLD)->ChangeValue("10");
			Find<wxTextCtrl>(dlg, CAutoLineDlg::ID_PARAM)->ChangeValue("1");
			Find<wxTextCtrl>(dlg, CAutoLineDlg::ID_NUM)->ChangeValue("0");
			Check(dlg, CAutoLineDlg::ID_DEL_AFTER, false);
			Check(dlg, CAutoLineDlg::ID_FROM_CURSOR, bFromCursor);
			Check(dlg, CAutoLineDlg::ID_ADD, false);
			return wxID_OK;
		};
		Menu(frame, ID_AUTOLINE);
		HS_CHECK(Positions(doc) == "3");
		bFromCursor		= false;
		s_ui.bCancelEdit = true;
		Menu(frame, ID_AUTOLINE);
		HS_CHECK(s_ui.nEditProgress > 0 && Positions(doc) == "3");
		s_ui.bCancelEdit = false;

		// 条件ファイルと履歴。履歴は条件を読むだけ=================================================
		const wxString	strArc	= ToWx(dir / "a.arc");
		const wxString	strArn	= ToWx(dir / "v.arn");
		const wxString	strArm	= ToWx(dir / "m.arc");
		s_ui.Clear();
		s_ui.modal = [&](wxDialog& dlg)
		{
			Find<wxChoice>(dlg, CAutoLineDlg::ID_ITEM)->SetSelection(2);
			Find<wxChoice>(dlg, CAutoLineDlg::ID_COND)->SetSelection(1);
			Find<wxTextCtrl>(dlg, CAutoLineDlg::ID_THRESHOLD)->ChangeValue("12345.5");
			Find<wxTextCtrl>(dlg, CAutoLineDlg::ID_PARAM)->ChangeValue("3");
			Find<wxTextCtrl>(dlg, CAutoLineDlg::ID_NUM)->ChangeValue("4");
			s_ui.strFile = strArc;
			Click(dlg, CAutoLineDlg::ID_SAVE);
			Shot(dlg, "autoline");
			return wxID_CANCEL;
		};
		Menu(frame, ID_AUTOLINE);
		HS_CHECK(wxFileExists(strArc) && frame.GetSettings().GetHistory(HISTORY_ARC)[0] == strArc);
		s_ui.modal = [&](wxDialog& dlg)
		{
			Find<wxTextCtrl>(dlg, CAutoLineDlg::ID_THRESHOLD)->ChangeValue("7");
			Find<wxTextCtrl>(dlg, CAutoLineDlg::ID_PARAM)->ChangeValue("0.5");
			s_ui.strFile = strArn;
			Click(dlg, CAutoLineDlg::ID_SAVE);
			Shot(dlg, "autoline_value");
			return wxID_CANCEL;
		};
		Menu(frame, ID_AUTOLINE_VALUE);
		HS_CHECK(wxFileExists(strArn) && frame.GetSettings().GetHistory(HISTORY_ARN)[0] == strArn);
		const std::string	lines	= Positions(doc);
		Menu(frame, ID_HISTORY_FIRST + HISTORY_ARC * HISTORY_MAX);
		HS_CHECK(Positions(doc) == lines);
		s_ui.modal = [&](wxDialog& dlg)
		{
			const HsAutoLineCond	cond	= dynamic_cast<CAutoLineDlg&>(dlg).GetCond();
			HS_CHECK(cond.nItem == 2 && cond.nCond == 1 && cond.dThreshold == 12345.5 && cond.nContinue == 3
				&& cond.nSearchNum == 4);
			return wxID_CANCEL;
		};
		Menu(frame, ID_AUTOLINE);
		// 読込のボタン
		s_ui.modal = [&](wxDialog& dlg)
		{
			Find<wxTextCtrl>(dlg, CAutoLineDlg::ID_THRESHOLD)->ChangeValue("0");
			s_ui.strFile = strArn;
			Click(dlg, CAutoLineDlg::ID_LOAD);
			HS_CHECK(dynamic_cast<CAutoLineDlg&>(dlg).GetCond().dThreshold == 7.0);
			return wxID_CANCEL;
		};
		Menu(frame, ID_AUTOLINE_VALUE);
		// 複数条件の表の操作と保存
		s_ui.modal = [&](wxDialog& dlg)
		{
			auto&	m	= dynamic_cast<CAutoLineMultiDlg&>(dlg);
			while (m.GetGrid().GetNumberRows() > 1)
			{
				m.GetGrid().SetGridCursor(0, 0);
				Click(dlg, CAutoLineMultiDlg::ID_DEL_ROW);
			}
			HS_CHECK(!dlg.FindWindow(CAutoLineMultiDlg::ID_DEL_ROW)->IsEnabled());
			// 「現在位置以降の削除」でも、表と他の欄は使える
			Check(dlg, CAutoLineMultiDlg::ID_DEL_AFTER, true);
			HS_CHECK(m.GetGrid().IsEnabled() && dlg.FindWindow(CAutoLineMultiDlg::ID_ADD_ROW)->IsEnabled());
			Check(dlg, CAutoLineMultiDlg::ID_DEL_AFTER, false);
			m.GetGrid().SetCellValue(0, CAutoLineMultiDlg::COL_ITEM, ItemText(doc.GetData(), 1));
			m.GetGrid().SetCellValue(0, CAutoLineMultiDlg::COL_THRESHOLD, "11");
			Click(dlg, CAutoLineMultiDlg::ID_ADD_ROW);
			m.GetGrid().SetCellValue(1, CAutoLineMultiDlg::COL_THRESHOLD, "22");
			s_ui.strFile = strArm;
			Click(dlg, CAutoLineMultiDlg::ID_SAVE);
			Shot(dlg, "autoline_multi");
			return wxID_CANCEL;
		};
		Menu(frame, ID_AUTOLINE_MULTI);
		HS_CHECK(wxFileExists(strArm) && frame.GetSettings().GetHistory(HISTORY_ARM)[0] == strArm);
		Menu(frame, ID_HISTORY_FIRST + HISTORY_ARM * HISTORY_MAX);
		s_ui.modal = [&](wxDialog& dlg)
		{
			CHsAutoLineCondArray	a;
			dynamic_cast<CAutoLineMultiDlg&>(dlg).GetConds(a);
			HS_CHECK(a.GetSize() == 2 && a[0].dThreshold == 11.0 && a[1].dThreshold == 22.0 && a[0].nItem == 1);
			return wxID_CANCEL;
		};
		Menu(frame, ID_AUTOLINE_MULTI);
		// ないファイルは履歴から消す
		fs::remove(ToPath(strArc));
		const size_t	nHistory	= frame.GetSettings().GetHistory(HISTORY_ARC).size();
		Menu(frame, ID_HISTORY_FIRST + HISTORY_ARC * HISTORY_MAX);
		HS_CHECK(frame.GetSettings().GetHistory(HISTORY_ARC).size() == nHistory - 1);
		// INI に残る
		const CAppSettings	settings(ToWx(s_dir / "test.ini"));
		HS_CHECK(settings.GetHistory(HISTORY_ARN).size() == 1 && settings.GetHistory(HISTORY_ARM).size() == 1);
		HS_CHECK(!settings.m_strPickupSave.empty());
	}

#ifdef _WIN32		// Windows のキー入力の変換を使う
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestAccel
	// [機能]	Alt+A、Alt+M、Alt+V が、メニューの Alt キーより先に働くことを確かめる（Alt+V は「表示(&V)」と重なる）
	// [引数]	frame	: メインフレーム
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestAccel(CMainFrame& frame)
	{
		HS_CHECK(frame.OpenFile(MakeTmd(3, 100)));
		frame.SwitchView(VIEW_GRAPH);
		frame.DoMenuUpdates();
		for (const char c : { 'A', 'M', 'V' })
		{
			s_ui.Clear();
			// Alt キーを押した状態にする-----------------------------------------------------------
			BYTE	aOld[256]	= {};
			::GetKeyboardState(aOld);
			BYTE	aKey[256]	= {};
			aKey[VK_MENU]	= 0x80;
			aKey[VK_LMENU]	= 0x80;
			::SetKeyboardState(aKey);
			// グラフへのキー入力として、変換処理に渡す---------------------------------------------
			MSG	msg	= {};
			msg.hwnd	= static_cast<HWND>(frame.GetGraph().GetHandle());
			msg.message	= WM_SYSKEYDOWN;
			msg.wParam	= static_cast<WPARAM>(c);
			msg.lParam	= 0x20000001;
			const bool	bDone	= frame.MSWTranslateMessage(&msg);
			::SetKeyboardState(aOld);
			Pump();
			HS_CHECK(bDone && s_ui.nModal == 1);
		}
	}
#endif

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestShiftChannels
	// [機能]	チャンネルを挿入しても、番号で覚えている設定が同じチャンネルを指すことを確かめる
	// [引数]	frame	: メインフレーム
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestShiftChannels(CMainFrame& frame)
	{
		CMuFTDRDoc&		doc		= frame.GetDoc();
		const wxString	strFile	= MakeTmd(3, 100);
		// 挿入の位置と基準の指定と、元の3チャンネルの挿入後の番号
		struct Case { int nPos; int nBase; int anExpect[3]; };
		// 先頭、T1の後、最後に2本ずつ
		for (const Case& test : { Case{ 0, -1, { 2, 3, 4 } }, Case{ 2, 0, { 0, 3, 4 } }, Case{ 1, -1, { 0, 1, 2 } } })
		{
			frame.GetDoc().Clear();		// 同じファイルは読み直さないので、閉じてから開く
			HS_CHECK(frame.OpenFile(strFile));
			frame.SwitchView(VIEW_GRAPH);
			// 軸、解析、統計の設定にチャンネル番号を入れる-----------------------------------------
			CHsLineChartCfgArray	cfg	= doc.GetCfg();
			cfg[1].m_nChannel	= 2;
			cfg[2].m_nChannel	= 0;
			cfg[3].m_nChannel	= -1;
			cfg[4].m_nChannel	= 3;		// 対応するチャンネルがない
			cfg[5].m_nChannel	= 1;
			doc.ApplyCfg(cfg);
			doc.Anal().filter.nChannel	= 1;
			doc.Anal().histX.nChannel	= 0;
			doc.Anal().histY.nChannel	= 2;
			CHsStatSegmentArray	segments;
			segments.Add({ 0, 10 });
			HS_CHECK(doc.RunStat(segments, nullptr) == EHsAnalResult::Ok);
			// 欠測データ除去の基準を T2 にする(除く行はない)
			s_ui.Clear();
			s_ui.modal = [](wxDialog& dlg)
			{
				Find<wxChoice>(dlg, CNoDataDlg::ID_BASE)->SetSelection(1);
				Find<CHsNumberText>(dlg, CNoDataDlg::ID_THRESHOLD)->SetNumber(-1.0);
				return wxID_OK;
			};
			Menu(frame, ID_REMOVE_NODATA);
			HS_CHECK(!doc.IsModified());

			// 2本挿入------------------------------------------------------------------------------
			s_ui.modal = [&](wxDialog& dlg)
			{
				Find<wxChoice>(dlg, CInsertChannelDlg::ID_POS)->SetSelection(test.nPos);
				Find<wxChoice>(dlg, CInsertChannelDlg::ID_BASE)->SetSelection(test.nBase);
				Find<CHsNumberText>(dlg, CInsertChannelDlg::ID_COUNT)->SetNumber(2);
				return wxID_OK;
			};
			Menu(frame, ID_ADD_CHANNEL);
			HS_CHECK(doc.GetData().GetChannels() == 5);
			// 番号が付け替わったことの確認---------------------------------------------------------
			const int*	n	= test.anExpect;
			const CHsLineChartCfgArray&	now	= doc.GetCfg();
			HS_CHECK(now[1].m_nChannel == n[2] && now[2].m_nChannel == n[0] && now[3].m_nChannel == -1
				&& now[4].m_nChannel == (n[2] == 2 ? 3 : 5) && now[5].m_nChannel == n[1]);
			HS_CHECK(doc.Anal().filter.nChannel == n[1] && doc.Anal().histX.nChannel == n[0]
				&& doc.Anal().histY.nChannel == n[2]);
			HS_CHECK(doc.Anal().stat.FindColumn(n[0]) == 0 && doc.Anal().stat.FindColumn(n[1]) == 1
				&& doc.Anal().stat.FindColumn(n[2]) == 2);
			int	nShown	= -1;
			s_ui.modal = [&](wxDialog& dlg)
			{
				nShown = Find<wxChoice>(dlg, CNoDataDlg::ID_BASE)->GetSelection();
				return wxID_CANCEL;
			};
			Menu(frame, ID_REMOVE_NODATA);
			HS_CHECK(nShown == n[1]);
			ShowAllViews(frame);
		}
		s_ui.Clear();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestMenus
	// [機能]	追加したコマンドがメニューバーと右クリックメニューにあることと、拡張編集モードの周波数の欄を確かめる
	// [引数]	frame	: メインフレーム
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestMenus(CMainFrame& frame)
	{
		HS_CHECK(frame.OpenFile(MakeTmd(3, 100)));
		frame.SwitchView(VIEW_GRAPH);
		// メニューバー-----------------------------------------------------------------------------
		for (const int nId : { int(ID_BATCH_CONVERT), int(ID_BATCH_PICKUP), int(ID_BATCH_CUT), int(ID_APPEND_FILE),
			int(ID_APPEND_FILES), int(ID_DELETE_RANGE), int(ID_ADD_BLANK), int(ID_ADD_CHANNEL), int(ID_REMOVE_NODATA),
			int(ID_AUTOLINE), int(ID_AUTOLINE_MULTI), int(ID_AUTOLINE_VALUE) })
		{
			HS_CHECK(frame.GetMenuBar()->FindItem(nId) != nullptr);
		}
		// グラフの右クリックメニュー---------------------------------------------------------------
		s_ui.Clear();
		Menu(frame, ID_GRAPH_POPUP);
		for (const int nId : { int(ID_BATCH_CONVERT), int(ID_APPEND_FILE), int(ID_APPEND_FILES), int(ID_DELETE_RANGE),
			int(ID_ADD_BLANK), int(ID_AUTOLINE), int(ID_AUTOLINE_VALUE) })
		{
			HS_CHECK(s_ui.InPopup(nId));
		}
		HS_CHECK(!s_ui.InPopup(ID_BATCH_PICKUP) && !s_ui.InPopup(ID_BATCH_CUT));
		// 情報と結果の画面の右クリックメニュー-----------------------------------------------------
		for (const EViewType eView : { VIEW_INFO, VIEW_RESULT })
		{
			frame.SwitchView(eView);
			s_ui.popupIds.clear();
			wxContextMenuEvent	event(wxEVT_CONTEXT_MENU);
			wxWindow&	win	= eView == VIEW_INFO ? static_cast<wxWindow&>(frame.GetInfo()) : frame.GetResult();
			win.GetEventHandler()->ProcessEvent(event);
			HS_CHECK(s_ui.InPopup(ID_BATCH_CONVERT) && s_ui.InPopup(ID_ADD_BLANK) && s_ui.InPopup(ID_REMOVE_NODATA));
			HS_CHECK(!s_ui.InPopup(ID_DELETE_RANGE));
		}

		// 周波数の欄は、拡張編集モードでは入力できるが、内容は捨てる===============================
		frame.SwitchView(VIEW_INFO);
		frame.GetInfo().SelectPage(INFO_FILE);
		wxGrid&	grid	= frame.GetInfo().GetGrid(INFO_FILE).GetGrid();
		HS_CHECK(grid.IsReadOnly(6, 1));
		Menu(frame, ID_ADVANCED_EDIT);
		HS_CHECK(!grid.IsReadOnly(6, 1));
		const wxString	strRate	= grid.GetCellValue(6, 1);
		grid.SetCellValue(6, 1, "999");
		grid.SetGridCursor(6, 1);
		grid.EnableCellEditControl(true);
		HS_CHECK(grid.IsCellEditControlEnabled());
		grid.DisableCellEditControl();
		HS_CHECK(grid.GetCellValue(6, 1) == strRate && !frame.GetDoc().IsModified());
		Menu(frame, ID_ADVANCED_EDIT);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestExtInfo
	// [機能]	チャンネル情報の表の「拡張情報」のメニューと、画面の追加、変更、削除、入力の誤りを確かめる
	// [引数]	frame	: 対象のメインウィンドウ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestExtInfo(CMainFrame& frame)
	{
		CMuFTDRDoc&	doc	= frame.GetDoc();
		doc.Clear();
		frame.SwitchView(VIEW_INFO);
		frame.GetInfo().SelectPage(INFO_CHANNEL);
		HS_CHECK(!Enabled(frame, ID_CHANNEL_EXT));		// データがない
		HS_CHECK(frame.OpenFile(MakeTmd(3, 100)));
		frame.SwitchView(VIEW_INFO);
		frame.GetInfo().SelectPage(INFO_FILE);
		HS_CHECK(!Enabled(frame, ID_CHANNEL_EXT));		// チャンネル情報の表だけ
		s_ui.popupIds.clear();
		wxContextMenuEvent	menu(wxEVT_CONTEXT_MENU);
		frame.GetInfo().GetEventHandler()->ProcessEvent(menu);
		HS_CHECK(!s_ui.InPopup(ID_CHANNEL_EXT));
		frame.GetInfo().SelectPage(INFO_CHANNEL);
		frame.GetInfo().GetEventHandler()->ProcessEvent(menu);
		HS_CHECK(s_ui.InPopup(ID_CHANNEL_EXT));
		wxGrid&	table	= frame.GetInfo().GetGrid(INFO_CHANNEL).GetGrid();
		table.ClearSelection();
		table.SelectBlock(0, 0, 0, 2);		// 見出しの行だけ
		HS_CHECK(!Enabled(frame, ID_CHANNEL_EXT));
		table.SelectBlock(0, 1, table.GetNumberRows() - 1, 1);		// 列の全体は、最初のチャンネル
		HS_CHECK(Enabled(frame, ID_CHANNEL_EXT));
		table.ClearSelection();
		table.SetGridCursor(2, 1);
		HS_CHECK(Enabled(frame, ID_CHANNEL_EXT));

		// 追加と、入力の誤り=======================================================================
		CHsExtInfo		source;
		const uint8_t	abUnknown[]	= { 11, 0, 0, 0, 9, 1, 2, 0, 'u', 1, 2 };
		HS_CHECK(source.Decode(abUnknown, sizeof(abUnknown)) && source.SetReal("lat", 35.5));
		doc.SetChannelExt(1, source);
		doc.SetModified(false);
		const auto	Run	= [&](const std::function<int(wxDialog&)>& modal)
		{
			s_ui.Clear();
			s_ui.modal = modal;
			Menu(frame, ID_CHANNEL_EXT);
			HS_CHECK(s_ui.nModal == 1);
		};
		// 変えずに OK なら、変更なし
		Run([&](wxDialog& dlg)
		{
			Click(dlg, wxID_OK);
			return wxID_OK;
		});
		HS_CHECK(!doc.IsModified() && doc.GetData().GetChannel(1).GetExt() == source);
		Run([&](wxDialog& dlg)
		{
			wxGrid&	grid	= *Find<wxGrid>(dlg, CExtInfoDlg::ID_GRID);
			HS_CHECK(grid.GetNumberRows() == 2 && grid.GetCellValue(0, CExtInfoDlg::COL_TYPE) == J("(不明)")
				&& grid.IsReadOnly(0, CExtInfoDlg::COL_VALUE) && grid.GetCellValue(1, CExtInfoDlg::COL_VALUE) == "35.5");
			Shot(dlg, "extinfo");
			Click(dlg, CExtInfoDlg::ID_ADD);
			Click(dlg, CExtInfoDlg::ID_ADD);
			Click(dlg, CExtInfoDlg::ID_ADD);
			HS_CHECK(grid.GetNumberRows() == 5);
			const auto	Set	= [&](int nRow, const char* pszName, const char* pszType, const char* pszValue)
			{
				grid.SetCellValue(nRow, CExtInfoDlg::COL_NAME, J(pszName));
				grid.SetCellValue(nRow, CExtInfoDlg::COL_TYPE, J(pszType));
				grid.SetCellValue(nRow, CExtInfoDlg::COL_VALUE, J(pszValue));
			};
			// 誤りがあれば知らせて、閉じない
			for (const auto& [pszName, pszType, pszValue] : { std::make_tuple("a b", "実数", "1"),
				std::make_tuple("LAT", "実数", "1"), std::make_tuple("n", "実数", "x"), std::make_tuple("n", "整数", "1.5"),
				std::make_tuple("", "文字列", "v") })
			{
				Set(2, pszName, pszType, pszValue);
				const size_t	nBefore	= s_ui.astrMessage.size();
				Click(dlg, wxID_OK);
				HS_CHECK(s_ui.astrMessage.size() == nBefore + 1 && grid.GetGridCursorRow() == 2);
			}
			Set(2, "count", "整数", "-7");
			Set(3, "site", "文字列", "観測点, A");
			Set(4, "", "実数", "");		// 空の行は、ないものとする
			const size_t	nBefore	= s_ui.astrMessage.size();
			Click(dlg, wxID_OK);
			HS_CHECK(s_ui.astrMessage.size() == nBefore);
			return wxID_OK;
		});
		const CHsExtInfo	ext	= doc.GetData().GetChannel(1).GetExt();
		double		d	= 0.0;
		int64_t		n	= 0;
		CHsString	str;
		HS_CHECK(doc.IsModified() && ext.GetCount() == 4 && ext.GetType(0) == 9 && ext.GetReal("lat", d) && d == 35.5);
		HS_CHECK(ext.GetInt("count", n) && n == -7 && ext.GetText("site", str) && str == "観測点, A");
		HS_CHECK(doc.GetData().GetChannel(0).GetExt().IsEmpty());

		// 削除と取消。複数を選んでいるときは、最初のチャンネル=====================================
		doc.SetModified(false);
		table.SetGridCursor(3, 1);
		table.SelectBlock(2, 0, 3, 2);
		Run([&](wxDialog& dlg)
		{
			wxGrid&	grid	= *Find<wxGrid>(dlg, CExtInfoDlg::ID_GRID);
			HS_CHECK(grid.GetNumberRows() == 4);
			grid.SetGridCursor(0, 0);
			Click(dlg, CExtInfoDlg::ID_DELETE);
			HS_CHECK(grid.GetNumberRows() == 3);
			return wxID_CANCEL;
		});
		HS_CHECK(!doc.IsModified() && doc.GetData().GetChannel(1).GetExt() == ext);
		Run([&](wxDialog& dlg)
		{
			wxGrid&	grid	= *Find<wxGrid>(dlg, CExtInfoDlg::ID_GRID);
			grid.SelectBlock(0, 0, 1, 2);
			Click(dlg, CExtInfoDlg::ID_DELETE);
			Click(dlg, wxID_OK);
			return wxID_OK;
		});
		const CHsExtInfo&	now	= doc.GetData().GetChannel(1).GetExt();
		HS_CHECK(doc.IsModified() && now.GetCount() == 2 && now.GetName(0) == "count" && now.GetName(1) == "site");
		table.ClearSelection();
		doc.Clear();
		s_ui.Clear();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MakeSparseTmd
	// [機能]	途中の5塊が欠測の、欠測の塊を省いたデータ(U16、3チャンネル、10Hz)を新しいフォルダーに作る
	// [引数]	nFirst	: 最初のタグ名の番号(T1 なら 1)
	// [戻値]	作ったファイル(s.tmd)のパス
	// [備考]	値は 1～1000。欠測の行は全部 0
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString MakeSparseTmd(int nFirst)
	{
		std::vector<std::string>		astrTag;
		for (int i = 0; i < 3; ++i)
		{
			astrTag.push_back("T" + std::to_string(nFirst + i));
		}
		std::vector<HSS_TMD_DATAINFO>	info;
		for (const std::string& str : astrTag)
		{
			info.push_back(HsTestInfo(str.c_str(), 0.0f, 1000.0f));
		}
		std::vector<uint16_t>	data;
		for (int i = 0; i < 8 * HS_SPARSE_ROWS; ++i)
		{
			const bool	bBlank	= i >= HS_SPARSE_ROWS && i < 6 * HS_SPARSE_ROWS;
			for (int c = 0; c < 3; ++c)
			{
				data.push_back(static_cast<uint16_t>(bBlank ? 0 : (i + c * 7) % 1000 + 1));
			}
		}
		const fs::path	dir		= NewDir();
		const wxString	strFile	= ToWx(dir / "s.tmd");
		CHsDataMF		mf;
		const uint8_t	abBlank[6]	= {};
		HS_CHECK(HsTestLoadU16(mf, dir, info, data) && mf.MakeSparse(0, abBlank) && mf.IsSparse());
		HsTmdSaveOption	option;
		option.nCompress	= HS_TMD_COMPRESS_BLOSC2;
		HS_CHECK(HsSaveTmd(mf, strFile.utf8_str(), option) == EHsSaveResult::Ok);
		return strFile;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ExpandAsked
	// [機能]	引き伸ばしの確認を出した回数を数える
	// [引数]	なし
	// [戻値]	回数
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int ExpandAsked()
	{
		int	n	= 0;
		for (const wxString& str : s_ui.astrConfirm)
		{
			n += str.Contains(J("引き伸ばします")) ? 1 : 0;
		}
		return n;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestSparse
	// [機能]	欠測の塊を省いたデータで、引き伸ばしの確認が1回だけ出て、断ると何も変わらないことを確かめる。
	//			連結、一括の追加、マージ、一括処理、ブランクの追加、欠測データ除去、演算とフィルターの上書き
	// [引数]	frame	: メインフレーム
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestSparse(CMainFrame& frame)
	{
		CMuFTDRDoc&			doc			= frame.GetDoc();
		const CHsDataMF&	data		= doc.GetData();
		const wxString		strFile		= MakeSparseTmd(1);
		const wxString		strSame		= MakeSparseTmd(1);
		const wxString		strOther	= MakeSparseTmd(4);
		std::string			before;
		int64_t				nRaw		= 0;
		const auto	Open	= [&]
		{
			doc.Clear();		// 同じファイルは読み直さないので、閉じてから開く
			HS_CHECK(frame.OpenFile(strFile) && data.IsSparse());
			before	= Snapshot(data);
			nRaw	= data.GetRawSize();
			s_ui.Clear();
		};
		const auto	Unchanged	= [&]
		{
			return data.IsSparse() && data.GetRawSize() == nRaw && Snapshot(data) == before && !doc.IsModified();
		};

		// ファイルの追加===========================================================================
		for (const bool bYes : { false, true })
		{
			Open();
			s_ui.strFile	= strSame;
			s_ui.answers	= { false, true, bYes };		// 空きの質問があるときは、埋めない
			CHsDataMF	add;
			HS_CHECK(Load(add, strSame));
			if (CHsDataEdit::CalcAppendGap(data, add) <= 0)
			{
				s_ui.answers.pop_front();
			}
			Menu(frame, ID_APPEND_FILE);
			HS_CHECK(ExpandAsked() == 1);
			HS_CHECK(bYes ? data.GetAbsSteps() > 8 * HS_SPARSE_ROWS && doc.IsModified() : Unchanged());
		}
		// 一括の追加。2つ足しても、聞くのは1回----------------------------------------------------
		for (const bool bYes : { false, true })
		{
			Open();
			s_ui.answers	= { bYes };
			s_ui.modal		= [&](wxDialog& dlg)
			{
				dynamic_cast<CAppendFilesDlg&>(dlg).GetFilePanel().AddFiles(Files({ strSame, strSame }));
				Find<wxCheckBox>(dlg, CAppendFilesDlg::ID_GAP)->SetValue(false);
				return wxID_OK;
			};
			Menu(frame, ID_APPEND_FILES);
			HS_CHECK(ExpandAsked() == 1 && s_ui.astrConfirm.size() == 1);
			HS_CHECK(bYes ? data.GetAbsSteps() == 24 * HS_SPARSE_ROWS && doc.IsModified() : Unchanged());
		}
		// マージ===================================================================================
		for (const bool bYes : { false, true })
		{
			Open();
			s_ui.answers	= { bYes };
			s_ui.modal		= [&](wxDialog& dlg)
			{
				auto*	p	= dynamic_cast<CMargeDlg*>(&dlg);
				if (!p)
				{
					return static_cast<int>(wxID_CANCEL);
				}
				HsTestShow(*p);
				s_ui.strFile = strOther;
				Click(*p, CMargeDlg::ID_FILE);
				return static_cast<int>(wxID_OK);
			};
			Menu(frame, ID_MARGE_FILE);
			HS_CHECK(ExpandAsked() == 1 && s_ui.astrConfirm.size() == 1);
			HS_CHECK(bYes ? data.GetChannels() == 6 && doc.IsModified() : Unchanged());
		}
		// ブランクの追加===========================================================================
		for (const bool bYes : { false, true })
		{
			Open();
			s_ui.answers	= { true, bYes };
			s_ui.modal		= [&](wxDialog& dlg)
			{
				static_cast<CNumberDlg&>(dlg).SetValue(0, 25);
				return wxID_OK;
			};
			Menu(frame, ID_ADD_BLANK);
			HS_CHECK(ExpandAsked() == 1 && s_ui.astrConfirm.size() == 2);
			HS_CHECK(bYes ? data.GetAbsSteps() == 8 * HS_SPARSE_ROWS + 25 && doc.IsModified() : Unchanged());
		}
		// 欠測データ除去===========================================================================
		for (const bool bYes : { false, true })
		{
			Open();
			s_ui.answers	= { bYes };
			s_ui.modal		= [&](wxDialog& dlg)
			{
				Find<wxChoice>(dlg, CNoDataDlg::ID_BASE)->SetSelection(0);
				Find<CHsNumberText>(dlg, CNoDataDlg::ID_THRESHOLD)->SetNumber(0.5);
				return wxID_OK;
			};
			Menu(frame, ID_REMOVE_NODATA);
			HS_CHECK(ExpandAsked() == 1 && s_ui.astrConfirm.size() == 1);
			HS_CHECK(bYes ? data.GetAbsSteps() == 3 * HS_SPARSE_ROWS && doc.IsModified() : Unchanged());
		}
		// 演算式とフィルターで、今のチャンネルに上書き=============================================
		for (const bool bFilter : { false, true })
		{
			for (const bool bYes : { false, true })
			{
				Open();
				s_ui.answers	= { bYes };
				if (bFilter)
				{
					HsFilterCond	cond;
					cond.strSource	= "T2";
					cond.strTag		= "T1";
					doc.Anal().filterList.RemoveAll();
					HS_CHECK(doc.Anal().filterList.Add(cond) >= 0);
					Menu(frame, ID_FILTER_RUN);
					doc.Anal().filterList.RemoveAll();
				}
				else
				{
					doc.Anal().formula.SetFormaula("T1=T2+1");
					Menu(frame, ID_FORMULA_RUN);
					doc.Anal().formula.SetFormaula("");
				}
				HS_CHECK(ExpandAsked() == 1 && s_ui.astrConfirm.size() == 1);
				// 演算とフィルターは、変更の印を付けない
				HS_CHECK(bYes ? !data.IsSparse() && Snapshot(data) != before : Unchanged());
			}
		}
		// 一括処理。圧縮しない形式は引き伸ばすので、2ファイルでも1回だけ聞く========================
		int	nFormat	= 0;		// BLOSC2
		s_ui.Clear();
		s_ui.modal = [&](wxDialog& dlg)
		{
			dynamic_cast<CConvertDlg&>(dlg).GetFilePanel().AddFiles(Files({ strFile, strSame }));
			Find<wxChoice>(dlg, CConvertDlg::ID_FORMAT)->SetSelection(nFormat);
			return wxID_OK;
		};
		const auto	Exists	= [&](const wxString& str) { return wxFileExists(str + ".tmd"); };
		Menu(frame, ID_BATCH_CONVERT);
		HS_CHECK(s_ui.astrConfirm.empty() && Exists(strFile) && Exists(strSame));
		nFormat = 1;		// 無圧縮
		for (const bool bYes : { false, true })
		{
			fs::remove(ToPath(strFile + ".tmd"));
			fs::remove(ToPath(strSame + ".tmd"));
			s_ui.astrConfirm.clear();
			s_ui.answers	= { bYes };
			Menu(frame, ID_BATCH_CONVERT);
			HS_CHECK(ExpandAsked() == 1 && s_ui.astrConfirm.size() == 1);
			HS_CHECK(Exists(strFile) == bYes && Exists(strSame) == bYes);
		}
		doc.Clear();
		s_ui.Clear();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	RunTests
	// [機能]	一時フォルダーを作り、全部の試験を順に実行して、後で消す
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void RunTests()
	{
		s_dir = fs::temp_directory_path() / HsTestTempName(u8"hs_ui_edit_");
		fs::remove_all(s_dir);
		fs::create_directories(s_dir);
		{
			CMainFrame*	pFrame	= new CMainFrame(ToWx(s_dir / "test.ini"));
			std::printf("-- menus\n");		TestMenus(*pFrame);
			std::printf("-- convert\n");	TestConvert(*pFrame);
			std::printf("-- cut\n");		TestCut(*pFrame);
			std::printf("-- pickup\n");		TestPickup(*pFrame);
			std::printf("-- append\n");		TestAppend(*pFrame);
			std::printf("-- edit\n");		TestEdit(*pFrame);
			std::printf("-- shift\n");		TestShiftChannels(*pFrame);
			std::printf("-- sparse\n");		TestSparse(*pFrame);
			std::printf("-- extinfo\n");	TestExtInfo(*pFrame);
			std::printf("-- autoline\n");	TestAutoLine(*pFrame);
			std::printf("-- autoline missing\n");	TestAutoLineMissing(*pFrame);
#ifdef _WIN32
			std::printf("-- accel\n");		TestAccel(*pFrame);
#endif
			s_ui.Clear();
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
// [機能]	wxWidgets を初期化し、画面の代わりを設定して試験を実行する
// [引数]	argc	: 引数の数
//			argv	: 引数。--png <フォルダー> で画面の画像を保存する
// [戻値]	0:全部成功、1:失敗あり、または初期化の失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int main(int argc, char** argv)
{
	return HsTestGuiMain(argc, argv, s_ui, RunTests);
}
