#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsDataGroup.h
//	目的		:	周期と開始の位相が同じチャンネルの集まり(グループ)と、共通の時間軸の位置から行への対応
//	作成		:	2026/12/29	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include "lib/HsMeas/HsTmdFormat.h"
#include "lib/base/HsArray.h"

//---------------------------------------------------------------------------------------------------------------------
//	目的:	グループを組み立てるときの指定(CHsDataMF::AssignGroups)
//---------------------------------------------------------------------------------------------------------------------
struct HsDataGroupInput
{
	double			dSmpRate		= 0.0;				// サンプリングの値(単位は nRateType)
	int				nRateType		= HS_TMD_TIME_SEC;	// 時間の単位 HS_TMD_TIME_xxx
	int64_t			nStartOffset	= 0;				// 開始日時からのずれ [ns]。負もある
	int64_t			nRows			= 0;				// 行数
	CHsByteArray	abData;								// 行 × 1行の大きさ [byte]。渡した内容は移される
};

//	サンプリングの値を Hz にする(double のまま。単位が NSEC～DAY でなければ Hz とする)
double		HsSampleRateToHz(double dSmpRate, int nRateType);

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsDataGroupクラスの宣言、1つのグループの行×チャンネルの表と、時間軸の対応
// [備考]	行 i の始まる共通の時間軸の位置は floor(dOffset + i × R/r + 0.5 + 1e-6)。
//			R は共通の時間軸(一番高い周波数)、r はこのグループの周波数、dOffset はずれを共通のステップ数にしたもの。
//			位置 k の行は、始まる位置が k 以下の最大の i
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsDataGroup
{
public:
	double			m_dSmpRate		= 0.0;				// サンプリングの値(単位は m_nRateType)
	int				m_nRateType		= HS_TMD_TIME_SEC;	// 時間の単位 HS_TMD_TIME_xxx
	int64_t			m_nStartOffset	= 0;				// 開始日時からのずれ [ns]
	int64_t			m_nRows			= 0;				// 行数
	uint32_t		m_dwStepSize	= 0;				// 1行の大きさ [byte]
	CHsByteArray	m_abData;							// m_nRows × m_dwStepSize byte

	//	対応を、共通の時間軸の周波数から作る。周波数やずれが扱えない値なら false
	bool			SetAxis(double dTopRate, int nTopType);
	int64_t			RowStart(int64_t nRow) const;		// 行の始まる位置。大きすぎる値は丸める
	int64_t			RowAt(int64_t nPos) const;			// 位置の行。0 ～ m_nRows-1 に丸める
	//	始まる位置が nPos 以上の最初の行。なければ m_nRows。位置 0 より前に始まる行は、位置 0 に始まるとみなす
	int64_t			RowFrom(int64_t nPos) const			{ return nPos <= 0 ? 0 : (m_nRows > 0 && RowStart(m_nRows - 1) >= nPos ? RowAt(nPos - 1) + 1 : m_nRows);	}
	//	共通の時間軸とぴったり同じ(ずれ0、周波数が同じ、行数が nSteps)
	bool			IsCommon(int64_t nSteps) const		{ return m_bSame && m_dOffset == 0.0 && m_nRows == nSteps;	}
	double			GetRatioNum() const					{ return m_dNum;	}	// 共通の時間軸の周波数
	double			GetRatioDen() const					{ return m_dDen;	}	// このグループの周波数(GetRatioNum と同じ単位)
	double			GetOffsetSteps() const				{ return m_dOffset;	}	// ずれ(共通のステップ数)

private:
	double			m_dNum			= 1.0;		// R
	double			m_dDen			= 1.0;		// r
	double			m_dOffset		= 0.0;		// dOffset
	bool			m_bSame			= true;		// true:周波数が共通の時間軸と同じ(比はちょうど 1)
};

//	全グループの中で一番高い周波数を、共通の時間軸の周波数にする(同じ Hz なら nPreferType の単位を選ぶ)。
//	全グループの対応を作る。周波数やずれが扱えない値なら false
bool		HsSetGroupAxes(CHsArray<CHsDataGroup>& aGroup, int nPreferType, double& dTopRate, int& nTopType);

//	全グループの行が、共通の時間軸の nSteps の位置を全部覆うかを調べる
bool		HsGroupsCover(const CHsArray<CHsDataGroup>& aGroup, int64_t nSteps);
