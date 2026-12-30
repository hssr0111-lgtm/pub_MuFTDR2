#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ・計算）
//	ファイル名	:	HsBatch.h
//	目的		:	一括処理(変換、抽出、部分抽出)と、抽出設定(.dpc)
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include "lib/HsMeas/HsDataMF.h"
#include "lib/base/HsStringArray.h"

//	出力ファイル名
CHsString	HsConvertOutputName(const char* pszInput);							// 入力のフルネーム+".tmd"
CHsString	HsPickupOutputName(const char* pszDir, const char* pszInput);		// 保存先\名前.pu.tmd
CHsString	HsCutOutputName(const char* pszDir, const char* pszInput);			// 保存先\名前.cut.tmd

//	部分抽出の範囲を HsTmdSaveOption の nStart, nEnd にする。nTo が 0 かデータ数の超過はデータ数。
//	開始が終了以上なら false
bool		HsCutRange(const CHsDataMF& data, int64_t nFrom, int64_t nTo, int64_t& nStart, int64_t& nEnd);

//	.dpc。文字列は Shift_JIS。読めないか Type が違えば false で、aCh は変えない。
//	長い文字列は欄の大きさで切り、型が不正な行は飛ばす
bool		HsLoadDpc(const char* pszUtf8Path, CHsScaleDataArray& aCh);
//	失敗したら元のファイルは変わらない。pbLossy は Shift_JIS で表せない文字があったか('?' になる)
bool		HsSaveDpc(const char* pszUtf8Path, const CHsScaleDataArray& aCh, bool* pbLossy = nullptr);

//---------------------------------------------------------------------------------------------------------------------
//	目的:	データ抽出の結果
//---------------------------------------------------------------------------------------------------------------------
enum class EHsPickupResult
{
	Ok,					// 成功
	NoData,				// 抽出元に使えるデータがない
	BadConfig,			// チャンネルがない、接点の本数の不足
	NoMemory,			// メモリーの確保に失敗
	Canceled,			// 利用者による中止
};

//	設定のチャンネルを持つ dst を作り、TAGの同じチャンネルの値を src から写す。
//	src にない TAG の列は記録値が 0 のままで、TAG を aMissing に返す
EHsPickupResult	HsPickupData(const CHsDataMF& src, const CHsScaleDataArray& aCh, CHsDataMF& dst,
					CHsStringArray& aMissing, IHsProgress* pProgress = nullptr);
//	src が周波数ごとの表を持つとき、抽出で引き伸ばす必要があるか。1つの接点の組に、周波数の違うチャンネルを
//	入れる設定や、見つかる TAG がない設定では true
bool			HsPickupWillExpand(const CHsDataMF& src, const CHsScaleDataArray& aCh);
