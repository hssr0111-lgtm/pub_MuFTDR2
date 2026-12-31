#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	HsTestStation.h
//	目的		:	観測点の拡張情報を付けた合成データを作る
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cmath>
#include <filesystem>
#include <string>
#include <vector>

#include "HsTestTmd.h"
#include "lib/HsMeas/HsExtInfo.h"

//---------------------------------------------------------------------------------------------------------------------
//	目的:	1チャンネルの指定。dDist が非数なら dist_km を、dLat が非数なら lat と lon を付けない
//---------------------------------------------------------------------------------------------------------------------
struct HsTestStation
{
	const char*	pszTag;					// TAG
	double		dDist;					// 震央距離 [km]
	double		dLat	= std::nan("");	// 緯度
	double		dLon	= 140.0;		// 経度
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsTestStationData
// [機能]	指定のチャンネルを持つ 200 ステップのデータを作る
// [引数]	data		: 作る先
//			dir			: 作業用のフォルダー
//			aStation	: チャンネルの指定
//			bEvent		: true:震源(ev_lat 36、ev_lon 140、名前、M6.4)を付ける
// [戻値]	true:成功
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
inline bool HsTestStationData(CHsDataMF& data, const std::filesystem::path& dir, const std::vector<HsTestStation>& aStation,
	bool bEvent = false)
{
	std::vector<HSS_TMD_DATAINFO>	info;
	for (const HsTestStation& station : aStation)
	{
		info.push_back(HsTestInfo(station.pszTag, 0.0f, 100.0f));
	}
	std::vector<uint16_t>	values(info.size() * 200);
	for (size_t i = 0; i < values.size(); ++i)
	{
		values[i] = static_cast<uint16_t>(50 + 40 * std::sin(static_cast<double>(i / info.size()) * 0.1));
	}
	if (!HsTestLoadU16(data, dir, info, values))
	{
		return false;
	}
	// 拡張情報-------------------------------------------------------------------------------------
	for (size_t i = 0; i < aStation.size(); ++i)
	{
		CHsExtInfo	ext;
		if (!std::isnan(aStation[i].dDist))
		{
			ext.SetReal("dist_km", aStation[i].dDist);
		}
		if (!std::isnan(aStation[i].dLat))
		{
			ext.SetReal("lat", aStation[i].dLat);
			ext.SetReal("lon", aStation[i].dLon);
		}
		if (bEvent)
		{
			ext.SetReal("ev_lat", 36.0);
			ext.SetReal("ev_lon", 140.0);
			ext.SetText("ev_name", "Test & Sea");
			ext.SetReal("ev_mag", 6.4);
		}
		if (!data.SetChannelExt(static_cast<int>(i), ext))
		{
			return false;
		}
	}
	return true;
}
