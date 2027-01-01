//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	test_translate.cpp
//	目的		:	言語ファイル(.po)の読み込みと、訳の漏れの試験
//					hs_translate_test [--missing]  漏れている文を .po の形で書き出す
//	作成		:	2027/01/02	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "HsTest.h"
#include "lib/base/HsTranslate.h"

namespace
{
	namespace fs = std::filesystem;

	bool Parse(CHsTranslation& tr, const std::string& str)
	{
		return tr.Parse(str.data(), static_cast<int64_t>(str.size()));
	}

	bool Is(const char* psz, const char* pszWant)
	{
		return psz && std::strcmp(psz, pszWant) == 0;
	}

	// 読み込みと検索
	void TestParse()
	{
		CHsTranslation	tr;
		HS_CHECK(Parse(tr, "\xEF\xBB\xBF# 説明\r\nmsgid \"\"\r\nmsgstr \"\"\r\n\"Language: en\\n\"\r\n"
			"\"X-Language-Name: English\\n\"\r\n\r\n#: a.cpp\r\nmsgid \"開く\"\r\nmsgstr \"Open\"\r\n\r\n"
			"msgctxt \"軸\"\nmsgid \"開く\"\nmsgstr \"Gap\"\n"
			"msgid \"\"\n\"1行目\\n\"\n\"2行目\\t\\\"\\\\\"\nmsgstr \"L1\\n\"\n\"L2\\t\\\"\\\\\"\n"
			"#, fuzzy, c-format\nmsgid \"確認前\"\nmsgstr \"fuzzy\"\n"
			"msgid \"空\"\nmsgstr \"\"\n"
			"msgid \"個\"\nmsgid_plural \"個々\"\nmsgstr[0] \"a\"\nmsgstr[1] \"b\"\n"
			"msgid \"開く\"\nmsgstr \"Second\"\n#~ msgid \"古い\"\n#~ msgstr \"old\"\n"
			"msgid \"最後\"\nmsgstr \"Last\""));
		HS_CHECK(tr.GetCount() == 5 && tr.GetBadFormats().IsEmpty());
		HS_CHECK(tr.GetHeader("Language") == "en" && tr.GetHeader("X-Language-Name") == "English"
			&& tr.GetHeader("Lang").IsEmpty());
		HS_CHECK(Is(tr.Find("開く"), "Open") && Is(tr.Find("開く", "軸"), "Gap") && !tr.Find("開く", "ほか"));
		HS_CHECK(Is(tr.Find("1行目\n2行目\t\"\\"), "L1\nL2\t\"\\") && Is(tr.Find("最後"), "Last"));
		for (const char* psz : { "確認前", "空", "個", "古い", "", "ない" })
		{
			HS_CHECK(!tr.Find(psz));
		}
		HS_CHECK(!tr.Find(nullptr));
		// 正しくない形。前の内容を残す
		for (const char* psz : { "msgid 開く\nmsgstr \"a\"\n", "msgid \"開く\nmsgstr \"a\"\n", "msgid \"a\\x\"\n",
			"msgid \"a\" b\n", "\"a\"\n", "abc\n", "msgid \"a\\" })
		{
			HS_CHECK(!Parse(tr, psz) && tr.GetCount() == 5);
		}
		HS_CHECK(!tr.Load("no_such_file.po") && Parse(tr, "") && tr.GetCount() == 0);
	}

	// 書式の並び
	void TestFormat()
	{
		const struct { const char* pszA; const char* pszB; bool bSame; }	aCase[]	= {
			{ "%d件", "%d items", true },			{ "%d件", "items", false },				{ "件", "%d items", false },
			{ "%d %s", "%s %d", false },			{ "%.1f MB", "%6.3f MB", true },		{ "%lld", "%d", false },
			{ "%*d", "%d", false },					{ "100%%", "100 %%", true },				{ "%%d", "%d", false },
			{ "%s", "%n", false },					{ "100%点", "100%\npoint", true },				{ "%zu %c", "%zu (%c)", true },
			{ "%d点", "%d 100%", false },			{ "半分", "50%", true },					{ "50%%", "50%", false },
		};
		for (const auto& c : aCase)
		{
			HS_CHECK(HsSameFormat(c.pszA, c.pszB) == c.bSame && HsSameFormat(c.pszB, c.pszA) == c.bSame);
		}
		CHsTranslation	tr;
		HS_CHECK(Parse(tr, "msgid \"%d件\"\nmsgstr \"%s items\"\n") && tr.GetCount() == 0
			&& tr.GetBadFormats().GetSize() == 1 && tr.GetBadFormats()[0] == "%d件");
	}

	// 全体の言語。訳がなければ、渡した文字列をそのまま返す
	void TestGlobal(const fs::path& dir)
	{
		const char* const	psz		= "開く";
		const fs::path		path	= dir / "en.po";
		std::ofstream(path, std::ios::binary) << "msgid \"開く\"\nmsgstr \"Open\"\nmsgctxt \"軸\"\nmsgid \"開く\"\nmsgstr \"Gap\"\n";
		const std::u8string	strPath	= path.u8string();
		HS_CHECK(HsTr(psz) == psz && HsTrIn("軸", psz) == psz);
		HS_CHECK(HsLoadLanguage(reinterpret_cast<const char*>(strPath.c_str())));
		HS_CHECK(Is(HsTr(psz), "Open") && Is(HsTrIn("軸", psz), "Gap") && Is(HsTrIn("ほか", psz), "Open"));
		HsClearLanguage();
		HS_CHECK(HsTr(psz) == psz && HsTr(nullptr) == nullptr);
	}

	// ひらがな、カタカナ、漢字を含むか
	bool HasJapanese(const std::string& str)
	{
		for (size_t i = 0; i + 2 < str.size(); ++i)
		{
			const auto	At	= [&](size_t n) { return static_cast<unsigned char>(str[i + n]); };
			if ((At(0) & 0xF0) != 0xE0)
			{
				continue;
			}
			const int	n	= (At(0) & 0x0F) << 12 | (At(1) & 0x3F) << 6 | (At(2) & 0x3F);
			if ((n >= 0x3041 && n <= 0x30FA) || (n >= 0x4E00 && n <= 0x9FFF) || (n >= 0xFF66 && n <= 0xFF9D)
				|| (n >= 0x3000 && n <= 0x3020) || (n >= 0xFF01 && n <= 0xFF5E))	// 全角の記号も
			{
				return true;
			}
		}
		return false;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Literals
	// [機能]	ソースの、日本語を含む文字列を集める
	// [引数]	str		: ソースの内容
	//			strFile	: ファイル名
	//			all		: 文と、最初に見つけた場所
	// [戻値]	なし
	// [備考]	コメントは除き、続けて書いた文字列はつなぐ
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Literals(const std::string& str, const std::string& strFile, std::map<std::string, std::string>& all)
	{
		std::string	strText;
		int			nLine	= 1;
		int			nTop	= 0;
		const auto	Flush	= [&]
		{
			if (HasJapanese(strText))
			{
				all.emplace(strText, strFile + ":" + std::to_string(nTop));
			}
			strText.clear();
		};
		for (size_t i = 0; i < str.size(); ++i)
		{
			const char	ch	= str[i];
			nLine += ch == '\n' ? 1 : 0;
			if (ch == '/' && str.compare(i, 2, "//") == 0)
			{
				i = std::min(str.find('\n', i), str.size()) - 1;
			}
			else if (ch == '/' && str.compare(i, 2, "/*") == 0)
			{
				const size_t	nEnd	= std::min(str.find("*/", i), str.size() - 2);
				nLine += static_cast<int>(std::count(str.begin() + static_cast<std::ptrdiff_t>(i),
					str.begin() + static_cast<std::ptrdiff_t>(nEnd), '\n'));
				i = nEnd + 1;
			}
			else if (ch == '\'' && (i == 0 || !std::isalnum(static_cast<unsigned char>(str[i - 1]))))
			{
				i += str.compare(i + 1, 1, "\\") == 0 ? 2 : 1;
				i = std::min(str.find('\'', i), str.size());
				Flush();
			}
			else if (ch == '"')
			{
				nTop = strText.empty() ? nLine : nTop;
				for (++i; i < str.size() && str[i] != '"'; ++i)
				{
					if (str[i] == '\\')
					{
						++i;
						strText += str[i] == 'n' ? '\n' : str[i] == 't' ? '\t' : str[i] == 'r' ? '\r' : str[i];
					}
					else
					{
						strText += str[i];
					}
				}
			}
			else if (!std::isspace(static_cast<unsigned char>(ch)))
			{
				Flush();
			}
		}
		Flush();
	}

	std::string ReadAll(const fs::path& path)
	{
		std::ifstream		file(path, std::ios::binary);
		std::ostringstream	out;
		out << file.rdbuf();
		std::string			str	= out.str();
		str.erase(std::remove(str.begin(), str.end(), '\r'), str.end());
		return str;
	}

	// .po の文字列の形にする
	std::string Escape(const std::string& str)
	{
		std::string	strOut	= "\"";
		for (const char ch : str)
		{
			strOut += ch == '\n' ? "\\n" : ch == '\t' ? "\\t" : ch == '"' ? "\\\"" : ch == '\\' ? "\\\\" : std::string(1, ch);
		}
		return strOut + "\"";
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestCoverage
	// [機能]	ソースの日本語の文が、言語ファイルか、訳さない文の一覧(lang/keep.txt)にあることを確かめる
	// [引数]	bPrint	: true:足りない文を .po の形で書き出す
	// [戻値]	なし
	// [備考]	keep.txt は1行に1つ。改行などは .po と同じ書き方。# で始まる行は説明
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestCoverage(bool bPrint)
	{
		const fs::path						root	= fs::path(HS_SOURCE_DIR);
		std::map<std::string, std::string>	all;
		for (const char* psz : { "src/app", "src/core", "src/lib", "src/platform", "src/plugin" })
		{
			for (const fs::directory_entry& entry : fs::recursive_directory_iterator(root / psz))
			{
				const std::string	strExt	= entry.path().extension().string();
				if (strExt == ".cpp" || strExt == ".h")
				{
					Literals(ReadAll(entry.path()), entry.path().filename().string(), all);
				}
			}
		}
		HS_CHECK(all.size() > 800);
		std::set<std::string>	keep;
		std::istringstream		lines(ReadAll(root / "lang" / "keep.txt"));
		for (std::string str; std::getline(lines, str); )
		{
			if (!str.empty() && str[0] != '#')
			{
				keep.insert("\"" + str + "\"");
			}
		}
		for (const std::string& str : keep)		// 使われなくなった文
		{
			const bool	bUsed	= std::any_of(all.begin(), all.end(), [&](const auto& item) { return Escape(item.first) == str; });
			if (!bUsed)
			{
				std::printf("keep.txt: not used: %s\n", str.c_str());
			}
			HS_CHECK(bUsed);
		}
		for (const fs::directory_entry& entry : fs::directory_iterator(root / "lang"))
		{
			if (entry.path().extension() != ".po")
			{
				continue;
			}
			const std::u8string	strPath	= entry.path().u8string();
			const std::string	strName	= entry.path().filename().string();
			CHsTranslation		tr;
			HS_CHECK(tr.Load(reinterpret_cast<const char*>(strPath.c_str())));
			HS_CHECK(!tr.GetHeader("Language").IsEmpty() && !tr.GetHeader("X-Language-Name").IsEmpty());
			for (int64_t i = 0; i < tr.GetBadFormats().GetSize(); ++i)
			{
				std::printf("%s: format differs: %s\n", strName.c_str(), tr.GetBadFormats()[i].GetData());
			}
			HS_CHECK(tr.GetBadFormats().IsEmpty());
			int	nMissing	= 0;
			for (const auto& [str, strPlace] : all)
			{
				if (!tr.Find(str.c_str()) && keep.count(Escape(str)) == 0)
				{
					++nMissing;
					if (bPrint)
					{
						std::printf("#: %s\nmsgid %s\nmsgstr \"\"\n\n", strPlace.c_str(), Escape(str).c_str());
					}
				}
			}
			if (nMissing > 0)
			{
				std::fprintf(stderr, "%s: %d missing (--missing to list)\n", strName.c_str(), nMissing);
			}
			HS_CHECK(nMissing == 0);
			int	nStale	= 0;
			for (int64_t i = 0; i < tr.GetCount(); ++i)
			{
				const std::string	strKey	= tr.GetKey(i).GetData();
				const size_t		nText	= strKey.find('\x04');
				if (all.count(nText == std::string::npos ? strKey : strKey.substr(nText + 1)) == 0)
				{
					++nStale;
					std::fprintf(stderr, "%s: not used: %s\n", strName.c_str(), strKey.c_str());
				}
			}
			HS_CHECK(nStale == 0);
		}
	}
}

int main(int argc, char** argv)
{
	std::error_code	ec;
	const fs::path	dir	= fs::temp_directory_path(ec) / HsTestTempName(u8"hs_translate_");
	fs::create_directories(dir, ec);
	TestParse();
	TestFormat();
	TestGlobal(dir);
	TestCoverage(argc > 1 && std::strcmp(argv[1], "--missing") == 0);
	fs::remove_all(dir, ec);
	std::fprintf(stderr, "%d checks, %d failed\n", g_nHsTestCount, g_nHsTestFail);
	return g_nHsTestFail == 0 ? 0 : 1;
}
