//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsDataGroup.cpp
//	目的		:	グループの時間軸の対応
//	作成		:	2026/12/29	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "lib/HsMeas/HsDataGroup.h"

#include <algorithm>
#include <cmath>

namespace
{
	constexpr double	SNAP_EPSILON	= 1.0e-6;		// 半点ちょうどの丸め誤差の余裕 [ステップ]
	constexpr double	AXIS_MAX		= 1.0e15;		// 周波数の比と、ずれ(ステップ)の上限
	constexpr int64_t	POS_LIMIT		= INT64_MAX / 4;	// 位置の上限。これを超える始まりは丸める
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsSampleRateToHz
// [機能]	サンプリングの値を Hz にする
// [引数]	dSmpRate	: サンプリングの値
//			nRateType	: 時間の単位 HS_TMD_TIME_xxx
// [戻値]	周波数 [Hz]
// [備考]	CHsScaleDataArray::CalcSamplingRate と同じ換算を、double のまま行う
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
double HsSampleRateToHz(double dSmpRate, int nRateType)
{
	switch (nRateType)
	{
	case HS_TMD_TIME_NSEC:	return dSmpRate * 1000000000.0;
	case HS_TMD_TIME_USEC:	return dSmpRate * 1000000.0;
	case HS_TMD_TIME_MSEC:	return dSmpRate * 1000.0;
	case HS_TMD_TIME_MIN:	return dSmpRate / 60.0;
	case HS_TMD_TIME_HOUR:	return dSmpRate / 3600.0;
	case HS_TMD_TIME_DAY:	return dSmpRate / (24 * 3600.0);
	}
	return dSmpRate;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataGroup::SetAxis
// [機能]	行と位置の対応を作る
// [引数]	dTopRate	: 共通の時間軸のサンプリングの値
//			nTopType	: 共通の時間軸の時間の単位
// [戻値]	false:周波数が正の有限の値でない、共通の時間軸より高い、比やずれが大きすぎる
// [備考]	単位が同じなら値どうしの比にする。換算の誤差を入れないため
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsDataGroup::SetAxis(double dTopRate, int nTopType)
{
	const bool		bSameType	= nTopType == m_nRateType;
	const double	dNum		= bSameType ? dTopRate : HsSampleRateToHz(dTopRate, nTopType);
	const double	dDen		= bSameType ? m_dSmpRate : HsSampleRateToHz(m_dSmpRate, m_nRateType);
	if (!(dDen > 0.0) || !std::isfinite(dNum) || !(dNum >= dDen) || !(dNum / dDen <= AXIS_MAX))
	{
		return false;
	}
	// ずれは、掛けてから割る(5ms × 100Hz が 0.5 ちょうどになるように)
	const double	dOffset	= static_cast<double>(m_nStartOffset) * HsSampleRateToHz(dTopRate, nTopType) / 1.0e9;
	if (!(std::fabs(dOffset) <= AXIS_MAX))
	{
		return false;
	}
	m_dNum		= dNum;
	m_dDen		= dDen;
	m_dOffset	= dOffset;
	m_bSame		= dNum == dDen;
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataGroup::RowStart
// [機能]	行の始まる、共通の時間軸の位置を返す
// [引数]	nRow	: 行。行数以上は、行が続くとした位置
// [戻値]	位置。負もある
// [備考]	nRow に対して減らない。i × R/r は、掛けてから割る
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int64_t CHsDataGroup::RowStart(int64_t nRow) const
{
	const double	dRow	= static_cast<double>(nRow);
	const double	dPos	= std::floor(m_dOffset + (m_bSame ? dRow : dRow * m_dNum / m_dDen) + 0.5 + SNAP_EPSILON);
	if (dPos >= static_cast<double>(POS_LIMIT))
	{
		return POS_LIMIT;
	}
	return dPos <= -static_cast<double>(POS_LIMIT) ? -POS_LIMIT : static_cast<int64_t>(dPos);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataGroup::RowAt
// [機能]	位置の行を返す
// [引数]	nPos	: 共通の時間軸の位置
// [戻値]	始まる位置が nPos 以下の最大の行。0 ～ m_nRows-1 に丸める
// [備考]	逆算で見当を付けてから、RowStart の定義に合わせて前後を調べる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int64_t CHsDataGroup::RowAt(int64_t nPos) const
{
	const double	dGuess	= (static_cast<double>(nPos) + 0.5 - m_dOffset) * m_dDen / m_dNum;
	const int64_t	nLast	= m_nRows - 1;
	int64_t			nRow	= !(dGuess > 0.0) ? 0 : (dGuess >= static_cast<double>(nLast) ? nLast : static_cast<int64_t>(dGuess));
	while (nRow > 0 && RowStart(nRow) > nPos)
	{
		--nRow;
	}
	while (nRow < nLast && RowStart(nRow + 1) <= nPos)
	{
		++nRow;
	}
	return nRow;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsSetGroupAxes
// [機能]	一番高い周波数を共通の時間軸にして、全グループの対応を作る
// [引数]	aGroup		: グループ。周波数、単位、ずれを設定しておく
//			nPreferType	: 同じ Hz のグループがあるときに選ぶ単位
//			dTopRate	: 共通の時間軸のサンプリングの値を返す
//			nTopType	: その単位を返す
// [戻値]	false:グループがない、周波数やずれが扱えない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsSetGroupAxes(CHsArray<CHsDataGroup>& aGroup, int nPreferType, double& dTopRate, int& nTopType)
{
	double	dBest	= 0.0;
	for (int64_t i = 0; i < aGroup.GetSize(); ++i)
	{
		const CHsDataGroup&	group	= aGroup[i];
		const double		dHz		= HsSampleRateToHz(group.m_dSmpRate, group.m_nRateType);
		if (!(group.m_dSmpRate > 0.0) || !std::isfinite(dHz))
		{
			return false;
		}
		if (dHz > dBest || (dHz == dBest && group.m_nRateType == nPreferType))
		{
			dBest		= dHz;
			dTopRate	= group.m_dSmpRate;
			nTopType	= group.m_nRateType;
		}
	}
	for (int64_t i = 0; i < aGroup.GetSize(); ++i)
	{
		if (!aGroup[i].SetAxis(dTopRate, nTopType))
		{
			return false;
		}
	}
	return !aGroup.IsEmpty();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsGroupsCover
// [機能]	全グループの行が、共通の時間軸の全部の位置を覆うかを調べる
// [引数]	aGroup	: 対応を作ったグループ
//			nSteps	: 共通の時間軸のステップ数
// [戻値]	true:最初の行の始まりが 0 以下で、最後の行の次の始まりが nSteps 以上
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsGroupsCover(const CHsArray<CHsDataGroup>& aGroup, int64_t nSteps)
{
	for (int64_t i = 0; i < aGroup.GetSize(); ++i)
	{
		const CHsDataGroup&	group	= aGroup[i];
		if (group.m_nRows <= 0 || group.RowStart(0) > 0 || group.RowStart(group.m_nRows) < nSteps)
		{
			return false;
		}
	}
	return true;
}
