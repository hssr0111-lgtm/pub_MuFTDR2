//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ・計算）
//	ファイル名	:	HsEventList.cpp
//	目的		:	イベント一覧
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "core/HsEventList.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "core/HsAutoLine.h"
#include "lib/HsMeas/HsValueText.h"
#include "lib/base/HsNumText.h"
#include "lib/base/HsParallel.h"
#include "lib/base/HsTranslate.h"

namespace
{
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	値を求める処理の分け方
	//-----------------------------------------------------------------------------------------------------------------
	constexpr int64_t	PIECE_ROWS		= 1 << 16;		// 1つの仕事の行数の上限
	constexpr int64_t	BATCH_ROWS		= 1 << 20;		// 中止を調べる間に処理する行数
	constexpr int64_t	BATCH_PIECES	= 1024;			// 中止を調べる間に処理する仕事の数の上限
	constexpr int64_t	BLOCK			= 2048;			// 一度に読む行数
	constexpr int64_t	WORK_PER_THREAD	= 1 << 18;		// 1スレッドに持たせる値の数の下限
	constexpr int64_t	PROGRESS_TOTAL	= 1000;			// 進捗の全体。前半が区間の検索、後半が値の計算

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	区間の一部(1つの仕事の行の範囲)
	//-----------------------------------------------------------------------------------------------------------------
	struct SPiece
	{
		int64_t		nEvent	= 0;	// 区間の番号
		int64_t		nPos	= 0;	// 最初の位置
		int64_t		nRows	= 0;	// 点数
	};

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	区間の一部の、1チャンネルの集計
	//-----------------------------------------------------------------------------------------------------------------
	struct SAccum
	{
		bool		bValue		= false;	// 有効な値があった
		double		dMin		= 0.0;		// 最小
		double		dMax		= 0.0;		// 最大
		double		dPeak		= 0.0;		// 絶対値の最大
		int64_t		nPeakPos	= 0;		// その位置
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	CEventListクラスの宣言、区間を順に加える
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CEventList
	{
	public:
		CEventList(CHsEventResult& result, int64_t nSteps, int64_t nMinLength, int64_t nMax)
			: m_result(result), m_nSteps(nSteps), m_nMinLength(std::max<int64_t>(nMinLength, 1)), m_nMax(nMax)	{}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CEventList::Add
		// [機能]	区間 [nStart, nEnd) をデータの中に収めて加える。短い区間は除く
		// [引数]	nStart	: 開始位置
		//			nEnd	: 終了位置(含まない)
		// [戻値]	false:上限を超えたか確保に失敗したので、続けない
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		bool	Add(int64_t nStart, int64_t nEnd)
		{
			nStart	= std::clamp<int64_t>(nStart, 0, m_nSteps);
			nEnd	= std::clamp<int64_t>(nEnd, 0, m_nSteps);
			if (nEnd - nStart < m_nMinLength)
			{
				return true;
			}
			if (m_result.aEvent.GetSize() >= m_nMax)
			{
				m_result.bTruncated = true;
				return false;
			}
			HsEvent	event;
			event.nStart	= nStart;
			event.nLength	= nEnd - nStart;
			m_bFailed		= m_result.aEvent.Add(event) < 0;
			return !m_bFailed;
		}
		bool	IsFailed() const	{ return m_bFailed;		}	// true:確保に失敗した

	private:
		CHsEventResult&		m_result;				// 加える先
		int64_t				m_nSteps;				// データの点数
		int64_t				m_nMinLength;			// これより短い区間は除く
		int64_t				m_nMax;					// 区間の数の上限
		bool				m_bFailed	= false;	// 確保に失敗した
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	CValidRunsクラスの宣言、欠測で区切られた有効な区間を加える
	// [備考]	区間は、有効な点から次の欠測の手前まで
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CValidRuns : public IHsMissingScan
	{
	public:
		explicit CValidRuns(CEventList& list) : m_list(list)	{}

		bool	OnValid(int64_t nPos, bool) override
		{
			if (m_nStart < 0)
			{
				m_nStart = nPos;
			}
			return true;
		}
		bool	OnGap(int64_t, int64_t nFirst) override
		{
			return Close(nFirst);
		}
		// 開いている区間を nEnd の手前で終える
		bool	Close(int64_t nEnd)
		{
			const int64_t	nStart	= m_nStart;
			m_nStart = -1;
			return nStart < 0 || m_list.Add(nStart, nEnd);
		}

	private:
		CEventList&		m_list;				// 加える先
		int64_t			m_nStart	= -1;	// 開いている区間の開始。なければ -1
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	CScanProgressクラスの宣言、区間の検索の進み具合を、全体の前半にする
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CScanProgress : public IHsProgress
	{
	public:
		explicit CScanProgress(IHsProgress& parent) : m_parent(parent)	{}
		bool	OnProgress(int64_t nDone, int64_t nTotal) override
		{
			return m_parent.OnProgress(nDone * (PROGRESS_TOTAL / 2) / std::max<int64_t>(nTotal, 1), PROGRESS_TOTAL);
		}

	private:
		IHsProgress&	m_parent;	// 通知先
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	IsIntensity
	// [機能]	チャンネルが震度の時系列(TAG が _INT で終わる)かを調べる
	// [引数]	channel	: チャンネル情報
	// [戻値]	true:震度
	// [備考]	大文字と小文字は区別しない。拡張情報 jma_int だけのチャンネルは、区間ごとの値がないので含めない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool IsIntensity(const CHsScaleData& channel)
	{
		const CHsString&	strTag	= channel.GetTagName();
		return strTag.GetLength() >= 4 && strTag.Right(4).CompareNoCase("_INT") == 0;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	BuildEvents
	// [機能]	条件の区間の並びを作る
	// [引数]	data		: 対象のデータ
	//			cond		: 条件
	//			aLine		: 読み取り線の位置
	//			bDelay		: true:遅れの補正をする
	//			list		: 区間を加える先
	//			pProgress	: 進み具合の通知先、nullptr なら通知しない
	// [戻値]	Ok、Canceled、NoMemory
	// [備考]	区間の位置の規則は、欠測は Alt+V、読み取り線は統計と同じ(終わりの線の位置は含まない)
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	EHsAnalResult BuildEvents(const CHsDataMF& data, const HsEventCond& cond, const CHsInt64Array& aLine, bool bDelay,
		CEventList& list, IHsProgress* pProgress)
	{
		const int64_t	nSteps	= data.GetSteps();
		// 欠測で区切る-----------------------------------------------------------------------------
		if (cond.eKind == EHsEventKind::Missing)
		{
			CValidRuns		runs(list);
			CScanProgress	progress(*pProgress);
			int64_t			nEnd	= -1;
			if (HsScanMissing(data, cond.nChannel, 0, bDelay, cond.nMissing, runs, nEnd, &progress)
				!= EHsAutoLineResult::Ok)
			{
				return EHsAnalResult::Canceled;
			}
			runs.Close(nEnd < 0 ? nSteps : nEnd);
		}
		// 読み取り線で区切る-----------------------------------------------------------------------
		else
		{
			CHsInt64Array	aPos;
			for (int64_t i = 0; i < aLine.GetSize(); ++i)
			{
				if (aPos.Add(aLine[i]) < 0)
				{
					return EHsAnalResult::NoMemory;
				}
			}
			aPos.QuickSort();
			const bool	bPair	= cond.eKind == EHsEventKind::LinePair;
			for (int64_t i = 0; i < aPos.GetSize() - (bPair ? 1 : 0); i += bPair ? 2 : 1)
			{
				if (!list.Add(aPos[i], i + 1 < aPos.GetSize() ? aPos[i + 1] : nSteps))
				{
					break;
				}
			}
		}
		return list.IsFailed() ? EHsAnalResult::NoMemory : EHsAnalResult::Ok;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Accumulate
	// [機能]	区間の一部の、1チャンネルの最小、最大、絶対値の最大を求める
	// [引数]	data	: 対象のデータ
	//			views	: 行の単位で読むグループのデータ
	//			nCh		: チャンネル番号
	//			piece	: 位置の範囲
	//			bDelay	: true:遅れの補正をする
	//			pBuffer	: 作業領域(BLOCK 個)
	// [戻値]	集計
	// [備考]	位置と値の扱いは統計(HsStat)と同じ。共通の時間軸でないグループのチャンネルは、始まる位置が
	//			範囲に入る行(元の点)だけを数える
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	SAccum Accumulate(const CHsDataMF& data, const CHsGroupViews& views, int nCh, const SPiece& piece, bool bDelay,
		double* pBuffer)
	{
		const CHsDataMF*	pView	= views.Find(nCh);
		const CHsDataMF&	src		= pView ? *pView : data;
		const int			nColumn	= pView ? views.Column(nCh) : nCh;
		int64_t				r		= pView ? data.RowFrom(nCh, piece.nPos) : piece.nPos;
		const int64_t		rEnd	= pView ? data.RowFrom(nCh, piece.nPos + piece.nRows) : r + piece.nRows;
		const CHsScaleData&	channel	= data.GetChannel(nCh);
		SAccum				sum;
		int64_t				nPeakRow	= 0;
		for (int64_t nRead = 0; r < rEnd; r += nRead)
		{
			// 疎な表の欠測の塊は、欠測の値が有効範囲の外なら読まずに飛ばす
			const int64_t	nBlank	= src.GetBlankRun(nColumn, r, rEnd - r, bDelay);
			if (nBlank > 0 && !channel.IsValidValue(src.GetData(nColumn, r, bDelay)))
			{
				nRead = nBlank;
				continue;
			}
			nRead	= std::min(BLOCK, rEnd - r);
			src.ReadValues(nColumn, r, nRead, pBuffer, bDelay);
			for (int64_t i = 0; i < nRead; ++i)
			{
				const double	dV	= pBuffer[i];
				if (!channel.IsValidValue(dV))
				{
					continue;
				}
				if (!sum.bValue)
				{
					sum			= SAccum{ true, dV, dV, std::fabs(dV), 0 };
					nPeakRow	= r + i;
					continue;
				}
				sum.dMin	= std::min(sum.dMin, dV);
				sum.dMax	= std::max(sum.dMax, dV);
				if (std::fabs(dV) > sum.dPeak)
				{
					sum.dPeak	= std::fabs(dV);
					nPeakRow	= r + i;
				}
			}
		}
		// 行の番号を位置にする
		sum.nPeakPos = (pView && sum.bValue)
			? std::clamp<int64_t>(data.GetGroup(data.GetChannelGroup(nCh)).RowStart(nPeakRow), piece.nPos,
				piece.nPos + piece.nRows - 1)
			: nPeakRow;
		return sum;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Merge
	// [機能]	区間の一部の集計を、区間の値に加える
	// [引数]	event	: 区間
	//			sum		: 集計
	//			nColumn	: 0:値のチャンネル、1以上は震度のチャンネル(nColumn - 1 番目)
	// [戻値]	なし
	// [備考]	位置の順に呼ぶこと。同じ値は、先のものを残す
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Merge(HsEvent& event, const SAccum& sum, int nColumn)
	{
		if (!sum.bValue)
		{
			return;
		}
		// 震度。同じ値は、番号の小さい観測点を残す
		if (nColumn > 0)
		{
			const int	nStation	= nColumn - 1;
			if (event.nStation < 0 || sum.dMax > event.dIntensity
				|| (sum.dMax == event.dIntensity && nStation < event.nStation))
			{
				event.nStation		= nStation;
				event.dIntensity	= sum.dMax;
			}
			return;
		}
		if (!event.bValue || sum.dPeak > event.dPeak)
		{
			event.dPeak		= sum.dPeak;
			event.nPeakPos	= sum.nPeakPos;
		}
		event.dMin		= event.bValue ? std::min(event.dMin, sum.dMin) : sum.dMin;
		event.dMax		= event.bValue ? std::max(event.dMax, sum.dMax) : sum.dMax;
		event.bValue	= true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CalcValues
	// [機能]	全部の区間の値を求める
	// [引数]	data		: 対象のデータ
	//			anChannel	: 値のチャンネルと、震度のチャンネル
	//			bDelay		: true:遅れの補正をする
	//			aEvent		: 区間。値を入れる
	//			pProgress	: 進み具合の通知先
	//			nThreads	: スレッド数。0 は自動
	// [戻値]	Ok、Canceled、NoMemory
	// [備考]	区間を分けた仕事を、まとまりごとにチャンネル別に並列で処理し、位置の順に加える
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	EHsAnalResult CalcValues(const CHsDataMF& data, const CHsIntArray& anChannel, bool bDelay,
		CHsArray<HsEvent>& aEvent, IHsProgress* pProgress, int nThreads)
	{
		CHsGroupViews	views;
		if (!views.Init(data))
		{
			return EHsAnalResult::NoMemory;
		}
		const int64_t	nColumns	= anChannel.GetSize();
		int64_t			nTotal		= 0;
		for (int64_t i = 0; i < aEvent.GetSize(); ++i)
		{
			nTotal += aEvent[i].nLength;
		}
		CHsArray<SPiece>	aPiece;
		CHsArray<SAccum>	aSum;
		CHsDoubleArray		adBuffer;
		int64_t				nEvent	= 0;
		int64_t				nOffset	= 0;		// 区間の中の、次の位置
		int64_t				nDone	= 0;
		while (nEvent < aEvent.GetSize())
		{
			if (!pProgress->OnProgress(PROGRESS_TOTAL / 2 + nDone * (PROGRESS_TOTAL / 2) / nTotal, PROGRESS_TOTAL))
			{
				return EHsAnalResult::Canceled;
			}
			// 次のまとまりの仕事を作る-------------------------------------------------------------
			aPiece.RemoveAll();
			int64_t	nRows	= 0;
			while (nEvent < aEvent.GetSize() && nRows < BATCH_ROWS && aPiece.GetSize() < BATCH_PIECES)
			{
				const HsEvent&	event	= aEvent[nEvent];
				const int64_t	n		= std::min(PIECE_ROWS, event.nLength - nOffset);
				if (aPiece.Add(SPiece{ nEvent, event.nStart + nOffset, n }) < 0)
				{
					return EHsAnalResult::NoMemory;
				}
				nRows	+= n;
				nOffset	+= n;
				if (nOffset >= event.nLength)
				{
					++nEvent;
					nOffset = 0;
				}
			}
			// 仕事とチャンネルの組ごとに並列で集計する---------------------------------------------
			const int64_t	nJobs	= aPiece.GetSize() * nColumns;
			const int		nUse	= static_cast<int>(std::min<int64_t>(nJobs,
				HsPickThreads(nThreads, nRows * nColumns, WORK_PER_THREAD)));
			if (!aSum.SetSize(nJobs) || !adBuffer.SetSize(BLOCK * std::max(nUse, 1)))
			{
				return EHsAnalResult::NoMemory;
			}
			SAccum*	pSum	= aSum.GetData();
			double*	pBuffer	= adBuffer.GetData();
			HsParallelInvoke(nJobs, std::max(nUse, 1), [&](int64_t k, int nThread)
			{
				pSum[k] = Accumulate(data, views, anChannel[k % nColumns], aPiece[k / nColumns], bDelay,
					pBuffer + nThread * BLOCK);
				return true;
			});
			for (int64_t k = 0; k < nJobs; ++k)
			{
				Merge(aEvent[aPiece[k / nColumns].nEvent], pSum[k], static_cast<int>(k % nColumns));
			}
			nDone += nRows;
		}
		return EHsAnalResult::Ok;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	RoundIntensity
	// [機能]	震度を、発表する値に丸める
	// [引数]	dIntensity	: 震度
	// [戻値]	小数第1位までの値
	// [備考]	import の HsRoundIntensity と同じ(小数第3位を四捨五入し、第2位を切り捨てる)
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double RoundIntensity(double dIntensity)
	{
		return std::isfinite(dIntensity) ? std::trunc(std::round(dIntensity * 100.0) / 10.0) / 10.0 : dIntensity;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SecondsText
	// [機能]	点数を秒の文字列にする
	// [引数]	data	: 対象のデータ
	//			nPoints	: 点数
	// [戻値]	秒。1点の違いが分かる桁数。周波数が正でなければ空
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	CHsString SecondsText(const CHsDataMF& data, int64_t nPoints)
	{
		const double	dRate	= data.GetSmpRateHz();
		if (!(dRate > 0.0))
		{
			return CHsString();
		}
		const double	dValue	= static_cast<double>(nPoints) / dRate;
		return HsFormatG(dValue, HsTimeDigits(dValue, 1.0 / dRate));
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsFindEvents
// [機能]	条件の区間を探して、区間ごとの値を求める
// [引数]	data		: 対象のデータ
//			cond		: 条件
//			aLine		: 読み取り線の位置
//			bDelay		: true:遅れの補正をする
//			result		: 結果の出力先
//			pProgress	: 進捗の通知先。nullptr なら通知しない
//			nThreads	: スレッド数。0 は自動
//			nMax		: 区間の数の上限
// [戻値]	Ok、NoData、BadArgument、NoMemory、Canceled
// [備考]	Ok 以外では result を変えない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsAnalResult HsFindEvents(const CHsDataMF& data, const HsEventCond& cond, const CHsInt64Array& aLine, bool bDelay,
	CHsEventResult& result, IHsProgress* pProgress, int nThreads, int64_t nMax)
{
	if (data.GetChannels() <= 0 || data.GetSteps() <= 0)
	{
		return EHsAnalResult::NoData;
	}
	if (cond.nChannel < 0 || cond.nChannel >= data.GetChannels())
	{
		return EHsAnalResult::BadArgument;
	}
	// 通知先がなければ、何もしないものを使う
	class CNoProgress : public IHsProgress
	{
		bool	OnProgress(int64_t, int64_t) override	{ return true;	}
	}	none;
	IHsProgress&	progress	= pProgress ? *pProgress : static_cast<IHsProgress&>(none);
	// 区間の並び-----------------------------------------------------------------------------------
	CHsEventResult	work;
	work.channel	= data.GetChannel(cond.nChannel);
	work.nSteps		= data.GetSteps();
	work.nAbsSteps	= data.GetAbsSteps();
	work.bDone		= true;
	CEventList		list(work, data.GetSteps(), cond.nMinLength, nMax);
	EHsAnalResult	eResult	= BuildEvents(data, cond, aLine, bDelay, list, &progress);
	if (eResult != EHsAnalResult::Ok)
	{
		return eResult;
	}
	// 値のチャンネルと震度のチャンネル-------------------------------------------------------------
	CHsIntArray	anChannel;
	if (anChannel.Add(cond.nChannel) < 0)
	{
		return EHsAnalResult::NoMemory;
	}
	for (int i = 0; i < data.GetChannels(); ++i)
	{
		if (IsIntensity(data.GetChannel(i))
			&& (anChannel.Add(i) < 0 || work.astrStation.Add(data.GetChannel(i).GetDataName()) < 0))
		{
			return EHsAnalResult::NoMemory;
		}
	}
	eResult = CalcValues(data, anChannel, bDelay, work.aEvent, &progress, nThreads);
	if (eResult != EHsAnalResult::Ok)
	{
		return eResult;
	}
	if (!progress.OnProgress(PROGRESS_TOTAL, PROGRESS_TOTAL))
	{
		return EHsAnalResult::Canceled;
	}
	result = std::move(work);
	return EHsAnalResult::Ok;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsEventTable::GetCols
// [機能]	表の列数を返す
// [引数]	なし
// [戻値]	震度のチャンネルがなければ、震度の2列を除いた数
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CHsEventTable::GetCols() const
{
	return m_result.astrStation.IsEmpty() ? COL_INTENSITY : COL_COUNT;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsEventTable::SetDateTime
// [機能]	日時の形式を指定する
// [引数]	style	: 日時の形式と、表に出すかの指定
// [戻値]	なし
// [備考]	表に出さない指定と、開始日時が正しくないときは、開始からの秒の列にする
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsEventTable::SetDateTime(const CHsDateTimeStyle& style)
{
	m_style	= style;
	m_bDate	= style.m_bTable && m_data.GetChannels() > 0 && HsHasDateTime(m_data);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsEventTable::Time
// [機能]	位置の日時か、開始からの秒の文字列を返す
// [引数]	nPos	: 位置
// [戻値]	文字列
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString CHsEventTable::Time(int64_t nPos) const
{
	return m_bDate ? HsFormatDateTime(m_data, nPos, m_style) : SecondsText(m_data, nPos);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsEventTable::GetText
// [機能]	欄の文字列を返す
// [引数]	nRow	: 行番号(0 は見出し)
//			nCol	: 列番号(COL_～)
// [戻値]	欄の文字列。範囲外と、有効な値のない区間の値は空
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString CHsEventTable::GetText(int64_t nRow, int nCol) const
{
	if (nRow < 0 || nRow >= GetRows() || nCol < 0 || nCol >= GetCols())
	{
		return CHsString();
	}
	// 見出し=======================================================================================
	if (nRow == 0)
	{
		static const char* const	HEAD[COL_COUNT]	=
		{
			"No.", "開始位置", "開始日時", "長さ[秒]", "最大", "最小", "最大振幅", "最大振幅の日時", "震度", "震度の観測点",
		};
		if (!m_bDate && (nCol == COL_TIME || nCol == COL_PEAK_TIME))
		{
			return nCol == COL_TIME ? HsTr("開始時間[秒]") : HsTr("最大振幅の時間[秒]");
		}
		return HsTr(HEAD[nCol]);
	}
	// 区間=========================================================================================
	const HsEvent&	event	= m_result.aEvent[nRow - 1];
	CHsString		str;
	switch (nCol)
	{
	case COL_NO:
		str.Format("%lld", static_cast<long long>(nRow));
		return str;
	case COL_START:
		str.Format("%lld", static_cast<long long>(event.nStart));
		return str;
	case COL_TIME:		return Time(event.nStart);
	case COL_LENGTH:	return SecondsText(m_data, event.nLength);
	case COL_MAX:		return event.bValue ? HsFormatByDigit(m_result.channel.GetDigit(), event.dMax) : CHsString();
	case COL_MIN:		return event.bValue ? HsFormatByDigit(m_result.channel.GetDigit(), event.dMin) : CHsString();
	case COL_PEAK:		return event.bValue ? HsFormatByDigit(m_result.channel.GetDigit(), event.dPeak) : CHsString();
	case COL_PEAK_TIME:	return event.bValue ? Time(event.nPeakPos) : CHsString();
	case COL_INTENSITY:
		return event.nStation >= 0 ? HsFormatByDigit(1, RoundIntensity(event.dIntensity)) : CHsString();
	default:
		return event.nStation >= 0 ? m_result.astrStation[event.nStation] : CHsString();
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsEventTable::GetAlign
// [機能]	欄の文字寄せを返す
// [引数]	nRow	: 行番号
//			nCol	: 列番号
// [戻値]	見出しは中央、観測点は左、ほかは右寄せ
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsAlign CHsEventTable::GetAlign(int64_t nRow, int nCol) const
{
	if (nRow == 0 || nCol == COL_NO)
	{
		return EHsAlign::Center;
	}
	return nCol == COL_STATION ? EHsAlign::Left : EHsAlign::Right;
}
