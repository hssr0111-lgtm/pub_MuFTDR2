#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ・計算）
//	ファイル名	:	HsStatAnal.h
//	目的		:	統計演算(平均、最小、最大、標準偏差、合計、二乗和)と、区間の指定。
//					区間の並びを作る部分と、計算する部分を分ける。計算は旧版(CalcAverage)と同じ
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include "lib/HsMeas/HsAnalResult.h"
#include "lib/HsMeas/HsDataMF.h"
#include "lib/HsMeas/HsIntegralData.h"
#include "lib/HsMisc/HsProgress.h"
#include "lib/base/HsArray.h"
#include "lib/base/HsString.h"

//---------------------------------------------------------------------------------------------------------------------
//	目的:	統計の種類
//---------------------------------------------------------------------------------------------------------------------
enum EHsStatKind
{
	HS_STAT_AVG,		// 平均
	HS_STAT_MIN,		// 最小
	HS_STAT_MAX,		// 最大
	HS_STAT_STDEV,		// n-1 で割る
	HS_STAT_SUM,		// 合計
	HS_STAT_SUM2,		// 二乗和
	HS_STAT_KINDS,		// 種類の数
};

//	条件列(開始位置、点数、開始時刻、長さ)
inline constexpr int	HS_STAT_CONDS	= 4;

//---------------------------------------------------------------------------------------------------------------------
//	目的:	統計をとる1区間
//---------------------------------------------------------------------------------------------------------------------
struct HsStatSegment
{
	int64_t		nStart	= 0;		// 区間の開始位置
	int64_t		nRange	= 0;		// nStart から nStart+nRange の手前まで
};
using CHsStatSegmentArray	= CHsArray<HsStatSegment>;

//---------------------------------------------------------------------------------------------------------------------
//	区間の並びを作る。区間はデータの範囲内のものだけを足し、1つもなければ false
//---------------------------------------------------------------------------------------------------------------------
//	区間に使える点数。遅れの補正をするときは GetSteps()
int64_t		HsStatLimit(const CHsDataMF& data, bool bDelay);
//	0 <= nStart <= nEnd <= HsStatLimit のときだけ足す
bool		HsStatAddSegment(const CHsDataMF& data, bool bDelay, int64_t nStart, int64_t nEnd, CHsStatSegmentArray& aSegment);
//	読み取り線の位置 + nOffset から nRange 点
bool		HsStatFromLines(const CHsDataMF& data, bool bDelay, const CHsInt64Array& aPos, int nOffset, int nRange,
				CHsStatSegmentArray& aSegment);
//	読み取り線の間。bAlternate は 1-2, 3-4, … だけ
bool		HsStatBetweenLines(const CHsDataMF& data, bool bDelay, const CHsInt64Array& aPos, bool bAlternate,
				CHsStatSegmentArray& aSegment);
//	表示範囲を等間隔に区切る開始位置。旧版と同じく、nDispEnd - nRange より手前から始まる分だけ。
//	区間にするには HsStatFromLines に渡す(旧版は読み取り線の場合のオフセットも加える)
bool		HsStatSplitPositions(int64_t nDispStart, int64_t nDispEnd, int64_t nRange, CHsInt64Array& aPos);
//	複数区間(.mcc)。info はファイルから読んだままでよい
bool		HsStatMulti(const CHsDataMF& data, bool bDelay, const CHsCalcRangeInfo& info, const CHsInt64Array& aPos,
				CHsStatSegmentArray& aSegment);

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsStatResultクラスの宣言、統計の結果
// [備考]	区間ごと、チャンネルごとの値と、条件列を持つ
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsStatResult
{
public:
	int64_t				GetSegmentCount() const					{ return m_nSegments;									}
	int					GetChannelCount() const					{ return static_cast<int>(m_aChannel.GetSize());		}
	const CHsScaleData&	GetChannel(int nCh) const				{ return m_aChannel[nCh];								}
	//	今のチャンネル番号 nCh の列。計算した後に増えたチャンネルなどは -1
	int					FindColumn(int nCh) const;
	//	データの nAt 番の位置に nCount 本のチャンネルが挿入されたときに呼ぶ
	void				ShiftChannels(int nAt, int nCount);
	const CHsString&	GetRateUnit() const						{ return m_strRateUnit;									}
	// 計算したときの1点の時間(サンプリングの単位)。条件列の時刻の表示の桁に使う
	double				GetTimeStep() const						{ return m_dTimeStep;									}
	double				GetValue(int nKind, int64_t nSegment, int nCh) const
	{
		return m_adValue[(nSegment * GetChannelCount() + nCh) * HS_STAT_KINDS + nKind];
	}
	double				GetCond(int64_t nSegment, int nCond) const	{ return m_adCond[nSegment * HS_STAT_CONDS + nCond];	}
	bool				IsEmpty() const							{ return m_nSegments <= 0;								}

	//	チャンネルの情報を写し、値を 0 にする。大きすぎる指定は false
	bool				Init(const CHsDataMF& data, int64_t nSegments);
	//	1区間を計算して nSegment に入れる。nDone は進捗の通算。範囲外の位置の扱いは GetData と同じ。
	//	nThreads は 0 なら自動。結果はスレッド数によらない
	EHsAnalResult		Calc(const CHsDataMF& data, int64_t nSegment, const HsStatSegment& segment, bool bDelay,
							IHsProgress* pProgress, int64_t& nDone, int64_t nTotal, HsProgressStage stage = {},
							int nThreads = 1, const CHsGroupViews* pViews = nullptr);

private:
	int64_t				m_nSegments	= 0;	// 区間の数
	CHsDoubleArray		m_adValue;			// 区間、チャンネル、統計の種類の順に並べた値
	CHsDoubleArray		m_adCond;			// 区間ごとの条件列
	CHsScaleDataArray	m_aChannel;			// 計算したときのチャンネル情報の写し
	CHsIntArray			m_anChannelNo;		// 列ごとの、今のチャンネル番号
	CHsString			m_strRateUnit;		// 周波数の単位の文字列
	double				m_dTimeStep	= 0.0;	// 1点の時間(サンプリングの単位)
};

//	区間の数だけ統計を取る。Ok 以外では result を変えない。nThreads は 0 なら自動
EHsAnalResult	HsCalcStat(const CHsDataMF& data, const CHsStatSegmentArray& aSegment, bool bDelay, CHsStatResult& result,
					IHsProgress* pProgress = nullptr, int nThreads = 0);
