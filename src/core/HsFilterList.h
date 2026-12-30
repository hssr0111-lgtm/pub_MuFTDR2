#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ・計算）
//	ファイル名	:	HsFilterList.h
//	目的		:	フィルターの条件の並び。設定ファイル(.flc)に読み書きし、上から順に実行する
//	作成		:	2026/12/29	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "core/HsFilterSetting.h"
#include "lib/HsMisc/HsProgress.h"
#include "lib/base/HsArray.h"
#include "lib/base/HsString.h"

//---------------------------------------------------------------------------------------------------------------------
//	目的:	フィルターの条件1つ。別のデータにも使えるように、チャンネルはタグで指定する
//---------------------------------------------------------------------------------------------------------------------
struct HsFilterCond
{
	EHsFilterType	eType		= EHsFilterType::MovingAvg;	// フィルターの種類
	CHsString		strSource;								// 対象のタグ
	CHsString		strTag;									// 結果のタグ。同じタグのチャンネルがあれば上書きする
	int				nAvgCount	= 5;						// 移動平均と中央値の点数
	double			dValue1		= 1.0;						// 周波数 [Hz]、乗数、除数のいずれか
	double			dValue2		= 1.0;						// バンドパスのもう一方の周波数 [Hz]
};

using CHsFilterCondArray	= CHsArray<HsFilterCond>;

constexpr int	HS_FILTER_CONDS_MAX	= 1000;		// 条件の数の上限。追加、保存、読込に共通

//	フィルターの種類の、画面に出す名前
const char*		HsFilterTypeName(EHsFilterType eType);
//	条件を1行の文字列にする
CHsString		HsFilterCondText(const HsFilterCond& cond);
//	結果のタグに使える長さか
bool			HsIsFilterTagLength(const char* pszTag);

//	設定ファイル(UTF-8 の INI 形式)の読み書き。読めない、使えない条件がある、または条件が多すぎれば false で、aCond は変えない。
//	pstrReason には、多すぎるときの理由を返す(ほかは空)
bool			HsLoadFilterList(const char* pszUtf8Path, CHsFilterCondArray& aCond, CHsString* pstrReason = nullptr);
bool			HsSaveFilterList(const char* pszUtf8Path, const CHsFilterCondArray& aCond);

//	上から順に、データの全体にかける。かけられない条件は飛ばして続け、理由を strError に1行ずつ入れる。
//	nDone はかけた数。中止とメモリー不足ではそこで止め、それまでの結果は残る
EHsAnalResult	HsRunFilterList(CHsDataMF& data, const CHsFilterCondArray& aCond, IHsProgress* pProgress, int& nDone,
					CHsString& strError);
