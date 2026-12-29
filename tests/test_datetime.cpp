//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	test_datetime.cpp
//	目的		:	日時と経過時間の文字列、時間帯の指定、結果の表の日時の試験
//	作成		:	2026/12/29	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

#include "core/HsAnalTable.h"
#include "core/HsSaveRange.h"
#include "core/HsTableText.h"
#include "lib/HsMeas/HsDateTime.h"
#include "lib/HsMeas/HsReadLine.h"
#include "lib/base/HsNumText.h"
#include "HsTest.h"
#include "HsTestTmd.h"

namespace
{
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Load
	// [機能]	1チャンネルで100点の試験用のデータを読み込み、開始日時を設定する
	// [引数]	mf			: 読み込み先
	//			dir			: 作業用のフォルダー
	//			pszStart	: 開始日時
	//			fRate		: サンプリングの値
	//			nRateType	: サンプリングの単位
	// [戻値]	true:成功
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool Load(CHsDataMF& mf, const std::filesystem::path& dir, const char* pszStart, float fRate = 10.0f,
		int nRateType = HS_TMD_TIME_SEC)
	{
		const std::vector<uint16_t>	data(100, 1);
		if (!HsTestLoadU16(mf, dir, { HsTestInfo("A") }, data, fRate, nRateType))
		{
			return false;
		}
		mf.SetStartTimeText(pszStart);
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Text
	// [機能]	位置の日時が、期待する文字列かを調べる
	// [引数]	mf		: 対象のデータ
	//			nPos	: データ番号
	//			nSub	: 秒未満の桁の指定
	//			pszWant	: 期待する文字列
	// [戻値]	true:同じ
	// [備考]	違えば、作った文字列を出力する
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool Text(const CHsDataMF& mf, int64_t nPos, int nSub, const char* pszWant)
	{
		CHsDateTimeStyle	style;
		style.m_nSubSecond = nSub;
		const CHsString		str	= HsFormatDateTime(mf, nPos, style);
		if (str.Compare(pszWant) != 0)
		{
			std::printf("  pos=%lld sub=%d: %s (want %s)\n", static_cast<long long>(nPos), nSub, str.GetData(), pszWant);
			return false;
		}
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestFormat
	// [機能]	日付の繰り上がり、秒未満の丸め、低い周波数、不正な開始日時を確かめる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestFormat(const std::filesystem::path& dir)
	{
		CHsDataMF	mf;
		// 日、月、年、うるう年の繰り上がり(10Hz)---------------------------------------------------
		HS_CHECK(Load(mf, dir, "2026/12/31-23:59:59"));
		HS_CHECK(Text(mf, 0, 0, "2026/12/31 23:59:59") && Text(mf, 9, 0, "2026/12/31 23:59:59"));
		HS_CHECK(Text(mf, 10, 0, "2027/01/01 00:00:00") && Text(mf, 9, 1, "2026/12/31 23:59:59.9"));
		mf.SetStartTimeText("2028/02/28-23:59:59");
		HS_CHECK(Text(mf, 10, 0, "2028/02/29 00:00:00") && Text(mf, 10 + 864000, 0, "2028/03/01 00:00:00"));
		mf.SetStartTimeText("2100/02/28-23:59:59");
		HS_CHECK(Text(mf, 10, 0, "2100/03/01 00:00:00"));		// 2100年はうるう年でない
		mf.SetStartTimeText("2026/04/30-23:59:59");
		HS_CHECK(Text(mf, 10, 0, "2026/05/01 00:00:00"));
		// 丸めの繰り上がり(3Hz)。桁がなければ切り捨て----------------------------------------------
		HS_CHECK(Load(mf, dir, "2026/12/31-23:59:59", 3.0f));
		HS_CHECK(Text(mf, 2, 0, "2026/12/31 23:59:59") && Text(mf, 2, 1, "2026/12/31 23:59:59.7"));
		HS_CHECK(Text(mf, 2, 3, "2026/12/31 23:59:59.667") && Text(mf, 2, 6, "2026/12/31 23:59:59.666667"));
		HS_CHECK(Load(mf, dir, "2026/12/31-23:59:59", 2000.0f));
		HS_CHECK(Text(mf, 1999, 2, "2027/01/01 00:00:00.00"));
		// 秒未満の自動の桁-------------------------------------------------------------------------
		const int	AUTO	= CHsDateTimeStyle::SUBSEC_AUTO;
		HS_CHECK(Load(mf, dir, "2026/01/01-00:00:00", 100.0f) && Text(mf, 1, AUTO, "2026/01/01 00:00:00.01"));
		HS_CHECK(Load(mf, dir, "2026/01/01-00:00:00", 40.0f) && Text(mf, 1, AUTO, "2026/01/01 00:00:00.025"));
		HS_CHECK(Load(mf, dir, "2026/01/01-00:00:00", 3.0f) && Text(mf, 1, AUTO, "2026/01/01 00:00:00.3"));
		HS_CHECK(Load(mf, dir, "2026/01/01-00:00:00", 1.0f) && Text(mf, 1, AUTO, "2026/01/01 00:00:01"));
		// 低い周波数と、float で表せない周波数-----------------------------------------------------
		HS_CHECK(Load(mf, dir, "2026/01/01-00:00:00", 48.0f, HS_TMD_TIME_DAY));
		HS_CHECK(Text(mf, 1, 0, "2026/01/01 00:30:00") && Text(mf, 48 * 365, 0, "2027/01/01 00:00:00"));
		HS_CHECK(Load(mf, dir, "2026/01/01-00:00:00", 0.1f) && Text(mf, 8640, 0, "2026/01/02 00:00:00"));
		HS_CHECK(Text(mf, 100000000, 6, "2057/09/09 01:46:40.000000"));
		int64_t	nNs	= 0;
		HS_CHECK(HsElapsedNs(100.0f, HS_TMD_TIME_SEC, 51839999, nNs) && nNs == 518399990000000);
		HS_CHECK(HsElapsedNs(1.0f, HS_TMD_TIME_NSEC, 3, nNs) && nNs == 3);
		HS_CHECK(!HsElapsedNs(0.0f, HS_TMD_TIME_SEC, 1, nNs) && !HsElapsedNs(1.0f, HS_TMD_TIME_SEC, -1, nNs));
		HS_CHECK(!HsElapsedNs(1.0f, HS_TMD_TIME_WEEK, int64_t{ 1 } << 62, nNs));
		// 開始日時が正しくなければ空---------------------------------------------------------------
		for (const char* psz : { "", "2026/00/01-00:00:00", "2026/01/00-00:00:00", "2026/02/29-00:00:00", "abc",
			"2026/01/01" })
		{
			mf.SetStartTimeText(psz);
			HS_CHECK(!HsHasDateTime(mf) && Text(mf, 0, 0, ""));
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestStyle
	// [機能]	形式の指定と時間帯の指定の読み方を確かめる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	local の差は PC の設定によるので、範囲だけを確かめる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestStyle(const std::filesystem::path& dir)
	{
		CHsDataMF			mf;
		HS_CHECK(Load(mf, dir, "2026/03/04-15:06:07"));
		CHsDateTimeStyle	style;
		const auto	Is	= [&](const char* pszWant) { return HsFormatDateTime(mf, 0, style).Compare(pszWant) == 0; };
		HS_CHECK(style.SetPattern("YYYY/MM/DD HH:MM:SS") && Is("2026/03/04 15:06:07"));
		HS_CHECK(style.SetPattern("YYYYMMDDHHMMSS") && Is("20260304150607"));
		HS_CHECK(style.SetPattern("DD-MM-YYYY HH時MM分") && Is("04-03-2026 15時06分"));
		HS_CHECK(style.SetPattern("MM:SS %") && Is("06:07 %"));
		HS_CHECK(!style.SetPattern("") && !style.SetPattern("abc") && !style.SetPattern("YYYY\tMM") && Is("06:07 %"));
		HS_CHECK(style.SetStrftime("%y/%#m/%e %I:%M %p") && Is("26/03/ 4 03:06 PM"));
		HS_CHECK(!style.SetStrftime("%B %Y") && !style.SetStrftime("abc") && !style.SetStrftime("%"));
		// 時間帯-----------------------------------------------------------------------------------
		HsTimeZone	zone;
		HS_CHECK(HsParseTimeZone("+09:00", zone) && HsZoneOffsetSec(zone, 0) == 32400);
		HS_CHECK(HsParseTimeZone("-03:30", zone) && HsZoneOffsetSec(zone, 0) == -12600);
		HS_CHECK(HsParseTimeZone("utc", zone) && HsZoneOffsetSec(zone, 0) == 0);
		HS_CHECK(!HsParseTimeZone("9", zone) && !HsParseTimeZone("+9:00", zone) && !HsParseTimeZone("+09:60", zone)
			&& !HsParseTimeZone("+19:00", zone) && !HsParseTimeZone("", zone) && zone.nOffsetMin == 0);
		HS_CHECK(HsParseTimeZone("Local", zone) && zone.bLocal);
		HS_CHECK(std::abs(HsZoneOffsetSec(zone, 1798000000)) <= 18 * 3600);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestTables
	// [機能]	結果の表の日時の列と行、長いデータの時刻の桁を確かめる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestTables(const std::filesystem::path& dir)
	{
		CHsDataMF	mf;
		HS_CHECK(Load(mf, dir, "2026/12/18-21:39:54", 100.0f));
		CHsDateTimeStyle	style;
		const CHsIntArray	all;
		// トレンド表。日時の列は左端の固定列-------------------------------------------------------
		CHsTrendTable	trend(mf, all, false, 50, 100, 10);
		const int		nCols	= trend.GetCols();
		trend.SetDateTime(style);
		HS_CHECK(trend.GetCols() == nCols + 1 && trend.GetFixedCols() == 2);
		HS_CHECK(trend.GetText(1, 0) == "日時" && trend.GetText(1, 1) == "時間");
		HS_CHECK(trend.GetText(3, 0) == "2026/12/18 21:39:54" && trend.GetText(3, 1) == "0");
		// 読み取り表。日時の行は、位置(No.)の次----------------------------------------------------
		CHsReadLine	lines;
		lines.Add(99);
		for (const bool bHorizontal : { true, false })
		{
			CHsReadLineTable	table(mf, lines, false, bHorizontal);
			table.SetDateTime(style);
			const auto	At	= [&](int64_t nRow, int nCol)
			{
				return bHorizontal ? table.GetText(nRow, nCol) : table.GetText(nCol, static_cast<int>(nRow));
			};
			HS_CHECK(At(2, 1) == "位置(日時)" && At(2, 3) == "2026/12/18 21:39:54");
			HS_CHECK(At(3, 1) == "位置(時間)" && At(3, 3) == "0.99");
		}
		// 出さない指定と、開始日時がないデータは、今までの表---------------------------------------
		style.m_bTable = false;
		trend.SetDateTime(style);
		HS_CHECK(trend.GetCols() == nCols && trend.GetText(1, 0) == "時間");
		style.m_bTable = true;
		mf.SetStartTimeText("");
		trend.SetDateTime(style);
		HS_CHECK(trend.GetCols() == nCols);
		// 6桁で区別できない時刻--------------------------------------------------------------------
		HS_CHECK(HsTimeDigits(9999.99, 0.01) == 6 && HsTimeDigits(518399.99, 0.01) == 8);
		HS_CHECK(HsTimeDigits(0.0, 0.01) == 6 && HsTimeDigits(100000.0, 0.0) == 6);
		HS_CHECK(HsFormatG(HsTimeValue(mf, 51839999), HsTimeDigits(518399.99, HsTimeStep(mf))) == "518399.99");
		HS_CHECK(HsFormatG(HsTimeValue(mf, 30), HsTimeDigits(0.3, HsTimeStep(mf))) == "0.3");
		// 保存の範囲の時刻の欄(100Hzで1万秒を超える)---------------------------------------------
		HS_CHECK(HsTestLoadU16(mf, dir, { HsTestInfo("A") }, std::vector<uint16_t>(1100000, 1), 100.0f));
		CHsSaveRange	range;
		range.Reset(mf);
		range.SetRangeMode(mf, EHsRangeMode::DataNum);
		range.SetFrom(mf, "1000001");
		range.SetTo(mf, "1000002");
		HS_CHECK(range.GetFromText(mf, EHsRangeUnit::Time) == "10000.01");
		HS_CHECK(range.GetToText(mf, EHsRangeUnit::Time) == "10000.02");
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	TestDateTime
// [機能]	日時の試験を順に実行する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void TestDateTime()
{
	const std::filesystem::path	dir	= std::filesystem::temp_directory_path() / "hs_test_datetime";
	std::filesystem::create_directories(dir);
	TestFormat(dir);
	TestStyle(dir);
	TestTables(dir);
	std::filesystem::remove_all(dir);
}
