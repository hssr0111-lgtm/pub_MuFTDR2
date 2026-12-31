//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsFuncParserFunc.cpp
//	目的		:	数式の組込み関数(旧 StdMathFunc, EngineFunc, StoreFunc)
//					計算の順序と引数の扱いは旧版のまま。おかしく見える所も変えない
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdlib>
#include <iterator>

#include "lib/HsFuncParser/HsFuncParser.h"
#include "lib/HsMath/HsMathVC6.h"
#include "lib/HsMeas/HsScaleData.h"
#include "lib/base/HsNumText.h"

namespace
{
	//	旧版は定数の式を先にまとめてから掛けていた。同じ丸めになるように、まとめた定数を掛ける
	constexpr double	PI		= 3.14159265358979323846;	// 円周率
	constexpr double	DEG2RAD	= PI / 180.0;				// 度からラジアンへの係数
	constexpr double	RAD2DEG	= 180.0 / PI;				// ラジアンから度への係数

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Min
	// [機能]	旧版の min マクロと同じ。非数の扱いを合わせる
	// [引数]	a	: 値
	//			b	: 値
	// [戻値]	小さい方
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double Min(double a, double b)	{ return HsVcLt(a, b) ? a : b;	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Max
	// [機能]	旧版の max マクロと同じ。非数の扱いを合わせる
	// [引数]	a	: 値
	//			b	: 値
	// [戻値]	大きい方
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double Max(double a, double b)	{ return a > b ? a : b;	}

	// 一般の数学関数===============================================================================
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	calcUseDeg
	// [機能]	三角関数の角度の単位を度にする(UseDeg)
	// [引数]	ptr	: 呼び出し元のパーサー
	// [戻値]	1
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double calcUseDeg(CHsFuncParser* ptr, HsFP_Argument*)
	{
		ptr->m_bDeg = true;
		return 1.0;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	calcUseRad
	// [機能]	三角関数の角度の単位をラジアンにする(UseRad)
	// [引数]	ptr	: 呼び出し元のパーサー
	// [戻値]	1
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double calcUseRad(CHsFuncParser* ptr, HsFP_Argument*)
	{
		ptr->m_bDeg = false;
		return 1.0;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	AngleArg
	// [機能]	角度を引数に取る関数の、最初の引数をラジアンで返す
	// [引数]	ptr		: 呼び出し元のパーサー
	//			pArgs	: 関数の引数
	// [戻値]	角度 [rad]
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double AngleArg(const CHsFuncParser* ptr, const HsFP_Argument* pArgs)
	{
		return ptr->m_bDeg ? pArgs->dValue[0] * DEG2RAD : pArgs->dValue[0];
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	calcSin
	// [機能]	正弦を求める
	// [引数]	ptr		: 呼び出し元のパーサー
	//			pArgs	: [0] 角度(単位は UseDeg、UseRad で決まる)。引数がなければ戻値は 0
	// [戻値]	正弦の値
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double calcSin(CHsFuncParser* ptr, HsFP_Argument* pArgs)	{ return pArgs->nCount < 1 ? 0.0 : HsSin(AngleArg(ptr, pArgs));	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	calcCos
	// [機能]	余弦を求める
	// [引数]	ptr		: 呼び出し元のパーサー
	//			pArgs	: [0] 角度(単位は UseDeg、UseRad で決まる)。引数がなければ戻値は 0
	// [戻値]	余弦の値
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double calcCos(CHsFuncParser* ptr, HsFP_Argument* pArgs)	{ return pArgs->nCount < 1 ? 0.0 : HsCos(AngleArg(ptr, pArgs));	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	calcTan
	// [機能]	正接を求める
	// [引数]	ptr		: 呼び出し元のパーサー
	//			pArgs	: [0] 角度(単位は UseDeg、UseRad で決まる)。引数がなければ戻値は 0
	// [戻値]	正接の値
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double calcTan(CHsFuncParser* ptr, HsFP_Argument* pArgs)	{ return pArgs->nCount < 1 ? 0.0 : HsTan(AngleArg(ptr, pArgs));	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	calcSinH
	// [機能]	双曲線正弦を求める
	// [引数]	ptr		: 呼び出し元のパーサー
	//			pArgs	: [0] 角度(単位は UseDeg、UseRad で決まる)。引数がなければ戻値は 0
	// [戻値]	双曲線正弦の値
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double calcSinH(CHsFuncParser* ptr, HsFP_Argument* pArgs)	{ return pArgs->nCount < 1 ? 0.0 : HsSinh(AngleArg(ptr, pArgs));	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	calcCosH
	// [機能]	双曲線余弦を求める
	// [引数]	ptr		: 呼び出し元のパーサー
	//			pArgs	: [0] 角度(単位は UseDeg、UseRad で決まる)。引数がなければ戻値は 0
	// [戻値]	双曲線余弦の値
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double calcCosH(CHsFuncParser* ptr, HsFP_Argument* pArgs)	{ return pArgs->nCount < 1 ? 0.0 : HsCosh(AngleArg(ptr, pArgs));	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	AngleScale
	// [機能]	逆三角関数の結果にかける係数を返す
	// [引数]	ptr	: 呼び出し元のパーサー
	// [戻値]	度なら RAD2DEG、ラジアンなら 1
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double AngleScale(const CHsFuncParser* ptr)
	{
		return ptr->m_bDeg ? RAD2DEG : 1.0;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	calcASin
	// [機能]	逆正弦を求める
	// [引数]	ptr		: 呼び出し元のパーサー
	//			pArgs	: [0] 値。引数がなければ戻値は 0
	// [戻値]	角度(単位は UseDeg、UseRad で決まる)
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double calcASin(CHsFuncParser* ptr, HsFP_Argument* pArgs)	{ return pArgs->nCount < 1 ? 0.0 : HsAsin(pArgs->dValue[0], AngleScale(ptr));	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	calcACos
	// [機能]	逆余弦を求める
	// [引数]	ptr		: 呼び出し元のパーサー
	//			pArgs	: [0] 値。引数がなければ戻値は 0
	// [戻値]	角度(単位は UseDeg、UseRad で決まる)
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double calcACos(CHsFuncParser* ptr, HsFP_Argument* pArgs)	{ return pArgs->nCount < 1 ? 0.0 : HsAcos(pArgs->dValue[0], AngleScale(ptr));	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	calcATan
	// [機能]	逆正接を求める
	// [引数]	ptr		: 呼び出し元のパーサー
	//			pArgs	: [0] 値。引数がなければ戻値は 0
	// [戻値]	角度(単位は UseDeg、UseRad で決まる)
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double calcATan(CHsFuncParser* ptr, HsFP_Argument* pArgs)	{ return pArgs->nCount < 1 ? 0.0 : HsAtan(pArgs->dValue[0], AngleScale(ptr));	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	calcLog
	// [機能]	自然対数を求める(log)
	// [引数]	pArgs	: [0] 値。引数がなければ戻値は 0
	// [戻値]	対数。値が 0 のときは DBL_MAX
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double calcLog(CHsFuncParser*, HsFP_Argument* pArgs)
	{
		if (pArgs->nCount < 1)
			return 0.0;
		if (HsVcEq(pArgs->dValue[0], 0.0))
			return DBL_MAX;
		return HsLog(pArgs->dValue[0]);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	calcLog10
	// [機能]	常用対数を求める(log10)
	// [引数]	pArgs	: [0] 値。引数がなければ戻値は 0
	// [戻値]	対数。値が 0 のときは DBL_MAX
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double calcLog10(CHsFuncParser*, HsFP_Argument* pArgs)
	{
		if (pArgs->nCount < 1)
			return 0.0;
		if (HsVcEq(pArgs->dValue[0], 0.0))
			return DBL_MAX;
		return HsLog10(pArgs->dValue[0]);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	calcExp
	// [機能]	指数関数を求める
	// [引数]	pArgs	: [0] 値。引数がなければ戻値は 0
	// [戻値]	指数関数
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double calcExp(CHsFuncParser*, HsFP_Argument* pArgs)	{ return pArgs->nCount < 1 ? 0.0 : HsExp(pArgs->dValue[0]);		}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	calcSqrt
	// [機能]	平方根を求める
	// [引数]	pArgs	: [0] 値。引数がなければ戻値は 0
	// [戻値]	平方根
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double calcSqrt(CHsFuncParser*, HsFP_Argument* pArgs)	{ return pArgs->nCount < 1 ? 0.0 : std::sqrt(pArgs->dValue[0]);		}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	calcAbs
	// [機能]	絶対値を求める
	// [引数]	pArgs	: [0] 値。引数がなければ戻値は 0
	// [戻値]	絶対値
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double calcAbs(CHsFuncParser*, HsFP_Argument* pArgs)	{ return pArgs->nCount < 1 ? 0.0 : std::fabs(pArgs->dValue[0]);		}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	calcFloor
	// [機能]	切り下げた整数を求める
	// [引数]	pArgs	: [0] 値。引数がなければ戻値は 0
	// [戻値]	切り下げた整数
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double calcFloor(CHsFuncParser*, HsFP_Argument* pArgs)	{ return pArgs->nCount < 1 ? 0.0 : std::floor(pArgs->dValue[0]);	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	calcCeil
	// [機能]	切り上げた整数を求める
	// [引数]	pArgs	: [0] 値。引数がなければ戻値は 0
	// [戻値]	切り上げた整数
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double calcCeil(CHsFuncParser*, HsFP_Argument* pArgs)	{ return pArgs->nCount < 1 ? 0.0 : std::ceil(pArgs->dValue[0]);		}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	calcPow
	// [機能]	べき乗を求める(pow)
	// [引数]	pArgs	: [0] 底、[1] 指数
	// [戻値]	べき乗。引数が足りなければ 0
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double calcPow(CHsFuncParser*, HsFP_Argument* pArgs)
	{
		return pArgs->nCount < 2 ? 0.0 : HsPow(pArgs->dValue[0], pArgs->dValue[1]);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	calcRound
	// [機能]	小数点以下 n 桁に丸める(round)
	// [引数]	pArgs	: [0] 値、[1] 桁数 n(小数部は切り捨てる)
	// [戻値]	丸めた値。引数が1個、または n が負か非数なら 0。値が有限でなければそのまま
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double calcRound(CHsFuncParser*, HsFP_Argument* pArgs)
	{
		if (pArgs->nCount < 2 || !(pArgs->dValue[1] >= 0.0))
			return 0.0;
		const double	dValue	= pArgs->dValue[0];
		if (!std::isfinite(dValue))
			return dValue;
		// HsFormatF は512桁で打ち切るので、それより大きい n は同じ結果
		const int		nDigit	= static_cast<int>(std::min(pArgs->dValue[1], 512.0));
		return std::strtod(HsFormatF(dValue, nDigit), nullptr);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	calcMod
	// [機能]	剰余を求める(mod)
	// [引数]	pArgs	: [0] 割られる数、[1] 割る数
	// [戻値]	剰余。引数が足りなければ 0
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double calcMod(CHsFuncParser*, HsFP_Argument* pArgs)
	{
		return pArgs->nCount < 2 ? 0.0 : HsFmod(pArgs->dValue[0], pArgs->dValue[1]);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	calcSum
	// [機能]	引数の合計を求める(sum)
	// [引数]	pArgs	: 合計する値
	// [戻値]	合計
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double calcSum(CHsFuncParser*, HsFP_Argument* pArgs)
	{
		double	dVal	= 0.0;
		for (int i = 0; i < pArgs->nCount; ++i)
		{
			dVal += pArgs->dValue[i];
		}
		return dVal;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	calcAvg
	// [機能]	引数の平均を求める(avg)
	// [引数]	ptr		: 呼び出し元のパーサー
	//			pArgs	: 平均する値
	// [戻値]	平均
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double calcAvg(CHsFuncParser* ptr, HsFP_Argument* pArgs)
	{
		double	dVal	= calcSum(ptr, pArgs);
		dVal /= pArgs->nCount;
		return dVal;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	calcStdev
	// [機能]	引数の標準偏差(n-1 で割る)を求める(stdev)
	// [引数]	ptr		: 呼び出し元のパーサー
	//			pArgs	: 対象の値
	// [戻値]	標準偏差
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double calcStdev(CHsFuncParser* ptr, HsFP_Argument* pArgs)
	{
		const double	dAvg	= calcAvg(ptr, pArgs);
		double			dScale	= 1.0;
		// 偏差の2乗の和。あふれたら小さくして計算し直す============================================
		for (;;)
		{
			double	dStd1	= 0.0;
			double	dStd2	= 0.0;
			for (int i = 0; i < pArgs->nCount; ++i)
			{
				const double	dX	= (pArgs->dValue[i] - dAvg) * dScale;
				dStd1 += dX * dX;
				dStd2 += dX;
			}
			// 旧版は途中の値がレジスタに残り、2乗の和が double を超えても計算できた(log(0) の値を含む場合など)。
			// 超えたときは、丸めの変わらない2の累乗で小さくして計算し直す
			if (std::isinf(dStd1) && std::isfinite(dAvg) && dScale == 1.0)
			{
				dScale = 0x1p-600;
				continue;
			}
			return std::sqrt((dStd1 * pArgs->nCount - dStd2 * dScale) / (pArgs->nCount * (pArgs->nCount - 1))) / dScale;
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	calcMin
	// [機能]	引数の最小を求める(min)
	// [引数]	pArgs	: 対象の値
	// [戻値]	最小。引数がなければ DBL_MAX
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double calcMin(CHsFuncParser*, HsFP_Argument* pArgs)
	{
		double	dVal	= DBL_MAX;
		for (int i = 0; i < pArgs->nCount; ++i)
		{
			dVal = Min(dVal, pArgs->dValue[i]);
		}
		return dVal;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	calcMax
	// [機能]	引数の最大を求める(max)
	// [引数]	pArgs	: 対象の値
	// [戻値]	最大。引数がなければ -DBL_MAX
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double calcMax(CHsFuncParser*, HsFP_Argument* pArgs)
	{
		double	dVal	= -DBL_MAX;
		for (int i = 0; i < pArgs->nCount; ++i)
		{
			dVal = Max(dVal, pArgs->dValue[i]);
		}
		return dVal;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	calcValid
	// [機能]	欠測の値を置き換える(valid)
	// [引数]	pArgs	: [0] 値、[1] 欠測のときの値
	// [戻値]	[0] が欠測でなければ [0]、欠測なら [1]。引数が足りなければ 0
	// [備考]	式の中の欠測は非数。0 で割るなどで出る無限大も、有効な値ではないので欠測にする
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double calcValid(CHsFuncParser*, HsFP_Argument* pArgs)
	{
		if (pArgs->nCount < 2)
			return 0.0;
		return std::isfinite(pArgs->dValue[0]) ? pArgs->dValue[0] : pArgs->dValue[1];
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	calcLinerTable
	// [機能]	折れ線の表を引いて、間は直線で補間し、端の外は端の線分を延ばす(LinerTable)
	// [引数]	pArgs	: 点数 n, X1, Y1, ... Xn, Yn, 下限, 上限, 値
	// [戻値]	下限と上限で制限した値。引数が足りないか点数が不正なら 0
	// [備考]	旧版は大きな点数で範囲外を読む
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double calcLinerTable(CHsFuncParser*, HsFP_Argument* pArgs)
	{
		// 引数の確認===============================================================================
		if (pArgs->nCount < 6)
			return 0.0;
		const int	nCnt	= HsFtolInt(pArgs->dValue[0]);
		if (nCnt < 2 || nCnt > HsFP_MAX_ARGUMENT || pArgs->nCount < nCnt * 2 + 4)		// 旧版は大きな点数で範囲外を読む
			return 0.0;
		// 値を含む線分を探す=======================================================================
		int				nPos	= -1;
		const double	dSrc	= pArgs->dValue[2 * nCnt + 3];
		for (int i = 0; i < nCnt; ++i)
		{
			if (HsVcLt(dSrc, pArgs->dValue[2 * i + 1]))
			{
				nPos = i;
				break;
			}
		}
		int	nPos1	= nPos - 1;
		int	nPos2	= nPos;
		if (nPos < 0)
		{
			nPos1 = nCnt - 2;
			nPos2 = nCnt - 1;
		}
		else if (nPos < 1)
		{
			nPos1 = 0;
			nPos2 = 1;
		}
		// 補間と上下限=============================================================================
		const double	dX1	= pArgs->dValue[2 * nPos1 + 1];
		const double	dX2	= pArgs->dValue[2 * nPos2 + 1];
		const double	dY1	= pArgs->dValue[2 * nPos1 + 2];
		const double	dY2	= pArgs->dValue[2 * nPos2 + 2];
		const double	dLM	= pArgs->dValue[2 * nCnt + 1];
		const double	dHM	= pArgs->dValue[2 * nCnt + 2];

		double	dVal	= 0.0;
		if (HsVcNe(dX2, dX1))
			dVal = (dY2 - dY1) / (dX2 - dX1) * (dSrc - dX1) + dY1;
		if (HsVcLt(dVal, dLM))
			dVal = dLM;
		else if (dVal > dHM)
			dVal = dHM;
		return dVal;
	}

	// エンジン関連=================================================================================
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	calcDF
	// [機能]	希釈率を計算する(CalcDF)
	// [引数]	pArgs	: [0]、[1]、[2] 計算式に使う値
	// [戻値]	希釈率。引数が足りなければ 0
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double calcDF(CHsFuncParser*, HsFP_Argument* pArgs)
	{
		if (pArgs->nCount < 3)
			return 0.0;
		const double	C_DW	= 1.0 - pArgs->dValue[2] * (1.9 / 10000.0 / 200.0);
		return (C_DW * pArgs->dValue[1] * 10000 - pArgs->dValue[0]) / (C_DW * pArgs->dValue[2] - pArgs->dValue[0]);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	calcFuelHbarC
	// [機能]	燃料の成分の割合から、H/C の原子数比を求める(CalcFuelHbarC)
	// [引数]	pArgs	: [0] C、[1] H、[2] O の割合
	// [戻値]	H/C。引数が足りなければ 0
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double calcFuelHbarC(CHsFuncParser*, HsFP_Argument* pArgs)
	{
		if (pArgs->nCount < 3)
			return 0.0;
		const double	dSum	= (pArgs->dValue[2] + pArgs->dValue[0]) + pArgs->dValue[1];
		const double	dH		= pArgs->dValue[1] / dSum * 100.0 * (1.0 / 1.008);
		const double	dC		= pArgs->dValue[0] / dSum * 100.0 * (1.0 / 12.01);
		return dH / dC;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	calcFuelObarC
	// [機能]	燃料の成分の割合から、O/C の原子数比を求める(CalcFuelObarC)
	// [引数]	pArgs	: [0] C、[1] H、[2] O の割合
	// [戻値]	O/C。引数が足りなければ 0
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double calcFuelObarC(CHsFuncParser*, HsFP_Argument* pArgs)
	{
		if (pArgs->nCount < 3)
			return 0.0;
		const double	dSum	= (pArgs->dValue[1] + pArgs->dValue[2]) + pArgs->dValue[0];
		const double	dO		= pArgs->dValue[2] / dSum * 100.0 * (1.0 / 16);
		const double	dC		= pArgs->dValue[0] / dSum * 100.0 * (1.0 / 12.01);
		return dO / dC;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	calcStandardAF
	// [機能]	燃料の成分の割合から、理論空燃比を求める(CalcStandardAF)
	// [引数]	ptr		: 呼び出し元のパーサー
	//			pArgs	: [0] C、[1] H、[2] O の割合
	// [戻値]	理論空燃比
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double calcStandardAF(CHsFuncParser* ptr, HsFP_Argument* pArgs)
	{
		const double	dHBC	= calcFuelHbarC(ptr, pArgs);
		const double	dOBC	= calcFuelObarC(ptr, pArgs);
		return ((dHBC * 0.25 + 1.0) - dOBC * 0.5) * 138.0 / ((dHBC * 1.008 + dOBC * 16.0) + 12.01);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	calcLambda
	// [機能]	排気の成分から空気過剰率を求める(CalcLambda)
	// [引数]	pArgs	: [0] K、[1] r、[2] H/C、[3] O/C、[4] CO2 [%]、[5] CO [%]、[6] THC [ppm]
	// [戻値]	空気過剰率。引数が足りないか分母が 0 以下なら 0
	// [備考]	旧版の機械語の計算順にする
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double calcLambda(CHsFuncParser*, HsFP_Argument* pArgs)
	{
		if (pArgs->nCount < 7)
			return 0.0;
		// 引数の取り出し。濃度は比率にする=========================================================
		const double	K	= pArgs->dValue[0];
		const double	r	= pArgs->dValue[1];
		const double	HC	= pArgs->dValue[2];
		const double	OC	= pArgs->dValue[3];
		const double	CO2	= pArgs->dValue[4] * 0.01;
		const double	CO	= pArgs->dValue[5] * 0.01;
		const double	THC	= pArgs->dValue[6] * (1.0 / 1000000);
		// 分母と分子の計算=========================================================================
		// 旧版の機械語の計算順
		const double	X	= CO / K / CO2 + 1;
		const double	S	= CO + CO2;
		const double	P	= r * THC * HC / (X + X) + THC + 1;
		const double	dA	= ((HC * 0.25 + 1) - OC * 0.5) * (P * S) * 4.764;
		if (HsVcLe(dA, 0.0))
			return 0.0;
		const double	Q	= ((HC - (THC + THC)) - (CO + CO) / K / CO2) / X - (OC + OC);
		return ((1.0 - CO * 0.5) - THC + Q * S * 0.25) / dA;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	calcLambdaO2
	// [機能]	酸素濃度から空気過剰率を求める(CalcLambdaO2)
	// [引数]	pArgs	: [0] 排気の O2 濃度、[1] 空気の O2 濃度
	// [戻値]	空気過剰率。引数が足りなければ 0
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double calcLambdaO2(CHsFuncParser*, HsFP_Argument* pArgs)
	{
		if (pArgs->nCount < 2)
			return 0.0;
		const double	exO2	= pArgs->dValue[0];
		const double	airO2	= pArgs->dValue[1];
		return airO2 / (airO2 - exO2);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	calcFlowMass
	// [機能]	定容量採取(CVS)の流量から排出質量を求める(CalcFlowMass)
	// [引数]	pArgs	: [0] 排気の濃度、[1] 空気の濃度、[2] 希釈の係数、[3] CVS の流量 [m3/min]、[4] 密度、
	//						[5] 濃度の単位(1:ppm、2:ppb、他:%)
	// [戻値]	排出質量。引数が足りなければ 0
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double calcFlowMass(CHsFuncParser*, HsFP_Argument* pArgs)
	{
		if (pArgs->nCount < 6)
			return 0.0;
		const double	Cgas	= pArgs->dValue[0];
		const double	Cair	= pArgs->dValue[1];
		const double	DAF		= pArgs->dValue[2];
		const double	CVS		= pArgs->dValue[3] * (1000.0 / 60.0);	// [m3/min] → [L/s] 旧版は定数が先にまとまる
		const double	DENS	= pArgs->dValue[4];
		const int		nFlag	= HsFtolInt(pArgs->dValue[5]);
		// 濃度の単位に合わせた除数-----------------------------------------------------------------
		double			dDiv	= 100.0;
		if (nFlag == 1)
			dDiv = 1000000.0;
		else if (nFlag == 2)
			dDiv = 1000000000.0;
		return (Cgas - Cair * DAF) / dDiv * DENS * CVS;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	calcEGR1
	// [機能]	EGR率 [%] を求める。分母は排気と空気の濃度の差(CalcEGR)
	// [引数]	pArgs	: [0] 排気の濃度、[1] 吸気の濃度、[2] 空気の濃度
	// [戻値]	EGR率。引数が足りないか、排気の濃度が他の2つ以下なら 0
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double calcEGR1(CHsFuncParser*, HsFP_Argument* pArgs)
	{
		if (pArgs->nCount < 3)
			return 0.0;
		const double	Cex		= pArgs->dValue[0];
		const double	Cin		= pArgs->dValue[1];
		const double	Cair	= pArgs->dValue[2];
		if (HsVcLe(Cex, Cair))
			return 0.0;
		if (HsVcLe(Cex, Cin))
			return 0.0;
		return (Cin - Cair) / (Cex - Cair) * 100;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	calcEGR2
	// [機能]	EGR率 [%] を求める。分母は排気と吸気の濃度の差(CalcEGR2)
	// [引数]	pArgs	: [0] 排気の濃度、[1] 吸気の濃度、[2] 空気の濃度
	// [戻値]	EGR率。引数が足りないか、排気の濃度が他の2つ以下なら 0
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double calcEGR2(CHsFuncParser*, HsFP_Argument* pArgs)
	{
		if (pArgs->nCount < 3)
			return 0.0;
		const double	Cex		= pArgs->dValue[0];
		const double	Cin		= pArgs->dValue[1];
		const double	Cair	= pArgs->dValue[2];
		if (HsVcLe(Cex, Cair))
			return 0.0;
		if (HsVcLe(Cex, Cin))
			return 0.0;
		return (Cin - Cair) / (Cex - Cin) * 100;
	}

	// 動粘度の温度補正 (JIS K2283-1993 附属書1)====================================================
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	logEx
	// [機能]	負の値では 0 にする常用対数
	// [引数]	x	: 値
	// [戻値]	log10(x)。x が負なら 0
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double logEx(double x)
	{
		return HsVcLt(x, 0.0) ? 0.0 : HsLog10(x);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	LogExMul
	// [機能]	logEx(x) * k を求める
	// [引数]	x	: 対数をとる値
	//			k	: かける値
	// [戻値]	積
	// [備考]	旧版は対数を丸める前に掛けていた
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double LogExMul(double x, double k)
	{
		return HsVcLt(x, 0.0) ? 0.0 * k : HsLog10(x, k);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SubLogEx
	// [機能]	a - logEx(x) を求める
	// [引数]	a	: 引かれる値
	//			x	: 対数をとる値
	// [戻値]	差
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double SubLogEx(double a, double x)
	{
		return HsVcLt(x, 0.0) ? a : HsSubLog10(a, x);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CalcVisZ
	// [機能]	動粘度から、温度補正の式に使う Z を求める
	// [引数]	dVis	: 動粘度 [mm2/s]
	// [戻値]	Z
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double CalcVisZ(double dVis)
	{
		const double	dC	= HsExp(-1.14883 - 2.65868 * dVis);
		const double	dD	= HsExp(-0.0038138 - 12.5645 * dVis);
		const double	dE	= HsExp(5.46491 - 37.6289 * dVis);
		const double	dF	= HsExp(13.0458 - 74.6851 * dVis);
		const double	dG	= HsExp(37.4619 - 192.643 * dVis);
		const double	dH	= HsExp(80.4945 - 400.468 * dVis);
		// 動粘度の範囲ごとの補正項-----------------------------------------------------------------
		if (dVis >= 2.0)
			return dVis + 0.7;
		if (dVis >= 1.65)
			return (dVis + dC) + 0.7;
		if (dVis >= 0.9)
			return (dVis + dC) + 0.7 - dD;
		if (dVis >= 0.3)
			return (dVis + dC) + 0.7 - dD + dE;
		if (dVis >= 0.24)
			return (dVis + dC) + 0.7 - dD + dE - dF + dG;
		if (dVis >= 0.21)
			return (dVis + dC) + 0.7 - dD + dE - dF + dG - dH;
		return dVis;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CalcVisAB
	// [機能]	2つの温度の動粘度から、温度と動粘度の関係式の定数を求める
	// [引数]	dA		: 定数 A の格納先
	//			dB		: 定数 B の格納先
	//			dTemp1	: 1点目の温度 [℃]
	//			dVis1	: 1点目の動粘度
	//			dTemp2	: 2点目の温度 [℃]
	//			dVis2	: 2点目の動粘度
	// [戻値]	true:成功、false:値が不正
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool CalcVisAB(double& dA, double& dB, double dTemp1, double dVis1, double dTemp2, double dVis2)
	{
		const double	dT1K	= 273.15 + dTemp1;
		const double	dT2K	= 273.15 + dTemp2;
		const double	dZ1		= CalcVisZ(dVis1);
		const double	dZ2		= CalcVisZ(dVis2);
		if (HsVcLt(dZ1, 0) || HsVcLt(dZ2, 0) || HsVcLt(dT1K, 0) || HsVcLt(dT2K, 0))
			return false;
		const double	dL1		= logEx(logEx(dZ1));
		const double	dNum	= SubLogEx(dL1, logEx(dZ2));
		const double	dT2L	= logEx(dT2K);
		dB = dNum / SubLogEx(dT2L, dT1K);
		dA = LogExMul(dT1K, dB) + dL1;
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	calcVIS
	// [機能]	2点の温度と動粘度から、指定の温度の動粘度を推定する(CalcVIS)
	// [引数]	pArgs	: [0] 温度1 [℃]、[1] 動粘度1、[2] 温度2 [℃]、[3] 動粘度2、[4] 計算温度 [℃]
	// [戻値]	動粘度。引数が足りないか、値が矛盾するときは 0
	// [備考]	引数が4個のときは、計算温度に [4] の前の呼出しの値(なければ 0)が使われる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double calcVIS(CHsFuncParser*, HsFP_Argument* pArgs)
	{
		if (pArgs->nCount < 4)
			return 0.0;
		// 引数の取り出しと確認=====================================================================
		const double	dTemp1		= pArgs->dValue[0];
		const double	dVis1		= pArgs->dValue[1];
		const double	dTemp2		= pArgs->dValue[2];
		const double	dVis2		= pArgs->dValue[3];
		double			dCalcTemp	= pArgs->dValue[4];

		if (HsVcEq(dTemp1, dTemp2) || HsVcLt(dVis1, 0.0) || HsVcLt(dVis2, 0.0) || (dTemp1 > dTemp2 && dVis1 > dVis2)
			|| (HsVcLt(dTemp1, dTemp2) && HsVcLt(dVis1, dVis2)))
			return 0.0;
		// 定数を求めて、指定の温度の Z を計算======================================================
		double	dA	= 0.0;
		double	dB	= 0.0;
		if (!CalcVisAB(dA, dB, dTemp1, dVis1, dTemp2, dVis2))
			return 0.0;
		dCalcTemp += 273.15;
		const double	dZ	= HsPow(10.0, HsPow(10.0, dA - LogExMul(dCalcTemp, dB)));
		const double	dZZ	= dZ - 0.7;
		// Z から動粘度へ戻す=======================================================================
		if (dVis1 >= 2.0 && dVis2 >= 2.0)
			return dZZ;
		const double	dZ2	= dZZ * dZZ;
		// 3乗が double を超えるとき、旧版はレジスタの広い指数で計算して exp が 0 になる
		if (std::isfinite(dZZ) && dZZ > 1.0e100)
			return dZZ;
		return dZZ - HsExp((dZ2 * 0.6119 - (dZZ * 3.295 + 0.7487)) - dZ2 * dZZ * 0.3193);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SatPressure
	// [機能]	飽和水蒸気圧を求める(Sonntagの式)
	// [引数]	dT	: 温度 [℃]
	// [戻値]	飽和水蒸気圧 [hPa]
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double SatPressure(double dT)
	{
		dT += 273.15;
		return HsExp((HsLog(dT, 2.433502) + ((16.635794 - 6096.9385 / dT) - dT * 2.711193E-2)) + dT * dT * 1.6739528E-5);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	calcSatPressure
	// [機能]	飽和水蒸気圧を求める(CalcSatPressure)
	// [引数]	pArgs	: [0] 温度 [℃]
	// [戻値]	飽和水蒸気圧 [hPa]。引数が1個でなければ 0
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double calcSatPressure(CHsFuncParser*, HsFP_Argument* pArgs)
	{
		return pArgs->nCount != 1 ? 0.0 : SatPressure(pArgs->dValue[0]);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	calcHumidity
	// [機能]	乾球と湿球の温度から相対湿度を求める(CalcHumidity)
	// [引数]	pArgs	: [0] 乾球温度 [℃]、[1] 湿球温度 [℃]、[2] 大気圧 [hPa]
	// [戻値]	相対湿度 [%]。引数が3個でなければ 0
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double calcHumidity(CHsFuncParser*, HsFP_Argument* pArgs)
	{
		if (pArgs->nCount != 3)
			return 0.0;
		const double	T_DRY	= pArgs->dValue[0];
		const double	T_WET	= pArgs->dValue[1];
		const double	P_ATM	= pArgs->dValue[2];
		const double	PWdry	= SatPressure(T_DRY);
		const double	PWwet	= SatPressure(T_WET);
		const double	PWsat	= PWwet - (T_DRY - T_WET) * P_ATM * (0.5 / 1006.6);
		return PWsat / PWdry * 100;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	calcAbsHumidity
	// [機能]	乾球と湿球の温度から絶対湿度を求める(CalcAbsHumidity)
	// [引数]	pArgs	: [0] 乾球温度 [℃]、[1] 湿球温度 [℃]、[2] 大気圧 [hPa]
	// [戻値]	絶対湿度
	// [備考]	引数の個数は調べない(旧版と同じ。足りない分は前の呼出しの値か 0。配列の中なので安全)
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double calcAbsHumidity(CHsFuncParser*, HsFP_Argument* pArgs)
	{
		const double	T_DRY	= pArgs->dValue[0];
		const double	T_WET	= pArgs->dValue[1];
		const double	P_ATM	= pArgs->dValue[2];
		const double	PWwet	= SatPressure(T_WET);
		const double	PWsat	= PWwet - (T_DRY - T_WET) * P_ATM * (0.5 / 1006.6);
		return PWsat * (18.015 / 29.064 * 1000) / (P_ATM - PWsat);
	}

	// データの蓄積と直線回帰=======================================================================
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	calcInitStoreFuc
	// [機能]	蓄積データをすべて消す(InitStoreFuc)
	// [引数]	ptr	: 呼び出し元のパーサー
	// [戻値]	0
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double calcInitStoreFuc(CHsFuncParser* ptr, HsFP_Argument*)
	{
		for (int i = 0; i < HsFP_MAX_STORE; ++i)
		{
			ptr->GetStore(i).RemoveAll();
		}
		return 0.0;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	calcStoreData
	// [機能]	指定の格納先にデータを1つ蓄積する(StoreData)
	// [引数]	ptr		: 呼び出し元のパーサー
	//			pArgs	: [0] 格納先の番号、[1] 値、[2] 0.5 より大きければ追加、そうでなければ格納先を消す
	// [戻値]	格納先の最後の値。1点だけのときや、引数が不正なときは 0
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double calcStoreData(CHsFuncParser* ptr, HsFP_Argument* pArgs)
	{
		if (pArgs->nCount != 3)
			return 0.0;
		const int	nIdx	= HsFtolInt(pArgs->dValue[0]);
		if (nIdx < 0 || nIdx >= HsFP_MAX_STORE)
			return 0.0;
		CHsDoubleArray&	data	= ptr->GetStore(nIdx);
		if (pArgs->dValue[2] > 0.5)
			data.Add(pArgs->dValue[1]);
		else
			data.RemoveAll();
		if (data.GetUpperBound() > 0)		// 1点だけのときは 0
			return data[data.GetUpperBound()];
		return 0.0;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	InnerProduct
	// [機能]	内積を求める。旧 CHsMathFit::CalcInnerProduct と同じ足し方
	// [引数]	nNum	: 要素数
	//			u		: 配列
	//			v		: 配列
	// [戻値]	内積
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double InnerProduct(int64_t nNum, const double* u, const double* v)
	{
		double			s		= 0;
		const int64_t	nNum5	= nNum % 5;
		int64_t			i		= 0;
		for (; i < nNum5; ++i)
			s += u[i] * v[i];
		for (i = nNum5; i < nNum; i += 5)
			// 5個ずつ、旧版の機械語と同じ順に足す
			s += u[i] * v[i] + u[i + 1] * v[i + 1] + u[i + 3] * v[i + 3] + u[i + 4] * v[i + 4] + u[i + 2] * v[i + 2];
		return s;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CalcRegress
	// [機能]	最小二乗法で直線の切片と傾きを求める。QR 分解(ハウスホルダー変換)を使う
	// [引数]	vAns	: 結果。[0] 切片、[1] 傾き。0 で初期化して渡す
	//			nNum	: 点数
	//			vX		: X の値
	//			vY		: Y の値
	// [戻値]	true:成功、false:メモリー不足
	// [備考]	旧 CalcRegress の次数1、定数項あり、ピボットなし。階数が足りないと旧版は一部が不定。ここでは 0 にする
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool CalcRegress(double (&vAns)[2], int64_t nNum, const double* vX, const double* vY)
	{
		// 作業配列の準備。列は定数項、X、Y=========================================================
		constexpr int	M	= 2;
		CHsDoubleArray	aWork;
		if (!aWork.SetSize(nNum * (M + 1)))
			return false;
		double*	x[M + 1];
		for (int j = 0; j <= M; ++j)
			x[j] = aWork.GetData() + nNum * j;
		for (int64_t i = 0; i < nNum; ++i)
		{
			x[0][i] = 1;
			x[1][i] = HsVcNe(vX[i], 0) ? vX[i] : 0.0;
			x[M][i] = vY[i];
		}
		// 各列を直交変換する=======================================================================
		double	normsq[M];
		for (int j = 0; j < M; ++j)
			normsq[j] = InnerProduct(nNum, x[j], x[j]);
		int	r	= 0;
		for (int k = 0; k < M; ++k)
		{
			if (HsVcEq(normsq[k], 0))
				continue;
			double*	v	= x[k];
			// 独立でない列は使わない---------------------------------------------------------------
			double	u	= InnerProduct(nNum - r, &v[r], &v[r]);
			if (HsVcLt(u / normsq[k], DBL_EPSILON * DBL_EPSILON))
				continue;
			x[r] = v;
			u = std::sqrt(u);
			if (HsVcLt(v[r], 0))
				u = -u;
			v[r] += u;
			const double	t	= 1 / (v[r] * u);
			// 残りの列に変換をかける---------------------------------------------------------------
			for (int j = k + 1; j <= M; ++j)
			{
				double*			w	= x[j];
				const double	s	= t * InnerProduct(nNum - r, &v[r], &w[r]);
				for (int64_t i = r; i < nNum; ++i)
					w[i] -= s * v[i];
			}
			v[r] = -u;
			++r;
		}
		// 後退代入=================================================================================
		for (int j = r - 1; j >= 0; --j)
		{
			double	s	= x[M][j];
			for (int i = j + 1; i < r; ++i)
				s -= x[i][j] * vAns[i];
			vAns[j] = s / x[j][j];
		}
		return true;
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	蓄積データの回帰で返す値
	//-----------------------------------------------------------------------------------------------------------------
	enum class EHsStoreResult { Slope, Intercept, Count };

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CalcStored
	// [機能]	2つの蓄積データの直線回帰をする
	// [引数]	ptr		: 呼び出し元のパーサー
	//			pArgs	: [0] Y の格納先、[1] X の格納先、[2] 必要な最小の点数
	//			eResult	: 返す値の種類
	// [戻値]	傾き、切片、点数のいずれか。条件を満たさなければ 0
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double CalcStored(CHsFuncParser* ptr, const HsFP_Argument* pArgs, EHsStoreResult eResult)
	{
		// 引数の確認===============================================================================
		if (pArgs->nCount != 3)
			return 0.0;
		const int	nIdxY	= HsFtolInt(pArgs->dValue[0]);
		const int	nIdxX	= HsFtolInt(pArgs->dValue[1]);
		const int	nCntMIN	= HsFtolInt(pArgs->dValue[2]);
		if (nIdxY < 0 || nIdxY >= HsFP_MAX_STORE || nIdxX < 0 || nIdxX >= HsFP_MAX_STORE || nIdxY == nIdxX)
			return 0.0;
		// 蓄積データの取り出し=====================================================================
		const CHsDoubleArray&	aY		= ptr->GetStore(nIdxY);
		const CHsDoubleArray&	aX		= ptr->GetStore(nIdxX);
		const int64_t			nSize	= std::min(aY.GetSize(), aX.GetSize());
		if (nSize < std::max(2, nCntMIN))
			return 0.0;
		if (eResult == EHsStoreResult::Count)
			return static_cast<double>(nSize);
		double	dvAns[2]	= { 0.0, 0.0 };
		if (!CalcRegress(dvAns, nSize, aX.GetData(), aY.GetData()))
			return 0.0;
		return eResult == EHsStoreResult::Slope ? dvAns[1] : dvAns[0];
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	calcSlopeStoreData
	// [機能]	蓄積データの回帰の傾きを返す(CalcSlopeStoreData)
	// [引数]	ptr		: 呼び出し元のパーサー
	//			pArgs	: CalcStored と同じ
	// [戻値]	傾き
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double calcSlopeStoreData(CHsFuncParser* ptr, HsFP_Argument* pArgs)			{ return CalcStored(ptr, pArgs, EHsStoreResult::Slope);		}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	calcInterceptStoreData
	// [機能]	蓄積データの回帰の切片を返す(CalcInterceptStoreData)
	// [引数]	ptr		: 呼び出し元のパーサー
	//			pArgs	: CalcStored と同じ
	// [戻値]	切片
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double calcInterceptStoreData(CHsFuncParser* ptr, HsFP_Argument* pArgs)		{ return CalcStored(ptr, pArgs, EHsStoreResult::Intercept);	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	calcCountRegressStoreData
	// [機能]	回帰に使える点数を返す(CountRegressStoreData)
	// [引数]	ptr		: 呼び出し元のパーサー
	//			pArgs	: CalcStored と同じ
	// [戻値]	点数
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double calcCountRegressStoreData(CHsFuncParser* ptr, HsFP_Argument* pArgs)	{ return CalcStored(ptr, pArgs, EHsStoreResult::Count);		}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	組込み関数の表。式の中の名前と実体の対応
	//-----------------------------------------------------------------------------------------------------------------
	const HsFP_FuncTable	s_aFunctions[]	=
	{
		{ "UseDeg",					calcUseDeg },
		{ "UseRad",					calcUseRad },
		{ "sin",					calcSin },
		{ "cos",					calcCos },
		{ "tan",					calcTan },
		{ "asin",					calcASin },
		{ "acos",					calcACos },
		{ "atan",					calcATan },
		{ "sinh",					calcSinH },
		{ "cosh",					calcCosH },
		{ "log",					calcLog },
		{ "log10",					calcLog10 },
		{ "exp",					calcExp },
		{ "sqrt",					calcSqrt },
		{ "pow",					calcPow },
		{ "abs",					calcAbs },
		{ "floor",					calcFloor },
		{ "ceil",					calcCeil },
		{ "round",					calcRound },
		{ "mod",					calcMod },
		{ "sum",					calcSum },
		{ "avg",					calcAvg },
		{ "stdev",					calcStdev },
		{ "min",					calcMin },
		{ "max",					calcMax },
		{ "valid",					calcValid },
		{ "LinerTable",				calcLinerTable },
		{ "CalcDF",					calcDF },
		{ "CalcFuelHbarC",			calcFuelHbarC },
		{ "CalcFuelObarC",			calcFuelObarC },
		{ "CalcStandardAF",			calcStandardAF },
		{ "CalcLambda",				calcLambda },
		{ "CalcLambdaO2",			calcLambdaO2 },
		{ "CalcFlowMass",			calcFlowMass },
		{ "CalcEGR",				calcEGR1 },
		{ "CalcEGR2",				calcEGR2 },
		{ "CalcVIS",				calcVIS },
		{ "CalcSatPressure",		calcSatPressure },
		{ "CalcHumidity",			calcHumidity },
		{ "CalcAbsHumidity",		calcAbsHumidity },
		{ "InitStoreFuc",			calcInitStoreFuc },
		{ "StoreData",				calcStoreData },
		{ "CalcSlopeStoreData",		calcSlopeStoreData },
		{ "CalcInterceptStoreData",	calcInterceptStoreData },
		{ "CountRegressStoreData",	calcCountRegressStoreData },
		{ "",						nullptr },
	};

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	ステップを複数のスレッドに分けて呼んでよい関数。実装を読んで確かめたものだけを載せる。
	//			引数の個数より後ろの欄を読むもの(CalcVIS, CalcAbsHumidity)は、引数を作り始めるときに欄が全部 0 になる。
	//			UseDeg、UseRad、InitStoreFuc、StoreData はパーサーの状態を書き換え、
	//			CalcSlopeStoreData、CalcInterceptStoreData、CountRegressStoreData は蓄積した値で結果が変わるので載せない
	//-----------------------------------------------------------------------------------------------------------------
	const HsFPCustFunc	s_aPure[]	=
	{
		calcSin, calcCos, calcTan, calcASin, calcACos, calcATan, calcSinH, calcCosH, calcLog, calcLog10, calcExp,
		calcSqrt, calcPow, calcAbs, calcFloor, calcCeil, calcRound, calcMod, calcSum, calcAvg, calcStdev, calcMin,
		calcMax, calcLinerTable, calcDF, calcFuelHbarC, calcFuelObarC, calcStandardAF, calcLambda, calcLambdaO2,
		calcFlowMass, calcEGR1, calcEGR2, calcVIS, calcSatPressure, calcHumidity, calcAbsHumidity, calcValid,
	};
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsFPStandardFunctions
// [機能]	組込み関数の表を返す
// [引数]	なし
// [戻値]	表の先頭。最後の行は fptr が nullptr
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
const HsFP_FuncTable* HsFPStandardFunctions()
{
	return s_aFunctions;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsFPIsPureFunction
// [機能]	状態を持たない組込み関数かを調べる
// [引数]	pFunc	: 組込み関数
// [戻値]	true:純粋な関数の一覧にある
// [備考]	後から追加した関数は false
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsFPIsPureFunction(HsFPCustFunc pFunc)
{
	return std::find(std::begin(s_aPure), std::end(s_aPure), pFunc) != std::end(s_aPure);
}
