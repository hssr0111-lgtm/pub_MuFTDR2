#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsNifsq8.h
//	目的		:	NIFSQ8圧縮と復号
//	原典		:	NIFSqueeze Library 2.02
//					a fast, delayless data compression library for multichannel 16-bit signals.
//					This is free software.	Feel free to modify/redistribute it.
//					Copyright (c) 1997-1998 Haruhiko Okumura <okumura@matsusaka-u.ac.jp>
//					Matsusaka University, 1846 Kubo-cho, Matsusaka, 515-8511 Japan
//	作成		:	2026/12/22	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include "lib/base/HsArray.h"
#include "lib/base/HsFile.h"

//---------------------------------------------------------------------------------------------------------------------
//	目的:	1ステップの復号の結果
//---------------------------------------------------------------------------------------------------------------------
enum class EHsDecodeResult
{
	Step,				// 1ステップ復号できた
	End,				// 正規の終端符号
	Exhausted,			// 終端符号の前にデータが尽きた
	FormatError,		// ヘッダーや符号が正しくない
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsNifsq8Decoderクラスの宣言、NIFSQ8 圧縮データを1ステップずつ復号する
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsNifsq8Decoder
{
public:
	// file の現在位置にある圧縮ヘッダーを読む。file は復号が終わるまで開いておく。
	// 確保の失敗は std::bad_alloc
	EHsDecodeResult		Open(CHsFile& file);		// 成功は Step
	int					GetWordCount() const			{ return m_nWords;	}	// 1ステップの語数
	// pWords には GetWordCount() 語の領域が必要。Step 以外のときの内容は使わない
	EHsDecodeResult		DecodeStep(uint16_t* pWords);

private:
	static constexpr int	HISTLEN		= 16;	// 絶対値の履歴の長さ [ステップ]

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	1チャンネル分の復号の状態
	//-----------------------------------------------------------------------------------------------------------------
	struct CHANNEL
	{
		uint32_t	dwSum[3];				// 1～3次差分の絶対値の、履歴内の合計
		uint16_t	wHist[3][HISTLEN];		// 1～3次差分の絶対値の履歴
		uint16_t	wPrevData;				// 前のステップの値
		uint16_t	wPrevDiff1;				// 差分は 65536 を法とする値
		uint16_t	wPrevDiff2;				// 前のステップの2次差分
		uint8_t		ucPrevTree;				// 前に使った木の番号
	};

	void		MakeTable();														// 復号の表を作る
	bool		ReadWord(uint16_t& wWord);											// 1語を読む
	void		Need(int nBits);													// ビットバッファーに nBits 以上を用意する
	uint32_t	Peek(int nBits) const			{ return m_dwBitBuf >> (32 - nBits);	}	// nBits は 1～16
	bool		Dump(int nBits);															// nBits を読み捨てる
	bool		Get(int nBits, uint32_t& dwValue);											// nBits を取り出す

	CHsFile*			m_pFile		= nullptr;	// 読み込むファイル
	CHsByteArray		m_abIo;					// 読込バッファー
	int64_t				m_nIoSize	= 0;		// 読込バッファー内の有効な大きさ [byte]
	int64_t				m_nIoPos	= 0;		// 読込バッファー内の次の位置 [byte]
	bool				m_bSwap		= false;	// true:語の上下の byte を入れ替える
	uint32_t			m_dwBitBuf	= 0;		// 上位から詰める。未使用の下位は0
	int					m_nBitCnt	= 0;			// ビットバッファー内の未使用の bit 数
	int					m_nWords	= 0;			// 1ステップの語数
	int64_t				m_nStep		= 0;			// 復号したステップ数
	bool				m_bEnd		= false;		// true:終端符号を読んだ
	CHsArray<CHANNEL>	m_aChannel;					// チャンネルごとの状態
	uint8_t				m_aucTable[32][256]	= {};	// 木の番号と先頭8bitから差分のbit数を引く表
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsNifsq8Encoderクラスの宣言、NIFSQ8 の圧縮
// [備考]	出力は旧版(NIFSqueeze 2.02 の変更版)とbyte単位で同じ
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsNifsq8Encoder
{
public:
	static constexpr int	MAX_WORDS	= 2048;		// 1ステップの語数の上限(旧版と同じ)

	// file の現在位置に圧縮ヘッダーから書く。nWords は 1～MAX_WORDS。確保の失敗は std::bad_alloc
	bool	Open(CHsFile& file, int nWords);
	// pWords は nWords 語。書込みに失敗したら false
	bool	EncodeStep(const uint16_t* pWords);
	// 終端符号を書いて残りを出力する
	bool	Close();

private:
	static constexpr int	HISTLEN		= 16;	// 絶対値の履歴の長さ [ステップ]

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	1チャンネル分の圧縮の状態
	//-----------------------------------------------------------------------------------------------------------------
	struct CHANNEL
	{
		uint32_t	dwSum[3];			// 1～3次差分の絶対値の、履歴内の合計
		uint16_t	wHist[3][HISTLEN];	// 1～3次差分の絶対値の履歴
		uint16_t	wPrevData;			// 前のステップの値
		uint16_t	wPrevDiff1;			// 前のステップの1次差分
		uint16_t	wPrevDiff2;			// 前のステップの2次差分
		uint8_t		ucPrevTree;			// 前に使った木の番号
	};

	void	PutBits(int nBits, uint32_t dwValue);		// nBits は 1～16
	void	Flush();									// バッファーをファイルに書き出す

	CHsFile*			m_pFile		= nullptr;	// 書き込むファイル
	CHsWordArray		m_awIo;					// 書込バッファー
	int64_t				m_nIoPos	= 0;		// 書込み中の語の位置
	int					m_nBitCnt	= 16;		// 書込み中の語の空きbit数
	int					m_nWords	= 0;			// 1ステップの語数
	int64_t				m_nStep		= 0;			// 圧縮したステップ数
	bool				m_bError	= false;		// true:書込みに失敗した
	CHsArray<CHANNEL>	m_aChannel;					// チャンネルごとの状態
	uint8_t				m_aucCode[32][16]	= {};	// 木の番号と差分のbit数から符号を引く表
};
