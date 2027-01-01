//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	test_seismic_layout.cpp
//	目的		:	地震用の横分割の配置の試験。計算(HsSeismicLayout)、文書、P波・S波の線の描画
//					hs_seismic_layout_test [画像を保存するフォルダー]
//	作成		:	2027/01/01	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

#include <wx/app.h>
#include <wx/bitmap.h>
#include <wx/dcmemory.h>
#include <wx/image.h>
#include <wx/init.h>

#include "GraphRenderer.h"
#include "core/HsChartScale.h"
#include "core/HsDecimateMulti.h"
#include "core/HsDispLimit.h"
#include "core/HsSeismicLayout.h"
#include "core/HsSeismicWave.h"
#include "core/HsTravelTime.h"
#include "doc/MuFTDRDoc.h"
#include "lib/HsMeas/HsSaveTmd.h"
#include "HsTest.h"
#include "HsTestTmd.h"

// GTK の初期化には、画面のあるアプリのクラスが要る
wxIMPLEMENT_APP_NO_MAIN(wxApp);

namespace
{
	namespace fs = std::filesystem;

	constexpr int		STEPS	= 1000;		// 10Hz で 100 秒
	constexpr double	RATE	= 10.0;
	constexpr double	DEPTH	= 10.0;		// 震源の深さ [km]
	constexpr double	EVENT	= 2.0;		// 発生時刻の位置 [s]
	const double		PI		= std::acos(-1.0);

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	1チャンネルの指定。値は 1000 + dAmp × sin。計算したチャンネルは 1000 を引く
	//-----------------------------------------------------------------------------------------------------------------
	struct SChannel
	{
		std::string	strTag;
		const char*	pszUnit;
		double		dDist;		// 震央距離 [km]。負はなし
		double		dAmp;
	};

	// 記録値。チャンネルごとに位相を変える
	uint16_t Value(int nCh, int64_t nStep, double dAmp)
	{
		return static_cast<uint16_t>(std::lround(1000.0 + dAmp * std::sin(0.07 * static_cast<double>(nStep) + nCh)));
	}

	// 拡張情報を付ける
	bool SetExt(CHsDataMF& data, int nCh, double dDist)
	{
		CHsExtInfo	ext;
		ext.SetText("site", "Site");
		if (dDist >= 0.0)
		{
			ext.SetReal("dist_km", dDist);
			ext.SetText("ev_time", "2027-01-01T00:00:02");
			ext.SetReal("ev_depth", DEPTH);
			ext.SetInt("utc_offset", 540);
		}
		return data.SetChannelExt(nCh, ext);
	}

	// 指定のチャンネルのデータを作る
	bool MakeData(CHsDataMF& data, const fs::path& dir, const std::vector<SChannel>& aCh)
	{
		std::vector<HSS_TMD_DATAINFO>	info;
		for (const SChannel& ch : aCh)
		{
			info.push_back(HsTestInfo(ch.strTag.c_str(), 0.0f, 100.0f));
			// 計算したチャンネルは、0 を中心にする
			if (HsIsCalculatedTag(ch.strTag.c_str()))
			{
				info.back().fOffset = -1000.0f;
			}
		}
		std::vector<uint16_t>	values;
		for (int t = 0; t < STEPS; ++t)
		{
			for (size_t c = 0; c < aCh.size(); ++c)
			{
				values.push_back(Value(static_cast<int>(c), t, aCh[c].dAmp));
			}
		}
		if (!HsTestLoadU16(data, dir, info, values))
		{
			return false;
		}
		data.SetStartTimeText("2027/01/01-09:00:00");
		for (size_t c = 0; c < aCh.size(); ++c)
		{
			if (!data.SetChannelText(static_cast<int>(c), EHsChannelText::Unit, aCh[c].pszUnit)
				|| !SetExt(data, static_cast<int>(c), aCh[c].dDist))
			{
				return false;
			}
		}
		return true;
	}

	// 4地点。A は速度計(記録と _ACC、_INT)、B と C は加速度計、D は距離なし
	std::vector<SChannel> FourStations()
	{
		return {
			{ "JP_C_00_HNZ",		"gal",	60.0,	30.0 },		// 0
			{ "JP_A_00_BHZ",		"m/s",	20.0,	40.0 },		// 1
			{ "JP_A_00_BHN",		"m/s",	20.0,	10.0 },		// 2
			{ "JP_A_00_BHZ_ACC",	"gal",	20.0,	9.0 },		// 3
			{ "JP_A_00_BH_INT",		"",		20.0,	3.0 },		// 4
			{ "JP_B_00_HNZ",		"gal",	40.0,	110.0 },	// 5
			{ "JP_D_00_HNZ",		"gal",	-1.0,	20.0 },		// 6
		};
	}

	constexpr int	Z		= static_cast<int>(EHsLayoutItem::AccUD);
	constexpr int	VZ		= static_cast<int>(EHsLayoutItem::VelUD);
	constexpr int	REC_UD	= static_cast<int>(EHsLayoutItem::RecUD);

	// 独立に計算した、平均と、中心からの最大の振れ幅
	void Expect(const CHsDataMF& data, int nCh, bool bCenter, double& dCenter, double& dPeak)
	{
		double	dSum	= 0.0;
		for (int64_t i = 0; i < data.GetAbsSteps(); ++i)
		{
			dSum += data.GetData(nCh, i, false);
		}
		dCenter	= bCenter ? dSum / static_cast<double>(data.GetAbsSteps()) : 0.0;
		dPeak	= 0.0;
		for (int64_t i = 0; i < data.GetAbsSteps(); ++i)
		{
			dPeak = std::max(dPeak, std::fabs(data.GetData(nCh, i, false) - dCenter));
		}
	}

	// 表示する線の TAG を、線の順に並べる
	std::string Shown(const CHsLineChartCfgArray& cfg)
	{
		std::string	str;
		for (int i = 1; i <= HS_CHART_SERIES; ++i)
		{
			if (cfg[i].m_bDisp)
			{
				str += (str.empty() ? "" : " ") + std::string(cfg[i].m_strTag.GetData());
			}
		}
		return str;
	}

	bool Near(double a, double b)
	{
		return std::fabs(a - b) < 1.0e-9;
	}

	// 進捗の通知で中止する
	class CCancel : public IHsProgress
	{
	public:
		bool OnProgress(int64_t, int64_t) override { return false; }
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestPoints
	// [機能]	地点のまとめ方と最大値を確かめる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestPoints(const fs::path& dir)
	{
		CHsDataMF	data;
		HS_CHECK(MakeData(data, dir, FourStations()));
		CHsLayoutPointArray	aPoint;
		HS_CHECK(HsFindLayoutPoints(data, aPoint) && aPoint.GetSize() == 4);
		if (aPoint.GetSize() != 4)
		{
			return;
		}
		const HsLayoutPoint&	a	= aPoint[0];
		HS_CHECK(a.strCode == "JP.A" && a.strSite == "Site" && a.bDist && a.dDistKm == 20.0 && a.bEvent
			&& Near(a.dEventPos, EVENT) && a.dDepthKm == DEPTH);
		HS_CHECK(a.anCh[REC_UD] == 1 && a.anCh[static_cast<int>(EHsLayoutItem::RecNS)] == 2 && a.anCh[Z] == 3
			&& a.anCh[VZ] == 1 && a.anCh[static_cast<int>(EHsLayoutItem::Intensity)] == 4
			&& a.anCh[static_cast<int>(EHsLayoutItem::DspUD)] < 0);
		HS_CHECK(aPoint[1].anCh[REC_UD] == 5 && aPoint[1].anCh[Z] == 5 && aPoint[1].anCh[VZ] < 0);
		HS_CHECK(!aPoint[3].bDist && !aPoint[3].bEvent);
		// 中止では変えない
		CCancel	cancel;
		HS_CHECK(HsCalcLayoutPeaks(data, aPoint, &cancel) == EHsAnalResult::Canceled && !aPoint[0].abPeak[Z]);
		CHsLayoutPointArray	one	= aPoint;
		HS_CHECK(HsCalcLayoutPeaks(data, one, nullptr, 1) == EHsAnalResult::Ok);
		HS_CHECK(HsCalcLayoutPeaks(data, aPoint, nullptr, 8) == EHsAnalResult::Ok);
		for (int64_t i = 0; i < aPoint.GetSize(); ++i)
		{
			for (int n = 0; n < HS_LAYOUT_ITEMS; ++n)
			{
				HS_CHECK(one[i].abPeak[n] == aPoint[i].abPeak[n] && one[i].adPeak[n] == aPoint[i].adPeak[n]
					&& one[i].adCenter[n] == aPoint[i].adCenter[n]);
			}
		}
		double	dCenter	= 0.0;
		double	dPeak	= 0.0;
		Expect(data, 1, true, dCenter, dPeak);		// 記録は平均が中心
		HS_CHECK(aPoint[0].adCenter[VZ] == dCenter && aPoint[0].adPeak[VZ] == dPeak);
		HS_CHECK(Near(aPoint[0].dMaxVel, dPeak * 100.0));		// m/s から cm/s。南北より大きい
		Expect(data, 3, false, dCenter, dPeak);		// 計算した項目は 0 が中心
		HS_CHECK(aPoint[0].adCenter[Z] == 0.0 && aPoint[0].adPeak[Z] == dPeak && aPoint[0].dMaxAcc == dPeak);
		double	dInt	= -1.0e9;
		for (int64_t i = 0; i < STEPS; ++i)
		{
			dInt = std::max(dInt, data.GetData(4, i, false));
		}
		HS_CHECK(aPoint[0].dIntensity == dInt && std::isnan(aPoint[0].dMaxDisp) && std::isnan(aPoint[1].dIntensity));
	}

	// 周波数の違う2グループ(100Hz と 50Hz)のデータを作る。各グループに、長い欠測(値 0)がある
	bool MakeGroups(CHsDataMF& data, const fs::path& dir)
	{
		constexpr int64_t	ROWS	= 100000;
		CHsDataMF			base;
		if (!HsTestLoadU16(base, dir, { HsTestInfo("A") }, std::vector<uint16_t>(1, 0), 100.0f))
		{
			return false;
		}
		CHsScaleDataArray			aCh;
		CHsIntArray					anGroup;
		CHsArray<HsDataGroupInput>	aInput;
		aInput.SetSize(2);
		for (int g = 0; g < 2; ++g)
		{
			HSS_TMD_DATAINFO	info	= HsTestInfo(g == 0 ? "JP_A_00_HNZ" : "JP_B_00_BNZ", 0.0f, 100.0f);
			info.fMinLimit	= 0.5f;
			info.fMaxLimit	= 60000.0f;
			CHsScaleData	channel(info, false);
			channel.SetUnit("gal");
			aCh.Add(channel);
			anGroup.Add(g);
			aInput[g].dSmpRate	= g == 0 ? 100.0 : 50.0;
			aInput[g].nRows		= g == 0 ? ROWS : ROWS / 2;
			aInput[g].abData.SetSize(aInput[g].nRows * 2);
			for (int64_t r = 0; r < aInput[g].nRows; ++r)
			{
				const uint16_t	v	= r > 20000 && r < 40000 ? 0 : Value(g, r, 100.0 + g * 50.0);
				std::memcpy(aInput[g].abData.GetData() + r * 2, &v, 2);
			}
		}
		return data.AssignGroups(base.GetFileHeader(), aCh, anGroup, aInput, ROWS) == EHsLoadResult::Ok
			&& SetExt(data, 0, 10.0) && SetExt(data, 1, 20.0);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestGroups
	// [機能]	グループと疎な表で、元の点の値から同じ最大値になることを確かめる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestGroups(const fs::path& dir)
	{
		CHsDataMF	dense;
		HS_CHECK(MakeGroups(dense, dir));
		CHsDataMF			sparse	= dense;
		const uint16_t		nBlank	= 0;
		HS_CHECK(sparse.MakeSparse(0, reinterpret_cast<const uint8_t*>(&nBlank))
			&& sparse.MakeSparse(1, reinterpret_cast<const uint8_t*>(&nBlank)) && sparse.IsSparse());
		CHsLayoutPointArray	a;
		CHsLayoutPointArray	b;
		HS_CHECK(HsFindLayoutPoints(dense, a) && HsFindLayoutPoints(sparse, b) && a.GetSize() == 2 && b.GetSize() == 2);
		HS_CHECK(HsCalcLayoutPeaks(dense, a, nullptr, 4) == EHsAnalResult::Ok
			&& HsCalcLayoutPeaks(sparse, b, nullptr, 1) == EHsAnalResult::Ok);
		for (int g = 0; g < 2 && a.GetSize() == 2 && b.GetSize() == 2; ++g)
		{
			// グループの元の行を直接たどる
			const int64_t	nRows	= dense.GetGroup(g).m_nRows;
			double			dSum	= 0.0;
			int64_t			nCount	= 0;
			for (int64_t r = 0; r < nRows; ++r)
			{
				const double	d	= dense.GetRowValue(g, r);
				if (d > 0.5)
				{
					dSum += d;
					++nCount;
				}
			}
			const double	dMean	= dSum / static_cast<double>(nCount);
			double			dPeak	= 0.0;
			for (int64_t r = 0; r < nRows; ++r)
			{
				const double	d	= dense.GetRowValue(g, r);
				if (d > 0.5)
				{
					dPeak = std::max(dPeak, std::fabs(d - dMean));
				}
			}
			HS_CHECK(a[g].adCenter[REC_UD] == dMean && a[g].adPeak[REC_UD] == dPeak);
			HS_CHECK(b[g].adCenter[REC_UD] == dMean && b[g].adPeak[REC_UD] == dPeak);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestArrange
	// [機能]	並べ方、順、ページ、目盛り、比例の位置、P波・S波の印を確かめる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestArrange(const fs::path& dir)
	{
		CHsDataMF			data;
		CHsLayoutPointArray	aPoint;
		HS_CHECK(MakeData(data, dir, FourStations()) && HsFindLayoutPoints(data, aPoint)
			&& HsCalcLayoutPeaks(data, aPoint, nullptr) == EHsAnalResult::Ok);
		const CHsLineChartCfgArray	base;
		HsSeismicLayoutOption		option;
		HsSeismicLayoutResult		result;
		// 順に並べる。1ページなら、地点の多い列の数で割る---------------------------------------
		option.nRows = 3;
		HS_CHECK(HsBuildSeismicLayout(data, aPoint, option, base, result));
		HS_CHECK(result.info.nColumns == 2 && result.info.nPages == 1 && result.info.nPoints == 4 && result.info.nRows == 3);
		HS_CHECK(Shown(result.acfg[0]) == "JP_A_00_BHZ_ACC JP_B_00_HNZ JP_C_00_HNZ" && Shown(result.acfg[1]) == "JP_D_00_HNZ");
		HS_CHECK(Near(result.acfg[0][2].m_dDispST, 100.0 / 3) && Near(result.acfg[0][2].m_dDispRNG, 100.0 / 3)
			&& result.acfg[0][2].m_nDispST == 33 && result.acfg[0][2].m_dwColor == base[2].m_dwColor);
		HS_CHECK(Near(result.acfg[1][1].m_dDispRNG, 100.0 / 3));
		// 目盛りは、加速度(gal)の全地点の最大から。記録の中心は、平均を目盛りの 1/100 に丸めた値
		HS_CHECK(result.acfg[0][1].m_dFrom == -120.0 && result.acfg[0][1].m_dTo == 120.0 && result.acfg[0][1].m_dTick == 120.0);
		const double	dCenter	= std::round(aPoint[1].adCenter[Z] / 1.2) * 1.2;
		HS_CHECK(Near(result.acfg[0][2].m_dFrom, dCenter - 120.0) && Near(result.acfg[0][2].m_dTo, dCenter + 120.0));
		option.eScale = EHsLayoutScale::Each;
		HS_CHECK(HsBuildSeismicLayout(data, aPoint, option, base, result) && result.acfg[0][1].m_dTo == 10.0);
		// P波、S波の印(距離のある地点だけ)-------------------------------------------------------
		HS_CHECK(result.aOverlay[0].aMark.GetSize() == 3 && result.aOverlay[1].aMark.IsEmpty() && !result.aOverlay[0].axis.bUse);
		if (result.aOverlay[0].aMark.GetSize() == 3)
		{
			const HsTravelMark&	mark	= result.aOverlay[0].aMark[1];
			const double		dDeg	= 40.0 / (6371.0 * PI / 180.0);
			HS_CHECK(mark.nCount == 1 && mark.anSeries[0] == 2 && mark.anChannel[0] == 5 && Near(mark.dTop, 100.0 / 3)
				&& Near(mark.dPPos, EVENT + HsTravelTimeP(dDeg, DEPTH)) && Near(mark.dSPos, EVENT + HsTravelTimeS(dDeg, DEPTH)));
		}
		// ページ、順、表示しない地点-------------------------------------------------------------
		option.eScale	= EHsLayoutScale::Common;
		option.nRows	= 1;
		option.nPage	= 9;
		HS_CHECK(HsBuildSeismicLayout(data, aPoint, option, base, result));
		HS_CHECK(result.info.nPages == 2 && result.info.nPage == 1 && result.info.PageOf(0) == 0 && result.info.PageOf(3) == 1);
		HS_CHECK(Shown(result.acfg[0]) == "JP_C_00_HNZ" && Shown(result.acfg[1]) == "JP_D_00_HNZ"
			&& result.acfg[0][1].m_dDispRNG == 100.0);
		option.nPage	= 0;
		option.nRows	= 25;
		option.nColumns	= 1;
		option.eOrder	= EHsLayoutOrder::MaxAcc;
		option.astrHidden.Add("JP.D");
		HS_CHECK(HsBuildSeismicLayout(data, aPoint, option, base, result));
		HS_CHECK(Shown(result.acfg[0]) == "JP_B_00_HNZ JP_C_00_HNZ JP_A_00_BHZ_ACC" && result.info.nColumns == 1);
		option.eOrder	= EHsLayoutOrder::Intensity;
		HS_CHECK(HsBuildSeismicLayout(data, aPoint, option, base, result));
		HS_CHECK(Shown(result.acfg[0]) == "JP_A_00_BHZ_ACC JP_B_00_HNZ JP_C_00_HNZ");
		// 項目ごとに列を分ける-------------------------------------------------------------------
		option				= HsSeismicLayoutOption();
		option.abItem[VZ]	= true;
		option.eArrange		= EHsLayoutArrange::ByItem;
		HS_CHECK(HsBuildSeismicLayout(data, aPoint, option, base, result));
		HS_CHECK(result.info.nColumns == 2 && Shown(result.acfg[1]) == "JP_A_00_BHZ"
			&& Shown(result.acfg[0]) == "JP_A_00_BHZ_ACC JP_B_00_HNZ JP_C_00_HNZ JP_D_00_HNZ");
		HS_CHECK(result.acfg[0][1].m_dDispRNG == 25.0 && result.acfg[1][1].m_dDispRNG == 25.0
			&& result.acfg[1][1].m_dwColor != base[1].m_dwColor);
		// 線の色の指定。自動の項目が1つだけになれば、設定の元の線ごとの色になる
		option.abColor[VZ]	= true;
		option.adwColor[VZ]	= 0x123456;
		HS_CHECK(HsBuildSeismicLayout(data, aPoint, option, base, result));
		HS_CHECK(result.acfg[1][1].m_dwColor == 0x123456);
		for (int i = 1; i <= 4; ++i)
		{
			HS_CHECK(result.acfg[0][i].m_dwColor == base[i].m_dwColor);
		}
		option.eArrange = EHsLayoutArrange::Flow;		// 線の番号がずれても、地点の順の色になる
		HS_CHECK(HsBuildSeismicLayout(data, aPoint, option, base, result));
		HS_CHECK(result.acfg[0][2].m_dwColor == 0x123456 && result.acfg[0][3].m_dwColor == base[2].m_dwColor);
		option.abColor[VZ]	= false;
		option.eArrange		= EHsLayoutArrange::ByItem;
		HS_CHECK(HsBuildSeismicLayout(data, aPoint, option, base, result));
		// 系列のない列にも印を引く
		HS_CHECK(result.aOverlay[1].aMark.GetSize() == 3 && result.aOverlay[1].aMark[1].nCount == 0
			&& Near(result.aOverlay[1].aMark[1].dTop, 25.0));
		// 順に並べて、地点の中に積む。高さの比
		option.eArrange			= EHsLayoutArrange::Flow;
		option.anHeight[VZ]		= 3;
		option.nColumns			= 1;
		HS_CHECK(HsBuildSeismicLayout(data, aPoint, option, base, result));
		HS_CHECK(Shown(result.acfg[0]) == "JP_A_00_BHZ_ACC JP_A_00_BHZ JP_B_00_HNZ JP_C_00_HNZ JP_D_00_HNZ");
		HS_CHECK(result.acfg[0][1].m_dDispRNG == 6.25 && result.acfg[0][2].m_dDispST == 6.25
			&& result.acfg[0][2].m_dDispRNG == 18.75 && result.acfg[0][3].m_dDispST == 25.0);
		HS_CHECK(result.aOverlay[0].aMark.GetSize() == 3 && result.aOverlay[0].aMark[0].nCount == 2
			&& result.aOverlay[0].aMark[0].dHeight == 25.0);
		// 項目ごとに全地点をまとめる
		option.eArrange	= EHsLayoutArrange::Block;
		HS_CHECK(HsBuildSeismicLayout(data, aPoint, option, base, result));
		HS_CHECK(Shown(result.acfg[0]) == "JP_A_00_BHZ_ACC JP_B_00_HNZ JP_C_00_HNZ JP_D_00_HNZ JP_A_00_BHZ");
		HS_CHECK(result.acfg[0][2].m_dDispST == 6.25 && result.acfg[0][5].m_dDispST == 25.0
			&& result.acfg[0][5].m_dDispRNG == 18.75 && result.aOverlay[0].aMark.GetSize() == 6
			&& result.aOverlay[0].aMark[3].dTop == 25.0);
		// 1列は 60 本まで
		option.abItem[static_cast<int>(EHsLayoutItem::Intensity)]	= true;
		option.nRows												= 60;
		HS_CHECK(HsBuildSeismicLayout(data, aPoint, option, base, result) && result.info.nRows == 20);
		// 距離に比例した位置。距離のない地点は除き、Block は順に並べるのと同じ-------------------
		option					= HsSeismicLayoutOption();
		option.eArrange			= EHsLayoutArrange::Block;
		option.bProportional	= true;
		option.nWaveHeight		= 10;
		option.nColumns			= 1;
		HS_CHECK(HsBuildSeismicLayout(data, aPoint, option, base, result));
		const HsDistanceAxis&	axis	= result.aOverlay[0].axis;
		HS_CHECK(Shown(result.acfg[0]) == "JP_A_00_BHZ_ACC JP_B_00_HNZ JP_C_00_HNZ" && !result.acfg[0].m_bClip);
		HS_CHECK(result.acfg[0][1].m_dDispST == 0.0 && result.acfg[0][2].m_dDispST == 45.0
			&& result.acfg[0][3].m_dDispST == 90.0 && result.acfg[0][3].m_dDispRNG == 10.0);
		HS_CHECK(axis.bUse && axis.dTopKm == 20.0 && axis.dBottomKm == 60.0 && axis.dTopPos == 5.0
			&& axis.dBottomPos == 95.0 && axis.bTravel && Near(axis.dEventPos, EVENT) && axis.dDepthKm == DEPTH
			&& result.aOverlay[0].aMark.IsEmpty());
		// 選んだ項目がデータになければ、ある最初の項目。記録は、全部の地点で加速度か速度と同じチャンネルなので使わない
		bool	abHas[HS_LAYOUT_ITEMS];
		HsGetLayoutItems(aPoint, abHas);
		HS_CHECK(!abHas[REC_UD] && abHas[Z] && abHas[VZ]);
		option					= HsSeismicLayoutOption();
		option.abItem[Z]		= false;
		option.abItem[REC_UD]	= true;
		HS_CHECK(HsBuildSeismicLayout(data, aPoint, option, base, result) && result.info.abItem[Z]
			&& !result.info.abItem[REC_UD]);
	}

	// グラフを画像にする
	wxImage Draw(const CHsDataMF& data, const CHsLineChartCfgArray& cfg, const HsSeismicOverlay* pOverlay,
		SGraphLayout& layout)
	{
		wxBitmap	bitmap(600, 500, 24);
		{
			wxMemoryDC		dc(bitmap);
			SRenderOption	option;
			option.pOverlay	= pOverlay;
			layout			= Render(dc, wxRect(0, 0, 600, 500), 96, data, cfg, 0, STEPS - 1, option);
		}
		return bitmap.ConvertToImage();
	}

	// x の列の、y の範囲の指定の色の画素の数
	int CountColor(const wxImage& image, int x, int y0, int y1, int r, int g, int b)
	{
		int	n	= 0;
		for (int y = y0; y < y1; ++y)
		{
			n += image.GetRed(x, y) == r && image.GetGreen(x, y) == g && image.GetBlue(x, y) == b;
		}
		return n;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestRender
	// [機能]	P波・S波の線の位置を、描いた色の画素で確かめる
	// [引数]	dir		: 作業用のフォルダー
	//			pszOut	: 画像を保存するフォルダー。nullptr は保存しない
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestRender(const fs::path& dir, const char* pszOut)
	{
		CHsDataMF			data;
		CHsLayoutPointArray	aPoint;
		HS_CHECK(MakeData(data, dir, FourStations()) && HsFindLayoutPoints(data, aPoint)
			&& HsCalcLayoutPeaks(data, aPoint, nullptr) == EHsAnalResult::Ok);
		const CHsLineChartCfgArray	base;
		HsSeismicLayoutResult		result;
		SGraphLayout				layout;
		for (int nCase = 0; nCase < 4; ++nCase)
		{
			HsSeismicLayoutOption	option;
			option.nColumns			= 1;
			option.abItem[VZ]		= true;
			option.eArrange			= nCase == 1 ? EHsLayoutArrange::ByItem
				: nCase == 2 ? EHsLayoutArrange::Block : EHsLayoutArrange::Flow;
			option.bProportional	= nCase == 3;
			HS_CHECK(HsBuildSeismicLayout(data, aPoint, option, base, result));
			const wxImage	image	= Draw(data, result.acfg[0], &result.aOverlay[0], layout);
			if (pszOut)
			{
				image.SaveFile(wxString::FromUTF8(pszOut) + wxString::Format("/layout%d.png", nCase), wxBITMAP_TYPE_PNG);
			}
			const wxRect&	rc	= layout.rcPlot;
			const auto		X	= [&](double dSec)
			{
				return rc.x + static_cast<int>(std::lround(dSec * RATE * (rc.width - 1) / (STEPS - 1)));
			};
			for (int s = 0; s < 3; ++s)
			{
				const double	dDeg	= (20.0 + 20.0 * s) / (6371.0 * PI / 180.0);
				const int		xP		= X(EVENT + HsTravelTimeP(dDeg, DEPTH));
				const int		xS		= X(EVENT + HsTravelTimeS(dDeg, DEPTH));
				int				y0		= 0;
				int				y1		= 0;
				if (nCase == 3)		// 走時の線は、地点の高さ(中心)の前後を通る
				{
					const int	y	= rc.y + rc.height * (4 + 46 * s) / 100;
					bool		bP	= false;
					bool		bS	= false;
					for (int dx = -2; dx <= 2; ++dx)
					{
						bP = bP || CountColor(image, xP + dx, y - 6, y + 6, 0, 0, 176) > 0;
						bS = bS || CountColor(image, xS + dx, y - 6, y + 6, 176, 0, 0) > 0;
					}
					HS_CHECK(bP && bS);
					continue;
				}
				// 帯の全体。地点は 4 つで、Block は項目ごとに半分ずつ
				const int	nBlocks	= nCase == 2 ? 2 : 1;
				for (int b = 0; b < nBlocks; ++b)
				{
					y0 = rc.y + rc.height * (b * 4 + s) / (4 * nBlocks);
					y1 = rc.y + rc.height * (b * 4 + s + 1) / (4 * nBlocks);
					HS_CHECK(CountColor(image, xP, y0, y1, 0, 0, 176) >= y1 - y0 - 1);
					HS_CHECK(CountColor(image, xS, y0, y1, 176, 0, 0) >= y1 - y0 - 1);
				}
			}
			// 距離のない地点の帯には引かない
			if (nCase < 2)
			{
				int	n	= 0;
				for (int x = rc.x; x < rc.x + rc.width; ++x)
				{
					n += CountColor(image, x, rc.y + rc.height * 3 / 4 + 20, rc.y + rc.height - 1, 0, 0, 176);
				}
				HS_CHECK(n == 0);
			}
		}
		// 系列を消すと、その帯の印は引かない
		HsSeismicLayoutOption	option;
		option.nColumns = 1;
		HS_CHECK(HsBuildSeismicLayout(data, aPoint, option, base, result));
		result.acfg[0][1].m_bDisp = false;
		const wxImage	image	= Draw(data, result.acfg[0], &result.aOverlay[0], layout);
		const double	dDeg	= 20.0 / (6371.0 * PI / 180.0);
		const int		x		= static_cast<int>(std::lround((EVENT + HsTravelTimeP(dDeg, DEPTH)) * RATE
			* (layout.rcPlot.width - 1) / (STEPS - 1)));
		HS_CHECK(CountColor(image, x, layout.rcPlot.y + 2, layout.rcPlot.height / 4 - 2, 0, 0, 176) == 0);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestAligned
	// [機能]	P波の到着にそろえた配置の、ずらし量、印、描いた P波・S波の位置を確かめる
	// [引数]	dir		: 作業用のフォルダー
	//			pszOut	: 画像を保存するフォルダー。nullptr は保存しない
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestAligned(const fs::path& dir, const char* pszOut)
	{
		CHsDataMF			data;
		CHsLayoutPointArray	aPoint;
		HS_CHECK(MakeData(data, dir, FourStations()) && HsFindLayoutPoints(data, aPoint)
			&& HsCalcLayoutPeaks(data, aPoint, nullptr) == EHsAnalResult::Ok);
		const CHsLineChartCfgArray	base;
		HsSeismicLayoutResult		result;
		double	adP[3];
		double	adS[3];
		int64_t	anShift[3];
		for (int s = 0; s < 3; ++s)
		{
			const double	dDeg	= (20.0 + 20.0 * s) / (6371.0 * PI / 180.0);
			adP[s]		= EVENT + HsTravelTimeP(dDeg, DEPTH);
			adS[s]		= EVENT + HsTravelTimeS(dDeg, DEPTH);
			anShift[s]	= std::llround((adP[s] - adP[0]) * RATE);
		}
		HS_CHECK(anShift[0] == 0 && anShift[1] > 0 && anShift[2] > anShift[1]);
		// ずらし量と印。P波の分からない地点(D)は並べない
		HsSeismicLayoutOption	option;
		option.nColumns	= 1;
		option.eTime	= EHsLayoutTime::PWave;
		HS_CHECK(HsBuildSeismicLayout(data, aPoint, option, base, result));
		const HsSeismicOverlay&	overlay	= result.aOverlay[0];
		HS_CHECK(result.info.nPoints == 3 && result.info.PageOf(3) == -1
			&& Shown(result.acfg[0]) == "JP_A_00_BHZ_ACC JP_B_00_HNZ JP_C_00_HNZ");
		HS_CHECK(overlay.bAligned && Near(overlay.dRefPos, adP[0]) && overlay.aMark.GetSize() == 3);
		for (int s = 0; s < 3 && overlay.aMark.GetSize() == 3; ++s)
		{
			HS_CHECK(result.acfg[0][s + 1].m_nShift == anShift[s] && overlay.aMark[s].dPPos == overlay.dRefPos
				&& Near(overlay.aMark[s].dSPos, adS[s] - static_cast<double>(anShift[s]) / RATE));
		}
		// ページによらず、一番早い地点が基準
		option.nRows	= 1;
		option.nPage	= 2;
		HS_CHECK(HsBuildSeismicLayout(data, aPoint, option, base, result) && result.acfg[0][1].m_nShift == anShift[2]
			&& Near(result.aOverlay[0].dRefPos, adP[0]));
		// 記録時刻どおりなら、ずらさない
		option	= HsSeismicLayoutOption();
		HS_CHECK(HsBuildSeismicLayout(data, aPoint, option, result.acfg[0], result) && !result.aOverlay[0].bAligned
			&& result.acfg[0][2].m_nShift == 0);
		// 描いた位置
		for (int nCase = 0; nCase < 2; ++nCase)
		{
			option					= HsSeismicLayoutOption();
			option.nColumns			= 1;
			option.eTime			= EHsLayoutTime::PWave;
			option.bProportional	= nCase == 1;
			HS_CHECK(HsBuildSeismicLayout(data, aPoint, option, base, result));
			SGraphLayout	layout;
			const wxImage	image	= Draw(data, result.acfg[0], &result.aOverlay[0], layout);
			if (pszOut)
			{
				image.SaveFile(wxString::FromUTF8(pszOut) + wxString::Format("/aligned%d.png", nCase), wxBITMAP_TYPE_PNG);
			}
			const wxRect&	rc	= layout.rcPlot;
			const auto		X	= [&](double dSec)
			{
				return rc.x + static_cast<int>(std::lround(dSec * RATE * (rc.width - 1) / (STEPS - 1)));
			};
			for (int s = 0; s < 3; ++s)
			{
				const int	xP	= X(adP[0]);
				const int	xS	= X(adS[s] - static_cast<double>(anShift[s]) / RATE);
				if (nCase == 0)
				{
					const int	y0	= rc.y + rc.height * s / 3 + 1;
					const int	y1	= rc.y + rc.height * (s + 1) / 3 - 1;
					HS_CHECK(CountColor(image, xP, y0, y1, 0, 0, 176) >= y1 - y0 - 1);
					HS_CHECK(CountColor(image, xS, y0, y1, 176, 0, 0) >= y1 - y0 - 1);
					continue;
				}
				const int	y	= rc.y + rc.height * (4 + 46 * s) / 100;
				bool		bS	= false;
				for (int dx = -2; dx <= 2; ++dx)
				{
					bS = bS || CountColor(image, xS + dx, y - 6, y + 6, 176, 0, 0) > 0;
				}
				HS_CHECK(bS && CountColor(image, xP, y - 6, y + 6, 0, 0, 176) >= 11);
			}
		}
	}

	// 100Hz の2チャンネル。nShift 行だけ前へ詰め、後ろは無効値(0)にする。グループなら 100Hz と 50Hz
	bool MakeShifted(CHsDataMF& data, const fs::path& dir, int64_t nShift, bool bGroups)
	{
		constexpr int64_t	ROWS	= 100000;
		CHsScaleDataArray	aCh;
		for (int c = 0; c < 2; ++c)
		{
			HSS_TMD_DATAINFO	info	= HsTestInfo(c == 0 ? "A" : "B", 0.0f, 100.0f);
			info.fMinLimit	= 0.5f;
			info.fMaxLimit	= 60000.0f;
			aCh.Add(CHsScaleData(info, false));
		}
		CHsArray<HsDataGroupInput>	aInput;
		const int					nGroups	= bGroups ? 2 : 1;
		aInput.SetSize(nGroups);
		for (int g = 0; g < nGroups; ++g)
		{
			const int		nDivide	= g == 0 ? 1 : 2;
			const int		nCols	= bGroups ? 1 : 2;
			const int64_t	nRows	= ROWS / nDivide;
			aInput[g].dSmpRate	= 100.0 / nDivide;
			aInput[g].nRows		= nRows;
			aInput[g].abData.SetSize(nRows * 2 * nCols);
			for (int64_t r = 0; r < nRows; ++r)
			{
				const int64_t	nFrom	= r + nShift / nDivide;
				for (int c = 0; c < nCols; ++c)
				{
					uint16_t	v	= 0;
					if (nFrom >= 0 && nFrom < nRows && !(nFrom > 40000 / nDivide && nFrom < 60000 / nDivide))	// 欠測
					{
						v = Value(g + c, nFrom, 100.0 + (g + c) * 50.0);
						v = nFrom % 9973 == 100 ? 5000 : v;		// スパイク
					}
					std::memcpy(aInput[g].abData.GetData() + (r * nCols + c) * 2, &v, 2);
				}
			}
		}
		CHsIntArray	anGroup;
		anGroup.Add(0);
		anGroup.Add(bGroups ? 1 : 0);
		CHsDataMF	base;
		return HsTestLoadU16(base, dir, { HsTestInfo("A") }, std::vector<uint16_t>(1, 0), 100.0f)
			&& data.AssignGroups(base.GetFileHeader(), aCh, anGroup, aInput, ROWS) == EHsLoadResult::Ok;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestShift
	// [機能]	ずらして描いた絵が、あらかじめずらしたデータの絵と同じになることを、全点、間引き、グループ、
	//			疎な表、表示制限で確かめる。間引きはスレッド数とオートスケールも
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestShift(const fs::path& dir)
	{
		constexpr int64_t	ROWS	= 100000;
		for (int nKind = 0; nKind < 3; ++nKind)		// 0:1枚の表、1:グループ、2:疎なグループ
		{
			for (const int64_t nShift : { int64_t{ 1234 }, int64_t{ -2000 }, int64_t{ 99800 }, ROWS + 10 })
			{
				CHsDataMF	source;
				CHsDataMF	moved;
				HS_CHECK(MakeShifted(source, dir, 0, nKind > 0) && MakeShifted(moved, dir, nShift, nKind > 0));
				if (nKind == 2)
				{
					const uint16_t	nBlank[2]	= {};
					HS_CHECK(source.MakeSparse(0, reinterpret_cast<const uint8_t*>(nBlank))
						&& source.MakeSparse(1, reinterpret_cast<const uint8_t*>(nBlank)) && source.IsSparse());
				}
				CHsLineChartCfgArray	cfg;
				for (int i = 1; i <= HS_CHART_SERIES; ++i)
				{
					cfg[i].m_bDisp		= i <= 2;
					cfg[i].m_dFrom		= 0.0;
					cfg[i].m_dTo		= 6000.0;
					cfg[i].m_dTick		= 1000.0;
				}
				CHsLineChartCfgArray	shifted	= cfg;
				shifted[1].m_nShift	= nShift;
				shifted[2].m_nShift	= nShift;
				CHsDispLimit	limit;
				limit.m_nItem		= 0;
				limit.m_strTag		= "A";
				limit.m_nCond		= 0;
				limit.m_dThreshold	= 1050.0;
				// 全点、間引き(全体と一部)
				const int64_t	aRange[][2]	= { { 0, ROWS - 1 }, { 500, 1500 }, { 97000, ROWS - 1 }, { 3000, 40000 } };
				for (const auto& range : aRange)
				{
					for (const CHsDispLimit* pLimit : { static_cast<const CHsDispLimit*>(nullptr),
						static_cast<const CHsDispLimit*>(&limit) })
					{
						SRenderOption	option;
						option.pLimit	= pLimit;
						const auto	Picture	= [&](const CHsDataMF& data, const CHsLineChartCfgArray& use)
						{
							wxBitmap	bitmap(600, 500, 24);
							{
								wxMemoryDC	dc(bitmap);
								Render(dc, wxRect(0, 0, 600, 500), 96, data, use, range[0], range[1], option);
							}
							return bitmap.ConvertToImage();
						};
						const wxImage	a	= Picture(source, shifted);
						const wxImage	b	= Picture(moved, cfg);
						HS_CHECK(std::memcmp(a.GetData(), b.GetData(), 600 * 500 * 3) == 0);
					}
				}
				// 間引きは、スレッド数によらず、ずらしたデータと同じ
				constexpr int	JOBS	= 20;
				constexpr int	COLUMNS	= 500;
				std::vector<HsPlotColumn>	expect(COLUMNS * 2);
				HS_CHECK(HsDecimate(moved, 0, 0, ROWS, COLUMNS, &expect[0])
					&& HsDecimate(moved, 1, 0, ROWS, COLUMNS, &expect[COLUMNS]));
				for (const int nThreads : { 1, 8 })
				{
					std::vector<HsPlotColumn>	out(COLUMNS * JOBS, HsPlotColumn{ -1.0, -1.0, -1.0, -1 });
					HsDecimateJob				aJob[JOBS];
					for (int j = 0; j < JOBS; ++j)
					{
						aJob[j].nCh		= j % 2;
						aJob[j].nShift	= j < 2 ? 0 : nShift;
						aJob[j].pOut	= &out[j * COLUMNS];
					}
					HsDecimateChannels(source, aJob, JOBS, 0, ROWS, COLUMNS, nullptr, true, nThreads);
					bool	bSame	= true;
					for (int j = 2; j < JOBS; ++j)
					{
						for (int c = 0; c < COLUMNS; ++c)
						{
							const HsPlotColumn&	x	= out[j * COLUMNS + c];
							const HsPlotColumn&	y	= expect[(j % 2) * COLUMNS + c];
							bSame = bSame && x.nValid == y.nValid && x.dMin == y.dMin && x.dMax == y.dMax && x.dAvg == y.dAvg;
						}
					}
					HS_CHECK(bSame);
				}
				// オートスケール
				CHsLineChartCfgArray	a	= shifted;
				CHsLineChartCfgArray	b	= cfg;
				HsAutoScale(a, source, 500, 30000, nullptr, true);
				HsAutoScale(b, moved, 500, 30000, nullptr, true);
				HS_CHECK(a[1].m_dFrom == b[1].m_dFrom && a[1].m_dTo == b[1].m_dTo && a[2].m_dFrom == b[2].m_dFrom
					&& a[2].m_dTo == b[2].m_dTo);
			}
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestDoc
	// [機能]	文書の配置、範囲の同期、読込での解除を確かめる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestDoc(const fs::path& dir)
	{
		CHsDataMF	source;
		HS_CHECK(MakeData(source, dir, FourStations()));
		const std::u8string		u8path	= (dir / "layout.tmd").u8string();
		const std::string		strPath(u8path.begin(), u8path.end());
		HsTmdSaveOption			save;
		save.nCompress	= HS_TMD_COMPRESS_BLOSC2;		// 拡張情報を保存する形式
		HS_CHECK(HsSaveTmd(source, strPath.c_str(), save, nullptr) == EHsSaveResult::Ok);
		CMuFTDRDoc	doc;
		HS_CHECK(doc.Load(strPath.c_str(), nullptr, "") == EHsImportResult::Ok);
		const auto	Same	= [&doc](int64_t nStart, int64_t nEnd)
		{
			bool	b	= true;
			for (int g = GRAPH_COL1; g <= GRAPH_COL4; ++g)
			{
				b = b && doc.GetStart(g) == nStart && doc.GetEnd(g) == nEnd;
			}
			return b;
		};
		HS_CHECK(!doc.IsSeismicArranged() && Shown(doc.GetCfg(GRAPH_COL1)).empty() && Same(0, STEPS - 1));
		CCancel	cancel;
		HS_CHECK(doc.EnsureSeismicColumns(&cancel) == EHsAnalResult::Canceled && !doc.IsSeismicArranged());
		HsSeismicLayoutOption	option	= doc.GetSeismicOption();
		option.nRows	= 2;
		doc.SetSeismicOption(option);
		const std::string	strSingle	= Shown(doc.GetCfg(GRAPH_SINGLE));
		HS_CHECK(doc.EnsureSeismicColumns(nullptr) == EHsAnalResult::Ok && doc.IsSeismicArranged());
		HS_CHECK(doc.GetSeismicInfo().nColumns == 2 && Shown(doc.GetCfg(GRAPH_SINGLE)) == strSingle);
		HS_CHECK(doc.GetSeismicOverlay(GRAPH_COL1) && doc.GetSeismicOverlay(GRAPH_SINGLE) == nullptr
			&& doc.GetSeismicOverlay(GRAPH_COL3) == nullptr);
		// 範囲は4列とも同じ。前の表示も
		doc.SetActiveGraph(GRAPH_COL2);
		doc.SetRange(100, 500);
		HS_CHECK(Same(100, 500) && doc.GetStart(GRAPH_SINGLE) == 0);
		doc.ScrollTo(200);
		HS_CHECK(Same(200, 600));
		doc.SetActiveGraph(GRAPH_COL1);
		doc.RestorePrevious();
		HS_CHECK(Same(100, 500));
		// X軸の設定は全部の列に写す
		CHsLineChartCfgArray	cfg	= doc.GetCfg();
		cfg[HS_CHART_X].m_nChannel	= HS_TMD_TIME_SEC;
		cfg[HS_CHART_X].m_dFrom		= 20.0;
		cfg[HS_CHART_X].m_dTo		= 60.0;
		cfg[HS_CHART_X].m_dTick		= 5.0;
		doc.ApplyCfg(cfg);
		HS_CHECK(Same(200, 600));
		for (int g = GRAPH_COL1; g <= GRAPH_COL4; ++g)
		{
			const CHsLineChartCfg&	x	= doc.GetCfg(g)[HS_CHART_X];
			HS_CHECK(x.m_nChannel == HS_TMD_TIME_SEC && x.m_dTick == 5.0 && x.m_dFrom == 20.0 && x.m_dTo == 60.0);
		}
		// 配置し直しても、範囲と X軸は保つ
		HS_CHECK(doc.BuildSeismicColumns(nullptr) == EHsAnalResult::Ok && Same(200, 600)
			&& doc.GetCfg(GRAPH_COL4)[HS_CHART_X].m_dTick == 5.0);
		// チャンネルの挿入で、印の番号もずらす
		const int	nCh	= doc.GetSeismicOverlay(GRAPH_COL1)->aMark[0].anChannel[0];
		HS_CHECK(doc.InsertChannels(-1, HS_TMD_TYPE_U16, 1, nullptr) == EHsEditResult::Ok);
		HS_CHECK(doc.GetSeismicOverlay(GRAPH_COL1)->aMark[0].anChannel[0]
			== doc.GetCfg(GRAPH_COL1)[1].m_nChannel && doc.GetCfg(GRAPH_COL1)[1].m_nChannel != nCh);
		// 開き直すと、配置していない状態
		HS_CHECK(doc.Load(strPath.c_str(), nullptr, "") == EHsImportResult::Ok);
		HS_CHECK(!doc.IsSeismicArranged() && Shown(doc.GetCfg(GRAPH_COL1)).empty() && Same(0, STEPS - 1)
			&& doc.GetSeismicOverlay(GRAPH_COL1) == nullptr && doc.GetSeismicInfo().nColumns == 0);
		// 設定ファイルから位置を読むと、細かい位置は使わない
		HS_CHECK(doc.BuildSeismicColumns(nullptr) == EHsAnalResult::Ok);
		CHsLineChartCfgArray	column	= doc.GetCfg(GRAPH_COL1);
		const std::u8string		u8cfg	= (dir / "layout.cfg").u8string();
		const std::string		strCfg(u8cfg.begin(), u8cfg.end());
		HS_CHECK(column[1].m_dDispST >= 0.0 && column.SaveFile(strCfg.c_str(), doc.GetData())
			&& column.LoadFile(strCfg.c_str(), doc.GetData()) && column[1].m_dDispST < 0.0 && column[1].m_dDispRNG < 0.0);
	}
}

int main(int argc, char* argv[])
{
	wxInitializer	init(argc, argv);
	HS_CHECK(init.IsOk());
	if (init.IsOk())
	{
		wxImage::AddHandler(new wxPNGHandler);
		const fs::path	dir	= fs::temp_directory_path() / HsTestTempName(u8"hs_seismic_layout_");
		fs::create_directories(dir);
		TestPoints(dir);
		TestGroups(dir);
		TestArrange(dir);
		TestRender(dir, argc > 1 ? argv[1] : nullptr);
		TestAligned(dir, argc > 1 ? argv[1] : nullptr);
		TestShift(dir);
		TestDoc(dir);
		std::error_code	ec;
		fs::remove_all(dir, ec);
	}
	std::printf("%d checks, %d failed\n", g_nHsTestCount, g_nHsTestFail);
	return g_nHsTestFail ? 1 : 0;
}
