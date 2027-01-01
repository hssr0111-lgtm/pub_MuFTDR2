//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	test_seismic_wave.cpp
//	目的		:	地震波形の図の計算(HsSeismicWave、HsTravelTime)を確かめる。正解は、解析解、試験の中の
//					直接の数値積分、別に Python で計算した値(scipy.signal.lsim と、IASP91 の τ(p) の積分)。
//					引数に bench を付けると、計算時間も測る
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <system_error>
#include <vector>

#include "core/HsPArrival.h"
#include "core/HsSeismicCalc.h"
#include "core/HsSeismicLayout.h"
#include "core/HsSeismicWave.h"
#include "core/HsTravelTime.h"
#include "import/HsImportCommon.h"
#include "import/HsTmdImage.h"
#include "lib/HsMeas/HsFftBand.h"
#include "lib/HsMeas/HsSaveTmd.h"
#include "HsTest.h"
#include "HsTestMseed.h"

namespace
{
	namespace fs = std::filesystem;

	constexpr double	PI	= 3.14159265358979323846;

	fs::path	s_dir;

	bool Near(double a, double b, double dTol)
	{
		const bool	bOk	= std::fabs(a - b) <= dTol;
		if (!bOk)
		{
			std::printf("  %.12g != %.12g (tol %g)\n", a, b, dTol);
		}
		return bOk;
	}

	std::string Utf8(const fs::path& path)
	{
		const std::u8string	str	= path.u8string();
		return std::string(str.begin(), str.end());
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	試験のチャンネル
	//-----------------------------------------------------------------------------------------------------------------
	struct Spec
	{
		std::string			strName;				// "NET.STA.LOC.CHA"
		std::string			strUnit		= "m/s";
		std::vector<double>	ad;						// 値(NaN は欠測)
		double				dRate		= 100.0;
		double				dAzimuth	= NAN;
		double				dDip		= NAN;
		std::string			strTag;					// 空なら strName の '.' を '_' にする
		std::string			strData;				// 空なら strName
		double				dDist		= NAN;		// 震央距離 [km]
		int64_t				nClip		= 0;
		bool				bPlace		= true;		// lat と lon
		std::string			strSite		= "site";
		std::string			strEvTime	= "2024-02-29T23:59:30";
		double				dEvDepth	= 10.0;
	};

	// 期待する時刻: データの先頭は UTC の 2024-03-01T00:00:00(時差 +09:00)
	const char* const	COMMENT		= "開始 2024/03/01-00:00:00.000000 (UTC) 時刻は+09:00";
	const char* const	START_LOCAL	= "2024/03/01-09:00:00";

	CHsScaleData MakeChannel(const Spec& spec)
	{
		HSS_TMD_DATAINFO	info	= {};
		std::string			strTag	= spec.strTag;
		if (strTag.empty())
		{
			strTag = spec.strName;
			std::replace(strTag.begin(), strTag.end(), '.', '_');
		}
		const std::string	strData	= spec.strData.empty() ? spec.strName : spec.strData;
		std::strncpy(info.szTagName, strTag.c_str(), sizeof(info.szTagName) - 1);
		std::strncpy(info.szDataName, strData.c_str(), sizeof(info.szDataName) - 1);
		std::strncpy(info.szUnit, spec.strUnit.c_str(), sizeof(info.szUnit) - 1);
		info.cDataType	= static_cast<int8_t>(HS_TMD_TYPE_R64);
		info.fSlope		= 1.0f;
		info.fMin		= 0.0f;
		info.fMax		= 1.0f;
		info.fZero		= 0.0f;
		info.fFull		= 1.0f;
		info.fMinLimit	= -1.0e30f;
		info.fMaxLimit	= 1.0e30f;
		info.cDigit		= -1;
		CHsScaleData	channel(info, true);
		CHsExtInfo&		ext	= channel.GetExt();
		if (spec.bPlace)
		{
			ext.SetReal("lat", 35.0);
			ext.SetReal("lon", 139.0);
		}
		ext.SetText("site", spec.strSite.c_str());
		if (!std::isnan(spec.dAzimuth))
		{
			ext.SetReal("azimuth", spec.dAzimuth);
			ext.SetReal("dip", spec.dDip);
		}
		if (!std::isnan(spec.dDist))
		{
			ext.SetText("ev_time", spec.strEvTime.c_str());
			ext.SetText("ev_name", "test event");
			ext.SetReal("ev_depth", spec.dEvDepth);
			ext.SetReal("ev_mag", 6.5);
			ext.SetReal("dist_km", spec.dDist);
			ext.SetReal("baz", 45.0);
		}
		if (spec.nClip > 0)
		{
			ext.SetInt("clip_n", spec.nClip);
		}
		return channel;
	}

	HSS_TMD_HEADER Header(double dRate, const char* pszStart = START_LOCAL, const char* pszComment = COMMENT)
	{
		HSS_TMD_HEADER	header	= {};
		std::memcpy(header.szMagic, HS_TMD_MAGIC_MK2, HS_TMD_MAGIC_LEN);
		header.fSmpRate		= static_cast<float>(dRate);
		header.cSmpRateType	= static_cast<int8_t>(HS_TMD_TIME_SEC);
		std::strncpy(header.szTime, pszStart, sizeof(header.szTime) - 1);
		std::strncpy(header.szzComment[0], pszComment, sizeof(header.szzComment[0]) - 1);
		return header;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Make
	// [機能]	チャンネルの指定から、データを作る
	// [引数]	data		: 作る先
	//			aSpec		: チャンネル。周波数ごとのグループになる
	//			pszStart	: 開始日時
	//			pszComment	: コメント
	// [戻値]	true:成功
	// [備考]	長さは、周波数ごとに全部同じで、一番高い周波数の点数が共通の時間軸
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool Make(CHsDataMF& data, const std::vector<Spec>& aSpec, const char* pszStart = START_LOCAL,
		const char* pszComment = COMMENT)
	{
		std::vector<double>	adRate;
		std::vector<int>	anGroup;
		double				dTop	= 0.0;
		int64_t				nSteps	= 0;
		for (const Spec& spec : aSpec)
		{
			const auto	it	= std::find(adRate.begin(), adRate.end(), spec.dRate);
			anGroup.push_back(static_cast<int>(it - adRate.begin()));
			if (it == adRate.end())
			{
				adRate.push_back(spec.dRate);
			}
			if (spec.dRate > dTop)
			{
				dTop	= spec.dRate;
				nSteps	= static_cast<int64_t>(spec.ad.size());
			}
		}
		CHsScaleDataArray	aCh;
		CHsIntArray			anG;
		for (size_t i = 0; i < aSpec.size(); ++i)
		{
			aCh.Add(MakeChannel(aSpec[i]));
			anG.Add(anGroup[i]);
		}
		CHsDWordArray	adwStep;
		if (!CHsDataMF::MakeGroupOffsets(aCh, anG, static_cast<int>(adRate.size()), adwStep))
		{
			return false;
		}
		CHsArray<HsDataGroupInput>	aGroup;
		if (!aGroup.SetSize(static_cast<int64_t>(adRate.size())))
		{
			return false;
		}
		for (size_t g = 0; g < adRate.size(); ++g)
		{
			HsDataGroupInput&	in	= aGroup[g];
			in.dSmpRate	= adRate[g];
			for (size_t i = 0; i < aSpec.size(); ++i)
			{
				if (anGroup[i] == static_cast<int>(g))
				{
					in.nRows = static_cast<int64_t>(aSpec[i].ad.size());
				}
			}
			in.abData.SetSize(in.nRows * adwStep[g]);
			for (size_t i = 0; i < aSpec.size(); ++i)
			{
				if (anGroup[i] != static_cast<int>(g))
				{
					continue;
				}
				for (int64_t r = 0; r < in.nRows; ++r)
				{
					const double	d	= std::isnan(aSpec[i].ad[r]) ? -1.0e300 : aSpec[i].ad[r];
					std::memcpy(in.abData.GetData() + r * adwStep[g] + aCh[static_cast<int64_t>(i)].GetOffsetInStep(), &d,
						sizeof(d));
				}
			}
		}
		return data.AssignGroups(Header(dTop, pszStart, pszComment), aCh, anG, aGroup, nSteps) == EHsLoadResult::Ok;
	}

	std::vector<double> Wave(int64_t n, double dRate, double dFreq, double dAmp, double dPhase = 0.0)
	{
		std::vector<double>	ad(static_cast<size_t>(n));
		for (int64_t i = 0; i < n; ++i)
		{
			ad[static_cast<size_t>(i)] = dAmp * std::sin(2.0 * PI * dFreq * static_cast<double>(i) / dRate + dPhase);
		}
		return ad;
	}

	// 3成分のチャンネル(N, E, Z の順)
	std::vector<Spec> Three(const std::string& strNsl, int64_t n, double dRate, const char* pszUnit = "m/s")
	{
		std::vector<Spec>	a(3);
		const char* const	apsz[]	= { "HHN", "HHE", "HHZ" };
		for (int c = 0; c < 3; ++c)
		{
			a[c].strName	= strNsl + apsz[c];
			a[c].strUnit	= pszUnit;
			a[c].dRate		= dRate;
			a[c].ad			= Wave(n, dRate, 1.0 + 0.3 * c, 0.01 * (c + 1), 0.4 * c);
			a[c].dAzimuth	= c == 1 ? 90.0 : 0.0;
			a[c].dDip		= c == 2 ? -90.0 : 0.0;
		}
		return a;
	}

	CHsWaveStationArray Find(const CHsDataMF& data)
	{
		CHsWaveStationArray	a;
		HsFindWaveStations(data, a);
		return a;
	}

	bool Same(const CHsDoubleArray& a, const CHsDoubleArray& b)
	{
		return a.GetSize() == b.GetSize()
			&& (a.IsEmpty() || std::memcmp(a.GetData(), b.GetData(), static_cast<size_t>(a.GetSize()) * 8) == 0);
	}

	bool SameResult(const HsWaveResult& a, const HsWaveResult& b)
	{
		bool	bOk	= a.dRate == b.dRate && a.dStartSec == b.dStartSec && a.bRotated == b.bRotated && a.bPartial == b.bPartial
			&& a.dMaxVector == b.dMaxVector && a.dIntensity == b.dIntensity && a.dMaxShort == b.dMaxShort
			&& Same(a.adIntensity, b.adIntensity) && Same(a.adFreq, b.adFreq) && Same(a.adPeriod, b.adPeriod)
			&& Same(a.adHorizontal, b.adHorizontal);
		for (int c = 0; c < 3; ++c)
		{
			bOk = bOk && a.adMaxAcc[c] == b.adMaxAcc[c] && a.adMaxVel[c] == b.adMaxVel[c]
				&& a.adMaxDisp[c] == b.adMaxDisp[c] && Same(a.adAcc[c], b.adAcc[c]) && Same(a.adVel[c], b.adVel[c])
				&& Same(a.adDisp[c], b.adDisp[c]) && Same(a.adFourier[c], b.adFourier[c])
				&& Same(a.adResponse[c], b.adResponse[c]);
		}
		return bOk;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestResponse
	// [機能]	応答の最大を、scipy.signal.lsim の値と、ステップと共振の解析解と比べる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestResponse()
	{
		std::vector<double>	a1(2000);
		std::vector<double>	a2(2000);
		for (int i = 0; i < 2000; ++i)
		{
			const double	t	= i / 100.0;
			a1[i] = 30 * std::sin(2 * PI * 1.3 * t) + 10 * std::sin(2 * PI * 7.7 * t + 1) + 5 * std::sin(2 * PI * 0.23 * t + 2);
			a2[i] = 20 * std::sin(2 * PI * 2.1 * t + 0.5) + 15 * std::sin(2 * PI * 0.6 * t);
		}
		const double	aaRef[5][4]	=		// 周期、1、2、合成
		{
			{ 0.1, 0.518372432414, 0.215109435749, 0.54045032857 },
			{ 0.5, 4.07625129367, 12.4878417429, 12.8549732881 },
			{ 1, 14.4637467039, 4.70273010118, 14.6896819244 },
			{ 5, 20.9759036468, 8.71439788488, 21.4538586828 },
			{ 20, 9.16924011158, 10.053355655, 11.7335635401 },
		};
		for (const auto& r : aaRef)
		{
			HS_CHECK(Near(HsResponseVelocity(a1.data(), nullptr, 2000, 100, r[0], 0.05), r[1], 1.0e-8 * r[1]));
			HS_CHECK(Near(HsResponseVelocity(a2.data(), nullptr, 2000, 100, r[0], 0.05), r[2], 1.0e-8 * r[2]));
			HS_CHECK(Near(HsResponseVelocity(a1.data(), a2.data(), 2000, 100, r[0], 0.05), r[3], 1.0e-8 * r[3]));
		}
		// 一定の加速度 1: v(t) = -exp(-hωt) sin(ωd t) / ωd。最大は t = atan(sqrt(1-h²)/h) / ωd
		const std::vector<double>	step(2000, 1.0);
		for (const double h : { 0.0, 0.05, 0.5 })
		{
			const double	T	= 2.0;
			const double	w	= 2 * PI / T;
			const double	wd	= w * std::sqrt(1 - h * h);
			const double	t	= (h > 0 ? std::atan(std::sqrt(1 - h * h) / h) : PI / 2) / wd;
			const double	v	= std::exp(-h * w * t) * std::sin(wd * t) / wd;
			HS_CHECK(Near(HsResponseVelocity(step.data(), nullptr, 2000, 100, T, h), v, 3.0e-4 * v));
		}
		// 共振: 定常の振幅は A / (2hω)
		const std::vector<double>	sine	= Wave(40000, 200, 1.0, 3.0);
		const double				dSteady	= 3.0 / (2 * 0.05 * 2 * PI);
		HS_CHECK(Near(HsResponseVelocity(sine.data(), nullptr, 40000, 200, 1.0, 0.05), dSteady, 2.0e-3 * dSteady));
		// 引数の誤り
		HS_CHECK(HsResponseVelocity(step.data(), nullptr, 2000, 100, 0.0, 0.05) == 0.0);
		HS_CHECK(HsResponseVelocity(step.data(), nullptr, 2000, 100, 1.0, 1.0) == 0.0);
		HS_CHECK(HsResponseVelocity(nullptr, nullptr, 2000, 100, 1.0, 0.05) == 0.0);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestFourier
	// [機能]	フーリエ振幅を、正弦波と矩形の解析解と、周波数の窓を直接畳み込んだ値と比べる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestFourier()
	{
		CHsDoubleArray	f;
		CHsDoubleArray	amp;
		// 区切りがちょうどの正弦波: 振幅 A・T/2
		std::vector<double>	in	= Wave(4096, 100, 100.0 * 205 / 4096, 2.0);
		HS_CHECK(HsFourierSpectrum(in.data(), 4096, 100, 0.0, f, amp));
		HS_CHECK(f.GetSize() == 2048 && Near(f[204], 100.0 * 205 / 4096, 1.0e-12) && Near(f[2047], 50.0, 1.0e-12));
		HS_CHECK(Near(amp[204], 2.0 * 40.96 / 2, 1.0e-9) && amp[100] < 1.0e-9 && amp[1000] < 1.0e-9);
		// 矩形のパルス: |X(f)| = A dt |sin(π f w dt) / sin(π f dt)|(f は区切りの周波数なので、平均は効かない)
		std::vector<double>	pulse(4096, 0.0);
		std::fill(pulse.begin() + 100, pulse.begin() + 150, 7.0);
		HS_CHECK(HsFourierSpectrum(pulse.data(), 4096, 100, 0.0, f, amp));
		for (const int k : { 1, 2, 10, 100, 500, 2047 })
		{
			const double	freq	= 100.0 * k / 4096;
			HS_CHECK(Near(amp[k - 1], 7.0 * 0.01 * std::fabs(std::sin(PI * freq * 50 * 0.01) / std::sin(PI * freq * 0.01)),
				1.0e-10));
		}
		// 平滑化: パワーの密な値に、周波数の窓を直接畳み込んだ値と比べる
		constexpr int		N	= 512;
		constexpr int		M	= 16384;
		constexpr double	FS	= 100.0;
		constexpr double	BW	= 1.0;
		std::vector<double>	x(N);
		uint32_t			u	= 1;
		double				dMean	= 0.0;
		for (int i = 0; i < N; ++i)
		{
			u = u * 1664525u + 1013904223u;
			x[i] = static_cast<double>(u >> 16) / 65536.0 - 0.5 + std::sin(2 * PI * 5.0 * i / FS);
			dMean += x[i] / N;
		}
		std::vector<double>	power(M);
		for (int k = 0; k < M; ++k)
		{
			double	re	= 0.0;
			double	im	= 0.0;
			for (int i = 0; i < N; ++i)
			{
				const double	p	= 2 * PI * static_cast<double>((static_cast<int64_t>(k) * i) % M) / M;
				re += (x[i] - dMean) * std::cos(p);
				im -= (x[i] - dMean) * std::sin(p);
			}
			power[k] = (re * re + im * im) / (FS * FS);
		}
		HS_CHECK(HsFourierSpectrum(x.data(), N, FS, BW, f, amp));
		const double	U		= 280.0 / (151.0 * BW);
		const auto		Kernel	= [&](double d)
		{
			const double	y	= PI * U * d / 2;
			const double	s	= std::fabs(y) < 1.0e-8 ? 1.0 : std::sin(y) / y;
			return 0.75 * U * s * s * s * s;
		};
		double	dWorst	= 0.0;
		for (int64_t i = 0; i < f.GetSize(); i += 7)
		{
			double	sum	= 0.0;
			double	w	= 0.0;
			for (int k = 0; k < M; ++k)
			{
				const double	g	= FS * k / M;
				double			d	= std::fabs(f[i] - g);
				d = std::min(d, FS - d);
				const double	v	= Kernel(d) + Kernel(FS - d);
				sum	+= v * power[k];
				w	+= v;
			}
			dWorst = std::max(dWorst, std::fabs(std::sqrt(sum / w) - amp[i]) / std::sqrt(sum / w));
		}
		std::printf("fourier smoothing error %.2e\n", dWorst);
		HS_CHECK(dWorst < 2.0e-4);
		// 間引き: 点数が多いと 4096 点程度になり、最高周波数を含み、間隔は幅の 1/4 まで
		const std::vector<double>	big	= Wave(1 << 17, 100, 3.0, 1.0);
		HS_CHECK(HsFourierSpectrum(big.data(), 1 << 17, 100, 0.4, f, amp));
		HS_CHECK(f.GetSize() > 2000 && f.GetSize() < 6000 && Near(f[f.GetSize() - 1], 50.0, 1.0e-9));
		bool	bStep	= true;
		for (int64_t i = 1; i < f.GetSize(); ++i)
		{
			bStep = bStep && f[i] > f[i - 1] && f[i] - f[i - 1] <= 0.1 + 1.0e-9;
		}
		HS_CHECK(bStep);
		HS_CHECK(!HsFourierSpectrum(x.data(), 1, FS, BW, f, amp));
		HS_CHECK(!HsFourierSpectrum(x.data(), N, FS, -1.0, f, amp));
		x[3] = NAN;
		HS_CHECK(!HsFourierSpectrum(x.data(), N, FS, BW, f, amp));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestOrient
	// [機能]	向きの行列で、地面の動きが戻ることを確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestOrient()
	{
		const double	aaSet[3][6]	=	// 方位3つ、傾き3つ
		{
			{ 30, 120, 0, 0, 0, -90 },
			{ 17, 130, 250, 10, -5, -80 },		// 直交しない
			{ 0, 120, 240, -35.3, -35.3, -35.3 },	// 3軸の地震計の形
		};
		for (const auto& s : aaSet)
		{
			double	m[3][3];
			HS_CHECK(HsOrientMatrix(s, s + 3, m));
			const double	g[3]	= { 1.5, -2.25, 0.75 };		// N, E, 上
			double			read[3];
			for (int c = 0; c < 3; ++c)
			{
				const double	az	= s[c] * PI / 180;
				const double	dip	= s[c + 3] * PI / 180;
				read[c] = std::cos(dip) * std::cos(az) * g[0] + std::cos(dip) * std::sin(az) * g[1] - std::sin(dip) * g[2];
			}
			for (int k = 0; k < 3; ++k)
			{
				HS_CHECK(Near(m[k][0] * read[0] + m[k][1] * read[1] + m[k][2] * read[2], g[k], 1.0e-12));
			}
		}
		const double	az[3]	= { 0, 0, 90 };
		const double	dip[3]	= { 0, 0, 0 };
		double			m[3][3];
		HS_CHECK(!HsOrientMatrix(az, dip, m));
		const double	nan[3]	= { NAN, 0, 0 };
		HS_CHECK(!HsOrientMatrix(nan, dip, m));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestTravelTime
	// [機能]	走時を、IASP91 の τ(p) の積分(Python)の値と、近い所の解析解と比べる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestTravelTime()
	{
		const double	aaRef[30][4]	=		// S、深さ、距離、秒
		{
			{ 0, 0, 30, 370.262 }, { 0, 0, 45, 496.964 }, { 0, 0, 60, 608.275 }, { 0, 0, 75, 703.237 }, { 0, 0, 90, 781.331 },
			{ 0, 100, 30, 359.062 }, { 0, 100, 45, 485.205 }, { 0, 100, 60, 595.952 }, { 0, 100, 75, 690.45 },
			{ 0, 100, 90, 768.163 }, { 0, 600, 30, 321.51 }, { 0, 600, 45, 443.127 }, { 0, 600, 60, 549.874 },
			{ 0, 600, 75, 641.175 }, { 0, 600, 90, 716.482 },
			{ 1, 0, 30, 670.262 }, { 1, 0, 45, 897.392 }, { 1, 0, 60, 1102.722 }, { 1, 0, 75, 1282.886 },
			{ 1, 0, 90, 1435.76 }, { 1, 100, 30, 650.456 }, { 1, 100, 45, 876.826 }, { 1, 100, 60, 1081.274 },
			{ 1, 100, 75, 1260.64 }, { 1, 100, 90, 1412.787 }, { 1, 600, 30, 579.127 }, { 1, 600, 45, 799.488 },
			{ 1, 600, 60, 997.793 }, { 1, 600, 75, 1171.789 }, { 1, 600, 90, 1319.132 },
		};
		for (const auto& r : aaRef)
		{
			const double	t	= r[0] != 0 ? HsTravelTimeS(r[2], r[1]) : HsTravelTimeP(r[2], r[1]);
			HS_CHECK(Near(t, r[3], 0.5));
		}
		// 真上と、一様な地殻の中の直線
		HS_CHECK(Near(HsTravelTimeP(0, 35), 20 / 5.8 + 15 / 6.5, 0.02));
		HS_CHECK(Near(HsTravelTimeS(0, 35), 20 / 3.36 + 15 / 3.75, 0.02));
		HS_CHECK(Near(HsTravelTimeP(0, 10), 10 / 5.8, 0.02));
		for (const double deg : { 0.3, 0.55, 1.0 })
		{
			for (const double dep : { 0.0, 10.0 })
			{
				const double	rs		= 6371 - dep;
				const double	dist	= std::sqrt(6371.0 * 6371 + rs * rs - 2 * 6371 * rs * std::cos(deg * PI / 180));
				HS_CHECK(Near(HsTravelTimeP(deg, dep), dist / 5.8, 0.15));
				HS_CHECK(Near(HsTravelTimeS(deg, dep), dist / 3.36, 0.25));
			}
		}
		// 範囲と、近い表と遠い表のつなぎ目
		HS_CHECK(HsTravelTimeS(100.01, 10) < 0 && HsTravelTimeS(100, 10) > 0 && HsTravelTimeP(180, 0) > 1200);
		HS_CHECK(HsTravelTimeP(200, 0) == HsTravelTimeP(180, 0) && HsTravelTimeP(10, 900) == HsTravelTimeP(10, 700));
		HS_CHECK(HsTravelTimeP(NAN, 0) < 0 && HsTravelTimeS(10, NAN) < 0);
		HS_CHECK(Near(HsTravelTimeP(4.999999, 33), HsTravelTimeP(5, 33), 0.01));
		bool	bOrder	= true;
		for (double deg = 0; deg < 100; deg += 0.05)
		{
			bOrder = bOrder && HsTravelTimeS(deg, 20) > HsTravelTimeP(deg, 20)
				&& HsTravelTimeP(deg + 0.05, 20) > HsTravelTimeP(deg, 20);
		}
		HS_CHECK(bOrder);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestStations
	// [機能]	観測点の一覧、震源、時差を確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestStations()
	{
		std::vector<Spec>	all;
		const auto	Append	= [&](std::vector<Spec> a)
		{
			all.insert(all.end(), a.begin(), a.end());
		};
		// 遠い観測点(1, 2, Z。向きなし)、近い観測点、震源のない観測点
		std::vector<Spec>	far		= Three("XX.FAR.00.", 100, 100);
		far[0].strName	= "XX.FAR.00.HH1";
		far[1].strName	= "XX.FAR.00.HH2";
		for (Spec& s : far)
		{
			s.dDist		= 500.0;
			s.dAzimuth	= NAN;
			s.strSite	= "far place";
		}
		std::vector<Spec>	none	= Three("XX.NONE..", 100, 100);
		std::vector<Spec>	near_	= Three("XX.NEA-1.00.", 100, 100);		// TAG の '-' は '_' になる
		for (Spec& s : near_)
		{
			s.strTag	= s.strName;
			std::replace(s.strTag.begin(), s.strTag.end(), '.', '_');
			std::replace(s.strTag.begin(), s.strTag.end(), '-', '_');
			s.strData	= s.strName + " some site name";
			s.dDist		= 100.0;
			s.nClip		= 3;
			s.strUnit	= "m/s2";
		}
		Append(far);
		Append(none);
		Append(near_);
		// 計算して加えたもの、単位の違うもの、位置のないもの、2成分だけ、周波数の違う組
		std::vector<Spec>	calc	= Three("XX.CAL.00.", 100, 100);
		for (Spec& s : calc)
		{
			s.strTag = "XX_CAL_00_" + s.strName.substr(10) + "_ACC";
		}
		std::vector<Spec>	unit	= Three("XX.UNI.00.", 100, 100, "V");
		std::vector<Spec>	place	= Three("XX.PLA.00.", 100, 100);
		for (Spec& s : place)
		{
			s.bPlace	= false;		// 位置も地点名もなければ対象にしない
			s.strSite	= "";
		}
		std::vector<Spec>	two		= Three("XX.TWO.00.", 100, 100);
		two.pop_back();
		std::vector<Spec>	rate	= Three("XX.RAT.00.", 100, 100);
		rate[2].dRate = 50.0;
		rate[2].ad.resize(50);
		Append(calc);
		Append(unit);
		Append(place);
		Append(two);
		Append(rate);
		CHsDataMF	data;
		HS_CHECK(Make(data, all));
		const CHsWaveStationArray	a	= Find(data);
		HS_CHECK(a.GetSize() == 3);
		if (a.GetSize() != 3)
		{
			return;
		}
		HS_CHECK(a[0].strCode == "XX.NEA-1.00.HH" && a[1].strCode == "XX.FAR.00.HH" && a[2].strCode == "XX.NONE..HH");
		HS_CHECK(a[0].bAccel && a[0].bEvent && a[0].nClip == 9 && a[0].bNorthEast && a[0].bOriented);
		HS_CHECK(!a[1].bAccel && a[1].bEvent && !a[1].bNorthEast && !a[1].bOriented && a[1].strSite == "far place");
		HS_CHECK(!a[2].bEvent && a[2].dDistKm == 0.0 && a[2].dPSec < 0);
		HS_CHECK(a[1].anCh[0] == 0 && a[1].anCh[2] == 2 && a[0].dRate == 100.0);
		// 時差: 先頭は UTC 00:00:00、発生は 30秒前
		HS_CHECK(Near(a[0].dEventPos, -30.0, 1.0e-9) && Near(a[0].dDistDeg, 100.0 / 111.19492664455873, 1.0e-9));
		HS_CHECK(a[0].dDepthKm == 10 && a[0].dMag == 6.5 && a[0].strEvent == "test event" && a[0].dBaz == 45);
		HS_CHECK(a[0].dPSec == HsTravelTimeP(a[0].dDistDeg, 10) && a[0].dSSec == HsTravelTimeS(a[0].dDistDeg, 10));
		// 時差のいろいろ。コメントがなければ震源は使わない
		const auto	EventPos	= [&](const char* pszStart, const char* pszComment, bool& bEvent)
		{
			std::vector<Spec>	s	= near_;
			CHsDataMF			d;
			HS_CHECK(Make(d, s, pszStart, pszComment));
			const CHsWaveStationArray	b	= Find(d);
			bEvent = b.GetSize() == 1 && b[0].bEvent;
			return bEvent ? b[0].dEventPos : 0.0;
		};
		bool	bEvent	= false;
		HS_CHECK(Near(EventPos("2024/03/01-00:00:00", "開始 2024/03/01-00:00:00.000000 (UTC)", bEvent), -30, 1e-9) && bEvent);
		HS_CHECK(Near(EventPos("2024/02/29-20:30:00", "開始 2024/03/01-00:00:00.000000 (UTC) 時刻は-03:30 (local)", bEvent),
			-30, 1e-9) && bEvent);
		EventPos(START_LOCAL, "", bEvent);
		HS_CHECK(!bEvent);
		EventPos(START_LOCAL, "memo", bEvent);
		HS_CHECK(!bEvent);
		EventPos("bad", COMMENT, bEvent);
		HS_CHECK(!bEvent);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestWaveforms
	// [機能]	正弦波の加速度、速度、変位、震度を、解析解と比べる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	表示の範囲は、計算で広げた範囲の端から離れた中央にする
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestWaveforms()
	{
		constexpr int	N	= 40000;		// 100Hz で 400秒
		const double	aAmp[3]	= { 0.02, 0.01, 0.005 };
		const double	f		= 1.0;
		const double	w		= 2 * PI * f;
		for (const bool bAccel : { false, true })
		{
			std::vector<Spec>	a	= Three("XX.SIN.00.", N, 100, bAccel ? "m/s2" : "m/s");
			for (int c = 0; c < 3; ++c)
			{
				a[c].ad = Wave(N, 100, f, aAmp[c], 0.7 * c);
				for (double& d : a[c].ad)
				{
					d += 0.3;		// 平均は引かれる
				}
			}
			CHsDataMF	data;
			HS_CHECK(Make(data, a));
			const CHsWaveStationArray	st	= Find(data);
			HS_CHECK(st.GetSize() == 1);
			HsWaveSetting	setting;
			setting.eRange	= EHsWaveRange::View;
			HsWaveResult	r;
			const int64_t	nFrom	= 17000;
			const int64_t	nTo		= 22999;
			HS_CHECK(HsCalcWave(data, st[0], setting, nFrom, nTo, r) == EHsAnalResult::Ok);
			HS_CHECK(r.adAcc[0].GetSize() == 6000 && r.dStartSec == 170.0 && r.dRate == 100.0 && !r.bPartial && r.bRotated);
			double	dErr[3]	= {};
			for (int c = 0; c < 3; ++c)
			{
				const double	A	= aAmp[c] * 100;		// cm
				for (int64_t i = 0; i < r.adAcc[c].GetSize(); ++i)
				{
					const double	t	= static_cast<double>(nFrom + i) / 100;
					const double	x	= w * t + 0.7 * c;
					// 速度計: v = A sin。加速度計: a = A sin
					const double	acc		= bAccel ? A * std::sin(x) : A * w * std::cos(x);
					const double	vel		= bAccel ? -A / w * std::cos(x) : A * std::sin(x);
					const double	disp	= bAccel ? -A / (w * w) * std::sin(x) : -A / w * std::cos(x);
					dErr[0] = std::max(dErr[0], std::fabs(r.adAcc[c][i] - acc) / (bAccel ? A : A * w));
					dErr[1] = std::max(dErr[1], std::fabs(r.adVel[c][i] - vel) / (bAccel ? A / w : A));
					dErr[2] = std::max(dErr[2], std::fabs(r.adDisp[c][i] - disp) / (bAccel ? A / (w * w) : A / w));
				}
				const double	dAccAmp	= bAccel ? A : A * w;
				HS_CHECK(Near(r.adMaxAcc[c], dAccAmp, 2.0e-3 * dAccAmp));
			}
			std::printf("waveform %s error acc %.1e vel %.1e disp %.1e\n", bAccel ? "accel" : "velocity", dErr[0], dErr[1],
				dErr[2]);
			HS_CHECK(dErr[0] < 2.0e-3 && dErr[1] < 2.0e-3 && dErr[2] < 2.0e-3);
			// 震度: 3成分の合成を、点ごとの式から求める。フィルターの 1Hz の倍率は気象庁の式
			const double	y		= f / 10;
			const double	dPoly	= 1 + 0.694 * y * y + 0.241 * std::pow(y, 4) + 0.0557 * std::pow(y, 6)
				+ 0.009664 * std::pow(y, 8) + 0.00134 * std::pow(y, 10) + 0.000155 * std::pow(y, 12);
			const double	dGain	= std::sqrt(1 - std::exp(-std::pow(f / 0.5, 3))) * std::sqrt(1 / f) / std::sqrt(dPoly);
			std::vector<double>	sum;
			for (int64_t i = nFrom; i <= nTo; ++i)
			{
				double	s	= 0.0;
				for (int c = 0; c < 3; ++c)
				{
					const double	amp	= aAmp[c] * 100 * (bAccel ? 1.0 : w) * dGain;
					const double	v	= amp * std::sin(w * static_cast<double>(i) / 100 + 0.7 * c + (bAccel ? 0 : PI / 2));
					s += v * v;
				}
				sum.push_back(std::sqrt(s));
			}
			std::sort(sum.begin(), sum.end(), std::greater<double>());
			const double	dExpect	= 2 * std::log10(sum[29]) + 0.94;
			HS_CHECK(Near(r.dIntensity, dExpect, 0.005));
			HS_CHECK(Near(r.dMaxShort, dExpect, 0.02));
			HS_CHECK(r.adIntensity.GetSize() == 6000 && Near(r.adIntensity[5999], dExpect, 0.02));
			HS_CHECK(r.dMaxVector >= r.adMaxAcc[0] && r.dMaxVector <= std::hypot(r.adMaxAcc[0], r.adMaxAcc[1], r.adMaxAcc[2]));
			// フーリエと応答
			HS_CHECK(r.adFreq.GetSize() == r.adFourier[0].GetSize() && r.adFreq.GetSize() > 100);
			HS_CHECK(r.adPeriod.GetSize() == 120 && Near(r.adPeriod[0], 0.05, 1e-12) && Near(r.adPeriod[119], 50, 1e-9));
			for (int64_t i = 0; i < r.adPeriod.GetSize(); ++i)
			{
				const double	ns	= r.adResponse[0][i];
				const double	ew	= r.adResponse[1][i];
				HS_CHECK(r.adHorizontal[i] >= std::max(ns, ew) * (1 - 1e-12) && r.adHorizontal[i] <= std::hypot(ns, ew) * (1 + 1e-12));
				HS_CHECK(ns == HsResponseVelocity(r.adAcc[0].GetData(), nullptr, 6000, 100, r.adPeriod[i], 0.05));
			}
			// 短い範囲では、長い周期と短い周期がない
			setting.dSmoothHz = 0.0;
			HsWaveResult	s;
			HS_CHECK(HsCalcWave(data, st[0], setting, 17000, 17999, s) == EHsAnalResult::Ok);
			HS_CHECK(s.adPeriod.GetSize() > 0 && s.adPeriod[s.adPeriod.GetSize() - 1] <= 10.0 && s.adPeriod[0] >= 0.05);
			HS_CHECK(s.adFreq.GetSize() == HsFftSize(1000) / 2);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestRotate
	// [機能]	人工的に回した記録が、元の N・E・上に戻ることと、bRotated を確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestRotate()
	{
		constexpr int		N	= 3000;
		const std::vector<double>	g[3]	= { Wave(N, 100, 1.3, 0.02), Wave(N, 100, 2.1, 0.03, 1), Wave(N, 100, 0.7, 0.01, 2) };
		std::vector<Spec>	truth	= Three("XX.ROT.00.", N, 100);
		for (int c = 0; c < 3; ++c)
		{
			truth[c].ad = g[c];
		}
		CHsDataMF	ref;
		HS_CHECK(Make(ref, truth));
		HsWaveSetting	setting;
		HsWaveResult	want;
		HS_CHECK(HsCalcWave(ref, Find(ref)[0], setting, 0, 0, want) == EHsAnalResult::Ok);
		HS_CHECK(want.bRotated);
		const double	aaSet[2][6]	= { { 30, 120, 0, 0, 0, -90 }, { 17, 130, 250, 10, -5, -80 } };
		for (const auto& s : aaSet)
		{
			std::vector<Spec>	turned	= truth;
			const char* const	apsz[]	= { "XX.ROT.00.HH1", "XX.ROT.00.HH2", "XX.ROT.00.HHZ" };
			for (int c = 0; c < 3; ++c)
			{
				const double	az	= s[c] * PI / 180;
				const double	dip	= s[c + 3] * PI / 180;
				turned[c].strName	= apsz[c];
				turned[c].dAzimuth	= s[c];
				turned[c].dDip		= s[c + 3];
				for (int i = 0; i < N; ++i)
				{
					turned[c].ad[i] = std::cos(dip) * std::cos(az) * g[0][i] + std::cos(dip) * std::sin(az) * g[1][i]
						- std::sin(dip) * g[2][i];
				}
			}
			CHsDataMF	data;
			HS_CHECK(Make(data, turned));
			const CHsWaveStationArray	st	= Find(data);
			HS_CHECK(st.GetSize() == 1 && st[0].bOriented && !st[0].bNorthEast);
			HsWaveResult	got;
			HS_CHECK(HsCalcWave(data, st[0], setting, 0, 0, got) == EHsAnalResult::Ok);
			HS_CHECK(got.bRotated);
			double	dErr	= 0.0;
			for (int c = 0; c < 3; ++c)
			{
				for (int i = 0; i < N; ++i)
				{
					dErr = std::max({ dErr, std::fabs(got.adAcc[c][i] - want.adAcc[c][i]),
						std::fabs(got.adVel[c][i] - want.adVel[c][i]), std::fabs(got.adDisp[c][i] - want.adDisp[c][i]) });
				}
			}
			HS_CHECK(dErr < 1.0e-9);
			// 直さない指定
			HsWaveSetting	raw;
			raw.bRotate = false;
			HS_CHECK(HsCalcWave(data, st[0], raw, 0, 0, got) == EHsAnalResult::Ok);
			HS_CHECK(!got.bRotated && std::fabs(got.adMaxAcc[0] - want.adMaxAcc[0]) > 1.0);
		}
		// 向きがないとき
		const auto	Rotated	= [&](const char* pszN, const char* pszE, double azN, double azE, bool bRotate)
		{
			std::vector<Spec>	s	= truth;
			s[0].strName	= std::string("XX.ROT.00.HH") + pszN;
			s[1].strName	= std::string("XX.ROT.00.HH") + pszE;
			s[0].dAzimuth	= azN;
			s[1].dAzimuth	= azE;
			s[2].dAzimuth	= NAN;
			CHsDataMF	data;
			HS_CHECK(Make(data, s));
			HsWaveSetting	set;
			set.bRotate = bRotate;
			HsWaveResult	r;
			HS_CHECK(HsCalcWave(data, Find(data)[0], set, 0, 0, r) == EHsAnalResult::Ok);
			return r.bRotated;
		};
		HS_CHECK(Rotated("N", "E", NAN, NAN, true));
		HS_CHECK(!Rotated("1", "2", NAN, NAN, true));
		HS_CHECK(Rotated("N", "E", 359.95, 90.05, false));
		HS_CHECK(!Rotated("N", "E", 0.5, 90.0, false));
		HS_CHECK(!Rotated("N", "E", 10, 100, true));		// Z の向きがないので直せない
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestLayouts
	// [機能]	1枚の表、周波数の違うグループ、疎なグループで同じ結果になること、欠測、自動の範囲、スレッド数、
	//			中止、点数の上限を確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestLayouts()
	{
		constexpr int	N	= 60000;		// 100Hz で 600秒
		std::vector<Spec>	a	= Three("XX.LAY.00.", N, 100);
		for (Spec& s : a)
		{
			s.dDist		= 300.0;
			s.strEvTime	= "2024-03-01T00:04:10";		// 先頭の 250秒後
			for (int i = 0; i < 20000; ++i)		// 先頭は欠測(疎にする)
			{
				s.ad[i] = NAN;
			}
		}
		a[1].ad[41000] = NAN;			// 途中の欠測
		a[2].ad[41001] = NAN;
		CHsDataMF	table;
		HS_CHECK(Make(table, a));
		std::vector<Spec>	fast	= Three("XX.FST.00.", N * 2, 200);
		std::vector<Spec>	both	= a;
		both.insert(both.end(), fast.begin(), fast.end());
		for (Spec& s : both)
		{
			if (s.strName.find("FST") != std::string::npos)
			{
				s.bPlace	= false;
				s.strSite	= "";
			}
		}
		CHsDataMF	grouped;
		HS_CHECK(Make(grouped, both));
		HS_CHECK(grouped.IsGrouped() && !table.IsGrouped());
		CHsDataMF	sparse	= table;
		{
			const uint8_t*	pTop	= sparse.GetRawData();
			std::vector<uint8_t>	blank(pTop, pTop + sparse.GetStepSize());
			HS_CHECK(sparse.MakeSparse(0, blank.data()));
		}
		HS_CHECK(sparse.IsSparse());
		const CHsWaveStationArray	st[3]	= { Find(table), Find(grouped), Find(sparse) };
		HS_CHECK(st[0].GetSize() == 1 && st[1].GetSize() == 1 && st[2].GetSize() == 1);
		const CHsDataMF* const	apData[3]	= { &table, &grouped, &sparse };
		HsWaveSetting	setting;
		for (const EHsWaveRange eRange : { EHsWaveRange::Auto, EHsWaveRange::All, EHsWaveRange::View })
		{
			setting.eRange = eRange;
			HsWaveResult	r[3];
			for (int i = 0; i < 3; ++i)
			{
				const int64_t	nScale	= i == 1 ? 2 : 1;
				HS_CHECK(HsCalcWave(*apData[i], st[i][0], setting, 30000 * nScale, 50000 * nScale - 1, r[i])
					== EHsAnalResult::Ok);
			}
			HS_CHECK(SameResult(r[0], r[1]));
			HS_CHECK(SameResult(r[0], r[2]));
			if (eRange == EHsWaveRange::All)
			{
				// 欠測: 途切れのない一番長い所。20000～40999 (41000, 41001 が欠測)と、41002～ なら後者は 18998 点
				HS_CHECK(r[0].bPartial && r[0].adAcc[0].GetSize() == 21000 && r[0].dStartSec == 200.0);
			}
			if (eRange == EHsWaveRange::View)
			{
				HS_CHECK(r[0].bPartial && r[0].adAcc[0].GetSize() == 11000 && r[0].dStartSec == 300.0);
			}
		}
		// 自動の範囲: 発生は先頭の 30秒前。S-P から長さを決める
		std::vector<Spec>	auto_	= Three("XX.AUT.00.", N, 100);
		for (Spec& s : auto_)
		{
			s.dDist		= 1500.0;
			s.strEvTime	= "2024-03-01T00:00:30";		// 先頭の 30秒後
		}
		CHsDataMF	d;
		HS_CHECK(Make(d, auto_));
		const CHsWaveStationArray	sa	= Find(d);
		setting.eRange = EHsWaveRange::Auto;
		HsWaveResult	r;
		HS_CHECK(HsCalcWave(d, sa[0], setting, 0, 0, r) == EHsAnalResult::Ok);
		const double	dP		= sa[0].dEventPos + sa[0].dPSec;
		const double	dLen	= std::max(60.0, 4 * (sa[0].dSSec - sa[0].dPSec));
		const double	dFrom	= dP - std::max(10.0, 0.1 * dLen);
		HS_CHECK(sa[0].dEventPos == 30.0 && r.dStartSec == std::ceil(dFrom * 100) / 100 && !r.bPartial);
		std::printf("auto start %.3f len %lld from %.6f to %.6f\n", r.dStartSec,
			static_cast<long long>(r.adAcc[0].GetSize()), dFrom, dP + dLen);
		HS_CHECK(r.adAcc[0].GetSize() == std::min<int64_t>(N - 1, static_cast<int64_t>(std::floor((dP + dLen) * 100)))
			- static_cast<int64_t>(std::ceil(dFrom * 100)) + 1);
		// 範囲がデータにかからなければ全体。S がなければ 2400 秒
		std::vector<Spec>	out_	= auto_;
		for (Spec& s : out_)
		{
			s.strEvTime = "2024-03-02T00:00:00";
		}
		HS_CHECK(Make(d, out_));
		HS_CHECK(HsCalcWave(d, Find(d)[0], setting, 0, 0, r) == EHsAnalResult::Ok && r.adAcc[0].GetSize() == N);
		for (Spec& s : out_)
		{
			s.strEvTime	= "2024-02-29T23:50:00";
			s.dDist		= 111.19492664455873 * 120;		// S は届かない
		}
		HS_CHECK(Make(d, out_));
		const CHsWaveStationArray	sb	= Find(d);
		HS_CHECK(sb[0].dSSec < 0 && sb[0].dPSec > 0);
		HS_CHECK(HsCalcWave(d, sb[0], setting, 0, 0, r) == EHsAnalResult::Ok);
		const double	dStart	= std::ceil((sb[0].dEventPos + sb[0].dPSec - 240) * 100) / 100;
		HS_CHECK(dStart > 0 && r.dStartSec == dStart && r.adAcc[0].GetSize() == N - std::llround(dStart * 100));

		// スレッド数によらない。進捗と中止
		struct Progress : IHsProgress
		{
			int		nCount	= 0;
			int		nStop	= 0;
			int64_t	nLast	= 0;
			bool	bOrder	= true;

			bool OnProgress(int64_t nDone, int64_t nTotal) override
			{
				bOrder	= bOrder && nDone >= nLast && nDone <= nTotal;
				nLast	= nDone;
				return ++nCount != nStop;
			}
		};
		setting.eRange = EHsWaveRange::All;
		HsWaveResult	one;
		Progress		count;
		HS_CHECK(HsCalcWave(table, st[0][0], setting, 0, 0, one, &count, 1) == EHsAnalResult::Ok);
		HS_CHECK(count.bOrder && count.nCount > 5);
		for (const int nThreads : { 2, 8 })
		{
			HsWaveResult	many;
			HS_CHECK(HsCalcWave(table, st[0][0], setting, 0, 0, many, nullptr, nThreads) == EHsAnalResult::Ok);
			HS_CHECK(SameResult(one, many));
		}
		for (int nStop = 1; nStop <= count.nCount; ++nStop)
		{
			Progress		stop;
			stop.nStop = nStop;
			HsWaveResult	keep;
			keep.dRate = -1.0;
			HS_CHECK(HsCalcWave(table, st[0][0], setting, 0, 0, keep, &stop, 1) == EHsAnalResult::Canceled);
			HS_CHECK(keep.dRate == -1.0 && keep.adAcc[0].IsEmpty());
		}
		// 範囲の誤り
		HsWaveResult	keep;
		keep.dRate	= -1.0;
		setting.eRange = EHsWaveRange::View;
		HS_CHECK(HsCalcWave(table, st[0][0], setting, 0, 19999, keep) == EHsAnalResult::NoData);
		HS_CHECK(HsCalcWave(table, st[0][0], setting, 20000, 20010, keep) == EHsAnalResult::NoData);
		HsWaveStation	bad	= st[0][0];
		bad.anCh[1] = 99;
		HS_CHECK(HsCalcWave(table, bad, setting, 0, 30000, keep) == EHsAnalResult::BadArgument);
		setting.eInteg		= EHsWaveInteg::LowCut;
		setting.dLowCutSec = 0.0;
		HS_CHECK(HsCalcWave(table, st[0][0], setting, 0, 30000, keep) == EHsAnalResult::BadArgument);
		HS_CHECK(keep.dRate == -1.0);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Quake
	// [機能]	決まった時刻に揺れ始める波形を作る
	// [引数]	n		: 点数
	//			dRate	: 周波数 [Hz]
	//			dOnset	: 揺れ始め [s]。NaN は雑音だけ
	//			dAmp	: 揺れの振幅。雑音は ±1
	//			nSeed	: 雑音の種
	// [戻値]	波形。1000 の片寄りを含む
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::vector<double> Quake(int64_t n, double dRate, double dOnset, double dAmp, uint32_t nSeed)
	{
		std::vector<double>	ad(static_cast<size_t>(n));
		for (int64_t i = 0; i < n; ++i)
		{
			nSeed = nSeed * 1664525u + 1013904223u;
			const double	t	= static_cast<double>(i) / dRate - dOnset;
			ad[static_cast<size_t>(i)] = 1000.0 + (nSeed >> 8) / 8388608.0 - 1.0
				+ (t >= 0.0 ? dAmp * std::exp(-t / 20.0) * std::sin(2.0 * PI * 4.0 * t) : 0.0);
		}
		return ad;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestPicks
	// [機能]	P波の到着の検出を、揺れ始めの分かっている波形で確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestPicks()
	{
		// 揺れ始めの点=================================================================================
		double	dWorst	= 0.0;
		for (const double dRate : { 20.0, 50.0, 100.0, 200.0 })
		{
			for (uint32_t nSeed = 1; nSeed <= 20; ++nSeed)
			{
				const int64_t				n		= static_cast<int64_t>(60 * dRate);
				const double				dOnset	= 20.0 + 0.37 * nSeed;
				const std::vector<double>	ad		= Quake(n, dRate, dOnset, 30.0, nSeed);
				const int64_t				nPick	= HsPickOnset(ad.data(), n, dRate, 0, n);
				HS_CHECK(nPick >= 0);
				dWorst = std::max(dWorst, std::fabs(static_cast<double>(nPick) / dRate - dOnset));
			}
		}
		std::printf("onset error max %.3f s\n", dWorst);
		HS_CHECK(dWorst <= 0.15);
		// 見つからない場合
		const std::vector<double>	noise	= Quake(6000, 100, NAN, 0, 7);
		const std::vector<double>	quake	= Quake(6000, 100, 30, 30, 7);
		const std::vector<double>	flat(6000, 5.0);
		HS_CHECK(HsPickOnset(noise.data(), 6000, 100, 0, 6000) == -1 && HsPickOnset(flat.data(), 6000, 100, 0, 6000) == -1);
		HS_CHECK(HsPickOnset(quake.data(), 6000, 100, 0, 2500) == -1);		// 探す範囲の後
		HS_CHECK(HsPickOnset(nullptr, 6000, 100, 0, 6000) == -1 && HsPickOnset(quake.data(), 0, 100, 0, 0) == -1
			&& HsPickOnset(quake.data(), 6000, NAN, 0, 6000) == -1 && HsPickOnset(quake.data(), 6000, 1, 0, 6000) == -1
			&& HsPickOnset(quake.data(), 50, 100, 0, 50) == -1);

		// 観測点=======================================================================================
		constexpr int	N			= 20000;		// 100Hz で 200秒。データの先頭は 2024-03-01T00:00:00
		const double	adDist[]	= { 60.0, 90.0, 120.0, 150.0, 180.0 };
		const auto		Network		= [&](CHsDataMF& data, const char* pszEvent, double dEvent, double dExtra)
		{
			std::vector<Spec>	all;
			for (int s = 0; s < 5; ++s)
			{
				std::vector<Spec>	a		= Three("XX.P0" + std::to_string(s) + ".00.", N, 100);
				const double		dOnset	= dEvent + HsTravelTimeP(adDist[s] / (6371.0 * PI / 180.0), 10.0) + dExtra;
				for (Spec& spec : a)
				{
					spec.dDist		= adDist[s];
					spec.strEvTime	= pszEvent;
					spec.ad			= Quake(N, 100, s == 4 ? NAN : dOnset, 30.0, 100 + s);		// 最後は雑音だけ
				}
				all.insert(all.end(), a.begin(), a.end());
			}
			return Make(data, all);
		};
		// 発生時刻の秒が分かる地震。揺れは計算値の 1.5秒後
		CHsDataMF	data;
		HS_CHECK(Network(data, "2024-03-01T00:00:50", 50.0, 1.5));
		const CHsWaveStationArray	theory	= Find(data);
		CHsWaveStationArray			st		= theory;
		HS_CHECK(st.GetSize() == 5);
		HsPickArrivals(data, st);
		for (int s = 0; s < 5 && st.GetSize() == 5; ++s)
		{
			const double	dP	= theory[s].dEventPos + theory[s].dPSec;
			HS_CHECK(!theory[s].bOriginMinute && theory[s].eArrival == EHsArrival::Theory && theory[s].dPPos == dP
				&& theory[s].dSPos == theory[s].dEventPos + theory[s].dSSec);
			HS_CHECK(st[s].eArrival == (s == 4 ? EHsArrival::Theory : EHsArrival::Picked) && st[s].dOriginShift == 0.0);
			HS_CHECK(s == 4 ? st[s].dPPos == dP : Near(st[s].dPPos, dP + 1.5, 0.1));
			HS_CHECK(Near(st[s].dSPos - st[s].dPPos, st[s].dSSec - st[s].dPSec, 1e-9));
		}
		// 秒の分からない地震。本当の発生は 33.7秒後
		CHsDataMF	minute;
		HS_CHECK(Network(minute, "2024-03-01T00:01:00", 93.7, 0.0));
		CHsWaveStationArray	sm	= Find(minute);
		HS_CHECK(sm.GetSize() == 5 && sm[0].bOriginMinute);
		HsPickArrivals(minute, sm);
		for (int s = 0; s < 5 && sm.GetSize() == 5; ++s)
		{
			HS_CHECK(sm[s].eArrival == (s == 4 ? EHsArrival::Origin : EHsArrival::Picked));
			HS_CHECK(Near(sm[s].dOriginShift, 33.7, 0.1) && Near(sm[s].dEventPos, 93.7, 0.1)
				&& Near(sm[s].dPPos, 93.7 + sm[s].dPSec, 0.15));
		}
		// スレッド数によらない。震源のないデータは、そのまま
		for (const int nThreads : { 1, 3, 8 })
		{
			CHsWaveStationArray	sn	= Find(minute);
			HsPickArrivals(minute, sn, nThreads);
			for (int s = 0; s < 5 && sn.GetSize() == 5; ++s)
			{
				HS_CHECK(sn[s].dPPos == sm[s].dPPos && sn[s].dSPos == sm[s].dSPos && sn[s].eArrival == sm[s].eArrival);
			}
		}
		// 横分割の地点も、同じ位置を使う
		for (const auto& [pData, pStation] : { std::pair(&data, &st), std::pair(&minute, &sm) })
		{
			CHsLayoutPointArray	aPoint;
			HS_CHECK(HsFindLayoutPoints(*pData, aPoint) && aPoint.GetSize() == 5);
			int	nSame	= 0;
			for (int64_t i = 0; i < aPoint.GetSize(); ++i)
			{
				for (int64_t k = 0; k < pStation->GetSize(); ++k)
				{
					const HsWaveStation&	station	= (*pStation)[k];
					nSame += aPoint[i].dDistKm == station.dDistKm && Near(aPoint[i].dPPos, station.dPPos, 1e-9)
						&& Near(aPoint[i].dSPos, station.dSPos, 1e-9) && aPoint[i].dEventPos == station.dEventPos ? 1 : 0;
				}
			}
			HS_CHECK(nSame == 5);
		}
		CHsDataMF	none;
		HS_CHECK(Make(none, Three("XX.NON.00.", N, 100)));
		CHsWaveStationArray	so	= Find(none);
		HsPickArrivals(none, so);
		HS_CHECK(so.GetSize() == 1 && so[0].eArrival == EHsArrival::None && std::isnan(so[0].dPPos) && std::isnan(so[0].dSPos));

		// P波の前後の範囲===============================================================================
		HsWaveSetting	setting;
		HsWaveResult	r;
		setting.eRange		= EHsWaveRange::PWave;
		setting.dPreSec		= 5.0;
		setting.dPostSec	= 20.0;
		const double	dP	= st[0].dPPos;
		HS_CHECK(HsCalcWave(data, st[0], setting, 0, 0, r) == EHsAnalResult::Ok);
		HS_CHECK(r.dAxisStart == dP - 5.0 && r.dAxisEnd == dP + 20.0 && Near(r.dStartSec, dP - 5.0, 0.0101)
			&& r.dStartSec >= r.dAxisStart && std::llabs(r.adAcc[0].GetSize() - 2500) <= 1);
		// 記録の前と後は、軸だけが広がる
		setting.dPreSec		= 100.0;
		setting.dPostSec	= 300.0;
		HS_CHECK(HsCalcWave(data, st[0], setting, 0, 0, r) == EHsAnalResult::Ok);
		HS_CHECK(r.dAxisStart == dP - 100.0 && r.dAxisEnd == dP + 300.0 && r.dStartSec == 0.0
			&& r.adAcc[0].GetSize() == N && !r.bPartial);
		// P波が分からなければ全体。使えない値
		HS_CHECK(HsCalcWave(none, so[0], setting, 0, 0, r) == EHsAnalResult::Ok && r.adAcc[0].GetSize() == N
			&& r.dAxisStart == 0.0 && r.dAxisEnd == (N - 1) / 100.0);
		for (const double dBad : { -1.0, static_cast<double>(NAN), 1.0e9 })
		{
			setting.dPreSec = dBad;
			HS_CHECK(HsCalcWave(data, st[0], setting, 0, 0, r) == EHsAnalResult::BadArgument);
		}
		setting.dPreSec		= 5.0;
		setting.dPostSec	= 0.0;
		HS_CHECK(HsCalcWave(data, st[0], setting, 0, 0, r) == EHsAnalResult::BadArgument);
		// 自動: P波が記録より少し前なら、軸をそこまで広げる
		HsWaveStation	early	= st[0];
		early.dPPos	= -8.0;
		early.dSPos	= 0.0;
		setting	= HsWaveSetting();
		HS_CHECK(HsCalcWave(data, early, setting, 0, 0, r) == EHsAnalResult::Ok && r.dStartSec == 0.0
			&& r.dAxisStart == -10.0);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestLimit
	// [機能]	1成分の点数の上限を確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestLimit()
	{
		std::vector<Spec>	a	= Three("XX.BIG.00.", HS_WAVE_MAX_POINTS + 1, 100);
		CHsDataMF	data;
		HS_CHECK(Make(data, a));
		const CHsWaveStationArray	st	= Find(data);
		HsWaveSetting	setting;
		HsWaveResult	r;
		HS_CHECK(HsCalcWave(data, st[0], setting, 0, 0, r) == EHsAnalResult::OutOfRange);
		setting.eRange = EHsWaveRange::View;
		HS_CHECK(HsCalcWave(data, st[0], setting, 1000000, 1001999, r) == EHsAnalResult::Ok && r.adAcc[0].GetSize() == 2000);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestImport
	// [機能]	miniSEED を読み込んだデータと、TMD に保存して開き直したデータで、震源の位置が合うことを確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	データは UTC の 2024-02-29T23:59:00 から。時差 +09:00 で読む
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestImport()
	{
		const auto	Put	= [](const char* pszName, const std::string& str)
		{
			std::ofstream(s_dir / pszName, std::ios::binary | std::ios::trunc) << str;
		};
		Put("MSEED.cfg", "[EVENT]\nLat=36.5\nLon=141\nDepth=24\nTime=2024-02-29T23:59:30\nMag=7.1\nName=test\n");
		std::string	strTable;
		for (const char* psz : { "Z", "N", "E" })
		{
			strTable += std::string("XX\tAAA\t00\tHH") + psz + "\t35.5\t139.5\t100.5\t3\t" + (psz[0] == 'E' ? "90" : "0") + "\t"
				+ (psz[0] == 'Z' ? "-90" : "0") + "\tSensor\t1000\t0.5\tM/S\t100\t2000-01-01T00:00:00\t\n";
		}
		Put("earthscope_channels.tsv", strTable);
		HsMseedBytes	file;
		for (const char* psz : { "HHZ", "HHN", "HHE" })
		{
			HsMseedSpec	spec;
			spec.strNet		= "XX";
			spec.strSta		= "AAA";
			spec.strLoc		= "00";
			spec.strCha		= psz;
			spec.nFactor	= 100;
			spec.nTimeUs	= 1709251140500000LL;		// 2024-02-29T23:59:00.5 (1970 からの us)
			spec.nEncoding	= 3;
			std::vector<double>	ad;
			for (int i = 0; i < 6000; ++i)
			{
				ad.push_back(std::round(10000 * std::sin(0.1 * i)));
			}
			HsMseedStream(file, spec, ad);
		}
		const fs::path	path	= s_dir / "a.mseed";
		std::ofstream(path, std::ios::binary | std::ios::trunc)
			.write(reinterpret_cast<const char*>(file.data()), static_cast<std::streamsize>(file.size()));
		CHsTmdImage	image;
		const std::string	strCfg	= Utf8(s_dir);
		HS_CHECK(HsReadMSEEDThreads(Utf8(path).c_str(), image, nullptr, strCfg.c_str(), 1, "+09:00", true)
			== EHsImportResult::Ok);
		CHsByteArray	abExt;
		HS_CHECK(image.MakeExtBlock(abExt));
		CHsDataMF	data;
		HS_CHECK(data.LoadImage(image.GetData(), image.GetSize(), "a", abExt.GetData(), abExt.GetSize()) == EHsLoadResult::Ok);
		CHsWaveStationArray	st	= Find(data);
		HS_CHECK(st.GetSize() == 1);
		if (st.GetSize() != 1)
		{
			return;
		}
		std::printf("import start %s / %s -> event pos %.6f\n", data.GetStartTimeText().GetData(),
			data.GetComment(0).GetData(), st[0].dEventPos);
		std::printf("event %d depth %g oriented %d\n", st[0].bEvent, st[0].dDepthKm, st[0].bOriented);
		// 位置 0 は、秒の区切りの 23:59:00。発生は 30秒後
		HS_CHECK(st[0].bEvent && Near(st[0].dEventPos, 30.0, 1.0e-9) && st[0].dDepthKm == 24 && st[0].bOriented);
		// コメントを書き換えても、拡張情報の時差で決まる
		data.SetComment(0, "memo");
		const CHsWaveStationArray	sm	= Find(data);
		HS_CHECK(sm.GetSize() == 1 && sm[0].bEvent && sm[0].dEventPos == st[0].dEventPos);
		HsTmdSaveOption	option;
		option.eMagic		= EHsTmdMagic::Mk3;
		option.nCompress	= HS_TMD_COMPRESS_BLOSC2;
		const std::string	strTmd	= Utf8(s_dir / "a.tmd");
		HS_CHECK(HsSaveTmd(data, strTmd.c_str(), option) == EHsSaveResult::Ok);
		CHsDataMF	back;
		HS_CHECK(back.Load(strTmd.c_str()) == EHsLoadResult::Ok);
		const CHsWaveStationArray	sb	= Find(back);
		HS_CHECK(sb.GetSize() == 1 && sb[0].bEvent && sb[0].dEventPos == st[0].dEventPos);
		HsWaveSetting	setting;
		HsWaveResult	a;
		HsWaveResult	b;
		HS_CHECK(HsCalcWave(data, st[0], setting, 0, 0, a) == EHsAnalResult::Ok);
		HS_CHECK(HsCalcWave(back, sb[0], setting, 0, 0, b) == EHsAnalResult::Ok);
		HS_CHECK(SameResult(a, b));
		// 前の 20秒を除いて保存しても、発生の位置が合う
		option.nStart = 2000;
		HS_CHECK(HsSaveTmd(data, strTmd.c_str(), option) == EHsSaveResult::Ok);
		HS_CHECK(back.Load(strTmd.c_str()) == EHsLoadResult::Ok);
		const CHsWaveStationArray	sc	= Find(back);
		HS_CHECK(sc.GetSize() == 1 && sc[0].bEvent && Near(sc[0].dEventPos, 10.0, 1.0e-9));
	}

	// 計算時間を測る
	void Bench()
	{
		for (const int64_t n : { int64_t{ 60000 }, int64_t{ 1800000 } })
		{
			std::vector<Spec>	a	= Three("XX.BEN.00.", n, 100);
			CHsDataMF	data;
			HS_CHECK(Make(data, a));
			const CHsWaveStationArray	st	= Find(data);
			HsWaveSetting	setting;
			for (const int nThreads : { 1, 0 })
			{
				HsWaveResult	r;
				const auto		t0	= std::chrono::steady_clock::now();
				HS_CHECK(HsCalcWave(data, st[0], setting, 0, 0, r, nullptr, nThreads) == EHsAnalResult::Ok);
				std::printf("bench %lld points, threads %d: %.3f s\n", static_cast<long long>(n), nThreads,
					std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
			}
		}
	}
}

int main(int argc, char** argv)
{
	std::error_code	ec;
	s_dir = fs::temp_directory_path(ec) / HsTestTempName(u8"hs_wave_");
	fs::create_directories(s_dir, ec);
	TestResponse();
	TestFourier();
	TestOrient();
	TestTravelTime();
	TestStations();
	TestWaveforms();
	TestRotate();
	TestLayouts();
	TestPicks();
	TestLimit();
	TestImport();
	if (argc > 1 && std::strcmp(argv[1], "bench") == 0)
	{
		Bench();
	}
	fs::remove_all(s_dir, ec);
	std::printf("%d checks, %d failed\n", g_nHsTestCount, g_nHsTestFail);
	return g_nHsTestFail == 0 ? 0 : 1;
}
