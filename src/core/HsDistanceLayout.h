#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ・計算）
//	ファイル名	:	HsDistanceLayout.h
//	目的		:	震源からの距離の順に、グラフの線を並べる
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "lib/HsMeas/HsDataMF.h"
#include "lib/HsMeas/HsLineChartCfg.h"

//---------------------------------------------------------------------------------------------------------------------
//	目的:	並べる対象。INI に番号で保存するので、増やすときは後ろに足す
//---------------------------------------------------------------------------------------------------------------------
enum class EHsLayoutTarget
{
	CompZ,			// TAG の最後の文字が Z(上下)
	CompN,			// 同じく N(南北)
	CompE,			// 同じく E(東西)
	Comp1,			// 同じく 1
	Comp2,			// 同じく 2
	Comp3,			// 同じく 3
	CompX,			// 同じく X
	CompY,			// 同じく Y
	Acc,			// 上下の加速度。TAG が ～Z_ACC のもの、TAG の最後が Z で単位が m/s2 のもの
	Disp,			// 上下の変位。TAG が ～Z_DSP
	VectorAcc,		// 合成加速度。TAG が ～_VACC
	Intensity,		// 震度。TAG が ～_INT
	Count,			// 対象の数
};

constexpr int	HS_LAYOUT_LINES_DEFAULT	= 20;					// 最大の本数の初期値
constexpr int	HS_LAYOUT_LINES_MAX		= HS_CHART_SERIES;		// 最大の本数の上限

//---------------------------------------------------------------------------------------------------------------------
//	目的:	距離順の配置の指定
//---------------------------------------------------------------------------------------------------------------------
struct HsDistanceOption
{
	EHsLayoutTarget	eTarget		= EHsLayoutTarget::CompZ;			// 対象
	int				nMaxLines	= HS_LAYOUT_LINES_DEFAULT;			// 最大の本数 1～HS_LAYOUT_LINES_MAX
	bool			bAuto		= true;								// true:読み込んだときに自動で並べる
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	震源の位置
//---------------------------------------------------------------------------------------------------------------------
struct HsEpicenter
{
	double	dLat	= 0.0;		// 緯度 [度]
	double	dLon	= 0.0;		// 経度 [度]
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	地点(観測点)にまとめるときの、チャンネルの順位。HsSeismicLayout と共用する
//---------------------------------------------------------------------------------------------------------------------
struct HsStationRank
{
	CHsString	strStation;			// 観測点を区別する文字列(大文字)
	CHsString	strLocation;		// 位置コード。"--" は空にする
	CHsString	strTag;				// TAG
	double		dRate		= 0.0;	// 周波数 [Hz]
	int			nChannel	= 0;	// チャンネル番号
};

//	strTag(と、拡張情報の lat、lon)から、観測点と位置コードを決める
void	HsSetStationKey(HsStationRank& rank, const CHsString& strTag, const CHsExtInfo& ext);
//	観測点の順。同じ観測点の中は、周波数の高いもの、位置コードの若いもの、TAG の順
bool	HsStationRankLess(const HsStationRank& a, const HsStationRank& b);
//	文字列の末尾が一致するか。大文字と小文字は区別しない
bool	HsEndsWith(const CHsString& str, const char* pszTail);

//	震央距離の近い順に、線 1 から上から下へ並べて、残りの線の表示を切る。横軸、色、線幅は変えない。
//	観測点ごとに1本。pEpicenter が nullptr なら、チャンネルの拡張情報の dist_km を使う。
//	戻値は並べた本数。0 なら cfg を変えない
int		HsLayoutByDistance(const CHsDataMF& data, CHsLineChartCfgArray& cfg, const HsEpicenter* pEpicenter,
			EHsLayoutTarget eTarget, int nMaxLines);

//	距離を求められる情報(dist_km か、lat と lon の組)を持つチャンネルがあるか
bool	HsHasStationPosition(const CHsDataMF& data);
