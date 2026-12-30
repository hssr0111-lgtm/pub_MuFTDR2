//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	test_mf_txt.cpp
//	目的		:	区切りテキスト(MF_TXT)の取込みを確かめる。試験の中で作ったファイルと docs/sample の見本を読むので、
//					サンプルは要らない
//	作成		:	2026/12/29	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>

#include "import/HsImportCommon.h"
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
	TestDocSample();
	fs::remove_all(dir, ec);
	std::printf("%d checks, %d failed\n", g_nHsTestCount, g_nHsTestFail);
	return g_nHsTestFail == 0 ? 0 : 1;
}
