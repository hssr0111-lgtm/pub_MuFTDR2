#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	HsTestMseed.h
//	目的		:	試験用の miniSEED 2 のレコードを作る。Steim の符号化を含む
//	作成		:	2026/12/28	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

using HsMseedBytes	= std::vector<uint8_t>;

//---------------------------------------------------------------------------------------------------------------------
//	目的:	作るレコードの内容。値のほかは、続けて使い回せるように既定値を持つ
//---------------------------------------------------------------------------------------------------------------------
struct HsMseedSpec
{
	std::string	strNet		= "XX";
	std::string	strSta		= "STA";
	std::string	strLoc		= "00";
	std::string	strCha		= "BHZ";
	int64_t		nTimeUs		= 0;			// 最初の点の時刻。1970/01/01 からのマイクロ秒
	int			nFactor		= 100;			// 周波数の係数
	int			nMultiplier	= 1;			// 周波数の乗数
	float		fRate100	= 0.0f;			// 0 でなければブロケット100を付ける
	int			nEncoding	= 11;
	bool		bBigHeader	= true;
	bool		bBigData	= true;
	int			nExp		= 9;			// レコード長は 2^nExp
	int32_t		nCorrection	= 0;			// 時刻の補正(0.0001秒)
	bool		bApplied	= false;		// 補正は適用済み
	bool		bBlk1001	= true;			// ブロケット1001を付ける
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsMseedPut16
// [機能]	16bit の値を指定のバイト順で書く
// [引数]	p		: 書く位置
//			n		: 値
//			bBig	: true:ビッグエンディアン
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
inline void HsMseedPut16(uint8_t* p, uint32_t n, bool bBig)
{
	p[0] = static_cast<uint8_t>(bBig ? n >> 8 : n);
	p[1] = static_cast<uint8_t>(bBig ? n : n >> 8);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsMseedPut32
// [機能]	32bit の値を指定のバイト順で書く
// [引数]	p		: 書く位置
//			n		: 値
//			bBig	: true:ビッグエンディアン
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
inline void HsMseedPut32(uint8_t* p, uint32_t n, bool bBig)
{
	HsMseedPut16(p, bBig ? n >> 16 : n, bBig);
	HsMseedPut16(p + 2, bBig ? n : n >> 16, bBig);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsMseedSteim
// [機能]	整数の列を Steim1 か Steim2 で符号化する
// [引数]	pValue	: 値
//			nCount	: 値の数
//			pData	: データの領域(0 で埋めてあること)
//			nFrames	: フレーム(64byte)の数
//			bSteim2	: true:Steim2
//			bBig	: true:ビッグエンディアン
//			pUsed	: nullptr でなければ、使った詰め方の数を1語の点数ごとに数える(8要素)
// [戻値]	入った点数
// [備考]	差分の数の多い詰め方から順に試す。最初の差分は、読む側が使わないので、任意の値(3)にする
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
inline int HsMseedSteim(const int32_t* pValue, int nCount, uint8_t* pData, int nFrames, bool bSteim2, bool bBig,
	int* pUsed = nullptr)
{
	// 詰め方: 1語の点数、1点の bit 数、2bit の符号、語の上位2bit(-1 はなし)
	struct Pack { int nDiffs, nBits, nCode, nSub; };
	static const Pack	STEIM1[]	= { { 4, 8, 1, -1 }, { 2, 16, 2, -1 }, { 1, 32, 3, -1 } };
	static const Pack	STEIM2[]	= { { 7, 4, 3, 2 }, { 6, 5, 3, 1 }, { 5, 6, 3, 0 }, { 4, 8, 1, -1 },
		{ 3, 10, 2, 3 }, { 2, 15, 2, 2 }, { 1, 30, 2, 1 } };
	const Pack*	pPack	= bSteim2 ? STEIM2 : STEIM1;
	const int	nPacks	= bSteim2 ? 7 : 3;
	const auto	Diff	= [pValue](int i)
	{
		return i == 0 ? int64_t{ 3 }
			: static_cast<int64_t>(static_cast<int32_t>(static_cast<uint32_t>(pValue[i]) - static_cast<uint32_t>(pValue[i - 1])));
	};
	int	n	= 0;
	for (int f = 0; f < nFrames && n < nCount; ++f)
	{
		uint8_t*	pFrame	= pData + f * 64;
		uint32_t	nCodes	= 0;
		for (int w = f == 0 ? 3 : 1; w < 16 && n < nCount; ++w)
		{
			const Pack*	pUse	= nullptr;
			for (int k = 0; k < nPacks && !pUse; ++k)
			{
				const Pack&		pack	= pPack[k];
				const int64_t	nHalf	= int64_t{ 1 } << (pack.nBits - 1);
				bool			bFit	= n + pack.nDiffs <= nCount;
				for (int i = 0; bFit && i < pack.nDiffs; ++i)
				{
					bFit = Diff(n + i) >= -nHalf && Diff(n + i) < nHalf;
				}
				pUse = bFit ? &pack : nullptr;
			}
			if (!pUse)
			{
				return n;		// Steim2 で表せない差分
			}
			uint8_t*	pWord	= pFrame + w * 4;
			if (pUse->nBits == 8)
			{
				for (int i = 0; i < 4; ++i)
				{
					pWord[i] = static_cast<uint8_t>(Diff(n + i));
				}
			}
			else if (!bSteim2 && pUse->nBits == 16)
			{
				HsMseedPut16(pWord, static_cast<uint32_t>(Diff(n)), bBig);
				HsMseedPut16(pWord + 2, static_cast<uint32_t>(Diff(n + 1)), bBig);
			}
			else
			{
				uint32_t	nWord	= pUse->nSub >= 0 ? static_cast<uint32_t>(pUse->nSub) << 30 : 0;
				for (int i = 0; i < pUse->nDiffs; ++i)
				{
					const uint32_t	nMask	= pUse->nBits == 32 ? ~0u : (1u << pUse->nBits) - 1;
					nWord |= (static_cast<uint32_t>(Diff(n + i)) & nMask) << (pUse->nBits * (pUse->nDiffs - 1 - i) % 32);
				}
				HsMseedPut32(pWord, nWord, bBig);
			}
			nCodes	|= static_cast<uint32_t>(pUse->nCode) << (30 - 2 * w);
			n		+= pUse->nDiffs;
			if (pUsed)
			{
				++pUsed[pUse->nDiffs];
			}
		}
		HsMseedPut32(pFrame, nCodes, bBig);
	}
	if (n > 0)
	{
		HsMseedPut32(pData + 4, static_cast<uint32_t>(pValue[0]), bBig);
		HsMseedPut32(pData + 8, static_cast<uint32_t>(pValue[n - 1]), bBig);
	}
	return n;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsMseedRecord
// [機能]	レコードを1つ作る
// [引数]	spec	: 内容
//			adValue	: 値
//			nFirst	: 使う最初の値の番号
//			nUsed	: 入った点数の出力先
// [戻値]	レコード
// [備考]	データは 128byte 目から(レコード長が128なら 64byte 目から)
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
inline HsMseedBytes HsMseedRecord(const HsMseedSpec& spec, const std::vector<double>& adValue, size_t nFirst, int& nUsed)
{
	const size_t	nLen	= size_t{ 1 } << spec.nExp;
	const size_t	nData	= nLen <= 128 ? 64 : 128;
	const bool		bBig	= spec.bBigHeader;
	const bool		b1001	= spec.bBlk1001 && nData == 128;
	HsMseedBytes	ab(nLen, 0);
	uint8_t*		p		= ab.data();
	std::memcpy(p, "000001D ", 8);
	const auto	Text	= [p](int nPos, int nSize, const std::string& str)
	{
		std::memset(p + nPos, ' ', static_cast<size_t>(nSize));
		std::memcpy(p + nPos, str.data(), std::min(str.size(), static_cast<size_t>(nSize)));
	};
	Text(8, 5, spec.strSta);
	Text(13, 2, spec.strLoc);
	Text(15, 3, spec.strCha);
	Text(18, 2, spec.strNet);

	// 時刻を年、通日、時分秒にする-----------------------------------------------------------------
	using namespace std::chrono;
	const sys_time<microseconds>	time{ microseconds{ spec.nTimeUs } };
	const sys_days					day		= floor<days>(time);
	const year_month_day			ymd{ day };
	const int						nDay	= (day - sys_days{ ymd.year() / January / 1 }).count() + 1;
	const int64_t					nUs		= (time - day).count();
	HsMseedPut16(p + 20, static_cast<uint32_t>(static_cast<int>(ymd.year())), bBig);
	HsMseedPut16(p + 22, static_cast<uint32_t>(nDay), bBig);
	p[24] = static_cast<uint8_t>(nUs / 3600000000LL);
	p[25] = static_cast<uint8_t>(nUs / 60000000 % 60);
	p[26] = static_cast<uint8_t>(nUs / 1000000 % 60);
	HsMseedPut16(p + 28, static_cast<uint32_t>(nUs % 1000000 / 100), bBig);
	HsMseedPut16(p + 32, static_cast<uint32_t>(spec.nFactor), bBig);
	HsMseedPut16(p + 34, static_cast<uint32_t>(spec.nMultiplier), bBig);
	p[36] = spec.bApplied ? 0x02 : 0;
	p[39] = 1;
	HsMseedPut32(p + 40, static_cast<uint32_t>(spec.nCorrection), bBig);
	HsMseedPut16(p + 44, static_cast<uint32_t>(nData), bBig);
	HsMseedPut16(p + 46, 48, bBig);

	// ブロケット 1000、1001、100-------------------------------------------------------------------
	HsMseedPut16(p + 48, 1000, bBig);
	p[52] = static_cast<uint8_t>(spec.nEncoding);
	p[53] = spec.bBigData ? 1 : 0;
	p[54] = static_cast<uint8_t>(spec.nExp);
	size_t	nLast	= 48;
	size_t	nNext	= 56;
	if (b1001)
	{
		HsMseedPut16(p + nLast + 2, static_cast<uint32_t>(nNext), bBig);
		HsMseedPut16(p + nNext, 1001, bBig);
		p[nNext + 5] = static_cast<uint8_t>(nUs % 100);
		nLast	= nNext;
		nNext	+= 8;
		++p[39];
	}
	if (spec.fRate100 != 0.0f && nData == 128)
	{
		uint32_t	nBits	= 0;
		std::memcpy(&nBits, &spec.fRate100, sizeof(nBits));
		HsMseedPut16(p + nLast + 2, static_cast<uint32_t>(nNext), bBig);
		HsMseedPut16(p + nNext, 100, bBig);
		HsMseedPut32(p + nNext + 4, nBits, bBig);
		++p[39];
	}

	// データ---------------------------------------------------------------------------------------
	const int		nRest	= static_cast<int>(std::min<size_t>(adValue.size() - nFirst, 65535));
	const int		nBytes	= static_cast<int>(nLen - nData);
	uint8_t*		pData	= p + nData;
	const bool		bData	= spec.bBigData;
	nUsed = 0;
	if (spec.nEncoding == 10 || spec.nEncoding == 11)
	{
		std::vector<int32_t>	an(static_cast<size_t>(nRest));
		for (int i = 0; i < nRest; ++i)
		{
			an[static_cast<size_t>(i)] = static_cast<int32_t>(adValue[nFirst + static_cast<size_t>(i)]);
		}
		nUsed = HsMseedSteim(an.data(), nRest, pData, nBytes / 64, spec.nEncoding == 11, bData);
	}
	else
	{
		const int	nWidth	= spec.nEncoding == 1 ? 2 : spec.nEncoding == 5 ? 8 : 4;
		nUsed = std::min(nRest, nBytes / nWidth);
		for (int i = 0; i < nUsed; ++i)
		{
			const double	d	= adValue[nFirst + static_cast<size_t>(i)];
			uint8_t*		q	= pData + static_cast<size_t>(i) * nWidth;
			if (spec.nEncoding == 1)
			{
				HsMseedPut16(q, static_cast<uint32_t>(static_cast<int32_t>(d)), bData);
			}
			else if (spec.nEncoding == 3)
			{
				HsMseedPut32(q, static_cast<uint32_t>(static_cast<int32_t>(d)), bData);
			}
			else if (spec.nEncoding == 4)
			{
				const float	f		= static_cast<float>(d);
				uint32_t	nBits	= 0;
				std::memcpy(&nBits, &f, sizeof(nBits));
				HsMseedPut32(q, nBits, bData);
			}
			else
			{
				uint64_t	nBits	= 0;
				std::memcpy(&nBits, &d, sizeof(nBits));
				HsMseedPut32(q, static_cast<uint32_t>(bData ? nBits >> 32 : nBits), bData);
				HsMseedPut32(q + 4, static_cast<uint32_t>(bData ? nBits : nBits >> 32), bData);
			}
		}
	}
	HsMseedPut16(p + 30, static_cast<uint32_t>(nUsed), bBig);
	return ab;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsMseedStream
// [機能]	値の列を、続くレコードに分けて作り、file の末尾に足す
// [引数]	file	: 足し先
//			spec	: 内容。nTimeUs は最初の点の時刻
//			adValue	: 値
// [戻値]	作ったレコードの数
// [備考]	周波数は nFactor が正で nMultiplier が1のとき、各レコードの時刻に使う
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
inline int HsMseedStream(HsMseedBytes& file, HsMseedSpec spec, const std::vector<double>& adValue)
{
	const int64_t	nStart	= spec.nTimeUs;
	int				nCount	= 0;
	for (size_t nPos = 0; nPos < adValue.size(); ++nCount)
	{
		spec.nTimeUs = nStart + static_cast<int64_t>(nPos) * 1000000 / spec.nFactor;
		int					nUsed	= 0;
		const HsMseedBytes	ab		= HsMseedRecord(spec, adValue, nPos, nUsed);
		if (nUsed <= 0)
		{
			break;
		}
		file.insert(file.end(), ab.begin(), ab.end());
		nPos += static_cast<size_t>(nUsed);
	}
	return nCount;
}
