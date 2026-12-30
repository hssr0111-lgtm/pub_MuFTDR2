//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsFftBand.cpp
//	目的		:	実数の並びから、決まった周波数の範囲だけを残す
//	作成		:	2026/12/29	渡辺　裕朗
//	アルゴリズム:	N 点の実数を、M = N/2 点の複素数とみなして変換する。長い FFT はメモリの読み書きに時間がかかるので、
//					M = 行数 × 列数 の表とみなし、列の FFT、回転の係数の掛け算、行の FFT に分ける(4段法)。
//					スレッドで分けられ、並べ替えもしない。k 番の成分は、行 k % 行数、列 k / 行数 にできる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "lib/HsMeas/HsFftBand.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <complex>
#include <cstddef>
#include <new>

#include "lib/base/HsArray.h"
#include "lib/base/HsParallel.h"

// スレッドは HsParallel を使う
#define POCKETFFT_NO_MULTITHREADING
#include "pocketfft_hdronly.h"

namespace
{
	using CFLOAT	= std::complex<float>;
	using CDOUBLE	= std::complex<double>;

	constexpr int64_t	WORK_PER_THREAD	= 1 << 14;		// 1スレッドに持たせる複素数の数の下限
	constexpr int64_t	COLUMN_BLOCK	= 64;			// 一度に変換する列の数。SIMD の幅の倍数
	constexpr int64_t	ROW_BLOCK		= 16;			// 一度に変換する行の数。同上
	constexpr int		TABLE_BITS		= 13;			// 回転の係数の表を2つに分ける位置
	constexpr double	PI				= 3.14159265358979323846;

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	回転の係数 exp(-2πi・n/N)。2つの表の積で求める。全部の n の表を持たず、精度は double のまま
	//-----------------------------------------------------------------------------------------------------------------
	class CTwiddle
	{
	public:
		// 失敗したら false
		bool	Create(int64_t nSize)
		{
			const int64_t	nLow	= int64_t{ 1 } << TABLE_BITS;
			if (!m_aLow.SetSize(nLow) || !m_aHigh.SetSize((nSize >> TABLE_BITS) + 1))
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
				m_aHigh[i] = std::polar(1.0, dStep * static_cast<double>(i << TABLE_BITS));
			}
			m_pLow	= m_aLow.GetData();
			m_pHigh	= m_aHigh.GetData();
			return true;
		}
		// n は 0～点数-1
		CDOUBLE	Get(int64_t n) const
		{
			const CDOUBLE&	a	= m_pLow[n & ((int64_t{ 1 } << TABLE_BITS) - 1)];
			const CDOUBLE&	b	= m_pHigh[n >> TABLE_BITS];
			return CDOUBLE(a.real() * b.real() - a.imag() * b.imag(), a.real() * b.imag() + a.imag() * b.real());
		}

	private:
		CHsArray<CDOUBLE>	m_aLow;				// 下の桁
		CHsArray<CDOUBLE>	m_aHigh;			// 上の桁
		const CDOUBLE*		m_pLow	= nullptr;
		const CDOUBLE*		m_pHigh	= nullptr;
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	RowCount
	// [機能]	M 個の複素数を並べる表の行数を決める
	// [引数]	nCount	: 複素数の数 M
	// [戻値]	行数。M を割り切り、2乗が M 以下の、一番大きい2の累乗
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int64_t RowCount(int64_t nCount)
	{
		int64_t	nRows	= 1;
		while (nCount % (nRows * 2) == 0 && nRows * nRows * 4 <= nCount)
		{
			nRows *= 2;
		}
		return nRows;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	KeepBand
	// [機能]	周波数の区画の組 k と M-k のうち、残す方だけにする
	// [引数]	a			: 変換した複素数の k 番
	//			b			: 同じく M-k 番。k が 0 のときは使わない
	//			bKeepA		: true:区画 k を残す
	//			bKeepB		: true:区画 M-k を残す(k が 0 なら、最高周波数の区画 M)
	//			k			: 区画の番号。0～M/2
	//			twiddle		: N 点の回転の係数
	// [戻値]	なし
	// [備考]	実数を2つずつ複素数にして変換したので、区画 k の値は、k 番と M-k 番の値から求まる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void KeepBand(CFLOAT& a, CFLOAT& b, bool bKeepA, bool bKeepB, int64_t k, const CTwiddle& twiddle)
	{
		if (bKeepA && bKeepB)
		{
			return;
		}
		if (!bKeepA && !bKeepB)
		{
			a = CFLOAT();
			b = CFLOAT();
			return;
		}
		// 平均値と最高周波数の組-------------------------------------------------------------------
		if (k == 0)
		{
			const float	fLow	= bKeepA ? (a.real() + a.imag()) * 0.5f : 0.0f;
			const float	fHigh	= bKeepB ? (a.real() - a.imag()) * 0.5f : 0.0f;
			a = CFLOAT(fLow + fHigh, fLow - fHigh);
			return;
		}
		// 区画の値にして、残さない方を 0 にしてから戻す--------------------------------------------
		const CDOUBLE	w		= twiddle.Get(k);
		const CDOUBLE	zA		= a;
		const CDOUBLE	zB		= std::conj(CDOUBLE(b));
		const CDOUBLE	even	= (zA + zB) * 0.5;
		const CDOUBLE	diff	= zA - zB;
		const CDOUBLE	odd		= CDOUBLE(diff.imag() * 0.5, diff.real() * -0.5);		// diff * (-i/2)
		const CDOUBLE	turn	= CDOUBLE(w.real() * odd.real() - w.imag() * odd.imag(), w.real() * odd.imag() + w.imag() * odd.real());
		const CDOUBLE	xA		= bKeepA ? even + turn : CDOUBLE();
		const CDOUBLE	xB		= bKeepB ? even - turn : CDOUBLE();						// 区画 M-k の共役
		const CDOUBLE	sum		= (xA + xB) * 0.5;
		const CDOUBLE	sub		= (xA - xB) * 0.5;
		// i * conj(w) * sub
		const CDOUBLE	back	= CDOUBLE(w.imag() * sub.real() - w.real() * sub.imag(), w.real() * sub.real() + w.imag() * sub.imag());
		a = CFLOAT(sum + back);
		b = CFLOAT(std::conj(sum - back));
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsFftSize
// [機能]	FFT の速い点数を求める
// [引数]	nMin	: 必要な点数。2 以上
// [戻値]	nMin 以上の偶数。余りは、2の累乗に切り上げるよりずっと少ない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int64_t HsFftSize(int64_t nMin)
{
	const int64_t	nCount	= std::max<int64_t>(1, (nMin + 1) / 2);
	int64_t			nRows	= 1;
	while (nRows * nRows * 4 <= nCount)
	{
		nRows *= 2;
	}
	const size_t	nColumns	= static_cast<size_t>((nCount + nRows - 1) / nRows);
	return 2 * nRows * static_cast<int64_t>(pocketfft::detail::util::good_size_cmplx(nColumns));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsFftBand
// [機能]	周波数の区画 [nFrom, nTo) の成分だけにする
// [引数]	pData		: 値。結果を上書きする
//			nSize		: 点数。HsFftSize の値
//			nFrom		: 残す最初の区画
//			nTo			: 残す最後の区画の次
//			pProgress	: 進捗の通知先。nullptr なら通知しない
//			nThreads	: スレッド数。0 は自動
// [戻値]	Ok、BadArgument、NoMemory、Canceled
// [備考]	結果はスレッド数で変わらない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsAnalResult HsFftBand(float* pData, int64_t nSize, int64_t nFrom, int64_t nTo, IHsProgress* pProgress, int nThreads)
{
	// 準備=========================================================================================
	if (!pData || nSize < 2 || nSize % 2 != 0)
	{
		return EHsAnalResult::BadArgument;
	}
	const int64_t	nCount		= nSize / 2;				// 複素数の数
	const int64_t	nRows		= RowCount(nCount);
	const int64_t	nColumns	= nCount / nRows;
	const int		nUse		= HsPickThreads(nThreads, nCount, WORK_PER_THREAD);
	CFLOAT* const	pTable		= reinterpret_cast<CFLOAT*>(pData);
	CTwiddle		twiddle;
	if (!twiddle.Create(nSize))
	{
		return EHsAnalResult::NoMemory;
	}
	const std::ptrdiff_t			nItem	= sizeof(CFLOAT);
	const pocketfft::stride_t		stride	= { nColumns * nItem, nItem };
	std::atomic<bool>				bFailed{ false };
	int								nPhase	= 0;

	// まとまりごとに並列で行う。5つの段階を通して進捗を通知する。false は中止か失敗
	const auto	Run	= [&](int64_t nItems, int64_t nBlock, auto func)
	{
		constexpr int64_t	PHASES	= 5;
		const int64_t		nBlocks	= (nItems + nBlock - 1) / nBlock;
		const int64_t		nGroup	= std::max<int64_t>(static_cast<int64_t>(nUse) * 4, nBlocks / 16 + 1);
		for (int64_t nBase = 0; nBase < nBlocks; nBase += nGroup)
		{
			if (pProgress && !pProgress->OnProgress(nPhase * nBlocks + nBase, PHASES * nBlocks))
			{
				return false;
			}
			HsParallelInvoke(std::min(nGroup, nBlocks - nBase), nUse, [&](int64_t j, int)
			{
				try
				{
					const int64_t	nTop	= (nBase + j) * nBlock;
					func(nTop, std::min(nItems, nTop + nBlock));
				}
				catch (const std::exception&)
				{
					bFailed = true;		// 作業域の確保の失敗
				}
				return !bFailed;
			});
			if (bFailed)
			{
				return false;
			}
		}
		++nPhase;
		return true;
	};
	// 列の FFT
	const auto	Columns	= [&](bool bForward)
	{
		return Run(nColumns, COLUMN_BLOCK, [&, bForward](int64_t nTop, int64_t nEnd)
		{
			const pocketfft::shape_t	shape	= { static_cast<size_t>(nRows), static_cast<size_t>(nEnd - nTop) };
			pocketfft::c2c<float>(shape, stride, stride, { 0 }, bForward, pTable + nTop, pTable + nTop, 1.0f);
		});
	};
	// 行に回転の係数を掛ける。係数の表は N 点なので、番号は2倍
	const auto	Turn	= [&](int64_t nRow, bool bForward)
	{
		CFLOAT*	p	= pTable + nRow * nColumns;
		for (int64_t i = 0; i < nColumns; ++i)
		{
			const CDOUBLE	w	= twiddle.Get(nRow * i * 2);
			const float		fRe	= static_cast<float>(w.real());
			const float		fIm	= static_cast<float>(bForward ? w.imag() : -w.imag());
			p[i] = CFLOAT(p[i].real() * fRe - p[i].imag() * fIm, p[i].real() * fIm + p[i].imag() * fRe);
		}
	};
	// 行の FFT と、回転の係数
	const auto	Rows	= [&](bool bForward)
	{
		return Run(nRows, ROW_BLOCK, [&, bForward](int64_t nTop, int64_t nEnd)
		{
			for (int64_t r = nTop; bForward && r < nEnd; ++r)
			{
				Turn(r, true);
			}
			const pocketfft::shape_t	shape	= { static_cast<size_t>(nEnd - nTop), static_cast<size_t>(nColumns) };
			CFLOAT*						p		= pTable + nTop * nColumns;
			pocketfft::c2c<float>(shape, stride, stride, { 1 }, bForward, p, p, bForward ? 1.0f : 1.0f / static_cast<float>(nCount));
			for (int64_t r = nTop; !bForward && r < nEnd; ++r)
			{
				Turn(r, false);
			}
		});
	};

	// 変換、区画の選択、逆変換=====================================================================
	const auto	At		= [&](int64_t k) -> CFLOAT& { return pTable[(k % nRows) * nColumns + k / nRows]; };
	const auto	Keep	= [&](int64_t k) { return k >= nFrom && k < nTo; };
	const auto	Select	= [&](int64_t nTop, int64_t nEnd)
	{
		for (int64_t k = nTop; k < nEnd; ++k)
		{
			KeepBand(At(k), At(k == 0 ? 0 : nCount - k), Keep(k), Keep(nCount - k), k, twiddle);
		}
	};
	const bool	bDone	= Columns(true) && Rows(true) && Run(nCount / 2 + 1, WORK_PER_THREAD, Select)
		&& Rows(false) && Columns(false);
	return bDone ? EHsAnalResult::Ok : bFailed ? EHsAnalResult::NoMemory : EHsAnalResult::Canceled;
}
