//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	test_language.cpp
//	目的		:	表示の言語の選び方の試験
//	作成		:	2027/01/02	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

#include <wx/app.h>
#include <wx/filename.h>
#include <wx/init.h>

#include "AppSettings.h"
#include "HsTest.h"
#include "Language.h"
#include "WxText.h"

wxIMPLEMENT_APP_NO_MAIN(wxApp);

namespace
{
	namespace fs = std::filesystem;

	// "," で区切った一覧
	wxArrayString List(const char* psz)
	{
		return *psz ? wxSplit(psz, ',', 0) : wxArrayString();
	}

	void TestPick()
	{
		const struct { const char* pszSetting; const char* pszSystem; const char* pszCodes; const char* pszWant; }	aCase[]	= {
			{ "auto", "ja-JP,en-US", "auto,ja,de,en", "ja" },	{ "auto", "en-US,ja-JP", "auto,ja,de,en", "en" },
			{ "auto", "de-AT", "auto,ja,de,en", "de" },			{ "auto", "ko-KR", "auto,ja,de,en", "en" },
			{ "auto", "ko-KR,ja", "auto,ja,de,en", "ja" },		{ "auto", "ko-KR", "auto,ja,de", "ja" },
			{ "auto", "", "auto,ja,en", "ja" },					{ "auto", "en_US.UTF-8", "auto,ja,en", "en" },
			{ "auto", "pt_BR.UTF-8", "auto,ja,en,pt,pt_BR", "pt_BR" },
			{ "ja", "en-US", "auto,ja,en", "ja" },				{ "en", "ja-JP", "auto,ja,en", "en" },
			{ "fr", "ja-JP", "auto,ja,en", "ja" },				{ "", "en-US", "auto,ja,en", "en" },
		};
		for (const auto& c : aCase)
		{
			const wxString	str	= HsPickLanguage(c.pszSetting, List(c.pszSystem), List(c.pszCodes));
			if (str != c.pszWant)
			{
				std::printf("%s / %s -> %s\n", c.pszSetting, c.pszSystem, static_cast<const char*>(str.utf8_str()));
			}
			HS_CHECK(str == c.pszWant);
		}
	}

	void TestList(const fs::path& dir)
	{
		const auto	Write	= [&dir](const char* pszName, const char* pszBody)
		{
			std::ofstream(dir / pszName, std::ios::binary) << pszBody;
		};
		Write("en.po", "msgid \"\"\nmsgstr \"X-Language-Name: English\\n\"\n");
		Write("de.po", "msgid \"a\"\nmsgstr \"b\"\n");
		Write("bad.po", "broken");
		Write("keep.txt", "x");
		wxArrayString	astrCode;
		wxArrayString	astrName;
		HsListLanguages(wxString(dir.wstring()), astrCode, astrName);
		HS_CHECK(wxJoin(astrCode, ',') == "auto,ja,de,en" && astrName.size() == 4);
		HS_CHECK(astrName.size() == 4 && astrName[1] == wxString::FromUTF8("日本語") && astrName[2] == "de" && astrName[3] == "English");
		HsListLanguages("no_such_folder", astrCode, astrName);
		HS_CHECK(wxJoin(astrCode, ',') == "auto,ja");
		// 設定に残る
		const wxString	strIni	= wxString((dir / "test.ini").wstring());
		{
			CAppSettings	settings(strIni);
			HS_CHECK(settings.m_strLanguage == HS_LANG_AUTO);
			settings.m_strLanguage = "en";
			HS_CHECK(settings.Save());
		}
		HS_CHECK(CAppSettings(strIni).m_strLanguage == "en");
	}

	// 画面の文は訳し、データの文字は訳さない
	void TestText(const fs::path& dir)
	{
		std::ofstream(dir / "x.po", std::ios::binary) << "msgid \"データ\"\nmsgstr \"Data\"\n";
		HS_CHECK(HsLoadLanguage(wxString((dir / "x.po").wstring()).utf8_str()));
		HS_CHECK(U("データ") == "Data" && ToWx("データ") == wxString::FromUTF8("データ") && U("ない文") == wxString::FromUTF8("ない文"));
		HsClearLanguage();
		HS_CHECK(U("データ") == wxString::FromUTF8("データ"));
	}

	// 画面が日本語でなければ、英語の説明を開く。英語の説明がなければ日本語
	void TestHelp(const fs::path& dir)
	{
		const wxString	strDir		= wxString(dir.wstring());
		const auto		IsEnglish	= [&strDir]()
		{
			const wxFileName	name(HsHelpFile(strDir));
			return name.GetFullName() == "index.html" && name.GetDirs().Last() == "en";
		};
		fs::create_directories(dir / "help" / "en");
		HS_CHECK(HsApplyLanguage("en", strDir) && !IsEnglish());
		std::ofstream(dir / "help" / "en" / "index.html") << "x";
		HS_CHECK(IsEnglish());
		HS_CHECK(HsApplyLanguage(HS_LANG_JAPANESE, strDir) && !IsEnglish());
	}
}

int main(int argc, char** argv)
{
	wxInitializer	init(argc, argv);
	std::error_code	ec;
	const fs::path	dir	= fs::temp_directory_path(ec) / HsTestTempName(u8"hs_language_");
	fs::create_directories(dir, ec);
	TestPick();
	TestList(dir);
	TestText(dir);
	TestHelp(dir);
	fs::remove_all(dir, ec);
	std::printf("%d checks, %d failed\n", g_nHsTestCount, g_nHsTestFail);
	return g_nHsTestFail == 0 ? 0 : 1;
}
