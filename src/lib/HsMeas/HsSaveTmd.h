#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsSaveTmd.h
//	目的		:	TMDの保存。一時ファイルに書き、成功したら置き換える
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include "lib/HsMeas/HsBlosc2.h"
#include "lib/HsMeas/HsDataMF.h"

//---------------------------------------------------------------------------------------------------------------------
//	目的:	保存の結果
//---------------------------------------------------------------------------------------------------------------------
enum class EHsSaveResult
{
	Ok,					// 成功
	OpenError,			// 書く場所を作れない
	WriteError,			// 書込みの失敗
	ReplaceError,		// 元のファイルを置き換えられない(使用中、読取り専用など)
	NoChannel,			// 保存するチャンネルがない
	CannotCompress,		// 1ステップが 4097 byte を超える
	OddStepCompress,	// 1ステップが奇数 byte。圧縮すると末尾の byte が失われる(非圧縮なら保存できる)
	BadRange,			// データがない、開始が終了以上
	BadArgument,		// 引数が正しくない
	Canceled,			// 利用者が中止した
	NoMemory,			// メモリ不足
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	TMD の保存の指定
//---------------------------------------------------------------------------------------------------------------------
struct HsTmdSaveOption
{
	EHsTmdMagic	eMagic		= EHsTmdMagic::Mk1;			// Mk1 は Shift_JIS、Mk2 は UTF-8。BLOSC2 はいつも Mk3 で、
														// ほかの圧縮の Mk3 は BadArgument
	int32_t		nCompress	= HS_TMD_COMPRESS_NONE;		// 圧縮の方式 (HS_TMD_COMPRESS_xxx)
	int64_t		nStart		= 0;						// 0 未満は 0
	int64_t		nEnd		= 0;						// 含まない。0 以下とデータ数の超過はデータ数
	int64_t		nStep		= 1;						// 間引き。0 以下は 1
	EHsBlosc2Delta	eDelta	= EHsBlosc2Delta::Auto;		// BLOSC2 の差分の選び方
	int			nThreads	= 0;						// BLOSC2 の圧縮のスレッド数。0 は論理コア数
	double*		pdCodecSec	= nullptr;					// BLOSC2 の圧縮の時間 [秒] の出力先
	bool		bBlosc2V1	= false;					// 試験用。true:BLOSC2 を前の版の形(eMagic のヘッダー、
														// データ部の版1)で書く
};

//	失敗と中止では pszUtf8Path のファイルを変えない。data の内容は、旧版と同じく、
//	接点の組の一部だけが保存対象のときに組の全部を保存対象にする以外は変えない。
//	ファイル名、圧縮の有無、文字コードは data に反映しない
EHsSaveResult	HsSaveTmd(CHsDataMF& data, const char* pszUtf8Path, const HsTmdSaveOption& option,
					IHsProgress* pProgress = nullptr);

//	周波数ごとの表を持つデータを、この条件で保存すると共通の時間軸に引き伸ばすか
//	(BLOSC2 で間引かなければ、ふつうは引き伸ばさない)
bool			HsSaveWillExpand(const CHsDataMF& data, const HsTmdSaveOption& option);

//	保存すると一部のデータが失われるか(範囲、間引き、保存しないチャンネル、途中で切れたファイル)
bool			HsSaveLosesData(const CHsDataMF& data, const HsTmdSaveOption& option);

//	表示中の範囲(両端を含むデータ番号)を保存するときの開始と終了(含まない)。右端の点と、
//	遅れ時間の分の行を含む。
//	開始は負の遅れの分だけ前、終了は正と負の遅れの分だけ後ろになる
void			HsDisplaySaveRange(const CHsDataMF& data, int64_t nFirst, int64_t nLast, int64_t& nStart, int64_t& nEnd);

//---------------------------------------------------------------------------------------------------------------------
//	目的:	失われる文字列のある項目
//---------------------------------------------------------------------------------------------------------------------
enum class EHsTmdTextItem
{
	StartTime,			// 計測開始日時
	MeasDeviceName,		// 計測装置名
	Comment,			// nIndex は行
	DeviceName,			// 以下は nIndex がチャンネル
	TagName,			// タグ名
	DataName,			// データ名
	Unit,				// 単位
	MeasUnit,			// 計測単位
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	保存で失われる文字列1件
//---------------------------------------------------------------------------------------------------------------------
struct HsTmdTextIssue
{
	EHsTmdTextItem	eItem	= EHsTmdTextItem::StartTime;	// 項目
	int				nIndex	= 0;							// コメントの行か、チャンネル番号
	int				nFlags	= 0;			// HS_FIELD_xxx (src/lib/HsMeas/HsTmdText.h)
};

//	eMagic で保存すると失われる文字列を調べる。保存しないチャンネルは調べない。失敗は false
bool			HsCheckTmdText(const CHsDataMF& data, EHsTmdMagic eMagic, CHsArray<HsTmdTextIssue>& aIssue);
