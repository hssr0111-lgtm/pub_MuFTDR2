#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ・計算）
//	ファイル名	:	HsHist2D.h
//	目的		:	2次元頻度解析。区分の決め方と集計は旧版(Calc2DHistgram)と同じ
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include "lib/HsMeas/HsAnalResult.h"
#include "lib/HsMeas/HsDataMF.h"
#include "lib/HsMisc/HsProgress.h"
#include "lib/base/HsArray.h"
#include "lib/base/HsString.h"

//---------------------------------------------------------------------------------------------------------------------
//	目的:	2次元頻度の1軸の指定
//---------------------------------------------------------------------------------------------------------------------
struct HsHist2DAxis
{
	int			nChannel	= -1;			// チャンネル番号(-1 は未指定)
	double		dFrom		= -100.0;		// 範囲の下限
	double		dTo			= 100.0;		// 範囲の上限
	double		dTick		= 100.0;		// 区分の幅
	int			nBins		= 1;			// 区分の数
};

//	幅から区分の数を決める(端数があれば1つ増やす)
void	HsHist2DCalcBins(HsHist2DAxis& axis);
//	区分の数から幅を決める
void	HsHist2DCalcTick(HsHist2DAxis& axis);

//	.mhc。ファイルにない値は変えない。TAGがデータになければ nChannel は -1。区分の数は幅から決め直す
bool	HsHist2DLoad(const char* pszUtf8Path, const CHsDataMF& data, HsHist2DAxis& x, HsHist2DAxis& y);
bool	HsHist2DSave(const char* pszUtf8Path, const CHsDataMF& data, const HsHist2DAxis& x, const HsHist2DAxis& y);

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsHist2DResultクラスの宣言、2次元頻度の結果
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsHist2DResult
{
public:
	// 列(X)と行(Y)の数。結果がなければ 0
	int						GetColumns() const				{ return m_x.nBins * (IsEmpty() ? 0 : 1);	}
	int						GetRows() const					{ return m_y.nBins * (IsEmpty() ? 0 : 1);	}
	// 指定の区分の度数
	uint32_t				GetCount(int nRow, int nCol) const
	{
		return m_adwCount[static_cast<int64_t>(nRow) * m_x.nBins + nCol];
	}
	// 集計に使った軸の指定
	const HsHist2DAxis&		GetAxisX() const				{ return m_x;								}
	const HsHist2DAxis&		GetAxisY() const				{ return m_y;								}
	//	見出しの小数点桁(チャンネルの指定)
	int						GetDigitX() const				{ return m_nDigitX;							}
	int						GetDigitY() const				{ return m_nDigitY;							}
	bool					IsEmpty() const					{ return m_adwCount.IsEmpty();				}

private:
	friend EHsAnalResult	HsCalcHist2D(const CHsDataMF&, const HsHist2DAxis&, const HsHist2DAxis&, int64_t, int64_t,
								CHsHist2DResult&, IHsProgress*);

	HsHist2DAxis	m_x;				// X軸の指定
	HsHist2DAxis	m_y;				// Y軸の指定
	int				m_nDigitX	= -1;	// X軸の見出しの小数点桁
	int				m_nDigitY	= -1;	// Y軸の見出しの小数点桁
	CHsDWordArray	m_adwCount;			// 度数。行(Y)ごとに列(X)の順
};

//	位置 nStart 以上 nEnd 未満を数える(遅れ補正あり)。Ok 以外では result を変えない
EHsAnalResult	HsCalcHist2D(const CHsDataMF& data, const HsHist2DAxis& x, const HsHist2DAxis& y, int64_t nStart, int64_t nEnd,
					CHsHist2DResult& result, IHsProgress* pProgress = nullptr);
