//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	test_chart.cpp
//	目的		:	時間とデータ番号の変換、チャンネルの割当、オートスケールの試験
//	作成		:	2026/12/22	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cfloat>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <limits>
#include <string>
#include <vector>

#include "core/HsChartScale.h"
#include "lib/HsMeas/HsLineChartCfg.h"
#include "HsTest.h"
#include "HsTestTmd.h"

namespace
{
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Near
	// [機能]	2つの実数が相対誤差 1e-9 以内で等しいかを調べる
	// [引数]	a	: 比べる値
	//			b	: 期待値
	// [戻値]	true:等しいとみなす
	// [備考]	b の絶対値が1より小さいときは、絶対誤差 1e-9
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool Near(double a, double b)
	{
		return std::fabs(a - b) <= 1.0e-9 * std::max(1.0, std::fabs(b));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestTime
	// [機能]	時間とデータ番号の変換と、時間の単位を確かめる
	// [引数]	dir	: 一時ファイルを作るフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestTime(const std::filesystem::path& dir)
	{
		// 10Hz、101ステップ
		CHsDataMF	mf;
		// データ番号から時間への変換(表示方法ごと)-------------------------------------------------
		HS_CHECK(HsTestLoadU16(mf, dir, { HsTestInfo("A") }, std::vector<uint16_t>(101, 0)));
		HS_CHECK(Near(mf.GetTime(HS_TIME_MODE_PERCENT, 50), 50.0));
		HS_CHECK(Near(mf.GetTime(HS_TIME_MODE_PERCENT, 101), 100.0));
		HS_CHECK(Near(mf.GetTime(HS_TIME_MODE_DATANUM, 7), 7.0));
		HS_CHECK(Near(mf.GetTime(HS_TIME_MODE_DEFAULT, 50), 5.0));
		HS_CHECK(Near(mf.GetTime(HS_TMD_TIME_MSEC, 5), 500.0));
		HS_CHECK(Near(mf.GetTime(HS_TMD_TIME_MIN, 60), 0.1));
		// 時間からデータ番号への変換。範囲外と非数は端に丸める-------------------------------------
		HS_CHECK(mf.GetPos(HS_TIME_MODE_PERCENT, 50.0) == 50);		// 101 × 50% を切り捨て
		HS_CHECK(mf.GetPos(HS_TIME_MODE_PERCENT, 100.0) == 101);
		HS_CHECK(mf.GetPos(HS_TIME_MODE_DATANUM, 3.9) == 3);
		HS_CHECK(mf.GetPos(HS_TIME_MODE_DEFAULT, 5.0) == 50);
		HS_CHECK(mf.GetPos(HS_TMD_TIME_MSEC, 500.0) == 5);
		HS_CHECK(mf.GetPos(HS_TMD_TIME_MIN, 0.1) == 60);
		HS_CHECK(mf.GetPos(HS_TMD_TIME_SEC, -1.0) == 0);
		HS_CHECK(mf.GetPos(HS_TMD_TIME_SEC, 1.0e300) == 101);
		HS_CHECK(mf.GetPos(HS_TMD_TIME_SEC, std::numeric_limits<double>::quiet_NaN()) == 0);
		// 単位と、空のデータ-----------------------------------------------------------------------
		HS_CHECK(mf.GetTimeUnit(HS_TIME_MODE_DEFAULT) == "sec.");
		HS_CHECK(mf.GetTimeUnit(HS_TIME_MODE_PERCENT) == "%");
		const CHsDataMF	empty;
		HS_CHECK(empty.GetTime(HS_TIME_MODE_PERCENT, 5) == 0.0);
		HS_CHECK(empty.GetPos(HS_TMD_TIME_SEC, 5.0) == 0);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestAssign
	// [機能]	表示の設定へのチャンネルの割当と、目盛の範囲の固定を確かめる
	// [引数]	dir	: 一時ファイルを作るフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestAssign(const std::filesystem::path& dir)
	{
		CHsDataMF	mf;
		HS_CHECK(HsTestLoadU16(mf, dir, { HsTestInfo("P1", -5.0f, 5.0f), HsTestInfo("T2", 0.0f, 200.0f) },
			std::vector<uint16_t>(2 * 11, 0)));
		// 初期の設定-------------------------------------------------------------------------------
		CHsLineChartCfgArray	cfg;
		HS_CHECK(cfg.GetSize() == HS_CHART_SERIES + 1);
		HS_CHECK(cfg[1].m_bDisp && cfg[4].m_bDisp && !cfg[5].m_bDisp);
		HS_CHECK(cfg[9].m_dwColor == cfg[1].m_dwColor);
		// タグによる割当---------------------------------------------------------------------------
		cfg[1].m_strTag	= "t2";			// タグで探す。大文字と小文字は区別しない
		cfg[2].m_strTag	= "NONE";		// なければ番号のまま
		cfg.AssignChannels(mf);
		HS_CHECK(cfg[1].m_nChannel == 1);
		HS_CHECK(cfg[1].m_dFrom == 0.0 && cfg[1].m_dTo == 200.0 && cfg[1].m_dTick == 20.0);
		HS_CHECK(cfg[2].m_nChannel == 1);
		HS_CHECK(cfg[3].m_nChannel == 2);		// 範囲外は番号を保つ
		HS_CHECK(cfg[HS_CHART_X].m_dFrom == 0.0 && cfg[HS_CHART_X].m_dTo == 100.0);

		// 範囲を固定した後の割当-------------------------------------------------------------------
		cfg.m_bLockScale			= true;		// 範囲を決めた後は変えない
		cfg[1].m_dTo				= 50.0;
		cfg[HS_CHART_X].m_dFrom		= 20.0;
		cfg[HS_CHART_X].m_dTo		= 150.0;
		cfg.AssignChannels(mf);
		HS_CHECK(cfg[1].m_dTo == 50.0);
		HS_CHECK(cfg[HS_CHART_X].m_dTo == 100.0 && cfg[HS_CHART_X].m_dFrom == 0.0);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CheckRange
	// [機能]	CalcAutoRange の結果が期待値と一致することを確かめる
	// [引数]	dMin		: データの最小値
	//			dMax		: データの最大値
	//			dWantFrom	: 期待する下限
	//			dWantTo		: 期待する上限
	//			dWantTick	: 期待する目盛りの間隔
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void CheckRange(double dMin, double dMax, double dWantFrom, double dWantTo, double dWantTick)
	{
		// きりのよい値は、端数がないことまで確かめる
		double	dFrom = 0.0, dTo = 0.0, dTick = 0.0;
		HS_CHECK(CHsLineChartCfgArray::CalcAutoRange(dMin, dMax, dFrom, dTo, dTick));
		HS_CHECK(dFrom == dWantFrom);
		HS_CHECK(dTo == dWantTo);
		HS_CHECK(dTick == dWantTick);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestAutoScale
	// [機能]	オートスケールの範囲の計算と、表示の設定への反映を確かめる
	// [引数]	dir	: 一時ファイルを作るフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestAutoScale(const std::filesystem::path& dir)
	{
		// きりのよい範囲と間隔---------------------------------------------------------------------
		CheckRange(10.0, 100.0, 10.0, 100.0, 10.0);
		CheckRange(-10.0, 10.0, -10.0, 10.0, 2.0);
		CheckRange(-100.0, -10.0, -100.0, -10.0, 10.0);
		CheckRange(3.0, 97.0, 0.0, 100.0, 10.0);
		CheckRange(0.0, 65535.0, 0.0, 70000.0, 10000.0);
		CheckRange(0.12, 0.31, 0.12, 0.32, 0.02);
		CheckRange(-0.03, 0.27, -0.05, 0.3, 0.05);
		CheckRange(-40812345.0, 47123456.0, -50000000.0, 50000000.0, 10000000.0);
		CheckRange(1013.21, 1013.74, 1013.2, 1013.8, 0.1);
		// float の換算の端数では広げない-----------------------------------------------------------
		CheckRange(0.0, static_cast<double>(0.1f), 0.0, 0.1, 0.01);
		CheckRange(static_cast<double>(-0.7f), static_cast<double>(100.1f), -20.0, 120.0, 20.0);
		// 幅のないデータは、前後に1目盛りずつ広げる------------------------------------------------
		CheckRange(0.0, 0.0, -1.0, 1.0, 1.0);
		CheckRange(-5.0, -5.0, -5.5, -4.5, 0.5);
		CheckRange(10.0, 10.0, 9.0, 11.0, 1.0);

		// どの組合せでも終わる---------------------------------------------------------------------
		const double	adValue[]	= { -DBL_MAX, -FLT_MAX, -1.0e9, -1234.5, -100.0, -11.0, -1.0, -1.0e-7, -4.9e-324, 0.0,
			4.9e-324, 1.0e-7, 0.3, 1.0, 9.96, 100.0, 1234.5, 1.0e9, FLT_MAX, DBL_MAX };
		for (const double dMin : adValue)
		{
			for (const double dMax : adValue)
			{
				double	dFrom = 0.0, dTo = 1.0, dTick = 1.0;
				const bool	bOk	= CHsLineChartCfgArray::CalcAutoRange(dMin, dMax, dFrom, dTo, dTick);
				HS_CHECK(bOk == (dMin <= dMax));
				HS_CHECK(std::isfinite(dFrom) && std::isfinite(dTo) && std::isfinite(dTick));
				HS_CHECK(dFrom < dTo && dTick > 0.0);
				HS_CHECK(!bOk || (dFrom <= dMin + dTick * 0.001 && dTo >= dMax - dTick * 0.001));
			}
		}
		// データの全体を含み、目盛りは 10 個以下。余りは両側とも1目盛り未満-------------------------
		for (int i = -300; i <= 300; ++i)
		{
			for (int j = 0; j <= 40; ++j)
			{
				const double	dMin	= i * 0.37;
				const double	dMax	= dMin + j * j * 0.21;
				double			dFrom	= 0.0, dTo = 0.0, dTick = 0.0;
				HS_CHECK(CHsLineChartCfgArray::CalcAutoRange(dMin, dMax, dFrom, dTo, dTick));
				const double	dMargin	= dTick * 0.001;
				HS_CHECK(dFrom <= dMin + dMargin && dTo >= dMax - dMargin);
				HS_CHECK(dTo - dFrom <= dTick * 10.001);
				HS_CHECK(dFrom >= dMin - dTick * 1.001 && dTo <= dMax + dTick * 1.001);
			}
		}
		// 非数は使わない。間隔の下限---------------------------------------------------------------
		double	dFrom = 1.0, dTo = 2.0, dTick = 3.0;
		HS_CHECK(!CHsLineChartCfgArray::CalcAutoRange(std::nan(""), 1.0, dFrom, dTo, dTick));
		HS_CHECK(dFrom == 1.0 && dTo == 2.0 && dTick == 3.0);
		HS_CHECK(CHsLineChartCfgArray::CalcAutoRange(0.0, 3.0, dFrom, dTo, dTick, 1.0) && dTo == 3.0 && dTick == 1.0);

		// データからのオートスケール。対象の範囲---------------------------------------------------
		CHsDataMF				mf;
		std::vector<uint16_t>	data(100, 10);
		data[50]	= 100;
		HS_CHECK(HsTestLoadU16(mf, dir, { HsTestInfo("A") }, data));
		CHsLineChartCfgArray	cfg;
		cfg.AssignChannels(mf);
		HS_CHECK(HsAutoScale(cfg, mf, 0, 99));
		HS_CHECK(cfg[1].m_dFrom == 10.0 && cfg[1].m_dTo == 100.0 && cfg[1].m_dTick == 10.0);
		HS_CHECK(HsAutoScale(cfg, mf, 0, 50));			// 終わりの位置は含まない
		HS_CHECK(cfg[1].m_dFrom == 9.0 && cfg[1].m_dTo == 11.0 && cfg[1].m_dTick == 1.0);
		HS_CHECK(HsAutoScale(cfg, mf, 0, 51));
		HS_CHECK(cfg[1].m_dTo == 100.0);

		// 系列を選ぶ場合は、表示していない系列も対象-----------------------------------------------
		bool	abSelect[HS_CHART_SERIES]	= {};
		cfg[1].m_bDisp	= false;
		cfg[1].m_dTo	= 1.0;
		HS_CHECK(!HsAutoScale(cfg, mf, 0, 99, abSelect));
		abSelect[0]		= true;
		HS_CHECK(HsAutoScale(cfg, mf, 0, 99, abSelect));
		HS_CHECK(cfg[1].m_dTo == 100.0);
		cfg[1].m_bDisp	= true;
		HS_CHECK(!HsAutoScale(cfg, mf, 0, 0));

		// 有効範囲の端と等しい値は含まない---------------------------------------------------------
		HSS_TMD_DATAINFO	limit	= HsTestInfo("L");
		limit.fMinLimit	= 10.0f;
		limit.fMaxLimit	= 200.0f;
		HS_CHECK(HsTestLoadU16(mf, dir, { limit }, data));
		cfg.AssignChannels(mf);
		HS_CHECK(HsAutoScale(cfg, mf, 0, 99));
		HS_CHECK(cfg[1].m_dFrom == 90.0 && cfg[1].m_dTo == 110.0 && cfg[1].m_dTick == 10.0);

		// 読込の直後の軸と、凡例の桁---------------------------------------------------------------
		const auto	Initial	= [&](float fZero, float fFull, int nDigit)
		{
			HSS_TMD_DATAINFO	range	= HsTestInfo("R", fZero, fFull);
			range.cDigit = static_cast<int8_t>(nDigit);
			HS_CHECK(HsTestLoadU16(mf, dir, { range }, data));
			cfg.AssignChannels(mf);
		};
		Initial(0.0f, 65535.0f, 1);
		HS_CHECK(cfg[1].m_dFrom == 0.0 && cfg[1].m_dTo == 70000.0 && cfg[1].m_dTick == 10000.0);
		Initial(100.0f, 0.0f, 1);			// 上下が逆のチャンネル
		HS_CHECK(cfg[1].m_dFrom == 100.0 && cfg[1].m_dTo == 0.0 && cfg[1].m_dTick == 10.0);
		Initial(0.0f, 1.0f, 0);				// 桁で表せない間隔にはしない
		HS_CHECK(cfg[1].m_dTo == 1.0 && cfg[1].m_dTick == 1.0 && cfg[1].m_nDigit == 0);
		CHsLineChartCfg	fit;
		HS_CHECK(fit.FitRange(0.0, 0.3, 1) && fit.m_dTick == 0.05 && fit.m_nDigit == 2);
		HS_CHECK(fit.FitRange(0.0, 0.3, -1) && fit.m_nDigit == -1);
		HS_CHECK(fit.FitRange(0.0, 30.0, 1) && fit.m_dTick == 5.0 && fit.m_nDigit == 1);

		// 有効な値がなければ失敗-------------------------------------------------------------------
		HSS_TMD_DATAINFO	info	= HsTestInfo("B");
		info.fMinLimit	= 1000.0f;				// すべて無効
		info.fMaxLimit	= 2000.0f;
		HS_CHECK(HsTestLoadU16(mf, dir, { info }, data));
		HS_CHECK(!HsAutoScale(cfg, mf, 0, 99));
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	TestChart
// [機能]	グラフの設定の試験をすべて実行する
// [引数]	なし
// [戻値]	なし
// [備考]	一時フォルダーを作り、終わったら消す
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void TestChart()
{
	const std::filesystem::path	dir	= std::filesystem::temp_directory_path() / HsTestTempName(u8"HS試験_chart_");
	std::filesystem::create_directories(dir);
	TestTime(dir);
	TestAssign(dir);
	TestAutoScale(dir);
	std::filesystem::remove_all(dir);
}
