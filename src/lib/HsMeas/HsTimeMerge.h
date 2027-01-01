#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsTimeMerge.h
//	目的		:	開始日時の違うデータを、1つの時間軸にまとめる。データのない所は欠測にする
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include "lib/HsMeas/HsDataEdit.h"
#include "lib/base/HsStringArray.h"

//---------------------------------------------------------------------------------------------------------------------
//	目的:	データをまとめられるかを調べた結果。Ok 以外のデータは加えない
//---------------------------------------------------------------------------------------------------------------------
enum class EHsMergeCheck
{
	Ok,				// 加えた
	NoData,			// データがない
	NoStartTime,	// 開始日時が分からない
	BadRate,		// サンプリングの値が使えない
	TimeUnit,		// 時間の単位が違う
	Rate,			// 以下は、同じ TAG のチャンネルの違い。周波数
	Unit,			// 単位
	DataType,		// 型
	Scale,			// 換算
	Delay,			// 遅れ時間
	BitGroup,		// 接点の組が合わない
	NoMemory,		// メモリーの確保に失敗
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	まとめた後の大きさ
//---------------------------------------------------------------------------------------------------------------------
struct HsTimeMergeSize
{
	int64_t		nSteps	= 0;		// 共通の時間軸のステップ数
	int64_t		nHeld	= 0;		// 持つデータの大きさ [byte]
	int64_t		nDense	= 0;		// 空きも含めた大きさ [byte]
	double		dSec	= 0.0;		// 時間の長さ [秒]
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	まとめた結果
//---------------------------------------------------------------------------------------------------------------------
struct HsTimeMergeResult
{
	int64_t			nOverlap		= 0;	// 同じ TAG で重なった点の数(先のデータの値を残した)
	double			dMaxShift		= 0.0;	// 点の位置を合わせるためにずらした時間の最大 [秒]
	CHsStringArray	aRealTag;				// 欠測を表すために整数から実数にしたチャンネルの TAG
	CHsStringArray	aZeroTag;				// 欠測を表せないので、空きを 0 にしたチャンネルの TAG
	double			dFirstPos		= 0.0;	// 最初のデータの先頭の、まとめた後の位置
	double			dFirstRatio		= 1.0;	// 最初のデータの1ステップが、まとめた後の何ステップか
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsTimeMergeクラスの宣言、開始日時の違うデータを、1つの時間軸にまとめる
// [備考]	Add で全部のデータを加えてから、Prepare、Build の順に呼ぶ。同じ TAG は1本にして時間でつなぎ、
//			重なる所は先に加えたデータの値を残す。同じ周波数は1つの表にし、欠測が多ければ疎な表にする。
//			加えたデータは複写しないので、Build が終わるまで、変えたり破棄したりしないこと
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsTimeMerge
{
public:
	//	データを加える。Ok 以外は何も変えない。同じ TAG の違いで断るときは、pstrTag にその TAG を返す
	EHsMergeCheck	Add(const CHsDataMF& data, CHsString* pstrTag = nullptr);
	int64_t			GetCount() const		{ return m_aSource.GetSize();	}	// 加えたデータの数

	//	時間軸と表の形を決めて、大きさを返す。データがなければ NoData、長すぎれば TooLarge
	EHsEditResult	Prepare(HsTimeMergeSize& size);
	//	まとめたデータを作る。Ok 以外では out と result を変えない
	EHsEditResult	Build(CHsDataMF& out, HsTimeMergeResult& result, IHsProgress* pProgress = nullptr);

private:
	//	加えたデータ
	struct SSource
	{
		const CHsDataMF*	pData		= nullptr;	// データ
		int64_t				nStartNs	= 0;		// 開始日時 [ns]
		CHsIntArray			anOut;					// チャンネルごとの、まとめた後の番号
		CHsInt64Array		anFirst;				// チャンネルごとの、まとめた後の表の最初の行
		CHsInt64Array		anRows;					// チャンネルごとの行数
	};

	//	まとめた後のチャンネル
	struct SChannel
	{
		CHsScaleData	scale;					// 最初のデータのチャンネル
		double			dHz			= 0.0;		// 周波数 [Hz]
		double			dRate		= 0.0;		// サンプリングの値
		int				nRateType	= 0;		// その単位
		float			fMinLimit	= 0.0f;		// 有効範囲の、全部のデータで一番広い下限
		float			fMaxLimit	= 0.0f;		// 同じく上限
		bool			bLimitDiff	= false;	// true:データで有効範囲が違う
		float			fLo			= 0.0f;		// 表示の下限の最小
		float			fHi			= 0.0f;		// 表示の上限の最大
		bool			bRange		= true;		// true:全部のデータで、計測と工学値の範囲が同じ(広げても換算が変わらない)
		bool			bBits		= false;	// true:有効ビット数がデータで違う
		int				nGroup		= 0;		// まとめた後のグループ
		bool			bGap		= false;	// true:値のない所がある
		bool			bBlank		= false;	// true:欠測の値を書ける
		bool			bConvert	= false;	// true:整数から実数にする
		bool			bRemap		= false;	// true:範囲の外の値は欠測の値にする
	};

	//	まとめた後のグループ
	struct SGroup
	{
		CHsByteArray	abHeld;				// 塊ごとに、持つなら 1
		int64_t			nStored	= 0;		// 持つ行数
		bool			bSparse	= false;	// true:疎な表にする
	};

	CHsArray<SSource>		m_aSource;				// 加えた順のデータ
	CHsArray<SChannel>		m_aChannel;				// まとめた後のチャンネル
	CHsArray<CHsDataGroup>	m_aAxis;				// グループの時間軸(表はない)
	CHsArray<SGroup>		m_aGroup;				// グループの持ち方
	CHsScaleDataArray		m_aScale;				// まとめた後のチャンネル情報
	CHsIntArray				m_anGroup;				// チャンネルごとのグループ
	CHsDWordArray			m_adwStepSize;			// グループごとの1行の大きさ
	CHsString				m_strStartTime;			// まとめた後の開始日時
	int64_t					m_nStartNs		= 0;	// 同じく [ns]
	int64_t					m_nSteps		= 0;	// 共通の時間軸のステップ数
	double					m_dTopRate		= 0.0;	// 共通の時間軸のサンプリングの値
	int						m_nTopType		= 0;	// その単位
	double					m_dMaxShift		= 0.0;	// ずらした時間の最大 [秒]
};
