//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ・計算）
//	ファイル名	:	HsSeismicCalc.cpp
//	目的		:	地震波の計算。微分、積分、3成分の合成、計測震度
//	作成		:	2026/12/31	渡辺　裕朗
//	アルゴリズム:	微分、積分、フィルターは周波数の領域で行う。区間の平均を引き、両端に短い余弦のテーパーを掛け、
//					回り込みを防ぐ 0 を足してから、実数の FFT(PocketFFT、double)で掛け算をして戻す。
//					作業域は、足した後の点数の実数の並びと、FFT の中の作業域(分けないときは同じくらい、分けるときは
//					小さい)だけ。
//					点数の多い区間は、実数の2点ずつを複素数とみなし、点数の半分の FFT を、列の FFT、回転の係数、
//					行の FFT に分ける(4段法。HsFftBand と同じ並び)。1回に触る量が CPU のキャッシュに収まるので、
//					多くのスレッドで同時に計算しても、メモリの帯域で詰まりにくい。
//					震度の a は、大きい方から n 番目(n は 0.3秒分の点数)の値。1秒ごとの塊の大きい n 個を残して、
//					窓の中の塊を大きい順に合わせて求める
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "core/HsSeismicCalc.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <complex>
#include <cstddef>
#include <exception>
#include <functional>

#include "lib/HsMeas/HsFftBand.h"
#include "lib/base/HsArray.h"

// スレッドは使わない。設定は HsFftBand.cpp と同じにする
#define POCKETFFT_NO_MULTITHREADING
#include "pocketfft_hdronly.h"

namespace
{
	constexpr double	PI					= 3.14159265358979323846;
	constexpr double	TAPER_RATIO			= 0.05;			// テーパーの長さの、区間の点数に対する割合
	constexpr double	TAPER_MAX_SEC		= 10.0;			// テーパーの長さの上限 [s]
	constexpr double	INTENSITY_PAD_SEC	= 30.0;			// 震度のフィルターで足す 0 の長さ [s]
	constexpr double	LOWCUT_PAD_RATIO	= 4.0;			// 積分で足す 0 の長さの、ローカットの周期に対する割合
	constexpr int64_t	PAD_MIN				= 64;			// 足す 0 の点数の下限
	constexpr int64_t	PAD_MAX				= 1 << 23;		// 同じく上限。周期の指定が極端でも作業域を抑える
	constexpr int64_t	COUNT_MAX			= int64_t{ 1 } << 40;	// 受け付ける点数の上限
	constexpr double	SHINDO_SEC			= 0.3;			// a 以上の時間の合計 [s]
	// 気象庁の図に合わせる速度と変位
	constexpr double	JMA_MEAN_SEC		= 5.0;			// 基準にする最初の区間の長さ [s]
	constexpr double	JMA_DISP_PERIOD		= 6.0;			// 変位の振動系の固有周期 [s]
	constexpr double	JMA_DISP_DAMPING	= 0.55;			// 同じく減衰定数
	constexpr double	JMA_VEL_PERIOD		= 5.0;			// 速度の高域通過の周期 [s]

	constexpr int64_t	COLUMN_BLOCK		= 8;			// 一度に取り出して変換する列の数
	constexpr int		TWIDDLE_BITS		= 11;			// 回転の係数の表を2つに分ける位置

	using CDOUBLE	= std::complex<double>;

	std::atomic<int64_t>	g_nLongFft{ HS_SEISMIC_LONG_FFT };		// この点数以上は4段法

	// 複素数の積。std::complex の積は、無限大の扱いのために遅い
	CDOUBLE Mul(const CDOUBLE& a, const CDOUBLE& b)
	{
		return CDOUBLE(a.real() * b.real() - a.imag() * b.imag(), a.real() * b.imag() + a.imag() * b.real());
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	長い実数の並びの FFT(4段法)。N 点の実数を、M = N/2 点の複素数とみなし、M = 行数 × 列数の表にする。
	//			変換した k 番は、行 k % 行数、列 k / 行数 にできる。並べ替えはしない。
	//			作業域の確保の失敗は、例外で知らせる
	//-----------------------------------------------------------------------------------------------------------------
	class CLongFft
	{
	public:
		// nSize は N(偶数)。false はメモリ不足
		bool	Create(int64_t nSize)
		{
			m_nCount	= nSize / 2;
			// 行数は、M を割り切り、2乗が M 以下の、一番大きい2の累乗
			m_nRows		= 1;
			while (m_nCount % (m_nRows * 2) == 0 && m_nRows * m_nRows * 4 <= m_nCount)
			{
				m_nRows *= 2;
			}
			m_nColumns	= m_nCount / m_nRows;
			// 回転の係数 exp(-2πi・n/N) は、2つの表の積で求める
			const int64_t	nLow	= int64_t{ 1 } << TWIDDLE_BITS;
			if (!m_aLow.SetSize(nLow) || !m_aHigh.SetSize((nSize >> TWIDDLE_BITS) + 1)
				|| !m_aColumn.SetSize(COLUMN_BLOCK * m_nRows))
			{
				return false;
			}
			const double	dStep	= -2.0 * PI / static_cast<double>(nSize);
			for (int64_t i = 0; i < nLow; ++i)
			{
				m_aLow[i] = std::polar(1.0, dStep * static_cast<double>(i));
			}
			for (int64_t i = 0; i < m_aHigh.GetSize(); ++i)
			{
				m_aHigh[i] = std::polar(1.0, dStep * static_cast<double>(i << TWIDDLE_BITS));
			}
			return true;
		}

		//-------------------------------------------------------------------------------------------------------------
		//	p(N 個の実数)を変換して、周波数の特性を掛け、逆変換する。dStep は区画の周波数の間隔。
		//	gain は Convolve と同じ。平均は 0 にする
		//-------------------------------------------------------------------------------------------------------------
		template <class GAIN>
		void	Filter(double* p, double dStep, GAIN gain)
		{
			CDOUBLE* const	z	= reinterpret_cast<CDOUBLE*>(p);
			const pocketfft::detail::pocketfft_c<double>	planColumn(static_cast<size_t>(m_nRows));
			const pocketfft::detail::pocketfft_c<double>	planRow(static_cast<size_t>(m_nColumns));
			Columns(z, planColumn, true);
			Rows(z, planRow, true);
			Apply(z, dStep, gain);
			Rows(z, planRow, false);
			Columns(z, planColumn, false);
		}

	private:
		using PLAN = pocketfft::detail::pocketfft_c<double>;

		CDOUBLE	Twiddle(int64_t n) const
		{
			return Mul(m_aLow[n & ((int64_t{ 1 } << TWIDDLE_BITS) - 1)], m_aHigh[n >> TWIDDLE_BITS]);
		}
		static void	Exec(const PLAN& plan, CDOUBLE* p, double dScale, bool bForward)
		{
			plan.exec(reinterpret_cast<pocketfft::detail::cmplx<double>*>(p), dScale, bForward);
		}
		// 列の FFT。いくつかの列を続きの場所に取り出して変換する
		void	Columns(CDOUBLE* z, const PLAN& plan, bool bForward)
		{
			CDOUBLE* const	pWork	= m_aColumn.GetData();
			for (int64_t nTop = 0; nTop < m_nColumns; nTop += COLUMN_BLOCK)
			{
				const int64_t	nUse	= std::min(COLUMN_BLOCK, m_nColumns - nTop);
				for (int64_t r = 0; r < m_nRows; ++r)
				{
					for (int64_t c = 0; c < nUse; ++c)
					{
						pWork[c * m_nRows + r] = z[r * m_nColumns + nTop + c];
					}
				}
				for (int64_t c = 0; c < nUse; ++c)
				{
					Exec(plan, pWork + c * m_nRows, 1.0, bForward);
				}
				for (int64_t r = 0; r < m_nRows; ++r)
				{
					for (int64_t c = 0; c < nUse; ++c)
					{
						z[r * m_nColumns + nTop + c] = pWork[c * m_nRows + r];
					}
				}
			}
		}
		// 行の FFT と、回転の係数
		void	Rows(CDOUBLE* z, const PLAN& plan, bool bForward)
		{
			for (int64_t r = 0; r < m_nRows; ++r)
			{
				CDOUBLE* const	p	= z + r * m_nColumns;
				if (bForward)
				{
					for (int64_t i = 1; i < m_nColumns; ++i)
					{
						p[i] = Mul(p[i], Twiddle(r * i * 2));
					}
				}
				Exec(plan, p, bForward ? 1.0 : 1.0 / static_cast<double>(m_nCount), bForward);
				if (!bForward)
				{
					for (int64_t i = 1; i < m_nColumns; ++i)
					{
						p[i] = Mul(p[i], std::conj(Twiddle(r * i * 2)));
					}
				}
			}
		}
		// 周波数の特性を掛ける。区画 k と M-k の値は、変換した k 番と M-k 番から求まる
		template <class GAIN>
		void	Apply(CDOUBLE* z, double dStep, GAIN gain)
		{
			const auto	At		= [this, z](int64_t k) -> CDOUBLE&
			{
				return z[(k & (m_nRows - 1)) * m_nColumns + k / m_nRows];
			};
			const auto	GainAt	= [&](int64_t k)
			{
				double	dRe	= 0.0;
				double	dIm	= 0.0;
				gain(dStep * static_cast<double>(k), dRe, dIm);
				return CDOUBLE(dRe, dIm);
			};
			// 平均(0 Hz)は 0。最高周波数の成分は実数
			const double	dHigh	= (z[0].real() - z[0].imag()) * GainAt(m_nCount).real();
			z[0] = CDOUBLE(dHigh * 0.5, dHigh * -0.5);
			for (int64_t k = 1; k <= m_nCount / 2; ++k)
			{
				CDOUBLE&		a		= At(k);
				CDOUBLE&		b		= At(m_nCount - k);
				const CDOUBLE	w		= Twiddle(k);
				const CDOUBLE	zA		= a;
				const CDOUBLE	zB		= std::conj(b);
				const CDOUBLE	even	= (zA + zB) * 0.5;
				const CDOUBLE	diff	= zA - zB;
				const CDOUBLE	odd		= CDOUBLE(diff.imag() * 0.5, diff.real() * -0.5);		// diff * (-i/2)
				const CDOUBLE	turn	= Mul(w, odd);
				const CDOUBLE	xA		= Mul(even + turn, GainAt(k));
				const CDOUBLE	xB		= Mul(even - turn, std::conj(GainAt(m_nCount - k)));		// 区画 M-k の共役
				const CDOUBLE	sum		= (xA + xB) * 0.5;
				const CDOUBLE	sub		= (xA - xB) * 0.5;
				const CDOUBLE	back	= Mul(CDOUBLE(w.imag(), w.real()), sub);					// i * conj(w) * sub
				a = sum + back;
				b = std::conj(sum - back);
			}
		}

		int64_t				m_nCount	= 0;		// M
		int64_t				m_nRows		= 0;
		int64_t				m_nColumns	= 0;
		CHsArray<CDOUBLE>	m_aLow;					// 回転の係数の下の桁
		CHsArray<CDOUBLE>	m_aHigh;				// 上の桁
		CHsArray<CDOUBLE>	m_aColumn;				// 取り出した列
	};

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	双一次変換した2次以下の漸化式。静止した状態から始める(転置直接型II)
	//-----------------------------------------------------------------------------------------------------------------
	class CBiquad
	{
	public:
		//	(b2 s^2 + b1 s + b0) / (a2 s^2 + a1 s + a0) を、周波数 dRate [Hz] で変換する
		CBiquad(double dRate, double b2, double b1, double b0, double a2, double a1, double a0)
		{
			const double	k	= 2.0 * dRate;
			const double	d	= a2 * k * k + a1 * k + a0;
			m_b0	= (b2 * k * k + b1 * k + b0) / d;
			m_b1	= 2.0 * (b0 - b2 * k * k) / d;
			m_b2	= (b2 * k * k - b1 * k + b0) / d;
			m_a1	= 2.0 * (a0 - a2 * k * k) / d;
			m_a2	= (a2 * k * k - a1 * k + a0) / d;
		}
		// 1次の式 b0 / (s + a0)
		CBiquad(double dRate, double b0, double a0)
		{
			const double	d	= 2.0 * dRate + a0;
			m_b0	= b0 / d;
			m_b1	= b0 / d;
			m_a1	= (a0 - 2.0 * dRate) / d;
		}
		double	Step(double x)
		{
			const double	y	= m_b0 * x + m_z1;
			m_z1	= m_b1 * x - m_a1 * y + m_z2;
			m_z2	= m_b2 * x - m_a2 * y;
			return y;
		}

	private:
		double	m_b0	= 0.0, m_b1	= 0.0, m_b2	= 0.0, m_a1	= 0.0, m_a2	= 0.0;
		double	m_z1	= 0.0, m_z2	= 0.0;
	};

	// すべて有限の値なら true
	bool IsAllFinite(const double* p, int64_t nCount)
	{
		return std::all_of(p, p + nCount, [](double d) { return std::isfinite(d); });
	}

	// 0.3秒分の点数。1 以上
	int64_t ShindoCount(double dRate)
	{
		return std::max<int64_t>(1, std::llround(std::min(SHINDO_SEC * dRate, static_cast<double>(COUNT_MAX))));
	}

	// 合成した値 a から震度を求める
	double IntensityFromA(double a)
	{
		return a > 0.0 ? std::max(HS_INTENSITY_FLOOR, 2.0 * std::log10(a) + 0.94) : HS_INTENSITY_FLOOR;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	PadCount
	// [機能]	足す 0 の点数を決める
	// [引数]	dPoints	: 必要な点数
	// [戻値]	PAD_MIN 以上 PAD_MAX 以下の点数
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int64_t PadCount(double dPoints)
	{
		const double	d	= std::clamp(dPoints, static_cast<double>(PAD_MIN), static_cast<double>(PAD_MAX));
		return static_cast<int64_t>(d);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Convolve
	// [機能]	区間に、周波数の特性を掛ける
	// [引数]	pIn		: 入力
	//			nCount	: 点数
	//			dRate	: 周波数 [Hz]
	//			nPad	: 足す 0 の点数の下限
	//			pOut	: 出力先。pIn と同じでもよい
	//			gain	: void(double f, double& dRe, double& dIm)。周波数 f [Hz] (0 より大きい)の成分に掛ける
	// [戻値]	true:成功、false:引数の誤り、数でない値、メモリ不足
	// [備考]	平均(0 Hz)は 0 にする。最高周波数の成分は実数なので、掛ける値の実部だけが効く
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	template <class GAIN>
	bool Convolve(const double* pIn, int64_t nCount, double dRate, int64_t nPad, double* pOut, GAIN gain)
	{
		// 条件チェック=============================================================================
		if (!pIn || !pOut || nCount < HS_SEISMIC_MIN_POINTS || nCount > COUNT_MAX || !(dRate > 0.0)
			|| !std::isfinite(dRate) || !IsAllFinite(pIn, nCount))
		{
			return false;
		}
		// 平均を引き、テーパーを掛け、0 を足す=====================================================
		const int64_t		nSize	= HsFftSize(nCount + nPad);
		CHsArray<double>	aWork;
		if (!aWork.SetSize(nSize))
		{
			return false;
		}
		double* const	p		= aWork.GetData();
		double			dSum	= 0.0;
		for (int64_t i = 0; i < nCount; ++i)
		{
			dSum += pIn[i];
		}
		const double	dMean	= dSum / static_cast<double>(nCount);
		for (int64_t i = 0; i < nCount; ++i)
		{
			p[i] = pIn[i] - dMean;
		}
		const int64_t	nTaper	= std::max<int64_t>(1, static_cast<int64_t>(
			std::min(TAPER_RATIO * static_cast<double>(nCount), TAPER_MAX_SEC * dRate)));
		for (int64_t i = 0; i < nTaper; ++i)
		{
			const double	w	= 0.5 - 0.5 * std::cos(PI * static_cast<double>(i + 1) / static_cast<double>(nTaper + 1));
			p[i] *= w;
			p[nCount - 1 - i] *= w;
		}
		// 変換、掛け算、逆変換=====================================================================
		try
		{
			if (nSize >= g_nLongFft.load())
			{
				CLongFft	fft;
				if (!fft.Create(nSize))
				{
					return false;
				}
				fft.Filter(p, dRate / static_cast<double>(nSize), gain);
				std::copy(p, p + nCount, pOut);
				return true;
			}
			// 結果の並びは r0, r1, i1, r2, i2, ..., r(N/2)
			const pocketfft::detail::pocketfft_r<double>	plan(static_cast<size_t>(nSize));
			plan.exec(p, 1.0, true);
			const double	dStep	= dRate / static_cast<double>(nSize);
			p[0] = 0.0;
			for (int64_t k = 1; k < nSize / 2; ++k)
			{
				double	dRe	= 0.0;
				double	dIm	= 0.0;
				gain(dStep * static_cast<double>(k), dRe, dIm);
				const double	xr	= p[2 * k - 1];
				const double	xi	= p[2 * k];
				p[2 * k - 1]	= xr * dRe - xi * dIm;
				p[2 * k]		= xr * dIm + xi * dRe;
			}
			double	dRe	= 0.0;
			double	dIm	= 0.0;
			gain(dRate * 0.5, dRe, dIm);
			p[nSize - 1] *= dRe;
			plan.exec(p, 1.0 / static_cast<double>(nSize), false);
		}
		catch (const std::exception&)
		{
			return false;		// 作業域の確保の失敗
		}
		std::copy(p, p + nCount, pOut);
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	NthLargest
	// [機能]	大きい順に並んだいくつかの塊を合わせた中の、大きい方から n 番目の値を求める
	// [引数]	pTop	: 塊の並び。塊 i は pTop + i * nStride から
	//			nStride	: 塊の場所の間隔
	//			pLen	: 塊の値の数
	//			nBlocks	: 塊の数
	//			n		: 何番目か(1 以上)
	//			pHeap	: 作業域。nBlocks 個
	//			dValue	: 結果
	// [戻値]	true:成功、false:値の数の合計が n に満たない
	// [備考]	各塊の先頭を heap にして、n 個取り出す
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	struct Head
	{
		double			dValue;			// 塊の残りの一番大きい値
		const double*	pNext;			// その次
		const double*	pEnd;			// 塊の終わり
		bool operator<(const Head& other) const	{ return dValue < other.dValue;	}
	};

	bool NthLargest(const double* pTop, int64_t nStride, const int64_t* pLen, int64_t nBlocks, int64_t n, Head* pHeap,
		double& dValue)
	{
		int64_t	nHeap	= 0;
		int64_t	nTotal	= 0;
		for (int64_t i = 0; i < nBlocks; ++i)
		{
			if (pLen[i] > 0)
			{
				const double*	p	= pTop + i * nStride;
				pHeap[nHeap++] = { p[0], p + 1, p + pLen[i] };
				nTotal += pLen[i];
			}
		}
		if (nTotal < n)
		{
			return false;
		}
		std::make_heap(pHeap, pHeap + nHeap);
		for (int64_t i = 1; i < n; ++i)
		{
			std::pop_heap(pHeap, pHeap + nHeap);
			Head&	head	= pHeap[nHeap - 1];
			if (head.pNext == head.pEnd)
			{
				--nHeap;
				continue;
			}
			head.dValue	= *head.pNext++;
			std::push_heap(pHeap, pHeap + nHeap);
		}
		dValue = pHeap[0].dValue;
		return true;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsSeismicSetLongFft
// [機能]	4段法にする点数を変える
// [引数]	nMinSize	: 0 を足した後の点数の下限。4 未満は 4
// [戻値]	なし
// [備考]	試験用。計算中には変えない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void HsSeismicSetLongFft(int64_t nMinSize)
{
	g_nLongFft = std::max<int64_t>(4, nMinSize);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsDifferentiate
// [機能]	区間を微分する
// [引数]	pIn		: 入力
//			nCount	: 点数
//			dRate	: 周波数 [Hz]
//			pOut	: 出力先
// [戻値]	true:成功、false:16点未満など
// [備考]	周波数の領域で i・2πf を掛ける。最高周波数の成分は 0 になる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsDifferentiate(const double* pIn, int64_t nCount, double dRate, double* pOut)
{
	const int64_t	nPad	= PadCount(0.1 * static_cast<double>(std::max<int64_t>(0, nCount)));
	return Convolve(pIn, nCount, dRate, nPad, pOut, [](double f, double& dRe, double& dIm)
	{
		dRe = 0.0;
		dIm = 2.0 * PI * f;
	});
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsIntegrate
// [機能]	区間を積分して、長い周期の成分を除く
// [引数]	pIn			: 入力
//			nCount		: 点数
//			dRate		: 周波数 [Hz]
//			dLowCutSec	: ローカットの周期 [s]
//			nTimes		: 積分の回数。1 か 2
//			pOut		: 出力先
// [戻値]	true:成功、false:引数の誤り、16点未満など
// [備考]	ローカットは位相を変えない。振幅は r^3 / sqrt(1 + r^6) (r = f × dLowCutSec)で、3次のバターワース相当。
//			積分を2回しても、ローカットは1回分
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsIntegrate(const double* pIn, int64_t nCount, double dRate, double dLowCutSec, int nTimes, double* pOut)
{
	if (!(dLowCutSec > 0.0) || !std::isfinite(dLowCutSec) || (nTimes != 1 && nTimes != 2))
	{
		return false;
	}
	const int64_t	nPad	= PadCount(LOWCUT_PAD_RATIO * dLowCutSec * dRate);
	return Convolve(pIn, nCount, dRate, nPad, pOut, [dLowCutSec, nTimes](double f, double& dRe, double& dIm)
	{
		const double	r		= f * dLowCutSec;
		const double	r3		= r * r * r;
		// r が大きいと r^6 があふれるので、1 とみなす
		const double	dCut	= r > 1.0e4 ? 1.0 : r3 / std::sqrt(1.0 + r3 * r3);
		const double	w		= 2.0 * PI * f;
		dRe = nTimes == 1 ? 0.0 : -dCut / (w * w);		// 1/(iω) と 1/(iω)^2
		dIm = nTimes == 1 ? -dCut / w : 0.0;
	});
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsJmaBaseline
// [機能]	最初の 5秒の平均を求める
// [引数]	pAcc	: 加速度
//			nCount	: 点数
//			dRate	: 周波数 [Hz]
// [戻値]	平均。引数の誤りは 0
// [備考]	点数が 5秒分に足りなければ、全部の平均
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
double HsJmaBaseline(const double* pAcc, int64_t nCount, double dRate)
{
	if (!pAcc || nCount < 1 || !(dRate > 0.0) || !std::isfinite(dRate))
	{
		return 0.0;
	}
	const int64_t	n	= std::clamp<int64_t>(std::llround(std::min(JMA_MEAN_SEC * dRate,
		static_cast<double>(COUNT_MAX))), 1, nCount);
	double			d	= 0.0;
	for (int64_t i = 0; i < n; ++i)
	{
		d += pAcc[i];
	}
	return d / static_cast<double>(n);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsJmaVelocity
// [機能]	気象庁の図に合わせた速度を求める
// [引数]	pAcc	: 加速度 [gal]
//			nCount	: 点数
//			dRate	: 周波数 [Hz]
//			pOut	: 出力先 [cm/s]
// [戻値]	true:成功、false:引数の誤り、数でない値
// [備考]	周期5秒の3次のバターワース高域通過 s^3/((s+w)(s^2+ws+w^2)) と 1/s。s を約して、
//			s^2/(s^2+ws+w^2) と 1/(s+w) の2段にする
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsJmaVelocity(const double* pAcc, int64_t nCount, double dRate, double* pOut)
{
	if (!pAcc || !pOut || nCount < 1 || !(dRate > 0.0) || !std::isfinite(dRate) || !IsAllFinite(pAcc, nCount))
	{
		return false;
	}
	const double	dMean	= HsJmaBaseline(pAcc, nCount, dRate);
	const double	w		= 2.0 * PI / JMA_VEL_PERIOD;
	CBiquad			high(dRate, 1.0, 0.0, 0.0, 1.0, w, w * w);
	CBiquad			first(dRate, 1.0, w);
	for (int64_t i = 0; i < nCount; ++i)
	{
		pOut[i] = first.Step(high.Step(pAcc[i] - dMean));
	}
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsJmaDisplacement
// [機能]	気象庁の図に合わせた変位を求める
// [引数]	pAcc	: 加速度 [gal]
//			nCount	: 点数
//			dRate	: 周波数 [Hz]
//			pOut	: 出力先 [cm]
// [戻値]	true:成功、false:引数の誤り、数でない値
// [備考]	固有周期6秒、減衰定数0.55 の振動系 1/(s^2+2hws+w^2)
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsJmaDisplacement(const double* pAcc, int64_t nCount, double dRate, double* pOut)
{
	if (!pAcc || !pOut || nCount < 1 || !(dRate > 0.0) || !std::isfinite(dRate) || !IsAllFinite(pAcc, nCount))
	{
		return false;
	}
	const double	dMean	= HsJmaBaseline(pAcc, nCount, dRate);
	const double	w		= 2.0 * PI / JMA_DISP_PERIOD;
	CBiquad			sys(dRate, 0.0, 0.0, 1.0, 1.0, 2.0 * JMA_DISP_DAMPING * w, w * w);
	for (int64_t i = 0; i < nCount; ++i)
	{
		pOut[i] = sys.Step(pAcc[i] - dMean);
	}
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsVectorSum
// [機能]	3成分の二乗和の平方根を求める
// [引数]	pX, pY, pZ	: 3成分
//			nCount		: 点数
//			pOut		: 出力先。入力のどれかと同じでもよい
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void HsVectorSum(const double* pX, const double* pY, const double* pZ, int64_t nCount, double* pOut)
{
	for (int64_t i = 0; i < nCount; ++i)
	{
		pOut[i] = std::sqrt(pX[i] * pX[i] + pY[i] * pY[i] + pZ[i] * pZ[i]);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsIntensityFilter
// [機能]	計測震度のフィルターを掛ける
// [引数]	pIn		: 加速度 [gal]
//			nCount	: 点数
//			dRate	: 周波数 [Hz]
//			pOut	: 出力先
// [戻値]	true:成功、false:16点未満など
// [備考]	気象庁「計測震度の算出方法」の FL × FH × FF。位相は変えない。0 Hz は 0
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsIntensityFilter(const double* pIn, int64_t nCount, double dRate, double* pOut)
{
	const int64_t	nPad	= PadCount(INTENSITY_PAD_SEC * dRate);
	return Convolve(pIn, nCount, dRate, nPad, pOut, [](double f, double& dRe, double& dIm)
	{
		const double	r		= f / 0.5;
		const double	dLow	= std::sqrt(-std::expm1(-(r * r * r)));
		const double	y		= f / 10.0;
		const double	y2		= y * y;
		const double	dPoly	= 1.0 + y2 * (0.694 + y2 * (0.241 + y2 * (0.0557 + y2 * (0.009664
			+ y2 * (0.00134 + y2 * 0.000155)))));
		dRe = dLow * std::sqrt(1.0 / (f * dPoly));
		dIm = 0.0;
	});
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsIntensityOf
// [機能]	区間全体の震度を求める
// [引数]	pSum		: フィルターを掛けて3成分を合成した波形 [gal]
//			nCount		: 点数
//			dRate		: 周波数 [Hz]
//			dIntensity	: 震度(丸める前)
// [戻値]	true:成功、false:0.3秒に満たない、数でない値、メモリ不足
// [備考]	a は、大きい方から n 番目(n は 0.3秒 × 周波数を四捨五入した点数)の値
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsIntensityOf(const double* pSum, int64_t nCount, double dRate, double& dIntensity)
{
	if (!pSum || !(dRate > 0.0) || !std::isfinite(dRate) || nCount < 1 || nCount < ShindoCount(dRate)
		|| !IsAllFinite(pSum, nCount))
	{
		return false;
	}
	CHsArray<double>	aWork;
	if (!aWork.SetSize(nCount))
	{
		return false;
	}
	double* const	p		= aWork.GetData();
	const int64_t	n		= ShindoCount(dRate);
	std::copy(pSum, pSum + nCount, p);
	std::nth_element(p, p + n - 1, p + nCount, std::greater<double>());
	dIntensity = IntensityFromA(p[n - 1]);
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsIntensitySeries
// [機能]	直前の一定の時間の震度を、1秒ごとに求める
// [引数]	pSum		: フィルターを掛けて3成分を合成した波形 [gal]
//			nCount		: 点数
//			dRate		: 周波数 [Hz]
//			dWindowSec	: 窓の長さ [s]。1秒の整数倍に丸める(1秒以上)
//			pOut		: 出力先(丸める前の値)。pSum と同じでもよい
//			dMax		: 出力した値の最大
// [戻値]	true:成功、false:引数の誤り、0.3秒に満たない、数でない値、メモリ不足
// [備考]	区間の先頭から1秒ごとの塊に分ける。塊の点の値は、その塊を含んで直前 dWindowSec 秒の震度。
//			区間の初めは、あるだけの塊を使う。周波数が 1 Hz 未満なら、塊は1点
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsIntensitySeries(const double* pSum, int64_t nCount, double dRate, double dWindowSec, double* pOut,
	double& dMax)
{
	// 条件チェック=================================================================================
	if (!pSum || !pOut || !(dRate > 0.0) || !std::isfinite(dRate) || !(dWindowSec > 0.0) || nCount < 1
		|| nCount > COUNT_MAX || nCount < ShindoCount(dRate) || !IsAllFinite(pSum, nCount))
	{
		return false;
	}
	// 塊の大きさと、窓の中の塊の数=================================================================
	const int64_t	n			= ShindoCount(dRate);
	const double	dBlock		= std::max(1.0, dRate);							// 塊の点数(端数あり)
	const auto		TopOf		= [&](int64_t b)								// 塊 b の先頭
	{
		return std::min<int64_t>(nCount, std::llround(std::min(static_cast<double>(b) * dBlock,
			static_cast<double>(COUNT_MAX))));
	};
	const int64_t	nLenMax		= std::min<int64_t>(nCount, static_cast<int64_t>(std::min(std::ceil(dBlock) + 1.0,
		static_cast<double>(COUNT_MAX))));
	const int64_t	nAll		= static_cast<int64_t>(static_cast<double>(nCount) / dBlock) + 2;		// 塊の数の上限
	const double	dBlocks		= std::min(dWindowSec * dRate / dBlock, static_cast<double>(nAll));
	const int64_t	nRing		= std::max<int64_t>(1, std::llround(dBlocks));
	const int64_t	nStride		= std::min(n, nLenMax);
	CHsArray<double>	aTop;			// 塊ごとの大きい値。古いものから上書きする
	CHsArray<double>	aBlock;			// 今の塊
	CHsArray<int64_t>	aLen;
	CHsArray<Head>		aHeap;
	if (!aTop.SetSize(nRing * nStride) || !aBlock.SetSize(nLenMax) || !aLen.SetSize(nRing) || !aHeap.SetSize(nRing))
	{
		return false;
	}
	// 塊ごとに求める===============================================================================
	dMax = HS_INTENSITY_FLOOR;
	int64_t	nDone	= 0;				// 値を入れた点数
	for (int64_t b = 0; nDone < nCount; ++b)
	{
		const int64_t	nEnd	= std::max(nDone + 1, TopOf(b + 1));
		const int64_t	nLen	= nEnd - nDone;
		const int64_t	nKeep	= std::min(nStride, nLen);
		double* const	p		= aBlock.GetData();
		std::copy(pSum + nDone, pSum + nEnd, p);
		std::partial_sort(p, p + nKeep, p + nLen, std::greater<double>());
		const int64_t	nSlot	= b % nRing;
		std::copy(p, p + nKeep, aTop.GetData() + nSlot * nStride);
		aLen[nSlot] = nKeep;
		double	a	= 0.0;
		if (!NthLargest(aTop.GetData(), nStride, aLen.GetData(), nRing, n, aHeap.GetData(), a))
		{
			// 窓が 0.3秒より短い指定。窓の一番小さい値を使う
			a = aTop[nSlot * nStride + nKeep - 1];
		}
		const double	dValue	= IntensityFromA(a);
		std::fill(pOut + nDone, pOut + nEnd, dValue);
		dMax	= std::max(dMax, dValue);
		nDone	= nEnd;
	}
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsRoundIntensity
// [機能]	震度を、発表する値に丸める
// [引数]	dIntensity	: 震度
// [戻値]	小数第1位までの値
// [備考]	小数第3位を四捨五入して小数第2位までにしてから、第2位を切り捨てる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
double HsRoundIntensity(double dIntensity)
{
	if (!std::isfinite(dIntensity))
	{
		return dIntensity;
	}
	const double	d100	= std::round(dIntensity * 100.0);
	return std::trunc(d100 / 10.0) / 10.0;
}
