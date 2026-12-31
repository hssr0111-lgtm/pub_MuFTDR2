//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	test_station_table.cpp
//	目的		:	表の読込み(HsStationTable)を確かめる。試験の中で作った表を読むので、サンプルは要らない。
//					引数に real と表のあるフォルダーを付けると、実データの読込時間も測る
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>

#include "import/HsStationTable.h"
#include "HsTest.h"

namespace
{
	namespace fs = std::filesystem;

	// ファイルを作り直して、内容をそのまま書く。戻値は UTF-8 のパス
	std::string WriteText(const fs::path& path, const std::string& str)
	{
		std::ofstream(path, std::ios::binary | std::ios::trunc) << str;
		const std::u8string	u8	= path.u8string();
		return std::string(u8.begin(), u8.end());
	}

	// 日時をマイクロ秒にする。読めなければ -1
	int64_t Time(const char* psz)
	{
		int64_t	n	= 0;
		return HsParseIsoTime(psz, -1, n) ? n : -1;
	}

	// 調べるチャンネルを足す
	void Add(CHsArray<SHsChannelQuery>& a, const char* net, const char* sta, const char* loc, const char* cha,
		const char* time)
	{
		a.Add({ net, sta, loc, cha, Time(time) });
	}

	// チャンネルの表の1行。区切りは '\t'
	std::string Row(const char* key, const char* sensor, const char* sens, const char* start, const char* end)
	{
		return std::string(key) + "\t35.5\t139.25\t12.5\t100\t90\t-5\t" + sensor + "\t" + sens + "\t0.2\tM/S\t100.0\t"
			+ start + "\t" + end + "\n";
	}

	// 日時の読み方
	void TestTime()
	{
		// 1970/01/01 は、1601/01/01 から 11644473600 秒
		HS_CHECK(Time("1970-01-01T00:00:00") == 11644473600LL * 1000000);
		HS_CHECK(Time("1601-01-01T00:00:00.000001Z") == 1);
		HS_CHECK(Time("1970-01-01T00:00:01.5") == 11644473601LL * 1000000 + 500000);
		HS_CHECK(Time("2011-03-11T05:46:24.120") == (11644473600LL + 1299822384LL) * 1000000 + 120000);
		HS_CHECK(Time("2024-02-29T00:00:00.1234567Z") == (11644473600LL + 1709164800LL) * 1000000 + 123456);
		HS_CHECK(Time("2000-12-31T23:59:59.9999") == Time("2001-01-01T00:00:00") - 100);
		HS_CHECK(Time("2000-01-01T00:00:00.") == Time("2000-01-01T00:00:00"));
		for (const char* psz : { "", "2000-01-01", "2000-13-01T00:00:00", "2001-02-29T00:00:00", "2000-01-01 00:00:00",
			"2000-01-01T24:00:00", "1600-01-01T00:00:00", "2000-01-01T00:00:00+09:00", "2000-01-01T00:00:00.1a",
			"20x0-01-01T00:00:00" })
		{
			HS_CHECK(Time(psz) == -1);
		}
	}

	// 単位の表記
	void TestUnit()
	{
		const char*	aPair[][2]	=
		{
			{ "M/S", "m/s" }, { "m/s", "m/s" }, { "M/S**2", "m/s2" }, { "m/s^2", "m/s2" }, { "m/s**2", "m/s2" },
			{ "M/S/S", "m/s2" }, { "M", "m" }, { "PA", "Pa" }, { "pA", "pA" }, { "NM/S", "nm/s" }, { "COUNTS", "count" },
			{ "celsius", "degC" }, { "\xC2\xB0" "C", "degC" }, { "S", "S" }, { "C", "C" }, { "", "" },
			{ "mV/km", "mV/km" }, { " m/s ", "m/s" },
		};
		for (const auto& pair : aPair)
		{
			HS_CHECK(HsNormalizeUnit(pair[0]) == pair[1]);
		}
		HS_CHECK(HsNormalizeUnit(nullptr) == "");
	}

	// チャンネルの表
	void TestChannels(const fs::path& dir)
	{
		std::string	str	= "\xEF\xBB\xBF#Network \t Station \t Location \t Channel \t Latitude\n";
		str += Row("IU\tMAJO\t00\tBHZ", "old", "1.0E9", "2000-01-01T00:00:00", "2010-01-01T00:00:00");
		str += Row("IU\tMAJO\t00\tBHZ", "new", "-2.5E9", "2010-01-01T00:00:00.0000", "");
		str += Row("IU\tMAJO\t10\tBHZ", "loc10", "3", "2000-01-01T00:00:00", "");
		str += Row("JP\tAAA\t\tBHZ", "empty", "", "2000-01-01T00:00:00", "2500-12-31T23:59:59Z");
		str += Row("JP\tBBB\t--\tBHZ", "dash", "abc", "2000-01-01T00:00:00", "");
		// 計測器名の中の区切り
		str += Row("NV\tNCBC\tZ1\tMKA", "\tRBR Concerto\tAPT", "2.5E7", "2000-01-01T00:00:00", "");
		// '|' の区切りと CRLF、項目の前後の空白
		str += " GE | STU | | BHN | 48.7 | 9.2 | 360 | 0 | 0 | 0 | STS-2 | 6e8 | 1 | m/s**2 | 20 | 2001-02-03T04:05:06 | \r\n";
		// 壊れた行: 項目の不足、開始が日時でない、終了が日時でない、NUL を含む
		str += "JP\tBAD\t\tBHZ\t35\t139\n";
		str += Row("JP\tBAD\t\tBHZ", "x", "1", "yesterday", "");
		str += Row("JP\tBAD\t\tBHZ", "x", "1", "2000-01-01T00:00:00", "never");
		std::string	nul	= Row("JP\tBAD\t\tBHZ", "x@y", "1", "2000-01-01T00:00:00", "");
		nul[nul.find('@')] = '\0';
		str += nul;
		// 長すぎる行と、項目の多すぎる行
		str += Row("JP\tBAD\t\tBHZ", std::string(70000, 'a').c_str(), "1", "2000-01-01T00:00:00", "");
		str += Row("JP\tBAD\t\tBHZ", std::string(100, '\t').c_str(), "1", "2000-01-01T00:00:00", "");
		// 最後の行は改行なし
		std::string	last	= Row("ZZ\tLAST\t\tHHZ", "last", "5", "2000-01-01T00:00:00", "");
		last.pop_back();
		str += last;
		const std::string	strPath	= WriteText(dir / "channels.tsv", str);

		CHsArray<SHsChannelQuery>	q;
		Add(q, "IU", "MAJO", "00", "BHZ", "2005-06-01T00:00:00");		// 0
		Add(q, "IU", "MAJO", "00", "BHZ", "2010-01-01T00:00:00");		// 1
		Add(q, "IU", "MAJO", "00", "BHZ", "1999-01-01T00:00:00");		// 2
		Add(q, "IU", "MAJO", "10", "BHZ", "2011-01-01T00:00:00");		// 3
		Add(q, "JP", "AAA", "--", "BHZ", "2011-01-01T00:00:00");		// 4
		Add(q, "JP", "BBB", "", "BHZ", "2011-01-01T00:00:00");			// 5
		Add(q, "NV", "NCBC", "Z1", "MKA", "2011-01-01T00:00:00");		// 6
		Add(q, "GE", "STU", "", "BHN", "2011-01-01T00:00:00");			// 7
		Add(q, "JP", "BAD", "", "BHZ", "2011-01-01T00:00:00");			// 8
		Add(q, "ZZ", "LAST", "", "HHZ", "2011-01-01T00:00:00");			// 9
		Add(q, "IU", "MAJO", "00", "BHE", "2011-01-01T00:00:00");		// 10
		Add(q, "IU", "MAJO", "00", "BHZ", "2010-01-01T00:00:00");		// 11 (1 と同じもの)
		CHsArray<SHsChannelMeta>	m;
		HS_CHECK(HsReadChannelTable(strPath.c_str(), q, m));
		HS_CHECK(m.GetSize() == q.GetSize());
		HS_CHECK(m[0].bFound && m[0].strSensor == "old" && m[0].dSens == 1.0e9 && m[0].nEndUs == Time("2010-01-01T00:00:00"));
		HS_CHECK(m[0].dLat == 35.5 && m[0].dLon == 139.25 && m[0].dElev == 12.5 && m[0].dDepth == 100.0);
		HS_CHECK(m[0].dAzimuth == 90.0 && m[0].dDip == -5.0 && m[0].dSensFreq == 0.2 && m[0].strUnit == "M/S");
		HS_CHECK(m[0].nStartUs == Time("2000-01-01T00:00:00"));
		// 終了の時刻は含まない
		HS_CHECK(m[1].bFound && m[1].strSensor == "new" && m[1].dSens == -2.5e9 && m[1].nEndUs == HS_TIME_OPEN);
		HS_CHECK(!m[2].bFound);
		HS_CHECK(m[3].bFound && m[3].strSensor == "loc10");
		HS_CHECK(m[4].bFound && m[4].strSensor == "empty" && std::isnan(m[4].dSens));
		HS_CHECK(m[5].bFound && m[5].strSensor == "dash" && std::isnan(m[5].dSens));
		HS_CHECK(m[6].bFound && m[6].strSensor == "RBR Concerto APT" && m[6].dSens == 2.5e7 && m[6].dLat == 35.5);
		HS_CHECK(m[7].bFound && m[7].strSensor == "STS-2" && m[7].dSens == 6.0e8 && m[7].strUnit == "m/s**2");
		HS_CHECK(m[7].dLat == 48.7 && m[7].nEndUs == HS_TIME_OPEN);
		HS_CHECK(!m[8].bFound);
		HS_CHECK(m[9].bFound && m[9].strSensor == "last");
		HS_CHECK(!m[10].bFound);
		HS_CHECK(m[11].bFound && m[11].strSensor == "new");

		// 調べるものがない、ファイルがない
		CHsArray<SHsChannelQuery>	none;
		HS_CHECK(HsReadChannelTable(strPath.c_str(), none, m) && m.IsEmpty());
		HS_CHECK(!HsReadChannelTable((strPath + ".none").c_str(), q, m));
		HS_CHECK(HsReadChannelTable(WriteText(dir / "empty.tsv", "").c_str(), q, m) && !m[0].bFound);
	}

	// 塊の境目をまたぐ大きい表。スレッド数を変えても同じ
	void TestBlocks(const fs::path& dir)
	{
		constexpr int	ROWS	= 200000;		// 約 20MB
		std::string		str		= "#header\n";
		for (int i = 0; i < ROWS; ++i)
		{
			const std::string	key	= "XX\tS" + std::to_string(i) + "\t\tBHZ";
			str += Row(key.c_str(), "sensor name to make the line long enough", std::to_string(i + 1).c_str(),
				"2000-01-01T00:00:00.0000", "2030-01-01T00:00:00.0000");
		}
		const std::string			strPath	= WriteText(dir / "large.tsv", str);
		CHsArray<SHsChannelQuery>	q;
		for (int i = 0; i < ROWS; i += 7)
		{
			Add(q, "XX", ("S" + std::to_string(i)).c_str(), "", "BHZ", "2020-01-01T00:00:00");
		}
		for (const int nThreads : { 1, 3, 0 })
		{
			CHsArray<SHsChannelMeta>	m;
			HS_CHECK(HsReadChannelTable(strPath.c_str(), q, m, nThreads));
			bool	bAll	= m.GetSize() == q.GetSize();
			for (int64_t i = 0; bAll && i < m.GetSize(); ++i)
			{
				bAll = m[i].bFound && m[i].dSens == static_cast<double>(i * 7 + 1);
			}
			HS_CHECK(bAll);
		}
		// 全部の行を順に調べる。塊の境目の行も抜けない
		CHsArray<SHsChannelQuery>	all;
		for (int i = 0; i < ROWS; ++i)
		{
			Add(all, "XX", ("S" + std::to_string(i)).c_str(), "", "BHZ", "2020-01-01T00:00:00");
		}
		CHsArray<SHsChannelMeta>	m;
		HS_CHECK(HsReadChannelTable(strPath.c_str(), all, m));
		int64_t	nFound	= 0;
		for (int64_t i = 0; i < m.GetSize(); ++i)
		{
			nFound += m[i].bFound ? 1 : 0;
		}
		HS_CHECK(nFound == ROWS);
	}

	// 観測点の表
	void TestStations(const fs::path& dir)
	{
		const std::string	strPath	= WriteText(dir / "stations.tsv",
			"#Network \t Station \t Latitude \t Longitude \t Elevation \t SiteName \t StartTime \t EndTime \n"
			"IU\tMAJO\t36.5\t138.2\t405\tMatsushiro, Japan\t1990-01-01T00:00:00\t2000-01-01T00:00:00\n"
			"IU\tMAJO\t36.54\t138.21\t406\tMatsushiro\t2000-01-01T00:00:00\t\n"
			"JP|JTM|41.0|140.9|10|Tab\there|2000-01-01T00:00:00|\n"
			"JP|BAD|41.0|140.9|10|x|\n"
			"IU\tMAJO\n");
		CHsArray<SHsStationQuery>	q;
		q.Add({ "IU", "MAJO", Time("1995-01-01T00:00:00") });
		q.Add({ "IU", "MAJO", Time("2011-03-11T00:00:00") });
		q.Add({ "JP", "JTM", Time("2011-03-11T00:00:00") });
		q.Add({ "JP", "BAD", Time("2011-03-11T00:00:00") });
		q.Add({ "IU", "MAJ", Time("2011-03-11T00:00:00") });
		CHsArray<SHsStationMeta>	m;
		HS_CHECK(HsReadStationTable(strPath.c_str(), q, m));
		HS_CHECK(m.GetSize() == 5);
		HS_CHECK(m[0].bFound && m[0].strName == "Matsushiro, Japan" && m[0].dLat == 36.5 && m[0].dElev == 405.0);
		HS_CHECK(m[1].bFound && m[1].strName == "Matsushiro" && m[1].dLon == 138.21);
		HS_CHECK(m[2].bFound && m[2].strName == "Tab here");
		HS_CHECK(!m[3].bFound);
		HS_CHECK(!m[4].bFound);
	}

	// イベントの表
	void TestEvents(const fs::path& dir)
	{
		const std::string	strPath	= WriteText(dir / "events.tsv",
			"#EventID|Time|Latitude|Longitude|Depth/km|Author|Catalog|Contributor|ContributorID|MagType|Magnitude|MagAuthor|EventLocationName\r\n"
			"a|2011-03-09T02:45:20|38.4|142.8|32|us|official|official|a|mww|7.3|official|foreshock\r\n"
			"official20110311054624120_30|2011-03-11T05:46:24.120|38.297|142.373|29|us|official|official|official20110311054624120_30|mww|9.1|official|2011 Great Tohoku Earthquake, Japan\r\n"
			"b|2011-03-11T06:15:40|36.3|141.1|43|us|official|official|b|mww|7.9|official|aftershock\r\n"
			"c|2011-03-11T06:25:00|36.3|141.1||us|official|official|c||7.9||second\r\n"
			"d|2011-03-11T07:00:00|36.3|141.1|43|us|official|official|d|mww||official|no magnitude\r\n"
			"e|broken|36.3|141.1|43|us|official|official|e|mww|9.9|official|bad time\r\n");
		SHsEvent	ev;
		bool		bFound	= false;
		HS_CHECK(HsReadEventTable(strPath.c_str(), Time("2011-03-11T05:00:00"), Time("2011-03-11T08:00:00"), ev, bFound));
		HS_CHECK(bFound && ev.dMag == 9.1 && ev.strName == "2011 Great Tohoku Earthquake, Japan");
		HS_CHECK(ev.dLat == 38.297 && ev.dLon == 142.373 && ev.dDepth == 29.0);
		HS_CHECK(ev.strTime == "2011-03-11T05:46:24.120" && ev.nTimeUs == Time("2011-03-11T05:46:24.12"));
		// 同じ大きさは先の行。両端の時刻は含む
		HS_CHECK(HsReadEventTable(strPath.c_str(), Time("2011-03-11T06:15:40"), Time("2011-03-11T07:00:00"), ev, bFound));
		HS_CHECK(bFound && ev.strName == "aftershock");
		HS_CHECK(HsReadEventTable(strPath.c_str(), Time("2011-03-11T06:25:00"), Time("2011-03-11T06:25:00"), ev, bFound));
		HS_CHECK(bFound && ev.strName == "second" && std::isnan(ev.dDepth));
		HS_CHECK(HsReadEventTable(strPath.c_str(), Time("2012-01-01T00:00:00"), Time("2013-01-01T00:00:00"), ev, bFound));
		HS_CHECK(!bFound && ev.strName == "");
		HS_CHECK(!HsReadEventTable((strPath + ".none").c_str(), 0, 1, ev, bFound));
	}

	// でたらめなバイト列でも落ちない
	void TestRandom(const fs::path& dir)
	{
		const char	szChars[]	= "\t|\n\r#-.:TZ0123456789eE+ IUMAJOBHZ\0\xff";
		uint32_t	x			= 1;
		CHsArray<SHsChannelQuery>	qc;
		Add(qc, "IU", "MAJO", "", "BHZ", "2011-01-01T00:00:00");
		Add(qc, "", "", "", "", "2011-01-01T00:00:00");
		CHsArray<SHsStationQuery>	qs;
		qs.Add({ "IU", "MAJO", Time("2011-01-01T00:00:00") });
		qs.Add({ "", "", 0 });
		for (int nTry = 0; nTry < 200; ++nTry)
		{
			std::string	str;
			for (int i = 0; i < 4000; ++i)
			{
				x = x * 1103515245u + 12345u;
				if ((x >> 16) % 50 == 0)
				{
					str += "\nIU\tMAJO\t\tBHZ\t";
				}
				else if ((x >> 16) % 90 == 0)
				{
					str += "\t2000-01-01T00:00:00\t";
				}
				else
				{
					str += szChars[(x >> 8) % (sizeof(szChars) - 1)];
				}
			}
			const std::string			strPath	= WriteText(dir / "random.tsv", str);
			CHsArray<SHsChannelMeta>	mc;
			CHsArray<SHsStationMeta>	ms;
			SHsEvent					ev;
			bool						bFound	= false;
			HS_CHECK(HsReadChannelTable(strPath.c_str(), qc, mc));
			HS_CHECK(HsReadStationTable(strPath.c_str(), qs, ms));
			HS_CHECK(HsReadEventTable(strPath.c_str(), 0, HS_TIME_OPEN, ev, bFound));
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Bench
	// [機能]	実データの表の読込時間を測る
	// [引数]	dir	: earthscope_channels.tsv と earthscope_stations.tsv のあるフォルダー
	// [戻値]	なし
	// [備考]	先頭から一定の間隔で選んだ行のチャンネルを調べて、全部見つかることも確かめる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Bench(const fs::path& dir)
	{
		// 調べるチャンネルを表から選ぶ-------------------------------------------------------------
		CHsArray<SHsChannelQuery>	qc;
		CHsArray<SHsStationQuery>	qs;
		std::ifstream				file(dir / "earthscope_channels.tsv", std::ios::binary);
		std::string					line;
		for (int i = 0; std::getline(file, line); ++i)
		{
			if (i % 10000 != 1)
			{
				continue;
			}
			std::string	a[4];
			size_t		nTop	= 0;
			for (std::string& s : a)
			{
				const size_t	nEnd	= line.find('\t', nTop);
				s		= line.substr(nTop, nEnd - nTop);
				nTop	= nEnd + 1;
			}
			std::string	start	= line.substr(line.rfind('\t', line.rfind('\t') - 1) + 1);
			start = start.substr(0, start.find('\t'));
			const int64_t	nTime	= Time(start.c_str());
			qc.Add({ a[0].c_str(), a[1].c_str(), a[2].c_str(), a[3].c_str(), nTime });
			qs.Add({ a[0].c_str(), a[1].c_str(), nTime });
		}
		const auto	Utf8	= [](const fs::path& p)
		{
			const std::u8string	u8	= p.u8string();
			return std::string(u8.begin(), u8.end());
		};
		// 読込み-----------------------------------------------------------------------------------
		for (const int nThreads : { 1, 0, 0, 0 })
		{
			CHsArray<SHsChannelMeta>	mc;
			CHsArray<SHsStationMeta>	ms;
			const auto	t0	= std::chrono::steady_clock::now();
			HS_CHECK(HsReadChannelTable(Utf8(dir / "earthscope_channels.tsv").c_str(), qc, mc, nThreads));
			const auto	t1	= std::chrono::steady_clock::now();
			HS_CHECK(HsReadStationTable(Utf8(dir / "earthscope_stations.tsv").c_str(), qs, ms, nThreads));
			const auto	t2	= std::chrono::steady_clock::now();
			int64_t	nChannel	= 0;
			int64_t	nStation	= 0;
			for (int64_t i = 0; i < mc.GetSize(); ++i)
			{
				nChannel += mc[i].bFound ? 1 : 0;
			}
			for (int64_t i = 0; i < ms.GetSize(); ++i)
			{
				nStation += ms[i].bFound ? 1 : 0;
			}
			std::printf("threads=%d : channels %.3f s (%lld/%lld), stations %.3f s (%lld/%lld)\n", nThreads,
				std::chrono::duration<double>(t1 - t0).count(), static_cast<long long>(nChannel),
				static_cast<long long>(qc.GetSize()), std::chrono::duration<double>(t2 - t1).count(),
				static_cast<long long>(nStation), static_cast<long long>(qs.GetSize()));
		}
	}
}

// 引数に real と表のフォルダーを付けると、実データの読込時間も測る
int main(int argc, char** argv)
{
	const fs::path	dir	= fs::temp_directory_path() / HsTestTempName(u8"hs_station_table_");
	fs::create_directories(dir);
	TestTime();
	TestUnit();
	TestChannels(dir);
	TestBlocks(dir);
	TestStations(dir);
	TestEvents(dir);
	TestRandom(dir);
	std::error_code	ec;
	fs::remove_all(dir, ec);
	if (argc > 2 && std::strcmp(argv[1], "real") == 0)
	{
		Bench(argv[2]);
	}
	std::printf("%d checks, %d failed\n", g_nHsTestCount, g_nHsTestFail);
	return g_nHsTestFail == 0 ? 0 : 1;
}
