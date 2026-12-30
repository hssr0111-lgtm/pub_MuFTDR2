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

class CHsScaleData;

//	疎な表の塊の行数
inline constexpr int64_t	HS_SPARSE_ROWS	= HS_TMD_SPARSE_ROWS;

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
//			位置 k の行は、始まる位置が k 以下の最大の i。
//			表は密か疎。疎な表は行を HS_SPARSE_ROWS 行の塊に分け、欠測(全部の行が同じ欠測の行)の塊を持たない。
//			m_abData は、持っている塊を順に詰めたもの(最後の塊は端数でよい)の後ろに、欠測の行を HS_SPARSE_ROWS 行
//			並べた塊を1つ置き、欠測の塊は全部ここを指す。行番号から番地にするのは RowTop と RunLength だけ
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsDataGroup
{
public:
	double			m_dSmpRate		= 0.0;				// サンプリングの値(単位は m_nRateType)
	int				m_nRateType		= HS_TMD_TIME_SEC;	// 時間の単位 HS_TMD_TIME_xxx
	int64_t			m_nStartOffset	= 0;				// 開始日時からのずれ [ns]
	int64_t			m_nRows			= 0;				// 行数
	uint32_t		m_dwStepSize	= 0;				// 1行の大きさ [byte]
	CHsByteArray	m_abData;							// 密なら m_nRows × m_dwStepSize byte
	CHsInt64Array	m_anChunk;							// 疎: 塊ごとの、m_abData の中の最初の行。空なら密
	int64_t			m_nStored		= 0;				// 疎: 持っている行数

	// 表===========================================================================================
	bool			IsSparse() const					{ return !m_anChunk.IsEmpty();						}
	static int64_t	ChunkCount(int64_t nRows)			{ return nRows / HS_SPARSE_ROWS + (nRows % HS_SPARSE_ROWS != 0);	}
	int64_t			GetStoredRows() const				{ return IsSparse() ? m_nStored : m_nRows;			}
	int64_t			GetDenseSize() const;				// 密にした大きさ [byte]。あふれるときは INT64_MAX
	//	行の先頭。0 <= nRow < m_nRows
	const uint8_t*	RowTop(int64_t nRow) const
	{
		return m_abData.GetData() + StoredRow(nRow) * static_cast<int64_t>(m_dwStepSize);
	}
	uint8_t*		RowTop(int64_t nRow)
	{
		return m_abData.GetData() + StoredRow(nRow) * static_cast<int64_t>(m_dwStepSize);
	}
	//	RowTop(nRow) から隙間なく並ぶ行数。欠測の塊は塊の終わりまで。nMax 以上になったら数えるのをやめる
	int64_t			RunLength(int64_t nRow, int64_t nMax = INT64_MAX) const;
	bool			IsBlank(int64_t nRow) const			{ return IsSparse() && m_anChunk[nRow / HS_SPARSE_ROWS] >= m_nStored;	}
	const uint8_t*	GetBlankRow() const					{ return m_abData.GetData() + m_nStored * static_cast<int64_t>(m_dwStepSize);	}	// 疎な表だけ
	//	行 nRow から nCount 行の、チャンネルの換算した値を読む
	void			ReadRows(const CHsScaleData& channel, int64_t nRow, int64_t nCount, double* pOut) const;

	// 疎な表の組立て===============================================================================
	//	m_nRows と m_dwStepSize を設定してから呼ぶ。abHeld は塊ごとに持つなら 1(足りない後ろの塊は欠測)、
	//	abStored は持っている行を詰めた表(中身は移される)、pBlank は欠測の1行。指定が合わない、確保の失敗は false
	bool			AssignSparse(const CHsByteArray& abHeld, CHsByteArray& abStored, const uint8_t* pBlank);
	//	密な表から、全部の行が pBlank の塊を省いた疎な表にする(持つ塊がなければ先頭を持つ)。
	//	省く塊がなければ密のまま。失敗は false
	bool			MakeSparse(const uint8_t* pBlank);
	//	疎な表を密にした表を abDense に作る(この表は変えない)。失敗は false
	bool			BuildDense(CHsByteArray& abDense) const;
	void			SetDense(CHsByteArray& abDense);	// BuildDense の結果に置き換える
	//	行数を nRows(1 ～ m_nRows)に減らす。失敗は false
	bool			ShrinkRows(int64_t nRows);
	//	同じ時間軸(周波数、ずれ、行数)か。同じ共通の時間軸の下のグループどうしで使う
	bool			IsSameAxis(const CHsDataGroup& other) const
	{
		return m_dNum == other.m_dNum && m_dDen == other.m_dDen && m_dOffset == other.m_dOffset && m_nRows == other.m_nRows;
	}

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
	//	行 nRow の、m_abData の中の行
	int64_t			StoredRow(int64_t nRow) const
	{
		return m_anChunk.IsEmpty() ? nRow : m_anChunk[nRow / HS_SPARSE_ROWS] + nRow % HS_SPARSE_ROWS;
	}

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
