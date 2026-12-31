//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	test_render.cpp
//	目的		:	GraphRenderer の試験。画像に描いて画素を調べる
//					hs_render --png <tmd> <出力png> <幅> <高さ> [開始 終了] で画像を保存する
//	作成		:	2026/12/22	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstring>
#include <filesystem>
#include <limits>
#include <string>
#include <vector>

#include <wx/app.h>
#include <wx/bitmap.h>
#include <wx/dcmemory.h>
#include <wx/image.h>
#include <wx/init.h>
#include <wx/stopwatch.h>

#include "GraphRenderer.h"
#include "HsTest.h"
#include "HsTestTmd.h"

// GTK の初期化には、画面のあるアプリのクラスが要る
wxIMPLEMENT_APP_NO_MAIN(wxApp);

namespace
{
	constexpr int	DPI	= 96;	// 描画の解像度

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Draw
	// [機能]	グラフを画像に描く
	// [引数]	mf		: データ
	//			cfg		: 表示の設定
	//			nWidth	: 画像の幅(画素)
	//			nHeight	: 画像の高さ(画素)
	//			nStart	: 表示の開始ステップ
	//			nEnd	: 表示の終了ステップ
	//			pLayout	: nullptr でなければ、描いた配置を受ける
	// [戻値]	描いた画像
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxImage Draw(const CHsDataMF& mf, const CHsLineChartCfgArray& cfg, int nWidth, int nHeight,
		int64_t nStart, int64_t nEnd, SGraphLayout* pLayout = nullptr)
	{
		wxBitmap	bitmap(nWidth, nHeight, 24);
		{
			wxMemoryDC			dc(bitmap);
			const SGraphLayout	layout	= Render(dc, wxRect(0, 0, nWidth, nHeight), DPI, mf, cfg, nStart, nEnd);
			if (pLayout)
			{
				*pLayout = layout;
			}
		}
		return bitmap.ConvertToImage();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	IsRed
	// [機能]	画素が赤(255, 0, 0)かを調べる
	// [引数]	image	: 画像
	//			x		: 画素の横の位置
	//			y		: 画素の縦の位置
	// [戻値]	true:赤、false:赤でないか画像の外
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool IsRed(const wxImage& image, int x, int y)
	{
		return x >= 0 && y >= 0 && x < image.GetWidth() && y < image.GetHeight()
			&& image.GetRed(x, y) == 255 && image.GetGreen(x, y) == 0 && image.GetBlue(x, y) == 0;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	RedInColumn
	// [機能]	縦の1列の範囲に赤の画素があるかを調べる
	// [引数]	image	: 画像
	//			x		: 画素の横の位置
	//			yTop	: 範囲の上端
	//			yBottom	: 範囲の下端(この画素を含む)
	// [戻値]	true:赤の画素がある
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool RedInColumn(const wxImage& image, int x, int yTop, int yBottom)
	{
		for (int y = yTop; y <= yBottom; ++y)
		{
			if (IsRed(image, x, y))
			{
				return true;
			}
		}
		return false;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	OneSeries
	// [機能]	系列1(赤)だけを 0 ～ 1000 で表示する設定を作る
	// [引数]	mf	: データ
	// [戻値]	表示の設定
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	CHsLineChartCfgArray OneSeries(const CHsDataMF& mf)
	{
		CHsLineChartCfgArray	cfg;
		cfg.AssignChannels(mf);
		cfg[1].m_dFrom	= 0.0;
		cfg[1].m_dTo	= 1000.0;
		cfg[1].m_dTick	= 0.0;
		return cfg;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestSpike
	// [機能]	間引いて描いても、1点だけの突出が正しい列に残ることを確かめる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestSpike(const std::filesystem::path& dir)
	{
		constexpr int64_t	N	= 200000;
		const int64_t		anPos[]	= { 0, 1, N / 2 + 77, N - 2, N - 1 };
		// 突出の位置(両端を含む)と、上向き、下向きの値---------------------------------------------
		for (const int64_t nPos : anPos)
		{
			for (const uint16_t wSpike : { uint16_t(800), uint16_t(200) })
			{
				std::vector<uint16_t>	data(N, 500);
				data[static_cast<size_t>(nPos)]	= wSpike;
				CHsDataMF	mf;
				HS_CHECK(HsTestLoadU16(mf, dir, { HsTestInfo("A") }, data));
				SGraphLayout	layout;
				const wxImage	image	= Draw(mf, OneSeries(mf), 401, 320, 0, N - 1, &layout);
				// 突出の画素の位置を求めて、そこだけに線があること---------------------------------
				const int		nHeight	= layout.rcPlot.height;
				const int		ySpike	= static_cast<int>((nHeight - 1) * (1.0 - wSpike / 1000.0) + 0.5);
				const int		nColumn	= static_cast<int>(((nPos + 1) * layout.rcPlot.width - 1) / N);
				HS_CHECK(RedInColumn(image, nColumn, ySpike - 1, ySpike + 1));
				HS_CHECK(!RedInColumn(image, nColumn < 200 ? nColumn + 3 : nColumn - 3, ySpike - 1, ySpike + 1));
			}
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestGap
	// [機能]	全点を描く場合も、間引く場合も、無効な区間には線がないことを確かめる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestGap(const std::filesystem::path& dir)
	{
		HSS_TMD_DATAINFO	info	= HsTestInfo("A");
		info.fMinLimit	= 100.0f;
		info.fMaxLimit	= 900.0f;
		for (const int N : { 100, 100000 })
		{
			// 4～6割の区間を有効範囲の外にする-----------------------------------------------------
			std::vector<uint16_t>	data(static_cast<size_t>(N), 500);
			for (int i = N * 4 / 10; i < N * 6 / 10; ++i)
			{
				data[static_cast<size_t>(i)] = 950;
			}
			data[static_cast<size_t>(N / 2)] = 700;		// 孤立した有効点
			CHsDataMF	mf;
			HS_CHECK(HsTestLoadU16(mf, dir, { info }, data));
			SGraphLayout	layout;
			const wxImage	image	= Draw(mf, OneSeries(mf), 400, 320, 0, N - 1, &layout);
			// 有効な区間と無効な区間の画素---------------------------------------------------------
			const int		nHeight	= layout.rcPlot.height;
			const int		y500	= static_cast<int>((nHeight - 1) * 0.5 + 0.5);
			const int		y700	= static_cast<int>((nHeight - 1) * 0.3 + 0.5);
			HS_CHECK(RedInColumn(image, 100, y500 - 1, y500 + 1));
			HS_CHECK(RedInColumn(image, 300, y500 - 1, y500 + 1));
			HS_CHECK(!RedInColumn(image, 180, 20, nHeight - 2));
			HS_CHECK(!RedInColumn(image, 220, 20, nHeight - 2));
			const int	xPoint	= (N < 1000) ? static_cast<int>(layout.map.ToX(N / 2) + 0.5) : 200;
			HS_CHECK(RedInColumn(image, xPoint, y700 - 1, y700 + 1));
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestGrid
	// [機能]	目盛線が指定した刻みの位置に描かれることを確かめる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestGrid(const std::filesystem::path& dir)
	{
		CHsDataMF	mf;
		HS_CHECK(HsTestLoadU16(mf, dir, { HsTestInfo("A") }, std::vector<uint16_t>(101, 900)));
		CHsLineChartCfgArray	cfg	= OneSeries(mf);
		cfg[1].m_dTick				= 250.0;
		cfg[HS_CHART_X].m_nChannel	= HS_TIME_MODE_DATANUM;
		cfg[HS_CHART_X].m_dTick		= 25.0;
		SGraphLayout	layout;
		const wxImage	image	= Draw(mf, cfg, 400, 320, 0, 100, &layout);
		const auto		IsGrid	= [&image](int x, int y) { return image.GetRed(x, y) == 192 && image.GetGreen(x, y) == 192; };
		const int		yHalf	= static_cast<int>((layout.rcPlot.height - 1) * 0.5 + 0.5);
		const int		xHalf	= static_cast<int>(layout.map.ToX(50) + 0.5);
		HS_CHECK(IsGrid(100 + 7, yHalf) && !IsGrid(100 + 7, yHalf + 3));
		HS_CHECK(IsGrid(xHalf, yHalf + 10) && !IsGrid(xHalf + 3, yHalf + 10));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestMap
	// [機能]	ステップと画素の横位置の変換を確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestMap()
	{
		const CPlotXMap	map	= { 10, 101, 1000, 2000 };
		HS_CHECK(map.ToX(1000) == 10.0 && map.ToX(2000) == 110.0);
		HS_CHECK(map.ToPos(10) == 1000 && map.ToPos(60) == 1500 && map.ToPos(110) == 2000);
		HS_CHECK(map.ToPos(-100) == 1000 && map.ToPos(500) == 2000);
		const CPlotXMap	one	= { 0, 100, 5, 5 };
		HS_CHECK(one.ToPos(50) == 5 && one.ToX(5) == 0.0);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestSparse
	// [機能]	欠測の塊を省いたデータと、同じ内容の密なデータが、同じ画像になることを確かめる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	周波数が1つのデータと、100Hz と 1Hz の2つのデータ。表示範囲と画像の幅を変えて、
	//			全点を描く場合と間引く場合を調べる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestSparse(const std::filesystem::path& dir)
	{
		constexpr int64_t	N	= 100 * HS_SPARSE_ROWS;
		// 行 nRow が欠測か。塊の境と合わない区間と、ちょうど合う区間
		const auto	IsBlank	= [](int64_t nRow, int64_t nRows)
		{
			return (nRow >= nRows / 10 + 3 && nRow < nRows / 2 - 5) || (nRow >= 60 * HS_SPARSE_ROWS && nRow < 90 * HS_SPARSE_ROWS);
		};
		const HSS_TMD_DATAINFO	info	= HsTestInfo("A");
		std::vector<uint16_t>	data(static_cast<size_t>(N));
		for (int64_t i = 0; i < N; ++i)
		{
			data[static_cast<size_t>(i)]	= IsBlank(i, N) ? 0 : static_cast<uint16_t>(200 + (i * 7 + i / 977) % 600);
		}
		CHsDataMF		dense;
		HS_CHECK(HsTestLoadU16(dense, dir, { info }, data));
		CHsDataMF		sparse	= dense;
		const uint8_t	abBlank[2]	= {};
		HS_CHECK(sparse.MakeSparse(0, abBlank) && sparse.IsSparse());

		// 周波数が2つ。低い周波数の表は 1/100 の行数で、途中の塊が欠測
		CHsDataMF	multi;
		CHsDataMF	multiSparse;
		{
			CHsScaleDataArray	aCh;
			CHsIntArray			anGroup;
			for (int i = 0; i < 2; ++i)
			{
				HS_CHECK(aCh.Add(dense.GetChannel(0)) >= 0 && anGroup.Add(i) >= 0);
			}
			CHsDWordArray	adwStep;
			CHsArray<HsDataGroupInput>	aInput;
			HS_CHECK(CHsDataMF::MakeGroupOffsets(aCh, anGroup, 2, adwStep) && aInput.SetSize(2));
			constexpr int64_t	LOW	= 300 * HS_SPARSE_ROWS;
			for (int g = 0; g < 2; ++g)
			{
				HsDataGroupInput&	input	= aInput[g];
				input.dSmpRate		= g == 0 ? 100.0 : 1.0;
				input.nRateType		= HS_TMD_TIME_SEC;
				input.nRows			= g == 0 ? LOW * 100 : LOW;
				HS_CHECK(input.abData.SetSize(input.nRows * 2));
				uint16_t*	pRow	= reinterpret_cast<uint16_t*>(input.abData.GetData());
				for (int64_t r = 0; r < input.nRows; ++r)
				{
					const bool	bBlank	= r >= input.nRows / 3 + 11 && r < input.nRows / 3 * 2;
					pRow[r]	= bBlank ? 0 : static_cast<uint16_t>(300 + (r * 3 + g * 100) % 500);
				}
			}
			HSS_TMD_HEADER	header	= dense.GetFileHeader();
			header.cSmpRateType		= HS_TMD_TIME_SEC;
			HS_CHECK(multi.AssignGroups(header, aCh, anGroup, aInput, LOW * 100) == EHsLoadResult::Ok);
			multiSparse = multi;
			HS_CHECK(multiSparse.MakeSparse(0, abBlank) && multiSparse.MakeSparse(1, abBlank));
			HS_CHECK(multiSparse.GetGroup(0).IsSparse() && multiSparse.GetGroup(1).IsSparse());
		}

		const CHsDataMF*	apDense[]	= { &dense, &multi };
		const CHsDataMF*	apSparse[]	= { &sparse, &multiSparse };
		for (int i = 0; i < 2; ++i)
		{
			const int64_t	nSteps	= apDense[i]->GetSteps();
			const CHsLineChartCfgArray	cfg	= [&]
			{
				CHsLineChartCfgArray	a;
				a.AssignChannels(*apDense[i]);
				return a;
			}();
			// 全体、欠測の端の前後(全点)、欠測の中、欠測をまたぐ範囲
			const int64_t	anRange[][2]	=
			{
				{ 0, nSteps - 1 }, { nSteps / 10 - 100, nSteps / 10 + 100 }, { nSteps / 5, nSteps / 5 + 200 },
				{ nSteps / 20, nSteps / 20 * 13 }, { nSteps / 2 - 30000, nSteps / 2 + 30000 },
			};
			for (const auto& range : anRange)
			{
				for (const int nWidth : { 401, 1600 })
				{
					const wxImage	a	= Draw(*apDense[i], cfg, nWidth, 320, range[0], range[1]);
					const wxImage	b	= Draw(*apSparse[i], cfg, nWidth, 320, range[0], range[1]);
					HS_CHECK(a.IsOk() && b.IsOk() && a.GetSize() == b.GetSize()
						&& std::memcmp(a.GetData(), b.GetData(), static_cast<size_t>(a.GetWidth() * a.GetHeight() * 3)) == 0);
				}
			}
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestExtreme
	// [機能]	極端な指定(データなし、小さな画像、非数の目盛など)でも、落ちたり終わらなかったりしないことを確かめる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestExtreme(const std::filesystem::path& dir)
	{
		// データなし、1点--------------------------------------------------------------------------
		const CHsDataMF			empty;
		CHsLineChartCfgArray	cfg;
		Draw(empty, cfg, 200, 100, 0, 0);
		Draw(empty, cfg, 1, 1, 0, 100);

		CHsDataMF	mf;
		HS_CHECK(HsTestLoadU16(mf, dir, { HsTestInfo("A") }, { 5 }));
		Draw(mf, OneSeries(mf), 200, 100, 0, 0);

		// 目盛の範囲と刻みの極端な値---------------------------------------------------------------
		std::vector<uint16_t>	data(5000);
		for (size_t i = 0; i < data.size(); ++i)
		{
			data[i] = static_cast<uint16_t>(i);
		}
		HS_CHECK(HsTestLoadU16(mf, dir, { HsTestInfo("A") }, data));
		const double	dNaN	= std::numeric_limits<double>::quiet_NaN();
		const double	dInf	= std::numeric_limits<double>::infinity();
		const double	adCase[][3]	=
		{
			{ 5.0, 5.0, 1.0 }, { 0.0, 1000.0, 1.0e-300 }, { 0.0, 1.0e-300, 1.0e-320 }, { -1.0e308, 1.0e308, 1.0 },
			{ 1.0e20, 1.0e20 + 1.0e5, 1.0e-3 }, { dNaN, 1.0, 1.0 }, { 0.0, dInf, 1.0 }, { 0.0, 1.0, dNaN },
			{ 1000.0, 0.0, -100.0 },
		};
		for (const auto& value : adCase)
		{
			cfg = OneSeries(mf);
			cfg[1].m_dFrom				= value[0];
			cfg[1].m_dTo				= value[1];
			cfg[1].m_dTick				= value[2];
			cfg[HS_CHART_X].m_dTick		= value[2];
			Draw(mf, cfg, 300, 200, 0, 4999);
			Draw(mf, cfg, 3000, 200, 0, 99);
		}
		// 極端に小さい画像と、範囲外の指定---------------------------------------------------------
		cfg = OneSeries(mf);
		cfg[HS_CHART_X].m_nChannel	= HS_TIME_MODE_DATANUM;
		cfg[HS_CHART_X].m_dTick		= 1.0;
		cfg[1].m_nDispST			= 100;
		cfg.m_bClip					= false;
		for (const int nSize : { 1, 2, 10, 17 })
		{
			Draw(mf, cfg, nSize, nSize, 0, 4999);
			Draw(mf, cfg, nSize, 100, 10, 10);
		}
		Draw(mf, cfg, 100, 100, -50, 100000);		// 範囲外の指定は丸める
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestClipMark
	// [機能]	振り切れのあるチャンネルだけ、凡例が変わることを確かめる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	凡例の項目名の表示のどれでも印を付ける
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestClipMark(const std::filesystem::path& dir)
	{
		CHsDataMF	mf;
		HS_CHECK(HsTestLoadU16(mf, dir, { HsTestInfo("A") }, std::vector<uint16_t>(1000, 500)));
		CHsLineChartCfgArray	cfg	= OneSeries(mf);
		for (int nMode = 0; nMode < 4; ++nMode)
		{
			cfg.m_nLegendMode = nMode;
			CHsExtInfo	ext;
			HS_CHECK(mf.SetChannelExt(0, ext));
			const wxImage	plain	= Draw(mf, cfg, 600, 300, 0, 999);
			const auto	Same	= [&](int64_t n)
			{
				ext.SetInt("clip_n", n);
				HS_CHECK(mf.SetChannelExt(0, ext));
				const wxImage	image	= Draw(mf, cfg, 600, 300, 0, 999);
				return std::memcmp(image.GetData(), plain.GetData(), 600 * 300 * 3) == 0;
			};
			HS_CHECK(Same(0));
			HS_CHECK(!Same(5));
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SavePng
	// [機能]	データを描いた画像を PNG で保存し、描画の時間を表示する
	// [引数]	args	: コマンドラインの引数(--png <tmd> <出力png> <幅> <高さ> [開始 終了])
	// [戻値]	0:成功、1:失敗
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int SavePng(const wxArrayString& args)
	{
		CHsDataMF	mf;
		if (mf.Load(args[2].utf8_str()) != EHsLoadResult::Ok)
		{
			std::printf("load failed\n");
			return 1;
		}
		// 引数の数値を読む-------------------------------------------------------------------------
		long		nWidth = 0, nHeight = 0;
		long long	nStart = 0, nEnd = mf.GetSteps() - 1;
		if (!args[4].ToLong(&nWidth) || !args[5].ToLong(&nHeight) || nWidth <= 0 || nHeight <= 0
			|| (args.size() > 7 && (!args[6].ToLongLong(&nStart) || !args[7].ToLongLong(&nEnd))))
		{
			std::printf("bad argument\n");
			return 1;
		}
		// 2回描いて、2回目の時間を測る-------------------------------------------------------------
		CHsLineChartCfgArray	cfg;
		cfg.AssignChannels(mf);
		wxBitmap	bitmap(static_cast<int>(nWidth), static_cast<int>(nHeight), 24);
		{
			wxMemoryDC	dc(bitmap);
			const wxRect	rect(0, 0, bitmap.GetWidth(), bitmap.GetHeight());
			Render(dc, rect, DPI, mf, cfg, nStart, nEnd);		// 1回目はフォントの準備を含む
			wxStopWatch	watch;
			Render(dc, rect, DPI, mf, cfg, nStart, nEnd);
			std::printf("%d ch x %lld steps, range %lld-%lld, draw %.2f ms\n", mf.GetChannels(),
				static_cast<long long>(mf.GetSteps()), nStart, nEnd, watch.TimeInMicro().ToDouble() / 1000.0);
		}
		wxImage::AddHandler(new wxPNGHandler);		// 破棄はwxが行う
		return bitmap.ConvertToImage().SaveFile(args[3], wxBITMAP_TYPE_PNG) ? 0 : 1;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	main
// [機能]	GraphRenderer の試験を実行する。--png の指定があれば画像の保存だけを行う
// [引数]	argc	: 引数の数
//			argv	: 引数
// [戻値]	0:成功、1:失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int main(int argc, char** argv)
{
	wxInitializer	init(argc, argv);
	if (!init.IsOk())
	{
		std::printf("wx init failed\n");
		return 1;
	}
	// 画像の保存-----------------------------------------------------------------------------------
	const wxArrayString	args	= wxAppConsole::GetInstance()->argv.GetArguments();
	if (args.size() >= 6 && args[1] == "--png")
	{
		return SavePng(args);
	}
	// 試験-----------------------------------------------------------------------------------------
	const std::filesystem::path	dir	= std::filesystem::temp_directory_path() / HsTestTempName(u8"HS試験_render_");
	std::filesystem::create_directories(dir);
	TestMap();
	TestSpike(dir);
	TestGap(dir);
	TestGrid(dir);
	TestSparse(dir);
	TestExtreme(dir);
	TestClipMark(dir);
	std::filesystem::remove_all(dir);
	std::printf("%d checks, %d failed\n", g_nHsTestCount, g_nHsTestFail);
	return g_nHsTestFail == 0 ? 0 : 1;
}
