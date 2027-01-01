//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ取込み）
//	ファイル名	:	HsReadMSEED.cpp
//	目的		:	地震波形 miniSEED 2 の取込み。
//					レコード(48byteの固定ヘッダー、ブロケット、データ)の並び。network.station.location.channel ごとに
//					1チャンネルにする。時間軸は一番高い周波数で共通にし、低い周波数のチャンネルは、周波数と開始の位相の
//					グループごとの表に持つ(グループのイメージ)。周波数が1つなら、1つの表にする。
//					長い欠測で大きさが減るときは、欠測の塊(4096行)の並びが同じチャンネルを表にまとめ、塊を省く。
//					表があれば物理量に換算して拡張情報を付け(HsMseedMeta)、指定があれば加速度などを計算して
//					チャンネルを加える(HsMseedCalc)
//	作成		:	2026/12/28	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <algorithm>
#include <atomic>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "import/HsImportCfg.h"
#include "import/HsImportCommon.h"
#include "import/HsImportOld.h"
#include "import/HsMseedCalc.h"
#include "import/HsMseedClip.h"
#include "import/HsMseedInternal.h"
#include "import/HsMseedMeta.h"
#include "core/HsSeismicCalc.h"
#include "lib/HsMeas/HsDataGroup.h"
#include "lib/HsMeas/HsDateTime.h"
#include "lib/base/HsConv.h"
#include "lib/base/HsFile.h"
#include "lib/base/HsParallel.h"

using namespace HsMseed;

namespace
{
	constexpr int64_t	HEADER_LEN			= 48;					// 固定ヘッダーの大きさ [byte]
	constexpr int64_t	RESYNC_STEP			= 128;					// レコードでない所を読み飛ばす幅 [byte](最小のレコード長)
	constexpr int		RECORD_EXP_MIN		= 7;					// レコード長の指数の下限(128byte)
	constexpr int		RECORD_EXP_MAX		= 20;					// レコード長の指数の上限(1MiB)
	// ブロケットの位置は16bitなので、最初のレコードの判定に要るのはここまで
	constexpr int64_t	PROBE_SIZE			= 65536 + 16;
	constexpr double	RATE_MIN			= 1.0e-6;				// 扱う周波数の下限 [Hz]
	constexpr double	RATE_MAX			= 1.0e9;				// 扱う周波数の上限 [Hz]
	constexpr int64_t	STEPS_MAX			= INT32_MAX;			// ステップ数の上限
	constexpr int64_t	FILL_BLOCK			= 4096;					// 欠測の値で埋める処理の単位 [ステップ]
	constexpr int64_t	SAMPLES_PER_THREAD	= 1 << 18;				// スレッドを増やす目安の点数
	constexpr int64_t	DAY_SEC				= 86400;				// 1日の秒数
	constexpr int64_t	EPOCH_SEC			= 11644473600;			// 1601/01/01 から 1970/01/01 までの秒
	constexpr int		GROUP_MAX			= 256;					// グループの数の上限。超えたら周波数ごとに1つにする
	constexpr double	PHASE_NEAR			= 0.25;					// 同じグループにする位相の差の上限 [共通のステップ]
	constexpr double	PHASE_SAME			= 1.0e-6;				// 同じ位相とみなす計算誤差の余裕 [共通のステップ]
	constexpr int64_t	SPARSE_GROUP_MAX	= 4096;					// 欠測の塊を省くときのグループの数の上限
	constexpr int64_t	SPARSE_GAIN_MIN		= 1 << 20;				// 欠測の塊を省くのは、これ以上減るとき [byte]
	constexpr int64_t	SPARSE_GAIN_RATIO	= 10;					// 欠測の塊を省くのは、この分の1以上減るとき

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	レコードのヘッダーから読んだ内容
	//-----------------------------------------------------------------------------------------------------------------
	struct RecordHeader
	{
		bool		bBigHeader	= true;			// ヘッダーがビッグエンディアン
		bool		bBigData	= true;			// データがビッグエンディアン
		int			nEncoding	= 0;			// 符号化
		int64_t		nLen		= 0;			// レコード長 [byte]
		int64_t		nTimeUs		= 0;			// 最初の点の時刻。1601/01/01 からのマイクロ秒(時刻の補正を加えたもの)
		double		dRate		= 0.0;			// サンプリング周波数 [Hz]。0 は時系列でない
		int			nSamples	= 0;			// 点数
		int64_t		nDataOffset	= 0;			// レコードの先頭からのデータの位置
		uint8_t		abId[ID_LEN]	= {};		// station, location, channel, network(NUL は空白にする)
	};

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	cfg のチャンネルの定義
	//-----------------------------------------------------------------------------------------------------------------
	struct ChannelDef
	{
		CHsString	strPattern;					// NSLC のワイルドカード
		CHsString	strUnit;					// 単位(Shift_JIS)
		float		fSlope		= 1.0f;			// 傾き
		float		fOffset		= 0.0f;			// 切片
		int			nDigit		= -1;			// 小数点以下の桁数。-1 は指定なし
	};

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	cfg の内容
	//-----------------------------------------------------------------------------------------------------------------
	struct Settings
	{
		CHsStringArray			astrInclude;			// 読むチャンネル。空ならすべて
		CHsStringArray			astrExclude;			// 除くチャンネル
		double					dFreq		= 0.0;		// 0 は一番高い周波数。正ならその周波数のチャンネルだけ
		int64_t					nMaxSizeMB	= 4096;		// 展開後の大きさの上限 [MiB]
		CHsArray<ChannelDef>	aDef;					// チャンネルの定義。先に一致したものを使う
		MetaSettings			meta;					// 表、基線の補正、震源、計算
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Get16
	// [機能]	16bit の整数を読む
	// [引数]	p		: 読み出す位置
	//			bBig	: true:ビッグエンディアン
	// [戻値]	読んだ値
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	uint16_t Get16(const uint8_t* p, bool bBig)
	{
		return static_cast<uint16_t>(bBig ? (p[0] << 8) | p[1] : (p[1] << 8) | p[0]);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Get32
	// [機能]	32bit の整数を読む
	// [引数]	p		: 読み出す位置
	//			bBig	: true:ビッグエンディアン
	// [戻値]	読んだ値
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	uint32_t Get32(const uint8_t* p, bool bBig)
	{
		const uint32_t	a	= Get16(p, bBig);
		const uint32_t	b	= Get16(p + 2, bBig);
		return bBig ? (a << 16) | b : (b << 16) | a;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ToFloat
	// [機能]	float の bit 列を値にする
	// [引数]	n	: bit 列
	// [戻値]	値
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	float ToFloat(uint32_t n)
	{
		float	f;
		std::memcpy(&f, &n, sizeof(f));
		return f;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	IsLeap
	// [機能]	うるう年かを調べる
	// [引数]	nYear	: 年
	// [戻値]	true:うるう年
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool IsLeap(int nYear)
	{
		return nYear % 4 == 0 && (nYear % 100 != 0 || nYear % 400 == 0);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	DaysToYear
	// [機能]	1601/01/01 から指定の年の 1月1日 までの日数を求める
	// [引数]	nYear	: 年(1601以上)
	// [戻値]	日数
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int64_t DaysToYear(int nYear)
	{
		const int64_t	n	= nYear - 1601;
		return n * 365 + n / 4 - n / 100 + n / 400;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	IsDateValid
	// [機能]	年と通日が、レコードの日付として妥当かを調べる
	// [引数]	p		: 固定ヘッダーの先頭
	//			bBig	: true:ビッグエンディアンとして調べる
	// [戻値]	true:年が 1900～2100 で、通日がその年の範囲内
	// [備考]	バイト順の判定に使う
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool IsDateValid(const uint8_t* p, bool bBig)
	{
		const int	nYear	= Get16(p + 20, bBig);
		const int	nDay	= Get16(p + 22, bBig);
		return nYear >= 1900 && nYear <= 2100 && nDay >= 1 && nDay <= (IsLeap(nYear) ? 366 : 365);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	IsSequence
	// [機能]	連番の6文字が数字か空白かを調べる
	// [引数]	p	: レコードの先頭(6byte以上)
	// [戻値]	true:連番として妥当
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool IsSequence(const uint8_t* p)
	{
		return std::all_of(p, p + 6, [](uint8_t c) { return (c >= '0' && c <= '9') || c == ' '; });
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	RateOf
	// [機能]	固定ヘッダーの周波数の係数から周波数を求める
	// [引数]	nFactor		: サンプリング周波数の係数
	//			nMultiplier	: 乗数
	// [戻値]	周波数 [Hz]。どちらかが 0 なら 0
	// [備考]	正の値は掛け、負の値は割る。両方負は 1/(factor×multiplier)
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double RateOf(int nFactor, int nMultiplier)
	{
		const double	f	= nFactor;
		const double	m	= nMultiplier;
		if (nFactor > 0 && nMultiplier > 0)
		{
			return f * m;
		}
		if (nFactor > 0 && nMultiplier < 0)
		{
			return -f / m;
		}
		if (nFactor < 0 && nMultiplier > 0)
		{
			return -m / f;
		}
		return nFactor < 0 && nMultiplier < 0 ? 1.0 / (f * m) : 0.0;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ParseHeader
	// [機能]	データレコードの固定ヘッダーとブロケットを調べる
	// [引数]	p		: レコードの先頭
	//			nAvail	: p から読める byte 数
	//			h		: 読んだ内容の出力先
	// [戻値]	true:データレコードのヘッダーとして妥当、false:それ以外
	// [備考]	ブロケット1000が必須。レコードの全体が nAvail に収まるかは調べない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool ParseHeader(const uint8_t* p, int64_t nAvail, RecordHeader& h)
	{
		// 固定ヘッダーの確認=======================================================================
		if (nAvail < HEADER_LEN || !IsSequence(p) || (p[6] != 'D' && p[6] != 'R' && p[6] != 'Q' && p[6] != 'M')
			|| p[7] != ' ')
		{
			return false;
		}
		for (int i = 0; i < ID_LEN; ++i)
		{
			const uint8_t	c	= p[8 + i];
			if (c != 0 && (c < 0x20 || c > 0x7E))
			{
				return false;
			}
			h.abId[i] = c == 0 ? ' ' : c;
		}
		// バイト順は、年と通日が妥当になる方
		if (!IsDateValid(p, true) && !IsDateValid(p, false))
		{
			return false;
		}
		const bool	bBig	= IsDateValid(p, true);
		const int	nHour	= p[24];
		const int	nMin	= p[25];
		const int	nSec	= p[26];			// うるう秒は 60
		const int	nFract	= Get16(p + 28, bBig);
		if (nHour > 23 || nMin > 59 || nSec > 60 || nFract > 9999)
		{
			return false;
		}
		// ブロケットをたどる。位置は必ず後ろへ進むものだけを使う===================================
		bool	bFound		= false;
		int64_t	nLimit		= nAvail;
		int64_t	nPrev		= HEADER_LEN - 1;
		double	dRate100	= 0.0;
		int		nMicro		= 0;
		for (int64_t nPos = Get16(p + 46, bBig); nPos > nPrev && nPos + 4 <= nLimit; )
		{
			const int	nType	= Get16(p + nPos, bBig);
			const int	nNext	= Get16(p + nPos + 2, bBig);
			if (nPos + 8 <= nLimit)
			{
				if (nType == 1000)
				{
					const int	nExp	= p[nPos + 6];
					if (nExp < RECORD_EXP_MIN || nExp > RECORD_EXP_MAX || p[nPos + 5] > 1)
					{
						return false;
					}
					h.nEncoding	= p[nPos + 4];
					h.bBigData	= p[nPos + 5] == 1;
					h.nLen		= int64_t{ 1 } << nExp;
					nLimit		= std::min(nAvail, h.nLen);
					bFound		= true;
				}
				else if (nType == 100)
				{
					dRate100 = ToFloat(Get32(p + nPos + 4, bBig));
				}
				else if (nType == 1001)
				{
					nMicro = static_cast<int8_t>(p[nPos + 5]);
				}
			}
			nPrev	= nPos + 3;
			nPos	= nNext;
		}
		if (!bFound)
		{
			return false;
		}
		// 時刻と周波数=============================================================================
		const int	nYear	= Get16(p + 20, bBig);
		const int	nDay	= Get16(p + 22, bBig);
		int64_t		nTime	= ((DaysToYear(nYear) + nDay - 1) * DAY_SEC + nHour * 3600 + nMin * 60 + nSec) * US
								+ nFract * 100 + nMicro;
		// activity flags の bit1 が立っていれば、時刻の補正は適用済み
		if ((p[36] & 0x02) == 0)
		{
			nTime += static_cast<int64_t>(static_cast<int32_t>(Get32(p + 40, bBig))) * 100;
		}
		double	dRate	= RateOf(static_cast<int16_t>(Get16(p + 32, bBig)), static_cast<int16_t>(Get16(p + 34, bBig)));
		if (dRate100 > 0.0 && dRate100 <= RATE_MAX)
		{
			dRate = dRate100;
		}
		h.bBigHeader	= bBig;
		h.nTimeUs		= nTime;
		h.dRate			= dRate >= RATE_MIN && dRate <= RATE_MAX ? dRate : 0.0;
		h.nSamples		= Get16(p + 30, bBig);
		h.nDataOffset	= Get16(p + 44, bBig);
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	IsFiller
	// [機能]	レコードでない所が、壊れたものではない内容かを調べる
	// [引数]	p		: 調べる位置
	//			nAvail	: p から読める byte 数
	// [戻値]	true:空白や 0 だけの領域、または SEED の制御レコード
	// [備考]	壊れたレコードの数に入れないためのもの
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool IsFiller(const uint8_t* p, int64_t nAvail)
	{
		if (nAvail >= 8 && IsSequence(p) && (p[6] == 'V' || p[6] == 'A' || p[6] == 'S' || p[6] == 'T'))
		{
			return true;
		}
		const int64_t	nLen	= std::min(nAvail, HEADER_LEN);
		return std::all_of(p + std::min<int64_t>(6, nLen), p + nLen, [](uint8_t c) { return c == 0 || c == ' '; });
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	KindOf
	// [機能]	符号化の種類を返す
	// [引数]	nEncoding	: 符号化
	// [戻値]	扱える符号化なら KIND_xxx、それ以外は 0
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int KindOf(int nEncoding)
	{
		switch (nEncoding)
		{
		case ENC_INT16:
		case ENC_INT32:
		case ENC_STEIM1:
		case ENC_STEIM2:	return KIND_INT;
		case ENC_FLOAT:		return KIND_FLOAT;
		case ENC_DOUBLE:	return KIND_DOUBLE;
		}
		return 0;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CapacityOf
	// [機能]	データの領域に入る点数の上限を求める
	// [引数]	nEncoding	: 符号化
	//			nBytes		: データに使える byte 数
	// [戻値]	点数の上限
	// [備考]	Steim は 64byte のフレームに 15語で、1語に最大 4点(Steim1)か 7点(Steim2)
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int64_t CapacityOf(int nEncoding, int64_t nBytes)
	{
		switch (nEncoding)
		{
		case ENC_INT16:		return nBytes / 2;
		case ENC_INT32:
		case ENC_FLOAT:		return nBytes / 4;
		case ENC_DOUBLE:	return nBytes / 8;
		case ENC_STEIM1:	return nBytes / 64 * 15 * 4;
		case ENC_STEIM2:	return nBytes / 64 * 15 * 7;
		}
		return 0;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	DecodeSteim
	// [機能]	Steim1 か Steim2 を復号する
	// [引数]	p		: データの先頭
	//			nBytes	: データの byte 数
	//			bBig	: true:ビッグエンディアン
	//			bSteim2	: true:Steim2
	//			nCount	: 点数(1以上)
	//			pOut	: 値の出力先(nCount 個)
	// [戻値]	true:成功、false:フレームが足りないか、符号が不正か、最後の値が逆積分定数と合わない
	// [備考]	最初の点は順積分定数で、最初の差分は使わない。8bit の差分はバイトの並びのままで、
	//			ほかは語や半語ごとにバイト順を変える。加算は 2^32 を法にする
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool DecodeSteim(const uint8_t* p, int64_t nBytes, bool bBig, bool bSteim2, int nCount, double* pOut)
	{
		uint32_t	nFirst	= 0;
		uint32_t	nLast	= 0;
		uint32_t	nValue	= 0;
		int			n		= 0;
		// 差分を1つ足して、値を出力する
		const auto	Put		= [&](uint32_t nDiff)
		{
			if (n < nCount)
			{
				nValue		= n == 0 ? nFirst : nValue + nDiff;
				pOut[n++]	= static_cast<int32_t>(nValue);
			}
		};
		// 語の下位 nBits×k bit を、上から順に符号付きの差分として取り出す
		const auto	Unpack	= [&Put](uint32_t nWord, int k, int nBits)
		{
			const uint32_t	nSign	= 1u << (nBits - 1);
			const uint32_t	nMask	= (nSign << 1) - 1;
			for (int i = k - 1; i >= 0; --i)
			{
				Put((((nWord >> (i * nBits)) & nMask) ^ nSign) - nSign);
			}
		};
		const int64_t	nFrames	= nBytes / 64;
		for (int64_t f = 0; f < nFrames && n < nCount; ++f)
		{
			const uint8_t*	pFrame	= p + f * 64;
			const uint32_t	nCodes	= Get32(pFrame, bBig);
			for (int w = 1; w < 16; ++w)
			{
				const uint8_t*	pWord	= pFrame + w * 4;
				const uint32_t	nWord	= Get32(pWord, bBig);
				if (f == 0 && w <= 2)
				{
					(w == 1 ? nFirst : nLast) = nWord;
					continue;
				}
				const uint32_t	nCode	= (nCodes >> (30 - 2 * w)) & 3;
				const uint32_t	nSub	= nWord >> 30;
				if (nCode == 1)
				{
					for (int i = 0; i < 4; ++i)
					{
						Put(static_cast<uint32_t>(static_cast<int8_t>(pWord[i])));
					}
				}
				else if (!bSteim2 && nCode == 2)
				{
					Put(static_cast<uint32_t>(static_cast<int16_t>(Get16(pWord, bBig))));
					Put(static_cast<uint32_t>(static_cast<int16_t>(Get16(pWord + 2, bBig))));
				}
				else if (!bSteim2 && nCode == 3)
				{
					Put(nWord);
				}
				else if (nCode == 2)
				{
					if (nSub == 0)
					{
						return false;
					}
					Unpack(nWord, static_cast<int>(nSub), nSub == 1 ? 30 : nSub == 2 ? 15 : 10);
				}
				else if (nCode == 3)
				{
					if (nSub == 3)
					{
						return false;
					}
					Unpack(nWord, static_cast<int>(nSub) + 5, nSub == 0 ? 6 : nSub == 1 ? 5 : 4);
				}
			}
		}
		return n == nCount && nValue == nLast;
	}

}

namespace HsMseed
{
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Decode
	// [機能]	1レコードのデータを復号する
	// [引数]	rec		: レコード
	//			p		: データの先頭
	//			pOut	: 値の出力先(rec.nSamples 個)
	// [戻値]	true:成功、false:壊れている
	// [備考]	点数がデータの領域に収まることは、呼ぶ前に確かめてある
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool Decode(const Record& rec, const uint8_t* p, double* pOut)
	{
		const bool	bBig	= rec.bBig;
		switch (rec.nEncoding)
		{
		case ENC_INT16:
			for (int i = 0; i < rec.nSamples; ++i)
			{
				pOut[i] = static_cast<int16_t>(Get16(p + i * int64_t{ 2 }, bBig));
			}
			return true;
		case ENC_INT32:
			for (int i = 0; i < rec.nSamples; ++i)
			{
				pOut[i] = static_cast<int32_t>(Get32(p + i * int64_t{ 4 }, bBig));
			}
			return true;
		case ENC_FLOAT:
			for (int i = 0; i < rec.nSamples; ++i)
			{
				pOut[i] = ToFloat(Get32(p + i * int64_t{ 4 }, bBig));
			}
			return true;
		case ENC_DOUBLE:
			for (int i = 0; i < rec.nSamples; ++i)
			{
				const uint8_t*	q		= p + i * int64_t{ 8 };
				const uint64_t	a		= Get32(q, bBig);
				const uint64_t	b		= Get32(q + 4, bBig);
				const uint64_t	nBits	= bBig ? (a << 32) | b : (b << 32) | a;
				std::memcpy(pOut + i, &nBits, sizeof(nBits));
			}
			return true;
		case ENC_STEIM1:
		case ENC_STEIM2:
			return DecodeSteim(p, rec.nDataLen, bBig, rec.nEncoding == ENC_STEIM2, rec.nSamples, pOut);
		}
		return false;
	}
}

namespace
{
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	LoadSettings
	// [機能]	MSEED.cfg を読む。ファイルがなければ既定のまま
	// [引数]	pszUtf8Path	: データファイルのパス(UTF-8)
	//			pszCfgDir	: cfg を探すフォルダー。nullptr 可
	//			set			: 出力先
	// [戻値]	読込みの結果
	// [備考]	文字列は Shift_JIS のまま扱う。解釈できない行は無視する
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	EHsImportResult LoadSettings(const char* pszUtf8Path, const char* pszCfgDir, Settings& set)
	{
		CHsByteArray			abCfg;
		const EHsImportResult	eResult	= HsImportLoadCfg(pszUtf8Path, pszCfgDir, "MSEED.cfg", abCfg);
		if (eResult != EHsImportResult::Ok)
		{
			return eResult;
		}
		CHsImportLineReader	reader;
		reader.OpenMemory(abCfg.GetData(), abCfg.GetSize());
		CHsString	strLine;
		bool		bChannel	= false;		// true:[CHANNEL] の中
		bool		bSetting	= false;		// true:[SETTING] の中
		CHsString	strMeta;					// 表と計算の節の中なら、節の行
		while (reader.ReadRawLine(strLine))
		{
			const CHsString	str	= HsImportTrim(strLine);
			if (str.IsEmpty() || str[0] == ';')
			{
				continue;
			}
			if (str[0] == '[')
			{
				bSetting	= HsImportEqualNoCase(str, "[SETTING]");
				bChannel	= HsImportEqualNoCase(str, "[CHANNEL]");
				strMeta		= IsMetaSection(str) ? str : CHsString();
				continue;
			}
			if (!strMeta.IsEmpty())
			{
				// 値の後の ';' からはコメント。値は最初の '=' より後の全部
				const int		nComment	= str.Find(';');
				const CHsString	strItem		= nComment >= 0 ? str.Left(nComment) : str;
				const int		nEqual		= strItem.Find('=');
				if (nEqual >= 0)
				{
					SetMetaItem(strMeta, HsImportTrim(strItem.Left(nEqual)), HsImportTrim(strItem.Mid(nEqual + 1)),
						set.meta);
				}
				continue;
			}
			if (bSetting)
			{
				// 値の後の ';' からはコメント------------------------------------------------------
				const int		nComment	= str.Find(';');
				const CHsString	strItem		= nComment >= 0 ? str.Left(nComment) : str;
				const CHsString	strKey		= HsImportTrim(HsImportGetField(strItem, '=', 0));
				const CHsString	strValue	= HsImportTrim(HsImportGetField(strItem, '=', 1));
				if (HsImportEqualNoCase(strKey, "Include"))
				{
					HsImportAddList(strItem, set.astrInclude);
				}
				else if (HsImportEqualNoCase(strKey, "Exclude"))
				{
					HsImportAddList(strItem, set.astrExclude);
				}
				else if (HsImportEqualNoCase(strKey, "Freq"))
				{
					const double	d	= HsImportDouble(strValue);
					set.dFreq = d > 0.0 && d <= RATE_MAX ? d : 0.0;
				}
				else if (HsImportEqualNoCase(strKey, "MaxSizeMB"))
				{
					const double	d	= HsImportDouble(strValue);
					if (d >= 1.0)
					{
						set.nMaxSizeMB = static_cast<int64_t>(std::min(d, 1048576.0));
					}
				}
			}
			else if (bChannel)
			{
				// パターン、単位、傾き、切片、桁数-------------------------------------------------
				CHsArray<CHsString>	aField;
				HsImportSplit(str, '\t', aField);
				if (aField.GetSize() < 5)
				{
					continue;
				}
				ChannelDef	def;
				def.strPattern	= HsImportTrim(aField[0]);
				def.strUnit		= HsImportTrim(aField[1]);
				def.fSlope		= HsImportFloat(HsImportDouble(aField[2]));
				def.fOffset		= HsImportFloat(HsImportDouble(aField[3]));
				def.nDigit		= std::clamp(HsImportInt(aField[4]), -1, 15);
				if (def.fSlope != 0.0f && std::isfinite(def.fSlope) && std::isfinite(def.fOffset) && set.aDef.Add(def) < 0)
				{
					return EHsImportResult::NoMemory;
				}
			}
		}
		return EHsImportResult::Ok;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MatchAny
	// [機能]	一覧のどれかのワイルドカードに一致するかを調べる
	// [引数]	astrPattern	: ワイルドカードの一覧
	//			str			: 調べる文字列
	// [戻値]	true:一致するものがある
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool MatchAny(const CHsStringArray& astrPattern, const CHsString& str)
	{
		for (int64_t i = 0; i < astrPattern.GetSize(); ++i)
		{
			if (HsImportMatch(astrPattern[i], str))
			{
				return true;
			}
		}
		return false;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	識別の欄(12byte)からチャンネルを引く表(開番地法)
	// [備考]	表の値はチャンネル番号 + 1。0 は空き
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CHsIdTable
	{
	public:
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CHsIdTable::Find
		// [機能]	識別の欄の一致するチャンネルを探し、なければ追加する
		// [引数]	abId		: 識別の欄
		//			aCh			: チャンネルの配列。追加先
		//			settings	: cfg の内容。追加するときに絞り込みを判定する
		// [戻値]	チャンネル番号。メモリ不足は -1
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		int64_t Find(const uint8_t (&abId)[ID_LEN], CHsArray<Channel>& aCh, const Settings& settings)
		{
			if ((aCh.GetSize() + 1) * 2 > m_anSlot.GetSize() && !Grow(aCh))
			{
				return -1;
			}
			const int64_t	nMask	= m_anSlot.GetSize() - 1;
			int64_t			nSlot	= static_cast<int64_t>(Hash(abId)) & nMask;
			for (; m_anSlot[nSlot] != 0; nSlot = (nSlot + 1) & nMask)
			{
				if (std::memcmp(aCh[m_anSlot[nSlot] - 1].abId, abId, ID_LEN) == 0)
				{
					return m_anSlot[nSlot] - 1;
				}
			}
			// 新しいチャンネル。名前は network.station.location.channel----------------------------
			Channel	ch;
			std::memcpy(ch.abId, abId, ID_LEN);
			const auto	Field	= [&abId](int nPos, int nLen)
			{
				CHsString	str(reinterpret_cast<const char*>(abId) + nPos, nLen);
				str.Trim(" ");
				return str;
			};
			ch.strStation	= Field(0, 5);
			ch.strId		= Field(10, 2) + "." + ch.strStation + "." + Field(5, 2) + "." + Field(7, 3);
			ch.bUse			= (settings.astrInclude.IsEmpty() || MatchAny(settings.astrInclude, ch.strId))
								&& !MatchAny(settings.astrExclude, ch.strId);
			const int64_t	nCh	= aCh.Add(ch);
			if (nCh >= 0)
			{
				m_anSlot[nSlot] = nCh + 1;
			}
			return nCh;
		}

	private:
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CHsIdTable::Hash
		// [機能]	識別の欄のハッシュ値(FNV-1a)を求める
		// [引数]	abId	: 識別の欄
		// [戻値]	ハッシュ値
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		static uint32_t Hash(const uint8_t (&abId)[ID_LEN])
		{
			uint32_t	n	= 2166136261u;
			for (const uint8_t c : abId)
			{
				n = (n ^ c) * 16777619u;
			}
			return n;
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CHsIdTable::Grow
		// [機能]	表を広げて、登録済みのチャンネルを入れ直す
		// [引数]	aCh	: 登録済みのチャンネル
		// [戻値]	true:成功、false:メモリ不足
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		bool Grow(const CHsArray<Channel>& aCh)
		{
			const int64_t	nSize	= std::max<int64_t>(256, m_anSlot.GetSize() * 2);
			m_anSlot.RemoveAll();
			if (!m_anSlot.SetSize(nSize))
			{
				return false;
			}
			for (int64_t i = 0; i < aCh.GetSize(); ++i)
			{
				int64_t	nSlot	= static_cast<int64_t>(Hash(aCh[i].abId)) & (nSize - 1);
				while (m_anSlot[nSlot] != 0)
				{
					nSlot = (nSlot + 1) & (nSize - 1);
				}
				m_anSlot[nSlot] = i + 1;
			}
			return true;
		}

		CHsInt64Array	m_anSlot;		// 大きさは2の累乗
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ScanRecords
	// [機能]	全部のレコードのヘッダーを調べて、取り込むレコードとチャンネルを集める
	// [引数]	abFile		: ファイルの内容
	//			settings	: cfg の内容
	//			progress	: 進捗の通知先
	//			scan		: 出力先
	// [戻値]	読込みの結果
	// [備考]	レコードでない所は RESYNC_STEP ずつ進んで次のレコードを探し、続いた所は1個と数える。
	//			点数か周波数が 0 のレコード(ログなど)は数えずに飛ばす
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	EHsImportResult ScanRecords(const CHsByteArray& abFile, const Settings& settings, CHsImportProgress& progress,
		Scan& scan)
	{
		const uint8_t*	pTop	= abFile.GetData();
		const int64_t	nSize	= abFile.GetSize();
		CHsIdTable		table;
		bool			bInRun	= false;		// true:レコードでない所が続いている
		for (int64_t nPos = 0; nPos < nSize; )
		{
			if (!progress.Notify(nPos))
			{
				return EHsImportResult::Canceled;
			}
			RecordHeader	h;
			const bool		bHeader	= ParseHeader(pTop + nPos, nSize - nPos, h);
			// レコードでない所と、途中で終わるレコード---------------------------------------------
			if (!bHeader || h.nLen > nSize - nPos)
			{
				if (bHeader || (!bInRun && !IsFiller(pTop + nPos, nSize - nPos)))
				{
					++scan.nBroken;
				}
				bInRun	= true;
				nPos	+= RESYNC_STEP;
				continue;
			}
			bInRun = false;
			const int64_t	nTop	= nPos;
			nPos += h.nLen;
			if (h.nSamples == 0 || h.dRate == 0.0)
			{
				continue;
			}
			const int	nKind	= KindOf(h.nEncoding);
			if (nKind == 0)
			{
				++scan.nUnsupported;
				continue;
			}
			// データの位置と点数の確認-------------------------------------------------------------
			const int64_t	nBytes	= h.nLen - h.nDataOffset;
			if (h.nDataOffset < HEADER_LEN || h.nSamples > CapacityOf(h.nEncoding, nBytes))
			{
				++scan.nBroken;
				continue;
			}
			const int64_t	nCh		= table.Find(h.abId, scan.aCh, settings);
			if (nCh < 0)
			{
				return EHsImportResult::NoMemory;
			}
			if (!scan.aCh[nCh].bUse
				|| (settings.dFreq > 0.0 && std::fabs(h.dRate - settings.dFreq) > settings.dFreq * 1.0e-4))
			{
				continue;
			}
			Record	rec;
			rec.nData		= nTop + h.nDataOffset;
			rec.nDataLen	= nBytes;
			rec.nTimeUs		= h.nTimeUs;
			rec.dRate		= h.dRate;
			rec.nCh			= static_cast<int32_t>(nCh);
			rec.nSamples	= h.nSamples;
			rec.nEncoding	= static_cast<uint8_t>(h.nEncoding);
			rec.bBig		= h.bBigData;
			if (scan.aRec.Add(rec) < 0)
			{
				return EHsImportResult::NoMemory;
			}
			scan.aCh[nCh].nKind |= nKind;
			++scan.aCh[nCh].nCount;
		}
		return EHsImportResult::Ok;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MakeAxis
	// [機能]	時間軸を決め、各レコードの格子上の位置を決める
	// [引数]	scan	: ファイルを調べた結果。レコードの dAnchor と nSkew を設定する
	//			anOrder	: チャンネルごとのレコードの番号(ファイルの順)の出力先
	//			axis	: 時間軸の出力先
	// [戻値]	Ok:成功、Corrupt:大きすぎる、NoMemory:メモリ不足
	// [備考]	時刻の順で前のレコードの続き(ずれが半点未満)は、前の位置から点数で数える。レコードの時刻の
	//			細かい揺れで、点が重なったり抜けたりしないようにするため。チャンネルは scan.aCh の全部で、
	//			レコードのないものは nCount が 0
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	EHsImportResult MakeAxis(Scan& scan, CHsInt64Array& anOrder, TimeAxis& axis)
	{
		const int64_t	nRecords	= scan.aRec.GetSize();
		axis.nStartUs	= scan.aRec[0].nTimeUs;
		axis.dRate		= 0.0;
		for (int64_t i = 0; i < nRecords; ++i)
		{
			axis.nStartUs	= std::min(axis.nStartUs, scan.aRec[i].nTimeUs);
			axis.dRate		= std::max(axis.dRate, scan.aRec[i].dRate);
		}
		// 画面の日時が秒の区切りになるように、ちょうどの秒から始める。足りない先頭は欠測になる
		axis.nDataUs	= axis.nStartUs;
		axis.nStartUs	-= axis.nStartUs % US;
		// チャンネルごとに、ファイルの順で番号を並べる---------------------------------------------
		if (!anOrder.SetSize(nRecords))
		{
			return EHsImportResult::NoMemory;
		}
		int64_t	nTop	= 0;
		for (int64_t c = 0; c < scan.aCh.GetSize(); ++c)
		{
			Channel&	ch	= scan.aCh[c];
			ch.nFirst	= nTop;
			nTop		+= ch.nCount;
			ch.nCount	= 0;
		}
		for (int64_t i = 0; i < nRecords; ++i)
		{
			Channel&	ch	= scan.aCh[scan.aRec[i].nCh];
			anOrder[ch.nFirst + ch.nCount++] = i;
		}
		// 時刻の順にたどって、続きを決める---------------------------------------------------------
		CHsInt64Array	anTime;
		double			dSteps	= 0.0;
		for (int64_t c = 0; c < scan.aCh.GetSize(); ++c)
		{
			const Channel&	ch	= scan.aCh[c];
			if (ch.nCount == 0)
			{
				continue;
			}
			if (!anTime.SetSize(ch.nCount))
			{
				return EHsImportResult::NoMemory;
			}
			std::memcpy(anTime.GetData(), anOrder.GetData() + ch.nFirst, static_cast<size_t>(ch.nCount) * sizeof(int64_t));
			std::stable_sort(anTime.GetData(), anTime.GetData() + ch.nCount, [&scan](int64_t a, int64_t b)
			{
				return scan.aRec[a].nTimeUs < scan.aRec[b].nTimeUs;
			});
			const Record*	pPrev	= nullptr;
			for (int64_t i = 0; i < ch.nCount; ++i)
			{
				Record&			rec		= scan.aRec[anTime[i]];
				const double	dPos	= static_cast<double>(rec.nTimeUs - axis.nStartUs) * axis.dRate
											/ static_cast<double>(US);
				rec.dAnchor	= dPos;
				rec.nSkew	= 0;
				if (pPrev && pPrev->dRate == rec.dRate)
				{
					const int64_t	nSkew	= pPrev->nSkew + pPrev->nSamples;
					const double	dNext	= pPrev->dAnchor + static_cast<double>(nSkew) * axis.dRate / rec.dRate;
					if (std::fabs(dPos - dNext) < 0.5)
					{
						rec.dAnchor	= pPrev->dAnchor;
						rec.nSkew	= nSkew;
					}
				}
				pPrev	= &rec;
				dSteps	= std::max(dSteps, GridPos(rec, axis, rec.nSamples));
			}
		}
		if (!(dSteps <= static_cast<double>(STEPS_MAX)))
		{
			return EHsImportResult::Corrupt;
		}
		axis.nSteps = std::max<int64_t>(1, static_cast<int64_t>(dSteps));
		return EHsImportResult::Ok;
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	位相とその重み
	//-----------------------------------------------------------------------------------------------------------------
	struct PhaseWeight
	{
		double		dPhase	= 0.0;		// 位相 [共通のステップ]
		int64_t		nWeight	= 0;		// 重み(点数かチャンネル数)
	};

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	グループに分けるチャンネル(周波数が共通の時間軸より低いもの)
	//-----------------------------------------------------------------------------------------------------------------
	struct PhaseItem
	{
		double		dRate		= 0.0;		// チャンネルの周波数 [Hz]
		double		dPhase		= 0.0;		// 1周期の中の位置 [共通のステップ]
		int64_t		nCh			= 0;		// チャンネル番号
		int			nCluster	= 0;		// まとまりの番号
	};

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	同じグループにするチャンネルのまとまり
	//-----------------------------------------------------------------------------------------------------------------
	struct Cluster
	{
		double		dRate	= 0.0;		// 周波数 [Hz]
		double		dPhase	= 0.0;		// 代表の位相 [共通のステップ]
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ModePhase
	// [機能]	重みの一番大きい位相を求める
	// [引数]	aPhase	: 位相と重み。位相の順に並べ替える。1個以上
	// [戻値]	位相。同じ重みなら小さい方
	// [備考]	差が PHASE_SAME 未満の位相は同じとする
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double ModePhase(CHsArray<PhaseWeight>& aPhase)
	{
		std::stable_sort(aPhase.GetData(), aPhase.GetData() + aPhase.GetSize(),
			[](const PhaseWeight& a, const PhaseWeight& b) { return a.dPhase < b.dPhase; });
		double	dBest	= aPhase[0].dPhase;
		int64_t	nBest	= 0;
		for (int64_t i = 0; i < aPhase.GetSize(); )
		{
			const double	dTop	= aPhase[i].dPhase;
			int64_t			nSum	= 0;
			for (; i < aPhase.GetSize() && aPhase[i].dPhase - dTop < PHASE_SAME; ++i)
			{
				nSum += aPhase[i].nWeight;
			}
			if (nSum > nBest)
			{
				nBest	= nSum;
				dBest	= dTop;
			}
		}
		return dBest;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CollectPhases
	// [機能]	周波数が共通の時間軸より低いチャンネルの、周波数と位相を集める
	// [引数]	scan		: ファイルを調べた結果
	//			anOrder		: チャンネルごとのレコードの番号
	//			axis		: 時間軸
	//			aItem		: 出力先
	// [戻値]	true:成功、false:メモリ不足
	// [備考]	チャンネルの周波数は、レコードの周波数の一番高い値。位相は、その周波数のレコードの先頭の位置を
	//			1周期で割った余りで、点数の一番多いもの(途切れで格子がずれたレコードがあるため)
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool CollectPhases(const Scan& scan, const CHsInt64Array& anOrder, const TimeAxis& axis, CHsArray<PhaseItem>& aItem)
	{
		CHsArray<PhaseWeight>	aPhase;
		for (int64_t c = 0; c < scan.aCh.GetSize(); ++c)
		{
			const Channel&	ch		= scan.aCh[c];
			double			dRate	= 0.0;
			for (int64_t i = 0; i < ch.nCount; ++i)
			{
				dRate = std::max(dRate, scan.aRec[anOrder[ch.nFirst + i]].dRate);
			}
			if (ch.nCount == 0 || dRate == axis.dRate)
			{
				continue;
			}
			const double	dPeriod	= axis.dRate / dRate;
			aPhase.RemoveAll();
			for (int64_t i = 0; i < ch.nCount; ++i)
			{
				const Record&	rec	= scan.aRec[anOrder[ch.nFirst + i]];
				if (rec.dRate != dRate)
				{
					continue;
				}
				PhaseWeight	phase;
				phase.dPhase	= std::fmod(rec.dAnchor, dPeriod);
				if (dPeriod - phase.dPhase < PHASE_SAME)
				{
					phase.dPhase = 0.0;
				}
				phase.nWeight	= rec.nSamples;
				if (aPhase.Add(phase) < 0)
				{
					return false;
				}
			}
			PhaseItem	item;
			item.dRate	= dRate;
			item.dPhase	= ModePhase(aPhase);
			item.nCh	= c;
			if (aItem.Add(item) < 0)
			{
				return false;
			}
		}
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MakeClusters
	// [機能]	周波数が同じで位相の近いチャンネルを、まとまりにする
	// [引数]	aItem		: チャンネル。周波数(高い順)、位相、番号の順に並べておく。まとまりの番号を返す
	//			dTopRate	: 共通の時間軸の周波数 [Hz]
	//			bByRate		: true:位相で分けず、周波数ごとに1つにする
	//			aCluster	: 出力先
	// [戻値]	true:成功、false:メモリ不足
	// [備考]	位相は循環するので、一番広い空きの次から順に見て、先頭との差が PHASE_NEAR 未満のものをまとめる。
	//			代表の位相は、チャンネルの一番多いもの
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool MakeClusters(CHsArray<PhaseItem>& aItem, double dTopRate, bool bByRate, CHsArray<Cluster>& aCluster)
	{
		aCluster.RemoveAll();
		CHsArray<PhaseWeight>	aPhase;
		for (int64_t nTop = 0; nTop < aItem.GetSize(); )
		{
			const double	dRate	= aItem[nTop].dRate;
			const double	dPeriod	= dTopRate / dRate;
			int64_t			nEnd	= nTop + 1;
			while (nEnd < aItem.GetSize() && aItem[nEnd].dRate == dRate)
			{
				++nEnd;
			}
			// 一番広い空きの次を先頭にする---------------------------------------------------------
			int64_t	nStart	= nTop;
			double	dWidest	= aItem[nTop].dPhase + dPeriod - aItem[nEnd - 1].dPhase;
			for (int64_t i = nTop + 1; i < nEnd && !bByRate; ++i)
			{
				if (aItem[i].dPhase - aItem[i - 1].dPhase > dWidest + PHASE_SAME)
				{
					dWidest	= aItem[i].dPhase - aItem[i - 1].dPhase;
					nStart	= i;
				}
			}
			// 順にまとめる-------------------------------------------------------------------------
			const int64_t	nCount	= nEnd - nTop;
			double			dFirst	= 0.0;
			aPhase.RemoveAll();
			for (int64_t k = 0; k <= nCount; ++k)
			{
				int64_t	i	= nStart + k;
				double	d	= 0.0;
				if (k < nCount)
				{
					const bool	bWrap	= i >= nEnd;
					i	-= bWrap ? nCount : 0;
					d	= aItem[i].dPhase + (bWrap ? dPeriod : 0.0);
				}
				if (k == nCount || (!bByRate && !aPhase.IsEmpty() && d - dFirst >= PHASE_NEAR - PHASE_SAME))
				{
					Cluster	cluster;
					cluster.dRate	= dRate;
					cluster.dPhase	= std::fmod(ModePhase(aPhase), dPeriod);
					if (aCluster.Add(cluster) < 0)
					{
						return false;
					}
					aPhase.RemoveAll();
				}
				if (k < nCount)
				{
					if (aPhase.IsEmpty())
					{
						dFirst = d;
					}
					aItem[i].nCluster	= static_cast<int>(aCluster.GetSize());
					if (aPhase.Add(PhaseWeight{ d, 1 }) < 0)
					{
						return false;
					}
				}
			}
			nTop = nEnd;
		}
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SetGroupAxis
	// [機能]	まとまりの周波数と位相から、グループの対応と行数を決める
	// [引数]	cluster	: まとまり
	//			axis	: 共通の時間軸
	//			group	: 出力先
	// [戻値]	false:周波数やずれが扱えない
	// [備考]	行0は位置0以下で始まり、行数は全部の位置を覆う最小の数
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool SetGroupAxis(const Cluster& cluster, const TimeAxis& axis, CHsDataGroup& group)
	{
		const double	dPeriod	= axis.dRate / cluster.dRate;
		group.m_dSmpRate		= cluster.dRate;
		group.m_nRateType		= HS_TMD_TIME_SEC;
		group.m_nStartOffset	= std::llround(cluster.dPhase / axis.dRate * 1.0e9);
		if (!group.SetAxis(axis.dRate, HS_TMD_TIME_SEC))
		{
			return false;
		}
		if (group.RowStart(0) > 0)
		{
			group.m_nStartOffset	= std::llround((cluster.dPhase - dPeriod) / axis.dRate * 1.0e9);
			if (!group.SetAxis(axis.dRate, HS_TMD_TIME_SEC) || group.RowStart(0) > 0)
			{
				return false;
			}
		}
		int64_t	nRows	= std::max<int64_t>(1, static_cast<int64_t>(static_cast<double>(axis.nSteps) / dPeriod));
		while (group.RowStart(nRows) < axis.nSteps)
		{
			++nRows;
		}
		while (nRows > 1 && group.RowStart(nRows - 1) >= axis.nSteps)
		{
			--nRows;
		}
		group.m_nRows = nRows;
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MakeTables
	// [機能]	チャンネルを、値を書く表に分ける
	// [引数]	scan		: ファイルを調べた結果。チャンネルの nGroup を設定する
	//			anOrder		: チャンネルごとのレコードの番号
	//			axis		: 時間軸
	//			aTable		: 出力先。0番は共通の時間軸。1個だけなら普通の表
	// [戻値]	Ok:成功、NoMemory:メモリ不足
	// [備考]	一番高い周波数のチャンネルは、位相によらず共通の時間軸に置く(位置が整数なので、分けても同じ)。
	//			ほかは、周波数と位相のまとまりごとの表にする。行に置くと共通の時間軸の終わりより後になる点が
	//			あるチャンネルは、点を失わないように共通の時間軸に置く
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	EHsImportResult MakeTables(Scan& scan, const CHsInt64Array& anOrder, const TimeAxis& axis, CHsArray<Table>& aTable)
	{
		aTable.RemoveAll();
		if (!aTable.SetSize(1))
		{
			return EHsImportResult::NoMemory;
		}
		aTable[0].axis.m_dSmpRate	= axis.dRate;
		aTable[0].axis.m_nRows		= axis.nSteps;
		aTable[0].bCommon			= true;
		// まとまりに分ける=========================================================================
		CHsArray<PhaseItem>	aItem;
		if (!CollectPhases(scan, anOrder, axis, aItem))
		{
			return EHsImportResult::NoMemory;
		}
		std::sort(aItem.GetData(), aItem.GetData() + aItem.GetSize(), [](const PhaseItem& a, const PhaseItem& b)
		{
			return a.dRate != b.dRate ? a.dRate > b.dRate : a.dPhase != b.dPhase ? a.dPhase < b.dPhase : a.nCh < b.nCh;
		});
		CHsArray<Cluster>	aCluster;
		for (const bool bByRate : { false, true })
		{
			if (!MakeClusters(aItem, axis.dRate, bByRate, aCluster))
			{
				return EHsImportResult::NoMemory;
			}
			if (aCluster.GetSize() < GROUP_MAX)
			{
				break;
			}
		}
		if (aCluster.IsEmpty() || aCluster.GetSize() >= GROUP_MAX)
		{
			return EHsImportResult::Ok;			// 周波数が1つか、多すぎるので普通の表
		}
		// グループの対応と、置けないチャンネル=====================================================
		CHsArray<CHsDataGroup>	aAxis;
		CHsInt64Array			anCount;		// まとまりのチャンネル数
		if (!aAxis.SetSize(aCluster.GetSize()) || !anCount.SetSize(aCluster.GetSize()))
		{
			return EHsImportResult::NoMemory;
		}
		for (int64_t i = 0; i < aCluster.GetSize(); ++i)
		{
			if (!SetGroupAxis(aCluster[i], axis, aAxis[i]))
			{
				return EHsImportResult::Ok;		// 対応を作れない値のときは普通の表
			}
		}
		for (int64_t i = 0; i < aItem.GetSize(); ++i)
		{
			const Channel&		ch		= scan.aCh[aItem[i].nCh];
			const CHsDataGroup&	group	= aAxis[aItem[i].nCluster];
			bool				bFit	= true;
			for (int64_t r = 0; r < ch.nCount && bFit; ++r)
			{
				const Record&	rec	= scan.aRec[anOrder[ch.nFirst + r]];
				bFit = RowPos(rec, axis, group, rec.nSamples - 1) < static_cast<double>(group.m_nRows);
			}
			if (bFit)
			{
				scan.aCh[aItem[i].nCh].nGroup = aItem[i].nCluster + 1;		// 仮の番号
				++anCount[aItem[i].nCluster];
			}
		}
		// チャンネルのあるまとまりだけを表にする===================================================
		CHsIntArray	anTable;
		if (!anTable.SetSize(aCluster.GetSize()))
		{
			return EHsImportResult::NoMemory;
		}
		for (int64_t i = 0; i < aCluster.GetSize(); ++i)
		{
			if (anCount[i] > 0)
			{
				Table	table;
				table.axis		= aAxis[i];
				anTable[i]		= static_cast<int>(aTable.GetSize());
				if (aTable.Add(table) < 0)
				{
					return EHsImportResult::NoMemory;
				}
			}
		}
		for (int64_t c = 0; c < scan.aCh.GetSize(); ++c)
		{
			Channel&	ch	= scan.aCh[c];
			if (ch.nGroup > 0)
			{
				ch.nGroup = anTable[ch.nGroup - 1];
			}
		}
		return EHsImportResult::Ok;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	WidthOf
	// [機能]	出力の型の大きさを返す
	// [引数]	nType	: HS_TMD_TYPE_S32, R32, R64
	// [戻値]	大きさ [byte]
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int WidthOf(int nType)
	{
		return nType == HS_TMD_TYPE_R64 ? 8 : 4;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SplitSparse
	// [機能]	欠測の塊を省くと大きさが十分に減るときは、塊の並びが同じチャンネルごとの表に分ける
	// [引数]	scan		: ファイルを調べた結果。チャンネルの nType を使い、nGroup を設定し直す
	//			anOrder		: チャンネルごとのレコードの番号
	//			axis		: 時間軸
	//			calc, source	: 加えたチャンネルが値を書く行を調べるもの
	//			aTable		: 表。分けるときは作り直す
	// [戻値]	Ok:成功(分けないときは変えない)、NoMemory:メモリ不足
	// [備考]	塊の有無は、レコードの点を書く行から決める(復号の前に決まる)。計算して加えたチャンネルは、
	//			計算できる区間の行(3成分は、3成分ともある区間)。どのチャンネルにも点のない表は、
	//			先頭の塊を持つ。10% 以上かつ 1MB 以上減り、表が 4096 個以下のときだけ分ける
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	EHsImportResult SplitSparse(Scan& scan, const CHsInt64Array& anOrder, const TimeAxis& axis,
		const CHsMseedCalc& calc, const SourceData& source, CHsArray<Table>& aTable)
	{
		// チャンネルごとの塊のビット列=============================================================
		const int64_t			nChannels	= scan.aCh.GetSize();
		CHsArray<CHsByteArray>	aabBits;
		CHsInt64Array			anCh;		// データのあるチャンネル
		if (!aabBits.SetSize(nChannels))
		{
			return EHsImportResult::NoMemory;
		}
		int64_t	nDense	= 0;		// 今の表の大きさ。大きすぎるときは INT64_MAX
		for (int64_t c = 0; c < nChannels; ++c)
		{
			const Channel&	ch	= scan.aCh[c];
			if (!ch.IsOut())
			{
				continue;
			}
			const Table&	table	= aTable[ch.nGroup];
			const int64_t	nRows	= table.axis.m_nRows;
			const int64_t	nWidth	= WidthOf(ch.nType);
			const int64_t	nSize	= nRows <= INT64_MAX / nWidth ? nRows * nWidth : INT64_MAX;
			nDense	= nSize <= INT64_MAX - nDense ? nDense + nSize : INT64_MAX;
			CHsByteArray&	abBits	= aabBits[c];
			if (anCh.Add(c) < 0 || !abBits.SetSize((CHsDataGroup::ChunkCount(nRows) + 7) / 8))
			{
				return EHsImportResult::NoMemory;
			}
			if (ch.nCalc >= 0)
			{
				calc.MarkRows(ch.nCalc, table, source, abBits);
			}
			for (int64_t i = 0; i < ch.nCount; ++i)
			{
				const Record&	rec		= scan.aRec[anOrder[ch.nFirst + i]];
				const int64_t	nBegin	= SampleRow(rec, axis, table, 0);
				const int64_t	nEnd	= std::min(SampleRow(rec, axis, table, rec.nSamples), nRows);
				for (int64_t k = nBegin / HS_SPARSE_ROWS; nBegin < nEnd && k <= (nEnd - 1) / HS_SPARSE_ROWS; ++k)
				{
					abBits[k / 8] |= static_cast<uint8_t>(1u << (k % 8));
				}
			}
		}
		// 表とビット列が同じチャンネルを並べる=====================================================
		const auto	Compare	= [&](int64_t a, int64_t b)
		{
			const int	nGroupA	= scan.aCh[a].nGroup;
			const int	nGroupB	= scan.aCh[b].nGroup;
			if (nGroupA != nGroupB)
			{
				return nGroupA < nGroupB ? -1 : 1;
			}
			return std::memcmp(aabBits[a].GetData(), aabBits[b].GetData(), static_cast<size_t>(aabBits[a].GetSize()));
		};
		std::stable_sort(anCh.GetData(), anCh.GetData() + anCh.GetSize(),
			[&Compare](int64_t a, int64_t b) { return Compare(a, b) < 0; });
		CHsArray<Table>	aSplit;
		CHsInt64Array	anSplit;		// 並べた順のチャンネルの、新しい表の番号
		if (!anSplit.SetSize(anCh.GetSize()))
		{
			return EHsImportResult::NoMemory;
		}
		int64_t	nHeldSize	= 0;		// 分けたときの大きさ
		bool	bSparse		= false;
		for (int64_t nTop = 0, nEnd = 0; nTop < anCh.GetSize(); nTop = nEnd)
		{
			int64_t	nStepSize	= 0;
			for (nEnd = nTop; nEnd < anCh.GetSize() && Compare(anCh[nTop], anCh[nEnd]) == 0; ++nEnd)
			{
				anSplit[nEnd]	= aSplit.GetSize();
				nStepSize		+= WidthOf(scan.aCh[anCh[nEnd]].nType);
			}
			if (aSplit.GetSize() >= SPARSE_GROUP_MAX)
			{
				return EHsImportResult::Ok;
			}
			const Table&	from	= aTable[scan.aCh[anCh[nTop]].nGroup];
			const int64_t	nRows	= from.axis.m_nRows;
			const int64_t	nChunks	= CHsDataGroup::ChunkCount(nRows);
			Table			table;
			table.axis		= from.axis;
			table.bCommon	= from.bCommon;
			if (!table.abHeld.SetSize(nChunks) || !table.anChunk.SetSize(nChunks))
			{
				return EHsImportResult::NoMemory;
			}
			const CHsByteArray&	abBits	= aabBits[anCh[nTop]];
			bool				bAny	= false;
			for (int64_t k = 0; k < nChunks; ++k)
			{
				table.abHeld[k]	= (abBits[k / 8] >> (k % 8)) & 1;
				bAny			= bAny || table.abHeld[k] != 0;
			}
			table.abHeld[0]	= bAny ? table.abHeld[0] : 1;
			for (int64_t k = 0; k < nChunks; ++k)
			{
				table.anChunk[k]	= table.abHeld[k] ? table.nStored : -1;
				table.nStored		+= table.abHeld[k] ? std::min(HS_SPARSE_ROWS, nRows - k * HS_SPARSE_ROWS) : 0;
			}
			// 全部の塊を持つ表は、密な表にする。疎な表は、読み込むと欠測の行の塊が1つ増える
			const bool	bAll	= table.nStored == nRows;
			if (bAll)
			{
				table.abHeld	= CHsByteArray();
				table.anChunk	= CHsInt64Array();
			}
			bSparse		= bSparse || !bAll;
			// 行数は 2^31、幅の合計は列の数の上限で抑えられ、ここまで大きければ下で分けない
			const int64_t	nHeld	= table.nStored + (bAll ? 0 : HS_SPARSE_ROWS);
			if (nHeld > (INT64_MAX - nHeldSize) / nStepSize)
			{
				return EHsImportResult::Ok;
			}
			nHeldSize	+= nHeld * nStepSize;
			if (aSplit.Add(table) < 0)
			{
				return EHsImportResult::NoMemory;
			}
		}
		const int64_t	nGain	= nDense - nHeldSize;
		if (!bSparse || nGain < SPARSE_GAIN_MIN || nGain < nDense / SPARSE_GAIN_RATIO)
		{
			return EHsImportResult::Ok;
		}
		for (int64_t i = 0; i < anCh.GetSize(); ++i)
		{
			scan.aCh[anCh[i]].nGroup = static_cast<int>(anSplit[i]);
		}
		aTable = std::move(aSplit);
		return EHsImportResult::Ok;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FillBlank
	// [機能]	表の持っている全部の行を、欠測の行にする
	// [引数]	table		: 表
	//			pBlank		: 欠測の1行
	//			nThreads	: 使うスレッド数
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void FillBlank(const Table& table, const uint8_t* pBlank, int nThreads)
	{
		const int64_t	nRows	= table.nStored;
		HsParallelInvoke((nRows + FILL_BLOCK - 1) / FILL_BLOCK, nThreads, [&](int64_t nBlock, int)
		{
			const int64_t	nEnd	= std::min(nRows, (nBlock + 1) * FILL_BLOCK);
			for (int64_t s = nBlock * FILL_BLOCK; s < nEnd; ++s)
			{
				std::memcpy(table.pData + s * table.nStepSize, pBlank, static_cast<size_t>(table.nStepSize));
			}
			return true;
		});
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	UpFloat
	// [機能]	値以上の最小の float を返す
	// [引数]	d	: 値
	// [戻値]	d 以上の float。float の範囲外は ±FLT_MAX
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	float UpFloat(double d)
	{
		if (!(d > -FLT_MAX))
		{
			return -FLT_MAX;
		}
		if (d >= FLT_MAX)
		{
			return FLT_MAX;
		}
		const float	f	= static_cast<float>(d);
		return f >= d ? f : std::nextafter(f, FLT_MAX);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SetRange
	// [機能]	チャンネル情報の型、傾き、表示範囲を設定する
	// [引数]	info		: 設定先(ほかは 0 にする)
	//			nType		: データの型
	//			fSlope		: 傾き
	//			dLo, dHi	: 表示の下限と上限。同じなら広げる
	//			nDigit		: 小数点以下の桁数
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void SetRange(HSS_TMD_DATAINFO& info, int nType, float fSlope, double dLo, double dHi, int nDigit)
	{
		float	fLo	= HsImportFloat(std::clamp(dLo, -static_cast<double>(FLT_MAX), static_cast<double>(FLT_MAX)));
		float	fHi	= HsImportFloat(std::clamp(dHi, -static_cast<double>(FLT_MAX), static_cast<double>(FLT_MAX)));
		if (!(fLo < fHi))
		{
			const float	fStep	= std::max(1.0f, std::fabs(fLo) * 1.0e-6f);
			fLo	= std::max(-FLT_MAX, fLo - fStep);
			fHi	= std::min(FLT_MAX, fHi + fStep);
		}
		HsImportSetCh(info, nType, fSlope, fLo, fHi, nDigit);
	}

	// 装置名、データ名、タグを入れる。データ名は、観測点名があれば後ろに付ける(文字の途中では切らない)
	void PutNames(HSS_TMD_DATAINFO& info, const Channel& ch, const CHsString& strSite)
	{
		HsImportPutSjis(info.szDeviceName, sizeof(info.szDeviceName), ch.strStation);
		if (strSite.IsEmpty())
		{
			HsImportPutSjis(info.szDataName, sizeof(info.szDataName), ch.strId);
		}
		else
		{
			CHsTmdImage::PutField(info.szDataName, sizeof(info.szDataName), ch.strId + " " + strSite);
		}
		HsImportPutSjis(info.szTagName, sizeof(info.szTagName), ch.strId);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	DownFloat
	// [機能]	値より小さい最大の float を返す
	// [引数]	d	: 値
	// [戻値]	d 未満の float。float の範囲外は ±FLT_MAX
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	float DownFloat(double d)
	{
		const float	f	= -UpFloat(-d);
		return f < d ? f : std::nextafter(f, -FLT_MAX);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SetConversion
	// [機能]	チャンネルの換算を決める
	// [引数]	ch			: チャンネル。fSlope, fOffset, nDigit, strUnit, bConverted を設定する
	//			settings	: cfg の内容
	//			info		: 表で調べた内容
	// [戻値]	なし
	// [備考]	[CHANNEL] の定義、表の感度、count の順。感度が数でないか 0 なら換算しない。負の感度はそのまま使う
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void SetConversion(Channel& ch, const Settings& settings, const ChannelInfo& info)
	{
		for (int64_t i = 0; i < settings.aDef.GetSize(); ++i)
		{
			const ChannelDef&	def	= settings.aDef[i];
			if (HsImportMatch(def.strPattern, ch.strId))
			{
				ch.fSlope		= def.fSlope;
				ch.fOffset		= def.fOffset;
				ch.nDigit		= def.nDigit;
				ch.strUnit		= def.strUnit;
				ch.bConverted	= true;
				return;
			}
		}
		const double	dSens	= info.channel.bFound ? info.channel.dSens : HS_NO_VALUE;
		const float		fSlope	= HsImportFloat(1.0 / dSens);
		if (std::isfinite(dSens) && std::isnormal(fSlope))
		{
			ch.fSlope		= fSlope;
			ch.strUnit		= CHsConv::Utf8ToSjis(HsNormalizeUnit(info.channel.strUnit));
			ch.bConverted	= true;
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MakeChannel
	// [機能]	ファイルのチャンネルの、チャンネル情報を作る
	// [引数]	ch			: チャンネル
	//			strSite		: 観測点名(UTF-8)。空なら付けない
	// [戻値]	チャンネル情報
	// [備考]	欠測の値(整数は INT32_MIN、実数は -FLT_MAX)を換算した値が、有効範囲の外になるようにする。
	//			傾きが小さく切片が大きいと、float に丸めた限界が記録した値を超えることがあるので、換算のある
	//			チャンネルは、限界を実データの外側に寄せる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	HSS_TMD_DATAINFO MakeChannel(const Channel& ch, const CHsString& strSite)
	{
		HSS_TMD_DATAINFO	info	= {};
		const float			fSlope	= ch.fSlope;
		const float			fOffset	= ch.fOffset;
		// 表示範囲は実データの最小と最大。同じなら広げる-------------------------------------------
		double	dLo	= 0.0;
		double	dHi	= 1.0;
		if (ch.dMin <= ch.dMax)
		{
			const double	a	= ch.dMin * fSlope + fOffset;
			const double	b	= ch.dMax * fSlope + fOffset;
			dLo	= std::min(a, b);
			dHi	= std::max(a, b);
		}
		SetRange(info, ch.nType, fSlope, dLo, dHi, ch.nDigit);
		info.fOffset	= fOffset;
		// 有効範囲。傾きが負のときは、欠測の値が上側になる-----------------------------------------
		const bool		bInt	= ch.nType == HS_TMD_TYPE_S32;
		const double	dRaw	= bInt ? static_cast<double>(LIMIT_S32) : -static_cast<double>(FLT_MAX);
		const double	dLimit	= dRaw * fSlope + fOffset;
		// 欠測の値を換算した値。限界はここより実データの側に置く
		const double	dMiss	= (bInt ? static_cast<double>(MISSING_S32) : -static_cast<double>(FLT_MAX)) * fSlope + fOffset;
		// true:実データの端を調べて、限界を寄せる
		const bool		bAdjust	= ch.bConverted && ch.dMin <= ch.dMax && ch.dMin > dRaw;
		info.fMinLimit	= -FLT_MAX;
		info.fMaxLimit	= FLT_MAX;
		if (fSlope > 0.0f)
		{
			info.fMinLimit = UpFloat(dLimit);
			if (bAdjust && !(info.fMinLimit < dLo) && DownFloat(dLo) >= dMiss)
			{
				info.fMinLimit = DownFloat(dLo);
			}
		}
		else
		{
			info.fMaxLimit = -UpFloat(-dLimit);
			if (bAdjust && !(info.fMaxLimit > dHi) && -DownFloat(-dHi) <= dMiss)
			{
				info.fMaxLimit = -DownFloat(-dHi);
			}
		}
		PutNames(info, ch, strSite);
		HsImportPutSjis(info.szUnit, sizeof(info.szUnit), ch.strUnit);
		HsImportMakeupData(info);
		return info;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MakeCalcChannel
	// [機能]	計算して加えたチャンネルの、チャンネル情報を作る
	// [引数]	ch			: チャンネル
	//			out			: 値の最小と最大
	//			strSite		: 観測点名(UTF-8)。空なら付けない
	// [戻値]	チャンネル情報
	// [備考]	float で、欠測は -FLT_MAX。有効範囲の下限は -FLT_MAX(限界の値は有効でない)
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	HSS_TMD_DATAINFO MakeCalcChannel(const Channel& ch, const CalcOutput& out, const CHsString& strSite)
	{
		HSS_TMD_DATAINFO	info	= {};
		const bool			bAny	= out.dMin <= out.dMax;
		SetRange(info, HS_TMD_TYPE_R32, 1.0f, bAny ? out.dMin : 0.0, bAny ? out.dMax : 1.0, ch.nDigit);
		info.fMinLimit	= -FLT_MAX;
		info.fMaxLimit	= FLT_MAX;
		PutNames(info, ch, strSite);
		HsImportPutSjis(info.szUnit, sizeof(info.szUnit), ch.strUnit);
		HsImportMakeupData(info);
		return info;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	PutValue
	// [機能]	値を出力の型で書く
	// [引数]	p		: 書く位置
	//			nType	: HS_TMD_TYPE_S32, R32, R64
	//			d		: 値。S32 と R32 は、その型で表せること
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void PutValue(uint8_t* p, int nType, double d)
	{
		if (nType == HS_TMD_TYPE_S32)
		{
			const int32_t	n	= static_cast<int32_t>(d);
			std::memcpy(p, &n, sizeof(n));
		}
		else if (nType == HS_TMD_TYPE_R32)
		{
			const float	f	= static_cast<float>(d);
			std::memcpy(p, &f, sizeof(f));
		}
		else
		{
			std::memcpy(p, &d, sizeof(d));
		}
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	復号してイメージへ書くときの、全スレッドで共有するもの
	//-----------------------------------------------------------------------------------------------------------------
	struct DecodeJob
	{
		const uint8_t*		pFile		= nullptr;	// ファイルの内容
		const Table*		pTable		= nullptr;	// 値を書く表
		TimeAxis			axis;					// 時間軸
		const Scan*			pScan		= nullptr;	// レコード
		const CHsInt64Array*	panOrder	= nullptr;	// チャンネルごとのレコードの番号
		uint8_t*			pBroken		= nullptr;	// レコードごとの、復号できなければ 1
		const MetaSettings*	pMeta		= nullptr;	// 振り切れの条件
		ClipHint*			pHint		= nullptr;	// レコードごとの、振り切れの手がかり。調べないなら nullptr
		std::atomic<int64_t>	nDone{ 0 };			// 処理の済んだレコードの数
		std::atomic<bool>		bCancel{ false };	// true:中止
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	DecodeChannel
	// [機能]	1チャンネルのレコードを、ファイルの順に復号してイメージへ書く
	// [引数]	job			: 共有するもの
	//			ch			: チャンネル。最小、最大、レコードの数を返す
	//			pValue		: このスレッドの作業領域(SAMPLES_MAX 個)
	//			pProgress	: 進捗の通知先。呼び出し元のスレッドだけ指定し、ほかは nullptr
	//			nBase		: 進捗の、復号の前までの量
	// [戻値]	true:続行、false:中止
	// [備考]	壊れたレコードは何も書かない。重なりは後のレコードの値になる。
	//			点は、次の点の位置の手前まで続ける(最後の点は、その1周期分まで)。共通の時間軸でない表では、
	//			位置の代わりに行を使う。欠測の塊を省く表では、書く行の塊はすべて持っている(SplitSparse)
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool DecodeChannel(DecodeJob& job, Channel& ch, double* pValue, CHsImportProgress* pProgress, int64_t nBase)
	{
		const int64_t	nRecords	= job.pScan->aRec.GetSize();
		const Table&	table		= job.pTable[ch.nGroup];
		const int64_t	nRows		= table.axis.m_nRows;
		for (int64_t i = 0; i < ch.nCount; ++i)
		{
			if (job.bCancel.load(std::memory_order_relaxed))
			{
				return false;
			}
			const Record&	rec		= job.pScan->aRec[(*job.panOrder)[ch.nFirst + i]];
			const bool		bGood	= Decode(rec, job.pFile + rec.nData, pValue);
			if (bGood)
			{
				++ch.nGood;
				if (job.pHint)
				{
					MakeClipHint(*job.pMeta, rec, pValue, job.pHint[(*job.panOrder)[ch.nFirst + i]]);
				}
				const int64_t*	pnChunk	= table.anChunk.IsEmpty() ? nullptr : table.anChunk.GetData();
				int64_t			nBegin	= SampleRow(rec, job.axis, table, 0);
				for (int k = 0; k < rec.nSamples; ++k)
				{
					const double	d		= pValue[k];
					const int64_t	nEnd	= SampleRow(rec, job.axis, table, k + 1);
					if (std::isfinite(d))
					{
						ch.dMin = std::min(ch.dMin, d);
						ch.dMax = std::max(ch.dMax, d);
					}
					const int64_t	nStop	= std::min(nEnd, nRows);
					// 持っている行が並ぶ所ごとに書く。全部の行を持つ表は1回
					for (int64_t s = nBegin; s < nStop; )
					{
						int64_t	nRow	= s;
						int64_t	nRun	= nStop - s;
						if (pnChunk)
						{
							nRow	= pnChunk[s / HS_SPARSE_ROWS] + s % HS_SPARSE_ROWS;
							nRun	= std::min(nRun, HS_SPARSE_ROWS - s % HS_SPARSE_ROWS);
						}
						uint8_t*	p	= table.pData + nRow * table.nStepSize + ch.nOffset;
						for (int64_t i = 0; i < nRun; ++i, p += table.nStepSize)
						{
							PutValue(p, ch.nType, d);
						}
						s += nRun;
					}
					nBegin = nEnd;
				}
			}
			else
			{
				++ch.nBroken;
				job.pBroken[(*job.panOrder)[ch.nFirst + i]] = 1;
			}
			const int64_t	nDone	= job.nDone.fetch_add(1, std::memory_order_relaxed) + 1;
			if (pProgress && !pProgress->Notify(nBase + static_cast<int64_t>(static_cast<double>(nBase)
				* static_cast<double>(nDone) / static_cast<double>(nRecords))))
			{
				job.bCancel.store(true, std::memory_order_relaxed);
				return false;
			}
		}
		return true;
	}

	// 1601/01/01 からの秒を、"年/月/日-時:分:秒" にする
	void FormatSec(int64_t nSec, char* psz, size_t nSize)
	{
		int64_t			nDays	= nSec / DAY_SEC;
		int				nYear	= 1601 + static_cast<int>(nDays / 366);
		while (DaysToYear(nYear + 1) <= nDays)
		{
			++nYear;
		}
		nDays -= DaysToYear(nYear);
		constexpr int	MONTH_DAYS[12]	= { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
		int				nMonth			= 0;
		for (; nMonth < 11; ++nMonth)
		{
			const int	nLen	= MONTH_DAYS[nMonth] + (nMonth == 1 && IsLeap(nYear) ? 1 : 0);
			if (nDays < nLen)
			{
				break;
			}
			nDays -= nLen;
		}
		std::snprintf(psz, nSize, "%04d/%02d/%02d-%02d:%02d:%02d", nYear, nMonth + 1, static_cast<int>(nDays) + 1,
			static_cast<int>(nSec % DAY_SEC / 3600), static_cast<int>(nSec % 3600 / 60), static_cast<int>(nSec % 60));
	}

	// 1601/01/01 からのマイクロ秒(UTC)を、ISO 8601 の形にする
	CHsString IsoTime(int64_t nUs)
	{
		char	sz[64];
		nUs	= std::max<int64_t>(0, nUs);
		FormatSec(nUs / US, sz, sizeof(sz));
		sz[4]	= '-';
		sz[7]	= '-';
		sz[10]	= 'T';
		CHsString	str	= sz;
		str.AppendFormat(".%06d", static_cast<int>(nUs % US));
		return str;
	}

	// 開始日時に足す、UTC との時差 [s]。pszTimeZone がないか読めなければ 0。zone には読んだ時間帯を入れる
	int StartOffsetSec(const TimeAxis& axis, const char* pszTimeZone, HsTimeZone& zone)
	{
		return pszTimeZone && HsParseTimeZone(pszTimeZone, zone) ? HsZoneOffsetSec(zone, axis.nStartUs / US - EPOCH_SEC) : 0;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MakeHeader
	// [機能]	TMD のヘッダーを作る
	// [引数]	axis			: 時間軸
	//			nBroken			: 壊れたレコードの数
	//			nUnsupported	: 非対応の符号化のレコードの数
	//			pszTimeZone		: 開始日時を直す時間帯。nullptr か読めない指定は UTC のまま
	//			pEvent			: 選んだ震源。nullptr はなし
	// [戻値]	ヘッダー
	// [備考]	レコードの時刻は UTC。開始日時は指定の時間帯にする(local は開始の日時の差)。
	//			コメント1には、最初の点の UTC の時刻を秒未満まで書き、直した時間帯を添える
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	HSS_TMD_HEADER MakeHeader(const TimeAxis& axis, int64_t nBroken, int64_t nUnsupported, const char* pszTimeZone,
		const SHsEvent* pEvent = nullptr, const CHsStringArray* pastrClip = nullptr)
	{
		HSS_TMD_HEADER	header	= HsImportNewHeader();
		header.cSmpRateType	= HS_TMD_TIME_SEC;
		header.fSmpRate		= HsImportFloat(axis.dRate);
		// 開始の時間帯との差-----------------------------------------------------------------------
		HsTimeZone	zone;
		const int	nOffset	= StartOffsetSec(axis, pszTimeZone, zone);
		char	sz[128];
		FormatSec(std::max<int64_t>(0, axis.nStartUs / US + nOffset), sz, sizeof(sz));
		HsImportPut(header.szTime, sz);
		HsImportPut(header.szDeviceName, "miniSEED");
		// コメント---------------------------------------------------------------------------------
		const int64_t	nUs		= std::max<int64_t>(0, axis.nDataUs);
		char			szStart[128];
		FormatSec(nUs / US, sz, sizeof(sz));
		std::snprintf(szStart, sizeof(szStart), "開始 %s.%06d (UTC)", sz, static_cast<int>(nUs % US));
		if (nOffset != 0)
		{
			const size_t	nLen	= std::strlen(szStart);
			std::snprintf(szStart + nLen, sizeof(szStart) - nLen, " 時刻は%c%02d:%02d%s", nOffset < 0 ? '-' : '+',
				std::abs(nOffset) / 3600, std::abs(nOffset) / 60 % 60, zone.bLocal ? " (local)" : "");
		}
		HsImportPut(header.szzComment[0], szStart);
		int	nLine	= 1;
		if (nBroken > 0)
		{
			std::snprintf(sz, sizeof(sz), "壊れたレコード %lld個", static_cast<long long>(nBroken));
			HsImportPut(header.szzComment[nLine++], sz);
		}
		if (nUnsupported > 0)
		{
			std::snprintf(sz, sizeof(sz), "非対応の符号化のレコード %lld個", static_cast<long long>(nUnsupported));
			HsImportPut(header.szzComment[nLine++], sz);
		}
		// 震源。前の行で欄が埋まっていれば書かない
		if (pEvent && nLine < 4)
		{
			CHsString	str	= "震源";
			if (std::isfinite(pEvent->dMag))
			{
				str.AppendFormat(" M%.1f", pEvent->dMag);
			}
			if (!pEvent->strName.IsEmpty())
			{
				str += " " + pEvent->strName;
			}
			HsImportPut(header.szzComment[nLine++], str);
		}
		// 振り切れ。欄に入らない名前は「ほか」にする
		if (pastrClip && !pastrClip->IsEmpty() && nLine < 4)
		{
			CHsString	str;
			str.Format("振り切れ %lldチャンネル:", static_cast<long long>(pastrClip->GetSize()));
			const int	nRoom	= static_cast<int>(sizeof(header.szzComment[0])) - 8;
			for (int64_t i = 0; i < pastrClip->GetSize(); ++i)
			{
				const CHsString	strNext	= str + (i == 0 ? " " : ", ") + (*pastrClip)[i];
				if (CHsConv::Utf8ToSjis(strNext).GetLength() > nRoom)
				{
					str += " ほか";
					break;
				}
				str = strNext;
			}
			HsImportPut(header.szzComment[nLine], str);
		}
		return header;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ReadFile
	// [機能]	先頭のレコードを調べて、miniSEED 2 ならファイル全体を読む
	// [引数]	pszUtf8Path	: ファイルのパス(UTF-8)
	//			abFile		: 内容の出力先
	// [戻値]	読込みの結果。先頭がデータレコードでなければ Unsupported
	// [備考]	ほかの形式のファイルは、先頭の PROBE_SIZE byte までしか読まない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	EHsImportResult ReadFile(const char* pszUtf8Path, CHsByteArray& abFile)
	{
		CHsFile	file;
		if (!file.OpenRead(pszUtf8Path))
		{
			return EHsImportResult::OpenError;
		}
		const int64_t	nSize	= file.GetSize();
		if (nSize < 0)
		{
			return EHsImportResult::ReadError;
		}
		if (nSize < HEADER_LEN)
		{
			return EHsImportResult::Unsupported;
		}
		const int64_t	nProbe	= std::min(nSize, PROBE_SIZE);
		if (!abFile.SetSize(nProbe))
		{
			return EHsImportResult::NoMemory;
		}
		if (file.Read(abFile.GetData(), nProbe) != nProbe)
		{
			return EHsImportResult::ReadError;
		}
		RecordHeader	h;
		if (!ParseHeader(abFile.GetData(), nProbe, h))
		{
			return EHsImportResult::Unsupported;
		}
		if (!abFile.SetSize(nSize))
		{
			return EHsImportResult::NoMemory;
		}
		if (nSize > nProbe && file.Read(abFile.GetData() + nProbe, nSize - nProbe) != nSize - nProbe)
		{
			return EHsImportResult::ReadError;
		}
		return EHsImportResult::Ok;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsReadMSEEDThreads
// [機能]	miniSEED 2 を読み、TMDイメージにする
// [引数]	pszUtf8Path	: データファイルのパス(UTF-8)
//			image		: 出力先
//			pProgress	: 進捗の通知先
//			pszCfgDir	: MSEED.cfg を探すフォルダー
//			nThreads	: 復号に使うスレッド数。0 以下は自動
//			pszTimeZone	: 開始日時を直す時間帯。nullptr は UTC のまま
//			bSparse		: false:欠測の塊を省かない
// [戻値]	読込みの結果
// [備考]	結果はスレッド数によらない。進捗の通知は呼び出し元のスレッドで行う
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsImportResult HsReadMSEEDThreads(const char* pszUtf8Path, CHsTmdImage& image, IHsProgress* pProgress,
	const char* pszCfgDir, int nThreads, const char* pszTimeZone, bool bSparse)
{
	// ファイルと cfg を読む========================================================================
	CHsByteArray	abFile;
	EHsImportResult	eResult	= ReadFile(pszUtf8Path, abFile);
	if (eResult != EHsImportResult::Ok)
	{
		return eResult;
	}
	Settings	settings;
	eResult = LoadSettings(pszUtf8Path, pszCfgDir, settings);
	if (eResult != EHsImportResult::Ok)
	{
		return eResult;
	}
	// 1回目。ヘッダーだけを調べて配置を決める======================================================
	// 進捗の全体は、調べる分と復号する分で、ファイルの大きさの2倍。計算があれば、その分を足して3倍
	const int64_t		nPhases	= settings.meta.IsCalc() ? 3 : 2;
	CHsImportProgress	progress(pProgress, abFile.GetSize() * nPhases);
	Scan				scan;
	eResult = ScanRecords(abFile, settings, progress, scan);
	if (eResult != EHsImportResult::Ok)
	{
		return eResult;
	}
	if (scan.aRec.IsEmpty())
	{
		return scan.nBroken > 0 ? EHsImportResult::Corrupt : EHsImportResult::Unsupported;
	}
	CHsInt64Array	anOrder;
	TimeAxis		axis;
	eResult = MakeAxis(scan, anOrder, axis);
	if (eResult != EHsImportResult::Ok)
	{
		return eResult;
	}
	// チャンネルごとの周波数と最初の点の時刻、データの最後の点の時刻
	const int64_t	nSources	= scan.aCh.GetSize();		// ファイルのチャンネルの数
	int64_t			nLastUs		= axis.nDataUs;
	for (int64_t i = 0; i < scan.aRec.GetSize(); ++i)
	{
		const Record&	rec	= scan.aRec[i];
		Channel&		ch	= scan.aCh[rec.nCh];
		ch.nTimeUs	= ch.dRate == 0.0 ? rec.nTimeUs : std::min(ch.nTimeUs, rec.nTimeUs);
		ch.dRate	= std::max(ch.dRate, rec.dRate);
		nLastUs		= std::max(nLastUs, rec.nTimeUs
			+ static_cast<int64_t>(static_cast<double>(rec.nSamples - 1) * static_cast<double>(US) / rec.dRate));
	}

	// 表と震源を調べて、換算を決める---------------------------------------------------------------
	CHsArray<SHsChannelQuery>	aQuery;
	CHsInt64Array				anMeta;		// チャンネルごとの、調べた内容の番号
	if (!anMeta.SetSize(nSources))
	{
		return EHsImportResult::NoMemory;
	}
	for (int64_t c = 0; c < nSources; ++c)
	{
		const Channel&	ch	= scan.aCh[c];
		if (ch.nCount == 0)
		{
			continue;
		}
		SHsChannelQuery	query;
		query.strNetwork	= ch.strId.GetField('.', 0);
		query.strStation	= ch.strStation;
		query.strLocation	= ch.strId.GetField('.', 2);
		query.strChannel	= ch.strId.GetField('.', 3);
		query.nTimeUs		= ch.nTimeUs;
		anMeta[c]			= aQuery.Add(query);
		if (anMeta[c] < 0)
		{
			return EHsImportResult::NoMemory;
		}
	}
	Meta	meta;
	if (!LoadMeta(settings.meta, pszUtf8Path, pszCfgDir, aQuery, axis.nDataUs, nLastUs, nThreads, meta))
	{
		return EHsImportResult::NoMemory;
	}
	for (int64_t c = 0; c < nSources; ++c)
	{
		if (scan.aCh[c].nCount > 0)
		{
			SetConversion(scan.aCh[c], settings, meta.aCh[anMeta[c]]);
		}
	}

	// 表に分けて、チャンネルの型と行の中の位置を決める---------------------------------------------
	CHsArray<Table>	aTable;
	eResult = MakeTables(scan, anOrder, axis, aTable);
	if (eResult != EHsImportResult::Ok)
	{
		return eResult;
	}
	for (int64_t c = 0; c < scan.aCh.GetSize(); ++c)
	{
		Channel&	ch	= scan.aCh[c];
		ch.nType	= ch.nKind == KIND_INT ? HS_TMD_TYPE_S32 : ch.nKind == KIND_FLOAT ? HS_TMD_TYPE_R32 : HS_TMD_TYPE_R64;
	}
	// 計算して加えるチャンネル。型の決まったチャンネルの後ろに足す
	SourceData	source;
	source.pFile	= abFile.GetData();
	source.pScan	= &scan;
	source.panOrder	= &anOrder;
	source.axis		= axis;
	CHsMseedCalc	calc;
	if (settings.meta.IsCalc() && !calc.Plan(settings.meta, source, scan))
	{
		return EHsImportResult::NoMemory;
	}
	// 長い欠測があれば、欠測の塊を省く表にする
	if (bSparse)
	{
		eResult = SplitSparse(scan, anOrder, axis, calc, source, aTable);
		if (eResult != EHsImportResult::Ok)
		{
			return eResult;
		}
	}
	const bool	bGrouped	= aTable.GetSize() > 1 || !aTable[0].abHeld.IsEmpty();
	int64_t		nChannels	= 0;
	int64_t		nStepSize	= 0;		// 全部の表の1行の幅の合計
	for (int64_t c = 0; c < scan.aCh.GetSize(); ++c)
	{
		Channel&	ch	= scan.aCh[c];
		if (!ch.IsOut())
		{
			continue;
		}
		Table&	table	= aTable[ch.nGroup];
		ch.nOffset		= table.nStepSize;
		table.nStepSize	+= WidthOf(ch.nType);
		++table.dwColumns;
		nStepSize	+= WidthOf(ch.nType);
		++nChannels;
	}
	// 大きさは確保の前に調べる。実際に持つ大きさ(表の合計)を上限と比べる----------------------------
	const int64_t	nMaxSize	= settings.nMaxSizeMB * 1024 * 1024;
	const int64_t	nInfoSize	= nChannels * static_cast<int64_t>(sizeof(HSS_TMD_DATAINFO));
	if (nStepSize > static_cast<int64_t>(UINT32_MAX) || nInfoSize > nMaxSize)
	{
		return EHsImportResult::Corrupt;
	}
	int64_t	nHeldSize	= 0;		// 読み込んだ後に持つ大きさ
	int64_t	nDataSize	= 0;		// イメージの行の大きさ
	for (int64_t t = 0; t < aTable.GetSize(); ++t)
	{
		Table&			table	= aTable[t];
		const bool		bHeld	= !table.abHeld.IsEmpty();		// true:欠測の塊を省く
		table.nStored	= bHeld ? table.nStored : table.axis.m_nRows;
		const int64_t	nRows	= table.nStored + (bHeld ? HS_SPARSE_ROWS : 0);
		if (nRows > (nMaxSize - nInfoSize - nHeldSize) / table.nStepSize)
		{
			return EHsImportResult::Corrupt;
		}
		nHeldSize	+= nRows * table.nStepSize;
		nDataSize	+= table.nStored * table.nStepSize;
	}
	// 同じ時刻を何度も書き直すファイルは、処理が終わらなくなるので扱わない
	double	dWrite	= 0.0;
	for (int64_t i = 0; i < scan.aRec.GetSize(); ++i)
	{
		const Record&	rec	= scan.aRec[i];
		dWrite += GridPos(rec, axis, rec.nSamples) - GridPos(rec, axis, 0);
	}
	if (dWrite > 16.0 * static_cast<double>(axis.nSteps) * static_cast<double>(nChannels - calc.GetCount()) + 1.0e6)
	{
		return EHsImportResult::Corrupt;
	}

	// 欠測の1行------------------------------------------------------------------------------------
	for (int64_t t = 0; t < aTable.GetSize(); ++t)
	{
		if (!aTable[t].abBlank.SetSize(aTable[t].nStepSize))
		{
			return EHsImportResult::NoMemory;
		}
	}
	for (int64_t c = 0; c < scan.aCh.GetSize(); ++c)
	{
		const Channel&	ch	= scan.aCh[c];
		if (ch.IsOut())
		{
			PutValue(aTable[ch.nGroup].abBlank.GetData() + ch.nOffset, ch.nType,
				ch.nType == HS_TMD_TYPE_S32 ? static_cast<double>(MISSING_S32) : -static_cast<double>(FLT_MAX));
		}
	}
	// 出力イメージの確保===========================================================================
	const HSS_TMD_HEADER	header	= MakeHeader(axis, 0, 0, pszTimeZone);
	if (!image.Create(header, nChannels))
	{
		return EHsImportResult::NoMemory;
	}
	uint8_t*	pData	= nullptr;
	if (bGrouped)
	{
		// グループ表と、グループの順の列の表---------------------------------------------------
		CHsArray<HsTmdImageGroup>	aGroup;
		CHsByteArray				abWidth;
		CHsDWordArray				adwChannel;
		if (!aGroup.SetSize(aTable.GetSize()) || !abWidth.SetSize(nChannels) || !adwChannel.SetSize(nChannels))
		{
			return EHsImportResult::NoMemory;
		}
		CHsInt64Array	anColumn;		// グループごとの、次の列の番号
		if (!anColumn.SetSize(aTable.GetSize()))
		{
			return EHsImportResult::NoMemory;
		}
		// 周波数が1つなら、グループの時間軸はヘッダーと同じ値(float)にする
		bool	bOneRate	= true;
		for (int64_t t = 0; t < aTable.GetSize(); ++t)
		{
			bOneRate = bOneRate && aTable[t].bCommon;
		}
		int64_t	nColumn	= 0;
		for (int64_t t = 0; t < aTable.GetSize(); ++t)
		{
			const Table&		table	= aTable[t];
			HsTmdImageGroup&	group	= aGroup[t];
			group.dSmpRate		= table.axis.m_dSmpRate;
			group.nRateType		= table.axis.m_nRateType;
			group.nStartOffset	= table.axis.m_nStartOffset;
			group.nRows			= table.axis.m_nRows;
			group.dwColumns		= table.dwColumns;
			group.dwStepSize	= static_cast<uint32_t>(table.nStepSize);
			if (!table.abHeld.IsEmpty())
			{
				group.abHeld	= table.abHeld;
				group.abBlank	= table.abBlank;
			}
			group.dSmpRate		= bOneRate ? static_cast<double>(header.fSmpRate) : group.dSmpRate;
			anColumn[t]			= nColumn;
			nColumn				+= table.dwColumns;
		}
		uint32_t	dwCh	= 0;
		for (int64_t c = 0; c < scan.aCh.GetSize(); ++c)
		{
			const Channel&	ch	= scan.aCh[c];
			if (ch.IsOut())
			{
				const int64_t	n	= anColumn[ch.nGroup]++;
				abWidth[n]		= static_cast<uint8_t>(WidthOf(ch.nType));
				adwChannel[n]	= dwCh++;
			}
		}
		pData = image.AddGroups(aGroup, abWidth, adwChannel);
	}
	else
	{
		pData = image.AddData(nDataSize);
	}
	if (!pData)
	{
		return EHsImportResult::NoMemory;
	}
	// 全部の点を欠測の値にする---------------------------------------------------------------------
	const int	nUse	= HsPickThreads(nThreads, axis.nSteps * nChannels, SAMPLES_PER_THREAD);
	for (int64_t t = 0; t < aTable.GetSize(); ++t)
	{
		Table&	table	= aTable[t];
		table.pData	= pData;
		pData		+= table.nStored * table.nStepSize;
		FillBlank(table, table.abBlank.GetData(), nUse);
	}

	// 2回目。チャンネルごとに復号して書く==========================================================
	CHsDoubleArray	adValue;
	if (!adValue.SetSize(static_cast<int64_t>(nUse) * SAMPLES_MAX))
	{
		return EHsImportResult::NoMemory;
	}
	CHsByteArray	abBroken;		// レコードごとの、復号できなければ 1
	if (!abBroken.SetSize(scan.aRec.GetSize()))
	{
		return EHsImportResult::NoMemory;
	}
	DecodeJob	job;
	job.pBroken		= abBroken.GetData();
	CHsArray<ClipHint>	aHint;		// レコードごとの、振り切れの手がかり
	if (settings.meta.bClip)
	{
		if (!aHint.SetSize(scan.aRec.GetSize()))
		{
			return EHsImportResult::NoMemory;
		}
		job.pMeta	= &settings.meta;
		job.pHint	= aHint.GetData();
	}
	job.pFile		= abFile.GetData();
	job.pTable		= aTable.GetData();
	job.axis		= axis;
	job.pScan		= &scan;
	job.panOrder	= &anOrder;
	Channel*		pCh		= scan.aCh.GetData();
	double*			pValue	= adValue.GetData();
	const int64_t	nBase	= abFile.GetSize();
	const bool		bDone	= HsParallelInvoke(scan.aCh.GetSize(), nUse, [&](int64_t c, int nThread)
	{
		return DecodeChannel(job, pCh[c], pValue + static_cast<int64_t>(nThread) * SAMPLES_MAX,
			nThread == 0 ? &progress : nullptr, nBase);
	});
	if (!bDone || !progress.Notify(nBase * 2))
	{
		return EHsImportResult::Canceled;
	}
	// 基線の補正と、読込時の計算。復号できないレコードがあれば、その点は使わない
	for (int64_t i = 0; i < abBroken.GetSize() && !source.pBroken; ++i)
	{
		source.pBroken = abBroken[i] ? abBroken.GetData() : nullptr;
	}
	CHsArray<ClipInfo>	aClip;
	if (settings.meta.bClip && !DetectClip(settings.meta, source, scan.aCh, aHint, nUse, aClip))
	{
		return EHsImportResult::NoMemory;
	}
	if (settings.meta.bBaseline && !ApplyBaseline(settings.meta, source, scan.aCh, nUse))
	{
		return EHsImportResult::NoMemory;
	}
	if (calc.GetCount() > 0)
	{
		eResult = calc.Execute(source, aTable.GetData(), scan.aCh, nThreads, pProgress, nBase * 2, nBase, nBase * nPhases);
		if (eResult != EHsImportResult::Ok)
		{
			return eResult;
		}
	}
	if (settings.meta.IsCalc() && !progress.Notify(nBase * 3))
	{
		return EHsImportResult::Canceled;
	}

	// チャンネル情報とヘッダーの確定===============================================================
	HsTimeZone	zone;
	meta.nOffsetMin = StartOffsetSec(axis, pszTimeZone, zone) / 60;
	int64_t	nGood	= 0;
	int64_t	nBroken	= scan.nBroken;
	int64_t	nCh		= 0;
	CHsStringArray	astrClip;		// 振り切れのあるチャンネル
	for (int64_t c = 0; c < scan.aCh.GetSize(); ++c)
	{
		const Channel&	ch	= scan.aCh[c];
		nGood	+= ch.nGood;
		nBroken	+= ch.nBroken;
		if (!ch.IsOut())
		{
			continue;
		}
		// チャンネル情報と拡張情報。計算したチャンネルは、元のチャンネルの内容を使う
		const CalcOutput*	pOutput	= ch.nCalc >= 0 ? &calc.GetOutput(ch.nCalc) : nullptr;
		const ChannelInfo&	info	= meta.aCh[anMeta[pOutput ? pOutput->nSrc : c]];
		const CHsString		strSite	= info.station.bFound ? info.station.strName : CHsString();
		CHsExtInfo			ext;
		AddPlaceExt(meta, info, ext);
		if (!pOutput)
		{
			AddSensorExt(info, ext);
			AddSensExt(info, ext);
			image.SetChannel(nCh, MakeChannel(ch, strSite));
		}
		else
		{
			if (pOutput->eKind == CALC_ACC || pOutput->eKind == CALC_DISP)
			{
				AddSensorExt(info, ext);
			}
			if (pOutput->eKind == CALC_INTENSITY && pOutput->dJma > -DBL_MAX)
			{
				ext.SetReal("jma_int", HsRoundIntensity(pOutput->dJma));
			}
			image.SetChannel(nCh, MakeCalcChannel(ch, *pOutput, strSite));
		}
		// 振り切れ。計算したチャンネルは、元のチャンネルの合計と、一番早い時刻
		ClipInfo	clip;
		for (int i = 0; i < (pOutput ? 3 : 1) && !aClip.IsEmpty(); ++i)
		{
			const int64_t	nSrc	= pOutput ? pOutput->anSrc[i] : c;
			if (nSrc < 0 || aClip[nSrc].nCount == 0)
			{
				continue;
			}
			clip.nFirstUs	= clip.nCount == 0 ? aClip[nSrc].nFirstUs : std::min(clip.nFirstUs, aClip[nSrc].nFirstUs);
			clip.nCount		+= aClip[nSrc].nCount;
		}
		if (clip.nCount > 0)
		{
			ext.SetInt("clip_n", clip.nCount);
			ext.SetText("clip_time", IsoTime(clip.nFirstUs).GetData());
			if (!pOutput && astrClip.Add(ch.strId) < 0)
			{
				return EHsImportResult::NoMemory;
			}
		}
		if (!ext.IsEmpty() && !image.SetExt(nCh, ext))
		{
			return EHsImportResult::NoMemory;
		}
		++nCh;
	}
	if (nGood == 0)
	{
		return EHsImportResult::Corrupt;
	}
	HSS_TMD_HEADER	done	= MakeHeader(axis, nBroken, scan.nUnsupported, pszTimeZone,
		meta.bEvent ? &meta.event : nullptr, &astrClip);
	done.nType		= bGrouped ? HS_TMD_COMPRESS_GROUPS : HS_TMD_COMPRESS_NONE;
	done.dwStepSize	= static_cast<uint32_t>(nStepSize);
	done.dwStepNum	= static_cast<uint32_t>(axis.nSteps);
	// 引き伸ばした大きさ(参考の値で、読込みには使わない)
	const uint64_t	qwFull	= static_cast<uint64_t>(axis.nSteps) * static_cast<uint64_t>(nStepSize);
	done.dwDataSize	= qwFull <= UINT32_MAX ? static_cast<uint32_t>(qwFull) : 0;
	image.SetHeader(done);
	return EHsImportResult::Ok;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsReadMSEED
// [機能]	miniSEED 2 を読み、TMDイメージにする
// [引数]	pszUtf8Path	: データファイルのパス(UTF-8)
//			image		: 出力先
//			pProgress	: 進捗の通知先
//			pszCfgDir	: MSEED.cfg を探すフォルダー
// [戻値]	読込みの結果
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsImportResult HsReadMSEED(const char* pszUtf8Path, CHsTmdImage& image, IHsProgress* pProgress, const char* pszCfgDir)
{
	return HsReadMSEEDThreads(pszUtf8Path, image, pProgress, pszCfgDir, 0);
}
