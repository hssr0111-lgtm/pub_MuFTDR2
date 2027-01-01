//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	test_jma.cpp
//	目的		:	気象庁の強震観測データ(CSV)の取込み(HsReadJMA)と、その地震波形の図の計算を確かめる。
//					試験の中で作った CSV を読む。速度と変位の正解は、別に Python の scipy.signal
//					(bilinear、butter、lfilter)で計算した値
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <vector>

#include "core/HsSeismicCalc.h"
#include "core/HsSeismicWave.h"
#include "import/HsImportCommon.h"
#include "import/HsTmdImage.h"
#include "lib/HsMeas/HsDataMF.h"
#include "lib/HsMeas/HsEpicenter.h"
#include "lib/base/HsConv.h"
#include "HsTest.h"

namespace
{
	namespace fs = std::filesystem;

	constexpr double	PI		= 3.14159265358979323846;

	fs::path	s_dir;

	std::string Utf8(const fs::path& path)
	{
		const std::u8string	str	= path.u8string();
		return std::string(str.begin(), str.end());
	}

	void WriteFile(const fs::path& path, const std::string& str)
	{
		std::ofstream	file(path, std::ios::binary);
		file.write(str.data(), static_cast<std::streamsize>(str.size()));
		HS_CHECK(file.good());
	}

	std::string Sjis(const std::string& str)
	{
		return CHsConv::Utf8ToSjis(str.c_str()).GetData();
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	作る CSV の内容
	//-----------------------------------------------------------------------------------------------------------------
	struct Csv
	{
		std::string					strSite		= "SITE CODE= 93025宇城市豊野町            ,32.6260,130.6797, 15.57,7.1,46231.6855935,  2.92,  4.97";
		std::string					strLat		= " LAT.=   32.6392";
		std::string					strLon		= " LON.=  130.7500";
		std::string					strRate		= " SAMPLING RATE= 100Hz ";
		std::string					strUnit		= " UNIT  = gal(cm/s/s) ";
		std::string					strTime		= "INITIAL TIME = 2026 07 28 16 27 00";
		std::string					strComp		= " NS,EW,UD";
		std::vector<std::string>	astrData;
		std::string					strTail;					// 行の終わりに足す文字
		bool						bSjis		= true;

		std::string Text() const
		{
			std::string	str;
			for (const std::string* p : { &strSite, &strLat, &strLon, &strRate, &strUnit, &strTime, &strComp })
			{
				str += *p + strTail + "\r\n";
			}
			for (const std::string& line : astrData)
			{
				str += line + strTail + "\r\n";
			}
			return bSjis ? Sjis(str) : str;
		}
	};

	// 試験の波形。Python の正解と同じ式で、"%.3f" にする
	double Wave(int c, double t)
	{
		if (c == 0)
		{
			return 1.5 + 200 * std::sin(2 * PI * 1.3 * t) * std::exp(-std::pow((t - 12) / 4, 2))
				+ 30 * std::sin(2 * PI * 0.2 * t + 0.5);
		}
		if (c == 1)
		{
			return 100 * std::sin(2 * PI * 2.1 * t) * std::exp(-std::pow((t - 10) / 3, 2)) - 0.8;
		}
		return 50 * std::sin(2 * PI * 0.7 * t) + 0.2;
	}

	std::vector<std::string> Rows(double dRate, int nCount)
	{
		std::vector<std::string>	a;
		for (int i = 0; i < nCount; ++i)
		{
			const double	t	= i / dRate;
			char			sz[128];
			std::snprintf(sz, sizeof(sz), "%.3f,%.3f,%.3f", Wave(0, t), Wave(1, t), Wave(2, t));
			a.push_back(sz);
		}
		return a;
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	読み込んだ結果
	//-----------------------------------------------------------------------------------------------------------------
	struct Loaded
	{
		EHsImportResult	eResult	= EHsImportResult::ReadError;
		CHsTmdImage		image;
		CHsDataMF		data;

		int Ch(const char* pszTag) const
		{
			for (int c = 0; c < data.GetChannels(); ++c)
			{
				if (data.GetChannel(c).GetTagName().Compare(pszTag) == 0)
				{
					return c;
				}
			}
			return -1;
		}
		double Value(int nCh, int64_t nPos) const	{ return data.GetData(nCh, nPos);	}
		bool Valid(int nCh, int64_t nPos) const
		{
			return data.GetChannel(nCh).IsValidValue(data.GetData(nCh, nPos));
		}
		bool Real(int nCh, const char* pszName, double& d) const	{ return data.GetChannel(nCh).GetExt().GetReal(pszName, d);	}
		std::string Text(int nCh, const char* pszName) const
		{
			CHsString	str;
			return data.GetChannel(nCh).GetExt().GetText(pszName, str) ? str.GetData() : "(none)";
		}
		bool Has(int nCh, const char* pszName) const	{ return data.GetChannel(nCh).GetExt().Find(pszName) >= 0;	}
	};

	void Load(const fs::path& path, Loaded& out, const char* pszCfgDir = nullptr, int nThreads = 1,
		IHsProgress* pProgress = nullptr)
	{
		out.eResult	= HsReadJMAThreads(Utf8(path).c_str(), out.image, pProgress, pszCfgDir, nThreads);
		if (out.eResult == EHsImportResult::Ok)
		{
			CHsByteArray	abExt;
			HS_CHECK(out.image.MakeExtBlock(abExt));
			HS_CHECK(out.data.LoadImage(out.image.GetData(), out.image.GetSize(), Utf8(path).c_str(), abExt.GetData(),
				abExt.GetSize()) == EHsLoadResult::Ok);
		}
	}

	void Load(const std::string& strText, Loaded& out, const fs::path& dir = fs::path())
	{
		const fs::path	path	= (dir.empty() ? s_dir : dir) / "a.csv";
		WriteFile(path, strText);
		Load(path, out);
	}

	bool Near(double a, double b, double dTol)
	{
		const bool	bOk	= std::fabs(a - b) <= dTol;
		if (!bOk)
		{
			std::printf("  %.12g != %.12g (tol %g)\n", a, b, dTol);
		}
		return bOk;
	}

	// 基本の内容: チャンネル、ヘッダー、拡張情報
	void TestBasic()
	{
		Csv	csv;
		csv.astrData	= Rows(100, 3000);
		Loaded	a;
		Load(csv.Text(), a);
		HS_CHECK(a.eResult == EHsImportResult::Ok);
		HS_CHECK(a.data.GetChannels() == 11 && a.data.GetSteps() == 3000 && a.data.GetSmpRateHz() == 100.0f);
		const char*	apszTag[]	= { "JMA_93025__HNN", "JMA_93025__HNE", "JMA_93025__HNZ", "JMA_93025__HNN_VEL",
			"JMA_93025__HNE_VEL", "JMA_93025__HNZ_VEL", "JMA_93025__HNN_DSP", "JMA_93025__HNE_DSP",
			"JMA_93025__HNZ_DSP", "JMA_93025__HN_VACC", "JMA_93025__HN_INT" };
		for (int c = 0; c < 11; ++c)
		{
			HS_CHECK(a.data.GetChannel(c).GetTagName().Compare(apszTag[c]) == 0);
		}
		HS_CHECK(a.data.GetChannel(0).GetDataName().Compare("宇城市豊野町 加速度NS") == 0);
		HS_CHECK(a.data.GetChannel(5).GetDataName().Compare("宇城市豊野町 速度UD") == 0);
		HS_CHECK(a.data.GetChannel(9).GetDataName().Compare("宇城市豊野町 合成加速度") == 0);
		HS_CHECK(a.data.GetChannel(10).GetDataName().Compare("宇城市豊野町 震度") == 0);
		HS_CHECK(a.data.GetChannel(0).GetUnit().Compare("gal") == 0 && a.data.GetChannel(3).GetUnit().Compare("cm/s") == 0
			&& a.data.GetChannel(6).GetUnit().Compare("cm") == 0 && a.data.GetChannel(10).GetUnit().IsEmpty());
		int		y = 0, mo = 0, d = 0, h = 0, mi = 0;
		double	s = 0;
		HS_CHECK(a.data.GetStartTime(y, mo, d, h, mi, s) && y == 2026 && mo == 7 && d == 28 && h == 16 && mi == 27
			&& s == 0);
		// 値は CSV のまま。合成は CSV の値の二乗和
		HS_CHECK(a.Value(0, 1200) == static_cast<float>(std::stod(csv.astrData[1200])));
		HS_CHECK(Near(a.Value(9, 1200), std::sqrt(std::pow(a.Value(0, 1200), 2) + std::pow(a.Value(1, 1200), 2)
			+ std::pow(a.Value(2, 1200), 2)), 1e-4));
		// 拡張情報
		double	v	= 0;
		HS_CHECK(a.Real(0, "lat", v) && v == 32.6392 && a.Real(0, "lon", v) && v == 130.75);
		HS_CHECK(a.Text(0, "site") == "宇城市豊野町");
		HS_CHECK(a.Real(0, "azimuth", v) && v == 0 && a.Real(1, "azimuth", v) && v == 90 && a.Real(2, "dip", v) && v == -90);
		HS_CHECK(a.Real(3, "azimuth", v) && !a.Has(9, "azimuth") && !a.Has(10, "dip"));
		HS_CHECK(a.Real(0, "utc_offset", v) && v == 540);
		HS_CHECK(a.Text(0, "ev_time") == "2026-07-28T07:27:15.28" && a.Text(0, "ev_name") == "(none)");
		HS_CHECK(a.Real(0, "ev_lat", v) && v == 32.626 && a.Real(0, "ev_depth", v) && v == 15.57);
		HS_CHECK(a.Real(0, "ev_mag", v) && v == 7.1);
		double	dDist = 0, dBaz = 0;
		HS_CHECK(HsEpicenterDistance(32.626, 130.6797, 32.6392, 130.75, dDist, dBaz));
		HS_CHECK(a.Real(10, "dist_km", v) && v == dDist && a.Real(10, "baz", v) && v == dBaz);
		HS_CHECK(a.Has(10, "jma_int") && !a.Has(9, "jma_int"));
		// 震度のチャンネルの最大が jma_int
		double	dMax	= -100;
		for (int64_t i = 0; i < 3000; ++i)
		{
			dMax = std::max(dMax, a.Value(10, i));
		}
		HS_CHECK(a.Real(10, "jma_int", v) && v == HsRoundIntensity(dMax));
		// スレッド数によらない。中止
		Loaded	b;
		Load(s_dir / "a.csv", b, nullptr, 8);
		HS_CHECK(b.eResult == EHsImportResult::Ok && b.image.GetSize() == a.image.GetSize()
			&& std::memcmp(a.image.GetData(), b.image.GetData(), static_cast<size_t>(a.image.GetSize())) == 0);
		struct Stop : IHsProgress
		{
			bool OnProgress(int64_t, int64_t) override	{ return false;	}
		} stop;
		Loaded	c;
		Load(s_dir / "a.csv", c, nullptr, 1, &stop);
		HS_CHECK(c.eResult == EHsImportResult::Canceled);
	}

	// 速度と変位を、scipy で求めた値と比べる
	void TestReference()
	{
		struct Ref
		{
			double	dRate;
			int		nCount;
			int		anIdx[5];
			double	aadVel[3][6];		// 5点と、絶対値の最大
			double	aadDisp[3][6];
		};
		static const Ref	REF[]	=
		{
			{ 100, 3000, { 3, 600, 1200, 1700, 2999 },
				{
					{ 0.488042070, 7.425311299, 4.172837691, -13.736279478, 16.137031054, 38.643118111 },
					{ -0.003125881, 0.795899650, -0.765388075, 0.008024657, -0.000000176, 7.563620328 },
					{ -0.055894110, 2.799419212, 11.343821910, -11.349901294, -9.770620040, 15.782834048 },
				},
				{
					{ 0.008874789, -2.522467066, 19.592297944, 17.126204653, -19.598975527, 21.681313578 },
					{ -0.000057619, -0.012996992, -0.439756317, -0.083098243, -0.085340421, 0.660758911 },
					{ -0.001767519, -7.138081972, -5.085921594, -3.221805000, -4.739442583, 7.878568935 },
				} },
			{ 50, 1500, { 3, 300, 600, 850, 1499 },
				{
					{ 0.960716321, 7.429457385, 4.159975367, -13.732696148, 16.073305932, 38.603022588 },
					{ -0.005926926, 0.792638595, -0.767468659, 0.008029510, -0.000000173, 7.523045753 },
					{ 0.082398146, 2.795021613, 11.338172216, -11.344245015, -10.012968640, 15.761665654 },
				},
				{
					{ 0.035591879, -2.526324426, 19.583311167, 17.126491246, -19.636879931, 21.668610009 },
					{ -0.000225735, -0.013183356, -0.436225672, -0.082769449, -0.084973867, 0.652972973 },
					{ -0.002879669, -7.132662725, -5.083336176, -3.220390416, -4.622990489, 7.872103328 },
				} },
		};
		for (const Ref& ref : REF)
		{
			Csv	csv;
			csv.strRate		= ref.dRate == 100 ? "SAMPLING RATE= 100Hz" : "SAMPLING RATE=  50Hz ";
			csv.astrData	= Rows(ref.dRate, ref.nCount);
			Loaded	a;
			Load(csv.Text(), a);
			HS_CHECK(a.eResult == EHsImportResult::Ok && a.data.GetSteps() == ref.nCount);
			if (a.eResult != EHsImportResult::Ok)
			{
				continue;
			}
			for (int c = 0; c < 3; ++c)
			{
				for (int k = 0; k < 2; ++k)
				{
					const double	(&ad)[6]	= k == 0 ? ref.aadVel[c] : ref.aadDisp[c];
					const int		nCh		= 3 + k * 3 + c;
					double			dMax	= 0;
					for (int64_t i = 0; i < ref.nCount; ++i)
					{
						dMax = std::max(dMax, std::fabs(a.Value(nCh, i)));
					}
					for (int i = 0; i < 5; ++i)
					{
						HS_CHECK(Near(a.Value(nCh, ref.anIdx[i]), ad[i], 2.0e-5));
					}
					HS_CHECK(Near(dMax, ad[5], 2.0e-5));
				}
			}
		}
		// 関数の引数の誤り。入力と出力は同じ場所でもよい
		double	ad[4]	= { 1, 2, 3, 4 };
		double	out[4]	= {};
		HS_CHECK(HsJmaVelocity(ad, 4, 100, out) && HsJmaVelocity(ad, 4, 100, ad) && ad[3] == out[3]);
		HS_CHECK(!HsJmaVelocity(ad, 0, 100, out) && !HsJmaDisplacement(ad, 4, 0, out));
		ad[1] = NAN;
		HS_CHECK(!HsJmaDisplacement(ad, 4, 100, out));
	}

	// 年ごとの形式の違い
	void TestVariants()
	{
		const auto	Check	= [](Csv csv, const char* pszSite, int nRows, double dRate, const char* pszStart)
		{
			Loaded	a;
			Load(csv.Text(), a);
			HS_CHECK(a.eResult == EHsImportResult::Ok);
			if (a.eResult != EHsImportResult::Ok)
			{
				std::printf("  variant %s\n", csv.strSite.c_str());
				return;
			}
			HS_CHECK(a.Text(0, "site") == pszSite && a.data.GetSteps() == nRows && a.data.GetSmpRateHz() == dRate);
			int		y = 0, mo = 0, d = 0, h = 0, mi = 0;
			double	s = 0;
			HS_CHECK(a.data.GetStartTime(y, mo, d, h, mi, s));
			char	sz[64];
			std::snprintf(sz, sizeof(sz), "%04d/%02d/%02d %02d:%02d:%02.0f", y, mo, d, h, mi, s);
			HS_CHECK(std::strcmp(sz, pszStart) == 0);
			HS_CHECK(a.Value(0, nRows - 1) == 3.0f && a.Value(1, nRows - 1) == -2.5f && a.Value(2, nRows - 1) == 0.125f);
		};
		Csv	base;
		base.astrData	= { "1,2,3", "3.0,-2.5,0.125" };
		const char*	pszStart	= "2026/07/28 16:27:00";
		Check(base, "宇城市豊野町", 2, 100, pszStart);
		Csv	csv		= base;			// 2000年代: 行の先頭の空白なし、後ろの項目なし、空白区切りの見出しとデータ
		csv.strSite		= "SITE CODE= 51354 釧路町別保 ";
		csv.strLat		= "LAT.= 42.9937 ";
		csv.strLon		= "LON.= 144.4699 ";
		csv.strTime		= "INITIAL TIME = 2003 9 26 4 50 19 ";
		csv.strComp		= "          NS            EW            UD ";
		csv.astrData	= { "    0.000000      0.100000      0.000000   ", "   3.0    -2.5     0.125" };
		Check(csv, "釧路町別保", 2, 100, "2003/09/26 04:50:19");
		csv				= base;			// 1/100秒の 00
		csv.strSite		= " SITE CODE= 90003 福岡中央区舞鶴             ";
		csv.strTime		= "INITIAL TIME = 2005 03 20 10 53 30 00";
		Check(csv, "福岡中央区舞鶴", 2, 100, "2005/03/20 10:53:30");
		csv				= base;			// 1995年: 2桁の年、50Hz、行の終わりのカンマ、観測点コードが英数字
		csv.strSite		= "SITE CODE= EB1彦根市城町                ,34.5983,135.035,16,7.3,34716.24088,21.88,37.56";
		csv.strRate		= " SAMPLING RATE=  50Hz ";
		csv.strTime		= "INITIAL TIME =   95 01 17 05 46 27";
		csv.strTail		= ",,,,,";
		Check(csv, "彦根市城町", 2, 50, "1995/01/17 05:46:27");
		csv				= base;			// 2014年: "LAT="、"INITIAL TIME="、"NS, EW, UD"
		csv.strSite		= "SITE CODE= E1A長野市箱清水,36.6917,137.8900,4,6.7,41965.922419,5.01,8.49";
		csv.strLat		= "LAT=  36.6627";
		csv.strLon		= "LON= 138.1926";
		csv.strTime		= "INITIAL TIME= 2014 11 22 22 08 10";
		csv.strComp		= "NS, EW, UD";
		Check(csv, "長野市箱清水", 2, 100, "2014/11/22 22:08:10");
		csv				= base;			// 地点名の後ろの印。UTF-8 と BOM
		csv.strSite		= "SITE CODE= EA0米子市博労町（旧）＊        ";
		csv.bSjis		= false;
		Check(csv, "米子市博労町（旧）＊", 2, 100, pszStart);
		Loaded	a;
		Load("\xEF\xBB\xBF" + csv.Text(), a);
		HS_CHECK(a.eResult == EHsImportResult::Ok && a.Text(0, "site") == "米子市博労町（旧）＊");
		HS_CHECK(a.data.GetChannel(0).GetTagName().Compare("JMA_EA0__HNN") == 0);
		// 秒未満は、先頭の欠測にする
		csv				= base;
		csv.strTime		= "INITIAL TIME = 2005 03 20 10 53 30 25";
		Load(csv.Text(), a);
		HS_CHECK(a.eResult == EHsImportResult::Ok && a.data.GetSteps() == 27 && !a.Valid(0, 24) && !a.Valid(10, 24)
			&& a.Valid(0, 25) && a.Value(0, 25) == 1.0f);
		// 位置が 0,0 なら付けない。震源がなければ震源の項目はない
		csv				= base;
		csv.strSite		= "SITE CODE= EA0米子市博労町";
		csv.strLat		= " LAT.=    0.0000";
		csv.strLon		= " LON.=    0.0000";
		Loaded	b;
		Load(csv.Text(), b);
		HS_CHECK(b.eResult == EHsImportResult::Ok && !b.Has(0, "lat") && !b.Has(0, "lon") && !b.Has(0, "ev_time")
			&& !b.Has(0, "ev_lat") && !b.Has(0, "dist_km") && b.Has(0, "utc_offset"));
	}

	// 壊れた入力と、ほかの CSV
	void TestBroken()
	{
		Csv	csv;
		csv.astrData	= Rows(100, 100);
		const std::string	strAll	= csv.Text();
		const auto	Result	= [](const std::string& str)
		{
			Loaded	a;
			Load(str, a);
			return a.eResult;
		};
		HS_CHECK(Result("") == EHsImportResult::Unsupported);
		HS_CHECK(Result("SITE CODE") == EHsImportResult::Unsupported);
		HS_CHECK(Result(strAll.substr(0, strAll.find("INITIAL"))) == EHsImportResult::Unsupported);
		Csv	empty	= csv;
		empty.astrData.clear();
		HS_CHECK(Result(empty.Text()) == EHsImportResult::Corrupt);
		empty.astrData	= { "a,b,c", "x" };
		HS_CHECK(Result(empty.Text()) == EHsImportResult::Corrupt);
		Csv	bad		= csv;
		bad.astrData	= { std::string(2 * 1024 * 1024, '1') };
		HS_CHECK(Result(bad.Text()) == EHsImportResult::Corrupt);
		// ほかの CSV は、すぐに返す
		HS_CHECK(Result("Time,CH1\r\n2024/01/01 00:00:00,1\r\n") == EHsImportResult::Unsupported);
		HS_CHECK(Result(std::string(100000, 'a')) == EHsImportResult::Unsupported);
		const auto	Reject	= [&](void (*pChange)(Csv&))
		{
			Csv	other	= csv;
			pChange(other);
			HS_CHECK(Result(other.Text()) == EHsImportResult::Unsupported);
		};
		Reject([](Csv& c) { c.strSite = "SITE NAME= 1";						});
		Reject([](Csv& c) { c.strSite = "SITE CODE= ,1,2";						});
		Reject([](Csv& c) { c.strLat = "LAT.= abc";							});
		Reject([](Csv& c) { c.strLat = "LAT.= 91";								});
		Reject([](Csv& c) { c.strLon = "LAT.= 1";								});
		Reject([](Csv& c) { c.strRate = "SAMPLING RATE= 0Hz";					});
		Reject([](Csv& c) { c.strRate = "SAMPLING RATE= 100";					});
		Reject([](Csv& c) { c.strUnit = "UNIT  = m/s";							});
		Reject([](Csv& c) { c.strTime = "INITIAL TIME = 2026 13 28 16 27 00";	});
		Reject([](Csv& c) { c.strTime = "INITIAL TIME = 2026 07 28 16 27";		});
		Reject([](Csv& c) { c.strComp = "X,Y,Z";								});
		Reject([](Csv& c) { c.strComp = "NS,EW,UD,T";							});
		Loaded	missing;
		Load(s_dir / "none.csv", missing);
		HS_CHECK(missing.eResult == EHsImportResult::OpenError);
		// 数でない値、足りない欄、途中の空の行は欠測。末尾の空の行と、改行のない最後の行は読まない
		Csv	mixed	= csv;
		mixed.astrData[10]	= "abc,1.0,nan";
		mixed.astrData[20]	= "1.0";
		mixed.astrData[30]	= "";
		mixed.astrData[31]	= ",,,";
		mixed.astrData[40]	= "1.0,,3.0";
		mixed.astrData.push_back("");
		mixed.astrData.push_back(",,,,");
		Loaded	a;
		Load(mixed.Text() + "5,6,7", a);
		HS_CHECK(a.eResult == EHsImportResult::Ok && a.data.GetSteps() == 100);
		HS_CHECK(!a.Valid(0, 10) && a.Value(1, 10) == 1.0f && !a.Valid(2, 10));
		HS_CHECK(a.Value(0, 20) == 1.0f && !a.Valid(1, 20) && !a.Valid(2, 20));
		HS_CHECK(!a.Valid(0, 30) && !a.Valid(0, 31) && a.Valid(0, 32));
		HS_CHECK(a.Value(0, 40) == 1.0f && !a.Valid(1, 40) && a.Value(2, 40) == 3.0f);
		// 速度は成分ごとに、合成は3成分のそろう所
		HS_CHECK(!a.Valid(3, 10) && a.Valid(4, 10) && !a.Valid(9, 10) && a.Valid(9, 11) && !a.Valid(10, 30));
		HS_CHECK(a.data.GetComment(2).Compare("欠測のある行 5行") == 0);
		// 4列目より後ろは読まない
		Csv	extra	= csv;
		extra.astrData[0]	= "1,2,3,4,5";
		Load(extra.Text(), a);
		HS_CHECK(a.eResult == EHsImportResult::Ok && a.Value(2, 0) == 3.0f);
	}

	// earthquake.txt の優先
	void TestEarthquake()
	{
		const fs::path	dir	= s_dir / u8"地震";
		fs::create_directories(dir);
		Csv	csv;
		csv.astrData	= Rows(100, 200);
		WriteFile(dir / "earthquake.txt", "name=令和８年熊本地震\ntime=2026-07-28T16:27:16.6+09:00\nlat=33.0\nlon=131.0\n"
			"depth=16\nmag=6.9\ncount=1\nstation=b.csv,99.9\nstation=A.CSV,6.7\n");
		Loaded	a;
		Load(csv.Text(), a, dir);
		double	v = 0, dDist = 0, dBaz = 0;
		HS_CHECK(a.eResult == EHsImportResult::Ok && a.Text(0, "ev_name") == "令和８年熊本地震");
		HS_CHECK(a.Text(0, "ev_time") == "2026-07-28T07:27:16.60");
		HS_CHECK(a.Real(0, "ev_lat", v) && v == 33.0 && a.Real(0, "ev_mag", v) && v == 6.9);
		HS_CHECK(a.Real(0, "ev_depth", v) && v == 16);
		HS_CHECK(HsEpicenterDistance(33.0, 131.0, 32.6392, 130.75, dDist, dBaz));
		HS_CHECK(a.Real(0, "dist_km", v) && v == dDist);
		HS_CHECK(a.data.GetComment(1).Compare("震源 M6.9 令和８年熊本地震") == 0);
		// 観測点の位置がなければ station の行。ない項目は1行目
		Csv	noplace	= csv;
		noplace.strLat	= "LAT.= 0";
		noplace.strLon	= "LON.= 0";
		WriteFile(dir / "earthquake.txt", "name=N\nstation=a.csv,6.7\ntime=2027-01-01T05:00:00.5+09:00\nlat=abc\n");
		Load(noplace.Text(), a, dir);
		HS_CHECK(a.eResult == EHsImportResult::Ok && a.Real(0, "dist_km", v) && v == 6.7 && !a.Has(0, "baz"));
		HS_CHECK(a.Text(0, "ev_time") == "2026-12-31T20:00:00.50");
		HS_CHECK(a.Real(0, "ev_lat", v) && v == 32.626 && a.Real(0, "ev_mag", v) && v == 7.1);
		// 震央距離だけでも、地震波形の観測点は震源を使う
		const auto	Stations	= [](const Loaded& loaded)
		{
			CHsWaveStationArray	st;
			HsFindWaveStations(loaded.data, st);
			return st;
		};
		CHsWaveStationArray	st	= Stations(a);
		HS_CHECK(st.GetSize() == 1 && st[0].bEvent && st[0].dDistKm == 6.7 && st[0].strSite == "宇城市豊野町");
		// どちらにもなければ震源は付けない
		csv.strSite	= "SITE CODE= 93025宇城市豊野町";
		fs::remove(dir / "earthquake.txt");
		Load(csv.Text(), a, dir);
		HS_CHECK(a.eResult == EHsImportResult::Ok && !a.Has(0, "ev_time") && !a.Has(0, "dist_km"));
		st = Stations(a);
		HS_CHECK(st.GetSize() == 1 && !st[0].bEvent);
	}

	// 日付と時差の検査
	void TestDateTime()
	{
		const fs::path	dir	= s_dir / "date";
		fs::create_directories(dir);
		Csv	csv;
		csv.astrData	= Rows(100, 200);
		Loaded	a;
		const auto	Start	= [&](const char* pszTime)
		{
			Csv	other		= csv;
			other.strTime	= std::string("INITIAL TIME = ") + pszTime;
			Load(other.Text(), a, dir);
			return a.eResult == EHsImportResult::Ok ? std::string(a.data.GetStartTimeText().GetData()) : std::string();
		};
		HS_CHECK(Start("2024 02 29 00 00 00") == "2024/02/29-00:00:00");
		HS_CHECK(Start("2000 02 29 00 00 00") == "2000/02/29-00:00:00");		// 400 で割れる年はうるう年
		HS_CHECK(Start("2026 02 28 00 00 00") == "2026/02/28-00:00:00");
		HS_CHECK(Start("2026 04 30 00 00 00") == "2026/04/30-00:00:00");
		HS_CHECK(Start("2026 12 31 23 59 59") == "2026/12/31-23:59:59");
		for (const char* psz : { "1900 02 29 00 00 00", "2100 02 29 00 00 00", "2026 02 29 00 00 00",
			"2026 02 31 00 00 00", "2026 04 31 00 00 00", "2026 06 31 00 00 00", "2026 00 10 00 00 00",
			"2026 01 00 00 00 00" })
		{
			HS_CHECK(Start(psz).empty() && a.eResult == EHsImportResult::Unsupported);
		}
		// earthquake.txt の time。使えないものは、1行目の時刻になる
		const auto	Time	= [&](const std::string& str)
		{
			WriteFile(dir / "earthquake.txt", "time=" + str + "\n");
			Load(csv.Text(), a, dir);
			return a.eResult == EHsImportResult::Ok ? a.Text(0, "ev_time") : std::string();
		};
		Load(csv.Text(), a, dir);
		const std::string	strLine1	= a.Text(0, "ev_time");
		HS_CHECK(strLine1.rfind("2026-07-28T07:27", 0) == 0);
		HS_CHECK(Time("2026-07-28T16:00:00") == "2026-07-28T07:00:00.00");
		HS_CHECK(Time("2026-07-28T16:00:00Z") == "2026-07-28T16:00:00.00");
		HS_CHECK(Time("2026-07-28T16:00:00.25+09:00") == "2026-07-28T07:00:00.25");
		HS_CHECK(Time("2026-07-28T16:00:00+0530") == "2026-07-28T10:30:00.00");
		HS_CHECK(Time("2026-07-28T16:00:00-03:30") == "2026-07-28T19:30:00.00");
		HS_CHECK(Time("2026-12-31T23:00:00-02:00") == "2027-01-01T01:00:00.00");
		HS_CHECK(Time("2027-01-01T05:00:00+09:00") == "2026-12-31T20:00:00.00");
		HS_CHECK(Time("2024-03-01T00:00:00+14:00") == "2024-02-29T10:00:00.00");
		HS_CHECK(Time("2000-02-29T00:00:00-12:00") == "2000-02-29T12:00:00.00");
		for (const char* psz : { "2026-02-29T00:00:00Z", "2026-02-31T00:00:00Z", "2026-04-31T00:00:00Z",
			"1900-02-29T00:00:00Z", "2026-02-28T00:00:00XX", "2026-02-28T00:00:00ZZ", "2026-02-28T00:00:00+09",
			"2026-02-28T00:00:00+9:00", "2026-02-28T00:00:00+09:00x", "2026-02-28T00:00:00+090",
			"2026-02-28T00:00:00+14:01", "2026-02-28T00:00:00-12:01", "2026-02-28T00:00:00+09:60",
			"2026-02-28T00:00:00 +09:00", "2026-02-28T00:00:61", "2026-02-28T24:00:00", "2026-02-28T00:00:1e1",
			"2026-02-28T00:00", "2026-02-28" })
		{
			HS_CHECK(Time(psz) == strLine1);
		}
		// 震源の値が範囲の外なら使わない
		fs::remove(dir / "earthquake.txt");
		Csv	range		= csv;
		range.strSite	= "SITE CODE= 93025x,91,181,1001,11,99999,1,2";
		Load(range.Text(), a, dir);
		HS_CHECK(a.eResult == EHsImportResult::Ok && !a.Has(0, "ev_time") && !a.Has(0, "ev_lat")
			&& !a.Has(0, "ev_lon") && !a.Has(0, "ev_depth") && !a.Has(0, "ev_mag"));
		double	v	= 0;
		WriteFile(dir / "earthquake.txt", "depth=-11\nmag=-6\n");
		Load(csv.Text(), a, dir);
		HS_CHECK(a.Real(0, "ev_depth", v) && v == 15.57 && a.Real(0, "ev_mag", v) && v == 7.1);
	}

	// cfg の切替え
	void TestCfg()
	{
		const fs::path	dir	= s_dir / "cfg";
		fs::create_directories(dir);
		Csv	csv;
		csv.astrData	= Rows(100, 200);
		WriteFile(s_dir / "a.csv", csv.Text());
		const auto	Tags	= [&](const char* pszCfg)
		{
			WriteFile(dir / "JMA.cfg", pszCfg);
			Loaded	a;
			Load(s_dir / "a.csv", a, Utf8(dir).c_str());
			std::string	str;
			for (int c = 0; a.eResult == EHsImportResult::Ok && c < a.data.GetChannels(); ++c)
			{
				const std::string	strTag	= a.data.GetChannel(c).GetTagName().GetData();
				str += strTag.substr(strlen("JMA_93025__")) + " ";
			}
			return str;
		};
		HS_CHECK(Tags("[CALC]\r\nVel=0\r\n") == "HNN HNE HNZ HNN_DSP HNE_DSP HNZ_DSP HN_VACC HN_INT ");
		HS_CHECK(Tags("; x\r\n[CALC]\r\nDisp=0\r\nVectorAcc=0\r\n") == "HNN HNE HNZ HNN_VEL HNE_VEL HNZ_VEL HN_INT ");
		HS_CHECK(Tags("[CALC]\nVel=0\nDisp=0\nVectorAcc=0\nIntensity=0\n") == "HNN HNE HNZ ");
		HS_CHECK(Tags("[OTHER]\nVel=0\n").size() > 60);
		// データと同じフォルダーの cfg が先
		WriteFile(s_dir / "JMA.cfg", "[CALC]\nVel=0\nDisp=0\nVectorAcc=0\nIntensity=0\n");
		HS_CHECK(Tags("[CALC]\n") == "HNN HNE HNZ ");
		fs::remove(s_dir / "JMA.cfg");
		// 配る cfg は全部を計算する
		Loaded	a;
		Load(s_dir / "a.csv", a, HS_CFG_DIR);
		HS_CHECK(a.eResult == EHsImportResult::Ok && a.data.GetChannels() == 11);
	}

	// 地震波形の図の計算。読込時の値と、「全体」の値が一致する
	void TestWave()
	{
		const fs::path	dir	= s_dir / "wave";
		fs::create_directories(dir);
		Csv	csv;
		csv.astrData	= Rows(100, 3000);
		Loaded	a;
		Load(csv.Text(), a, dir);
		// 前後を欠測で埋めたもの(時刻を合わせてまとめた記録)
		Csv	padded	= csv;
		padded.astrData.insert(padded.astrData.begin(), 700, "-,-,-");
		padded.astrData.insert(padded.astrData.end(), 900, "-,-,-");
		Loaded	b;
		Load(padded.Text(), b, dir);
		HS_CHECK(a.eResult == EHsImportResult::Ok && b.eResult == EHsImportResult::Ok && b.data.GetSteps() == 4600);
		CHsWaveStationArray	sa, sb;
		HsFindWaveStations(a.data, sa);
		HsFindWaveStations(b.data, sb);
		HS_CHECK(sa.GetSize() == 1 && sb.GetSize() == 1);
		if (sa.GetSize() != 1 || sb.GetSize() != 1)
		{
			return;
		}
		HS_CHECK(sa[0].strCode == "JMA.93025..HN" && sa[0].strSite == "宇城市豊野町" && sa[0].bAccel && sa[0].bOriented
			&& sa[0].bEvent && sa[0].dRate == 100.0);
		HS_CHECK(sa[0].anCh[0] == 0 && sa[0].anCh[1] == 1 && sa[0].anCh[2] == 2);
		HsWaveSetting	setting;
		setting.eRange = EHsWaveRange::All;
		HsWaveResult	r, rb;
		HS_CHECK(HsCalcWave(a.data, sa[0], setting, 0, 0, r) == EHsAnalResult::Ok);
		HS_CHECK(HsCalcWave(b.data, sb[0], setting, 0, 0, rb) == EHsAnalResult::Ok);
		HS_CHECK(r.bJma && !r.bPartial && !rb.bPartial && r.bRotated);
		HS_CHECK(r.adAcc[0].GetSize() == 3000 && rb.adAcc[0].GetSize() == 3000 && rb.dStartSec == 7.0);
		for (int c = 0; c < 3; ++c)
		{
			bool	bSame	= true;
			for (int64_t i = 0; i < 3000; ++i)
			{
				const float	fAcc	= static_cast<float>(r.adAcc[c][i]);
				const float	fVel	= static_cast<float>(r.adVel[c][i]);
				const float	fDisp	= static_cast<float>(r.adDisp[c][i]);
				bSame = bSame && std::fabs(fAcc - a.Value(c, i)) <= 1e-5 && std::fabs(fVel - a.Value(3 + c, i)) <= 1e-5
					&& std::fabs(fDisp - a.Value(6 + c, i)) <= 1e-5
					&& r.adVel[c][i] == rb.adVel[c][i] && r.adDisp[c][i] == rb.adDisp[c][i];
			}
			HS_CHECK(bSame);
		}
		// 自動の範囲は、記録のある所
		setting.eRange = EHsWaveRange::Auto;
		HS_CHECK(HsCalcWave(b.data, sb[0], setting, 0, 0, rb) == EHsAnalResult::Ok && !rb.bPartial);
		HS_CHECK(rb.dStartSec >= 7.0 && rb.dStartSec + rb.adAcc[0].GetSize() / 100.0 <= 37.0 + 1e-9);
		// 表示範囲の途中からでも、漸化式は記録の初めから
		setting.eRange = EHsWaveRange::View;
		HS_CHECK(HsCalcWave(a.data, sa[0], setting, 1500, 1999, rb) == EHsAnalResult::Ok);
		HS_CHECK(rb.adVel[0].GetSize() == 500 && rb.adVel[0][0] == r.adVel[0][1500] && rb.adDisp[2][499] == r.adDisp[2][1999]);
		// 記録のない所だけの表示範囲
		HS_CHECK(HsCalcWave(b.data, sb[0], setting, 0, 600, rb) == EHsAnalResult::NoData);
		// 周期を指定する方法
		setting.eRange	= EHsWaveRange::All;
		setting.eInteg	= EHsWaveInteg::LowCut;
		HsWaveResult	low;
		HS_CHECK(HsCalcWave(a.data, sa[0], setting, 0, 0, low) == EHsAnalResult::Ok && !low.bJma);
		HS_CHECK(low.adVel[0][1200] != r.adVel[0][1200]);
		setting.eInteg	= EHsWaveInteg::Jma;
		HS_CHECK(HsCalcWave(a.data, sa[0], setting, 0, 0, low) == EHsAnalResult::Ok && low.bJma
			&& low.adVel[0][1200] == r.adVel[0][1200]);
	}

	void Run()
	{
		s_dir = fs::temp_directory_path() / HsTestTempName(u8"hs_jma_");
		fs::remove_all(s_dir);
		fs::create_directories(s_dir);
		TestBasic();
		TestReference();
		TestVariants();
		TestBroken();
		TestEarthquake();
		TestDateTime();
		TestCfg();
		TestWave();
		std::error_code	ec;
		fs::remove_all(s_dir, ec);
	}
}

int main()
{
	Run();
	std::printf("%d checks, %d failed\n", g_nHsTestCount, g_nHsTestFail);
	return g_nHsTestFail == 0 ? 0 : 1;
}
