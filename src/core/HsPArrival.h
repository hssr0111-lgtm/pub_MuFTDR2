#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ・計算）
//	ファイル名	:	HsPArrival.h
//	目的		:	波形から、P波の到着(揺れ始め)を見つける
//	作成		:	2027/01/02	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "core/HsSeismicWave.h"

//	波形の [nFrom, nTo) の中から、揺れ始めの点を見つける。見つからなければ -1。値は全部有効なこと
int64_t	HsPickOnset(const double* p, int64_t nCount, double dRate, int64_t nFrom, int64_t nTo);

//	観測点の P波の到着を波形から見つけて、dPPos、dSPos、eArrival を直す。見つからない観測点は計算値のまま。
//	発生時刻の秒が 0 のデータは、秒が分からないものとして、全部の観測点から発生時刻も求める(dEventPos を直し、
//	dOriginShift に残す)。結果はスレッド数によらない
void	HsPickArrivals(const CHsDataMF& data, CHsWaveStationArray& aStation, int nThreads = 0);
