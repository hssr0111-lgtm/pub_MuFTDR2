//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	test_base.cpp
//	目的		:	base と platform の試験。#n は移植元の不具合の番号
//	作成		:	2026/12/22	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <atomic>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

#include "lib/HsMeas/HsFormulaAnal.h"
#include "lib/HsMisc/HsProfile.h"
#include "lib/base/HsArray.h"
#include "lib/base/HsConv.h"
#include "lib/base/HsFile.h"
#include "lib/base/HsString.h"
#include "lib/base/HsStringArray.h"
#include "HsTest.h"
#include "platform/HsPlatform.h"

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	TestStringBasic
// [機能]	CHsString の構築、代入、連結、比較、部分文字列、検索、大文字小文字の変換を確かめる
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
static void TestStringBasic()
{
	// 構築-----------------------------------------------------------------------------------------
	CHsString	s;
	HS_CHECK(s.IsEmpty() && s.GetLength() == 0 && s == "");
	HS_CHECK(CHsString(static_cast<const char*>(nullptr)).IsEmpty());
	HS_CHECK(CHsString('a', 3) == "aaa");
	HS_CHECK(CHsString('a', -1).IsEmpty());
	HS_CHECK(CHsString("abcdef", 3) == "abc");
	HS_CHECK(CHsString("a\0b", 3).GetLength() == 3);
	HS_CHECK(CHsString("a\0b", 3) != CHsString("a"));
	HS_CHECK(CHsString("ab", -1).IsEmpty());

	// 連結、要素の読み書き、代入-------------------------------------------------------------------
	s = "abc";
	s += "de";
	s += 'f';
	s += CHsString("g");
	HS_CHECK(s == "abcdefg" && "abcdefg" == s && s != "x" && "x" != s);
	HS_CHECK(s[0] == 'a' && s.GetAt(6) == 'g');
	s.SetAt(0, 'A');
	HS_CHECK(std::strcmp(s, "Abcdefg") == 0 && std::strcmp(s.GetData(), "Abcdefg") == 0);
	s = 'z';
	HS_CHECK(s == "z");
	s.Empty();
	HS_CHECK(s.IsEmpty());

	// const char* との混在の比較と連結-------------------------------------------------------------
	const CHsString	a("abc");
	char			buf[]	= "abd";
	HS_CHECK(a < "abd" && "abb" < a && a > "abb" && "abd" > a);
	HS_CHECK(a <= "abc" && "abc" <= a && a >= "abc" && "abc" >= a);
	HS_CHECK(a < CHsString("abcd") && CHsString("abcd") > a && a <= a && a >= a);
	HS_CHECK(a != buf && a < buf);
	HS_CHECK(a + "d" == "abcd" && "0" + a == "0abc" && a + 'd' == "abcd" && '0' + a == "0abc" && a + a == "abcabc");
	HS_CHECK(a.Compare("abc") == 0 && a.Compare("abd") < 0 && a.Compare("abb") > 0);
	HS_CHECK(a.CompareNoCase("ABC") == 0 && a.CompareNoCase("ABD") < 0 && a.CompareNoCase("AB") > 0);
	HS_CHECK(CHsString("あ").CompareNoCase("あ") == 0 && CHsString("あ").CompareNoCase("a") > 0);

	// 部分文字列の境界-----------------------------------------------------------------------------
	HS_CHECK(a.Mid(1) == "bc" && a.Mid(1, 1) == "b" && a.Mid(-1, 2) == "ab");
	HS_CHECK(a.Mid(3).IsEmpty() && a.Mid(10, 1).IsEmpty() && a.Mid(0, -1).IsEmpty() && a.Mid(1, 100) == "bc");
	HS_CHECK(a.Left(2) == "ab" && a.Left(-1).IsEmpty() && a.Left(10) == "abc");
	HS_CHECK(a.Right(2) == "bc" && a.Right(-1).IsEmpty() && a.Right(10) == "abc");

	// 検索-----------------------------------------------------------------------------------------
	const CHsString	f("abcabc");
	HS_CHECK(f.Find('b') == 1 && f.Find('b', 2) == 4 && f.Find('x') == -1 && f.Find('a', 100) == -1);
	HS_CHECK(f.Find("ca") == 2 && f.Find("abc", 1) == 3 && f.Find("x") == -1 && f.Find('a', -5) == 0);
	HS_CHECK(f.ReverseFind('a') == 3 && f.ReverseFind('x') == -1);
	HS_CHECK(f.FindOneOf("cb") == 1 && f.FindOneOf("xy") == -1);

	// 大文字小文字の変換。日本語は壊さない---------------------------------------------------------
	s = "aBc-表ソ";
	s.MakeUpper();
	HS_CHECK(s == "ABC-表ソ");
	s.MakeLower();
	HS_CHECK(s == "abc-表ソ");
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	TestStringEdit
// [機能]	CHsString の置換、削除、挿入、空白の除去、書式、数値への変換を確かめる
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
static void TestStringEdit()
{
	// 置換、削除、挿入-----------------------------------------------------------------------------
	CHsString	s("a.b.c");
	HS_CHECK(s.Replace(".", "::") == 2 && s == "a::b::c");
	HS_CHECK(s.Replace("::", "") == 2 && s == "abc");
	HS_CHECK(s.Replace("", "") == 0 && s.Replace("", "x") == 0 && s == "abc");		// #3
	HS_CHECK(s.Replace(s.GetData(), "xyz") == 1 && s == "xyz");
	HS_CHECK(s.Replace('y', 'Y') == 1 && s == "xYz");
	s = "a,b,c";
	HS_CHECK(s.Remove(',') == 2 && s == "abc");
	HS_CHECK(s.Insert(1, "XY") == 5 && s == "aXYbc");
	HS_CHECK(s.Insert(100, '!') == 6 && s == "aXYbc!");
	HS_CHECK(s.Insert(-1, '?') == 7 && s == "?aXYbc!");
	HS_CHECK(s.Delete(0) == 1 && s.Delete(1, 2) == 2 && s == "abc!");
	HS_CHECK(s.Delete(3, 100) == 1 && s.Delete(3) == 0 && s.Delete(-1) == 0 && s == "abc");

	// #1 全角空白は文字単位で除き、日本語を壊さない------------------------------------------------
	const char*	words[]	= { "あ", "ダ", "　あ　", "表ソ能", "、。" };
	for (const char* psz : words)
	{
		CHsString	w(psz);
		w.TrimLeft();
		w.TrimRight();
		HS_CHECK(CHsConv::IsValidUtf8(w) && !w.IsEmpty());
	}
	// 前後の空白と指定した文字の除去---------------------------------------------------------------
	s = "　 \t\r\n　あダ　 \r\n　";
	s.Trim();
	HS_CHECK(s == "あダ");
	s = "　　";
	s.Trim();
	HS_CHECK(s.IsEmpty());
	s = " x ";
	s.TrimLeft();
	HS_CHECK(s == "x ");
	s.TrimRight();
	HS_CHECK(s == "x");
	s = "--あ--";
	s.Trim("-");
	HS_CHECK(s == "あ");
	s = "あ";
	s.Trim("あ");		// ASCII以外は対象にしない
	HS_CHECK(s == "あ");

	// #5 書式の引数に自分自身を使う。長い文字列----------------------------------------------------
	s = "abc";
	HS_CHECK(s.Format("<%s>", s.GetData()) && s == "<abc>");
	HS_CHECK(s.AppendFormat("[%s]", s.GetData()) && s == "<abc>[<abc>]");
	HS_CHECK(s.Format("%d,%.2f,%s", 12, 1.5, "あ") && s == "12,1.50,あ");
	HS_CHECK(s.Format("%s", "") && s.IsEmpty());
	const std::string	strLong(100000, 'x');
	HS_CHECK(s.Format("%s", strLong.c_str()) && s.GetLength() == 100000);

	// 数値への変換---------------------------------------------------------------------------------
	HS_CHECK(CHsString(" -12abc").Int() == -12 && CHsString("abc").Int() == 0 && CHsString().Int() == 0);
	HS_CHECK(CHsString("2.5").Double() == 2.5 && CHsString("x").Double() == 0.0);
	HS_CHECK(CHsString("-0.25").Float() == -0.25f);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	TestStringField
// [機能]	CHsString の区切りで分けた項目の数と取り出しを確かめる
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
static void TestStringField()
{
	// #6 空の項目を数える場合と飛ばす場合----------------------------------------------------------
	const CHsString	s("a,,b");		// #6
	HS_CHECK(s.GetFieldCount(',') == 3);
	HS_CHECK(s.GetField(',', 0) == "a" && s.GetField(',', 1) == "" && s.GetField(',', 2) == "b");
	HS_CHECK(s.GetField(',', 3) == "" && s.GetField(',', 100) == "" && s.GetField(',', -1) == "");
	HS_CHECK(s.GetFieldCount(',', true) == 2 && s.GetField(',', 1, true) == "b" && s.GetField(',', 2, true) == "");

	// 空の文字列と、末尾や連続する区切り
	HS_CHECK(CHsString().GetFieldCount(',') == 1 && CHsString().GetFieldCount(',', true) == 1);
	HS_CHECK(CHsString().GetField(',', 0) == "");
	HS_CHECK(CHsString("a,").GetFieldCount(',') == 2 && CHsString("a,").GetFieldCount(',', true) == 1);
	HS_CHECK(CHsString("\a\ax\a\ayz\a").GetFieldCount('\a', true) == 2);
	HS_CHECK(CHsString("\a\ax\a\ayz\a").GetField('\a', 1, true) == "yz");

	// 区切り文字列は文字の集合ではなく、全体で1つの区切り
	const CHsString	m("1::2:3::");
	HS_CHECK(m.GetFieldCount("::") == 3 && m.GetField("::", 1) == "2:3" && m.GetField("::", 2) == "");
	HS_CHECK(CHsString("あ、い").GetField("、", 1) == "い");
	HS_CHECK(m.GetFieldCount("") == 1 && m.GetField("", 0) == m);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	TestArray
// [機能]	CHsIntArray と CHsBoolArray の追加、挿入、削除、並べ替え、複写を確かめる
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
static void TestArray()
{
	// 追加、大きさの変更、並べ替え-----------------------------------------------------------------
	CHsIntArray	a;
	HS_CHECK(a.IsEmpty() && a.GetSize() == 0 && a.GetUpperBound() == -1);
	HS_CHECK(a.Add(5) == 0 && a.Add(3) == 1);
	HS_CHECK(a.SetSize(4) && a[2] == 0 && a[3] == 0 && a.GetUpperBound() == 3);
	a.SetAt(2, 9);
	a.ElementAt(3) = 1;
	a.QuickSort();
	HS_CHECK(a[0] == 1 && a[1] == 3 && a[2] == 5 && a.GetAt(3) == 9);
	// 挿入、削除、自分自身の追加、番号を指定した拡張-----------------------------------------------
	HS_CHECK(a.InsertAt(1, 7, 2) && a.GetSize() == 6 && a[1] == 7 && a[2] == 7 && a[3] == 3);
	HS_CHECK(a.InsertAt(a.GetSize(), a[0]) && a[6] == 1);
	a.RemoveAt(1, 2);
	HS_CHECK(a.GetSize() == 5 && a[1] == 3);
	HS_CHECK(a.Append(a) == 5 && a.GetSize() == 10 && a[5] == a[0] && a[9] == a[4]);
	HS_CHECK(a.SetAtGrow(12, a[1]) && a.GetSize() == 13 && a[12] == 3 && a[11] == 0);
	HS_CHECK(a.SetAtGrow(0, 4) && a[0] == 4);
	HS_CHECK(a.FreeExtra() && a.GetData()[0] == 4);

	// 確保に失敗しても内容は変わらない-------------------------------------------------------------
	HS_CHECK(!a.SetSize(INT64_MAX / 2) && a.GetSize() == 13 && a[0] == 4);
	HS_CHECK(!a.SetAtGrow(INT64_MAX / 2, 1) && a.GetSize() == 13);

	// 複写した配列は独立している-------------------------------------------------------------------
	CHsIntArray	b(a);
	CHsIntArray	c;
	c = a;
	b[0] = 100;
	HS_CHECK(b.GetSize() == 13 && c.GetSize() == 13 && a[0] == 4 && c[0] == 4);
	a.ZeroInit();
	HS_CHECK(a.GetSize() == 13 && a[0] == 0 && a[12] == 0);
	a.RemoveAll();
	HS_CHECK(a.IsEmpty());

	// bool の配列の要素は1byte---------------------------------------------------------------------
	CHsBoolArray	flags;
	HS_CHECK(flags.Add(1) == 0 && sizeof(flags[0]) == 1);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	TestStringArray
// [機能]	CHsStringArray の追加、挿入、検索、並べ替え、代入を確かめる
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
static void TestStringArray()
{
	// 追加と再確保---------------------------------------------------------------------------------
	CHsStringArray	a;
	HS_CHECK(a.Add("b") == 0 && a.Add("a") == 1);
	for (int i = 0; i < 100; ++i)		// #4 再確保をまたいで自分の要素を追加する
	{
		a.Add(a[0]);
	}
	HS_CHECK(a.GetSize() == 102 && a[101] == "b");
	// 挿入、検索、並べ替え-------------------------------------------------------------------------
	HS_CHECK(a.InsertAt(0, a[1]) && a[0] == "a" && a[1] == "b" && a[2] == "a");
	HS_CHECK(a.Find("a") == 0 && a.Find("b") == 1 && a.Find("z") == -1);
	a.QuickSort();
	HS_CHECK(a[0] == "a" && a[a.GetUpperBound()] == "b");

	// 代入と大きさの変更---------------------------------------------------------------------------
	CHsStringArray	b;
	b = a;								// #2 代入で二重解放にならない
	a.RemoveAll();
	HS_CHECK(b.GetSize() == 103 && b[0] == "a");
	HS_CHECK(b.SetSize(105) && b[104].IsEmpty());
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	TestConv
// [機能]	Shift_JIS と UTF-8 の変換と、UTF-8 の検査を確かめる
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
static void TestConv()
{
	// 正しい文字列の変換---------------------------------------------------------------------------
	const char*	pszSjis	= "\x95\x5C\x83\x5C\x94\x5C";		// 表ソ能
	HS_CHECK(CHsConv::SjisToUtf8(pszSjis) == "表ソ能");
	HS_CHECK(CHsConv::SjisToUtf8(pszSjis, 2) == "表");
	HS_CHECK(CHsConv::SjisToUtf8("").IsEmpty() && CHsConv::SjisToUtf8(nullptr).IsEmpty());
	HS_CHECK(CHsConv::SjisToUtf8("a\0b", 3).GetLength() == 3);
	bool	bLossy	= true;
	HS_CHECK(CHsConv::Utf8ToSjis("表ソ能", &bLossy) == pszSjis && !bLossy);
	HS_CHECK(CHsConv::Utf8ToSjis("a😀b", &bLossy).Left(1) == "a" && bLossy);
	HS_CHECK(CHsConv::Utf8ToSjis("", &bLossy).IsEmpty() && !bLossy);

	// 不正なバイトは置換文字にして、残りを変換する-------------------------------------------------
	const char*	bad		= "\xEF\xBF\xBD";
	HS_CHECK(CHsConv::SjisToUtf8("a\xFF" "b") == CHsString("a") + bad + "b");
	HS_CHECK(CHsConv::SjisToUtf8("a\x81") == CHsString("a") + bad);
	HS_CHECK(CHsConv::SjisToUtf8("\x81\n") == CHsString(bad) + "\n");
	HS_CHECK(CHsConv::SjisToUtf8("\x85\x40z") == CHsString(bad) + "z");		// 未定義の2byte文字
	const CHsString	garbage	= CHsConv::SjisToUtf8("\x80\xA0\xFD\xFE\xCD\xCD\xCD\xCD", 8);
	HS_CHECK(CHsConv::IsValidUtf8(garbage) && !garbage.IsEmpty());

	// 同じ文字が複数のコードにあるとき、変換できない文字、不正な UTF-8。どの OS でも Windows の変換と同じ-----------
	HS_CHECK(CHsConv::Utf8ToSjis("∵≒￢№Ⅰⅰ髙") == "\x81\xE6\x81\xE0\x81\xCA\x87\x82\x87\x54\xFA\x40\xFB\xFC");
	HS_CHECK(CHsConv::SjisToUtf8("\xEE\xEF\x81\x60\x81\x7C\xF0\x40") == "ⅰ～－\xEE\x80\x80");
	bool	bLost	= false;
	HS_CHECK(CHsConv::Utf8ToSjis("a😀b", &bLost) == "a??b" && bLost);
	HS_CHECK(CHsConv::Utf8ToSjis("\xE0\x80\x80" "a") == "??a" && CHsConv::Utf8ToSjis("\xF0\x80\x80\x80") == "???");
	HS_CHECK(CHsConv::Utf8ToSjis("\xE3\x81" "a") == "?a" && CHsConv::Utf8ToSjis("\xC0\x80") == "??");
	// 似た文字への置き換えを Windows が持つ文字。文字列の最後にあっても、ほかの文字を失わない
	for (const char* psz : { "¢", "£", "«", "¬", "¯", "µ", "·", "¸", "»", "ゔ", "\xE3\x82\x99", "\xE3\x82\x9A" })
	{
		bLost = false;
		HS_CHECK(CHsConv::Utf8ToSjis(psz, &bLost) == "?" && bLost);
		bLost = false;
		HS_CHECK(CHsConv::Utf8ToSjis(CHsString("あ") + psz + psz, &bLost) == "\x82\xA0??" && bLost);
		bLost = false;
		HS_CHECK(CHsConv::Utf8ToSjis(CHsString(psz) + "m", &bLost) == "?m" && bLost);
	}
	// UTF-8 の検査---------------------------------------------------------------------------------
	HS_CHECK(CHsConv::IsValidUtf8("") && CHsConv::IsValidUtf8("aあ😀"));
	HS_CHECK(!CHsConv::IsValidUtf8(pszSjis) && !CHsConv::IsValidUtf8("\xE3\x81") && !CHsConv::IsValidUtf8("\xC0\xAF"));
	HS_CHECK(!CHsConv::IsValidUtf8("\xED\xA0\x80") && !CHsConv::IsValidUtf8("\xF4\x90\x80\x80"));
	HS_CHECK(!CHsConv::IsValidUtf8("あ", 2));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	TestFile
// [機能]	CHsFile の日本語のパス(#7)での読み書き、共有、エラーの検出を確かめる
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
static void TestFile()
{
	namespace fs = std::filesystem;
	const fs::path		path	= fs::temp_directory_path() / (HsTestTempName(u8"試験_表ソ能_") + u8".tmp");
	const std::u8string	u8Path	= path.u8string();
	const std::string	strPath(u8Path.begin(), u8Path.end());

	// 開いていないときと、開けないとき-------------------------------------------------------------
	CHsFile	file;
	HS_CHECK(!file.IsOpen() && file.GetPos() == -1 && file.GetSize() == -1 && !file.Seek(0));
	HS_CHECK(!file.OpenRead((strPath + ".none").c_str()) && !file.OpenRead("") && !file.OpenRead(nullptr));

	// 書き出し-------------------------------------------------------------------------------------
	HS_CHECK(file.OpenWrite(strPath.c_str()));
	HS_CHECK(file.Write("0123456789", 10) == 10 && file.GetPos() == 10 && file.GetSize() == 10);
	HS_CHECK(file.Flush() && !file.HasError() && file.Close() && !file.IsOpen());
	HS_CHECK(fs::exists(path) && fs::file_size(path) == 10);

	// 読み込みと位置の移動-------------------------------------------------------------------------
	{
		CHsFile	reader;
		CHsFile	reader2;
		CHsFile	writer;
		char	buf[32]	= {};
		HS_CHECK(reader.OpenRead(strPath.c_str()) && reader2.OpenRead(strPath.c_str()));
		HS_CHECK(!writer.OpenWrite(strPath.c_str()));		// 読込み中の書換えは拒否する
		HS_CHECK(reader.GetSize() == 10 && reader.GetPos() == 0);
		HS_CHECK(reader.Seek(4) && reader.Read(buf, 3) == 3 && std::memcmp(buf, "456", 3) == 0);
		HS_CHECK(reader.Seek(-2, SEEK_END) && reader.Read(buf, sizeof(buf)) == 2 && !reader.HasError());
		HS_CHECK(reader.Seek(-1, SEEK_CUR) && reader.GetPos() == 9);
		HS_CHECK(reader.Write("x", 1) == 0 && reader.HasError() && !reader.Close());	// 書込みエラーの検出
	}

	// フォルダーは開けない。書込み禁止のファイルは、削除も置き換えもできない-----------------------
	{
		const std::string	strOther	= strPath + ".new";
		const std::u8string	u8Dir		= fs::temp_directory_path().u8string();
		const std::string	strDir(u8Dir.begin(), u8Dir.end());
		CHsFile				other;
		HS_CHECK(!other.OpenRead(strDir.c_str()));
		HS_CHECK(other.OpenWrite(strOther.c_str()) && other.Close());
		constexpr fs::perms	WRITE_PERMS	= fs::perms::owner_write | fs::perms::group_write | fs::perms::others_write;
		fs::permissions(path, WRITE_PERMS, fs::perm_options::remove);
		HS_CHECK(!HsPlatformReplaceFile(strOther.c_str(), strPath.c_str()) && !HsPlatformDeleteFile(strPath.c_str()));
		HS_CHECK(HsPlatformFileExists(strPath.c_str()) && HsPlatformFileExists(strOther.c_str()));
		fs::permissions(path, WRITE_PERMS, fs::perm_options::add);
		HS_CHECK(HsPlatformDeleteFile(strOther.c_str()) && !HsPlatformFileExists(strOther.c_str()));
	}

	// 4GBを超える位置------------------------------------------------------------------------------
	HS_CHECK(file.OpenRead(strPath.c_str()) && !file.HasError());
	HS_CHECK(file.Seek(5000000000LL) && file.GetPos() == 5000000000LL);
	file.Close();
	HS_CHECK(fs::remove(path));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	TestSafeFile
// [機能]	一時ファイルの名前が重ならず、前からあるファイルを変えないことを確かめる
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
static void TestSafeFile()
{
	namespace fs = std::filesystem;
	const fs::path	dir		= fs::temp_directory_path() / HsTestTempName(u8"保存_ソ能_");
	const auto		ToText	= [](const fs::path& path)
	{
		const std::u8string	str	= path.u8string();
		return std::string(str.begin(), str.end());
	};
	const auto		Read	= [](const fs::path& path)
	{
		std::ifstream	is(path, std::ios::binary);
		return std::string(std::istreambuf_iterator<char>(is), {});
	};
	const auto		Count	= [&dir]
	{
		return std::distance(fs::directory_iterator(dir), fs::directory_iterator());
	};
	fs::create_directories(dir);
	const fs::path		path	= dir / (std::u8string(60, u8'n') + u8"_表.dat");
	const std::string	strPath	= ToText(path);

	// 新しく作るときだけ開ける---------------------------------------------------------------------
	CHsFile	file;
	HS_CHECK(file.OpenNew(strPath.c_str()) && file.Write("old", 3) == 3 && file.Close());
	HS_CHECK(!file.OpenNew(strPath.c_str()) && Read(path) == "old");

	// 同じ保存先に2つ同時------------------------------------------------------------------------
	{
		CHsSafeFile	a;
		CHsSafeFile	b;
		HS_CHECK(a.Open(strPath.c_str()) && b.Open(strPath.c_str()) && Count() == 3);
		HS_CHECK(a.File().Write("aaaa", 4) == 4 && b.File().Write("bb", 2) == 2);
		HS_CHECK(a.Commit() == EHsCommitResult::Ok && Read(path) == "aaaa");
		HS_CHECK(b.Commit() == EHsCommitResult::Ok && Read(path) == "bb" && Count() == 1);
		HS_CHECK(a.Open(strPath.c_str()) && Count() == 2);		// 確定しなければ消える
	}
	HS_CHECK(Read(path) == "bb" && Count() == 1);

	// 多くのスレッドから同時。中身が混ざらず、一時ファイルが残らない-------------------------------
	{
		std::vector<std::thread>	aThread;
		std::atomic<int>			nBad	= 0;
		for (int t = 0; t < 8; ++t)
		{
			aThread.emplace_back([&, t]
			{
				const std::string	str(5000 + t, static_cast<char>('a' + t));
				for (int i = 0; i < 20; ++i)
				{
					CHsSafeFile	safe;
					const bool	bWritten	= safe.Open(strPath.c_str())
						&& safe.File().Write(str.data(), static_cast<int64_t>(str.size())) == static_cast<int64_t>(str.size());
					// 置き換えは、ほかのスレッドと重なると失敗してよい
					nBad += !bWritten || safe.Commit() == EHsCommitResult::WriteError;
				}
			});
		}
		for (std::thread& t : aThread)
		{
			t.join();
		}
		const std::string	str	= Read(path);
		HS_CHECK(nBad == 0 && Count() == 1);
		HS_CHECK(!str.empty() && str == std::string(5000 + (str[0] - 'a'), str[0]));
	}

	// 計算式と設定の保存は、前に使っていた名前のファイルを変えない---------------------------------
	const fs::path	fcf	= dir / "a.fcf";
	const fs::path	ini	= dir / "a.ini";
	for (const char* psz : { "a.fcf.tmp", "a.ini.tmp0" })
	{
		std::ofstream(dir / psz) << "prior";
	}
	CHsFormulaAnal	formula;
	HS_CHECK(formula.Save(ToText(fcf).c_str()) && fs::exists(fcf));
	CHsProfile		profile;
	profile.Create(ToText(ini).c_str());
	profile.Set("A", "B", 1);
	HS_CHECK(profile.Save() && fs::exists(ini));
	HS_CHECK(Read(dir / "a.fcf.tmp") == "prior" && Read(dir / "a.ini.tmp0") == "prior" && Count() == 5);
	fs::remove_all(dir);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	TestBase
// [機能]	base と platform の試験をすべて実行する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void TestBase()
{
	TestStringBasic();
	TestStringEdit();
	TestStringField();
	TestArray();
	TestStringArray();
	TestConv();
	TestFile();
	TestSafeFile();
}
