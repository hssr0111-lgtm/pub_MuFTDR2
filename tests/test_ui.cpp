//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	test_ui.cpp
//	目的		:	画面の試験。実際のウィンドウを作り、イベントを送って確かめる。
//					利用者の環境(マウス、クリップボード、設定ファイル)は変えない。
//					hs_ui --png <出力フォルダー> で画面の画像を保存する(画面の外にウィンドウを出す)
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <filesystem>
#include <initializer_list>
#include <string>
#include <vector>

#include <wx/init.h>
#include <wx/process.h>
#include <wx/stdpaths.h>
#include <wx/checkbox.h>
#include <wx/choice.h>
#include <wx/dataobj.h>
#include <wx/listbox.h>
#include <wx/app.h>
#include <wx/bitmap.h>
#include <wx/dcmemory.h>
#include <wx/dnd.h>
#include <wx/file.h>
#include <wx/filename.h>
#include <wx/grid.h>
#include <wx/image.h>
#include <wx/listbox.h>
#include <wx/menu.h>
#include <wx/msgdlg.h>
#include <wx/statusbr.h>
#include <wx/stopwatch.h>
#include <wx/timer.h>
#include <wx/toolbar.h>
#ifdef _WIN32
#include <wx/msw/wrapwin.h>
#endif

#include "core/HsChartScale.h"
#include "lib/HsMisc/BalloonTip.h"
#include "Dialogs.h"
#include "HsTest.h"
#include "HsTestTmd.h"
#include "HsTestUi.h"
#include "platform/HsPlatformApp.h"
#include "MainFrame.h"
#include "Progress.h"
#include "SelectTagDlg.h"
#include "SingleInstance.h"
#include "UiHost.h"

namespace fs = std::filesystem;

namespace
{
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	画面の試験用の CUiHost。メッセージ、確認、クリップボード、マウス、進捗、ダイアログ、
	//			右クリックメニューを差し替え、呼ばれた内容を記録する
	// [備考]	クリップボードとマウスの位置は、実際には変えない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CTestUi : public CUiHost
	{
	public:
		void Message(wxWindow*, const wxString& str, long) override		{ astrMessage.Add(str);	}
		bool Confirm(wxWindow*, const wxString& str) override			{ astrConfirm.Add(str); return bAnswer;	}
		bool SetClipboard(const wxString& str) override					{ strClip = str; ++nClip; return true;	}
		void WarpPointer(wxWindow&, const wxPoint& pt) override			{ ptWarp = pt; ++nWarp;	}
		bool OpenDocument(const wxString& strPath) override				{ strOpen = strPath; return true;	}
		bool IsAltDown() override										{ return bAlt;	}
		bool IsShiftDown() override										{ return bShift;	}
		bool GetMousePos(wxWindow&, wxPoint& pt) override				{ pt = ptMouse; return true;	}
		bool OnCopyProgress(int64_t, int64_t) override					{ ++nProgress; return !bCancel;	}
		bool OnLoadProgress(int64_t, int64_t) override					{ return !bCancelLoad;			}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CTestUi::ShowModal
		// [機能]	ダイアログを表示せず、題名と、直下の最初のリストの項目数を記録する
		// [引数]	dlg	: 表示しようとしたダイアログ
		// [戻値]	常に wxID_CANCEL
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		int ShowModal(wxDialog& dlg) override
		{
			strDialog	= dlg.GetTitle();
			const wxListBox*	pList	= nullptr;
			for (wxWindow* pChild : dlg.GetChildren())
			{
				if (!pList)
				{
					pList = wxDynamicCast(pChild, wxListBox);
				}
			}
			nListItems	= pList ? static_cast<int>(pList->GetCount()) : 0;
			return wxID_CANCEL;
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CTestUi::ShowPopup
		// [機能]	右クリックメニューを表示せず、回数、表示位置、項目の文字を記録する
		// [引数]	menu	: 表示しようとしたメニュー
		// [戻値]	なし
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void ShowPopup(wxWindow&, wxMenu& menu) override
		{
			++nPopup;
			ptPopup = GetPopupPosition();
			astrPopup.clear();
			for (const wxMenuItem* pItem : menu.GetMenuItems())
			{
				astrPopup.Add(pItem->GetItemLabelText());
			}
		}

		wxArrayString	astrMessage, astrConfirm, astrPopup;												// 出たメッセージ、確認の文、右クリックメニューの項目
		wxString		strOpen;																			// 開いた文書のパス
		wxString		strClip, strDialog;																	// コピーした文字、ダイアログの題名
		int				nListItems = 0;																		// ダイアログのリストの項目数
		wxPoint			ptWarp, ptPopup, ptMouse;															// 移したマウス位置、メニューの位置、試験が指定するマウス位置
		int				nClip = 0, nWarp = 0, nProgress = 0, nPopup = 0;									// コピー、マウス移動、コピーの進捗、メニューの回数
		bool			bAnswer = true, bAlt = false, bShift = false, bCancel = false, bCancelLoad = false;	// 確認の返答、Alt と Shift の状態、コピーと読込の中止
	};

	CTestUi		s_ui;
	fs::path	s_dir;			// 一時フォルダー

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MakeTmd
	// [機能]	試験用のデータ(16ビット符号なし)を一時フォルダーに作る
	// [引数]	pszName		: 一時フォルダーの下に作るフォルダーの名前
	//			nChannels	: チャンネル数。3以上
	//			nSteps		: ステップ数
	// [戻値]	作ったデータ(t.tmd)のパス
	// [備考]	値は、ch0 が i%1000、ch1 が 500、ch2 以降が (i+ch)%100(i はステップ)。
	//			タグは A～Z、27番目からは番号を付ける
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString MakeTmd(const char* pszName, int nChannels, int nSteps)
	{
		std::vector<HSS_TMD_DATAINFO>	info;
		std::vector<std::string>		astrTag;
		// タグ名と、チャンネルの情報---------------------------------------------------------------
		for (int i = 0; i < nChannels; ++i)
		{
			astrTag.push_back(std::string(1, static_cast<char>('A' + i % 26)) + (i >= 26 ? std::to_string(i / 26) : ""));
		}
		for (int i = 0; i < nChannels; ++i)
		{
			info.push_back(HsTestInfo(astrTag[static_cast<size_t>(i)].c_str(), 0.0f, 1.0f));
			info.back().fMax	= 65535.0f;
			info.back().fFull	= 65535.0f;
		}
		// 全ステップの値---------------------------------------------------------------------------
		std::vector<uint16_t>	data;
		data.reserve(static_cast<size_t>(nChannels) * static_cast<size_t>(nSteps));
		for (int i = 0; i < nSteps; ++i)
		{
			for (int c = 0; c < nChannels; ++c)
			{
				data.push_back(static_cast<uint16_t>(c == 0 ? i % 1000 : c == 1 ? 500 : (i + c) % 100));
			}
		}
		// ファイルの書き出し-----------------------------------------------------------------------
		const fs::path	dir	= s_dir / pszName;
		fs::create_directories(dir);
		CHsDataMF	mf;
		HS_CHECK(HsTestLoadU16(mf, dir, info, data));
		return ToWx(dir / "t.tmd");
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Mouse
	// [機能]	ウィンドウへマウスのイベントを直接送る
	// [引数]	win		: 送り先
	//			type	: イベントの種類
	//			x, y	: 位置(ウィンドウ座標)
	//			bShift	: Shift を押した状態
	//			bCtrl	: Ctrl を押した状態
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Mouse(wxWindow& win, wxEventType type, int x, int y, bool bShift = false, bool bCtrl = false)
	{
		wxMouseEvent	event(type);
		event.SetEventObject(&win);
		event.SetPosition(wxPoint(x, y));
		event.SetShiftDown(bShift);
		event.SetControlDown(bCtrl);
		win.GetEventHandler()->ProcessEvent(event);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Wheel
	// [機能]	縦ホイールのイベントを送る
	// [引数]	win			: 送り先
	//			nRotation	: 回転量。1回分は 120
	//			bCtrl		: Ctrl を押した状態
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Wheel(wxWindow& win, int nRotation, bool bCtrl = false)
	{
		wxMouseEvent	event(wxEVT_MOUSEWHEEL);
		event.SetEventObject(&win);
		event.m_wheelRotation	= nRotation;
		event.m_wheelDelta		= 120;
		event.m_wheelAxis		= wxMOUSE_WHEEL_VERTICAL;
		event.SetControlDown(bCtrl);
		win.GetEventHandler()->ProcessEvent(event);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Key
	// [機能]	キーを押すイベントを送る
	// [引数]	win		: 送り先
	//			nKey	: キーコード
	//			bShift	: Shift を押した状態
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Key(wxWindow& win, int nKey, bool bShift = false)
	{
		wxKeyEvent	event(wxEVT_KEY_DOWN);
		event.SetEventObject(&win);
		event.m_keyCode = nKey;
		event.SetShiftDown(bShift);
		win.GetEventHandler()->ProcessEvent(event);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Scroll
	// [機能]	横スクロールバーのイベントを送る
	// [引数]	win		: 送り先
	//			type	: イベントの種類
	//			nPos	: つまみの位置
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Scroll(wxWindow& win, wxEventType type, int nPos = 0)
	{
		wxScrollWinEvent	event(type, nPos, wxHORIZONTAL);
		event.SetEventObject(&win);
		win.GetEventHandler()->ProcessEvent(event);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ShowOffscreen
	// [機能]	ウィンドウを画面の外に、アクティブにせず表示する
	// [引数]	win	: 対象のウィンドウ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void ShowOffscreen(wxTopLevelWindow& win)
	{
		win.Move(-30000, -30000);
		win.ShowWithoutActivating();
		win.Move(-30000, -30000);
		Pump();
		win.Update();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CaptureOffscreen
	// [機能]	ウィンドウの画像を PNG で保存する
	// [引数]	win		: 対象のウィンドウ
	//			pszName	: 拡張子を除くファイル名
	// [戻値]	なし
	// [備考]	--png の指定がなければ何もしない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void CaptureOffscreen(wxTopLevelWindow& win, const char* pszName)
	{
		if (g_strHsTestPng.empty())
		{
			return;
		}
		// 画面の外に表示して描かせる---------------------------------------------------------------
		ShowOffscreen(win);
		win.Refresh();
		Pump();
		// 画像の取得と保存-------------------------------------------------------------------------
		const wxSize	size	= win.GetSize();
		wxBitmap		bitmap(size.x, size.y, 24);
		{
			wxMemoryDC	dc(bitmap);
			HsTestSnap(win, dc);
		}
		bitmap.SaveFile(g_strHsTestPng + "/" + pszName + ".png", wxBITMAP_TYPE_PNG);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	LinePoint
	// [機能]	読み取り線の位置を、グラフの画面のウィンドウ座標にする
	// [引数]	graph	: グラフの画面
	//			nPos	: データの位置(データNo.)
	//			y		: 縦の座標
	// [戻値]	ウィンドウ座標
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxPoint LinePoint(CGraphView& graph, int64_t nPos, int y)
	{
		graph.EnsureBitmap();
		return wxPoint(graph.LineX(nPos), y);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SetSeries
	// [機能]	系列 1～3 にチャンネル 0～2 を 0～1000 の範囲で表示し、軸のホールドを外す
	// [引数]	frame	: メインウィンドウ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void SetSeries(CMainFrame& frame)
	{
		CHsLineChartCfgArray	cfg	= frame.GetDoc().GetCfg();
		for (int i = 1; i <= 3; ++i)
		{
			cfg[i].m_bDisp		= true;
			cfg[i].m_nChannel	= i - 1;
			cfg[i].m_dFrom		= 0.0;
			cfg[i].m_dTo		= 1000.0;
		}
		frame.GetDoc().ApplyCfg(cfg);
		frame.GetDoc().SetLockScale(false);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Lines
	// [機能]	読み取り線の位置を配列にして取り出す
	// [引数]	frame	: メインウィンドウ
	// [戻値]	読み取り線の位置(データNo.)
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::vector<int64_t> Lines(CMainFrame& frame)
	{
		std::vector<int64_t>	v;
		for (int64_t i = 0; i < frame.GetDoc().GetLines().GetSize(); ++i)
		{
			v.push_back(frame.GetDoc().GetLines().GetAt(i));
		}
		return v;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Fire
	// [機能]	ダイアログのコントロールへコマンドのイベントを送る
	// [引数]	dlg		: ダイアログ
	//			type	: イベントの種類
	//			nId		: コントロールの ID
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Fire(wxDialog& dlg, wxEventType type, int nId)
	{
		wxCommandEvent	event(type, nId);
		wxWindow*		pWnd	= dlg.FindWindow(nId);
		event.SetEventObject(pWnd);
		pWnd->GetEventHandler()->ProcessEvent(event);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Select
	// [機能]	表示チャンネルの画面のリストの選択を指定の項目にして、選択のイベントを送る
	// [引数]	dlg		: ダイアログ
	//			nId		: リストの ID。ID_SRC 以外は右側のリスト
	//			anSel	: 選ぶ項目の番号(0から)
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Select(CDispChDlg& dlg, int nId, std::initializer_list<int> anSel)
	{
		wxListBox&	list	= nId == CDispChDlg::ID_SRC ? dlg.GetSrc() : dlg.GetDst();
		for (int i = 0; i < static_cast<int>(list.GetCount()); ++i)
		{
			list.Deselect(i);
		}
		for (const int i : anSel)
		{
			list.SetSelection(i);
		}
		Fire(dlg, wxEVT_LISTBOX, nId);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Push
	// [機能]	表示チャンネルの画面のボタンを押す
	// [引数]	dlg	: ダイアログ
	//			nId	: ボタンの ID
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Push(CDispChDlg& dlg, int nId)
	{
		Fire(dlg, wxEVT_BUTTON, nId);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	On
	// [機能]	コントロールが使える状態かを調べる
	// [引数]	dlg	: ダイアログ
	//			nId	: コントロールの ID
	// [戻値]	true:使える、false:使えない
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool On(CDispChDlg& dlg, int nId)
	{
		return dlg.FindWindow(nId)->IsEnabled();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Tags
	// [機能]	選んだタグを、区切りなしでつなげる
	// [引数]	dlg	: ダイアログ
	// [戻値]	つなげた文字列
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString Tags(const CDispChDlg& dlg)
	{
		wxString	str;
		for (int i = 0; i < dlg.GetTags().GetSize(); ++i)
		{
			str += ToWx(dlg.GetTags().GetAt(i));
		}
		return str;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Items
	// [機能]	リストの項目を、「|」で区切ってつなげる
	// [引数]	list	: リスト
	// [戻値]	つなげた文字列
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString Items(wxListBox& list)
	{
		wxString	str;
		for (unsigned i = 0; i < list.GetCount(); ++i)
		{
			str += list.GetString(i) + "|";
		}
		return str;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Sel
	// [機能]	リストで選択中の番号を取り出す
	// [引数]	list	: リスト
	// [戻値]	項目の番号(0から)
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::vector<int> Sel(wxListBox& list)
	{
		wxArrayInt	an;
		list.GetSelections(an);
		return std::vector<int>(an.begin(), an.end());
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	WriteFile
	// [機能]	文字列をそのままファイルに書く
	// [引数]	strPath	: ファイルのパス
	//			psz		: 書く内容
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void WriteFile(const wxString& strPath, const char* psz)
	{
		std::FILE*	fp	= nullptr;
		if (_wfopen_s(&fp, strPath.wc_str(), L"wb") == 0 && fp)
		{
			std::fputs(psz, fp);
			std::fclose(fp);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ReadFile
	// [機能]	ファイルの内容を全部読む
	// [引数]	strPath	: ファイルのパス
	// [戻値]	読んだバイト列。開けないときは空
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string ReadFile(const wxString& strPath)
	{
		std::string	str;
		std::FILE*	fp	= nullptr;
		if (_wfopen_s(&fp, strPath.wc_str(), L"rb") == 0 && fp)
		{
			for (int c = std::fgetc(fp); c != EOF; c = std::fgetc(fp))
			{
				str += static_cast<char>(c);
			}
			std::fclose(fp);
		}
		return str;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestDispCh
	// [機能]	数値表示データ設定(表示チャンネル)の画面の試験。選択、解除、並べ替え、ボタンの可否、
	//			保存と読込を確かめる
	// [引数]	frame	: メインウィンドウ
	// [戻値]	なし
	// [備考]	データのチャンネルは A, B, C
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestDispCh(CMainFrame& frame)
	{
		using D = CDispChDlg;
		const CHsDataMF&	data	= frame.GetDoc().GetData();
		const wxString		strDvc	= ToWx(s_dir / "a.dvc");
		CDispChDlg			dlg(&frame, data, CHsStringArray(), frame.GetSettings());
		// 開いた直後-------------------------------------------------------------------------------
		HS_CHECK(dlg.GetSrc().GetCount() == 3 && dlg.GetSrc().GetString(0) == "1:A (A)" && dlg.GetDst().GetCount() == 0);
		HS_CHECK(!On(dlg, D::ID_SEL) && !On(dlg, D::ID_RESEL) && !On(dlg, D::ID_UP) && !On(dlg, D::ID_DOWN));

		// 左のリストから選ぶ-----------------------------------------------------------------------
		Select(dlg, D::ID_SRC, { 2, 0 });
		HS_CHECK(On(dlg, D::ID_SEL));
		Push(dlg, D::ID_SEL);
		HS_CHECK(Tags(dlg) == "AC" && Items(dlg.GetDst()) == "1:A (A)|3:C (C)|" && Sel(dlg.GetSrc()).empty());
		HS_CHECK(Sel(dlg.GetDst()) == std::vector<int>({ 0, 1 }));
		HS_CHECK(!On(dlg, D::ID_SEL) && On(dlg, D::ID_RESEL) && !On(dlg, D::ID_UP) && !On(dlg, D::ID_DOWN));

		// 上下の移動-------------------------------------------------------------------------------
		Select(dlg, D::ID_DST, { 1 });
		HS_CHECK(On(dlg, D::ID_UP) && !On(dlg, D::ID_DOWN));
		Push(dlg, D::ID_UP);
		HS_CHECK(Tags(dlg) == "CA" && Sel(dlg.GetDst()) == std::vector<int>({ 0 }));
		HS_CHECK(!On(dlg, D::ID_UP) && On(dlg, D::ID_DOWN));

		// 選んでいる項目の後に、同じチャンネルを重ねて入れる
		Select(dlg, D::ID_SRC, { 0 });
		Push(dlg, D::ID_SEL);
		HS_CHECK(Tags(dlg) == "CAA" && Sel(dlg.GetDst()) == std::vector<int>({ 1 }) && dlg.GetDst().GetString(1) == "1:A (A)");
		Select(dlg, D::ID_DST, { 0 });
		Push(dlg, D::ID_DOWN);
		HS_CHECK(Tags(dlg) == "ACA" && Sel(dlg.GetDst()) == std::vector<int>({ 1 }));
		CaptureOffscreen(dlg, "dlg_dispch");

		// 解除-------------------------------------------------------------------------------------
		Push(dlg, D::ID_RESEL);
		HS_CHECK(Tags(dlg) == "AA" && Sel(dlg.GetSrc()) == std::vector<int>({ 2 }) && Sel(dlg.GetDst()).empty());
		HS_CHECK(On(dlg, D::ID_SEL) && !On(dlg, D::ID_RESEL) && !On(dlg, D::ID_UP) && !On(dlg, D::ID_DOWN));

		// 保存と読込。読み込んだ後の番号は並びの順-------------------------------------------------
		HS_CHECK(dlg.SaveFile(strDvc));
		Select(dlg, D::ID_DST, { 0 });
		Push(dlg, D::ID_RESEL);
		HS_CHECK(dlg.LoadFile(strDvc) && Items(dlg.GetDst()) == "1:A (A)|2:A (A)|");

		// データにないタグも残る-------------------------------------------------------------------
		WriteFile(strDvc, "[MuFTDR]\r\nDisp Value Config=ver1\r\n[TAG]\r\nData0=Z\r\nData1=C\r\nData2=C\r\n");
		HS_CHECK(dlg.LoadFile(strDvc) && Tags(dlg) == "ZCC" && Items(dlg.GetDst()) == "1:|2:C (C)|3:C (C)|");
		Select(dlg, D::ID_SRC, {});
		Select(dlg, D::ID_DST, { 0 });
		Push(dlg, D::ID_RESEL);
		HS_CHECK(Tags(dlg) == "CC" && Sel(dlg.GetSrc()).empty());

		// 版のないファイルは、画面からは読まない---------------------------------------------------
		const wxString	strOld	= ToWx(s_dir / "old.dvc");
		WriteFile(strOld, "[TAG]\r\nData0=B\r\n");
		HS_CHECK(!dlg.LoadFile(strOld) && Tags(dlg) == "CC");
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestViews
	// [機能]	データを開く前後の、画面の切替えとコマンドの可否、キーの割当を確かめる
	// [引数]	frame	: メインウィンドウ
	//			strFile	: 開くデータ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestViews(CMainFrame& frame, const wxString& strFile)
	{
		// データのないとき-------------------------------------------------------------------------
		// 無効な画面のコマンドは、直接送られても実行しない
		Menu(frame, ID_LINE_ADD);
		HS_CHECK(frame.GetDoc().GetLines().GetSize() == 0);
		HS_CHECK(frame.GetView() == VIEW_INFO);
		// キーの割当
		for (const int nId : { static_cast<int>(wxID_OPEN), static_cast<int>(ID_FILE_REOPEN), static_cast<int>(wxID_COPY),
			static_cast<int>(ID_LINE_ADD), static_cast<int>(ID_LINE_PREV), static_cast<int>(ID_LINE_NEXT),
			static_cast<int>(ID_LINE_DELETE), static_cast<int>(ID_CLIP_RANGE), static_cast<int>(ID_VIEW_INFO),
			static_cast<int>(ID_VIEW_RESULT), static_cast<int>(ID_VIEW_GRAPH), static_cast<int>(ID_VIEW_SETUP) })
		{
			const wxMenuItem*		pItem	= frame.GetMenuBar()->FindItem(nId);
			wxAcceleratorEntry*		pAccel	= pItem ? pItem->GetAccel() : nullptr;
			HS_CHECK(pAccel != nullptr);
			delete pAccel;
		}
		HS_CHECK(!Enabled(frame, ID_VIEW_GRAPH) && !Enabled(frame, ID_VIEW_RESULT) && !Enabled(frame, ID_LINE_ADD));
		frame.SwitchView(VIEW_GRAPH);
		HS_CHECK(frame.GetView() == VIEW_INFO);

		// 開いた後の画面の切替え-------------------------------------------------------------------
		frame.OpenFile(strFile);
		HS_CHECK(frame.GetDoc().HasData() && frame.GetView() == VIEW_INFO && s_ui.astrMessage.empty());
		HS_CHECK(Enabled(frame, ID_VIEW_GRAPH) && !Enabled(frame, ID_LINE_ADD) && !Enabled(frame, ID_CLIP_RANGE));
		Menu(frame, ID_VIEW_RESULT);
		HS_CHECK(frame.GetView() == VIEW_RESULT && Enabled(frame, ID_VIEW_HORIZONTAL) && !Enabled(frame, ID_VIEW_ALL));
		Menu(frame, ID_VIEW_GRAPH);
		HS_CHECK(frame.GetView() == VIEW_GRAPH && Enabled(frame, ID_LINE_ADD) && !Enabled(frame, ID_LINE_DELETE));
		HS_CHECK(Enabled(frame, ID_VIEW_HORIZONTAL));		// 旧版と同じく、グラフでも選べる
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestGraphOperations
	// [機能]	グラフの拡大、ホイール、キー、スクロールバー、軸のホールド、右クリックメニューで、
	//			表示範囲などが期待どおりになることを確かめる
	// [引数]	frame	: メインウィンドウ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestGraphOperations(CMainFrame& frame)
	{
		CGraphView&	graph	= frame.GetGraph();
		CMuFTDRDoc&	doc		= frame.GetDoc();
		SetSeries(frame);
		const SGraphLayout	layout	= graph.GetLayout();
		HS_CHECK(layout.map.nWidth > 300 && doc.GetStart() == 0 && doc.GetEnd() == 9999);

		// ドラッグでの拡大。Shift と、下部の帯=====================================================
		const int	y	= layout.rcPlot.height / 2;
		Mouse(graph, wxEVT_LEFT_DOWN, 100, y, true);
		Mouse(graph, wxEVT_MOTION, 300, y, true);
		Mouse(graph, wxEVT_LEFT_UP, 300, y, true);
		const int64_t	nFrom	= layout.map.ToPos(100);
		const int64_t	nTo		= layout.map.ToPos(300);
		HS_CHECK(doc.GetStart() == nFrom && doc.GetEnd() == nTo);
		const int	yBand	= layout.rcComment.y + 2;
		Mouse(graph, wxEVT_LEFT_DOWN, 100, yBand);
		Mouse(graph, wxEVT_LEFT_UP, 100 + layout.map.nWidth / 2, yBand);
		HS_CHECK(doc.GetEnd() - doc.GetStart() < nTo - nFrom);
		Menu(frame, ID_VIEW_PREVIOUS);
		HS_CHECK(doc.GetStart() == nFrom && doc.GetEnd() == nTo);
		// ESC で取消-------------------------------------------------------------------------------
		Mouse(graph, wxEVT_LEFT_DOWN, 100, y, true);
		Key(graph, WXK_ESCAPE);
		Mouse(graph, wxEVT_LEFT_UP, 300, y, true);
		HS_CHECK(doc.GetStart() == nFrom && doc.GetEnd() == nTo);
		Menu(frame, ID_VIEW_ALL);
		HS_CHECK(doc.GetStart() == 0 && doc.GetEnd() == 9999);

		// ホイール。範囲 1000 = 全体の 1/10========================================================
		doc.SetRange(2000, 3000);
		Wheel(graph, -120);
		HS_CHECK(doc.GetStart() == 2100 && doc.GetEnd() == 3100);
		Wheel(graph, 240);
		HS_CHECK(doc.GetStart() == 1900);
		// 1回に満たない回転は端数をためる
		Wheel(graph, -60);
		Wheel(graph, -60);
		HS_CHECK(doc.GetStart() == 2000);
		doc.SetRange(2000, 2010);				// 1回で1サンプル
		Wheel(graph, -40);
		Wheel(graph, -40);
		HS_CHECK(doc.GetStart() == 2000);
		Wheel(graph, -40);
		HS_CHECK(doc.GetStart() == 2001);
		// 向きが変わったら端数は捨てる
		// 向きが変わったときと、Ctrl の有無が変わったときは端数を捨てる----------------------------
		Wheel(graph, -80);
		Wheel(graph, 40);
		Wheel(graph, 40);
		HS_CHECK(doc.GetStart() == 2001);
		Wheel(graph, 40);
		HS_CHECK(doc.GetStart() == 2000);
		// Ctrl の有無が変わったときも捨てる
		Wheel(graph, -80);
		Wheel(graph, -6, true);
		HS_CHECK(doc.GetStart() == 2000);
		Wheel(graph, -60);
		HS_CHECK(doc.GetStart() == 2000);
		// データを開き直したときも捨てる
		// データを開き直したとき-------------------------------------------------------------------
		Wheel(graph, -20);
		Menu(frame, ID_FILE_REOPEN);
		frame.SwitchView(VIEW_GRAPH);		// 開き直すと情報の画面になる
		SetSeries(frame);
		graph.EnsureBitmap();
		doc.SetRange(2000, 2010);
		Wheel(graph, -40);
		HS_CHECK(doc.GetStart() == 2000);
		// 範囲が狭くても最小1サンプル
		// 範囲の狭いとき、Ctrl、端-----------------------------------------------------------------
		doc.SetRange(2000, 2005);
		Wheel(graph, -120);
		HS_CHECK(doc.GetStart() == 2001);
		// Ctrl は常に1画面
		doc.SetRange(2000, 3000);
		Wheel(graph, -120, true);
		HS_CHECK(doc.GetStart() == 3000);
		doc.SetRange(2000, 4000);
		Wheel(graph, -120, true);
		HS_CHECK(doc.GetStart() == 4000);
		doc.SetRange(0, 1000);
		Wheel(graph, 120);
		HS_CHECK(doc.GetStart() == 0);

		// キー=====================================================================================
		doc.SetRange(2000, 3000);
		Key(graph, WXK_RIGHT);
		HS_CHECK(doc.GetStart() == 2001);
		Key(graph, WXK_LEFT, true);
		HS_CHECK(doc.GetStart() == 1751);
		Key(graph, WXK_PAGEUP);
		HS_CHECK(doc.GetStart() == 1761);
		Key(graph, WXK_PAGEDOWN, true);
		HS_CHECK(doc.GetStart() == 1511);
		Key(graph, WXK_END);
		HS_CHECK(doc.GetEnd() == 9999 && doc.GetStart() == 8999);
		Key(graph, WXK_HOME);
		HS_CHECK(doc.GetStart() == 0 && doc.GetEnd() == 1000);

		// スクロールバー===========================================================================
		Scroll(graph, wxEVT_SCROLLWIN_LINEDOWN);
		HS_CHECK(doc.GetStart() == 1);
		Scroll(graph, wxEVT_SCROLLWIN_PAGEDOWN);
		HS_CHECK(doc.GetStart() == 251);
		Scroll(graph, wxEVT_SCROLLWIN_THUMBTRACK, 3000);
		Scroll(graph, wxEVT_SCROLLWIN_THUMBRELEASE, 4000);
		HS_CHECK(doc.GetStart() == 4000);
		Menu(frame, ID_VIEW_PREVIOUS);
		HS_CHECK(doc.GetStart() == 251);

		// 軸のホールド=============================================================================
		Menu(frame, ID_VIEW_LOCK_SCALE);
		HS_CHECK(doc.GetCfg().m_bLockScale && Checked(frame, ID_VIEW_LOCK_SCALE));
		Menu(frame, ID_VIEW_LOCK_SCALE);
		HS_CHECK(!doc.GetCfg().m_bLockScale);

		// 右クリックメニュー=======================================================================
		wxContextMenuEvent	context(wxEVT_CONTEXT_MENU, graph.GetId(), wxDefaultPosition);
		context.SetEventObject(&graph);
		graph.GetEventHandler()->ProcessEvent(context);
		HS_CHECK(s_ui.nPopup == 1 && s_ui.astrPopup.GetCount() > 8);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestReadLines
	// [機能]	読み取り線の追加、ドラッグ、取消、吹き出し、キー操作、等間隔の追加、移動、保存と読込、
	//			削除を確かめる
	// [引数]	frame	: メインウィンドウ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestReadLines(CMainFrame& frame)
	{
		CGraphView&		graph	= frame.GetGraph();
		CMuFTDRDoc&		doc		= frame.GetDoc();
		CResultView&	result	= frame.GetResult();
		doc.SetRange(1000, 2000);
		const int	y		= graph.GetLayout().rcPlot.height / 2;
		const int	nDrawn	= graph.GetRenderCount();

		// 追加=====================================================================================
		Menu(frame, ID_LINE_ADD);
		HS_CHECK(Lines(frame) == std::vector<int64_t>({ 1500 }));
		HS_CHECK(result.GetPage() == RESULT_READ_LINE && frame.GetView() == VIEW_GRAPH);
		HS_CHECK(Enabled(frame, ID_LINE_ADD_MULTI) && Enabled(frame, ID_LINE_DELETE));
		graph.EnsureBitmap();
		HS_CHECK(graph.GetRenderCount() == nDrawn);		// 線は曲線を描き直さない

		// クリックだけでも画素の単位に丸まる-------------------------------------------------------
		wxPoint	pt	= LinePoint(graph, 1500, y);
		const int64_t	nRounded	= graph.GetLayout().map.ToPos(pt.x);
		Mouse(graph, wxEVT_LEFT_DOWN, pt.x + 9, y);
		Mouse(graph, wxEVT_LEFT_UP, pt.x + 9, y);
		HS_CHECK(Lines(frame) == std::vector<int64_t>({ nRounded }));
		HS_CHECK(graph.GetBalloon().empty());

		// ドラッグ---------------------------------------------------------------------------------
		pt = LinePoint(graph, nRounded, y);
		Mouse(graph, wxEVT_MOTION, pt.x, y);
		HS_CHECK(graph.GetCursor().IsOk());
		Mouse(graph, wxEVT_LEFT_DOWN, pt.x - 3, y);
		Mouse(graph, wxEVT_MOTION, pt.x + 47, y);
		Mouse(graph, wxEVT_LEFT_UP, pt.x + 47, y);
		const int64_t	nDragged	= graph.GetLayout().map.ToPos(pt.x + 50);
		HS_CHECK(Lines(frame) == std::vector<int64_t>({ nDragged }));
		HS_CHECK(graph.GetRenderCount() == nDrawn);

		// ESC と右ボタンで取消。取消の後は、押している間バルーン-----------------------------------
		pt = LinePoint(graph, nDragged, y);
		Mouse(graph, wxEVT_LEFT_DOWN, pt.x, y);
		Mouse(graph, wxEVT_MOTION, pt.x + 80, y);
		Key(graph, WXK_ESCAPE);
		HS_CHECK(Lines(frame) == std::vector<int64_t>({ nDragged }) && !graph.GetBalloon().empty());
		Mouse(graph, wxEVT_LEFT_UP, pt.x + 80, y);
		HS_CHECK(graph.GetBalloon().empty() && Lines(frame) == std::vector<int64_t>({ nDragged }));
		Mouse(graph, wxEVT_LEFT_DOWN, pt.x, y);
		Mouse(graph, wxEVT_MOTION, pt.x + 80, y);
		Mouse(graph, wxEVT_RIGHT_DOWN, pt.x + 80, y);
		Mouse(graph, wxEVT_RIGHT_UP, pt.x + 80, y);
		Mouse(graph, wxEVT_LEFT_UP, pt.x + 80, y);
		HS_CHECK(Lines(frame) == std::vector<int64_t>({ nDragged }) && s_ui.nPopup == 1);

		// 線のない場所を押している間のバルーン-----------------------------------------------------
		Mouse(graph, wxEVT_LEFT_DOWN, pt.x + 100, y);
		const wxArrayString	astr	= graph.GetBalloon();
		HS_CHECK(astr.size() == 6 && astr[2].StartsWith("2024/01/02 ") && astr[0].StartsWith("Data Index = ") && astr[1].EndsWith(" from Start")
			&& astr[4] == "B = 500");
		Mouse(graph, wxEVT_LEFT_UP, pt.x + 100, y);
		HS_CHECK(graph.GetBalloon().empty());

		// 線の上の左右キーと Space=================================================================
		Mouse(graph, wxEVT_MOTION, pt.x, y);
		const int64_t	nStartBefore	= doc.GetStart();
		Key(graph, WXK_RIGHT);
		HS_CHECK(Lines(frame) == std::vector<int64_t>({ nDragged + 1 }) && doc.GetStart() == nStartBefore);
		HS_CHECK(s_ui.nWarp == 1 && s_ui.ptWarp.x == graph.LineX(nDragged + 1));
		Key(graph, WXK_LEFT, true);
		HS_CHECK(Lines(frame) == std::vector<int64_t>({ nDragged - 9 }));
		Key(graph, WXK_SPACE);
		HS_CHECK(!graph.GetBalloon().empty());
		HS_CHECK(frame.GetStatusBar()->GetStatusText(STATUS_MESSAGE).Contains(wxString::Format("[%lld]",
			static_cast<long long>(nDragged - 9))));
		Mouse(graph, wxEVT_MOTION, pt.x + 100, y);
		HS_CHECK(graph.GetBalloon().empty());
		Key(graph, WXK_RIGHT);		// 線の外ではスクロール
		HS_CHECK(doc.GetStart() == nStartBefore + 1);

		// 等間隔、前後の線へ移動、移動の設定=======================================================
		HS_CHECK(!frame.AddMultiLines(0, 0, 0) && s_ui.astrMessage.size() == 1);
		s_ui.astrMessage.clear();
		const int64_t	nBase	= nDragged - 9;
		HS_CHECK(frame.AddMultiLines(0, 6001, 2000) && Lines(frame).size() == 4 && Lines(frame)[0] == nBase);
		HS_CHECK(!Enabled(frame, ID_LINE_ADD_MULTI));
		const std::vector<int64_t>	aLine	= Lines(frame);
		doc.SetRange(nBase - 500, nBase + 500);
		Menu(frame, ID_LINE_NEXT);
		HS_CHECK(doc.GetStart() == aLine[1] - 500);
		Menu(frame, ID_LINE_PREV);
		HS_CHECK(doc.GetStart() == std::max<int64_t>(0, nBase - 500));
		Menu(frame, ID_LINE_JUMP_LEFT);
		HS_CHECK(Checked(frame, ID_LINE_JUMP_LEFT));
		doc.SetRange(nBase, nBase + 1000);
		Menu(frame, ID_LINE_NEXT);
		HS_CHECK(doc.GetStart() == aLine[1]);
		frame.SetJump(EHsJumpType::Offset, -100);
		doc.SetRange(nBase - 100, nBase + 900);
		Menu(frame, ID_LINE_NEXT);
		HS_CHECK(doc.GetStart() == aLine[1] - 100);
		frame.SetJump(EHsJumpType::Center, 0);

		// 保存と読込===============================================================================
		const wxString	strRlp	= ToWx(s_dir / "a.rlp");
		const std::vector<int64_t>	aSaved	= Lines(frame);
		HS_CHECK(frame.SaveReadLines(strRlp));
		// 削除。Alt+D はマウスの位置、メニューは右クリックの位置===================================
		doc.SetRange(0, 9999);
		pt = LinePoint(graph, aSaved[2], y);
		Mouse(graph, wxEVT_MOTION, pt.x, y);
		s_ui.bAlt = true;
		Menu(frame, ID_LINE_DELETE);
		s_ui.bAlt = false;
		HS_CHECK(Lines(frame) == std::vector<int64_t>({ aSaved[0], aSaved[1], aSaved[3] }));
		pt = LinePoint(graph, aSaved[1], y);
		wxContextMenuEvent	context(wxEVT_CONTEXT_MENU, graph.GetId(), graph.ClientToScreen(pt));
		context.SetEventObject(&graph);
		graph.GetEventHandler()->ProcessEvent(context);
		Mouse(graph, wxEVT_MOTION, pt.x + 100, y);
		Menu(frame, ID_LINE_DELETE);
		HS_CHECK(Lines(frame) == std::vector<int64_t>({ aSaved[0], aSaved[3] }));
		// 全削除。確認で「いいえ」、Shift を押すと確認なし-----------------------------------------
		s_ui.bAnswer = false;
		Menu(frame, ID_LINE_DELETE_ALL);
		HS_CHECK(Lines(frame).size() == 2 && s_ui.astrConfirm.size() == 1);
		s_ui.bAnswer	= true;
		s_ui.bShift		= true;
		Menu(frame, ID_LINE_DELETE_ALL);
		s_ui.bShift		= false;
		HS_CHECK(Lines(frame).empty() && s_ui.astrConfirm.size() == 1);
		// 読込で元に戻る---------------------------------------------------------------------------
		HS_CHECK(frame.LoadReadLines(strRlp) && Lines(frame) == aSaved);
		HS_CHECK(!frame.LoadReadLines(ToWx(s_dir / "none.rlp")) || Lines(frame).empty());
		frame.LoadReadLines(strRlp);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestOldBehaviour
	// [機能]	旧版に合わせた操作と表示(スクロールバーの出し入れ、ステータス、拡大の枠、
	//			右クリックメニュー、吹き出し)を確かめる
	// [引数]	frame	: メインウィンドウ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestOldBehaviour(CMainFrame& frame)
	{
		CGraphView&		graph	= frame.GetGraph();
		CMuFTDRDoc&		doc		= frame.GetDoc();
		ShowOffscreen(frame);
		doc.GetLines().RemoveAll();
		doc.NotifyLines();

		// 全体を表示中は横スクロールバーを隠す。出し入れで描き直しは繰り返さない===================
		doc.SetRange(0, doc.GetLast());
		Pump();
		const int	nFull	= graph.GetClientSize().y;
		HS_CHECK(nFull == graph.GetSize().y);
		doc.SetRange(1000, 2000);
		Pump();
		graph.Update();
		HS_CHECK(graph.GetClientSize().y < nFull);
		const int	nDrawn	= graph.GetRenderCount();
		for (int i = 0; i < 3; ++i)
		{
			Pump();
			graph.Update();
		}
		HS_CHECK(graph.GetRenderCount() == nDrawn && graph.GetClientSize().y < nFull);

		// 線のない所では位置、グラフから出たら元の文字=============================================
		const int	y	= graph.GetLayout().rcPlot.height / 2;
		const auto	Status	= [&frame] { return frame.GetStatusBar()->GetStatusText(STATUS_MESSAGE); };
		frame.SetStatusText("path", STATUS_MESSAGE);
		Mouse(graph, wxEVT_MOTION, 200, y);
		const int64_t	nPos	= graph.GetLayout().map.ToPos(200);
		const wxString	strPos	= wxString::Format("[%lld]", static_cast<long long>(nPos));
		HS_CHECK(Status().EndsWith(strPos));
		s_ui.ptMouse = wxPoint(200, -50);
		Mouse(graph, wxEVT_LEAVE_WINDOW, 200, -50);
		HS_CHECK(Status() == "path");

		// 線の上では値を出し、離れると位置に戻る。線の上の PageUp/Down は何もしない----------------
		doc.GetLines().Add(1500);
		doc.NotifyLines();
		const wxPoint	pt	= LinePoint(graph, 1500, y);
		Mouse(graph, wxEVT_MOTION, pt.x, y);
		HS_CHECK(Status().Contains("B=500"));
		Key(graph, WXK_PAGEUP);
		Key(graph, WXK_PAGEDOWN);
		Key(graph, WXK_PAGEUP, true);
		HS_CHECK(doc.GetStart() == 1000 && Lines(frame) == std::vector<int64_t>({ 1500 }));
		Mouse(graph, wxEVT_MOTION, pt.x + 100, y);
		HS_CHECK(!Status().Contains("B=500") && Status().EndsWith("]"));
		Key(graph, WXK_PAGEUP);
		HS_CHECK(doc.GetStart() == 1010);

		// ダブルクリックは、押した扱いにしない-----------------------------------------------------
		Mouse(graph, wxEVT_LEFT_DCLICK, pt.x + 100, y);
		HS_CHECK(graph.GetBalloon().empty() && !graph.HasCapture());

		// 拡大の枠は、始点とマウスを対角にした四角。範囲は横の位置だけで決まる=====================
		Mouse(graph, wxEVT_LEFT_DOWN, 100, 20, true);
		Mouse(graph, wxEVT_MOTION, 300, 60, true);
		graph.Refresh(false);
		graph.Update();
		CaptureOffscreen(frame, "rubber");
		Mouse(graph, wxEVT_LEFT_UP, 300, 60, true);
		HS_CHECK(doc.GetStart() > 1010 && doc.GetEnd() < 2010);

		// 右クリックメニューは、キーボードからなら左上の近く、マウスならマウスの位置---------------
		wxContextMenuEvent	keyboard(wxEVT_CONTEXT_MENU, graph.GetId(), wxDefaultPosition);
		keyboard.SetEventObject(&graph);
		graph.GetEventHandler()->ProcessEvent(keyboard);
		HS_CHECK(s_ui.ptPopup == graph.FromDIP(wxPoint(5, 5)));
		wxContextMenuEvent	mouse(wxEVT_CONTEXT_MENU, graph.GetId(), graph.ClientToScreen(wxPoint(200, y)));
		mouse.SetEventObject(&graph);
		graph.GetEventHandler()->ProcessEvent(mouse);
		HS_CHECK(s_ui.ptPopup == wxDefaultPosition);

		// 吹き出しは別の窓で、フォーカスを奪わない=================================================
		graph.SetFocus();
		const wxWindow*	pFocus	= wxWindow::FindFocus();
		Mouse(graph, wxEVT_LEFT_DOWN, 200, y);
		const wxWindow*	pBalloon	= graph.GetBalloonWindow();
		HS_CHECK(pBalloon && pBalloon->IsShown() && wxWindow::FindFocus() == pFocus);
		HS_CHECK(pBalloon && pBalloon->GetSize().y > 6 * graph.GetCharHeight());
		if (pBalloon)
		{
			CaptureOffscreen(*wxStaticCast(graph.GetBalloonWindow(), wxTopLevelWindow), "balloon");
		}
		Mouse(graph, wxEVT_MOTION, 300, y);		// 押している間は、動かしても閉じない
		HS_CHECK(!graph.GetBalloon().empty());
		Mouse(graph, wxEVT_LEFT_UP, 300, y);
		HS_CHECK(graph.GetBalloon().empty() && pBalloon && !pBalloon->IsShown());
		// Space の吹き出しは、少しの移動では閉じない-----------------------------------------------
		doc.GetLines().RemoveAll();
		doc.GetLines().Add(doc.GetStart() + 100);
		doc.NotifyLines();
		const wxPoint	ptLine	= LinePoint(graph, doc.GetStart() + 100, y);
		Mouse(graph, wxEVT_MOTION, ptLine.x, y);
		Key(graph, WXK_SPACE);
		HS_CHECK(pBalloon && pBalloon->IsShown());
		Mouse(graph, wxEVT_MOTION, ptLine.x + 2, y);
		HS_CHECK(!graph.GetBalloon().empty());
		Mouse(graph, wxEVT_MOTION, ptLine.x + 20, y);
		HS_CHECK(graph.GetBalloon().empty());
		doc.GetLines().RemoveAll();
		doc.NotifyLines();
#ifdef _WIN32
		frame.Hide();
#endif

		// 吹き出しの向きと位置。画面の中の四分の一で決まり、本体は画面に収まる=====================
		const wxRect	screen(0, 0, 1000, 800);
		const wxSize	size(200, 120);
		for (const wxPoint ptAnchor : { wxPoint(2, 2), wxPoint(997, 3), wxPoint(3, 797), wxPoint(998, 798),
			wxPoint(400, 200), wxPoint(600, 600) })
		{
			const SHsBalloonPlace	place	= HsPlaceBalloon(ptAnchor, screen, size, 20, 8);
			HS_CHECK(place.bTailTop == (ptAnchor.y < 400));
			const wxRect	body(place.ptOrigin.x, place.ptOrigin.y + (place.bTailTop ? 20 : 0), size.x, size.y - 20);
			HS_CHECK(screen.Contains(body));
			HS_CHECK(std::abs(place.ptOrigin.x + place.xTip - ptAnchor.x) <= 1
				&& std::abs(place.ptOrigin.y + place.yTip - ptAnchor.y) <= 2);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CellEvent
	// [機能]	表のセルのイベントを送る
	// [引数]	grid	: 表
	//			type	: イベントの種類
	//			nRow	: 行(0から)
	//			nCol	: 列(0から)
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void CellEvent(wxGrid& grid, wxEventType type, int nRow, int nCol)
	{
		wxGridEvent	event(grid.GetId(), type, &grid, nRow, nCol);
		grid.GetEventHandler()->ProcessEvent(event);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ButtonEvent
	// [機能]	ウィンドウのボタンを押すイベントを送る
	// [引数]	dlg	: ボタンのあるウィンドウ
	//			nId	: ボタンの ID
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void ButtonEvent(wxWindow& dlg, int nId)
	{
		wxCommandEvent	event(wxEVT_BUTTON, nId);
		event.SetEventObject(dlg.FindWindow(nId));
		dlg.FindWindow(nId)->GetEventHandler()->ProcessEvent(event);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestSetupGraphDlg
	// [機能]	旧版の「グラフ表示設定」の表と時間軸の欄を確かめる
	// [引数]	frame	: メインウィンドウ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestSetupGraphDlg(CMainFrame& frame)
	{
		using D = CSetupGraphDlg;
		// 設定を受け取るだけの適用先
		class CTarget : public IGraphCfgTarget
		{
		public:
			void		ApplyGraphCfg(const CHsLineChartCfgArray& c) override	{ cfg = c;				}
			wxString	AskGraphCfgPath(wxWindow*, bool) override				{ return wxString();	}
			void		OnGraphCfgFile(const wxString&) override				{}
			int			GetGraphFontSize() const override						{ return 90;			}
			void		SetGraphFontSize(int) override							{}
			CHsLineChartCfgArray	cfg;
		} target;
		// 画面と表の作成---------------------------------------------------------------------------
		const CHsDataMF&	data	= frame.GetDoc().GetData();
		D		dlg(&frame, data, frame.GetDoc().GetCfg(), target);
		wxGrid&	grid	= *static_cast<wxGrid*>(dlg.FindWindow(D::ID_GRID));
		const auto	Text	= [&dlg](int nId) { return static_cast<wxTextCtrl*>(dlg.FindWindow(nId)); };
		enum { DISP, ITEM, COLOR, WIDTH, FROM, TO, TICK, POS, HEIGHT };

		HS_CHECK(grid.GetNumberCols() == 9 && grid.GetColLabelValue(FROM) == wxString::FromUTF8("下限値")
			&& grid.GetCornerLabelValue() == "IDX");
		HS_CHECK(grid.GetCellValue(0, ITEM).StartsWith("1:"));

		// 「表示」がオフの行は入力できない---------------------------------------------------------
		grid.SetCellValue(1, DISP, "");
		CellEvent(grid, wxEVT_GRID_CELL_CHANGED, 1, DISP);
		HS_CHECK(grid.IsReadOnly(1, ITEM) && grid.IsReadOnly(1, HEIGHT));
		// 項目を変えると、下限と上限と刻みを合わせる。「表示」は変えない---------------------------
		const wxString	strFirst	= grid.GetCellValue(0, ITEM);
		grid.SetCellValue(1, ITEM, strFirst);
		CellEvent(grid, wxEVT_GRID_CELL_CHANGED, 1, ITEM);
		double	dFrom = 0.0, dTo = 0.0, dTick = 0.0;
		HS_CHECK(grid.GetCellValue(1, FROM).ToCDouble(&dFrom) && grid.GetCellValue(1, TO).ToCDouble(&dTo)
			&& grid.GetCellValue(1, TICK).ToCDouble(&dTick));
		CHsLineChartCfg	want;
		want.SetChannelRange(data.GetChannel(0));
		HS_CHECK(dFrom == want.m_dFrom && dTo == want.m_dTo && dTick == want.m_dTick);
		HS_CHECK(grid.GetCellValue(1, DISP).empty());
		grid.SetCellValue(1, DISP, "1");
		CellEvent(grid, wxEVT_GRID_CELL_CHANGED, 1, DISP);
		HS_CHECK(!grid.IsReadOnly(1, ITEM));

		// レンジは終了位置と連動し、「全域」は全体にする-------------------------------------------
		Text(D::ID_FROM)->SetValue("10");
		Text(D::ID_TO)->SetValue("30");
		double	d	= 0.0;
		HS_CHECK(Text(D::ID_RANGE)->GetValue().ToCDouble(&d) && d == 20.0);
		Text(D::ID_RANGE)->SetValue("50");
		HS_CHECK(Text(D::ID_TO)->GetValue().ToCDouble(&d) && d == 60.0);
		Text(D::ID_RANGE)->SetValue("500");
		HS_CHECK(Text(D::ID_TO)->GetValue().ToCDouble(&d) && d == 100.0);
		ButtonEvent(dlg, D::ID_ALL_RANGE);
		HS_CHECK(Text(D::ID_FROM)->GetValue().ToCDouble(&d) && d == 0.0);
		HS_CHECK(Text(D::ID_TO)->GetValue().ToCDouble(&d) && d == 100.0);

		// 「オートスケール」は、表示する線を画面の時間軸の範囲に合わせて適用する-------------------
		Text(D::ID_TO)->SetValue("50");
		CHsLineChartCfgArray	want60	= frame.GetDoc().GetCfg();
		for (int i = 1; i <= HS_CHART_SERIES; ++i)
		{
			want60[i].m_nChannel	= i == 2 ? 0 : want60[i].m_nChannel;
		}
		HS_CHECK(HsAutoScale(want60, data, 0, data.GetPos(want60[HS_CHART_X].m_nChannel, 50.0)));
		ButtonEvent(dlg, D::ID_AUTOSCALE);
		for (int i = 1; i <= 2; ++i)
		{
			HS_CHECK(target.cfg[i].m_dFrom == want60[i].m_dFrom && target.cfg[i].m_dTo == want60[i].m_dTo
				&& target.cfg[i].m_dTick == want60[i].m_dTick);
			HS_CHECK(grid.GetCellValue(i - 1, TO).ToCDouble(&dTo) && dTo == want60[i].m_dTo);
		}
		HS_CHECK(target.cfg[HS_CHART_X].m_dTo == 50.0);
		ButtonEvent(dlg, D::ID_ALL_RANGE);

		// 「横軸固定」なら、読込でX軸を変えない----------------------------------------------------
		const wxString	strCfg	= ToWx(s_dir / "lock.cfg");
		HS_CHECK(dlg.SaveCfgFile(strCfg));
		auto*	pLock	= static_cast<wxCheckBox*>(dlg.FindWindow(D::ID_LOCK_X));
		Text(D::ID_TO)->SetValue("40");
		pLock->SetValue(true);
		HS_CHECK(dlg.LoadCfgFile(strCfg) && Text(D::ID_TO)->GetValue().ToCDouble(&d) && d == 40.0 && pLock->GetValue());
		ButtonEvent(dlg, wxID_APPLY);
		HS_CHECK(target.cfg.m_bLockXScale && target.cfg[HS_CHART_X].m_dTo == 40.0);
		HS_CHECK(target.cfg.m_dwColorReadLine == frame.GetDoc().GetCfg().m_dwColorReadLine);
		pLock->SetValue(false);
		HS_CHECK(dlg.LoadCfgFile(strCfg) && Text(D::ID_TO)->GetValue().ToCDouble(&d) && d == 100.0);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestSelectTagDlg
	// [機能]	旧版の「データ選択」の画面を確かめる。列を上から下へ並べ、検索と、
	//			項目名表示と列数の保存を調べる
	// [引数]	frame	: メインウィンドウ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestSelectTagDlg(CMainFrame& frame)
	{
		using D = CSelectTagDlg;
		// 2列の表示を指定して開く------------------------------------------------------------------
		const CHsDataMF&	data	= frame.GetDoc().GetData();
		const int			nItems	= data.GetChannels();
		CAppSettings&		settings	= frame.GetSettings();
		settings.m_nSelectTagMode		= 1;
		settings.m_nSelectTagColumns	= 2;
		{
			D		dlg(&frame, data, nItems - 1);
			wxGrid&	grid	= *static_cast<wxGrid*>(dlg.FindWindow(D::ID_GRID));
			const int	nRows	= (nItems + 1) / 2;
			HS_CHECK(grid.GetNumberCols() == 2 && grid.GetNumberRows() == nRows);
			HS_CHECK(grid.GetGridCursorRow() == (nItems - 1) % nRows && grid.GetGridCursorCol() == (nItems - 1) / nRows);
			HS_CHECK(grid.GetCellValue(0, 0).StartsWith("1:") && grid.GetCellValue(0, 0).EndsWith(")"));

			// 検索はタグの一致か前方一致。今の次から巡回する---------------------------------------
			auto*	pFind	= static_cast<wxTextCtrl*>(dlg.FindWindow(D::ID_FIND_TEXT));
			pFind->SetValue(ToWx(data.GetChannel(0).GetTagName()).Lower());
			ButtonEvent(dlg, D::ID_FIND);
			HS_CHECK(grid.GetGridCursorRow() == 0 && grid.GetGridCursorCol() == 0);

			// 項目名表示の切替え-------------------------------------------------------------------
			auto*	pMode	= static_cast<wxChoice*>(dlg.FindWindow(D::ID_ITEM_MODE));
			pMode->SetSelection(2);
			wxCommandEvent	event(wxEVT_CHOICE, D::ID_ITEM_MODE);
			pMode->GetEventHandler()->ProcessEvent(event);
			HS_CHECK(grid.GetCellValue(0, 0) == "1:" + ToWx(data.GetChannel(0).GetTagName()));
		}
		// 閉じた後に設定が残る---------------------------------------------------------------------
		HS_CHECK(settings.m_nSelectTagMode == 2 && settings.m_nSelectTagColumns == 2);
		settings.m_nSelectTagMode		= 1;
		settings.m_nSelectTagColumns	= 5;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestLimitAndAutoScale
	// [機能]	表示制限、オートスケール、グラフ設定の保存と読込を確かめる
	// [引数]	frame	: メインウィンドウ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestLimitAndAutoScale(CMainFrame& frame)
	{
		CGraphView&	graph	= frame.GetGraph();
		CMuFTDRDoc&	doc		= frame.GetDoc();
		doc.SetRange(0, 9999);
		graph.EnsureBitmap();
		int	nDrawn	= graph.GetRenderCount();

		// 表示制限=================================================================================
		const wxString	strGdl	= ToWx(s_dir / "a.gdl");
		{
			CHsDispLimit	limit;
			limit.m_strTag		= "A";
			limit.m_nCond		= 3;
			limit.m_dThreshold	= 500.0;
			CDispLimitDlg	dlg(&frame, doc.GetData(), limit, frame.GetSettings());
			CaptureOffscreen(dlg, "dlg_displimit");
			HS_CHECK(dlg.SaveFile(strGdl));
		}
		HS_CHECK(frame.LoadDispLimit(strGdl) && !doc.GetDispLimit().m_bEnable);
		Menu(frame, ID_LIMIT_ENABLE);
		HS_CHECK(doc.GetDispLimit().m_bEnable && Checked(frame, ID_LIMIT_ENABLE));
		graph.EnsureBitmap();
		HS_CHECK(graph.GetRenderCount() == nDrawn + 1);
		doc.SetRange(0, 300);		// 全点描画の側
		graph.EnsureBitmap();
		doc.SetRange(0, 9999);
		Menu(frame, ID_LIMIT_ENABLE);

		// オートスケール。選んだ系列だけ===========================================================
		bool	abSelect[HS_CHART_SERIES]	= {};
		abSelect[0] = true;
		doc.SetRange(0, 300);		// 全体では、読込の直後と同じ範囲になる
		frame.AutoScale(abSelect);
		doc.SetRange(0, 9999);
		HS_CHECK(doc.GetCfg()[1].m_dTo != 1000.0 || doc.GetCfg()[1].m_dFrom != 0.0);
		HS_CHECK(doc.GetCfg()[2].m_dTo == 1000.0 && !doc.GetCfg().m_bLockScale);
		{
			CAutoScaleDlg	dlg(&frame, doc.GetData(), doc.GetCfg(), abSelect);
			bool			abGet[HS_CHART_SERIES]	= {};
			dlg.GetSelect(abGet);
			HS_CHECK(abGet[0] && !abGet[1]);
			CaptureOffscreen(dlg, "dlg_autoscale");
		}
		SetSeries(frame);

		// グラフ設定の保存と読込、文字の大きさ=====================================================
		const wxString	strCfg	= ToWx(s_dir / "a.cfg");
		{
			// 読み書きの通知と文字の大きさを記録する適用先
			class CTarget : public IGraphCfgTarget
			{
			public:
				void		ApplyGraphCfg(const CHsLineChartCfgArray&) override	{}
				wxString	AskGraphCfgPath(wxWindow*, bool) override			{ return wxString();	}
				void		OnGraphCfgFile(const wxString&) override			{ ++nFile;				}
				int			GetGraphFontSize() const override					{ return 90;			}
				void		SetGraphFontSize(int n) override					{ nFont = n;			}
				int			nFile = 0, nFont = 0;
			} target;
			CSetupGraphDlg	dlg(&frame, doc.GetData(), doc.GetCfg(), target);
			CaptureOffscreen(dlg, "dlg_setupgraph");
			HS_CHECK(dlg.SaveCfgFile(strCfg) && dlg.LoadCfgFile(strCfg) && target.nFile == 2);
			HS_CHECK(!dlg.LoadCfgFile(ToWx(s_dir / "none.cfg")));
		}
		TestSetupGraphDlg(frame);
		// ファイルからの適用と、履歴---------------------------------------------------------------
		CHsLineChartCfgArray	cfg	= doc.GetCfg();
		cfg[1].m_dTo = 12345.0;
		doc.ApplyCfg(cfg);
		HS_CHECK(frame.ApplyCfgFile(strCfg) && doc.GetCfg()[1].m_dTo == 1000.0 && doc.GetCfg().m_bLockScale);
		doc.SetLockScale(false);
		HS_CHECK(frame.GetSettings().GetHistory(HISTORY_CFG).size() == 1);
		HS_CHECK(frame.GetSettings().GetHistory(HISTORY_GDL).size() == 1);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Cell
	// [機能]	表のセルの文字を取り出す
	// [引数]	grid	: 表
	//			nRow	: 行(0から)
	//			nCol	: 列(0から)
	// [戻値]	セルの文字
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString Cell(CTableGrid& grid, int nRow, int nCol)
	{
		return grid.GetGrid().GetTable()->GetValue(nRow, nCol);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SameRow
	// [機能]	表の1行の全列が CHsTableText と同じかを調べる
	// [引数]	grid		: 画面の表
	//			table		: 期待する内容
	//			nGridRow	: 画面の表の行
	//			nTableRow	: table の行
	// [戻値]	true:同じ、false:列数か内容が違う
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool SameRow(CTableGrid& grid, const CHsTableText& table, int nGridRow, int64_t nTableRow)
	{
		if (grid.GetGrid().GetNumberCols() != table.GetCols())
		{
			return false;
		}
		for (int c = 0; c < table.GetCols(); ++c)
		{
			if (Cell(grid, nGridRow, c) != ToWx(table.GetText(nTableRow, c)))
			{
				return false;
			}
		}
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestTables
	// [機能]	情報と結果の表の内容、コピー、表示の窓、横表示、データクリップ、表示チャンネル、
	//			履歴のファイル、グラフの値のコピーを確かめる
	// [引数]	frame	: メインウィンドウ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestTables(CMainFrame& frame)
	{
		CMuFTDRDoc&			doc		= frame.GetDoc();
		const CHsDataMF&	data	= doc.GetData();
		CResultView&		result	= frame.GetResult();
		const CHsIntArray	aAll;

		// 情報の表とコピー=========================================================================
		Menu(frame, ID_VIEW_INFO);
		const CHsFileInfoTable		file(data);
		const CHsChannelInfoTable	channel(data);
		HS_CHECK(SameRow(frame.GetInfo().GetGrid(INFO_FILE), file, 3, 3));
		HS_CHECK(SameRow(frame.GetInfo().GetGrid(INFO_CHANNEL), channel, 2, 2));
		Menu(frame, ID_COPY_ALL);
		HS_CHECK(s_ui.strClip == ToWx(file.GetAllCopyText()));
		s_ui.nClip = 0;
		Menu(frame, wxID_COPY);		// 選択がなければ何もしない
		HS_CHECK(s_ui.nClip == 0);
		frame.GetInfo().GetGrid(INFO_FILE).GetGrid().SelectBlock(1, 0, 2, 1);
		Menu(frame, wxID_COPY);
		HS_CHECK(s_ui.strClip == ToWx(file.GetCopyText(1, 0, 2, 1)));

		// 全データのトレンド表とコピー-------------------------------------------------------------
		Menu(frame, ID_VIEW_RESULT);
		result.SelectPage(RESULT_ALL_TREND);
		CTableGrid&			trend	= result.GetGrid(RESULT_ALL_TREND);
		CHsTrendTable	table(data, aAll, true);
		table.SetDateTime(frame.GetSettings().m_dateStyle);
		HS_CHECK(trend.GetGrid().GetNumberRows() == 10003 && trend.GetGrid().GetNumberFrozenRows() == 3);
		HS_CHECK(SameRow(trend, table, 0, 0) && SameRow(trend, table, 3, 3) && SameRow(trend, table, 10002, 10002));

		Menu(frame, wxID_COPY);
		HS_CHECK(s_ui.strClip == ToWx(table.GetAllCopyText()));
		Menu(frame, ID_INCLUDE_FIXED);
		Menu(frame, ID_COPY_ALL);
		HS_CHECK(s_ui.strClip == ToWx(table.GetDataCopyText()));
		Menu(frame, ID_INCLUDE_FIXED);
		trend.GetGrid().SelectBlock(3, 1, 500, 2);
		Menu(frame, wxID_COPY);
		HS_CHECK(s_ui.strClip == ToWx(table.GetCopyText(3, 1, 500, 2)));
		// コピーの中止-----------------------------------------------------------------------------
		s_ui.bCancel	= true;
		s_ui.nClip		= 0;
		Menu(frame, ID_COPY_ALL);
		s_ui.bCancel	= false;
		HS_CHECK(s_ui.nClip == 0);

		// 表示の窓=================================================================================
		trend.SetWindowRows(4000);
		HS_CHECK(trend.GetGrid().GetNumberRows() == 4003 && SameRow(trend, table, 3, 3));
		trend.ShowFrom(INT64_MAX / 2);
		HS_CHECK(trend.GetOffset() == 6000 && SameRow(trend, table, 4002, 10002) && SameRow(trend, table, 0, 0));
		trend.GetGrid().SelectBlock(3, 0, 4, 0);
		Menu(frame, wxID_COPY);
		HS_CHECK(s_ui.strClip == ToWx(table.GetCopyText(6003, 0, 6004, 0)));
		ShowOffscreen(frame);
		CaptureOffscreen(frame, "result_window");
#ifdef _WIN32
		frame.Hide();
#endif
		trend.SetWindowRows(CTableGrid::WINDOW_ROWS);

		// 読み取り表と横表示=======================================================================
		CTableGrid&	read	= result.GetGrid(RESULT_READ_LINE);
		CHsReadLineTable	horz(data, doc.GetLines(), true, true);
		CHsReadLineTable	vert(data, doc.GetLines(), true, false);
		horz.SetDateTime(frame.GetSettings().m_dateStyle);
		vert.SetDateTime(frame.GetSettings().m_dateStyle);
		HS_CHECK(Checked(frame, ID_VIEW_HORIZONTAL));
		HS_CHECK(read.GetGrid().GetNumberRows() == horz.GetRows() && SameRow(read, horz, 1, 1) && SameRow(read, horz, 3, 3));
		Menu(frame, ID_VIEW_HORIZONTAL);
		HS_CHECK(read.GetGrid().GetNumberRows() == vert.GetRows() && SameRow(read, vert, 3, 3));
		Menu(frame, ID_VIEW_HORIZONTAL);
		const int	nCols	= read.GetGrid().GetNumberCols();
		doc.GetLines().Add(7);
		doc.NotifyLines();
		HS_CHECK(read.GetGrid().GetNumberCols() == nCols + 1 && SameRow(read, horz, 1, 1));
		doc.GetLines().RemoveAll();
		doc.NotifyLines();
		HS_CHECK(read.GetGrid().GetNumberCols() == 3);
		doc.GetLines().Add(100);
		doc.GetLines().Add(5000);
		doc.NotifyLines();
		result.SelectPage(RESULT_READ_LINE);
		ShowOffscreen(frame);
		CaptureOffscreen(frame, "result_read");
		Menu(frame, ID_VIEW_HORIZONTAL);
		CaptureOffscreen(frame, "result_read_vert");
		Menu(frame, ID_VIEW_HORIZONTAL);
#ifdef _WIN32
		frame.Hide();
#endif

		// データクリップ===========================================================================
		Menu(frame, ID_VIEW_GRAPH);
		doc.SetRange(100, 200);
		frame.ClipDispRange(3);
		HS_CHECK(result.GetPage() == RESULT_CLIP_TREND);
		CHsTrendTable	clip(data, aAll, true, 100, 200, 3);
		clip.SetDateTime(frame.GetSettings().m_dateStyle);
		CTableGrid&			part	= result.GetGrid(RESULT_CLIP_TREND);
		HS_CHECK(part.GetGrid().GetNumberRows() == clip.GetRows() && SameRow(part, clip, 3, 3));

		// 表示チャンネル(.dvc)。表の列は指定の順で、重ねた分も並ぶ。データにないタグは列にしない
		TestDispCh(frame);
		CHsStringArray	aTags;
		for (const char* psz : { "C", "Z", "A", "C" })
		{
			aTags.Add(psz);
		}
		frame.SetDispTags(aTags);
		for (const int nPage : { RESULT_ALL_TREND_SEL, RESULT_CLIP_TREND_SEL, RESULT_ALL_TREND })
		{
			CTableGrid&	grid	= result.GetGrid(nPage);
			// 先頭の2列は日時と時刻
			HS_CHECK(grid.GetGrid().GetNumberCols() == 5 && Cell(grid, 0, 2) == "C" && Cell(grid, 0, 3) == "A"
				&& Cell(grid, 0, 4) == "C");
		}
		doc.SetDispTags(CHsStringArray());
		HS_CHECK(result.GetGrid(RESULT_ALL_TREND).GetGrid().GetNumberCols() == 5);

		// 履歴の .dvc は版を調べない。タグのないファイルは、何も表示せずに履歴から消す=============
		const int		nDvc	= ID_HISTORY_FIRST + HISTORY_DVC * HISTORY_MAX;
		const wxString	strOld	= ToWx(s_dir / "old.dvc");
		const wxString	strNone	= ToWx(s_dir / "empty.dvc");
		WriteFile(strNone, "[TAG]\r\n");
		s_ui.astrMessage.clear();
		Menu(frame, ID_VIEW_RESULT);
		frame.GetSettings().AddHistory(HISTORY_DVC, strOld);
		Menu(frame, nDvc);
		HS_CHECK(doc.GetDispTags().GetSize() == 1 && doc.GetDispTags().GetAt(0) == "B");
		frame.GetSettings().AddHistory(HISTORY_DVC, strNone);
		const size_t	nCount	= frame.GetSettings().GetHistory(HISTORY_DVC).size();
		Menu(frame, nDvc);
		HS_CHECK(frame.GetSettings().GetHistory(HISTORY_DVC).size() == nCount - 1
			&& frame.GetSettings().GetHistory(HISTORY_DVC)[0] == strOld);
		HS_CHECK(s_ui.astrMessage.empty() && doc.GetDispTags().GetSize() == 1);
		doc.SetDispTags(CHsStringArray());

		// 履歴の .gdl は、内容がなくても何も表示せずに読んで先頭にする-----------------------------
		const wxString	strBadGdl	= ToWx(s_dir / "bad.gdl");
		WriteFile(strBadGdl, "x");
		const CHsDispLimit	limitOld	= doc.GetDispLimit();
		CHsDispLimit	limitNoTag	= limitOld;
		limitNoTag.m_strTag.Empty();
		limitNoTag.m_nItem = 2;
		doc.SetDispLimit(limitNoTag);
		frame.GetSettings().AddHistory(HISTORY_GDL, strBadGdl);
		Menu(frame, ID_HISTORY_FIRST + HISTORY_GDL * HISTORY_MAX);
		HS_CHECK(s_ui.astrMessage.empty() && frame.GetSettings().GetHistory(HISTORY_GDL)[0] == strBadGdl
			&& doc.GetDispLimit().m_nItem == -1);
		doc.SetDispLimit(limitOld);

		// グラフの値のコピー=======================================================================
		Menu(frame, ID_VIEW_GRAPH);
		doc.SetRange(10, 700);
		Menu(frame, wxID_COPY);
		const CHsGraphValueTable	values(data, doc.GetCfg(), 10, 700, true);
		HS_CHECK(s_ui.strClip == ToWx(values.GetAllCopyText()) && s_ui.strClip.Freq('\n') == 690);
		// wxは、クリップボードへ渡すときに行末を CR LF にする(クリップボードには触れずに確かめる)
		const wxTextDataObject	object("a\nb\n");
#ifdef _WIN32
		std::vector<wchar_t>	aBuf(object.GetDataSize() / sizeof(wchar_t));
		HS_CHECK(object.GetDataHere(aBuf.data()) && wxString(aBuf.data()) == "a\r\nb\r\n");
#else
		HS_CHECK(object.GetText() == "a\nb\n");		// Linux の行末は LF
#endif
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestDelay
	// [機能]	「遅れを無視」の切替えで、文書の状態と版が変わることを確かめる
	// [引数]	frame	: メインウィンドウ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestDelay(CMainFrame& frame)
	{
		CMuFTDRDoc&	doc	= frame.GetDoc();
		HS_CHECK(!Checked(frame, ID_VIEW_IGNORE_DELAY));
		const uint64_t	nRevision	= doc.GetRevision();
		Menu(frame, ID_VIEW_IGNORE_DELAY);
		HS_CHECK(!doc.IsDelayEnabled() && Checked(frame, ID_VIEW_IGNORE_DELAY) && doc.GetRevision() != nRevision);
		Menu(frame, ID_VIEW_IGNORE_DELAY);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CaptureViews
	// [機能]	各画面とダイアログの画像を保存し、データ選択の画面の試験をする
	// [引数]	frame	: メインウィンドウ
	// [戻値]	なし
	// [備考]	--png の指定がなければ、試験も含めて何もしない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void CaptureViews(CMainFrame& frame)
	{
		if (g_strHsTestPng.empty())
		{
			return;
		}
		CGraphView&	graph	= frame.GetGraph();
		ShowOffscreen(frame);
		// 情報、結果、グラフの画面-----------------------------------------------------------------
		Menu(frame, ID_VIEW_INFO);
		frame.GetInfo().SelectPage(INFO_FILE);
		CaptureOffscreen(frame, "info1");
		frame.GetInfo().SelectPage(INFO_CHANNEL);
		CaptureOffscreen(frame, "info2");
		Menu(frame, ID_VIEW_RESULT);
		frame.GetResult().SelectPage(RESULT_ALL_TREND);
		CaptureOffscreen(frame, "result_trend");
		Menu(frame, ID_VIEW_GRAPH);
		frame.GetDoc().SetRange(0, 3000);
		frame.GetDoc().GetLines().RemoveAll();
		frame.GetDoc().GetLines().Add(500);
		frame.GetDoc().GetLines().Add(2200);
		frame.GetDoc().NotifyLines();
		// 読み取り線と吹き出しを出したグラフ
		const wxPoint	pt	= LinePoint(graph, 2200, graph.GetLayout().rcPlot.height / 3);
		Mouse(graph, wxEVT_MOTION, pt.x, pt.y);
		Key(graph, WXK_SPACE);
		CaptureOffscreen(frame, "graph");
		// 各ダイアログ-----------------------------------------------------------------------------
		{
			CJumpDlg	dlg(&frame, 3, -100);
			CaptureOffscreen(dlg, "dlg_jump");
		}
		{
			const CNumberDlg::SField	aField[]	=
			{
				{ "オフセット(データNo.)", 0, -10, 10 }, { "追加範囲(データNo.、0で最後まで)", 0, 0, 10000 },
				{ "追加間隔(データNo.)", 1, 1, 10000 },
			};
			CNumberDlg	dlg(&frame, "複数データ読取り間隔設定", aField, 3);
			CaptureOffscreen(dlg, "dlg_addmulti");
		}
		{
			const CNumberDlg::SField	field	= { "トレンドステップ(データNo.)", 1, 1, 10000 };
			CNumberDlg	dlg(&frame, "データクリップ条件設定（表示範囲をクリップ処理）", &field, 1);
			CaptureOffscreen(dlg, "dlg_clip");
		}
		{
			CSelectTagDlg	dlg(&frame, frame.GetDoc().GetData(), 0, true);
			dlg.Maximize(false);
			CaptureOffscreen(dlg, "dlg_selecttag");
		}
		TestSelectTagDlg(frame);
#ifdef _WIN32
		frame.Hide();
#endif
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestLarge
	// [機能]	92012点 x 52ch の表の表示とスクロール、読み取り線が多いときの時間を測る
	// [引数]	frame	: メインウィンドウ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestLarge(CMainFrame& frame)
	{
		const wxString	strFile	= MakeTmd("large", 52, 92012);
		frame.OpenFile(strFile);
		Menu(frame, ID_VIEW_RESULT);
		frame.GetResult().SelectPage(RESULT_ALL_TREND);
		ShowOffscreen(frame);
		CTableGrid&	trend	= frame.GetResult().GetGrid(RESULT_ALL_TREND);
		wxGrid&		grid	= trend.GetGrid();
		HS_CHECK(grid.GetNumberRows() == 92015 && grid.GetNumberCols() == 53);

		// 表の表示---------------------------------------------------------------------------------
		wxStopWatch	watch;
		frame.GetResult().UpdatePage(RESULT_ALL_TREND);
		grid.Update();
		const double	dShow	= watch.TimeInMicro().ToDouble() / 1000.0;
		double			dMax	= 0.0;
		// 表のスクロール---------------------------------------------------------------------------
		for (const int nRow : { 1000, 50000, 92014, 3, 46000 })
		{
			watch.Start();
			grid.MakeCellVisible(nRow, 0);
			grid.ForceRefresh();
			Pump();
			grid.Update();
			dMax = std::max(dMax, watch.TimeInMicro().ToDouble() / 1000.0);
			HS_CHECK(grid.IsVisible(nRow, 1, false));
		}
		std::printf("table 92012x52: setup+draw %.1f ms, scroll+draw max %.1f ms\n", dShow, dMax);
		HS_CHECK(dShow < 2000.0 && dMax < 1000.0);
		grid.MakeCellVisible(92014, 0);
		CaptureOffscreen(frame, "result_large");

		// グラフの重ね描き-------------------------------------------------------------------------
		Menu(frame, ID_VIEW_GRAPH);
		SetSeries(frame);
		frame.GetGraph().EnsureBitmap();
		watch.Start();
		for (int i = 0; i < 10; ++i)
		{
			frame.GetGraph().Refresh(false);
			frame.GetGraph().Update();
		}
		std::printf("graph overlay repaint %.1f ms\n", watch.TimeInMicro().ToDouble() / 10000.0);

		// 全点に読み取り線(読み取り表は列が多くなる)-----------------------------------------------
		frame.GetDoc().GetLines().Add(0);
		frame.GetDoc().NotifyLines();
		watch.Start();
		HS_CHECK(frame.AddMultiLines(0, 0, 1));
		std::printf("add 92011 lines and read table %ld ms\n", watch.Time());
		watch.Start();
		frame.GetGraph().Refresh(false);
		frame.GetGraph().Update();
		std::printf("graph with 92011 lines %ld ms\n", watch.Time());
		HS_CHECK(frame.GetResult().GetGrid(RESULT_READ_LINE).GetGrid().GetNumberCols() == 92015);
		// 線が多い中でのクリック-------------------------------------------------------------------
		watch.Start();
		const wxPoint	pt	= LinePoint(frame.GetGraph(), 0, 50);
		Mouse(frame.GetGraph(), wxEVT_LEFT_DOWN, pt.x, pt.y);
		Mouse(frame.GetGraph(), wxEVT_LEFT_UP, pt.x, pt.y);
		std::printf("click among 92012 lines %ld ms\n", watch.Time());
		s_ui.bShift = true;
		Menu(frame, ID_LINE_DELETE_ALL);
		s_ui.bShift = false;
#ifdef _WIN32
		frame.Hide();
#endif
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CheckCleared
	// [機能]	旧版と同じく、読込の前に前のデータが消えていることを確かめる。失敗や中止でも戻らない
	// [引数]	frame	: メインウィンドウ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void CheckCleared(CMainFrame& frame)
	{
		const CMuFTDRDoc&	doc	= frame.GetDoc();
		HS_CHECK(!doc.HasData() && doc.GetPath().IsEmpty() && frame.GetView() == VIEW_INFO);
		HS_CHECK(doc.GetLines().GetSize() == 0 && doc.GetClipEnd() == 0);
		HS_CHECK(!Enabled(frame, ID_VIEW_GRAPH) && !Enabled(frame, ID_VIEW_RESULT) && !Enabled(frame, ID_FILE_REOPEN));
		// グラフ設定、表示制限、表示チャンネルは残る
		HS_CHECK(doc.GetDispTags().GetSize() == 1 && doc.GetDispLimit().m_bEnable);
		HS_CHECK(doc.GetCfg()[1].m_dTo == 1234.0);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	PrepareState
	// [機能]	データを開いて、設定、読み取り線、クリップ、表示チャンネル、表示制限を付ける
	// [引数]	frame	: メインウィンドウ
	//			strData	: 開くデータ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void PrepareState(CMainFrame& frame, const wxString& strData)
	{
		s_ui.bCancelLoad = false;
		HS_CHECK(frame.OpenFile(strData));
		CMuFTDRDoc&	doc	= frame.GetDoc();
		CHsLineChartCfgArray	cfg	= doc.GetCfg();
		cfg[1].m_dTo = 1234.0;
		doc.ApplyCfg(cfg);
		doc.GetLines().Add(10);
		doc.NotifyLines();
		doc.ClipData(0, 10, 1);
		CHsStringArray	aTags;
		aTags.Add("B");
		doc.SetDispTags(aTags);
		CHsDispLimit	limit	= doc.GetDispLimit();
		limit.m_bEnable = true;
		doc.SetDispLimit(limit);
		s_ui.astrMessage.clear();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestProgressWindow
	// [機能]	時間のかかる処理が旧版の形の進捗の窓を出し、「中止」で止まることを確かめる
	// [引数]	frame	: メインウィンドウ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestProgressWindow(CMainFrame& frame)
	{
		ShowOffscreen(frame);		// 表示中の窓が操作できなくなる
		CProgressBox	progress(&frame, wxString::FromUTF8("題名"), wxString::FromUTF8("状況の文"), &CUiHost::OnLoadProgress);
		// 題名の一致する表示中の窓を探す
		const auto	FindBox	= []() -> wxWindow*
		{
			for (wxWindow* pTop : wxTopLevelWindows)
			{
				if (pTop->IsShown() && pTop->GetLabel() == wxString::FromUTF8("題名"))
				{
					return pTop;
				}
			}
			return nullptr;
		};
		// 出るまでの時間と表示の内容---------------------------------------------------------------
		HS_CHECK(progress.OnProgress(0, 1000) && !FindBox());		// すぐには出さない
		wxMilliSleep(150);
		HS_CHECK(progress.OnProgress(250, 1000));
		wxWindow*	pBox	= FindBox();
		HS_CHECK(pBox);
		if (!pBox)
		{
			return;
		}
		wxString	strTexts;
		for (const wxWindow* pChild : pBox->GetChildren())
		{
			strTexts += pChild->GetLabel() + "\n";
		}
		HS_CHECK(strTexts.Contains(wxString::FromUTF8("経過時間 : ")) && strTexts.Contains("(25%)")
			&& strTexts.Contains(wxString::FromUTF8("状況の文")) && strTexts.Contains("250 / 1000 (25%)")
			&& strTexts.Contains(wxString::FromUTF8("中止")));
		HS_CHECK(!frame.IsEnabled());
		// 中止-------------------------------------------------------------------------------------
		wxCommandEvent	event(wxEVT_BUTTON, wxID_CANCEL);
		pBox->FindWindow(wxID_CANCEL)->GetEventHandler()->ProcessEvent(event);
		HS_CHECK(!progress.OnProgress(300, 1000));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestLoadFailures
	// [機能]	開く失敗と中止の後の状態、壊れたデータ、短いデータ、ドロップを確かめる
	// [引数]	frame	: メインウィンドウ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestLoadFailures(CMainFrame& frame)
	{
		// ないファイル-----------------------------------------------------------------------------
		const wxString	strData	= MakeTmd("fail", 3, 20000);
		PrepareState(frame, strData);
		const wxString	strTitle	= frame.GetTitle();
		HS_CHECK(!frame.OpenFile(ToWx(s_dir / "none.tmd")) && s_ui.astrMessage.size() == 1);
		CheckCleared(frame);
		HS_CHECK(strTitle != frame.GetTitle() && frame.GetTitle() == wxString::FromUTF8("無題 - MuFTDR2"));		// 題名は「無題」に戻る
		HS_CHECK(s_ui.astrMessage[0].StartsWith(wxString::FromUTF8("開こうとしたファイルが存在しません")));

		// 読込の中止-------------------------------------------------------------------------------
		PrepareState(frame, strData);
		s_ui.bCancelLoad = true;
		// 開いているファイルは読み直さないので、別のファイルで中止する
		HS_CHECK(!frame.OpenFile(MakeTmd("cancel", 3, 20000)) && s_ui.astrMessage.size() == 1);
		s_ui.bCancelLoad = false;
		CheckCleared(frame);

		// 開けなかったデータは履歴から消す---------------------------------------------------------
		const wxString	strBroken	= ToWx(s_dir / "broken.tmd");
		WriteFile(strBroken, "x");
		frame.GetSettings().AddHistory(HISTORY_DATA, strBroken);
		s_ui.astrMessage.clear();
		Menu(frame, ID_HISTORY_FIRST);
		HS_CHECK(s_ui.astrMessage.size() == 1 && frame.GetSettings().GetHistory(HISTORY_DATA)[0] != strBroken);
		frame.GetDoc().SetDispTags(CHsStringArray());

		// 短いデータは、読めた分を開いて知らせる---------------------------------------------------
		const wxString	strShort	= MakeTmd("short", 3, 100);
		const fs::path	path(strShort.ToStdWstring());
		fs::resize_file(path, fs::file_size(path) - 60);
		s_ui.astrMessage.clear();
		frame.OpenFile(strShort);
		HS_CHECK(s_ui.astrMessage.size() == 1 && s_ui.astrMessage[0].Contains("90")
			&& frame.GetDoc().GetData().GetSteps() == 90);
		HS_CHECK(Lines(frame).empty() && frame.GetDoc().GetClipEnd() == 0);

		// ドロップ---------------------------------------------------------------------------------
		wxFileDropTarget*	pTarget	= static_cast<wxFileDropTarget*>(frame.GetDropTarget());
		wxArrayString		astrFile;
		astrFile.Add(MakeTmd("drop", 3, 50));
		HS_CHECK(pTarget && pTarget->OnDropFiles(0, 0, astrFile));
		Pump();
		HS_CHECK(frame.GetDoc().GetData().GetSteps() == 50);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestDropInDialog
	// [機能]	画面を開いている間に、ドロップや2つ目の起動でファイルを渡されても、データを入れ替えないことを確かめる
	// [引数]	frame	: メインウィンドウ
	// [戻値]	なし
	// [備考]	Windowsは、無効な窓にもドロップを届ける。wxWidgetsの画面と、Windowsの標準の画面
	//			(メッセージ、ファイル選択など)では、窓を無効にする仕組みが違うので、両方で確かめる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestDropInDialog(CMainFrame& frame)
	{
		// 隠れた窓は、画面を開いても無効にならないので、画面の外に表示する
		frame.Move(-30000, -30000);
		frame.ShowWithoutActivating();
		Pump();
		HS_CHECK(frame.OpenFile(MakeTmd("under", 3, 100)));
		wxArrayString	astrFile;
		astrFile.Add(MakeTmd("over", 4, 50));
		bool			bRan	= false;	// 渡した後の処理まで進んだ
		const auto	Give	= [&frame, &astrFile, &bRan]
		{
			static_cast<wxFileDropTarget*>(frame.GetDropTarget())->OnDropFiles(0, 0, astrFile);
			frame.CallAfter([&frame, &astrFile, &bRan]
			{
				frame.OpenFromOtherInstance(astrFile[0]);
				bRan = true;
			});
		};
		const auto	IsKept	= [&frame] { return frame.GetDoc().GetData().GetChannels() == 3; };

		// wxWidgetsの画面(設定など)----------------------------------------------------------------
		{
			wxDialog	dlg(&frame, wxID_ANY, "modal");
			bool		bKept	= false;
			bool		bActive	= false;
			dlg.CallAfter([&]
			{
				Give();
				Pump();
				bKept = bRan && HsPlatformIsBlocked(frame) && IsKept();
				// 無効な本体ではなく、開いている画面でキーが使える
#ifdef _WIN32
				bActive = ::GetActiveWindow() == static_cast<HWND>(dlg.GetHandle());
#else
				bActive = true;		// 仮想の画面にはウィンドウマネージャーがなく、調べられない
#endif
				dlg.EndModal(wxID_OK);
			});
			HS_CHECK(dlg.ShowModal() == wxID_OK);
			HS_CHECK(bKept);
			HS_CHECK(bActive);
		}
		// Windowsの標準の画面(メッセージ、ファイル選択など)----------------------------------------
		HS_CHECK(frame.OpenFile(MakeTmd("under", 3, 100)));
		{
#ifdef _WIN32
			const HWND	hFrame	= static_cast<HWND>(frame.GetHandle());
#endif
			wxTimer		timer;
			int			nTick	= 0;
			bool		bKept	= false;
			bRan = false;
			timer.Bind(wxEVT_TIMER, [&](wxTimerEvent&)
			{
				if (++nTick == 1)
				{
					Give();
				}
				else if (nTick == 2)
				{
					bKept = bRan && HsPlatformIsBlocked(frame) && IsKept();
				}
				else
				{
					// メッセージを閉じる
#ifdef _WIN32
					::PostMessageW(::GetWindow(hFrame, GW_ENABLEDPOPUP), WM_CLOSE, 0, 0);
#else
					HsTestCloseNative();
#endif
				}
			});
			timer.Start(100);
			wxMessageBox("modal", "MuFTDR2", wxOK, &frame);
			timer.Stop();
			HS_CHECK(bKept);
		}
		// 閉じた後は開ける-------------------------------------------------------------------------
		Pump();
		HS_CHECK(IsKept());
		Give();
		Pump();
		HS_CHECK(frame.GetDoc().GetData().GetChannels() == 4);
#ifdef _WIN32
		frame.Hide();
#endif
	}

#ifndef _WIN32
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SendFromProcess
	// [機能]	この試験のプログラムを別に起動して、ファイルを渡させる
	// [引数]	strKey	: 起動の識別のキー
	//			strFile	: 渡すファイル
	// [戻値]	true:渡せた
	// [備考]	最大で10秒待つ
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool SendFromProcess(const wxString& strKey, const wxString& strFile)
	{
		class CWait : public wxProcess
		{
		public:
			void OnTerminate(int, int nStatus) override	{ nResult = nStatus;	}
			int	nResult	= -1;		// 終了コード。終わるまで -1
		};
		CWait			process;
		const wxString	strExe	= wxStandardPaths::Get().GetExecutablePath();
		const wxString	strSend	= "--send";
		const wchar_t*	argv[]	= { strExe.wc_str(), strSend.wc_str(), strKey.wc_str(), strFile.wc_str(), nullptr };
		if (wxExecute(argv, wxEXEC_ASYNC, &process) <= 0)
		{
			return false;
		}
		for (int i = 0; i < 1000 && process.nResult < 0; ++i)
		{
			wxMilliSleep(10);
			Pump();
		}
		return process.nResult == 0;
	}
#endif

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestSingleInstance
	// [機能]	2つ目の起動が、先の起動にファイルを渡せることを確かめる
	// [引数]	frame	: メインウィンドウ
	// [戻値]	なし
	// [備考]	識別名は起動のたびに作り直すので、同じキーから同じ名前ができる必要がある。
	//			長いキー(深いフォルダーのEXEなど)でも確かめる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestSingleInstance(CMainFrame& frame)
	{
		int	nChannels	= 2;
		for (const size_t nLength : { size_t(20), size_t(150), size_t(400) })
		{
			const wxString		strKey	= "C:\\MuFTDR2-Test\\" + wxString('A', nLength) + "\\MuFTDR2.exe|";
			CHsSingleInstance	first(strKey);
			HS_CHECK(!first.SendToRunning(wxString()));		// 先の起動はない
			first.Listen(frame);
			// 同じキーの起動は、ファイルを渡せる---------------------------------------------------
			++nChannels;
			const std::string	strName	= "single" + std::to_string(nChannels);
			const wxString		strFile	= MakeTmd(strName.c_str(), nChannels, 50);
			CHsSingleInstance	second(strKey.Upper());		// 大文字と小文字は区別しない
#ifdef _WIN32
			HS_CHECK(second.SendToRunning(strFile));
#else
			HS_CHECK(SendFromProcess(strKey.Upper(), strFile));		// 1つのプロセスの中では、ソケットの応答を待てない
#endif
			Pump();
			HS_CHECK(frame.GetDoc().GetData().GetChannels() == nChannels);
			// 長さが同じでも、違うキーの起動は、別のアプリとして扱う-------------------------------
			CHsSingleInstance	other("D" + strKey.Mid(1));
			HS_CHECK(!other.SendToRunning(strFile));		// 識別名が違うので、接続しない
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestLegacy
	// [機能]	旧版に合わせた操作と表示(履歴の項目、読み直し、コピーしてから開く、ツールバー、
	//			2面の切替え、ヘルプと情報の画面)を確かめる
	// [引数]	frame	: メインウィンドウ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestLegacy(CMainFrame& frame)
	{
		CMuFTDRDoc&		doc		= frame.GetDoc();
		const wxString	strData	= MakeTmd("legacy", 3, 1000);
		s_ui.astrMessage.clear();

		// 履歴がなければ灰色の項目。番号は「&1 」--------------------------------------------------
		const wxMenuItem*	pEmpty	= frame.GetMenuBar()->FindItem(ID_HISTORY_EMPTY);
		HS_CHECK(pEmpty && !pEmpty->IsEnabled());
		HS_CHECK(frame.OpenFile(strData));
		const wxMenuItem*	pFirst	= frame.GetMenuBar()->FindItem(ID_HISTORY_FIRST);
		HS_CHECK(pFirst && pFirst->GetItemLabel().StartsWith("&1 "));

		// 開いているファイルは読み直さない---------------------------------------------------------
		doc.GetLines().Add(10);
		HS_CHECK(frame.OpenFile(strData) && Lines(frame).size() == 1);
		frame.OpenFromOtherInstance(strData);
		HS_CHECK(Lines(frame).size() == 1);
		// Force Reload なら、2つ目の起動から渡されたときだけ読み直す
		frame.GetSettings().m_bForceReload = true;
		frame.OpenFromOtherInstance(strData);
		HS_CHECK(doc.HasData() && Lines(frame).empty());
		frame.GetSettings().m_bForceReload = false;
		// 無効な画面(モーダルの設定を開いている間)は入れ替えない-----------------------------------
		const wxString	strOther	= MakeTmd("legacy2", 4, 100);
		frame.Disable();
		frame.OpenFromOtherInstance(strOther);
		frame.Enable();
		HS_CHECK(doc.GetData().GetChannels() == 3);
		frame.OpenFromOtherInstance(strOther);
		HS_CHECK(doc.GetData().GetChannels() == 4);

		// コピーしてから開く。パスは元のまま=======================================================
		HS_CHECK(!Checked(frame, ID_FORCE_COPY));
		Menu(frame, ID_FORCE_COPY);
		HS_CHECK(Checked(frame, ID_FORCE_COPY));
		HS_CHECK(frame.OpenFile(strData) && ToWx(doc.GetPath()) == strData && doc.GetData().GetSteps() == 1000);
		Menu(frame, ID_FORCE_COPY);
		// ほかが書き込み用に開いているファイルは、複写を読む---------------------------------------
		doc.Clear();
		{
			std::FILE*	fp	= _wfsopen(strData.wc_str(), L"r+b", _SH_DENYNO);
			HS_CHECK(fp != nullptr);
			HS_CHECK(frame.OpenFile(strData) && ToWx(doc.GetPath()) == strData && doc.GetData().GetSteps() == 1000);
			if (fp)
			{
				std::fclose(fp);
			}
		}
		HS_CHECK(s_ui.astrMessage.empty());

		// ツールバー、ステータスバー===============================================================
		HS_CHECK(frame.GetToolBar() && frame.GetToolBar()->FindById(ID_VIEW_GRAPH));
		HS_CHECK(Checked(frame, ID_VIEW_TOOLBAR) && Checked(frame, ID_VIEW_STATUSBAR));
		Menu(frame, ID_VIEW_TOOLBAR);
		Menu(frame, ID_VIEW_STATUSBAR);
		HS_CHECK(!Checked(frame, ID_VIEW_TOOLBAR) && !Checked(frame, ID_VIEW_STATUSBAR));
		Menu(frame, ID_VIEW_TOOLBAR);
		Menu(frame, ID_VIEW_STATUSBAR);
		const wxStatusBar&	status	= *frame.GetStatusBar();
		HS_CHECK(status.GetFieldsCount() == STATUS_FIELDS && !status.GetStatusText(STATUS_DATE).empty()
			&& !status.GetStatusText(STATUS_TIME).empty());

		// 表示中の画面に印が付く-------------------------------------------------------------------
		Menu(frame, ID_VIEW_GRAPH);
		HS_CHECK(Checked(frame, ID_VIEW_GRAPH) && !Checked(frame, ID_VIEW_INFO));
		HS_CHECK(!Checked(frame, ID_INTEG_OPEN));
		// F6 は2面の操作する面を替える-------------------------------------------------------------
		Menu(frame, ID_VIEW_GRAPH_DUAL);
		const int	nActive	= doc.GetActiveGraph();
		Menu(frame, ID_NEXT_PANE);
		HS_CHECK(doc.GetActiveGraph() != nActive);

		// ヘルプは help/index.html、なければ <EXE名>.pdf。どちらもなければ知らせる-------------------
		wxFileName	help(wxFileName(wxStandardPaths::Get().GetExecutablePath()).GetPath(), "index.html");
		help.AppendDir("help");
		wxFileName	pdf(wxStandardPaths::Get().GetExecutablePath());
		pdf.SetExt("pdf");
		Menu(frame, ID_HELP_MANUAL);
		HS_CHECK(s_ui.astrMessage.size() == 1 && s_ui.astrMessage[0].Contains(help.GetFullPath()) && s_ui.strOpen.empty());
		s_ui.astrMessage.clear();
		HS_CHECK(wxFile().Create(pdf.GetFullPath(), true));
		Menu(frame, ID_HELP_MANUAL);
		HS_CHECK(s_ui.astrMessage.empty() && s_ui.strOpen == pdf.GetFullPath());
		HS_CHECK(help.Mkdir() && wxFile().Create(help.GetFullPath(), true));
		Menu(frame, ID_HELP_MANUAL);
		HS_CHECK(s_ui.astrMessage.empty() && s_ui.strOpen == help.GetFullPath());
		wxRemoveFile(pdf.GetFullPath());
		wxRemoveFile(help.GetFullPath());
		wxRmdir(help.GetPath());
		Menu(frame, wxID_ABOUT);
		HS_CHECK(s_ui.strDialog == wxString::FromUTF8("バージョン情報"));
		Menu(frame, ID_PLUGIN_INFO);
		HS_CHECK(s_ui.strDialog == wxString::FromUTF8("プラグイン情報") && s_ui.nListItems == HS_PLUGIN_COUNT);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestLegacySettings
	// [機能]	単一起動などの設定が、旧版と同じ書式で保たれることを確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestLegacySettings()
	{
		const wxString	strIni	= ToWx(s_dir / "legacy.ini");
		{
			CAppSettings	settings(strIni);
			HS_CHECK(settings.m_bSingle && !settings.m_bForceReload && !settings.m_bDebug);
			settings.m_bSingle		= false;
			settings.m_nLoadFilter	= 2;
			HS_CHECK(settings.Save());
		}
		const std::string	strText	= ReadFile(strIni);
		HS_CHECK(strText.find("Single=OFF") != std::string::npos && strText.find("Force Reload=OFF") != std::string::npos);
		CAppSettings	again(strIni);
		HS_CHECK(!again.m_bSingle && again.m_nLoadFilter == 2);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestIniEncoding
	// [機能]	新規のINIは Shift_JIS、既存の UTF-8 は UTF-8 のままで、表せないパスの項目だけを
	//			書かないことを確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestIniEncoding()
	{
		const wxString	strIni	= ToWx(s_dir / "enc.ini");
		const wxString	strJa	= wxString::FromUTF8("C:\\データ\\a.cfg");
		const wxString	strBad	= wxString::FromUTF8("C:\\x\xF0\x9F\x98\x80\\b.cfg");		// Shift_JIS にない文字
		{
			CAppSettings	settings(strIni);
			settings.m_strLastLoad = wxString::FromUTF8("C:\\old");
			settings.AddHistory(HISTORY_CFG, strJa);
		}
		const std::string	strFirst	= ReadFile(strIni);
		HS_CHECK(strFirst.compare(0, 3, "\xEF\xBB\xBF") != 0);
		HS_CHECK(strFirst.find("\x83\x66\x81\x5B\x83\x5E") != std::string::npos);		// Shift_JIS の「データ」
		{
			CAppSettings	settings(strIni);
			settings.m_strLastLoad = strBad;
			settings.AddHistory(HISTORY_CFG, strBad);
			settings.m_nFontSize = 130;
			HS_CHECK(settings.Save());
		}
		CAppSettings	again(strIni);
		HS_CHECK(again.m_nFontSize == 130 && again.m_strLastLoad.empty());
		HS_CHECK(again.GetHistory(HISTORY_CFG).size() == 1 && again.GetHistory(HISTORY_CFG)[0] == strJa);

		// 既にある UTF-8 のファイルは UTF-8 のまま-------------------------------------------------
		WriteFile(strIni, "\xEF\xBB\xBF[Path]\r\nLast Save=x\r\n");
		CAppSettings	utf8(strIni);
		utf8.AddHistory(HISTORY_CFG, strBad);
		CAppSettings	check(strIni);
		HS_CHECK(ReadFile(strIni).compare(0, 3, "\xEF\xBB\xBF") == 0 && check.GetHistory(HISTORY_CFG)[0] == strBad);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestSpectrumSettings
	// [機能]	スペクトルの図の書式の INI の読み書きを確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestSpectrumSettings()
	{
		const wxString	strIni	= ToWx(s_dir / "spectrum.ini");
		const auto		Default	= [](const SSpectrumPictureStyle& style)
		{
			return style.fontValue.strFace.IsEmpty() && style.fontValue.nHeight == 90 && style.fontValue.nWeight == 400
				&& style.fontValue.byItalic == 0 && style.fontLabel.nHeight == 90 && style.fontLegend.nHeight == 90
				&& style.fontCaption.nHeight == 90 && style.dLineWidth == 0.75 && style.dFrameWidth == 0.75
				&& style.dGridWidth == 0.75;
		};
		{
			CAppSettings	settings(strIni);
			HS_CHECK(Default(settings.m_spectrumPic));
			settings.m_spectrumPic.fontValue.strFace	= "Arial";
			settings.m_spectrumPic.fontValue.nHeight	= 140;
			settings.m_spectrumPic.fontLabel.nWeight	= 700;
			settings.m_spectrumPic.fontLabel.byItalic	= 255;
			settings.m_spectrumPic.fontLegend.nHeight	= 110;
			settings.m_spectrumPic.fontCaption.nHeight	= 80;
			settings.m_spectrumPic.dLineWidth			= 2.5;
			settings.m_spectrumPic.dFrameWidth			= 1.5;
			settings.m_spectrumPic.dGridWidth			= 0.25;
			HS_CHECK(settings.Save());
		}
		HS_CHECK(ReadFile(strIni).find("[Spectrum Picture]") != std::string::npos);
		{
			const CAppSettings	settings(strIni);
			const SSpectrumPictureStyle&	style	= settings.m_spectrumPic;
			HS_CHECK(style.fontValue.strFace.Compare("Arial") == 0 && style.fontValue.nHeight == 140
				&& style.fontLabel.nWeight == 700 && style.fontLabel.byItalic != 0 && style.dLineWidth == 2.5 && style.fontLegend.nHeight == 110
				&& style.fontCaption.nHeight == 80 && style.dFrameWidth == 1.5 && style.dGridWidth == 0.25);
		}
		// 壊れた値と範囲外の値は既定
		for (const char* pszWidth : { "abc", "0.1", "11", "nan", "-1" })
		{
			WriteFile(strIni, (std::string("[Spectrum Picture]\r\nValueSize=5\r\nValueWeight=0\r\nValueItalic=x\r\n"
				"LabelSize=abc\r\nLegendSize=2000\r\nLineWidth=") + pszWidth + "\r\nFrameWidth=" + pszWidth
				+ "\r\nGridWidth=" + pszWidth + "\r\n").c_str());
			const CAppSettings	settings(strIni);
			HS_CHECK(Default(settings.m_spectrumPic));
		}
		// INI を使わなければ読み書きしない
		CAppSettings	none{ wxString() };
		HS_CHECK(Default(none.m_spectrumPic) && !none.Save());
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestDateTimeSettings
	// [機能]	[DateTime] の読み方と既定値の書込み、利用者の値を変えないこと、Table=0 の表を確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestDateTimeSettings()
	{
		const wxString	strIni	= ToWx(s_dir / "date.ini");
		// ないキーは既定値で書く-------------------------------------------------------------------
		{
			CAppSettings	settings(strIni);
			HS_CHECK(settings.m_strTimeZone == "+09:00" && settings.m_dateStyle.m_bTable
				&& settings.m_dateStyle.m_nSubSecond == 0 && settings.m_dateStyle.m_strFormat == "%Y/%m/%d %H:%M:%S");
			HS_CHECK(settings.Save());
		}
		const std::string	strText	= ReadFile(strIni);
		HS_CHECK(strText.find("[DateTime]") != std::string::npos && strText.find("TimeZone=+09:00") != std::string::npos
			&& strText.find("Format=YYYY/MM/DD HH:MM:SS") != std::string::npos
			&& strText.find("SubSecond=0") != std::string::npos && strText.find("Table=1") != std::string::npos);
		// 書いた値を読み、保存しても変えない。使えない値は既定-------------------------------------
		WriteFile(strIni, "[DateTime]\r\nTimeZone=utc\r\nFormat=HH:MM\r\nSubSecond=auto\r\nTable=0\r\n");
		{
			CAppSettings	settings(strIni);
			HS_CHECK(settings.m_strTimeZone == "utc" && !settings.m_dateStyle.m_bTable
				&& settings.m_dateStyle.m_nSubSecond == CHsDateTimeStyle::SUBSEC_AUTO
				&& settings.m_dateStyle.m_strFormat == "%H:%M");
			HS_CHECK(settings.Save());
		}
		WriteFile(strIni, "[DateTime]\r\nTimeZone=JST\r\nFormat=xyz\r\nSubSecond=9\r\n");
		{
			CAppSettings	settings(strIni);
			HS_CHECK(settings.m_strTimeZone == "+09:00" && settings.m_dateStyle.m_nSubSecond == 0
				&& settings.m_dateStyle.m_strFormat == "%Y/%m/%d %H:%M:%S");
			HS_CHECK(settings.Save());
		}
		const std::string	strUser	= ReadFile(strIni);
		HS_CHECK(strUser.find("TimeZone=JST") != std::string::npos && strUser.find("Format=xyz") != std::string::npos
			&& strUser.find("SubSecond=9") != std::string::npos && strUser.find("Table=1") != std::string::npos);
		// Table=0 は、開始日時があるデータでも今までの表-------------------------------------------
		WriteFile(strIni, "[DateTime]\r\nTable=0\r\n");
		CMainFrame*	pFrame	= new CMainFrame(strIni);
		HsTestShow(*pFrame);
		pFrame->OpenFile(MakeTmd("date", 3, 100));
		pFrame->GetDoc().EditFileInfo(EHsFileItem::StartTime, "2024/01/02-03:04:05");
		Menu(*pFrame, ID_VIEW_RESULT);
		pFrame->GetResult().SelectPage(RESULT_ALL_TREND);
		CTableGrid&	trend	= pFrame->GetResult().GetGrid(RESULT_ALL_TREND);
		HS_CHECK(HsHasDateTime(pFrame->GetDoc().GetData()) && trend.GetGrid().GetNumberCols() == 4
			&& Cell(trend, 1, 0) == wxString::FromUTF8("時間"));
		pFrame->Destroy();
		Pump();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestSettings
	// [機能]	設定の保存と復元、履歴の上限と重複、画面外の位置、書けない設定ファイルを確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestSettings()
	{
		const wxString	strIni		= ToWx(s_dir / "s.ini");
		const wxString	strData		= MakeTmd("ini", 3, 100);
		// 終了時の保存=============================================================================
		{
			CMainFrame*	pFrame	= new CMainFrame(strIni);
		HsTestShow(*pFrame);
			pFrame->SetSize(wxRect(120, 80, 800, 500));
			pFrame->OpenFile(strData);
			Menu(*pFrame, ID_VIEW_RESULT);
			Menu(*pFrame, ID_VIEW_HORIZONTAL);
			pFrame->GetSettings().m_nFontSize = 120;
			pFrame->Close(true);		// 保存は終了時
			Pump();
		}
		// 保存内容と、履歴の上限===================================================================
		{
			CAppSettings	settings(strIni);
			wxRect			rect;
			bool			bMax	= true;
			HS_CHECK(!settings.m_bHorizontal && settings.m_nFontSize == 120);
			HS_CHECK(settings.GetWindowPos(rect, bMax) && !bMax && rect == wxRect(120, 80, 800, 500));
			HS_CHECK(settings.GetHistory(HISTORY_DATA).size() == 1 && settings.GetHistory(HISTORY_DATA)[0] == strData);
			HS_CHECK(!settings.m_strLastLoad.empty());
			for (int i = 0; i < 20; ++i)
			{
				settings.AddHistory(HISTORY_CFG, wxString::Format("C:\\x;%d.cfg", i));
			}
			settings.AddHistory(HISTORY_CFG, "c:\\X;5.CFG");
			CAppSettings	again(strIni);
			HS_CHECK(again.GetHistory(HISTORY_CFG).size() == 16 && again.GetHistory(HISTORY_CFG)[0] == "c:\\X;5.CFG");
			settings.SetWindowPos(wxRect(-30000, -30000, 500, 400), false);
			settings.Save();
		}
		// 次の起動での復元=========================================================================
		{
			CMainFrame*	pFrame	= new CMainFrame(strIni);
		HsTestShow(*pFrame);
			HS_CHECK(pFrame->GetPosition().x > -20000);		// 画面の外には戻さない
			HS_CHECK(pFrame->GetMenuBar()->FindItem(ID_HISTORY_FIRST) != nullptr);
			Menu(*pFrame, ID_HISTORY_FIRST);				// 履歴から開く
			HS_CHECK(pFrame->GetDoc().HasData());
			Menu(*pFrame, ID_VIEW_GRAPH);
			s_ui.astrMessage.clear();
			Menu(*pFrame, ID_HISTORY_FIRST + HISTORY_CFG * HISTORY_MAX);	// ないファイルは履歴から消す
			HS_CHECK(s_ui.astrMessage.empty() && pFrame->GetSettings().GetHistory(HISTORY_CFG).size() == 15);
			pFrame->Destroy();
			Pump();
		}
		// 書けない場所でも動く=====================================================================
		{
			const wxString	strBad	= ToWx(s_dir);		// フォルダーは書けない
			CMainFrame*		pFrame	= new CMainFrame(strBad);
		HsTestShow(*pFrame);
			s_ui.astrMessage.clear();
			pFrame->OpenFile(strData);
			HS_CHECK(pFrame->GetDoc().HasData() && s_ui.astrMessage.empty());
			HS_CHECK(!pFrame->GetSettings().Save());
			pFrame->Close(true);
			Pump();
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	RunTests
	// [機能]	一時フォルダーにデータを作り、全部の試験を順に実行する
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void RunTests()
	{
		// 一時フォルダーとデータの用意-------------------------------------------------------------
		s_dir = fs::temp_directory_path() / HsTestTempName(u8"hs_ui_");
		fs::remove_all(s_dir);
		fs::create_directories(s_dir);
		const wxString	strFile	= MakeTmd("main", 3, 10000);
		{
			// 開始日時を付ける
			const fs::path	path(strFile.ToStdWstring());
			std::FILE*		fp	= nullptr;
			if (_wfopen_s(&fp, path.c_str(), L"r+b") == 0 && fp)
			{
				std::fseek(fp, static_cast<long>(offsetof(HSS_TMD_HEADER, szTime)), SEEK_SET);
				std::fwrite("2024/01/02-03:04:05", 1, 19, fp);
				std::fclose(fp);
			}
		}
		// 同じメインウィンドウで続ける試験---------------------------------------------------------
		CMainFrame*	pFrame	= new CMainFrame(ToWx(s_dir / "ui.ini"));
		HsTestShow(*pFrame);
		std::printf("-- Views\n");
		TestViews(*pFrame, strFile);
		std::printf("-- GraphOperations\n");
		TestGraphOperations(*pFrame);
		std::printf("-- ReadLines\n");
		TestReadLines(*pFrame);
		std::printf("-- OldBehaviour\n");
		TestOldBehaviour(*pFrame);
		std::printf("-- LimitAndAutoScale\n");
		TestLimitAndAutoScale(*pFrame);
		std::printf("-- Tables\n");
		TestTables(*pFrame);
		std::printf("-- Delay\n");
		TestDelay(*pFrame);
		CaptureViews(*pFrame);
		std::printf("-- Large\n");
		TestLarge(*pFrame);
		// 別のウィンドウでの試験-------------------------------------------------------------------
		std::printf("-- Legacy\n");
		{
			CMainFrame*	pNew	= new CMainFrame(ToWx(s_dir / "new.ini"));
			TestLegacy(*pNew);
			pNew->Destroy();
			Pump();
		}
		TestLegacySettings();
		// 失敗時の動作と進捗の窓-------------------------------------------------------------------
		std::printf("-- LoadFailures\n");
		TestLoadFailures(*pFrame);
		TestDropInDialog(*pFrame);
		TestSingleInstance(*pFrame);
		std::printf("-- ProgressWindow\n");
		TestProgressWindow(*pFrame);
		HS_CHECK(pFrame->IsEnabled());
		pFrame->Destroy();
		Pump();
		// 設定ファイルと後始末---------------------------------------------------------------------
		std::printf("-- Settings\n");
		TestSettings();
		TestIniEncoding();
		TestDateTimeSettings();
		TestSpectrumSettings();
		std::error_code	ec;
		fs::remove_all(s_dir, ec);
	}
}

// 試験用のアプリケーションを登録する(HsTestUi.h)
wxIMPLEMENT_APP_NO_MAIN(CHsTestApp);

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	main
// [機能]	wxWidgets を初期化して画面の試験を実行する
// [引数]	argc	: 引数の数
//			argv	: 引数。--png <出力フォルダー> で画像を保存する
// [戻値]	0:全部成功、1:失敗あり、または初期化の失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int main(int argc, char** argv)
{
#ifndef _WIN32
	// 2つ目の起動の代わり。先の起動にファイルを渡して終わる
	if (argc == 4 && std::strcmp(argv[1], "--send") == 0)
	{
		const wxInitializer	wx;
		return wx.IsOk() && CHsSingleInstance(wxString::FromUTF8(argv[2])).SendToRunning(wxString::FromUTF8(argv[3])) ? 0 : 1;
	}
#endif
	return HsTestGuiMain(argc, argv, s_ui, RunTests);
}
