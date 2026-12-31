//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	test_mf_txt.cpp
//	目的		:	区切りテキスト(MF_TXT)の取込みを確かめる。試験の中で作ったファイルと docs/sample の見本を読むので、
//					サンプルは要らない
//	作成		:	2026/12/29	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>

#include "core/HsDecimate.h"
#include "core/HsStatAnal.h"
#include "import/HsImportCommon.h"
#include "import/HsImportOld.h"
#include "lib/HsMeas/HsFormulaAnal.h"
#include "lib/HsMeas/HsSaveText.h"
#include "lib/HsMeas/HsValueText.h"
#include "lib/base/HsConv.h"
#include "HsTest.h"

namespace
{
	namespace fs = std::filesystem;

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ToUtf8
	// [機能]	パスを UTF-8 の文字列にする
	// [引数]	path	: パス
	// [戻値]	UTF-8 の文字列
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string ToUtf8(const fs::path& path)
	{
		const std::u8string	str	= path.u8string();
		return std::string(str.begin(), str.end());
	}

	// ファイルを作り直して、内容をそのまま書く
	void WriteText(const fs::path& path, const std::string& str)
	{
		std::ofstream(path, std::ios::binary | std::ios::trunc) << str;
	}

	// UTF-8 の文字列を Shift_JIS にする
	std::string Sjis(const std::u8string& str)
	{
		const CHsString	s	= CHsConv::Utf8ToSjis(reinterpret_cast<const char*>(str.c_str()));
		return std::string(s.GetData(), s.GetData() + s.GetLength());
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	読んだ結果
	//-----------------------------------------------------------------------------------------------------------------
	struct Image
	{
		EHsImportResult		eResult	= EHsImportResult::Unsupported;
		CHsTmdImage			tmd;				// 読んだイメージ
		HSS_TMD_HEADER		header	= {};		// ヘッダー
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Read
	// [機能]	MF_TXT で読む
	// [引数]	path		: 読むファイル
	//			pszCfgDir	: cfg を探すフォルダー、nullptr なら指定なし
	//			image		: 結果の出力先
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Read(const fs::path& path, const char* pszCfgDir, Image& image)
	{
		image.eResult	= HsReadMF_TXT(ToUtf8(path).c_str(), image.tmd, nullptr, pszCfgDir);
		image.header	= {};
		if (image.eResult == EHsImportResult::Ok)
		{
			std::memcpy(&image.header, image.tmd.GetData(), sizeof(image.header));
		}
	}

	// チャンネル情報を取り出す。ない番号は 0 で埋めた値
	HSS_TMD_DATAINFO ChannelOf(const Image& image, uint32_t nCh)
	{
		HSS_TMD_DATAINFO	info	= {};
		if (image.eResult == EHsImportResult::Ok && nCh < image.header.dwChNum)
		{
			std::memcpy(&info, image.tmd.GetData() + sizeof(HSS_TMD_HEADER) + nCh * sizeof(info), sizeof(info));
		}
		return info;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestJepx
	// [機能]	配る cfg の JEPX のスポット価格の区分を確かめる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	48点/日の固定で、先頭の行の日付の0時から始まる(旧版にない StartDay)
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestJepx(const fs::path& dir)
	{
		const fs::path	path	= dir / "a.csv";
		std::u8string	strJepx	= u8"受渡日,時刻コード,売り入札量(kWh),システムプライス(円/kWh)\n";
		for (int i = 0; i < 96; ++i)
		{
			const std::string	strRow	= (i < 48 ? "2026/04/01," : "2026/04/02,") + std::to_string(i % 48 + 1) + ",34891650,17.75\n";
			strJepx.append(strRow.begin(), strRow.end());
		}
		WriteText(path, Sjis(strJepx));
		Image	image;
		Read(path, HS_CFG_DIR, image);
		HS_CHECK(image.eResult == EHsImportResult::Ok && image.header.dwStepNum == 96 && image.header.dwChNum == 4);
		HS_CHECK(std::strcmp(image.header.szTime, "2026/04/01-00:00:00") == 0);
		HS_CHECK(std::strcmp(image.header.szDeviceName, "MF_TXT") == 0);
		HS_CHECK(image.header.fSmpRate == 48.0f && image.header.cSmpRateType == HS_TMD_TIME_DAY);
		// 価格は uint16 の 0.01円単位、量は uint32 の 50kWh単位で、ずれなく入る。日時(4byte)、時刻コード(2byte)、量(4byte)の後にある
		HS_CHECK(ChannelOf(image, 2).cDataType == HS_TMD_TYPE_U32 && ChannelOf(image, 3).cDataType == HS_TMD_TYPE_U16);
		for (const auto& [pszPrice, nRaw] : { std::pair("0.00", 0), std::pair("8.58", 858), std::pair("17.75", 1775),
			std::pair("252.00", 25200), std::pair("655.35", 65535) })
		{
			const std::string	strRow	= std::string("2026/04/01,1,34891650,") + pszPrice + "\n";
			std::u8string		strOne	= u8"受渡日,時刻コード,売り入札量(kWh),システムプライス(円/kWh)\n";
			strOne.append(strRow.begin(), strRow.end());
			WriteText(path, Sjis(strOne));
			Image	one;
			Read(path, HS_CFG_DIR, one);
			const int64_t	nTop	= static_cast<int64_t>(sizeof(HSS_TMD_HEADER) + 4 * sizeof(HSS_TMD_DATAINFO));
			uint32_t		nVolume	= 0;
			uint16_t		nPrice	= 0;
			HS_CHECK(one.eResult == EHsImportResult::Ok && one.tmd.GetSize() == nTop + 12);
			if (one.eResult == EHsImportResult::Ok && one.tmd.GetSize() == nTop + 12)
			{
				std::memcpy(&nVolume, one.tmd.GetData() + nTop + 6, sizeof(nVolume));
				std::memcpy(&nPrice, one.tmd.GetData() + nTop + 10, sizeof(nPrice));
			}
			HS_CHECK(nVolume == 34891650 / 50 && nPrice == nRaw);
		}
		WriteText(path, Sjis(u8"受渡日,時刻コード,システムプライス(円/kWh)\nx,1,2\n"));
		Image	bad;
		Read(path, HS_CFG_DIR, bad);
		HS_CHECK(bad.eResult != EHsImportResult::Ok);
	}

	// 見出しが "DateTime,t1,t2" の区分の cfg。t1 の換算の傾きが pszSlope
	std::string Cfg(const char* pszSlope)
	{
		return std::string("[TEST]\r\nDelimita=,\r\nDayDelimita=/\r\nDayCol=1\r\nTag Line=1\r\nData Line=2\r\nInclude=t1\r\n")
			+ "n\tt1\tu\tS16\t0\t10\t0\t10\t" + pszSlope + "\t0\t1\t0\tt1\r\n";
	}

	// Cfg の区分で読むデータ
	const std::string	DATA	= "DateTime,t1,t2\n2012/01/02 03:04:00,1,2\n2012/01/02 03:05:00,2,3\n";

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestCfgSearch
	// [機能]	cfg の検索の順を確かめる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	データと同じフォルダー、cfgのフォルダー、その下の plugins、plugin の順に探す
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestCfgSearch(const fs::path& dir)
	{
		const fs::path	dirData	= dir / "data";
		const fs::path	dirCfg	= dir / u8"設定";
		fs::create_directories(dirData);
		fs::create_directories(dirCfg / "plugin");
		fs::create_directories(dirCfg / "plugins");
		WriteText(dirData / "a.csv", DATA);
		const std::string	strCfgDir	= ToUtf8(dirCfg);
		// 使われた cfg の傾き。読めなければ -1
		const auto	Slope	= [&dirData](const char* pszCfgDir)
		{
			Image	image;
			Read(dirData / "a.csv", pszCfgDir, image);
			return image.eResult == EHsImportResult::Ok && image.header.dwChNum == 3 ? ChannelOf(image, 1).fSlope : -1.0f;
		};
		// 優先度の低い順に cfg を置いて、使われる傾きを確かめる------------------------------------
		HS_CHECK(Slope(strCfgDir.c_str()) == -1.0f);		// cfg がなければ読まない
		WriteText(dirCfg / "plugin" / "MF_TXT.cfg", Cfg("0.125"));
		HS_CHECK(Slope(strCfgDir.c_str()) == 0.125f);
		HS_CHECK(Slope(nullptr) == -1.0f);
		WriteText(dirCfg / "plugins" / "MF_TXT.cfg", Cfg("0.1875"));
		HS_CHECK(Slope(strCfgDir.c_str()) == 0.1875f);		// plugins は旧版の plugin より先
		WriteText(dirCfg / "MF_TXT.cfg", Cfg("0.25"));
		HS_CHECK(Slope(strCfgDir.c_str()) == 0.25f);
		WriteText(dirData / "MF_TXT.cfg", Cfg("0.5"));
		HS_CHECK(Slope(strCfgDir.c_str()) == 0.5f);
		HS_CHECK(Slope(nullptr) == 0.5f);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestCfgEncoding
	// [機能]	配る cfg が UTF-8 で、どの文字コードの cfg でも同じ結果になることを確かめる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestCfgEncoding(const fs::path& dir)
	{
		const fs::path	dirTo	= dir / "encoding";
		fs::create_directories(dirTo);
		const fs::path	path	= dirTo / "a.csv";
		WriteText(path, Sjis(u8"受渡日,時刻コード,システムプライス(円/kWh)\n2026/04/01,1,17.75\n2026/04/01,2,8.58\n"));
		// 配る cfg-----------------------------------------------------------------------------------
		std::ifstream		in(fs::path(HS_CFG_DIR) / "MF_TXT.cfg", std::ios::binary);
		const std::string	strCfg((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
		HS_CHECK(!strCfg.empty() && CHsConv::IsValidUtf8(strCfg.data(), static_cast<int>(strCfg.size())));
		const CHsString	sjis	= CHsConv::Utf8ToSjis(strCfg.c_str());
		// Shift_JIS、UTF-8、BOM 付きで、できるイメージが同じ------------------------------------------
		Image	image[3];
		const std::string	astrCfg[3]	= { std::string(sjis.GetData(), sjis.GetData() + sjis.GetLength()), strCfg,
			"\xEF\xBB\xBF" + strCfg };
		for (int i = 0; i < 3; ++i)
		{
			WriteText(dirTo / "MF_TXT.cfg", astrCfg[i]);
			Read(path, nullptr, image[i]);
			HS_CHECK(image[i].eResult == EHsImportResult::Ok);
		}
		const size_t	nSize	= static_cast<size_t>(image[0].tmd.GetSize());
		for (int i = 1; i < 3; ++i)
		{
			HS_CHECK(nSize > 0 && image[i].tmd.GetSize() == image[0].tmd.GetSize()
				&& std::memcmp(image[0].tmd.GetData(), image[i].tmd.GetData(), nSize) == 0);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestUnmatched
	// [機能]	どの区分にも合わないファイルと、除外の文字列のあるファイルを読まないことを確かめる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestUnmatched(const fs::path& dir)
	{
		const fs::path	dirTo	= dir / "unmatched";
		fs::create_directories(dirTo);
		const fs::path		path	= dirTo / "a.csv";
		const std::string	strPath	= ToUtf8(path);
		// 配る cfg のどの区分にも合わないファイル。短いものと、長いもの
		std::string	strGeneric	= "time,a,b\n2012/01/02 03:04:00,1,2\n";
		WriteText(path, strGeneric);
		Image	image;
		Read(path, HS_CFG_DIR, image);
		HS_CHECK(image.eResult == EHsImportResult::Unsupported);
		for (int i = 0; i < 30; ++i)
		{
			strGeneric += "2012/01/02 03:" + std::to_string(10 + i) + ":00,1,2\n";
		}
		WriteText(path, strGeneric);
		Read(path, HS_CFG_DIR, image);
		HS_CHECK(image.eResult == EHsImportResult::Unsupported);
		Read(path, nullptr, image);							// cfg がない
		HS_CHECK(image.eResult == EHsImportResult::Unsupported);
		// 条件に合わない区分しかないとき。最後の区分で読む指定をすれば読める
		WriteText(dirTo / "MF_TXT.cfg", Cfg("0.5"));
		Read(path, nullptr, image);
		HS_CHECK(image.eResult == EHsImportResult::Unsupported);
		CHsTmdImage	tmd;
		HS_CHECK(HsReadDelimText(strPath.c_str(), tmd, nullptr, nullptr, "MF_TXT", true) == EHsImportResult::Ok);
		// 除外の文字列のある区分は、どちらの指定でも読まない
		std::string	strExclude	= Cfg("0.5");
		strExclude.insert(strExclude.find("n\tt1"), "Exclude=t2\r\n");
		WriteText(dirTo / "MF_TXT.cfg", strExclude);
		WriteText(path, DATA);
		Read(path, nullptr, image);
		HS_CHECK(image.eResult == EHsImportResult::Unsupported);
		HS_CHECK(HsReadDelimText(strPath.c_str(), tmd, nullptr, nullptr, "MF_TXT", true) == EHsImportResult::Unsupported);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestEmptyLine
	// [機能]	途中の空行で読むのをやめたとき、後ろにデータが残っていれば、途中で切れたデータになることを確かめる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	末尾の空行や、数字のない行だけなら、普通に読めたことになる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestEmptyLine(const fs::path& dir)
	{
		const fs::path	dirTo	= dir / "empty";
		fs::create_directories(dirTo);
		WriteText(dirTo / "MF_TXT.cfg", Cfg("0.5"));
		const std::string	strMore	= "2012/01/02 03:06:00,3,4\n2012/01/02 03:07:00,4,5\n2012/01/02 03:08:00,5,6";
		for (const auto& [strRest, nRest] : { std::pair<std::string, int64_t>{ "", 0 }, { "\n", 0 }, { "\n\n\n", 0 }, { "\nEND\n", 0 },
			{ "\n" + strMore, 3 }, { "\n\n" + strMore + "\n\n", 3 } })
		{
			WriteText(dirTo / "a.csv", DATA + strRest);
			Image		image;
			Read(dirTo / "a.csv", nullptr, image);
			CHsDataMF	data;
			HS_CHECK(image.eResult == EHsImportResult::Ok
				&& data.LoadImage(image.tmd.GetData(), image.tmd.GetSize(), "a.csv") == EHsLoadResult::Ok);
			HS_CHECK(data.GetAbsSteps() == 2 && data.GetDeclaredSteps() == 2 + nRest && data.IsTruncated() == (nRest > 0));
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestDocSample
	// [機能]	docs/sample の見本が、見本の cfg で読めることを確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	cfg はデータと同じフォルダーのものが使われる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestDocSample()
	{
		Image	image;
		Read(fs::path(HS_DOC_SAMPLE_DIR) / "sample.csv", nullptr, image);
		HS_CHECK(image.eResult == EHsImportResult::Ok);
		HS_CHECK(image.header.dwChNum == 5 && image.header.dwStepNum > 0);
		HS_CHECK(std::strcmp(ChannelOf(image, 1).szTagName, "TEMP") == 0);
	}

	// 2つの読込みの結果が、1byte も違わないか
	bool SameImage(const Image& a, const Image& b)
	{
		return a.eResult == EHsImportResult::Ok && b.eResult == EHsImportResult::Ok && a.tmd.GetSize() == b.tmd.GetSize()
			&& std::memcmp(a.tmd.GetData(), b.tmd.GetData(), static_cast<size_t>(a.tmd.GetSize())) == 0;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestUtf8
	// [機能]	UTF-8 のデータが、同じ内容の Shift_JIS のデータと同じ結果になることを確かめる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	² ³ µ は、cfg とデータのどちらにあっても 2 3 μ になる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestUtf8(const fs::path& dir)
	{
		const fs::path	dirTo	= dir / "utf8";
		fs::create_directories(dirTo);
		const fs::path	path	= dirTo / "a.csv";
		const auto		Text	= [](const std::u8string& str) { return std::string(str.begin(), str.end()); };
		const std::u8string	strCfg	= u8"[日本語]\r\nDelimita=,\r\nDayDelimita=/\r\nDayCol=1\r\nTag Line=1\r\nData Line=2\r\n"
			u8"Check Line=1\r\nCheck String=日時,電流\r\nInclude=面積\r\n"
			u8"日時\tTIME\t\t13\t0\t1\t0\t1\t1\t0\t0\t0\t日時\r\n"
			u8"電流\tI\tµA\t6\t0\t10\t0\t10\t1\t0\t1\t0\t電流(µA)\r\n";
		const std::u8string	strOld	= u8"日時,電流(μA),面積(m2),体積(m3),状態(μm)\n2026/04/01 00:00:00,1,2,3,4\n"
			u8"2026/04/01 00:00:01,5,6,7,正常\n";
		const std::u8string	strNew	= u8"日時,電流(µA),面積(m²),体積(m³),状態(µm)\n2026/04/01 00:00:00,1,2,3,4\n"
			u8"2026/04/01 00:00:01,5,6,7,正常\n";
		WriteText(dirTo / "MF_TXT.cfg", Text(strCfg));
		Image	sjis;
		WriteText(path, Sjis(strOld));
		HS_CHECK(!HsImportDetectUtf8(ToUtf8(path).c_str()));
		Read(path, nullptr, sjis);
		HS_CHECK(sjis.eResult == EHsImportResult::Ok && sjis.header.dwChNum == 5);
		HS_CHECK(std::string(ChannelOf(sjis, 1).szTagName) == "I");
		HS_CHECK(std::string(ChannelOf(sjis, 1).szUnit) == Sjis(u8"μA"));
		HS_CHECK(std::string(ChannelOf(sjis, 2).szUnit) == "m2");
		// UTF-8、BOM 付き、置き換える文字を含む UTF-8----------------------------------------------
		for (const std::string& str : { Text(strOld), "\xEF\xBB\xBF" + Text(strOld), Text(strNew), "\xEF\xBB\xBF" + Text(strNew) })
		{
			WriteText(path, str);
			HS_CHECK(HsImportDetectUtf8(ToUtf8(path).c_str()));
			Image	image;
			Read(path, nullptr, image);
			HS_CHECK(SameImage(sjis, image));
		}
		// Shift_JIS の cfg でも同じ
		std::u8string	strCfgSjis	= strCfg;
		for (size_t n; (n = strCfgSjis.find(u8"µ")) != std::u8string::npos; )
		{
			strCfgSjis.replace(n, std::u8string(u8"µ").size(), u8"μ");
		}
		WriteText(dirTo / "MF_TXT.cfg", Sjis(strCfgSjis));
		Image	image;
		Read(path, nullptr, image);
		HS_CHECK(SameImage(sjis, image));
		// ASCII だけなら UTF-8 にしない
		WriteText(path, DATA);
		HS_CHECK(!HsImportDetectUtf8(ToUtf8(path).c_str()));
		// 半角カナだけの Shift_JIS は、UTF-8 としても正しい並びでも UTF-8 にしない。単位の記号だけなら UTF-8
		WriteText(path, "\xD2\xB1,\xC3\xBD\n");
		HS_CHECK(!HsImportDetectUtf8(ToUtf8(path).c_str()));
		for (const std::u8string& str : { std::u8string(u8"T(°C)\n"), std::u8string(u8"µm,Ω,m²\n"), std::u8string(u8"°C,ﾒｱ\n") })
		{
			WriteText(path, Text(str));
			HS_CHECK(HsImportDetectUtf8(ToUtf8(path).c_str()));
		}
		// 調べる先頭の 1MiB の切れ目で、文字が途中になるファイル------------------------------------
		for (int nBefore = 0; nBefore <= 3; ++nBefore)
		{
			std::string	str	= Text(u8"時");
			str.append(1024 * 1024 - str.size() - nBefore, 'a');
			str += Text(u8"刻\n");
			WriteText(path, str);
			HS_CHECK(HsImportDetectUtf8(ToUtf8(path).c_str()));
		}
		// 切れ目より後だけに ASCII 以外があれば、判らないので Shift_JIS
		WriteText(path, std::string(1024 * 1024 - 1, 'a') + Text(u8"時刻\n"));
		HS_CHECK(!HsImportDetectUtf8(ToUtf8(path).c_str()));
		// Shift_JIS は、切れ目をまたいでも UTF-8 にしない
		std::string	strLong	= Sjis(u8"時刻");
		strLong.append(1024 * 1024 - strLong.size() - 1, 'a');
		WriteText(path, strLong + Sjis(u8"時刻\n"));
		HS_CHECK(!HsImportDetectUtf8(ToUtf8(path).c_str()));
	}

	// 欠測の試験の列。先頭の full は空にしない
	const char* const	MISS_TAG[]	= { "full", "f4", "f8", "u16", "s16", "u32", "s32", "u16n", "s16n", "u32n", "s32n" };
	constexpr int		MISS_TYPE[]	= { 0, 6, 7, 0, 1, 2, 3, 0, 1, 2, 3 };
	const char* const	MISS_SLOPE[]= { "1", "1", "1", "0.1", "1", "1", "1", "-0.5", "-1", "-1", "-0.001" };

	// 欠測の試験の cfg。strKey は区分に加える行
	std::string MissCfg(const std::string& strKey)
	{
		std::string	str	= "[M]\r\nDelimita=,\r\nDayDelimita=/\r\nDayCol=1\r\nTag Line=1\r\nData Line=2\r\nInclude=f4\r\n" + strKey
			+ "d\tTIME\t\t13\t0\t1\t0\t1\t1\t0\t0\t0\tDateTime\r\n";
		for (size_t i = 0; i < std::size(MISS_TAG); ++i)
		{
			str += std::string("n\t") + MISS_TAG[i] + "\t\t" + std::to_string(MISS_TYPE[i]) + "\t0\t10\t0\t10\t"
				+ MISS_SLOPE[i] + "\t0\t-1\t0\t" + MISS_TAG[i] + "\r\n";
		}
		return str;
	}

	// 有効かどうかを、行の順に 'o'(有効)と '-'(欠測)で表す
	std::string Valid(const CHsDataMF& data, int nCh)
	{
		std::string	str;
		for (int64_t i = 0; i < data.GetAbsSteps(); ++i)
		{
			double	d	= 0;
			str += data.GetData(nCh, i, d, false) ? 'o' : '-';
		}
		return str;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestEmptyMissing
	// [機能]	空の欄が欠測になり、グラフ、表、統計、計算式、保存で値として数えないことを確かめる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestEmptyMissing(const fs::path& dir)
	{
		const fs::path	dirTo	= dir / "missing";
		fs::create_directories(dirTo);
		const fs::path	path	= dirTo / "a.csv";
		std::string		strData	= "DateTime";
		for (const char* psz : MISS_TAG)
		{
			strData += std::string(",") + psz;
		}
		strData += ",def\n"
			"2026/04/01 00:00:00,7,1.5,2.5,5,-5,5,-5,-50,5,-5,1,3\n"
			// 引用符と空白だけの欄も空
			"2026/04/01 00:00:01,65535,,\"\",\" \",  ,,\"\",, \"\" ,,,\n"
			// 列が足りない行
			"2026/04/01 00:00:02,7,1.5\n"
			// 欠測の値に近い、有効な値
			"2026/04/01 00:00:03,7,1.5,2.5,6553.3,-32767,4294966000,-2147483000,-32767,32767,-4294966000,2147483,3\n";
		WriteText(path, strData);
		WriteText(dirTo / "MF_TXT.cfg", MissCfg("EmptyMissing=1\r\n"));
		Image		image;
		Read(path, nullptr, image);
		CHsDataMF	data;
		HS_CHECK(image.eResult == EHsImportResult::Ok
			&& data.LoadImage(image.tmd.GetData(), image.tmd.GetSize(), "a.csv") == EHsLoadResult::Ok);
		if (data.GetChannels() != 13 || data.GetAbsSteps() != 4)
		{
			HS_CHECK(false);
			return;
		}
		// チャンネル 0 は時刻、1 は full、12 は定義のない列
		HS_CHECK(Valid(data, 1) == "oooo");
		HS_CHECK(data.GetData(1, 1, false) == 65535 && data.GetChannel(1).GetMaxLimit() == FLT_MAX);
		for (int nCh = 2; nCh < data.GetChannels(); ++nCh)
		{
			HS_CHECK(Valid(data, nCh) == (nCh == 2 ? "o-oo" : "o--o"));
			// 実数の型は、限界を変えない
			const CHsScaleData&	channel	= data.GetChannel(nCh);
			if (channel.GetDataType() == HS_TMD_TYPE_R32 || channel.GetDataType() == HS_TMD_TYPE_R64)
			{
				HS_CHECK(channel.GetMinLimit() == -FLT_MAX && channel.GetMaxLimit() == FLT_MAX);
				HS_CHECK(std::isnan(data.GetData(nCh, 1, false)));
			}
			// 表は空欄、グラフは点の数と最小、最大に含めない
			HS_CHECK(HsFormatData(data, nCh, 1, false, "").IsEmpty() && !HsFormatData(data, nCh, 0, false, "").IsEmpty());
			HsPlotColumn	col		= {};
			const double	d0		= data.GetData(nCh, 0, false);
			const double	d3		= data.GetData(nCh, 3, false);
			HS_CHECK(HsDecimate(data, nCh, 0, 4, 1, &col, nullptr, false) && col.nValid == (nCh == 2 ? 3 : 2));
			HS_CHECK(col.dMin == std::min(d0, d3) && col.dMax == std::max(d0, d3));
		}
		// 統計---------------------------------------------------------------------------------------
		CHsStatSegmentArray	aSegment;
		CHsStatResult		stat;
		HS_CHECK(HsStatAddSegment(data, false, 0, 4, aSegment)
			&& HsCalcStat(data, aSegment, false, stat) == EHsAnalResult::Ok);
		for (int nCh = 2; !stat.IsEmpty() && nCh < data.GetChannels(); ++nCh)
		{
			const double	d0	= data.GetData(nCh, 0, false);
			const double	d3	= data.GetData(nCh, 3, false);
			HS_CHECK(stat.GetValue(HS_STAT_MIN, 0, nCh) == std::min(d0, d3));
			HS_CHECK(stat.GetValue(HS_STAT_MAX, 0, nCh) == std::max(d0, d3));
			HS_CHECK(std::isfinite(stat.GetValue(HS_STAT_AVG, 0, nCh)));
		}
		// 保存して読み直しても、同じ所が欠測----------------------------------------------------------
		for (const int32_t nCompress : { HS_TMD_COMPRESS_NONE, HS_TMD_COMPRESS_NIFSQ8, HS_TMD_COMPRESS_BLOSC2 })
		{
			const fs::path	pathTmd	= dirTo / "a.tmd";
			HsTmdSaveOption	option;
			option.nCompress	= nCompress;
			CHsDataMF	load;
			HS_CHECK(HsSaveTmd(data, ToUtf8(pathTmd).c_str(), option) == EHsSaveResult::Ok
				&& load.Load(ToUtf8(pathTmd).c_str()) == EHsLoadResult::Ok);
			HS_CHECK(load.GetChannels() == data.GetChannels() && load.GetAbsSteps() == 4);
			for (int nCh = 1; load.GetChannels() == data.GetChannels() && nCh < data.GetChannels(); ++nCh)
			{
				HS_CHECK(Valid(load, nCh) == Valid(data, nCh));
				HS_CHECK(HsFormatData(load, nCh, 3, false) == HsFormatData(data, nCh, 3, false));
			}
		}
		// テキストの保存。欠測は空欄になる(test_save で確かめる)。ここでは失敗しないことだけを確かめる
		HsTextSaveOption	text;
		HS_CHECK(HsSaveText(data, ToUtf8(dirTo / "a.txt").c_str(), text) == EHsSaveResult::Ok);
		// 計算式。欠測の点の結果は欠測で、Step の平均は有効な値だけを使う-------------------------------
		for (const uint32_t dwStep : { 1u, 4u })
		{
			CHsDataMF		work;
			CHsFormulaAnal	formula;
			HS_CHECK(work.LoadImage(image.tmd.GetData(), image.tmd.GetSize(), "a.csv") == EHsLoadResult::Ok);
			formula.AddOutput("x", "", "", 0, 10, -1);
			formula.AddOutput("y", "", "", 0, 10, -1);
			formula.SetStep(dwStep);
			formula.SetFormaula("x=f4*2\ny=u16*2");
			HS_CHECK(formula.CalcSingleData(work, 0, work.GetSteps()) == EHsCalcResult::Ok);
			const int	nX	= work.GetChannels() - 2;
			if (dwStep == 1)
			{
				// Step が 1 の式も、整数の欠測の値は欠測にする
				HS_CHECK(Valid(work, nX) == "o-oo");
				HS_CHECK(Valid(work, nX + 1) == "o--o" && std::fabs(work.GetData(nX + 1, 0, false) - 2 * data.GetData(4, 0, false)) < 0.01);
			}
			else
			{
				HS_CHECK(Valid(work, nX) == "oooo" && work.GetData(nX, 0, false) == 3.0);
				HS_CHECK(Valid(work, nX + 1) == "oooo" && work.GetData(nX + 1, 0, false) < 7000.0);
			}
		}
		// DirectInt でも同じ-------------------------------------------------------------------------
		WriteText(dirTo / "MF_TXT.cfg", MissCfg("EmptyMissing=1\r\nDirectInt=1\r\n"));
		Image		direct;
		Read(path, nullptr, direct);
		CHsDataMF	dataDirect;
		HS_CHECK(direct.eResult == EHsImportResult::Ok
			&& dataDirect.LoadImage(direct.tmd.GetData(), direct.tmd.GetSize(), "a.csv") == EHsLoadResult::Ok);
		for (int nCh = 2; nCh < dataDirect.GetChannels(); ++nCh)
		{
			HS_CHECK(Valid(dataDirect, nCh).substr(1, 2) == (nCh == 2 ? "-o" : "--"));
		}
		// 指定しなければ、空の欄は 0、列が足りない行は直前の項目----------------------------------------
		for (const char* pszKey : { "", "EmptyMissing=0\r\n" })
		{
			WriteText(dirTo / "MF_TXT.cfg", MissCfg(pszKey));
			Image		old;
			Read(path, nullptr, old);
			CHsDataMF	dataOld;
			HS_CHECK(old.eResult == EHsImportResult::Ok
				&& dataOld.LoadImage(old.tmd.GetData(), old.tmd.GetSize(), "a.csv") == EHsLoadResult::Ok);
			HS_CHECK(dataOld.GetData(2, 1, false) == 0 && dataOld.GetData(3, 2, false) == 1.5);
			for (int nCh = 1; nCh < dataOld.GetChannels(); ++nCh)
			{
				HS_CHECK(Valid(dataOld, nCh) == "oooo" && dataOld.GetChannel(nCh).GetMinLimit() == -FLT_MAX
					&& dataOld.GetChannel(nCh).GetMaxLimit() == FLT_MAX);
			}
		}
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	main
// [機能]	区切りテキストの取込みの試験を実行する
// [引数]	なし
// [戻値]	0:全部成功、1:失敗がある
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int main()
{
	const fs::path	dir	= fs::temp_directory_path() / HsTestTempName(u8"HS試験_mf_txt_");
	std::error_code	ec;
	fs::remove_all(dir, ec);
	fs::create_directories(dir);
	TestJepx(dir);
	TestCfgSearch(dir);
	TestCfgEncoding(dir);
	TestUnmatched(dir);
	TestEmptyLine(dir);
	TestUtf8(dir);
	TestEmptyMissing(dir);
	TestDocSample();
	fs::remove_all(dir, ec);
	std::printf("%d checks, %d failed\n", g_nHsTestCount, g_nHsTestFail);
	return g_nHsTestFail == 0 ? 0 : 1;
}
