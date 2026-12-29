#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ・計算）
//	ファイル名	:	HsAutoLine.h
//	目的		:	読み取り線の自動追加(Alt+A, Alt+M, Alt+V)と、条件ファイル(.arc, .arn)の読み書き。
//					結果は旧版と同じ
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include "lib/HsMeas/HsDataMF.h"
#include "lib/HsMeas/HsReadLine.h"
#include "lib/base/HsArray.h"
#include "lib/base/HsString.h"

//---------------------------------------------------------------------------------------------------------------------
//	目的:	HsAutoLineCond::nCond の値。Alt+A, Alt+M は閾値、Alt+V は指定値の扱い
//---------------------------------------------------------------------------------------------------------------------
inline constexpr int	HS_AUTOLINE_CROSS	= 0;		// 閾値をまたぐ点 / 前後
inline constexpr int	HS_AUTOLINE_ABOVE	= 1;		// 閾値を越える点 / 先頭
inline constexpr int	HS_AUTOLINE_BELOW	= 2;		// 閾値を下回る点 / 終点

//---------------------------------------------------------------------------------------------------------------------
//	目的:	読み取り線の自動追加の条件
//---------------------------------------------------------------------------------------------------------------------
struct HsAutoLineCond
{
	CHsString	strTag;						// 条件データのTAG
	int			nItem		= -1;			// チャンネル番号。範囲外は未選択(何もしない)
	int			nCond		= HS_AUTOLINE_CROSS;	// 条件の種類(HS_AUTOLINE_～)
	double		dThreshold	= 0.0;			// 閾値(Alt+V は指定値)
	double		dBand		= 0.0;			// 誤差(Alt+V)
	uint32_t	nContinue	= 1;			// 継続条件(Alt+A, Alt+M)
	bool		bFromCursor	= false;		// 現在位置から検索(開始位置は画面が渡す)
	int			nSearchNum	= 0;			// 今回追加する本数の上限。0 は無制限
	bool		bAdd		= false;		// 読み取り線を追加(オフなら既存の線を消す)
};

using CHsAutoLineCondArray = CHsArray<HsAutoLineCond>;

//---------------------------------------------------------------------------------------------------------------------
//	目的:	読み取り線の自動追加の結果
//---------------------------------------------------------------------------------------------------------------------
enum class EHsAutoLineResult
{
	Ok,				// 成功
	Canceled,		// lines は変えない
	NoMemory,		// lines は変えない
};

//	strTag が一致するチャンネルがあれば nItem を合わせる(旧版の画面を開くときの扱い)
void				HsResolveAutoLineTag(const CHsDataMF& data, HsAutoLineCond& cond);

//	nFrom から末尾(GetSteps()-1)まで検索して lines に線を加え、昇順に並べる。bCorrect は遅れ時間有効
//	Alt+A
EHsAutoLineResult	HsAutoLineSearch(const CHsDataMF& data, const HsAutoLineCond& cond, int64_t nFrom, bool bCorrect,
						CHsReadLine& lines, IHsProgress* pProgress = nullptr);
//	Alt+M。各行を同じ nFrom から検索する。2行目以降は bAdd を true とみなす。
//	先頭行が未選択だと、既存の線は消えない
EHsAutoLineResult	HsAutoLineSearchMulti(const CHsDataMF& data, const CHsAutoLineCondArray& aCond, int64_t nFrom,
						bool bCorrect, CHsReadLine& lines, IHsProgress* pProgress = nullptr);
//	Alt+V
EHsAutoLineResult	HsAutoLineSearchValue(const CHsDataMF& data, const HsAutoLineCond& cond, int64_t nFrom, bool bCorrect,
						CHsReadLine& lines, IHsProgress* pProgress = nullptr);
//	「現在位置以降の削除」。並びの中で最初に nFrom より後となる線から後ろを消して並べる。消さなければ false
bool				HsDeleteReadLinesAfter(CHsReadLine& lines, int64_t nFrom);

//	条件ファイル。bValue が true なら .arn(Alt+V)、false なら .arc(Alt+A)。
//	読込は、ファイルにないキーは cond の値を保つ(項目は -1 に戻る)。読めなければ false で cond は変えない
bool				HsLoadAutoLineCond(const char* pszUtf8Path, const CHsDataMF& data, bool bValue, HsAutoLineCond& cond);
bool				HsSaveAutoLineCond(const char* pszUtf8Path, const CHsDataMF& data, bool bValue,
						const HsAutoLineCond& cond);
//	複数行の .arc(Alt+M)。有効な行がないファイルは false で、aCond は変えない
bool				HsLoadAutoLineCondList(const char* pszUtf8Path, const CHsDataMF& data, CHsAutoLineCondArray& aCond);
//	未選択でTAGもない行は書かない。書く行がなければ false で、ファイルは変えない
bool				HsSaveAutoLineCondList(const char* pszUtf8Path, const CHsDataMF& data,
						const CHsAutoLineCondArray& aCond);
