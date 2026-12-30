//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsNumText.cpp
//	目的		:	数値の文字列化(VC6のprintfと同じ結果)
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "lib/base/HsNumText.h"

#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <string>

namespace
{
	constexpr int	DIGITS			= 17;		// 10進数に直すときの有効桁数
	constexpr int	MAX_PRECISION	= 512;		// VC6の上限(512)

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	10進数に分解した値
	//			値は 0.ddd… × 10^nPoint
	//-----------------------------------------------------------------------------------------------------------------
	struct Decimal
	{
		std::string	strDigits;				// 数字の並び。非数と無限大は "1#IND" などの文字列
		int			nPoint		= 0;		// 小数点の位置
		bool		bNegative	= false;	// true:負
		bool		bZero		= false;	// true:値が 0
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Decompose
	// [機能]	double の値を、符号、数字の並び、小数点の位置に分ける
	// [引数]	dValue	: 分解する値
	// [戻値]	分解した結果
	// [備考]	非数と無限大は、VC6 の printf と同じ表記(1#IND、1#QNAN、1#SNAN、1#INF)にする
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	Decimal Decompose(double dValue)
	{
		Decimal	dec;
		dec.bNegative = std::signbit(dValue);
		// 非数-------------------------------------------------------------------------------------
		if (std::isnan(dValue))
		{
			// 既定のNaN(符号あり、仮数の最上位だけ)は IND
			unsigned long long	nBits	= 0;
			std::memcpy(&nBits, &dValue, sizeof(nBits));
			dec.strDigits	= nBits == 0xFFF8000000000000ULL ? "1#IND" : (nBits & 0x0008000000000000ULL) ? "1#QNAN" : "1#SNAN";
			dec.nPoint		= 1;
		}
		// 無限大-----------------------------------------------------------------------------------
		else if (std::isinf(dValue))
		{
			dec.strDigits	= "1#INF";
			dec.nPoint		= 1;
		}
		// 0----------------------------------------------------------------------------------------
		else if (dValue == 0.0)
		{
			dec.bZero		= true;
			dec.bNegative	= false;		// VC6は負の0に符号を付けない
		}
		// その他。指数形式の文字列にして、数字と指数を取り出す-------------------------------------
		else
		{
			char	sz[40];
			std::snprintf(sz, sizeof(sz), "%.*e", DIGITS - 1, std::fabs(dValue));
			const char*	p	= sz;
			for (; *p && *p != 'e'; ++p)
			{
				if (*p != '.')
				{
					dec.strDigits += *p;
				}
			}
			dec.nPoint = *p ? std::atoi(p + 1) + 1 : 0;
		}
		return dec;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Round
	// [機能]	数字の並びを、上から nCount 桁に丸める
	// [引数]	dec		: 分解した値
	//			nCount	: 残す桁数。負なら空文字列を返す。元より多ければ '0' で埋める
	//			nPoint	: 丸めた後の小数点の位置を返す
	// [戻値]	丸めた数字の並び
	// [備考]	繰り上がって桁が増えると、nPoint も 1 増える
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string Round(const Decimal& dec, int nCount, int& nPoint)
	{
		nPoint = dec.nPoint;
		if (nCount < 0)
		{
			return std::string();
		}
		// nCount 桁を写す--------------------------------------------------------------------------
		const int	nLen	= static_cast<int>(dec.strDigits.size());
		std::string	str(static_cast<size_t>(nCount), '0');
		for (int i = 0; i < nCount && i < nLen; ++i)
		{
			str[static_cast<size_t>(i)] = dec.strDigits[static_cast<size_t>(i)];
		}
		// 次の桁が 5 以上なら繰り上げる------------------------------------------------------------
		if (nCount < nLen && dec.strDigits[static_cast<size_t>(nCount)] >= '5')
		{
			int	i	= nCount - 1;
			for (; i >= 0 && str[static_cast<size_t>(i)] == '9'; --i)
			{
				str[static_cast<size_t>(i)] = '0';
			}
			if (i >= 0)
			{
				++str[static_cast<size_t>(i)];
			}
			else
			{
				str.insert(str.begin(), '1');
				++nPoint;
			}
		}
		return str;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	DigitAt
	// [機能]	数字の並びの i 文字目を返す
	// [引数]	str	: 数字の並び
	//			i	: 位置
	// [戻値]	その位置の文字。範囲外は '0'
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	char DigitAt(const std::string& str, int i)
	{
		return (i >= 0 && i < static_cast<int>(str.size())) ? str[static_cast<size_t>(i)] : '0';
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Fixed
	// [機能]	数字の並びから、整数部と小数 nDecimals 桁の固定小数点の文字列を作る
	// [引数]	strDigits	: 数字の並び
	//			nPoint		: 小数点の位置。0以下なら整数部は "0"
	//			nDecimals	: 小数の桁数。0以下なら小数点も付けない
	// [戻値]	符号なしの文字列
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string Fixed(const std::string& strDigits, int nPoint, int nDecimals)
	{
		std::string	str;
		// 整数部-----------------------------------------------------------------------------------
		if (nPoint <= 0)
		{
			str = "0";
		}
		for (int i = 0; i < nPoint; ++i)
		{
			str += DigitAt(strDigits, i);
		}
		// 小数部-----------------------------------------------------------------------------------
		if (nDecimals > 0)
		{
			str += '.';
			for (int i = 0; i < nDecimals; ++i)
			{
				str += DigitAt(strDigits, nPoint + i);
			}
		}
		return str;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Exponent
	// [機能]	指数部の文字列を作る。指数は符号を付けた3桁
	// [引数]	nExp	: 指数
	//			bUpper	: true:'E'、false:'e'
	// [戻値]	指数部の文字列
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string Exponent(int nExp, bool bUpper)
	{
		char	sz[16];
		std::snprintf(sz, sizeof(sz), "%c%c%03d", bUpper ? 'E' : 'e', nExp < 0 ? '-' : '+', nExp < 0 ? -nExp : nExp);
		return sz;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Signed
	// [機能]	値が負なら先頭に '-' を付ける
	// [引数]	dec	: 分解した値(符号を使う)
	//			str	: 符号なしの文字列
	// [戻値]	符号を付けた文字列
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	CHsString Signed(const Decimal& dec, const std::string& str)
	{
		const std::string	strResult	= dec.bNegative ? "-" + str : str;
		return CHsString(strResult.c_str());
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Precision
	// [機能]	指定の桁数を有効な範囲にする
	// [引数]	n	: 指定の桁数
	// [戻値]	負なら 6、512 を超えたら 512、ほかは n
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int Precision(int n)
	{
		return n < 0 ? 6 : n > MAX_PRECISION ? MAX_PRECISION : n;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsFormatF
// [機能]	固定小数点の文字列にする(printf の %.*f と同じ)
// [引数]	dValue		: 値
//			nDecimals	: 小数の桁数。負なら 6
// [戻値]	文字列
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString HsFormatF(double dValue, int nDecimals)
{
	nDecimals = Precision(nDecimals);
	const Decimal		dec		= Decompose(dValue);
	int					nPoint	= 0;
	const std::string	str		= Round(dec, dec.nPoint + nDecimals, nPoint);
	return Signed(dec, Fixed(str, nPoint, nDecimals));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsFormatExact
// [機能]	実数を、読み直して同じ値になる文字列にする
// [引数]	dValue	: 値
// [戻値]	文字列
// [備考]	有効数字15桁で足りるときは15桁、足りなければ17桁
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString HsFormatExact(double dValue)
{
	const CHsString	str	= HsFormatG(dValue, 15);
	return std::strtod(str, nullptr) == dValue ? str : HsFormatG(dValue, 17);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsFormatE
// [機能]	指数形式の文字列にする(printf の %.*e と同じ)
// [引数]	dValue		: 値
//			nDecimals	: 小数の桁数。負なら 6
//			bUpper		: true:指数の文字を 'E' にする
// [戻値]	文字列
// [備考]	指数は3桁
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString HsFormatE(double dValue, int nDecimals, bool bUpper)
{
	nDecimals = Precision(nDecimals);
	const Decimal		dec		= Decompose(dValue);
	int					nPoint	= 0;
	const std::string	str		= Round(dec, nDecimals + 1, nPoint);
	return Signed(dec, Fixed(str, 1, nDecimals) + Exponent(dec.bZero ? 0 : nPoint - 1, bUpper));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsFormatG
// [機能]	printf の %.*g と同じ文字列にする
// [引数]	dValue		: 値
//			nPrecision	: 有効桁数。負なら 6、0なら 1
// [戻値]	文字列
// [備考]	指数が -4 未満か有効桁数以上なら指数形式、ほかは固定小数点
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString HsFormatG(double dValue, int nPrecision)
{
	// 有効桁数-------------------------------------------------------------------------------------
	nPrecision = Precision(nPrecision);
	if (nPrecision == 0)
	{
		nPrecision = 1;
	}
	// 丸めて、表記の形を決める---------------------------------------------------------------------
	const Decimal		dec		= Decompose(dValue);
	int					nPoint	= 0;
	const std::string	str		= Round(dec, nPrecision, nPoint);
	const int			nExp	= dec.bZero ? 0 : nPoint - 1;
	const bool			bExp	= nExp < -4 || nExp >= nPrecision;
	std::string			strNum	= bExp ? Fixed(str, 1, nPrecision - 1) : Fixed(str, dec.bZero ? 1 : nPoint, nPrecision - 1 - nExp);
	// 小数部の末尾の0と、残った小数点を除く--------------------------------------------------------
	if (strNum.find('.') != std::string::npos)
	{
		strNum.erase(strNum.find_last_not_of('0') + 1);
		if (!strNum.empty() && strNum.back() == '.')
		{
			strNum.pop_back();
		}
	}
	// 指数部と符号を付ける-------------------------------------------------------------------------
	if (bExp)
	{
		strNum += Exponent(nExp, false);
	}
	return Signed(dec, strNum);
}
