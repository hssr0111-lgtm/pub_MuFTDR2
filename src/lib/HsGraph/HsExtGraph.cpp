//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsExtGraph.cpp
//	目的		:	詳細グラフの設定、.grp の読み書き、配置と描画命令の計算。
//					整数への切捨てと画素への換算の順序は旧版と同じにする
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "lib/HsGraph/HsExtGraph.h"

#include <algorithm>
#include <cfloat>
#include <climits>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "lib/HsMeas/HsValueText.h"
#include "lib/HsMeas/HsDateTime.h"
#include "lib/base/HsNumText.h"

namespace
{
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	目盛、座標、文字の限界値
	//-----------------------------------------------------------------------------------------------------------------
	constexpr int		FONT_FIELDS		= 14;
	constexpr double	MAX_MAJOR_TICKS	= 10000.0;		// これより細かい目盛は描かない
	constexpr double	MAX_MINOR_TICKS	= 100000.0;
	constexpr int		MAX_AUTO_DECIMALS	= 15;			// 桁をそろえるときの小数の桁の上限
	constexpr int		MAX_DECIMALS	= 100;
	constexpr int		MAX_COORD		= 1 << 24;		// 描画先に渡す座標の範囲
	constexpr int		MAX_FONT		= 8000;			// 文字の高さの上限(画素)
	constexpr int		MIN_FONT_DRAW	= 10;			// これ以下の指定の数値と軸ラベルは描かない
	constexpr int		PAPER_DPI		= 300;			// 用紙を選んだときの解像度
	constexpr int		PAPER_MARGIN	= 10;			// 用紙の大きさが同じとみなす差 [0.01mm]
	// 用紙の幅と高さ [0.01mm]。A4 横、A4 縦、レター横、レター縦
	constexpr int		PAPER_SIZE[HS_EXT_PAPERS][2]	=
		{ { 29700, 21000 }, { 21000, 29700 }, { 27940, 21590 }, { 21590, 27940 } };

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Sat
	// [機能]	整数を int の範囲に丸める
	// [引数]	n	: 値
	// [戻値]	丸めた値
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int Sat(int64_t n)
	{
		return static_cast<int>(std::clamp<int64_t>(n, INT_MIN, INT_MAX));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Coord
	// [機能]	座標を描画先に渡せる範囲に丸める
	// [引数]	n	: 座標
	// [戻値]	-MAX_COORD ～ MAX_COORD の値
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int Coord(int64_t n)
	{
		return static_cast<int>(std::clamp<int64_t>(n, -MAX_COORD, MAX_COORD));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MulDivRound
	// [機能]	nValue * nNum / nDen を四捨五入で求める(Win32 の MulDiv と同じ)
	// [引数]	nValue	: 掛けられる値
	//			nNum	: 掛ける値
	//			nDen	: 割る値
	// [戻値]	結果、表せないときは -1
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int MulDivRound(int nValue, int nNum, int nDen)
	{
		if (nDen == 0)
		{
			return -1;
		}
		int64_t	n	= static_cast<int64_t>(nValue) * nNum;
		int64_t	d	= nDen;
		if (d < 0)
		{
			n	= -n;
			d	= -d;
		}
		const int64_t	q	= n >= 0 ? (n + d / 2) / d : -((-n + d / 2) / d);
		return (q > INT_MAX || q < INT_MIN) ? -1 : static_cast<int>(q);
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	0.01mm と画素の換算
	//-----------------------------------------------------------------------------------------------------------------
	struct PageMap
	{
		int		nPxW, nPxH;		// 用紙の画素数
		int		nHmW, nHmH;		// 用紙の 0.01mm

		int X(int n) const			{ return MulDivRound(n, nPxW, nHmW);	}
		int Y(int n) const			{ return MulDivRound(n, nPxH, nHmH);	}
		int BackX(int n) const		{ return MulDivRound(n, nHmW, nPxW);	}
		int BackY(int n) const		{ return MulDivRound(n, nHmH, nPxH);	}
		// 1/10 ポイントの2倍(twip)を画素にする
		int FontHeight(int nHeight) const
		{
			const int	n	= Y(MulDivRound(Sat(static_cast<int64_t>(nHeight) * 2), 2540, 1440));
			return std::clamp(n, -MAX_FONT, MAX_FONT);
		}
	};

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	0.01mm の矩形
	//-----------------------------------------------------------------------------------------------------------------
	struct HmRect
	{
		int		l, t, r, b;
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	LayerHm
	// [機能]	層の矩形を 0.01mm で求める
	// [引数]	layer	: 層の設定
	//			nHmW	: 用紙の幅 [0.01mm]
	//			nHmH	: 用紙の高さ [0.01mm]
	// [戻値]	矩形
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	HmRect LayerHm(const CHsExtGraphLayer& layer, int nHmW, int nHmH)
	{
		HmRect	rc;
		rc.l = HsValueToInt(static_cast<double>(nHmW) * layer.dLeft / 100.0);
		rc.t = HsValueToInt(static_cast<double>(nHmH) * layer.dTop / 100.0);
		rc.r = Sat(static_cast<int64_t>(rc.l) + HsValueToInt(static_cast<double>(nHmW) * layer.dWidth / 100.0));
		rc.b = Sat(static_cast<int64_t>(rc.t) + HsValueToInt(static_cast<double>(nHmH) * layer.dHeight / 100.0));
		return rc;
	}

	// 軸===========================================================================================
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	軸の位置と向き
	//-----------------------------------------------------------------------------------------------------------------
	struct AxisGeometry
	{
		int		xs, ys, xe, ye;		// 始点と終点(0.01mm)
		bool	bX;					// 下X軸。false は左Y軸
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	AxisAngle
	// [機能]	軸の向きを求める
	// [引数]	nDx	: 軸の始点から終点への横の差
	//			nDy	: 軸の始点から終点への縦の差
	// [戻値]	上を基準に右回りの角度 [度]
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double AxisAngle(int nDx, int nDy)
	{
		double	d	= 90.0 + std::atan2(static_cast<double>(nDy), static_cast<double>(nDx)) * (180.0 / 3.14159265358979323846);
		if (d < -180.0)
		{
			d += 360.0;
		}
		if (d > 180.0)
		{
			d -= 360.0;
		}
		return d;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	LabelEscapement
	// [機能]	軸の向きから、軸ラベルの回転角を求める
	// [引数]	dAngle	: 軸の向き [度]
	// [戻値]	回転角 [0.1度]
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int LabelEscapement(double dAngle)
	{
		return -HsValueToInt(dAngle - 90.0) * 10;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Radian
	// [機能]	度をラジアンにする
	// [引数]	d	: 角度 [度]
	// [戻値]	角度 [rad]
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double Radian(double d)
	{
		return d * (3.14159265358979323846 / 180.0);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CanStep
	// [機能]	目盛を繰り返せる指定かを調べる
	// [引数]	dStart	: 最初の値
	//			dEnd	: 最後の値
	//			dStep	: 間隔
	//			dLimit	: 繰り返しの回数の上限
	// [戻値]	false:終わらない指定か、極端に細かい指定
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool CanStep(double dStart, double dEnd, double dStep, double dLimit)
	{
		if (!(dStart <= dEnd))
		{
			return true;		// 1回も回らない
		}
		return dStep > 0.0 && (dEnd - dStart) / dStep <= dLimit;
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	軸の範囲の矩形
	//			旧版の軸の範囲。面積のないものは無視する
	//-----------------------------------------------------------------------------------------------------------------
	struct Bounds
	{
		int		l = 0, t = 0, r = 0, b = 0;

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	Bounds::Line
		// [機能]	2点を結ぶ線を含む矩形を作る
		// [引数]	x1	: 始点の X
		//			y1	: 始点の Y
		//			x2	: 終点の X
		//			y2	: 終点の Y
		// [戻値]	矩形
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		static Bounds Line(int x1, int y1, int x2, int y2)
		{
			Bounds	rc	= { std::min(x1, x2), std::min(y1, y2), std::max(x1, x2), std::max(y1, y2) };
			// 幅か高さのどちらかを1広げる
			if (static_cast<int64_t>(rc.r) - rc.l < 1)
			{
				rc.r = Sat(static_cast<int64_t>(rc.r) + 1);
			}
			else
			{
				rc.b = Sat(static_cast<int64_t>(rc.b) + 1);
			}
			return rc;
		}
		bool IsEmpty() const	{ return r <= l || b <= t;	}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	Bounds::Unite
		// [機能]	矩形を合わせて広げる
		// [引数]	a	: 合わせる矩形。空なら何もしない
		// [戻値]	なし
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void Unite(const Bounds& a)
		{
			if (a.IsEmpty())
			{
				return;
			}
			if (IsEmpty())
			{
				*this = a;
				return;
			}
			l = std::min(l, a.l);
			t = std::min(t, a.t);
			r = std::max(r, a.r);
			b = std::max(b, a.b);
		}
	};

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	目盛の数値の大きさ
	//-----------------------------------------------------------------------------------------------------------------
	struct TickSize
	{
		int		nWidth	= 0;		// 数値の最大の幅
		int		nHeight	= 0;
		int		nLeft	= INT_MAX;	// 数値の左端。数値がなければ INT_MAX
	};

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	位置をそろえて後で描く、縦軸の項目名
	//-----------------------------------------------------------------------------------------------------------------
	struct YTitle
	{
		const CHsExtGraphAxis*	pAxis;	// 軸の設定
		int		x, y;					// 基準の位置(画素)。x は項目名の右端
		int		nEsc;					// 文字の向き
		int		nLeft;					// 層の左端(0.01mm)
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TickText
	// [機能]	目盛の数値の文字列を作る
	// [引数]	d			: 値
	//			nDecPlace	: 小数点の桁。負は %g
	// [戻値]	文字列
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	CHsString TickText(double d, int nDecPlace)
	{
		return nDecPlace < 0 ? HsFormatG(d) : HsFormatF(d, std::min(nDecPlace, MAX_DECIMALS));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	DecimalsOf
	// [機能]	値を表すのに要る小数の桁を返す
	// [引数]	d	: 値
	// [戻値]	桁(0～MAX_AUTO_DECIMALS)
	// [備考]	有効10桁で見るので、足し算の誤差(0.30000000000000004 など)では増えない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int DecimalsOf(double d)
	{
		const CHsString	str	= HsFormatG(d, 10);
		const char*		p	= str.GetData();
		const char*		pExp	= std::strchr(p, 'e');
		const char*		pEnd	= pExp ? pExp : p + str.GetLength();
		const char*		pDot	= std::strchr(p, '.');
		int				n		= pDot ? static_cast<int>(pEnd - pDot) - 1 : 0;
		if (pExp)
		{
			n -= std::atoi(pExp + 1);
		}
		return std::clamp(n, 0, MAX_AUTO_DECIMALS);
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	1つの軸の数値でそろえる形式
	//-----------------------------------------------------------------------------------------------------------------
	struct TickFormat
	{
		int		nDec	= 0;		// 小数の桁(指数の形式では仮数の桁)
		int		nExp	= 0;		// 指数
		bool	bZero	= false;	// 指数の形式で、全部の値が 0
		double	dSnap	= 0.0;		// 絶対値がこれより小さい値は 0 にする(足し算の誤差)
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MakeTickFormat
	// [機能]	軸の全部の数値から、そろえる桁と指数を決める
	// [引数]	axis	: 軸の設定(形式は標準でないこと)
	//			adValue	: 描く値
	// [戻値]	形式
	// [備考]	指数は絶対値が最大の値に合わせ、仮数を 10 未満にする
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	TickFormat MakeTickFormat(const CHsExtGraphAxis& axis, const CHsArray<double>& adValue)
	{
		TickFormat	format;
		format.dSnap	= std::fabs(axis.dInc) * 1e-9;
		const bool	bAuto	= axis.nDecPlace < 0;
		format.nDec		= bAuto ? 0 : std::min(axis.nDecPlace, MAX_DECIMALS);
		double	dMax	= 0.0;
		for (int64_t i = 0; i < adValue.GetSize(); ++i)
		{
			if (std::fabs(adValue[i]) >= format.dSnap)
			{
				dMax = std::max(dMax, std::fabs(adValue[i]));
			}
		}
		double	dUnit	= 1.0;
		if (axis.nTickFormat == HS_EXT_TICK_EXPONENT)
		{
			if (!(dMax > 0.0) || !std::isfinite(dMax))
			{
				format.bZero = true;
				return format;
			}
			format.nExp	= static_cast<int>(std::floor(std::log10(dMax)));
			dUnit		= std::pow(10.0, format.nExp);
			// 丸めて 10 になるときは、指数を1つ上げる
			const CHsString	strMax	= bAuto ? HsFormatG(dMax / dUnit, 10) : HsFormatF(dMax / dUnit, format.nDec);
			if (std::fabs(std::atof(strMax.GetData())) >= 10.0)
			{
				++format.nExp;
				dUnit = std::pow(10.0, format.nExp);
			}
		}
		if (bAuto)
		{
			for (int64_t i = 0; i < adValue.GetSize(); ++i)
			{
				if (std::fabs(adValue[i]) >= format.dSnap)
				{
					format.nDec = std::max(format.nDec, DecimalsOf(adValue[i] / dUnit));
				}
			}
		}
		return format;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FormatTick
	// [機能]	そろえた形式で、数値の本体と指数の文字列を作る
	// [引数]	axis	: 軸の設定
	//			format	: MakeTickFormat の結果
	//			d		: 値
	//			strExp	: 指数の出力先。指数がなければ空
	// [戻値]	本体の文字列
	// [備考]	指数を付ける軸の 0 は "0" だけ
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	CHsString FormatTick(const CHsExtGraphAxis& axis, const TickFormat& format, double d, CHsString& strExp)
	{
		strExp.Empty();
		if (format.bZero)
		{
			return "0";
		}
		// 指数が 0 の軸は、×10^0 を付けない
		const bool	bExponent	= axis.nTickFormat == HS_EXT_TICK_EXPONENT && format.nExp != 0;
		if (std::fabs(d) < format.dSnap || d == 0.0)
		{
			d = 0.0;
			if (bExponent)
			{
				return "0";
			}
		}
		if (bExponent)
		{
			d /= std::pow(10.0, format.nExp);
		}
		CHsString	str	= HsFormatF(d, format.nDec);
		// 丸めて 0 になった負の値の符号は付けない
		if (str.GetData()[0] == '-' && !std::strpbrk(str.GetData(), "123456789"))
		{
			str = HsFormatF(0.0, format.nDec);
		}
		if (bExponent)
		{
			str += "\xC3\x97" "10";		// ×10
			strExp.Format("%d", format.nExp);
		}
		return str;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	DrawTickLabels
	// [機能]	目盛の数値を描く
	// [引数]	canvas		: 描画先
	//			map			: 0.01mm と画素の換算
	//			axis		: 軸の設定
	//			style		: 全軸で共通の設定
	//			geo			: 軸の位置
	//			dAngle		: 軸の向き [度]
	//			dAngleTick	: 目盛の向き [度]
	// [戻値]	数値の最大の幅と高さ
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	TickSize DrawTickLabels(IHsExtGraphCanvas& canvas, const PageMap& map, const CHsExtGraphAxis& axis,
		const CHsExtGraphStyle& style, const AxisGeometry& geo, double dAngle, double dAngleTick)
	{
		// 軸の向きと長さ、繰り返しの範囲===========================================================
		const double	sinA	= std::sin(Radian(dAngle));
		const double	cosA	= std::cos(Radian(dAngle));
		const double	sinT	= std::sin(Radian(dAngleTick));
		const double	cosT	= std::cos(Radian(dAngleTick));
		const int		xs		= map.X(geo.xs);
		const int		ys		= map.Y(geo.ys);
		const double	dx		= static_cast<double>(map.X(geo.xe)) - xs;
		const double	dy		= static_cast<double>(map.Y(geo.ye)) - ys;
		const double	dLenR	= std::sqrt(dy * dy + dx * dx) / (axis.dTo - axis.dFrom);
		const double	dStart	= axis.bUseFirstTick ? axis.dFirstTick : axis.dFrom;
		const double	dEnd	= axis.dTo;
		const double	dStep	= axis.dInc;

		// 数値の位置のずれと寄せ方=================================================================
		int	nCell	= 0;
		int	nMaxW	= 0;
		canvas.SetFont(axis.fontTick, map.FontHeight(axis.fontTick.nHeight), axis.fontTick.nEscapement, nCell, nMaxW);

		int				xOff	= map.X(HsValueToInt(static_cast<double>(style.nMajorLength) * cosT));
		int				yOff	= map.Y(HsValueToInt(static_cast<double>(style.nMajorLength) * sinT));
		const bool		bOut	= axis.bMajorOutside || axis.bMinorOutside;
		EHsExtAlignX	eAlign	= EHsExtAlignX::Center;
		if (geo.bX)
		{
			if (!bOut)
			{
				yOff = 0;
			}
		}
		else
		{
			eAlign	= EHsExtAlignX::Right;
			if (!bOut)
			{
				xOff = 0;
			}
			xOff = Sat(static_cast<int64_t>(xOff) - nMaxW / 5);
			yOff = Sat(static_cast<int64_t>(yOff) - nCell / 2);
		}

		// 大目盛ごとに数値を描く===================================================================
		TickSize	size;
		size.nHeight = nCell;
		if (!CanStep(dStart, dEnd, dStep, MAX_MAJOR_TICKS))
		{
			return size;
		}
		const SHsExtRect	rcPage	= { 0, 0, map.nPxW, map.nPxH };
		// 桁や指数をそろえるときは、先に軸の全部の値を調べる
		TickFormat	format;
		if (axis.nTickFormat != HS_EXT_TICK_STANDARD)
		{
			CHsArray<double>	adValue;
			for (double dL = dStart; dL <= dEnd; dL += dStep)
			{
				if (!(dL < axis.dFrom))
				{
					adValue.Add(dL);
				}
				if (!(dL + dStep > dL))
				{
					break;
				}
			}
			format = MakeTickFormat(axis, adValue);
		}
		// 指数の文字。軸の文字の 0.7 倍
		CHsGraphFont	fontExp	= axis.fontTick;
		fontExp.nHeight	= fontExp.nHeight * 7 / 10;
		const double	dTurn	= Radian(axis.fontTick.nEscapement / 10.0);
		for (double dL = dStart; dL <= dEnd; dL += dStep)
		{
			if (!(dL < axis.dFrom))
			{
				CHsString	str;
				CHsString	strExp;
				if (axis.nTickFormat != HS_EXT_TICK_STANDARD)
				{
					str = FormatTick(axis, format, dL, strExp);
				}
				else
				{
					// 横軸は時間。6桁で隣の目盛と区別できないときは桁を増やす
					const bool	bDigits	= geo.bX && axis.nDecPlace < 0 && HsTimeDigits(dL, dStep) > 6;
					str = bDigits ? HsFormatG(dL, std::min(HsTimeDigits(dL, dStep) + 2, 15))
						: TickText(dL, axis.nDecPlace);
				}
				const int	x	= Sat(static_cast<int64_t>(xs)
					+ HsValueToInt((dL - axis.dFrom) * dLenR * sinA) + xOff);
				const int	y	= Sat(static_cast<int64_t>(ys)
					- HsValueToInt((dL - axis.dFrom) * dLenR * cosA) + yOff);
				int	cx	= 0;
				int	cy	= 0;
				if (strExp.IsEmpty())
				{
					canvas.Text(Coord(x), Coord(y), str, eAlign, false, style.dwColor, rcPage);
					canvas.GetTextSize(str, cx, cy);
				}
				else
				{
					// 本体と指数の幅を測り、合わせた幅で寄せる
					canvas.GetTextSize(str, cx, cy);
					const int	nBase	= cx;
					int			nExpCell	= 0;
					int			nExpMax		= 0;
					canvas.SetFont(fontExp, map.FontHeight(fontExp.nHeight), fontExp.nEscapement, nExpCell, nExpMax);
					int	ex	= 0;
					int	ey	= 0;
					canvas.GetTextSize(strExp, ex, ey);
					cx	+= ex;
					canvas.SetFont(axis.fontTick, map.FontHeight(axis.fontTick.nHeight), axis.fontTick.nEscapement, nCell, nMaxW);
					const int	nRaise	= nCell / 10;
					if (!canvas.TextExponent(Coord(x), Coord(y), str, strExp, eAlign, nRaise, style.dwColor))
					{
						// 文字の向き(左回り)に沿って、左端と指数の位置を求める
						const double	dLeft	= eAlign == EHsExtAlignX::Right ? cx : cx / 2.0;
						const int		x0		= Coord(x - HsValueToInt(dLeft * std::cos(dTurn)));
						const int		y0		= Coord(y + HsValueToInt(dLeft * std::sin(dTurn)));
						canvas.Text(x0, y0, str, EHsExtAlignX::Left, false, style.dwColor, rcPage);
						canvas.SetFont(fontExp, map.FontHeight(fontExp.nHeight), fontExp.nEscapement, nExpCell, nExpMax);
						canvas.Text(
							Coord(x0 + static_cast<int64_t>(HsValueToInt(nBase * std::cos(dTurn) - nRaise * std::sin(dTurn)))),
							Coord(y0 - static_cast<int64_t>(HsValueToInt(nBase * std::sin(dTurn) + nRaise * std::cos(dTurn)))),
							strExp, EHsExtAlignX::Left, false, style.dwColor, rcPage);
						canvas.SetFont(axis.fontTick, map.FontHeight(axis.fontTick.nHeight), axis.fontTick.nEscapement, nCell, nMaxW);
					}
				}
				size.nWidth = std::max(size.nWidth, cx);
				size.nLeft	= std::min(size.nLeft, Coord(x) - (eAlign == EHsExtAlignX::Right ? cx : cx / 2));
			}
			// 間隔が小さすぎて値が進まないときは打ち切る
			if (!(dL + dStep > dL))
			{
				break;
			}
		}
		return size;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	DrawAxis
	// [機能]	下X軸か左Y軸を、軸線、目盛、数値、軸ラベルの順に描く
	// [引数]	canvas	: 描画先
	//			map		: 0.01mm と画素の換算
	//			axis	: 軸の設定
	//			style	: 全軸で共通の設定
	//			geo		: 軸の位置
	//			rcLayer	: 層の矩形 [0.01mm]
	//			pTitle	: nullptr でなければ軸ラベルは描かず、置く位置を返す。描くものがなければ pAxis は変えない
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void DrawAxis(IHsExtGraphCanvas& canvas, const PageMap& map, const CHsExtGraphAxis& axis,
		const CHsExtGraphStyle& style, const AxisGeometry& geo, const HmRect& rcLayer, YTitle* pTitle = nullptr)
	{
		// 線の太さ、向き、長さ=====================================================================
		const int		nAxisW	= map.Y(style.nAxisWidth);
		const int		nMajorW	= map.Y(style.nMajorWidth);
		const int		nMinorW	= map.Y(style.nMinorWidth);
		const int		nDx		= Sat(static_cast<int64_t>(geo.xe) - geo.xs);
		const int		nDy		= Sat(static_cast<int64_t>(geo.ye) - geo.ys);
		const double	dAngle		= AxisAngle(nDx, nDy);
		// 目盛の向き。軸に対し右回り
		const double	dAngleTick	= dAngle + (geo.bX ? 90.0 : -90.0) - 90.0;
		const double	sinA	= std::sin(Radian(dAngle));
		const double	cosA	= std::cos(Radian(dAngle));
		const double	sinT	= std::sin(Radian(dAngleTick));
		const double	cosT	= std::cos(Radian(dAngleTick));
		const double	dLen	= std::sqrt(static_cast<double>(nDy) * nDy + static_cast<double>(nDx) * nDx);
		const double	dLenR	= dLen / (axis.dTo - axis.dFrom);
		const int		xs		= map.X(geo.xs);
		const int		ys		= map.Y(geo.ys);
		const int		xe		= map.X(geo.xe);
		const int		ye		= map.Y(geo.ye);
		Bounds			bounds	= Bounds::Line(xs, ys, xe, ye);

		// 目盛の長さ(画素)
		const int	nMajorX	= HsValueToInt(static_cast<double>(style.nMajorLength) * cosT);
		const int	nMajorY	= HsValueToInt(static_cast<double>(style.nMajorLength) * sinT);
		const int	nMinorX	= HsValueToInt(static_cast<double>(style.nMinorLength) * cosT);
		const int	nMinorY	= HsValueToInt(static_cast<double>(style.nMinorLength) * sinT);
		struct Offset
		{
			int	x, y;
		};
		const auto	Len	= [&](bool bShow, int x, int y)
		{
			return bShow ? Offset{ map.X(x), map.Y(y) } : Offset{ 0, 0 };
		};
		const Offset	majorOut	= Len(axis.bMajorOutside, nMajorX, nMajorY);
		const Offset	minorOut	= Len(axis.bMinorOutside, nMinorX, nMinorY);
		const Offset	majorIn		= Len(axis.bMajorInside, nMajorX, nMajorY);
		const Offset	minorIn		= Len(axis.bMinorInside, nMinorX, nMinorY);

		// 目盛を描く処理の定義---------------------------------------------------------------------
		// 軸上の値 d の位置に目盛を1本描く
		const auto	Tick	= [&](double d, const Offset& in, const Offset& out, bool bBounds)
		{
			const int64_t	x	= static_cast<int64_t>(xs) + map.X(HsValueToInt((d - axis.dFrom) * dLenR * sinA));
			const int64_t	y	= static_cast<int64_t>(ys)
				+ map.Y(Sat(-static_cast<int64_t>(HsValueToInt((d - axis.dFrom) * dLenR * cosA))));
			const int		x1	= Coord(x - in.x);
			const int		y1	= Coord(y - in.y);
			const int		x2	= Coord(x + out.x);
			const int		y2	= Coord(y + out.y);
			canvas.Line(x1, y1, x2, y2);
			if (bBounds)
			{
				bounds.Unite(Bounds::Line(x1, y1, x2, y2));
			}
		};

		// 軸線と目盛の描画=========================================================================
		const double	dStart	= axis.bUseFirstTick ? axis.dFirstTick : axis.dFrom;
		const double	dEnd	= axis.dTo;
		const double	dStepL	= axis.dInc;
		const double	dStepS	= dStepL / (static_cast<double>(axis.nMinorTicks) + 1.0);
		// 小目盛が終わらない指定や極端に多い指定は、小目盛を描かない
		const bool		bMinor	= dStepS > 0.0 && std::isfinite(dStepS)
			&& (dEnd - std::min(dStart, axis.dFrom)) / dStepS <= MAX_MINOR_TICKS;

		canvas.SetPen(EHsExtPen::Axis, nAxisW, style.dwColor);
		canvas.Line(Coord(xs), Coord(ys), Coord(xe), Coord(ye));
		// 大目盛と、その間の小目盛-----------------------------------------------------------------
		if (CanStep(dStart, dEnd, dStepL, MAX_MAJOR_TICKS))
		{
			for (double dL = dStart; dL <= dEnd; dL += dStepL)
			{
				if (bMinor)
				{
					canvas.SetPen(EHsExtPen::Axis, nMinorW, style.dwColor);
					for (double dS = dL + dStepS; dS < dL + dStepL; dS += dStepS)
					{
						if (dS >= dEnd)
						{
							break;
						}
						if (!(dS < axis.dFrom))
						{
							Tick(dS, minorIn, minorOut, true);
						}
						if (!(dS + dStepS > dS))
						{
							break;
						}
					}
				}
				if (!(dL < axis.dFrom))
				{
					canvas.SetPen(EHsExtPen::Axis, nMajorW, style.dwColor);
					Tick(dL, majorIn, majorOut, true);
				}
				if (!(dL + dStepL > dL))
				{
					break;
				}
			}
		}
		// 最初の大目盛より前の小目盛
		if (dStart > axis.dFrom && bMinor)
		{
			canvas.SetPen(EHsExtPen::Axis, nMinorW, style.dwColor);
			for (double dS = dStart - dStepS; dS >= axis.dFrom; dS -= dStepS)
			{
				Tick(dS, minorIn, minorOut, false);
				if (!(dS - dStepS < dS))
				{
					break;
				}
			}
		}

		// 目盛の数値===============================================================================
		if (axis.fontTick.nHeight <= MIN_FONT_DRAW)
		{
			return;
		}
		const TickSize	size	= DrawTickLabels(canvas, map, axis, style, geo, dAngle, dAngleTick);
		if (axis.fontLabel.nHeight <= MIN_FONT_DRAW)
		{
			return;
		}
		// 軸ラベル=================================================================================
		// 軸と目盛を囲む矩形の辺の中央から、数値の大きさだけ離す
		int	x	= static_cast<int>((static_cast<int64_t>(bounds.l) + bounds.r) / 2);
		int	y	= static_cast<int>((static_cast<int64_t>(bounds.t) + bounds.b) / 2);
		if (geo.bX)
		{
			y = HsValueToInt(bounds.b + size.nHeight * 1.2);
		}
		else
		{
			x = HsValueToInt(bounds.l - size.nWidth * 1.2);
		}
		// 0.01mm(層の左上が原点)を経由する
		const int	xHm		= Sat(static_cast<int64_t>(map.BackX(x)) - rcLayer.l);
		const int	yHm		= Sat(static_cast<int64_t>(map.BackY(y)) - rcLayer.t);
		const int	xText	= map.X(Sat(static_cast<int64_t>(rcLayer.l) + xHm));
		const int	yText	= map.Y(Sat(static_cast<int64_t>(rcLayer.t) + yHm));
		const int	nEsc	= LabelEscapement(dAngle);
		int			nCell	= 0;
		int			nMaxW	= 0;
		canvas.SetFont(axis.fontLabel, map.FontHeight(axis.fontLabel.nHeight), nEsc, nCell, nMaxW);
		if (pTitle)
		{
			// 数値(なければ軸と目盛)の左端から、文字の高さの 0.4 倍だけ離す
			*pTitle = { &axis, Sat(static_cast<int64_t>(std::min(size.nLeft, bounds.l)) - nCell * 2 / 5), Coord(yText),
				nEsc, rcLayer.l };
			return;
		}
		canvas.Text(Coord(xText), Coord(yText), axis.strLabel, EHsExtAlignX::Center, !geo.bX, style.dwColor,
			SHsExtRect{ 0, 0, map.nPxW, map.nPxH });
	}

	// 曲線=========================================================================================
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	PosOfTime
	// [機能]	時間などの値をデータ番号にする
	// [引数]	data	: 対象のデータ
	//			nMode	: X軸の単位
	//			dTime	: 値
	// [戻値]	データ番号
	// [備考]	データ番号単位は旧版と同じく丸めない(負は大きな番号になり、何も描かれない)
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int64_t PosOfTime(const CHsDataMF& data, int nMode, double dTime)
	{
		if (nMode == HS_TIME_MODE_DATANUM)
		{
			return static_cast<uint32_t>(HsValueToInt(dTime));
		}
		return data.GetPos(nMode, dTime);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	DrawSeries
	// [機能]	系列の曲線を1本描く
	// [引数]	canvas	: 描画先
	//			map		: 0.01mm と画素の換算
	//			data	: 対象のデータ
	//			series	: 系列の設定
	//			layer	: 系列を描く層
	//			axisX	: X軸の設定
	//			nMode	: X軸の単位
	//			nOrigin	: 起点のデータ番号
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void DrawSeries(IHsExtGraphCanvas& canvas, const PageMap& map, const CHsDataMF& data, const CHsExtGraphSeries& series,
		const CHsExtGraphLayer& layer, const CHsExtGraphAxis& axisX, int nMode, int64_t nOrigin)
	{
		// データの範囲の決定=======================================================================
		const int	nCh	= data.Tag2Index(series.strTag);
		if (nCh < 0)
		{
			return;
		}
		const double	dStartTime	= data.GetTime(nMode, nOrigin);
		const int64_t	nStart		= PosOfTime(data, nMode, dStartTime + axisX.dFrom);
		const int64_t	nEnd		= PosOfTime(data, nMode, dStartTime + axisX.dTo);
		if (nStart > nEnd)
		{
			return;
		}
		// 座標の換算の準備=========================================================================
		const HmRect		rc		= LayerHm(layer, map.nHmW, map.nHmH);
		const SHsExtRect	rcPx	= { map.X(rc.l), map.Y(rc.t), map.X(rc.r), map.Y(rc.b) };
		const int64_t		nPixels	= static_cast<int64_t>(rcPx.nRight) - rcPx.nLeft;
		if (nPixels == 0)
		{
			return;
		}
		const double	dX1		= axisX.dFrom;
		const double	dY1		= (layer.axisY.dFrom - series.dOffset) / series.dSlope;
		const double	dY2		= (layer.axisY.dTo - series.dOffset) / series.dSlope;
		const double	dRX		= static_cast<double>(Sat(static_cast<int64_t>(rc.r) - rc.l)) / (axisX.dTo - dX1);
		const double	dRY		= static_cast<double>(Sat(static_cast<int64_t>(rc.b) - rc.t)) / (dY2 - dY1);
		const auto		HmX		= [&](int64_t i)
		{
			return Sat(static_cast<int64_t>(rc.l) + HsValueToInt((data.GetTime(nMode, i) - dStartTime - dX1) * dRX));
		};
		const auto		PxY		= [&](double dValue)
		{
			return Coord(map.Y(Sat(static_cast<int64_t>(rc.b) - HsValueToInt((dValue - dY1) * dRY))));
		};

		// 線の指定と始点===========================================================================
		if (layer.bClip)
		{
			canvas.SetClip(rcPx);
		}
		canvas.SetPen(EHsExtPen::Series, map.Y(series.nLineWidth), series.dwColor);

		int	x	= Coord(map.X(HmX(nStart)));
		int	y	= PxY(data.GetData(nCh, nStart, false));

		// 曲線=====================================================================================
		const int64_t	nLast	= std::min(nEnd, data.GetAbsSteps());
		// 共通の時間軸でないグループは、元の点を数える。i は行で、始まる位置 [nStart, nLast) の点
		const CHsDataGroup*	pGroup	= data.IsCommonAxisChannel(nCh) ? nullptr : &data.GetGroup(data.GetChannelGroup(nCh));
		const int64_t	nFrom	= pGroup ? pGroup->RowFrom(nStart) : nStart;
		const int64_t	nTo		= pGroup ? pGroup->RowFrom(nLast) : nLast;
		const int64_t	nSkip	= (pGroup ? pGroup->RowFrom(nEnd) - nFrom : nEnd - nStart) / nPixels * 2 / 3;
		const auto		Value	= [&](int64_t i)
		{
			return pGroup ? data.GetRowValue(nCh, i) : data.GetData(nCh, i, false);
		};
		const auto		PosOf	= [&](int64_t i)
		{
			return pGroup ? std::max<int64_t>(pGroup->RowStart(i), 0) : i;
		};
		// 範囲の端の位置の値を、前後の元の点を直線で結んで求める(クリップしない層でも外に線を出さない)
		const auto		Edge	= [&](int64_t nPos)
		{
			const int64_t	nRow	= pGroup->RowAt(nPos);
			const int64_t	nNext	= std::min(nRow + 1, pGroup->m_nRows - 1);
			const int64_t	nA		= PosOf(nRow);
			const int64_t	nB		= PosOf(nNext);
			const double	dA		= Value(nRow);
			return nB <= nA || nPos <= nA ? dA
				: dA + (Value(nNext) - dA) * static_cast<double>(nPos - nA) / static_cast<double>(nB - nA);
		};
		if (pGroup)
		{
			y = PxY(nSkip < 3 ? Edge(nStart) : Value(pGroup->RowAt(nStart)));
		}
		// 1画素あたりの点が少ないときは、全点を結ぶ
		if (nSkip < 3 && pGroup)
		{
			const auto	LineTo	= [&](int64_t nPos, double dValue)
			{
				const int	xNext	= Coord(map.X(HmX(nPos)));
				const int	yNext	= PxY(dValue);
				canvas.Line(x, y, xNext, yNext);
				x = xNext;
				y = yNext;
			};
			for (int64_t i = nFrom; i < nTo; ++i)
			{
				LineTo(PosOf(i), Value(i));
			}
			// 右端は、次の点との間を結ぶ。データの終わりより後は引かない
			const int64_t	nRight	= std::min(nLast, data.GetAbsSteps() - 1);
			if (nRight > nStart)
			{
				LineTo(nRight, Edge(nRight));
			}
		}
		else if (nSkip < 3)
		{
			// 終点は含まない
			for (int64_t i = nStart; i < nLast; ++i)
			{
				const int	xNext	= Coord(map.X(HmX(i)));
				const int	yNext	= PxY(data.GetData(nCh, i, false));
				canvas.Line(x, y, xNext, yNext);
				x = xNext;
				y = yNext;
			}
		}
		else
		{
			// nSkip 点ごとに、次の1点を区切りにする(区切りの点は集計しない)。端数は描かない
			int64_t	nCnt	= 0;
			double	dMin	= DBL_MAX;
			double	dMax	= -DBL_MAX;
			double	dSum	= 0.0;
			// 区切りの間の最小、最大、合計を集計する-----------------------------------------------
			for (int64_t i = nFrom; i < nTo; ++i)
			{
				if (nCnt < nSkip)
				{
					const double	d	= Value(i);
					dMin = dMin < d ? dMin : d;
					dMax = dMax > d ? dMax : d;
					dSum += d;
					++nCnt;
					continue;
				}
				// 最小と最大の縦線と、平均を結ぶ線を描く-------------------------------------------
				const double	dAvg	= dSum / static_cast<double>(nCnt);
				const int		xNext	= Coord(map.X(HmX(PosOf(i))));
				const int		yAvg	= PxY(dAvg);
				const int		yMin	= PxY(dMin);
				const int		yMax	= PxY(dMax);
				if (yMin != yMax)
				{
					canvas.Line(xNext, yMin, xNext, yMax);
				}
				canvas.Line(x, y, xNext, yAvg);
				x		= xNext;
				y		= yAvg;
				nCnt	= 0;
				dMin	= DBL_MAX;
				dMax	= -DBL_MAX;
				dSum	= 0.0;
			}
		}
		if (layer.bClip)
		{
			canvas.ResetClip();
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	DrawYTitles
	// [機能]	縦軸の項目名を描く。層の左端が同じ軸は、一番左の位置にそろえる
	// [引数]	canvas	: 描画先
	//			map		: 0.01mm と画素の換算
	//			dwColor	: 色
	//			aTitle	: 項目名と、軸ごとの位置
	// [戻値]	なし
	// [備考]	用紙の左へはみ出すときは、用紙の中で止める
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void DrawYTitles(IHsExtGraphCanvas& canvas, const PageMap& map, uint32_t dwColor, const CHsArray<YTitle>& aTitle)
	{
		const SHsExtRect	rcPage	= { 0, 0, map.nPxW, map.nPxH };
		for (int64_t i = 0; i < aTitle.GetSize(); ++i)
		{
			const YTitle&	title	= aTitle[i];
			int				x		= title.x;
			for (int64_t j = 0; j < aTitle.GetSize(); ++j)
			{
				if (aTitle[j].nLeft == title.nLeft)
				{
					x = std::min(x, aTitle[j].x);
				}
			}
			const CHsExtGraphAxis&	axis	= *title.pAxis;
			int						nCell	= 0;
			int						nMaxW	= 0;
			int						cx		= 0;
			int						cy		= 0;
			canvas.SetFont(axis.fontLabel, map.FontHeight(axis.fontLabel.nHeight), title.nEsc, nCell, nMaxW);
			canvas.GetTextSize(axis.strLabel, cx, cy);
			canvas.Text(std::max(x, cy), title.y, axis.strLabel, EHsExtAlignX::Center, true, dwColor, rcPage);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SeriesName
	// [機能]	線の名前(凡例の文字列)を作る
	// [引数]	data	: 対象のデータ
	//			series	: 系列の設定
	//			nCh		: 系列のチャンネル
	// [戻値]	コメント。空ならデータ名と振り切れの印
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	CHsString SeriesName(const CHsDataMF& data, const CHsExtGraphSeries& series, int nCh)
	{
		return series.strComment.IsEmpty()
			? data.GetChannel(nCh).GetDataName() + data.GetChannel(nCh).GetClipMark() : series.strComment;
	}

	// .grp の読み書き==============================================================================
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	.grp のセクション名
	//-----------------------------------------------------------------------------------------------------------------
	const char*	SEC_MAIN	= "Graph";
	const char*	SEC_DATA	= "Graph Data";
	const char*	SEC_AXIS	= "Axis";
	const char*	SEC_AXISX	= "X-Axis";

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	GetFont
	// [機能]	書体の指定を読む
	// [引数]	profile	: .grp の内容
	//			pszSec	: セクション名
	//			pszKey	: キー名
	//			font	: 読込み先。欄の数が違えば変えない
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void GetFont(const CHsProfile& profile, const char* pszSec, const char* pszKey, CHsGraphFont& font)
	{
		CHsString	str;
		profile.Get(pszSec, pszKey, str);
		if (str.GetFieldCount(',') != FONT_FIELDS)
		{
			return;
		}
		const auto	Int		= [&](int i) { return str.GetField(',', i).Int(); };
		const auto	Byte	= [&](int i) { return static_cast<uint8_t>(str.GetField(',', i).Int()); };
		font.nHeight			= Int(0);
		font.nWidth				= Int(1);
		font.nEscapement		= Int(2);
		font.nOrientation		= Int(3);
		font.nWeight			= Int(4);
		font.byItalic			= Byte(5);
		font.byUnderline		= Byte(6);
		font.byStrikeOut		= Byte(7);
		font.byCharSet			= Byte(8);
		font.byOutPrecision		= Byte(9);
		font.byClipPrecision	= Byte(10);
		font.byQuality			= Byte(11);
		font.byPitchAndFamily	= Byte(12);
		font.strFace			= str.GetField(',', 13);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SetFont
	// [機能]	書体の指定を書く
	// [引数]	profile	: .grp の内容
	//			pszSec	: セクション名
	//			pszKey	: キー名
	//			font	: 書く指定
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void SetFont(CHsProfile& profile, const char* pszSec, const char* pszKey, const CHsGraphFont& font)
	{
		CHsString	str;
		str.Format("%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%s", font.nHeight, font.nWidth, font.nEscapement,
			font.nOrientation, font.nWeight, font.byItalic, font.byUnderline, font.byStrikeOut, font.byCharSet,
			font.byOutPrecision, font.byClipPrecision, font.byQuality, font.byPitchAndFamily, font.strFace.GetData());
		profile.Set(pszSec, pszKey, str.GetData());
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FixInc
	// [機能]	目盛の間隔を使える値に直す
	// [引数]	dFrom	: 軸の始点の値
	//			dTo		: 軸の終点の値
	//			dInc	: 間隔
	// [戻値]	直した間隔。0 は範囲全体にし、符号を範囲の向きに合わせる
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double FixInc(double dFrom, double dTo, double dInc)
	{
		if (dInc > -DBL_EPSILON && dInc < DBL_EPSILON)
		{
			dInc = dTo - dFrom;
		}
		if ((dTo < dFrom && dInc > 0) || (dTo > dFrom && dInc < 0))
		{
			dInc = -dInc;
		}
		return dInc;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	LoadAxis
	// [機能]	軸1本の設定を読む
	// [引数]	profile	: .grp の内容
	//			pszSec	: セクション名
	//			axis	: 読込み先。ファイルにない項目は変えない
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void LoadAxis(const CHsProfile& profile, const char* pszSec, CHsExtGraphAxis& axis)
	{
		profile.Get(pszSec, "From", axis.dFrom);
		profile.Get(pszSec, "To", axis.dTo);
		profile.Get(pszSec, "Major Increment", axis.dInc);
		axis.dInc = FixInc(axis.dFrom, axis.dTo, axis.dInc);
		profile.GetB(pszSec, "Use First Tick", axis.bUseFirstTick);
		profile.Get(pszSec, "First Tick", axis.dFirstTick);
		profile.Get(pszSec, "Number of Minor Ticks", axis.nMinorTicks);
		profile.Get(pszSec, "Tick Decimal", axis.nDecPlace);
		axis.nTickFormat = HS_EXT_TICK_STANDARD;		// キーがなければ標準
		profile.Get(pszSec, "Tick Format", axis.nTickFormat);
		if (axis.nTickFormat < HS_EXT_TICK_STANDARD || axis.nTickFormat > HS_EXT_TICK_EXPONENT)
		{
			axis.nTickFormat = HS_EXT_TICK_STANDARD;
		}
		profile.GetB(pszSec, "Show Major Inside", axis.bMajorInside);
		profile.GetB(pszSec, "Show Major Outside", axis.bMajorOutside);
		profile.GetB(pszSec, "Show Minor Inside", axis.bMinorInside);
		profile.GetB(pszSec, "Show Minor Outside", axis.bMinorOutside);
		GetFont(profile, pszSec, "Tick Label Font", axis.fontTick);
		profile.Get(pszSec, "Label Text", axis.strLabel);
		GetFont(profile, pszSec, "Label Font", axis.fontLabel);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SaveAxis
	// [機能]	軸1本の設定を書く
	// [引数]	profile		: .grp の内容
	//			pszSec		: セクション名
	//			axis		: 書く設定
	//			nEscapement	: 軸の向きで決まる軸ラベルの回転角 [0.1度]
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void SaveAxis(CHsProfile& profile, const char* pszSec, const CHsExtGraphAxis& axis, int nEscapement)
	{
		profile.Set(pszSec, "From", axis.dFrom);
		profile.Set(pszSec, "To", axis.dTo);
		profile.Set(pszSec, "Major Increment", FixInc(axis.dFrom, axis.dTo, axis.dInc));
		profile.SetB(pszSec, "Use First Tick", axis.bUseFirstTick);
		profile.Set(pszSec, "First Tick", axis.dFirstTick);
		profile.Set(pszSec, "Number of Minor Ticks", axis.nMinorTicks);
		profile.Set(pszSec, "Tick Decimal", axis.nDecPlace);
		// 標準で元のファイルにもキーがなければ、書かない(旧版の形式のまま)
		if (axis.nTickFormat != HS_EXT_TICK_STANDARD || profile.HasKey(pszSec, "Tick Format"))
		{
			profile.Set(pszSec, "Tick Format", axis.nTickFormat);
		}
		profile.SetB(pszSec, "Show Major Inside", axis.bMajorInside);
		profile.SetB(pszSec, "Show Major Outside", axis.bMajorOutside);
		profile.SetB(pszSec, "Show Minor Inside", axis.bMinorInside);
		profile.SetB(pszSec, "Show Minor Outside", axis.bMinorOutside);
		SetFont(profile, pszSec, "Tick Label Font", axis.fontTick);
		profile.Set(pszSec, "Label Text", axis.strLabel.GetData());
		CHsGraphFont	fontLabel	= axis.fontLabel;
		fontLabel.nEscapement = nEscapement;
		SetFont(profile, pszSec, "Label Font", fontLabel);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ParseSeries
	// [機能]	.grp の CH 行(タブ区切り)から系列の設定を作る
	// [引数]	str		: CH 行の値
	//			series	: 読込み先
	// [戻値]	なし
	// [備考]	欠けた欄の扱いは旧版と同じ
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void ParseSeries(const CHsString& str, CHsExtGraphSeries& series)
	{
		// タグ、層の番号、線の太さ-----------------------------------------------------------------
		series.strTag		= str.GetField('\t', 0);
		const CHsString	strLayer	= str.GetField('\t', 1);
		series.nLayer		= strLayer.IsEmpty() ? -1 : strLayer.Int();
		series.nLineWidth	= str.GetField('\t', 2).Int();
		// 色は "R:G:B"-----------------------------------------------------------------------------
		const CHsString	strColor	= str.GetField('\t', 3);
		if (strColor.GetFieldCount(':') > 2)
		{
			const auto	Part	= [&](int i)
			{
				return static_cast<uint32_t>(std::clamp(strColor.GetField(':', i).Int(), 0, 255));
			};
			series.dwColor = (Part(0) << 16) | (Part(1) << 8) | Part(2);
		}
		// 凡例の文字と切抜きの指定-----------------------------------------------------------------
		series.strComment	= str.GetField('\t', 4);
		series.bClip		= str.GetField('\t', 5).Int() > 0;
		// 目盛の値への換算(旧版は slope と offset を単精度で読む)。空の欄は既定値のまま------------
		const CHsString	strSlope	= str.GetField('\t', 6);
		if (!strSlope.IsEmpty())
		{
			series.dSlope = strSlope.Float();
		}
		const CHsString	strOffset	= str.GetField('\t', 7);
		if (!strOffset.IsEmpty())
		{
			series.dOffset = strOffset.Float();
		}
		// 読み取り線の番号と、起点に足すデータ数---------------------------------------------------
		const CHsString	strReadLine	= str.GetField('\t', 8);
		if (!strReadLine.IsEmpty())
		{
			series.nReadLine = strReadLine.Int();
		}
		const CHsString	strStart	= str.GetField('\t', 9);
		if (!strStart.IsEmpty())
		{
			series.nStartAdd = strStart.Int();
		}
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsExtGraph::CHsExtGraph
// [機能]	.grp がないときの既定の設定にする
// [引数]	pszFace	: .grp がフォントを指定しないときの書体(旧版はメッセージフォント)。nullptr は空
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsExtGraph::CHsExtGraph(const char* pszFace)
	: m_nResX(300), m_nResY(300), m_strFace(pszFace ? pszFace : "")
{
	// 用紙は 297mm × 210mm------------------------------------------------------------------------
	m_nWidth	= MulDivRound(29700, m_nResX, 2540);
	m_nHeight	= MulDivRound(21000, m_nResY, 2540);
	m_fontLegend			= CHsGraphFont();
	m_fontLegend.nHeight	= 120;
	m_fontLegend.strFace	= m_strFace;

	// .grp がないときの3層(下から)
	CHsExtGraphLayer	layer	= LayerDefault();
	layer.axisY.fontTick.nHeight	= 200;
	layer.axisY.fontLabel.nHeight	= 180;
	m_axisX				= layer.axisY;
	m_axisX.strLabel	= "Bottom X Axis";
	layer.dLeft		= 10.0;
	layer.dWidth	= 85.0;
	constexpr double	TOP[]		= { 80.0, 42.0, 5.0 };
	constexpr double	HEIGHT[]	= { 10.0, 35.0, 35.0 };
	for (int i = 0; i < 3; ++i)
	{
		layer.dTop		= TOP[i];
		layer.dHeight	= HEIGHT[i];
		m_aLayer.Add(layer);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsExtGraph::LayerDefault
// [機能]	.grp を読むときの、層の初期値を返す
// [引数]	なし
// [戻値]	層の設定
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsExtGraphLayer CHsExtGraph::LayerDefault() const
{
	CHsGraphFont	font;
	font.byQuality	= 2;		// PROOF_QUALITY
	font.strFace	= m_strFace;
	CHsExtGraphLayer	layer;
	layer.axisY.fontTick			= font;
	layer.axisY.fontTick.nHeight	= 280;
	layer.axisY.fontLabel			= font;
	layer.axisY.fontLabel.nHeight	= 320;
	layer.axisY.strLabel			= "Left Y Axis";
	return layer;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsExtGraph::Load
// [機能]	.grp の内容を読み込む
// [引数]	profile		: .grp の内容
//			nViewMode	: 表示の種類(HS_EXT_VIEW_～)
//			nTimeMode	: X軸の単位。ファイルになければ変えない
// [戻値]	false:"Number of Layer" が1未満(何も変えない)
// [備考]	ファイルにない用紙の項目は変えず、層、軸、系列は置き換える
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsExtGraph::Load(const CHsProfile& profile, int nViewMode, int& nTimeMode)
{
	// 層の数の確認=================================================================================
	int	nLayers	= 0;
	profile.Get(SEC_MAIN, "Number of Layer", nLayers);
	if (nLayers < 1)
	{
		return false;
	}
	nLayers = std::min(nLayers, HS_EXT_MAX_LAYERS);

	// 用紙の設定===================================================================================
	GetFont(profile, SEC_MAIN, "Font for Explanator Note", m_fontLegend);
	profile.Get(SEC_MAIN, "Width", m_nWidth);
	profile.Get(SEC_MAIN, "Height", m_nHeight);
	profile.Get(SEC_MAIN, "Resolution X", m_nResX);
	profile.Get(SEC_MAIN, "Resolution Y", m_nResY);
	m_bAlignYTitles = false;		// キーがなければ、旧版の位置
	profile.GetB(SEC_MAIN, "Align Y Titles", m_bAlignYTitles);

	// 系列=========================================================================================
	int	nSeries	= 0;
	profile.Get(SEC_DATA, "Channel Num", nSeries);
	nSeries = std::min(nSeries, HS_EXT_MAX_SERIES);
	m_aSeries.RemoveAll();
	for (int i = 0; i < nSeries; ++i)
	{
		CHsString	str;
		profile.GetKN(SEC_DATA, "CH", i + 1, str);
		if (str.IsEmpty())
		{
			// 旧版は、途中で打ち切った詳細グラフの読み取り線番号とずれを消す
			if (nViewMode != HS_EXT_VIEW_READLINE)
			{
				for (int64_t j = 0; j < m_aSeries.GetSize(); ++j)
				{
					m_aSeries[j].nReadLine	= 0;
					m_aSeries[j].nStartAdd	= 0;
				}
			}
			break;
		}
		CHsExtGraphSeries	series;
		ParseSeries(str, series);
		m_aSeries.Add(series);
	}

	// 軸の設定=====================================================================================
	const CHsExtGraphLayer	layerDefault	= LayerDefault();
	m_style				= { 70, 70, 500, 50, 300, 0 };
	m_axisX				= layerDefault.axisY;
	m_axisX.fontTick.nHeight	= 280;
	m_axisX.strLabel	= "Bottom X Axis";
	profile.Get(SEC_AXIS, "Axis Width", m_style.nAxisWidth);
	profile.Get(SEC_AXIS, "Major Ticks Width", m_style.nMajorWidth);
	profile.Get(SEC_AXIS, "Major Ticks Length", m_style.nMajorLength);
	profile.Get(SEC_AXIS, "Minor Ticks Width", m_style.nMinorWidth);
	profile.Get(SEC_AXIS, "Minor Ticks Length", m_style.nMinorLength);
	profile.GetCol(SEC_AXIS, "Axis Color", m_style.dwColor);

	profile.Get(SEC_AXISX, "X-Axis Type", nTimeMode);
	LoadAxis(profile, SEC_AXISX, m_axisX);

	// 層ごとの設定=================================================================================
	m_aLayer.RemoveAll();
	for (int i = 0; i < nLayers; ++i)
	{
		CHsString	strSec;
		strSec.Format("Layer%d", i + 1);
		CHsExtGraphLayer	layer	= layerDefault;
		profile.Get(strSec, "Left Position", layer.dLeft);
		profile.Get(strSec, "Top Position", layer.dTop);
		profile.Get(strSec, "Width", layer.dWidth);
		profile.Get(strSec, "Height", layer.dHeight);
		LoadAxis(profile, strSec, layer.axisY);
		m_aLayer.Add(layer);
	}
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsExtGraph::LoadFile
// [機能]	.grp ファイルを読み込む
// [引数]	pszUtf8Path	: ファイル名(UTF-8)
//			nViewMode	: 表示の種類
//			nTimeMode	: X軸の単位
// [戻値]	true:成功
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsExtGraph::LoadFile(const char* pszUtf8Path, int nViewMode, int& nTimeMode)
{
	CHsProfile	profile;
	return profile.Load(pszUtf8Path) && Load(profile, nViewMode, nTimeMode);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsExtGraph::LoadMemory
// [機能]	メモリー上の .grp を読み込む
// [引数]	pData		: 内容の先頭
//			nSize		: 大きさ [byte]
//			nViewMode	: 表示の種類
//			nTimeMode	: X軸の単位
// [戻値]	true:成功
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsExtGraph::LoadMemory(const void* pData, int64_t nSize, int nViewMode, int& nTimeMode)
{
	CHsProfile	profile;
	return profile.LoadMemory(pData, nSize) && Load(profile, nViewMode, nTimeMode);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsExtGraph::LoadBuiltin
// [機能]	EXEに内蔵した既定の設定を読み込む
// [引数]	nViewMode	: 表示の種類
//			nTimeMode	: X軸の単位
// [戻値]	true:成功
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsExtGraph::LoadBuiltin(int nViewMode, int& nTimeMode)
{
	const uint8_t*	pData	= nullptr;
	int64_t			nSize	= 0;
	return HsExtGraphGetBuiltin(nViewMode == HS_EXT_VIEW_READLINE ? "default_ext2.grp" : "default.grp", pData, nSize)
		&& LoadMemory(pData, nSize, nViewMode, nTimeMode);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsExtGraph::LoadDefault
// [機能]	pszPath1、pszPath2 の順に読み、どちらも読めなければ内蔵の設定にする
// [引数]	pszPath1	: 最初に試すファイル名。nullptr は飛ばす
//			pszPath2	: 次に試すファイル名。nullptr は飛ばす
//			nViewMode	: 表示の種類
//			nTimeMode	: X軸の単位
// [戻値]	true:成功
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsExtGraph::LoadDefault(const char* pszPath1, const char* pszPath2, int nViewMode, int& nTimeMode)
{
	for (const char* pszPath : { pszPath1, pszPath2 })
	{
		if (pszPath && LoadFile(pszPath, nViewMode, nTimeMode))
		{
			return true;
		}
	}
	return LoadBuiltin(nViewMode, nTimeMode);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsExtGraph::Save
// [機能]	設定を旧版の形式で書き出す
// [引数]	profile		: 書き出し先
//			nTimeMode	: X軸の単位
// [戻値]	なし
// [備考]	層がなければ何も書かない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsExtGraph::Save(CHsProfile& profile, int nTimeMode) const
{
	if (m_aLayer.GetSize() < 1)
	{
		return;
	}
	// 用紙の設定===================================================================================
	profile.Set(SEC_MAIN, "Number of Layer", static_cast<int>(m_aLayer.GetSize()));
	SetFont(profile, SEC_MAIN, "Font for Explanator Note", m_fontLegend);
	profile.Set(SEC_MAIN, "Width", m_nWidth);
	profile.Set(SEC_MAIN, "Height", m_nHeight);
	profile.Set(SEC_MAIN, "Resolution X", m_nResX);
	profile.Set(SEC_MAIN, "Resolution Y", m_nResY);
	// OFF で元のファイルにもキーがなければ、書かない(旧版の形式のまま)
	if (m_bAlignYTitles || profile.HasKey(SEC_MAIN, "Align Y Titles"))
	{
		profile.SetB(SEC_MAIN, "Align Y Titles", m_bAlignYTitles);
	}

	// 系列=========================================================================================
	profile.Set(SEC_DATA, "Channel Num", static_cast<int>(m_aSeries.GetSize()));
	for (int64_t i = 0; i < m_aSeries.GetSize(); ++i)
	{
		const CHsExtGraphSeries&	s	= m_aSeries[i];
		CHsString					str;
		str.Format("%s\t%d\t%d\t%d:%d:%d\t%s\t%d\t%s\t%s\t%d", s.strTag.GetData(), s.nLayer, s.nLineWidth,
			static_cast<int>((s.dwColor >> 16) & 0xFF), static_cast<int>((s.dwColor >> 8) & 0xFF),
			static_cast<int>(s.dwColor & 0xFF), s.strComment.GetData(), s.bClip ? 1 : 0, HsFormatG(s.dSlope).GetData(),
			HsFormatG(s.dOffset).GetData(), s.nReadLine);
		profile.SetKN(SEC_DATA, "CH", static_cast<int>(i + 1), str.GetData());
	}

	// 軸の設定=====================================================================================
	profile.Set(SEC_AXIS, "Axis Width", m_style.nAxisWidth);
	profile.Set(SEC_AXIS, "Major Ticks Width", m_style.nMajorWidth);
	profile.Set(SEC_AXIS, "Major Ticks Length", m_style.nMajorLength);
	profile.Set(SEC_AXIS, "Minor Ticks Width", m_style.nMinorWidth);
	profile.Set(SEC_AXIS, "Minor Ticks Length", m_style.nMinorLength);
	profile.SetCol(SEC_AXIS, "Axis Color", m_style.dwColor);

	int	nHmW	= 0;
	int	nHmH	= 0;
	GetPageHm(nHmW, nHmH);
	const HmRect	rcFirst	= LayerHm(m_aLayer[0], nHmW, nHmH);
	profile.Set(SEC_AXISX, "X-Axis Type", nTimeMode);
	SaveAxis(profile, SEC_AXISX, m_axisX,
		LabelEscapement(AxisAngle(Sat(static_cast<int64_t>(rcFirst.r) - rcFirst.l), 0)));

	// 層ごとの設定=================================================================================
	for (int64_t i = 0; i < m_aLayer.GetSize(); ++i)
	{
		const CHsExtGraphLayer&	layer	= m_aLayer[i];
		CHsString				strSec;
		strSec.Format("Layer%d", static_cast<int>(i + 1));
		profile.Set(strSec, "Left Position", layer.dLeft);
		profile.Set(strSec, "Top Position", layer.dTop);
		profile.Set(strSec, "Width", layer.dWidth);
		profile.Set(strSec, "Height", layer.dHeight);
		profile.SetB(strSec, "Clip Bounds", layer.bClip);
		const HmRect	rc	= LayerHm(layer, nHmW, nHmH);
		SaveAxis(profile, strSec, layer.axisY,
			LabelEscapement(AxisAngle(0, Sat(static_cast<int64_t>(rc.t) - rc.b))));
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsExtGraph::SaveFile
// [機能]	.grp ファイルに保存する
// [引数]	pszUtf8Path	: ファイル名(UTF-8)
//			nTimeMode	: X軸の単位
//			bNew		: true:新しいファイルにする
// [戻値]	false:失敗(Shift_JIS で表せない文字がある場合を含む)
// [備考]	bNew か、既存のファイルが UTF-8 なら新しいファイルにし、そうでなければ他の内容を残す
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsExtGraph::SaveFile(const char* pszUtf8Path, int nTimeMode, bool bNew) const
{
	CHsProfile	profile;
	if (bNew)
	{
		profile.Create(pszUtf8Path);
	}
	else if (!profile.Load(pszUtf8Path))
	{
		return false;
	}
	else if (profile.GetEncoding() != EHsTextEncoding::Sjis)
	{
		profile.Create(pszUtf8Path);	// 旧版の形式(Shift_JIS)で作り直す
	}
	Save(profile, nTimeMode);
	return profile.Save();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsExtGraph::BottomLayer
// [機能]	X軸を表示する層(下端が最も下)を求める
// [引数]	なし
// [戻値]	層の番号、層がなければ -1
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CHsExtGraph::BottomLayer() const
{
	if (m_aLayer.IsEmpty())
	{
		return -1;
	}
	// 下端がすべて0以下なら先頭の層
	int		nBottom	= 0;
	double	dMax	= 0.0;
	for (int64_t i = 0; i < m_aLayer.GetSize(); ++i)
	{
		const double	d	= m_aLayer[i].dTop + m_aLayer[i].dHeight;
		if (d > dMax)
		{
			dMax	= d;
			nBottom	= static_cast<int>(i);
		}
	}
	return nBottom;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsExtGraph::SeriesStart
// [機能]	系列の起点のデータ番号を求める
// [引数]	data	: 対象のデータ
//			context	: 描画時の状態
//			nSeries	: 系列の番号
// [戻値]	データ番号。読み取り線がなければ、データより後の番号
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int64_t CHsExtGraph::SeriesStart(const CHsDataMF& data, const CHsExtGraphContext& context, int64_t nSeries) const
{
	const CHsExtGraphSeries&	series	= m_aSeries[nSeries];
	if (context.nViewMode != HS_EXT_VIEW_READLINE)
	{
		const double	dFrom	= data.GetTime(context.nTimeMode, context.nViewStart);
		return static_cast<uint32_t>(PosOfTime(data, context.nTimeMode, dFrom) + series.nStartAdd);
	}
	const int64_t	nLine	= series.nReadLine;
	if (context.pReadLine && nLine >= 0 && nLine < context.pReadLine->GetSize())
	{
		return context.pReadLine->GetAt(nLine);
	}
	return std::max<int64_t>(INT_MAX, data.GetAbsSteps() * 2);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsExtGraph::GetPageHm
// [機能]	用紙の大きさを 0.01mm で求める
// [引数]	nWidth	: 幅を返す
//			nHeight	: 高さを返す
// [戻値]	なし
// [備考]	解像度などが不正なら 0
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsExtGraph::GetPageHm(int& nWidth, int& nHeight) const
{
	nWidth	= MulDivRound(MulDivRound(m_nWidth, 1000, m_nResX), 2540, 1000);
	nHeight	= MulDivRound(MulDivRound(m_nHeight, 1000, m_nResY), 2540, 1000);
	if (nWidth <= 0 || nHeight <= 0)
	{
		nWidth = nHeight = 0;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsExtGraph::GetPaper
// [機能]	今の用紙の大きさから、用紙の種類を求める
// [引数]	なし
// [戻値]	用紙の種類、どれでもなければ -1
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CHsExtGraph::GetPaper() const
{
	int	nWidth	= 0;
	int	nHeight	= 0;
	GetPageHm(nWidth, nHeight);
	for (int i = 0; i < HS_EXT_PAPERS; ++i)
	{
		if (std::abs(nWidth - PAPER_SIZE[i][0]) <= PAPER_MARGIN && std::abs(nHeight - PAPER_SIZE[i][1]) <= PAPER_MARGIN)
		{
			return i;
		}
	}
	return -1;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsExtGraph::GetPaperHm
// [機能]	用紙の種類の正確な大きさを返す
// [引数]	nPaper	: 用紙の種類
//			nWidth	: 幅を返す [0.01mm]
//			nHeight	: 高さを返す [0.01mm]
// [戻値]	なし
// [備考]	GetPageHm は画素の数から求めるので、0.01mm の桁がずれる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsExtGraph::GetPaperHm(int nPaper, int& nWidth, int& nHeight)
{
	if (nPaper >= 0 && nPaper < HS_EXT_PAPERS)
	{
		nWidth	= PAPER_SIZE[nPaper][0];
		nHeight	= PAPER_SIZE[nPaper][1];
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsExtGraph::SetPaper
// [機能]	用紙の大きさと解像度を、用紙の種類に合わせる
// [引数]	nPaper	: 用紙の種類
// [戻値]	なし
// [備考]	層の位置と大きさは用紙に対する割合なので変えない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsExtGraph::SetPaper(int nPaper)
{
	if (nPaper < 0 || nPaper >= HS_EXT_PAPERS)
	{
		return;
	}
	m_nResX		= PAPER_DPI;
	m_nResY		= PAPER_DPI;
	m_nWidth	= MulDivRound(PAPER_SIZE[nPaper][0], PAPER_DPI, 2540);
	m_nHeight	= MulDivRound(PAPER_SIZE[nPaper][1], PAPER_DPI, 2540);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsExtGraph::CalcPageSize
// [機能]	矩形に縦横比を保って左上に寄せたときの、用紙の画素数を求める
// [引数]	nRectWidth	: 矩形の幅 [画素]
//			nRectHeight	: 矩形の高さ [画素]
//			nPageWidth	: 用紙の幅を返す
//			nPageHeight	: 用紙の高さを返す
// [戻値]	false:描けない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsExtGraph::CalcPageSize(int nRectWidth, int nRectHeight, int& nPageWidth, int& nPageHeight) const
{
	int	nHmW	= 0;
	int	nHmH	= 0;
	GetPageHm(nHmW, nHmH);
	nPageWidth = nPageHeight = 0;
	if (nHmW <= 0 || m_nWidth <= 0 || m_nHeight <= 0 || nRectWidth <= 0 || nRectHeight <= 0)
	{
		return false;
	}
	const double	dRate	= std::min(static_cast<double>(nRectWidth) / m_nWidth,
		static_cast<double>(nRectHeight) / m_nHeight);
	nPageWidth	= HsValueToInt(dRate * m_nWidth);
	nPageHeight	= HsValueToInt(dRate * m_nHeight);
	return nPageWidth > 0 && nPageHeight > 0;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsExtGraph::LayerRect
// [機能]	層の矩形を画素で求める
// [引数]	nLayer		: 層の番号
//			nPageWidth	: 用紙の幅 [画素]
//			nPageHeight	: 用紙の高さ [画素]
// [戻値]	矩形、範囲外の番号は空の矩形
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
SHsExtRect CHsExtGraph::LayerRect(int64_t nLayer, int nPageWidth, int nPageHeight) const
{
	PageMap	map	= { nPageWidth, nPageHeight, 0, 0 };
	GetPageHm(map.nHmW, map.nHmH);
	if (nLayer < 0 || nLayer >= m_aLayer.GetSize())
	{
		return SHsExtRect();
	}
	const HmRect	rc	= LayerHm(m_aLayer[nLayer], map.nHmW, map.nHmH);
	return { map.X(rc.l), map.Y(rc.t), map.X(rc.r), map.Y(rc.b) };
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsExtGraph::Draw
// [機能]	軸、目盛、曲線、凡例を描く。用紙の背景は含まない
// [引数]	canvas		: 描画先
//			nPageWidth	: 用紙の幅 [画素]
//			nPageHeight	: 用紙の高さ [画素]
//			pData		: 対象のデータ。nullptr なら軸だけ
//			context		: 描画時の状態
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsExtGraph::Draw(IHsExtGraphCanvas& canvas, int nPageWidth, int nPageHeight, const CHsDataMF* pData,
	const CHsExtGraphContext& context) const
{
	// 用紙と件数の確認=============================================================================
	PageMap	map	= { nPageWidth, nPageHeight, 0, 0 };
	GetPageHm(map.nHmW, map.nHmH);
	if (map.nHmW <= 0 || nPageWidth <= 0 || nPageHeight <= 0)
	{
		return;
	}
	const bool	bData		= pData && pData->GetChannels() > 0 && pData->GetAbsSteps() > 0;
	const int	nBottom		= BottomLayer();
	const auto	LayerCount	= std::min<int64_t>(m_aLayer.GetSize(), HS_EXT_MAX_LAYERS);
	const auto	SeriesCount	= std::min<int64_t>(m_aSeries.GetSize(), HS_EXT_MAX_SERIES);

	// 層ごとの軸と曲線=============================================================================
	CHsArray<YTitle>	aTitle;		// 位置をそろえる縦軸の項目名
	for (int64_t i = 0; i < LayerCount; ++i)
	{
		const CHsExtGraphLayer&	layer	= m_aLayer[i];
		const HmRect			rc		= LayerHm(layer, map.nHmW, map.nHmH);
		if (map.X(rc.r) == map.X(rc.l))
		{
			continue;		// 幅のない層は描かない
		}
		if (i == nBottom)
		{
			DrawAxis(canvas, map, m_axisX, m_style, { rc.l, rc.b, rc.r, rc.b, true }, rc);
		}
		YTitle	title	= {};
		DrawAxis(canvas, map, layer.axisY, m_style, { rc.l, rc.b, rc.l, rc.t, false }, rc,
			m_bAlignYTitles ? &title : nullptr);
		if (title.pAxis)
		{
			aTitle.Add(title);
		}
		if (!bData)
		{
			continue;
		}
		for (int64_t j = 0; j < SeriesCount; ++j)
		{
			const CHsExtGraphSeries&	series	= m_aSeries[j];
			const int					nCh		= series.nLayer == i ? pData->Tag2Index(series.strTag) : -1;
			if (nCh >= 0)
			{
				canvas.BeginSeries(SeriesName(*pData, series, nCh));
				DrawSeries(canvas, map, *pData, series, layer, m_axisX, context.nTimeMode,
					SeriesStart(*pData, context, j));
				canvas.EndSeries();
			}
		}
	}

	DrawYTitles(canvas, map, m_style.dwColor, aTitle);

	// 凡例。層の右に、層の順、系列の順で並べる
	if (!pData)
	{
		return;
	}
	int	nCell	= 0;
	int	nMaxW	= 0;
	int	cxSpace	= 0;
	int	cySpace	= 0;
	canvas.SetFont(m_fontLegend, map.FontHeight(m_fontLegend.nHeight), m_fontLegend.nEscapement, nCell, nMaxW);
	canvas.GetTextSize(" ", cxSpace, cySpace);
	const int	nLineHeight	= HsValueToInt(nCell * 1.2);
	// 層ごとの凡例=================================================================================
	for (int64_t i = 0; i < LayerCount; ++i)
	{
		const HmRect	rc		= LayerHm(m_aLayer[i], map.nHmW, map.nHmH);
		const int		xLine	= Sat(static_cast<int64_t>(map.X(rc.r)) + cxSpace);
		const int		xEnd	= Sat(static_cast<int64_t>(xLine) + static_cast<int64_t>(cxSpace) * 4);
		const int		xText	= Sat(static_cast<int64_t>(xEnd) + cxSpace);
		int64_t			yTop	= static_cast<int64_t>(map.Y(rc.t)) + cySpace / 2;
		for (int64_t j = 0; j < SeriesCount; ++j)
		{
			const CHsExtGraphSeries&	series	= m_aSeries[j];
			if (series.nLayer != i)
			{
				continue;
			}
			const int	nCh	= pData->Tag2Index(series.strTag);
			if (nCh < 0)
			{
				continue;
			}
			// 凡例の線と文字列(コメントが空ならデータ名)
			const int	y	= Coord((yTop + (yTop + nCell)) / 2);
			canvas.SetPen(EHsExtPen::Legend, map.Y(series.nLineWidth), series.dwColor);
			canvas.Line(Coord(xLine), y, Coord(xEnd), y);
			const CHsString	strText	= SeriesName(*pData, series, nCh);
			canvas.Text(Coord(xText), Coord(yTop), strText, EHsExtAlignX::Left, false, series.dwColor,
				SHsExtRect{ Coord(xText), Coord(yTop), map.nPxW, Coord(yTop + nLineHeight) });
			yTop += nLineHeight;
		}
	}
}
