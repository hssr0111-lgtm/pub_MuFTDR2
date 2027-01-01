//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ・計算）
//	ファイル名	:	HsDecimateMulti.cpp
//	目的		:	複数のチャンネルの間引きを、複数のスレッドでまとめて行う
//	作成		:	2026/12/29	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "core/HsDecimateMulti.h"

#include <algorithm>

#include "lib/base/HsParallel.h"

namespace
{
	constexpr int64_t	WORK_PER_THREAD	= 1 << 19;		// 1スレッドに最低限持たせる点の数
	constexpr int64_t	BLOCK_BYTES		= 1 << 18;		// 1回にまとめて読む表の大きさの目安 [byte]

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ColumnStart
	// [機能]	列の最初の位置を返す
	// [引数]	nStart		: 表示範囲の最初の位置
	//			nCount		: 表示範囲の点の数
	//			nColumns	: 列の数
	//			nColumn		: 列の番号。nColumns なら範囲の終わり
	// [戻値]	位置
	// [備考]	区切り方は HsDecimate と同じ。商と余りに分けて桁あふれを避ける
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int64_t ColumnStart(int64_t nStart, int64_t nCount, int nColumns, int64_t nColumn)
	{
		return nStart + nColumn * (nCount / nColumns) + nColumn * (nCount % nColumns) / nColumns;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	DecimateColumn
	// [機能]	1つのチャンネルの1列分を集計する
	// [引数]	data		: 対象のデータ
	//			nCh			: チャンネル番号
	//			nFirst		: 列の最初の位置
	//			nNext		: 次の列の最初の位置
	//			pLimit		: 表示制限。nullptr なら制限なし
	//			bCorrect	: true:遅れの補正をする
	//			pOut		: 出力先(1個)
	// [戻値]	HsDecimate の戻値
	// [備考]	点のない列は 0 にする。HsDecimate は、全体が1列のときだけ、行が始まらなくても表示中の行を数える。
	//			ここで呼ぶのは多くの列のうちの1列なので、その場合を先に除く
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool DecimateColumn(const CHsDataMF& data, int nCh, int64_t nFirst, int64_t nNext, const CHsDispLimit* pLimit,
		bool bCorrect, HsPlotColumn* pOut)
	{
		bool	bEmpty	= nFirst >= nNext;
		if (!bEmpty && !data.IsCommonAxisChannel(nCh))
		{
			const int64_t	nDelay	= bCorrect ? data.GetDelaySteps(nCh) : 0;
			bEmpty = data.RowFrom(nCh, nFirst + nDelay) >= data.RowFrom(nCh, nNext + nDelay);
		}
		if (bEmpty)
		{
			*pOut = { 0.0, 0.0, 0.0, 0 };
			return true;
		}
		return HsDecimate(data, nCh, nFirst, nNext, 1, pOut, pLimit, bCorrect);
	}

	// ずらした1列分を、データの中に収めて集計する
	bool DecimateShifted(const CHsDataMF& data, const HsDecimateJob& job, int64_t nStart, int64_t nCount, int nColumns,
		int64_t nColumn, const CHsDispLimit* pLimit, bool bCorrect)
	{
		const int64_t	nSteps	= data.GetSteps();
		const int64_t	nFirst	= ColumnStart(nStart, nCount, nColumns, nColumn) + job.nShift;
		const int64_t	nNext	= ColumnStart(nStart, nCount, nColumns, nColumn + 1) + job.nShift;
		return DecimateColumn(data, job.nCh, std::clamp<int64_t>(nFirst, 0, nSteps),
			std::clamp<int64_t>(nNext, 0, nSteps), pLimit, bCorrect, job.pOut + nColumn);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsDecimateChannels
// [機能]	複数のチャンネルを、同じ範囲と列の数で間引く
// [引数]	data		: 対象のデータ
//			pJobs		: チャンネルと出力先。結果の bOk を書く
//			nJobs		: pJobs の数
//			nStart		: 表示範囲の最初の位置
//			nEnd		: 表示範囲の最後の次の位置
//			nColumns	: 列の数
//			pLimit		: 表示制限。nullptr なら制限なし
//			bCorrect	: true:遅れの補正をする
//			nThreads	: スレッド数。0 以下は自動
// [戻値]	なし
// [備考]	データは1行に全チャンネルが並ぶ。チャンネルごとに全部の行を読むと、同じメモリを何度も読み直すので、
//			列のまとまりごとに分けて、1つのスレッドが全チャンネルを続けて集計する
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void HsDecimateChannels(const CHsDataMF& data, HsDecimateJob* pJobs, int nJobs, int64_t nStart, int64_t nEnd,
	int nColumns, const CHsDispLimit* pLimit, bool bCorrect, int nThreads)
{
	// 並列にしない場合。引数が不正なときも、HsDecimate の判定に任せる==============================
	const int64_t	nCount	= nEnd - nStart;
	const bool		bRange	= nStart >= 0 && nCount > 0 && nEnd <= data.GetSteps();
	const int		nUse	= bRange && nColumns > 1 && nJobs > 0
		? HsPickThreads(nThreads, std::min(nCount, INT64_MAX / nJobs) * nJobs, WORK_PER_THREAD) : 1;
	if (nUse <= 1)
	{
		for (int i = 0; i < nJobs; ++i)
		{
			HsDecimateJob&	job	= pJobs[i];
			if (job.nShift == 0 || !bRange || nColumns <= 0 || job.pOut == nullptr)
			{
				job.bOk = job.nShift == 0
					&& HsDecimate(data, job.nCh, nStart, nEnd, nColumns, job.pOut, pLimit, bCorrect);
				continue;
			}
			HsPlotColumn	col;
			job.bOk = HsDecimate(data, job.nCh, nStart, nStart + 1, 1, &col, pLimit, bCorrect);
			for (int c = 0; job.bOk && c < nColumns; ++c)
			{
				DecimateShifted(data, job, nStart, nCount, nColumns, c, pLimit, bCorrect);
			}
		}
		return;
	}
	// チャンネルごとに、間引けるかを確かめる。1点だけの集計で、HsDecimate と同じ判定になる=========
	for (int i = 0; i < nJobs; ++i)
	{
		HsPlotColumn	col;
		pJobs[i].bOk = pJobs[i].pOut != nullptr
			&& HsDecimate(data, pJobs[i].nCh, nStart, nStart + 1, 1, &col, pLimit, bCorrect);
	}
	// 列のまとまりごとに集計する===================================================================
	// 1回に読む表が大きすぎず、スレッドの間で仕事が偏らない列の数にする
	const int64_t	nColumnBytes	= std::max<int64_t>(1, nCount / nColumns) * std::max<int64_t>(1, data.GetStepSize());
	const int64_t	nBlock			= std::clamp<int64_t>(BLOCK_BYTES / nColumnBytes, 1, std::max(1, nColumns / (nUse * 4)));
	// ずらし量を列の数にしたもの。読む行の近い列を同じまとまりにする(結果は、まとめ方によらない)
	const auto		Offset		= [&](const HsDecimateJob& job)
	{
		return static_cast<int64_t>(static_cast<double>(job.nShift) * nColumns / static_cast<double>(nCount));
	};
	int64_t			nLowest		= 0;
	int64_t			nHighest	= 0;
	for (int i = 0; i < nJobs; ++i)
	{
		nLowest		= std::min(nLowest, Offset(pJobs[i]));
		nHighest	= std::max(nHighest, Offset(pJobs[i]));
	}
	HsParallelInvoke((nHighest - nLowest + nColumns + nBlock - 1) / nBlock, nUse, [&](int64_t nIndex, int)
	{
		for (int i = 0; i < nJobs; ++i)
		{
			const HsDecimateJob&	job		= pJobs[i];
			const int64_t			nBase	= nLowest + nIndex * nBlock - Offset(job);
			const int64_t			nFrom	= std::max<int64_t>(nBase, 0);
			const int64_t			nTo		= std::min<int64_t>(nBase + nBlock, nColumns);
			for (int64_t c = nFrom; job.bOk && c < nTo; ++c)
			{
				DecimateShifted(data, job, nStart, nCount, nColumns, c, pLimit, bCorrect);
			}
		}
		return true;
	});
}
