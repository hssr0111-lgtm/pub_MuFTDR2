//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	test_plugin.cpp
//	目的		:	取込みのプラグインの読込み、読込み関数との一致、登録と失敗の扱いを確かめる
//	作成		:	2026/12/28	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include <wx/init.h>

#include "ImportPlugins.h"
#include "import/HsImport.h"
#include "lib/HsMeas/HsDataMF.h"
#include "HsTest.h"
#include "HsTestMseed.h"
#include "HsTestNetcdf.h"
#include "HsTestReaders.h"

namespace
{
	namespace fs = std::filesystem;

	// 偽のプラグインの読込み関数の型
	using FuncFakeRead	= int32_t (*)(const char*, const HsImportHost*, HsImportImage*);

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

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MakeData
	// [機能]	区切りテキストのデータを作る
	// [引数]	nRows	: データの行数
	// [戻値]	ファイルの内容(UTF-8)
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string MakeData(int nRows)
	{
		std::string	str	= "DateTime,TAG1,TAG2\r\n";
		for (int i = 0; i < nRows; ++i)
		{
			str += "2026/04/01 09:" + std::to_string(10 + i / 60) + ":" + std::to_string(10 + i % 50) + ","
				+ std::to_string(i % 90) + ".25," + std::to_string(-i) + "\r\n";
		}
		return str;
	}

	// MakeData を読む MF_TXT.cfg。TAG1 の型と傾きを指定する
	std::string MakeCfg(const char* pszType, const char* pszSlope)
	{
		const std::u8string	strName	= u8"温度";
		return std::string("[TEST]\r\nDelimita=,\r\nDayDelimita=/\r\nDayCol=1\r\nTag Line=1\r\nData Line=2\r\nInclude=TAG1\r\n")
			+ std::string(strName.begin(), strName.end()) + "\tTAG1\tdegC\t" + pszType + "\t0\t100\t0\t100\t" + pszSlope
			+ "\t0\t2\t0\tTAG1\r\n";
	}

	// 登録されている形式を識別名で探す。なければ nullptr
	const HsImportPlugin* FindFormat(const char* pszId)
	{
		for (int i = 0; i < HsGetImportFormatCount(); ++i)
		{
			if (std::strcmp(HsGetImportFormat(i)->pszId, pszId) == 0)
			{
				return HsGetImportFormat(i);
			}
		}
		return nullptr;
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	通知の回数を数えて、指定の回で中止する進捗の通知先
	//-----------------------------------------------------------------------------------------------------------------
	struct Progress : IHsProgress
	{
		int		nCount	= 0;		// 通知された回数
		int		nStop	= 0;		// この回数で中止する。0 は中止しない

		bool OnProgress(int64_t, int64_t) override
		{
			return ++nCount != nStop;
		}
	};

	// 進捗の通知を Progress に渡す。本体の代わりに pfnRead を直接呼ぶときに使う
	int32_t HostProgress(void* pUser, int64_t nDone, int64_t nTotal)
	{
		return static_cast<Progress*>(pUser)->OnProgress(nDone, nTotal) ? 1 : 0;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CheckSame
	// [機能]	プラグインの出力が読込み関数の出力と同じで、HsImportFile でも読めることを確かめる
	// [引数]	pszId		: 形式の識別名
	//			path		: 読むファイル
	//			pszCfgDir	: cfg を探すフォルダー。nullptr 可
	// [戻値]	プラグインが返したイメージ
	// [備考]	その形式のプラグインを読み込んでいること
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string CheckSame(const char* pszId, const fs::path& path, const char* pszCfgDir = HS_CFG_DIR)
	{
		const std::string			strPath	= ToUtf8(path);
		const HsImportPlugin*	pNow	= FindFormat(pszId);
		std::string					strImage;
		HS_CHECK(pNow);
		if (!pNow)
		{
			return strImage;
		}
		// 読込み関数と、プラグインの読込み-------------------------------------------------------
		CHsTmdImage			image;
		HS_CHECK(HsTestRead(pszId, strPath.c_str(), image, pszCfgDir) == EHsImportResult::Ok);
		Progress			progress;
		const HsImportHost	host	= { &progress, HostProgress, pszCfgDir, nullptr };
		HsImportImage		plugin	= {};
		const int32_t		nResult	= pNow->pfnRead(strPath.c_str(), &host, &plugin);
		HS_CHECK(nResult == HS_IMPORT_PLUGIN_OK);
		if (nResult == HS_IMPORT_PLUGIN_OK)
		{
			HS_CHECK(plugin.nSize > 0 && plugin.nSize == image.GetSize()
				&& std::memcmp(plugin.pData, image.GetData(), static_cast<size_t>(plugin.nSize)) == 0);
			strImage.assign(reinterpret_cast<const char*>(plugin.pData), static_cast<size_t>(plugin.nSize));
			pNow->pfnFree(&plugin);
		}
		// 本体の入口から読む-----------------------------------------------------------------------
		CHsDataMF					data;
		const HsImportPlugin*	pFormat	= nullptr;
		HS_CHECK(HsImportFile(strPath.c_str(), data, nullptr, pszCfgDir, &pFormat) == EHsImportResult::Ok);
		HS_CHECK(pFormat == pNow);
		return strImage;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestLoad
	// [機能]	プラグインを読み込み、旧版の判定の順に、正しい内容で並ぶことを確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	最初に実行する
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestLoad()
	{
		HS_CHECK(HsGetImportFormatCount() == 0 && !HsGetImportFormat(0) && !HsGetImportFormat(-1));		// 本体は何も持たない
		wxArrayString	astrError;
		HS_CHECK(HsLoadImportPlugins(wxString::FromUTF8(HS_PLUGIN_DIR), astrError) == HS_PLUGIN_COUNT);
		HS_CHECK(astrError.empty());
		// 並びと内容-------------------------------------------------------------------------------
		const std::vector<Reader>&			readers		= HsTestReaderList();
		const std::vector<HsTestSample>		samples		= HsTestPrivateSamples();
		const int							nReaders	= static_cast<int>(readers.size());
		HS_CHECK(HsGetImportFormatCount() == nReaders);
		for (int i = 0; i < nReaders && i < HsGetImportFormatCount(); ++i)
		{
			const HsImportPlugin&	now		= *HsGetImportFormat(i);
			const Reader&			reader	= readers[static_cast<size_t>(i)];
			HS_CHECK(std::strcmp(now.pszId, reader.pszId) == 0);
			HS_CHECK(std::strcmp(now.pszName, reader.pszName) == 0);
			HS_CHECK(std::strcmp(now.pszWild, reader.pszWild) == 0);
			HS_CHECK(now.nText == reader.nText);
			HS_CHECK(std::strcmp(now.pszVersion, "1.0.0") == 0);
			// 公開する形式のサンプルはないので、TestRead で作るファイルで確かめる
			bool	bSample	= std::strcmp(now.pszId, "MF_TXT") == 0 || std::strcmp(now.pszId, "JMA") == 0
				|| std::strcmp(now.pszId, "MSEED") == 0 || std::strcmp(now.pszId, "NETCDF") == 0;
			for (const HsTestSample& item : samples)
			{
				bSample = bSample || std::strcmp(item.pszId, now.pszId) == 0;
			}
			HS_CHECK(bSample);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestRead
	// [機能]	作ったファイルとサンプルで読込み関数との一致を確かめ、読めないときと中止の結果を確かめる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	サンプルがなければ、その分は省く
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestRead(const fs::path& dir)
	{
		// 作ったファイル(日本語のパス)。cfg のフォルダー2通りと、データと同じフォルダー------------
		const fs::path	dirData	= dir / u8"日本語のデータ";
		const fs::path	dirCfg	= dir / u8"設定";
		const fs::path	dirBase	= dir / "base";
		const fs::path	path	= dirData / u8"測定.csv";
		fs::create_directories(dirData);
		fs::create_directories(dirCfg);
		fs::create_directories(dirBase);
		WriteText(path, MakeData(500));
		WriteText(dirBase / "MF_TXT.cfg", MakeCfg("R32", "1"));
		const std::string	strPlain	= CheckSame("MF_TXT", path, ToUtf8(dirBase).c_str());
		WriteText(dirCfg / "MF_TXT.cfg", MakeCfg("S16", "0.01"));
		const std::string	strCfg		= CheckSame("MF_TXT", path, ToUtf8(dirCfg).c_str());
		HS_CHECK(strCfg != strPlain);
		WriteText(dirData / "MF_TXT.cfg", MakeCfg("S16", "0.01"));		// データと同じフォルダーが先
		HS_CHECK(CheckSame("MF_TXT", path, ToUtf8(dirBase).c_str()) == strCfg);

		// miniSEED。試験で作る------------------------------------------------------------------------
		const fs::path	pathMseed	= dirData / u8"波形.mseed";
		HsMseedBytes	mseed;
		HsMseedSpec		spec;
		HsMseedStream(mseed, spec, std::vector<double>(500, 1.0));
		WriteText(pathMseed, std::string(mseed.begin(), mseed.end()));
		HS_CHECK(!CheckSame("MSEED", pathMseed).empty());
		// 気象庁の強震観測データ。テキストの形式の中では MF_TXT より先
		const fs::path	pathJma	= dirData / u8"加速度.csv";
		WriteText(pathJma, "SITE CODE= 1 test\r\nLAT.= 35\r\nLON.= 139\r\nSAMPLING RATE= 100Hz\r\nUNIT  = gal\r\n"
			"INITIAL TIME = 2024 01 01 00 00 00\r\nNS,EW,UD\r\n1,2,3\r\n4,5,6\r\n");
		HS_CHECK(!CheckSame("JMA", pathJma).empty());

		// NetCDF。試験で作る。作るパスは ASCII にして、日本語のパスへ写す----------------------------
		const fs::path	pathNcOrg	= dir / "wave.nc";
		for (const int nMode : { 0, NC_NETCDF4 })
		{
			{
				CHsTestNc	nc(ToUtf8(pathNcOrg), nMode);
				const int	nTime	= nc.Dim("time", 500);
				const int	v		= nc.Var("v", NC_DOUBLE, { nTime });
				nc.EndDef();
				nc.Put(v, { 500 }, std::vector<double>(500, 1.0));
			}
			const fs::path	pathNc	= dirData / u8"波形.nc";
			fs::copy_file(pathNcOrg, pathNc, fs::copy_options::overwrite_existing);
			HS_CHECK(!CheckSame("NETCDF", pathNc).empty());
		}
		// 本体の時間帯が、プラグインを通して届く
		{
			CHsTestNc	nc(ToUtf8(pathNcOrg), 0);
			const int	nTime	= nc.Dim("time", 2);
			const int	t		= nc.Var("time", NC_DOUBLE, { nTime });
			nc.Text(t, "units", "seconds since 2024-01-01");
			const int	v		= nc.Var("v", NC_DOUBLE, { nTime });
			nc.EndDef();
			nc.Put(t, { 2 }, { 0, 1 });
			nc.Put(v, { 2 }, { 1, 2 });
		}
		if (const HsImportPlugin* pNetcdf = FindFormat("NETCDF"))
		{
			const HsImportHost	host	= { nullptr, nullptr, nullptr, "+09:00" };
			HsImportImage		plugin	= {};
			CHsTmdImage			image;
			HS_CHECK(HsReadNETCDFThreads(ToUtf8(pathNcOrg).c_str(), image, nullptr, nullptr, 0, "+09:00")
				== EHsImportResult::Ok);
			HS_CHECK(pNetcdf->pfnRead(ToUtf8(pathNcOrg).c_str(), &host, &plugin) == HS_IMPORT_PLUGIN_OK);
			HS_CHECK(plugin.pData && plugin.nSize == image.GetSize()
				&& std::memcmp(plugin.pData, image.GetData(), static_cast<size_t>(plugin.nSize)) == 0);
			HS_CHECK(std::string(image.GetHeader().szTime) == "2024/01/01-09:00:00");
			pNetcdf->pfnFree(&plugin);
		}

		// サンプル。非公開の形式があるときだけ-----------------------------------------------------
		for (const HsTestSample& item : HsTestPrivateSamples())
		{
			const fs::path	sample	= fs::path(HS_SAMPLE_DIR) / item.pszFile;
			if (fs::exists(sample))
			{
				CheckSame(item.pszId, sample);
			}
			else
			{
				std::printf("skip %s\n", ToUtf8(item.pszFile).c_str());
			}
		}

		// ないファイルと、別の形式のファイル-------------------------------------------------------
		const HsImportPlugin*	pText	= FindFormat("MF_TXT");
		if (!pText)
		{
			return;
		}
		Progress			progress;
		const HsImportHost	host	= { &progress, HostProgress, nullptr, nullptr };
		HsImportImage		image	= {};
		CHsDataMF			data;
		const std::string	strNone	= ToUtf8(dirData / u8"ない.csv");
		HS_CHECK(pText->pfnRead(strNone.c_str(), &host, &image) == HS_IMPORT_PLUGIN_OPEN_ERROR);
		HS_CHECK(HsImportFile(strNone.c_str(), data) == EHsImportResult::OpenError);
		const fs::path		pathOther	= dirData / "other.csv";
		WriteText(pathOther, "a,b,c\r\n1,2,3\r\n");
		HS_CHECK(pText->pfnRead(ToUtf8(pathOther).c_str(), &host, &image) == HS_IMPORT_PLUGIN_UNSUPPORTED);
		HS_CHECK(HsImportFile(ToUtf8(pathOther).c_str(), data) == EHsImportResult::Unsupported);
		HS_CHECK(!image.pData && !image.pOwner);

		// 進捗での中止-----------------------------------------------------------------------------
		Progress			stop;
		stop.nStop = 2;
		const HsImportHost	hostStop	= { &stop, HostProgress, nullptr, nullptr };
		HS_CHECK(pText->pfnRead(ToUtf8(path).c_str(), &hostStop, &image) == HS_IMPORT_PLUGIN_CANCELED);
		HS_CHECK(!image.pData && !image.pOwner);
		stop.nCount = 0;
		HS_CHECK(HsImportFile(ToUtf8(path).c_str(), data, &stop) == EHsImportResult::Canceled);
		HS_CHECK(stop.nCount == 2);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestBadFiles
	// [機能]	中身がごみのファイル、入口のないライブラリ、ないフォルダーの扱いを確かめる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestBadFiles(const fs::path& dir)
	{
		const int			nCount	= HsGetImportFormatCount();
		const fs::path		dirBad	= dir / "bad";
		const fs::path		noEntry	= fs::path(HS_NOENTRY_FILE);
		const std::string	strExt	= noEntry.extension().string();
		fs::create_directories(dirBad);
		WriteText(dirBad / ("a_garbage" + strExt), "garbage");
		fs::copy_file(noEntry, dirBad / ("b_noentry" + strExt));
		WriteText(dirBad / "readme.txt", "not a plugin");		// 拡張子の違うファイルは読まない

		wxArrayString	astrError;
		HS_CHECK(HsLoadImportPlugins(wxString::FromUTF8(ToUtf8(dirBad).c_str()), astrError) == 0);
		HS_CHECK(astrError.size() == 2);
		HS_CHECK(astrError.size() == 2 && astrError[0].StartsWith("a_garbage") && astrError[1].StartsWith("b_noentry"));
		astrError.clear();
		HS_CHECK(HsLoadImportPlugins(wxString::FromUTF8(ToUtf8(dir / "none").c_str()), astrError) == 0);
		HS_CHECK(astrError.empty());
		HS_CHECK(HsGetImportFormatCount() == nCount);
	}

	CHsTmdImage	g_fakeImage;		// 偽のプラグインが返すイメージ
	CHsTmdImage	g_groupImage;		// 偽のプラグインが返すグループのイメージ
	int			g_anFree[4]	= {};	// 偽のプラグインごとの、解放された回数

	// 正しいグループのイメージを返す
	int32_t ReadGroups(const char*, const HsImportHost*, HsImportImage* pImage)
	{
		pImage->pData	= g_groupImage.GetData();
		pImage->nSize	= g_groupImage.GetSize();
		return HS_IMPORT_PLUGIN_OK;
	}

	// 知らない戻値
	int32_t ReadUnknown(const char*, const HsImportHost*, HsImportImage*)
	{
		return 999;
	}

	// 成功なのに、データがない
	int32_t ReadNull(const char*, const HsImportHost*, HsImportImage* pImage)
	{
		pImage->nSize = 100;
		return HS_IMPORT_PLUGIN_OK;
	}

	// 成功なのに、大きさが0
	int32_t ReadEmpty(const char*, const HsImportHost*, HsImportImage* pImage)
	{
		pImage->pData = g_fakeImage.GetData();
		return HS_IMPORT_PLUGIN_OK;
	}

	// 正しいイメージを返す
	int32_t ReadGood(const char*, const HsImportHost*, HsImportImage* pImage)
	{
		pImage->pData	= g_fakeImage.GetData();
		pImage->nSize	= g_fakeImage.GetSize();
		return HS_IMPORT_PLUGIN_OK;
	}

	CHsByteArray	g_abExt;		// 偽のプラグインが返す拡張情報の並び

	// 正しいイメージと、拡張情報を返す
	int32_t ReadExt(const char*, const HsImportHost*, HsImportImage* pImage)
	{
		pImage->pData	= g_fakeImage.GetData();
		pImage->nSize	= g_fakeImage.GetSize();
		pImage->pExt	= g_abExt.GetData();
		pImage->nExt	= g_abExt.GetSize();
		return HS_IMPORT_PLUGIN_OK;
	}

	// 版3以前のプラグインの欄の外に、読んではいけない値を置く
	int32_t ReadOldExt(const char*, const HsImportHost*, HsImportImage* pImage)
	{
		HS_CHECK(!pImage->pExt && pImage->nExt == 0);		// 本体は、呼ぶ前に全体を 0 にする
		pImage->pData	= g_fakeImage.GetData();
		pImage->nSize	= g_fakeImage.GetSize();
		pImage->pExt	= reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(1));
		pImage->nExt	= 100;
		return HS_IMPORT_PLUGIN_OK;
	}

	// 解放の回数を数える
	template <int INDEX>
	void FakeFree(HsImportImage*)
	{
		++g_anFree[INDEX];
	}

	// 偽のプラグインの情報を作る
	HsImportPlugin FakePlugin(const char* pszId, FuncFakeRead pfnRead, void (*pfnFree)(HsImportImage*))
	{
		return { HS_IMPORT_PLUGIN_ABI, 0, pszId, "Fake", "*.fake", "0.0.1", pfnRead, pfnFree };
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestRegister
	// [機能]	登録の拒否と追加、偽のプラグインの結果の扱い、解放の回数、追加の上限を確かめる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	登録表を書き換えるので、最後に実行する
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestRegister(const fs::path& dir)
	{
		// 拒否する内容=============================================================================
		const int				nCount	= HsGetImportFormatCount();
		const HsImportPlugin	good	= FakePlugin("NEW", ReadUnknown, FakeFree<0>);
		const auto				Reject	= [&good, nCount](auto&& change)
		{
			HsImportPlugin	bad	= good;
			change(bad);
			HS_CHECK(!HsImportAddPlugin(&bad));
			HS_CHECK(HsGetImportFormatCount() == nCount);
		};
		HS_CHECK(!HsImportAddPlugin(nullptr));
		Reject([](HsImportPlugin& p) { p.nAbi = HS_IMPORT_PLUGIN_ABI + 1;	});
		Reject([](HsImportPlugin& p) { p.nAbi = 0;							});
		HS_CHECK(HS_IMPORT_PLUGIN_ABI == 4);
		Reject([](HsImportPlugin& p) { p.nText = 2;				});
		Reject([](HsImportPlugin& p) { p.pszId = nullptr;		});
		Reject([](HsImportPlugin& p) { p.pszId = "";			});
		Reject([](HsImportPlugin& p) { p.pszName = nullptr;		});
		Reject([](HsImportPlugin& p) { p.pszWild = nullptr;		});
		Reject([](HsImportPlugin& p) { p.pszVersion = nullptr;	});
		Reject([](HsImportPlugin& p) { p.pfnRead = nullptr;		});
		Reject([](HsImportPlugin& p) { p.pfnFree = nullptr;		});

		// 新しい識別名は、種別と識別名の順の位置に入る=============================================
		static const HsImportPlugin	added	= good;
		HS_CHECK(HsImportAddPlugin(&added));
		HS_CHECK(HsGetImportFormatCount() == nCount + 1);
		int	nPos	= 0;		// バイナリで、識別名が "NEW" より前の形式の数
		for (const Reader& reader : HsTestReaderList())
		{
			nPos += reader.nText == 0 && std::strcmp(reader.pszId, "NEW") < 0 ? 1 : 0;
		}
		HS_CHECK(nPos >= 2 && HsGetImportFormat(nPos) == &added);		// MSEED、NETCDF などの後
		HS_CHECK(HsImportAddPlugin(&added) && HsGetImportFormatCount() == nCount + 1 && HsGetImportFormat(nPos) == &added);

		// 判定の順で MF_TXT より前の形式を、偽のプラグインにする(置換えと追加)========================
		const fs::path	path	= dir / "fake.csv";
		WriteText(path, MakeData(10));
		WriteText(dir / "MF_TXT.cfg", MakeCfg("R32", "1"));
		HS_CHECK(HsReadMF_TXT(ToUtf8(path).c_str(), g_fakeImage, nullptr, nullptr) == EHsImportResult::Ok);
		static const HsImportPlugin	unknown	= FakePlugin("MSEED", ReadUnknown, FakeFree<0>);
		static const HsImportPlugin	null	= FakePlugin("NETCDF", ReadNull, FakeFree<1>);
		static const HsImportPlugin	empty	= FakePlugin("O_EMPTY", ReadEmpty, FakeFree<2>);
		static const HsImportPlugin	image	= FakePlugin("P_GOOD", ReadGood, FakeFree<3>);
		HS_CHECK(HsImportAddPlugin(&unknown) && HsImportAddPlugin(&null));
		HS_CHECK(HsGetImportFormatCount() == nCount + 1);				// 同じ識別名は置換え
		HS_CHECK(HsImportAddPlugin(&empty));
		HS_CHECK(HsGetImportFormatCount() == nCount + 2);
		CHsDataMF					data;
		const HsImportPlugin*	pFormat	= nullptr;
		HS_CHECK(HsImportFile(ToUtf8(path).c_str(), data, nullptr, nullptr, &pFormat) == EHsImportResult::Ok);
		HS_CHECK(pFormat == FindFormat("MF_TXT"));
		HS_CHECK(g_anFree[0] == 0 && g_anFree[1] == 1 && g_anFree[2] == 1);
		// 成功したプラグインの解放は1回-----------------------------------------------------------
		HS_CHECK(HsImportAddPlugin(&image));
		HS_CHECK(HsImportFile(ToUtf8(path).c_str(), data, nullptr, nullptr, &pFormat) == EHsImportResult::Ok);
		HS_CHECK(pFormat == FindFormat("P_GOOD"));
		HS_CHECK(g_anFree[3] == 1);

		// グループのイメージは、版2のプラグインだけ。版1は、壊れたものとして次の形式を試す===========
		{
			HsMseedBytes	file;
			for (const int nRate : { 100, 20 })
			{
				HsMseedSpec	spec;
				spec.strCha		= "C" + std::to_string(nRate);
				spec.nFactor	= nRate;
				spec.nEncoding	= 3;
				HsMseedStream(file, spec, std::vector<double>(static_cast<size_t>(nRate), 1.0));
			}
			const fs::path	seed	= dir / "group.mseed";
			std::ofstream(seed, std::ios::binary)
				.write(reinterpret_cast<const char*>(file.data()), static_cast<std::streamsize>(file.size()));
			HS_CHECK(HsReadMSEED(ToUtf8(seed).c_str(), g_groupImage, nullptr, nullptr) == EHsImportResult::Ok);
			HS_CHECK(g_groupImage.GetHeader().nType == HS_TMD_COMPRESS_GROUPS);
		}
		static HsImportPlugin	groups	= FakePlugin("A_GROUPS", ReadGroups, FakeFree<0>);
		for (const uint32_t nAbi : { 1u, 2u })
		{
			groups.nAbi = nAbi;
			HS_CHECK(HsImportAddPlugin(&groups));
			CHsDataMF	grouped;
			HS_CHECK(HsImportFile(ToUtf8(path).c_str(), grouped, nullptr, nullptr, &pFormat) == EHsImportResult::Ok);
			HS_CHECK((pFormat == &groups) == (nAbi == 2) && grouped.IsGrouped() == (nAbi == 2));
		}
		// 疎なグループ(版2のデータ部)は、版3のプラグインだけ======================================
		{
			CHsArray<HsTmdImageGroup>	aGroup;
			aGroup.SetSize(1);
			HsTmdImageGroup&	group	= aGroup[0];
			group.dSmpRate		= 100.0;
			group.nRows			= 10'000;
			group.dwColumns		= 1;
			group.dwStepSize	= 2;
			group.abHeld.SetSize(3);
			group.abHeld[0]		= 1;		// 先頭の塊だけを持つ
			group.abBlank.SetSize(2);
			CHsByteArray	abWidth;
			CHsDWordArray	adwChannel;
			abWidth.Add(2);
			adwChannel.Add(0);
			HSS_TMD_HEADER	header	= g_fakeImage.GetHeader();
			header.fSmpRate		= 100.0f;
			header.cSmpRateType	= HS_TMD_TIME_SEC;
			HSS_TMD_DATAINFO	info	= g_fakeImage.GetChannel(0);
			info.cDataType	= HS_TMD_TYPE_U16;
			HS_CHECK(g_groupImage.Create(header, 1) && g_groupImage.SetChannel(0, info));
			HS_CHECK(g_groupImage.AddGroups(aGroup, abWidth, adwChannel) != nullptr);
			header				= g_groupImage.GetHeader();
			header.nType		= HS_TMD_COMPRESS_GROUPS;
			header.dwStepSize	= 2;
			header.dwStepNum	= 10'000;
			g_groupImage.SetHeader(header);
		}
		for (const uint32_t nAbi : { 2u, 3u })
		{
			groups.nAbi = nAbi;
			HS_CHECK(HsImportAddPlugin(&groups));
			CHsDataMF	sparse;
			HS_CHECK(HsImportFile(ToUtf8(path).c_str(), sparse, nullptr, nullptr, &pFormat) == EHsImportResult::Ok);
			HS_CHECK((pFormat == &groups) == (nAbi == 3) && sparse.IsSparse() == (nAbi == 3));
		}
		// 版1のプラグインの普通のイメージは使える
		static HsImportPlugin	old	= FakePlugin("A_GROUPS", ReadGood, FakeFree<0>);
		old.nAbi = 1;
		HS_CHECK(HsImportAddPlugin(&old));
		HS_CHECK(HsImportFile(ToUtf8(path).c_str(), data, nullptr, nullptr, &pFormat) == EHsImportResult::Ok && pFormat == &old);

		// 拡張情報は、版4のプラグインだけから読む==================================================
		{
			CHsExtInfo	ext;
			HS_CHECK(ext.SetText("site", "A") && ext.Encode(g_abExt));
			static HsImportPlugin	withExt	= FakePlugin("A_GROUPS", ReadExt, FakeFree<0>);
			HS_CHECK(HsImportAddPlugin(&withExt));
			CHsDataMF	read;
			HS_CHECK(HsImportFile(ToUtf8(path).c_str(), read, nullptr, nullptr, &pFormat) == EHsImportResult::Ok);
			CHsString	str;
			HS_CHECK(pFormat == &withExt && read.GetChannel(0).GetExt().GetText("site", str) && str == "A");
			static HsImportPlugin	oldExt	= FakePlugin("A_GROUPS", ReadOldExt, FakeFree<0>);
			for (const uint32_t nAbi : { 1u, 2u, 3u })
			{
				oldExt.nAbi = nAbi;
				HS_CHECK(HsImportAddPlugin(&oldExt));
				CHsDataMF	plain;
				HS_CHECK(HsImportFile(ToUtf8(path).c_str(), plain, nullptr, nullptr, &pFormat) == EHsImportResult::Ok);
				HS_CHECK(pFormat == &oldExt && plain.GetChannel(0).GetExt().IsEmpty());
			}
		}

		// 数の上限は100。置換えは上限でもできる====================================================
		static std::vector<std::string>		astrId;
		static std::vector<HsImportPlugin>	aPlugin;
		astrId.reserve(100);
		aPlugin.reserve(100);
		for (int i = 0; i < 100; ++i)
		{
			const bool	bRoom	= HsGetImportFormatCount() < 100;
			astrId.push_back("MANY" + std::to_string(i));
			aPlugin.push_back(FakePlugin(astrId.back().c_str(), ReadUnknown, FakeFree<0>));
			HS_CHECK(HsImportAddPlugin(&aPlugin.back()) == bRoom);
		}
		HS_CHECK(HsGetImportFormatCount() == 100);
		HS_CHECK(HsImportAddPlugin(&added));
		HS_CHECK(HsGetImportFormatCount() == 100);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	main
// [機能]	取込みのプラグインの試験を実行する
// [引数]	なし
// [戻値]	0:全部成功、1:失敗がある
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int main()
{
	const wxInitializer	wx;
	HS_CHECK(wx.IsOk());
	const fs::path	dir	= fs::temp_directory_path() / HsTestTempName(u8"hs_plugin_test_");
	std::error_code	ec;
	fs::remove_all(dir, ec);
	fs::create_directories(dir);
	TestLoad();
	TestRead(dir);
	TestBadFiles(dir);
	TestRegister(dir);
	fs::remove_all(dir, ec);
	std::printf("%d checks, %d failed\n", g_nHsTestCount, g_nHsTestFail);
	return g_nHsTestFail == 0 ? 0 : 1;
}
