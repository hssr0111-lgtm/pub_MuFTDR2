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
		HS_CHECK(cfg[1].m_dFrom == 0.0 && cfg[1].m_dTo == 200.0 && cfg[1].m_dTick == 200.0);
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
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void CheckRange(double dMin, double dMax, double dWantFrom, double dWantTo)
	{
		double	dFrom = 0.0, dTo = 0.0;
		HS_CHECK(CHsLineChartCfgArray::CalcAutoRange(dMin, dMax, dFrom, dTo));
		HS_CHECK(Near(dFrom, dWantFrom));
		HS_CHECK(Near(dTo, dWantTo));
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
		// 期待値はVC6で旧版の式を実行した結果------------------------------------------------------
		CheckRange(10.0, 100.0, 0.0, 130.0);
		CheckRange(-10.0, 10.0, -10.0, 13.0);		// 旧版の下限は -9 で、最小値より上だった
		CheckRange(-100.0, -10.0, -100.0, -1.0);	// 旧版の下限は -91
		CheckRange(0.0, 0.0, -0.1, 0.1);
		CheckRange(-5.0, -5.0, -5.0, -5.0);			// 幅がなくなる(旧版のまま)

		// どの組合せでも終わる---------------------------------------------------------------------
		const double	adValue[]	= { -DBL_MAX, -FLT_MAX, -1.0e9, -1234.5, -100.0, -11.0, -1.0, -1.0e-7, -4.9e-324, 0.0,
			4.9e-324, 1.0e-7, 0.3, 1.0, 9.96, 100.0, 1234.5, 1.0e9, FLT_MAX, DBL_MAX };
		for (const double dMin : adValue)
		{
			for (const double dMax : adValue)
			{
				double	dFrom = 0.0, dTo = 0.0;
				const bool	bOk	= CHsLineChartCfgArray::CalcAutoRange(dMin, dMax, dFrom, dTo);
				HS_CHECK(!(bOk && dMin > dMax));
				HS_CHECK(std::isfinite(dFrom) && std::isfinite(dTo));
				HS_CHECK(!bOk || dFrom <= dMin);
			}
		}
		// 下限はデータの最小値以下。上限が0の近くになる組合せも含む--------------------------------
		for (int i = -300; i <= 300; ++i)
		{
			for (int j = 0; j <= 40; ++j)
			{
				const double	dMin	= i * 0.37;
				const double	dMax	= dMin + j * j * 0.21;
				double			dFrom	= 0.0, dTo = 0.0;
				HS_CHECK(!CHsLineChartCfgArray::CalcAutoRange(dMin, dMax, dFrom, dTo) || dFrom <= dMin);
			}
		}
		// 上限が0の近くになる値と、非数------------------------------------------------------------
		for (const double dMax : { -100.0 / 11.0, -9.0909090909, -9.09 })
		{
			double	dFrom = 0.0, dTo = 0.0;
			HS_CHECK(CHsLineChartCfgArray::CalcAutoRange(-100.0, dMax, dFrom, dTo) && dFrom <= -100.0);
		}
		double	dFrom = 1.0, dTo = 2.0;
		HS_CHECK(!CHsLineChartCfgArray::CalcAutoRange(std::nan(""), 1.0, dFrom, dTo));
		HS_CHECK(dFrom == 1.0 && dTo == 2.0);

		// データからのオートスケール。対象の範囲---------------------------------------------------
		CHsDataMF				mf;
		std::vector<uint16_t>	data(100, 10);
		data[50]	= 100;
		HS_CHECK(HsTestLoadU16(mf, dir, { HsTestInfo("A") }, data));
		CHsLineChartCfgArray	cfg;
		cfg.AssignChannels(mf);
		HS_CHECK(HsAutoScale(cfg, mf, 0, 99));
		HS_CHECK(Near(cfg[1].m_dFrom, 0.0) && Near(cfg[1].m_dTo, 130.0));
		HS_CHECK(HsAutoScale(cfg, mf, 0, 50));			// 終わりの位置は含まない
		HS_CHECK(Near(cfg[1].m_dFrom, 7.0) && Near(cfg[1].m_dTo, 13.0));
		HS_CHECK(HsAutoScale(cfg, mf, 0, 51));
		HS_CHECK(Near(cfg[1].m_dTo, 130.0));

		// 系列を選ぶ場合は、表示していない系列も対象-----------------------------------------------
		bool	abSelect[HS_CHART_SERIES]	= {};
		cfg[1].m_bDisp	= false;
		cfg[1].m_dTo	= 1.0;
		HS_CHECK(!HsAutoScale(cfg, mf, 0, 99, abSelect));
		abSelect[0]		= true;
		HS_CHECK(HsAutoScale(cfg, mf, 0, 99, abSelect));
		HS_CHECK(Near(cfg[1].m_dTo, 130.0));
		cfg[1].m_bDisp	= true;
		HS_CHECK(!HsAutoScale(cfg, mf, 0, 0));

		// 有効範囲の端と等しい値は含まない---------------------------------------------------------
		HSS_TMD_DATAINFO	limit	= HsTestInfo("L");
		limit.fMinLimit	= 10.0f;
		limit.fMaxLimit	= 200.0f;
		HS_CHECK(HsTestLoadU16(mf, dir, { limit }, data));
		cfg.AssignChannels(mf);
		HS_CHECK(HsAutoScale(cfg, mf, 0, 99));
		HS_CHECK(Near(cfg[1].m_dTo, 130.0) && cfg[1].m_dFrom > 10.0);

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
