//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	test_ui_marge.cpp
//	目的		:	ファイルのマージの画面の試験。データは一時フォルダーに作るか複写して使う。利用者の環境は変えない。
//					hs_ui_marge --png <出力フォルダー> で画面の画像を保存する
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <vector>

#include <wx/grid.h>
#include <wx/app.h>
#include <wx/bitmap.h>
#include <wx/button.h>
#include <wx/choice.h>
#include <wx/clrpicker.h>
#include <wx/dcmemory.h>
#include <wx/image.h>
#include <wx/menu.h>
#include <wx/rawbmp.h>
#include <wx/stopwatch.h>
#ifdef _WIN32
#include <wx/msw/wrapwin.h>
#endif

#include "Dialogs.h"
#include "HsTest.h"
#include "HsTestTmd.h"
#include "HsTestUi.h"
#include "lib/HsMeas/HsDataEdit.h"
#include "MainFrame.h"
#include "MargeDlg.h"
#include "SelectTagDlg.h"
#include "UiHost.h"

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
		// 出したメッセージを記録する。確認は、Confirm は「はい」、ほかは「いいえ」
		void Message(wxWindow*, const wxString& str, long) override		{ astrMessage.Add(str);	}
		bool Confirm(wxWindow*, const wxString&) override				{ return true;			}
		bool ConfirmNo(wxWindow*, const wxString&) override				{ return false;			}
		int AskSave(wxWindow*, const wxString&) override				{ return wxNO;			}
		bool GetClipboard(wxString&) override							{ return false;			}
		bool SetClipboard(const wxString&) override						{ return true;			}
		// 編集と読込の進み。bCancelEdit、bCancelLoad なら中止する
		bool OnEditProgress(int64_t, int64_t) override					{ return !bCancelEdit;	}
		bool OnLoadProgress(int64_t, int64_t) override					{ return !bCancelLoad;	}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CTestUi::AskFile
		// [機能]	ファイルの選択の代わり。表題を記録して strFile を返す
		// [引数]	strTitle	: 表題
		// [戻値]	strFile の値
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		wxString AskFile(wxWindow*, const wxString& strTitle, const wxString&, const wxString&, const wxString&, bool) override
		{
			strAskTitle = strTitle;
			return strFile;
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CTestUi::ShowModal
		// [機能]	ダイアログは表示せず、modal に操作させる。modal がなければキャンセル
		// [引数]	dlg	: ダイアログ
		// [戻値]	ダイアログの結果
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		int ShowModal(wxDialog& dlg) override
		{
			++nModal;
			return modal ? modal(dlg) : wxID_CANCEL;
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CTestUi::Clear
		// [機能]	記録と答の設定を、初期の状態に戻す
		// [引数]	なし
		// [戻値]	なし
		// [備考]	strAskTitle は戻さない
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void Clear()
		{
			astrMessage.clear();
			strFile.clear();
			nModal		= 0;
			bCancelEdit	= bCancelLoad = false;
			modal		= nullptr;
		}

		wxArrayString					astrMessage;								// 出したメッセージ
		wxString						strFile, strAskTitle;						// ファイルの選択の答、直前のファイル選択の表題
		std::function<int(wxDialog&)>	modal;										// ダイアログの操作。戻値が ShowModal の結果
		int								nModal = 0;									// 呼ばれたダイアログの数
		bool							bCancelEdit = false, bCancelLoad = false;	// true:編集を中止する、true:読込を中止する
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
	wxString J(const char* psz)				{ return wxString::FromUTF8(psz);				}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FromU8
	// [機能]	UTF-8 の文字列をパスにする
	// [引数]	psz	: UTF-8 の文字列
	// [戻値]	パス
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	fs::path FromU8(const char* psz)		{ return fs::path(std::u8string(reinterpret_cast<const char8_t*>(psz)));	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Golden
	// [機能]	旧版の出力などを置いた照合用のフォルダーを返す
	// [引数]	なし
	// [戻値]	HS_GOLDEN_DIR のパス
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	fs::path Golden()						{ return FromU8(HS_GOLDEN_DIR);					}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Sample
	// [機能]	同梱のサンプルのフォルダーを返す
	// [引数]	なし
	// [戻値]	HS_SAMPLE_DIR のパス
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	fs::path Sample()						{ return FromU8(HS_SAMPLE_DIR);					}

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
	// [関数]	Copy
	// [機能]	ファイルを新しいフォルダーに複写する。元のデータは必ず複写して使う
	// [引数]	src	: 元のファイル
	// [戻値]	複写先のパス
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString Copy(const fs::path& src)
	{
		const fs::path	dst	= NewDir() / src.filename();
		fs::copy_file(src, dst);
		return ToWx(dst);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MakeTmd
	// [機能]	チャンネルのタグと値（記録値）の指定で、U16 の TMD を作る
	// [引数]	astrTag	: タグ名。数がチャンネル数
	//			nSteps	: ステップ数
	//			fRate	: サンプリング周波数 [Hz]
	//			value	: ステップ番号とチャンネル番号から記録値を返す関数
	// [戻値]	作ったファイル（t.tmd）のパス
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString MakeTmd(const std::vector<std::string>& astrTag, int nSteps, float fRate,
		const std::function<uint16_t(int, int)>& value)
	{
		std::vector<HSS_TMD_DATAINFO>	info;
		for (const std::string& str : astrTag)
		{
			info.push_back(HsTestInfo(str.c_str(), 0.0f, 1000.0f));
		}
		std::vector<uint16_t>	data;
		for (int i = 0; i < nSteps; ++i)
		{
			for (int c = 0; c < static_cast<int>(astrTag.size()); ++c)
			{
				data.push_back(value(i, c));
			}
		}
		// ヘッダーを作る---------------------------------------------------------------------------
		HSS_TMD_HEADER	header	= {};
		std::memcpy(header.szMagic, HS_TMD_MAGIC_MK1, HS_TMD_MAGIC_LEN);
		header.fSmpRate		= fRate;
		header.cSmpRateType	= HS_TMD_TIME_SEC;
		header.dwStepSize	= static_cast<uint32_t>(info.size() * sizeof(uint16_t));
		header.dwStepNum	= static_cast<uint32_t>(nSteps);
		header.dwChNum		= static_cast<uint32_t>(info.size());
		// ヘッダー、チャンネル情報、データの順に書く-----------------------------------------------
		const fs::path	path	= NewDir() / "t.tmd";
		std::ofstream	file(path, std::ios::binary);
		file.write(reinterpret_cast<const char*>(&header), sizeof(header));
		file.write(reinterpret_cast<const char*>(info.data()),
			static_cast<std::streamsize>(info.size() * sizeof(HSS_TMD_DATAINFO)));
		file.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size() * sizeof(uint16_t)));
		return ToWx(path);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Wave
	// [機能]	試験用の波形の記録値を作る
	// [引数]	i	: ステップ番号
	//			c	: チャンネル番号
	// [戻値]	(i+c*7)%1000
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	uint16_t Wave(int i, int c)		{ return static_cast<uint16_t>((i + c * 7) % 1000);	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Snapshot
	// [機能]	データの内容（点数、チャンネル、生値）を文字列にする。前後の比較に使う
	// [引数]	data	: 対象のデータ
	// [戻値]	点数、チャンネル数、タグ名、生データを並べた文字列
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string Snapshot(const CHsDataMF& data)
	{
		std::string	str	= std::to_string(data.GetAbsSteps()) + " " + std::to_string(data.GetChannels()) + " ";
		for (int i = 0; i < data.GetChannels(); ++i)
		{
			str += data.GetChannel(i).GetTagName().GetData();
			str += ",";
		}
		str.append(reinterpret_cast<const char*>(data.GetRawData()), static_cast<size_t>(data.GetRawSize()));
		return str;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Click
	// [機能]	ボタンを押したのと同じイベントを送る
	// [引数]	win		: ボタンの親
	//			nId		: ボタンの ID
	//			nTimes	: 押す回数
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Click(wxWindow& win, int nId, int nTimes = 1)
	{
		wxWindow*	pButton	= win.FindWindow(nId);
		for (int i = 0; i < nTimes; ++i)
		{
			wxCommandEvent	event(wxEVT_BUTTON, nId);
			event.SetEventObject(pButton);
			pButton->GetEventHandler()->ProcessEvent(event);
		}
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
	// [関数]	Label
	// [機能]	部品の表示の文字列を返す
	// [引数]	dlg	: 探す親
	//			nId	: 部品の ID
	// [戻値]	文字列
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString Label(wxWindow& dlg, int nId)	{ return dlg.FindWindow(nId)->GetLabel();	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Choose
	// [機能]	選択肢を選んで、変更のイベントを送る
	// [引数]	dlg		: 親のダイアログ
	//			nId		: 選択の部品の ID
	//			nSel	: 選択肢の番号
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Choose(wxWindow& dlg, int nId, int nSel)
	{
		wxChoice*	pChoice	= Find<wxChoice>(dlg, nId);
		pChoice->SetSelection(nSel);
		wxCommandEvent	event(wxEVT_CHOICE, nId);
		event.SetEventObject(pChoice);
		pChoice->GetEventHandler()->ProcessEvent(event);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Mouse
	// [機能]	グラフにマウスのイベントを送る
	// [引数]	graph	: マージのグラフ
	//			type	: イベントの種類
	//			x		: 位置（横）
	//			y		: 位置（縦）
	//			bShift	: true:Shift を押した状態
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Mouse(CMargeGraph& graph, const wxEventType type, int x, int y, bool bShift = false)
	{
		wxMouseEvent	event(type);
		event.SetEventObject(&graph);
		event.SetPosition(wxPoint(x, y));
		event.SetShiftDown(bShift);
		event.SetLeftDown(type != wxEVT_LEFT_UP);
		graph.GetEventHandler()->ProcessEvent(event);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Drag
	// [機能]	押す、動かす、離すの順にイベントを送って、横にドラッグする
	// [引数]	graph	: マージのグラフ
	//			xFrom	: 始めの位置（横）
	//			xTo		: 終わりの位置（横）
	//			y		: 位置（縦）
	//			bShift	: true:Shift を押した状態
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Drag(CMargeGraph& graph, int xFrom, int xTo, int y, bool bShift = false)
	{
		Mouse(graph, wxEVT_LEFT_DOWN, xFrom, y, bShift);
		Mouse(graph, wxEVT_MOTION, xTo, y, bShift);
		Mouse(graph, wxEVT_LEFT_UP, xTo, y, bShift);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Scroll
	// [機能]	横スクロールのイベントを送る
	// [引数]	graph	: マージのグラフ
	//			type	: スクロールの種類
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Scroll(CMargeGraph& graph, const wxEventType type)
	{
		wxScrollWinEvent	event(type, 0, wxHORIZONTAL);
		event.SetEventObject(&graph);
		graph.GetEventHandler()->ProcessEvent(event);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Setup
	// [機能]	右クリックから設定画面を開き、fn で操作して閉じる
	// [引数]	graph	: マージのグラフ
	//			fn		: 設定画面の操作。戻値がダイアログの結果
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Setup(CMargeGraph& graph, const std::function<int(wxDialog&)>& fn)
	{
		const auto	outer	= s_ui.modal;
		s_ui.modal = fn;
		Mouse(graph, wxEVT_RIGHT_UP, 10, 10);
		s_ui.modal = outer;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ShowAll
	// [機能]	設定画面の「全体」で、グラフを全域の表示にする
	// [引数]	graph	: マージのグラフ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void ShowAll(CMargeGraph& graph)
	{
		Setup(graph, [](wxDialog& dlg)
		{
			Click(dlg, CMargeGraphSetupDlg::ID_ALL);
			return wxID_OK;
		});
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MoveTo
	// [機能]	ボタンで読み取り線を nPos へ動かす
	// [引数]	dlg		: マージの画面
	//			i		: データの番号（0:現在、1:追加）
	//			nPos	: 移動先の位置
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void MoveTo(CMargeDlg& dlg, int i, int64_t nPos)
	{
		const int64_t	d	= nPos - dlg.GetGraph().GetLine(i);
		const int		n	= static_cast<int>(std::llabs(d));
		Click(dlg, (d > 0 ? CMargeDlg::ID_FW10 : CMargeDlg::ID_PV10) + i, n / 10);
		Click(dlg, (d > 0 ? CMargeDlg::ID_FW1 : CMargeDlg::ID_PV1) + i, n % 10);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Marge
	// [機能]	マージの画面を開いて fn で操作し、戻値で閉じる。画面が開かなければ試験の失敗
	// [引数]	frame	: メインフレーム
	//			fn		: 画面の操作。戻値がダイアログの結果
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Marge(CMainFrame& frame, const std::function<int(CMargeDlg&)>& fn)
	{
		bool	bOpened	= false;
		s_ui.modal = [&](wxDialog& dlg)
		{
			auto*	p	= dynamic_cast<CMargeDlg*>(&dlg);
			if (!p || bOpened)
			{
				return static_cast<int>(wxID_CANCEL);
			}
			bOpened = true;
			HsTestShow(*p);
			return fn(*p);
		};
		Menu(frame, ID_MARGE_FILE);
		HS_CHECK(bOpened);
		s_ui.modal = nullptr;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	LoadAdd
	// [機能]	「ファイル」ボタンで追加データを読み込む
	// [引数]	dlg		: マージの画面
	//			strPath	: 追加するファイル。空は取消
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void LoadAdd(CMargeDlg& dlg, const wxString& strPath)
	{
		s_ui.strFile = strPath;
		Click(dlg, CMargeDlg::ID_FILE);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Split
	// [機能]	旧版の結果との照合に使う補助。文字列をタブで分ける
	// [引数]	str	: 文字列
	// [戻値]	分けた欄
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::vector<std::string> Split(const std::string& str)
	{
		std::vector<std::string>	a;
		size_t						nStart	= 0;
		for (size_t n; (n = str.find('\t', nStart)) != std::string::npos; nStart = n + 1)
		{
			a.push_back(str.substr(nStart, n - nStart));
		}
		a.push_back(str.substr(nStart));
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
		std::ifstream							file(path, std::ios::binary);
		for (std::string str; std::getline(file, str); )
		{
			if (!str.empty() && str.back() == '\r')
			{
				str.pop_back();
			}
			rows.push_back(Split(str));
		}
		return rows;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SameAsDump
	// [機能]	データが、旧版のメモリの中身（ヘッダー634byte + 情報260byte×ch + 生データ）と同じかを調べる
	// [引数]	data	: 対象のデータ
	//			path	: 旧版の中身のファイル
	// [戻値]	true:大きさ、生データ、タグ名が同じ、false:違う
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool SameAsDump(const CHsDataMF& data, const fs::path& path)
	{
		std::ifstream		file(path, std::ios::binary);
		const std::string	dump(std::istreambuf_iterator<char>(file), {});
		const size_t		nHead	= sizeof(HSS_TMD_HEADER) + static_cast<size_t>(data.GetChannels()) * sizeof(HSS_TMD_DATAINFO);
		const size_t		nRaw	= static_cast<size_t>(data.GetRawSize());
		if (dump.size() != nHead + nRaw || std::memcmp(dump.data() + nHead, data.GetRawData(), nRaw) != 0)
		{
			return false;
		}
		for (int i = 0; i < data.GetChannels(); ++i)
		{
			HSS_TMD_DATAINFO	info;
			std::memcpy(&info, dump.data() + sizeof(HSS_TMD_HEADER) + static_cast<size_t>(i) * sizeof(info), sizeof(info));
			const std::string	tag(info.szTagName, strnlen(info.szTagName, sizeof(info.szTagName)));
			if (tag != data.GetChannel(i).GetTagName().GetData())		// 同梱のデータもタグは ASCII
			{
				return false;
			}
		}
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestGolden
	// [機能]	画面の操作でマージした結果を、旧版の結果と照合する
	// [引数]	frame	: メインフレーム
	// [戻値]	なし
	// [備考]	照合用のデータがなければ何もしない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestGolden(CMainFrame& frame)
	{
		if (!fs::exists(Golden() / "marge.tsv"))
		{
			std::printf("skip: no golden_save\n");
			return;
		}
		const auto	results	= Rows(Golden() / "marge.tsv");
		std::string	name;
		int			nCases = 0, nSkipped = 0;
		CMuFTDRDoc&	doc	= frame.GetDoc();
		// 手順の marge の行ごとに実行--------------------------------------------------------------
		for (const auto& c : Rows(Golden() / "script.tsv"))
		{
			if (c[0] == "case")
			{
				name = c[1];
				continue;
			}
			if (c[0] != "marge" || c.size() < 5)
			{
				continue;
			}
			const auto	Path	= [](const std::string& str)
			{
				return str.rfind("in/bundle/", 0) == 0 ? Sample() / FromU8(str.c_str() + 10) : Golden() / FromU8(str.c_str());
			};
			const int64_t	nPosOrg	= std::stoll(c[2]);
			const int64_t	nPosAdd	= std::stoll(c[4]);
			if (!fs::exists(Path(c[1])) || !fs::exists(Path(c[3])) || nPosOrg < 0 || nPosAdd < 0)		// 画面では負にできない
			{
				++nSkipped;
				continue;
			}
			// 旧版の結果（成功か）-----------------------------------------------------------------
			bool	bOld	= false;
			for (const auto& r : results)
			{
				if (r.size() > 2 && r[0] == name && r[1] == "marge")
				{
					bOld = r[2] == "1";
				}
			}
			const wxString	strOrg	= Copy(Path(c[1]));
			const wxString	strAdd	= Copy(Path(c[3]));
			HS_CHECK(frame.OpenFile(strOrg));
			const std::string	before	= Snapshot(doc.GetData());
			s_ui.Clear();
			bool	bReach	= true;
			// 読み取り線を指定の位置にして実行-----------------------------------------------------
			Marge(frame, [&](CMargeDlg& dlg)
			{
				LoadAdd(dlg, strAdd);
				ShowAll(dlg.GetGraph());
				// 読み取り線は表示の右端(遅れ補正後の点数)より右へは動かせない
				bReach = std::max(nPosOrg, nPosAdd) <= dlg.GetGraph().GetViewEnd();
				if (!bReach)
				{
					return static_cast<int>(wxID_CANCEL);
				}
				MoveTo(dlg, 0, nPosOrg);
				MoveTo(dlg, 1, nPosAdd);
				HS_CHECK(dlg.GetGraph().GetLine(0) == nPosOrg && dlg.GetGraph().GetLine(1) == nPosAdd);
				return static_cast<int>(wxID_OK);
			});
			if (!bReach)
			{
				++nSkipped;
				continue;
			}
			++nCases;
			// 成功の場合はデータを照合し、失敗の場合は変わらないことを確かめる---------------------
			if (bOld)
			{
				// 大きい結果は旧版の中身を持たないので、コアの出力(hs_edit_test が旧版と照合する)と比べる
				const fs::path	dump	= Golden() / FromU8((name + ".bin").c_str());
				bool			bSame	= false;
				if (fs::exists(dump))
				{
					bSame = SameAsDump(doc.GetData(), dump);
				}
				else
				{
					CHsDataMF	expect, add;
					bSame = Load(expect, strOrg) && Load(add, strAdd)
						&& CHsDataEdit::Marge(expect, add, nPosOrg, nPosAdd).eResult == EHsEditResult::Ok
						&& Snapshot(doc.GetData()) == Snapshot(expect);
				}
				if (!bSame)
				{
					std::printf("NG %s\n", name.c_str());
				}
				HS_CHECK(bSame);
				HS_CHECK(doc.IsModified() && frame.GetView() == VIEW_INFO);
				HS_CHECK(s_ui.astrMessage.size() == 1 && s_ui.astrMessage[0].Contains(J("チャンネルを追加しました")));
			}
			else
			{
				HS_CHECK(Snapshot(doc.GetData()) == before && !doc.IsModified());
				HS_CHECK(s_ui.astrMessage.size() == 1 && (s_ui.astrMessage[0].Contains(J("範囲外"))
					|| s_ui.astrMessage[0].Contains(J("追加するチャンネルがありません"))));
			}
		}
		std::printf("golden marge: %d cases, %d skipped\n", nCases, nSkipped);
		HS_CHECK(nCases >= 10);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestConvertAndTag
	// [機能]	周波数の違う追加データの変換と、同じ TAG のチャンネルの扱いを確かめる
	// [引数]	frame	: メインフレーム
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestConvertAndTag(CMainFrame& frame)
	{
		CMuFTDRDoc&		doc		= frame.GetDoc();
		const wxString	strOrg	= MakeTmd({ "T1", "T2" }, 400, 10.0f, Wave);
		const wxString	strAdd	= MakeTmd({ "T2", "U1", "U2" }, 100, 4.0f, [](int i, int c) { return Wave(i * 3, c + 1); });
		HS_CHECK(frame.OpenFile(strOrg));

		// 期待値をコアで作る-----------------------------------------------------------------------
		CHsDataMF	expect, add;
		HS_CHECK(Load(expect, strOrg) && Load(add, strAdd));
		const HsMargeResult	core	= CHsDataEdit::Marge(expect, add, 30, 12);
		HS_CHECK(core.eResult == EHsEditResult::Ok && core.bRateConverted && core.nAdded == 2 && core.nSameTag == 1);

		// 画面で読み込んで実行---------------------------------------------------------------------
		s_ui.Clear();
		Marge(frame, [&](CMargeDlg& dlg)
		{
			LoadAdd(dlg, strAdd);
			HS_CHECK(s_ui.strAskTitle == J("追加ファイルの選択"));
			HS_CHECK(s_ui.astrMessage.size() == 1 && s_ui.astrMessage[0].Contains(J("4 Hz から 10 Hz に変換しました"))
				&& s_ui.astrMessage[0].Contains(J("100 から 249")));
			// 欄は、旧版と同じく変換の前の値
			HS_CHECK(Label(dlg, CMargeDlg::ID_FREQ + 1) == "4" && Label(dlg, CMargeDlg::ID_STEPS + 1) == "100"
				&& Label(dlg, CMargeDlg::ID_CHANNELS + 1) == "3");
			HS_CHECK(dlg.GetAddData().GetAbsSteps() == 249);
			// 現在データの表示チャンネル(T1)は追加データにないので、未選択
			HS_CHECK(Find<wxChoice>(dlg, CMargeDlg::ID_CH + 1)->GetSelection() == wxNOT_FOUND);
			Choose(dlg, CMargeDlg::ID_CH, 1);
			Choose(dlg, CMargeDlg::ID_CH + 1, 0);
			ShowAll(dlg.GetGraph());
			MoveTo(dlg, 0, 30);
			MoveTo(dlg, 1, 12);
			HS_CHECK(Label(dlg, CMargeDlg::ID_TIME) == "3 sec.[30]" && Label(dlg, CMargeDlg::ID_TIME + 1) == "1.2 sec.[12]");
			HS_CHECK(Label(dlg, CMargeDlg::ID_VALUE) == "37");
			s_ui.astrMessage.clear();
			return static_cast<int>(wxID_OK);
		});
		HS_CHECK(Snapshot(doc.GetData()) == Snapshot(expect) && doc.IsModified());
		HS_CHECK(s_ui.astrMessage.size() == 1 && s_ui.astrMessage[0].Contains(J("2 チャンネルを追加"))
			&& s_ui.astrMessage[0].Contains(J("同じTAGがある 1 チャンネル")));
		HS_CHECK(frame.GetView() == VIEW_INFO);

		// 追加データを選び直すと、同じ TAG が選ばれる==============================================
		frame.GetDoc().Clear();		// 同じファイルは読み直さないので、閉じてから開く
		HS_CHECK(frame.OpenFile(strOrg));
		s_ui.Clear();
		Marge(frame, [&](CMargeDlg& dlg)
		{
			Choose(dlg, CMargeDlg::ID_CH, 1);
			LoadAdd(dlg, strAdd);
			HS_CHECK(Find<wxChoice>(dlg, CMargeDlg::ID_CH + 1)->GetSelection() == 0);
			HS_CHECK(dlg.GetGraph().GetSeries(1).nChannel == 0);
			return static_cast<int>(wxID_CANCEL);
		});
		HS_CHECK(!doc.IsModified());
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestFailures
	// [機能]	取消、読込の失敗、中止では、データが変わらないことを確かめる
	// [引数]	frame	: メインフレーム
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestFailures(CMainFrame& frame)
	{
		CMuFTDRDoc&		doc		= frame.GetDoc();
		const wxString	strOrg	= MakeTmd({ "T1", "T2" }, 300, 10.0f, Wave);
		const wxString	strAdd	= MakeTmd({ "U1" }, 300, 10.0f, Wave);
		const wxString	strBad	= ToWx(NewDir() / "bad.tmd");
		std::ofstream(ToPath(strBad), std::ios::binary) << "this is not a measurement file";
		HS_CHECK(frame.OpenFile(strOrg));
		frame.SwitchView(VIEW_GRAPH);
		const std::string	before		= Snapshot(doc.GetData());
		const auto			Unchanged	= [&]
		{
			return Snapshot(doc.GetData()) == before && !doc.IsModified() && frame.GetView() == VIEW_GRAPH
				&& ToWx(doc.GetPath()) == strOrg;
		};

		s_ui.Clear();		// 追加データなしの「実行」は取消と同じ
		Marge(frame, [](CMargeDlg&) { return static_cast<int>(wxID_OK); });
		HS_CHECK(Unchanged() && s_ui.astrMessage.empty());

		// 読込の取消、失敗、中止-------------------------------------------------------------------
		s_ui.Clear();
		Marge(frame, [&](CMargeDlg& dlg)
		{
			LoadAdd(dlg, wxString());		// ファイル選択の取消
			HS_CHECK(!dlg.HasAddData() && s_ui.astrMessage.empty());
			LoadAdd(dlg, strBad);
			HS_CHECK(!dlg.HasAddData() && s_ui.astrMessage.size() == 1 && Label(dlg, CMargeDlg::ID_NAME + 1).empty());
			s_ui.bCancelLoad = true;
			LoadAdd(dlg, strAdd);
			HS_CHECK(!dlg.HasAddData() && s_ui.astrMessage.size() == 2);
			s_ui.bCancelLoad = false;
			LoadAdd(dlg, strAdd);
			HS_CHECK(dlg.HasAddData() && s_ui.astrMessage.size() == 2);
			// 次の読込の失敗では、前の追加データを保つ
			LoadAdd(dlg, strBad);
			HS_CHECK(dlg.HasAddData() && Label(dlg, CMargeDlg::ID_NAME + 1) == strAdd);
			return static_cast<int>(wxID_CANCEL);
		});
		HS_CHECK(Unchanged());

		s_ui.Clear();		// マージの中止
		Marge(frame, [&](CMargeDlg& dlg)
		{
			LoadAdd(dlg, strAdd);
			s_ui.bCancelEdit = true;
			return static_cast<int>(wxID_OK);
		});
		HS_CHECK(Unchanged() && s_ui.astrMessage.empty());

		// 周波数の変換の中止では、追加データを持たない
		const wxString	strSlow	= MakeTmd({ "U1" }, 100, 4.0f, Wave);
		s_ui.Clear();
		Marge(frame, [&](CMargeDlg& dlg)
		{
			s_ui.bCancelEdit = true;
			LoadAdd(dlg, strSlow);
			HS_CHECK(!dlg.HasAddData() && s_ui.astrMessage.empty());
			return static_cast<int>(wxID_OK);
		});
		HS_CHECK(Unchanged());

		// メニューの項目があること
		// メニュー
		HS_CHECK(frame.GetMenuBar()->FindItem(ID_MARGE_FILE) != nullptr);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestOperations
	// [機能]	マージの画面の操作を確かめる。読み取り線、ドラッグ、拡大、スクロール、表示設定、チャンネルの選択
	// [引数]	frame	: メインフレーム
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestOperations(CMainFrame& frame)
	{
		// 500点、10Hz は 50秒。旧版の初期表示は先頭の 50% だけ
		const wxString	strOrg	= MakeTmd({ "T1", "T2" }, 500, 10.0f, Wave);
		const wxString	strAdd	= MakeTmd({ "T1", "U2" }, 300, 10.0f, Wave);
		HS_CHECK(frame.OpenFile(strOrg));
		s_ui.Clear();
		Marge(frame, [&](CMargeDlg& dlg)
		{
			// 初期表示-----------------------------------------------------------------------------
			CMargeGraph&	graph	= dlg.GetGraph();
			HS_CHECK(graph.GetViewStart() == 0 && graph.GetViewEnd() == 250);
			HS_CHECK(Label(dlg, CMargeDlg::ID_NAME) == strOrg && Label(dlg, CMargeDlg::ID_STEPS) == "500");
			HS_CHECK(Label(dlg, CMargeDlg::ID_TIME) == "0 sec.[0]" && Label(dlg, CMargeDlg::ID_VALUE) == "0");
			HS_CHECK(Label(dlg, CMargeDlg::ID_TIME + 1).empty());
			HS_CHECK(Find<wxChoice>(dlg, CMargeDlg::ID_CH)->GetString(0) == J("T1(T1) []"));

			// ボタンは 0～表示の右端
			Click(dlg, CMargeDlg::ID_PV10);
			HS_CHECK(graph.GetLine(0) == 0);
			Click(dlg, CMargeDlg::ID_FW10, 30);
			HS_CHECK(graph.GetLine(0) == 250);
			Click(dlg, CMargeDlg::ID_PV1);
			HS_CHECK(graph.GetLine(0) == 249 && Label(dlg, CMargeDlg::ID_TIME) == "24.9 sec.[249]");
			LoadAdd(dlg, strAdd);
			HS_CHECK(Label(dlg, CMargeDlg::ID_TIME + 1) == "0 sec.[0]" && graph.GetLine(0) == 249);
			HS_CHECK(graph.GetSeries(1).nChannel == 0 && graph.GetViewEnd() == 250);
			MoveTo(dlg, 0, 100);
			MoveTo(dlg, 1, 50);

			const int	y	= graph.GetPlotRect().height / 2;
			const int	nRenders	= graph.GetRenderCount();
			// 読み取り線のドラッグ。追加側(青)と現在側(赤)
			const int	x1	= graph.PosToX(50);
			Drag(graph, x1 + 3, x1 + 3 + 40, y);
			HS_CHECK(graph.GetLine(1) == graph.XToPos(x1 + 40) && graph.GetLine(1) > 50 && graph.GetLine(0) == 100);
			const int	x0	= graph.PosToX(100);
			Drag(graph, x0, x0 + 200, y);
			HS_CHECK(graph.GetLine(0) == graph.XToPos(x0 + 200) && graph.GetLine(0) > 100);
			HS_CHECK(Label(dlg, CMargeDlg::ID_TIME).EndsWith(wxString::Format("[%lld]",
				static_cast<long long>(graph.GetLine(0)))));
			Drag(graph, graph.PosToX(graph.GetLine(0)), -500, y);		// 左の端で止まる
			HS_CHECK(graph.GetLine(0) == 0);
			graph.MoveLine(0, 10);
			dlg.Move(-30000, -30000);
			dlg.ShowWithoutActivating();
			Pump();
			graph.Update();
			const int	nShown	= graph.GetRenderCount();
			for (int i = 0; i < 20; ++i)
			{
				graph.MoveLine(0, 1);
				graph.MoveLine(1, -1);
				graph.Update();
			}
			// 線を動かしても曲線は描き直さない
			HS_CHECK(graph.GetRenderCount() == nShown && nShown <= nRenders + 1);
			dlg.Hide();

			// 拡大。Shift とドラッグ、下の帯のドラッグ。狭すぎる範囲は無視する
			const int	w	= graph.GetPlotRect().width;
			Drag(graph, w / 5, w * 3 / 5, y, true);
			HS_CHECK(std::llabs(graph.GetViewStart() - 50) <= 1 && std::llabs(graph.GetViewEnd() - 150) <= 2);
			const int64_t	nStart	= graph.GetViewStart();
			const int64_t	nWidth	= graph.GetViewEnd() - nStart;
			Drag(graph, 10, 11, y, true);
			HS_CHECK(graph.GetViewStart() == nStart && graph.GetViewEnd() - nStart == nWidth);
			Drag(graph, 0, w / 2, graph.GetPlotRect().height + 5);
			HS_CHECK(graph.GetViewStart() == nStart && graph.GetViewEnd() - nStart < nWidth);

			// スクロール
			const int64_t	nRange	= graph.GetViewEnd() - graph.GetViewStart();
			Scroll(graph, wxEVT_SCROLLWIN_LINEDOWN);
			HS_CHECK(graph.GetViewStart() == nStart + 1 && graph.GetViewEnd() == nStart + 1 + nRange);
			Scroll(graph, wxEVT_SCROLLWIN_PAGEDOWN);
			HS_CHECK(graph.GetViewStart() == nStart + 1 + nRange / 4);
			Scroll(graph, wxEVT_SCROLLWIN_BOTTOM);
			HS_CHECK(graph.GetViewEnd() == 500 && graph.GetViewEnd() - graph.GetViewStart() == nRange);
			Scroll(graph, wxEVT_SCROLLWIN_TOP);
			Scroll(graph, wxEVT_SCROLLWIN_LINEUP);
			HS_CHECK(graph.GetViewStart() == 0 && graph.GetViewEnd() == nRange);

			// グラフ表示設定
			// グラフ表示設定の画面=================================================================
			Setup(graph, [&](wxDialog& setup)
			{
				auto*	pUnit	= Find<wxChoice>(setup, CMargeGraphSetupDlg::ID_X_UNIT);
				auto*	pFrom	= Find<CHsNumberText>(setup, CMargeGraphSetupDlg::ID_X_FROM);
				auto*	pTo		= Find<CHsNumberText>(setup, CMargeGraphSetupDlg::ID_X_TO);
				HS_CHECK(pUnit->GetCount() == 6 && pUnit->GetString(0) == "Data(%)" && pUnit->GetSelection() == 0);
				Choose(setup, CMargeGraphSetupDlg::ID_X_UNIT, 1);
				HS_CHECK(pFrom->GetNumber() == 0.0 && std::llabs(pTo->GetInt() - nRange) <= 1);
				Click(setup, CMargeGraphSetupDlg::ID_ALL);
				HS_CHECK(pTo->GetNumber() == 500.0);
				Choose(setup, CMargeGraphSetupDlg::ID_X_UNIT, 3);		// sec.
				HS_CHECK(pTo->GetNumber() == 50.0);
				Capture(static_cast<wxDialog&>(setup), "marge_setup");
				setup.Hide();
				pFrom->SetNumber(10);
				pTo->SetNumber(20);
				Find<CHsNumberText>(setup, CMargeGraphSetupDlg::ID_Y_FROM)->SetNumber(-100);
				Find<CHsNumberText>(setup, CMargeGraphSetupDlg::ID_Y_TO + 1)->SetNumber(2000);
				Find<CHsColorButton>(setup, CMargeGraphSetupDlg::ID_COLOR + 1)->SetColour(wxColour(1, 2, 3));
				return wxID_OK;
			});
			HS_CHECK(graph.GetViewStart() == 100 && graph.GetViewEnd() == 200 && graph.GetTimeMode() == HS_TMD_TIME_SEC);
			HS_CHECK(graph.GetSeries(0).dFrom == -100.0 && graph.GetSeries(0).dTo == 1000.0);
			HS_CHECK(graph.GetSeries(1).dTo == 2000.0 && graph.GetSeries(1).dwColor == 0x010203);
			// チャンネルを選び直すと、そのデータの Y 軸だけを戻す。横軸は保つ
			Choose(dlg, CMargeDlg::ID_CH, 1);
			HS_CHECK(graph.GetSeries(0).dFrom == 0.0 && graph.GetSeries(1).dTo == 2000.0);
			HS_CHECK(graph.GetViewStart() == 100 && graph.GetViewEnd() == 200);
			// 「選択」
			s_ui.modal = [](wxDialog& select)
			{
				auto*	pTag	= dynamic_cast<CSelectTagDlg*>(&select);
				HS_CHECK(pTag != nullptr);
				if (!pTag)
				{
					return static_cast<int>(wxID_CANCEL);
				}
				pTag->Maximize(false);
				pTag->Move(-30000, -30000);
				pTag->CallAfter([pTag]
				{
					wxGrid*	pGrid	= static_cast<wxGrid*>(pTag->FindWindow(CSelectTagDlg::ID_GRID));
					pGrid->SetGridCursor(1 % pGrid->GetNumberRows(), 1 / pGrid->GetNumberRows());
					wxCommandEvent	event(wxEVT_BUTTON, wxID_OK);
					pTag->GetEventHandler()->ProcessEvent(event);
				});
				return pTag->ShowModal();
			};
			Click(dlg, CMargeDlg::ID_SEL + 1);
			HS_CHECK(Find<wxChoice>(dlg, CMargeDlg::ID_CH + 1)->GetSelection() == 1 && graph.GetSeries(1).nChannel == 1);
			ShowAll(graph);
			MoveTo(dlg, 0, 120);
			MoveTo(dlg, 1, 60);
			Capture(dlg, "marge");
			return static_cast<int>(wxID_CANCEL);
		});

		// 追加データの方が長いときは、全域の番号はそちらで決まる（旧版のまま）=====================
		s_ui.Clear();
		Marge(frame, [&](CMargeDlg& dlg)
		{
			LoadAdd(dlg, MakeTmd({ "U1" }, 2000, 10.0f, Wave));
			CMargeGraph&	graph	= dlg.GetGraph();
			HS_CHECK(graph.GetViewEnd() == 1000);		// 50% が 2000 点のデータの番号になる
			// 拡大は、囲んだ範囲のとおりになる(旧版は、現在データとの点数の比だけずれる)-----------
			const auto	IsView	= [&graph](int64_t nStart, int64_t nEnd)
			{
				return std::llabs(graph.GetViewStart() - nStart) <= 4 && std::llabs(graph.GetViewEnd() - nEnd) <= 4;
			};
			const int	w	= graph.GetPlotRect().width;
			const int	y	= graph.GetPlotRect().height / 2;
			Drag(graph, w / 5, w * 3 / 5, y, true);
			HS_CHECK(IsView(200, 600));
			ShowAll(graph);
			HS_CHECK(IsView(0, 2000));
			Drag(graph, w / 2, w * 3 / 4, y, true);		// 現在データの終わりより後ろ
			HS_CHECK(IsView(1000, 1500));
			// 設定の画面を開いてOKしても、単位を変えても、範囲は変わらない---------------------------
			for (const int nUnit : { 0, 1, 3, 0 })		// Data(%)、Data(No.)、sec.
			{
				Setup(graph, [&](wxDialog& setup)
				{
					Choose(setup, CMargeGraphSetupDlg::ID_X_UNIT, nUnit);
					return wxID_OK;
				});
				HS_CHECK(IsView(1000, 1500));
				Setup(graph, [](wxDialog&) { return wxID_OK; });
				HS_CHECK(IsView(1000, 1500));
			}
			// 「全域」は、どの単位でも長い方の全体---------------------------------------------------
			for (const int nUnit : { 0, 1, 3 })
			{
				Setup(graph, [&](wxDialog& setup)
				{
					Choose(setup, CMargeGraphSetupDlg::ID_X_UNIT, nUnit);
					Click(setup, CMargeGraphSetupDlg::ID_ALL);
					return wxID_OK;
				});
				HS_CHECK(IsView(0, 2000));
			}
			return static_cast<int>(wxID_CANCEL);
		});
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	1画素に複数の点があっても、スパイクが描かれることの確認に使う、画像の画素の判定
	//-----------------------------------------------------------------------------------------------------------------
	struct SPixels
	{
		wxImage		image;	// グラフの画像

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	SPixels::Is
		// [機能]	画素が指定の色かを調べる
		// [引数]	x		: 位置（横）
		//			y		: 位置（縦）
		//			dwColor	: 色（0xRRGGBB）
		// [戻値]	true:同じ色、false:違う色、または画像の外
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		bool Is(int x, int y, uint32_t dwColor) const
		{
			return x >= 0 && y >= 0 && x < image.GetWidth() && y < image.GetHeight()
				&& image.GetRed(x, y) == ((dwColor >> 16) & 0xFF) && image.GetGreen(x, y) == ((dwColor >> 8) & 0xFF)
				&& image.GetBlue(x, y) == (dwColor & 0xFF);
		}
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CheckSpikes
	// [機能]	表示範囲にあるスパイクが、描かれているかを調べる
	// [引数]	graph		: マージのグラフ
	//			i			: データの番号（0:現在、1:追加）
	//			anPos		: スパイクの位置。偶数番は上（900）、奇数番は下（100）。追加データは 700 と 50
	//			nChecked	: 調べた数を足し込む
	// [戻値]	描かれていなかった数
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int CheckSpikes(CMargeGraph& graph, int i, const std::vector<int64_t>& anPos, int nChecked[])
	{
		SPixels	pixels;
		pixels.image = graph.GetBitmap().ConvertToImage();
		const wxRect	rc		= graph.GetPlotRect();
		int				nBad	= 0;
		// 表示範囲のスパイクごとに調べる-----------------------------------------------------------
		for (size_t k = 0; k < anPos.size(); ++k)
		{
			const int64_t	nPos	= anPos[k];
			if (nPos < graph.GetViewStart() || nPos >= graph.GetViewEnd())
			{
				continue;
			}
			++nChecked[0];
			const int		x		= graph.PosToX(nPos);
			const int		yBase	= graph.ValueToY(i, i == 0 ? 500.0 : 300.0);
			const double	dSpike	= k % 2 == 0 ? (i == 0 ? 900.0 : 700.0) : (i == 0 ? 100.0 : 50.0);
			const int		ySpike	= graph.ValueToY(i, dSpike);
			// 1画素に複数の点があるときは、縦線が基準からスパイクの値まで途切れない。
			// 全点を結ぶときは、頂点(スパイクの値)の画素がある
			const bool	bColumns	= graph.GetViewEnd() - graph.GetViewStart() >= 2 * static_cast<int64_t>(rc.width);
			// 縦線の途中は、後から描くもう一方のデータの線で上書きされることがある
			const auto	Drawn		= [&](int y)
			{
				return pixels.Is(x, y, graph.GetSeries(0).dwColor) || pixels.Is(x, y, graph.GetSeries(1).dwColor);
			};
			bool		bOk			= pixels.Is(x, ySpike, graph.GetSeries(i).dwColor);
			for (int y = std::min(yBase, ySpike); bColumns && y <= std::max(yBase, ySpike); ++y)
			{
				bOk = bOk && Drawn(y);
			}
			nBad += bOk ? 0 : 1;
		}
		return nBad;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestSpikes
	// [機能]	点の多いデータで、いろいろな表示の幅でもスパイクが描かれることを確かめる
	// [引数]	frame	: メインフレーム
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestSpikes(CMainFrame& frame)
	{
		constexpr int	STEPS	= 300000;
		// スパイクの位置---------------------------------------------------------------------------
		// 列の区切りの両側、先頭、末尾を含む。間隔は1画素より十分に広い
		std::vector<int64_t>	anOrg, anAdd;
		for (int64_t n = 0; n < STEPS; n += 4999)
		{
			anOrg.push_back(n);
		}
		anOrg.push_back(STEPS - 1);
		for (int64_t n = 2500; n < STEPS; n += 4999)
		{
			anAdd.push_back(n);
		}
		// 試験のデータを作る-----------------------------------------------------------------------
		const auto	Make	= [&](const std::vector<int64_t>& anPos, int nBase, int nUp, int nDown, const char* pszTag)
		{
			std::vector<uint16_t>	aValue(STEPS, static_cast<uint16_t>(nBase));
			for (size_t k = 0; k < anPos.size(); ++k)
			{
				aValue[static_cast<size_t>(anPos[k])] = static_cast<uint16_t>(k % 2 == 0 ? nUp : nDown);
			}
			return MakeTmd({ pszTag }, STEPS, 10.0f, [&](int i, int) { return aValue[static_cast<size_t>(i)]; });
		};
		const wxString	strOrg	= Make(anOrg, 500, 900, 100, "S1");
		const wxString	strAdd	= Make(anAdd, 300, 700, 50, "S2");
		HS_CHECK(frame.OpenFile(strOrg));
		s_ui.Clear();
		// 全域の表示-------------------------------------------------------------------------------
		Marge(frame, [&](CMargeDlg& dlg)
		{
			CMargeGraph&	graph	= dlg.GetGraph();
			LoadAdd(dlg, strAdd);
			Choose(dlg, CMargeDlg::ID_CH + 1, 0);
			ShowAll(graph);
			int	nChecked[1]	= {};
			const int	nBad0	= CheckSpikes(graph, 0, anOrg, nChecked);
			const int	nBad1	= CheckSpikes(graph, 1, anAdd, nChecked);
			HS_CHECK(nBad0 == 0 && nBad1 == 0);
			HS_CHECK(nChecked[0] == static_cast<int>(anOrg.size() + anAdd.size()));
			Capture(dlg, "marge_spikes");
			dlg.Hide();

			// 幅の違う表示（1画素に数十点、2点強、2点未満、1点未満）===============================
			const int	w	= graph.GetPlotRect().width;
			for (const int64_t nWidth : { int64_t(60000), int64_t(w) * 2 + 7, int64_t(w) * 2 - 7, int64_t(w) + 3, int64_t(w) / 3 })
			{
				for (const int64_t nFrom : { int64_t(0), int64_t(4999 * 7 - 11), int64_t(STEPS) - nWidth })
				{
					graph.SetAxis(HS_TIME_MODE_DATANUM, static_cast<double>(nFrom), static_cast<double>(nFrom + nWidth));
					int			n[1]	= {};
					const int	nBad	= CheckSpikes(graph, 0, anOrg, n) + CheckSpikes(graph, 1, anAdd, n);
					if (nBad != 0)
					{
						std::printf("NG spikes width %lld from %lld: %d of %d\n", static_cast<long long>(nWidth),
							static_cast<long long>(nFrom), nBad, n[0]);
					}
					HS_CHECK(nBad == 0);
				}
			}
			return static_cast<int>(wxID_CANCEL);
		});
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestLarge
	// [機能]	同梱の一番大きいデータで、描画時間を測る
	// [引数]	frame	: メインフレーム
	// [戻値]	なし
	// [備考]	サンプルがなければ何もしない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestLarge(CMainFrame& frame)
	{
		const fs::path	src	= Sample() / "DATA" / "4WD_NC.tmd";
		// サンプルの確認---------------------------------------------------------------------------
		if (!fs::exists(src))
		{
			std::printf("skip: no sample\n");
			return;
		}
		// 同じデータの複写を開き、追加する---------------------------------------------------------
		const wxString	strOrg	= Copy(src);
		const wxString	strAdd	= Copy(src);
		HS_CHECK(frame.OpenFile(strOrg));
		s_ui.Clear();
		Marge(frame, [&](CMargeDlg& dlg)
		{
			CMargeGraph&	graph	= dlg.GetGraph();
			wxStopWatch		watch;
			LoadAdd(dlg, strAdd);
			const long		nLoad	= watch.Time();
			ShowAll(graph);
			// 描画を5回測る------------------------------------------------------------------------
			graph.GetBitmap();
			double	dMax	= 0.0;
			for (int i = 0; i < 5; ++i)
			{
				graph.SetSeries(0, graph.GetSeries(0));
				watch.Start();
				graph.GetBitmap();
				dMax = std::max(dMax, watch.TimeInMicro().ToDouble() / 1000.0);
			}
			std::printf("marge 4WD_NC: %lld steps, load %ld ms, draw max %.1f ms (%d px)\n",
				static_cast<long long>(dlg.GetAddData().GetSteps()), nLoad, dMax, graph.GetPlotRect().width);
			HS_CHECK(dMax < 1000.0);
			Capture(dlg, "marge_large");
			return static_cast<int>(wxID_CANCEL);
		});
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
		s_dir = fs::temp_directory_path() / HsTestTempName(u8"hs_ui_marge_");
		fs::remove_all(s_dir);
		fs::create_directories(s_dir);
		{
			CMainFrame*	pFrame	= new CMainFrame(ToWx(s_dir / "test.ini"));
			std::printf("-- operations\n");		TestOperations(*pFrame);
			std::printf("-- failures\n");		TestFailures(*pFrame);
			std::printf("-- convert\n");		TestConvertAndTag(*pFrame);
			if (!g_strHsTestPng.empty())
			{
				Capture(*pFrame, "marge_result");
				pFrame->Hide();
			}
			std::printf("-- golden\n");			TestGolden(*pFrame);
			std::printf("-- spikes\n");			TestSpikes(*pFrame);
			std::printf("-- large\n");			TestLarge(*pFrame);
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
