#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ取込み）
//	ファイル名	:	HsSeismicCalc.h
//	目的		:	地震波の計算。微分、積分、3成分の合成、計測震度
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include "lib/HsMeas/HsEpicenter.h"		// 震央距離と方位(画面の側でも使うので、共通ライブラリにある)

//	以下の関数の「区間」は、途切れのない1つの並び。nCount は点数、dRate は周波数 [Hz]。
//	区間を扱う関数が false を返すのは、引数の誤り、点数の不足、数でない値(NaN、無限大)、メモリ不足のとき。
//	false のときは、出力の内容を使わない。出力先は、入力と同じ場所でもよい

constexpr int64_t	HS_SEISMIC_MIN_POINTS	= 16;		// FFT を使う計算の、区間の点数の下限
constexpr double	HS_INTENSITY_FLOOR		= -3.0;		// 震度の下限(a が 0 に近いとき)

//	長い区間の FFT は、列の短い FFT と行の短い FFT に分けて行う(4段法)。点数と足す 0 の数は分けないときと同じで、
//	結果の違いは丸め誤差だけ。この点数(0 を足した後)以上で分ける。試験で比べるためのもので、ふつうは変えない
constexpr int64_t	HS_SEISMIC_LONG_FFT		= 1 << 18;

void	HsSeismicSetLongFft(int64_t nMinSize);

// 微分する。単位は、入力の単位 / s
bool	HsDifferentiate(const double* pIn, int64_t nCount, double dRate, double* pOut);

// nTimes 回(1 か 2)積分して、周期 dLowCutSec 秒より長い成分を除く。単位は、入力の単位 × s^nTimes
bool	HsIntegrate(const double* pIn, int64_t nCount, double dRate, double dLowCutSec, int nTimes, double* pOut);

// 3成分の二乗和の平方根。点ごとに求める
void	HsVectorSum(const double* pX, const double* pY, const double* pZ, int64_t nCount, double* pOut);

// 計測震度のフィルター(FL × FH × FF)を掛ける。入力は加速度 [gal]
bool	HsIntensityFilter(const double* pIn, int64_t nCount, double dRate, double* pOut);

// フィルターを掛けて3成分を合成した波形から、区間全体の震度(丸める前)を求める。0.3秒に満たない区間は false
bool	HsIntensityOf(const double* pSum, int64_t nCount, double dRate, double& dIntensity);

// 同じ波形から、直前 dWindowSec 秒の震度(丸める前)を1秒ごとに求めて、その1秒の各点に入れる。
// dMax はその中の最大。0.3秒に満たない区間は false
bool	HsIntensitySeries(const double* pSum, int64_t nCount, double dRate, double dWindowSec, double* pOut,
			double& dMax);

// 発表する値にする。小数第3位を四捨五入して、第2位を切り捨てる(負の値は 0 の側へ)
double	HsRoundIntensity(double dIntensity);
