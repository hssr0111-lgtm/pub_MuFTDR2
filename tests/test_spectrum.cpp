//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	test_spectrum.cpp
//	目的		:	スペクトル(core/HsSpectrum)の試験。窓ごとの振幅、密度の積分、直接の DFT との照合、欠測、
//					周波数の違うチャンネル、スレッド数、短い範囲、中止、コピーの表。合成したデータだけを使う。
//					--bench で、大きいデータの時間を測る
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <limits>
#include <string>
#include <system_error>
#include <vector>

#include "core/HsSpectrum.h"
#include "lib/HsMeas/HsDataMF.h"
#include "HsTest.h"
#include "HsTestTmd.h"

namespace
{
	namespace fs = std::filesystem;

	const double	NaN	= std::numeric_limits<double>::quiet_NaN();
	const double	PI	= 3.14159265358979323846;

	fs::path	s_dir;		// 作業用のフォルダー

	//	一様乱数(0 以上 1 未満)。試験ごとに同じ並び
	struct SRandom
	{
		uint64_t	n	= 12345;
		double		Next()
		{
			n = n * 6364136223846793005ULL + 1442695040888963407ULL;
			return static_cast<double>(n >> 11) / 9007199254740992.0;
		}
		//	平均 0、分散 1 の正規乱数
		double		Gauss()
		{
			const double	u	= 1.0 - Next();
			const double	v	= Next();
			return std::sqrt(-2.0 * std::log(u)) * std::cos(2.0 * PI * v);
		}
	};

	// 実数のチャンネル情報
	CHsScaleData RealChannel(const char* pszTag, float fDelay = 0.0f)
	{
		HSS_TMD_DATAINFO	info	= HsTestInfo(pszTag);
		info.cDataType	= static_cast<int8_t>(HS_TMD_TYPE_R64);
		info.fMinLimit	= -1.0e30f;
		info.fMaxLimit	= 1.0e30f;
		info.fDelay		= fDelay;
		return CHsScaleData(info, false);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Make
	// [機能]	10Hz の実数のデータを作る
	// [引数]	mf		: 作る先
	//			aValue	: チャンネルごとの値。長さは全部同じ
	// [戻値]	true:成功
	// [備考]	チャンネル名は C0、C1、…
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool Make(CHsDataMF& mf, const std::vector<std::vector<double>>& aValue)
	{
		const int64_t	nSteps	= static_cast<int64_t>(aValue[0].size());
		CHsDataMF		base;
		if (!HsTestLoadU16(base, s_dir, { HsTestInfo("A") }, std::vector<uint16_t>(static_cast<size_t>(nSteps), 0)))
		{
			return false;
		}
		CHsScaleDataArray	channels;
		for (size_t i = 0; i < aValue.size(); ++i)
		{
			channels.Add(RealChannel(("C" + std::to_string(i)).c_str()));
		}
		if (mf.AssignBlank(base, channels) != EHsLoadResult::Ok)
		{
			return false;
		}
		for (int x = 0; x < static_cast<int>(aValue.size()); ++x)
		{
			for (int64_t y = 0; y < nSteps; ++y)
			{
				mf.SetData(x, y, aValue[x][static_cast<size_t>(y)], false);
			}
		}
		return true;
	}

	CHsIntArray Channels(int nCount)
	{
		CHsIntArray	a;
		for (int i = 0; i < nCount; ++i)
		{
			a.Add(i);
		}
		return a;
	}

	CHsSpectrumResult Calc(const CHsDataMF& data, int nFft, EHsSpecWindow eWindow, int64_t nStart = 0,
		int64_t nCount = INT64_MAX / 4, int nThreads = 0, bool bDelay = false)
	{
		CHsSpectrumResult	result;
		HS_CHECK(HsCalcSpectrum(data, Channels(data.GetChannels()), nStart, nCount, nFft, eWindow, bDelay, result,
			nullptr, nThreads) == EHsAnalResult::Ok);
		return result;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Reference
	// [機能]	直接の DFT で Welch の方法を計算する。本体の計算とは独立
	// [引数]	a		: 値
	//			nFft	: 区切りの点数
	//			eWindow	: 窓
	//			dRate	: 周波数
	//			eQuantity	: 縦軸の量
	//			nUsed	: 使った区切りの数
	// [戻値]	周波数ごとの値
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::vector<double> Reference(const std::vector<double>& a, int nFft, EHsSpecWindow eWindow, double dRate,
		EHsSpecQuantity eQuantity, int64_t& nUsed)
	{
		std::vector<double>	w(static_cast<size_t>(nFft), 1.0);
		double				s1	= 0.0;
		double				s2	= 0.0;
		for (int i = 0; i < nFft; ++i)
		{
			const double	z	= 2.0 * PI * i / nFft;
			if (eWindow == EHsSpecWindow::Hann)
			{
				w[i] = 0.5 - 0.5 * std::cos(z);
			}
			else if (eWindow == EHsSpecWindow::FlatTop)
			{
				w[i] = 1.0 - 1.9383379 * std::cos(z) + 1.3045202 * std::cos(2 * z) - 0.4028270 * std::cos(3 * z)
					+ 0.0350665 * std::cos(4 * z);
			}
			s1 += w[i];
			s2 += w[i] * w[i];
		}
		std::vector<double>	sum(static_cast<size_t>(nFft / 2 + 1), 0.0);
		nUsed = 0;
		for (size_t nTop = 0; nTop + nFft <= a.size(); nTop += nFft / 2)
		{
			double	dMean	= 0.0;
			bool	bGap	= false;
			for (int i = 0; i < nFft; ++i)
			{
				bGap	= bGap || !std::isfinite(a[nTop + i]);
				dMean	+= a[nTop + i] / nFft;
			}
			if (bGap)
			{
				continue;
			}
			++nUsed;
			for (int k = 0; k <= nFft / 2; ++k)
			{
				double	re	= 0.0;
				double	im	= 0.0;
				for (int i = 0; i < nFft; ++i)
				{
					const double	d	= (a[nTop + i] - dMean) * w[i];
					const double	z	= 2.0 * PI * ((static_cast<int64_t>(k) * i) % nFft) / nFft;
					re += d * std::cos(z);
					im -= d * std::sin(z);
				}
				sum[k] += re * re + im * im;
			}
		}
		for (int k = 0; k <= nFft / 2; ++k)
		{
			const double	dSide	= (k == 0 || k == nFft / 2) ? 1.0 : 2.0;
			const double	dPower	= nUsed ? sum[k] / nUsed : 0.0;
			const double	dPsd	= dSide * dPower / (dRate * s2);
			sum[k] = eQuantity == EHsSpecQuantity::Amplitude ? dSide * std::sqrt(dPower) / s1
				: eQuantity == EHsSpecQuantity::Psd ? dPsd : std::sqrt(dPsd);
		}
		return sum;
	}

	std::vector<double> Sine(int64_t nSteps, double dCycles, int64_t nPeriod, double dAmp, double dOffset = 0.0,
		double dPhase = 0.3)
	{
		std::vector<double>	a(static_cast<size_t>(nSteps));
		for (int64_t i = 0; i < nSteps; ++i)
		{
			a[static_cast<size_t>(i)] = dOffset + dAmp * std::sin(2.0 * PI * dCycles * static_cast<double>(i)
				/ static_cast<double>(nPeriod) + dPhase);
		}
		return a;
	}

	void TestAutoFft()
	{
		HS_CHECK(HsSpectrumAutoFft(0) == 0 && HsSpectrumAutoFft(7) == 0 && HsSpectrumAutoFft(8) == 8);
		HS_CHECK(HsSpectrumAutoFft(100) == 64 && HsSpectrumAutoFft(255) == 128 && HsSpectrumAutoFft(256) == 256);
		HS_CHECK(HsSpectrumAutoFft(2303) == 256 && HsSpectrumAutoFft(2304) == 512);		// 512 点の 8 回は 2304 点
		HS_CHECK(HsSpectrumAutoFft(294912) == 65536 && HsSpectrumAutoFft(294911) == 32768);
		HS_CHECK(HsSpectrumAutoFft(100000000) == 65536);
	}

	void TestAutoMissing()
	{
		// 1000 点ごとの欠測は、512 点の区切りなら避けられる。自動の点数は 1024 から減る
		std::vector<double>	a(5000);
		for (size_t i = 0; i < a.size(); ++i)
		{
			a[i] = i % 1000 == 500 ? NaN : std::sin(0.3 * static_cast<double>(i));
		}
		CHsDataMF	mf;
		HS_CHECK(Make(mf, { a, std::vector<double>(5000, NaN) }));
		HS_CHECK(HsSpectrumAutoFft(5000) == 1024);
		const CHsSpectrumResult	automatic	= Calc(mf, HS_SPEC_FFT_AUTO, EHsSpecWindow::Hann);
		const CHsSpectrumResult	fixed		= Calc(mf, 512, EHsSpecWindow::Hann);
		const CHsSpectrumLine&	line		= automatic.aLine[0];
		HS_CHECK(line.IsValid() && line.nFft == 512);
		HS_CHECK(line.nUsed == fixed.aLine[0].nUsed && line.nSkipped == fixed.aLine[0].nSkipped);
		bool	bSame	= line.GetBins() == fixed.aLine[0].GetBins();
		for (int64_t k = 0; bSame && k < line.GetBins(); ++k)
		{
			bSame = line.GetValue(EHsSpecQuantity::Psd, k) == fixed.aLine[0].GetValue(EHsSpecQuantity::Psd, k);
		}
		HS_CHECK(bSame);
		// 全部が欠測なら、下限まで減らして、計算できない
		HS_CHECK(!automatic.aLine[1].IsValid() && automatic.aLine[1].nFft == HS_SPEC_FFT_MIN);
	}

	void TestAmplitude()
	{
		constexpr int	N	= 1024;
		CHsDataMF		data;
		// 区切りの周波数の中央の正弦波。どの窓でも振幅になる
		HS_CHECK(Make(data, { Sine(N * 10, 100, N, 3.5, 1000.0) }));
		for (const EHsSpecWindow eWindow : { EHsSpecWindow::Hann, EHsSpecWindow::Rect, EHsSpecWindow::FlatTop })
		{
			const CHsSpectrumResult	r		= Calc(data, N, eWindow);
			const CHsSpectrumLine&	line	= r.aLine[0];
			HS_CHECK(line.nFft == N && line.nUsed == 19 && line.nSkipped == 0 && line.dRate == 10.0);
			HS_CHECK(line.GetBins() == N / 2 + 1 && line.FindPeak(0.0, 5.0) == 100);
			HS_CHECK(std::fabs(line.GetValue(EHsSpecQuantity::Amplitude, 100) - 3.5) < 1.0e-9);
			HS_CHECK(std::fabs(line.GetFreq(100) - 1000.0 / N) < 1.0e-12);
			const double	dAsd	= line.GetValue(EHsSpecQuantity::Asd, 100);
			HS_CHECK(std::fabs(dAsd * dAsd - line.GetValue(EHsSpecQuantity::Psd, 100)) < 1.0e-9 * dAsd * dAsd);
		}
		// フラットトップは、区切りの周波数の間でも 0.1% 以内
		double	dWorst	= 0.0;
		for (int i = 0; i <= 10; ++i)
		{
			CHsDataMF	off;
			HS_CHECK(Make(off, { Sine(N * 4, 37.0 + i * 0.1, N, 2.0) }));
			const CHsSpectrumResult	r		= Calc(off, N, EHsSpecWindow::FlatTop);
			const int64_t			nPeak	= r.aLine[0].FindPeak(0.0, 5.0);
			dWorst = std::max(dWorst, std::fabs(r.aLine[0].GetValue(EHsSpecQuantity::Amplitude, nPeak) / 2.0 - 1.0));
		}
		std::printf("  flat top worst error %.5f%%\n", dWorst * 100.0);
		HS_CHECK(dWorst < 0.001);
	}

	// 密度の積分は分散になる
	void TestNoise()
	{
		SRandom				rnd;
		std::vector<double>	a(1 << 19);
		for (double& d : a)
		{
			d = 2.0 * rnd.Gauss() + 5.0;
		}
		double	dMean	= 0.0;
		double	dVar	= 0.0;
		for (const double d : a)
		{
			dMean += d / static_cast<double>(a.size());
		}
		for (const double d : a)
		{
			dVar += (d - dMean) * (d - dMean) / static_cast<double>(a.size());
		}
		CHsDataMF	data;
		HS_CHECK(Make(data, { a }));
		for (const EHsSpecWindow eWindow : { EHsSpecWindow::Hann, EHsSpecWindow::Rect, EHsSpecWindow::FlatTop })
		{
			const CHsSpectrumResult	r		= Calc(data, 4096, eWindow);
			const CHsSpectrumLine&	line	= r.aLine[0];
			double					dSum	= 0.0;
			for (int64_t k = 0; k < line.GetBins(); ++k)
			{
				dSum += line.GetValue(EHsSpecQuantity::Psd, k) * line.dRate / line.nFft;
			}
			std::printf("  noise integral / variance = %.4f\n", dSum / dVar);
			HS_CHECK(std::fabs(dSum / dVar - 1.0) < 0.02);
		}
	}

	// 直接の DFT との照合と、欠測の区切り
	void TestReference()
	{
		SRandom				rnd;
		std::vector<double>	a(3000);
		for (size_t i = 0; i < a.size(); ++i)
		{
			a[i] = rnd.Gauss() + std::sin(0.4 * static_cast<double>(i)) * 3.0 - 7.0;
		}
		std::vector<double>	b	= a;
		b[100] = NaN;
		for (size_t i = 1000; i < 1300; ++i)
		{
			b[i] = NaN;
		}
		CHsDataMF	data;
		HS_CHECK(Make(data, { a, b }));
		for (const int nFft : { 8, 64, 256 })
		{
			for (const EHsSpecWindow eWindow : { EHsSpecWindow::Hann, EHsSpecWindow::Rect, EHsSpecWindow::FlatTop })
			{
				const CHsSpectrumResult	r	= Calc(data, nFft, eWindow);
				for (int c = 0; c < 2; ++c)
				{
					for (const EHsSpecQuantity eQuantity : { EHsSpecQuantity::Amplitude, EHsSpecQuantity::Asd,
						EHsSpecQuantity::Psd })
					{
						int64_t					nUsed	= 0;
						const std::vector<double>	ref	= Reference(c ? b : a, nFft, eWindow, 10.0, eQuantity, nUsed);
						const CHsSpectrumLine&	line	= r.aLine[c];
						HS_CHECK(line.nUsed == nUsed && line.nUsed + line.nSkipped == (3000 - nFft) / (nFft / 2) + 1);
						HS_CHECK(c == 0 ? line.nSkipped == 0 : line.nSkipped > 0);
						double	dMax	= 0.0;
						for (const double d : ref)
						{
							dMax = std::max(dMax, d);
						}
						double	dDiff	= 0.0;
						for (int64_t k = 0; k < line.GetBins(); ++k)
						{
							dDiff = std::max(dDiff, std::fabs(line.GetValue(eQuantity, k) - ref[static_cast<size_t>(k)]));
						}
						HS_CHECK(dDiff < 1.0e-10 * dMax);
					}
				}
			}
		}
		// 全部の区切りに欠測があると、計算できない線になる
		CHsDataMF	gap;
		std::vector<double>	c(1000, 1.0);
		for (size_t i = 0; i < c.size(); i += 100)
		{
			c[i] = NaN;
		}
		HS_CHECK(Make(gap, { c }));
		const CHsSpectrumResult	r	= Calc(gap, 256, EHsSpecWindow::Hann);
		HS_CHECK(!r.aLine[0].IsValid() && r.aLine[0].GetBins() == 0 && r.aLine[0].nSkipped == 6 && r.aLine[0].nFft == 256);
		HS_CHECK(r.aLine[0].FindPeak(0.0, 100.0) == -1);
	}

	// 整数の型は、換算した値で計算する。有効範囲の外は欠測
	void TestInteger()
	{
		HSS_TMD_DATAINFO	info	= HsTestInfo("U");
		info.fSlope		= 0.01f;
		info.fOffset	= -5.0f;
		info.fMinLimit	= -100.0f;
		info.fMaxLimit	= 100.0f;
		std::vector<uint16_t>	raw;
		std::vector<double>		real;
		CHsDataMF				data;
		SRandom					rnd;
		for (int i = 0; i < 2000; ++i)
		{
			raw.push_back(static_cast<uint16_t>(i == 700 ? 60000 : 100 + rnd.Next() * 1000));
		}
		HS_CHECK(HsTestLoadU16(data, s_dir, { info }, raw));
		for (int i = 0; i < 2000; ++i)
		{
			const double	d	= data.GetData(0, i);
			real.push_back(data.GetChannel(0).IsValidValue(d) ? d : NaN);
		}
		HS_CHECK(std::isnan(real[700]) && std::fabs(real[0] - (0.01 * raw[0] - 5.0)) < 1.0e-6);
		const CHsSpectrumResult	r		= Calc(data, 128, EHsSpecWindow::Hann);
		int64_t					nUsed	= 0;
		const std::vector<double>	ref	= Reference(real, 128, EHsSpecWindow::Hann, 10.0, EHsSpecQuantity::Amplitude, nUsed);
		HS_CHECK(r.aLine[0].nUsed == nUsed && r.aLine[0].nSkipped == 2);
		for (int64_t k = 0; k < r.aLine[0].GetBins(); ++k)
		{
			HS_CHECK(std::fabs(r.aLine[0].GetValue(EHsSpecQuantity::Amplitude, k) - ref[static_cast<size_t>(k)]) < 1.0e-9);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestGroups
	// [機能]	周波数の違うチャンネル(100Hz と 40Hz)、遅れの補正、表を調べる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestGroups()
	{
		constexpr int64_t	STEPS	= 30000;
		CHsDataMF			base;
		HS_CHECK(Make(base, { std::vector<double>(1, 0.0) }));
		CHsScaleDataArray	aCh;
		aCh.Add(RealChannel("A"));
		aCh.Add(RealChannel("B", 0.5f));
		aCh.Add(RealChannel("C"));
		CHsIntArray	anGroup;
		anGroup.Add(0);
		anGroup.Add(1);
		anGroup.Add(1);
		CHsScaleDataArray	aOffset	= aCh;
		CHsDWordArray		adwStep;
		HS_CHECK(CHsDataMF::MakeGroupOffsets(aOffset, anGroup, 2, adwStep));
		CHsArray<HsDataGroupInput>	aInput;
		aInput.SetSize(2);
		std::vector<std::vector<double>>	aValue(3);
		for (int g = 0; g < 2; ++g)
		{
			HsDataGroupInput&	input	= aInput[g];
			input.dSmpRate	= g == 0 ? 100.0 : 40.0;
			input.nRateType	= HS_TMD_TIME_SEC;
			input.nRows		= g == 0 ? STEPS : STEPS * 2 / 5;
			input.abData.SetSize(input.nRows * adwStep[g]);
			for (int x = 0; x < 3; ++x)
			{
				if (anGroup[x] != g)
				{
					continue;
				}
				for (int64_t r = 0; r < input.nRows; ++r)
				{
					const double	d	= std::sin(2.0 * PI * 5.0 * static_cast<double>(r) / input.dSmpRate) * (x + 1);
					aOffset[x].SetValue(input.abData.GetData() + r * adwStep[g], d);
					aValue[x].push_back(d);
				}
			}
		}
		HSS_TMD_HEADER	header	= base.GetFileHeader();
		header.cSmpRateType		= HS_TMD_TIME_SEC;
		CHsDataMF	data;
		HS_CHECK(data.AssignGroups(header, aCh, anGroup, aInput, STEPS) == EHsLoadResult::Ok && data.IsGrouped());
		const CHsSpectrumResult	r	= Calc(data, HS_SPEC_FFT_AUTO, EHsSpecWindow::FlatTop);
		// B の遅れ(20 行 = 共通の時間軸の 50 点)の分、使える範囲は短い
		HS_CHECK(data.GetSteps() == STEPS - 50);
		HS_CHECK(r.aLine[0].dRate == 100.0 && r.aLine[0].nPoints == STEPS - 50);
		HS_CHECK(r.aLine[1].dRate == 40.0 && r.aLine[1].nPoints == (STEPS - 50) * 2 / 5);
		HS_CHECK(r.aLine[0].nFft == 4096 && r.aLine[1].nFft == 2048 && r.aLine[2].nFft == 2048);
		for (int c = 0; c < 3; ++c)
		{
			const CHsSpectrumLine&	line	= r.aLine[c];
			const int64_t			nPeak	= line.FindPeak(0.0, 100.0);
			HS_CHECK(std::fabs(line.GetFreq(nPeak) - 5.0) < line.dRate / line.nFft);
			HS_CHECK(std::fabs(line.GetValue(EHsSpecQuantity::Amplitude, nPeak) / (c + 1) - 1.0) < 0.001);
		}
		// 遅れの補正は、そのチャンネルの周波数の行で 20 点ずれる
		const CHsSpectrumResult	d		= Calc(data, 256, EHsSpecWindow::Hann, 0, 5000, 0, true);
		int64_t					nUsed	= 0;
		std::vector<double>		shifted(aValue[1].begin() + 20, aValue[1].begin() + 20 + 2000);
		const std::vector<double>	ref	= Reference(shifted, 256, EHsSpecWindow::Hann, 40.0, EHsSpecQuantity::Psd, nUsed);
		HS_CHECK(d.aLine[1].nPoints == 2000 && d.aLine[1].nUsed == nUsed);
		for (int64_t k = 0; k < d.aLine[1].GetBins(); ++k)
		{
			HS_CHECK(std::fabs(d.aLine[1].GetValue(EHsSpecQuantity::Psd, k) - ref[static_cast<size_t>(k)]) < 1.0e-9);
		}
		// コピーの表。周波数の並びが違う組は別の列。短い組の後ろは空
		CHsIntArray	anLine	= Channels(3);
		const CHsSpectrumTable	table(r, anLine, EHsSpecQuantity::Asd);
		HS_CHECK(table.GetCols() == 5 && table.GetRows() == 2048 + 2);
		HS_CHECK(table.GetText(0, 0) == "周波数[Hz]" && table.GetText(0, 2) == "周波数[Hz]");
		HS_CHECK(table.GetText(0, 1) == "A[V/√Hz]" || table.GetText(0, 1).Find("[") > 0);
		HS_CHECK(table.GetText(2, 2) == "0.01953125" && table.GetText(2, 0) == "0.0244140625");
		HS_CHECK(table.GetText(1026, 2).IsEmpty() && table.GetText(1026, 3).IsEmpty() && !table.GetText(1026, 0).IsEmpty());
		const CHsString	strCopy	= table.GetCopyText(0, 0, 1, table.GetCols() - 1);
		HS_CHECK(strCopy.Find("周波数[Hz]\t") == 0 && strCopy.Find("\n0\t") > 0);
		CHsIntArray	anOne;
		anOne.Add(2);
		const CHsSpectrumTable	one(r, anOne, EHsSpecQuantity::Amplitude);
		HS_CHECK(one.GetCols() == 2 && one.GetRows() == 1024 + 2);
		HS_CHECK(HsSpectrumUnit("gal", EHsSpecQuantity::Psd) == "gal²/Hz"
			&& HsSpectrumUnit("", EHsSpecQuantity::Asd) == "1/√Hz" && HsSpectrumUnit("V", EHsSpecQuantity::Amplitude) == "V");
	}

	// スレッド数を変えても、全部の bit が同じ
	void TestThreads()
	{
		SRandom								rnd;
		std::vector<std::vector<double>>	a(3, std::vector<double>(700000));
		for (auto& v : a)
		{
			for (double& d : v)
			{
				d = rnd.Gauss() * 1.0e3 + 1.0e5;
			}
		}
		a[1][12345] = NaN;
		CHsDataMF	data;
		HS_CHECK(Make(data, a));
		for (const int nFft : { 256, 4096, 0, 262144 })
		{
			const CHsSpectrumResult	r1	= Calc(data, nFft, EHsSpecWindow::Hann, 0, INT64_MAX / 4, 1);
			for (const int nThreads : { 2, 8, 0 })
			{
				const CHsSpectrumResult	r	= Calc(data, nFft, EHsSpecWindow::Hann, 0, INT64_MAX / 4, nThreads);
				for (int c = 0; c < 3; ++c)
				{
					HS_CHECK(r.aLine[c].nUsed == r1.aLine[c].nUsed && r.aLine[c].adPower.GetSize() == r1.aLine[c].adPower.GetSize()
						&& std::memcmp(r.aLine[c].adPower.GetData(), r1.aLine[c].adPower.GetData(),
							static_cast<size_t>(r1.aLine[c].adPower.GetSize()) * sizeof(double)) == 0);
				}
			}
		}
	}

	// 中止までの通知の回数を決める
	class CStop : public IHsProgress
	{
	public:
		explicit CStop(int n) : m_n(n)	{}
		bool	OnProgress(int64_t nDone, int64_t nTotal) override
		{
			HS_CHECK(nDone >= 0 && nDone <= nTotal);
			return --m_n >= 0;
		}
		int		m_n;
	};

	// 短い範囲、指定の誤り、中止
	void TestEdges()
	{
		CHsDataMF	data;
		HS_CHECK(Make(data, { Sine(100000, 100, 1024, 1.0) }));
		CHsSpectrumResult	r	= Calc(data, 0, EHsSpecWindow::Hann, 10, 100);
		HS_CHECK(r.aLine[0].nFft == 64 && r.aLine[0].nPoints == 100 && r.aLine[0].nUsed == 2);
		r = Calc(data, 0, EHsSpecWindow::Hann, 10, 7);
		HS_CHECK(!r.aLine[0].IsValid() && r.aLine[0].nFft == 0 && r.aLine[0].nPoints == 7);
		r = Calc(data, 4096, EHsSpecWindow::Hann, 0, 4095);
		HS_CHECK(!r.aLine[0].IsValid() && r.aLine[0].nFft == 0);
		r = Calc(data, 4096, EHsSpecWindow::Hann, 99000, 4096);		// データの終わりまでに切る
		HS_CHECK(!r.aLine[0].IsValid() && r.aLine[0].nPoints == 1000);

		CHsSpectrumResult	keep;
		const auto			Run	= [&](int nFft, int64_t nCount, IHsProgress* pProgress)
		{
			return HsCalcSpectrum(data, Channels(1), 0, nCount, nFft, EHsSpecWindow::Hann, false, keep, pProgress);
		};
		HS_CHECK(Run(1000, 5000, nullptr) == EHsAnalResult::BadArgument && Run(4, 5000, nullptr) == EHsAnalResult::BadArgument);
		HS_CHECK(Run(HS_SPEC_FFT_MAX * 2, 5000, nullptr) == EHsAnalResult::BadArgument);
		HS_CHECK(Run(256, 0, nullptr) == EHsAnalResult::NoData);
		for (const int n : { 0, 1 })
		{
			CStop	stop(n);
			HS_CHECK(Run(256, 100000, &stop) == EHsAnalResult::Canceled);
		}
		HS_CHECK(keep.aLine.IsEmpty());
		CHsSpectrumResult	out;
		CHsIntArray			anBad;
		anBad.Add(1);
		HS_CHECK(HsCalcSpectrum(data, anBad, 0, 100, 0, EHsSpecWindow::Hann, false, out) == EHsAnalResult::BadArgument);
		CHsDataMF	empty;
		HS_CHECK(HsCalcSpectrum(empty, Channels(1), 0, 100, 0, EHsSpecWindow::Hann, false, out) == EHsAnalResult::NoData);
	}

	// 1千万点 x 3チャンネルの時間
	void Bench()
	{
		SRandom								rnd;
		std::vector<std::vector<double>>	a(3, std::vector<double>(10000000));
		for (auto& v : a)
		{
			for (double& d : v)
			{
				d = rnd.Next();
			}
		}
		CHsDataMF	data;
		HS_CHECK(Make(data, a));
		for (const int nFft : { 256, 0, 1048576, 4194304 })
		{
			for (const int nThreads : { 1, 0 })
			{
				const auto	t0	= std::chrono::steady_clock::now();
				const CHsSpectrumResult	r	= Calc(data, nFft, EHsSpecWindow::Hann, 0, INT64_MAX / 4, nThreads);
				const std::chrono::duration<double>	t	= std::chrono::steady_clock::now() - t0;
				std::printf("  nFft=%d threads=%d used=%lld : %.3f s\n", r.aLine[0].nFft, nThreads,
					static_cast<long long>(r.aLine[0].nUsed), t.count());
			}
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestListTable
	// [機能]	線の一覧の表を確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	100Hz、100点の区切りで、5Hz が最大の線と、計算できない線
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestListTable()
	{
		CHsSpectrumResult	result;
		result.aLine.SetSize(2);
		CHsSpectrumLine&	a	= result.aLine[0];
		a.strName	= "a\tb\r\nc";
		a.dRate		= 100.0;
		a.nFft		= 100;
		a.nUsed		= 1234567;
		a.nSkipped	= 2;
		a.dSum		= 100.0;
		a.dSumSq	= 100.0;
		a.adPower.SetSize(51);
		for (int i = 0; i < 51; ++i)
		{
			a.adPower[i] = i == 5 ? 4.0 : i == 30 ? 2.0 : 1.0;
		}
		CHsSpectrumLine&	b	= result.aLine[1];
		b.strName	= "B";
		b.nSkipped	= 7;
		CHsIntArray	anLine;
		anLine.Add(0);
		anLine.Add(1);
		const CHsSpectrumListTable	table(result, anLine, 0.0, 50.0);
		HS_CHECK(table.GetRows() == 3 && table.GetCols() == 5);
		HS_CHECK(table.GetAllCopyText().Compare("項目名\t最大の周波数[Hz]\t周期[s]\t区切り[個]\t欠測で除外[個]\n"
			"a b  c\t5\t0.2\t1234567\t2\nB\t\t\t0\t7") == 0);
		// 画面に出ている範囲の中の最大。範囲に点がなければ空
		const CHsSpectrumListTable	high(result, anLine, 20.0, 50.0);
		HS_CHECK(high.GetText(1, 1).Compare("30") == 0 && high.GetText(1, 2).Compare("0.03333") == 0);
		const CHsSpectrumListTable	none(result, anLine, 60.0, 70.0);
		HS_CHECK(none.GetText(1, 1).IsEmpty() && none.GetText(1, 2).IsEmpty() && none.GetText(3, 0).IsEmpty());
	}
}

int main(int argc, char** argv)
{
	s_dir = fs::temp_directory_path() / HsTestTempName(u8"hs_spec_");
	fs::remove_all(s_dir);
	fs::create_directories(s_dir);
	if (argc > 1 && std::strcmp(argv[1], "--bench") == 0)
	{
		Bench();
	}
	else
	{
		TestAutoFft();
		TestAutoMissing();
		TestAmplitude();
		TestNoise();
		TestReference();
		TestInteger();
		TestGroups();
		TestThreads();
		TestEdges();
		TestListTable();
	}
	std::error_code	ec;
	fs::remove_all(s_dir, ec);
	std::printf("%d checks, %d failed\n", g_nHsTestCount, g_nHsTestFail);
	return g_nHsTestFail ? 1 : 0;
}
