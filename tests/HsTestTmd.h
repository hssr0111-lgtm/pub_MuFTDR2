#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	HsTestTmd.h
//	目的		:	試験用の小さなTMDを作って読み込む
//	作成		:	2026/12/22	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <limits>
#include <string>
#include <vector>

#include "lib/HsMeas/HsDataMF.h"
#include "lib/base/HsFile.h"

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsTestInfo
// [機能]	試験用の U16 のチャンネル情報を作る。記録値がそのまま工学値になる
// [引数]	pszTag	: タグ名。データ名にも使う
//			fZero	: ゼロの値
//			fFull	: フルの値
// [戻値]	チャンネル情報
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
inline HSS_TMD_DATAINFO HsTestInfo(const char* pszTag, float fZero = 0.0f, float fFull = 1.0f)
{
	HSS_TMD_DATAINFO	info	= {};
	std::strncpy(info.szTagName, pszTag, sizeof(info.szTagName) - 1);
	std::strncpy(info.szDataName, pszTag, sizeof(info.szDataName) - 1);
	info.cDataType	= static_cast<int8_t>(HS_TMD_TYPE_U16);
	info.fSlope		= 1.0f;
	// 目盛の幅を同じにすると、傾き1、切片 fOffset - fMin + fZero になる
	info.fMin		= 0.0f;			// 目盛の幅を同じにすると、傾き1、切片 fOffset - fMin + fZero になる
	info.fMax		= fFull - fZero;
	info.fZero		= fZero;
	info.fFull		= fFull;
	info.fOffset	= -fZero;
	info.cDigit		= -1;
	return info;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsTestLoadU16
// [機能]	U16 のデータの小さなTMDを書き出して読み込む。サンプリングは指定がなければ10Hz
// [引数]	mf		: 読み込み先
//			dir		: ファイル t.tmd を作るフォルダー
//			info	: チャンネル情報
//			data	: 記録値。ステップごとにチャンネル順
//			fRate	: サンプリングの値(nRateType の単位あたり)
//			nRateType	: サンプリングの単位 HS_TMD_TIME_xxx
// [戻値]	true:成功、false:書き出しか読み込みの失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
inline bool HsTestLoadU16(CHsDataMF& mf, const std::filesystem::path& dir, const std::vector<HSS_TMD_DATAINFO>& info,
	const std::vector<uint16_t>& data, float fRate = 10.0f, int nRateType = HS_TMD_TIME_SEC)
{
	// ヘッダーを組み立てる-------------------------------------------------------------------------
	HSS_TMD_HEADER	header	= {};
	std::memcpy(header.szMagic, HS_TMD_MAGIC_MK1, HS_TMD_MAGIC_LEN);
	header.fSmpRate		= fRate;
	header.cSmpRateType	= static_cast<int8_t>(nRateType);
	header.dwStepSize	= static_cast<uint32_t>(info.size() * sizeof(uint16_t));
	header.dwStepNum	= static_cast<uint32_t>(data.size() / info.size());
	header.dwChNum		= static_cast<uint32_t>(info.size());

	// 書き出して読み込む---------------------------------------------------------------------------
	const std::u8string	str		= (dir / "t.tmd").u8string();
	const std::string	strPath(str.begin(), str.end());
	CHsFile				file;
	if (!file.OpenWrite(strPath.c_str()))
	{
		return false;
	}
	file.Write(&header, sizeof(header));
	file.Write(info.data(), static_cast<int64_t>(info.size() * sizeof(HSS_TMD_DATAINFO)));
	file.Write(data.data(), static_cast<int64_t>(data.size() * sizeof(uint16_t)));
	return file.Close() && mf.Load(strPath.c_str()) == EHsLoadResult::Ok;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsTestCopyValue
// [機能]	1点の記録値を写す。接点は 1bit だけを書く
// [引数]	dst		: 写し先
//			nCh		: チャンネル番号
//			nDst	: 写し先の行
//			src		: 写し元
//			nSrc	: 写し元の行
// [戻値]	なし
// [備考]	旧版との照合に使うデータの写しに使う。
//			補正して読むとき、旧版は行 p+遅れ を GetSteps()-1 以下に丸める。今は、遅れが正のチャンネルは
//			行 GetSteps()-1+遅れ まで読むので、その分の行を行 GetSteps()-1 の値にすると、読める値が旧版と同じになる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
inline void HsTestCopyValue(CHsDataMF& dst, int nCh, int64_t nDst, const CHsDataMF& src, int64_t nSrc)
{
	const CHsScaleData&	from	= src.GetChannel(nCh);
	const CHsScaleData&	to		= dst.GetChannel(nCh);
	const uint8_t*		pSrc	= src.GetRawData() + nSrc * src.GetStepSize();
	uint8_t*			pDst	= dst.GetStepData(nDst);
	if (from.IsBitData())
	{
		to.SetBit(pDst, from.GetBit(pSrc));
	}
	else
	{
		std::memcpy(pDst + to.GetOffsetInStep(), pSrc + from.GetOffsetInStep(), static_cast<size_t>(from.GetDataSize()));
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsTestForEachTail
// [機能]	遅れが正のチャンネルについて、行 [GetSteps(), GetSteps()+遅れ) の各行に処理をする
// [引数]	org		: チャンネルと遅れを調べるデータ
//			func	: 処理。(チャンネル番号、行、最後の行 GetSteps()-1) で呼ぶ
// [戻値]	なし
// [備考]	行は GetAbsSteps() を超えない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
template <class FUNC>
inline void HsTestForEachTail(const CHsDataMF& org, FUNC func)
{
	const int64_t	nSteps	= org.GetSteps();
	for (int ch = 0; nSteps > 0 && ch < org.GetChannels(); ++ch)
	{
		const int64_t	nEnd	= std::min(nSteps + org.GetDelaySteps(ch), org.GetAbsSteps());
		for (int64_t r = nSteps; r < nEnd; ++r)
		{
			func(ch, r, nSteps - 1);
		}
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsTestClampTail
// [機能]	遅れで読む末尾の行を、最後の行の値にした写しを作る
// [引数]	src	: 元のデータ
// [戻値]	写したデータ
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
inline CHsDataMF HsTestClampTail(const CHsDataMF& src)
{
	CHsDataMF	dst	= src;
	HsTestForEachTail(src, [&](int ch, int64_t r, int64_t nLast) { HsTestCopyValue(dst, ch, r, src, nLast); });
	return dst;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsTestRestoreTail
// [機能]	写しで計算した後に、末尾の行を元に戻す
// [引数]	data	: 戻すデータ
//			org		: 元のデータ
// [戻値]	なし
// [備考]	org にあるチャンネルだけを戻すので、追加した計算結果は残る
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
inline void HsTestRestoreTail(CHsDataMF& data, const CHsDataMF& org)
{
	HsTestForEachTail(org, [&](int ch, int64_t r, int64_t) { HsTestCopyValue(data, ch, r, org, r); });
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsTestMixed
// [機能]	全部の型のチャンネルを持つ試験データを作る。TAG は C0 から順の番号
// [引数]	mf		: 作る先
//			dir		: 作業用のフォルダー
//			nSteps	: ステップ数(1 以上)
//			bDelay	: true:遅れ(+0.5秒、-0.3秒、+0.2秒)のあるチャンネルを混ぜる
// [戻値]	true:成功、false:失敗
// [備考]	0:U16 1:S16 2:U32 3:S32 4:U8 5:S8 6:R32 7:R64 8:TIME 9:TIME2 10～:B8 8本、B16 16本、B32 32本。
//			0, 4, 6, 7 は有効範囲がある。6(R32)は先頭の1割と中ほどの半分が非数。7(R64)は非数、無限大、負の 0 を含む
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
inline bool HsTestMixed(CHsDataMF& mf, const std::filesystem::path& dir, int64_t nSteps, bool bDelay)
{
	// 行数を決める元のデータ-----------------------------------------------------------------------
	CHsDataMF	base;
	if (!HsTestLoadU16(base, dir, { HsTestInfo("A") }, std::vector<uint16_t>(static_cast<size_t>(nSteps), 0)))
	{
		return false;
	}
	// チャンネル-----------------------------------------------------------------------------------
	CHsScaleDataArray	aCh;
	const auto			Add	= [&aCh, bDelay](int nType)
	{
		const int			n		= static_cast<int>(aCh.GetSize());
		HSS_TMD_DATAINFO	info	= HsTestInfo(("C" + std::to_string(n)).c_str());
		info.cDataType	= static_cast<int8_t>(nType);
		if (n == 0 || n == 4 || n == 6 || n == 7)
		{
			info.fMinLimit	= n == 4 ? 20.0f : -900.0f;
			info.fMaxLimit	= n == 4 ? 200.0f : 30000.0f;
		}
		if (bDelay)
		{
			info.fDelay	= n % 5 == 1 ? 0.5f : (n % 5 == 2 ? -0.3f : (n % 5 == 4 ? 0.2f : 0.0f));
		}
		aCh.Add(CHsScaleData(info, false));
	};
	for (const int nType : { HS_TMD_TYPE_U16, HS_TMD_TYPE_S16, HS_TMD_TYPE_U32, HS_TMD_TYPE_S32, HS_TMD_TYPE_U8,
		HS_TMD_TYPE_S8, HS_TMD_TYPE_R32, HS_TMD_TYPE_R64, HS_TMD_TYPE_TIME, HS_TMD_TYPE_TIME2 })
	{
		Add(nType);
	}
	for (const int nType : { HS_TMD_TYPE_B8, HS_TMD_TYPE_B16, HS_TMD_TYPE_B32 })
	{
		const int	nBits	= nType == HS_TMD_TYPE_B8 ? 8 : (nType == HS_TMD_TYPE_B16 ? 16 : 32);
		for (int i = 0; i < nBits; ++i)
		{
			Add(nType);
		}
	}
	if (mf.AssignBlank(base, aCh) != EHsLoadResult::Ok)
	{
		return false;
	}
	// 値-------------------------------------------------------------------------------------------
	uint32_t	dwSeed	= 12345;
	for (int64_t y = 0; y < nSteps; ++y)
	{
		for (int x = 0; x < mf.GetChannels(); ++x)
		{
			dwSeed = dwSeed * 1664525u + 1013904223u;
			const uint32_t	r	= dwSeed >> 8;
			double			d	= static_cast<double>(r % 2000) - 1000.0;
			if (x >= 10)
			{
				d = r & 1;
			}
			else if (x == 6 || x == 7)
			{
				d += static_cast<double>(r % 997) / 997.0;
			}
			if (x == 6 && (y < nSteps / 10 || (y > nSteps / 4 && y < nSteps * 3 / 4)))
			{
				d = std::numeric_limits<double>::quiet_NaN();
			}
			if (x == 7 && r % 17 < 4)
			{
				const double	aSpecial[4]	= { std::numeric_limits<double>::quiet_NaN(),
					std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity(), -0.0 };
				d = aSpecial[r % 17];
			}
			mf.SetData(x, y, d, false);
		}
	}
	return true;
}
