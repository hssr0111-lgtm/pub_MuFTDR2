#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ・計算）
//	ファイル名	:	HsSeismicLayout.h
//	目的		:	地震用の横分割グラフの配置。地点の一覧、最大値、列ごとの線の設定、P波・S波の線の位置
//	作成		:	2027/01/01	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include <limits>

#include "lib/HsMeas/HsAnalResult.h"
#include "lib/HsMeas/HsDataMF.h"
#include "lib/HsMeas/HsLineChartCfg.h"
#include "lib/HsMisc/HsProgress.h"
#include "lib/base/HsArray.h"
#include "lib/base/HsString.h"
#include "lib/base/HsStringArray.h"

//---------------------------------------------------------------------------------------------------------------------
//	目的:	地点の項目(種別と成分)。INI に番号で保存するので、増やすときは後ろに足す
//---------------------------------------------------------------------------------------------------------------------
enum class EHsLayoutItem
{
	RecUD, RecNS, RecEW,	// 記録(計算で加えたものでないチャンネル)
	AccUD, AccNS, AccEW,	// 加速度
	VelUD, VelNS, VelEW,	// 速度
	DspUD, DspNS, DspEW,	// 変位
	VectorAcc,				// 合成加速度
	Intensity,				// 震度
	Count,					// 項目の数
};
inline constexpr int	HS_LAYOUT_ITEMS			= static_cast<int>(EHsLayoutItem::Count);
inline constexpr int	HS_LAYOUT_COLUMNS		= 4;	// 列の数の上限
inline constexpr int	HS_LAYOUT_ROWS_MAX		= 60;	// 1列の地点数の上限
inline constexpr int	HS_LAYOUT_ROWS_DEFAULT	= 25;
inline constexpr int	HS_LAYOUT_WEIGHT_MAX	= 9;	// 高さの比の上限(下限は 1)
inline constexpr int	HS_LAYOUT_WAVE_MIN		= 2;	// 1波の高さ [%]
inline constexpr int	HS_LAYOUT_WAVE_MAX		= 50;
inline constexpr int	HS_LAYOUT_WAVE_DEFAULT	= 8;

// 並べ方、順、縦軸。INI に番号で保存するので、増やすときは後ろに足す
enum class EHsLayoutArrange
{
	Flow,		// 地点を順に並べ、続きを次の列へ。項目が複数なら、地点の中に縦に積む
	ByItem,		// 項目ごとに列を分ける
	Block,		// 項目ごとに全地点をまとめる
};
enum class EHsLayoutOrder
{
	Distance,	// 距離の近い順
	Intensity,	// 震度の大きい順
	MaxAcc,		// 最大加速度の大きい順
};
enum class EHsLayoutScale
{
	Common,		// 全地点で同じ目盛り
	Each,		// 地点ごとに自動
};
enum class EHsLayoutTime
{
	Record,		// 記録時刻どおり
	PWave,		// P波の到着にそろえる
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	1地点。最大値は HsCalcLayoutPeaks が入れる。値がないものは NaN
//---------------------------------------------------------------------------------------------------------------------
struct HsLayoutPoint
{
	CHsString	strCode;					// 網.観測点。TAG がその形でなければ TAG
	CHsString	strSite;					// 地点名。なければ空
	bool		bDist		= false;		// true:震央距離が分かる
	double		dDistKm		= 0.0;			// 震央距離 [km]
	int			anCh[HS_LAYOUT_ITEMS]	= { -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1 };	// -1 はなし
	bool		bEvent		= false;		// true:震源と発生時刻が分かる
	double		dEventPos	= 0.0;			// 発生時刻の位置(データの先頭からの秒)
	double		dDepthKm	= 0.0;			// 震源の深さ
	double		dPPos		= std::numeric_limits<double>::quiet_NaN();	// P波の到着(データの先頭からの秒)。NaN はなし
	double		dSPos		= std::numeric_limits<double>::quiet_NaN();	// 同じくS波
	// 項目ごとの最大値。単位はチャンネルのもの
	bool		abPeak[HS_LAYOUT_ITEMS]		= {};	// true:有効な値がある
	double		adCenter[HS_LAYOUT_ITEMS]	= {};	// 目盛りの中心。記録をそのまま使う項目は平均、計算した項目は 0
	double		adPeak[HS_LAYOUT_ITEMS]		= {};	// 中心からの最大の振れ幅。震度は値の最大
	// 一覧用の値。ないものは NaN
	double		dMaxAcc		= 0.0;			// 最大加速度 [gal]
	double		dMaxVel		= 0.0;			// 最大速度 [cm/s]
	double		dMaxDisp	= 0.0;			// 最大変位 [cm]
	double		dIntensity	= 0.0;			// 震度の最大
};
typedef CHsArray<HsLayoutPoint>	CHsLayoutPointArray;

//---------------------------------------------------------------------------------------------------------------------
//	目的:	配置の設定。nPage と astrHidden は INI に保存しない
//---------------------------------------------------------------------------------------------------------------------
struct HsSeismicLayoutOption
{
	bool				abItem[HS_LAYOUT_ITEMS]		= { false, false, false, true };	// 表示する項目。初期は加速度上下
	int					anHeight[HS_LAYOUT_ITEMS]	= { 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1 };	// 高さの比
	// 線の色。指定しない項目は自動: 1つだけなら設定の元の線ごとの色、2つ以上なら項目ごとの決まった色
	bool				abColor[HS_LAYOUT_ITEMS]	= {};				// true:adwColor の色にする
	uint32_t			adwColor[HS_LAYOUT_ITEMS]	=					// 指定の色 0xRRGGBB。初期は項目ごとの決まった色(白い背景で見分けられる濃い色)
	{
		0x000000, 0x0072B2, 0xC04800,		// 記録
		0x1A237E, 0x00695C, 0x8E24AA,		// 加速度
		0x5D4037, 0x2E7D32, 0xB0003A,		// 速度
		0x455A64, 0x00838F, 0x7A6000,		// 変位
		0x6A1B9A, 0xA00000,					// 合成、震度
	};
	EHsLayoutArrange	eArrange		= EHsLayoutArrange::Flow;
	EHsLayoutOrder		eOrder			= EHsLayoutOrder::Distance;
	EHsLayoutScale		eScale			= EHsLayoutScale::Common;
	EHsLayoutTime		eTime			= EHsLayoutTime::Record;		// 震源が分からなければ Record として配置する
	int					nColumns		= 2;							// 列数 1～HS_LAYOUT_COLUMNS
	int					nRows			= HS_LAYOUT_ROWS_DEFAULT;		// 1列の地点数 1～HS_LAYOUT_ROWS_MAX
	bool				bProportional	= false;						// 距離に比例した位置
	int					nWaveHeight		= HS_LAYOUT_WAVE_DEFAULT;		// 比例のときの1波の高さ [%]
	bool				bTravel			= true;							// P波・S波の線
	int					nPage			= 0;							// 表示するページ(0から)
	CHsStringArray		astrHidden;										// 表示しない地点のコード
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	距離に比例した配置の、距離の目盛り。位置はグラフの上端からの %
//---------------------------------------------------------------------------------------------------------------------
struct HsDistanceAxis
{
	bool	bUse		= false;
	double	dTopKm		= 0.0;		// dTopPos の位置の距離
	double	dBottomKm	= 0.0;		// dBottomPos の位置の距離
	double	dTopPos		= 0.0;
	double	dBottomPos	= 0.0;
	bool	bTravel		= false;	// true:P波・S波の走時の線を引く
	double	dEventPos	= 0.0;		// 発生時刻の位置 [s]
	double	dDepthKm	= 0.0;
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	等間隔の配置の、1地点の帯の P波・S波の印。描くときは、系列の今の帯から位置を決める
//---------------------------------------------------------------------------------------------------------------------
struct HsTravelMark
{
	int		nCount		= 0;		// 帯の中の系列の数。0 なら dTop、dHeight の位置に引く
	int		anSeries[HS_LAYOUT_ITEMS]	= {};	// 系列の番号(上から)
	int		anChannel[HS_LAYOUT_ITEMS]	= {};	// その系列のチャンネル
	double	dTop		= 0.0;		// 帯の上端 [%]
	double	dHeight		= 0.0;		// 帯の高さ [%]
	double	dAbove		= 0.0;		// 最初の系列の上端より上の分 [%]
	double	dBelow		= 0.0;		// 最後の系列の下端より下の分 [%]
	double	dPPos		= 0.0;		// P波の到着(データの先頭からの秒)。NaN はなし
	double	dSPos		= 0.0;		// S波
};
typedef CHsArray<HsTravelMark>	CHsTravelMarkArray;

// 1列分の、グラフの上に描くもの
struct HsSeismicOverlay
{
	HsDistanceAxis		axis;
	CHsTravelMarkArray	aMark;
	bool				bAligned	= false;	// true:P波の到着にそろえた(線は m_nShift だけ進んだ点を描く)
	double				dRefPos		= 0.0;		// そろえた P波の到着の、画面の位置(データの先頭からの秒)
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	配置の結果のうち、線の設定を除くもの
//---------------------------------------------------------------------------------------------------------------------
struct HsSeismicLayoutInfo
{
	int			nColumns	= 0;		// 使う列数。0 は地点がない
	int			nPages		= 0;
	int			nPage		= 0;		// 実際のページ
	int			nPoints		= 0;		// 並べる地点の総数(全部のページ)
	int			nRows		= 0;		// 1列の地点数の実際の値(60本の上限で減らすことがある)
	int			nPerPage	= 0;		// 1ページの地点数
	bool		abItem[HS_LAYOUT_ITEMS]	= {};	// 実際に使った項目
	CHsIntArray	anOrder;				// 並べた順の、地点の番号(全部のページ)

	//	地点 nPoint のあるページ。並べていなければ -1
	int			PageOf(int nPoint) const;
};

// 配置の結果
struct HsSeismicLayoutResult
{
	HsSeismicLayoutInfo		info;
	CHsLineChartCfgArray	acfg[HS_LAYOUT_COLUMNS];		// 列ごとの線の設定
	HsSeismicOverlay		aOverlay[HS_LAYOUT_COLUMNS];	// 列ごとの、重ねて描くもの
};

//	チャンネルを地点にまとめる。並びは観測点の順。false はメモリ不足
bool			HsFindLayoutPoints(const CHsDataMF& data, CHsLayoutPointArray& aPoint);
//	項目ごとの最大値を入れる。結果はスレッド数(0 は自動)によらない。Ok 以外では aPoint を変えない
EHsAnalResult	HsCalcLayoutPeaks(const CHsDataMF& data, CHsLayoutPointArray& aPoint, IHsProgress* pProgress,
					int nThreads = 0);
//	どれかの地点にある項目、震源の分かる地点があるか
void			HsGetLayoutItems(const CHsLayoutPointArray& aPoint, bool (&abHas)[HS_LAYOUT_ITEMS]);
bool			HsHasLayoutEvent(const CHsLayoutPointArray& aPoint);
//	aPoint(最大値つき)を並べる。cfgBase は、線の色と太さ、X軸、全体の設定の元。false はメモリ不足
bool			HsBuildSeismicLayout(const CHsDataMF& data, const CHsLayoutPointArray& aPoint,
					const HsSeismicLayoutOption& option, const CHsLineChartCfgArray& cfgBase, HsSeismicLayoutResult& result);
