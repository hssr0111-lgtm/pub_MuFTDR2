//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	test_ui_textcfg.cpp
//	目的		:	読込設定の作成の画面と、テキストが読めなかったときの流れを確かめる
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <functional>

#include <wx/button.h>
#include <wx/choice.h>
#include <wx/dnd.h>
#include <wx/grid.h>
#include <wx/radiobut.h>
#include <wx/textctrl.h>

#include "HsTest.h"
#include "HsTestUi.h"
#include "CommandIds.h"
#include "MainFrame.h"
#include "TextCfgDlg.h"
#include "UiHost.h"

namespace fs = std::filesystem;

namespace
{
	// 画面の代わり。メッセージと確認を記録し、読込設定の画面は試験の処理を呼ぶ
	class CTestUi : public CUiHost
	{
	public:
		void Message(wxWindow*, const wxString& str, long) override		{ astrMessage.Add(str);	}
		bool Confirm(wxWindow*, const wxString& str) override			{ astrConfirm.Add(str); return bAnswer;	}
		int ShowModal(wxDialog& dlg) override
		{
			++nDialog;
			CTextCfgDlg*	pDlg	= dynamic_cast<CTextCfgDlg*>(&dlg);
			return pDlg && onDialog ? onDialog(*pDlg) : wxID_CANCEL;
		}
		wxString AskFile(wxWindow*, const wxString&, const wxString&, const wxString&, const wxString&, bool) override
		{
			return strFile;
		}
		void Clear()	{ astrMessage.clear(); astrConfirm.clear(); nDialog = 0;	}

		wxArrayString						astrMessage, astrConfirm;
		wxString							strFile;
		bool								bAnswer	= true;
		int									nDialog	= 0;
		std::function<int(CTextCfgDlg&)>	onDialog;
	};

	CTestUi		s_ui;
	fs::path	s_dir;

	wxString Write(const fs::path& path, const std::string& str)
	{
		fs::create_directories(path.parent_path());
		std::ofstream(path, std::ios::binary | std::ios::trunc) << str;
		return ToWx(path);
	}

	std::string U8s(const char8_t* psz)	{ return reinterpret_cast<const char*>(psz);	}

	template <class T>
	T* Child(wxWindow& dlg, int nId)	{ return static_cast<T*>(dlg.FindWindow(nId));	}

	void Send(wxWindow* pWnd, wxEventType eType)
	{
		wxCommandEvent	event(eType, pWnd->GetId());
		event.SetEventObject(pWnd);
		pWnd->GetEventHandler()->ProcessEvent(event);
	}

	void Choose(CTextCfgDlg& dlg, int nId, int nSelect)
	{
		wxChoice*	p	= static_cast<wxChoice*>(dlg.FindWindow(nId));
		p->SetSelection(nSelect);
		Send(p, wxEVT_CHOICE);
	}

	void SetCell(CTextCfgDlg& dlg, int nRow, int nCol, const wxString& str)
	{
		wxGrid*	p	= Child<wxGrid>(dlg, CTextCfgDlg::ID_COLUMNS);
		p->SetCellValue(nRow, nCol, str);
		wxGridEvent	event(p->GetId(), wxEVT_GRID_CELL_CHANGED, p, nRow, nCol);
		p->GetEventHandler()->ProcessEvent(event);
	}

	wxString Result(CTextCfgDlg& dlg)	{ return Child<wxTextCtrl>(dlg, CTextCfgDlg::ID_RESULT)->GetValue();	}

	void Press(CTextCfgDlg& dlg, int nId)	{ Send(dlg.FindWindow(nId), wxEVT_BUTTON);	}

	// 見本を開いて、読めなければ作り、試し、保存して開くまで
	void TestSample(CMainFrame& frame)
	{
		const fs::path	dir	= s_dir / u8"sample";
		fs::create_directories(dir);
		fs::copy_file(fs::path(std::u8string(reinterpret_cast<const char8_t*>(HS_DOC_SAMPLE_DIR))) / "sample.csv",
			dir / "sample.csv");
		const wxString	strCsv	= ToWx(dir / "sample.csv");

		// コマンドラインと同じ開き方では聞かない
		s_ui.Clear();
		HS_CHECK(!frame.OpenFile(strCsv));
		HS_CHECK(s_ui.astrMessage.size() == 1 && s_ui.astrConfirm.empty() && s_ui.nDialog == 0);

		// ドロップで聞く。「いいえ」なら何もしない
		s_ui.Clear();
		s_ui.bAnswer = false;
		frame.OpenDropped(strCsv);
		HS_CHECK(s_ui.astrMessage.empty() && s_ui.astrConfirm.size() == 1 && s_ui.nDialog == 0);
		HS_CHECK(s_ui.astrConfirm.size() == 1 && s_ui.astrConfirm[0].Contains(wxString::FromUTF8("読込設定を作りますか")));

		// 「はい」で画面を開く。中止なら開かない
		s_ui.Clear();
		s_ui.bAnswer	= true;
		s_ui.onDialog	= nullptr;
		frame.OpenDropped(strCsv);
		HS_CHECK(s_ui.nDialog == 1 && !frame.GetDoc().HasData() && !fs::exists(dir / "MF_TXT.cfg"));

		// 画面を操作する
		s_ui.Clear();
		s_ui.onDialog	= [&](CTextCfgDlg& dlg)
		{
			const HsTextCfg&	cfg	= dlg.GetCfg();
			HS_CHECK(cfg.nTagLine == 1 && cfg.nDataLine == 2 && cfg.aCol.GetSize() == 5);
			HS_CHECK(Child<wxGrid>(dlg, CTextCfgDlg::ID_PREVIEW)->GetNumberRows() == 50);
			Capture(dlg, "textcfg_sample");

			// 直した欄は、区切りを変えて戻しても残る
			SetCell(dlg, 1, 1, wxString::FromUTF8("室温"));
			Choose(dlg, CTextCfgDlg::ID_DELIM, 1);
			HS_CHECK(cfg.strDelim == CHsString("\t") && cfg.aCol.GetSize() == 1);
			Choose(dlg, CTextCfgDlg::ID_DELIM, 0);
			HS_CHECK(cfg.aCol.GetSize() == 5);
			SetCell(dlg, 1, 1, wxString::FromUTF8("室温"));
			Choose(dlg, CTextCfgDlg::ID_TIME, 1);
			HS_CHECK(cfg.aCol.GetSize() == 5 && ToWx(cfg.aCol[1].strName) == wxString::FromUTF8("室温"));

			// 周期の指定
			Choose(dlg, CTextCfgDlg::ID_PERIOD, 1);
			HS_CHECK(cfg.bFixed && Child<wxTextCtrl>(dlg, CTextCfgDlg::ID_FREQ)->GetValue() == "1");
			Choose(dlg, CTextCfgDlg::ID_PERIOD, 0);

			// 試しに読む。データのフォルダーには何も書かない
			Press(dlg, CTextCfgDlg::ID_TRY);
			HS_CHECK(Result(dlg).Contains(wxString::FromUTF8("読めました: 1800 点")));
			HS_CHECK(Result(dlg).Contains("2026/04/01-09:00:00") && Result(dlg).Contains("TEMP=20.0"));
			HS_CHECK(!fs::exists(dir / "MF_TXT.cfg"));
			Capture(dlg, "textcfg_try");

			// 誤りは知らせる
			wxTextCtrl*	pName	= Child<wxTextCtrl>(dlg, CTextCfgDlg::ID_NAME);
			const wxString	strName	= pName->GetValue();
			pName->SetValue("a[b");
			HS_CHECK(!dlg.Save() && s_ui.astrMessage.size() == 1);
			pName->SetValue(strName);
			SetCell(dlg, 1, 2, "a b");
			HS_CHECK(!dlg.Save() && s_ui.astrMessage.size() == 2);
			SetCell(dlg, 1, 2, "ROOM");

			// プラグインのフォルダーに書けないときは、データのフォルダーを勧める
			HS_CHECK(Child<wxRadioButton>(dlg, CTextCfgDlg::ID_SAVE_PLUGIN)->GetValue());
			s_ui.astrMessage.clear();
			HS_CHECK(!dlg.Save() && s_ui.astrMessage.size() == 1
				&& s_ui.astrMessage[0].Contains(wxString::FromUTF8("データと同じフォルダー")));
			s_ui.astrMessage.clear();
			Child<wxRadioButton>(dlg, CTextCfgDlg::ID_SAVE_DATA)->SetValue(true);
			return dlg.Save() ? wxID_OK : wxID_CANCEL;
		};
		frame.OpenDropped(strCsv);
		HS_CHECK(s_ui.nDialog == 1 && fs::exists(dir / "MF_TXT.cfg"));
		HS_CHECK(frame.GetDoc().HasData() && frame.GetDoc().GetData().GetAbsSteps() == 1800);
		HS_CHECK(s_ui.astrMessage.empty());
		HS_CHECK(ToWx(frame.GetDoc().GetData().GetChannel(1).GetTagName()) == "ROOM");

		// メニューから。同じ名前は確かめて置き換え、開いているファイルは読み直す
		s_ui.Clear();
		s_ui.strFile	= strCsv;
		s_ui.onDialog	= [&](CTextCfgDlg& dlg)
		{
			HS_CHECK(Child<wxRadioButton>(dlg, CTextCfgDlg::ID_SAVE_DATA)->GetValue());
			const std::string	strOld	= ReadAll(dir / "MF_TXT.cfg");
			s_ui.bAnswer = false;
			HS_CHECK(!dlg.Save() && ReadAll(dir / "MF_TXT.cfg") == strOld);
			s_ui.bAnswer = true;
			return dlg.Save() ? wxID_OK : wxID_CANCEL;
		};
		Menu(frame, ID_TEXT_CFG);
		HS_CHECK(s_ui.nDialog == 1 && s_ui.astrConfirm.size() == 2 && frame.GetDoc().HasData());
		HS_CHECK(ToWx(frame.GetDoc().GetData().GetChannel(1).GetTagName()) == "TEMP");
	}

	// 日本語の見出し、読めない条件、対象でないファイル
	void TestOthers(CMainFrame& frame)
	{
		const fs::path	dir	= s_dir / u8"日本語のフォルダー";
		std::string	str	= U8s(u8"計測装置 A-100\n日時,気温(℃),湿度(%),風向,雨量(mm)\n");
		for (int i = 0; i < 20; ++i)
		{
			char	sz[128];
			std::snprintf(sz, sizeof(sz), "2026/07/01 12:%02d:00,%d.%d,%d,%s,0.0\n", i, 25 + i / 5, i % 10, 60 + i,
				reinterpret_cast<const char*>(u8"北西"));
			str += sz;
		}
		const wxString	strCsv	= Write(dir / u8"観測.csv", str);
		s_ui.Clear();
		s_ui.strFile	= strCsv;
		s_ui.onDialog	= [&](CTextCfgDlg& dlg)
		{
			const HsTextCfg&	cfg	= dlg.GetCfg();
			HS_CHECK(cfg.nTagLine == 2 && cfg.nDataLine == 3 && cfg.aCol.GetSize() == 5);
			HS_CHECK(ToWx(cfg.strName) == wxString::FromUTF8("観測") && cfg.aCol[1].strTag == CHsString("CH1"));
			Press(dlg, CTextCfgDlg::ID_TRY);
			HS_CHECK(Result(dlg).Contains(wxString::FromUTF8("読めました: 20 点")));
			Capture(dlg, "textcfg_japanese");
			// 日時の形を間違えると、注意を出し、保存の前に確かめる
			Choose(dlg, CTextCfgDlg::ID_TIME, 3);
			Press(dlg, CTextCfgDlg::ID_TRY);
			HS_CHECK(Result(dlg).Contains(wxString::FromUTF8("日時が読めていません")));
			s_ui.bAnswer = false;
			HS_CHECK(!dlg.Save() && s_ui.astrConfirm.size() == 1);
			s_ui.bAnswer = true;
			s_ui.astrConfirm.clear();
			Choose(dlg, CTextCfgDlg::ID_TIME, 1);
			// 読めないときは、理由を出す
			Choose(dlg, CTextCfgDlg::ID_DAY_DELIM, 2);
			Press(dlg, CTextCfgDlg::ID_TRY);
			HS_CHECK(Result(dlg).Contains(wxString::FromUTF8("読めませんでした")));
			Capture(dlg, "textcfg_fail");
			return wxID_CANCEL;
		};
		Menu(frame, ID_TEXT_CFG);
		HS_CHECK(s_ui.nDialog == 1 && s_ui.astrMessage.empty() && !fs::exists(dir / "MF_TXT.cfg"));

		// 拡張子が対象でない、空、テキストでないファイルは聞かない
		for (const auto& [psz, content] : { std::pair<const char*, std::string>("a.bin", "a,b\n1,2\n"),
			std::pair<const char*, std::string>("e.csv", ""),
			std::pair<const char*, std::string>("z.dat", std::string("\x01\x00\x02", 3)) })
		{
			s_ui.Clear();
			frame.OpenDropped(Write(dir / psz, content));
			HS_CHECK(s_ui.astrMessage.size() == 1 && s_ui.astrConfirm.empty() && s_ui.nDialog == 0);
		}
		// 大文字の拡張子は聞く
		s_ui.Clear();
		s_ui.bAnswer = false;
		frame.OpenDropped(Write(dir / "u.TSV", "a\tb\n1\t2\n"));
		HS_CHECK(s_ui.astrConfirm.size() == 1);
		s_ui.bAnswer = true;
	}

	void RunTests()
	{
		s_dir = fs::temp_directory_path() / HsTestTempName(u8"hs_ui_textcfg_");
		fs::create_directories(s_dir);
		CMainFrame*	pFrame	= new CMainFrame(wxString());
		TestSample(*pFrame);
		TestOthers(*pFrame);
		s_ui.onDialog = nullptr;
		pFrame->Destroy();
		Pump();
		std::error_code	ec;
		fs::remove_all(s_dir, ec);
	}
}

wxIMPLEMENT_APP_NO_MAIN(CHsTestApp);

int main(int argc, char** argv)
{
	return HsTestGuiMain(argc, argv, s_ui, RunTests);
}
