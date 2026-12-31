#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ・計算）
//	ファイル名	:	HsEventList.h
//	目的		:	イベント一覧。記録の中の区間(イベント)を探して、区間ごとの値を求め、表の文字列にする
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include "core/HsTableText.h"
#include "lib/HsMeas/HsAnalResult.h"
#include "lib/HsMeas/HsDataMF.h"
#include "lib/HsMisc/HsProgress.h"
#include "lib/base/HsArray.h"
#include "lib/base/HsStringArray.h"

//---------------------------------------------------------------------------------------------------------------------
//	目的:	区間の決め方
//---------------------------------------------------------------------------------------------------------------------
enum class EHsEventKind
{
	Missing,	// 欠測で区切る
	FromLine,	// 各読み取り線から次の線の手前まで。最後の線はデータの終わりまで
	LinePair,	// 読み取り線の組(1～2本目、3～4本目、…)
};

//	区間の数の上限
inline constexpr int64_t	HS_EVENT_MAX	= 100000;

//---------------------------------------------------------------------------------------------------------------------
//	目的:	イベント一覧の条件
//---------------------------------------------------------------------------------------------------------------------
struct HsEventCond
{
	EHsEventKind	eKind		= EHsEventKind::Missing;	// 区間の決め方
	int				nChannel	= 0;						// 欠測で区切り、値を求めるチャンネル
	int				nMissing	= 1;						// 欠測の長さ [点]。これより短い欠測は有効の続きとみなす
	int64_t			nMinLength	= 1;						// これより短い区間は除く [点]
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	1つの区間と、その値
//---------------------------------------------------------------------------------------------------------------------
struct HsEvent
{
	int64_t		nStart		= 0;		// 開始位置
	int64_t		nLength		= 0;		// 点数
	bool		bValue		= false;	// true:有効な値があり、dMin ～ nPeakPos が使える
	double		dMin		= 0.0;		// 最小
	double		dMax		= 0.0;		// 最大
	double		dPeak		= 0.0;		// 最大の振幅(絶対値の最大)
	int64_t		nPeakPos	= 0;		// 最大の振幅の位置(最初のもの)
	int			nStation	= -1;		// 震度が最大のチャンネルの astrStation の番号。震度がなければ -1
	double		dIntensity	= 0.0;		// 震度の最大(丸める前)
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	イベント一覧の結果。チャンネルの情報は、計算したときの写し
//---------------------------------------------------------------------------------------------------------------------
struct CHsEventResult
{
	CHsArray<HsEvent>	aEvent;						// 区間。開始の順
	CHsScaleData		channel;					// 値を求めたチャンネル
	CHsStringArray		astrStation;				// 震度のチャンネルのデータ名。震度のチャンネルがなければ空
	bool				bTruncated	= false;		// true:上限を超えた区間を捨てた
	bool				bDone		= false;		// true:計算した結果
	int64_t				nSteps		= 0;			// 計算したときの、遅れの補正をした点数
	int64_t				nAbsSteps	= 0;			// 計算したときの点数
};

//	条件の区間を探して値を求める。aLine は読み取り線の位置、bDelay は遅れの補正。
//	Ok 以外では result を変えない。区間がなければ、空の結果で Ok。
//	nThreads は 0 なら自動。結果はスレッド数によらない。nMax は区間の数の上限
EHsAnalResult	HsFindEvents(const CHsDataMF& data, const HsEventCond& cond, const CHsInt64Array& aLine, bool bDelay,
					CHsEventResult& result, IHsProgress* pProgress = nullptr, int nThreads = 0,
					int64_t nMax = HS_EVENT_MAX);

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsEventTableクラスの宣言、イベント一覧の結果を表の文字列にする
// [備考]	1行が1区間。震度の2列は、震度のチャンネルがあるときだけ。
//			日時は、SetDateTime で出す指定にして開始日時が正しいとき。そうでなければ開始からの秒
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsEventTable : public CHsTableText
{
public:
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	列。震度の列は末尾
	//-----------------------------------------------------------------------------------------------------------------
	enum
	{
		COL_NO,				// No.
		COL_START,			// 開始位置(データNo.)
		COL_TIME,			// 開始日時
		COL_LENGTH,			// 長さ [秒]
		COL_MAX,			// 最大
		COL_MIN,			// 最小
		COL_PEAK,			// 最大の振幅
		COL_PEAK_TIME,		// 最大の振幅の日時
		COL_INTENSITY,		// 震度の目安
		COL_STATION,		// 震度の観測点
		COL_COUNT,			// 列の数
	};

	// data と result の参照を持つ
	CHsEventTable(const CHsDataMF& data, const CHsEventResult& result) : m_data(data), m_result(result)	{}

	int64_t		GetRows() const override					{ return m_result.aEvent.GetSize() + 1;	}
	int			GetCols() const override;
	int			GetFixedRows() const override				{ return 1;		}
	int			GetFixedCols() const override				{ return 1;		}
	CHsString	GetText(int64_t nRow, int nCol) const override;							// 欄の文字列。範囲外は空
	EHsAlign	GetAlign(int64_t nRow, int nCol) const override;						// 欄の文字寄せ
	// 日時の形式を指定する。表を使う前に呼ぶ
	void		SetDateTime(const CHsDateTimeStyle& style);

private:
	CHsString	Time(int64_t nPos) const;					// 位置の日時か、開始からの秒

	const CHsDataMF&		m_data;				// 結果を計算したデータ
	const CHsEventResult&	m_result;			// 表示する結果
	CHsDateTimeStyle		m_style;			// 日時の形式
	bool					m_bDate	= false;	// true:日時を出す
};
