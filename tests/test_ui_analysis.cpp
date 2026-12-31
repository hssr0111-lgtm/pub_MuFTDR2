//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	test_ui_analysis.cpp
//	目的		:	解析の画面の試験。メニューのコマンドと設定画面の入力を通して実行し、結果表の文字列を
//					core を直接呼んだ結果と照合する。利用者の環境(マウス、クリップボード、設定ファイル)は変えない。
//					hs_ui_analysis --png <出力フォルダー> で画面の画像を保存する
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <algorithm>
#include <cfloat>
#include <cstring>
#include <deque>
#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include <wx/app.h>
#include <wx/bitmap.h>
#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/choice.h>
#include <wx/dcmemory.h>
#include <wx/ffile.h>
#include <wx/grid.h>
#include <wx/image.h>
#include <wx/listbox.h>
#include <wx/menu.h>
#include <wx/splitter.h>
#include <wx/stopwatch.h>
#include <wx/textctrl.h>
#include <wx/textfile.h>
#ifdef _WIN32
#include <wx/msw/wrapwin.h>
#endif

#include "AnalysisDlgs.h"
#include "FilterListDlg.h"
#include "DlgGrid.h"
#include "Dialogs.h"
#include "lib/HsMeas/HsSaveTmd.h"
#include "HsTest.h"
#include "HsTestTmd.h"
#include "HsTestUi.h"
#include "EventListDlg.h"
#include "MainFrame.h"
#include "SpectrumDlg.h"
#include "SpectrumGraph.h"
#include "SpectrumPictureDlg.h"
#include "UiHost.h"
#include "core/HsAnalTable.h"

namespace fs = std::filesystem;

namespace
{
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	解析の画面の試験用の CUiHost。メッセージとクリップボードを記録し、設定画面とファイル選択には、
	//			試験が先に積んだ関数とパスで答える
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CTestUi : public CUiHost
	{
	public:
		void Message(wxWindow*, const wxString& str, long) override		{ astrMessage.Add(str);	}
		bool AskFont(wxWindow*, CHsGraphFont& font, bool) override
		{
			if (adwFontHeight.empty())
			{
				return false;
			}
			font.nHeight = adwFontHeight.front();
			adwFontHeight.erase(adwFontHeight.begin());
			return true;
		}
		bool SetClipboard(const wxString& str) override					{ strClip = str; return true;	}
		bool SetClipboardPicture(wxWindow*, const CHsGraphPicture& picture) override
		{
			nPicture += HsTestVector(picture).IsEmpty() ? 0 : 1;
			return true;
		}
		bool GetClipboard(wxString& str) override						{ str = strClip; return true;	}
		void WarpPointer(wxWindow&, const wxPoint&) override			{}
		bool IsAltDown() override										{ return false;	}
		bool IsShiftDown() override										{ return false;	}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CTestUi::OnAnalProgress
		// [機能]	解析の進捗の通知を数え、指定があれば試験の関数を呼ぶ
		// [引数]	なし
		// [戻値]	true:続ける、false:中止(bCancel のとき)
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		bool OnAnalProgress(int64_t, int64_t) override
		{
			++nProgress;
			if (fnProgress)
			{
				fnProgress();
			}
			return !bCancel;
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CTestUi::ShowPopup
		// [機能]	右クリックメニューを表示せず、項目の文字を記録する
		// [引数]	menu	: 表示しようとしたメニュー
		// [戻値]	なし
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void ShowPopup(wxWindow&, wxMenu& menu) override
		{
			astrPopup.clear();
			AddItems(menu, wxString());
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CTestUi::ShowModal
		// [機能]	設定画面は開かず、試験の関数(adlg の先頭)に渡す
		// [引数]	dlg	: 表示しようとしたダイアログ
		// [戻値]	関数の戻値。関数がなければ取消(wxID_CANCEL)
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		int ShowModal(wxDialog& dlg) override
		{
			++nDialog;
			if (adlg.empty())
			{
				return wxID_CANCEL;
			}
			const std::function<int(wxDialog&)>	fn	= adlg.front();
			adlg.pop_front();
			return fn(dlg);
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CTestUi::AskFile
		// [機能]	ファイル選択の代わりに、試験が指定したパス(astrFile の先頭)を返す
		// [引数]	strTitle	: 画面の題名。記録する
		// [戻値]	指定のパス。指定がなければ空(取消)
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		wxString AskFile(wxWindow*, const wxString& strTitle, const wxString&, const wxString&, const wxString&, bool) override
		{
			strAskTitle = strTitle;
			if (astrFile.empty())
			{
				return wxString();
			}
			const wxString	str	= astrFile.front();
			astrFile.pop_front();
			return str;
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CTestUi::AddItems
		// [機能]	メニューの項目の文字を、サブメニューの中も含めて記録する
		// [引数]	menu		: メニュー
		//			strParent	: 親の項目の文字。「親/子」の形にする。最上位は空
		// [戻値]	なし
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void AddItems(wxMenu& menu, const wxString& strParent)
		{
			for (wxMenuItem* pItem : menu.GetMenuItems())
			{
				if (pItem->IsSeparator())
				{
					continue;
				}
				astrPopup.Add(strParent + pItem->GetItemLabelText());
				if (pItem->GetSubMenu())
				{
					AddItems(*pItem->GetSubMenu(), strParent + pItem->GetItemLabelText() + "/");
				}
			}
		}

		wxArrayString							astrMessage, astrPopup;		// 出たメッセージ、右クリックメニューの項目
		wxString								strClip, strAskTitle;		// クリップボードの内容、ファイル選択の題名
		std::deque<wxString>					astrFile;					// ファイル選択に返すパス
		std::deque<std::function<int(wxDialog&)>>	adlg;					// 設定画面を操作する関数。開くごとに先頭から使う
		std::function<void()>					fnProgress;					// 解析の進捗のたびに呼ぶ関数
		int										nProgress = 0, nDialog = 0;	// 進捗の通知と、設定画面を開いた回数
		std::vector<int>						adwFontHeight;				// 次に選ぶフォントの大きさ [1/10pt]
		int										nPicture = 0;				// 図をコピーした回数
		bool									bCancel = false;			// 解析を中止する
	};

	CTestUi		s_ui;
	fs::path	s_dir;		// 一時フォルダー

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CaptureOffscreen
	// [機能]	ウィンドウを画面の外に出して、画像を PNG で保存する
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
		win.Move(-30000, -30000);
		win.ShowWithoutActivating();
		win.Move(-30000, -30000);
		Pump();
		win.Refresh();
		win.Update();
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
	// [関数]	Child
	// [機能]	指定の ID のコントロールを、型を確かめて取り出す
	// [引数]	win	: 親のウィンドウ
	//			nId	: コントロールの ID
	// [戻値]	コントロール。ないか型が違えば nullptr(試験の失敗にする)
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	template <class T> T* Child(wxWindow& win, int nId)
	{
		T*	p	= dynamic_cast<T*>(win.FindWindow(nId));
		HS_CHECK(p != nullptr);
		return p;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Fire
	// [機能]	コントロールへコマンドのイベントを送る
	// [引数]	win		: 親のウィンドウ
	//			type	: イベントの種類
	//			nId		: コントロールの ID
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Fire(wxWindow& win, wxEventType type, int nId)
	{
		wxWindow*	pWnd	= win.FindWindow(nId);
		HS_CHECK(pWnd != nullptr);
		if (pWnd)
		{
			wxCommandEvent	event(type, nId);
			event.SetEventObject(pWnd);
			pWnd->GetEventHandler()->ProcessEvent(event);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Push
	// [機能]	ボタンを押すイベントを送る
	// [引数]	win	: 親のウィンドウ
	//			nId	: ボタンの ID
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Push(wxWindow& win, int nId)		{ Fire(win, wxEVT_BUTTON, nId);	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Ok
	// [機能]	設定画面の OK を押す
	// [引数]	dlg	: ダイアログ
	// [戻値]	wxID_OK:閉じた、wxID_CANCEL:閉じられなかった(取消の扱い)
	// [備考]	閉じたかどうかは、画面の外に出したウィンドウが隠れたかで調べる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int Ok(wxDialog& dlg)
	{
		dlg.Move(-30000, -30000);
		dlg.ShowWithoutActivating();
		dlg.Move(-30000, -30000);
		Push(dlg, wxID_OK);
		const bool	bClosed	= !dlg.IsShown();
		dlg.Hide();
		return bClosed ? wxID_OK : wxID_CANCEL;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Choose
	// [機能]	選択欄(wxChoice)を指定の項目にして、選択のイベントを送る
	// [引数]	win		: 親のウィンドウ
	//			nId		: 選択欄の ID
	//			nSel	: 項目の番号(0から)。wxNOT_FOUND は未選択
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Choose(wxWindow& win, int nId, int nSel)
	{
		Child<wxChoice>(win, nId)->SetSelection(nSel);
		Fire(win, wxEVT_CHOICE, nId);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Numbers
	// [機能]	次に開く整数の入力の画面に、値を入れて実行する指定を積む
	// [引数]	an			: 欄の順の値
	//			pszImage	: 画面の画像の名前。nullptr なら保存しない
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Numbers(std::vector<int> an, const char* pszImage = nullptr)
	{
		s_ui.adlg.push_back([an, pszImage](wxDialog& dlg)
		{
			CNumberDlg*	p	= dynamic_cast<CNumberDlg*>(&dlg);
			HS_CHECK(p != nullptr);
			for (size_t i = 0; p && i < an.size(); ++i)
			{
				p->SetValue(static_cast<int>(i), an[i]);
			}
			if (pszImage)
			{
				CaptureOffscreen(dlg, pszImage);
			}
			return Ok(dlg);
		});
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Table
	// [機能]	結果の表の内容を取り出す
	// [引数]	frame	: メインウィンドウ
	//			nPage	: 結果のページの番号
	// [戻値]	表の内容
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	const CHsTableText& Table(CMainFrame& frame, int nPage)
	{
		return *frame.GetResult().GetGrid(nPage).GetSource();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SameTable
	// [機能]	2つの表の行と列の数と文字列が同じかを調べる
	// [引数]	a	: 表
	//			b	: 比べる表
	// [戻値]	true:同じ、false:違う(違いを出力する)
	// [備考]	400行を超える表は、先頭の20行の後を間引いて比べる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool SameTable(const CHsTableText& a, const CHsTableText& b)
	{
		// 大きさ-----------------------------------------------------------------------------------
		if (a.GetRows() != b.GetRows() || a.GetCols() != b.GetCols())
		{
			std::printf("table size %lld x %d / %lld x %d\n", static_cast<long long>(a.GetRows()), a.GetCols(),
				static_cast<long long>(b.GetRows()), b.GetCols());
			return false;
		}
		// セルの文字列-----------------------------------------------------------------------------
		const int64_t	nStep	= a.GetRows() > 400 ? a.GetRows() / 200 : 1;
		for (int64_t r = 0; r < a.GetRows(); r += (r < 20 ? 1 : nStep))
		{
			for (int c = 0; c < a.GetCols(); ++c)
			{
				if (!(a.GetText(r, c) == b.GetText(r, c)))
				{
					std::printf("cell %lld,%d: %s / %s\n", static_cast<long long>(r), c, a.GetText(r, c).GetData(),
						b.GetText(r, c).GetData());
					return false;
				}
			}
		}
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	IntegTable
	// [機能]	積算の結果の表を、画面と同じく日時の列を付けて作る
	// [引数]	frame	: メインウィンドウ
	//			result	: 積算の結果
	// [戻値]	表
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	CHsIntegTable IntegTable(CMainFrame& frame, const CHsIntegResult& result)
	{
		CHsIntegTable	table(result);
		table.SetDateTime(frame.GetDoc().GetData(), frame.GetSettings().m_dateStyle);
		return table;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SameStat
	// [機能]	4つの統計のページが、aSegment を core で計算した表と同じかを調べる
	// [引数]	frame		: メインウィンドウ
	//			aSegment	: 統計の区間
	//			aSelect		: 表示するチャンネル。空なら全部
	// [戻値]	true:同じ、false:計算の失敗、または違う
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool SameStat(CMainFrame& frame, const CHsStatSegmentArray& aSegment, const CHsIntArray& aSelect = CHsIntArray())
	{
		CHsStatResult	result;
		if (HsCalcStat(frame.GetDoc().GetData(), aSegment, frame.GetDoc().IsDelayEnabled(), result) != EHsAnalResult::Ok)
		{
			return false;
		}
		const int	anKind[]	= { HS_STAT_AVG, HS_STAT_MIN, HS_STAT_MAX, HS_STAT_STDEV };
		bool		bSame		= true;
		for (int i = 0; i < 4; ++i)
		{
			CHsStatTable	table(result, anKind[i], frame.GetSettings().m_bHorizontal, aSelect);
			table.SetDateTime(frame.GetDoc().GetData(), frame.GetSettings().m_dateStyle);
			bSame = SameTable(Table(frame, RESULT_AVG + i), table) && bSame;
		}
		return bSame;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Segments
	// [機能]	区間の並びを配列にする
	// [引数]	list	: 区間(開始位置と長さ)
	// [戻値]	配列
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	CHsStatSegmentArray Segments(std::initializer_list<HsStatSegment> list)
	{
		CHsStatSegmentArray	a;
		for (const HsStatSegment& s : list)
		{
			a.Add(s);
		}
		return a;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MakeTmd
	// [機能]	試験用のデータ(16ビット符号なし)を一時フォルダーに作る
	// [引数]	pszName		: 一時フォルダーの下に作るフォルダーの名前
	//			nChannels	: チャンネル数。6以下
	//			nSteps		: ステップ数
	// [戻値]	作ったデータ(t.tmd)のパス
	// [備考]	値は、ch0 が i%1000、ch1 が 500、ch2 以降が (i+ch)%100(i はステップ)
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString MakeTmd(const char* pszName, int nChannels, int nSteps)
	{
		const char*	const	apszTag[]	= { "A", "B", "C", "D", "E", "F" };
		std::vector<HSS_TMD_DATAINFO>	info;
		for (int i = 0; i < nChannels; ++i)
		{
			info.push_back(HsTestInfo(apszTag[i], 0.0f, 1.0f));
			info.back().fMax	= 65535.0f;
			info.back().fFull	= 65535.0f;
		}
		// 全ステップの値とファイルの書き出し-------------------------------------------------------
		std::vector<uint16_t>	data;
		for (int i = 0; i < nSteps; ++i)
		{
			for (int c = 0; c < nChannels; ++c)
			{
				data.push_back(static_cast<uint16_t>(c == 0 ? i % 1000 : c == 1 ? 500 : (i + c) % 100));
			}
		}
		const fs::path	dir	= s_dir / pszName;
		fs::create_directories(dir);
		CHsDataMF	mf;
		HS_CHECK(HsTestLoadU16(mf, dir, info, data));
		return ToWx(dir / "t.tmd");
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	WriteFile
	// [機能]	一時フォルダーにテキストのファイルを作る
	// [引数]	pszName	: ファイル名
	//			psz		: 書く内容
	// [戻値]	作ったファイルのパス
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString WriteFile(const char* pszName, const char* psz)
	{
		const fs::path	path	= s_dir / pszName;
		std::FILE*		fp		= nullptr;
		if (_wfopen_s(&fp, path.c_str(), L"wb") == 0 && fp)
		{
			std::fputs(psz, fp);
			std::fclose(fp);
		}
		return ToWx(path);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SetLines
	// [機能]	読み取り線を指定の位置に置き直す
	// [引数]	frame	: メインウィンドウ
	//			anPos	: 位置(データNo.)
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void SetLines(CMainFrame& frame, std::initializer_list<int64_t> anPos)
	{
		frame.GetDoc().GetLines().RemoveAll();
		for (const int64_t n : anPos)
		{
			frame.GetDoc().GetLines().Add(n);
		}
		frame.GetDoc().NotifyLines();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestNoData
	// [機能]	データがないときのコマンドの可否と、条件だけを開いて演算したときの失敗の通知を確かめる
	// [引数]	frame	: メインウィンドウ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestNoData(CMainFrame& frame)
	{
		// 使えないコマンドと、使えるコマンド-------------------------------------------------------
		for (const int nId : { ID_STAT, ID_STAT_BETWEEN, ID_STAT_ALTERNATE, ID_STAT_RANGE, ID_FILTER, ID_HIST2D,
			ID_EVENT_LIST, ID_EVENT_PREV, ID_EVENT_NEXT,
			ID_COPY_STAT, ID_FORMULA_RUN, ID_FORMULA_IN_RANGE, ID_FILTER_RUN, ID_MULTI_RUN, ID_INTEG_CLOSE, ID_INTEG_RUN })
		{
			HS_CHECK(!Enabled(frame, nId));
		}
		for (const int nId : { ID_FORMULA_OPEN, ID_FORMULA_SETUP, ID_FORMULA_RECALC, ID_MULTI_OPEN, ID_MULTI_EDIT,
			ID_INTEG_OPEN, ID_VIEW_SHOW_SELECTED, ID_FILTER_OPEN, ID_FILTER_SETUP, ID_FILTER_ON_LOAD })
		{
			HS_CHECK(Enabled(frame, nId));
		}
		HS_CHECK(!Checked(frame, ID_FORMULA_OPEN) && !Checked(frame, ID_MULTI_OPEN) && !Checked(frame, ID_STAT_ALTERNATE));
		// 条件はデータがなくても開ける。データがないまま演算すると失敗を知らせる-------------------
		s_ui.astrFile.push_back(WriteFile("nodata.fcf",
			"[Data]\nOutput=Y\tWY\tu\t0\t100\t1\n[Pre Formula]\n[Formula]\nY=A*2\n"));
		Menu(frame, ID_FORMULA_OPEN);
		HS_CHECK(Checked(frame, ID_FORMULA_OPEN) && Enabled(frame, ID_FORMULA_RUN));
		s_ui.astrMessage.clear();
		Menu(frame, ID_FORMULA_RUN);
		HS_CHECK(s_ui.astrMessage.size() == 1 && !frame.GetDoc().HasData());
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestFormula
	// [機能]	演算処理の設定画面、演算、式の誤り、中止、再計算、履歴を確かめる
	// [引数]	frame	: メインウィンドウ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestFormula(CMainFrame& frame)
	{
		const CHsDataMF&	data	= frame.GetDoc().GetData();
		CAnalysisState&		anal	= frame.GetDoc().Anal();
		const wxString		strFcf	= ToWx(s_dir / "a.fcf");
		const int64_t		nStart	= frame.GetDoc().GetStart();

		// 設定の画面。出力の追加、編集、削除、データ挿入、保存=====================================
		s_ui.astrMessage.clear();
		s_ui.adlg.push_back([&](wxDialog& dlg)
		{
			using D = CFormulaDlg;
			HS_CHECK(dlg.GetDefaultItem() == dlg.FindWindow(wxID_OK));		// Enter で OK
			// 出力データの画面に、タグと名称を入れる関数を作る
			const auto	Output	= [](const char* pszTag, const char* pszName)
			{
				return [pszTag, pszName](wxDialog& sub)
				{
					Child<wxTextCtrl>(sub, COutputDataDlg::ID_TAG)->SetValue(pszTag);
					Child<wxTextCtrl>(sub, COutputDataDlg::ID_NAME)->SetValue(pszName);
					Child<wxTextCtrl>(sub, COutputDataDlg::ID_UNIT)->SetValue("u");
					Child<wxTextCtrl>(sub, COutputDataDlg::ID_DIGIT)->SetValue("2");
					CaptureOffscreen(sub, "dlg_output");
					return Ok(sub);
				};
			};
			// 出力の追加、編集、削除---------------------------------------------------------------
			wxListBox*	pList	= Child<wxListBox>(dlg, D::ID_OUTPUTS);
			const unsigned	nOld	= pList->GetCount();
			Push(dlg, D::ID_EDIT);
			Push(dlg, D::ID_DEL);
			HS_CHECK(s_ui.astrMessage.size() == 2);
			s_ui.adlg.push_back(Output("Y", "WY"));
			Push(dlg, D::ID_ADD);
			HS_CHECK(pList->GetCount() == nOld + 1 && pList->GetString(nOld) == "WY[Y]");
			// タグか名称が空なら追加しない
			s_ui.adlg.push_back(Output("Z", ""));
			Push(dlg, D::ID_ADD);
			HS_CHECK(pList->GetCount() == nOld + 1);
			pList->SetSelection(static_cast<int>(nOld));
			s_ui.adlg.push_back(Output("Y", "WY2"));
			Push(dlg, D::ID_EDIT);
			HS_CHECK(pList->GetString(nOld) == "WY2[Y]");
			s_ui.adlg.push_back(Output("Z", "WZ"));
			Push(dlg, D::ID_ADD);
			pList->SetSelection(static_cast<int>(nOld) + 1);
			Push(dlg, D::ID_DEL);
			HS_CHECK(pList->GetCount() == nOld + 1);

			// 式へのデータの挿入-------------------------------------------------------------------
			wxTextCtrl*	pCalc	= Child<wxTextCtrl>(dlg, D::ID_CALC);
			pCalc->SetValue("Y=*2");
			pCalc->SetSelection(2, 2);
			s_ui.adlg.push_back([](wxDialog& sub)
			{
				Child<wxListBox>(sub, CSelectDataDlg::ID_LIST)->SetSelection(1);
				CaptureOffscreen(sub, "dlg_selectdata");
				return static_cast<int>(wxID_OK);
			});
			Push(dlg, D::ID_INSERT_CALC);
			HS_CHECK(pCalc->GetValue() == "Y=A*2");
			wxTextCtrl*	pPre	= Child<wxTextCtrl>(dlg, D::ID_PRE);
			pPre->SetValue("K=");
			pPre->SetInsertionPointEnd();
			s_ui.adlg.push_back([](wxDialog&) { return static_cast<int>(wxID_OK); });	// 何も選ばない
			Push(dlg, D::ID_INSERT_PRE);
			HS_CHECK(pPre->GetValue() == "K=Sys_SmpRateHz");

			// Step が 0 では閉じない
			Child<wxTextCtrl>(dlg, D::ID_STEP)->SetValue("0");
			s_ui.astrMessage.clear();
			HS_CHECK(Ok(dlg) == wxID_CANCEL && s_ui.astrMessage.size() == 1);
			Child<wxTextCtrl>(dlg, D::ID_STEP)->SetValue("1");
			s_ui.astrFile.push_back(strFcf);
			Push(dlg, D::ID_SAVE);
			CaptureOffscreen(dlg, "dlg_formula");
			return Ok(dlg);
		});
		// 設定の結果-------------------------------------------------------------------------------
		Menu(frame, ID_FORMULA_SETUP);
		HS_CHECK(anal.formula.IsValid() && anal.formula.GetOutputCount() >= 1 && fs::exists(strFcf.ToStdWstring()));
		HS_CHECK(data.GetChannels() == 4);		// OK時に再計算は off

		// 演算。増えたチャンネルが表に出る。表示範囲と読み取り線は変わらない=======================
		SetLines(frame, { 100, 600 });
		s_ui.astrMessage.clear();
		Menu(frame, ID_FORMULA_RUN);
		HS_CHECK(s_ui.astrMessage.empty());
		HS_CHECK(data.GetChannels() == 5 && data.Tag2Index("Y") == 4 && data.GetData(4, 7) == 14.0);
		HS_CHECK(Table(frame, RESULT_ALL_TREND).GetCols() == 6 && Table(frame, RESULT_READ_LINE).GetRows() > 0);
		HS_CHECK(SameTable(Table(frame, RESULT_ALL_TREND), CHsTrendTable(data, CHsIntArray(), true)));
		HS_CHECK(frame.GetDoc().GetStart() == nStart && frame.GetDoc().GetLines().GetSize() == 2);
		HS_CHECK(SameTable(*frame.GetInfo().GetGrid(INFO_CHANNEL).GetSource(), CHsChannelInfoTable(data)));

		// 表示範囲のみ演算(グラフの画面のときだけ)=================================================
		frame.SwitchView(VIEW_GRAPH);
		frame.GetDoc().SetRange(10, 20);
		Menu(frame, ID_FORMULA_IN_RANGE);
		HS_CHECK(Checked(frame, ID_FORMULA_IN_RANGE));
		anal.formula.SetFormaula("Y=A*3");
		Menu(frame, ID_FORMULA_RUN);
		HS_CHECK(data.GetData(4, 9) == 18.0 && data.GetData(4, 10) == 30.0 && data.GetData(4, 19) == 57.0
			&& data.GetData(4, 20) == 40.0 && data.GetChannels() == 5);
		Menu(frame, ID_FORMULA_IN_RANGE);
		frame.GetDoc().ShowAll();

		// 式の誤り。出力のチャンネルは追加されたまま===============================================
		anal.formula.SetFormaula("Y=A*(");
		s_ui.astrMessage.clear();
		Menu(frame, ID_FORMULA_RUN);
		HS_CHECK(s_ui.astrMessage.size() == 1 && s_ui.astrMessage[0]
			== U("演算処理に失敗しました\n演算式、データを確認して下さい\n\n構文エラー: Y=A*("));

		// 中止。データは変わらない。処理中はメニューが使えない=====================================
		anal.formula.SetFormaula("Y=A*5");
		const double	dBefore	= data.GetData(4, 7);
		bool			bBusy	= true;
		s_ui.fnProgress = [&] { bBusy = bBusy && !Enabled(frame, wxID_OPEN) && !frame.OpenFile(strFcf); };
		s_ui.bCancel = true;
		s_ui.astrMessage.clear();
		s_ui.nProgress = 0;
		Menu(frame, ID_FORMULA_RUN);
		HS_CHECK(s_ui.nProgress > 0 && bBusy && data.GetData(4, 7) == dBefore && s_ui.astrMessage.empty());
		s_ui.bCancel = false;
		s_ui.fnProgress = nullptr;
		HS_CHECK(Enabled(frame, wxID_OPEN));

		// 「OK時に再計算」=========================================================================
		s_ui.adlg.push_back([](wxDialog& dlg)
		{
			Child<wxCheckBox>(dlg, CFormulaDlg::ID_RECALC_AUTO)->SetValue(true);
			Child<wxTextCtrl>(dlg, CFormulaDlg::ID_CALC)->SetValue("Y=A*4");
			return Ok(dlg);
		});
		Menu(frame, ID_FORMULA_SETUP);
		HS_CHECK(data.GetData(4, 7) == 28.0 && anal.bRecalcAuto);
		// 取消は何も変えない-----------------------------------------------------------------------
		s_ui.adlg.push_back([](wxDialog& dlg)
		{
			Child<wxTextCtrl>(dlg, CFormulaDlg::ID_CALC)->SetValue("Y=A*9");
			return static_cast<int>(wxID_CANCEL);
		});
		Menu(frame, ID_FORMULA_SETUP);
		HS_CHECK(data.GetData(4, 7) == 28.0);
		anal.bRecalcAuto = false;

		// 履歴と、読み込み時に再計算===============================================================
		HS_CHECK(frame.GetSettings().GetHistory(HISTORY_FCF).size() >= 1);
		Menu(frame, ID_HISTORY_FIRST + HISTORY_FCF * HISTORY_MAX);
		CHsString	str;
		anal.formula.GetFormaula(str);
		HS_CHECK(str.Find("Y=A*2") >= 0);
		Menu(frame, ID_FORMULA_RECALC);
		HS_CHECK(Checked(frame, ID_FORMULA_RECALC));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestStat
	// [機能]	統計処理の各コマンドの可否と結果、中止、選択表示、全コピーを確かめる
	// [引数]	frame	: メインウィンドウ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestStat(CMainFrame& frame)
	{
		CAnalysisState&		anal	= frame.GetDoc().Anal();
		// 読み取り線の数とコマンドの可否-----------------------------------------------------------
		frame.SwitchView(VIEW_GRAPH);
		SetLines(frame, {});
		HS_CHECK(!Enabled(frame, ID_STAT) && !Enabled(frame, ID_STAT_BETWEEN) && Enabled(frame, ID_STAT_RANGE));
		SetLines(frame, { 100 });
		HS_CHECK(Enabled(frame, ID_STAT) && !Enabled(frame, ID_STAT_BETWEEN) && !Enabled(frame, ID_COPY_STAT));
		SetLines(frame, { 100, 600 });
		HS_CHECK(Enabled(frame, ID_STAT_BETWEEN));
		frame.GetSettings().m_bHorizontal = true;

		// 読み取り線の位置からの統計===============================================================
		Menu(frame, ID_STAT);
		HS_CHECK(anal.stat.IsEmpty());
		// 範囲がデータを越える---------------------------------------------------------------------
		Numbers({ 0, 500, 10 });
		s_ui.astrMessage.clear();
		Menu(frame, ID_STAT);
		HS_CHECK(s_ui.astrMessage.size() == 1 && anal.stat.IsEmpty() && anal.nAvgRange == 500);	// 値は残る

		Numbers({ 5, 20, 3 }, "dlg_stat");
		frame.GetResult().SelectPage(0);
		Menu(frame, ID_STAT);
		HS_CHECK(SameStat(frame, Segments({ { 105, 20 }, { 605, 20 } })));
		HS_CHECK(frame.GetResult().GetPage() == RESULT_AVG && frame.GetView() == VIEW_GRAPH);
		HS_CHECK(Enabled(frame, ID_COPY_STAT) && anal.nAvgOffset == 5 && anal.nAvgStep == 3);
		// 部分トレンドは区間を並べる。時刻の列は2点後ろ(旧版と同じ)
		const CHsTableText&	part	= Table(frame, RESULT_CLIP_TREND);
		HS_CHECK(part.GetRows() == 3 + 7 + 7);
		HS_CHECK(part.GetText(3, 0) == "10.7" && part.GetText(3, 1) == "105" && part.GetText(9, 1) == "123"
			&& part.GetText(10, 1) == "605");

		// 中止は前の結果を保つ---------------------------------------------------------------------
		s_ui.bCancel = true;
		Numbers({ 5, 50, 1 });
		Menu(frame, ID_STAT);
		s_ui.bCancel = false;
		HS_CHECK(SameStat(frame, Segments({ { 105, 20 }, { 605, 20 } })));

		// 読み取り線の間。「交互に」===============================================================
		SetLines(frame, { 100, 200, 500, 800 });
		Numbers({ 2 });
		Menu(frame, ID_STAT_BETWEEN);
		HS_CHECK(SameStat(frame, Segments({ { 100, 100 }, { 200, 300 }, { 500, 300 } })));
		HS_CHECK(frame.GetDoc().GetClipStep() == 2);
		Menu(frame, ID_STAT_ALTERNATE);
		HS_CHECK(Checked(frame, ID_STAT_ALTERNATE));
		Numbers({ 2 });
		Menu(frame, ID_STAT_BETWEEN);
		HS_CHECK(SameStat(frame, Segments({ { 100, 100 }, { 500, 300 } })));
		Menu(frame, ID_STAT_ALTERNATE);

		// 表示範囲を等間隔。オフセットは前の値を使い、横表示は解除する=============================
		frame.GetDoc().SetRange(0, 350);
		Numbers({ 100 });
		Menu(frame, ID_STAT_RANGE);
		HS_CHECK(!frame.GetSettings().m_bHorizontal && anal.nAvgRange == 100);
		HS_CHECK(SameStat(frame, Segments({ { 5, 100 }, { 105, 100 }, { 205, 100 } })));
		frame.GetDoc().ShowAll();

		// データ横表示-----------------------------------------------------------------------------
		frame.SwitchView(VIEW_RESULT);
		Menu(frame, ID_VIEW_HORIZONTAL);
		HS_CHECK(frame.GetSettings().m_bHorizontal && SameStat(frame, Segments({ { 5, 100 }, { 105, 100 }, { 205, 100 } })));

		// 統計データ選択表示=======================================================================
		CHsStringArray	aTags;
		aTags.Add("C");
		aTags.Add("A");
		frame.SetDispTags(aTags);
		Menu(frame, ID_VIEW_SHOW_SELECTED);
		CHsIntArray	anSelect;
		anSelect.Add(2);
		anSelect.Add(0);
		HS_CHECK(Checked(frame, ID_VIEW_SHOW_SELECTED)
			&& SameStat(frame, Segments({ { 5, 100 }, { 105, 100 }, { 205, 100 } }), anSelect));

		// 統計データ全コピー=======================================================================
		Numbers({ 3, 10 }, "dlg_copystat");
		s_ui.strClip.clear();
		Menu(frame, ID_COPY_STAT);
		HS_CHECK(s_ui.strClip == ToWx(HsStatAllCopyText(anal.stat, 3, 10, true, anSelect, &frame.GetDoc().GetData(),
			&frame.GetSettings().m_dateStyle)) && anal.nCopyTypes == 3);
		Menu(frame, ID_VIEW_SHOW_SELECTED);
		Numbers({ 4, 500 });
		Menu(frame, ID_COPY_STAT);
		HS_CHECK(s_ui.strClip == ToWx(HsStatAllCopyText(anal.stat, 4, 500, true, CHsIntArray(), &frame.GetDoc().GetData(),
			&frame.GetSettings().m_dateStyle)));
		frame.SetDispTags(CHsStringArray());

		// 区間がなければ結果を消す=================================================================
		frame.SwitchView(VIEW_GRAPH);
		SetLines(frame, { 100, 600 });
		frame.GetDoc().SetRange(0, 50);
		Numbers({ 100 });
		Menu(frame, ID_STAT_RANGE);
		HS_CHECK(anal.stat.IsEmpty() && !Enabled(frame, ID_COPY_STAT));
		frame.GetDoc().ShowAll();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	NumberFields
	// [機能]	画面の数値の入力欄を集める
	// [引数]	win	: 画面
	// [戻値]	入力欄。作った順
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::vector<CHsNumberText*> NumberFields(wxWindow& win)
	{
		std::vector<CHsNumberText*>	a;
		for (wxWindow* pChild : win.GetChildren())
		{
			if (CHsNumberText* p = dynamic_cast<CHsNumberText*>(pChild))
			{
				a.push_back(p);
			}
		}
		return a;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Key
	// [機能]	キーのイベントを送る
	// [引数]	win		: 送り先
	//			type	: イベントの種類
	//			nKey	: キーコード
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Key(wxWindow& win, wxEventType type, int nKey)
	{
		wxKeyEvent	event(type);
		event.m_keyCode	= nKey;
		event.SetEventObject(&win);
		win.GetEventHandler()->ProcessEvent(event);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestNumberFields
	// [機能]	数値欄の範囲を確かめる。上限を超える入力はその場で上限にして知らせ、
	//			確定では知らせずに範囲に入れる(旧版)
	// [引数]	frame	: メインウィンドウ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestNumberFields(CMainFrame& frame)
	{
		CAnalysisState&	anal	= frame.GetDoc().Anal();
		frame.SwitchView(VIEW_GRAPH);
		SetLines(frame, { 100 });
		s_ui.astrMessage.clear();
		// 統計の画面の整数の欄=====================================================================
		s_ui.adlg.push_back([](wxDialog& dlg)
		{
			const std::vector<CHsNumberText*>	a	= NumberFields(dlg);
			HS_CHECK(a.size() == 3);
			if (a.size() != 3)
			{
				return static_cast<int>(wxID_CANCEL);
			}
			a[1]->SetValue("999999");
			HS_CHECK(a[1]->GetValue() == "1000" && s_ui.astrMessage.size() == 1
				&& s_ui.astrMessage[0] == U("範囲外の入力です\n0 - 1000"));
			Key(*a[1], wxEVT_CHAR, '-');			// 下限が0以上の欄は符号を入れられない
			HS_CHECK(s_ui.astrMessage.size() == 2 && a[1]->GetValue() == "1000");
			a[2]->SetValue("0");					// 下限より小さい値は、確定までそのまま
			HS_CHECK(a[2]->GetValue() == "0" && a[2]->GetInt() == 1 && s_ui.astrMessage.size() == 2);
			Key(*a[2], wxEVT_KEY_DOWN, WXK_LEFT);
			HS_CHECK(a[2]->GetValue() == "1" && s_ui.astrMessage.size() == 3);
			a[0]->SetValue("-500");					// 確定で知らせずに下限にする
			a[1]->SetValue("abc");					// 数値でなければ 0
			a[2]->SetValue("7x");
			HS_CHECK(a[0]->GetValue() == "-500" && s_ui.astrMessage.size() == 3);
			return Ok(dlg);
		});
		Menu(frame, ID_STAT);
		HS_CHECK(anal.nAvgOffset == -100 && anal.nAvgRange == 0 && anal.nAvgStep == 7 && s_ui.astrMessage.size() == 3);
		anal.nAvgOffset	= 0;
		anal.nAvgRange	= 100;
		anal.nAvgStep	= 1;

		// フィルターの周波数などの初期値は、周波数に合うきりのよい値。種類ごとに持つ===============
		s_ui.astrMessage.clear();
		s_ui.adlg.push_back([dRateHz = HsChannelRateHz(frame.GetDoc().GetData(), 0)](wxDialog& dlg)
		{
			Choose(dlg, CFilterDlg::ID_TYPE, 2);
			wxTextCtrl*	pValue	= Child<wxTextCtrl>(dlg, CFilterDlg::ID_VALUE1);
			const double	dLow	= HsDefaultFilterValue(EHsFilterType::LowPass, 0, dRateHz);
			HS_CHECK(pValue->GetValue() == wxString::Format("%g", dLow));
			Choose(dlg, CFilterDlg::ID_TYPE, 5);
			HS_CHECK(pValue->GetValue() == "1");
			pValue->SetValue("3");
			Choose(dlg, CFilterDlg::ID_TYPE, 2);
			HS_CHECK(pValue->GetValue() == wxString::Format("%g", dLow));
			Choose(dlg, CFilterDlg::ID_TYPE, 5);
			HS_CHECK(pValue->GetValue() == "3");
			Choose(dlg, CFilterDlg::ID_TYPE, 2);
			Key(*pValue, wxEVT_CHAR, '-');
			HS_CHECK(s_ui.astrMessage.size() == 1);
			Choose(dlg, CFilterDlg::ID_TYPE, 0);
			HS_CHECK(pValue->GetValue() == "5");
			return static_cast<int>(wxID_CANCEL);
		});
		Menu(frame, ID_FILTER);

		// 出力データの小数点は -1 から 10==========================================================
		s_ui.astrMessage.clear();
		s_ui.adlg.push_back([](wxDialog& dlg)
		{
			s_ui.adlg.push_back([](wxDialog& sub)
			{
				wxTextCtrl*	pDigit	= Child<wxTextCtrl>(sub, COutputDataDlg::ID_DIGIT);
				pDigit->SetValue("20");
				HS_CHECK(pDigit->GetValue() == "10" && s_ui.astrMessage.size() == 1
					&& s_ui.astrMessage[0] == U("範囲外の入力です\n-1 - 10"));
				return static_cast<int>(wxID_CANCEL);
			});
			Push(dlg, CFormulaDlg::ID_ADD);
			return static_cast<int>(wxID_CANCEL);
		});
		Menu(frame, ID_FORMULA_SETUP);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestClipData
	// [機能]	データクリップのコマンドの可否、範囲の指定、範囲外の通知を確かめる
	// [引数]	frame	: メインウィンドウ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestClipData(CMainFrame& frame)
	{
		// 読み取り線の数とコマンドの可否-----------------------------------------------------------
		frame.SwitchView(VIEW_GRAPH);
		SetLines(frame, {});
		HS_CHECK(!Enabled(frame, ID_CLIP_DATA));
		SetLines(frame, { 100, 600 });
		HS_CHECK(!Enabled(frame, ID_CLIP_DATA));
		SetLines(frame, { 100 });
		HS_CHECK(Enabled(frame, ID_CLIP_DATA));
		frame.GetResult().SelectPage(0);
		// オフセット、レンジ、ステップを指定する---------------------------------------------------
		Numbers({ 10, 50, 5 }, "dlg_clip");
		Menu(frame, ID_CLIP_DATA);
		const auto&	doc	= frame.GetDoc();
		HS_CHECK(doc.GetClipStart() == 110 && doc.GetClipEnd() == 160 && doc.GetClipStep() == 5 && !doc.IsClipStat());
		HS_CHECK(frame.GetResult().GetPage() == RESULT_CLIP_TREND);
		HS_CHECK(Table(frame, RESULT_CLIP_TREND).GetRows() == 3 + 10);
		// 範囲がデータを越える。前の値は画面に残る-------------------------------------------------
		Numbers({ 0, 950, 1 });
		s_ui.astrMessage.clear();
		Menu(frame, ID_CLIP_DATA);
		HS_CHECK(s_ui.astrMessage.size() == 1 && s_ui.astrMessage[0] == U("設定範囲がデータ範囲を越えています")
			&& doc.GetClipStart() == 110);
		// レンジ 0 は最後まで----------------------------------------------------------------------
		s_ui.adlg.push_back([](wxDialog& dlg)
		{
			CNumberDlg*	p	= dynamic_cast<CNumberDlg*>(&dlg);
			HS_CHECK(p && p->GetValue(1) == 950);
			if (p)
			{
				p->SetValue(1, 0);
			}
			return Ok(dlg);
		});
		Menu(frame, ID_CLIP_DATA);
		HS_CHECK(doc.GetClipStart() == 100 && doc.GetClipEnd() == 1000);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestMultiAndInteg
	// [機能]	複数区間解析と積算計算の設定、ファイル、実行、結果表、範囲外の通知を確かめる
	// [引数]	frame	: メインウィンドウ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestMultiAndInteg(CMainFrame& frame)
	{
		const CHsDataMF&	data	= frame.GetDoc().GetData();
		CAnalysisState&		anal	= frame.GetDoc().Anal();
		const wxString		strMcc	= ToWx(s_dir / "a.mcc");
		SetLines(frame, { 100, 600 });
		HS_CHECK(!Enabled(frame, ID_MULTI_RUN));

		// 複数区間の設定の画面=====================================================================
		s_ui.adlg.push_back([&](wxDialog& dlg)
		{
			CMultiRangeDlg*	p	= dynamic_cast<CMultiRangeDlg*>(&dlg);
			HS_CHECK(dlg.GetDefaultItem() == dlg.FindWindow(wxID_OK));
			HS_CHECK(p != nullptr);
			if (!p)
			{
				return 0;
			}
			Child<wxChoice>(dlg, CMultiRangeDlg::ID_UNIT)->SetSelection(4);		// 秒
			Child<wxTextCtrl>(dlg, CMultiRangeDlg::ID_COUNT)->SetValue("2");
			p->ApplyCount();
			HS_CHECK(p->GetGrid().GetNumberRows() == 2);
			// 表への入力---------------------------------------------------------------------------
			const char* const	aapsz[2][2]	= { { "0", "5" }, { "10", "2" } };
			for (int r = 0; r < 2; ++r)
			{
				for (int c = 0; c < 2; ++c)
				{
					p->GetGrid().SetCellValue(r, c + 1, aapsz[r][c]);
					wxGridEvent	event(dlg.FindWindow(CMultiRangeDlg::ID_GRID)->GetId(), wxEVT_GRID_CELL_CHANGED,
						&p->GetGrid(), r, c + 1);
					p->GetGrid().GetEventHandler()->ProcessEvent(event);
				}
			}
			// 表のコピーと貼り付け。IDX の列は変わらない-------------------------------------------
			p->GetGrid().SetGridCursor(1, 1);
			CHsDlgGrid&	cells	= static_cast<CHsDlgGrid&>(p->GetGrid());
			HS_CHECK(cells.CopyCells() && s_ui.strClip == "10");
			p->GetGrid().SetGridCursor(0, 1);
			s_ui.strClip = "7\t8\r\n9,4\r\n";
			cells.PasteCells();
			HS_CHECK(p->GetInfo().m_daDelay[1] == 7.0 && p->GetInfo().m_daRange[2] == 4.0);
			s_ui.strClip = "0\t5\n10,2\n";
			cells.ClearSelection();
			cells.SetGridCursor(0, 1);
			cells.PasteCells();
			HS_CHECK(p->GetGrid().GetCellValue(1, 0) == "2" && p->GetInfo().m_daDelay[2] == 10.0);
			s_ui.astrFile.push_back(strMcc);
			Push(dlg, CMultiRangeDlg::ID_SAVE);
			CaptureOffscreen(dlg, "dlg_multi");
			return Ok(dlg);
		});
		// 保存した条件を開いて実行-----------------------------------------------------------------
		Menu(frame, ID_MULTI_EDIT);
		HS_CHECK(anal.multi.IsMulti() && anal.multi.m_nRangeType == 3 && Checked(frame, ID_MULTI_OPEN));
		HS_CHECK(Enabled(frame, ID_MULTI_RUN));
		anal.multi.Init();
		s_ui.astrFile.push_back(strMcc);
		Menu(frame, ID_MULTI_OPEN);
		HS_CHECK(anal.multi.GetMultiCount() == 2);
		frame.GetResult().SelectPage(0);
		Menu(frame, ID_MULTI_RUN);
		HS_CHECK(frame.GetResult().GetPage() == RESULT_AVG);
		HS_CHECK(SameStat(frame, Segments({ { 100, 50 }, { 200, 20 }, { 600, 50 }, { 700, 20 } })));

		// 積算=====================================================================================
		HS_CHECK(!Enabled(frame, ID_INTEG_CLOSE) && !Enabled(frame, ID_INTEG_RUN));
		HS_CHECK(Table(frame, RESULT_INTEG).GetRows() == 1);
		const wxString	strIdc	= WriteFile("a.idc",
			"[Range Setting]\nPosition Unit=-1\nDuration Data Count=100\nIntegrate Step=0\nDisplay Trend Step=7\n"
			"[Integrate Data]\nVersion=1\nInfoCH1=SumA\tA\tu\t2\t0\t0\t0\tVAL/10\nInfoCH2=SumB\tB\tu\t2\t0\t0\t0\tVAL\n"
			"[Step Integration]\nStep1=all\nStartPos0=0\t0\n");
		s_ui.astrFile.push_back(strIdc);
		Menu(frame, ID_INTEG_OPEN);
		HS_CHECK(anal.idc.IsValid() && Enabled(frame, ID_INTEG_CLOSE) && Enabled(frame, ID_INTEG_RUN));
		frame.GetResult().SelectPage(0);
		Menu(frame, ID_INTEG_RUN);
		// core の結果との照合----------------------------------------------------------------------
		CHsIntegResult	result;
		CHsInt64Array	aPos;
		frame.GetDoc().GetLinePositions(aPos);
		HS_CHECK(HsCalcIntegrate(data, anal.idc, aPos, true, result) == EHsAnalResult::Ok);
		HS_CHECK(SameTable(Table(frame, RESULT_INTEG), IntegTable(frame, result)));
		HS_CHECK(Table(frame, RESULT_INTEG).GetRows() == 5 && frame.GetResult().GetPage() == RESULT_AVG);
		HS_CHECK(SameStat(frame, Segments({ { 100, 100 }, { 600, 100 } })));
		// 部分トレンドは最後の読み取り線の範囲。次の統計の初期値は積算の範囲-----------------------
		HS_CHECK(!frame.GetDoc().IsClipStat() && frame.GetDoc().GetClipStart() == 600
			&& frame.GetDoc().GetClipEnd() == 700 && frame.GetDoc().GetClipStep() == 7);
		HS_CHECK(anal.nAvgOffset == 0 && anal.nAvgRange == 100 && anal.nAvgStep == 1);
		// 積算のページは常に全コピー---------------------------------------------------------------
		frame.SwitchView(VIEW_RESULT);
		frame.GetResult().SelectPage(RESULT_INTEG);
		frame.GetResult().GetGrid(RESULT_INTEG).GetGrid().SelectBlock(0, 0, 0, 0);
		s_ui.strClip.clear();
		Menu(frame, wxID_COPY);
		HS_CHECK(s_ui.strClip.Contains("SumB"));
		frame.SwitchView(VIEW_GRAPH);

		// 範囲を越える-----------------------------------------------------------------------------
		SetLines(frame, { 950 });
		s_ui.astrMessage.clear();
		Menu(frame, ID_INTEG_RUN);
		HS_CHECK(s_ui.astrMessage.size() == 1 && s_ui.astrMessage[0] == U("検索範囲がデータ範囲を超えています"));
		HS_CHECK(Table(frame, RESULT_INTEG).GetRows() == 5);
		SetLines(frame, { 100, 600 });
		// 閉じても表は描き直すまで残る。読めないファイルは条件を消す-------------------------------
		Menu(frame, ID_INTEG_CLOSE);
		HS_CHECK(!anal.idc.IsValid() && !Enabled(frame, ID_INTEG_RUN) && Table(frame, RESULT_INTEG).GetRows() == 5);
		s_ui.astrFile.push_back(strIdc);
		Menu(frame, ID_INTEG_OPEN);
		s_ui.astrFile.push_back(WriteFile("bad.idc", "x\n"));
		s_ui.astrMessage.clear();
		Menu(frame, ID_INTEG_OPEN);
		HS_CHECK(!anal.idc.IsValid() && s_ui.astrMessage.empty());
		s_ui.astrFile.push_back(strIdc);
		Menu(frame, ID_INTEG_OPEN);
		Menu(frame, ID_INTEG_RUN);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestFilterAndHist
	// [機能]	フィルターの設定画面と実行、2次元頻度の設定画面と結果を確かめる
	// [引数]	frame	: メインウィンドウ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestFilterAndHist(CMainFrame& frame)
	{
		const CHsDataMF&	data		= frame.GetDoc().GetData();
		CAnalysisState&		anal		= frame.GetDoc().Anal();
		int					nChannels	= data.GetChannels();
		using F = CFilterDlg;

		// バンドパス===============================================================================
		s_ui.adlg.push_back([&](wxDialog& dlg)
		{
			// 種類ごとの欄
			wxWindow*	pSecond	= dlg.FindWindow(F::ID_VALUE2);
			HS_CHECK(!pSecond->IsShown());
			HS_CHECK(Child<wxTextCtrl>(dlg, F::ID_VALUE1)->GetValue() == "5");
			CaptureOffscreen(dlg, "dlg_filter_avg");
			Choose(dlg, F::ID_TYPE, 4);
			HS_CHECK(pSecond->IsShown());
			CaptureOffscreen(dlg, "dlg_filter_bandpass");
			// 項目が未選択なら、OK は使えない
			Choose(dlg, F::ID_ITEM, wxNOT_FOUND);
			HS_CHECK(!dlg.FindWindow(wxID_OK)->IsEnabled());
			// 表示どおり「下」を小さくしてもよい(旧版は中止していた)
			Choose(dlg, F::ID_ITEM, 1);
			Child<wxTextCtrl>(dlg, F::ID_TAG)->SetValue("B_BP");
			Child<wxTextCtrl>(dlg, F::ID_VALUE1)->SetValue("2");
			Child<wxTextCtrl>(dlg, F::ID_VALUE2)->SetValue("1");
			return Ok(dlg);
		});
		s_ui.astrMessage.clear();
		Menu(frame, ID_FILTER);
		HS_CHECK(s_ui.astrMessage.empty() && data.GetChannels() == nChannels + 1 && anal.filter.aadValue[4][0] == 2.0);
		nChannels = data.GetChannels();

		// 移動平均。「すべて」を指定---------------------------------------------------------------
		s_ui.adlg.push_back([&](wxDialog& dlg)
		{
			Choose(dlg, F::ID_TYPE, 0);
			Choose(dlg, F::ID_ITEM, 2);
			HS_CHECK(Child<wxTextCtrl>(dlg, F::ID_TAG)->GetValue() == "C_FLT");
			HS_CHECK(Child<wxTextCtrl>(dlg, F::ID_NAME)->GetValue() == U("C-平滑化"));
			Child<wxTextCtrl>(dlg, F::ID_NAME)->SetValue("ignored");
			Child<wxTextCtrl>(dlg, F::ID_VALUE1)->SetValue("9");
			Child<wxCheckBox>(dlg, F::ID_ALL)->SetValue(true);
			return Ok(dlg);
		});
		Menu(frame, ID_FILTER);
		HS_CHECK(data.GetChannels() == nChannels + 1);
		const int	nNew	= data.Tag2Index("C_FLT");
		HS_CHECK(nNew == nChannels && data.GetChannel(nNew).GetDataName() == "C");		// 画面の名称は使わない
		HS_CHECK(Table(frame, RESULT_ALL_TREND).GetCols() == nChannels + 2);
		HS_CHECK(data.GetData(nNew, 50) == 52.0);		// (i+2)%100 の9点の平均

		// 長すぎるタグ-----------------------------------------------------------------------------
		s_ui.adlg.push_back([&](wxDialog& dlg)
		{
			Child<wxTextCtrl>(dlg, F::ID_TAG)->ChangeValue(wxString('x', 32));
			return Ok(dlg);
		});
		s_ui.astrMessage.clear();
		Menu(frame, ID_FILTER);
		HS_CHECK(s_ui.astrMessage.size() == 1 && data.GetChannels() == nChannels + 1);

		// 2次元頻度================================================================================
		using H = CHist2DDlg;
		const int	Y	= H::ID_AXIS - H::ID_ITEM;
		const wxString	strMhc	= ToWx(s_dir / "a.mhc");
		frame.GetDoc().SetRange(0, 500);
		s_ui.adlg.push_back([&](wxDialog& dlg)
		{
			CHist2DDlg*	p		= dynamic_cast<CHist2DDlg*>(&dlg);
			wxWindow*	pOk		= dlg.FindWindow(wxID_OK);
			HS_CHECK(p != nullptr && !pOk->IsEnabled() && dlg.GetDefaultItem() == pOk);
			Choose(dlg, H::ID_ITEM, 0);
			Choose(dlg, H::ID_ITEM + Y, 0);
			HS_CHECK(!pOk->IsEnabled());		// 同じ項目
			Choose(dlg, H::ID_ITEM + Y, 2);
			HS_CHECK(pOk->IsEnabled());
			// 軸の範囲、分割数、刻みの連動---------------------------------------------------------
			Child<wxTextCtrl>(dlg, H::ID_TO)->SetValue("1000");
			Child<wxTextCtrl>(dlg, H::ID_FROM)->SetValue("0");
			Child<wxTextCtrl>(dlg, H::ID_TICK)->SetValue("300");
			HS_CHECK(Child<wxTextCtrl>(dlg, H::ID_BINS)->GetValue() == "4");
			Child<wxTextCtrl>(dlg, H::ID_BINS)->SetValue("5");
			HS_CHECK(Child<wxTextCtrl>(dlg, H::ID_TICK)->GetValue() == "200");
			// 表示の桁で丸められる幅(1/3 など)でも、別の軸を変えたときにビン数が変わらない
			for (int n = 1; n <= 60; ++n)
			{
				Child<wxTextCtrl>(dlg, H::ID_BINS)->SetValue(wxString::Format("%d", n));
				Child<wxTextCtrl>(dlg, H::ID_TO + Y)->SetValue(n % 2 != 0 ? "90" : "80");
				HS_CHECK(Child<wxTextCtrl>(dlg, H::ID_BINS)->GetValue() == wxString::Format("%d", n));
			}
			Child<wxTextCtrl>(dlg, H::ID_BINS)->SetValue("5");
			Child<wxTextCtrl>(dlg, H::ID_FROM + Y)->SetValue("0");
			Child<wxTextCtrl>(dlg, H::ID_TO + Y)->SetValue("100");
			Child<wxTextCtrl>(dlg, H::ID_TICK + Y)->SetValue("25");
			Push(dlg, H::ID_CHECK);
			HS_CHECK(p->GetMinText(0) == "0" && p->GetMaxText(0) == "499");
			// 条件の保存と読込---------------------------------------------------------------------
			s_ui.astrFile.push_back(strMhc);
			Push(dlg, H::ID_SAVE);
			Child<wxTextCtrl>(dlg, H::ID_BINS)->SetValue("2");
			s_ui.astrFile.push_back(strMhc);
			Push(dlg, H::ID_LOAD);
			HS_CHECK(Child<wxTextCtrl>(dlg, H::ID_BINS)->GetValue() == "5");
			CaptureOffscreen(dlg, "dlg_hist");
			return Ok(dlg);
		});
		// core の結果との照合----------------------------------------------------------------------
		frame.GetResult().SelectPage(0);
		Menu(frame, ID_HIST2D);
		CHsHist2DResult	result;
		HS_CHECK(HsCalcHist2D(data, anal.histX, anal.histY, 0, 500, result) == EHsAnalResult::Ok);
		HS_CHECK(SameTable(Table(frame, RESULT_HIST2D), CHsHist2DTable(result)));
		HS_CHECK(Table(frame, RESULT_HIST2D).GetCols() == 6 && frame.GetResult().GetPage() == RESULT_HIST2D);
		frame.GetDoc().ShowAll();
		// 範囲検索は、集計と同じく無効な点を除く---------------------------------------------------
		{
			CHsDataMF			limited;
			HSS_TMD_DATAINFO	info	= HsTestInfo("A");
			info.fMinLimit	= 1.0f;
			info.fMaxLimit	= 8.0f;
			HS_CHECK(HsTestLoadU16(limited, s_dir, { info, HsTestInfo("B") },
				{ 0, 500, 1, 500, 2, 500, 3, 500, 4, 500, 5, 500, 6, 500, 7, 500, 8, 500, 9, 500 }));
			const HsHist2DAxis	x{ 0, 0, 10, 5, 2 };
			const HsHist2DAxis	y{ 1, 0, 1000, 500, 2 };
			double				dMin	= DBL_MAX;
			double				dMax	= -DBL_MAX;
			for (int i = 0; i < 10; ++i)
			{
				double	d	= 0.0;
				if (limited.GetData(0, i, d, true))
				{
					dMin	= std::min(dMin, d);
					dMax	= std::max(dMax, d);
				}
			}
			HS_CHECK(dMin > 0.0 && dMax < 9.0);
			CHist2DDlg	dlg(&frame, limited, x, y, 0, 10, wxString());
			dlg.CheckRange();
			HS_CHECK(dlg.GetMinText(0) == wxString::Format("%g", dMin) && dlg.GetMaxText(0) == wxString::Format("%g", dMax));
			HS_CHECK(dlg.GetMinText(1) == "500" && dlg.GetMaxText(1) == "500");
			CHist2DDlg	none(&frame, limited, x, y, 0, 1, wxString());		// 有効な点がない
			none.CheckRange();
			HS_CHECK(none.GetMinText(0).empty() && none.GetMaxText(0).empty() && none.GetMinText(1) == "500");
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestReload
	// [機能]	読み直すと、統計の結果は消え、条件、積算と2次元頻度の結果は残ることを確かめる
	// [引数]	frame	: メインウィンドウ
	//			strFile	: 開いているデータ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestReload(CMainFrame& frame, const wxString& strFile)
	{
		CAnalysisState&	anal	= frame.GetDoc().Anal();
		HS_CHECK(!anal.stat.IsEmpty() && anal.bRecalcLoad);
		anal.formula.SetFormaula("Y=A*2");
		const int	nChannels	= frame.GetDoc().GetData().GetChannels();
		HS_CHECK(frame.OpenFile(strFile) && frame.GetDoc().GetData().GetChannels() == nChannels);	// 同じファイルは読み直さない
		Menu(frame, ID_FILE_REOPEN);
		HS_CHECK(frame.GetDoc().GetData().GetChannels() == 5);		// 読込の直後に再計算
		HS_CHECK(anal.stat.IsEmpty() && !frame.GetDoc().IsClipStat() && Table(frame, RESULT_AVG).GetCols() <= 3);
		HS_CHECK(Table(frame, RESULT_INTEG).GetRows() == 5 && Table(frame, RESULT_HIST2D).GetCols() == 6);
		HS_CHECK(anal.formula.IsValid() && anal.multi.IsMulti() && anal.idc.IsValid());
		anal.bRecalcLoad = false;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestFilterList
	// [機能]	フィルター設定の画面、保存と読込、実行、読み込み時の自動実行、履歴を確かめる
	// [引数]	frame	: メインウィンドウ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestFilterList(CMainFrame& frame)
	{
		const CHsDataMF&	data		= frame.GetDoc().GetData();
		CAnalysisState&		anal		= frame.GetDoc().Anal();
		const int			nChannels	= data.GetChannels();
		const wxString		strFlc		= ToWx(s_dir / "a.flc");
		using D = CFilterListDlg;

		// 設定の画面。追加、編集、移動、削除、保存=================================================
		s_ui.astrMessage.clear();
		s_ui.adlg.push_back([&](wxDialog& dlg)
		{
			wxListBox*	pList	= Child<wxListBox>(dlg, D::ID_LIST);
			// 条件がないときの編集、削除、保存は知らせる-------------------------------------------
			Push(dlg, D::ID_EDIT);
			Push(dlg, D::ID_DEL);
			Push(dlg, D::ID_SAVE);
			HS_CHECK(s_ui.astrMessage.size() == 3 && pList->GetCount() == 0);
			// 追加---------------------------------------------------------------------------------
			s_ui.adlg.push_back([](wxDialog& sub)
			{
				HS_CHECK(!sub.FindWindow(CFilterDlg::ID_ALL)->IsShown());
				Choose(sub, CFilterDlg::ID_TYPE, 1);
				Choose(sub, CFilterDlg::ID_ITEM, 0);
				Child<wxTextCtrl>(sub, CFilterDlg::ID_VALUE1)->SetValue("5");
				Child<wxTextCtrl>(sub, CFilterDlg::ID_TAG)->SetValue("A_M");
				return Ok(sub);
			});
			Push(dlg, D::ID_ADD);
			HS_CHECK(pList->GetCount() == 1 && pList->GetString(0) == U("A → A_M : 中央値平均 5点"));
			// 前の条件の結果を対象にする
			s_ui.adlg.push_back([&](wxDialog& sub)
			{
				Choose(sub, CFilterDlg::ID_TYPE, 2);
				Choose(sub, CFilterDlg::ID_ITEM, nChannels);
				HS_CHECK(Child<wxTextCtrl>(sub, CFilterDlg::ID_TAG)->GetValue() == "A_M_FLT");
				Child<wxTextCtrl>(sub, CFilterDlg::ID_VALUE1)->SetValue("0.5");
				CaptureOffscreen(sub, "dlg_filterlist_add");
				return Ok(sub);
			});
			Push(dlg, D::ID_ADD);
			HS_CHECK(pList->GetCount() == 2 && pList->GetString(1) == U("A_M → A_M_FLT : FFT(ローパス) 0.5Hz"));
			// 編集---------------------------------------------------------------------------------
			s_ui.adlg.push_back([&](wxDialog& sub)
			{
				HS_CHECK(Child<wxChoice>(sub, CFilterDlg::ID_ITEM)->GetSelection() == nChannels);
				HS_CHECK(Child<wxTextCtrl>(sub, CFilterDlg::ID_VALUE1)->GetValue() == "0.5");
				Child<wxTextCtrl>(sub, CFilterDlg::ID_TAG)->SetValue("A_L");
				return Ok(sub);
			});
			Push(dlg, D::ID_EDIT);
			HS_CHECK(pList->GetString(1) == U("A_M → A_L : FFT(ローパス) 0.5Hz"));
			// 長すぎるタグは加えない
			s_ui.astrMessage.clear();
			s_ui.adlg.push_back([](wxDialog& sub)
			{
				Child<wxTextCtrl>(sub, CFilterDlg::ID_TAG)->SetValue("0123456789012345678901234567890X");
				return Ok(sub);
			});
			Push(dlg, D::ID_ADD);
			HS_CHECK(s_ui.astrMessage.size() == 1 && pList->GetCount() == 2);
			// 移動と削除---------------------------------------------------------------------------
			s_ui.adlg.push_back([](wxDialog& sub)
			{
				Choose(sub, CFilterDlg::ID_ITEM, 1);
				Child<wxTextCtrl>(sub, CFilterDlg::ID_TAG)->SetValue("B_X");
				return Ok(sub);
			});
			Push(dlg, D::ID_ADD);
			Push(dlg, D::ID_DOWN);			// 端なので動かない
			HS_CHECK(pList->GetSelection() == 2);
			Push(dlg, D::ID_UP);
			HS_CHECK(pList->GetSelection() == 1 && pList->GetString(1).Contains("B_X") && pList->GetString(2).Contains("A_L"));
			Push(dlg, D::ID_DEL);
			HS_CHECK(pList->GetCount() == 2 && pList->GetString(1).Contains("A_L"));
			s_ui.astrFile.push_back(strFlc);
			Push(dlg, D::ID_SAVE);
			CaptureOffscreen(dlg, "dlg_filterlist");
			return Ok(dlg);
		});
		Menu(frame, ID_FILTER_SETUP);
		HS_CHECK(anal.filterList.GetSize() == 2 && data.GetChannels() == nChannels && fs::exists(s_dir / "a.flc"));
		HS_CHECK(Checked(frame, ID_FILTER_OPEN) && frame.GetSettings().GetHistory(HISTORY_FLC).size() == 1);

		// 実行と、読み込み時の自動実行=============================================================
		s_ui.astrMessage.clear();
		Menu(frame, ID_FILTER_RUN);
		HS_CHECK(s_ui.astrMessage.empty() && data.GetChannels() == nChannels + 2 && data.Tag2Index("A_L") == nChannels + 1);
		const double	dWant	= data.GetData(nChannels + 1, 300);
		Menu(frame, ID_FILE_REOPEN);
		HS_CHECK(data.Tag2Index("A_L") < 0);
		Menu(frame, ID_FILTER_ON_LOAD);
		HS_CHECK(Checked(frame, ID_FILTER_ON_LOAD));
		Menu(frame, ID_FILE_REOPEN);
		HS_CHECK(data.Tag2Index("A_L") >= 0 && data.GetData(data.Tag2Index("A_L"), 300) == dWant);
		Menu(frame, ID_FILTER_ON_LOAD);
		// 対象のないデータでは、まとめて1回だけ知らせる
		anal.filterList[0].strSource = "NONE1";
		anal.filterList[1].strSource = "NONE2";
		Menu(frame, ID_FILTER_RUN);
		HS_CHECK(s_ui.astrMessage.size() == 1 && s_ui.astrMessage[0].Contains("NONE1") && s_ui.astrMessage[0].Contains("NONE2"));

		// ファイルを開く。読めないファイルでは、今の条件が残る=====================================
		Menu(frame, ID_HISTORY_FIRST + HISTORY_FLC * HISTORY_MAX);
		HS_CHECK(anal.filterList.GetSize() == 2 && anal.filterList[0].strSource == "A");
		s_ui.astrMessage.clear();
		s_ui.astrFile.push_back(WriteFile("bad.flc", "[Main]\nVersion=1\n"));
		Menu(frame, ID_FILTER_OPEN);
		HS_CHECK(s_ui.astrMessage.size() == 1 && anal.filterList.GetSize() == 2);
		s_ui.astrFile.push_back(strFlc);
		Menu(frame, ID_FILTER_OPEN);
		HS_CHECK(s_ui.astrMessage.size() == 1 && anal.filterList.GetSize() == 2);

		// 条件の数が上限のときは、追加の画面を出さずに知らせる=====================================
		{
			const CHsFilterCondArray	aKeep	= anal.filterList;
			while (anal.filterList.GetSize() < HS_FILTER_CONDS_MAX)
			{
				anal.filterList.Add(HsFilterCond(aKeep[0]));
			}
			s_ui.astrMessage.clear();
			s_ui.adlg.push_back([&](wxDialog& dlg)
			{
				Push(dlg, D::ID_ADD);
				HS_CHECK(Child<wxListBox>(dlg, D::ID_LIST)->GetCount() == static_cast<unsigned>(HS_FILTER_CONDS_MAX));
				return wxID_CANCEL;
			});
			Menu(frame, ID_FILTER_SETUP);
			HS_CHECK(s_ui.astrMessage.size() == 1 && s_ui.astrMessage[0].Contains("1000") && s_ui.adlg.empty());
			anal.filterList = aKeep;
		}

		// 次の起動でも、条件と実行の指定が残る。.flc に保存していない変更も残る====================
		s_ui.adlg.push_back([&](wxDialog& dlg)
		{
			Child<wxListBox>(dlg, D::ID_LIST)->SetSelection(0);
			Push(dlg, D::ID_DEL);
			return Ok(dlg);
		});
		Menu(frame, ID_FILTER_SETUP);
		Menu(frame, ID_FILTER_ON_LOAD);
		HS_CHECK(anal.filterList.GetSize() == 1 && anal.bFilterLoad);
		{
			CMainFrame*				pNext	= new CMainFrame(ToWx(s_dir / "ui.ini"));
			const CAnalysisState&	next	= pNext->GetDoc().Anal();
			HS_CHECK(next.filterList.GetSize() == 1 && next.bFilterLoad && !next.bFilterAuto);
			HS_CHECK(next.filterList.GetSize() == 1 && next.filterList[0].strSource == anal.filterList[0].strSource
				&& next.filterList[0].strTag == anal.filterList[0].strTag
				&& next.filterList[0].eType == anal.filterList[0].eType);
			HS_CHECK(next.strFilterPath == anal.strFilterPath);
			pNext->Destroy();
		}
		// 全部消すと、残したファイルも消える
		s_ui.adlg.push_back([&](wxDialog& dlg)
		{
			Child<wxListBox>(dlg, D::ID_LIST)->SetSelection(0);
			Push(dlg, D::ID_DEL);
			return Ok(dlg);
		});
		HS_CHECK(fs::exists(s_dir / "ui_filter.flc"));
		Menu(frame, ID_FILTER_ON_LOAD);
		Menu(frame, ID_FILTER_SETUP);
		HS_CHECK(anal.filterList.IsEmpty() && !fs::exists(s_dir / "ui_filter.flc"));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestPopups
	// [機能]	グラフ、結果、情報の画面の右クリックメニューに、解析の項目があることを確かめる
	// [引数]	frame	: メインウィンドウ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestPopups(CMainFrame& frame)
	{
		const auto	Has	= [](const char* psz) { return s_ui.astrPopup.Index(U(psz)) != wxNOT_FOUND; };
		const auto	Right	= [](wxWindow& win)
		{
			wxContextMenuEvent	event(wxEVT_CONTEXT_MENU, win.GetId());
			event.SetEventObject(&win);
			win.GetEventHandler()->ProcessEvent(event);
		};
		// グラフ-----------------------------------------------------------------------------------
		frame.SwitchView(VIEW_GRAPH);
		wxCommandEvent	event(wxEVT_MENU, ID_GRAPH_POPUP);
		frame.GetEventHandler()->ProcessEvent(event);
		HS_CHECK(Has("統計データ全コピー") && Has("解析/データクリップ(C)...") && Has("解析/統計処理(A)...") && Has("解析/演算処理")
			&& Has("解析/積算計算") && Has("解析/複数区間解析") && Has("解析/フィルタリング(F)..."));
		HS_CHECK(Has("解析/スペクトル..."));
		// 結果-------------------------------------------------------------------------------------
		frame.SwitchView(VIEW_RESULT);
		Right(frame.GetResult().GetGrid(0).GetGrid());
		HS_CHECK(Has("データ横表示") && Has("統計データ選択表示") && Has("演算処理/演算処理")
			&& Has("特殊積算/積算条件を閉じる"));
		s_ui.astrPopup.clear();
		// 情報-------------------------------------------------------------------------------------
		frame.SwitchView(VIEW_INFO);
		Right(frame.GetInfo().GetGrid(0).GetGrid());
		HS_CHECK(Has("演算処理/演算処理") && Has("特殊積算/積算条件を開く(O)...") && Has("フィルター設定/フィルター設定を実行"));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CaptureAll
	// [機能]	解析の結果の各ページと、増えたチャンネルのグラフの画像を保存する
	// [引数]	frame	: メインウィンドウ
	// [戻値]	なし
	// [備考]	--png の指定がなければ何もしない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void CaptureAll(CMainFrame& frame)
	{
		if (g_strHsTestPng.empty())
		{
			return;
		}
		// 結果のページ-----------------------------------------------------------------------------
		frame.SetClientSize(frame.FromDIP(wxSize(960, 600)));
		frame.SwitchView(VIEW_RESULT);
		const char* const	apsz[]	= { "res_integ", "res_avg", "res_min", "res_max", "res_stdev" };
		for (int i = 0; i < 5; ++i)
		{
			frame.GetResult().SelectPage(RESULT_INTEG + i);
			CaptureOffscreen(frame, apsz[i]);
		}
		frame.GetResult().SelectPage(RESULT_HIST2D);
		CaptureOffscreen(frame, "res_hist");
		frame.GetResult().SelectPage(RESULT_CLIP_TREND);
		CaptureOffscreen(frame, "res_clip");
		// 増えたチャンネルをグラフに表示-----------------------------------------------------------
		CHsLineChartCfgArray	cfg	= frame.GetDoc().GetCfg();
		const CHsDataMF&		data	= frame.GetDoc().GetData();
		for (int i = 1; i <= 3 && i <= data.GetChannels(); ++i)
		{
			cfg[i].m_bDisp		= true;
			cfg[i].m_nChannel	= data.GetChannels() - i;
		}
		frame.GetDoc().ApplyCfg(cfg);
		frame.SwitchView(VIEW_GRAPH);
		CaptureOffscreen(frame, "graph_after");
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	M1015 の一連の操作。データの複写を使う。なければ省略
	//-----------------------------------------------------------------------------------------------------------------
	using Fields = std::vector<std::string>;

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ReadTable
	// [機能]	タブ区切りのファイルを読む
	// [引数]	path	: ファイルのパス
	// [戻値]	行ごとの欄の並び。開けないときは空。改行で終わらない最後の行は含まない
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::vector<Fields> ReadTable(const fs::path& path)
	{
		std::vector<Fields>	rows;
		std::FILE*			fp	= nullptr;
		if (_wfopen_s(&fp, path.c_str(), L"rb") != 0 || !fp)
		{
			return rows;
		}
		Fields		row;
		std::string	str;
		for (int c = std::fgetc(fp); c != EOF; c = std::fgetc(fp))
		{
			if (c == '\t' || c == '\n')
			{
				row.push_back(str);
				str.clear();
				if (c == '\n')
				{
					rows.push_back(row);
					row.clear();
				}
			}
			else if (c != '\r')
			{
				str += static_cast<char>(c);
			}
		}
		std::fclose(fp);
		return rows;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SameHex
	// [機能]	double の値が、16進のビット表現と同じかを調べる
	// [引数]	strGolden	: 正解の16進の文字列
	//			d			: 比べる値
	// [戻値]	true:同じ(どちらも NaN を含む)、false:違う
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool SameHex(const std::string& strGolden, double d)
	{
		unsigned long long	n	= 0;
		std::memcpy(&n, &d, sizeof(n));
		const unsigned long long	g	= std::strtoull(strGolden.c_str(), nullptr, 16);
		double	dg	= 0.0;
		std::memcpy(&dg, &g, sizeof(dg));
		return n == g || (d != d && dg != dg);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CompareGoldenStat
	// [機能]	統計の正解(segment, channel, kind, hex)と照合する
	// [引数]	result	: 計算した統計
	//			rows	: 正解の表
	//			pszCase	: 比べるケースの名前
	//			nMaxCh	: このチャンネル番号以上は比べない。出力で増えたチャンネルは正解にないため
	// [戻値]	なし
	// [備考]	チャンネルが負の行は、区間の条件の値と比べる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void CompareGoldenStat(const CHsStatResult& result, const std::vector<Fields>& rows, const char* pszCase, int nMaxCh)
	{
		// 統計の種類の名前と番号-------------------------------------------------------------------
		const std::map<std::string, int>	kind	=
		{
			{ "avg", HS_STAT_AVG }, { "min", HS_STAT_MIN }, { "max", HS_STAT_MAX }, { "stdev", HS_STAT_STDEV },
			{ "sum", HS_STAT_SUM }, { "sum2", HS_STAT_SUM2 },
		};
		// 指定のケースの行を1つずつ比べる----------------------------------------------------------
		int	nChecked	= 0;
		int	nDiff		= 0;
		for (const Fields& f : rows)
		{
			if (f.size() < 7 || f[0] != pszCase)
			{
				continue;
			}
			const int	nSeg	= std::atoi(f[1].c_str());
			const int	nCh		= std::atoi(f[2].c_str());
			if (nCh >= nMaxCh)
			{
				continue;
			}
			double	d	= 0.0;
			if (nSeg >= result.GetSegmentCount() || nCh >= result.GetChannelCount())
			{
				++nDiff;
				continue;
			}
			d = nCh < 0 ? result.GetCond(nSeg, nCh + HS_STAT_CONDS) : result.GetValue(kind.at(f[4]), nSeg, nCh);
			++nChecked;
			nDiff += SameHex(f[5], d) ? 0 : 1;
		}
		// 1つ以上比べて、違いがないこと
		std::printf("golden %s: %d values, %d differ\n", pszCase, nChecked, nDiff);
		HS_CHECK(nChecked > 0 && nDiff == 0);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestFilterGolden
	// [機能]	フィルター7種類を画面の入力から実行し、旧版の結果の生値と照合する
	// [引数]	frame	: メインウィンドウ
	//			golden	: 正解データのフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestFilterGolden(CMainFrame& frame, const fs::path& golden)
	{
		const char* const	apszType[]	= { "movavg", "median", "lopass", "hipass", "bandpass", "diff", "integ" };
		const CHsDataMF&	data		= frame.GetDoc().GetData();
		int		anCases[7]	= {};
		int		nCases		= 0;
		int		nBad		= 0;
		frame.SwitchView(VIEW_GRAPH);
		// 正解の表の1行が1ケース-------------------------------------------------------------------
		for (const Fields& f : ReadTable(golden / "filter" / "filter.tsv"))
		{
			if (f.size() < 8 || f[1] != "M1015.tmd")
			{
				continue;
			}
			int	nType	= 0;
			while (nType < 7 && f[3] != apszType[nType])
			{
				++nType;
			}
			const int	nSource	= data.Tag2Index(f[2].c_str());
			HS_CHECK(nType < 7 && nSource >= 0);
			if (nType >= 7 || nSource < 0)
			{
				continue;
			}
			// 範囲の指定---------------------------------------------------------------------------
			const int64_t	nStart	= std::atoll(f[4].c_str());
			const int64_t	nEnd	= std::atoll(f[5].c_str());
			const bool		bAll	= nStart == 0 && nEnd == data.GetAbsSteps();
			if (bAll)
			{
				frame.GetDoc().ShowAll();
			}
			else
			{
				frame.GetDoc().SetRange(nStart, nEnd);
			}
			const wxString	strTag		= wxString::Format("F%02d", nCases);
			const int		nChannels	= data.GetChannels();
			// 旧版から直した移動平均、中央値、周波数フィルターは、画面を通さない結果とも比べる
			CHsDataMF		core		= data;
			HsFilterParam	param;
			param.eType		= static_cast<EHsFilterType>(nType);
			param.nChannel	= nSource;
			param.nStart	= bAll ? 0 : frame.GetDoc().GetStart();
			param.nEnd		= bAll ? 0 : frame.GetDoc().GetEnd();
			param.nAvgCount	= std::atoi(f[6].c_str());
			param.dValue1	= std::atof(f[6].c_str());
			param.dValue2	= std::atof(f[7].c_str());
			const bool		bFreq		= nType >= 2 && nType <= 4;
			const bool		bSmooth		= nType <= 1;
			HS_CHECK(HsApplyFilter(core, param, "CORE") == EHsAnalResult::Ok);
			// 旧版は、微分の先頭と積分の末尾の1点が 0 のまま。その点は core の結果とだけ比べる
			const int64_t	nZero		= nType == 5 ? param.nStart : nType == 6 ? (bAll ? data.GetAbsSteps() : param.nEnd) - 1 : -1;
			// 正解データと比べる点の数-------------------------------------------------------------
			// 移動平均と中央値は末尾の「点数 - 1」点を除く。先頭も、窓がデータの先頭より前にかかる点
			// (番号が「点数 / 2」より前)は旧版と違う
			const int64_t	nHeadEnd	= bSmooth ? param.nAvgCount / 2 : 0;
			// 旧版の移動平均と中央値は、終わりの指定が効かない。新版の結果は範囲の中だけ
			const int64_t	nGolden		= bFreq ? 0
				: std::min(data.GetAbsSteps() - (bSmooth ? param.nAvgCount - 1 : 0), bSmooth && !bAll ? param.nEnd : INT64_MAX);
			// 画面から実行-------------------------------------------------------------------------
			s_ui.adlg.push_back([&](wxDialog& dlg)
			{
				Choose(dlg, CFilterDlg::ID_TYPE, nType);
				Choose(dlg, CFilterDlg::ID_ITEM, nSource);
				Child<wxTextCtrl>(dlg, CFilterDlg::ID_VALUE1)->SetValue(f[6]);
				if (nType == 4)
				{
					Child<wxTextCtrl>(dlg, CFilterDlg::ID_VALUE2)->SetValue(f[7]);
				}
				Child<wxCheckBox>(dlg, CFilterDlg::ID_ALL)->SetValue(bAll);
				Child<wxTextCtrl>(dlg, CFilterDlg::ID_TAG)->SetValue(strTag);
				return Ok(dlg);
			});
			Menu(frame, ID_FILTER);
			++nCases;
			++anCases[nType];
			if (data.GetChannels() != nChannels + 1)
			{
				++nBad;
				continue;
			}
			// 旧版の生値と、core の結果との照合----------------------------------------------------
			const CHsScaleData&	channel	= data.GetChannel(nChannels);
			const size_t		nSize	= static_cast<size_t>(channel.GetDataSize());
			std::vector<uint8_t>	raw(nSize * static_cast<size_t>(data.GetAbsSteps()));
			std::FILE*			fp		= nullptr;
			size_t				nRead	= 0;
			if (_wfopen_s(&fp, (golden / "filter" / (f[0] + ".raw")).c_str(), L"rb") == 0 && fp)
			{
				nRead = std::fread(raw.data(), 1, raw.size(), fp);
				std::fclose(fp);
			}
			bool	bSame	= nRead == raw.size();
			for (int64_t i = 0; bSame && i < data.GetAbsSteps(); ++i)
			{
				const uint8_t*	p	= data.GetRawData() + i * data.GetStepSize() + channel.GetOffsetInStep();
				if (i != nZero && i < nGolden && !(i >= param.nStart && i < nHeadEnd))
				{
					bSame = std::memcmp(p, raw.data() + static_cast<size_t>(i) * nSize, nSize) == 0;
				}
				if (bSame && (bFreq || bSmooth || i == nZero))
				{
					bSame = std::memcmp(p, core.GetRawData() + i * core.GetStepSize()
						+ core.GetChannel(nChannels).GetOffsetInStep(), nSize) == 0;
				}
			}
			if (!bSame)
			{
				std::printf("NG filter %s\n", f[0].c_str());
				++nBad;
			}
		}
		// 全体の結果。51ケースで、7種類とも含む----------------------------------------------------
		frame.GetDoc().ShowAll();
		std::printf("golden filter: %d cases, %d differ\n", nCases, nBad);
		HS_CHECK(nCases == 51 && nBad == 0);
		for (const int n : anCases)
		{
			HS_CHECK(n > 0);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestM1015
	// [機能]	M1015 の一連の操作(開く、演算、統計、積算、複数区間、フィルター、2次元頻度、全コピー)を行い、
	//			旧版の結果と照合する
	// [引数]	なし
	// [戻値]	なし
	// [備考]	データの複写を使う。データか正解がなければ省略する
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestM1015()
	{
		const fs::path	src		= fs::path(std::u8string(reinterpret_cast<const char8_t*>(HS_SAMPLE_DIR))) / "DATA";
		const fs::path	golden	= std::u8string(reinterpret_cast<const char8_t*>(HS_GOLDEN_DIR));
		if (!fs::exists(src / "M1015.tmd") || !fs::exists(golden / "integ" / "integ.tsv"))
		{
			std::printf("M1015: skipped\n");
			return;
		}
		// 作業フォルダーへの複写-------------------------------------------------------------------
		const fs::path	dir	= s_dir / "m1015";
		fs::create_directories(dir);
		for (const char* psz : { "M1015.fcf", "M1015.idc", "M1015.mcc" })
		{
			fs::copy_file(src / psz, dir / psz, fs::copy_options::overwrite_existing);
		}
		// 補正して読む値が旧版と同じになる写しを保存して開く---------------------------------------
		CHsDataMF	org;
		HS_CHECK(org.Load(ToWx(src / "M1015.tmd").utf8_str()) == EHsLoadResult::Ok);
		CHsDataMF			clamped	= HsTestClampTail(org);
		HsTmdSaveOption		save;
		save.eMagic	= org.GetMagicType();
		HS_CHECK(HsSaveTmd(clamped, ToWx(dir / "M1015.tmd").utf8_str(), save) == EHsSaveResult::Ok);
		CMainFrame*	pFrame	= new CMainFrame(ToWx(s_dir / "m1015.ini"));
		CMainFrame&	frame	= *pFrame;
		const CHsDataMF&	data	= frame.GetDoc().GetData();
		CAnalysisState&		anal	= frame.GetDoc().Anal();
		wxStopWatch	watch;

		// 開く → 演算=============================================================================
		HS_CHECK(frame.OpenFile(ToWx(dir / "M1015.tmd")));
		const int	nOrg	= data.GetChannels();
		HS_CHECK(nOrg == org.GetChannels() && data.GetAbsSteps() == org.GetAbsSteps() && data.GetSteps() == org.GetSteps()
			&& data.GetStepSize() == clamped.GetStepSize() && std::memcmp(data.GetRawData(), clamped.GetRawData(),
				static_cast<size_t>(clamped.GetRawSize())) == 0);
		for (int ch = 0; ch < nOrg; ++ch)
		{
			HS_CHECK(data.GetDelaySteps(ch) == org.GetDelaySteps(ch));
		}
		s_ui.astrFile.push_back(ToWx(dir / "M1015.fcf"));
		Menu(frame, ID_FORMULA_OPEN);
		s_ui.astrMessage.clear();
		Menu(frame, ID_FORMULA_RUN);
		HS_CHECK(s_ui.astrMessage.empty() && data.GetChannels() == 60 && nOrg == 46);
		HS_CHECK(frame.GetStatusBar()->GetStatusText(STATUS_DATA_SIZE).StartsWith("60 ch"));
		// 演算の出力を正解と照合-------------------------------------------------------------------
		{
			int	nOutputs	= 0;
			int	nDiff		= 0;
			for (const Fields& f : ReadTable(golden / "formula" / "M1015" / "index.tsv"))
			{
				if (f.size() < 3 || f[0].rfind("out", 0) != 0)
				{
					continue;
				}
				const int	nCh		= std::atoi(f[1].c_str());
				std::FILE*	fp		= nullptr;
				const fs::path	bin	= golden / "formula" / "M1015" / (f[0] + ".bin");
				std::vector<float>	af(static_cast<size_t>(data.GetAbsSteps()));
				if (_wfopen_s(&fp, bin.c_str(), L"rb") == 0 && fp)
				{
					HS_CHECK(std::fread(af.data(), sizeof(float), af.size(), fp) == af.size());
					std::fclose(fp);
				}
				++nOutputs;
				// 生値をそのまま比べる
				const uint32_t	dwOffset	= data.GetChannel(nCh).GetOffsetInStep();
				for (int64_t i = 0; i < data.GetAbsSteps(); ++i)
				{
					float	fV	= 0.0f;
					std::memcpy(&fV, data.GetRawData() + i * data.GetStepSize() + dwOffset, sizeof(float));
					const float	fG	= af[static_cast<size_t>(i)];
					nDiff += (std::memcmp(&fV, &fG, sizeof(float)) == 0 || (fV != fV && fG != fG)) ? 0 : 1;
				}
			}
			std::printf("golden formula: %d outputs, %d differ\n", nOutputs, nDiff);
			HS_CHECK(nOutputs == 14 && nDiff == 0);
		}

		// 読み取り線 → 統計=======================================================================
		frame.SwitchView(VIEW_GRAPH);
		// 読み取り線の位置をファイルに保存して読み込ませる
		const auto	Rlp	= [&frame](std::initializer_list<int64_t> an)
		{
			CHsReadLine	lines;
			for (const int64_t n : an)
			{
				lines.Add(n);
			}
			const wxString	str	= ToWx(s_dir / "m.rlp");
			HS_CHECK(lines.Save(str.utf8_str()));
			s_ui.astrFile.push_back(str);
			Menu(frame, ID_LINE_OPEN);
		};
		const std::vector<Fields>	stat	= ReadTable(golden / "stat" / "stat.tsv");
		Rlp({ 0, 1000, 5000 });
		Numbers({ 0, 660, 1 });
		Menu(frame, ID_STAT);
		CompareGoldenStat(anal.stat, stat, "part_delay", nOrg);
		HS_CHECK(SameStat(frame, Segments({ { 0, 660 }, { 1000, 660 }, { 5000, 660 } })));
		// 「遅れ時間を無視」は統計に効く-----------------------------------------------------------
		Rlp({ 0, 3000 });
		Menu(frame, ID_VIEW_IGNORE_DELAY);
		Numbers({ 24, 135, 1 });
		Menu(frame, ID_STAT);
		CompareGoldenStat(anal.stat, stat, "part_offset_nodelay", nOrg);
		Menu(frame, ID_VIEW_IGNORE_DELAY);
		// 読み取り線の間、交互---------------------------------------------------------------------
		Rlp({ 0, 500, 800, 2000, 7000, 11001 });
		Menu(frame, ID_STAT_ALTERNATE);
		Numbers({ 1 });
		Menu(frame, ID_STAT_BETWEEN);
		CompareGoldenStat(anal.stat, stat, "dur_alternate", nOrg);
		Menu(frame, ID_STAT_ALTERNATE);

		// 積算=====================================================================================
		Rlp({ 0, 3300, 7000 });
		s_ui.astrFile.push_back(ToWx(dir / "M1015.idc"));
		Menu(frame, ID_INTEG_OPEN);
		s_ui.astrMessage.clear();
		Menu(frame, ID_INTEG_RUN);
		HS_CHECK(s_ui.astrMessage.empty() && anal.bIntegCalculated);
		// 合計と値を正解と照合---------------------------------------------------------------------
		{
			int	nChecked	= 0;
			int	nDiff		= 0;
			for (const Fields& f : ReadTable(golden / "integ" / "integ.tsv"))
			{
				if (f.size() < 7 || f[0] != "M1015_multipos" || (f[5] != "sum" && f[5] != "result_value" && f[5] != "value"))
				{
					continue;
				}
				const int	nPos	= std::atoi(f[1].c_str());
				const int	nStep	= std::atoi(f[2].c_str());
				const int	nItem	= std::atoi(f[3].c_str());
				++nChecked;
				if (nPos >= anal.integ.GetPositionCount() || nStep >= anal.integ.GetStepCount()
					|| nItem >= anal.integ.GetItemCount())
				{
					++nDiff;
					continue;
				}
				const double	d	= f[5] == "sum" ? anal.integ.GetSum(nPos, nStep, nItem)
					: anal.integ.GetValue(nPos, nStep, nItem);
				nDiff += SameHex(f[6], d) ? 0 : 1;
			}
			std::printf("golden integ: %d values, %d differ\n", nChecked, nDiff);
			HS_CHECK(nChecked > 0 && nDiff == 0);
		}
		CompareGoldenStat(anal.stat, ReadTable(golden / "integ" / "integ_stat.tsv"), "M1015_multipos", 1000);
		HS_CHECK(SameTable(Table(frame, RESULT_INTEG), IntegTable(frame, anal.integ)));
		// 画像-------------------------------------------------------------------------------------
		frame.GetResult().SelectPage(RESULT_INTEG);
		CaptureOffscreen(frame, "m1015_integ_graphview");
		frame.SwitchView(VIEW_RESULT);
		CaptureOffscreen(frame, "m1015_res_integ");
		frame.GetResult().SelectPage(RESULT_AVG);
		CaptureOffscreen(frame, "m1015_res_avg");
		frame.SwitchView(VIEW_GRAPH);

		// 複数区間=================================================================================
		Rlp({ 0, 1000, 5000 });
		s_ui.astrFile.push_back(ToWx(dir / "M1015.mcc"));
		Menu(frame, ID_MULTI_OPEN);
		Menu(frame, ID_MULTI_RUN);
		CompareGoldenStat(anal.stat, stat, "multi_M1015", nOrg);

		// フィルター===============================================================================
		s_ui.adlg.push_back([](wxDialog& dlg)
		{
			Choose(dlg, CFilterDlg::ID_ITEM, 1);
			return Ok(dlg);
		});
		Menu(frame, ID_FILTER);
		HS_CHECK(data.GetChannels() == 61);

		// 2次元頻度================================================================================
		s_ui.adlg.push_back([](wxDialog& dlg)
		{
			Choose(dlg, CHist2DDlg::ID_ITEM, 0);
			Choose(dlg, CHist2DDlg::ID_ITEM + CHist2DDlg::ID_AXIS - CHist2DDlg::ID_ITEM, 1);
			return Ok(dlg);
		});
		Menu(frame, ID_HIST2D);
		CHsHist2DResult	hist;
		HS_CHECK(HsCalcHist2D(data, anal.histX, anal.histY, frame.GetDoc().GetStart(), frame.GetDoc().GetEnd(), hist)
			== EHsAnalResult::Ok);
		HS_CHECK(SameTable(Table(frame, RESULT_HIST2D), CHsHist2DTable(hist)));

		// 全コピー=================================================================================
		Numbers({ 4, 500 });
		Menu(frame, ID_COPY_STAT);
		HS_CHECK(s_ui.strClip == ToWx(HsStatAllCopyText(anal.stat, 4, 500, true, CHsIntArray(), &frame.GetDoc().GetData(),
			&frame.GetSettings().m_dateStyle)) && !s_ui.strClip.empty());
		// フィルターは補正なしで読むので、元のデータの行に戻す(計算式の結果は残る)-----------------
		HsTestRestoreTail(const_cast<CHsDataMF&>(data), org);
		TestFilterGolden(frame, golden);
		std::printf("M1015: %ld ms\n", watch.Time());
		frame.Destroy();
		Pump();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	RunTests
	// [機能]	一時フォルダーにデータを作り、解析の試験を順に実行する
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestEvents
	// [機能]	イベント一覧の条件の画面、結果のページ、行からグラフへの移動、前後の移動、コピーを確かめる
	// [引数]	frame	: メインウィンドウ
	// [戻値]	なし
	// [備考]	欠測が3か所ある 2000点のデータと、震度のチャンネルを使う
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestEvents(CMainFrame& frame)
	{
		// データ-----------------------------------------------------------------------------------
		std::vector<HSS_TMD_DATAINFO>	info	= { HsTestInfo("ACC"), HsTestInfo("STN_INT") };
		for (HSS_TMD_DATAINFO& item : info)
		{
			item.fMax		= 65535.0f;
			item.fFull		= 65535.0f;
			item.fMinLimit	= -1.0f;
			item.fMaxLimit	= 60000.0f;
		}
		std::vector<uint16_t>	data;
		for (int i = 0; i < 2000; ++i)
		{
			const bool	bGap	= i == 0 || i == 200 || i == 600;
			data.push_back(static_cast<uint16_t>(bGap ? 65535 : i % 700));
			data.push_back(static_cast<uint16_t>(i < 600 ? 3 : 5));
		}
		const fs::path	dir	= s_dir / "events";
		fs::create_directories(dir);
		CHsDataMF	mf;
		HS_CHECK(HsTestLoadU16(mf, dir, info, data));
		HS_CHECK(frame.OpenFile(ToWx(dir / "t.tmd")));
		CMuFTDRDoc&		doc		= frame.GetDoc();
		CAnalysisState&	anal	= doc.Anal();
		doc.EditFileInfo(EHsFileItem::StartTime, "2026/01/02-03:04:05");
		doc.SetModified(false);
		HS_CHECK(Enabled(frame, ID_EVENT_LIST) && !Enabled(frame, ID_EVENT_PREV) && !Enabled(frame, ID_EVENT_NEXT));

		// 取消では何も変わらない-------------------------------------------------------------------
		frame.SwitchView(VIEW_GRAPH);
		s_ui.adlg.push_back([](wxDialog& dlg)
		{
			HS_CHECK(dynamic_cast<CEventListDlg*>(&dlg) != nullptr);
			Choose(dlg, CEventListDlg::ID_KIND, 1);
			return static_cast<int>(wxID_CANCEL);
		});
		Menu(frame, ID_EVENT_LIST);
		HS_CHECK(!anal.event.bDone && anal.eventCond.eKind == EHsEventKind::Missing && frame.GetView() == VIEW_GRAPH);

		// 条件の画面。欠測の長さは、欠測で区切るときだけ-------------------------------------------
		s_ui.adlg.push_back([](wxDialog& dlg)
		{
			wxWindow*	pMissing	= dlg.FindWindow(CEventListDlg::ID_MISSING);
			Choose(dlg, CEventListDlg::ID_KIND, 2);
			HS_CHECK(!pMissing->IsEnabled());
			CaptureOffscreen(dlg, "dlg_event_pair");
			Choose(dlg, CEventListDlg::ID_KIND, 0);
			HS_CHECK(pMissing->IsEnabled());
			CaptureOffscreen(dlg, "dlg_event");
			return Ok(dlg);
		});
		Menu(frame, ID_EVENT_LIST);
		HS_CHECK(frame.GetView() == VIEW_RESULT && frame.GetResult().GetPage() == RESULT_EVENT);
		HS_CHECK(anal.event.aEvent.GetSize() == 3 && Table(frame, RESULT_EVENT).GetRows() == 4);
		HS_CHECK(Table(frame, RESULT_EVENT).GetText(2, CHsEventTable::COL_START) == "201");
		HS_CHECK(Table(frame, RESULT_EVENT).GetText(2, CHsEventTable::COL_STATION) == "STN_INT");
		HS_CHECK(Enabled(frame, ID_EVENT_NEXT) == false);		// グラフの画面だけ
		frame.SetClientSize(frame.FromDIP(wxSize(960, 600)));
		CaptureOffscreen(frame, "res_event");

		// コピー-----------------------------------------------------------------------------------
		CTableGrid&	table	= frame.GetResult().GetGrid(RESULT_EVENT);
		wxGrid&		grid	= table.GetGrid();
		grid.SelectRow(2);
		s_ui.strClip.clear();
		Menu(frame, wxID_COPY);
		HS_CHECK(s_ui.strClip.Contains("201") && s_ui.strClip.Contains("STN_INT"));

		// 行の Enter とダブルクリックで、区間を表示する--------------------------------------------
		grid.SetGridCursor(2, 1);
		Key(grid, wxEVT_KEY_DOWN, WXK_RETURN);
		HS_CHECK(frame.GetView() == VIEW_GRAPH && doc.GetStart() == 182 && doc.GetEnd() == 618);
		Menu(frame, ID_VIEW_PREVIOUS);
		HS_CHECK(doc.GetStart() == 0 && doc.GetEnd() == 1999);
		frame.SwitchView(VIEW_RESULT);
		wxGridEvent	event(grid.GetId(), wxEVT_GRID_CELL_LEFT_DCLICK, &grid, 1, 1);
		grid.GetEventHandler()->ProcessEvent(event);
		HS_CHECK(frame.GetView() == VIEW_GRAPH && doc.GetStart() == 0 && doc.GetEnd() == 216);

		// 前後のイベント---------------------------------------------------------------------------
		HS_CHECK(Enabled(frame, ID_EVENT_PREV) && Enabled(frame, ID_EVENT_NEXT));
		Menu(frame, ID_EVENT_NEXT);
		HS_CHECK(doc.GetStart() == 182 && doc.GetEnd() == 618);
		Menu(frame, ID_EVENT_NEXT);
		const int64_t	nStart	= doc.GetStart();
		HS_CHECK(nStart > 182);
		Menu(frame, ID_EVENT_NEXT);			// この先はない
		HS_CHECK(doc.GetStart() == nStart);
		Menu(frame, ID_EVENT_PREV);
		HS_CHECK(doc.GetStart() == 182 && doc.GetEnd() == 618);
		CaptureOffscreen(frame, "graph_event");

		// 中止では前の一覧を保つ。読み直すと消える-------------------------------------------------
		s_ui.adlg.push_back([](wxDialog& dlg)
		{
			Choose(dlg, CEventListDlg::ID_KIND, 1);
			return Ok(dlg);
		});
		s_ui.bCancel = true;
		Menu(frame, ID_EVENT_LIST);
		s_ui.bCancel = false;
		HS_CHECK(anal.event.aEvent.GetSize() == 3 && frame.GetView() == VIEW_GRAPH);
		HS_CHECK(frame.OpenFile(ToWx(s_dir / "main" / "t.tmd")));
		HS_CHECK(!anal.event.bDone && Table(frame, RESULT_EVENT).GetRows() == 1);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Mouse
	// [機能]	図にマウスのイベントを送る
	// [引数]	graph	: 図
	//			type	: イベントの種類
	//			x, y	: 画像の画素の位置
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Mouse(CSpectrumGraph& graph, wxEventType type, int x, int y)
	{
		const double	d	= graph.GetContentScaleFactor();
		wxMouseEvent	event(type);
		event.SetPosition(wxPoint(static_cast<int>(x / d), static_cast<int>(y / d)));
		event.SetEventObject(&graph);
		graph.GetEventHandler()->ProcessEvent(event);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestSpectrum
	// [機能]	スペクトルの画面の条件の変更、拡大、マウスの位置の表示、コピー、中止を確かめる
	// [引数]	frame	: メインウィンドウ
	// [戻値]	なし
	// [備考]	100Hz で、5Hz と 12Hz の正弦波を持つ 2チャンネル
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestSpectrum(CMainFrame& frame)
	{
		// データ-----------------------------------------------------------------------------------
		std::vector<HSS_TMD_DATAINFO>	info	= { HsTestInfo("A"), HsTestInfo("B") };
		for (HSS_TMD_DATAINFO& item : info)
		{
			item.fMax	= 65535.0f;
			item.fFull	= 65535.0f;
		}
		std::vector<uint16_t>	data;
		for (int i = 0; i < 4000; ++i)
		{
			const double	t	= i / 100.0;
			data.push_back(static_cast<uint16_t>(30000 + 1000 * std::sin(2 * 3.14159265358979 * 5 * t)
				+ 300 * std::sin(2 * 3.14159265358979 * 12 * t)));
			data.push_back(static_cast<uint16_t>(30000 + 500 * std::sin(2 * 3.14159265358979 * 12 * t)));
		}
		const fs::path	dir	= s_dir / "spectrum";
		fs::create_directories(dir);
		CHsDataMF	mf;
		HS_CHECK(HsTestLoadU16(mf, dir, info, data, 100.0f));
		HS_CHECK(frame.OpenFile(ToWx(dir / "t.tmd")));
		CMuFTDRDoc&				doc	= frame.GetDoc();
		CHsLineChartCfgArray	cfg	= doc.GetCfg();
		for (int i = 1; i < cfg.GetSize(); ++i)
		{
			cfg[i].m_bDisp		= i <= 2;
			cfg[i].m_nChannel	= i <= 2 ? i - 1 : 0;
		}
		doc.ApplyCfg(cfg);
		doc.GetLines().Add(0);
		doc.GetLines().Add(3000);
		doc.NotifyLines();
		doc.ShowAll();
		doc.Anal().spectrum = HsSpectrumSetting();
		frame.SwitchView(VIEW_GRAPH);
		HS_CHECK(Enabled(frame, ID_SPECTRUM));

		// 最初の計算の中止では、画面を開かない-----------------------------------------------------
		const int	nDialog	= s_ui.nDialog;
		s_ui.bCancel = true;
		Menu(frame, ID_SPECTRUM);
		s_ui.bCancel = false;
		HS_CHECK(s_ui.nDialog == nDialog);

		// 画面の操作-------------------------------------------------------------------------------
		s_ui.adlg.push_back([](wxDialog& dlg)
		{
			CSpectrumDlg*	p	= dynamic_cast<CSpectrumDlg*>(&dlg);
			HS_CHECK(p != nullptr);
			dlg.Move(-30000, -30000);
			dlg.ShowWithoutActivating();
			dlg.Move(-30000, -30000);
			Pump();
			const CHsSpectrumResult&	result	= p->GetResult();
			HS_CHECK(result.aLine.GetSize() == 2 && result.aLine[0].nFft == 512);
			const CHsSpectrumLine&	a	= result.aLine[0];
			HS_CHECK(std::fabs(a.GetFreq(a.FindPeak(0, 50)) - 5.0) < 0.2);
			CSpectrumGraph*	pGraph	= Child<CSpectrumGraph>(dlg, CSpectrumDlg::ID_GRAPH);
			wxWindow*		pInfo	= dlg.FindWindow(CSpectrumDlg::ID_INFO_FIRST);
			HS_CHECK(pInfo->GetLabel().Contains(U("区切り 14")));
			CaptureOffscreen(dlg, "dlg_spectrum");

			// マウスの位置の表示と、ドラッグの拡大-------------------------------------------------
			const wxRect	rc	= pGraph->GetPlotRect();
			wxWindow*		pHover	= dlg.FindWindow(CSpectrumDlg::ID_HOVER);
			Mouse(*pGraph, wxEVT_MOTION, rc.x + rc.width / 2, rc.y + rc.height / 2);
			HS_CHECK(pHover->GetLabel().Contains(U("周波数")) && pHover->GetLabel().Contains(U("周期")));
			double	dLo	= 0.0;
			double	dHi	= 0.0;
			pGraph->GetXRange(dLo, dHi);
			HS_CHECK(std::fabs(dLo - 100.0 / 512) < 1e-9 && std::fabs(dHi - 50.0) < 1e-9);
			Mouse(*pGraph, wxEVT_LEFT_DOWN, rc.x + rc.width / 2, rc.y + 5);
			Mouse(*pGraph, wxEVT_MOTION, rc.x + rc.width * 3 / 4, rc.y + 5);
			Mouse(*pGraph, wxEVT_LEFT_UP, rc.x + rc.width * 3 / 4, rc.y + 5);
			double	dLo2	= 0.0;
			double	dHi2	= 0.0;
			pGraph->GetXRange(dLo2, dHi2);
			HS_CHECK(pGraph->IsZoomed() && dLo2 > dLo && dHi2 < dHi && dLo2 < dHi2);
			CaptureOffscreen(dlg, "dlg_spectrum_zoom");
			Mouse(*pGraph, wxEVT_LEFT_DCLICK, rc.x + 10, rc.y + 10);
			HS_CHECK(!pGraph->IsZoomed());

			// 量と軸-------------------------------------------------------------------------------
			Choose(dlg, CSpectrumDlg::ID_QUANTITY, 2);
			Child<wxCheckBox>(dlg, CSpectrumDlg::ID_LOG_X)->SetValue(false);
			Fire(dlg, wxEVT_CHECKBOX, CSpectrumDlg::ID_LOG_X);
			pGraph->GetXRange(dLo, dHi);
			HS_CHECK(dLo == 0.0);
			Child<wxCheckBox>(dlg, CSpectrumDlg::ID_LOG_Y)->SetValue(false);
			Fire(dlg, wxEVT_CHECKBOX, CSpectrumDlg::ID_LOG_Y);
			pGraph->GetYRange(dLo, dHi);
			HS_CHECK(dLo == 0.0 && dHi > 0.0);
			CaptureOffscreen(dlg, "dlg_spectrum_linear");

			// 点数、窓、範囲の変更で計算し直す。中止では前のまま-----------------------------------
			Choose(dlg, CSpectrumDlg::ID_FFT, 3);
			HS_CHECK(p->GetResult().aLine[0].nFft == 1024);
			Choose(dlg, CSpectrumDlg::ID_WINDOW, 2);
			Choose(dlg, CSpectrumDlg::ID_RANGE, 2);
			HS_CHECK(p->GetResult().aLine[0].nPoints == 3000 && p->GetSetting().eRange == EHsSpecRange::Lines);
			s_ui.bCancel = true;
			Choose(dlg, CSpectrumDlg::ID_RANGE, 1);
			s_ui.bCancel = false;
			HS_CHECK(p->GetResult().aLine[0].nPoints == 3000 && p->GetSetting().eRange == EHsSpecRange::Lines
				&& Child<wxChoice>(dlg, CSpectrumDlg::ID_RANGE)->GetSelection() == 2);
			// 点数が足りなければ、計算できない
			Choose(dlg, CSpectrumDlg::ID_FFT, 6);
			HS_CHECK(!p->GetResult().aLine[0].IsValid() && pInfo->GetLabel().Contains(U("計算できない")));
			Choose(dlg, CSpectrumDlg::ID_FFT, 3);

			// コピー-------------------------------------------------------------------------------
			s_ui.strClip.clear();
			Push(dlg, CSpectrumDlg::ID_COPY_VALUE);
			HS_CHECK(s_ui.strClip.StartsWith(U("周波数[Hz]\tA")) && s_ui.strClip.Freq('\n') >= 513);
			HS_CHECK(s_ui.strClip.BeforeFirst('\n').Freq('\t') == 2);
			const int	nPicture	= s_ui.nPicture;
			Push(dlg, CSpectrumDlg::ID_COPY_GRAPH);
			HS_CHECK(s_ui.nPicture == nPicture + 1);
			// SVG の保存。取消と、書けない場所では知らせるだけ
			const fs::path	svg	= s_dir / "spectrum" / u8"図.svg";
			s_ui.astrFile.push_back(ToWx(svg));
			Push(dlg, CSpectrumDlg::ID_SAVE_SVG);
			wxString	strSvg;
			{
				wxFFile	file(ToWx(svg), "rb");
				HS_CHECK(file.IsOpened() && file.ReadAll(&strSvg, wxConvUTF8));
			}
			HS_CHECK(strSvg.Contains("<svg") && strSvg.Contains("</svg>") && strSvg.Contains(U("周波数")));
			if (!g_strHsTestPng.empty())
			{
				wxCopyFile(ToWx(svg), g_strHsTestPng + "/spectrum.svg");
			}
			// 縦軸の項目名は回転して書き、線の幅は 0.75pt (300dpi で 3画素)
			HS_CHECK(strSvg.Contains("rotate(-90") && strSvg.Contains("stroke-width:3") && !strSvg.Contains("stroke-width:8"));
			// 一覧のコピー。見出しと、線ごとの1行
			Push(dlg, CSpectrumDlg::ID_COPY_LIST);
			HS_CHECK(s_ui.strClip.StartsWith(U("項目名\t最大の周波数[Hz]\t周期[s]\t区切り[個]\t欠測で除外[個]\nA\t"))
				&& s_ui.strClip.Freq('\n') == 2 && s_ui.strClip.Freq('\t') == 12);
			double	dPeak	= 0.0;		// 一覧の表示と同じ値
			const wxString	strPeak	= s_ui.strClip.AfterFirst('\n').AfterFirst('\t').BeforeFirst('\t');
			HS_CHECK(strPeak.ToCDouble(&dPeak) && std::fabs(dPeak - 5.0) < 0.1 && pInfo->GetLabel().Contains(strPeak));
			// 図の設定。取消では変えない
			s_ui.adlg.push_back([](wxDialog& set)
			{
				Child<wxTextCtrl>(set, CSpectrumPictureDlg::ID_LINE_WIDTH)->ChangeValue("5");
				return static_cast<int>(wxID_CANCEL);
			});
			Push(dlg, CSpectrumDlg::ID_PICTURE_SETTING);
			// 範囲外の線の幅では閉じない。フォントを選んで、OK で覚える
			s_ui.adlg.push_back([](wxDialog& set)
			{
				wxTextCtrl*	pWidth	= Child<wxTextCtrl>(set, CSpectrumPictureDlg::ID_LINE_WIDTH);
				HS_CHECK(pWidth->GetValue() == "0.75");
				pWidth->ChangeValue("20");
				const size_t	n	= s_ui.astrMessage.size();
				HS_CHECK(Ok(set) == wxID_CANCEL && s_ui.astrMessage.size() == n + 1);
				pWidth->ChangeValue("2");
				Child<wxTextCtrl>(set, CSpectrumPictureDlg::ID_FRAME_WIDTH)->ChangeValue("1.5");
				Child<wxTextCtrl>(set, CSpectrumPictureDlg::ID_GRID_WIDTH)->ChangeValue("0.25");
				s_ui.adwFontHeight = { 140, 180, 120, 100 };
				Push(set, CSpectrumPictureDlg::ID_VALUE_FONT);
				Push(set, CSpectrumPictureDlg::ID_LABEL_FONT);
				Push(set, CSpectrumPictureDlg::ID_LEGEND_FONT);
				Push(set, CSpectrumPictureDlg::ID_CAPTION_FONT);
				HS_CHECK(set.FindWindow(CSpectrumPictureDlg::ID_VALUE_TEXT)->GetLabel().EndsWith(",14.0"));
				CaptureOffscreen(set, "dlg_spectrum_setting");
				return Ok(set);
			});
			Push(dlg, CSpectrumDlg::ID_PICTURE_SETTING);
			{
				wxTextFile	ini(ToWx(s_dir / "ui.ini"));
				wxString	strIni;
				HS_CHECK(ini.Open(wxConvISO8859_1));
				for (size_t i = 0; i < ini.GetLineCount(); ++i)
				{
					strIni += ini[i] + "\n";
				}
				HS_CHECK(strIni.Contains("[Spectrum Picture]") && strIni.Contains("LineWidth=2\n")
					&& strIni.Contains("ValueSize=140\n") && strIni.Contains("LabelSize=180\n")
					&& strIni.Contains("LegendSize=120\n") && strIni.Contains("CaptionSize=100\n")
					&& strIni.Contains("FrameWidth=1.5\n") && strIni.Contains("GridWidth=0.25\n"));
			}
			s_ui.astrFile.push_back(ToWx(svg));
			Push(dlg, CSpectrumDlg::ID_SAVE_SVG);
			{
				wxFFile	file(ToWx(svg), "rb");
				HS_CHECK(file.IsOpened() && file.ReadAll(&strSvg, wxConvUTF8));
			}
			HS_CHECK(strSvg.Contains("stroke-width:8"));
			// 次に開くと読み、既定に戻すで戻る
			s_ui.adlg.push_back([](wxDialog& set)
			{
				HS_CHECK(Child<wxTextCtrl>(set, CSpectrumPictureDlg::ID_LINE_WIDTH)->GetValue() == "2");
				Push(set, CSpectrumPictureDlg::ID_DEFAULT);
				HS_CHECK(Child<wxTextCtrl>(set, CSpectrumPictureDlg::ID_LINE_WIDTH)->GetValue() == "0.75");
				return Ok(set);
			});
			Push(dlg, CSpectrumDlg::ID_PICTURE_SETTING);
			const size_t	nFailed	= s_ui.astrMessage.size();
			s_ui.astrFile.push_back(wxString());
			Push(dlg, CSpectrumDlg::ID_SAVE_SVG);
			HS_CHECK(s_ui.astrMessage.size() == nFailed);
			s_ui.astrFile.push_back(ToWx(s_dir / "nodir" / "a.svg"));
			Push(dlg, CSpectrumDlg::ID_SAVE_SVG);
			HS_CHECK(s_ui.astrMessage.size() == nFailed + 1);
			// 一覧の幅。画面を広げても保つ
			wxSplitterWindow*	pSplitter	= Child<wxSplitterWindow>(dlg, CSpectrumDlg::ID_SPLITTER);
			HS_CHECK(std::abs(p->GetListWidth() - 230) <= 2);
			pSplitter->SetSashPosition(pSplitter->GetSashPosition() - dlg.FromDIP(100));
			HS_CHECK(std::abs(p->GetListWidth() - 330) <= 2);
			dlg.SetSize(dlg.GetSize() + wxSize(120, 40));
			Pump();
			HS_CHECK(std::abs(p->GetListWidth() - 330) <= 2);
			CaptureOffscreen(dlg, "dlg_spectrum_wide");
			// 線のチェックを外すと、コピーからも除く
			Child<wxCheckBox>(dlg, CSpectrumDlg::ID_LINE_FIRST)->SetValue(false);
			Fire(dlg, wxEVT_CHECKBOX, CSpectrumDlg::ID_LINE_FIRST);
			Push(dlg, CSpectrumDlg::ID_COPY_VALUE);
			HS_CHECK(s_ui.strClip.StartsWith(U("周波数[Hz]\tB")) && s_ui.strClip.BeforeFirst('\n').Freq('\t') == 1);
			Child<wxCheckBox>(dlg, CSpectrumDlg::ID_LINE_FIRST + 1)->SetValue(false);
			Fire(dlg, wxEVT_CHECKBOX, CSpectrumDlg::ID_LINE_FIRST + 1);
			const size_t	nMessage	= s_ui.astrMessage.size();
			Push(dlg, CSpectrumDlg::ID_COPY_VALUE);
			HS_CHECK(s_ui.astrMessage.size() == nMessage + 1);
			Push(dlg, CSpectrumDlg::ID_COPY_LIST);
			HS_CHECK(s_ui.astrMessage.size() == nMessage + 2);
			dlg.Hide();
			return static_cast<int>(wxID_CANCEL);
		});
		Menu(frame, ID_SPECTRUM);
		HS_CHECK(doc.Anal().spectrum.eRange == EHsSpecRange::Lines && doc.Anal().spectrum.nFft == 1024
			&& doc.Anal().spectrum.eQuantity == EHsSpecQuantity::Psd && !doc.Anal().spectrum.bLogY);

		// 条件は覚えている-------------------------------------------------------------------------
		s_ui.adlg.push_back([](wxDialog& dlg)
		{
			HS_CHECK(Child<wxChoice>(dlg, CSpectrumDlg::ID_FFT)->GetSelection() == 3);
			HS_CHECK(std::abs(dynamic_cast<CSpectrumDlg&>(dlg).GetListWidth() - 330) <= 2);
			HS_CHECK(!Child<wxCheckBox>(dlg, CSpectrumDlg::ID_LOG_X)->GetValue());
			return static_cast<int>(wxID_CANCEL);
		});
		Menu(frame, ID_SPECTRUM);
		doc.Anal().spectrum = HsSpectrumSetting();
		doc.GetLines().RemoveAll();
		doc.NotifyLines();
		doc.SetModified(false);
	}

	void RunTests()
	{
		// 一時フォルダーとデータの用意-------------------------------------------------------------
		s_dir = fs::temp_directory_path() / HsTestTempName(u8"hs_uia_");
		fs::remove_all(s_dir);
		fs::create_directories(s_dir);
		const wxString	strFile	= MakeTmd("main", 4, 1000);
		CMainFrame*	pFrame	= new CMainFrame(ToWx(s_dir / "ui.ini"));
		// データがないときの試験-------------------------------------------------------------------
		std::printf("-- NoData\n");
		TestNoData(*pFrame);
		pFrame->GetDoc().Anal().formula.SetFormaula("");
		pFrame->GetDoc().Anal().formula.ClearOutput();
		// データを開いてからの試験-----------------------------------------------------------------
		HS_CHECK(pFrame->OpenFile(strFile));
		std::printf("-- Formula\n");
		TestFormula(*pFrame);
		std::printf("-- Stat\n");
		TestStat(*pFrame);
		std::printf("-- Numbers\n");
		TestNumberFields(*pFrame);
		TestClipData(*pFrame);
		std::printf("-- MultiAndInteg\n");
		TestMultiAndInteg(*pFrame);
		std::printf("-- FilterAndHist\n");
		TestFilterAndHist(*pFrame);
		std::printf("-- Popups\n");
		TestPopups(*pFrame);
		CaptureAll(*pFrame);
		std::printf("-- Reload\n");
		TestReload(*pFrame, strFile);
		std::printf("-- FilterList\n");
		TestFilterList(*pFrame);
		std::printf("-- Events\n");
		TestEvents(*pFrame);
		std::printf("-- Spectrum\n");
		TestSpectrum(*pFrame);
		pFrame->Destroy();
		Pump();
		// 実データの試験と後始末-------------------------------------------------------------------
		std::printf("-- M1015\n");
		TestM1015();
		HS_CHECK(s_ui.adlg.empty() && s_ui.astrFile.empty());
		std::error_code	ec;
		fs::remove_all(s_dir, ec);
	}
}

// 試験用のアプリケーションを登録する(HsTestUi.h)
wxIMPLEMENT_APP_NO_MAIN(CHsTestApp);

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	main
// [機能]	wxWidgets を初期化して解析の画面の試験を実行する
// [引数]	argc	: 引数の数
//			argv	: 引数。--png <出力フォルダー> で画像を保存する
// [戻値]	0:全部成功、1:失敗あり、または初期化の失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int main(int argc, char** argv)
{
	return HsTestGuiMain(argc, argv, s_ui, RunTests);
}
