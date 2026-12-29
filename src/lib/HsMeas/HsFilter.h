#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsFilter.h
//	目的		:	フィルター。結果は新しいチャンネルになる(同じTAGがあれば上書き)。
//					計算は旧版と同じ。ただし周波数の区切りと、移動平均・中央値の先頭と末尾は直してある
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include "lib/HsMeas/HsAnalResult.h"
#include "lib/HsMeas/HsDataMF.h"
#include "lib/HsMisc/HsProgress.h"
#include "lib/base/HsArray.h"
#include "lib/base/HsString.h"

//---------------------------------------------------------------------------------------------------------------------
//	目的:	フィルターの種類
//---------------------------------------------------------------------------------------------------------------------
enum class EHsFilterType		// 値は旧版の画面の順番
{
	MovingAvg,		// 移動平均
	Median,			// 中央値
	LowPass,		// ローパス
	HighPass,		// ハイパス
	BandPass,		// バンドパス
	Differential,	// 微分
	Integral,		// 積分
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	フィルターの指定
//---------------------------------------------------------------------------------------------------------------------
struct HsFilterParam
{
	EHsFilterType	eType		= EHsFilterType::MovingAvg;	// フィルターの種類
	int				nChannel	= 0;						// 対象のチャンネル番号
	int64_t			nStart		= 0;		// データ番号。nEnd が nStart 以下なら最後まで
	int64_t			nEnd		= 0;		// 終了のデータ番号(この番号は含まない)
	int				nAvgCount	= 3;		// 移動平均と中央値の点数
	//	ローパス、ハイパス: 遮断周波数(Hz)。バンドパス: dValue1 と dValue2 の間(順は問わない)。微分: 乗数。積分: 除数
	double			dValue1		= 1.0;	// 周波数 [Hz]、乗数、除数のいずれか
	double			dValue2		= 1.0;	// バンドパスのもう一方の周波数 [Hz]
};

//	旧版の画面が出す結果のTAG(元のTAG + "_FLT")
CHsString		HsDefaultFilterTag(const CHsScaleData& source);
//	結果のチャンネルに付ける計測装置名
const char*		HsFilterDeviceName(EHsFilterType eType);

//	Ok 以外では data を変えない。結果のチャンネルの名称と単位などは元のチャンネルと同じ。
//	TAGは Shift_JIS で31byteまで。pValues には書き戻し前の値を返す。nThreads は 0 なら自動
EHsAnalResult	HsApplyFilter(CHsDataMF& data, const HsFilterParam& param, const char* pszNewTag, IHsProgress* pProgress = nullptr,
					CHsFloatArray* pValues = nullptr, int nThreads = 0);
