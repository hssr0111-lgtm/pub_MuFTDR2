//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsDataGroup.cpp
//	目的		:	グループの時間軸の対応
//	作成		:	2026/12/29	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "lib/HsMeas/HsDataGroup.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "lib/HsMeas/HsScaleData.h"

namespace
{
	constexpr double	SNAP_EPSILON	= 1.0e-6;		// 半点ちょうどの丸め誤差の余裕 [ステップ]
	constexpr double	AXIS_MAX		= 1.0e15;		// 周波数の比と、ずれ(ステップ)の上限
	constexpr int64_t	POS_LIMIT		= INT64_MAX / 4;	// 位置の上限。これを超える始まりは丸める
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsSampleRateToHz
// [機能]	サンプリングの値を Hz にする
// [引数]	dSmpRate	: サンプリングの値
//			nRateType	: 時間の単位 HS_TMD_TIME_xxx
// [戻値]	周波数 [Hz]
// [備考]	CHsScaleDataArray::CalcSamplingRate と同じ換算を、double のまま行う
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
double HsSampleRateToHz(double dSmpRate, int nRateType)
{
	switch (nRateType)
	{
	case HS_TMD_TIME_NSEC:	return dSmpRate * 1000000000.0;
	case HS_TMD_TIME_USEC:	return dSmpRate * 1000000.0;
	case HS_TMD_TIME_MSEC:	return dSmpRate * 1000.0;
	case HS_TMD_TIME_MIN:	return dSmpRate / 60.0;
	case HS_TMD_TIME_HOUR:	return dSmpRate / 3600.0;
	case HS_TMD_TIME_DAY:	return dSmpRate / (24 * 3600.0);
	}
	return dSmpRate;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataGroup::SetAxis
// [機能]	行と位置の対応を作る
// [引数]	dTopRate	: 共通の時間軸のサンプリングの値
//			nTopType	: 共通の時間軸の時間の単位
// [戻値]	false:周波数が正の有限の値でない、共通の時間軸より高い、比やずれが大きすぎる
// [備考]	単位が同じなら値どうしの比にする。換算の誤差を入れないため
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsDataGroup::SetAxis(double dTopRate, int nTopType)
{
	const bool		bSameType	= nTopType == m_nRateType;
	const double	dNum		= bSameType ? dTopRate : HsSampleRateToHz(dTopRate, nTopType);
	const double	dDen		= bSameType ? m_dSmpRate : HsSampleRateToHz(m_dSmpRate, m_nRateType);
	if (!(dDen > 0.0) || !std::isfinite(dNum) || !(dNum >= dDen) || !(dNum / dDen <= AXIS_MAX))
	{
		return false;
	}
	// ずれは、掛けてから割る(5ms × 100Hz が 0.5 ちょうどになるように)
	const double	dOffset	= static_cast<double>(m_nStartOffset) * HsSampleRateToHz(dTopRate, nTopType) / 1.0e9;
	if (!(std::fabs(dOffset) <= AXIS_MAX))
	{
		return false;
	}
	m_dNum		= dNum;
	m_dDen		= dDen;
	m_dOffset	= dOffset;
	m_bSame		= dNum == dDen;
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataGroup::RowStart
// [機能]	行の始まる、共通の時間軸の位置を返す
// [引数]	nRow	: 行。行数以上は、行が続くとした位置
// [戻値]	位置。負もある
// [備考]	nRow に対して減らない。i × R/r は、掛けてから割る
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int64_t CHsDataGroup::RowStart(int64_t nRow) const
{
	const double	dRow	= static_cast<double>(nRow);
	const double	dPos	= std::floor(m_dOffset + (m_bSame ? dRow : dRow * m_dNum / m_dDen) + 0.5 + SNAP_EPSILON);
	if (dPos >= static_cast<double>(POS_LIMIT))
	{
		return POS_LIMIT;
	}
	return dPos <= -static_cast<double>(POS_LIMIT) ? -POS_LIMIT : static_cast<int64_t>(dPos);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataGroup::RowAt
// [機能]	位置の行を返す
// [引数]	nPos	: 共通の時間軸の位置
// [戻値]	始まる位置が nPos 以下の最大の行。0 ～ m_nRows-1 に丸める
// [備考]	逆算で見当を付けてから、RowStart の定義に合わせて前後を調べる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int64_t CHsDataGroup::RowAt(int64_t nPos) const
{
	const double	dGuess	= (static_cast<double>(nPos) + 0.5 - m_dOffset) * m_dDen / m_dNum;
	const int64_t	nLast	= m_nRows - 1;
	int64_t			nRow	= !(dGuess > 0.0) ? 0 : (dGuess >= static_cast<double>(nLast) ? nLast : static_cast<int64_t>(dGuess));
	while (nRow > 0 && RowStart(nRow) > nPos)
	{
		--nRow;
	}
	while (nRow < nLast && RowStart(nRow + 1) <= nPos)
	{
		++nRow;
	}
	return nRow;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataGroup::GetDenseSize
// [機能]	密な表にしたときの大きさを返す
// [引数]	なし
// [戻値]	大きさ [byte]。64bit を超えるときは INT64_MAX
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int64_t CHsDataGroup::GetDenseSize() const
{
	return (m_dwStepSize > 0 && m_nRows > INT64_MAX / m_dwStepSize) ? INT64_MAX
		: m_nRows * static_cast<int64_t>(m_dwStepSize);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataGroup::RunLength
// [機能]	RowTop(nRow) から隙間なく並ぶ行数を返す
// [引数]	nRow	: 行。0 ～ m_nRows-1
//			nMax	: この行数以上になったら数えるのをやめる
// [戻値]	行数。1 以上。表の終わりは超えない
// [備考]	持っている塊は順に詰めてあるので、続く塊も持っていれば続きになる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int64_t CHsDataGroup::RunLength(int64_t nRow, int64_t nMax) const
{
	if (!IsSparse())
	{
		return m_nRows - nRow;
	}
	int64_t	nChunk	= nRow / HS_SPARSE_ROWS;
	int64_t	nLength	= std::min((nChunk + 1) * HS_SPARSE_ROWS, m_nRows) - nRow;
	if (m_anChunk[nChunk] >= m_nStored)
	{
		return nLength;
	}
	for (++nChunk; nLength < nMax && nChunk < m_anChunk.GetSize() && m_anChunk[nChunk] < m_nStored; ++nChunk)
	{
		nLength += std::min(HS_SPARSE_ROWS, m_nRows - nChunk * HS_SPARSE_ROWS);
	}
	return nLength;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataGroup::ReadRows
// [機能]	続く行の、チャンネルの換算した値を読む
// [引数]	channel	: チャンネル
//			nRow	: 最初の行
//			nCount	: 行数。表の中であること
//			pOut	: 値の格納先(nCount 個)
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsDataGroup::ReadRows(const CHsScaleData& channel, int64_t nRow, int64_t nCount, double* pOut) const
{
	while (nCount > 0)
	{
		const int64_t	n	= std::min(nCount, RunLength(nRow, nCount));
		channel.GetValues(RowTop(nRow), m_dwStepSize, n, pOut);
		nRow	+= n;
		nCount	-= n;
		pOut	+= n;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataGroup::AssignSparse
// [機能]	塊の有無、持っている行の表、欠測の1行から、疎な表を組み立てる。疎な表を作るのはここだけ
// [引数]	abHeld		: 塊ごとに、持つなら 0 以外。塊の数より少なければ、後ろは欠測
//			abStored	: 持っている行を順に詰めた表。中身は移される
//			pBlank		: 欠測の1行。abStored の中を指していてもよい
// [戻値]	true:成功、false:指定が合わない、確保の失敗(内容は変わらない)
// [備考]	m_nRows と m_dwStepSize は設定しておく
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsDataGroup::AssignSparse(const CHsByteArray& abHeld, CHsByteArray& abStored, const uint8_t* pBlank)
{
	const int64_t	nChunks	= ChunkCount(m_nRows);
	const int64_t	nStep	= m_dwStepSize;
	CHsInt64Array	anChunk;
	CHsByteArray	abBlank;
	if (nChunks <= 0 || nStep <= 0 || abHeld.GetSize() > nChunks || !anChunk.SetSize(nChunks) || !abBlank.SetSize(nStep))
	{
		return false;
	}
	std::memcpy(abBlank.GetData(), pBlank, static_cast<size_t>(nStep));
	int64_t	nStored	= 0;
	for (int64_t i = 0; i < nChunks; ++i)
	{
		const bool	bHeld	= i < abHeld.GetSize() && abHeld[i] != 0;
		anChunk[i]	= bHeld ? nStored : -1;
		nStored		+= bHeld ? std::min(HS_SPARSE_ROWS, m_nRows - i * HS_SPARSE_ROWS) : 0;
	}
	if (nStored > (INT64_MAX / nStep) - HS_SPARSE_ROWS || abStored.GetSize() != nStored * nStep
		|| !abStored.SetSize((nStored + HS_SPARSE_ROWS) * nStep))
	{
		return false;
	}
	for (int64_t i = 0; i < nChunks; ++i)
	{
		anChunk[i] = anChunk[i] < 0 ? nStored : anChunk[i];
	}
	uint8_t*	pDst	= abStored.GetData() + nStored * nStep;
	for (int64_t i = 0; i < HS_SPARSE_ROWS; ++i, pDst += nStep)
	{
		std::memcpy(pDst, abBlank.GetData(), static_cast<size_t>(nStep));
	}
	m_abData	= std::move(abStored);
	m_anChunk	= std::move(anChunk);
	m_nStored	= nStored;
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataGroup::MakeSparse
// [機能]	密な表を、全部の行が欠測の行と同じ塊を省いた疎な表にする
// [引数]	pBlank	: 欠測の1行。この表の中を指していないこと
// [戻値]	true:成功、false:確保の失敗(内容は変わらない)
// [備考]	持つ塊がなくなるときは先頭の塊を持つ。省く塊がなければ密のまま
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsDataGroup::MakeSparse(const uint8_t* pBlank)
{
	if (IsSparse() || m_nRows <= 0 || m_dwStepSize == 0)
	{
		return true;
	}
	const int64_t	nChunks	= ChunkCount(m_nRows);
	const int64_t	nStep	= m_dwStepSize;
	CHsByteArray	abHeld;
	if (!abHeld.SetSize(nChunks))
	{
		return false;
	}
	int64_t	nHeld	= 0;
	int64_t	nRows	= 0;
	for (int64_t i = 0; i < nChunks; ++i)
	{
		const int64_t	nEnd	= std::min(m_nRows, (i + 1) * HS_SPARSE_ROWS);
		bool			bBlank	= true;
		for (int64_t r = i * HS_SPARSE_ROWS; bBlank && r < nEnd; ++r)
		{
			bBlank = std::memcmp(RowTop(r), pBlank, static_cast<size_t>(nStep)) == 0;
		}
		abHeld[i]	= !bBlank;
		nHeld		+= !bBlank;
		nRows		+= bBlank ? 0 : nEnd - i * HS_SPARSE_ROWS;
	}
	if (nHeld == nChunks)
	{
		return true;
	}
	if (nHeld == 0)
	{
		abHeld[0]	= 1;
		nRows		= std::min(m_nRows, HS_SPARSE_ROWS);
	}
	CHsByteArray	abStored;
	if (!abStored.SetSize(nRows * nStep))
	{
		return false;
	}
	int64_t	nPos	= 0;
	for (int64_t i = 0; i < nChunks; ++i)
	{
		if (abHeld[i])
		{
			const int64_t	n	= std::min(HS_SPARSE_ROWS, m_nRows - i * HS_SPARSE_ROWS);
			std::memcpy(abStored.GetData() + nPos * nStep, RowTop(i * HS_SPARSE_ROWS), static_cast<size_t>(n * nStep));
			nPos += n;
		}
	}
	return AssignSparse(abHeld, abStored, pBlank);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataGroup::BuildDense
// [機能]	密にした表を作る
// [引数]	abDense	: 出力先
// [戻値]	true:成功、false:確保の失敗
// [備考]	この表は変えない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsDataGroup::BuildDense(CHsByteArray& abDense) const
{
	const int64_t	nStep	= m_dwStepSize;
	const int64_t	nSize	= GetDenseSize();
	if (nSize == INT64_MAX || !abDense.SetSize(nSize))
	{
		return false;
	}
	for (int64_t r = 0; r < m_nRows; )
	{
		const int64_t	n	= std::min(RunLength(r, HS_SPARSE_ROWS), m_nRows - r);
		std::memcpy(abDense.GetData() + r * nStep, RowTop(r), static_cast<size_t>(n * nStep));
		r += n;
	}
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataGroup::SetDense
// [機能]	表を密な表に置き換える
// [引数]	abDense	: BuildDense の結果。中身は移される
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsDataGroup::SetDense(CHsByteArray& abDense)
{
	m_abData	= std::move(abDense);
	m_anChunk	= CHsInt64Array();
	m_nStored	= 0;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataGroup::ShrinkRows
// [機能]	行数を減らす。途中で切れたファイルと、長すぎる行を捨てるときに使う
// [引数]	nRows	: 新しい行数。1 ～ m_nRows
// [戻値]	true:成功、false:確保の失敗
// [備考]	密な表は m_abData が足りなければ増やさない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsDataGroup::ShrinkRows(int64_t nRows)
{
	const int64_t	nStep	= m_dwStepSize;
	if (!IsSparse())
	{
		m_nRows = nRows;
		return m_abData.SetSize(nRows * nStep);
	}
	if (nRows == m_nRows)
	{
		return true;
	}
	const int64_t	nChunks	= ChunkCount(nRows);
	CHsByteArray	abHeld, abStored;
	CHsByteArray	abBlank;
	if (!abHeld.SetSize(nChunks) || !abBlank.SetSize(nStep))
	{
		return false;
	}
	std::memcpy(abBlank.GetData(), GetBlankRow(), static_cast<size_t>(nStep));
	int64_t	nStored	= 0;
	for (int64_t i = 0; i < nChunks; ++i)
	{
		abHeld[i]	= m_anChunk[i] < m_nStored;
		nStored		+= abHeld[i] ? std::min(HS_SPARSE_ROWS, nRows - i * HS_SPARSE_ROWS) : 0;
	}
	// 持っている行は先頭から詰まっているので、後ろを捨てるだけでよい
	m_abData.SetSize(nStored * nStep);
	abStored	= std::move(m_abData);
	m_nRows		= nRows;
	return AssignSparse(abHeld, abStored, abBlank.GetData());
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsSetGroupAxes
// [機能]	一番高い周波数を共通の時間軸にして、全グループの対応を作る
// [引数]	aGroup		: グループ。周波数、単位、ずれを設定しておく
//			nPreferType	: 同じ Hz のグループがあるときに選ぶ単位
//			dTopRate	: 共通の時間軸のサンプリングの値を返す
//			nTopType	: その単位を返す
// [戻値]	false:グループがない、周波数やずれが扱えない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsSetGroupAxes(CHsArray<CHsDataGroup>& aGroup, int nPreferType, double& dTopRate, int& nTopType)
{
	double	dBest	= 0.0;
	for (int64_t i = 0; i < aGroup.GetSize(); ++i)
	{
		const CHsDataGroup&	group	= aGroup[i];
		const double		dHz		= HsSampleRateToHz(group.m_dSmpRate, group.m_nRateType);
		if (!(group.m_dSmpRate > 0.0) || !std::isfinite(dHz))
		{
			return false;
		}
		if (dHz > dBest || (dHz == dBest && group.m_nRateType == nPreferType))
		{
			dBest		= dHz;
			dTopRate	= group.m_dSmpRate;
			nTopType	= group.m_nRateType;
		}
	}
	for (int64_t i = 0; i < aGroup.GetSize(); ++i)
	{
		if (!aGroup[i].SetAxis(dTopRate, nTopType))
		{
			return false;
		}
	}
	return !aGroup.IsEmpty();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsGroupsCover
// [機能]	全グループの行が、共通の時間軸の全部の位置を覆うかを調べる
// [引数]	aGroup	: 対応を作ったグループ
//			nSteps	: 共通の時間軸のステップ数
// [戻値]	true:最初の行の始まりが 0 以下で、最後の行の次の始まりが nSteps 以上
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsGroupsCover(const CHsArray<CHsDataGroup>& aGroup, int64_t nSteps)
{
	for (int64_t i = 0; i < aGroup.GetSize(); ++i)
	{
		const CHsDataGroup&	group	= aGroup[i];
		if (group.m_nRows <= 0 || group.RowStart(0) > 0 || group.RowStart(group.m_nRows) < nSteps)
		{
			return false;
		}
	}
	return true;
}
