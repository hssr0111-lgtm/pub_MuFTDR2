#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ・計算）
//	ファイル名	:	HsSaveRange.h
//	目的		:	情報ページ「保存情報」の範囲と間隔の換算。結果は旧版と同じ(欄の%gの丸めを含む)
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include "lib/HsMeas/HsDataMF.h"

//---------------------------------------------------------------------------------------------------------------------
//	目的:	保存範囲の指定方法
//---------------------------------------------------------------------------------------------------------------------
enum class EHsRangeMode		// 「保存範囲」の指定方法。並びは旧版の選択肢と同じ
{
	All,		// すべて
	Percent,	// ％
	DataNum,	// データ番号
	Time,		// 時間
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	範囲の入力欄の単位
//---------------------------------------------------------------------------------------------------------------------
enum class EHsRangeUnit		// 「開始点」「終了点」の3列
{
	Percent,	// ％
	DataNum,	// データ番号
	Time,		// 時間
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	保存の間隔の指定方法
//---------------------------------------------------------------------------------------------------------------------
enum class EHsStepMode
{
	DataNum,	// データ番号の間隔
	Time,		// 時間の間隔
};

//	旧版の換算。nMode は HS_TIME_MODE_PERCENT、HS_TIME_MODE_DATANUM、HS_TIME_MODE_DEFAULT か HS_TMD_TIME_xxx。
//	旧 GetPos。データ№は範囲に丸めない
int64_t		HsSavePos(const CHsDataMF& data, int nMode, double dPos, bool bCorrect);
//	旧 GetTime。％は、位置が絶対でも遅れ補正後のデータ数を使う
double		HsSaveTime(const CHsDataMF& data, int nMode, int64_t nPos);
//	旧 CalcRange。範囲を位置に直して、nNewMode の値にする
void		HsCalcSaveRange(const CHsDataMF& data, int nMode, double& dFrom, double& dTo, int nNewMode);

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsSaveRangeクラスの宣言、保存する範囲と間隔の入力値を持って換算する
// [備考]	データは呼出しのたびに渡す。文字列は入力欄と同じ形式
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsSaveRange
{
public:
	//	ファイルを開いたときの状態(全部、間隔1)
	void			Reset(const CHsDataMF& data);
	//	ページを表示するときの再計算
	void			Refresh(const CHsDataMF& data);

	EHsRangeMode	GetRangeMode() const		{ return m_eRange;	}
	EHsStepMode		GetStepMode() const			{ return m_eStep;	}
	//	現在の指定方法の列だけが入力できる(All はなし)
	bool			IsUnitEnabled(EHsRangeUnit eUnit) const	{ return static_cast<int>(m_eRange) == static_cast<int>(eUnit) + 1;	}
	void			SetRangeMode(const CHsDataMF& data, EHsRangeMode eMode);
	void			SetStepMode(EHsStepMode eMode)			{ m_eStep = eMode;	}

	//	現在の指定方法の欄の入力を確定する
	void			SetFrom(const CHsDataMF& data, const char* pszText)		{ Commit(data, pszText, false);	}
	void			SetTo(const CHsDataMF& data, const char* pszText)		{ Commit(data, pszText, true);	}
	//	現在の間隔の指定方法の欄の入力を確定する
	void			SetStepText(const CHsDataMF& data, const char* pszText);
	//	指定方法を「データ№」にして範囲を入れる(現在表示範囲を保存設定)
	void			SetDataRange(const CHsDataMF& data, int64_t nFrom, int64_t nTo);
	//	SetDataRange の範囲の元になった画面の範囲(両端を含む)を覚える。テキスト保存はこの範囲になる。
	//	範囲か指定方法を変えると忘れる
	void			SetViewRange(int64_t nFirst, int64_t nLast)		{ m_nViewFirst = nFirst; m_nViewLast = nLast;	}

	CHsString		GetFromText(const CHsDataMF& data, EHsRangeUnit eUnit) const	{ return GetText(data, eUnit, false);	}
	CHsString		GetToText(const CHsDataMF& data, EHsRangeUnit eUnit) const		{ return GetText(data, eUnit, true);	}
	// 間隔の欄の表示文字列
	CHsString		GetStepText(EHsStepMode eMode) const;

	//	保存の開始と終了(含まない)のデータ番号。bCorrect はテキスト保存(遅れ補正後の範囲)。
	//	bCorrect で画面の範囲を覚えていれば、その範囲
	void			GetPositions(const CHsDataMF& data, int64_t& nStart, int64_t& nEnd, bool bCorrect = false) const;
	// 保存の間隔 [データ数]
	int64_t			GetStep() const				{ return m_nStepN;	}

private:
	// 欄の入力を確定する
	void			Commit(const CHsDataMF& data, const char* pszText, bool bTo);
	// 指定方法の単位に直して、範囲を更新する
	void			Exchange(const CHsDataMF& data, const char* pszText, bool bTo);
	// 範囲と間隔を計算し直す
	void			CalcRange(const CHsDataMF& data);
	// 間隔の、指定していない方の値を求める
	void			CalcStep(const CHsDataMF& data);
	// 欄の表示文字列を作る
	CHsString		GetText(const CHsDataMF& data, EHsRangeUnit eUnit, bool bTo) const;

	EHsRangeMode	m_eRange	= EHsRangeMode::All;		// 保存範囲の指定方法
	EHsStepMode		m_eStep		= EHsStepMode::DataNum;		// 間隔の指定方法
	int				m_nMode		= HS_TIME_MODE_PERCENT;		// m_dFrom, m_dTo の単位
	double			m_dFrom		= 0.0;						// 開始点
	double			m_dTo		= 100.0;					// 終了点
	int64_t			m_nStepN	= 1;						// 間隔 [データ数]
	double			m_dStepT	= 0.0;						// 間隔 [時間、サンプリングの単位]
	double			m_dPointTime	= 0.0;					// 1点の時間。間隔の表示の桁に使う
	int64_t			m_nViewFirst	= -1;		// 負は覚えていない
	int64_t			m_nViewLast		= -1;
};
