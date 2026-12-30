//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	test_netcdf.cpp
//	目的		:	NetCDF の取込みを、試験の中で C API で作ったファイルで確かめる。引数に数を指定すると、
//					壊したファイルの試験の書換えの回数になる
//	作成		:	2026/12/28	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "import/HsImportCommon.h"
#include "lib/HsMeas/HsDataMF.h"
#include "lib/HsMeas/HsDateTime.h"
#include "HsTest.h"
#include "HsTestNetcdf.h"

namespace
{
	namespace fs = std::filesystem;

	fs::path	g_dir;			// 作業用のフォルダー
	std::string	g_strCfg;		// cfg を置くフォルダー(データとは別)

	constexpr double	NONE	= -12345.0;		// Value の、欠測の印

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

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Path
	// [機能]	作業用のフォルダーの中のパスを返す
	// [引数]	pszName	: ファイル名
	// [戻値]	パス(UTF-8)
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string Path(const char* pszName)
	{
		return ToUtf8(g_dir / pszName);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SetCfg
	// [機能]	cfg のフォルダーの NETCDF.cfg を書く
	// [引数]	str	: 内容。空ならファイルを消す
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void SetCfg(const std::string& str)
	{
		const fs::path	path	= g_dir / "cfg" / "NETCDF.cfg";
		if (str.empty())
		{
			fs::remove(path);
		}
		else
		{
			std::ofstream(path, std::ios::binary | std::ios::trunc) << str;
		}
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	読み込んだ結果
	//-----------------------------------------------------------------------------------------------------------------
	struct Loaded
	{
		EHsImportResult			eResult	= EHsImportResult::Ok;
		HSS_TMD_HEADER			header	= {};
		std::vector<uint8_t>	abImage;
		CHsDataMF				mf;

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	Loaded::Find
		// [機能]	データ名の一致するチャンネルを探す
		// [引数]	pszName	: データ名(UTF-8)
		// [戻値]	チャンネルの番号。なければ -1
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		int Find(const char* pszName) const
		{
			for (int i = 0; i < mf.GetChannels(); ++i)
			{
				HSS_TMD_DATAINFO	info	= {};
				std::memcpy(&info, abImage.data() + sizeof(HSS_TMD_HEADER) + i * sizeof(info), sizeof(info));
				if (std::strcmp(CHsTmdImage::GetField(info.szDataName, sizeof(info.szDataName)), pszName) == 0)
				{
					return i;
				}
			}
			return -1;
		}
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	Loaded::Value
		// [機能]	工学値を返す
		// [引数]	pszName	: データ名
		//			nStep	: ステップ
		// [戻値]	工学値。欠測は NONE
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		double Value(const char* pszName, int64_t nStep) const
		{
			const int	nCh		= Find(pszName);
			double		d		= 0.0;
			return nCh >= 0 && mf.GetData(nCh, nStep, d, false) ? d : NONE;
		}
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	Loaded::Type
		// [機能]	記録の型を返す
		// [引数]	pszName	: データ名
		// [戻値]	TMD の型。なければ -1
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		int Type(const char* pszName) const
		{
			const int	nCh	= Find(pszName);
			return nCh >= 0 ? mf.GetChannel(nCh).GetDataType() : -1;
		}
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	Loaded::Comment
		// [機能]	ヘッダーのコメントを返す
		// [引数]	i	: 行(0～3)
		// [戻値]	コメント(UTF-8)
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		std::string Comment(int i) const
		{
			return CHsTmdImage::GetField(header.szzComment[i], sizeof(header.szzComment[i])).GetData();
		}
	};

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	指定の回で中止する進捗の通知先
	//-----------------------------------------------------------------------------------------------------------------
	struct Progress : IHsProgress
	{
		int		nCount	= 0;
		int		nStop	= 0;		// 0 は中止しない

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	Progress::OnProgress
		// [機能]	進捗を数える
		// [引数]	なし
		// [戻値]	nStop 回目は false(中止)
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		bool OnProgress(int64_t, int64_t) override
		{
			return ++nCount != nStop;
		}
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Load
	// [機能]	読み込んで、成功ならアプリの読み方でも開く
	// [引数]	strPath	: パス
	//			nThreads	: スレッド数
	//			pProgress	: 進捗の通知先
	//			pszTimeZone	: 開始日時を直す時間帯
	// [戻値]	読み込んだ結果
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	Loaded Load(const std::string& strPath, int nThreads = 0, IHsProgress* pProgress = nullptr,
		const char* pszTimeZone = nullptr)
	{
		Loaded		data;
		CHsTmdImage	image;
		data.eResult = HsReadNETCDFThreads(strPath.c_str(), image, pProgress, g_strCfg.c_str(), nThreads, pszTimeZone);
		if (data.eResult == EHsImportResult::Ok)
		{
			data.header		= image.GetHeader();
			data.abImage.assign(image.GetData(), image.GetData() + image.GetSize());
			HS_CHECK(data.mf.LoadImage(image.GetData(), image.GetSize(), strPath.c_str()) == EHsLoadResult::Ok);
		}
		return data;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MakeBasic
	// [機能]	時間(2時間ごと)と、欠測のある変数のファイルを作る
	// [引数]	strPath	: パス
	//			nMode	: 形式
	// [戻値]	なし
	// [備考]	temp は欠測の値が有効な値の途中にあるので展開される。packed は int16 のまま
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void MakeBasic(const std::string& strPath, int nMode)
	{
		CHsTestNc	nc(strPath, nMode);
		const int	nTime	= nc.Dim("time", 4);
		const int	nSta	= nc.Dim("station", 2);
		const int	nLen	= nc.Dim("len", 4);
		const int	t		= nc.Var("time", NC_DOUBLE, { nTime });
		nc.Text(t, "units", "hours since 2024-02-28 22:00:00 +09:00");
		const int	nName	= nc.Var("station_name", NC_CHAR, { nSta, nLen });
		const int	nTemp	= nc.Var("temp", NC_SHORT, { nTime, nSta });
		nc.Att<short>(nTemp, "_FillValue", NC_SHORT, { 5 });
		nc.Text(nTemp, "units", "degC");
		const int	nPack	= nc.Var("packed", NC_SHORT, { nTime });
		nc.Att<double>(nPack, "scale_factor", NC_DOUBLE, { 0.5 });
		nc.Att<double>(nPack, "add_offset", NC_DOUBLE, { 10.0 });
		nc.Att<short>(nPack, "_FillValue", NC_SHORT, { -100 });
		const int	nReal	= nc.Var("real", NC_FLOAT, { nSta, nTime });
		nc.Att<float>(nReal, "valid_min", NC_FLOAT, { 0.0f });
		nc.EndDef();
		nc.Put(t, { 4 }, { 0, 2, 4, 6 });
		const size_t	anStart[2]	= { 0, 0 };
		const size_t	anCount[2]	= { 2, 4 };
		nc.Ok(nc_put_vara_text(nc.GetId(), nName, anStart, anCount, "AAK\0BBB\0"));
		nc.Put(nTemp, { 4, 2 }, { 1, 2, 3, 4, 5, 6, 7, 8 });
		nc.Put(nPack, { 4 }, { 0, 1, -100, 3 });
		nc.Put(nReal, { 2, 4 }, { 1, -1, std::nan(""), 4, 5, 6, 7, 8 });
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestFormats
	// [機能]	4つの形式で、値、欠測、時間軸、名前、日本語のパスを確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestFormats()
	{
		for (const int nMode : HS_NC_FORMATS)
		{
			MakeBasic(Path("basic.nc"), nMode);
			const Loaded	data	= Load(Path("basic.nc"));
			HS_CHECK(data.eResult == EHsImportResult::Ok);
			if (data.eResult != EHsImportResult::Ok)
			{
				continue;
			}
			HS_CHECK(data.mf.GetChannels() == 5 && data.mf.GetAbsSteps() == 4);
			HS_CHECK(data.header.cSmpRateType == HS_TMD_TIME_HOUR && data.header.fSmpRate == 0.5f);
			HS_CHECK(std::string(data.header.szTime) == "2024/02/28-22:00:00");
			HS_CHECK(data.Comment(0) == "開始 2024/02/28-22:00:00 (+09:00)");
			HS_CHECK(data.Value("temp[AAK]", 0) == 1 && data.Value("temp[AAK]", 2) == NONE && data.Value("temp[AAK]", 3) == 7);
			HS_CHECK(data.Value("temp[BBB]", 1) == 4 && data.Value("temp[BBB]", 3) == 8);
			HS_CHECK(data.Type("temp[AAK]") == HS_TMD_TYPE_R32 && data.Type("temp[BBB]") == HS_TMD_TYPE_S16);
			HS_CHECK(data.Value("packed", 0) == 10 && data.Value("packed", 1) == 10.5 && data.Value("packed", 2) == NONE);
			HS_CHECK(data.Type("packed") == HS_TMD_TYPE_S16);
			HS_CHECK(data.Value("real[AAK]", 0) == 1 && data.Value("real[AAK]", 1) == NONE && data.Value("real[AAK]", 2) == NONE);
			HS_CHECK(data.Value("real[BBB]", 3) == 8);
		}
		// 日本語のパス(classic と NetCDF-4)--------------------------------------------------------
		for (const int nMode : { 0, NC_NETCDF4 })
		{
			MakeBasic(Path("basic.nc"), nMode);
			for (const char8_t* psz : { u8"測定データ 表.nc", u8"記号 € 😀.nc" })
			{
				const fs::path	path	= g_dir / u8"日本語のフォルダー" / psz;
				fs::create_directories(path.parent_path());
				fs::copy_file(g_dir / "basic.nc", path, fs::copy_options::overwrite_existing);
				HS_CHECK(Load(ToUtf8(path)).eResult == EHsImportResult::Ok);
			}
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestTypes
	// [機能]	全部の型を、そのまま読めることと、8bit の既定の fill を欠測にしないことを確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestTypes()
	{
		struct Type
		{
			const char*	pszName;
			nc_type		nType;
			int			nOut;
			double		dValue;
		};
		const Type	TYPES[]	=
		{
			{ "i1", NC_BYTE, HS_TMD_TYPE_S8, -127 }, { "u1", NC_UBYTE, HS_TMD_TYPE_U8, 255 },
			{ "i2", NC_SHORT, HS_TMD_TYPE_S16, -30000 }, { "u2", NC_USHORT, HS_TMD_TYPE_U16, 60000 },
			{ "i4", NC_INT, HS_TMD_TYPE_S32, -2000000000 }, { "u4", NC_UINT, HS_TMD_TYPE_U32, 4000000000.0 },
			{ "i8", NC_INT64, HS_TMD_TYPE_R64, -1099511627776.0 }, { "u8", NC_UINT64, HS_TMD_TYPE_R64, 1099511627776.0 },
			{ "f4", NC_FLOAT, HS_TMD_TYPE_R32, 1.5 }, { "f8", NC_DOUBLE, HS_TMD_TYPE_R64, 1.0e-30 },
		};
		{
			CHsTestNc			nc(Path("types.nc"), NC_NETCDF4);
			const int			nTime	= nc.Dim("time", NC_UNLIMITED);
			std::vector<int>	anVar;
			for (const Type& type : TYPES)
			{
				anVar.push_back(nc.Var(type.pszName, type.nType, { nTime }));
				nc.Ok(nc_def_var_deflate(nc.GetId(), anVar.back(), 1, 1, 1));
			}
			for (size_t i = 0; i < anVar.size(); ++i)
			{
				nc.Put(anVar[i], { 2 }, { TYPES[i].dValue, 1 });
			}
		}
		const Loaded	data	= Load(Path("types.nc"));
		HS_CHECK(data.eResult == EHsImportResult::Ok && data.mf.GetChannels() == 10);
		for (const Type& type : TYPES)
		{
			HS_CHECK(data.Type(type.pszName) == type.nOut);
			HS_CHECK(data.Value(type.pszName, 0) == (type.nOut == HS_TMD_TYPE_R32 ? static_cast<float>(type.dValue) : type.dValue));
			HS_CHECK(data.Value(type.pszName, 1) == 1);
		}
		HS_CHECK(std::string(data.header.szTime).empty() && data.header.fSmpRate == 1.0f);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestMissing
	// [機能]	missing_value に多くの値があっても、全部を欠測にすることを確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	ファイルの型のままのチャンネル、途中の値が欠測で展開するチャンネル、実数のチャンネルを見る
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestMissing()
	{
		for (const int n : { 1, 30, 31, 32, 33, 63, 64, 65, 1000 })
		{
			for (const bool bFill : { false, true })
			{
				std::vector<short>	anCode;
				std::vector<float>	afCode;
				for (int i = n; i >= 1; --i)		// 並びが逆でも、重複があっても同じ
				{
					anCode.push_back(static_cast<short>(i));
					afCode.push_back(static_cast<float>(i));
				}
				anCode.push_back(static_cast<short>(n));
				afCode.insert(afCode.begin() + afCode.size() / 2, NAN);
				const std::vector<double>	adValue	= { 1, 1.0 * n, std::floor((n + 1) / 2.0), n + 1.0, 2000, -5 };
				{
					CHsTestNc	nc(Path("missing.nc"), 0);
					const int	nTime	= nc.Dim("time", adValue.size());
					const int	anVar[]	= { nc.Var("low", NC_SHORT, { nTime }), nc.Var("mid", NC_SHORT, { nTime }),
						nc.Var("real", NC_FLOAT, { nTime }) };
					for (const int nVar : { anVar[0], anVar[1] })
					{
						nc.Att<short>(nVar, "missing_value", NC_SHORT, anCode);
						if (bFill)
						{
							nc.Att<short>(nVar, "_FillValue", NC_SHORT, { -9 });
						}
					}
					nc.Att<float>(anVar[2], "missing_value", NC_FLOAT, afCode);
					std::vector<double>	adLow	= adValue;
					adLow.back() = n + 2.0;			// 有効な値は、全部が欠測の値より上
					nc.Put(anVar[0], { adLow.size() }, adLow);
					nc.Put(anVar[1], { adValue.size() }, adValue);
					nc.Put(anVar[2], { adValue.size() }, adValue);
				}
				const Loaded	data	= Load(Path("missing.nc"));
				HS_CHECK(data.eResult == EHsImportResult::Ok && data.mf.GetChannels() == 3);
				HS_CHECK(data.Type("low") == HS_TMD_TYPE_S16);
				for (const char* pszName : { "low", "mid", "real" })
				{
					for (int i = 0; i < 3; ++i)
					{
						HS_CHECK(data.Value(pszName, i) == NONE);
					}
					HS_CHECK(data.Value(pszName, 3) == n + 1.0 && data.Value(pszName, 4) == 2000.0);
					HS_CHECK(data.Value(pszName, 5) == (pszName[0] == 'l' ? n + 2.0 : -5.0));
				}
			}
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TimeFile
	// [機能]	指定の時刻と単位のファイルを作って読む
	// [引数]	pszUnits	: 時間の単位。nullptr は属性なし
	//			adTime		: 時刻
	//			pszCalendar	: 暦。nullptr は属性なし
	//			pszTimeZone	: 開始日時を直す時間帯
	// [戻値]	読み込んだ結果。変数 v の値はステップの番号
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	Loaded TimeFile(const char* pszUnits, const std::vector<double>& adTime, const char* pszCalendar = nullptr,
		const char* pszTimeZone = nullptr)
	{
		{
			CHsTestNc	nc(Path("time.nc"), NC_NETCDF4);
			const int	nTime	= nc.Dim("time", adTime.size());
			const int	t		= nc.Var("time", NC_DOUBLE, { nTime });
			if (pszUnits)
			{
				nc.Text(t, "units", pszUnits);
			}
			if (pszCalendar)
			{
				nc.Text(t, "calendar", pszCalendar);
			}
			const int	v		= nc.Var("v", NC_INT, { nTime });
			nc.Put(t, { adTime.size() }, adTime);
			std::vector<double>	ad;
			for (size_t i = 0; i < adTime.size(); ++i)
			{
				ad.push_back(static_cast<double>(i));
			}
			nc.Put(v, { ad.size() }, ad);
		}
		return Load(Path("time.nc"), 0, nullptr, pszTimeZone);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestTime
	// [機能]	時間軸の分類、単位、暦を確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestTime()
	{
		// 抜け。欠測になる
		const Loaded	gap	= TimeFile("seconds since 2000-01-01", { 0, 10, 20, 50, 60 });
		HS_CHECK(gap.mf.GetAbsSteps() == 7 && gap.mf.GetChannels() == 1);
		HS_CHECK(gap.header.cSmpRateType == HS_TMD_TIME_MIN && gap.header.fSmpRate == 6.0f);
		HS_CHECK(gap.Value("v", 2) == 2 && gap.Value("v", 3) == NONE && gap.Value("v", 4) == NONE && gap.Value("v", 5) == 3);
		// 不等間隔と逆順。経過時間のチャンネル
		const Loaded	irregular	= TimeFile("minutes since 2000-01-01 00:00", { 0, 1, 2.5, 10 });
		HS_CHECK(irregular.mf.GetChannels() == 2 && irregular.mf.GetAbsSteps() == 4);
		HS_CHECK(irregular.Value("経過時間", 2) == 150 && irregular.Value("経過時間", 3) == 600);
		const Loaded	reverse	= TimeFile("s", { 3, 2, 1 });
		HS_CHECK(reverse.Value("経過時間", 2) == -2 && reverse.header.fSmpRate == 1.0f);
		const Loaded	duplicate	= TimeFile("s", { 1, 1, 1 });
		HS_CHECK(duplicate.mf.GetChannels() == 2 && duplicate.header.fSmpRate == 1.0f);
		const Loaded	single	= TimeFile("days since 2000-01-01", { 1.5 });
		HS_CHECK(single.mf.GetAbsSteps() == 1 && std::string(single.header.szTime) == "2000/01/02-12:00:00");
		// 暦
		const Loaded	noleap	= TimeFile("days since 2000-02-28", { 1, 2 }, "noleap");
		HS_CHECK(std::string(noleap.header.szTime) == "2000/03/01-00:00:00" && noleap.Comment(0).find("noleap") != std::string::npos);
		const Loaded	day360	= TimeFile("days since 2000-02-28", { 2, 3 }, "360_day");
		HS_CHECK(std::string(day360.header.szTime) == "2000/02/30-00:00:00");
		const Loaded	standard	= TimeFile("days since 1582-10-04", { 1, 2 });
		HS_CHECK(std::string(standard.header.szTime) == "1582/10/15-00:00:00");
		const Loaded	proleptic	= TimeFile("days since 1582-10-04", { 1, 2 }, "proleptic_gregorian");
		HS_CHECK(std::string(proleptic.header.szTime) == "1582/10/05-00:00:00");
		// 単位
		const Loaded	milli	= TimeFile("milliseconds since 1970-01-01T00:00:00Z", { 1500, 1501 });
		HS_CHECK(std::string(milli.header.szTime) == "1970/01/01-00:00:01" && milli.header.fSmpRate == 1000.0f);
		const Loaded	unknown	= TimeFile("months since 2000-01-01", { 0, 1 });
		HS_CHECK(unknown.header.fSmpRate == 1.0f && unknown.mf.GetAbsSteps() == 2);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestZone
	// [機能]	開始日時を設定の時間帯に直すことと、直さない条件を確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	差の期待値は手で計算した値。local だけは HsZoneOffsetSec で求める
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestZone()
	{
		const auto	Start	= [](const Loaded& data) { return std::string(data.header.szTime); };
		const auto	Read	= [](const char* pszUnits, const char* pszZone, const char* pszCalendar = nullptr)
		{
			return TimeFile(pszUnits, { 0, 1 }, pszCalendar, pszZone);
		};
		// 表記あり。コメントはファイルの日時のまま
		const Loaded	utc	= Read("hours since 2024-02-28 22:00:00 +00:00", "+09:00");
		HS_CHECK(Start(utc) == "2024/02/29-07:00:00");
		HS_CHECK(utc.Comment(0) == "開始 2024/02/28-22:00:00 (+00:00) 時刻は+09:00");
		// 表記なしは UTC。日付だけの基準も直す
		const Loaded	none	= Read("days since 2024-01-01", "+09:00");
		HS_CHECK(Start(none) == "2024/01/01-09:00:00");
		HS_CHECK(none.Comment(0) == "開始 2024/01/01-00:00:00 (UTC とみなす) 時刻は+09:00");
		// 表記の形。どれも 2024/01/02 12:00 の UTC との差
		struct Case
		{
			const char*	pszZone;
			const char*	pszUtc;		// UTC にした開始日時
		};
		static constexpr Case	CASES[]	=
		{
			{ "Z", "2024/01/02-12:00:00" }, { "UTC", "2024/01/02-12:00:00" }, { "GMT", "2024/01/02-12:00:00" },
			{ "+09:00", "2024/01/02-03:00:00" }, { "-3:30", "2024/01/02-15:30:00" }, { "+0900", "2024/01/02-03:00:00" },
			{ "+9", "2024/01/02-03:00:00" }, { "9:00", "2024/01/02-03:00:00" }, { "UTC+9", "2024/01/02-03:00:00" },
			{ "GMT +09:00", "2024/01/02-03:00:00" }, { "UTC -0330", "2024/01/02-15:30:00" },
		};
		for (const Case& item : CASES)
		{
			const std::string	strUnits	= std::string("days since 2024-01-02 12:00:00 ") + item.pszZone;
			HS_CHECK(Start(Read(strUnits.c_str(), "UTC")) == item.pszUtc);
		}
		// 読めない表記は、時間帯の指定がないときと同じ
		for (const char* psz : { "JST", "+09:00 JST", "9", "+123", "+19:00", "+09:60", "0900" })
		{
			const std::string	strUnits	= std::string("days since 2024-01-02 12:00:00 ") + psz;
			const Loaded		plain		= Read(strUnits.c_str(), nullptr);
			HS_CHECK(plain.eResult == EHsImportResult::Ok && Read(strUnits.c_str(), "+09:00").abImage == plain.abImage);
		}
		// 時間帯の指定なしと、読めない指定
		const Loaded	plain	= Read("days since 2024-01-01", nullptr);
		HS_CHECK(Start(plain) == "2024/01/01-00:00:00" && plain.Comment(0) == "開始 2024/01/01-00:00:00");
		HS_CHECK(Read("days since 2024-01-01", "JST").abImage == plain.abImage);
		HS_CHECK(Read("days since 2024-01-01", "").abImage == plain.abImage);
		// 同じ時間帯は何も付けない
		const Loaded	same	= Read("days since 2024-01-01 00:00 +09:00", "+09:00");
		HS_CHECK(Start(same) == "2024/01/01-00:00:00" && same.Comment(0) == "開始 2024/01/01-00:00:00 (+09:00)");
		// 負の差で日付が戻る。秒未満は変えない
		const Loaded	back	= Read("seconds since 2024-03-01 00:00:00.25 +09:00", "-03:30");
		HS_CHECK(Start(back) == "2024/02/29-11:30:00");
		HS_CHECK(back.Comment(0) == "開始 2024/03/01-00:00:00.250000 (+09:00) 時刻は-03:30");
		// 年またぎ
		HS_CHECK(Start(Read("hours since 2023-12-31 20:00:00", "+09:00")) == "2024/01/01-05:00:00");
		HS_CHECK(Start(Read("hours since 2024-01-01 03:00:00Z", "-05:00")) == "2023/12/31-22:00:00");
		// 経過時間は変えない
		const Loaded	irregular	= TimeFile("minutes since 2000-01-01", { 0, 1, 2.5, 10 }, nullptr, "+09:00");
		HS_CHECK(irregular.Value("経過時間", 2) == 150 && Start(irregular) == "2000/01/01-09:00:00");
		// 暦
		for (const char* psz : { "standard", "gregorian", "Proleptic_Gregorian" })
		{
			HS_CHECK(Start(Read("days since 2024-01-01", "+09:00", psz)) == "2024/01/01-09:00:00");
		}
		for (const char* psz : { "noleap", "365_day", "all_leap", "360_day", "julian", "tai" })
		{
			const Loaded	other	= Read("days since 2024-01-01", nullptr, psz);
			HS_CHECK(other.eResult == EHsImportResult::Ok
				&& Read("days since 2024-01-01", "+09:00", psz).abImage == other.abImage);
		}
		// 直すと年が 0～9999 を外れる
		HS_CHECK(Start(Read("hours since 9999-12-31 23:00:00", "+09:00")) == "9999/12/31-23:00:00");
		HS_CHECK(Read("hours since 9999-12-31 23:00:00", "+09:00").Comment(0) == "開始 9999/12/31-23:00:00");
		HS_CHECK(Start(Read("hours since 0000-01-01 00:00:00", "-09:00", "proleptic_gregorian"))
			== "0000/01/01-00:00:00");
		// local。差は開始の日時のもの(1704067200 は 2024/01/01 00:00 UTC)
		HsTimeZone	zone;
		HS_CHECK(HsParseTimeZone("local", zone));
		const int	nOffset	= HsZoneOffsetSec(zone, 1704067200);
		const Loaded	local	= Read("seconds since 2024-01-01 00:00:00.5", "local");
		if (nOffset == 0)
		{
			HS_CHECK(Start(local) == "2024/01/01-00:00:00");
		}
		else
		{
			char	sz[16];
			std::snprintf(sz, sizeof(sz), "%c%02d:%02d", nOffset < 0 ? '-' : '+', std::abs(nOffset) / 3600,
				std::abs(nOffset) / 60 % 60);
			HS_CHECK(local.Comment(0) == std::string("開始 2024/01/01-00:00:00.500000 (UTC とみなす) 時刻は") + sz + " (local)");
		}
		// cfg の DataTimeZone は、表記がないときだけ使う
		SetCfg("[SETTING]\nDataTimeZone=+09:00\n");
		const Loaded	cfgSame	= Read("days since 2024-01-01", "+09:00");
		HS_CHECK(Start(cfgSame) == "2024/01/01-00:00:00" && cfgSame.Comment(0) == "開始 2024/01/01-00:00:00");
		const Loaded	cfgUtc	= Read("days since 2024-01-01", "UTC");
		HS_CHECK(Start(cfgUtc) == "2023/12/31-15:00:00");
		HS_CHECK(cfgUtc.Comment(0) == "開始 2024/01/01-00:00:00 (+09:00 とみなす) 時刻は+00:00");
		HS_CHECK(Start(Read("days since 2024-01-01 00:00Z", "+09:00")) == "2024/01/01-09:00:00");
		HS_CHECK(Start(Read("days since 2024-01-01 JST", "UTC")) == "2024/01/01-00:00:00");
		for (const char* psz : { "UTC", "local", "JST", "" })
		{
			SetCfg(std::string("[SETTING]\nDataTimeZone=") + psz + "\n");
			HS_CHECK(Start(Read("days since 2024-01-01", "+09:00")) == "2024/01/01-09:00:00");
		}
		SetCfg("");
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestGridAndCfg
	// [機能]	グループ、格子、cfg を確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestGridAndCfg()
	{
		{
			CHsTestNc	nc(Path("grid.nc"), NC_NETCDF4);
			const int	nTime	= nc.Dim("time", 2);
			const int	nLat	= nc.Dim("lat", 2);
			const int	nLon	= nc.Dim("lon", 3);
			const int	nLatV	= nc.Var("lat", NC_FLOAT, { nLat });
			const int	nLonV	= nc.Var("lon", NC_DOUBLE, { nLon });
			const int	t2m		= nc.Var("t2m", NC_FLOAT, { nLat, nTime, nLon });
			int			nGroup	= -1;
			nc.Ok(nc_def_grp(nc.GetId(), "g", &nGroup));
			const int	q		= nc.Var("q", NC_INT, { nTime }, nGroup);
			nc.Put(nLatV, { 2 }, { 35.5, 36 });
			nc.Put(nLonV, { 3 }, { 139.5, 140, 140.5 });
			nc.Put(t2m, { 2, 2, 3 }, { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 });
			nc.Put(q, { 2 }, { 7, 8 }, nGroup);
		}
		const Loaded	all	= Load(Path("grid.nc"));
		HS_CHECK(all.mf.GetChannels() == 7);
		HS_CHECK(all.Value("t2m[35.5,139.5]", 1) == 3 && all.Value("t2m[36,140.5]", 1) == 11 && all.Value("g/q", 1) == 8);
		SetCfg("[SETTING]\nInclude=t2m\nRange=t2m,lat=1,lon=1:2\n");
		const Loaded	range	= Load(Path("grid.nc"));
		HS_CHECK(range.mf.GetChannels() == 2 && range.Value("t2m[36,140]", 0) == 7 && range.Value("t2m[36,140.5]", 1) == 11);
		SetCfg("[SETTING]\nMaxChannels=4\n");
		const Loaded	skip	= Load(Path("grid.nc"));
		HS_CHECK(skip.mf.GetChannels() == 1 && skip.Comment(1).empty() == false);
		SetCfg("[SETTING]\nMaxChannels=4\nExclude=g/*\n");
		const Loaded	part	= Load(Path("grid.nc"));
		HS_CHECK(part.mf.GetChannels() == 4 && part.Value("t2m[36,139.5]", 1) == 9);
		SetCfg("[SETTING]\nInclude=none\n");
		HS_CHECK(Load(Path("grid.nc")).eResult == EHsImportResult::Unsupported);
		SetCfg("");
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestErrors
	// [機能]	NetCDF でないもの、時間のないもの、途中で切れたもの、スレッド数、中止を確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestErrors()
	{
		std::ofstream(g_dir / "text.nc", std::ios::binary) << "CDF is not here, this is a text file.";
		HS_CHECK(Load(Path("text.nc")).eResult == EHsImportResult::Unsupported);
		HS_CHECK(Load(Path("none.nc")).eResult == EHsImportResult::OpenError);
		{
			CHsTestNc	nc(Path("notime.nc"), NC_NETCDF4);
			const int	x	= nc.Dim("x", 2);
			nc.Put(nc.Var("v", NC_INT, { x }), { 2 }, { 1, 2 });
		}
		HS_CHECK(Load(Path("notime.nc")).eResult == EHsImportResult::Unsupported);
		for (const int nMode : HS_NC_FORMATS)
		{
			MakeBasic(Path("cut.nc"), nMode);
			fs::resize_file(g_dir / "cut.nc", fs::file_size(g_dir / "cut.nc") - 24);
			const EHsImportResult	eResult	= Load(Path("cut.nc")).eResult;
			HS_CHECK(eResult == EHsImportResult::Corrupt);
		}
		// スレッド数と中止
		{
			CHsTestNc	nc(Path("many.nc"), NC_NETCDF4);
			const int	nTime	= nc.Dim("time", 3000);
			const int	x		= nc.Dim("x", 300);
			const int	v		= nc.Var("v", NC_SHORT, { nTime, x });
			const size_t	anChunk[2]	= { 100, 30 };
			nc.Ok(nc_def_var_chunking(nc.GetId(), v, NC_CHUNKED, anChunk));
			std::vector<double>	ad;
			for (int i = 0; i < 3000 * 300; ++i)
			{
				ad.push_back(i % 30000 - 15000);
			}
			nc.Put(v, { 3000, 300 }, ad);
		}
		const Loaded	one	= Load(Path("many.nc"), 1);
		HS_CHECK(one.eResult == EHsImportResult::Ok && one.mf.GetChannels() == 300 && one.Value("v[299]", 2999) == 14999);
		for (const int nThreads : { 2, 8, 0 })
		{
			HS_CHECK(Load(Path("many.nc"), nThreads).abImage == one.abImage);
		}
		Progress	stop;
		stop.nStop = 1;
		HS_CHECK(Load(Path("many.nc"), 0, &stop).eResult == EHsImportResult::Canceled);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestDamage
	// [機能]	1byte の書換えと切り詰めをしたファイルを読んで、異常終了しないことを確かめる
	// [引数]	nRandom	: 形式ごとの書換えの回数
	// [戻値]	なし
	// [備考]	乱数の種は固定。ライブラリの中の範囲外の参照は、ここでは分からないことがある
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestDamage(int nRandom)
	{
		SetCfg("[SETTING]\nMaxSizeMB=16\n");
		for (const int nMode : { 0, NC_NETCDF4 })
		{
			MakeBasic(Path("org.nc"), nMode);
			std::ifstream				in(g_dir / "org.nc", std::ios::binary);
			const std::vector<char>		org((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
			uint32_t	nSeed	= 12345;
			const auto	Random	= [&nSeed](size_t n)
			{
				nSeed = nSeed * 1103515245u + 12345u;
				return static_cast<size_t>(nSeed >> 8) % n;
			};
			int			nOk		= 0;
			int			nNg		= 0;
			const auto	Try		= [&](const std::vector<char>& data)
			{
				std::ofstream(g_dir / "damaged.nc", std::ios::binary | std::ios::trunc)
					.write(data.data(), static_cast<std::streamsize>(data.size()));
				++(Load(Path("damaged.nc")).eResult == EHsImportResult::Ok ? nOk : nNg);
			};
			for (int i = 0; i < nRandom && !org.empty(); ++i)
			{
				std::vector<char>	data	= org;
				const size_t		nPos	= Random(data.size());
				static constexpr int	FILL[]	= { 0, 1, 2, 0x7F, 0x80, 0xFF, ' ', '9' };
				data[nPos] = static_cast<char>(i % 2 == 0 ? FILL[Random(8)] : data[nPos] ^ (1 << Random(8)));
				Try(data);
			}
			const size_t	nStep	= std::max<size_t>(1, org.size() / 100);
			for (size_t nKeep = 0; nKeep < org.size(); nKeep += nStep)
			{
				Try(std::vector<char>(org.begin(), org.begin() + static_cast<std::ptrdiff_t>(nKeep)));
			}
			std::printf("damage %s: ok=%d rejected=%d\n", nMode == 0 ? "classic" : "netcdf4", nOk, nNg);
		}
		SetCfg("");
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	main
// [機能]	NetCDF の取込みの試験を実行する
// [引数]	argc, argv	: 壊したファイルの書換えの回数(省略は 300)
// [戻値]	0:全部成功、1:失敗がある
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int main(int argc, char** argv)
{
	std::setvbuf(stdout, nullptr, _IONBF, 0);		// 異常終了しても、失敗の行が残るようにする
	g_dir		= fs::temp_directory_path() / HsTestTempName(u8"hs_netcdf_test_");
	std::error_code	ec;
	fs::remove_all(g_dir, ec);
	fs::create_directories(g_dir / "cfg");
	g_strCfg	= ToUtf8(g_dir / "cfg");
	// 作るファイルのパスは ASCII にする
	TestFormats();
	TestTypes();
	TestMissing();
	TestTime();
	TestZone();
	TestGridAndCfg();
	TestErrors();
	TestDamage(argc > 1 ? std::atoi(argv[1]) : 300);
	fs::remove_all(g_dir, ec);
	std::printf("%d checks, %d failed\n", g_nHsTestCount, g_nHsTestFail);
	return g_nHsTestFail == 0 ? 0 : 1;
}
