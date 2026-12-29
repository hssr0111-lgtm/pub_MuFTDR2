#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsValueText.h
//	目的		:	データの値の文字列化。結果は旧版の GetFormatedString と同じ
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include "lib/HsMeas/HsDataMF.h"
#include "lib/base/HsNumText.h"

//	VC6の (int) と同じ変換。非常に大きい値の扱いが HsFtolInt と少し違う
int			HsValueToInt(double d);
//	小数点指定が負なら %g、そうでなければ %.*f
CHsString	HsFormatByDigit(int nDigit, double dValue);
//	有効範囲外は pszInvalid。時刻型は日時や経過時間にする
CHsString	HsFormatValue(const CHsScaleData& channel, double dValue, const char* pszInvalid = "");
//	nCh が範囲外なら最後のチャンネル
CHsString	HsFormatData(const CHsDataMF& data, int nCh, int64_t nPos, bool bCorrect = true, const char* pszInvalid = "");
