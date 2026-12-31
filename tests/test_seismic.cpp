//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	test_seismic.cpp
//	目的		:	地震波の計算(HsSeismicCalc)を確かめる。微分と積分は正弦波の式と、震度は別に Python (numpy)で
//					計算した値と、窓ごとの震度は全部を並べ替える方法と比べる。
//					引数に bench を付けると、大きい区間の計算時間も測る
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <limits>
#include <vector>

#include "import/HsSeismicCalc.h"
#include "HsTest.h"

namespace
{
	constexpr double	PI	= 3.14159265358979323846;

	// 中央部(全体の [dFrom, 1 - dFrom))の、差の絶対値の最大
	double MaxError(const std::vector<double>& a, const std::vector<double>& b, double dFrom)
	{
		const size_t	nFrom	= static_cast<size_t>(static_cast<double>(a.size()) * dFrom);
		double			dMax	= 0.0;
		for (size_t i = nFrom; i < a.size() - nFrom; ++i)
		{
			dMax = std::max(dMax, std::fabs(a[i] - b[i]));
		}
		return dMax;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CheckSine
	// [機能]	正弦波の微分か積分を、式の値と比べる
	// [引数]	dRate		: 周波数 [Hz]
	//			dSec		: 長さ [s]
	//			dFreq		: 正弦波の周波数 [Hz]
	//			nTimes		: -1 は微分、1 と 2 は積分の回数
	//			dLowCutSec	: ローカットの周期 [s]
	//			dTol		: 許す誤差(結果の振幅に対する割合)
	// [戻値]	なし
	// [備考]	平均の 0 でない値を足して、平均が引かれることも確かめる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void CheckSine(double dRate, double dSec, double dFreq, int nTimes, double dLowCutSec, double dTol)
	{
		const size_t		n		= static_cast<size_t>(dRate * dSec);
		const double		dAmp	= 3.0;
		const double		dPhase	= 0.7;
		const double		w		= 2.0 * PI * dFreq;
		const double		r3		= std::pow(dFreq * dLowCutSec, 3.0);
		const double		dCut	= nTimes < 0 ? 1.0 : r3 / std::sqrt(1.0 + r3 * r3);
		const double		dOut	= dAmp * std::pow(w, -nTimes) * dCut;
		std::vector<double>	in(n);
		std::vector<double>	out(n);
		std::vector<double>	ref(n);
		for (size_t i = 0; i < n; ++i)
		{
			const double	x	= w * static_cast<double>(i) / dRate + dPhase;
			in[i]	= dAmp * std::sin(x) + 5.0;
			// 微分は位相が 90度進み、積分は1回ごとに 90度遅れる
			ref[i]	= dOut * std::sin(x - nTimes * PI / 2.0);
		}
		const bool	bDone	= nTimes < 0
			? HsDifferentiate(in.data(), static_cast<int64_t>(n), dRate, out.data())
			: HsIntegrate(in.data(), static_cast<int64_t>(n), dRate, dLowCutSec, nTimes, out.data());
		HS_CHECK(bDone);
		const double	dError	= MaxError(out, ref, 0.25) / dOut;
		std::printf("sine rate=%g sec=%g f=%g times=%d lowcut=%g : error %.2e\n", dRate, dSec, dFreq, nTimes,
			dLowCutSec, dError);
		HS_CHECK(dError < dTol);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestLongFft
	// [機能]	4段法の結果を、1回の FFT の結果と比べる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	乱数、正弦波(低い周波数と最高周波数の近く)、段差のある波形。長さは、短いもの(2の累乗が小さい)から、
	//			4段法が既定で使われる長さまで
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestLongFft()
	{
		constexpr double	RATE	= 20.0;
		double				dWorst	= 0.0;
		double				dWorstI	= 0.0;
		for (const int64_t n : { int64_t{ 16 }, int64_t{ 17 }, int64_t{ 100 }, int64_t{ 1001 }, int64_t{ 40000 },
			int64_t{ 300000 }, int64_t{ 1728000 } })
		{
			for (int nWave = 0; nWave < 4; ++nWave)
			{
				std::vector<double>	in(static_cast<size_t>(n));
				uint32_t			u	= 12345;
				for (int64_t i = 0; i < n; ++i)
				{
					u = u * 1664525u + 1013904223u;
					const double	t	= static_cast<double>(i) / RATE;
					in[static_cast<size_t>(i)] = nWave == 0 ? static_cast<double>(u >> 8) / 16777216.0 - 0.3
						: nWave == 1 ? std::sin(2.0 * PI * 0.02 * t) : nWave == 2 ? std::sin(2.0 * PI * 0.45 * RATE * t + 0.3)
						: i < n / 3 ? 0.0 : 1.0;
				}
				// 0:微分、1:積分、2:2回積分、3:震度のフィルター
				for (int nKind = 0; nKind < 4; ++nKind)
				{
					const auto	Run	= [&](int64_t nMin, std::vector<double>& out)
					{
						out.assign(in.size(), 0.0);
						HsSeismicSetLongFft(nMin);
						return nKind == 0 ? HsDifferentiate(in.data(), n, RATE, out.data())
							: nKind == 3 ? HsIntensityFilter(in.data(), n, RATE, out.data())
							: HsIntegrate(in.data(), n, RATE, 100.0, nKind, out.data());
					};
					std::vector<double>	one;
					std::vector<double>	four;
					HS_CHECK(Run(int64_t{ 1 } << 40, one));
					HS_CHECK(Run(0, four));
					HsSeismicSetLongFft(HS_SEISMIC_LONG_FFT);
					double	dMax	= 0.0;
					for (const double d : one)
					{
						dMax = std::max(dMax, std::fabs(d));
					}
					const double	dError	= MaxError(one, four, 0.0) / std::max(dMax, 1.0e-30);
					HS_CHECK(dError < 1.0e-9);
					dWorst = std::max(dWorst, dError);
					if (nKind == 3 && n >= 100)
					{
						double	a	= 0.0;
						double	b	= 0.0;
						HS_CHECK(HsIntensityOf(one.data(), n, RATE, a) && HsIntensityOf(four.data(), n, RATE, b));
						dWorstI = std::max(dWorstI, std::fabs(a - b));
					}
				}
			}
		}
		std::printf("long fft : error %.2e, intensity %.2e\n", dWorst, dWorstI);
		HS_CHECK(dWorstI < 1.0e-6);
	}

	// 微分と積分
	void TestSine()
	{
		for (const double f : { 0.05, 0.5, 1.0, 7.3, 30.0 })
		{
			CheckSine(100.0, 200.0, f, -1, 100.0, 1.0e-3);
		}
		for (const int nTimes : { 1, 2 })
		{
			CheckSine(20.0, 3000.0, 0.01, nTimes, 100.0, 0.02);		// ローカットの周期。振幅は 0.707 倍
			CheckSine(20.0, 3000.0, 0.02, nTimes, 100.0, 0.01);
			CheckSine(100.0, 1000.0, 0.1, nTimes, 100.0, 0.01);
			CheckSine(100.0, 600.0, 1.0, nTimes, 100.0, 0.01);
			CheckSine(100.0, 600.0, 8.0, nTimes, 100.0, 0.01);
			CheckSine(50.0, 400.0, 0.1, nTimes, 10.0, 0.01);
			CheckSine(50.0, 400.0, 0.05, nTimes, 10.0, 0.05);		// ローカットより長い周期。振幅は約 1/8
		}
	}

	// 一様な乱数。-1 以上 1 未満。make_seismic_golden.py の noise と同じ
	double Noise(uint64_t& x)
	{
		x = x * 6364136223846793005ULL + 1442695040888963407ULL;
		return static_cast<double>(x >> 11) / static_cast<double>(1ULL << 52) - 1.0;
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	震度の正解。make_seismic_golden.py の出力
	//-----------------------------------------------------------------------------------------------------------------
	struct Golden
	{
		int			nKind;			// 0:正弦波、1:減衰する正弦波、2:乱数
		int			nRate;			// [Hz]
		int			nSec;			// 長さ [s]
		double		dAmp;			// 振幅 [gal]
		double		dFreq;			// 波の周波数 [Hz]
		uint64_t	nSeed;
		double		dIntensity;		// 丸める前の震度
	};
	constexpr Golden	GOLDEN[]	=
	{
		{ 0, 100, 100, 100.0, 1.0, 0, 4.977424 },
		{ 0, 100, 100, 300.0, 5.0, 0, 5.158230 },
		{ 0, 20, 120, 40.0, 0.3, 0, 3.995864 },
		{ 1, 100, 90, 500.0, 2.0, 0, 5.939420 },
		{ 1, 50, 90, 3.0, 0.7, 0, 1.907570 },
		{ 2, 100, 60, 250.0, 0.0, 12345, 4.912144 },
		{ 2, 20, 120, 0.02, 0.0, 777, -2.665440 },
		{ 2, 200, 40, 900.0, 0.0, 42, 5.668982 },
	};

	// 両端を 0 にする包絡線。make_seismic_golden.py の envelope と同じ
	double Envelope(double t, double dLength)
	{
		const double	d	= std::min(t, dLength - t);
		const double	r	= std::clamp((d - 6.0) / 10.0, 0.0, 1.0);
		const double	s	= std::sin(0.5 * PI * r);
		return s * s;
	}

	// 3成分の波形の c 番。make_seismic_golden.py の make_signal と同じ
	std::vector<double> MakeSignal(const Golden& g, int c)
	{
		const size_t		n		= static_cast<size_t>(g.nRate) * static_cast<size_t>(g.nSec);
		const double		a		= g.dAmp / (c + 1);
		uint64_t			nState	= g.nSeed + static_cast<uint64_t>(c);
		std::vector<double>	x(n);
		for (size_t i = 0; i < n; ++i)
		{
			const double	t	= static_cast<double>(i) / g.nRate;
			double			v	= 0.0;
			if (g.nKind == 0)
			{
				v = a * std::sin(2.0 * PI * g.dFreq * t + c);
			}
			else if (g.nKind == 1)
			{
				const double	u	= t - 15.0;
				v = u > 0.0 ? a * std::exp(-u / 8.0) * std::sin(2.0 * PI * g.dFreq * (1.0 + 0.3 * c) * u) : 0.0;
			}
			else
			{
				v = a * Noise(nState);
			}
			x[i] = v * Envelope(t, g.nSec);
		}
		return x;
	}

	// 震度を、numpy の値と比べる
	void TestIntensity()
	{
		for (const Golden& g : GOLDEN)
		{
			std::vector<double>	comp[3];
			for (int c = 0; c < 3; ++c)
			{
				comp[c] = MakeSignal(g, c);
				HS_CHECK(HsIntensityFilter(comp[c].data(), static_cast<int64_t>(comp[c].size()), g.nRate, comp[c].data()));
			}
			const int64_t	n	= static_cast<int64_t>(comp[0].size());
			HsVectorSum(comp[0].data(), comp[1].data(), comp[2].data(), n, comp[0].data());
			double	d	= 0.0;
			HS_CHECK(HsIntensityOf(comp[0].data(), n, g.nRate, d));
			std::printf("intensity kind=%d rate=%d : %.6f (numpy %.6f)\n", g.nKind, g.nRate, d, g.dIntensity);
			HS_CHECK(std::fabs(d - g.dIntensity) < 0.002);
		}
		// 気象庁の例。a = 127.85 gal が 0.3秒
		std::vector<double>	x(1000, 1.0);
		std::fill(x.begin() + 100, x.begin() + 129, 500.0);
		x[500] = 127.85;
		double	d	= 0.0;
		HS_CHECK(HsIntensityOf(x.data(), 1000, 100.0, d));
		HS_CHECK(std::fabs(d - (2.0 * std::log10(127.85) + 0.94)) < 1.0e-12);
		HS_CHECK(HsRoundIntensity(d) == 5.1);
		// 30番目が下がれば値も下がる
		x[500] = 100.0;
		HS_CHECK(HsIntensityOf(x.data(), 1000, 100.0, d) && std::fabs(d - 4.94) < 1.0e-12);
		// 下限
		const std::vector<double>	zero(100, 0.0);
		HS_CHECK(HsIntensityOf(zero.data(), 100, 100.0, d) && d == -3.0);
		// 丸め
		HS_CHECK(HsRoundIntensity(4.494) == 4.4);
		HS_CHECK(HsRoundIntensity(4.495001) == 4.5);
		HS_CHECK(HsRoundIntensity(4.999) == 5.0);
		HS_CHECK(HsRoundIntensity(5.0999) == 5.1);
		HS_CHECK(HsRoundIntensity(5.094) == 5.0);
		HS_CHECK(HsRoundIntensity(-3.0) == -3.0);
		HS_CHECK(HsRoundIntensity(-0.55) == -0.5);
	}

	// 窓ごとの震度を、素直に全部を並べ替える方法と比べる
	void CheckSeries(double dRate, size_t nCount, double dWindowSec, uint64_t nSeed)
	{
		std::vector<double>	x(nCount);
		for (size_t i = 0; i < nCount; ++i)
		{
			// 大きさが時間で大きく変わる値。同じ値も混ぜる
			const double	v	= std::fabs(Noise(nSeed)) * (1.0 + 100.0 * std::exp(-std::pow(
				(static_cast<double>(i) - 0.4 * static_cast<double>(nCount)) / (3.0 * dRate + 1.0), 2.0)));
			x[i] = std::floor(v * 16.0) / 16.0;
		}
		std::vector<double>	out(nCount);
		double				dMax	= 0.0;
		HS_CHECK(HsIntensitySeries(x.data(), static_cast<int64_t>(nCount), dRate, dWindowSec, out.data(), dMax));
		const double	dBlock	= std::max(1.0, dRate);
		const int64_t	nWindow	= std::max<int64_t>(1, std::llround(dWindowSec * dRate / dBlock));
		const size_t	n		= static_cast<size_t>(std::max<long long>(1, std::llround(0.3 * dRate)));
		const auto		TopOf	= [&](int64_t b)
		{
			return std::min(nCount, static_cast<size_t>(std::llround(static_cast<double>(b) * dBlock)));
		};
		double	dRefMax	= -3.0;
		bool	bSame	= true;
		for (int64_t b = 0; TopOf(b) < nCount; ++b)
		{
			const size_t		nFrom	= TopOf(std::max<int64_t>(0, b - nWindow + 1));
			const size_t		nEnd	= TopOf(b + 1);
			std::vector<double>	sorted(x.begin() + static_cast<std::ptrdiff_t>(nFrom),
				x.begin() + static_cast<std::ptrdiff_t>(nEnd));
			std::sort(sorted.begin(), sorted.end(), std::greater<double>());
			const double	a	= sorted[std::min(n, sorted.size()) - 1];
			const double	d	= a > 0.0 ? std::max(-3.0, 2.0 * std::log10(a) + 0.94) : -3.0;
			dRefMax = std::max(dRefMax, d);
			for (size_t i = TopOf(b); i < nEnd; ++i)
			{
				bSame = bSame && out[i] == d;
			}
		}
		HS_CHECK(bSame);
		HS_CHECK(dMax == dRefMax);
		// 入力と同じ場所への出力
		HS_CHECK(HsIntensitySeries(x.data(), static_cast<int64_t>(nCount), dRate, dWindowSec, x.data(), dMax));
		HS_CHECK(x == out);
	}

	// 窓ごとの震度
	void TestSeries()
	{
		CheckSeries(100.0, 30000, 60.0, 1);
		CheckSeries(20.0, 5000, 10.0, 2);
		CheckSeries(99.99999, 12345, 7.0, 3);
		CheckSeries(40.5, 4000, 1.0, 4);
		CheckSeries(100.0, 50, 60.0, 5);
		CheckSeries(1.0, 500, 60.0, 6);
		CheckSeries(0.1, 100, 60.0, 7);
		CheckSeries(1000.0, 20000, 5.0, 8);
		CheckSeries(100.0, 5000, 1.0e12, 9);
		CheckSeries(200.0, 4001, 2.0, 10);
	}

	// 震央距離と方位
	void TestDistance()
	{
		double	d	= 0.0;
		double	baz	= 0.0;
		// 赤道上の1度
		HS_CHECK(HsEpicenterDistance(0.0, 1.0, 0.0, 0.0, d, baz));
		HS_CHECK(std::fabs(d - 6371.0 * PI / 180.0) < 1.0e-9 && std::fabs(baz - 90.0) < 1.0e-9);
		HS_CHECK(HsEpicenterDistance(0.0, -1.0, 0.0, 0.0, d, baz) && std::fabs(baz - 270.0) < 1.0e-9);
		// 日付変更線をまたぐ
		HS_CHECK(HsEpicenterDistance(0.0, -179.5, 0.0, 179.5, d, baz));
		HS_CHECK(std::fabs(d - 6371.0 * PI / 180.0) < 1.0e-9 && std::fabs(baz - 90.0) < 1.0e-9);
		// 北と南
		HS_CHECK(HsEpicenterDistance(10.0, 140.0, 0.0, 140.0, d, baz) && std::fabs(baz) < 1.0e-9);
		HS_CHECK(HsEpicenterDistance(-10.0, 140.0, 0.0, 140.0, d, baz) && std::fabs(baz - 180.0) < 1.0e-9);
		// 地心緯度。東北地方太平洋沖の震央と東京付近。球面の余弦定理で別に求めた値と比べる
		const auto	Gc	= [](double lat)
		{
			const double	f	= 1.0 / 298.257223563;
			return std::atan((1.0 - f) * (1.0 - f) * std::tan(lat * PI / 180.0));
		};
		const double	s	= Gc(35.68);
		const double	e	= Gc(38.297);
		const double	dl	= (142.373 - 139.77) * PI / 180.0;
		const double	ref	= 6371.0 * std::acos(std::sin(s) * std::sin(e) + std::cos(s) * std::cos(e) * std::cos(dl));
		HS_CHECK(HsEpicenterDistance(38.297, 142.373, 35.68, 139.77, d, baz));
		HS_CHECK(std::fabs(d - ref) < 1.0e-6 && d > 370.0 && d < 380.0 && baz > 30.0 && baz < 45.0);
		// 同じ点と、不正な値
		HS_CHECK(HsEpicenterDistance(35.0, 139.0, 35.0, 139.0, d, baz) && d == 0.0 && baz == 0.0);
		HS_CHECK(!HsEpicenterDistance(91.0, 0.0, 0.0, 0.0, d, baz));
		HS_CHECK(!HsEpicenterDistance(0.0, std::numeric_limits<double>::quiet_NaN(), 0.0, 0.0, d, baz));
	}

	// 短い区間と、不正な引数
	void TestLimits()
	{
		std::vector<double>	x(100, 1.0);
		std::vector<double>	y(100, 0.0);
		double				d	= 0.0;
		HS_CHECK(!HsDifferentiate(x.data(), 15, 100.0, y.data()));
		HS_CHECK(HsDifferentiate(x.data(), 16, 100.0, y.data()));
		HS_CHECK(!HsIntegrate(x.data(), 15, 100.0, 100.0, 1, y.data()));
		HS_CHECK(HsIntegrate(x.data(), 16, 100.0, 100.0, 2, y.data()));
		HS_CHECK(!HsIntensityFilter(x.data(), 15, 100.0, y.data()));
		HS_CHECK(!HsIntensityFilter(x.data(), 0, 100.0, y.data()));
		HS_CHECK(!HsDifferentiate(x.data(), 100, 0.0, y.data()));
		HS_CHECK(!HsIntegrate(x.data(), 100, 100.0, 0.0, 1, y.data()));
		HS_CHECK(!HsIntegrate(x.data(), 100, 100.0, 100.0, 3, y.data()));
		HS_CHECK(!HsIntensityOf(x.data(), 29, 100.0, d));
		HS_CHECK(!HsIntensitySeries(x.data(), 29, 100.0, 60.0, y.data(), d));
		// 極端な指定でも落ちない
		HS_CHECK(HsIntegrate(x.data(), 100, 100.0, 1.0e30, 2, y.data()));
		HS_CHECK(HsDifferentiate(x.data(), 100, 1.0e-6, y.data()));
		x[50] = std::numeric_limits<double>::infinity();
		HS_CHECK(!HsDifferentiate(x.data(), 100, 100.0, y.data()));
		HS_CHECK(!HsIntensitySeries(x.data(), 100, 100.0, 60.0, y.data(), d));
		// 同じ場所への出力
		std::vector<double>	a(1000);
		uint64_t			nSeed	= 3;
		for (double& v : a)
		{
			v = Noise(nSeed);
		}
		std::vector<double>	b(a.size());
		HS_CHECK(HsDifferentiate(a.data(), 1000, 100.0, b.data()) && HsDifferentiate(a.data(), 1000, 100.0, a.data()));
		HS_CHECK(a == b);
	}

	// 大きい区間の計算時間を表示する
	void Bench()
	{
		constexpr int64_t	N	= 10000000;
		std::vector<double>	x(N);
		std::vector<double>	y(N);
		uint64_t			nSeed	= 1;
		for (double& v : x)
		{
			v = Noise(nSeed);
		}
		const auto	Time	= [](const char* pszName, auto func)
		{
			const auto	t0		= std::chrono::steady_clock::now();
			const bool	bDone	= func();
			const auto	t1		= std::chrono::steady_clock::now();
			std::printf("%-16s %.3f s\n", pszName, std::chrono::duration<double>(t1 - t0).count());
			HS_CHECK(bDone);
		};
		double	d	= 0.0;
		Time("differentiate", [&] { return HsDifferentiate(x.data(), N, 100.0, y.data()); });
		Time("integrate1", [&] { return HsIntegrate(x.data(), N, 100.0, 100.0, 1, y.data()); });
		Time("integrate2", [&] { return HsIntegrate(x.data(), N, 100.0, 100.0, 2, y.data()); });
		Time("filter", [&] { return HsIntensityFilter(x.data(), N, 100.0, y.data()); });
		Time("intensityOf", [&] { return HsIntensityOf(y.data(), N, 100.0, d); });
		Time("series 60s", [&] { return HsIntensitySeries(y.data(), N, 100.0, 60.0, x.data(), d); });
	}
}

// 引数に bench を付けると、計算時間も測る
int main(int argc, char** argv)
{
	TestLongFft();
	TestSine();
	TestIntensity();
	TestSeries();
	TestDistance();
	TestLimits();
	if (argc > 1 && std::strcmp(argv[1], "bench") == 0)
	{
		Bench();
	}
	std::printf("%d checks, %d failed\n", g_nHsTestCount, g_nHsTestFail);
	return g_nHsTestFail == 0 ? 0 : 1;
}
