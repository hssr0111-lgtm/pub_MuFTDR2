#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ・計算）
//	ファイル名	:	HsFilterSetting.h
//	目的		:	フィルターの画面の設定と、値の初期値
//	作成		:	2026/12/29	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "lib/HsMeas/HsDataMF.h"
#include "lib/HsMeas/HsFilter.h"

inline constexpr int	HS_FILTER_TYPES	= 7;	// フィルターの種類の数

//---------------------------------------------------------------------------------------------------------------------
//	目的:	フィルターの画面の前回の値
//			周波数、乗数、除数は種類ごとに持つ(旧版は1つを共有していた)
//---------------------------------------------------------------------------------------------------------------------
struct HsFilterSetting
{
	EHsFilterType	eType		= EHsFilterType::MovingAvg;	// フィルターの種類
	int				nChannel	= 0;						// 対象のチャンネル番号
	int				nAvgCount	= 5;						// 移動平均の点数
	double			aadValue[HS_FILTER_TYPES][2]	= {};	// 周波数、乗数、除数。0 は初期値を使う
	bool			bAllRange	= true;						// true:全範囲に適用する

	//	今の種類の値。決めていなければ、対象のチャンネルの初期値
	double			GetValue(const CHsDataMF& data, int nIndex) const;
};

//	チャンネルのサンプリング周波数 [Hz]。周波数の違うチャンネルのあるデータでは、そのチャンネルのもの
double	HsChannelRateHz(const CHsDataMF& data, int nCh);
//	フィルターの値の初期値。周波数は dRateHz から決めたきりのよい値、乗数と除数は 1
double	HsDefaultFilterValue(EHsFilterType eType, int nIndex, double dRateHz);
