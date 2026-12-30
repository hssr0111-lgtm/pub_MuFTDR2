#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsFftBand.h
//	目的		:	実数の並びから、決まった周波数の範囲だけを残す。FFT は PocketFFT (BSD-3-Clause)
//	作成		:	2026/12/29	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include "lib/HsMeas/HsAnalResult.h"
#include "lib/HsMisc/HsProgress.h"

//	FFT の速い点数で、nMin 以上の小さいもの。偶数
int64_t			HsFftSize(int64_t nMin);

//	pData(nSize 点。HsFftSize の値)を、周波数の区画 [nFrom, nTo) の成分だけにする。結果は pData に上書きする。
//	区画 k の周波数は k * サンプリング周波数 / nSize。0 は平均値、nSize / 2 が最高周波数。
//	nThreads は 0 なら自動。Ok 以外では pData の内容は使えない
EHsAnalResult	HsFftBand(float* pData, int64_t nSize, int64_t nFrom, int64_t nTo, IHsProgress* pProgress = nullptr,
					int nThreads = 0);
