//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	test_ui_merge.cpp
//	目的		:	時刻を合わせた一括追加、プラグインの順、一括変換(-convert)の試験
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <set>
#include <string>
#include <vector>

#include <wx/button.h>
#include <wx/filename.h>
#include <wx/listbox.h>
#include <wx/menu.h>

#include "AboutDlg.h"
#include "AppSettings.h"
#include "BatchDlgs.h"
#include "CommandIds.h"
#include "FolderConvert.h"
#include "ImportPlugins.h"
#include "MainFrame.h"
#include "import/HsImport.h"

#include "HsTest.h"
#include "HsTestGui.h"
#include "HsTestUi.h"

namespace
{
	namespace fs = std::filesystem;

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	画面の代わり。出た文を記録し、ダイアログは modal に操作させる
	//-----------------------------------------------------------------------------------------------------------------
	class CTestUi : public CUiHost
	{
	public:
		void Message(wxWindow*, const wxString& str, long) override		{ astrMessage.Add(str);	}
		bool Confirm(wxWindow*, const wxString&) override				{ return true;			}
		bool ConfirmNo(wxWindow*, const wxString& str) override			{ astrMessage.Add(str); return false;	}
		int AskSave(wxWindow*, const wxString&) override				{ return wxNO;			}
		// 呼ばれた回数が nCancelAt になったら中止する
		bool OnBatchProgress(int64_t, int64_t) override					{ return ++nProgress != nCancelAt;	}
		int ShowModal(wxDialog& dlg) override							{ return modal ? modal(dlg) : wxID_CANCEL;	}

		void Reset()
		{
			astrMessage.clear();
			modal		= nullptr;
			nProgress	= 0;
			nCancelAt	= -1;
		}

		wxArrayString					astrMessage;
		std::function<int(wxDialog&)>	modal;
		int								nProgress	= 0;
		int								nCancelAt	= -1;
	};

	CTestUi		s_ui;
	fs::path	s_dir;		// 試験の作業フォルダー

	constexpr char	CFG[]	=
		"[HSMERGE]\r\nDelimita=,\r\nTimeType=0\r\nDayDelimita=/\r\nDayCol=1\r\nTimeCol=2\r\nTag Line=1\r\nData Line=2\r\n"
		"Comment Line=0\r\nMeasFreqType=3\r\nMeasFreq=100\r\nStartTime=1\r\nJoinTime=1\r\nEmptyMissing=1\r\n"
		"Check Line=1\r\nCheck String=Time,HSM\r\nInclude=HSM_\r\nExclude=\r\nx\tX\t\t6\t0\t100\t0\t100\t1\t0\t0\t0\tnone\r\n";

	void WriteText(const fs::path& path, const std::string& str)
	{
		fs::create_directories(path.parent_path());
		std::ofstream(path, std::ios::binary) << str;
	}

	// 16:00 から nSec 秒後に始まる、100Hz の CSV。値は nBase + 行
	std::string Csv(const std::string& strTag, int nSec, int nRows, int nBase)
	{
		std::string	str	= "D_" + strTag + ",Time,HSM_" + strTag + "\r\n";	// 日付の列の TAG も地点ごとに分ける
		for (int r = 0; r < nRows; ++r)
		{
			const int	n	= nSec + r / 100;
			char		sz[80];
			std::snprintf(sz, sizeof(sz), "2026/07/28,16:%02d:%02d,%d\r\n", n / 60, n % 60, nBase + r);
			str += sz;
		}
		return str;
	}

	int FindChannel(const CHsDataMF& data, const char* pszTag)
	{
		for (int c = 0; c < data.GetChannels(); ++c)
		{
			if (data.GetChannel(c).GetTagName() == pszTag)
			{
				return c;
			}
		}
		return -1;
	}

	// 行 n の値。欠測とないチャンネルは -1
	double ValueAt(const CHsDataMF& data, const char* pszTag, int64_t n)
	{
		const int	c	= FindChannel(data, pszTag);
		if (c < 0 || n >= data.GetAbsSteps())
		{
			return -1.0;
		}
		const uint8_t*	pRow	= data.GetRawData();
		if (data.IsGrouped())
		{
			const CHsDataGroup&	group	= data.GetGroup(data.GetChannelGroup(c));
			pRow = group.RowTop(n);
		}
		else
		{
			pRow += n * data.GetStepSize();
		}
		const double	d	= data.GetChannel(c).GetValue(pRow);
		return data.GetChannel(c).IsValidValue(d) ? d : -1.0;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	//	メニューの「時刻を合わせて一括追加」
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestMenu()
	{
		const fs::path	dir	= s_dir / "menu";
		WriteText(dir / "MF_TXT.cfg", CFG);
		WriteText(dir / "a.csv", Csv("A", 10, 300, 1000));
		WriteText(dir / "b.csv", Csv("B", 12, 300, 2000));
		WriteText(dir / "c.csv", Csv("A", 8, 100, 3000));
		WriteText(dir / "bad.csv", "x\r\n");
		CMainFrame*	pFrame	= new CMainFrame(ToWx(s_dir / "menu.ini"));
		pFrame->Show();
		pFrame->Move(HS_TEST_SHOW_POS);

		// メニューの並び: 一括ファイルの追加の下
		wxMenuBar*	pBar	= pFrame->GetMenuBar();
		wxMenu*		pFile	= pBar->GetMenu(0);
		int			nPos	= -1;
		for (size_t i = 0; i < pFile->GetMenuItemCount(); ++i)
		{
			if (pFile->FindItemByPosition(i)->GetId() == ID_APPEND_FILES)
			{
				nPos = static_cast<int>(i);
			}
		}
		HS_CHECK(nPos >= 0 && pFile->FindItemByPosition(nPos + 1)->GetId() == ID_APPEND_BY_TIME);
		HS_CHECK(Enabled(*pFrame, ID_APPEND_BY_TIME) && !Enabled(*pFrame, ID_APPEND_FILES));

		wxArrayString	astrFiles;
		const auto		Modal	= [&](wxDialog& dlg)
		{
			auto&	append	= dynamic_cast<CAppendFilesDlg&>(dlg);
			HS_CHECK(!dlg.FindWindow(CAppendFilesDlg::ID_GAP));
			append.GetFilePanel().AddFiles(astrFiles);
			Capture(dlg, "after_append_by_time");
			return static_cast<int>(wxID_OK);
		};
		const CHsDataMF&	data	= pFrame->GetDoc().GetData();

		// データがないとき: 選んだファイルだけで作る。読めないものは飛ばす
		s_ui.Reset();
		s_ui.modal	= Modal;
		astrFiles	= wxArrayString();
		astrFiles.Add(ToWx(dir / "a.csv"));
		astrFiles.Add(ToWx(dir / "bad.csv"));
		astrFiles.Add(ToWx(dir / "b.csv"));
		Menu(*pFrame, ID_APPEND_BY_TIME);
		HS_CHECK(s_ui.astrMessage.size() == 1 && s_ui.astrMessage[0].Contains("bad.csv"));
		for (int c = 0; c < data.GetChannels(); ++c)
		{
			std::printf("channel %s type %d\n", data.GetChannel(c).GetTagName().GetData(), data.GetChannel(c).GetDataType());
		}
		HS_CHECK(data.GetAbsSteps() == 500 && data.GetStartTimeText() == "2026/07/28-16:00:10");
		HS_CHECK(ValueAt(data, "HSM_A", 0) == 1000 && ValueAt(data, "HSM_A", 299) == 1299);
		HS_CHECK(ValueAt(data, "HSM_A", 300) == -1 && ValueAt(data, "HSM_B", 199) == -1);
		HS_CHECK(ValueAt(data, "HSM_B", 200) == 2000 && ValueAt(data, "HSM_B", 499) == 2299);
		HS_CHECK(pFrame->GetDoc().IsModified() && pFrame->GetDoc().GetPath().IsEmpty());

		// 中止とキャンセルでは変えない
		const int		nChannels	= data.GetChannels();
		const uint8_t*	pBefore		= data.GetRawData();
		for (const int nCancel : { 1, 2, 3 })
		{
			s_ui.Reset();
			s_ui.modal		= Modal;
			s_ui.nCancelAt	= nCancel;
			astrFiles		= wxArrayString();
			astrFiles.Add(ToWx(dir / "c.csv"));
			Menu(*pFrame, ID_APPEND_BY_TIME);
			HS_CHECK(s_ui.astrMessage.size() == 1);
			HS_CHECK(data.GetAbsSteps() == 500 && data.GetChannels() == nChannels && data.GetRawData() == pBefore);
		}

		// 開いているデータに、前の時刻を足す。読み取り線は同じ時刻に移る
		HS_CHECK(pFrame->GetDoc().GetLines().Add(50));
		s_ui.Reset();
		s_ui.modal	= Modal;
		astrFiles	= wxArrayString();
		astrFiles.Add(ToWx(dir / "c.csv"));
		Menu(*pFrame, ID_APPEND_BY_TIME);
		HS_CHECK(data.GetAbsSteps() == 700 && data.GetStartTimeText() == "2026/07/28-16:00:08");
		HS_CHECK(ValueAt(data, "HSM_A", 0) == 3000 && ValueAt(data, "HSM_A", 200) == 1000);
		HS_CHECK(ValueAt(data, "HSM_A", 100) == -1 && ValueAt(data, "HSM_B", 400) == 2000);
		HS_CHECK(data.GetChannels() == nChannels);
		// 先頭が 200 点前に延びたので、線は 50 から 250 へ
		HS_CHECK(pFrame->GetDoc().GetLines().GetSize() == 1 && pFrame->GetDoc().GetLines().GetAt(0) == 250);
		Capture(*pFrame, "after_merged_frame");
		pFrame->Destroy();
		Pump();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	//	プラグインの順
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// 代わりのプラグイン。ファイル名に probe があるものだけ、壊れた内容と答える。呼ばれた回数を数える
	int		s_nProbe	= 0;

	int32_t ProbeRead(const char* pszUtf8Path, const HsImportHost*, HsImportImage*)
	{
		if (std::string(pszUtf8Path).find("probe") != std::string::npos)
		{
			++s_nProbe;
			return HS_IMPORT_PLUGIN_CANCELED;		// 試したことが結果で分かる
		}
		return HS_IMPORT_PLUGIN_UNSUPPORTED;
	}

	void ProbeFree(HsImportImage*) {}

	const HsImportPlugin	PROBE_JMA	=
	{
		HS_IMPORT_PLUGIN_ABI, 1, "JMA", "probe", "*.csv", "0", ProbeRead, ProbeFree
	};

	std::string OrderText()
	{
		std::string	str;
		for (int i = 0; i < HsGetImportFormatCount(); ++i)
		{
			str += std::string(i > 0 ? "," : "") + HsGetImportFormat(i)->pszId;
		}
		return str;
	}

	int IndexOf(const char* pszId)
	{
		for (int i = 0; i < HsGetImportFormatCount(); ++i)
		{
			if (std::string(HsGetImportFormat(i)->pszId) == pszId)
			{
				return i;
			}
		}
		return -1;
	}

	void Click(wxDialog& dlg, int nId)
	{
		wxWindow*		pWin	= dlg.FindWindow(nId);
		wxCommandEvent	event(wxEVT_BUTTON, nId);
		event.SetEventObject(pWin);
		pWin->GetEventHandler()->ProcessEvent(event);
	}

	void Select(wxDialog& dlg, const char* pszId)
	{
		auto*	pList	= wxStaticCast(dlg.FindWindow(CPluginInfoDlg::ID_LIST), wxListBox);
		pList->SetStringSelection(pszId);
		wxCommandEvent	event(wxEVT_LISTBOX, pList->GetId());
		event.SetEventObject(pList);
		pList->GetEventHandler()->ProcessEvent(event);
	}

	void TestPluginOrder()
	{
		HS_CHECK(HsImportAddPlugin(&PROBE_JMA));		// 本物の JMA と入れ替わる
		const std::string	strDefault	= OrderText();
		std::printf("default order: %s\n", strDefault.c_str());
		// JMA はテキストの先頭、バイナリはそれより前
		const int	nJma	= IndexOf("JMA");
		HS_CHECK(nJma >= 0 && HsGetImportFormat(nJma)->nText == 1 && nJma < IndexOf("MF_TXT"));
		HS_CHECK(nJma == 0 || HsGetImportFormat(nJma - 1)->nText == 0);
		CHsDataMF	data;
		const fs::path	probe	= s_dir / "menu" / "probe.csv";
		WriteText(probe, Csv("P", 0, 10, 0));
		HS_CHECK(HsImportFile(ToWx(probe).utf8_str(), data) == EHsImportResult::Canceled && s_nProbe == 1);

		// 画面で MF_TXT を JMA の上へ
		const wxString	strIni	= ToWx(s_dir / "order.ini");
		CMainFrame*		pFrame	= new CMainFrame(strIni);
		s_ui.Reset();
		s_ui.modal	= [&](wxDialog& dlg)
		{
			Select(dlg, "MF_TXT");
			Capture(dlg, "after_plugin_info");
			auto*	pList	= wxStaticCast(dlg.FindWindow(CPluginInfoDlg::ID_LIST), wxListBox);
			while (pList->GetSelection() > pList->FindString("JMA"))
			{
				Click(dlg, CPluginInfoDlg::ID_UP);
			}
			Capture(dlg, "after_plugin_info_moved");
			return static_cast<int>(wxID_OK);
		};
		Menu(*pFrame, ID_PLUGIN_INFO);
		HS_CHECK(IndexOf("MF_TXT") + 1 == IndexOf("JMA"));
		const std::string	strMoved	= OrderText();
		// MF_TXT が先に読むので、代わりのプラグインは呼ばれない
		WriteText(s_dir / "menu" / "probe2.csv", Csv("P", 0, 10, 0));
		HS_CHECK(HsImportFile(ToWx(s_dir / "menu" / "probe2.csv").utf8_str(), data) == EHsImportResult::Ok && s_nProbe == 1);
		CAppSettings	settings(strIni);
		HS_CHECK(!settings.m_strPluginOrder.empty());

		// キャンセルは変えない
		s_ui.modal	= [&](wxDialog& dlg)
		{
			Click(dlg, CPluginInfoDlg::ID_DEFAULT);
			return static_cast<int>(wxID_CANCEL);
		};
		Menu(*pFrame, ID_PLUGIN_INFO);
		HS_CHECK(OrderText() == strMoved);
		pFrame->Destroy();
		Pump();

		// 起動し直すと INI の順になる
		HsImportSetOrder(CHsStringArray());
		HS_CHECK(OrderText() == strDefault);
		pFrame = new CMainFrame(strIni);
		HS_CHECK(OrderText() == strMoved);

		// 並びにない新しいプラグインは、初めの順での位置
		CHsStringArray	astr	= SplitPluginOrder("MF_TXT,NOTHING,MSEED");
		HsImportSetOrder(astr);
		HS_CHECK(IndexOf("MF_TXT") < IndexOf("MSEED") && IndexOf("JMA") < IndexOf("MF_TXT"));
		HS_CHECK(HsGetImportFormatCount() == HS_PLUGIN_COUNT);
		HsImportSetOrder(SplitPluginOrder(settings.m_strPluginOrder));

		// 初めの順に戻して OK
		s_ui.modal	= [&](wxDialog& dlg)
		{
			Click(dlg, CPluginInfoDlg::ID_DEFAULT);
			return static_cast<int>(wxID_OK);
		};
		Menu(*pFrame, ID_PLUGIN_INFO);
		HS_CHECK(OrderText() == strDefault);
		HS_CHECK(CAppSettings(strIni).m_strPluginOrder.empty());
		pFrame->Destroy();
		Pump();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	//	一括変換
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void MakeEvent(const fs::path& dir, int nCount, int nBase)
	{
		WriteText(dir / "s1.csv", Csv("S1", 10, 300, nBase));
		WriteText(dir / "s2.csv", Csv("S2", 12, 300, nBase + 1000));
		WriteText(dir / "earthquake.txt", "name=x\ntime=2026-07-28T16:00:00+09:00\ncount=" + std::to_string(nCount) + "\n");
	}

	void TestConvert()
	{
		const fs::path	cfg		= s_dir / "cfg";
		const fs::path	root	= s_dir / fs::path(u8"root 地震");
		const fs::path	csv		= root / "csv";
		WriteText(cfg / "MF_TXT.cfg", CFG);
		MakeEvent(csv / "ok", 2, 100);
		MakeEvent(csv / "short", 3, 200);
		MakeEvent(csv / "broken", 2, 300);
		WriteText(csv / "broken" / "s2.csv", "no data\r\n");
		MakeEvent(csv / "extra", 2, 400);
		WriteText(csv / "extra" / "memo.txt", "keep");
		MakeEvent(csv / "nocount", 2, 500);
		WriteText(csv / "nocount" / "earthquake.txt", "name=x\n");
		WriteText(csv / "incomplete" / "s1.csv", Csv("S1", 0, 10, 0));		// earthquake.txt がない
		WriteText(root / "ok.tmd", "old");
		// root の外を指すリンクは扱わない
		const fs::path	outside	= s_dir / "outside";
		MakeEvent(outside, 2, 600);
		std::error_code	error;
		fs::create_directory_symlink(outside, csv / "linked", error);
#ifdef _WIN32
		if (error)
		{
			// シンボリックリンクを作る権限がなければ、ジャンクションにする
			const std::wstring	str	= L"cmd /c mklink /J \"" + (csv / "linked").wstring() + L"\" \"" + outside.wstring() + L"\" >nul";
			error = _wsystem(str.c_str()) == 0 ? std::error_code() : error;
		}
#endif
		HS_CHECK(!error);

		s_ui.Reset();
		HsFolderConvertResult	result	= HsConvertFolders(ToWx(root), ToWx(cfg), nullptr);
		const wxString			strText	= HsFolderConvertText(result);
		std::printf("%s\n", static_cast<const char*>(strText.utf8_str()));
		HS_CHECK(result.nDone == 2 && result.astrFail.size() == 4 && !result.bCanceled && !result.IsOk());
		HS_CHECK(!fs::exists(csv / "ok"));
		HS_CHECK(fs::exists(csv / "extra" / "memo.txt") && !fs::exists(csv / "extra" / "s1.csv")
			&& !fs::exists(csv / "extra" / "earthquake.txt"));
		for (const char* psz : { "short", "broken", "nocount" })
		{
			HS_CHECK(fs::exists(csv / psz / "s1.csv") && fs::exists(csv / psz / "s2.csv")
				&& fs::exists(csv / psz / "earthquake.txt") && !fs::exists(root / (std::string(psz) + ".tmd")));
		}
		HS_CHECK(fs::exists(csv / "incomplete" / "s1.csv"));
		HS_CHECK(fs::exists(outside / "s1.csv") && fs::exists(outside / "earthquake.txt") && !fs::exists(root / "linked.tmd"));
		CHsDataMF	data;
		HS_CHECK(Load(data, ToWx(root / "ok.tmd")));
		HS_CHECK(data.GetAbsSteps() == 500 && data.GetStartTimeText() == "2026/07/28-16:00:10");
		HS_CHECK(ValueAt(data, "HSM_S1", 0) == 100 && ValueAt(data, "HSM_S2", 200) == 1100);
		HS_CHECK(ValueAt(data, "HSM_S1", 300) == -1 && ValueAt(data, "HSM_S2", 199) == -1);
		for (const auto& entry : fs::directory_iterator(root))
		{
			HS_CHECK(entry.path().extension() != ".part");
		}

		// 直して再実行。失敗したものだけが対象になる
		fs::remove(csv / "linked", error);
		MakeEvent(csv / "short", 2, 200);
		MakeEvent(csv / "broken", 2, 300);
		MakeEvent(csv / "nocount", 2, 500);
		result = HsConvertFolders(ToWx(root), ToWx(cfg), nullptr);
		HS_CHECK(result.nDone == 3 && result.IsOk() && !fs::exists(csv / "short") && fs::exists(root / "broken.tmd"));

		// 途中で中止。終わったものはそのまま、途中のものは元のまま
		MakeEvent(csv / "c1", 2, 100);
		MakeEvent(csv / "c2", 2, 200);
		WriteText(root / "c2.tmd", "old");
		s_ui.Reset();
		const HsFolderConvertResult	all	= HsConvertFolders(ToWx(root), ToWx(cfg), nullptr);
		const int	nCalls	= s_ui.nProgress;
		HS_CHECK(all.nDone == 2);
		for (int nCancel = 1; nCancel <= nCalls; ++nCancel)
		{
			MakeEvent(csv / "c1", 2, 100);
			MakeEvent(csv / "c2", 2, 200);
			fs::remove(root / "c1.tmd");
			WriteText(root / "c2.tmd", "old");
			s_ui.Reset();
			s_ui.nCancelAt	= nCancel;
			const HsFolderConvertResult	r	= HsConvertFolders(ToWx(root), ToWx(cfg), nullptr);
			int	nDone	= 0;
			for (const char* psz : { "c1", "c2" })
			{
				const std::string	str		= psz;
				const bool			bGone	= !fs::exists(csv / str / "s1.csv");
				nDone += bGone ? 1 : 0;
				CHsDataMF	tmd;
				if (bGone)
				{
					HS_CHECK(Load(tmd, ToWx(root / (str + ".tmd"))) && !fs::exists(csv / str));
				}
				else
				{
					HS_CHECK(fs::exists(csv / str / "s2.csv") && fs::exists(csv / str / "earthquake.txt"));
					HS_CHECK(str == "c1" ? !fs::exists(root / "c1.tmd") : ReadAll(root / "c2.tmd") == "old");
				}
				HS_CHECK(!fs::exists(root / (str + ".tmd.part")));
			}
			HS_CHECK(r.bCanceled && r.nDone == nDone && r.astrFail.empty());
		}
		std::printf("cancel points: %d\n", nCalls);
	}

	// フォルダーの中の、全部の名前(下の階層を含む)
	std::set<std::string> Names(const fs::path& dir)
	{
		std::set<std::string>	set;
		std::error_code			error;
		for (const auto& entry : fs::recursive_directory_iterator(dir, error))
		{
			const std::u8string	str	= entry.path().lexically_relative(dir).generic_u8string();
			set.insert(std::string(str.begin(), str.end()));
		}
		return set;
	}

	std::set<std::string> Tags(const fs::path& tmd)
	{
		std::set<std::string>	set;
		CHsDataMF				data;
		if (Load(data, ToWx(tmd)))
		{
			for (int c = 0; c < data.GetChannels(); ++c)
			{
				const std::string	str	= data.GetChannel(c).GetTagName().GetData();
				if (str.rfind("HSM_", 0) == 0)
				{
					set.insert(str.substr(4));
				}
			}
		}
		return set;
	}

	// earthquake.txt の count、station と CSV の照合
	void TestConvertStations()
	{
		using Set = std::set<std::string>;
		const fs::path	cfg	= s_dir / "cfg";
		int				n	= 0;
		// csv/ev に files の CSV と earthquake.txt を作って変換する。TAG はファイル名の先頭の1文字
		struct Run
		{
			fs::path				root;
			fs::path				dir;
			HsFolderConvertResult	result;
		};
		const auto	Convert	= [&](const std::vector<std::string>& files, const std::string& strInfo)
		{
			Run	run;
			run.root	= s_dir / ("st" + std::to_string(n++));
			run.dir		= run.root / "csv" / "ev";
			int	i		= 0;
			for (const std::string& str : files)
			{
				WriteText(run.dir / str, Csv(str.substr(0, 1), 0, 100, 100 * ++i));
			}
			WriteText(run.dir / "earthquake.txt", "name=x\n" + strInfo);
			WriteText(run.root / "csv" / "outer.csv", Csv("O", 0, 100, 0));
			run.result	= HsConvertFolders(ToWx(run.root), ToWx(cfg), nullptr);
			return run;
		};
		// 変換して、left だけが残る
		const auto	Done	= [&](const Run& run, const Set& tags, const Set& left)
		{
			Set	all	= { "csv", "csv/outer.csv", "ev.tmd" };
			if (!left.empty())
			{
				all.insert("csv/ev");
				for (const std::string& str : left)
				{
					all.insert("csv/ev/" + str);
				}
			}
			HS_CHECK(run.result.nDone == 1 && run.result.IsOk());
			HS_CHECK(Names(run.root) == all);
			HS_CHECK(Tags(run.root / "ev.tmd") == tags);
		};
		// 失敗して、何も変わらない
		const auto	Failed	= [&](const Run& run, const std::vector<std::string>& files, const char* pszReason)
		{
			Set	all	= { "csv", "csv/outer.csv", "csv/ev", "csv/ev/earthquake.txt" };
			for (const std::string& str : files)
			{
				all.insert("csv/ev/" + str);
			}
			HS_CHECK(run.result.nDone == 0 && run.result.astrFail.size() == 1);
			HS_CHECK(run.result.astrFail.size() == 1
				&& run.result.astrFail[0].Contains(wxString::FromUTF8(pszReason)));
			HS_CHECK(Names(run.root) == all);
		};
		const std::vector<std::string>	ab		= { "a.csv", "b.csv" };
		const std::vector<std::string>	az		= { "a.csv", "z.csv" };
		const std::vector<std::string>	abz		= { "a.csv", "b.csv", "z.csv" };
		const std::string				strAB	= "count=2\nstation=a.csv,6.7\nstation=b.csv\n";

		Done(Convert(ab, strAB), { "a", "b" }, {});
		Failed(Convert(az, strAB), az, "b.csv");
		const Run	extra	= Convert(abz, strAB);
		Done(extra, { "a", "b" }, { "z.csv" });
		HS_CHECK(extra.result.astrNote.size() == 1
			&& extra.result.astrNote[0].Contains(U("一覧にない CSV が 1 件")));
		Failed(Convert(ab, "count=2\nstation=a.csv\nstation=a.csv\n"), ab, "同じ名前");
		Failed(Convert(ab, "count=3\nstation=a.csv\nstation=b.csv\n"), ab, "count(3)");
		Failed(Convert(ab, "count=1\nstation=a.csv\nstation=b.csv\n"), ab, "count(1)");
		for (const char* psz : { "../outer.csv", "..\\outer.csv", "../ev/b.csv", "./b.csv", "..", "earthquake.txt", "" })
		{
			Failed(Convert(ab, std::string("count=2\nstation=a.csv\nstation=") + psz + "\n"), ab, "一覧の CSV がありません");
		}
		Failed(Convert(ab, "count=5\nstation=c.csv\nstation=d.csv\nstation=e.csv\nstation=f.csv\nstation=g.csv\n"),
			ab, "c.csv, d.csv, e.csv ほか 2 件");
		// 名前のコンマ。後ろが数でなければ名前の一部
		Done(Convert({ "c,d.csv", "e,f.csv" }, "count=2\nstation=c,d.csv\nstation=e,f.csv,12.5\n"), { "c", "e" }, {});
		// 大小文字
		const Run	upper	= Convert(ab, "count=2\nstation=A.CSV\nstation=b.csv\n");
		if (wxFileName::IsCaseSensitive())
		{
			Failed(upper, ab, "A.CSV");
		}
		else
		{
			Done(upper, { "a", "b" }, {});
		}
		// station のない形は、数がちょうど同じときだけ
		Done(Convert(ab, "count=2\n"), { "a", "b" }, {});
		Failed(Convert(abz, "count=2\n"), abz, "多くあります");
		Failed(Convert(ab, "count=3\n"), ab, "足りません");
	}

	// 書きかけのファイルと同じ名前が前からあっても、変えも消しもしない
	void TestConvertWorkFiles()
	{
		const fs::path	cfg		= s_dir / "cfg";
		const fs::path	root	= s_dir / "work";
		const fs::path	dir		= root / "csv" / "ev";
		const std::vector<std::string>	prior	= { "ev.tmd.part", "ev.tmd.0.part", "ev.tmd.1.part/data.tmd",
			"ev.tmd.1.part/data.tmd.tmp0" };
		for (const std::string& str : prior)
		{
			WriteText(root / str, "prior " + str);
		}
		const auto	Kept	= [&](bool bTmd)
		{
			std::set<std::string>	all	= { "csv", "ev.tmd.part", "ev.tmd.0.part", "ev.tmd.1.part",
				"ev.tmd.1.part/data.tmd", "ev.tmd.1.part/data.tmd.tmp0" };
			if (bTmd)
			{
				all.insert("ev.tmd");
			}
			std::set<std::string>	now	= Names(root);
			std::erase_if(now, [](const std::string& str) { return str.rfind("csv/", 0) == 0; });
			HS_CHECK(now == all);
			for (const std::string& str : prior)
			{
				HS_CHECK(ReadAll(root / str) == "prior " + str);
			}
		};
		// 置き換えの失敗
		MakeEvent(dir, 2, 100);
		fs::create_directories(root / "ev.tmd");
		s_ui.Reset();
		HsFolderConvertResult	result	= HsConvertFolders(ToWx(root), ToWx(cfg), nullptr);
		HS_CHECK(result.nDone == 0 && result.astrFail.size() == 1 && fs::exists(dir / "s1.csv"));
		Kept(true);
		fs::remove(root / "ev.tmd");
		// 成功
		s_ui.Reset();
		result	= HsConvertFolders(ToWx(root), ToWx(cfg), nullptr);
		const int	nCalls	= s_ui.nProgress;
		HS_CHECK(result.nDone == 1 && result.IsOk() && !fs::exists(dir));
		Kept(true);
		// 中止
		for (int nCancel = 1; nCancel <= nCalls; ++nCancel)
		{
			fs::remove(root / "ev.tmd");
			MakeEvent(dir, 2, 100);
			s_ui.Reset();
			s_ui.nCancelAt	= nCancel;
			result	= HsConvertFolders(ToWx(root), ToWx(cfg), nullptr);
			Kept(result.nDone == 1);
		}
	}

	void RunTests()
	{
		s_dir = fs::temp_directory_path() / HsTestTempName(u8"hs_ui_merge_");
		fs::create_directories(s_dir);
		TestMenu();
		TestConvert();
		TestConvertStations();
		TestConvertWorkFiles();
		TestPluginOrder();		// 代わりのプラグインを登録するので最後
		std::error_code	error;
		fs::remove_all(s_dir, error);
	}
}

wxIMPLEMENT_APP_NO_MAIN(CHsTestApp);

int main(int argc, char** argv)
{
	return HsTestGuiMain(argc, argv, s_ui, RunTests);
}
