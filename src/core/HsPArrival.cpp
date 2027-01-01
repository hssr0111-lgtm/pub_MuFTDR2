//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ・計算）
//	ファイル名	:	HsPArrival.cpp
//	目的		:	波形から、P波の到着(揺れ始め)を見つける
//	作成		:	2027/01/02	渡辺　裕朗
//	備考		:	上下動の 1～10Hz の成分で、短い窓と長い窓の平均パワーの比(STA/LTA)からおおよその位置を決め、
//					その前後を、前と後ろの分散の変わり目(AIC が最小の点)で詰める。
//					しきい値は、気象庁の強震記録 約1600地点と、遠い地震の記録 約440地点で決めた
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "core/HsPArrival.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "lib/base/HsParallel.h"

namespace
{
	constexpr double	PI				= 3.14159265358979323846;
	constexpr double	BAND_LOW		= 1.0;		// 使う周波数 [Hz]
	constexpr double	BAND_HIGH		= 10.0;
	constexpr double	BAND_RATIO		= 0.4;		// 上の端の、サンプリング周波数に対する割合の上限
	constexpr double	RATE_MIN		= 5.0;		// これより粗い記録では探さない [Hz]
	constexpr double	STA_SEC			= 0.5;		// 短い窓
	constexpr double	LTA_SEC			= 10.0;		// 長い窓
	constexpr double	LTA_MIN_SEC		= 2.0;		// 記録の先頭から、比を求め始めるまで
	constexpr double	SETTLE_SEC		= 0.3;		// 帯域通過の立ち上がりの分。使わない
	constexpr double	RATIO_MIN		= 16.0;		// パワーの比のしきい値(振幅で4倍)
	constexpr double	RATIO_PART		= 0.25;		// 一番大きい比の、この割合を最初に超えた所を選ぶ
	constexpr double	AIC_PRE_SEC		= 3.0;		// 詰める範囲
	constexpr double	AIC_POST_SEC	= 1.5;
	constexpr int64_t	AIC_EDGE		= 5;		// 両端の、分散を求めるのに要る点数
	constexpr double	SNR_MIN			= 9.0;		// 前3秒に対する、後1秒の平均パワーの比の下限(振幅で3倍)
	constexpr double	SEARCH_PRE		= 5.0;		// 計算値の前後の、探す範囲 [s]
	constexpr double	SEARCH_POST		= 8.0;
	constexpr double	SEARCH_TOP		= 1.5;		// S波の手前までにするときの、後ろの範囲の下限 [s]
	constexpr double	S_PART			= 0.8;		// 後ろの範囲の、S波までの時間に対する割合
	constexpr double	MINUTE_POST		= 65.0;		// 発生時刻の秒が分からないときの、後ろの範囲 [s]
	constexpr double	AGREE_SEC		= 3.0;		// 発生時刻のずれが、中央値と合うとみなす差 [s]
	constexpr double	READ_PRE		= 30.0;		// 探す範囲の前に読む長さ [s]
	constexpr double	READ_POST		= 3.0;
	constexpr double	NaN				= std::numeric_limits<double>::quiet_NaN();

	// 2次の漸化式のフィルター
	struct SBiquad
	{
		double	b0, b1, b2, a1, a2;
		double	z1	= 0.0;
		double	z2	= 0.0;

		double Step(double x)
		{
			const double	y	= b0 * x + z1;
			z1	= b1 * x - a1 * y + z2;
			z2	= b2 * x - a2 * y;
			return y;
		}
	};

	// 2次のバターワース(双一次変換)。bHigh は高域通過
	SBiquad MakeFilter(double dFreq, double dRate, bool bHigh)
	{
		const double	k	= std::tan(PI * dFreq / dRate);
		const double	d	= 1.0 + std::sqrt(2.0) * k + k * k;
		const double	g	= bHigh ? 1.0 / d : k * k / d;
		return { g, bHigh ? -2.0 * g : 2.0 * g, g, 2.0 * (k * k - 1.0) / d, (1.0 - std::sqrt(2.0) * k + k * k) / d };
	}

	// 秒を点数にする
	int64_t Points(double dSec, double dRate)
	{
		return std::max<int64_t>(1, std::llround(dSec * dRate));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	PickStation
	// [機能]	1つの観測点の上下動から、P波の到着を見つける
	// [引数]	data	: 対象のデータ
	//			views	: グループの表
	//			station	: 観測点
	//			dFrom	: 探す範囲の最初(データの先頭からの秒)
	//			dTo		: 同じく最後
	// [戻値]	到着の位置(データの先頭からの秒)。見つからなければ NaN
	// [備考]	欠測があれば、探す範囲に一番長く重なる、途切れのない所を使う
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double PickStation(const CHsDataMF& data, const CHsGroupViews& views, const HsWaveStation& station, double dFrom,
		double dTo)
	{
		const int			nCh		= station.anCh[HS_WAVE_UD];
		const CHsDataMF*	pView	= views.Find(nCh);
		const CHsDataMF&	source	= pView ? *pView : data;
		const double		dRate	= station.dRate;
		const double		dOffset	= data.IsGrouped() ? data.GetGroup(data.GetChannelGroup(nCh)).GetOffsetSteps()
			/ data.GetSmpRateHz() : 0.0;
		const double		dRows	= static_cast<double>(source.GetSteps());
		const auto			RowOf	= [&](double dSec)
		{
			return static_cast<int64_t>(std::clamp(std::ceil((dSec - dOffset) * dRate), 0.0, dRows));
		};
		const int64_t		nTop	= RowOf(dFrom - READ_PRE);
		const int64_t		nCount	= RowOf(dTo + READ_POST) - nTop;
		const int64_t		nFrom	= RowOf(dFrom) - nTop;
		const int64_t		nTo		= RowOf(dTo) - nTop;
		CHsDoubleArray		adData;
		if (nFrom >= nTo || !adData.SetSize(nCount))
		{
			return NaN;
		}
		const CHsScaleData&	channel	= data.GetChannel(nCh);
		double* const		p		= adData.GetData();
		source.ReadValues(pView ? views.Column(nCh) : nCh, nTop, nCount, p, true);
		// 途切れのない所
		int64_t	nRunTop	= 0;
		int64_t	nRunEnd	= 0;
		int64_t	nBest	= 0;
		for (int64_t i = 0; i < nCount; )
		{
			int64_t	j	= i;
			while (j < nCount && channel.IsValidValue(p[j]) && std::isfinite(p[j]))
			{
				++j;
			}
			const int64_t	nUse	= std::min(j, nTo) - std::max(i, nFrom);
			if (nUse > nBest)
			{
				nBest	= nUse;
				nRunTop	= i;
				nRunEnd	= j;
			}
			i = j + 1;
		}
		if (nBest <= 0)
		{
			return NaN;
		}
		const int64_t	n	= HsPickOnset(p + nRunTop, nRunEnd - nRunTop, dRate, std::max<int64_t>(nFrom - nRunTop, 0),
			std::min(nTo, nRunEnd) - nRunTop);
		return n < 0 ? NaN : dOffset + static_cast<double>(nTop + nRunTop + n) / dRate;
	}

	// 計算した P波の到着の位置。分からなければ NaN
	double TheoryP(const HsWaveStation& station)
	{
		return station.bEvent && station.dPSec >= 0.0 ? station.dEventPos + station.dPSec : NaN;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPickOnset
// [機能]	波形から、揺れ始めの点を見つける
// [引数]	p		: 波形
//			nCount	: 点数
//			dRate	: 周波数 [Hz]
//			nFrom	: 探す範囲の最初の点
//			nTo		: 最後の点の次
// [戻値]	揺れ始めの点。見つからないか、引数の誤りは -1
// [備考]	探す範囲の前の記録は、揺れる前の大きさを知るのに使う
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int64_t HsPickOnset(const double* p, int64_t nCount, double dRate, int64_t nFrom, int64_t nTo)
{
	if (!p || nCount < 1 || !(dRate >= RATE_MIN) || !std::isfinite(dRate))
	{
		return -1;
	}
	const int64_t	nSta	= Points(STA_SEC, dRate);
	const int64_t	nLta	= Points(LTA_SEC, dRate);
	const int64_t	nSettle	= Points(SETTLE_SEC, dRate);
	const int64_t	nFirst	= std::max(nFrom, Points(LTA_MIN_SEC, dRate));
	const int64_t	nLast	= std::min(nTo, nCount - nSta);
	CHsDoubleArray	adWave;
	CHsDoubleArray	adSum;		// adSum[i] は、i より前の点のパワーの合計
	if (nFirst >= nLast || !adWave.SetSize(nCount) || !adSum.SetSize(nCount + 1))
	{
		return -1;
	}
	// 帯域通過とパワー=============================================================================
	double			dBase	= 0.0;
	const int64_t	nBase	= std::min(nCount, Points(LTA_MIN_SEC, dRate));
	for (int64_t i = 0; i < nBase; ++i)
	{
		dBase += p[i];
	}
	dBase /= static_cast<double>(nBase);
	SBiquad	high	= MakeFilter(BAND_LOW, dRate, true);
	SBiquad	low		= MakeFilter(std::min(BAND_HIGH, BAND_RATIO * dRate), dRate, false);
	adSum[0] = 0.0;
	for (int64_t i = 0; i < nCount; ++i)
	{
		adWave[i]		= low.Step(high.Step(p[i] - dBase));
		adSum[i + 1]	= adSum[i] + adWave[i] * adWave[i];
	}
	const auto	Power	= [&adSum](int64_t a, int64_t b)
	{
		return (adSum[b] - adSum[a]) / static_cast<double>(b - a);
	};
	// 比の一番大きい揺れの始まり===================================================================
	const auto	Ratio	= [&](int64_t i)
	{
		const double	dSta	= Power(i, i + nSta);
		const double	dLta	= Power(std::max(i - nLta, nSettle), i);
		return dLta > 0.0 ? dSta / dLta : dSta > 0.0 ? std::numeric_limits<double>::max() : 0.0;
	};
	double	dMax	= 0.0;
	for (int64_t i = nFirst; i < nLast; ++i)
	{
		dMax = std::max(dMax, Ratio(i));
	}
	if (!(dMax > RATIO_MIN))
	{
		return -1;
	}
	int64_t	nHit	= nFirst;
	while (nHit < nLast - 1 && !(Ratio(nHit) > std::max(RATIO_MIN, RATIO_PART * dMax)))
	{
		++nHit;
	}
	// 分散の変わり目で詰める=======================================================================
	const int64_t	nTop	= std::max(nSettle, nHit - Points(AIC_PRE_SEC, dRate));
	const int64_t	nEnd	= std::min(nCount, nHit + Points(AIC_POST_SEC, dRate));
	const int64_t	nSize	= nEnd - nTop;
	double			dAll	= 0.0;
	double			dAll2	= 0.0;
	for (int64_t i = nTop; i < nEnd; ++i)
	{
		dAll	+= adWave[i];
		dAll2	+= adWave[i] * adWave[i];
	}
	const double	dTiny	= dAll2 * 1.0e-15 / static_cast<double>(nSize) + std::numeric_limits<double>::min();
	double			dSum	= 0.0;
	double			dSum2	= 0.0;
	double			dBest	= std::numeric_limits<double>::infinity();
	int64_t			nOnset	= -1;
	for (int64_t k = 1; k < nSize - AIC_EDGE; ++k)
	{
		const double	d	= adWave[nTop + k - 1];
		dSum	+= d;
		dSum2	+= d * d;
		if (k < AIC_EDGE)
		{
			continue;
		}
		const double	n1		= static_cast<double>(k);
		const double	n2		= static_cast<double>(nSize - k);
		const double	m1		= dSum / n1;
		const double	m2		= (dAll - dSum) / n2;
		const double	v1		= std::max(dSum2 / n1 - m1 * m1, 0.0);
		const double	v2		= std::max((dAll2 - dSum2) / n2 - m2 * m2, 0.0);
		const double	dAic	= n1 * std::log(v1 + dTiny) + n2 * std::log(v2 + dTiny);
		if (dAic < dBest)
		{
			dBest	= dAic;
			nOnset	= nTop + k;
		}
	}
	if (nOnset < nFrom || nOnset >= nTo)
	{
		return -1;
	}
	// 前より十分に大きいこと=======================================================================
	const int64_t	nSec	= Points(1.0, dRate);
	const int64_t	nPreEnd	= nOnset - Points(0.1, dRate);
	const int64_t	nPreTop	= std::max<int64_t>(0, nOnset - 3 * nSec);
	return nPreEnd > nPreTop && Power(nOnset, std::min(nCount, nOnset + nSec)) >= SNR_MIN * Power(nPreTop, nPreEnd)
		? nOnset : -1;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPickArrivals
// [機能]	観測点の P波の到着を、波形から見つける
// [引数]	data		: 対象のデータ
//			aStation	: HsFindWaveStations で得た観測点。見つけた到着と、求めた発生時刻を入れる
//			nThreads	: スレッド数。0 は自動
// [戻値]	なし
// [備考]	S波は、P波と計算値の差だけ動かす。発生時刻の秒が 0 のデータ(気象庁のページに分までしか書かれていない
//			地震など)は、計算値の前 5秒から後 65秒を探し、差の中央値を発生時刻のずれとする
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void HsPickArrivals(const CHsDataMF& data, CHsWaveStationArray& aStation, int nThreads)
{
	const int64_t	nStations	= aStation.GetSize();
	CHsGroupViews	views;
	CHsDoubleArray	adPick;
	if (nStations == 0 || !views.Init(data) || !adPick.SetSize(nStations))
	{
		return;
	}
	// 観測点ごとに、計算値から dPre 秒前、dPost 秒後までを探す。bMinute の観測点だけにもできる
	const auto	Pick	= [&](double dPost, bool bMinute)
	{
		HsParallelInvoke(nStations, HsPickThreads(nThreads, nStations, 4), [&](int64_t i, int)
		{
			const HsWaveStation&	station	= aStation[i];
			const double			dP		= TheoryP(station);
			adPick[i] = NaN;
			if (std::isnan(dP) || (bMinute && !station.bOriginMinute))
			{
				return true;
			}
			double	dAfter	= dPost;
			if (!bMinute && station.dSSec >= 0.0)
			{
				dAfter = std::min(dAfter, std::max(SEARCH_TOP, S_PART * (station.dSSec - station.dPSec)));
			}
			adPick[i] = PickStation(data, views, station, dP - SEARCH_PRE, dP + dAfter);
			return true;
		});
	};
	// 発生時刻の秒を求める=========================================================================
	bool	bMinute	= false;
	for (int64_t i = 0; i < nStations; ++i)
	{
		bMinute = bMinute || (aStation[i].bEvent && aStation[i].bOriginMinute);
	}
	if (bMinute)
	{
		Pick(MINUTE_POST, true);
		for (int64_t i = 0; i < nStations; ++i)
		{
			HsWaveStation&	top	= aStation[i];
			if (!top.bEvent || !top.bOriginMinute)
			{
				continue;
			}
			// 同じ地震の観測点をまとめる
			const double	dEventPos	= top.dEventPos;
			CHsDoubleArray	adShift;
			for (int64_t k = i; k < nStations; ++k)
			{
				const HsWaveStation&	station	= aStation[k];
				if (station.bEvent && station.bOriginMinute && station.dEventPos == dEventPos && !std::isnan(adPick[k])
					&& adShift.Add(adPick[k] - TheoryP(station)) < 0)
				{
					return;
				}
			}
			std::sort(adShift.GetData(), adShift.GetData() + adShift.GetSize());
			const int64_t	n		= adShift.GetSize();
			const double	dShift	= n > 0 ? (adShift[(n - 1) / 2] + adShift[n / 2]) / 2.0 : 0.0;
			const int64_t	nAgree	= std::count_if(adShift.GetData(), adShift.GetData() + n, [dShift](double d)
			{
				return std::fabs(d - dShift) <= AGREE_SEC;
			});
			const bool		bFound	= n > 0 && nAgree * 2 >= n;		// ばらばらなら直さない
			for (int64_t k = i; k < nStations; ++k)
			{
				HsWaveStation&	station	= aStation[k];
				if (!station.bEvent || !station.bOriginMinute || station.dEventPos != dEventPos)
				{
					continue;
				}
				station.bOriginMinute = false;
				if (bFound)
				{
					station.dEventPos		+= dShift;
					station.dOriginShift	= dShift;
					HsSetTheoryArrival(station);
					station.eArrival		= std::isnan(station.dPPos) ? station.eArrival : EHsArrival::Origin;
				}
			}
		}
	}
	// 到着を見つける===============================================================================
	Pick(SEARCH_POST, false);
	for (int64_t i = 0; i < nStations; ++i)
	{
		HsWaveStation&	station	= aStation[i];
		if (!std::isnan(adPick[i]))
		{
			station.dSPos		+= adPick[i] - station.dPPos;
			station.dPPos		= adPick[i];
			station.eArrival	= EHsArrival::Picked;
		}
	}
}
