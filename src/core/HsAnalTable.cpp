//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ・計算）
//	ファイル名	:	HsAnalTable.cpp
//	目的		:	解析結果の表の文字列
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "core/HsAnalTable.h"

#include <algorithm>
#include <cfloat>

#include "lib/HsMeas/HsValueText.h"
#include "lib/base/HsNumText.h"
#include "lib/base/HsTranslate.h"

namespace
{
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	表の見出しと欠測の文字列
	//-----------------------------------------------------------------------------------------------------------------
	const char	NO_DATA[]	= "欠測";
	const char	HEAD_TAG[]	= "タグ";
	const char	HEAD_NAME[]	= "名称";
	const char	HEAD_UNIT[]	= "単位";

	//	StatIndex の戻値で、区間の開始の日時の行。条件列の日時の前は 0～1、後は 2～3
	constexpr int	STAT_DATE		= -2;
	constexpr int	STAT_DATE_LINE	= 2;	// 日時の行を入れる位置(平均開始位置(時間)の前)

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Number
	// [機能]	整数を10進の文字列にする
	// [引数]	n	: 値
	// [戻値]	文字列
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	CHsString Number(int64_t n)
	{
		CHsString	str;
		str.Format("%lld", static_cast<long long>(n));
		return str;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	StatLines
	// [機能]	表示する行の数(見出しを除く。日時の行は含まない)を求める
	// [引数]	result	: 統計の結果
	//			aSelect	: 表示するチャンネル番号(空なら全部)
	// [戻値]	条件列の数と、表示するチャンネルの数の合計
	// [備考]	aSelect の範囲外の指定も数に含む。その行は StatIndex が -1 を返す
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int64_t StatLines(const CHsStatResult& result, const CHsIntArray& aSelect)
	{
		return HS_STAT_CONDS + (aSelect.IsEmpty() ? result.GetChannelCount() : aSelect.GetSize());
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	StatIndex
	// [機能]	表示する行の番号を、項目の番号にする
	// [引数]	result	: 統計の結果
	//			aSelect	: 表示するチャンネル番号(空なら全部)
	//			nLine	: 表示する行の番号(0 始まり、見出しを除く)
	//			bDate	: true:日時の行がある
	// [戻値]	0～3 は条件列、4 以上は結果の中のチャンネルの列 + 4、日時の行は STAT_DATE、表示できなければ -1
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int StatIndex(const CHsStatResult& result, const CHsIntArray& aSelect, int64_t nLine, bool bDate)
	{
		if (bDate && nLine >= STAT_DATE_LINE)
		{
			if (nLine == STAT_DATE_LINE)
			{
				return STAT_DATE;
			}
			--nLine;
		}
		if (nLine < HS_STAT_CONDS || aSelect.IsEmpty())
		{
			return static_cast<int>(nLine);
		}
		const int	nColumn	= result.FindColumn(aSelect[nLine - HS_STAT_CONDS]);
		return nColumn >= 0 ? nColumn + HS_STAT_CONDS : -1;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	StatHead
	// [機能]	項目の見出し(タグ、名称、単位)の文字列を返す
	// [引数]	result	: 統計の結果
	//			nIndex	: 項目の番号(StatIndex の戻値)
	//			nPart	: 0:タグ、1:名称、2:単位
	// [戻値]	文字列(条件列のタグと、データ位置の条件列の単位は空)
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	CHsString StatHead(const CHsStatResult& result, int nIndex, int nPart)
	{
		if (nIndex == STAT_DATE)
		{
			return nPart == 1 ? HsTr("平均開始位置(日時)") : "";
		}
		if (nIndex < HS_STAT_CONDS)
		{
			static const char* const	NAME[]	=
			{
				"平均開始位置(データ)", "平均区間(データ)", "平均開始位置(時間)", "平均区間(時間)",
			};
			if (nPart == 1)		return HsTr(NAME[nIndex]);
			if (nPart == 2 && nIndex >= 2)		return result.GetRateUnit();
			return CHsString();
		}
		const CHsScaleData&	channel	= result.GetChannel(nIndex - HS_STAT_CONDS);
		return nPart == 0 ? channel.GetTagName() : nPart == 1 ? channel.GetDataName() : channel.GetUnit();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	StatValue
	// [機能]	統計の表の値の文字列を返す
	// [引数]	result		: 統計の結果
	//			nKind		: 表示する項目(HS_STAT_AVG など)。条件列では使わない
	//			nSegment	: 区間の番号
	//			nIndex		: 項目の番号(StatIndex の戻値)
	// [戻値]	値の文字列。有効範囲の外は "欠測"
	// [備考]	条件列は旧版と同じく、有効範囲が無制限で小数点が 0, 0, 指定なし, 指定なしの欄
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	CHsString StatValue(const CHsStatResult& result, int nKind, int64_t nSegment, int nIndex)
	{
		// 値と書式の条件の取り出し=================================================================
		const bool		bCond	= nIndex < HS_STAT_CONDS;
		const double	dV		= bCond ? result.GetCond(nSegment, nIndex)
			: result.GetValue(nKind, nSegment, nIndex - HS_STAT_CONDS);
		int		nDigit	= nIndex < 2 ? 0 : -1;
		float	fMin	= -FLT_MAX;
		float	fMax	= FLT_MAX;
		float	fZero	= 0.0f;
		float	fFull	= 0.0f;
		if (!bCond)
		{
			const CHsScaleData&	channel	= result.GetChannel(nIndex - HS_STAT_CONDS);
			if (channel.GetDataType() == HS_TMD_TYPE_TIME || channel.GetDataType() == HS_TMD_TYPE_TIME2)
			{
				return HsFormatValue(channel, dV, HsTr(NO_DATA));
			}
			nDigit	= channel.GetDigit();
			fMin	= channel.GetMinLimit();
			fMax	= channel.GetMaxLimit();
			fZero	= channel.GetZero();
			fFull	= channel.GetFull();
		}
		// 有効範囲の確認---------------------------------------------------------------------------
		if (!(fMin < fMax && dV > fMin && dV < fMax))
		{
			return HsTr(NO_DATA);
		}
		// 条件列の時刻は、隣の点と区別できる桁数にする
		if (bCond && nIndex >= 2)
		{
			return HsFormatG(dV, HsTimeDigits(dV, result.GetTimeStep()));
		}
		// 接点の値は、項目ごとに決まった小数点の桁で表示する---------------------------------------
		if (nDigit == 0 && fFull < 1.0 + FLT_EPSILON && fFull > 1.0 - FLT_EPSILON && fZero < FLT_EPSILON && fZero > -FLT_EPSILON)
		{
			return HsFormatF(dV, nKind == HS_STAT_AVG ? 3 : nKind == HS_STAT_STDEV ? 5 : 0);
		}
		// 標準偏差は、値より2桁多く表示する--------------------------------------------------------
		if (nKind == HS_STAT_STDEV)
		{
			return nDigit < 0 ? HsFormatG(dV) : HsFormatF(dV, nDigit + 2);
		}
		return HsFormatByDigit(nDigit, dV);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsStatTable::LineCount
// [機能]	横表示の行数(見出しを除く)を求める
// [引数]	なし
// [戻値]	行数、結果が空なら 0
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int64_t CHsStatTable::LineCount() const
{
	return m_result.IsEmpty() ? 0 : StatLines(m_result, m_anSelect) + (m_pDateData ? 1 : 0);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsStatTable::GetRows
// [機能]	表の行数(見出しを含む)を返す
// [引数]	なし
// [戻値]	行数
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int64_t CHsStatTable::GetRows() const
{
	return m_bHorizontal ? LineCount() + 1 : m_result.GetSegmentCount() + 3;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsStatTable::GetCols
// [機能]	表の列数(見出しを含む)を返す
// [引数]	なし
// [戻値]	列数
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CHsStatTable::GetCols() const
{
	return static_cast<int>(m_bHorizontal ? m_result.GetSegmentCount() + 3 : LineCount() + 1);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsStatTable::GetText
// [機能]	欄の文字列を返す
// [引数]	nRow	: 行番号(0 始まり、見出しを含む)
//			nCol	: 列番号(0 始まり、見出しを含む)
// [戻値]	欄の文字列、範囲外は空
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString CHsStatTable::GetText(int64_t nRow, int nCol) const
{
	// 範囲の確認===================================================================================
	if (nRow < 0 || nRow >= GetRows() || nCol < 0 || nCol >= GetCols())
	{
		return CHsString();
	}
	// 横表示の行と列にする
	const int64_t	y	= m_bHorizontal ? nRow : nCol;
	const int64_t	x	= m_bHorizontal ? nCol : nRow;
	// 見出しの行===================================================================================
	if (y == 0)
	{
		if (x == 0)		return HsTr(HEAD_TAG);
		if (x == 1)		return HsTr(HEAD_NAME);
		if (x == 2)		return HsTr(HEAD_UNIT);
		return Number(x - 2);
	}
	// 項目の行=====================================================================================
	const int	nIndex	= StatIndex(m_result, m_anSelect, y - 1, m_pDateData != nullptr);
	if (nIndex == STAT_DATE && x >= 3)
	{
		return HsFormatDateTime(*m_pDateData, static_cast<int64_t>(m_result.GetCond(x - 3, 0)), m_style);
	}
	if (nIndex < 0 && nIndex != STAT_DATE)
	{
		return CHsString();
	}
	return x < 3 ? StatHead(m_result, nIndex, static_cast<int>(x)) : StatValue(m_result, m_nKind, x - 3, nIndex);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsStatTable::GetAlign
// [機能]	欄の文字寄せを返す
// [引数]	nRow	: 行番号
//			nCol	: 列番号
// [戻値]	見出しは中央寄せ、値は右寄せ
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsAlign CHsStatTable::GetAlign(int64_t nRow, int nCol) const
{
	const int64_t	x	= m_bHorizontal ? nCol : nRow;
	return (x < 3 || (m_bHorizontal && nRow == 0)) ? EHsAlign::Center : EHsAlign::Right;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsStatTable::SetDateTime
// [機能]	区間の開始の日時を加える
// [引数]	data	: 結果を計算したデータ
//			style	: 日時の形式と、表に出すかの指定
// [戻値]	なし
// [備考]	結果が空、表に出さない指定、開始日時が正しくないときは加えない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsStatTable::SetDateTime(const CHsDataMF& data, const CHsDateTimeStyle& style)
{
	m_style		= style;
	m_pDateData	= style.m_bTable && !m_result.IsEmpty() && HsHasDateTime(data) ? &data : nullptr;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsStatTable::GetWidthSample
// [機能]	値の列の幅の見本を返す
// [引数]	なし
// [戻値]	横表示で日時の行があれば、最初の点の日時
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString CHsStatTable::GetWidthSample() const
{
	return m_bHorizontal && m_pDateData ? HsFormatDateTime(*m_pDateData, 0, m_style) : CHsString();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsIntegTable::SetDateTime
// [機能]	区間の開始の日時の列を加える
// [引数]	data	: 結果を計算したデータ
//			style	: 日時の形式と、表に出すかの指定
// [戻値]	なし
// [備考]	結果が空、表に出さない指定、開始日時が正しくないときは加えない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsIntegTable::SetDateTime(const CHsDataMF& data, const CHsDateTimeStyle& style)
{
	m_style		= style;
	m_pDateData	= style.m_bTable && !m_result.IsEmpty() && HsHasDateTime(data) ? &data : nullptr;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsIntegTable::GetRows
// [機能]	表の行数(見出しを含む)を返す
// [引数]	なし
// [戻値]	項目の数 × 位置の数 + 1
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int64_t CHsIntegTable::GetRows() const
{
	return static_cast<int64_t>(m_result.GetItemCount()) * m_result.GetPositionCount() + 1;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsIntegTable::GetCols
// [機能]	表の列数を返す
// [引数]	なし
// [戻値]	タグ、名称、単位の3列と、区分の列、番号の列、日時の列の合計
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CHsIntegTable::GetCols() const
{
	return (m_result.IsEmpty() ? 3 : m_result.GetStepCount() + 3) + Offset() + (m_pDateData ? 1 : 0);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsIntegTable::GetText
// [機能]	欄の文字列を返す
// [引数]	nRow	: 行番号(0 始まり、見出しを含む)
//			nCol	: 列番号(0 始まり)
// [戻値]	欄の文字列、範囲外は空
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString CHsIntegTable::GetText(int64_t nRow, int nCol) const
{
	if (nRow < 0 || nRow >= GetRows() || nCol < 0 || nCol >= GetCols())
	{
		return CHsString();
	}
	// 見出しの行===================================================================================
	const int	nDate	= m_pDateData ? 1 : 0;
	const int	x		= nCol - Offset() - nDate;
	const bool	bDate	= nDate > 0 && x == -1;		// 日時の列
	if (nRow == 0)
	{
		if (bDate)		return HsTr("開始日時");
		if (x < 0)		return HsTr("データ");
		if (x == 0)		return HsTr(HEAD_TAG);
		if (x == 1)		return HsTr(HEAD_NAME);
		if (x == 2)		return HsTr(HEAD_UNIT);
		return m_result.GetStepName(x - 3);
	}
	// 値の行。位置ごとに全項目が並ぶ===============================================================
	const int				nItem	= static_cast<int>((nRow - 1) % m_result.GetItemCount());
	const int				nPos	= static_cast<int>((nRow - 1) / m_result.GetItemCount());
	const CHsIntegralData&	item	= m_result.GetItem(nItem);
	// 番号と日時は、位置の最初の行にだけ表示する
	if (bDate)		return nItem == 0 ? HsFormatDateTime(*m_pDateData, m_result.GetStart(nPos), m_style) : CHsString();
	if (x < 0)		return nItem == 0 ? Number(nPos + 1) : CHsString();
	if (x == 0)		return item.m_strTag;
	if (x == 1)		return item.m_strName;
	if (x == 2)		return item.m_strUnit;
	return HsFormatByDigit(item.m_nDecimals, m_result.GetValue(nPos, x - 3, nItem));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsIntegTable::GetAlign
// [機能]	欄の文字寄せを返す
// [引数]	nRow	: 行番号
//			nCol	: 列番号
// [戻値]	見出しの行は中央寄せ、タグ、名称、単位は左寄せ、他は右寄せ
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsAlign CHsIntegTable::GetAlign(int64_t nRow, int nCol) const
{
	if (nRow == 0)
	{
		return EHsAlign::Center;
	}
	const int	x	= nCol - Offset() - (m_pDateData ? 1 : 0);
	return (x >= 0 && x < 3) ? EHsAlign::Left : EHsAlign::Right;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsHist2DTable::GetText
// [機能]	欄の文字列を返す
// [引数]	nRow	: 行番号(0 は X の見出し)
//			nCol	: 列番号(0 は Y の見出し)
// [戻値]	欄の文字列、範囲外と左上は空
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString CHsHist2DTable::GetText(int64_t nRow, int nCol) const
{
	if (nRow < 0 || nRow >= GetRows() || nCol < 0 || nCol >= GetCols() || (nRow == 0 && nCol == 0))
	{
		return CHsString();
	}
	// 見出しは区分の中央の値-----------------------------------------------------------------------
	if (nRow == 0)
	{
		const HsHist2DAxis&	x	= m_result.GetAxisX();
		return HsFormatByDigit(m_result.GetDigitX(), x.dFrom + x.dTick * (static_cast<double>(nCol - 1) + 0.5));
	}
	if (nCol == 0)
	{
		const HsHist2DAxis&	y	= m_result.GetAxisY();
		return HsFormatByDigit(m_result.GetDigitY(), y.dFrom + y.dTick * (static_cast<double>(nRow - 1) + 0.5));
	}
	// 旧版は %d
	return Number(static_cast<int32_t>(m_result.GetCount(static_cast<int>(nRow - 1), nCol - 1)));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsStatAllCopyText
// [機能]	「統計データ全コピー」の文字列を作る
// [引数]	result	: 統計の結果
//			nTypes	: 項目数(平均、最小、最大、標準偏差の順)。0～4 に丸める
//			nSkip	: 項目の間隔(行)。1～10000 に丸める
//			bFixed	: true:タグ、名称、単位の列を付ける
//			aSelect	: 表示するチャンネル番号(空なら全部)
// [戻値]	タブ区切りで行は LF の文字列、結果が空なら空
// [備考]	pData と pStyle があり、表と同じ条件を満たすと、区間の開始の日時の行が入る
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString HsStatAllCopyText(const CHsStatResult& result, int nTypes, int nSkip, bool bFixed, const CHsIntArray& aSelect,
	const CHsDataMF* pData, const CHsDateTimeStyle* pStyle)
{
	static constexpr int	KIND[]	= { HS_STAT_AVG, HS_STAT_MIN, HS_STAT_MAX, HS_STAT_STDEV };
	CHsString	str;
	if (result.IsEmpty())
	{
		return str;
	}
	// 指定を範囲内にする===========================================================================
	nTypes	= std::clamp(nTypes, 0, 4);
	nSkip	= std::clamp(nSkip, 1, 10000);
	const bool		bDate	= pData && pStyle && pStyle->m_bTable && HsHasDateTime(*pData);
	const int64_t	nLines	= StatLines(result, aSelect) + (bDate ? 1 : 0);
	// 項目ごとのまとまり===========================================================================
	for (int t = 0; t < nTypes; ++t)
	{
		// 区間の番号の行---------------------------------------------------------------------------
		// 旧版は、項目の列を付けないときの最初の項目に番号の行がない
		if (bFixed || t > 0)
		{
			if (bFixed)
			{
				str += CHsString(HsTr(HEAD_TAG)) + "\t" + HsTr(HEAD_NAME) + "\t" + HsTr(HEAD_UNIT) + "\t";
			}
			str += '1';
			for (int64_t i = 1; i < result.GetSegmentCount(); ++i)
			{
				str += '\t';
				str += Number(i + 1);
			}
			str += '\n';
		}
		// チャンネルの行。表示できない行は空行にする-----------------------------------------------
		for (int64_t nLine = 0; nLine < nLines; ++nLine)
		{
			const int	nIndex	= StatIndex(result, aSelect, nLine, bDate);
			if (nIndex >= 0 || nIndex == STAT_DATE)
			{
				if (bFixed)
				{
					for (int i = 0; i < 3; ++i)
					{
						str += StatHead(result, nIndex, i);
						str += '\t';
					}
				}
				for (int64_t i = 0; i < result.GetSegmentCount(); ++i)
				{
					if (i > 0)
					{
						str += '\t';
					}
					str += nIndex == STAT_DATE
						? HsFormatDateTime(*pData, static_cast<int64_t>(result.GetCond(i, 0)), *pStyle)
						: StatValue(result, KIND[t], i, nIndex);
				}
			}
			str += '\n';
		}
		// 次の項目まで空行を入れる-----------------------------------------------------------------
		for (int64_t i = 0; i < nSkip - nLines - 1; ++i)
		{
			str += '\n';
		}
	}
	return str;
}
