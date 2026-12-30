//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ・計算）
//	ファイル名	:	HsDecimate.cpp
//	目的		:	時系列グラフ用の間引き
//	作成		:	2026/12/22	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "core/HsDecimate.h"

#include <algorithm>
#include <cstring>
#include <limits>

namespace
{
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Load
	// [機能]	位置合わせされていない byte 列から、TYPE の値を1つ読む
	// [引数]	p	: 読み出す位置
	// [戻値]	読んだ値
	// [備考]	ポインターの型を変えて直接読むと未定義の動作になるので、memcpy で写す
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	template <class TYPE>
	TYPE Load(const uint8_t* p)
	{
		TYPE	value;
		std::memcpy(&value, p, sizeof(value));
		return value;
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	換算値の読み出し。整数と実数の型に使う
	//			式は CHsScaleData::GetValue と同じにする
	//-----------------------------------------------------------------------------------------------------------------
	template <class TYPE>
	struct ScaledReader
	{
		double	dA;	// 換算の傾き
		double	dB;	// 換算の切片
		double operator()(const uint8_t* p) const	{ return dA * static_cast<double>(Load<TYPE>(p)) + dB;	}
	};

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	換算値の読み出し。接点の型(1ビット)に使う
	//-----------------------------------------------------------------------------------------------------------------
	template <class TYPE>
	struct BitReader
	{
		double	dA;		// 換算の傾き
		double	dB;		// 換算の切片
		int		nShift;	// 読むビットの位置(下位から数える)
		double operator()(const uint8_t* p) const
		{
			return dA * static_cast<double>((static_cast<uint32_t>(Load<TYPE>(p)) >> nShift) & 1u) + dB;
		}
	};

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	時刻の読み出し。時刻型は換算しない
	//-----------------------------------------------------------------------------------------------------------------
	template <class TYPE>
	struct TimeReader
	{
		double operator()(const uint8_t* p) const	{ return static_cast<double>(Load<TYPE>(p));	}
	};

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	間引きの対象のチャンネルと範囲
	//-----------------------------------------------------------------------------------------------------------------
	struct Source
	{
		const uint8_t*	pData;			// 先頭ステップの中の、このチャンネルの値(疎な表では使わない)
		const CHsDataGroup*	pSparse;	// 疎な表。密なら nullptr
		uint32_t		dwOffset;		// 1ステップの中の、このチャンネルの値の位置
		int64_t			nStride;		// 1ステップの大きさ [byte]
		int64_t			nColumnStart;	// nStart
		int64_t			nCount;			// nEnd - nStart
		int				nColumns;		// 列の数
		int64_t			nDelay;			// 遅れの補正のステップ数
		int64_t			nHeadEnd;		// これより前の表示位置は、全データの最後のステップ
		int64_t			nTailStart;		// これ以降の表示位置は、表示範囲の最後のステップ
		int64_t			nHeadStep;		// nHeadEnd より前で読むステップ
		int64_t			nTailStep;		// nTailStart 以降で読むステップ
		double			dMinLimit;		// 有効範囲の下限(この値は含まない)
		double			dMaxLimit;		// 有効範囲の上限(この値は含まない)

		// ステップの値の位置
		const uint8_t*	At(int64_t nStep) const
		{
			return pSparse ? pSparse->RowTop(nStep) + dwOffset : pData + nStep * nStride;
		}
	};

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	1列分の集計
	//-----------------------------------------------------------------------------------------------------------------
	struct Accum
	{
		double	dMin	= std::numeric_limits<double>::infinity();	// 最小
		double	dMax	= -std::numeric_limits<double>::infinity();	// 最大
		double	dSum	= 0.0;										// 合計
		int64_t	nValid	= 0;										// 有効な点の数

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	Accum::Add
		// [機能]	値を集計に加える。有効範囲の外なら何もしない
		// [引数]	dValue		: 値
		//			nRepeat		: この値が続く個数
		//			dMinLimit	: 有効範囲の下限(この値は含まない)
		//			dMaxLimit	: 有効範囲の上限(この値は含まない)
		// [戻値]	なし
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void Add(double dValue, int64_t nRepeat, double dMinLimit, double dMaxLimit)
		{
			if (dValue > dMinLimit && dValue < dMaxLimit)
			{
				dMin	= std::min(dMin, dValue);
				dMax	= std::max(dMax, dValue);
				dSum	+= dValue * static_cast<double>(nRepeat);
				nValid	+= nRepeat;
			}
		}
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ScanLimited
	// [機能]	表示制限のある場合の集計。制限に当たる位置は無効値と同じに扱う
	// [引数]	data		: 対象のデータ
	//			nCh			: チャンネル番号
	//			nStart		: 表示範囲の最初の位置
	//			nCount		: 表示範囲の点の数
	//			nColumns	: 列の数
	//			limit		: 表示制限
	//			nLimitCh	: 表示制限の判定に使うチャンネル番号
	//			bCorrect	: true:遅れの補正をする
	//			pOut		: 出力先(nColumns 個)
	// [戻値]	なし
	// [備考]	1点ずつ判定するので、制限のない Scan より遅い
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void ScanLimited(const CHsDataMF& data, int nCh, int64_t nStart, int64_t nCount, int nColumns,
		const CHsDispLimit& limit, int nLimitCh, bool bCorrect, HsPlotColumn* pOut)
	{
		// 列の境目 i*N/nColumns は、N を商と余りに分けて桁あふれを避ける
		const int64_t	nQuot	= nCount / nColumns;
		const int64_t	nRem	= nCount % nColumns;
		int64_t			nNext	= nStart;
		for (int i = 0; i < nColumns; ++i)
		{
			const int64_t	nFirst	= nNext;
			const int64_t	n		= static_cast<int64_t>(i) + 1;
			nNext	= nStart + n * nQuot + n * nRem / nColumns;

			// 1列分の集計。dAvg には、ひとまず合計を入れる
			HsPlotColumn	out		= { std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity(), 0.0, 0 };
			for (int64_t nPos = nFirst; nPos < nNext; ++nPos)
			{
				double	dValue	= 0.0;
				if (data.GetData(nCh, nPos, dValue, bCorrect) && !limit.IsLimited(data, nLimitCh, nPos, bCorrect))
				{
					out.dMin	= std::min(out.dMin, dValue);
					out.dMax	= std::max(out.dMax, dValue);
					out.dAvg	+= dValue;
					++out.nValid;
				}
			}
			// 合計を平均に直す。有効な点がなければ、すべて 0 にする
			if (out.nValid > 0)
			{
				out.dAvg /= static_cast<double>(out.nValid);
			}
			else
			{
				out = { 0.0, 0.0, 0.0, 0 };
			}
			pOut[i] = out;
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Scan
	// [機能]	表示制限のない場合の集計。端に丸められる区間はまとめて数え、残りを1点ずつ調べる
	// [引数]	src		: 対象のチャンネルと範囲
	//			read	: 値を読む関数オブジェクト
	//			pOut	: 出力先(src.nColumns 個)
	// [戻値]	なし
	// [備考]	型ごとに展開し、内側のループに型の判定を入れない。疎な表の欠測の塊は、欠測の値が有効範囲の外なら飛ばす
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	template <class READER>
	void Scan(const Source& src, const READER& read, HsPlotColumn* pOut)
	{
		// i*N/nColumns は、N を商と余りに分けて桁あふれを避ける
		const int64_t	nQuot	= src.nCount / src.nColumns;
		const int64_t	nRem	= src.nCount % src.nColumns;
		int64_t			nNext	= src.nColumnStart;
		bool			bSkip	= false;		// true:欠測の塊は数えなくてよい
		if (src.pSparse)
		{
			const double	dBlank	= read(src.pSparse->GetBlankRow() + src.dwOffset);
			bSkip = !(dBlank > src.dMinLimit && dBlank < src.dMaxLimit);
		}
		for (int i = 0; i < src.nColumns; ++i)
		{
			const int64_t	nFirst	= nNext;
			const int64_t	n		= static_cast<int64_t>(i) + 1;
			nNext	= src.nColumnStart + n * nQuot + n * nRem / src.nColumns;

			Accum	acc;
			// 遅れの補正で先頭側の端に丸められる区間-----------------------------------------------
			const int64_t	nHead	= std::min(nNext, src.nHeadEnd) - nFirst;
			if (nHead > 0)
			{
				acc.Add(read(src.At(src.nHeadStep)), nHead, src.dMinLimit, src.dMaxLimit);
			}
			// 列の残りを、丸めのない区間(nMid)と末尾側の端に丸められる区間(nTail)に分ける----------
			const int64_t	nTail	= nNext - std::max(nFirst, src.nTailStart);
			const int64_t	nMidTop	= std::max(nFirst, src.nHeadEnd);
			const int64_t	nMid	= std::min(nNext, src.nTailStart) - nMidTop;
			if (nMid > 0)
			{
				// 集計の途中の値はローカル変数に写して、内側のループで更新する
				const int64_t	nStride	= src.nStride;
				const double	dLo		= src.dMinLimit;
				const double	dHi		= src.dMaxLimit;
				double			dMin	= acc.dMin;
				double			dMax	= acc.dMax;
				double			dSum	= acc.dSum;
				int64_t			nValid	= acc.nValid;
				const int64_t	nMidEnd	= nMidTop + src.nDelay + nMid;
				// 密な表は1回で、疎な表は並んでいる行ごとに調べる
				for (int64_t nRow = nMidTop + src.nDelay; nRow < nMidEnd; )
				{
					int64_t	nRun	= nMidEnd - nRow;
					if (src.pSparse)
					{
						nRun = std::min(nRun, src.pSparse->RunLength(nRow, nRun));
						if (bSkip && src.pSparse->IsBlank(nRow))
						{
							nRow += nRun;
							continue;
						}
					}
					const uint8_t*	p	= src.At(nRow);
					for (int64_t j = 0; j < nRun; ++j, p += nStride)
					{
						const double	dValue	= read(p);
						if (dValue > dLo && dValue < dHi)
						{
							dMin	= dValue < dMin ? dValue : dMin;
							dMax	= dValue > dMax ? dValue : dMax;
							dSum	+= dValue;
							++nValid;
						}
					}
					nRow += nRun;
				}
				acc.dMin	= dMin;
				acc.dMax	= dMax;
				acc.dSum	= dSum;
				acc.nValid	= nValid;
			}
			// 末尾側の端に丸められる区間-----------------------------------------------------------
			if (nTail > 0)
			{
				acc.Add(read(src.At(src.nTailStep)), nTail, src.dMinLimit, src.dMaxLimit);
			}

			// 列の結果。有効な点がなければ、すべて 0 にする----------------------------------------
			HsPlotColumn&	out	= pOut[i];
			if (acc.nValid > 0)
			{
				out	= { acc.dMin, acc.dMax, acc.dSum / static_cast<double>(acc.nValid), acc.nValid };
			}
			else
			{
				out	= { 0.0, 0.0, 0.0, 0 };
			}
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	DecimateRows
	// [機能]	共通の時間軸でないグループのチャンネルの集計。列の区切りは位置で Scan と同じ。
	//			始まる位置が列に入る行(元の点)だけを数える
	// [引数]	HsDecimate と同じ(範囲は確かめた後)。nLimitCh は表示制限の判定に使うチャンネル。負なら制限なし
	// [戻値]	なし
	// [備考]	全体を1列にするとき(軸の範囲を求めるとき)に行が1つも始まらなければ、表示している行を数える
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void DecimateRows(const CHsDataMF& data, int nCh, int64_t nStart, int64_t nCount, int nColumns, HsPlotColumn* pOut,
		const CHsDispLimit* pLimit, int nLimitCh, bool bCorrect, bool bValidRange)
	{
		const CHsDataGroup&	group	= data.GetGroup(data.GetChannelGroup(nCh));
		const CHsScaleData&	channel	= data.GetChannel(nCh);
		const int64_t		nDelay	= bCorrect ? data.GetDelaySteps(nCh) : 0;
		const bool			bRange	= bValidRange || nLimitCh >= 0;
		const double		dLo		= bRange ? channel.GetMinLimit() : -std::numeric_limits<double>::infinity();
		const double		dHi		= bRange ? channel.GetMaxLimit() : std::numeric_limits<double>::infinity();
		const int64_t		nQuot	= nCount / nColumns;
		const int64_t		nRem	= nCount % nColumns;
		int64_t				nNext	= nStart;
		int64_t				nRow	= group.RowFrom(nStart + nDelay);
		// 疎な表の欠測の行の値が数えないものなら、欠測の塊は飛ばす
		bool				bSkip	= false;
		if (group.IsSparse())
		{
			const double	dBlank	= channel.GetValue(group.GetBlankRow());
			bSkip = !(dBlank > dLo && dBlank < dHi);
		}
		for (int i = 0; i < nColumns; ++i)
		{
			const int64_t	n	= static_cast<int64_t>(i) + 1;
			nNext	= nStart + n * nQuot + n * nRem / nColumns;
			int64_t			nRowEnd	= group.RowFrom(nNext + nDelay);
			if (nColumns == 1 && nRow >= nRowEnd)
			{
				nRow	= group.RowAt(nStart + nDelay);
				nRowEnd	= nRow + 1;
			}
			Accum	acc;
			for (; nRow < nRowEnd; ++nRow)
			{
				if (bSkip && group.IsBlank(nRow))
				{
					nRow = std::min(nRowEnd, nRow + group.RunLength(nRow)) - 1;
					continue;
				}
				if (nLimitCh >= 0
					&& pLimit->IsLimited(data, nLimitCh, std::max<int64_t>(group.RowStart(nRow) - nDelay, 0), bCorrect))
				{
					continue;
				}
				acc.Add(data.GetRowValue(nCh, nRow), 1, dLo, dHi);
			}
			HsPlotColumn&	out	= pOut[i];
			if (acc.nValid > 0)
			{
				out	= { acc.dMin, acc.dMax, acc.dSum / static_cast<double>(acc.nValid), acc.nValid };
			}
			else
			{
				out	= { 0.0, 0.0, 0.0, 0 };
			}
		}
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsDecimate
// [機能]	表示位置 [nStart, nEnd) を nColumns 列に等分し、列ごとの最小、最大、平均を求める
//			全部の点を調べるので、1点だけのスパイクも最小か最大に必ず残る
// [引数]	data		: 対象のデータ
//			nCh			: チャンネル番号
//			nStart		: 表示範囲の最初の位置
//			nEnd		: 表示範囲の最後の次の位置
//			nColumns	: 列の数
//			pOut		: 出力先(nColumns 個)
//			pLimit		: 表示制限。nullptr なら制限なし
//			bCorrect	: true:遅れの補正をする
//			bValidRange	: true:有効範囲の外の値を除く(表示制限を指定しないときだけ見る)
// [戻値]	true:成功、false:引数が不正(pOut は変えない)
// [備考]	値と有効判定は CHsDataMF::GetData と同じ
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsDecimate(const CHsDataMF& data, int nCh, int64_t nStart, int64_t nEnd, int nColumns, HsPlotColumn* pOut,
	const CHsDispLimit* pLimit, bool bCorrect, bool bValidRange)
{
	// 条件チェック=================================================================================
	const int64_t	nSteps	= data.GetSteps();
	if (pOut == nullptr || nColumns <= 0 || nCh < 0 || nCh >= data.GetChannels()
		|| nStart < 0 || nStart >= nEnd || nEnd > nSteps)
	{
		return false;
	}
	const int	nLimitCh	= pLimit ? pLimit->FindChannel(data) : -1;
	// 共通の時間軸でないグループのチャンネルは、元の点を集計する===================================
	if (!data.IsCommonAxisChannel(nCh))
	{
		DecimateRows(data, nCh, nStart, nEnd - nStart, nColumns, pOut, pLimit, nLimitCh, bCorrect, bValidRange);
		return true;
	}
	// 表示制限がある場合===========================================================================
	if (nLimitCh >= 0)
	{
		ScanLimited(data, nCh, nStart, nEnd - nStart, nColumns, *pLimit, nLimitCh, bCorrect, pOut);
		return true;
	}
	// 集計の条件===================================================================================
	const CHsScaleData&	channel	= data.GetChannel(nCh);
	const int64_t		nDelay	= bCorrect ? data.GetDelaySteps(nCh) : 0;

	// 位置の丸め方は CHsDataMF::GetData と同じ
	Source	src;
	// グループがあれば、共通の時間軸のグループの表を読む
	const CHsDataGroup*	pGroup	= data.IsGrouped() ? &data.GetGroup(data.GetChannelGroup(nCh)) : nullptr;
	src.pSparse			= (pGroup && pGroup->IsSparse()) ? pGroup : data.GetViewGroup();
	src.dwOffset		= channel.GetOffsetInStep();
	src.pData			= src.pSparse ? nullptr
		: (pGroup ? pGroup->m_abData.GetData() : data.GetRawData()) + channel.GetOffsetInStep();
	src.nStride			= pGroup ? pGroup->m_dwStepSize : data.GetStepSize();
	src.nColumnStart	= nStart;
	src.nCount			= nEnd - nStart;
	src.nColumns		= nColumns;
	src.nDelay			= nDelay;
	src.nHeadEnd		= std::max<int64_t>(0, -nDelay);
	const int64_t	nRowEnd	= nSteps + std::max<int64_t>(nDelay, 0);
	src.nTailStart		= std::max(src.nHeadEnd, nRowEnd - nDelay);
	src.nHeadStep		= data.GetAbsSteps() - 1;
	src.nTailStep		= nRowEnd - 1;
	src.dMinLimit		= bValidRange ? channel.GetMinLimit() : -std::numeric_limits<double>::infinity();
	src.dMaxLimit		= bValidRange ? channel.GetMaxLimit() : std::numeric_limits<double>::infinity();

	// データ型ごとの集計===========================================================================
	const double	dA		= channel.GetScaleA();
	const double	dB		= channel.GetScaleB();
	const int		nBit	= channel.GetOffsetInData();
	switch (channel.GetDataType())
	{
	case HS_TMD_TYPE_U16:	Scan(src, ScaledReader<uint16_t>{ dA, dB }, pOut);			return true;
	case HS_TMD_TYPE_S16:	Scan(src, ScaledReader<int16_t>{ dA, dB }, pOut);			return true;
	case HS_TMD_TYPE_U32:	Scan(src, ScaledReader<uint32_t>{ dA, dB }, pOut);			return true;
	case HS_TMD_TYPE_S32:	Scan(src, ScaledReader<int32_t>{ dA, dB }, pOut);			return true;
	case HS_TMD_TYPE_U8:	Scan(src, ScaledReader<uint8_t>{ dA, dB }, pOut);			return true;
	case HS_TMD_TYPE_S8:	Scan(src, ScaledReader<int8_t>{ dA, dB }, pOut);			return true;
	case HS_TMD_TYPE_R32:	Scan(src, ScaledReader<float>{ dA, dB }, pOut);				return true;
	case HS_TMD_TYPE_R64:	Scan(src, ScaledReader<double>{ dA, dB }, pOut);			return true;
	case HS_TMD_TYPE_B8:	Scan(src, BitReader<uint8_t>{ dA, dB, nBit }, pOut);		return true;
	// B16 と B32 はバイトの並びが逆なので、ビットの位置のうちバイトの番号だけを反転する
	case HS_TMD_TYPE_B16:	Scan(src, BitReader<uint16_t>{ dA, dB, nBit ^ 8 }, pOut);	return true;
	case HS_TMD_TYPE_B32:	Scan(src, BitReader<uint32_t>{ dA, dB, nBit ^ 24 }, pOut);	return true;
	case HS_TMD_TYPE_TIME:	Scan(src, TimeReader<uint32_t>{}, pOut);					return true;
	case HS_TMD_TYPE_TIME2:	Scan(src, TimeReader<double>{}, pOut);						return true;
	}
	return false;		// 未知の型は読込みで拒否されるので、ここには来ない
}
