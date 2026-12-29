#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ・計算）
//	ファイル名	:	HsDecimate.h
//	目的		:	時系列グラフ用の間引き。列ごとの最小、最大、平均を求め、1点だけのスパイクも残す
//	作成		:	2026/12/22	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include "core/HsDispLimit.h"
#include "lib/HsMeas/HsDataMF.h"

//---------------------------------------------------------------------------------------------------------------------
//	目的:	1列分の集計結果
//---------------------------------------------------------------------------------------------------------------------
struct HsPlotColumn
{
	double		dMin;		// 最小
	double		dMax;		// 最大
	double		dAvg;		// 平均
	int64_t		nValid;		// 0 なら他は 0
};

//	表示位置 [nStart, nEnd) を nColumns 列に等分して集計する。
//	列iは [nStart + i*N/nColumns, nStart + (i+1)*N/nColumns)。pOut は nColumns 個。
//	値と有効判定は data.GetData(nCh, pos, dVal, true) と同じ。引数が不正なら false で、pOut は変えない
//	pLimit を指定すると、表示制限に当たる位置は無効値と同じ扱いにする
//	bCorrect が false なら遅れの補正をしない
//	共通の時間軸でないグループのチャンネルは、始まる位置が列に入る行(元の点)だけを数える
//	bValidRange が false なら、有効範囲の外の値も集計する(表示制限を指定しないときだけ)
bool HsDecimate(const CHsDataMF& data, int nCh, int64_t nStart, int64_t nEnd, int nColumns, HsPlotColumn* pOut,
	const CHsDispLimit* pLimit = nullptr, bool bCorrect = true, bool bValidRange = true);
