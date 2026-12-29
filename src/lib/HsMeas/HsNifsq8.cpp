//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsNifsq8.cpp
//	目的		:	NIFSQ8圧縮と復号
//	原典		:	NIFSqueeze Library 2.02
//					This is free software.	Feel free to modify/redistribute it.
//					Copyright (c) 1997-1998 Haruhiko Okumura <okumura@matsusaka-u.ac.jp>
//	作成		:	2026/12/22	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "lib/HsMeas/HsNifsq8.h"

#include <new>

namespace
{
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	圧縮ヘッダーの値と、読込の単位
	//-----------------------------------------------------------------------------------------------------------------
	constexpr uint16_t	MAGIC0			= 0xE0E1;		// マジックの1語目
	constexpr uint16_t	MAGIC1			= 0x0A00;		// マジックの2語目
	constexpr uint16_t	METHOD			= 8;			// 圧縮方式の番号
	constexpr int64_t	IO_SIZE			= 64 * 1024;	// 読込バッファーの大きさ [byte]

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	履歴の和の大きさから木の番号を決めるしきい値
	//			原典の threshold[] を履歴長の単位に切り上げた値
	//-----------------------------------------------------------------------------------------------------------------
	constexpr uint32_t	THRESHOLD[33]	=
	{
		0u, 14u, 23u, 38u, 61u, 76u, 100u, 164u,
		204u, 302u, 398u, 452u, 609u, 795u, 911u, 1217u,
		1585u, 1821u, 2433u, 3170u, 3642u, 4866u, 6817u, 9731u,
		13634u, 19462u, 27267u, 38922u, 54499u, 77221u, 103706u, 154499u,
		207726u,
	};

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	木の番号と差分のビット数から符号長を引く表
	//-----------------------------------------------------------------------------------------------------------------
	constexpr uint8_t	CODELEN[32][16]	=
	{
		{ 1,2,3,4,6,7,8,8,8,8,8,8,8,8,8,8 },
		{ 2,1,3,4,6,7,8,8,8,8,8,8,8,8,8,8 },
		{ 2,2,2,3,4,6,7,7,8,8,8,8,8,8,8,8 },
		{ 3,2,2,2,4,6,7,7,8,8,8,8,8,8,8,8 },
		{ 4,2,2,2,3,6,7,7,8,8,8,8,8,8,8,8 },
		{ 3,3,2,2,3,4,6,6,8,8,8,8,8,8,8,8 },
		{ 4,3,3,2,2,3,6,6,8,8,8,8,8,8,8,8 },
		{ 4,4,3,2,2,3,4,5,8,8,8,8,8,8,8,8 },
		{ 6,4,3,3,2,2,3,6,8,8,8,8,8,8,8,8 },
		{ 5,4,4,3,2,2,3,4,8,8,8,8,8,8,8,8 },
		{ 5,4,4,3,3,2,2,4,8,8,8,8,8,8,8,8 },
		{ 6,5,5,3,3,2,2,3,6,7,8,8,8,8,8,8 },
		{ 6,6,4,4,3,2,2,3,4,7,8,8,8,8,8,8 },
		{ 6,6,4,4,3,3,2,2,4,7,8,8,8,8,8,8 },
		{ 7,6,5,5,3,3,2,2,3,6,8,8,8,8,8,8 },
		{ 7,6,6,4,4,3,2,2,3,4,8,8,8,8,8,8 },
		{ 8,6,6,4,4,3,3,2,2,4,7,8,8,8,8,8 },
		{ 8,7,6,5,5,3,3,2,2,3,6,8,8,8,8,8 },
		{ 8,7,6,6,4,4,3,2,2,3,4,8,8,8,8,8 },
		{ 8,8,6,6,4,4,3,3,2,2,4,7,8,8,8,8 },
		{ 8,8,7,6,5,5,3,3,2,2,3,6,8,8,8,8 },
		{ 8,8,7,6,6,4,4,3,2,2,3,4,8,8,8,8 },
		{ 8,8,8,7,6,5,5,3,3,2,2,3,6,8,8,8 },
		{ 8,8,8,7,6,6,4,4,3,2,2,3,4,8,8,8 },
		{ 8,8,8,8,7,6,5,5,3,3,2,2,3,6,8,8 },
		{ 8,8,8,8,7,6,6,4,4,3,2,2,3,4,8,8 },
		{ 8,8,8,8,8,7,6,5,5,3,3,2,2,3,6,8 },
		{ 8,8,8,8,8,7,6,6,4,4,3,2,2,3,4,8 },
		{ 8,8,8,8,8,8,7,6,5,5,3,3,2,2,3,6 },
		{ 8,8,8,8,8,8,7,6,6,4,4,3,2,2,3,4 },
		{ 8,8,8,8,8,8,8,8,6,6,4,3,3,2,2,3 },
		{ 8,8,8,8,8,8,8,8,7,7,6,4,3,2,2,2 },
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SwapBytes
	// [機能]	語の上位と下位の byte を入れ替える
	// [引数]	w	: 元の語
	// [戻値]	入れ替えた語
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	uint16_t SwapBytes(uint16_t w)
	{
		return static_cast<uint16_t>((w << 8) | (w >> 8));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Abs16
	// [機能]	16bit の差分(65536 を法とする値)の絶対値を求める
	// [引数]	w	: 差分
	// [戻値]	絶対値。0x8000 は 0x8000
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	uint16_t Abs16(uint16_t w)
	{
		return (w & 0x8000) ? static_cast<uint16_t>(0u - w) : w;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsNifsq8Decoder::MakeTable
// [機能]	先頭8bitから差分のビット数を引く表を、木ごとに作る
// [引数]	なし
// [戻値]	なし
// [備考]	符号は短い順に割り当てる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsNifsq8Decoder::MakeTable()
{
	for (int k = 0; k < 32; ++k)
	{
		int	nCode	= 0;
		for (int nLen = 1; nLen <= 8; ++nLen)
		{
			// 短い符号長から順に、該当するビット数を表に並べる-------------------------------------
			for (int b = 0; b < 16; ++b)
			{
				if (CODELEN[k][b] == nLen)
				{
					for (const int nEnd = nCode + (0x100 >> nLen); nCode < nEnd && nCode < 256; ++nCode)
					{
						m_aucTable[k][nCode] = static_cast<uint8_t>(b);
					}
				}
			}
		}
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsNifsq8Decoder::ReadWord
// [機能]	ファイルから1語を読む
// [引数]	wWord	: 読んだ語の出力先
// [戻値]	true:成功、false:残りが2byte未満
// [備考]	末尾の端数1byteは語の下位側なので、使えるビットはない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsNifsq8Decoder::ReadWord(uint16_t& wWord)
{
	// バッファーの残りが2byte未満なら、端数を先頭へ移して読み足す----------------------------------
	if (m_nIoSize - m_nIoPos < 2)
	{
		const int64_t	nRest	= m_nIoSize - m_nIoPos;
		uint8_t*		pBuf	= m_abIo.GetData();
		if (nRest > 0)
		{
			pBuf[0] = pBuf[m_nIoPos];
		}
		m_nIoPos	= 0;
		m_nIoSize	= nRest + m_pFile->Read(pBuf + nRest, IO_SIZE - nRest);
		if (m_nIoSize < 2)
		{
			return false;
		}
	}
	// 下位の byte を先にして語を作る---------------------------------------------------------------
	const uint8_t*	p	= m_abIo.GetData() + m_nIoPos;
	wWord		= static_cast<uint16_t>(p[0] | (p[1] << 8));
	m_nIoPos	+= 2;
	if (m_bSwap)
	{
		wWord = SwapBytes(wWord);
	}
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsNifsq8Decoder::Need
// [機能]	ビットバッファーに nBits 以上がたまるまで語を読み足す
// [引数]	nBits	: 必要な bit 数
// [戻値]	なし
// [備考]	足りなくても失敗にしない。実際に使う長さは Dump() で確かめる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsNifsq8Decoder::Need(int nBits)
{
	uint16_t	wWord	= 0;
	while (m_nBitCnt < nBits && ReadWord(wWord))
	{
		m_dwBitBuf	|= static_cast<uint32_t>(wWord) << (16 - m_nBitCnt);
		m_nBitCnt	+= 16;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsNifsq8Decoder::Dump
// [機能]	ビットバッファーの上位 nBits を読み捨てる
// [引数]	nBits	: 捨てる bit 数
// [戻値]	true:成功、false:残りが足りない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsNifsq8Decoder::Dump(int nBits)
{
	if (nBits > m_nBitCnt)
	{
		return false;
	}
	m_dwBitBuf	<<= nBits;
	m_nBitCnt	-= nBits;
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsNifsq8Decoder::Get
// [機能]	nBits を読み出して取り除く
// [引数]	nBits	: 読む bit 数
//			dwValue	: 読んだ値の出力先
// [戻値]	true:成功、false:残りが足りない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsNifsq8Decoder::Get(int nBits, uint32_t& dwValue)
{
	Need(nBits);
	dwValue = Peek(nBits);
	return Dump(nBits);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsNifsq8Decoder::Open
// [機能]	圧縮ヘッダーを読んで、復号の準備をする
// [引数]	file	: 圧縮ヘッダーの位置にあるファイル。復号が終わるまで開いておく
// [戻値]	Step:成功、Exhausted:データ不足、FormatError:ヘッダーが正しくない
// [備考]	確保の失敗は std::bad_alloc
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsDecodeResult CHsNifsq8Decoder::Open(CHsFile& file)
{
	// 状態の初期化=================================================================================
	m_pFile		= &file;
	m_nIoSize	= 0;
	m_nIoPos	= 0;
	m_bSwap		= false;
	m_dwBitBuf	= 0;
	m_nBitCnt	= 0;
	m_nWords	= 0;
	m_nStep		= 0;
	m_bEnd		= false;
	if (!m_abIo.SetSize(IO_SIZE))
	{
		throw std::bad_alloc();
	}

	// ヘッダーの読込と確認=========================================================================
	// マジックの2語、圧縮方式、語数の4語
	uint16_t	awHeader[4]	= {};
	for (uint16_t& wWord : awHeader)
	{
		if (!ReadWord(wWord))
		{
			return EHsDecodeResult::Exhausted;
		}
		// マジックが逆順なら、以降の語はすべて入れ替える
		if (&wWord == &awHeader[1] && awHeader[0] == SwapBytes(MAGIC0) && awHeader[1] == SwapBytes(MAGIC1))
		{
			m_bSwap		= true;
			awHeader[0]	= MAGIC0;
			awHeader[1]	= MAGIC1;
		}
	}
	if (awHeader[0] != MAGIC0 || awHeader[1] != MAGIC1 || awHeader[2] != METHOD || awHeader[3] == 0)
	{
		return EHsDecodeResult::FormatError;
	}

	// チャンネルごとの状態と表の用意===============================================================
	if (!m_aChannel.SetSize(awHeader[3]))
	{
		throw std::bad_alloc();
	}
	m_aChannel.ZeroInit();
	for (int64_t i = 0; i < m_aChannel.GetSize(); ++i)
	{
		m_aChannel[i].ucPrevTree = 31;
	}
	MakeTable();
	m_nWords = awHeader[3];
	return EHsDecodeResult::Step;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsNifsq8Decoder::DecodeStep
// [機能]	1ステップを復号する
// [引数]	pWords	: 出力先。GetWordCount() 語の領域が必要
// [戻値]	Step:復号した、End:終端符号、Exhausted:データ不足、FormatError:形式が正しくない
// [備考]	Step 以外のときの pWords の内容は使わない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsDecodeResult CHsNifsq8Decoder::DecodeStep(uint16_t* pWords)
{
	if (m_nWords <= 0 || !pWords)
	{
		return EHsDecodeResult::FormatError;
	}
	if (m_bEnd)
	{
		return EHsDecodeResult::End;
	}

	// 全チャンネルの復号===========================================================================
	const int	nHist		= static_cast<int>(m_nStep % HISTLEN);
	CHANNEL*	pChannel	= m_aChannel.GetData();
	for (int i = 0; i < m_nWords; ++i)
	{
		CHANNEL&	ch		= pChannel[i];
		// 次数と、木を選ぶ大きさ z-----------------------------------------------------------------
		// 直近の差分の和が最も小さい次数で符号化されている
		const int	nOrder	= ch.dwSum[0] <= ch.dwSum[1] ? 0 : (ch.dwSum[1] <= ch.dwSum[2] ? 1 : 2);
		uint32_t	z		= ch.dwSum[nOrder];
		// 始めの HISTLEN ステップは、たまった数で換算する
		if (m_nStep <= HISTLEN)
		{
			z = m_nStep > 1 ? (z * HISTLEN) / static_cast<uint32_t>(m_nStep - 1) : THRESHOLD[32];
		}

		// 差分 d の復号----------------------------------------------------------------------------
		uint32_t	d		= 0;		// 下位16bitが差分
		bool		bEndCode	= false;
		// z が小さいときは、木を使う符号
		if (z < THRESHOLD[32])
		{
			// 前の木から、z に合う木を探す
			int	k	= ch.ucPrevTree;
			if (z < THRESHOLD[k])
			{
				while (z < THRESHOLD[--k])
				{
				}
			}
			else
			{
				while (z >= THRESHOLD[k + 1])
				{
					++k;
				}
			}
			ch.ucPrevTree = static_cast<uint8_t>(k);

			// 符号から差分のビット数を引く---------------------------------------------------------
			Need(8);
			const int	b	= m_aucTable[k][Peek(8)];
			if (!Dump(CODELEN[k][b]))
			{
				return EHsDecodeResult::Exhausted;
			}
			// ビット数が 0 なら差分は 0
			if (b != 0)
			{
				const uint32_t	dwMask	= 1u << (b - 1);
				uint32_t		dwExtra	= 0;
				if (!Get(b, d))
				{
					return EHsDecodeResult::Exhausted;
				}
				if (d & dwMask)			// 最上位が1なら負
				{
					const bool	bExtend	= d == 32767;
					d = 0u - d;
					if (bExtend)
					{
						if (!Get(1, dwExtra))
						{
							return EHsDecodeResult::Exhausted;
						}
						d -= dwExtra;
					}
				}
				else
				{
					d |= dwMask;
					if (d == 32767)
					{
						if (!Get(1, dwExtra))
						{
							return EHsDecodeResult::Exhausted;
						}
						bEndCode = dwExtra != 0;
					}
				}
			}
		}
		else
		{
			// z が大きいときは、16bit をそのまま読む
			if (!Get(16, d))
			{
				return EHsDecodeResult::Exhausted;
			}
			if (d == 0x8000)
			{
				uint32_t	dwExtra	= 0;
				if (!Get(1, dwExtra))
				{
					return EHsDecodeResult::Exhausted;
				}
				bEndCode = dwExtra != 0;
			}
			ch.ucPrevTree = 31;
		}
		// 終端符号の判定===========================================================================
		if (bEndCode)
		{
			// 終端符号はステップの区切りにだけ書かれる
			if (i != 0)
			{
				return EHsDecodeResult::FormatError;
			}
			m_bEnd = true;
			return EHsDecodeResult::End;
		}

		// 次数に応じて 1～3次の差分を組み立てる----------------------------------------------------
		const uint16_t	v	= static_cast<uint16_t>(d);
		uint16_t		d1, d2, d3;
		if (nOrder == 0)
		{
			d1 = v;
			d2 = static_cast<uint16_t>(d1 - ch.wPrevDiff1);
			d3 = static_cast<uint16_t>(d2 - ch.wPrevDiff2);
		}
		else if (nOrder == 1)
		{
			d2 = v;
			d1 = static_cast<uint16_t>(d2 + ch.wPrevDiff1);
			d3 = static_cast<uint16_t>(d2 - ch.wPrevDiff2);
		}
		else
		{
			d3 = v;
			d2 = static_cast<uint16_t>(d3 + ch.wPrevDiff2);
			d1 = static_cast<uint16_t>(d2 + ch.wPrevDiff1);
		}
		// 前の値に1次差分を足して値にする----------------------------------------------------------
		pWords[i] = static_cast<uint16_t>(ch.wPrevData + d1);
		ch.wPrevData = pWords[i];
		if (m_nStep == 0)
		{
			d1 = d2 = d3 = 0;
		}
		ch.wPrevDiff1 = d1;
		ch.wPrevDiff2 = d2;

		// 絶対値の履歴と合計を更新する-------------------------------------------------------------
		const uint16_t	awAbs[3]	= { Abs16(d1), Abs16(d2), Abs16(d3) };
		for (int n = 0; n < 3; ++n)
		{
			ch.dwSum[n]			+= static_cast<uint32_t>(awAbs[n]) - ch.wHist[n][nHist];
			ch.wHist[n][nHist]	= awAbs[n];
		}
	}
	++m_nStep;
	return EHsDecodeResult::Step;
}

namespace
{
	// 書込バッファーの大きさ [語]
	constexpr int64_t	ENCODE_IO_WORDS	= 0x8000;

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SelectOrder
	// [機能]	履歴から使う次数と、その大きさを求める。復号と同じ規則
	// [引数]	ch		: チャンネルの状態
	//			nStep	: 今のステップ番号
	//			nOrder	: 次数(0～2 が 1～3次差分)の出力先
	// [戻値]	木を選ぶ大きさ
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	template <class CHANNEL>
	uint32_t SelectOrder(const CHANNEL& ch, int64_t nStep, int& nOrder)
	{
		nOrder = ch.dwSum[0] <= ch.dwSum[1] ? 0 : (ch.dwSum[1] <= ch.dwSum[2] ? 1 : 2);
		uint32_t	z	= ch.dwSum[nOrder];
		if (nStep <= 16)
		{
			z = nStep > 1 ? (z * 16) / static_cast<uint32_t>(nStep - 1) : THRESHOLD[32];
		}
		return z;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	BitLength
	// [機能]	差分の絶対値の bit 数を求める
	// [引数]	d	: 差分
	// [戻値]	bit 数。0 なら 0、-32768 は 15
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int BitLength(int16_t d)
	{
		int	n	= d < 0 ? -d : d;
		int	nBits	= 0;
		for (; n > 0 && nBits < 15; n >>= 1)
		{
			++nBits;
		}
		return nBits;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsNifsq8Encoder::Open
// [機能]	圧縮の準備をして、ファイルの現在位置に圧縮ヘッダーから書き始める
// [引数]	file	: 書き込むファイル
//			nWords	: 1ステップの語数。1～MAX_WORDS
// [戻値]	true:成功、false:語数が範囲外、または書込み失敗
// [備考]	確保の失敗は std::bad_alloc
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsNifsq8Encoder::Open(CHsFile& file, int nWords)
{
	// 状態の初期化とバッファーの確保===============================================================
	m_pFile		= &file;
	m_nIoPos	= 0;
	m_nBitCnt	= 16;
	m_nStep		= 0;
	m_bError	= false;
	m_nWords	= 0;
	if (nWords <= 0 || nWords > MAX_WORDS)
	{
		return false;
	}
	if (!m_awIo.SetSize(ENCODE_IO_WORDS) || !m_aChannel.SetSize(nWords))
	{
		throw std::bad_alloc();
	}
	m_awIo.ZeroInit();
	m_aChannel.ZeroInit();
	for (int64_t i = 0; i < m_aChannel.GetSize(); ++i)
	{
		m_aChannel[i].ucPrevTree = 31;
	}
	// 符号の表の作成===============================================================================
	// 符号は短い順に割り当てる
	for (int k = 0; k < 32; ++k)
	{
		int	nCode	= 0;
		for (int nLen = 1; nLen <= 8; ++nLen)
		{
			for (int b = 0; b < 16; ++b)
			{
				if (CODELEN[k][b] == nLen)
				{
					m_aucCode[k][b] = static_cast<uint8_t>(nCode >> (8 - nLen));
					nCode += 0x100 >> nLen;
				}
			}
		}
	}
	// ヘッダーの出力===============================================================================
	m_nWords = nWords;
	PutBits(16, MAGIC0);
	PutBits(16, MAGIC1);
	PutBits(16, METHOD);
	PutBits(16, static_cast<uint32_t>(nWords));
	return !m_bError;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsNifsq8Encoder::PutBits
// [機能]	値の下位 nBits を出力する。16bitの語の上位から詰める
// [引数]	nBits	: bit 数。1～16
//			dwValue	: 出力する値
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsNifsq8Encoder::PutBits(int nBits, uint32_t dwValue)
{
	uint16_t*	pIo	= m_awIo.GetData();
	// 今の語に入りきらない分は上位だけを書いて、次の語へ進む---------------------------------------
	if (nBits >= m_nBitCnt)
	{
		pIo[m_nIoPos] = static_cast<uint16_t>(pIo[m_nIoPos] | (dwValue >> (nBits - m_nBitCnt)));
		if (++m_nIoPos >= ENCODE_IO_WORDS)
		{
			Flush();
		}
		m_nBitCnt += 16;
	}
	m_nBitCnt -= nBits;
	pIo[m_nIoPos] = static_cast<uint16_t>(pIo[m_nIoPos] | (dwValue << m_nBitCnt));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsNifsq8Encoder::Flush
// [機能]	書込バッファーの先頭から今の位置の手前までをファイルに書き、バッファーを空にする
// [引数]	なし
// [戻値]	なし
// [備考]	失敗は m_bError に残す
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsNifsq8Encoder::Flush()
{
	const int64_t	nSize	= m_nIoPos * 2;
	if (m_pFile->Write(m_awIo.GetData(), nSize) != nSize)
	{
		m_bError = true;
	}
	m_awIo.ZeroInit();
	m_nIoPos = 0;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsNifsq8Encoder::EncodeStep
// [機能]	1ステップを圧縮して出力する
// [引数]	pWords	: 入力の語。m_nWords 語
// [戻値]	true:成功、false:未準備、または書込み失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsNifsq8Encoder::EncodeStep(const uint16_t* pWords)
{
	if (m_nWords <= 0 || !pWords)
	{
		return false;
	}
	// 全チャンネルの圧縮===========================================================================
	const int	nHist		= static_cast<int>(m_nStep % HISTLEN);
	CHANNEL*	pChannel	= m_aChannel.GetData();
	for (int i = 0; i < m_nWords; ++i)
	{
		CHANNEL&	ch	= pChannel[i];
		// 1～3次の差分-----------------------------------------------------------------------------
		// 差分は 65536 を法とする
		uint16_t	d1	= static_cast<uint16_t>(pWords[i] - ch.wPrevData);
		uint16_t	d2	= static_cast<uint16_t>(d1 - ch.wPrevDiff1);
		uint16_t	d3	= static_cast<uint16_t>(d2 - ch.wPrevDiff2);
		ch.wPrevDiff1 = d1;
		ch.wPrevDiff2 = d2;

		// 次数と木を選ぶ大きさは、今の差分を履歴に入れる前の値で決める
		int				nOrder	= 0;
		const uint32_t	z		= SelectOrder(ch, m_nStep, nOrder);
		const int16_t	d		= static_cast<int16_t>(nOrder == 0 ? d1 : (nOrder == 1 ? d2 : d3));
		if (m_nStep == 0)
		{
			d1 = d2 = d3 = ch.wPrevDiff1 = ch.wPrevDiff2 = 0;
		}

		// z が小さいときは、木を使う符号-----------------------------------------------------------
		if (z < THRESHOLD[32])
		{
			int	k	= ch.ucPrevTree;
			if (z < THRESHOLD[k])
			{
				while (z < THRESHOLD[--k])
				{
				}
			}
			else
			{
				while (z >= THRESHOLD[k + 1])
				{
					++k;
				}
			}
			ch.ucPrevTree = static_cast<uint8_t>(k);

			// 差分のビット数の符号に続けて、値を出力する-------------------------------------------
			const int	b	= BitLength(d);
			PutBits(CODELEN[k][b], m_aucCode[k][b]);
			if (b != 0)
			{
				// 正の値は最上位の 1 を省く
				if (d >= 0)
				{
					PutBits(b, static_cast<uint32_t>(d) & ((1u << (b - 1)) - 1));
					if (d == 32767)
					{
						PutBits(1, 0);
					}
				}
				// 負の値は絶対値を出力する
				else if (d > -32767)
				{
					PutBits(b, static_cast<uint32_t>(-d) & ((1u << b) - 1));
				}
				// -32767 と -32768 は 16bit で区別する
				else
				{
					PutBits(16, d == -32767 ? 0xFFFEu : 0xFFFFu);
				}
			}
		}
		else
		{
			// z が大きいときは、16bit をそのまま出力する
			PutBits(16, static_cast<uint16_t>(d));
			if (d == -32768)
			{
				PutBits(1, 0);
			}
			ch.ucPrevTree = 31;
		}

		// 絶対値の履歴と合計を更新する-------------------------------------------------------------
		const uint16_t	awAbs[3]	= { Abs16(d1), Abs16(d2), Abs16(d3) };
		for (int n = 0; n < 3; ++n)
		{
			ch.dwSum[n]			+= static_cast<uint32_t>(awAbs[n]) - ch.wHist[n][nHist];
			ch.wHist[n][nHist]	= awAbs[n];
		}
		ch.wPrevData = pWords[i];
	}
	++m_nStep;
	return !m_bError;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsNifsq8Encoder::Close
// [機能]	終端符号を書いて、残りを出力する
// [引数]	なし
// [戻値]	true:成功、false:未準備、または書込み失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsNifsq8Encoder::Close()
{
	if (m_nWords <= 0)
	{
		return false;
	}
	// 終端符号=====================================================================================
	// 終端符号は先頭チャンネルの状態で書く
	const CHANNEL&	ch		= m_aChannel[0];
	int				nOrder	= 0;
	const uint32_t	z		= SelectOrder(ch, m_nStep, nOrder);
	if (z < THRESHOLD[32])
	{
		int	k	= 31;
		while (z < THRESHOLD[k])
		{
			--k;
		}
		PutBits(CODELEN[k][15], m_aucCode[k][15]);
		PutBits(16, 0x7FFF);
	}
	else
	{
		PutBits(16, 0x8000);
		PutBits(1, 1);
	}
	// 語の端数を 0 で埋めて書き出す================================================================
	if (m_nBitCnt != 16)
	{
		PutBits(m_nBitCnt, 0);
	}
	Flush();
	m_nWords = 0;
	return !m_bError;
}
