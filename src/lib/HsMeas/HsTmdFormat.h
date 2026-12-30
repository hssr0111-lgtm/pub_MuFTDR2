#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsTmdFormat.h
//	目的		:	TMDファイルの構造。1byte詰め、リトルエンディアン
//	作成		:	2026/12/22	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#pragma pack(push, 1)

//---------------------------------------------------------------------------------------------------------------------
//	目的:	TMD のファイルヘッダー
//			ファイルの構造は [HSS_TMD_HEADER][HSS_TMD_DATAINFO × dwChNum][データ]
//---------------------------------------------------------------------------------------------------------------------
struct HSS_TMD_HEADER
{
	char		szMagic[8];				// マジック
	int32_t		nType;					// EHsTmdCompress
	float		fSmpRate;				// サンプリング周波数
	int8_t		cSmpRateType;			// HS_TMD_TIME_xxx
	uint32_t	dwChNum;				// 接点も1本ずつ数える
	uint32_t	dwStepNum;				// ステップ数
	uint32_t	dwStepSize;				// 1ステップの大きさ [byte]
	uint32_t	dwDataSize;				// 0や誤った値のファイルがあるので読込みには使わない
	char		szTime[20];				// YYYY/MM/DD-hh:mm:ss
	char		szDeviceName[65];		// 計測装置名
	char		szzComment[4][129];		// コメント4行
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	TMD の1チャンネル分のデータ情報
//---------------------------------------------------------------------------------------------------------------------
struct HSS_TMD_DATAINFO
{
	char		szDeviceName[33];		// 装置名
	char		szTagName[33];			// タグ名
	char		szDataName[65];			// データ名
	char		szUnit[17];				// 単位
	char		szMeasUnit[9];			// 計測単位
	char		szReserve1[41];			// 予約領域
	int8_t		cDataType;				// HS_TMD_TYPE_xxx
	float		fSlope;					// 記録値に掛ける傾き
	float		fOffset;				// 記録値の換算の切片
	float		fMin;					// 計測の下限
	float		fMax;					// 計測の上限
	float		fZero;					// 工学値の下限
	float		fFull;					// 工学値の上限
	int8_t		cDigit;					// -1で指定なし
	float		fDelay;					// 遅れ時間
	float		fFilter;				// フィルター
	float		fMinLimit;				// 有効範囲の下限
	float		fMaxLimit;				// 有効範囲の上限
	char		szReserve2[20];			// 予約領域
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	BLOSC2 用のファイルヘッダー(TMD_MK3)。文字列は UTF-8
//			ファイルの構造は [HSS_TMD3_HEADER][HSS_TMD3_CHANNEL × dwChNum][データ部]。
//			wHeaderSize と wChannelSize がこの構造体より大きければ、余りは読み飛ばす(欄は後ろに足す)。
//			意味が変わるときは wVersion を上げる
//---------------------------------------------------------------------------------------------------------------------
struct HSS_TMD3_HEADER
{
	char		szMagic[8];				// "TMD_MK3"
	uint16_t	wVersion;				// HS_TMD3_VERSION
	uint16_t	wHeaderSize;			// この構造体の大きさ
	uint16_t	wChannelSize;			// チャンネルの構造体の大きさ
	uint16_t	wReserved;				// 0
	int32_t		nCompress;				// HS_TMD_COMPRESS_BLOSC2 だけ
	uint32_t	dwChNum;				// 接点も1本ずつ数える
	uint64_t	qwSteps;				// ステップ数
	double		dSmpRate;				// サンプリングの値(単位は cSmpRateType)
	int8_t		cSmpRateType;			// HS_TMD_TIME_xxx
	uint8_t		ucReserved[7];			// 0
	uint64_t	qwStepSize;				// 全部の列の幅の合計 [byte]
	char		szTime[32];				// YYYY/MM/DD-hh:mm:ss
	char		szDeviceName[256];		// 計測装置名
	char		szzComment[4][512];		// コメント4行
	uint32_t	dwReserved[41];			// 0
	uint32_t	dwCrc32;				// この欄を 0 とした、ヘッダーとチャンネル全部の CRC-32
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	TMD_MK3 の1チャンネル分のデータ情報。数値の欄と予約領域は HSS_TMD_DATAINFO と同じ
//---------------------------------------------------------------------------------------------------------------------
struct HSS_TMD3_CHANNEL
{
	char		szDeviceName[128];		// 装置名
	char		szTagName[128];			// タグ名
	char		szDataName[256];		// データ名
	char		szUnit[64];				// 単位
	char		szMeasUnit[32];			// 計測単位
	char		szReserve1[41];			// 予約領域
	int8_t		cDataType;				// HS_TMD_TYPE_xxx
	float		fSlope;					// 記録値に掛ける傾き
	float		fOffset;				// 記録値の換算の切片
	float		fMin;					// 計測の下限
	float		fMax;					// 計測の上限
	float		fZero;					// 工学値の下限
	float		fFull;					// 工学値の上限
	int8_t		cDigit;					// -1で指定なし
	float		fDelay;					// 遅れ時間
	float		fFilter;				// フィルター
	float		fMinLimit;				// 有効範囲の下限
	float		fMaxLimit;				// 有効範囲の上限
	char		szReserve2[20];			// 予約領域
	uint8_t		ucReserved[57];			// 0
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	BLOSC2 で圧縮したデータ部の先頭(試作)
//			データ部は [HSS_TMD_BLOCK_HEADER][HSS_TMD_BLOCK_GROUP × dwGroups][HSS_TMD_BLOCK_COLUMN × dwColumns]
//			[HSS_TMD_BLOCK_INDEX × dwIndexCount][圧縮データ]。
//			グループは周期と開始の位相が同じチャンネルの集まり。列は1ステップ内の1つのデータ(1, 2, 4, 8 byte。
//			接点の組は1列)で、グループの順に並べる。圧縮の単位は行ブロック × 列で、索引と圧縮データは
//			グループ、行ブロック、列の順に隙間なく並ぶ。
//			グループが2つ以上のときは、ヘッダーのサンプリングの値が一番高い周波数のグループの値、ステップ数は
//			その時間軸の値、dwStepSize は全列の幅の合計。行と位置の対応は HsDataGroup.h。
//			版は、TMD_MK1 と TMD_MK2 のファイルとグループのイメージが1、TMD_MK3 のファイルが2。
//			版2は、索引の前に疎の表(大きさ qwSparseSize)を持つ。版2の構造体の大きさが、ここの定義より
//			大きければ、余りは読み飛ばす
//---------------------------------------------------------------------------------------------------------------------
struct HSS_TMD_BLOCK_HEADER
{
	char		szMagic[4];				// "HSB2"
	uint16_t	wVersion;				// HS_TMD_BLOCK_VERSION1 か VERSION2
	uint16_t	wHeaderSize;			// この構造体の大きさ
	uint32_t	dwGroups;				// グループの数
	uint32_t	dwColumns;				// 全グループの列の数
	uint32_t	dwIndexCount;			// 索引の項目の数
	uint32_t	dwCrc32;				// この欄を 0 とした、この構造体から索引の終わりまでの CRC-32
	// 以下は版2だけ。版1は全部 0
	uint16_t	wGroupSize;				// グループの構造体の大きさ
	uint16_t	wColumnSize;			// 列の構造体の大きさ
	uint16_t	wIndexSize;				// 索引の構造体の大きさ
	uint16_t	wReserved;				// 0
	uint64_t	qwSparseSize;			// 疎の表の大きさ [byte]。版1は 0
	uint32_t	dwSparseRows;			// 塊の行数 HS_TMD_SPARSE_ROWS
	uint32_t	dwReserved[5];			// 0
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	BLOSC2 のデータ部の、時間軸のグループ
//---------------------------------------------------------------------------------------------------------------------
struct HSS_TMD_BLOCK_GROUP
{
	uint64_t	qwSteps;				// ステップ数
	int64_t		nStartOffset;			// ファイルの開始日時からのずれ [ns]
	double		dSmpRate;				// サンプリングの値(単位は cSmpRateType)
	int8_t		cSmpRateType;			// HS_TMD_TIME_xxx
	uint8_t		ucSparse;				// 疎なグループは 1
	uint8_t		ucReserved[2];			// 0
	uint32_t	dwColumns;				// このグループの列の数
	uint32_t	dwStepSize;				// このグループの列の幅の合計 [byte]
	uint32_t	dwBlockRows;			// 行ブロックの行数。最後のブロックは端数
	uint32_t	dwChunks;				// 疎なグループの、持っている塊の数。疎でなければ 0
	uint32_t	dwReserved[5];			// 0
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	BLOSC2 のデータ部の列
//---------------------------------------------------------------------------------------------------------------------
struct HSS_TMD_BLOCK_COLUMN
{
	uint8_t		ucWidth;				// 幅 [byte]。1, 2, 4, 8
	uint8_t		ucValidBits;			// 有効ビット数。0 は不明
	uint16_t	wGroup;					// グループの番号
	uint32_t	dwReserved;				// グループが2つ以上なら、この列の最初のチャンネルの番号。1つなら 0
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	BLOSC2 の圧縮データ1つ分の索引
//---------------------------------------------------------------------------------------------------------------------
struct HSS_TMD_BLOCK_INDEX
{
	uint64_t	qwOffset;				// データ部の先頭からの位置 [byte]
	uint32_t	dwSize;					// 圧縮後の大きさ [byte]
	uint32_t	dwCrc32;				// 圧縮データの CRC-32
	uint8_t		ucFilter;				// 前処理 HS_TMD_FILTER_xxx
	uint8_t		ucReserved[7];			// 0
};
#pragma pack(pop)

// ファイル上の大きさと一致することを確かめる
static_assert(sizeof(HSS_TMD_HEADER) == 634);
static_assert(sizeof(HSS_TMD_DATAINFO) == 260);
static_assert(sizeof(HSS_TMD3_HEADER) == 2560);
static_assert(sizeof(HSS_TMD3_CHANNEL) == 768);
static_assert(sizeof(HSS_TMD_BLOCK_HEADER) == 64);
static_assert(sizeof(HSS_TMD_BLOCK_GROUP) == 64);
static_assert(sizeof(HSS_TMD_BLOCK_COLUMN) == 8);
static_assert(sizeof(HSS_TMD_BLOCK_INDEX) == 24);

//---------------------------------------------------------------------------------------------------------------------
//	目的:	BLOSC2 のデータ部の定数
//---------------------------------------------------------------------------------------------------------------------
inline constexpr char		HS_TMD_BLOCK_MAGIC[]	= "HSB2";		// 先頭4文字
inline constexpr uint16_t	HS_TMD_BLOCK_VERSION1	= 1;			// TMD_MK1、TMD_MK2 とグループのイメージ
inline constexpr uint16_t	HS_TMD_BLOCK_VERSION2	= 2;			// TMD_MK3
inline constexpr uint32_t	HS_TMD_SPARSE_ROWS		= 4096;			// 版2の塊の行数
inline constexpr uint32_t	HS_TMD_BLOCK_ROWS		= 65536;		// 保存に使う行ブロックの行数の上限
inline constexpr uint32_t	HS_TMD_BLOCK_ROWS_MIN	= 1024;			// 大きいステップで行数を減らすときの下限
inline constexpr uint32_t	HS_TMD_BLOCK_ROWS_MAX	= 1048576;		// 読込みで受け付ける上限

//---------------------------------------------------------------------------------------------------------------------
//	目的:	HSS_TMD_BLOCK_INDEX の ucFilter の値(圧縮の前の処理)
//			差分は幅と同じ大きさの整数で 2^n を法にし、結果をジグザグ (d<<1) ^ (d>>(n-1)) にする。
//			行ブロックの先頭の、前の値は 0
//---------------------------------------------------------------------------------------------------------------------
inline constexpr uint8_t	HS_TMD_FILTER_NONE		= 0;			// 元の値のまま
inline constexpr uint8_t	HS_TMD_FILTER_DELTA1	= 1;			// 1次差分
inline constexpr uint8_t	HS_TMD_FILTER_DELTA2	= 2;			// 2次差分(1次差分の列の差分)

//---------------------------------------------------------------------------------------------------------------------
//	目的:	ヘッダーのマジック
//			先頭7文字を照合する。MK1は文字列がShift_JIS、MK2とMK3はUTF-8。MK3はヘッダーの構造が違う
//---------------------------------------------------------------------------------------------------------------------
inline constexpr int	HS_TMD_MAGIC_LEN		= 7;
inline constexpr char	HS_TMD_MAGIC_MK1[]		= "TMD_MK1";
inline constexpr char	HS_TMD_MAGIC_MK2[]		= "TMD_MK2";
inline constexpr char	HS_TMD_MAGIC_MK3[]		= "TMD_MK3";
inline constexpr uint16_t	HS_TMD3_VERSION		= 1;			// HSS_TMD3_HEADER の wVersion

//---------------------------------------------------------------------------------------------------------------------
//	目的:	nType の値(圧縮の方式)
//---------------------------------------------------------------------------------------------------------------------
inline constexpr int32_t	HS_TMD_COMPRESS_NONE	= 0;
inline constexpr int32_t	HS_TMD_COMPRESS_NIFSQ8	= 1;
inline constexpr int32_t	HS_TMD_COMPRESS_BLOSC2	= 2;			// 試作。旧版では読めない
// メモリ専用の、グループのままのイメージ(取込みのプラグインが本体に渡す)。ファイルには書かない。
// データ部は [HSS_TMD_BLOCK_HEADER][HSS_TMD_BLOCK_GROUP × dwGroups][HSS_TMD_BLOCK_COLUMN × dwColumns]
// [グループの順の、行の表(非圧縮)]。索引はなく dwIndexCount は 0。グループは2つ以上。欄は BLOSC2 と同じ
inline constexpr int32_t	HS_TMD_COMPRESS_GROUPS	= 3;

//---------------------------------------------------------------------------------------------------------------------
//	目的:	cSmpRateType の値(時間の単位)
//---------------------------------------------------------------------------------------------------------------------
inline constexpr int	HS_TMD_TIME_NSEC		= 0;
inline constexpr int	HS_TMD_TIME_USEC		= 1;
inline constexpr int	HS_TMD_TIME_MSEC		= 2;
inline constexpr int	HS_TMD_TIME_SEC			= 3;
inline constexpr int	HS_TMD_TIME_MIN			= 4;
inline constexpr int	HS_TMD_TIME_HOUR		= 5;
inline constexpr int	HS_TMD_TIME_DAY			= 6;
inline constexpr int	HS_TMD_TIME_WEEK		= 7;

//---------------------------------------------------------------------------------------------------------------------
//	目的:	cDataType の値(データの型)
//---------------------------------------------------------------------------------------------------------------------
inline constexpr int	HS_TMD_TYPE_U16			= 0;
inline constexpr int	HS_TMD_TYPE_S16			= 1;
inline constexpr int	HS_TMD_TYPE_U32			= 2;
inline constexpr int	HS_TMD_TYPE_S32			= 3;
inline constexpr int	HS_TMD_TYPE_U8			= 4;
inline constexpr int	HS_TMD_TYPE_S8			= 5;
inline constexpr int	HS_TMD_TYPE_R32			= 6;
inline constexpr int	HS_TMD_TYPE_R64			= 7;
inline constexpr int	HS_TMD_TYPE_B8			= 10;
inline constexpr int	HS_TMD_TYPE_B16			= 11;
inline constexpr int	HS_TMD_TYPE_B32			= 12;
inline constexpr int	HS_TMD_TYPE_TIME		= 13;		// time_t (32bit)
inline constexpr int	HS_TMD_TYPE_TIME2		= 14;		// Excelシリアル値
