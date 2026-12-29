//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsCrc32.cpp
//	目的		:	CRC-32(zlib と同じ多項式と値)。8 byte ずつ表を引く(slicing-by-8)
//	作成		:	2026/12/28	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "lib/base/HsCrc32.h"

#include <cstring>

namespace
{
	constexpr uint32_t	POLYNOMIAL	= 0xEDB88320u;	// ビットを逆順にした生成多項式

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	CRC の表。a[k][v] は、値 v の 1 byte の後に 0 が k byte 続くときの値
	//-----------------------------------------------------------------------------------------------------------------
	struct CrcTable
	{
		uint32_t	a[8][256];
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MakeTable
	// [機能]	CRC の表を作る
	// [引数]	なし
	// [戻値]	表
	// [備考]	コンパイル時に計算する
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	constexpr CrcTable MakeTable()
	{
		CrcTable	table	= {};
		for (uint32_t v = 0; v < 256; ++v)
		{
			uint32_t	c	= v;
			for (int i = 0; i < 8; ++i)
			{
				c = (c & 1) ? POLYNOMIAL ^ (c >> 1) : c >> 1;
			}
			table.a[0][v] = c;
		}
		for (int k = 1; k < 8; ++k)
		{
			for (uint32_t v = 0; v < 256; ++v)
			{
				const uint32_t	c	= table.a[k - 1][v];
				table.a[k][v] = (c >> 8) ^ table.a[0][c & 0xFF];
			}
		}
		return table;
	}

	constexpr CrcTable	TABLE	= MakeTable();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsCrc32
// [機能]	CRC-32 を計算する
// [引数]	p		: データ
//			nSize	: 大きさ [byte]
//			dwCrc	: 前の部分の CRC。最初は 0
// [戻値]	CRC-32
// [備考]	リトルエンディアンの CPU を前提にする
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
uint32_t HsCrc32(const void* p, int64_t nSize, uint32_t dwCrc)
{
	const uint8_t*	pByte	= static_cast<const uint8_t*>(p);
	uint32_t		c		= ~dwCrc;
	for (; nSize >= 8; nSize -= 8, pByte += 8)
	{
		uint32_t	dwLow, dwHigh;
		std::memcpy(&dwLow, pByte, 4);
		std::memcpy(&dwHigh, pByte + 4, 4);
		dwLow ^= c;
		c = TABLE.a[7][dwLow & 0xFF] ^ TABLE.a[6][(dwLow >> 8) & 0xFF] ^ TABLE.a[5][(dwLow >> 16) & 0xFF] ^ TABLE.a[4][dwLow >> 24]
			^ TABLE.a[3][dwHigh & 0xFF] ^ TABLE.a[2][(dwHigh >> 8) & 0xFF] ^ TABLE.a[1][(dwHigh >> 16) & 0xFF] ^ TABLE.a[0][dwHigh >> 24];
	}
	for (; nSize > 0; --nSize, ++pByte)
	{
		c = (c >> 8) ^ TABLE.a[0][(c ^ *pByte) & 0xFF];
	}
	return ~c;
}
