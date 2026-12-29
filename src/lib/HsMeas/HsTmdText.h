#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsTmdText.h
//	目的		:	TMDの固定長の文字列欄
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "lib/base/HsString.h"

//---------------------------------------------------------------------------------------------------------------------
//	目的:	欄に入れられない理由。組み合わせる
//---------------------------------------------------------------------------------------------------------------------
inline constexpr int	HS_FIELD_OK				= 0;
inline constexpr int	HS_FIELD_UNREPRESENTABLE	= 1;	// Shift_JIS で表せない文字がある('?' になる)
inline constexpr int	HS_FIELD_TOO_LONG		= 2;		// 欄に入らない(後ろを捨てる)

//	記録するときの byte 数
int			HsTmdTextLength(const char* pszUtf8, bool bUtf8);
//	欄(終端を含めて nSize byte)に入る長さに、文字の途中で切らずに縮めた文字列(UTF-8)
CHsString	HsTruncateTmdText(const char* pszUtf8, int nSize, bool bUtf8);
//	欄の内容を strValue にする。読み込んだときと同じ文字列と文字コードなら、欄は変えない。
//	書き換えるときは、旧版と同じく終端より後ろを残す。戻値は HS_FIELD_xxx
int			HsSetTmdField(char* pField, int nSize, const CHsString& strValue, bool bUtf8, bool bSourceUtf8);
