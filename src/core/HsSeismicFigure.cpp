//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ・計算）
//	ファイル名	:	HsSeismicFigure.cpp
//	目的		:	地震波形の図の描画。左に波形と震度、右にフーリエスペクトルと応答スペクトル。
//					長さは 0.01mm で考え、描くときに用紙の画素にする
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "core/HsSeismicFigure.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "core/HsSeismicCalc.h"
#include "lib/base/HsNumText.h"
#include "lib/base/HsTranslate.h"

namespace
{
	// 色(0xRRGGBB)
	constexpr uint32_t	BLACK		= 0x000000;
	constexpr uint32_t	RED			= 0xE00000;
	constexpr uint32_t	GREEN		= 0x009A20;
	constexpr uint32_t	BLUE		= 0x0068E0;
	constexpr uint32_t	MARK		= 0x1070D0;		// P、S の目安
	constexpr uint32_t	MAJOR		= 0x808080;		// 大きい格子
	constexpr uint32_t	MINOR		= 0xDCDCDC;		// 補助の格子
	constexpr uint32_t	COMP_COLOR[HS_WAVE_COMP]	= { RED, GREEN, BLUE };

	// 文字の高さ [0.01mm]
	constexpr int	FONT_HEAD	= 420;
	constexpr int	FONT_TEXT	= 300;
	constexpr int	FONT_SMALL	= 270;

	// 左の波形の領域
	constexpr int	LEFT0		= 2100;
	constexpr int	LEFT1		= 15700;
	constexpr int	TOP_AXIS	= 1550;		// 上の時間軸
	constexpr int	ROW_TOP		= 2100;		// 1段目
	constexpr int	ROW_PITCH	= 1500;
	constexpr int	ROW_PLOT	= 380;		// 段の上端から波形の上端まで
	constexpr int	ROW_HEIGHT	= 960;		// 波形の高さ
	constexpr int	INT_TITLE	= 15700;
	constexpr int	INT_TOP		= 16250;
	constexpr int	INT_BOTTOM	= 19000;
	constexpr int	BOTTOM_AXIS	= 19700;
	constexpr int	INT_MAX_Y	= 7;

	// 右のスペクトルの領域
	constexpr int	RIGHT0		= 17600;
	constexpr int	RIGHT1		= 29000;
	constexpr int	INFO_LEFT	= 16900;

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	時間軸の目盛の間隔 [秒] と、その分割の数
	//-----------------------------------------------------------------------------------------------------------------
	struct STick
	{
		double	dStep;
		int		nDiv;
	};
	constexpr STick	TICKS[]	=
	{
		{ 0.001, 5 }, { 0.002, 4 }, { 0.005, 5 }, { 0.01, 5 }, { 0.02, 4 }, { 0.05, 5 }, { 0.1, 5 }, { 0.2, 4 },
		{ 0.5, 5 }, { 1, 5 }, { 2, 4 }, { 5, 5 }, { 10, 10 }, { 15, 3 }, { 20, 4 }, { 30, 6 }, { 60, 6 }, { 120, 4 },
		{ 300, 5 }, { 600, 10 }, { 900, 3 }, { 1200, 4 }, { 1800, 6 }, { 3600, 6 }, { 7200, 4 }, { 10800, 3 },
		{ 21600, 6 }, { 43200, 12 }, { 86400, 4 }, { 172800, 4 }, { 432000, 5 }, { 864000, 10 },
	};
	constexpr int	TICK_MAX	= 12;		// 大目盛の数の上限
	// P波からの秒の軸は 1・2・5×10^n 秒
	constexpr int	ELAPSED_EXP_MIN	= -3;
	constexpr int	ELAPSED_EXP_MAX	= 9;

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	NiceScale
	// [機能]	縦軸の端にする、切りのよい値を返す
	// [引数]	dValue	: 絶対値の最大
	// [戻値]	1・2・3.5・5×10^n のうち、dValue 以上で最小のもの。0 と数でない値は 1
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double NiceScale(double dValue)
	{
		if (!(dValue > 0.0) || !std::isfinite(dValue))
		{
			return 1.0;
		}
		const double	dBase	= std::pow(10.0, std::floor(std::log10(dValue)));
		for (const double dNice : { 1.0, 2.0, 3.5, 5.0, 10.0 })
		{
			if (dValue <= dNice * dBase * (1.0 + 1e-9))
			{
				return dNice * dBase;
			}
		}
		return 10.0 * dBase;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ValueText
	// [機能]	最大値などの値を、有効3桁ほどの文字列にする
	// [引数]	dValue	: 値
	// [戻値]	文字列
	// [備考]	1000 以上は整数にする
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	CHsString ValueText(double dValue)
	{
		CHsString	str;
		str.Format(std::fabs(dValue) >= 999.5 ? "%.0f" : "%.3g", dValue);
		return str;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	DecadeText
	// [機能]	10 の累乗の目盛の数値を作る
	// [引数]	nExp	: 指数
	// [戻値]	文字列。1万分の1より小さいか100万以上は指数の形
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	CHsString DecadeText(int nExp)
	{
		CHsString	str;
		if (nExp < -4 || nExp >= 6)
		{
			str.Format("1e%d", nExp);
		}
		else
		{
			str.Format("%.*f", std::max(-nExp, 0), std::pow(10.0, nExp));
		}
		return str;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	CPageクラスの宣言、0.01mm の座標で描くための窓口
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CPage
	{
	public:
		CPage(IHsExtGraphCanvas& canvas, int nWidth, int nHeight, const char* pszFace)
			: m_canvas(canvas), m_nWidth(nWidth), m_nHeight(nHeight)
		{
			m_font.strFace	= pszFace;
			m_rcPage		= { 0, 0, nWidth, nHeight };
		}

		IHsExtGraphCanvas&	Canvas()	{ return m_canvas;	}

		// 0.01mm を画素にする
		int X(double dHm) const		{ return static_cast<int>(std::lround(dHm * m_nWidth / HS_SEISMIC_PAGE_WIDTH));	}
		int Y(double dHm) const		{ return static_cast<int>(std::lround(dHm * m_nHeight / HS_SEISMIC_PAGE_HEIGHT));	}

		// 線の指定。太さは 0.01mm
		void Pen(EHsExtPen ePen, int nWidth, uint32_t dwColor)
		{
			m_canvas.SetPen(ePen, std::max(X(nWidth), 1), dwColor);
		}
		// 0.01mm の座標の線
		void Line(double x1, double y1, double x2, double y2)
		{
			m_canvas.Line(X(x1), Y(y1), X(x2), Y(y2));
		}

		// 以降の文字の大きさ
		void Font(int nHeight)
		{
			int	nCell	= 0;
			int	nMaxW	= 0;
			m_canvas.SetFont(m_font, std::max(Y(nHeight), 1), 0, nCell, nMaxW);
		}
		// 今の書体での文字列の幅(画素)
		int TextWidth(const char* psz)
		{
			int	nW	= 0;
			int	nH	= 0;
			m_canvas.GetTextSize(psz, nW, nH);
			return nW;
		}
		// 画素の座標の文字
		void TextAt(int x, int y, const char* psz, EHsExtAlignX eAlign, uint32_t dwColor)
		{
			m_canvas.Text(x, y, psz, eAlign, false, dwColor, m_rcPage);
		}
		// 上端を y にする文字
		void Text(double x, double y, const char* psz, EHsExtAlignX eAlign = EHsExtAlignX::Left,
			uint32_t dwColor = BLACK)
		{
			TextAt(X(x), Y(y), psz, eAlign, dwColor);
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CPage::Fit
		// [機能]	文字列を、幅に収まるまで後ろから削って「…」を付ける
		// [引数]	str		: 文字列(UTF-8)
		//			nMaxPx	: 幅の上限(画素)
		// [戻値]	収まる文字列
		// [備考]	今の書体で測る
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		CHsString Fit(const CHsString& str, int nMaxPx)
		{
			if (TextWidth(str) <= nMaxPx)
			{
				return str;
			}
			int			n	= str.GetLength();
			CHsString	strCut;
			do
			{
				// UTF-8 の文字の切れ目まで戻す
				do
				{
					--n;
				} while (n > 0 && (static_cast<unsigned char>(str.GetAt(n)) & 0xC0) == 0x80);
				strCut.Format("%s…", str.Left(n).GetData());
			} while (n > 0 && TextWidth(strCut) > nMaxPx);
			return strCut;
		}

	private:
		IHsExtGraphCanvas&	m_canvas;	// 描画先
		int					m_nWidth;	// 用紙の画素数
		int					m_nHeight;
		CHsGraphFont		m_font;		// 書体
		SHsExtRect			m_rcPage;	// 用紙全体
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	CTraceクラスの宣言、点の並びを画素の列ごとに間引いて折れ線にする
	// [備考]	列ごとに最小と最大を縦の線で結ぶので、1点だけのスパイクも必ず描く。
	//			点は x が単調(増減のどちらでもよい)の順に渡し、最後に Break を呼ぶ
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CTrace
	{
	public:
		// nStep は列の幅(画素)
		CTrace(IHsExtGraphCanvas& canvas, int nStep) : m_canvas(canvas), m_nStep(std::max(nStep, 1)) {}

		// 点を加える
		void Add(int x, int y)
		{
			if (m_bColumn && x / m_nStep == m_nX / m_nStep)
			{
				m_nMin	= std::min(m_nMin, y);
				m_nMax	= std::max(m_nMax, y);
				m_nLast	= y;
				m_nLastX	= x;
				return;
			}
			if (m_bColumn)
			{
				Column();
				m_canvas.Line(m_nLastX, m_nLast, x, y);
				m_bJoined = true;
			}
			m_bColumn	= true;
			m_nX		= x;
			m_nLastX	= x;
			m_nMin		= m_nMax = m_nLast = y;
		}

		// 折れ線を終える。次の点は離れた線にする
		void Break()
		{
			if (m_bColumn)
			{
				Column();
				// つながる点のない1点は、点を打つ
				if (!m_bJoined && m_nMin == m_nMax)
				{
					m_canvas.Line(m_nX, m_nMin, m_nX + 1, m_nMin);
				}
			}
			m_bColumn	= false;
			m_bJoined	= false;
		}

	private:
		// 今の列の最小と最大を結ぶ(終点の画素は描かれないので1画素伸ばす)
		void Column()
		{
			if (m_nMax > m_nMin)
			{
				m_canvas.Line(m_nX, m_nMin, m_nX, m_nMax + 1);
			}
		}

		IHsExtGraphCanvas&	m_canvas;
		int					m_nStep;
		bool				m_bColumn	= false;	// true:列の途中
		bool				m_bJoined	= false;	// true:前の列とつないだ
		int					m_nX		= 0;		// 列の位置
		int					m_nLastX	= 0;		// 最後の点
		int					m_nLast		= 0;
		int					m_nMin		= 0;
		int					m_nMax		= 0;
	};

	// 列の幅(画素)。用紙が大きいときは、線の数が増えすぎないようにする
	int ColumnStep(int nPageWidth)
	{
		return std::max(nPageWidth / 6000, 1);
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	時間軸の範囲と目盛
	//-----------------------------------------------------------------------------------------------------------------
	struct STimeAxis
	{
		EHsWaveAxis	eAxis		= EHsWaveAxis::Elapsed;
		double		dStart		= 0.0;		// 左端の目盛の値 [秒]。Elapsed は 0 の点から、Clock は0時から
		double		dSpan		= 1.0;		// 幅 [秒]
		double		dWaveOffset	= 0.0;		// 波形の先頭(左端からの秒)
		STick		tick		= { 1, 5 };

		double X(double dSec) const	{ return LEFT0 + dSec / dSpan * (LEFT1 - LEFT0);	}	// 左端からの秒
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TickLabel
	// [機能]	時間軸の大目盛の数値を作る
	// [引数]	axis	: 時間軸
	//			dTime	: 目盛の値 [秒]
	// [戻値]	Elapsed は秒。Clock は、60秒未満の間隔は「時:分:秒」、1日未満は「時:分」、それ以上は先頭からの日数
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	CHsString TickLabel(const STimeAxis& axis, double dTime)
	{
		CHsString		str;
		const double	dStep	= axis.tick.dStep;
		const int		nDec	= dStep >= 1.0 ? 0 : dStep < 0.0099 ? 3 : dStep < 0.099 ? 2 : 1;
		if (axis.eAxis == EHsWaveAxis::Elapsed)
		{
			str.Format("%.*f", nDec, std::fabs(dTime) < dStep * 1e-6 ? 0.0 : dTime);
		}
		else if (dStep < 60.0)
		{
			// 表示の刻みの整数にしてから分けて、秒が 60 にならないようにする
			const int64_t	nScale	= std::llround(std::pow(10.0, nDec));
			const int64_t	nAll	= std::llround(dTime * static_cast<double>(nScale));
			const int64_t	nSec	= nAll / nScale;
			str.Format("%d:%02d:%02d", static_cast<int>(nSec / 3600 % 24), static_cast<int>(nSec / 60 % 60),
				static_cast<int>(nSec % 60));
			if (nDec > 0)
			{
				str.AppendFormat(".%0*d", nDec, static_cast<int>(nAll % nScale));
			}
		}
		else if (dStep < 86400.0)
		{
			const int64_t	nMinute	= std::llround(dTime) / 60;
			str.Format("%d:%02d", static_cast<int>(nMinute / 60 % 24), static_cast<int>(nMinute % 60));
		}
		else
		{
			str.Format(HsTr("%d日"), static_cast<int>(std::floor((dTime - axis.dStart) / 86400.0 + 1e-9)));
		}
		return str;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FitTick
	// [機能]	大目盛の数が多すぎず、数値が重ならない間隔かを調べる
	// [引数]	page	: 用紙。目盛の数値の書体にしてあること
	//			axis	: 時間軸。tick は調べる間隔
	// [戻値]	true:使える
	// [備考]	数値の幅は、両端の大目盛の長い方にする
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool FitTick(CPage& page, const STimeAxis& axis)
	{
		const double	dStep	= axis.tick.dStep;
		const double	dFirst	= std::ceil(axis.dStart / dStep - 1e-9);
		const double	dLast	= std::floor((axis.dStart + axis.dSpan) / dStep + 1e-9);
		if (dLast - dFirst + 1 > TICK_MAX)
		{
			return false;
		}
		if (dLast <= dFirst)
		{
			return true;
		}
		const int	nLabel	= std::max(page.TextWidth(TickLabel(axis, dFirst * dStep)),
			page.TextWidth(TickLabel(axis, dLast * dStep)));
		return page.X(axis.X(dStep)) - page.X(LEFT0) >= nLabel + page.TextWidth("0");
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MakeTimeAxis
	// [機能]	時間軸の範囲を決め、目盛の間隔を選ぶ
	// [引数]	page	: 用紙
	//			station	: 観測点。dPPos が P波からの秒の 0
	//			result	: 計算の結果
	//			caption	: 左端の時刻と、目盛の種類
	// [戻値]	時間軸
	// [備考]	数値が重ならず、大目盛が TICK_MAX 本以下になる、最も細かい間隔にする
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	STimeAxis MakeTimeAxis(CPage& page, const HsWaveStation& station, const HsWaveResult& result,
		const HsSeismicCaption& caption)
	{
		STimeAxis	axis;
		axis.eAxis			= caption.eAxis;
		axis.dWaveOffset	= result.dStartSec - result.dAxisStart;
		if (result.dAxisEnd > result.dAxisStart)
		{
			axis.dSpan = result.dAxisEnd - result.dAxisStart;
		}
		page.Font(FONT_TEXT);
		if (axis.eAxis == EHsWaveAxis::Clock)
		{
			axis.dStart	= caption.nStartMinute * 60.0 + caption.dStartOfMinute;
			for (const STick& tick : TICKS)
			{
				axis.tick = tick;
				if (FitTick(page, axis))
				{
					break;
				}
			}
			return axis;
		}
		axis.dStart	= std::isfinite(station.dPPos) ? result.dAxisStart - station.dPPos : 0.0;
		for (int e = ELAPSED_EXP_MIN; e <= ELAPSED_EXP_MAX; ++e)
		{
			for (const int m : { 1, 2, 5 })
			{
				axis.tick = { m * std::pow(10.0, e), m == 2 ? 4 : 5 };
				if (FitTick(page, axis))
				{
					return axis;
				}
			}
		}
		return axis;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	DrawMarks
	// [機能]	時間軸に、P、S の到着の目安を描く
	// [引数]	page	: 用紙
	//			axis	: 時間軸
	//			adMark	: P、S の位置(左端からの秒)。NaN は描かない
	//			bTop	: true:上の軸
	// [戻値]	なし
	// [備考]	軸の範囲の外は、縦線を引かず、その側の端に矢印を付けて書く
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void DrawMarks(CPage& page, const STimeAxis& axis, const double adMark[2], bool bTop)
	{
		const char*		apszName[2]	= { "P", "S" };
		const int		nAxis		= bTop ? TOP_AXIS : BOTTOM_AXIS;
		const int		nDir		= bTop ? -1 : 1;
		const int		y			= page.Y(bTop ? nAxis + 260 : nAxis - 560);
		const double	dEdge		= axis.dSpan * 1e-9;
		page.Font(FONT_SMALL);
		// 範囲の外---------------------------------------------------------------------------------
		bool		abIn[2]		= {};
		CHsString	strBefore;
		CHsString	strAfter;
		for (int i = 0; i < 2; ++i)
		{
			if (!std::isfinite(adMark[i]))
			{
				continue;
			}
			if (adMark[i] < -dEdge)
			{
				strBefore.AppendFormat("%s%s", strBefore.IsEmpty() ? "◀" : " ", apszName[i]);
			}
			else if (adMark[i] > axis.dSpan + dEdge)
			{
				strAfter.AppendFormat("%s%s", strAfter.IsEmpty() ? "" : " ", apszName[i]);
			}
			else
			{
				abIn[i] = true;
			}
		}
		// 範囲の中の文字は、端の文字を避ける
		int	nMin	= page.X(0);
		int	nMax	= page.X(HS_SEISMIC_PAGE_WIDTH);
		if (!strBefore.IsEmpty())
		{
			page.TextAt(page.X(LEFT0), y, strBefore, EHsExtAlignX::Left, MARK);
			nMin = page.X(LEFT0) + page.TextWidth(strBefore) + page.X(100);
		}
		if (!strAfter.IsEmpty())
		{
			strAfter += "▶";
			page.TextAt(page.X(LEFT1), y, strAfter, EHsExtAlignX::Right, MARK);
			nMax = page.X(LEFT1) - page.TextWidth(strAfter) - page.X(100);
		}
		// 範囲の中---------------------------------------------------------------------------------
		// 近いときは、文字を外側へ開く
		const bool	bNear	= abIn[0] && abIn[1] && page.X(axis.X(adMark[1])) - page.X(axis.X(adMark[0]))
			< page.TextWidth("P") + page.TextWidth("S");
		for (int i = 0; i < 2; ++i)
		{
			if (!abIn[i])
			{
				continue;
			}
			const double	x	= axis.X(adMark[i]);
			page.Pen(EHsExtPen::Axis, 40, MARK);
			page.Line(x, nAxis, x, nAxis - nDir * 260);
			const int	nWidth	= page.TextWidth(apszName[i]);
			int			nLeft	= page.X(x) - (!bNear ? nWidth / 2 : i == 0 ? nWidth : 0);
			nLeft = std::max(std::min(nLeft, nMax - nWidth), nMin);
			page.TextAt(nLeft, y, apszName[i], EHsExtAlignX::Left, MARK);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	DrawTimeAxis
	// [機能]	時間軸と、P、S の到着の目安を描く
	// [引数]	page	: 用紙
	//			axis	: 時間軸
	//			adMark	: P、S の位置(左端からの秒)。NaN は描かない
	//			bTop	: true:上の軸(数値は上、目安は下)
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void DrawTimeAxis(CPage& page, const STimeAxis& axis, const double adMark[2], bool bTop)
	{
		const int	nAxis	= bTop ? TOP_AXIS : BOTTOM_AXIS;
		const int	nDir	= bTop ? -1 : 1;		// 目盛と数値を出す向き
		page.Pen(EHsExtPen::Axis, 15, BLACK);
		page.Line(LEFT0, nAxis, LEFT1 + 30, nAxis);
		// 目盛と数値-------------------------------------------------------------------------------
		page.Font(FONT_TEXT);
		const double	dMinor	= axis.tick.dStep / axis.tick.nDiv;
		const int64_t	nFirst	= static_cast<int64_t>(std::ceil(axis.dStart / dMinor - 1e-6));
		int				nUnit	= page.X(LEFT0 - 650);		// 単位の右端(画素)。左端の数値は避ける
		for (int64_t k = nFirst; k * dMinor <= axis.dStart + axis.dSpan + dMinor * 1e-6 && k - nFirst < 2000; ++k)
		{
			const double	x		= axis.X(k * dMinor - axis.dStart);
			const bool		bMajor	= k % axis.tick.nDiv == 0;
			page.Line(x, nAxis, x, nAxis + nDir * (bMajor ? 200 : 100));
			if (bMajor)
			{
				const CHsString	str	= TickLabel(axis, k * dMinor);
				nUnit = std::min(nUnit, page.X(x) - page.TextWidth(str) / 2 - page.X(80));
				page.Text(x, bTop ? nAxis - 540 : nAxis + 220, str, EHsExtAlignX::Center);
			}
		}
		const bool	bClock	= axis.eAxis == EHsWaveAxis::Clock;
		const bool	bDays	= bClock && axis.tick.dStep >= 86400.0;
		const char*	pszUnit	= !bClock ? HsTr("秒") : axis.tick.dStep < 60.0 ? HsTr("時:分:秒") : !bDays ? HsTr("時:分") : HsTr("経過");
		page.TextAt(nUnit, page.Y(bTop ? nAxis - 540 : nAxis + 220), pszUnit, EHsExtAlignX::Right, BLACK);
		DrawMarks(page, axis, adMark, bTop);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	DrawWave
	// [機能]	波形を、時間軸と縦の範囲の中に描く
	// [引数]	page	: 用紙
	//			axis	: 時間軸
	//			adData	: 波形
	//			dRate	: 周波数 [Hz]
	//			dMin	: 下端の値
	//			dMax	: 上端の値
	//			nTop	: 上端 [0.01mm]
	//			nBottom	: 下端
	// [戻値]	なし
	// [備考]	数でない値で線を切る。縦の範囲の外の値は端に描き、時間軸の外の点は描かない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void DrawWave(CPage& page, const STimeAxis& axis, const CHsDoubleArray& adData, double dRate, double dMin,
		double dMax, int nTop, int nBottom, int nColumn)
	{
		CTrace			trace(page.Canvas(), nColumn);
		const double	dEdge	= axis.dSpan * 1e-9;
		for (int64_t i = 0; i < adData.GetSize(); ++i)
		{
			const double	d	= adData[i];
			const double	t	= axis.dWaveOffset + (dRate > 0.0 ? i / dRate : 0.0);
			if (!std::isfinite(d) || !(t >= -dEdge && t <= axis.dSpan + dEdge))
			{
				trace.Break();
				continue;
			}
			const double	dY	= nBottom - (std::clamp(d, dMin, dMax) - dMin) / (dMax - dMin) * (nBottom - nTop);
			trace.Add(page.X(axis.X(t)), page.Y(dY));
		}
		trace.Break();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	DrawTraces
	// [機能]	加速度、速度、変位の3段ずつを描く
	// [引数]	page	: 用紙
	//			axis	: 時間軸
	//			result	: 計算の結果
	//			nColumn	: 列の幅(画素)
	// [戻値]	なし
	// [備考]	組の中の縦の縮尺は共通
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void DrawTraces(CPage& page, const STimeAxis& axis, const HsWaveResult& result, int nColumn)
	{
		const char*	apszGroup[3]	= { HsTr("加速度%s"), HsTr("速度%s"), HsTr("変位%s") };
		const char*	apszUnit[3]		= { "gal", "cm/s", "cm" };
		const char*	apszComp[HS_WAVE_COMP]	= { result.bRotated ? "NS" : HsTr("水平1"), result.bRotated ? "EW" : HsTr("水平2"), "UD" };
		const CHsDoubleArray*	apadData[3]	= { result.adAcc, result.adVel, result.adDisp };
		const double*			apdMax[3]	= { result.adMaxAcc, result.adMaxVel, result.adMaxDisp };
		for (int g = 0; g < 3; ++g)
		{
			const double	dScale	= NiceScale(std::max({ apdMax[g][0], apdMax[g][1], apdMax[g][2] }));
			for (int c = 0; c < HS_WAVE_COMP; ++c)
			{
				const int	nRow	= ROW_TOP + (g * HS_WAVE_COMP + c) * ROW_PITCH;
				const int	nTop	= nRow + ROW_PLOT;
				const int	nBottom	= nTop + ROW_HEIGHT;
				const int	nMid	= (nTop + nBottom) / 2;
				// 枠と目盛-------------------------------------------------------------------------
				page.Pen(EHsExtPen::Axis, 8, MINOR);
				page.Line(LEFT0, nTop, LEFT1, nTop);
				page.Line(LEFT0, nBottom, LEFT1, nBottom);
				page.Pen(EHsExtPen::Axis, 12, BLACK);
				page.Line(LEFT0, nTop, LEFT0, nBottom + 15);
				for (const int y : { nTop, nMid, nBottom })
				{
					page.Line(LEFT0 - 80, y, LEFT0, y);
				}
				// 文字-----------------------------------------------------------------------------
				page.Font(FONT_SMALL);
				CHsString	str;
				str = HsFormatG(dScale);
				page.Text(LEFT0 - 130, nTop - 135, str, EHsExtAlignX::Right);
				str.Format("-%s", HsFormatG(dScale).GetData());
				page.Text(LEFT0 - 130, nBottom - 135, str, EHsExtAlignX::Right);
				page.Text(LEFT0 - 130, nMid - 135, "0", EHsExtAlignX::Right);
				const int	nUnit	= page.X(LEFT0 - 130) - page.TextWidth("0") - page.X(120);
				page.TextAt(nUnit, page.Y(nMid - 135), apszUnit[g], EHsExtAlignX::Right, BLACK);
				str.Format(c == 0 ? apszGroup[g] : "%s", apszComp[c]);
				page.Text(LEFT0 + 100, nRow, str);
				str.Format(HsTr("最大 %s %s"), ValueText(apdMax[g][c]).GetData(), apszUnit[g]);
				page.Text(LEFT1, nRow, str, EHsExtAlignX::Right);
				// 波形-----------------------------------------------------------------------------
				str.Format(apszGroup[g], apszComp[c]);
				page.Canvas().BeginSeries(str);
				page.Pen(EHsExtPen::Series, 12, BLACK);
				DrawWave(page, axis, apadData[g][c], result.dRate, -dScale, dScale, nTop, nBottom, nColumn);
				page.Canvas().EndSeries();
			}
		}
	}

	// 震度の時間変化を描く。負は 0 にする
	void DrawIntensity(CPage& page, const STimeAxis& axis, const HsWaveResult& result, int nColumn)
	{
		CHsString	str;
		str.Format(HsTr("震度（参考値）: %.1f"), HsRoundIntensity(result.dIntensity));
		page.Font(FONT_TEXT);
		page.Text(LEFT0, INT_TITLE, str);
		page.Font(FONT_SMALL);
		for (int i = 0; i <= INT_MAX_Y; ++i)
		{
			const double	y	= INT_BOTTOM - static_cast<double>(INT_BOTTOM - INT_TOP) * i / INT_MAX_Y;
			page.Pen(EHsExtPen::Axis, 8, MINOR);
			page.Line(LEFT0, y, LEFT1, y);
			page.Pen(EHsExtPen::Axis, 12, BLACK);
			page.Line(LEFT0 - 80, y, LEFT0, y);
			str.Format("%d", i);
			page.Text(LEFT0 - 130, y - 135, str, EHsExtAlignX::Right);
		}
		page.Line(LEFT0, INT_TOP, LEFT0, INT_BOTTOM + 15);
		page.Canvas().BeginSeries("震度");
		page.Pen(EHsExtPen::Series, 40, BLACK);
		DrawWave(page, axis, result.adIntensity, result.dRate, 0.0, INT_MAX_Y, INT_TOP, INT_BOTTOM, nColumn);
		page.Canvas().EndSeries();
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	対数の軸の範囲。指数で持つ
	//-----------------------------------------------------------------------------------------------------------------
	struct SDecades
	{
		int		nLow;
		int		nHigh;
	};

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	スペクトルの1本の曲線
	//-----------------------------------------------------------------------------------------------------------------
	struct SCurve
	{
		const char*				pszName;
		const CHsDoubleArray*	padX;		// 周期か周波数
		const CHsDoubleArray*	padY;
		uint32_t				dwColor;
		int						nWidth;		// 0.01mm
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	DrawSpectrum
	// [機能]	両軸が対数のスペクトルの図を描く
	// [引数]	page		: 用紙
	//			aCurve		: 曲線
	//			nCurves		: 曲線の数
	//			bFrequency	: true:padX は周波数(周期にして描く)
	//			nTop		: 図の上端 [0.01mm]
	//			nBottom		: 図の下端
	//			pszTitle	: 題
	//			pszUnit		: 縦軸の単位
	//			pszNote		: 右上の注記
	//			nColumn		: 列の幅(画素)
	// [戻値]	なし
	// [備考]	縦は最大値から4桁まで、横は縦の範囲に入る点の範囲を、10倍単位で取る
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void DrawSpectrum(CPage& page, const SCurve* aCurve, int nCurves, bool bFrequency, int nTop, int nBottom,
		const char* pszTitle, const char* pszUnit, const char* pszNote, int nColumn)
	{
		const auto	Period	= [bFrequency](const SCurve& curve, int64_t i)
		{
			const double	d	= (*curve.padX)[i];
			return bFrequency ? (d > 0.0 ? 1.0 / d : -1.0) : d;
		};
		// 範囲を求める-----------------------------------------------------------------------------
		double	dMaxY	= 0.0;
		double	dMinY	= 0.0;
		for (int c = 0; c < nCurves; ++c)
		{
			const SCurve&	curve	= aCurve[c];
			const int64_t	n		= std::min(curve.padX->GetSize(), curve.padY->GetSize());
			for (int64_t i = 0; i < n; ++i)
			{
				const double	d	= (*curve.padY)[i];
				if (d > 0.0 && std::isfinite(d))
				{
					dMaxY = std::max(dMaxY, d);
					dMinY = dMinY > 0.0 ? std::min(dMinY, d) : d;
				}
			}
		}
		SDecades	y	= { -1, 3 };
		if (dMaxY > 0.0)
		{
			y.nHigh	= static_cast<int>(std::ceil(std::log10(dMaxY) - 1e-9));
			y.nLow	= std::max(static_cast<int>(std::floor(std::log10(dMinY) + 1e-9)), y.nHigh - 4);
			y.nLow	= std::min(y.nLow, y.nHigh - 1);
		}
		const double	dFloor	= std::pow(10.0, y.nLow);
		double			dMinX	= 0.0;
		double			dMaxX	= 0.0;
		for (int c = 0; c < nCurves; ++c)
		{
			const SCurve&	curve	= aCurve[c];
			const int64_t	n		= std::min(curve.padX->GetSize(), curve.padY->GetSize());
			for (int64_t i = 0; i < n; ++i)
			{
				const double	dX	= Period(curve, i);
				if (dX > 0.0 && std::isfinite(dX) && (*curve.padY)[i] >= dFloor && std::isfinite((*curve.padY)[i]))
				{
					dMaxX = std::max(dMaxX, dX);
					dMinX = dMinX > 0.0 ? std::min(dMinX, dX) : dX;
				}
			}
		}
		SDecades	x	= { -2, 1 };
		if (dMaxX > 0.0)
		{
			x.nLow	= static_cast<int>(std::floor(std::log10(dMinX) + 1e-9));
			x.nHigh	= std::max(static_cast<int>(std::ceil(std::log10(dMaxX) - 1e-9)), x.nLow + 1);
		}
		const auto	PosX	= [&](double dLog) { return RIGHT0 + (dLog - x.nLow) / (x.nHigh - x.nLow) * (RIGHT1 - RIGHT0); };
		const auto	PosY	= [&](double dLog) { return nBottom - (dLog - y.nLow) / (y.nHigh - y.nLow) * (nBottom - nTop); };
		// 格子(補助を先に描く)---------------------------------------------------------------------
		for (const bool bMajor : { false, true })
		{
			page.Pen(EHsExtPen::Axis, bMajor ? 12 : 8, bMajor ? MAJOR : MINOR);
			for (int e = x.nLow; e <= x.nHigh; ++e)
			{
				for (int m = bMajor ? 1 : 2; m <= (bMajor ? 1 : 9) && (e < x.nHigh || m == 1); ++m)
				{
					const double	px	= PosX(e + std::log10(static_cast<double>(m)));
					page.Line(px, nTop, px, nBottom);
				}
			}
			for (int e = y.nLow; e <= y.nHigh; ++e)
			{
				for (int m = bMajor ? 1 : 2; m <= (bMajor ? 1 : 9) && (e < y.nHigh || m == 1); ++m)
				{
					const double	py	= PosY(e + std::log10(static_cast<double>(m)));
					page.Line(RIGHT0, py, RIGHT1, py);
				}
			}
		}
		// 数値、題、単位---------------------------------------------------------------------------
		page.Font(FONT_SMALL);
		for (int e = x.nLow; e <= x.nHigh; ++e)
		{
			page.Text(PosX(e), nBottom + 160, DecadeText(e), EHsExtAlignX::Center);
		}
		for (int e = y.nLow; e <= y.nHigh; ++e)
		{
			page.Text(RIGHT0 - 100, PosY(e) - 135, DecadeText(e), EHsExtAlignX::Right);
		}
		page.Text(RIGHT0 - 1000, nTop - 460, pszUnit);
		page.Text(RIGHT1, nTop - 520, pszNote, EHsExtAlignX::Right);
		page.Font(FONT_HEAD);
		page.Text((RIGHT0 + RIGHT1) / 2, nTop - 650, pszTitle, EHsExtAlignX::Center);
		// 曲線-------------------------------------------------------------------------------------
		const SHsExtRect	rcPlot	= { page.X(RIGHT0), page.Y(nTop), page.X(RIGHT1) + 1, page.Y(nBottom) + 1 };
		const int			nHigh	= rcPlot.nBottom - rcPlot.nTop;
		for (int c = 0; c < nCurves; ++c)
		{
			const SCurve&	curve	= aCurve[c];
			page.Canvas().BeginSeries(curve.pszName);
			page.Canvas().SetClip(rcPlot);
			page.Pen(EHsExtPen::Series, curve.nWidth, curve.dwColor);
			CTrace			trace(page.Canvas(), nColumn);
			const int64_t	n	= std::min(curve.padX->GetSize(), curve.padY->GetSize());
			for (int64_t i = 0; i < n; ++i)
			{
				const double	dX	= Period(curve, i);
				const double	dY	= (*curve.padY)[i];
				if (!(dX > 0.0 && dY > 0.0 && std::isfinite(dX) && std::isfinite(dY)))
				{
					trace.Break();
					continue;
				}
				// 範囲から大きく外れる座標は、切抜きの外の手前で止める
				const double	px	= std::clamp(std::log10(dX), x.nLow - 1.0, x.nHigh + 1.0);
				const int		py	= page.Y(PosY(std::clamp(std::log10(dY), y.nLow - 10.0, y.nHigh + 1.0)));
				trace.Add(page.X(PosX(px)), std::clamp(py, rcPlot.nTop - nHigh, rcPlot.nBottom + nHigh));
			}
			trace.Break();
			page.Canvas().ResetClip();
			page.Canvas().EndSeries();
		}
		// 凡例-------------------------------------------------------------------------------------
		page.Font(FONT_SMALL);
		int	px	= page.X(RIGHT0);
		for (int c = 0; c < nCurves; ++c)
		{
			const int	ny	= nBottom + 550;
			page.TextAt(px, page.Y(ny), aCurve[c].pszName, EHsExtAlignX::Left, BLACK);
			px += page.TextWidth(aCurve[c].pszName) + page.X(150);
			page.Pen(EHsExtPen::Legend, aCurve[c].nWidth * 2, aCurve[c].dwColor);
			page.Canvas().Line(px, page.Y(ny + 140), px + page.X(900), page.Y(ny + 140));
			px += page.X(900) + page.X(400);
		}
		page.Text(RIGHT1, nBottom + 550, HsTr("周期（秒）"), EHsExtAlignX::Right);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	DrawInfo
	// [機能]	右上の余白に、震源、合成加速度の最大、注意を書く
	// [引数]	page	: 用紙
	//			station	: 観測点
	//			result	: 計算の結果
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void DrawInfo(CPage& page, const HsWaveStation& station, const HsWaveResult& result)
	{
		page.Font(FONT_TEXT);
		const int	nWidth	= page.X(HS_SEISMIC_PAGE_WIDTH - 200) - page.X(INFO_LEFT);
		int			y		= 450;
		const auto	Put		= [&](const CHsString& str, uint32_t dwColor)
		{
			page.TextAt(page.X(INFO_LEFT), page.Y(y), page.Fit(str, nWidth), EHsExtAlignX::Left, dwColor);
			y += 410;
		};
		CHsString	str;
		if (station.bEvent)
		{
			str.Format(HsTr("震源: %s"), station.strEvent.IsEmpty() ? HsTr("（名前なし）") : station.strEvent.GetData());
			Put(str, BLACK);
			if (station.dMag != 0.0)
			{
				str.Format(HsTr("M%.1f　深さ %.0f km　震央距離 %.1f km"), station.dMag, station.dDepthKm, station.dDistKm);
			}
			else
			{
				str.Format(HsTr("M不明　深さ %.0f km　震央距離 %.1f km"), station.dDepthKm, station.dDistKm);
			}
			Put(str, BLACK);
		}
		else
		{
			Put(HsTr("震源: 不明"), BLACK);
		}
		str.Format(HsTr("合成加速度の最大 %s gal"), ValueText(result.dMaxVector).GetData());
		Put(str, BLACK);
		if (station.eArrival != EHsArrival::None)
		{
			const bool	bPicked	= station.eArrival == EHsArrival::Picked;
			const char*	pszHow	= bPicked ? HsTr("波形から検出") : HsTr("計算値");
			if (station.dOriginShift != 0.0)
			{
				str.Format(HsTr("P波: %s（発生時刻を波形から %+.1f 秒補正）"), pszHow, station.dOriginShift);
			}
			else if (station.eArrival == EHsArrival::Origin)
			{
				str.Format(HsTr("P波: %s（発生時刻を波形から補正）"), pszHow);
			}
			else
			{
				str.Format(HsTr("P波: %s"), pszHow);
			}
			Put(str, BLACK);
		}
		CHsString	strNote;
		if (station.nClip > 0)
		{
			strNote.Format(HsTr("振り切れ %lld 点"), static_cast<long long>(station.nClip));
		}
		// 両方あるときは、1行に並べる
		if (result.bPartial)
		{
			if (strNote.IsEmpty())
			{
				Put(HsTr("欠測のため一部だけを計算"), RED);
				return;
			}
			str.Format(HsTr("%s　欠測のため一部だけを計算"), strNote.GetData());
			Put(str, RED);
		}
		else if (!strNote.IsEmpty())
		{
			Put(strNote, RED);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	DrawHeader
	// [機能]	左上に、時間軸の基準の日時と観測点名を書く
	// [引数]	page	: 用紙
	//			station	: 観測点
	//			caption	: 日時
	// [戻値]	なし
	// [備考]	長い観測点名は、後ろを省く
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void DrawHeader(CPage& page, const HsWaveStation& station, const HsSeismicCaption& caption)
	{
		page.Font(FONT_HEAD);
		CHsString	str;
		if (caption.eAxis == EHsWaveAxis::Clock)
		{
			str.Format("%s-", caption.strStart.GetData());
		}
		else
		{
			str.Format(HsTr("0秒 = %s"), (caption.strZero.IsEmpty() ? caption.strStart : caption.strZero).GetData());
		}
		const int	nDate	= page.X(LEFT0 + 300);
		const int	nTop	= page.Y(450);
		page.TextAt(nDate, nTop, str, EHsExtAlignX::Left, BLACK);
		const int	nFrom	= nDate + page.TextWidth(str) + page.X(600);
		const int	nRight	= page.X(LEFT1);
		CHsString	strName	= station.strCode;
		if (!station.strSite.IsEmpty())
		{
			strName.Format(HsTr("%s　%s"), station.strCode.GetData(), station.strSite.GetData());
		}
		strName = page.Fit(strName, nRight - nFrom);
		const int	nWidth	= page.TextWidth(strName);
		const int	nCenter	= page.X(LEFT0 + (LEFT1 - LEFT0) * 0.68);
		page.TextAt(std::max(std::min(nCenter - nWidth / 2, nRight - nWidth), nFrom), nTop, strName,
			EHsExtAlignX::Left, BLACK);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsDrawSeismicFigure
// [機能]	地震波形の図を描く
// [引数]	canvas		: 描画先
//			nPageWidth	: 用紙の画素数(A4 横の縦横比)
//			nPageHeight	: 同じく高さ
//			station		: 観測点
//			result		: 計算の結果
//			caption		: 図に書く文字
//			pszFace		: 書体名
// [戻値]	なし
// [備考]	背景は塗らない。用紙の大きさが正でなければ何も描かない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void HsDrawSeismicFigure(IHsExtGraphCanvas& canvas, int nPageWidth, int nPageHeight, const HsWaveStation& station,
	const HsWaveResult& result, const HsSeismicCaption& caption, const char* pszFace)
{
	if (nPageWidth <= 0 || nPageHeight <= 0)
	{
		return;
	}
	CPage			page(canvas, nPageWidth, nPageHeight, pszFace);
	const int		nColumn	= ColumnStep(nPageWidth);
	const STimeAxis	axis	= MakeTimeAxis(page, station, result, caption);
	// P、S の位置(左端からの秒)。NaN はなし
	const double	adMark[2]	= { station.dPPos - result.dAxisStart, station.dSPos - result.dAxisStart };
	// 左側-----------------------------------------------------------------------------------------
	DrawHeader(page, station, caption);
	DrawTimeAxis(page, axis, adMark, true);
	DrawTraces(page, axis, result, nColumn);
	DrawIntensity(page, axis, result, nColumn);
	DrawTimeAxis(page, axis, adMark, false);
	if (caption.eAxis == EHsWaveAxis::Elapsed)
	{
		page.Font(FONT_SMALL);
		page.Text((LEFT0 + LEFT1) / 2, BOTTOM_AXIS + 620,
			std::isfinite(station.dPPos) ? HsTr("P波の到着からの秒") : HsTr("図の左端からの秒"), EHsExtAlignX::Center);
	}
	// 右側-----------------------------------------------------------------------------------------
	DrawInfo(page, station, result);
	const char*	pszNS	= result.bRotated ? "NS" : HsTr("水平1");
	const char*	pszEW	= result.bRotated ? "EW" : HsTr("水平2");
	const char*	apszComp[HS_WAVE_COMP]	= { pszNS, pszEW, "UD" };
	SCurve		aCurve[HS_WAVE_COMP + 1];
	for (int c = 0; c < HS_WAVE_COMP; ++c)
	{
		aCurve[c] = { apszComp[c], &result.adFreq, &result.adFourier[c], COMP_COLOR[c], 20 };
	}
	CHsString	strNote;
	if (caption.dSmoothHz > 0.0)
	{
		strNote.Format(HsTr("平滑化の幅 %s Hz"), HsFormatG(caption.dSmoothHz).GetData());
	}
	else
	{
		strNote = HsTr("平滑化なし");
	}
	DrawSpectrum(page, aCurve, HS_WAVE_COMP, true, 3150, 9900, HsTr("フーリエスペクトル"), "cm/s (gal·s)", strNote, nColumn);
	for (int c = 0; c < HS_WAVE_COMP; ++c)
	{
		aCurve[c] = { apszComp[c], &result.adPeriod, &result.adResponse[c], COMP_COLOR[c], 20 };
	}
	aCurve[HS_WAVE_COMP] = { HsTr("水平合成"), &result.adPeriod, &result.adHorizontal, BLACK, 40 };
	strNote.Format("h=%s%%", HsFormatG(HS_WAVE_DAMPING * 100.0).GetData());
	DrawSpectrum(page, aCurve, HS_WAVE_COMP + 1, false, 12050, 18900, HsTr("相対速度応答スペクトル"), "cm/s", strNote, nColumn);
}
