#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsDataEdit.h
//	目的		:	計測データの結合と編集(マージ、追加、ブランク、チャンネル挿入、範囲削除、欠測データ除去)。
//					どの操作も、Ok 以外(失敗、中止、メモリ不足)ではデータを変えない
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include "lib/HsMeas/HsDataMF.h"

// ステップ数の上限(TMDのヘッダーの欄は32bit)
inline constexpr int64_t	HS_EDIT_MAX_STEPS		= UINT32_MAX;
// 1回に挿入できるチャンネル数(旧版の画面と同じ)
inline constexpr int		HS_EDIT_MAX_INSERT		= 999;

//---------------------------------------------------------------------------------------------------------------------
//	目的:	データの結合と編集の結果
//---------------------------------------------------------------------------------------------------------------------
enum class EHsEditResult
{
	Ok,					// 成功
	NoData,				// データがない
	BadArgument,		// 指定が使えない
	OutOfRange,			// 位置や範囲がデータの外
	NothingToDo,		// 足すものがない(マージ、ブランク0)
	Incompatible,		// 追加できない組合せ。内容は CHsDataEdit::CheckAppend
	SplitBitGroup,		// 接点の組の途中への挿入
	AllRemoved,			// 範囲削除や欠測データ除去で全点が除かれる
	TooLarge,			// ステップ数やbyte数が上限を超える
	NoMemory,			// メモリーの確保に失敗
	Canceled,			// 利用者による中止
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	マージの結果
//---------------------------------------------------------------------------------------------------------------------
struct HsMargeResult
{
	EHsEditResult	eResult			= EHsEditResult::Ok;	// 結果
	int				nAdded			= 0;		// 追加したチャンネル数(接点も1本ずつ)
	int				nSameTag		= 0;		// 同じTAGがあるので捨てた数
	bool			bRateConverted	= false;	// この呼出しの中で追加側の周波数を変換した
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	追加できない理由。HsAppendCheck::nDiff の bit
//---------------------------------------------------------------------------------------------------------------------
inline constexpr uint32_t	HS_APPEND_CHANNELS	= 0x001;	// 以下4つはファイル全体
inline constexpr uint32_t	HS_APPEND_STEP_SIZE	= 0x002;
inline constexpr uint32_t	HS_APPEND_RATE_TYPE	= 0x004;
inline constexpr uint32_t	HS_APPEND_RATE		= 0x008;
inline constexpr uint32_t	HS_APPEND_DATA_TYPE	= 0x010;	// 以下は nChannel のチャンネル
inline constexpr uint32_t	HS_APPEND_UNIT		= 0x020;
inline constexpr uint32_t	HS_APPEND_TAG		= 0x040;
inline constexpr uint32_t	HS_APPEND_SLOPE		= 0x080;
inline constexpr uint32_t	HS_APPEND_OFFSET	= 0x100;
inline constexpr uint32_t	HS_APPEND_SCALE_A	= 0x200;	// A = (Full-Zero)/(Max-Min)
inline constexpr uint32_t	HS_APPEND_SCALE_B	= 0x400;	// B = Zero-A*Min

//---------------------------------------------------------------------------------------------------------------------
//	目的:	追加できるかを調べた結果
//---------------------------------------------------------------------------------------------------------------------
struct HsAppendCheck
{
	uint32_t	nDiff		= 0;		// 0 なら追加できる
	int			nChannel	= -1;		// 最初に違ったチャンネル(0始まり)。ファイル全体の違いは -1
	double		adA[2]		= {};		// そのチャンネルの、現在側と追加側
	double		adB[2]		= {};		// B = Zero-A*Min
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsShiftChannel
// [機能]	nAt 番の位置に nCount 本を挿入した後のチャンネル番号を求める
// [引数]	nCh			: 挿入前のチャンネル番号
//			nAt			: 挿入した位置
//			nCount		: 挿入した本数
//			nChannels	: 挿入前の本数
// [戻値]	挿入後のチャンネル番号
// [備考]	挿入前の本数以上の番号(対応するチャンネルがない)もずらし、別のチャンネルを指さないようにする。
//			末尾への追加では何も変えない(旧版と同じ)
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
inline int HsShiftChannel(int nCh, int nAt, int nCount, int nChannels)
{
	return nCh >= nAt && nAt < nChannels ? nCh + nCount : nCh;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsDataEditクラスの宣言、計測データの結合と編集(マージ、追加、ブランク、チャンネル挿入、範囲削除、
//			欠測データ除去)
// [備考]	どの操作も、Ok 以外(失敗、中止、メモリ不足)ではデータを変えない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsDataEdit
{
public:
	//	周波数(Hz)を線形補間で変換する。開始時刻は変えない
	static EHsEditResult	ChangeFreq(CHsDataMF& data, float fFreqHz, IHsProgress* pProgress = nullptr);

	//	nPosOrg(data)と nPosAdd(add)を重ねて、add のチャンネルを data の後ろに加える。点数は data のまま。
	//	周波数が違えば add の写しを変換してから使う。nPosAdd は変換後の位置。
	//	画面で変換後の波形を見せるときは、先に ChangeFreq(add, data.GetSmpRateHz()) を呼ぶ
	//	変換済みの波形は、周波数が丸めで一致しないことがある。bConvertRate を false にすると、そのまま使う
	static HsMargeResult	Marge(CHsDataMF& data, const CHsDataMF& add, int64_t nPosOrg, int64_t nPosAdd,
								IHsProgress* pProgress = nullptr, bool bConvertRate = true);

	// data の後ろに add を追加できるかを調べる
	static HsAppendCheck	CheckAppend(const CHsDataMF& data, const CHsDataMF& add);
	//	追加の前に埋めるステップ数。1Hz以下で開始時刻が正しいときだけ 0 より大きくなる
	static int64_t			CalcAppendGap(const CHsDataMF& data, const CHsDataMF& add);
	//	data の後ろに nGapSteps の空き(生値0)と add を連結する。埋めないなら nGapSteps は 0
	static EHsEditResult	Append(CHsDataMF& data, const CHsDataMF& add, int64_t nGapSteps, IHsProgress* pProgress = nullptr);

	//	Append で、周波数ごとの表を引き伸ばすか(大きくなるので、先に知らせるため)
	static bool				WillExpandAppend(const CHsDataMF& data, const CHsDataMF& add);

	//	末尾に生値 0 のステップを加える
	static EHsEditResult	AppendBlank(CHsDataMF& data, int64_t nSteps, IHsProgress* pProgress = nullptr);

	//	nAfter 番のチャンネルの後に、nType のチャンネルを nCount 本挿入する。-1 は先頭、チャンネル数-1 以上は最後。
	//	nType は U16, S16, U32, S32, R32, R64, TIME, TIME2。TAG は Add1～
	static EHsEditResult	InsertChannels(CHsDataMF& data, int nAfter, int nType, int nCount,
								IHsProgress* pProgress = nullptr);
	//	整数のチャンネルを、値を変えずに実数のチャンネルにする。anChannel は番号の並び。整数でないものは変えない
	static EHsEditResult	ChangeToReal(CHsDataMF& data, const CHsIntArray& anChannel, IHsProgress* pProgress = nullptr);
	//	挿入する最初のチャンネルの番号
	static int				InsertPos(int nAfter, int nChannels);

	//	nStart から nEnd まで(両端を含む)の行を除く。全点が除かれる指定は AllRemoved。
	//	ほかの条件は旧版の「表示範囲を削除」と同じで、合わなければ OutOfRange
	static EHsEditResult	CheckDeleteRange(const CHsDataMF& data, int64_t nStart, int64_t nEnd);
	//	bDelay は遅れの補正。補正するときは、画面の区間が除かれるように、遅れのあるチャンネルは
	//	遅れのステップ数だけずれた行を除く。補正しないときは行ごと除く
	static EHsEditResult	DeleteRange(CHsDataMF& data, int64_t nStart, int64_t nEnd, IHsProgress* pProgress = nullptr,
								bool bDelay = true);

	//	nCh の値(遅れの補正なし)が dThreshold 以下の行を除く。除いた行数を pnRemoved に返す。
	//	panLine に読み取り線の位置(データ番号)を渡すと、成功したときだけ、除いた後の位置にする。
	//	除いた行の位置は一覧から消し、残りの並びは保つ
	static EHsEditResult	RemoveNoData(CHsDataMF& data, int nCh, double dThreshold, int64_t* pnRemoved = nullptr,
								IHsProgress* pProgress = nullptr, CHsInt64Array* panLine = nullptr);

private:
	// データとチャンネル以外を写す。ステップ数は nSteps にする
	static void				CopyHeader(const CHsDataMF& src, CHsDataMF& dst, int64_t nSteps);
};
