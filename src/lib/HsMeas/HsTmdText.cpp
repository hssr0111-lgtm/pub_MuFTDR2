//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsTmdText.cpp
//	目的		:	TMDの固定長の文字列欄
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "lib/HsMeas/HsTmdText.h"

#include <cstring>

#include "lib/base/HsConv.h"

namespace
{
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Encode
	// [機能]	UTF-8 の文字列を、記録する文字コードにする
	// [引数]	pszUtf8	: 文字列(UTF-8)
	//			bUtf8	: true:UTF-8 のまま、false:Shift_JIS にする
	//			pbLossy	: 表せない文字があったかの出力先。nullptr なら返さない
	// [戻値]	記録する byte 列
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	CHsString Encode(const char* pszUtf8, bool bUtf8, bool* pbLossy = nullptr)
	{
		return bUtf8 ? CHsString(pszUtf8) : CHsConv::Utf8ToSjis(pszUtf8, pbLossy);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CutLength
	// [機能]	nMax byte 以下で、文字の区切りになる長さを求める
	// [引数]	str		: 記録する byte 列
	//			nMax	: 長さの上限 [byte]
	//			bUtf8	: true:UTF-8、false:Shift_JIS
	// [戻値]	長さ [byte]
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int CutLength(const CHsString& str, int nMax, bool bUtf8)
	{
		if (str.GetLength() <= nMax)
		{
			return str.GetLength();
		}
		// UTF-8 は、後続バイトの途中なら前へ戻る---------------------------------------------------
		if (bUtf8)
		{
			int	n	= nMax;
			while (n > 0 && (static_cast<unsigned char>(str.GetAt(n)) & 0xC0) == 0x80)
			{
				--n;
			}
			return n;
		}
		// Shift_JIS は、先頭から1文字ずつ数える----------------------------------------------------
		int	n	= 0;
		while (n < nMax)
		{
			const unsigned char	c		= static_cast<unsigned char>(str.GetAt(n));
			const int			nBytes	= (c >= 0x81 && c <= 0x9F) || (c >= 0xE0 && c <= 0xFC) ? 2 : 1;
			if (n + nBytes > nMax)
			{
				break;
			}
			n += nBytes;
		}
		return n;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsTmdTextLength
// [機能]	記録するときの byte 数を返す
// [引数]	pszUtf8	: 文字列(UTF-8)
//			bUtf8	: true:UTF-8 で記録する
// [戻値]	byte 数
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int HsTmdTextLength(const char* pszUtf8, bool bUtf8)
{
	return Encode(pszUtf8, bUtf8).GetLength();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsTruncateTmdText
// [機能]	欄に入る長さに、文字の途中で切らずに縮めた文字列を返す
// [引数]	pszUtf8	: 文字列(UTF-8)
//			nSize	: 欄の大きさ(終端を含む) [byte]
//			bUtf8	: true:UTF-8 で記録する
// [戻値]	縮めた文字列(UTF-8)
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString HsTruncateTmdText(const char* pszUtf8, int nSize, bool bUtf8)
{
	const CHsString	str	= pszUtf8;
	const CHsString	strBytes	= Encode(str, bUtf8);
	if (strBytes.GetLength() <= nSize - 1)
	{
		return str;
	}
	// 表せない文字を残すため、UTF-8 の文字を後ろから減らす
	int	n	= str.GetLength();
	while (n > 0)
	{
		do
		{
			--n;
		} while (n > 0 && (static_cast<unsigned char>(str.GetAt(n)) & 0xC0) == 0x80);
		if (Encode(str.Left(n), bUtf8).GetLength() <= nSize - 1)
		{
			break;
		}
	}
	return str.Left(n);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsSetTmdField
// [機能]	欄の内容を strValue にする
// [引数]	pField		: 欄の先頭
//			nSize		: 欄の大きさ [byte]
//			strValue	: 書き込む文字列(UTF-8)
//			bUtf8		: true:UTF-8 で書く
//			bSourceUtf8	: true:読み込んだ欄は UTF-8
// [戻値]	HS_FIELD_xxx の組合せ
// [備考]	読み込んだときと同じ文字列と文字コードなら、欄は変えない。書き換えるときは、旧版と同じく終端より後ろを残す
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int HsSetTmdField(char* pField, int nSize, const CHsString& strValue, bool bUtf8, bool bSourceUtf8)
{
	// 変更がなければ何もしない---------------------------------------------------------------------
	const void*	pEnd	= std::memchr(pField, '\0', static_cast<size_t>(nSize));
	const int	nOld	= pEnd ? static_cast<int>(static_cast<const char*>(pEnd) - pField) : nSize;
	const bool	bSame	= bUtf8 == bSourceUtf8;
	if (bSame && (bSourceUtf8 ? CHsString(pField, nOld) : CHsConv::SjisToUtf8(pField, nOld)) == strValue)
	{
		return HS_FIELD_OK;
	}

	// 記録する文字コードにして、欄の長さに収める---------------------------------------------------
	bool			bLossy		= false;
	const CHsString	strBytes	= Encode(strValue, bUtf8, &bLossy);
	int				nResult		= bLossy ? HS_FIELD_UNREPRESENTABLE : HS_FIELD_OK;
	const int		nLen		= CutLength(strBytes, nSize - 1, bUtf8);
	if (nLen < strBytes.GetLength())
	{
		nResult |= HS_FIELD_TOO_LONG;
	}
	// 欄への書込み---------------------------------------------------------------------------------
	// 文字コードを変えるときは、前の文字コードの残りを持ち込まない
	if (!bSame || (nResult & HS_FIELD_TOO_LONG))
	{
		std::memset(pField, 0, static_cast<size_t>(nSize));
	}
	std::memcpy(pField, strBytes.GetData(), static_cast<size_t>(nLen));
	pField[nLen] = '\0';
	return nResult;
}
