//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsEpicenter.cpp
//	目的		:	震央距離と方位の計算
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "lib/HsMeas/HsEpicenter.h"

#include <cmath>

namespace
{
	constexpr double	PI				= 3.14159265358979323846;
	constexpr double	EARTH_RADIUS_KM	= 6371.0;
	constexpr double	FLATTENING		= 1.0 / 298.257223563;	// 地球の扁平率(WGS84)
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsEpicenterDistance
// [機能]	震央距離と方位を求める
// [引数]	dEventLat, dEventLon		: 震央の緯度、経度 [度]
//			dStationLat, dStationLon	: 観測点の緯度、経度 [度]
//			dDistKm						: 震央距離 [km]
//			dBazDeg						: 観測点から見た震央の方位 [度]
// [戻値]	true:成功、false:数でない値か、緯度の範囲外
// [備考]	緯度を地心緯度に直して、半径 6371 km の球の上で求める。同じ点の方位は 0
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsEpicenterDistance(double dEventLat, double dEventLon, double dStationLat, double dStationLon,
	double& dDistKm, double& dBazDeg)
{
	if (!std::isfinite(dEventLon) || !std::isfinite(dStationLon) || !(std::fabs(dEventLat) <= 90.0)
		|| !(std::fabs(dStationLat) <= 90.0))
	{
		return false;
	}
	constexpr double	RAD	= PI / 180.0;
	// 地心緯度。tan φ' = (1-f)^2 tan φ
	const auto	Geocentric	= [](double dLat)
	{
		constexpr double	k	= (1.0 - FLATTENING) * (1.0 - FLATTENING);
		return std::atan2(k * std::sin(dLat * RAD), std::cos(dLat * RAD));
	};
	const double	s		= Geocentric(dStationLat);
	const double	e		= Geocentric(dEventLat);
	const double	dLon	= (dEventLon - dStationLon) * RAD;
	const double	y		= std::sin(dLon) * std::cos(e);
	const double	x		= std::cos(s) * std::sin(e) - std::sin(s) * std::cos(e) * std::cos(dLon);
	const double	z		= std::sin(s) * std::sin(e) + std::cos(s) * std::cos(e) * std::cos(dLon);
	dDistKm = std::atan2(std::hypot(x, y), z) * EARTH_RADIUS_KM;
	double	dBaz	= std::atan2(y, x) / RAD;
	if (dBaz < 0.0)
	{
		dBaz += 360.0;
	}
	dBazDeg = dBaz < 360.0 ? dBaz : 0.0;
	return true;
}
