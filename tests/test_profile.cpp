//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	test_profile.cpp
//	目的		:	INIの読み書きと、数値の文字列化の試験
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cmath>
#include <filesystem>
#include <limits>
#include <string>

#include "lib/HsMisc/HsProfile.h"
#include "lib/base/HsFile.h"
#include "lib/base/HsNumText.h"
#include "HsTest.h"

namespace
{
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Utf8
	// [機能]	パスを UTF-8 の文字列にする
	// [引数]	path	: パス
	// [戻値]	UTF-8 の文字列
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string Utf8(const std::filesystem::path& path)
	{
		const std::u8string	str	= path.u8string();
		return std::string(str.begin(), str.end());
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Put
	// [機能]	試験用のファイルを、指定した内容で作る
	// [引数]	strPath	: ファイル名
	//			str		: 書く内容
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Put(const std::string& strPath, const std::string& str)
	{
		CHsFile	file;
		HS_CHECK(file.OpenWrite(strPath.c_str()));
		file.Write(str.data(), static_cast<int64_t>(str.size()));
		HS_CHECK(file.Close());
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Read
	// [機能]	ファイルの内容をすべて読む
	// [引数]	strPath	: ファイル名
	// [戻値]	ファイルの内容、開けないときは空
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string Read(const std::string& strPath)
	{
		CHsFile	file;
		if (!file.OpenRead(strPath.c_str()))
		{
			return std::string();
		}
		std::string	str(static_cast<size_t>(file.GetSize()), '\0');
		file.Read(str.data(), static_cast<int64_t>(str.size()));
		return str;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestParse
	// [機能]	INIの解釈(空白、引用符、コメント、重複、数値)を確かめる
	// [引数]	strPath	: 作業用のファイル名
	// [戻値]	なし
	// [備考]	期待する値は Win32 の GetPrivateProfileString で確認したもの
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestParse(const std::string& strPath)
	{
		Put(strPath, "pre=1\r\n  [ Sec A ]  junk\r\n a key  =  v a l  \r\nq=\"  x  \"\r\nq2='y'\r\nq3=\"z'\r\nc=1;x\r\n;d=2\r\n"
			"noeq\r\nem=\r\ndup=1\r\nDUP=2\r\nn3=0x1F\r\nn5=4294967297\r\n[sec a]\r\nonly2=1\r\n[D]\nlf=unix\nlast=noeol");
		CHsProfile	prf;
		HS_CHECK(prf.Load(strPath.c_str()));
		// 文字列の取り出し-------------------------------------------------------------------------
		HS_CHECK(prf.GetString("Sec A", "A KEY") == "v a l");
		HS_CHECK(prf.GetString("sec a", "q") == "  x  ");
		HS_CHECK(prf.GetString("Sec A", "q2") == "y");
		HS_CHECK(prf.GetString("Sec A", "q3") == "\"z'");
		HS_CHECK(prf.GetString("Sec A", "c") == "1;x");
		HS_CHECK(prf.GetString("Sec A", ";d", "no") == "no");
		HS_CHECK(prf.GetString("Sec A", "noeq", "def  ") == "def");
		HS_CHECK(prf.GetString("Sec A", "em", "no") == "");
		HS_CHECK(prf.GetString("Sec A", "dup") == "1");
		HS_CHECK(prf.GetString("Sec A", "only2", "no") == "no");		// 同じ名前のセクションは最初だけ
		HS_CHECK(prf.GetString("D", "lf") == "unix" && prf.GetString("d", "last") == "noeol");
		// 数値の取り出し---------------------------------------------------------------------------
		HS_CHECK(prf.GetInt("Sec A", "n3", 0) == 31 && prf.GetInt("Sec A", "n5", 0) == 1);
		HS_CHECK(prf.GetInt("Sec A", "em", 7) == 7);
		CHsString	str;
		prf.Get("Sec A", "c", str);
		HS_CHECK(str == "1");
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestTypes
	// [機能]	真偽値、色、実数、番号付きの名前の書き込みと読み戻しを確かめる
	// [引数]	strPath	: 作業用のファイル名
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestTypes(const std::string& strPath)
	{
		// 書いて、ファイルの内容を照合-------------------------------------------------------------
		CHsProfile	prf;
		prf.Create(strPath.c_str());
		prf.SetB("s", "b", true);
		prf.SetCol("s", "col", 0x0A80FF);
		prf.Set("s", "d", 1.0e6);
		prf.SetKN("s", "Line", 3, 5);
		prf.SetSN("t", "k", 1, "v;comment");
		HS_CHECK(prf.Save());
		HS_CHECK(Read(strPath) == "[s]\r\nb=ON\r\ncol=R010 G128 B255\r\nd=1e+006\r\nLine3=5\r\n[t1]\r\nk=v;comment\r\n");

		// 読み戻して照合---------------------------------------------------------------------------
		CHsProfile	in;
		HS_CHECK(in.Load(strPath.c_str()));
		bool		b		= false;
		uint32_t	dwCol	= 0;
		double		d		= 0.0;
		int			n		= 0;
		CHsString	str;
		in.GetB("s", "b", b);
		in.GetCol("s", "col", dwCol);
		in.Get("s", "d", d);
		in.GetKN("s", "Line", 3, n);
		in.GetSN("t", "k", 1, str);
		HS_CHECK(b && dwCol == 0x0A80FF && d == 1.0e6 && n == 5 && str == "v");
		HS_CHECK(!in.WriteString("s", "a=b", "1") && !in.WriteString("s", "a", "1\r\n2"));
		// 両端の引用符と空白も、読み直して同じ値になる。ほかの値は囲まない
		for (const char* psz : { "", "A", "'A'", "\"A\"", "\"'A'\"", " A", "A ", "'A", "A'", "'", "\"", "''", " ' ", "a=b;c", "'A' 'B'" })
		{
			HS_CHECK(in.WriteString("s", "q", CHsProfile::Quote(psz)) && in.Save() && in.Load(strPath.c_str()));
			HS_CHECK(in.GetString("s", "q") == psz);
		}
		HS_CHECK(CHsProfile::Quote("A") == "A" && CHsProfile::Quote("'A") == "'A" && CHsProfile::Quote("'A'") == "\"'A'\"");
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestUpdate
	// [機能]	INIの更新と保存(行の保存、文字コード、壊れた内容)を確かめる
	// [引数]	strPath	: 作業用のファイル名
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestUpdate(const std::string& strPath)
	{
		// 触らない行と順序、改行を保つ-------------------------------------------------------------
		const std::string	strBase	= "; top\r\n[s]\r\n Key1 = old  \r\n\r\n; note\r\n\n[t]\na=1";
		Put(strPath, strBase);
		CHsProfile	prf;
		HS_CHECK(prf.Load(strPath.c_str()));
		prf.Set("S", "KEY1", "new");
		prf.Set("s", "k2", "x");
		prf.Set("u", "k", "y");
		HS_CHECK(prf.Save());
		HS_CHECK(Read(strPath) == "; top\r\n[s]\r\n Key1 =new  \r\nk2=x\r\n\r\n; note\r\n\n[t]\na=1\r\n[u]\r\nk=y\r\n");

		// Shift_JIS は保ち、表せない文字があれば保存しない-----------------------------------------
		const std::string	strSjis	= "[s]\r\n\x95\x5c=\x8e\xa6\r\n";		// 表=示
		Put(strPath, strSjis);
		HS_CHECK(prf.Load(strPath.c_str()) && prf.GetEncoding() == EHsTextEncoding::Sjis);
		HS_CHECK(prf.GetString("s", "表") == "示");
		prf.Set("s", "a", "あ");
		HS_CHECK(prf.Save());
		HS_CHECK(Read(strPath) == strSjis + "a=\x82\xa0\r\n");
		prf.Set("s", "a", "\xF0\x9F\x98\x80");		// Shift_JIS にない文字
		HS_CHECK(!prf.Save());
		HS_CHECK(Read(strPath) == strSjis + "a=\x82\xa0\r\n");

		// UTF-8(BOM の有無の両方)------------------------------------------------------------------
		for (const bool bBom : { false, true })
		{
			const std::string	strHead	= bBom ? "\xEF\xBB\xBF" : "";
			Put(strPath, strHead + "[s]\r\n表=示\r\n");
			HS_CHECK(prf.Load(strPath.c_str()));
			HS_CHECK(prf.GetEncoding() == (bBom ? EHsTextEncoding::Utf8Bom : EHsTextEncoding::Utf8));
			HS_CHECK(prf.GetString("s", "表") == "示");
			prf.Set("s", "a", "\xF0\x9F\x98\x80");
			HS_CHECK(prf.Save());
			HS_CHECK(Read(strPath) == strHead + "[s]\r\n表=示\r\na=\xF0\x9F\x98\x80\r\n");
		}

		// 途中で切れた内容、長い行、NUL------------------------------------------------------------
		for (size_t i = 0; i <= strBase.size(); ++i)
		{
			Put(strPath, strBase.substr(0, i));
			HS_CHECK(prf.Load(strPath.c_str()));
			prf.Set("s", "Key1", "v");
			HS_CHECK(prf.Save() && prf.Load(strPath.c_str()) && prf.GetString("s", "Key1") == "v");
		}
		Put(strPath, "[s\r\nk=" + std::string(200000, 'a') + "\r\nj=1\r\n" + std::string("\0x=1\r\n", 6) + "[");
		HS_CHECK(prf.Load(strPath.c_str()));
		HS_CHECK(prf.GetString("s", "k").GetLength() == 200000 && prf.GetInt("s", "j", 0) == 1);

		// ないファイルは空。読めないファイルは保存もしない-----------------------------------------
		HS_CHECK(prf.Load((strPath + ".none").c_str()) && !prf.HasKey("s", "k"));
		Put(strPath, std::string("\xFF\xFE[\0s\0]\0", 8));
		HS_CHECK(!prf.Load(strPath.c_str()) && !prf.Save());
		prf.Create((strPath + "/no/such").c_str());
		prf.Set("s", "k", 1);
		HS_CHECK(!prf.Save());
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestNumText
	// [機能]	数値の文字列化が VC6 の printf と同じ結果になることを確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestNumText()
	{
		// 期待する値は VC6 の printf の結果
		HS_CHECK(HsFormatG(0.0) == "0");
		HS_CHECK(HsFormatG(-0.0) == "0");
		HS_CHECK(HsFormatG(1.0e6) == "1e+006");
		HS_CHECK(HsFormatG(0.00001234) == "1.234e-005");
		HS_CHECK(HsFormatG(1234567.0) == "1.23457e+006");
		HS_CHECK(HsFormatG(100000.0) == "100000");
		HS_CHECK(HsFormatF(0.5, 0) == "1" && HsFormatF(2.5, 0) == "3" && HsFormatF(-0.5, 0) == "-1");
		HS_CHECK(HsFormatF(0.005, 2) == "0.01");
		HS_CHECK(HsFormatF(-0.001, 2) == "-0.00");
		HS_CHECK(HsFormatF(1.0e20, 1) == "100000000000000000000.0");
		HS_CHECK(HsFormatE(99.96, 1, true) == "1.0E+002");
		HS_CHECK(HsFormatG(std::numeric_limits<double>::infinity()) == "1.#INF");
		HS_CHECK(HsFormatF(std::numeric_limits<double>::infinity(), 2) == "1.#J");
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	TestProfile
// [機能]	INIの読み書きと数値の文字列化の試験を、一時フォルダーで実行する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void TestProfile()
{
	const std::filesystem::path	dir	= std::filesystem::temp_directory_path() / HsTestTempName(u8"HS試験_ini_");
	std::filesystem::create_directories(dir);
	const std::string	strPath	= Utf8(dir / u8"設定.ini");
	TestParse(strPath);
	TestTypes(strPath);
	TestUpdate(strPath);
	TestNumText();
	// 一時ファイルが残らない-----------------------------------------------------------------------
	int	nFiles	= 0;
	for ([[maybe_unused]] const auto& entry : std::filesystem::directory_iterator(dir))
	{
		++nFiles;
	}
	HS_CHECK(nFiles == 1);
	std::filesystem::remove_all(dir);
}
