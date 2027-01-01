//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ・計算）
//	ファイル名	:	HsSeismicLayout.cpp
//	目的		:	地震用の横分割グラフの配置
//	作成		:	2027/01/01	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "core/HsSeismicLayout.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <limits>

#include "core/HsDistanceLayout.h"
#include "core/HsFilterSetting.h"
#include "core/HsSeismicWave.h"
#include "core/HsPArrival.h"
#include "core/HsTravelTime.h"
#include "lib/base/HsParallel.h"

namespace
{
	constexpr double	NaN				= std::numeric_limits<double>::quiet_NaN();
	constexpr int64_t	BLOCK			= 1 << 16;		// 1回に読む行数
	constexpr int64_t	WORK_PER_THREAD	= 1 << 18;		// 1スレッドに持たせる行数の下限
	constexpr int		COMPONENTS		= 3;			// UD、NS、EW

	// 項目の種別。加速度、速度、変位は、項目の番号が COMPONENTS ずつ並ぶ
	enum
	{
		KIND_REC,
		KIND_ACC,
		KIND_VEL,
		KIND_DSP,
		KIND_VACC,
		KIND_INT,
	};

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	地点にまとめる、1チャンネル
	//-----------------------------------------------------------------------------------------------------------------
	struct SChannel : HsStationRank
	{
		CHsString	strInstrument;				// 計器(チャンネル名の先頭2文字)。大文字
		CHsString	strCode;					// 地点のコード
		int			nKind		= KIND_REC;		// KIND_～
		char		cComp		= 0;			// 成分の文字(大文字)。合成と震度は 0
		int			nRecKind	= -1;			// 記録のとき、単位から代わりに使える種別。なければ -1
	};

	// 大文字にする
	char Upper(char c)
	{
		return c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c;
	}

	// 成分の番号(0:UD、1:NS、2:EW)と、優先の順位(小さいほど先)。成分の文字でなければ false
	bool Component(char c, int& nComp, int& nPriority)
	{
		switch (c)
		{
		case 'Z':	nComp = 0;	nPriority = 0;	return true;
		case '3':	nComp = 0;	nPriority = 1;	return true;
		case 'N':	nComp = 1;	nPriority = 0;	return true;
		case '1':	nComp = 1;	nPriority = 1;	return true;
		case 'X':	nComp = 1;	nPriority = 2;	return true;
		case 'E':	nComp = 2;	nPriority = 0;	return true;
		case '2':	nComp = 2;	nPriority = 1;	return true;
		case 'Y':	nComp = 2;	nPriority = 2;	return true;
		default:	return false;
		}
	}

	// 単位から、加速度、速度、変位のどれかと、gal、cm/s、cm への倍率。どれでもなければ -1
	int KindOfUnit(const CHsString& strUnit, double& dScale)
	{
		struct SUnit
		{
			const char*	pszUnit;
			int			nKind;
			double		dScale;
		};
		static constexpr SUnit	UNITS[]	=
		{
			{ "gal", KIND_ACC, 1.0 }, { "cm/s2", KIND_ACC, 1.0 }, { "m/s2", KIND_ACC, 100.0 },
			{ "cm/s", KIND_VEL, 1.0 }, { "m/s", KIND_VEL, 100.0 }, { "cm", KIND_DSP, 1.0 }, { "m", KIND_DSP, 100.0 },
		};
		for (const SUnit& unit : UNITS)
		{
			if (strUnit.CompareNoCase(unit.pszUnit) == 0)
			{
				dScale = unit.dScale;
				return unit.nKind;
			}
		}
		dScale = 1.0;
		return -1;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Classify
	// [機能]	チャンネルの種別、成分、計器、観測点を決める
	// [引数]	data	: データ
	//			nCh		: チャンネル番号
	//			ch		: 出力先
	// [戻値]	true:項目に使える
	// [備考]	計算して加えたチャンネルは、後ろの _ACC などを除いた TAG で決める
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool Classify(const CHsDataMF& data, int nCh, SChannel& ch)
	{
		const CHsScaleData&	channel	= data.GetChannel(nCh);
		const CHsString&	strTag	= channel.GetTagName();
		CHsString			strBase	= strTag;
		ch.nKind = KIND_REC;
		if (HsIsCalculatedTag(strTag))
		{
			struct SSuffix
			{
				const char*	pszTail;
				int			nKind;
				int			nLength;
			};
			for (const SSuffix& suffix : { SSuffix{ "_VACC", KIND_VACC, 5 }, SSuffix{ "_ACC", KIND_ACC, 4 },
				SSuffix{ "_VEL", KIND_VEL, 4 }, SSuffix{ "_DSP", KIND_DSP, 4 }, SSuffix{ "_INT", KIND_INT, 4 } })
			{
				if (HsEndsWith(strTag, suffix.pszTail))
				{
					ch.nKind	= suffix.nKind;
					strBase		= strTag.Left(strTag.GetLength() - suffix.nLength);
					break;
				}
			}
		}
		const bool	bSum	= ch.nKind == KIND_VACC || ch.nKind == KIND_INT;		// 成分のない項目
		// 成分と計器-------------------------------------------------------------------------------
		const char	cDelim	= strBase.Find('.') >= 0 ? '.' : '_';
		ch.cComp = 0;
		if (strBase.GetFieldCount(cDelim) >= 4)
		{
			const CHsString	strCha	= strBase.GetField(cDelim, 3);
			ch.strInstrument = strCha.Left(2);
			if (!bSum && strCha.GetLength() >= 3)
			{
				ch.cComp = Upper(strCha[2]);
			}
			ch.strCode = strBase.GetField(cDelim, 0) + "." + strBase.GetField(cDelim, 1);
		}
		else
		{
			if (bSum)
			{
				ch.strInstrument = strBase;
			}
			else if (!strBase.IsEmpty())
			{
				ch.strInstrument	= strBase.Left(strBase.GetLength() - 1);
				ch.cComp			= Upper(strBase[strBase.GetLength() - 1]);
			}
			ch.strCode = strBase.GetLength() > 1 && !bSum ? strBase.Left(strBase.GetLength() - 1) : strBase;
		}
		ch.strInstrument.MakeUpper();
		int	nComp		= 0;
		int	nPriority	= 0;
		if (!bSum && !Component(ch.cComp, nComp, nPriority))
		{
			return false;
		}
		double	dScale	= 1.0;
		ch.nRecKind		= ch.nKind == KIND_REC ? KindOfUnit(channel.GetUnit(), dScale) : -1;
		ch.strTag		= strTag;
		ch.nChannel		= nCh;
		ch.dRate		= HsChannelRateHz(data, nCh);
		HsSetStationKey(ch, strBase, channel.GetExt());
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MakePoint
	// [機能]	1つの観測点のチャンネルから、地点を作る
	// [引数]	data	: データ
	//			pBegin	: 観測点のチャンネル。HsStationRankLess の順
	//			pEnd	: その終わり
	//			point	: 出力先
	// [戻値]	true:位置の情報がある
	// [備考]	先頭のチャンネルと同じ位置コード、同じ計器のものだけを使う
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool MakePoint(const CHsDataMF& data, const SChannel* pBegin, const SChannel* pEnd, HsLayoutPoint& point)
	{
		bool	bPlace	= false;
		for (const SChannel* p = pBegin; p != pEnd && !bPlace; ++p)
		{
			const CHsExtInfo&	ext	= data.GetChannel(p->nChannel).GetExt();
			double				d	= 0.0;
			CHsString			str;
			bPlace = ext.GetReal("dist_km", d) || (ext.GetReal("lat", d) && ext.GetReal("lon", d))
				|| (ext.GetText("site", str) && !str.IsEmpty());
		}
		if (!bPlace)
		{
			return false;
		}
		point.strCode = pBegin->strCode;
		// 項目ごとのチャンネル---------------------------------------------------------------------
		const auto	Same	= [pBegin](const SChannel& ch)
		{
			return ch.strLocation.CompareNoCase(pBegin->strLocation) == 0 && ch.strInstrument == pBegin->strInstrument;
		};
		int	anPriority[HS_LAYOUT_ITEMS];
		std::fill(anPriority, anPriority + HS_LAYOUT_ITEMS, std::numeric_limits<int>::max());
		// 順位の小さいもの、同じなら先のもの(周波数の高いもの)
		const auto	Put		= [&](int nItem, int nPriority, int nCh)
		{
			if (nPriority < anPriority[nItem])
			{
				anPriority[nItem]	= nPriority;
				point.anCh[nItem]	= nCh;
			}
		};
		for (const SChannel* p = pBegin; p != pEnd; ++p)
		{
			if (!Same(*p))
			{
				continue;
			}
			if (p->nKind == KIND_VACC || p->nKind == KIND_INT)
			{
				Put(static_cast<int>(p->nKind == KIND_VACC ? EHsLayoutItem::VectorAcc : EHsLayoutItem::Intensity), 0,
					p->nChannel);
				continue;
			}
			int	nComp		= 0;
			int	nPriority	= 0;
			Component(p->cComp, nComp, nPriority);
			Put(p->nKind * COMPONENTS + nComp, nPriority, p->nChannel);
		}
		// 計算したチャンネルがなければ、単位の合う記録を使う
		for (const SChannel* p = pBegin; p != pEnd; ++p)
		{
			if (Same(*p) && p->nKind == KIND_REC && p->nRecKind >= 0)
			{
				int	nComp		= 0;
				int	nPriority	= 0;
				Component(p->cComp, nComp, nPriority);
				Put(p->nRecKind * COMPONENTS + nComp, 100 + nPriority, p->nChannel);
			}
		}
		// 地点名、距離、震源-----------------------------------------------------------------------
		for (int i = 0; i < HS_LAYOUT_ITEMS; ++i)
		{
			if (point.anCh[i] < 0)
			{
				continue;
			}
			const CHsExtInfo&	ext	= data.GetChannel(point.anCh[i]).GetExt();
			if (point.strSite.IsEmpty())
			{
				ext.GetText("site", point.strSite);
			}
			double	d	= 0.0;
			if (!point.bDist && ext.GetReal("dist_km", d) && std::isfinite(d) && d >= 0.0)
			{
				point.bDist		= true;
				point.dDistKm	= d;
			}
			if (!point.bEvent)
			{
				HsWaveStation	station;
				HsSetWaveEvent(data, point.anCh[i], station);
				if (station.bEvent)
				{
					point.bEvent	= true;
					point.dEventPos	= station.dEventPos;
					point.dDepthKm	= station.dDepthKm;
					if (!point.bDist)
					{
						point.bDist		= true;
						point.dDistKm	= station.dDistKm;
					}
				}
			}
		}
		point.dMaxAcc		= NaN;
		point.dMaxVel		= NaN;
		point.dMaxDisp		= NaN;
		point.dIntensity	= NaN;
		return true;
	}

	// 1チャンネルの、有効な値の合計と範囲
	struct SStat
	{
		double	dSum	= 0.0;
		double	dMin	= std::numeric_limits<double>::infinity();
		double	dMax	= -std::numeric_limits<double>::infinity();
		int64_t	nCount	= 0;
	};

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	目盛りを同じにする、種別と単位の組
	//-----------------------------------------------------------------------------------------------------------------
	struct SScale
	{
		int			nKind	= 0;
		CHsString	strUnit;
		double		dAmp	= 0.0;		// 最大の振れ幅
	};

	// 項目の種別
	int KindOfItem(int nItem)
	{
		if (nItem == static_cast<int>(EHsLayoutItem::VectorAcc))
		{
			return KIND_VACC;
		}
		return nItem == static_cast<int>(EHsLayoutItem::Intensity) ? KIND_INT : nItem / COMPONENTS;
	}

	// 地点の項目を、組の最大に入れる。失敗は false
	bool AddScale(const CHsDataMF& data, const HsLayoutPoint& point, int nItem, CHsArray<SScale>& aScale)
	{
		if (point.anCh[nItem] < 0 || !point.abPeak[nItem])
		{
			return true;
		}
		const int			nKind	= KindOfItem(nItem);
		const CHsString&	strUnit	= data.GetChannel(point.anCh[nItem]).GetUnit();
		for (int64_t i = 0; i < aScale.GetSize(); ++i)
		{
			if (aScale[i].nKind == nKind && aScale[i].strUnit.CompareNoCase(strUnit) == 0)
			{
				aScale[i].dAmp = std::max(aScale[i].dAmp, std::fabs(point.adPeak[nItem]));
				return true;
			}
		}
		SScale	scale;
		scale.nKind		= nKind;
		scale.strUnit	= strUnit;
		scale.dAmp		= std::fabs(point.adPeak[nItem]);
		return aScale.Add(scale) >= 0;
	}

	// 振れ幅以上で一番小さい、きりのよい値
	double NiceValue(double dAmp)
	{
		if (!(dAmp > 0.0) || !std::isfinite(dAmp))
		{
			return 1.0;
		}
		const double	dBase	= std::pow(10.0, std::floor(std::log10(dAmp)));
		for (const double m : { 1.0, 1.2, 1.5, 2.0, 2.5, 3.0, 4.0, 5.0, 6.0, 8.0 })
		{
			if (m * dBase >= dAmp * (1.0 - 1.0e-12))
			{
				return m * dBase;
			}
		}
		return 10.0 * dBase;
	}

	// 系列の軸の範囲を決める
	void SetRange(const CHsDataMF& data, const HsLayoutPoint& point, int nItem, const CHsArray<SScale>& aScale,
		CHsLineChartCfg& series)
	{
		const int	nKind	= KindOfItem(nItem);
		if (nKind == KIND_INT)
		{
			series.m_dFrom	= 0.0;
			series.m_dTo	= 7.0;
			series.m_dTick	= 1.0;
			return;
		}
		double				dAmp	= 0.0;
		const CHsString&	strUnit	= data.GetChannel(point.anCh[nItem]).GetUnit();
		for (int64_t i = 0; i < aScale.GetSize(); ++i)
		{
			if (aScale[i].nKind == nKind && aScale[i].strUnit.CompareNoCase(strUnit) == 0)
			{
				dAmp = aScale[i].dAmp;
			}
		}
		const double	dNice	= NiceValue(dAmp);
		double			dCenter	= point.abPeak[nItem] ? point.adCenter[nItem] : 0.0;
	// 中心を、目盛りの 1/100 のきりのよい値にする。線が帯からはみ出すなら、もとのまま
	const double	dRound	= std::round(dCenter / (dNice / 100.0)) * (dNice / 100.0);
	if (point.adPeak[nItem] + std::fabs(dRound - dCenter) <= dNice)
	{
		dCenter = dRound == 0.0 ? 0.0 : dRound;		// -0 にしない
	}
		series.m_dFrom	= nKind == KIND_VACC ? 0.0 : dCenter - dNice;
		series.m_dTo	= nKind == KIND_VACC ? dNice : dCenter + dNice;
		series.m_dTick	= dNice;
	}

	// 帯の位置を入れる。細かい値と、丸めた値の両方
	void SetBand(CHsLineChartCfg& series, double dTop, double dHeight)
	{
		series.m_dDispST	= std::max(dTop, 0.0);
		series.m_dDispRNG	= dHeight;
		series.m_nDispST	= std::clamp(static_cast<int>(std::lround(dTop)), 0, 100);
		series.m_nDispRNG	= std::clamp(static_cast<int>(std::lround(dHeight)), 1, 100);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SetArrivals
	// [機能]	地点の P波、S波の到着の位置を入れる
	// [引数]	data	: データ
	//			aPoint	: 地点
	// [戻値]	なし
	// [備考]	3成分のそろう地点は、波形から見つけた位置。ほかは計算値
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void SetArrivals(const CHsDataMF& data, CHsLayoutPointArray& aPoint)
	{
		CHsWaveStationArray	aStation;
		HsFindWaveStations(data, aStation);
		HsPickArrivals(data, aStation);
		for (int64_t i = 0; i < aPoint.GetSize(); ++i)
		{
			HsLayoutPoint&	point	= aPoint[i];
			if (!point.bEvent || !point.bDist)
			{
				continue;
			}
			// 求めた発生時刻のずれは、3成分のない地点にも使う
			for (int64_t k = 0; k < aStation.GetSize(); ++k)
			{
				const HsWaveStation&	station	= aStation[k];
				if (station.dOriginShift != 0.0 && station.dEventPos == point.dEventPos + station.dOriginShift)
				{
					point.dEventPos = station.dEventPos;
					break;
				}
			}
			HsWaveStation	theory;
			theory.bEvent		= true;
			theory.dEventPos	= point.dEventPos;
			theory.dPSec		= HsTravelTimeP(point.dDistKm / HS_KM_PER_DEG, point.dDepthKm);
			theory.dSSec		= HsTravelTimeS(point.dDistKm / HS_KM_PER_DEG, point.dDepthKm);
			HsSetTheoryArrival(theory);
			point.dPPos	= theory.dPPos;
			point.dSPos	= theory.dSPos;
			const HsWaveStation*	pFound	= nullptr;
			for (int64_t k = 0; k < aStation.GetSize(); ++k)
			{
				// 同じ観測点の計器。並べる項目と同じ計器を優先する
				const HsWaveStation&	station	= aStation[k];
				if (station.eArrival != EHsArrival::Picked || station.strCode.Left(point.strCode.GetLength() + 1)
					!= point.strCode + ".")
				{
					continue;
				}
				const bool	bSame	= std::any_of(std::begin(point.anCh), std::end(point.anCh), [&station](int nCh)
				{
					return nCh >= 0 && (nCh == station.anCh[0] || nCh == station.anCh[1] || nCh == station.anCh[2]);
				});
				if (!pFound || bSame)
				{
					pFound = &station;
				}
				if (bSame)
				{
					break;
				}
			}
			if (pFound)
			{
				point.dSPos	+= pFound->dPPos - point.dPPos;
				point.dPPos	= pFound->dPPos;
			}
		}
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsSeismicLayoutInfo::PageOf
// [機能]	地点のあるページを調べる
// [引数]	nPoint	: 地点の番号
// [戻値]	ページ(0から)。並べていなければ -1
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int HsSeismicLayoutInfo::PageOf(int nPoint) const
{
	for (int64_t i = 0; i < anOrder.GetSize(); ++i)
	{
		if (anOrder[i] == nPoint && nPerPage > 0)
		{
			return static_cast<int>(i / nPerPage);
		}
	}
	return -1;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsFindLayoutPoints
// [機能]	チャンネルを地点にまとめる
// [引数]	data	: データ
//			aPoint	: 出力先。最大値は NaN
// [戻値]	false はメモリ不足
// [備考]	まとめ方と、優先するチャンネルの決まりは HsLayoutByDistance と同じ。1地点の項目は、同じ位置コード、同じ計器
//			からとる。位置の情報(dist_km、lat と lon、site)のない観測点は含めない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsFindLayoutPoints(const CHsDataMF& data, CHsLayoutPointArray& aPoint)
{
	aPoint.RemoveAll();
	CHsArray<SChannel>	aChannel;
	for (int i = 0; i < data.GetChannels(); ++i)
	{
		SChannel	ch;
		if (Classify(data, i, ch) && aChannel.Add(ch) < 0)
		{
			return false;
		}
	}
	SChannel* const	pBegin	= aChannel.GetData();
	SChannel* const	pEnd	= pBegin + aChannel.GetSize();
	std::sort(pBegin, pEnd, HsStationRankLess);
	for (SChannel* p = pBegin; p != pEnd; )
	{
		SChannel*	q	= p + 1;
		while (q != pEnd && q->strStation == p->strStation)
		{
			++q;
		}
		HsLayoutPoint	point;
		if (MakePoint(data, p, q, point) && aPoint.Add(point) < 0)
		{
			return false;
		}
		p = q;
	}
	SetArrivals(data, aPoint);
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsCalcLayoutPeaks
// [機能]	地点の項目ごとの最大値を求める
// [引数]	data		: データ
//			aPoint		: HsFindLayoutPoints の結果
//			pProgress	: 進み具合の表示と中止。nullptr は通知しない
//			nThreads	: スレッド数。0 以下は自動
// [戻値]	Ok、Canceled、NoMemory。Ok 以外では aPoint を変えない
// [備考]	チャンネルごとに、全データの元の点の有効な値を順に足すので、結果はスレッド数によらない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsAnalResult HsCalcLayoutPeaks(const CHsDataMF& data, CHsLayoutPointArray& aPoint, IHsProgress* pProgress,
	int nThreads)
{
	// 読むチャンネル(重複なし)=====================================================================
	CHsIntArray	anSlot;		// チャンネルごとの anCh の番号。読まなければ -1
	CHsIntArray	anCh;
	if (!anSlot.SetSize(data.GetChannels()))
	{
		return EHsAnalResult::NoMemory;
	}
	std::fill(anSlot.GetData(), anSlot.GetData() + anSlot.GetSize(), -1);
	for (int64_t i = 0; i < aPoint.GetSize(); ++i)
	{
		for (const int nCh : aPoint[i].anCh)
		{
			if (nCh >= 0 && anSlot[nCh] < 0)
			{
				anSlot[nCh] = static_cast<int>(anCh.GetSize());
				if (anCh.Add(nCh) < 0)
				{
					return EHsAnalResult::NoMemory;
				}
			}
		}
	}
	// 共通の時間軸でないグループは、元の行を読む---------------------------------------------------
	CHsGroupViews	views;
	if (!views.Init(data))
	{
		return EHsAnalResult::NoMemory;
	}
	int64_t	nTotal	= 0;
	for (int64_t i = 0; i < anCh.GetSize(); ++i)
	{
		const CHsDataMF*	pView	= views.Find(anCh[i]);
		nTotal += (pView ? pView : &data)->GetAbsSteps();
	}
	if (pProgress && !pProgress->OnProgress(0, std::max<int64_t>(nTotal, 1)))
	{
		return EHsAnalResult::Canceled;
	}
	// 合計と範囲===================================================================================
	const int		nUse	= std::max(1, std::min(HsPickThreads(nThreads, nTotal, WORK_PER_THREAD),
		HsGetThreadCount() * 4));
	CHsArray<SStat>	aStat;
	CHsDoubleArray	adBuffer;
	if (!aStat.SetSize(anCh.GetSize()) || !adBuffer.SetSize(nUse * BLOCK))
	{
		return EHsAnalResult::NoMemory;
	}
	std::atomic<int64_t>	nDone{ 0 };
	std::atomic<bool>		bCancel{ false };
	SStat* const			pStat	= aStat.GetData();
	double* const			pBuffer	= adBuffer.GetData();
	HsParallelInvoke(anCh.GetSize(), nUse, [&](int64_t k, int nThread)
	{
		const int			nCh		= anCh[k];
		const CHsScaleData&	channel	= data.GetChannel(nCh);
		const CHsDataMF*	pView	= views.Find(nCh);
		const CHsDataMF&	source	= pView ? *pView : data;
		const int			nColumn	= pView ? views.Column(nCh) : nCh;
		const int64_t		nRows	= source.GetAbsSteps();
		double* const		p		= pBuffer + nThread * BLOCK;
		SStat				stat;
		for (int64_t nPos = 0; nPos < nRows; nPos += BLOCK)
		{
			if (bCancel)
			{
				return false;
			}
			const int64_t	nCount	= std::min(BLOCK, nRows - nPos);
			source.ReadValues(nColumn, nPos, nCount, p, false);
			for (int64_t i = 0; i < nCount; ++i)
			{
				const double	d	= p[i];
				if (channel.IsValidValue(d) && std::isfinite(d))
				{
					stat.dSum += d;
					stat.dMin = std::min(stat.dMin, d);
					stat.dMax = std::max(stat.dMax, d);
					++stat.nCount;
				}
			}
			const int64_t	nNow	= nDone += nCount;
			if (nThread == 0 && pProgress && !pProgress->OnProgress(nNow, nTotal))
			{
				bCancel = true;
				return false;
			}
		}
		pStat[k] = stat;
		return true;
	});
	if (bCancel)
	{
		return EHsAnalResult::Canceled;
	}
	// 地点に入れる=================================================================================
	for (int64_t i = 0; i < aPoint.GetSize(); ++i)
	{
		HsLayoutPoint&	point	= aPoint[i];
		double			adMax[3]	= { NaN, NaN, NaN };	// 加速度、速度、変位
		double			dVector		= NaN;
		point.dIntensity = NaN;
		for (int n = 0; n < HS_LAYOUT_ITEMS; ++n)
		{
			point.abPeak[n]		= false;
			point.adCenter[n]	= 0.0;
			point.adPeak[n]		= 0.0;
			const int	nCh		= point.anCh[n];
			if (nCh < 0 || pStat[anSlot[nCh]].nCount == 0)
			{
				continue;
			}
			const SStat&		stat	= pStat[anSlot[nCh]];
			const CHsScaleData&	channel	= data.GetChannel(nCh);
			const int			nKind	= KindOfItem(n);
			point.abPeak[n] = true;
			if (nKind == KIND_INT)
			{
				point.adPeak[n]		= stat.dMax;
				point.dIntensity	= stat.dMax;
				continue;
			}
			const double	dCenter	= HsIsCalculatedTag(channel.GetTagName()) ? 0.0
				: stat.dSum / static_cast<double>(stat.nCount);
			point.adCenter[n]	= dCenter;
			point.adPeak[n]		= std::max(stat.dMax - dCenter, dCenter - stat.dMin);
			double	dScale	= 1.0;
			KindOfUnit(channel.GetUnit(), dScale);
			const double	dValue	= point.adPeak[n] * dScale;
			if (nKind == KIND_VACC)
			{
				dVector = dValue;
			}
			else if (nKind >= KIND_ACC)
			{
				double&	dMax	= adMax[nKind - KIND_ACC];
				dMax = std::isnan(dMax) ? dValue : std::max(dMax, dValue);
			}
		}
		point.dMaxAcc	= std::isnan(dVector) ? adMax[0] : dVector;
		point.dMaxVel	= adMax[1];
		point.dMaxDisp	= adMax[2];
	}
	if (pProgress)
	{
		pProgress->OnProgress(std::max<int64_t>(nTotal, 1), std::max<int64_t>(nTotal, 1));
	}
	return EHsAnalResult::Ok;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsGetLayoutItems
// [機能]	どれかの地点にある項目を調べる
// [引数]	aPoint	: 地点の一覧
//			abHas	: 出力先
// [戻値]	なし
// [備考]	ほかの項目と同じチャンネルしかない記録は、ないものとする
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void HsGetLayoutItems(const CHsLayoutPointArray& aPoint, bool (&abHas)[HS_LAYOUT_ITEMS])
{
	std::fill(abHas, abHas + HS_LAYOUT_ITEMS, false);
	for (int64_t i = 0; i < aPoint.GetSize(); ++i)
	{
		for (int n = 0; n < HS_LAYOUT_ITEMS; ++n)
		{
			abHas[n] = abHas[n] || aPoint[i].anCh[n] >= 0;
		}
	}
	// 記録が、全部の地点で加速度、速度、変位のどれかと同じチャンネルなら、記録を除く
	for (int c = 0; c < COMPONENTS; ++c)
	{
		bool	bOwn	= false;		// true:記録にしかないチャンネルがある
		for (int64_t i = 0; i < aPoint.GetSize(); ++i)
		{
			const int*	p	= aPoint[i].anCh;
			bOwn = bOwn || (p[c] >= 0 && p[c] != p[COMPONENTS + c] && p[c] != p[COMPONENTS * 2 + c]
				&& p[c] != p[COMPONENTS * 3 + c]);
		}
		abHas[c] = abHas[c] && bOwn;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsHasLayoutEvent
// [機能]	震源と距離の分かる地点があるかを調べる
// [引数]	aPoint	: 地点の一覧
// [戻値]	true:ある
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsHasLayoutEvent(const CHsLayoutPointArray& aPoint)
{
	for (int64_t i = 0; i < aPoint.GetSize(); ++i)
	{
		if (aPoint[i].bEvent && aPoint[i].bDist)
		{
			return true;
		}
	}
	return false;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsBuildSeismicLayout
// [機能]	地点を並べ、ページに分けて、列ごとの線の設定と、重ねて描くものを作る
// [引数]	data	: データ
//			aPoint	: 最大値を入れた地点の一覧
//			option	: 配置の設定
//			cfgBase	: 線の色と太さ、X軸、全体の設定の元
//			result	: 出力先
// [戻値]	false はメモリ不足
// [備考]	選んだ項目がどの地点にもなければ、ある最初の項目を使う。比例の配置では、距離の分からない地点を除き、
//			Block は Flow にする
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsBuildSeismicLayout(const CHsDataMF& data, const CHsLayoutPointArray& aPoint,
	const HsSeismicLayoutOption& option, const CHsLineChartCfgArray& cfgBase, HsSeismicLayoutResult& result)
{
	result = HsSeismicLayoutResult();
	HsSeismicLayoutInfo&	info	= result.info;
	for (int c = 0; c < HS_LAYOUT_COLUMNS; ++c)
	{
		CHsLineChartCfgArray&	cfg	= result.acfg[c];
		if (cfgBase.GetSize() <= HS_CHART_SERIES || cfg.GetSize() <= HS_CHART_SERIES)
		{
			return false;
		}
		cfg = cfgBase;
		for (int i = 1; i <= HS_CHART_SERIES; ++i)
		{
			cfg[i].m_bDisp = false;
		}
	}
	// 項目=========================================================================================
	bool	abHas[HS_LAYOUT_ITEMS];
	HsGetLayoutItems(aPoint, abHas);
	int		anItem[HS_LAYOUT_ITEMS];
	int		nItems	= 0;
	for (int n = 0; n < HS_LAYOUT_ITEMS; ++n)
	{
		if (option.abItem[n] && abHas[n])
		{
			anItem[nItems++] = n;
		}
	}
	for (int n = 0; n < HS_LAYOUT_ITEMS && nItems == 0; ++n)
	{
		if (abHas[n])
		{
			anItem[nItems++] = n;
		}
	}
	if (nItems == 0)
	{
		return true;
	}
	const HsSeismicLayoutOption	colors;		// 項目ごとの決まった色
	int		nAutoColors	= 0;		// 色が自動の項目の数
	for (int k = 0; k < nItems; ++k)
	{
		info.abItem[anItem[k]] = true;
		nAutoColors += option.abColor[anItem[k]] ? 0 : 1;
	}
	// 地点を選んで並べる===========================================================================
	CHsIntArray&	anOrder	= info.anOrder;
	for (int i = 0; i < static_cast<int>(aPoint.GetSize()); ++i)
	{
		const HsLayoutPoint&	point	= aPoint[i];
		bool					bAny	= false;
		for (int k = 0; k < nItems; ++k)
		{
			bAny = bAny || point.anCh[anItem[k]] >= 0;
		}
		if (bAny && (!option.bProportional || point.bDist) && option.astrHidden.Find(point.strCode) < 0
			&& anOrder.Add(i) < 0)
		{
			return false;
		}
	}
	const EHsLayoutOrder	eOrder	= option.eOrder;
	std::sort(anOrder.GetData(), anOrder.GetData() + anOrder.GetSize(), [&aPoint, eOrder](int a, int b)
	{
		const HsLayoutPoint&	pa	= aPoint[a];
		const HsLayoutPoint&	pb	= aPoint[b];
		// 値の大きい順。ないものは後ろ
		if (eOrder != EHsLayoutOrder::Distance)
		{
			const double	va	= eOrder == EHsLayoutOrder::Intensity ? pa.dIntensity : pa.dMaxAcc;
			const double	vb	= eOrder == EHsLayoutOrder::Intensity ? pb.dIntensity : pb.dMaxAcc;
			if (std::isnan(va) != std::isnan(vb))
			{
				return std::isnan(vb);
			}
			if (!std::isnan(va) && va != vb)
			{
				return va > vb;
			}
		}
		if (pa.bDist != pb.bDist)
		{
			return pa.bDist;
		}
		if (pa.bDist && pa.dDistKm != pb.dDistKm)
		{
			return pa.dDistKm < pb.dDistKm;
		}
		const int	n	= pa.strCode.CompareNoCase(pb.strCode);
		return n != 0 ? n < 0 : a < b;
	});
	// P波の到着にそろえる==========================================================================
	// そろえるときは P波の分からない地点を除き、一番早い到着を基準に、地点ごとに線を進める
	const bool		bAligned	= option.eTime == EHsLayoutTime::PWave && HsHasLayoutEvent(aPoint);
	const double	dRate		= data.GetSmpRateHz();
	double			dRefPos		= 0.0;
	CHsArray<int64_t>	anShift;
	if (bAligned)
	{
		CHsIntArray	anArrived;
		bool		bFirst	= true;
		for (int64_t i = 0; i < anOrder.GetSize(); ++i)
		{
			const double	dP	= aPoint[anOrder[i]].dPPos;
			if (std::isnan(dP))
			{
				continue;
			}
			dRefPos	= bFirst ? dP : std::min(dRefPos, dP);
			bFirst	= false;
			if (anArrived.Add(anOrder[i]) < 0)
			{
				return false;
			}
		}
		anOrder	= std::move(anArrived);
		if (!anShift.SetSize(aPoint.GetSize()))
		{
			return false;
		}
		for (int64_t i = 0; i < anOrder.GetSize(); ++i)
		{
			const double	dP	= aPoint[anOrder[i]].dPPos;
			anShift[anOrder[i]]	= std::llround((dP - dRefPos) * dRate);
		}
	}
	// 地点の線を進める量
	const auto	Shift	= [&](const HsLayoutPoint& point)
	{
		return bAligned ? anShift[&point - aPoint.GetData()] : int64_t{ 0 };
	};
	// ページと列===================================================================================
	const bool				bProp		= option.bProportional;
	const EHsLayoutArrange	eArrange	= bProp && option.eArrange == EHsLayoutArrange::Block
		? EHsLayoutArrange::Flow : option.eArrange;
	const bool	bByItem		= eArrange == EHsLayoutArrange::ByItem;
	const int	nReq		= std::clamp(option.nColumns, 1, HS_LAYOUT_COLUMNS);
	const int	nByColumns	= std::min(nReq, nItems);
	const int	nPerColumn	= bByItem ? (nItems + nByColumns - 1) / nByColumns : nItems;	// 1列の、地点あたりの本数
	info.nRows		= std::min(std::clamp(option.nRows, 1, HS_LAYOUT_ROWS_MAX), HS_CHART_SERIES / nPerColumn);
	info.nPoints	= static_cast<int>(anOrder.GetSize());
	info.nPerPage	= bByItem ? info.nRows : info.nRows * nReq;
	info.nPages		= (info.nPoints + info.nPerPage - 1) / info.nPerPage;
	info.nPage		= std::clamp(option.nPage, 0, std::max(info.nPages - 1, 0));
	const int	nFirst	= info.nPage * info.nPerPage;
	const int	nShown	= std::min(info.nPoints - nFirst, info.nPerPage);
	if (nShown <= 0)
	{
		return true;
	}
	info.nColumns	= bByItem ? nByColumns : (nShown + info.nRows - 1) / info.nRows;
	const int	nSlots	= info.nPages > 1 ? info.nRows : (bByItem ? nShown : std::min(nShown, info.nRows));
	// 目盛り(全部のページの地点から)===============================================================
	CHsArray<SScale>	aScale;
	for (int i = 0; i < info.nPoints; ++i)
	{
		for (int k = 0; k < nItems; ++k)
		{
			if (!AddScale(data, aPoint[anOrder[i]], anItem[k], aScale))
			{
				return false;
			}
		}
	}
	// 走時の線に使う震源
	const HsLayoutPoint*	pEvent	= nullptr;
	for (int i = 0; i < info.nPoints && !pEvent; ++i)
	{
		if (aPoint[anOrder[i]].bEvent)
		{
			pEvent = &aPoint[anOrder[i]];
		}
	}
	const double	dWave	= std::clamp(option.nWaveHeight, HS_LAYOUT_WAVE_MIN, HS_LAYOUT_WAVE_MAX);
	// 列ごとの線===================================================================================
	for (int c = 0; c < info.nColumns; ++c)
	{
		CHsLineChartCfgArray&	cfg		= result.acfg[c];
		HsSeismicOverlay&		overlay	= result.aOverlay[c];
		overlay.bAligned	= bAligned;
		overlay.dRefPos		= dRefPos;
		const int	nBegin	= nFirst + (bByItem ? 0 : c * info.nRows);
		const int	nEnd	= bByItem ? nFirst + nShown : std::min(nBegin + info.nRows, nFirst + nShown);
		int			anColumn[HS_LAYOUT_ITEMS];
		int			nColumnItems	= 0;
		double		dWeight			= 0.0;		// この列の項目の、高さの比の合計
		for (int k = 0; k < nItems; ++k)
		{
			if (!bByItem || k % nByColumns == c)
			{
				anColumn[nColumnItems++]	= anItem[k];
				dWeight						+= std::clamp(option.anHeight[anItem[k]], 1, HS_LAYOUT_WEIGHT_MAX);
			}
		}
		const auto	Weight	= [&](int k)
		{
			return static_cast<double>(std::clamp(option.anHeight[anColumn[k]], 1, HS_LAYOUT_WEIGHT_MAX));
		};
		// 比例の配置の、距離の範囲---------------------------------------------------------------
		HsDistanceAxis&	axis	= overlay.axis;
		if (bProp)
		{
			axis.bUse		= true;
			axis.dTopKm		= aPoint[anOrder[nBegin]].dDistKm;
			axis.dBottomKm	= axis.dTopKm;
			for (int i = nBegin + 1; i < nEnd; ++i)
			{
				axis.dTopKm		= std::min(axis.dTopKm, aPoint[anOrder[i]].dDistKm);
				axis.dBottomKm	= std::max(axis.dBottomKm, aPoint[anOrder[i]].dDistKm);
			}
			const bool	bSpan	= axis.dBottomKm > axis.dTopKm;
			axis.dTopPos	= bSpan ? dWave / 2.0 : 50.0;
			axis.dBottomPos	= bSpan ? 100.0 - dWave / 2.0 : 50.0;
			if (option.bTravel && pEvent)
			{
				axis.bTravel	= true;
				axis.dEventPos	= pEvent->dEventPos;
				axis.dDepthKm	= pEvent->dDepthKm;
			}
			cfg.m_bClip = false;
		}
		// 線-------------------------------------------------------------------------------------
		int			nSeries	= 0;
		int			nAuto	= 0;		// 設定の元の色を使った線の数
		const auto	Add		= [&](const HsLayoutPoint& point, int nItem, double dTop, double dHeight)
		{
			const int	nCh	= point.anCh[nItem];
			if (nCh < 0 || nSeries >= HS_CHART_SERIES)
			{
				return;
			}
			CHsLineChartCfg&	series	= cfg[++nSeries];
			series.m_bDisp		= true;
			series.m_nChannel	= nCh;
			series.m_strTag		= data.GetChannel(nCh).GetTagName();
			series.m_nData		= 0;
			series.m_nShift		= Shift(point);
			series.m_nDigit		= data.GetChannel(nCh).GetDigit();
			if (option.abColor[nItem])
			{
				series.m_dwColor = option.adwColor[nItem];
			}
			else
			{
				series.m_dwColor = nAutoColors > 1 ? colors.adwColor[nItem] : cfgBase[++nAuto].m_dwColor;
			}
			if (option.eScale == EHsLayoutScale::Common)
			{
				SetRange(data, point, nItem, aScale, series);
			}
			else
			{
				CHsArray<SScale>	aOwn;
				for (int k = 0; k < nItems; ++k)
				{
					AddScale(data, point, anItem[k], aOwn);
				}
				SetRange(data, point, nItem, aOwn, series);
			}
			SetBand(series, dTop, dHeight);
		};
		// 地点の帯の印。nFrom の次から今までの系列が、この帯の中
		const auto	Mark	= [&](const HsLayoutPoint& point, int nFrom, double dTop, double dHeight)
		{
			if (bProp || !option.bTravel)
			{
				return true;
			}
			HsTravelMark	mark;
			mark.dPPos	= point.dPPos;
			mark.dSPos	= point.dSPos;
			if (std::isnan(mark.dPPos) && std::isnan(mark.dSPos))
			{
				return true;
			}
			if (bAligned)		// P波は全部同じ位置。S波は線と同じだけ戻す
			{
				mark.dPPos	= dRefPos;
				mark.dSPos	-= static_cast<double>(Shift(point)) / dRate;
			}
			mark.dTop		= dTop;
			mark.dHeight	= dHeight;
			for (int i = nFrom + 1; i <= nSeries && mark.nCount < HS_LAYOUT_ITEMS; ++i)
			{
				mark.anSeries[mark.nCount]	= i;
				mark.anChannel[mark.nCount]	= cfg[i].m_nChannel;
				++mark.nCount;
			}
			if (mark.nCount > 0)
			{
				const CHsLineChartCfg&	first	= cfg[mark.anSeries[0]];
				const CHsLineChartCfg&	last	= cfg[mark.anSeries[mark.nCount - 1]];
				mark.dAbove	= first.m_dDispST - dTop;
				mark.dBelow	= dTop + dHeight - (last.m_dDispST + last.m_dDispRNG);
			}
			return overlay.aMark.Add(mark) >= 0;
		};
		if (eArrange == EHsLayoutArrange::Block)
		{
			double	dSum	= 0.0;
			for (int k = 0; k < nColumnItems; ++k)
			{
				const double	dBlockTop	= 100.0 * dSum / dWeight;
				dSum += Weight(k);
				const double	dBlock		= 100.0 * dSum / dWeight - dBlockTop;
				for (int i = nBegin; i < nEnd; ++i)
				{
					const HsLayoutPoint&	point	= aPoint[anOrder[i]];
					const double	dTop	= dBlockTop + dBlock * (i - nBegin) / nSlots;
					const double	dHeight	= dBlockTop + dBlock * (i - nBegin + 1) / nSlots - dTop;
					const int		nFrom	= nSeries;
					Add(point, anColumn[k], dTop, dHeight);
					if (!Mark(point, nFrom, dTop, dHeight))
					{
						return false;
					}
				}
			}
			continue;
		}
		for (int i = nBegin; i < nEnd; ++i)
		{
			const HsLayoutPoint&	point	= aPoint[anOrder[i]];
			if (bProp)
			{
				const double	dSpan	= axis.dBottomKm - axis.dTopKm;
				const double	dCenter	= dSpan > 0.0
					? axis.dTopPos + (point.dDistKm - axis.dTopKm) / dSpan * (axis.dBottomPos - axis.dTopPos) : 50.0;
				for (int k = 0; k < nColumnItems; ++k)
				{
					Add(point, anColumn[k], dCenter - dWave / 2.0, dWave);
				}
				continue;
			}
			const double	dTop	= 100.0 * (i - nBegin) / nSlots;
			const double	dHeight	= 100.0 * (i - nBegin + 1) / nSlots - dTop;
			const int		nFrom	= nSeries;
			double			dSum	= 0.0;
			for (int k = 0; k < nColumnItems; ++k)
			{
				const double	dItemTop	= dTop + dHeight * dSum / dWeight;
				dSum += Weight(k);
				Add(point, anColumn[k], dItemTop, dTop + dHeight * dSum / dWeight - dItemTop);
			}
			if (!Mark(point, nFrom, dTop, dHeight))
			{
				return false;
			}
		}
	}
	return true;
}
