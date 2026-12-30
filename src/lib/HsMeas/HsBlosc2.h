#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsBlosc2.h
//	目的		:	TMD のデータ部の BLOSC2 による圧縮と展開(試作)。構造は HsTmdFormat.h
//	作成		:	2026/12/28	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include "lib/HsMeas/HsTmdFormat.h"
#include "lib/HsMisc/HsProgress.h"
#include "lib/base/HsArray.h"
#include "lib/base/HsFile.h"

//---------------------------------------------------------------------------------------------------------------------
//	目的:	圧縮の前の差分の選び方。値は HsTmdFormat.h の HS_TMD_FILTER_xxx
//---------------------------------------------------------------------------------------------------------------------
enum class EHsBlosc2Delta
{
	Auto,			// 圧縮せずに見積もって1つを選ぶ
	Best,			// 3つを圧縮して最小を使う。同じなら番号の小さい方
	Off,			// 差分にしない
	First,			// 1次差分
	Second,			// 2次差分
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	圧縮と展開の結果
//---------------------------------------------------------------------------------------------------------------------
enum class EHsBlosc2Result
{
	Ok,				// 成功
	Canceled,		// 利用者が中止した
	NoMemory,		// メモリ不足、圧縮器の失敗
	IoError,		// ファイルの読み書きの失敗
	Corrupt,		// 内容が壊れている
	Unsupported,	// 新しい形式で、この版では扱えない
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	圧縮と展開の指定
//---------------------------------------------------------------------------------------------------------------------
struct HsBlosc2Option
{
	int				nThreads	= 0;						// スレッド数。0 は論理コア数
	EHsBlosc2Delta	eDelta		= EHsBlosc2Delta::Auto;		// 差分の選び方。圧縮だけで使う
	double*			pdCodecSec	= nullptr;					// 圧縮か展開にかかった時間 [秒] の出力先。ファイルの読み書きは含まない
	bool			bVersion1	= false;					// 試験用。true:データ部を版1で書く。圧縮だけで使う
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	圧縮する元のデータ。列は、1ステップの中の1つのデータ(1, 2, 4, 8 byte)
//---------------------------------------------------------------------------------------------------------------------
struct HsBlosc2Source
{
	const uint8_t*	pTop			= nullptr;	// 最初に保存するステップの先頭
	int64_t			nStride			= 0;		// 次に保存するステップまでの大きさ [byte]
	int64_t			nRows			= 0;		// 保存するステップ数(疎なグループでは、持っている行数)
	const uint8_t*	pucHeld			= nullptr;	// 疎なグループ: 塊ごとに持つなら 1。密なら nullptr
	int64_t			nLogicalRows	= 0;		// 疎なグループ: 欠測も含む行数
	const uint8_t*	pBlank			= nullptr;	// 疎なグループ: 欠測の1行。列の位置は pdwOffset
	const uint32_t*	pdwOffset		= nullptr;	// 列ごとの、ステップ内の位置 [byte]
	const uint32_t*	pdwWidth		= nullptr;	// 列ごとの幅 [byte]
	const uint8_t*	pucValidBits	= nullptr;	// 列ごとの有効ビット数。nullptr は全部 0(不明)
	const uint32_t*	pdwChannel		= nullptr;	// 列ごとの、最初のチャンネルの番号。nullptr は全部 0(グループが1つのとき)
	int64_t			nColumns		= 0;		// 列の数
	double			dSmpRate		= 0.0;		// このグループのサンプリングの値(1つならファイルヘッダーの値)
	int8_t			cSmpRateType	= 0;		// このグループの時間の単位
	int64_t			nStartOffset	= 0;		// 開始日時からのずれ [ns](1つなら 0)
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	読込みで照合する、ファイルヘッダーの値
//---------------------------------------------------------------------------------------------------------------------
struct HsBlosc2FileHeader
{
	uint32_t	dwStepSize		= 0;		// 1ステップの大きさ [byte]
	int64_t		nSteps			= 0;		// ステップ数
	float		fSmpRate		= 0.0f;		// サンプリングの値
	int8_t		cSmpRateType	= 0;		// 時間の単位
	uint16_t	wVersion		= HS_TMD_BLOCK_VERSION2;	// データ部の版。違う版は Corrupt
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	展開した、2つ以上あるグループの1つ
//---------------------------------------------------------------------------------------------------------------------
struct HsBlosc2Group
{
	double			dSmpRate		= 0.0;		// サンプリングの値
	int				nRateType		= 0;		// 時間の単位
	int64_t			nStartOffset	= 0;		// 開始日時からのずれ [ns]
	int64_t			nRows			= 0;		// ファイルに書かれた行数
	int64_t			nReadRows		= 0;		// 読めた行数。ファイルが途中で切れていれば少ない
	uint32_t		dwStepSize		= 0;		// 1行の大きさ [byte]
	int64_t			nColumns		= 0;		// 列の数
	bool			bSparse			= false;	// true:疎なグループ
	CHsByteArray	abHeld;						// 疎: nReadRows の塊ごとに持つなら 1
	CHsByteArray	abBlank;					// 疎: 欠測の1行
	CHsByteArray	abData;						// nReadRows × dwStepSize byte。疎なら持っている行だけ
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	グループ1つの疎の表
//---------------------------------------------------------------------------------------------------------------------
struct HsBlockSparse
{
	bool			bSparse			= false;	// true:疎なグループ
	int64_t			nStored			= 0;		// 持っている行数(密なら全部の行数)
	CHsByteArray	abHeld;						// 塊ごとに持つなら 1
	CHsByteArray	abBlank;					// 欠測の1行
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	展開の結果
//---------------------------------------------------------------------------------------------------------------------
struct HsBlosc2Data
{
	CHsByteArray	abData;			// 展開後のデータ(グループが1つのとき)
	int64_t			nSteps	= 0;	// 読めたステップ数。ファイルが途中で切れていれば、ヘッダーの値より少ない(同上)
	CHsByteArray	abWidth;		// 列ごとの幅 [byte]。全グループの列をグループの順に並べる
	CHsByteArray	abValidBits;	// 列ごとの有効ビット数
	CHsArray<HsBlosc2Group>	aGroup;	// グループが2つ以上か疎なとき。密な1つなら空
	CHsDWordArray	adwChannel;		// グループが2つ以上のときの、列ごとの最初のチャンネルの番号
};

//	データ部の先頭の構造体を調べる(識別の文字、版、大きさ、グループと列の数)。索引の数と CRC は呼び出し側で調べる
EHsBlosc2Result	HsBlockCheckHeader(const HSS_TMD_BLOCK_HEADER& header);

//	グループ表と列の表(pTables から続けて dwGroups 個と dwColumns 個)を調べて、aGroup と adwWidth、data の
//	abWidth、abValidBits、adwChannel(グループが2つ以上のとき)に入れる。expect はファイルヘッダーの値
//	pSparse は疎の表(header.qwSparseSize byte。版1は 0)で、aSparse にグループごとの内容を入れる
EHsBlosc2Result	HsBlockReadTables(const HSS_TMD_BLOCK_HEADER& header, const uint8_t* pTables, const uint8_t* pSparse,
					const HsBlosc2FileHeader& expect, CHsArray<HSS_TMD_BLOCK_GROUP>& aGroup, CHsDWordArray& adwWidth,
					CHsArray<HsBlockSparse>& aSparse, HsBlosc2Data& data);

//	file の現在位置にデータ部(版2)を書く。pSource は nGroups 個のグループ。出力はスレッド数によらず同じ
EHsBlosc2Result	HsBlosc2Write(CHsFile& file, const HsBlosc2Source* pSource, int nGroups, const HsBlosc2Option& option,
					IHsProgress* pProgress);

//	file の現在位置のデータ部(大きさ nPartSize)を読む。header はファイルヘッダーの値。
//	グループが2つ以上のときの、周波数、ずれ、行が覆う範囲の確認は呼び出し側で行う
EHsBlosc2Result	HsBlosc2Read(CHsFile& file, int64_t nPartSize, const HsBlosc2FileHeader& header, const HsBlosc2Option& option,
					HsBlosc2Data& data, IHsProgress* pProgress);
