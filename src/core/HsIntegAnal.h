#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ・計算）
//	ファイル名	:	HsIntegAnal.h
//	目的		:	積算の演算と、その結果。結果は旧版(CalcIntegrate)と同じ(欠測だけは足さない)
//	作成		:	2026/12/25	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include "core/HsStatAnal.h"
#include "lib/HsMeas/HsAnalResult.h"
#include "lib/HsMeas/HsDataMF.h"
#include "lib/HsMeas/HsIntegralData.h"
#include "lib/HsMisc/HsProgress.h"
#include "lib/base/HsArray.h"
#include "lib/base/HsString.h"
#include "lib/base/HsStringArray.h"

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsIntegResultクラスの宣言、積算の結果
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsIntegResult
{
public:
	// 読み取り線、項目、区分の数と、項目、区分の名前
	int					GetPositionCount() const		{ return m_nPositions;								}
	int					GetItemCount() const			{ return static_cast<int>(m_aItem.GetSize());		}
	int					GetStepCount() const			{ return static_cast<int>(m_straStep.GetSize());	}
	// 読み取り線ごとの、積算した区間の開始位置(線の位置に定義の遅れを加えたもの)
	int64_t				GetStart(int nPos) const		{ return m_anStart[nPos];							}
	const CHsIntegralData&	GetItem(int nItem) const	{ return m_aItem[nItem];							}
	const CHsString&	GetStepName(int nStep) const	{ return m_straStep[nStep];							}
	//	後処理の後の値。nStep 0 は総計
	double				GetValue(int nPos, int nStep, int nItem) const	{ return m_adValue[Index(nPos, nStep, nItem)];	}
	//	後処理の前の積算値
	double				GetSum(int nPos, int nStep, int nItem) const	{ return m_adSum[Index(nPos, nStep, nItem)];	}
	//	同時に取る統計。行は 位置ごとに、区分の数 + 全体
	const CHsStatResult&	GetStat() const				{ return m_stat;									}
	// 区分の開始位置の数、位置、番号
	int64_t				GetStepStartCount() const		{ return m_anStepPos.GetSize();						}
	int64_t				GetStepStart(int64_t i) const	{ return m_anStepPos[i];							}
	int					GetStepType(int64_t i) const	{ return m_anStepType[i];							}
	bool				IsEmpty() const					{ return m_nPositions <= 0;							}

private:
	// 値の配列の添字。読み取り線、区分、項目の順に並べる
	int64_t				Index(int nPos, int nStep, int nItem) const
	{
		return (static_cast<int64_t>(nPos) * GetStepCount() + nStep) * GetItemCount() + nItem;
	}

	friend EHsAnalResult	HsCalcIntegrate(const CHsDataMF&, const CHsIntegralDataArray&, const CHsInt64Array&, bool,
								CHsIntegResult&, IHsProgress*, CHsString*, int);

	int							m_nPositions	= 0;	// 読み取り線の数
	CHsInt64Array				m_anStart;				// 読み取り線ごとの区間の開始位置
	CHsArray<CHsIntegralData>	m_aItem;				// 項目の定義
	CHsStringArray				m_straStep;				// 区分の名前
	CHsDoubleArray				m_adValue;				// 後処理の後の値
	CHsDoubleArray				m_adSum;				// 後処理の前の積算値
	CHsStatResult				m_stat;					// 同時に取る統計
	CHsInt64Array				m_anStepPos;			// 区分の開始位置
	CHsIntArray					m_anStepType;			// 区分の番号
};

//	aPos は読み取り線の位置。Ok 以外では result を変えない。pError には失敗の内容(UTF-8)を入れる。
//	nThreads は統計のスレッド数(0 は自動)
EHsAnalResult	HsCalcIntegrate(const CHsDataMF& data, const CHsIntegralDataArray& idc, const CHsInt64Array& aPos, bool bDelay,
					CHsIntegResult& result, IHsProgress* pProgress = nullptr, CHsString* pError = nullptr, int nThreads = 0);
