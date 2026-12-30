#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsNumText.h
//	目的		:	数値の文字列化。結果は旧版(VC6のprintf)と同じ
//					指数は3桁、有効数字は17桁まで、丸めは17桁の文字列の四捨五入
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "lib/base/HsString.h"

//	桁数が負なら 6
CHsString	HsFormatG(double dValue, int nPrecision = 6);						// %.*g
CHsString	HsFormatF(double dValue, int nDecimals = 6);						// %.*f
CHsString	HsFormatExact(double dValue);										// 読み直して同じ値になる、15桁か17桁の %g
CHsString	HsFormatE(double dValue, int nDecimals = 6, bool bUpper = false);	// %.*e
