//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsConv.cpp
//	目的		:	Shift_JIS(CP932) と UTF-8 の変換
//	作成		:	2026/12/22	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "lib/base/HsConv.h"

#include <cstring>

#include "platform/HsPlatform.h"

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsConv::SjisToUtf8
// [機能]	Shift_JIS(CP932)の文字列を UTF-8 にする
// [引数]	p		: 変換元。nullptr なら空文字列を返す
//			nLen	: 変換するバイト数。負なら '\0' の前まで
// [戻値]	UTF-8 の文字列
// [備考]	変換の本体は OS 依存の HsPlatformSjisToUtf8。不正なバイトは U+FFFD にする
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString CHsConv::SjisToUtf8(const char* p, int nLen)
{
	if (!p)
	{
		return CHsString();
	}
	return HsPlatformSjisToUtf8(p, nLen < 0 ? static_cast<int>(std::strlen(p)) : nLen);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsConv::Utf8ToSjis
// [機能]	UTF-8 の文字列を Shift_JIS(CP932)にする
// [引数]	p		: 変換元('\0' 終端)。nullptr なら空文字列を返す
//			pbLossy	: 変換できない文字があれば true を返す先。不要なら nullptr
// [戻値]	Shift_JIS のバイト列
// [備考]	変換できない文字は '?' になる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString CHsConv::Utf8ToSjis(const char* p, bool* pbLossy)
{
	if (pbLossy)
	{
		*pbLossy = false;
	}
	if (!p)
	{
		return CHsString();
	}
	return HsPlatformUtf8ToSjis(p, static_cast<int>(std::strlen(p)), pbLossy);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsConv::IsValidUtf8
// [機能]	バイト列が UTF-8 として正しいかを調べる
// [引数]	p		: 調べる文字列
//			nLen	: 調べるバイト数。負なら '\0' の前まで
// [戻値]	true:正しい、false:不正なバイトがある、または p が nullptr
// [備考]	冗長な形、サロゲート、U+10FFFF を超える値は不正とする
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsConv::IsValidUtf8(const char* p, int nLen)
{
	// 引数の確認-----------------------------------------------------------------------------------
	if (!p)
	{
		return false;
	}
	const size_t			nSize	= nLen < 0 ? std::strlen(p) : static_cast<size_t>(nLen);
	const unsigned char*	s		= reinterpret_cast<const unsigned char*>(p);
	size_t					i		= 0;
	// 1文字ずつ調べる==============================================================================
	while (i < nSize)
	{
		const unsigned char	c		= s[i];
		size_t				nTrail	= 0;
		unsigned char		nMin	= 0x80;		// 2byte目の範囲。冗長な形とサロゲートを除く
		unsigned char		nMax	= 0xBF;
		// 先頭バイトから、後続のバイト数と2バイト目の範囲を決める----------------------------------
		if (c < 0x80)
		{
			++i;
			continue;
		}
		else if (c >= 0xC2 && c <= 0xDF)
		{
			nTrail = 1;
		}
		else if (c >= 0xE0 && c <= 0xEF)
		{
			nTrail = 2;
			if (c == 0xE0)	nMin = 0xA0;
			if (c == 0xED)	nMax = 0x9F;
		}
		else if (c >= 0xF0 && c <= 0xF4)
		{
			nTrail = 3;
			if (c == 0xF0)	nMin = 0x90;
			if (c == 0xF4)	nMax = 0x8F;
		}
		else
		{
			return false;
		}
		// 後続のバイトの確認-----------------------------------------------------------------------
		if (nSize - i <= nTrail || s[i + 1] < nMin || s[i + 1] > nMax)
		{
			return false;
		}
		for (size_t k = 2; k <= nTrail; ++k)
		{
			if ((s[i + k] & 0xC0) != 0x80)
			{
				return false;
			}
		}
		i += nTrail + 1;
	}
	return true;
}
