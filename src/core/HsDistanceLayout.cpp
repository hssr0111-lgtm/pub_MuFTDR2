//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ・計算）
//	ファイル名	:	HsDistanceLayout.cpp
//	目的		:	震源からの距離の順に、グラフの線を並べる
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "core/HsDistanceLayout.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "lib/HsMeas/HsEpicenter.h"
#include "lib/base/HsArray.h"
#include "lib/base/HsString.h"

namespace
{
	//---------------------------------------------------------------------------------------------------------------------
	//	目的:	並べる候補の1チャンネル
	//---------------------------------------------------------------------------------------------------------------------
	struct SCandidate
	{
		CHsString	strStation;			// 観測点を区別する文字列(大文字)
		CHsString	strLocation;		// 位置コード。"--" は空にする
		CHsString	strTag;				// TAG
		double		dRate		= 0.0;	// 周波数 [Hz]
		double		dDist		= 0.0;	// 震央距離 [km]
		int			nChannel	= 0;	// チャンネル番号
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	EndsWith
	// [機能]	文字列の末尾が、指定の文字列と一致するかを調べる
	// [引数]	str		: 調べる文字列
	//			pszTail	: 末尾の文字列
	// [戻値]	true:一致する
	// [備考]	大文字と小文字は区別しない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool EndsWith(const CHsString& str, const char* pszTail)
	{
		const int	nTail	= static_cast<int>(std::strlen(pszTail));
		return str.GetLength() >= nTail && str.Right(nTail).CompareNoCase(pszTail) == 0;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	IsTarget
	// [機能]	チャンネルが、並べる対象かを調べる
	// [引数]	channel	: チャンネル
	//			eTarget	: 対象
	// [戻値]	true:対象
	// [備考]	加速度は、加速度計の記録(単位が m/s2)もそのまま対象にする。加速度計には ～_ACC を作らないため
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool IsTarget(const CHsScaleData& channel, EHsLayoutTarget eTarget)
	{
		const CHsString	strTag	= channel.GetTagName();
		switch (eTarget)
		{
		case EHsLayoutTarget::CompZ:		return EndsWith(strTag, "Z");
		case EHsLayoutTarget::CompN:		return EndsWith(strTag, "N");
		case EHsLayoutTarget::CompE:		return EndsWith(strTag, "E");
		case EHsLayoutTarget::Comp1:		return EndsWith(strTag, "1");
		case EHsLayoutTarget::Comp2:		return EndsWith(strTag, "2");
		case EHsLayoutTarget::Comp3:		return EndsWith(strTag, "3");
		case EHsLayoutTarget::CompX:		return EndsWith(strTag, "X");
		case EHsLayoutTarget::CompY:		return EndsWith(strTag, "Y");
		case EHsLayoutTarget::Acc:
			return EndsWith(strTag, "Z_ACC") || (EndsWith(strTag, "Z") && channel.GetUnit().CompareNoCase("m/s2") == 0);
		case EHsLayoutTarget::Disp:			return EndsWith(strTag, "Z_DSP");
		case EHsLayoutTarget::VectorAcc:	return EndsWith(strTag, "_VACC");
		case EHsLayoutTarget::Intensity:	return EndsWith(strTag, "_INT");
		default:							return false;
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	DistanceOf
	// [機能]	チャンネルの震央距離を求める
	// [引数]	ext			: チャンネルの拡張情報
	//			pEpicenter	: 震源。nullptr なら dist_km を使う
	//			dDist		: 距離 [km] の格納先
	// [戻値]	true:求めた、false:要る情報がないか、値が使えない
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool DistanceOf(const CHsExtInfo& ext, const HsEpicenter* pEpicenter, double& dDist)
	{
		if (!pEpicenter)
		{
			return ext.GetReal("dist_km", dDist) && std::isfinite(dDist) && dDist >= 0.0;
		}
		double	dLat	= 0.0;
		double	dLon	= 0.0;
		double	dBaz	= 0.0;
		return ext.GetReal("lat", dLat) && ext.GetReal("lon", dLon)
			&& HsEpicenterDistance(pEpicenter->dLat, pEpicenter->dLon, dLat, dLon, dDist, dBaz);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SetStation
	// [機能]	候補の観測点と位置コードを決める
	// [引数]	candidate	: strTag と nChannel を設定した候補
	//			ext			: チャンネルの拡張情報
	// [戻値]	なし
	// [備考]	TAG が network.station.location.channel の形(読込の後は、区切りが _ になる。計算したチャンネルは後ろに
	//			_ACC などが付く)なら network と station、そうでなければ lat と lon の組。
	//			どちらもなければ、チャンネルごとに別の観測点にする
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void SetStation(SCandidate& candidate, const CHsExtInfo& ext)
	{
		const CHsString&	strTag	= candidate.strTag;
		const char			cDelim	= strTag.Find('.') >= 0 ? '.' : '_';
		if (strTag.GetFieldCount(cDelim) >= 4)
		{
			const CHsString	strNet		= strTag.GetField(cDelim, 0);
			const CHsString	strStation	= strTag.GetField(cDelim, 1);
			if (!strNet.IsEmpty() && !strStation.IsEmpty())
			{
				candidate.strStation	= "N:" + strNet + "." + strStation;
				candidate.strStation.MakeUpper();
				candidate.strLocation	= strTag.GetField(cDelim, 2);
				if (candidate.strLocation == "--")
				{
					candidate.strLocation.Empty();
				}
				return;
			}
		}
		double	dLat	= 0.0;
		double	dLon	= 0.0;
		if (ext.GetReal("lat", dLat) && ext.GetReal("lon", dLon))
		{
			candidate.strStation.Format("L:%.9g,%.9g", dLat, dLon);
		}
		else
		{
			candidate.strStation.Format("C:%d", candidate.nChannel);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	RateOf
	// [機能]	チャンネルの周波数を求める
	// [引数]	data	: データ
	//			nCh		: チャンネル番号(範囲内)
	// [戻値]	周波数 [Hz]
	// [備考]	周波数の違うチャンネルがあるデータは、チャンネルのグループの周波数
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double RateOf(const CHsDataMF& data, int nCh)
	{
		if (!data.IsGrouped())
		{
			return data.GetSmpRateHz();
		}
		const CHsDataGroup&	group	= data.GetGroup(data.GetChannelGroup(nCh));
		return HsSampleRateToHz(group.m_dSmpRate, group.m_nRateType);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsLayoutByDistance
// [機能]	震央距離の近い順に、線を上から下へ並べる
// [引数]	data		: データ
//			cfg			: 表示設定。並べた線と、表示を切る線を書き換える
//			pEpicenter	: 震源。nullptr ならチャンネルの dist_km を使う
//			eTarget		: 対象
//			nMaxLines	: 最大の本数。1～HS_LAYOUT_LINES_MAX に収める
// [戻値]	並べた本数。0 なら cfg を変えない
// [備考]	同じ観測点に対象が複数あれば、周波数の高いもの、位置コードの若いもの、TAG の順で1つを使う。
//			同じ距離の観測点は TAG の順。位置(上端から数える)と高さは %。100 を本数で分け、端数は割り振る
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int HsLayoutByDistance(const CHsDataMF& data, CHsLineChartCfgArray& cfg, const HsEpicenter* pEpicenter,
	EHsLayoutTarget eTarget, int nMaxLines)
{
	if (cfg.GetSize() <= HS_CHART_SERIES)
	{
		return 0;
	}
	// 対象で、距離の分かるチャンネル===============================================================
	CHsArray<SCandidate>	aCandidate;
	for (int i = 0; i < data.GetChannels(); ++i)
	{
		const CHsScaleData&	channel	= data.GetChannel(i);
		SCandidate			candidate;
		if (!IsTarget(channel, eTarget) || !DistanceOf(channel.GetExt(), pEpicenter, candidate.dDist))
		{
			continue;
		}
		candidate.strTag	= channel.GetTagName();
		candidate.nChannel	= i;
		candidate.dRate		= RateOf(data, i);
		SetStation(candidate, channel.GetExt());
		if (aCandidate.Add(candidate) < 0)
		{
			return 0;
		}
	}
	if (aCandidate.IsEmpty())
	{
		return 0;
	}

	// 観測点ごとに1つ選ぶ==========================================================================
	SCandidate* const	pBegin	= aCandidate.GetData();
	SCandidate*			pEnd	= pBegin + aCandidate.GetSize();
	std::sort(pBegin, pEnd, [](const SCandidate& a, const SCandidate& b)
	{
		if (const int n = a.strStation.Compare(b.strStation))
		{
			return n < 0;
		}
		if (a.dRate != b.dRate)
		{
			return a.dRate > b.dRate;
		}
		if (const int n = a.strLocation.CompareNoCase(b.strLocation))
		{
			return n < 0;
		}
		const int	n	= a.strTag.CompareNoCase(b.strTag);
		return n != 0 ? n < 0 : a.nChannel < b.nChannel;
	});
	pEnd = std::unique(pBegin, pEnd, [](const SCandidate& a, const SCandidate& b) { return a.strStation == b.strStation; });

	// 近い順に並べる-------------------------------------------------------------------------------
	std::sort(pBegin, pEnd, [](const SCandidate& a, const SCandidate& b)
	{
		if (a.dDist != b.dDist)
		{
			return a.dDist < b.dDist;
		}
		const int	n	= a.strTag.CompareNoCase(b.strTag);
		return n != 0 ? n < 0 : a.nChannel < b.nChannel;
	});

	// 線の設定=====================================================================================
	const int	nLines	= std::min(static_cast<int>(pEnd - pBegin), std::clamp(nMaxLines, 1, HS_LAYOUT_LINES_MAX));
	for (int i = 1; i <= HS_CHART_SERIES; ++i)
	{
		CHsLineChartCfg&	series	= cfg[i];
		series.m_bDisp = i <= nLines;
		if (!series.m_bDisp)
		{
			continue;
		}
		const SCandidate&	candidate	= pBegin[i - 1];
		series.m_nChannel	= candidate.nChannel;
		series.m_strTag		= candidate.strTag;
		series.m_nData		= 0;
		series.SetChannelRange(data.GetChannel(candidate.nChannel));
		// 位置はグラフの上端から数える。本数は 100 以下なので、高さは 1 以上になる
		series.m_nDispST	= (i - 1) * 100 / nLines;
		series.m_nDispRNG	= i * 100 / nLines - series.m_nDispST;
	}
	return nLines;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsHasStationPosition
// [機能]	距離を求められる情報を持つチャンネルがあるかを調べる
// [引数]	data	: データ
// [戻値]	true:ある
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsHasStationPosition(const CHsDataMF& data)
{
	for (int i = 0; i < data.GetChannels(); ++i)
	{
		const CHsExtInfo&	ext	= data.GetChannel(i).GetExt();
		double				d	= 0.0;
		if (ext.GetReal("dist_km", d) || (ext.GetReal("lat", d) && ext.GetReal("lon", d)))
		{
			return true;
		}
	}
	return false;
}
