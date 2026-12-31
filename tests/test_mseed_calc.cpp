//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	test_mseed_calc.cpp
//	目的		:	miniSEED の取込みの、表による換算と拡張情報、基線の補正、震源、読込時の計算を、試験の中で作った
//					ファイルと表で確かめる
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <string>
#include <vector>

#include "import/HsImportCommon.h"
#include "import/HsSeismicCalc.h"
#include "lib/HsMeas/HsDataMF.h"
#include "lib/HsMeas/HsSaveTmd.h"
#include "HsTest.h"
#include "HsTestMseed.h"

namespace
{
	namespace fs = std::filesystem;

	constexpr int64_t	BASE_US	= 1709164800000000LL;		// 2024/02/29 00:00:00 UTC
	constexpr double	PI		= 3.14159265358979323846;
	constexpr double	SENS	= 1048576.0;				// 感度。傾きが float でちょうど表せる値
	const double		NAN_V	= std::numeric_limits<double>::quiet_NaN();

	fs::path	g_dir;				// 作業用のフォルダー
	std::string	g_strCfg;			// cfg と表を置くフォルダー
	bool		g_bSparse	= true;	// false:欠測の塊を省かずに読む

	// パスを UTF-8 の文字列にする
	std::string ToUtf8(const fs::path& path)
	{
		const std::u8string	str	= path.u8string();
		return std::string(str.begin(), str.end());
	}

	// cfg のフォルダーのファイルを書く。内容が空なら消す
	void Put(const char* pszName, const std::string& str)
	{
		const fs::path	path	= g_dir / "cfg" / pszName;
		if (str.empty())
		{
			fs::remove(path);
		}
		else
		{
			std::ofstream(path, std::ios::binary | std::ios::trunc) << str;
		}
	}

	void SetCfg(const std::string& str)			{ Put("MSEED.cfg", str);						}

	// チャンネル、観測点、イベントの表を書く。空なら消す
	void SetTables(const std::string& strChannels, const std::string& strStations = "", const std::string& strEvents = "")
	{
		Put("earthscope_channels.tsv", strChannels);
		Put("earthscope_stations.tsv", strStations);
		Put("earthscope_events.tsv", strEvents);
	}

	// チャンネルの表の1行
	std::string ChannelRow(const std::string& strNslc, const std::string& strSens, const std::string& strUnit,
		const std::string& strStart = "2000-01-01T00:00:00", const std::string& strEnd = "")
	{
		std::string	str;
		size_t		nTop	= 0;
		for (int i = 0; i < 4; ++i)
		{
			const size_t	nDot	= strNslc.find('.', nTop);
			str		+= strNslc.substr(nTop, nDot - nTop) + "\t";
			nTop	= nDot + 1;
		}
		return str + "35.5\t139.5\t100.5\t3\t90\t-5\tSensor X\t" + strSens + "\t0.5\t" + strUnit + "\t100\t" + strStart + "\t"
			+ strEnd + "\n";
	}

	// 観測点の表の1行
	std::string StationRow(const std::string& strNet, const std::string& strSta, const std::string& strName)
	{
		return strNet + "\t" + strSta + "\t36.0\t140.0\t55\t" + strName + "\t2000-01-01T00:00:00\t\n";
	}

	// イベントの表の1行
	std::string EventRow(const std::string& strTime, double dLat, double dLon, double dMag, const std::string& strName)
	{
		char	sz[512];
		std::snprintf(sz, sizeof(sz), "id|%s|%g|%g|10|a|b|c|d|mw|%g|a|%s\n", strTime.c_str(), dLat, dLon, dMag,
			strName.c_str());
		return sz;
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	読み込んだ結果
	//-----------------------------------------------------------------------------------------------------------------
	struct Loaded
	{
		EHsImportResult			eResult	= EHsImportResult::Ok;
		std::vector<uint8_t>	abImage;
		std::vector<uint8_t>	abExt;
		HSS_TMD_HEADER			header	= {};
		std::vector<HSS_TMD_DATAINFO>	aCh;
		CHsDataMF				data;

		// TAG の一致するチャンネル。なければ -1
		int Find(const std::string& strTag) const
		{
			for (size_t i = 0; i < aCh.size(); ++i)
			{
				if (strTag == aCh[i].szTagName)
				{
					return static_cast<int>(i);
				}
			}
			return -1;
		}
		// 全部の位置の値。有効でない位置は NaN
		std::vector<double> Col(const std::string& strTag) const
		{
			const int	nCh	= Find(strTag);
			std::vector<double>	ad;
			if (nCh < 0)
			{
				HS_CHECK(!"no channel");
				return ad;
			}
			for (int64_t i = 0; i < data.GetAbsSteps(); ++i)
			{
				double	d	= 0.0;
				ad.push_back(data.GetData(nCh, i, d, false) ? d : NAN_V);
			}
			return ad;
		}
		const CHsExtInfo& Ext(const std::string& strTag) const
		{
			static const CHsExtInfo	none;
			const int	nCh	= Find(strTag);
			return nCh < 0 ? none : data.GetChannel(nCh).GetExt();
		}
		double Real(const std::string& strTag, const char* pszName) const
		{
			double	d	= NAN_V;
			Ext(strTag).GetReal(pszName, d);
			return d;
		}
		std::string Text(const std::string& strTag, const char* pszName) const
		{
			CHsString	str;
			Ext(strTag).GetText(pszName, str);
			return str.GetData();
		}
		std::string Comment(int i) const
		{
			return CHsTmdImage::GetField(header.szzComment[i], sizeof(header.szzComment[i])).GetData();
		}
	};

	// 進捗の通知先。指定の回で中止する
	struct Progress : IHsProgress
	{
		int		nCount	= 0;
		int		nStop	= 0;
		int64_t	nLast	= 0;
		bool	bOrder	= true;		// true:進捗が戻らず、全体を超えない

		bool OnProgress(int64_t nDone, int64_t nTotal) override
		{
			bOrder	= bOrder && nDone >= nLast && nDone <= nTotal;
			nLast	= nDone;
			return ++nCount != nStop;
		}
	};

	// 内容をファイルにして読む
	Loaded Load(const HsMseedBytes& file, int nThreads = 0, IHsProgress* pProgress = nullptr)
	{
		const fs::path	path	= g_dir / u8"波形.mseed";
		std::ofstream(path, std::ios::binary | std::ios::trunc)
			.write(reinterpret_cast<const char*>(file.data()), static_cast<std::streamsize>(file.size()));
		CHsTmdImage	image;
		Loaded		out;
		out.eResult = HsReadMSEEDThreads(ToUtf8(path).c_str(), image, pProgress, g_strCfg.c_str(), nThreads, nullptr,
			g_bSparse);
		if (out.eResult != EHsImportResult::Ok)
		{
			return out;
		}
		CHsByteArray	abExt;
		HS_CHECK(image.MakeExtBlock(abExt));
		out.abImage.assign(image.GetData(), image.GetData() + image.GetSize());
		out.abExt.assign(abExt.GetData(), abExt.GetData() + abExt.GetSize());
		out.header = image.GetHeader();
		for (int64_t i = 0; i < image.GetChannels(); ++i)
		{
			out.aCh.push_back(image.GetChannel(i));
		}
		HS_CHECK(out.data.LoadImage(image.GetData(), image.GetSize(), "a", abExt.IsEmpty() ? nullptr : abExt.GetData(),
			abExt.GetSize()) == EHsLoadResult::Ok);
		return out;
	}

	// 整数のレコードにして足す。strNslc は "NET.STA.LOC.CHA"
	void Add(HsMseedBytes& file, const std::string& strNslc, int nRate, int64_t nStartUs, const std::vector<double>& ad)
	{
		HsMseedSpec	spec;
		std::string*	aps[]	= { &spec.strNet, &spec.strSta, &spec.strLoc, &spec.strCha };
		size_t			nTop	= 0;
		for (std::string* ps : aps)
		{
			const size_t	nDot	= strNslc.find('.', nTop);
			*ps		= strNslc.substr(nTop, nDot - nTop);
			nTop	= nDot + 1;
		}
		spec.nFactor	= nRate;
		spec.nTimeUs	= BASE_US + nStartUs;
		spec.nEncoding	= 3;
		HsMseedStream(file, spec, ad);
	}

	// 正弦波の記録値
	std::vector<double> Sine(int nCount, int nRate, double dFreq, double dAmp, double dPhase = 0.0)
	{
		std::vector<double>	ad;
		for (int i = 0; i < nCount; ++i)
		{
			ad.push_back(std::round(dAmp * std::sin(2.0 * PI * dFreq * i / nRate + dPhase)));
		}
		return ad;
	}

	std::vector<double> Scale(std::vector<double> ad, double d)
	{
		for (double& v : ad)
		{
			v *= d;
		}
		return ad;
	}

	std::vector<double> Part(const std::vector<double>& ad, size_t nTop, size_t nCount)
	{
		return std::vector<double>(ad.begin() + nTop, ad.begin() + nTop + nCount);
	}

	// 期待値(float にしたもの)と全部同じなら true。有効でない所どうしは同じ
	bool SameFloat(const std::vector<double>& a, const std::vector<double>& b)
	{
		if (a.size() != b.size())
		{
			std::printf("size %zu %zu\n", a.size(), b.size());
			return false;
		}
		for (size_t i = 0; i < a.size(); ++i)
		{
			if (std::isnan(a[i]) != std::isnan(b[i])
				|| (!std::isnan(a[i]) && static_cast<float>(a[i]) != static_cast<float>(b[i])))
			{
				std::printf("diff at %zu: %.9g %.9g\n", i, a[i], b[i]);
				return false;
			}
		}
		return true;
	}

	// 有効な所の数
	size_t Valid(const std::vector<double>& ad)
	{
		size_t	n	= 0;
		for (const double d : ad)
		{
			n += !std::isnan(d);
		}
		return n;
	}

	// 3成分の速度のファイル(100Hz、nCount 点)
	HsMseedBytes Velocity3(int nCount)
	{
		HsMseedBytes	file;
		Add(file, "XX.AAA.00.HHZ", 100, 0, Sine(nCount, 100, 1.0, 100000));
		Add(file, "XX.AAA.00.HHN", 100, 0, Sine(nCount, 100, 1.5, 60000, 0.3));
		Add(file, "XX.AAA.00.HHE", 100, 0, Sine(nCount, 100, 2.0, 30000, 1.1));
		return file;
	}

	std::string Table3(const std::string& strNsl, const std::string& strUnit = "M/S")
	{
		std::string	str;
		for (const char* psz : { "Z", "N", "E" })
		{
			str += ChannelRow(strNsl + psz, "1048576", strUnit);
		}
		return str;
	}

	const std::string	ALL_CALC	= "[CALC]\nAcc=1\nDisp=1\nVectorAcc=1\nIntensity=1\n";

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestTables
	// [機能]	表の期間、定義の優先、感度のない行と負の感度、データ名、拡張情報を確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestTables()
	{
		HsMseedBytes	file;
		for (const char* psz : { "XX.AAA.00.HHZ", "XX.AAA.00.HHN", "XX.AAA.00.HHE", "XX.AAA..EDH", "XX.BBB.00.HHZ" })
		{
			Add(file, psz, 100, 0, { 100, 200, 300, -400 });
		}
		SetCfg("");
		SetTables("");
		const Loaded	plain	= Load(file);
		HS_CHECK(plain.eResult == EHsImportResult::Ok && plain.abExt.empty());

		const std::string	strChannels	= "#Network\tStation\n"
			+ ChannelRow("XX.AAA.00.HHZ", "1000", "M/S", "2000-01-01T00:00:00", "2024-02-29T00:00:00")
			+ ChannelRow("XX.AAA.00.HHZ", "500", "M/S", "2024-02-29T00:00:00", "2030-01-01T00:00:00")
			+ ChannelRow("XX.AAA.00.HHZ", "250", "M/S", "2030-01-01T00:00:00")
			+ ChannelRow("XX.AAA.00.HHN", "-100", "M/S**2")
			+ ChannelRow("XX.AAA.00.HHE", "", "M/S")
			+ ChannelRow("XX.AAA.--.EDH", "8", "PA");
		std::string	strLong	= "長い観測点の名前";
		for (int i = 0; i < 6; ++i)
		{
			strLong += "あいうえお";
		}
		SetTables(strChannels, StationRow("XX", "AAA", strLong) + StationRow("XX", "BBB", "B point"));
		Loaded	data	= Load(file);
		HS_CHECK(data.eResult == EHsImportResult::Ok && data.aCh.size() == 5);
		HS_CHECK(data.aCh[0].fSlope == 1.0f / 500.0f && std::strcmp(data.aCh[0].szUnit, "m/s") == 0);
		HS_CHECK(data.aCh[1].fSlope == -1.0f / 100.0f && std::strcmp(data.aCh[1].szUnit, "m/s2") == 0);
		HS_CHECK(data.aCh[2].fSlope == 1.0f && std::strcmp(data.aCh[2].szUnit, "count") == 0);
		HS_CHECK(data.aCh[3].fSlope == 0.125f && std::strcmp(data.aCh[3].szUnit, "Pa") == 0);
		HS_CHECK(data.aCh[4].fSlope == 1.0f && std::strcmp(data.aCh[4].szUnit, "count") == 0);
		HS_CHECK(data.Col("XX_AAA_00_HHN") == std::vector<double>(
			{ 100 * double(-0.01f), 200 * double(-0.01f), 300 * double(-0.01f), -400 * double(-0.01f) }));
		// データ名。長い名前は文字の区切りで切る。TAG は NSLC のまま
		HS_CHECK(data.Find("XX_AAA_00_HHZ") == 0);
		const std::string	strName	= CHsTmdImage::GetField(data.aCh[0].szDataName, 64).GetData();
		HS_CHECK(strName.rfind("XX.AAA.00.HHZ 長い観測点の名前あい", 0) == 0 && strName.find('?') == std::string::npos
			&& std::strlen(data.aCh[0].szDataName) >= 63 && std::strlen(data.aCh[0].szDataName) <= 64);
		HS_CHECK(std::strcmp(data.aCh[4].szDataName, "XX.BBB.00.HHZ B point") == 0);
		// 拡張情報
		const std::string	z	= "XX_AAA_00_HHZ";
		HS_CHECK(data.Real(z, "lat") == 35.5 && data.Real(z, "lon") == 139.5 && data.Real(z, "elev") == 100.5);
		HS_CHECK(data.Real(z, "depth") == 3 && data.Real(z, "azimuth") == 90 && data.Real(z, "dip") == -5);
		HS_CHECK(data.Text(z, "sensor") == "Sensor X" && data.Text(z, "site") == strLong);
		HS_CHECK(data.Real(z, "sens") == 500 && data.Real(z, "sens_freq") == 0.5);
		HS_CHECK(data.Real("XX_AAA_00_HHE", "lat") == 35.5 && std::isnan(data.Real("XX_AAA_00_HHE", "sens")));
		HS_CHECK(data.Real("XX_BBB_00_HHZ", "lat") == 36.0 && data.Real("XX_BBB_00_HHZ", "lon") == 140.0);
		HS_CHECK(std::isnan(data.Real(z, "ev_lat")) && std::isnan(data.Real(z, "dist_km")));

		// [CHANNEL] の定義が先
		SetCfg("[CHANNEL]\n*.AAA.00.HHZ\tV\t2\t1\t3\n");
		data = Load(file);
		HS_CHECK(data.aCh[0].fSlope == 2.0f && data.aCh[0].fOffset == 1.0f && std::strcmp(data.aCh[0].szUnit, "V") == 0);
		HS_CHECK(data.Real(z, "sens") == 500 && data.aCh[1].fSlope == -0.01f);
		// 表を使わない指定は、表がないときと同じ
		SetCfg("[STATION]\nChannels=\nStations= ;なし\nEvents=none.tsv\n");
		data = Load(file);
		HS_CHECK(data.abImage == plain.abImage && data.abExt.empty());
		// 絶対パス、データのフォルダー
		SetTables("");
		std::ofstream(g_dir / u8"別の表.tsv", std::ios::binary) << strChannels;
		SetCfg("[STATION]\nChannels=" + ToUtf8(g_dir / u8"別の表.tsv") + "\n");
		HS_CHECK(Load(file).aCh[0].fSlope == 1.0f / 500.0f);
		SetCfg("");
		std::ofstream(g_dir / "earthscope_channels.tsv", std::ios::binary) << strChannels;
		HS_CHECK(Load(file).aCh[0].fSlope == 1.0f / 500.0f);
		fs::remove(g_dir / "earthscope_channels.tsv");
		HS_CHECK(Load(file).abImage == plain.abImage);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestLimits
	// [機能]	傾きが小さい、負の場合と、基線の補正で、欠測が有効範囲の外になることを確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestLimits()
	{
		SetTables("");
		HsMseedBytes	file;
		std::vector<double>	ad;
		for (int i = 0; i < 3000; ++i)
		{
			ad.push_back(i < 100 ? 0 : i < 200 ? 1000 + (i % 2) * 2 : i % 7 == 0 ? -8388608 : 8388607);
		}
		Add(file, "XX.AAA.00.HHZ", 100, 0, ad);
		Add(file, "XX.AAA.00.HHN", 100, 10'000'000, Part(ad, 0, 100));		// 先頭の 10秒は欠測
		for (const char* pszSlope : { "1e-9", "-1e-9", "1.6e-9", "-3.7e-7", "0.001", "-2" })
		{
			for (const bool bBase : { false, true })
			{
				SetCfg(std::string("[CHANNEL]\n*\tm/s\t") + pszSlope + "\t0\t-1\n"
					+ (bBase ? "[BASELINE]\nEnable=1\nStartSec=1\nLengthSec=1\n" : ""));
				const Loaded	data	= Load(file);
				const double	s		= data.aCh[0].fSlope;
				const double	o		= data.aCh[0].fOffset;
				HS_CHECK(o == (bBase ? static_cast<double>(static_cast<float>(-s * 1001.0)) : 0.0));
				const std::vector<double>	z	= data.Col("XX_AAA_00_HHZ");
				const std::vector<double>	n	= data.Col("XX_AAA_00_HHN");
				HS_CHECK(z.size() == 3000 && Valid(z) == 3000 && Valid(n) == 100);
				HS_CHECK(std::isnan(n[0]) && !std::isnan(n[1000]));
				HS_CHECK(z[299] == data.data.GetChannel(0).Convert(ad[299]));
			}
		}
		// 基線の範囲に有効な点がなければ、何もしない
		SetCfg("[CHANNEL]\n*\tm/s\t0.5\t7\t-1\n[BASELINE]\nEnable=1\nStartSec=1000\n");
		HS_CHECK(Load(file).aCh[0].fOffset == 7.0f);
		// cfg の OFFSET があっても、範囲の平均は 0
		SetCfg("[CHANNEL]\n*\tm/s\t0.5\t7\t-1\n[BASELINE]\nEnable=1\nStartSec=1\nLengthSec=1\n");
		const Loaded	data	= Load(file);
		const std::vector<double>	z	= data.Col("XX_AAA_00_HHZ");
		double	dSum	= 0.0;
		for (int i = 100; i < 200; ++i)
		{
			dSum += z[i];
		}
		HS_CHECK(std::fabs(dSum) < 1.0e-3);
		// HHN は最初の有効な点(10秒)から数える
		HS_CHECK(data.aCh[1].fOffset == 7.0f);
		SetCfg("");
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestEvent
	// [機能]	震源の選び方、cfg の指定、震央距離と方位を確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	データは 00:00:00 から 10秒
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestEvent()
	{
		HsMseedBytes	file;
		Add(file, "XX.AAA.00.HHZ", 100, 0, std::vector<double>(1000, 1));
		SetCfg("");
		SetTables(Table3("XX.AAA.00.HH"), "",
			EventRow("2024-02-28T22:00:00", 1, 2, 9.0, "too early")
			+ EventRow("2024-02-28T23:30:00", 38, 142, 6.0, "picked")
			+ EventRow("2024-02-28T23:40:00", 0, 0, 5.0, "small")
			+ EventRow("2024-02-29T00:00:10", 0, 0, 8.0, "after"));
		Loaded	data	= Load(file);
		const std::string	z	= "XX_AAA_00_HHZ";
		double	dDist	= 0.0;
		double	dBaz	= 0.0;
		HS_CHECK(HsEpicenterDistance(38, 142, 35.5, 139.5, dDist, dBaz));
		HS_CHECK(data.Text(z, "ev_name") == "picked" && data.Text(z, "ev_time") == "2024-02-28T23:30:00");
		HS_CHECK(data.Real(z, "ev_lat") == 38 && data.Real(z, "ev_lon") == 142 && data.Real(z, "ev_depth") == 10);
		HS_CHECK(data.Real(z, "ev_mag") == 6.0 && data.Real(z, "dist_km") == dDist && data.Real(z, "baz") == dBaz);
		HS_CHECK(data.Comment(1) == "震源 M6.0 picked" && data.Comment(2).empty());
		// 前の時間の指定
		SetCfg("[EVENT]\nBeforeMin=180\n");
		HS_CHECK(Load(file).Text(z, "ev_name") == "too early");
		SetCfg("[EVENT]\nBeforeMin=25\n");
		HS_CHECK(Load(file).Text(z, "ev_name") == "small");
		// 直接の指定。緯度だけでは使わない
		SetCfg("[EVENT]\nLat=36.5\nLon=141\nDepth=24\nTime=2024-02-28T23:59:00\nMag=7.1\nName=三陸沖\n");
		data = Load(file);
		HS_CHECK(HsEpicenterDistance(36.5, 141, 35.5, 139.5, dDist, dBaz));
		HS_CHECK(data.Text(z, "ev_name") == "三陸沖" && data.Real(z, "ev_mag") == 7.1 && data.Real(z, "ev_depth") == 24);
		HS_CHECK(data.Real(z, "dist_km") == dDist && data.Comment(1) == "震源 M7.1 三陸沖");
		SetCfg("[EVENT]\nLat=36.5\n");
		HS_CHECK(Load(file).Text(z, "ev_name") == "picked");
		SetCfg("");
		SetTables("");
	}

	// 値の列の、ある範囲の計算の期待値を out に入れる
	void Expect(std::vector<double>& out, size_t nAt, const std::vector<double>& ad)
	{
		for (size_t i = 0; i < ad.size(); ++i)
		{
			out[nAt + i] = ad[i];
		}
	}

	// HsSeismicCalc を直接呼ぶ。加速度 [gal]
	std::vector<double> Acc(const std::vector<double>& v, double dRate)
	{
		std::vector<double>	out(v.size());
		HS_CHECK(HsDifferentiate(v.data(), static_cast<int64_t>(v.size()), dRate, out.data()));
		return Scale(out, 100.0);
	}

	// 変位 [cm]
	std::vector<double> Disp(const std::vector<double>& v, double dRate, int nTimes, double dCut = 100.0)
	{
		std::vector<double>	out(v.size());
		HS_CHECK(HsIntegrate(v.data(), static_cast<int64_t>(v.size()), dRate, dCut, nTimes, out.data()));
		return Scale(out, 100.0);
	}

	std::vector<double> Vector(const std::vector<double>& a, const std::vector<double>& b, const std::vector<double>& c)
	{
		std::vector<double>	out(a.size());
		HsVectorSum(a.data(), b.data(), c.data(), static_cast<int64_t>(a.size()), out.data());
		return out;
	}

	// 3成分の加速度 [gal] から、震度の列と最大
	std::vector<double> Intensity(std::vector<double> a, std::vector<double> b, std::vector<double> c, double dRate,
		double& dMax, double dWindow = 60.0)
	{
		for (std::vector<double>* p : { &a, &b, &c })
		{
			HS_CHECK(HsIntensityFilter(p->data(), static_cast<int64_t>(p->size()), dRate, p->data()));
		}
		std::vector<double>	sum	= Vector(a, b, c);
		HS_CHECK(HsIntensitySeries(sum.data(), static_cast<int64_t>(sum.size()), dRate, dWindow, sum.data(), dMax));
		return sum;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestCalc
	// [機能]	速度の3成分の全部の計算を、部品を直接呼んだ結果と、解析的な答えと比べる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestCalc()
	{
		constexpr int		N		= 6000;
		const HsMseedBytes	file	= Velocity3(N);
		SetTables(Table3("XX.AAA.00.HH"), StationRow("XX", "AAA", "A point"),
			EventRow("2024-02-28T23:59:00", 38, 142, 6.0, "ev"));
		SetCfg("");
		const Loaded	raw	= Load(file);
		SetCfg(ALL_CALC);
		const Loaded	data	= Load(file);
		HS_CHECK(data.eResult == EHsImportResult::Ok && data.aCh.size() == 11);
		std::string	strTags;
		for (const HSS_TMD_DATAINFO& info : data.aCh)
		{
			strTags += std::string(info.szTagName) + ",";
		}
		HS_CHECK(strTags == "XX_AAA_00_HHZ,XX_AAA_00_HHN,XX_AAA_00_HHE,XX_AAA_00_HHZ_ACC,XX_AAA_00_HHZ_DSP,"
			"XX_AAA_00_HHN_ACC,XX_AAA_00_HHN_DSP,XX_AAA_00_HHE_ACC,XX_AAA_00_HHE_DSP,XX_AAA_00_HH_VACC,"
			"XX_AAA_00_HH_INT,");
		HS_CHECK(std::strcmp(data.aCh[3].szDataName, "XX.AAA.00.HHZ_ACC A point") == 0);
		HS_CHECK(std::strcmp(data.aCh[3].szUnit, "gal") == 0 && std::strcmp(data.aCh[4].szUnit, "cm") == 0);
		HS_CHECK(std::strcmp(data.aCh[9].szUnit, "gal") == 0 && data.aCh[10].szUnit[0] == '\0');
		HS_CHECK(data.aCh[3].cDataType == HS_TMD_TYPE_R32 && data.aCh[3].fSlope == 1.0f);
		for (int c = 0; c < 3; ++c)
		{
			HS_CHECK(std::memcmp(&data.aCh[c], &raw.aCh[c], sizeof(HSS_TMD_DATAINFO)) == 0);
		}
		const std::vector<double>	z	= data.Col("XX_AAA_00_HHZ");
		const std::vector<double>	n	= data.Col("XX_AAA_00_HHN");
		const std::vector<double>	e	= data.Col("XX_AAA_00_HHE");
		HS_CHECK(z == Scale(Sine(N, 100, 1.0, 100000), 1.0 / SENS));
		HS_CHECK(SameFloat(data.Col("XX_AAA_00_HHZ_ACC"), Acc(z, 100)));
		HS_CHECK(SameFloat(data.Col("XX_AAA_00_HHE_ACC"), Acc(e, 100)));
		HS_CHECK(SameFloat(data.Col("XX_AAA_00_HHN_DSP"), Disp(n, 100, 1)));
		const std::vector<double>	vacc	= Vector(Acc(z, 100), Acc(n, 100), Acc(e, 100));
		HS_CHECK(SameFloat(data.Col("XX_AAA_00_HH_VACC"), vacc));
		double	dMax	= 0.0;
		HS_CHECK(SameFloat(data.Col("XX_AAA_00_HH_INT"), Intensity(Acc(z, 100), Acc(n, 100), Acc(e, 100), 100, dMax)));
		HS_CHECK(data.Real("XX_AAA_00_HH_INT", "jma_int") == HsRoundIntensity(dMax) && dMax > 1.0);
		// 解析的な答え。テーパーを除いた中ほど
		const std::vector<double>	acc	= data.Col("XX_AAA_00_HHZ_ACC");
		const std::vector<double>	dsp	= data.Col("XX_AAA_00_HHZ_DSP");
		const double	A	= 100000 / SENS;
		double	dErrAcc	= 0.0;
		double	dErrDsp	= 0.0;
		for (int i = N / 4; i < N * 3 / 4; ++i)
		{
			const double	w	= 2.0 * PI;
			dErrAcc = std::max(dErrAcc, std::fabs(acc[i] - 100.0 * A * w * std::cos(w * i / 100.0)));
			dErrDsp = std::max(dErrDsp, std::fabs(dsp[i] + 100.0 * A / w * std::cos(w * i / 100.0)));
		}
		HS_CHECK(dErrAcc < 100.0 * A * 2.0 * PI * 1.0e-3 && dErrDsp < 100.0 * A / (2.0 * PI) * 1.0e-2);
		// 表示範囲は値の範囲
		float	fLo	= FLT_MAX;
		float	fHi	= -FLT_MAX;
		for (const double d : acc)
		{
			fLo = std::min(fLo, static_cast<float>(d));
			fHi = std::max(fHi, static_cast<float>(d));
		}
		HS_CHECK(data.aCh[3].fMin == fLo && data.aCh[3].fMax == fHi && data.aCh[3].fZero == fLo
			&& data.aCh[3].fFull == fHi);
		// 拡張情報
		for (const char* psz : { "XX_AAA_00_HHZ_ACC", "XX_AAA_00_HHE_DSP", "XX_AAA_00_HH_VACC", "XX_AAA_00_HH_INT" })
		{
			HS_CHECK(data.Real(psz, "lat") == 35.5 && data.Real(psz, "lon") == 139.5 && data.Real(psz, "elev") == 100.5);
			HS_CHECK(data.Text(psz, "site") == "A point" && data.Text(psz, "ev_name") == "ev");
			HS_CHECK(data.Real(psz, "dist_km") > 0 && !std::isnan(data.Real(psz, "baz")));
			HS_CHECK(std::isnan(data.Real(psz, "sens")) && std::isnan(data.Real(psz, "sens_freq")));
		}
		HS_CHECK(std::isnan(data.Real("XX_AAA_00_HH_VACC", "azimuth")) && data.Text("XX_AAA_00_HH_INT", "sensor").empty());
		HS_CHECK(data.Real("XX_AAA_00_HHE_DSP", "azimuth") == 90);
		HS_CHECK(std::isnan(data.Real("XX_AAA_00_HHZ_ACC", "jma_int")));
		// 個別の指定と、時間の幅
		SetCfg("[CALC]\nDisp=1\nLowCutSec=5\n");
		const Loaded	only	= Load(file);
		HS_CHECK(only.aCh.size() == 6 && SameFloat(only.Col("XX_AAA_00_HHZ_DSP"), Disp(z, 100, 1, 5.0)));
		SetCfg("[CALC]\nIntensity=1\nWindowSec=2\n");
		const Loaded	window	= Load(file);
		HS_CHECK(window.aCh.size() == 4 && SameFloat(window.Col("XX_AAA_00_HH_INT"),
			Intensity(Acc(z, 100), Acc(n, 100), Acc(e, 100), 100, dMax, 2.0)));

		// スレッド数、進捗、中止
		SetCfg(ALL_CALC);
		for (const int nThreads : { 1, 8 })
		{
			Progress	count;
			const Loaded	one	= Load(file, nThreads, &count);
			HS_CHECK(one.abImage == data.abImage && one.abExt == data.abExt && count.nCount > 1 && count.bOrder);
			for (int nStop = 1; nStop <= count.nCount; ++nStop)
			{
				Progress	stop;
				stop.nStop = nStop;
				const Loaded	result	= Load(file, nThreads, &stop);
				HS_CHECK(result.eResult == EHsImportResult::Canceled || stop.nCount < nStop);
			}
		}

		// BLOSC2 で保存して読み直す
		Loaded	saved	= Load(file);
		HsTmdSaveOption	option;
		option.eMagic		= EHsTmdMagic::Mk3;
		option.nCompress	= HS_TMD_COMPRESS_BLOSC2;
		const std::string	strTmd	= ToUtf8(g_dir / "out.tmd");
		HS_CHECK(HsSaveTmd(saved.data, strTmd.c_str(), option) == EHsSaveResult::Ok);
		Loaded	back;
		HS_CHECK(back.data.Load(strTmd.c_str()) == EHsLoadResult::Ok);
		back.aCh = data.aCh;
		for (const HSS_TMD_DATAINFO& info : data.aCh)
		{
			HS_CHECK(SameFloat(back.Col(info.szTagName), data.Col(info.szTagName)));
			HS_CHECK(back.Ext(info.szTagName) == data.Ext(info.szTagName));
		}
		SetCfg("");
		SetTables("");
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestSegments
	// [機能]	途切れ、短い区間、欠測の値、重なり、3成分の開始のずれ、大きさの上限を確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestSegments()
	{
		const double	NONE	= NAN_V;
		const std::vector<double>	z	= Sine(3000, 100, 1.0, 100000);
		const std::vector<double>	n	= Sine(3000, 100, 1.5, 60000);
		const std::vector<double>	e	= Sine(3000, 100, 2.0, 30000);
		SetTables(Table3("XX.AAA.00.HH"));
		SetCfg(ALL_CALC);
		// 途切れ。0-1000、1500-1510(短い)、2000-3000。N と E は開始がずれる
		HsMseedBytes	file;
		Add(file, "XX.AAA.00.HHZ", 100, 0, Part(z, 0, 1000));
		Add(file, "XX.AAA.00.HHZ", 100, 15'000'000, Part(z, 1500, 10));
		Add(file, "XX.AAA.00.HHZ", 100, 20'000'000, Part(z, 2000, 1000));
		Add(file, "XX.AAA.00.HHN", 100, 2'000'000, Part(n, 200, 2800));
		Add(file, "XX.AAA.00.HHE", 100, 3'000'000, Part(e, 300, 2500));
		Loaded	data	= Load(file);
		HS_CHECK(data.eResult == EHsImportResult::Ok && data.aCh.size() == 11);
		const std::vector<double>	vz	= Scale(z, 1.0 / SENS);
		const std::vector<double>	vn	= Scale(n, 1.0 / SENS);
		const std::vector<double>	ve	= Scale(e, 1.0 / SENS);
		std::vector<double>	acc(3000, NONE);
		Expect(acc, 0, Acc(Part(vz, 0, 1000), 100));
		Expect(acc, 2000, Acc(Part(vz, 2000, 1000), 100));
		HS_CHECK(SameFloat(data.Col("XX_AAA_00_HHZ_ACC"), acc));
		std::vector<double>	vacc(3000, NONE);
		std::vector<double>	sindo(3000, NONE);
		double	dMax	= 0.0;
		double	dAll	= -10.0;
		for (const auto& span : { std::pair<size_t, size_t>{ 300, 700 }, std::pair<size_t, size_t>{ 2000, 800 } })
		{
			const auto	A	= [&](const std::vector<double>& v) { return Acc(Part(v, span.first, span.second), 100); };
			Expect(vacc, span.first, Vector(A(vz), A(vn), A(ve)));
			Expect(sindo, span.first, Intensity(A(vz), A(vn), A(ve), 100, dMax));
			dAll = std::max(dAll, dMax);
		}
		HS_CHECK(SameFloat(data.Col("XX_AAA_00_HH_VACC"), vacc));
		HS_CHECK(SameFloat(data.Col("XX_AAA_00_HH_INT"), sindo));
		HS_CHECK(data.Real("XX_AAA_00_HH_INT", "jma_int") == HsRoundIntensity(dAll));

		// 欠測の値で区切る。重なりは後のレコード。続くレコードは1つの区間
		HsMseedBytes	mark;
		std::vector<double>	zm	= z;
		zm[500] = -2147483648.0;
		Add(mark, "XX.AAA.00.HHZ", 100, 0, Part(zm, 0, 1200));
		Add(mark, "XX.AAA.00.HHZ", 100, 12'000'000, Part(z, 1200, 800));
		Add(mark, "XX.AAA.00.HHZ", 100, 8'000'000, Part(n, 800, 300));
		data = Load(mark);
		std::vector<double>	mixed	= Scale(Part(z, 0, 2000), 1.0 / SENS);
		Expect(mixed, 800, Part(vn, 800, 300));
		std::vector<double>	expect(2000, NONE);
		Expect(expect, 0, Acc(Part(mixed, 0, 500), 100));
		Expect(expect, 501, Acc(Part(mixed, 501, 1499), 100));
		HS_CHECK(SameFloat(data.Col("XX_AAA_00_HHZ_ACC"), expect));

		// 全部が短い区間なら、チャンネルを作らない
		HsMseedBytes	tiny;
		Add(tiny, "XX.AAA.00.HHZ", 100, 0, Part(z, 0, 15));
		HS_CHECK(Load(tiny).aCh.size() == 1);
		// 0.3秒に満たなければ、震度は作らない
		HsMseedBytes	brief;
		for (const char* psz : { "XX.AAA.00.HHZ", "XX.AAA.00.HHN", "XX.AAA.00.HHE" })
		{
			Add(brief, psz, 100, 0, Part(z, 0, 20));
		}
		data = Load(brief);
		HS_CHECK(data.Find("XX_AAA_00_HH_VACC") >= 0 && data.Find("XX_AAA_00_HH_INT") < 0);
		// 感度のないチャンネルは計算しない。周波数の違う3成分は合成しない
		HsMseedBytes	rates;
		Add(rates, "XX.AAA.00.HHZ", 100, 0, z);
		Add(rates, "XX.AAA.00.HHN", 100, 0, n);
		Add(rates, "XX.AAA.00.HHE", 50, 0, e);
		Add(rates, "XX.CCC.00.HHZ", 100, 0, z);
		data = Load(rates);
		HS_CHECK(data.aCh.size() == 10 && data.Find("XX_AAA_00_HH_VACC") < 0 && data.Find("XX_CCC_00_HHZ_ACC") < 0);

		// 大きさの上限は、加えるチャンネルも含む。30秒の3成分は 36,000 byte、計算は 96,000 byte
		SetCfg("[SETTING]\nMaxSizeMB=1\n" + ALL_CALC);
		const HsMseedBytes	big	= Velocity3(40000);
		HS_CHECK(Load(big).eResult == EHsImportResult::Corrupt);
		SetCfg("[SETTING]\nMaxSizeMB=1\n");
		HS_CHECK(Load(big).eResult == EHsImportResult::Ok);
		SetCfg("");
		SetTables("");
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestMerged
	// [機能]	3成分をまとめて計算するときに、成分ごとの区切りが違う場合を確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	欠測の点が1成分だけにある場合と、壊れたレコードで1成分の区間が変わる場合。各成分の加速度と変位は
	//			成分ごとの区切り、合成は3成分ともある所の区切りになる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestMerged()
	{
		constexpr int	N	= 6000;
		const std::vector<double>	z	= Sine(N, 100, 1.0, 100000);
		const std::vector<double>	n	= Sine(N, 100, 1.5, 60000);
		const std::vector<double>	e	= Sine(N, 100, 2.0, 30000);
		const std::vector<double>	vz	= Scale(z, 1.0 / SENS);
		const std::vector<double>	vn	= Scale(n, 1.0 / SENS);
		const std::vector<double>	ve	= Scale(e, 1.0 / SENS);
		SetTables(Table3("XX.AAA.00.HH"));
		SetCfg(ALL_CALC);
		const auto	Vacc	= [&](std::vector<double>& out, size_t nTop, size_t nCount)
		{
			Expect(out, nTop, Vector(Acc(Part(vz, nTop, nCount), 100), Acc(Part(vn, nTop, nCount), 100),
				Acc(Part(ve, nTop, nCount), 100)));
		};
		// 欠測の点が Z だけにある
		HsMseedBytes	mark;
		std::vector<double>	zm	= z;
		zm[500] = -2147483648.0;
		Add(mark, "XX.AAA.00.HHZ", 100, 0, zm);
		Add(mark, "XX.AAA.00.HHN", 100, 0, n);
		Add(mark, "XX.AAA.00.HHE", 100, 0, e);
		Loaded	data	= Load(mark);
		std::vector<double>	expect(N, NAN_V);
		Expect(expect, 0, Acc(Part(vz, 0, 500), 100));
		Expect(expect, 501, Acc(Part(vz, 501, N - 501), 100));
		HS_CHECK(SameFloat(data.Col("XX_AAA_00_HHZ_ACC"), expect));
		HS_CHECK(SameFloat(data.Col("XX_AAA_00_HHN_ACC"), Acc(vn, 100)));
		HS_CHECK(SameFloat(data.Col("XX_AAA_00_HHE_DSP"), Disp(ve, 100, 1)));
		std::vector<double>	vacc(N, NAN_V);
		Vacc(vacc, 0, 500);
		Vacc(vacc, 501, N - 501);
		HS_CHECK(SameFloat(data.Col("XX_AAA_00_HH_VACC"), vacc));
		HS_CHECK(Load(mark, 1).abImage == data.abImage);

		// Z の2つ目のレコードが復号できない
		HsMseedBytes	broken;
		HsMseedSpec		spec;
		spec.strNet		= "XX";
		spec.strSta		= "AAA";
		spec.strLoc		= "00";
		spec.strCha		= "HHZ";
		spec.nFactor	= 100;
		spec.nEncoding	= 11;
		spec.nExp		= 13;
		for (int i = 0; i < 3; ++i)
		{
			int		nUsed	= 0;
			spec.nTimeUs	= BASE_US + i * 20'000'000;
			HsMseedBytes	record	= HsMseedRecord(spec, Part(z, static_cast<size_t>(i) * 2000, 2000), 0, nUsed);
			HS_CHECK(nUsed == 2000);
			record[128 + 11]	^= i == 1 ? 1 : 0;		// Xn
			broken.insert(broken.end(), record.begin(), record.end());
		}
		Add(broken, "XX.AAA.00.HHN", 100, 0, n);
		Add(broken, "XX.AAA.00.HHE", 100, 0, e);
		data	= Load(broken);
		HS_CHECK(data.eResult == EHsImportResult::Ok && data.aCh.size() == 11);
		expect.assign(N, NAN_V);
		Expect(expect, 0, Acc(Part(vz, 0, 2000), 100));
		Expect(expect, 4000, Acc(Part(vz, 4000, 2000), 100));
		HS_CHECK(SameFloat(data.Col("XX_AAA_00_HHZ_ACC"), expect));
		HS_CHECK(SameFloat(data.Col("XX_AAA_00_HHN_ACC"), Acc(vn, 100)));
		HS_CHECK(SameFloat(data.Col("XX_AAA_00_HHE_DSP"), Disp(ve, 100, 1)));
		vacc.assign(N, NAN_V);
		Vacc(vacc, 0, 2000);
		Vacc(vacc, 4000, 2000);
		HS_CHECK(SameFloat(data.Col("XX_AAA_00_HH_VACC"), vacc));
		SetCfg("");
		SetTables("");
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestAccelerometer
	// [機能]	加速度計と、接頭語の付いた単位、成分の組を確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestAccelerometer()
	{
		SetTables("");
		HsMseedBytes	file;
		std::vector<std::vector<double>>	raw;
		int	i	= 0;
		for (const char* psz : { "XX.AAA.00.HN1", "XX.AAA.00.HN2", "XX.AAA.00.HNZ", "XX.AAA.00.BH1", "XX.AAA.00.BH2",
			"XX.AAA.00.BH3" })
		{
			std::vector<double>	ad	= Sine(3000, 100, 1.0 + i * 0.3, 100000);
			for (double& d : ad)
			{
				d += 5000 * (i + 1);		// 直流分
			}
			raw.push_back(ad);
			Add(file, psz, 100, 0, ad);
			++i;
		}
		SetCfg("[CHANNEL]\n*.HN?\tM/S**2\t0.0009765625\t0\t-1\n*.BH?\tnm/s\t1024\t0\t-1\n" + ALL_CALC);
		const Loaded	data	= Load(file);
		HS_CHECK(data.eResult == EHsImportResult::Ok);
		// 加速度計は ACC を作らない
		HS_CHECK(data.Find("XX_AAA_00_HNZ_ACC") < 0 && data.Find("XX_AAA_00_HNZ_DSP") >= 0);
		HS_CHECK(data.aCh.size() == 6 + 3 + 6 + 4);
		const auto	Si	= [&](int c, double d) { return Scale(raw[c], d); };
		HS_CHECK(SameFloat(data.Col("XX_AAA_00_HN1_DSP"), Disp(Si(0, 0.0009765625), 100, 2)));
		HS_CHECK(SameFloat(data.Col("XX_AAA_00_BH2_ACC"), Acc(Si(4, 1024e-9), 100)));
		const auto	Gal	= [&](int c)
		{
			std::vector<double>	ad		= Si(c, 0.0009765625);
			double				dMean	= 0.0;
			for (const double d : ad)
			{
				dMean += d;
			}
			dMean /= static_cast<double>(ad.size());
			for (double& d : ad)
			{
				d = (d - dMean) * 100.0;
			}
			return ad;
		};
		HS_CHECK(SameFloat(data.Col("XX_AAA_00_HN_VACC"), Vector(Gal(2), Gal(0), Gal(1))));
		double	dMax	= 0.0;
		HS_CHECK(SameFloat(data.Col("XX_AAA_00_HN_INT"), Intensity(Gal(2), Gal(0), Gal(1), 100, dMax)));
		HS_CHECK(data.Find("XX_AAA_00_BH_INT") >= 0);
		SetCfg("");
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestClip
	// [機能]	振り切れの検出を確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestClip()
	{
		constexpr double	LIMIT	= 8388607.0;
		constexpr int		N		= 1000;
		SetTables("");
		SetCfg("");
		const std::vector<double>	base	= Sine(N, 100, 1.0, 1000);
		// base の nAt からの点を替える
		const auto	With	= [&](std::initializer_list<std::pair<int, double>> list)
		{
			std::vector<double>	ad	= base;
			for (const auto& [nAt, d] : list)
			{
				ad[static_cast<size_t>(nAt)] = d;
			}
			return ad;
		};
		const auto	Int	= [](const Loaded& data, const std::string& strTag, const char* pszName)
		{
			int64_t	n	= 0;
			return data.Ext(strTag).GetInt(pszName, n) ? n : int64_t{ -1 };
		};
		const double	H	= 2000000.0;
		HsMseedBytes	file;
		// 上限に届く点
		Add(file, "XX.LIM.00.BHZ", 100, 0, With({ { 5, LIMIT }, { 300, -LIMIT - 1 }, { 301, -LIMIT - 1 } }));
		// 上限より低い値で平ら(3点)。2点だけ、RunMin より小さい
		Add(file, "XX.FLT.00.BHZ", 100, 0, With({ { 10, H }, { 11, H }, { 12, H }, { 500, -H }, { 501, -H } }));
		Add(file, "XX.TWO.00.BHZ", 100, 0, With({ { 10, H }, { 11, H } }));
		Add(file, "XX.LOW.00.BHZ", 100, 0, With({ { 10, 500000 }, { 11, 500000 }, { 12, 500000 } }));
		// 動きのないチャンネル
		Add(file, "XX.CON.00.BHZ", 100, 0, std::vector<double>(N, H));
		// 欠測で切れる
		Add(file, "XX.MIS.00.BHZ", 100, 0, With({ { 10, H }, { 11, H }, { 12, -2147483648.0 }, { 13, H } }));
		// レコードをまたぐ(1レコードは 96点)
		Add(file, "XX.REC.00.BHZ", 100, 0, With({ { 95, H }, { 96, H }, { 97, H } }));
		// 途切れで切れる
		std::vector<double>	head	= Part(base, 0, 200);
		std::vector<double>	tail	= Part(base, 0, 200);
		head[198] = head[199] = tail[0] = tail[1] = H;
		Add(file, "XX.GAP.00.BHZ", 100, 0, head);
		Add(file, "XX.GAP.00.BHZ", 100, 3'000'000, tail);
		// 重なり(同じ内容が2回)
		Add(file, "XX.DUP.00.BHZ", 100, 0, With({ { 10, H }, { 11, H }, { 12, H } }));
		Add(file, "XX.DUP.00.BHZ", 100, 0, With({ { 10, H }, { 11, H }, { 12, H } }));
		// 24bit より広い記録計。上限ちょうどの値が Run 点以上あれば、その点だけ
		Add(file, "XX.WID.00.BHZ", 100, 0, With({ { 10, 30000000 }, { 20, 9000000 } }));
		Add(file, "XX.EXA.00.BHZ", 100, 0, With({ { 10, 30000000 }, { 20, LIMIT }, { 30, LIMIT }, { 40, -LIMIT } }));
		// 滑らかな波が上限を少し超えただけのものと、同じ波が上限の前後で止まったもの
		std::vector<double>	smooth	= Sine(4000, 100, 0.05, 8700000);
		Add(file, "XX.SMO.00.BHZ", 100, 0, smooth);
		for (size_t i = 0; i < smooth.size(); ++i)
		{
			const double	dTop	= LIMIT + static_cast<double>(i % 5) * 100.0 - 200.0;		// 上限の前後に揺れる
			smooth[i] = std::clamp(smooth[i], -dTop, dTop);
		}
		Add(file, "XX.CUT.00.BHZ", 100, 0, smooth);
		const Loaded	data	= Load(file);
		HS_CHECK(data.eResult == EHsImportResult::Ok);
		HS_CHECK(data.Find("XX_SMO_00_BHZ") >= 0 && Int(data, "XX_SMO_00_BHZ", "clip_n") == -1);
		HS_CHECK(Int(data, "XX_CUT_00_BHZ", "clip_n") > 100);
		HS_CHECK(Int(data, "XX_LIM_00_BHZ", "clip_n") == 3);
		HS_CHECK(data.Text("XX_LIM_00_BHZ", "clip_time") == "2024-02-29T00:00:00.050000");
		HS_CHECK(Int(data, "XX_FLT_00_BHZ", "clip_n") == 3);
		HS_CHECK(data.Text("XX_FLT_00_BHZ", "clip_time") == "2024-02-29T00:00:00.100000");
		for (const char* psz : { "XX_TWO_00_BHZ", "XX_LOW_00_BHZ", "XX_CON_00_BHZ", "XX_MIS_00_BHZ", "XX_GAP_00_BHZ",
			"XX_WID_00_BHZ" })
		{
			HS_CHECK(data.Find(psz) >= 0 && Int(data, psz, "clip_n") == -1);
		}
		HS_CHECK(Int(data, "XX_REC_00_BHZ", "clip_n") == 3);
		HS_CHECK(data.Text("XX_REC_00_BHZ", "clip_time") == "2024-02-29T00:00:00.950000");
		HS_CHECK(Int(data, "XX_DUP_00_BHZ", "clip_n") == 3);
		HS_CHECK(Int(data, "XX_EXA_00_BHZ", "clip_n") == 3);
		bool	bComment	= false;
		for (int i = 0; i < 4; ++i)
		{
			bComment = bComment || data.Comment(i).find("振り切れ 6チャンネル: XX.") == 0;
		}
		HS_CHECK(bComment);
		const Loaded	one	= Load(file, 1);
		HS_CHECK(one.abImage == data.abImage && one.abExt == data.abExt);
		// 切りにすると付けない
		SetCfg("[CLIP]\nEnable=0\n");
		const Loaded	off	= Load(file);
		HS_CHECK(off.eResult == EHsImportResult::Ok && off.abExt.empty());
		// 条件を変える
		SetCfg("[CLIP]\nRun=2\nRunMin=400000\nLimit=100000000\n");
		const Loaded	two	= Load(file);
		HS_CHECK(Int(two, "XX_TWO_00_BHZ", "clip_n") == 2 && Int(two, "XX_LOW_00_BHZ", "clip_n") == 3);
		HS_CHECK(Int(two, "XX_LIM_00_BHZ", "clip_n") == 2);		// 上限でなく、最小値が2点続く所

		// 計算したチャンネルへの写し。3成分は合計と、一番早い日時
		SetTables(Table3("XX.AAA.00.HH"));
		SetCfg(ALL_CALC);
		HsMseedBytes	three;
		Add(three, "XX.AAA.00.HHZ", 100, 0, With({ { 500, LIMIT } }));
		Add(three, "XX.AAA.00.HHN", 100, 0, With({ { 200, LIMIT }, { 201, LIMIT } }));
		Add(three, "XX.AAA.00.HHE", 100, 0, base);
		const Loaded	calc	= Load(three);
		HS_CHECK(calc.eResult == EHsImportResult::Ok);
		HS_CHECK(Int(calc, "XX_AAA_00_HHZ_ACC", "clip_n") == 1 && Int(calc, "XX_AAA_00_HHN_DSP", "clip_n") == 2);
		HS_CHECK(Int(calc, "XX_AAA_00_HHE_ACC", "clip_n") == -1);
		for (const char* psz : { "XX_AAA_00_HH_VACC", "XX_AAA_00_HH_INT" })
		{
			HS_CHECK(Int(calc, psz, "clip_n") == 3);
			HS_CHECK(calc.Text(psz, "clip_time") == "2024-02-29T00:00:02.000000");
		}
		SetTables("");
		SetCfg("");
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestGrouped
	// [機能]	低い周波数の表と、欠測の塊を省く表で、計算の結果を確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestGrouped()
	{
		constexpr int64_t	HOUR	= 3600LL * 1000000;
		SetTables(Table3("XX.AAA.00.BH") + Table3("XX.BBB.00.HH"));
		SetCfg(ALL_CALC);
		// 100Hz と 20Hz。20Hz の3成分は、位相が違うので別の表
		const std::vector<double>	z	= Sine(1200, 20, 1.0, 100000);
		HsMseedBytes	file;
		Add(file, "XX.BBB.00.HHZ", 100, 0, Sine(6000, 100, 1.0, 100000));
		Add(file, "XX.AAA.00.BHZ", 20, 0, z);
		Add(file, "XX.AAA.00.BHN", 20, 10'000, z);
		Add(file, "XX.AAA.00.BHE", 20, 20'000, z);
		Loaded	data	= Load(file);
		HS_CHECK(data.eResult == EHsImportResult::Ok && data.data.IsGrouped() && data.data.GetGroupCount() >= 3);
		const std::vector<double>	v	= Scale(z, 1.0 / SENS);
		const auto	Stretch	= [](const std::vector<double>& ad, size_t nSteps)
		{
			std::vector<double>	out(nSteps, NAN_V);
			for (size_t p = 0; p < nSteps && p / 5 < ad.size(); ++p)
			{
				out[p] = ad[p / 5];
			}
			return out;
		};
		const size_t	nSteps	= static_cast<size_t>(data.data.GetAbsSteps());
		HS_CHECK(SameFloat(data.Col("XX_AAA_00_BHZ_ACC"), Stretch(Acc(v, 20), nSteps)));
		HS_CHECK(SameFloat(data.Col("XX_AAA_00_BHZ_DSP"), Stretch(Disp(v, 20, 1), nSteps)));
		HS_CHECK(SameFloat(data.Col("XX_AAA_00_BH_VACC"), Stretch(Vector(Acc(v, 20), Acc(v, 20), Acc(v, 20)), nSteps)));
		double	dMax	= 0.0;
		HS_CHECK(SameFloat(data.Col("XX_AAA_00_BH_INT"),
			Stretch(Intensity(Acc(v, 20), Acc(v, 20), Acc(v, 20), 20, dMax), nSteps)));
		const Loaded	one	= Load(file, 1);
		const Loaded	many	= Load(file, 8);
		HS_CHECK(one.abImage == data.abImage && many.abImage == data.abImage && many.abExt == one.abExt);

		// 長い欠測。3成分で欠測の場所が違う
		HsMseedBytes	sparse;
		const std::vector<double>	ad	= Sine(20000, 100, 1.0, 100000);
		int	i	= 0;
		for (const char* psz : { "XX.BBB.00.HHZ", "XX.BBB.00.HHN", "XX.BBB.00.HHE" })
		{
			Add(sparse, psz, 100, 0, ad);
			Add(sparse, psz, 100, (i + 1) * HOUR, ad);
			Add(sparse, psz, 100, 4 * HOUR, ad);
			++i;
		}
		Add(sparse, "XX.BBB.00.HHZ", 100, 2 * HOUR, ad);		// Z と N が重なる
		g_bSparse = false;
		const Loaded	dense	= Load(sparse);
		g_bSparse = true;
		const Loaded	small	= Load(sparse);
		HS_CHECK(dense.eResult == EHsImportResult::Ok && small.eResult == EHsImportResult::Ok);
		HS_CHECK(small.data.IsSparse() && !dense.data.IsSparse() && small.data.GetRawSize() < dense.data.GetRawSize());
		HS_CHECK(dense.aCh.size() == 11 && small.aCh.size() == 11 && small.abExt == dense.abExt);
		for (const HSS_TMD_DATAINFO& info : dense.aCh)
		{
			HS_CHECK(SameFloat(small.Col(info.szTagName), dense.Col(info.szTagName)));
		}
		HS_CHECK(Valid(small.Col("XX_BBB_00_HH_VACC")) == 40000 && Valid(small.Col("XX_BBB_00_HHZ_ACC")) == 80000);
		HS_CHECK(Load(sparse, 1).abImage == small.abImage && Load(sparse, 8).abImage == small.abImage);
		SetCfg("");
		SetTables("");
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	main
// [機能]	miniSEED の表と計算の試験を実行する
// [引数]	なし
// [戻値]	0:全部成功、1:失敗がある
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int main()
{
	g_dir		= fs::temp_directory_path() / HsTestTempName(u8"hs_mseed_calc_test_");
	g_strCfg	= ToUtf8(g_dir / "cfg");
	std::error_code	ec;
	fs::remove_all(g_dir, ec);
	fs::create_directories(g_dir / "cfg");
	TestTables();
	TestLimits();
	TestEvent();
	TestCalc();
	TestSegments();
	TestMerged();
	TestClip();
	TestAccelerometer();
	TestGrouped();
	fs::remove_all(g_dir, ec);
	std::printf("%d checks, %d failed\n", g_nHsTestCount, g_nHsTestFail);
	return g_nHsTestFail == 0 ? 0 : 1;
}
