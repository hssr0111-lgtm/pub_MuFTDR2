#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ・計算）
//	ファイル名	:	HsDecimateMulti.h
//	目的		:	複数のチャンネルの間引きを、複数のスレッドでまとめて行う
//	作成		:	2026/12/29	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "core/HsDecimate.h"

//---------------------------------------------------------------------------------------------------------------------
//	目的:	間引く1チャンネルの指定と結果
//---------------------------------------------------------------------------------------------------------------------
struct HsDecimateJob
{
	int				nCh		= -1;			// チャンネル番号
	HsPlotColumn*	pOut	= nullptr;		// 出力先(nColumns 個)。ほかの指定と重ねない
	bool			bOk		= false;		// 結果。HsDecimate の戻値と同じ
};

//	pJobs の nJobs 個のチャンネルを、同じ範囲と列の数で間引く。結果は、1つずつ HsDecimate を呼ぶのと同じ。
//	nThreads は 0 なら自動
void	HsDecimateChannels(const CHsDataMF& data, HsDecimateJob* pJobs, int nJobs, int64_t nStart, int64_t nEnd,
			int nColumns, const CHsDispLimit* pLimit = nullptr, bool bCorrect = true, int nThreads = 0);
