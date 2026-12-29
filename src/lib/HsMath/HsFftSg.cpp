//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsFftSg.cpp
//	目的		:	実数FFT(単精度)
//	アルゴリズム:	大浦 拓哉氏の fftsg (Split-Radix)。旧版の HSMFFT4.h, HSMCoreFFT.h (作成 渡辺 裕朗)の
//					テンプレート版を float にして移した。計算の順序は変えていない
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "lib/HsMath/HsFftSg.h"

#include <cmath>

#include "lib/HsMath/HsMathVC6.h"

// float どうしの式も double で計算し、代入で丸める(旧版の x87 と同じ)
#pragma clang fp eval_method(double)

namespace
{
	// 旧版(x87、演算精度53bit)で float の変数がレジスタに残っていた間の精度。
	// どの代入が丸められないかは、VC6 /O2 の出力に合わせた
	using Reg = double;

	constexpr int	CDFT_RECURSIVE_N	= 512;	// この要素数を超える間は、再帰で分割する

	// 内部の関数の宣言(説明は実体の側)
	void FftMakect(int nc, int* ip, float* c);
	void FftMakewt(int nw, int* ip, float* w);
	void FftBitrv2(int n, int* ip, float* a);
	void FftCftfle4(int n, float* a);
	void FftCftble4(int n, float* a);
	void FftCftf1st(int n, float* a, float* w);
	void FftCftb1st(int n, float* a, float* w);
	void FftCftfmdl(int n, float* a, float* w);
	void FftCftbmdl(int n, float* a, float* w);
	void FftCftffix(int n, float* a, float* w);
	void FftCftbfix(int n, float* a, float* w);
	void FftCftfsub(int n, float* a, int nw, float* w);
	void FftCftbsub(int n, float* a, int nw, float* w);
	void FftRftfsub(int n, float* a, int nc, float* c);
	void FftRftbsub(int n, float* a, int nc, float* c);
	void FftRdft(int n, int isgn, float* a, int* ip, float* w);

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FftMakect
	// [機能]	実数FFTの前後処理で使う余弦、正弦の表を作る
	// [引数]	nc	: 表の大きさ
	//			ip	: ip[1] に nc を控える
	//			c	: 表の出力先
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void FftMakect(int nc, int* ip, float* c)
	{
		int j, nch;
		float delta;

		ip[1] = nc;
		if (nc > 1) {
			nch = nc >> 1;
			delta = (float)HsAtan(1.0) / nch;
			c[0] = (float)HsCos(delta * nch);
			c[nch] = (float)0.5 * c[0];
			for (j = 1; j < nch; j++) {
				c[j] = (float)(0.5 * HsCos(delta * j));
				c[nc - j] = (float)(0.5 * HsSin(delta * j));
			}
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FftMakewt
	// [機能]	複素FFTで使う回転因子の表を作る
	// [引数]	nw	: 表の大きさ
	//			ip	: ip[0] に nw、ip[1] に 1 を控える
	//			w	: 表の出力先
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void FftMakewt(int nw, int* ip, float* w)
	{
		int j, nwh, nw0, nw1;
		float delta, wn4r, wk1r, wk1i, wk3r, wk3i;

		ip[0] = nw;
		ip[1] = 1;
		// 先頭の段の表=============================================================================
		if (nw > 2) {
			nwh = nw >> 1;
			delta = (float)HsAtan(1.0) / nwh;
			wn4r = (float)HsCos(delta * nwh);
			w[0] = 1;
			w[1] = wn4r;
			if (nwh >= 4) {
				w[2] = (float)(0.5 / HsCos(delta * 2));
				w[3] = (float)(0.5 / HsCos(delta * 6));
			}
			for (j = 4; j < nwh; j += 4) {
				w[j] = (float)HsCos(delta * j);
				w[j + 1] = (float)HsSin(delta * j);
				w[j + 2] = (float)HsCos(3 * delta * j);
				w[j + 3] = (float)HsSin(3 * delta * j);
			}
			// 後の段の表を、前の段の表から作る=====================================================
			nw0 = 0;
			while (nwh > 2) {
				nw1 = nw0 + nwh;
				nwh >>= 1;
				w[nw1] = 1;
				w[nw1 + 1] = wn4r;
				if (nwh >= 4) {
					wk1r = w[nw0 + 4];
					wk3r = w[nw0 + 6];
					w[nw1 + 2] = (float)0.5 / wk1r;
					w[nw1 + 3] = (float)0.5 / wk3r;
				}
				for (j = 4; j < nwh; j += 4) {
					wk1r = w[nw0 + 2 * j];
					wk1i = w[nw0 + 2 * j + 1];
					wk3r = w[nw0 + 2 * j + 2];
					wk3i = w[nw0 + 2 * j + 3];
					w[nw1 + j] = wk1r;
					w[nw1 + j + 1] = wk1i;
					w[nw1 + j + 2] = wk3r;
					w[nw1 + j + 3] = wk3i;
				}
				nw0 = nw1;
			}
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FftBitrv2
	// [機能]	データをビット反転の順に並べ替える
	// [引数]	n	: a の要素数(実部と虚部を合わせた数)
	//			ip	: 添字の表を作る作業域
	//			a	: データ(実部と虚部の交互)。結果で上書きする
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void FftBitrv2(int n, int* ip, float* a)
	{
		int j, j1, k, k1, l, m, m2;
		float xr, xi, yr, yi;

		// ビット反転の添字の表の作成===============================================================
		ip[0] = 0;
		l = n;
		m = 1;
		while ((m << 3) < l) {
			l >>= 1;
			for (j = 0; j < m; j++) {
				ip[m + j] = ip[j] + l;
			}
			m <<= 1;
		}
		m2 = 2 * m;
		// 並べ替え=================================================================================
		if ((m << 3) == l) {
			for (k = 0; k < m; k++) {
				for (j = 0; j < k; j++) {
					j1 = 2 * j + ip[k];
					k1 = 2 * k + ip[j];
					xr = a[j1];
					xi = a[j1 + 1];
					yr = a[k1];
					yi = a[k1 + 1];
					a[j1] = yr;
					a[j1 + 1] = yi;
					a[k1] = xr;
					a[k1 + 1] = xi;
					j1 += m2;
					k1 += 2 * m2;
					xr = a[j1];
					xi = a[j1 + 1];
					yr = a[k1];
					yi = a[k1 + 1];
					a[j1] = yr;
					a[j1 + 1] = yi;
					a[k1] = xr;
					a[k1 + 1] = xi;
					j1 += m2;
					k1 -= m2;
					xr = a[j1];
					xi = a[j1 + 1];
					yr = a[k1];
					yi = a[k1 + 1];
					a[j1] = yr;
					a[j1 + 1] = yi;
					a[k1] = xr;
					a[k1 + 1] = xi;
					j1 += m2;
					k1 += 2 * m2;
					xr = a[j1];
					xi = a[j1 + 1];
					yr = a[k1];
					yi = a[k1 + 1];
					a[j1] = yr;
					a[j1 + 1] = yi;
					a[k1] = xr;
					a[k1 + 1] = xi;
				}
				// 対角の位置の入替え---------------------------------------------------------------
				j1 = 2 * k + m2 + ip[k];
				k1 = j1 + m2;
				xr = a[j1];
				xi = a[j1 + 1];
				yr = a[k1];
				yi = a[k1 + 1];
				a[j1] = yr;
				a[j1 + 1] = yi;
				a[k1] = xr;
				a[k1 + 1] = xi;
			}
		} else {
			// もう一方の大きさの場合---------------------------------------------------------------
			for (k = 1; k < m; k++) {
				for (j = 0; j < k; j++) {
					j1 = 2 * j + ip[k];
					k1 = 2 * k + ip[j];
					xr = a[j1];
					xi = a[j1 + 1];
					yr = a[k1];
					yi = a[k1 + 1];
					a[j1] = yr;
					a[j1 + 1] = yi;
					a[k1] = xr;
					a[k1 + 1] = xi;
					j1 += m2;
					k1 += m2;
					xr = a[j1];
					xi = a[j1 + 1];
					yr = a[k1];
					yi = a[k1 + 1];
					a[j1] = yr;
					a[j1 + 1] = yi;
					a[k1] = xr;
					a[k1 + 1] = xi;
				}
			}
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FftCftfle4
	// [機能]	順変換の、8要素または4要素の複素FFT
	// [引数]	n	: a の要素数(実部と虚部を合わせた数)
	//			a	: データ(実部と虚部の交互)。結果で上書きする
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void FftCftfle4(int n, float* a)
	{
		float x0i, x1r, x1i, x2i, x3r, x3i;
		Reg x0r, x2r;

		if (n == 8) {
			x0r = a[0] + a[4];
			x0i = a[1] + a[5];
			x1r = a[0] - a[4];
			x1i = a[1] - a[5];
			x2r = a[2] + a[6];
			x2i = a[3] + a[7];
			x3r = a[2] - a[6];
			x3i = a[3] - a[7];
			a[0] = x0r + x2r;
			a[1] = x0i + x2i;
			a[2] = x0r - x2r;
			a[3] = x0i - x2i;
			a[4] = x1r - x3i;
			a[5] = x1i + x3r;
			a[6] = x1r + x3i;
			a[7] = x1i - x3r;
		} else if (n == 4) {
			x0r = a[0] - a[2];
			x0i = a[1] - a[3];
			a[0] += a[2];
			a[1] += a[3];
			a[2] = x0r;
			a[3] = x0i;
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FftCftble4
	// [機能]	逆変換の、8要素または4要素の複素FFT
	// [引数]	n	: a の要素数(実部と虚部を合わせた数)
	//			a	: データ(実部と虚部の交互)。結果で上書きする
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void FftCftble4(int n, float* a)
	{
		float x0i, x1r, x1i, x2i, x3r, x3i;
		Reg x0r, x2r;

		if (n == 8) {
			x0r = a[0] + a[4];
			x0i = a[1] + a[5];
			x1r = a[0] - a[4];
			x1i = a[1] - a[5];
			x2r = a[2] + a[6];
			x2i = a[3] + a[7];
			x3r = a[2] - a[6];
			x3i = a[3] - a[7];
			a[0] = x0r + x2r;
			a[1] = x0i + x2i;
			a[2] = x0r - x2r;
			a[3] = x0i - x2i;
			a[4] = x1r + x3i;
			a[5] = x1i - x3r;
			a[6] = x1r - x3i;
			a[7] = x1i + x3r;
		} else if (n == 4) {
			x0r = a[0] - a[2];
			x0i = a[1] - a[3];
			a[0] += a[2];
			a[1] += a[3];
			a[2] = x0r;
			a[3] = x0i;
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FftCftf1st
	// [機能]	順変換の最初の段のバタフライ
	// [引数]	n	: a の要素数(実部と虚部を合わせた数)
	//			a	: データ(実部と虚部の交互)。結果で上書きする
	//			w	: 回転因子の表
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void FftCftf1st(int n, float* a, float* w)
	{
		int j, j0, j1, j2, j3, k, m, mh;
		float wn4r, csc1, csc3, wk3r, wk3i, wd1r, wd1i, wd3r, wd3i;
		Reg wk1r, wk1i;
		float x1r, x1i, x2r, x2i, x3r, x3i, y0r, y0i, y1r, y1i, y2r, y2i,
			y3r, y3i;
		Reg x0r, x0i;

		// 先頭の点のバタフライ=====================================================================
		mh = n >> 3;
		m = 2 * mh;
		j1 = m;
		j2 = j1 + m;
		j3 = j2 + m;
		x0r = a[0] + a[j2];
		x0i = a[1] + a[j2 + 1];
		x1r = a[0] - a[j2];
		x1i = a[1] - a[j2 + 1];
		x2r = a[j1] + a[j3];
		x2i = a[j1 + 1] + a[j3 + 1];
		x3r = a[j1] - a[j3];
		x3i = a[j1 + 1] - a[j3 + 1];
		a[0] = x0r;
		a[1] = x0i;
		a[j1] = x2r;
		a[j1 + 1] = x2i;
		a[j2] = x1r - x3i;
		a[j2 + 1] = x1i + x3r;
		a[j3] = x1r + x3i;
		a[j3 + 1] = x1i - x3r;
		// 回転因子の初期値-------------------------------------------------------------------------
		wn4r = w[1];
		csc1 = w[2];
		csc3 = w[3];
		wd1r = 1;
		wd1i = 0;
		wd3r = 1;
		wd3i = 0;
		k = 0;
		// 4要素ずつ、前側のバタフライ==============================================================
		for (j = 2; j < mh - 2; j += 4) {
			k += 4;
			wk1r = (float)(csc1 * (wd1r + w[k]));
			wk1i = (float)(csc1 * (wd1i + w[k + 1]));
			wk3r = csc3 * (wd3r + w[k + 2]);
			wk3i = csc3 * (wd3i + w[k + 3]);
			wd1r = w[k];
			wd1i = w[k + 1];
			wd3r = w[k + 2];
			wd3i = w[k + 3];
			j1 = j + m;
			j2 = j1 + m;
			j3 = j2 + m;
			x0r = a[j] + a[j2];
			x0i = a[j + 1] + a[j2 + 1];
			x1r = a[j] - a[j2];
			x1i = a[j + 1] - a[j2 + 1];
			y0r = a[j + 2] + a[j2 + 2];
			y0i = a[j + 3] + a[j2 + 3];
			y1r = a[j + 2] - a[j2 + 2];
			y1i = a[j + 3] - a[j2 + 3];
			x2r = a[j1] + a[j3];
			x2i = a[j1 + 1] + a[j3 + 1];
			x3r = a[j1] - a[j3];
			x3i = a[j1 + 1] - a[j3 + 1];
			y2r = a[j1 + 2] + a[j3 + 2];
			y2i = a[j1 + 3] + a[j3 + 3];
			y3r = a[j1 + 2] - a[j3 + 2];
			y3i = a[j1 + 3] - a[j3 + 3];
			a[j] = x0r;
			a[j + 1] = x0i;
			a[j + 2] = y0r;
			a[j + 3] = y0i;
			a[j1] = x2r;
			a[j1 + 1] = x2i;
			a[j1 + 2] = y2r;
			a[j1 + 3] = y2i;
			// 差の組に回転因子を掛ける
			x0r = x1r - x3i;
			x0i = x1i + x3r;
			a[j2] = wk1r * x0r - wk1i * x0i;
			a[j2 + 1] = wk1r * x0i + wk1i * x0r;
			x0r = y1r - y3i;
			x0i = y1i + y3r;
			a[j2 + 2] = wd1r * x0r - wd1i * x0i;
			a[j2 + 3] = wd1r * x0i + wd1i * x0r;
			x0r = x1r + x3i;
			x0i = x1i - x3r;
			a[j3] = wk3r * x0r - wk3i * x0i;
			a[j3 + 1] = wk3r * x0i + wk3i * x0r;
			x0r = y1r + y3i;
			x0i = y1i - y3r;
			a[j3 + 2] = wd3r * x0r - wd3i * x0i;
			a[j3 + 3] = wd3r * x0i + wd3i * x0r;
			// 折り返した後ろ側のバタフライ---------------------------------------------------------
			j0 = m - j;
			j1 = j0 + m;
			j2 = j1 + m;
			j3 = j2 + m;
			x0r = a[j0] + a[j2];
			x0i = a[j0 + 1] + a[j2 + 1];
			x1r = a[j0] - a[j2];
			x1i = a[j0 + 1] - a[j2 + 1];
			y0r = a[j0 - 2] + a[j2 - 2];
			y0i = a[j0 - 1] + a[j2 - 1];
			y1r = a[j0 - 2] - a[j2 - 2];
			y1i = a[j0 - 1] - a[j2 - 1];
			x2r = a[j1] + a[j3];
			x2i = a[j1 + 1] + a[j3 + 1];
			x3r = a[j1] - a[j3];
			x3i = a[j1 + 1] - a[j3 + 1];
			y2r = a[j1 - 2] + a[j3 - 2];
			y2i = a[j1 - 1] + a[j3 - 1];
			y3r = a[j1 - 2] - a[j3 - 2];
			y3i = a[j1 - 1] - a[j3 - 1];
			a[j0] = x0r;
			a[j0 + 1] = x0i;
			a[j0 - 2] = y0r;
			a[j0 - 1] = y0i;
			a[j1] = x2r;
			a[j1 + 1] = x2i;
			a[j1 - 2] = y2r;
			a[j1 - 1] = y2i;
			x0r = x1r - x3i;
			x0i = x1i + x3r;
			a[j2] = wk1i * x0r - wk1r * x0i;
			a[j2 + 1] = wk1i * x0i + wk1r * x0r;
			x0r = y1r - y3i;
			x0i = y1i + y3r;
			a[j2 - 2] = wd1i * x0r - wd1r * x0i;
			a[j2 - 1] = wd1i * x0i + wd1r * x0r;
			x0r = x1r + x3i;
			x0i = x1i - x3r;
			a[j3] = -wk3i * x0r + wk3r * x0i;
			a[j3 + 1] = -wk3i * x0i - wk3r * x0r;
			x0r = y1r + y3i;
			x0i = y1i - y3r;
			a[j3 - 2] = -wd3i * x0r + wd3r * x0i;
			a[j3 - 1] = -wd3i * x0i - wd3r * x0r;
		}
		// 中央の手前の点---------------------------------------------------------------------------
		wk1r = csc1 * (wd1r + wn4r);
		wk1i = csc1 * (wd1i + wn4r);
		wk3r = csc3 * (wd3r - wn4r);
		wk3i = csc3 * (wd3i + wn4r);
		j0 = mh;
		j1 = j0 + m;
		j2 = j1 + m;
		j3 = j2 + m;
		x0r = a[j0 - 2] + a[j2 - 2];
		x0i = a[j0 - 1] + a[j2 - 1];
		x1r = a[j0 - 2] - a[j2 - 2];
		x1i = a[j0 - 1] - a[j2 - 1];
		x2r = a[j1 - 2] + a[j3 - 2];
		x2i = a[j1 - 1] + a[j3 - 1];
		x3r = a[j1 - 2] - a[j3 - 2];
		x3i = a[j1 - 1] - a[j3 - 1];
		a[j0 - 2] = x0r;
		a[j0 - 1] = x0i;
		a[j1 - 2] = x2r;
		a[j1 - 1] = x2i;
		// 差の組に回転因子を掛ける
		x0r = x1r - x3i;
		x0i = x1i + x3r;
		a[j2 - 2] = wk1r * x0r - wk1i * x0i;
		a[j2 - 1] = wk1r * x0i + wk1i * x0r;
		x0r = x1r + x3i;
		x0i = x1i - x3r;
		a[j3 - 2] = wk3r * x0r - wk3i * x0i;
		a[j3 - 1] = wk3r * x0i + wk3i * x0r;
		// 中央の点---------------------------------------------------------------------------------
		x0r = a[j0] + a[j2];
		x0i = a[j0 + 1] + a[j2 + 1];
		x1r = a[j0] - a[j2];
		x1i = a[j0 + 1] - a[j2 + 1];
		x2r = a[j1] + a[j3];
		x2i = a[j1 + 1] + a[j3 + 1];
		x3r = a[j1] - a[j3];
		x3i = a[j1 + 1] - a[j3 + 1];
		a[j0] = x0r;
		a[j0 + 1] = x0i;
		a[j1] = x2r;
		a[j1 + 1] = x2i;
		x0r = x1r - x3i;
		x0i = x1i + x3r;
		a[j2] = wn4r * (x0r - x0i);
		a[j2 + 1] = wn4r * (x0i + x0r);
		x0r = x1r + x3i;
		x0i = x1i - x3r;
		a[j3] = -wn4r * (x0r + x0i);
		a[j3 + 1] = -wn4r * (x0i - x0r);
		// 中央の次の点-----------------------------------------------------------------------------
		x0r = a[j0 + 2] + a[j2 + 2];
		x0i = a[j0 + 3] + a[j2 + 3];
		x1r = a[j0 + 2] - a[j2 + 2];
		x1i = a[j0 + 3] - a[j2 + 3];
		x2r = a[j1 + 2] + a[j3 + 2];
		x2i = a[j1 + 3] + a[j3 + 3];
		x3r = a[j1 + 2] - a[j3 + 2];
		x3i = a[j1 + 3] - a[j3 + 3];
		a[j0 + 2] = x0r;
		a[j0 + 3] = x0i;
		a[j1 + 2] = x2r;
		a[j1 + 3] = x2i;
		x0r = x1r - x3i;
		x0i = x1i + x3r;
		a[j2 + 2] = wk1i * x0r - wk1r * x0i;
		a[j2 + 3] = wk1i * x0i + wk1r * x0r;
		x0r = x1r + x3i;
		x0i = x1i - x3r;
		a[j3 + 2] = -wk3i * x0r + wk3r * x0i;
		a[j3 + 3] = -wk3i * x0i - wk3r * x0r;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FftCftb1st
	// [機能]	逆変換の最初の段のバタフライ
	// [引数]	n	: a の要素数(実部と虚部を合わせた数)
	//			a	: データ(実部と虚部の交互)。結果で上書きする
	//			w	: 回転因子の表
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void FftCftb1st(int n, float* a, float* w)
	{
		int j, j0, j1, j2, j3, k, m, mh;
		float wn4r, csc1, csc3, wk3r, wk3i, wd1r, wd1i, wd3r, wd3i;
		Reg wk1r, wk1i;
		float x1r, x1i, x2r, x2i, x3r, x3i, y0r, y0i, y1r, y1i, y2r, y2i,
			y3r, y3i;
		Reg x0r, x0i;

		// 先頭の点のバタフライ=====================================================================
		mh = n >> 3;
		m = 2 * mh;
		j1 = m;
		j2 = j1 + m;
		j3 = j2 + m;
		x0r = a[0] + a[j2];
		x0i = a[1] + a[j2 + 1];
		x1r = a[0] - a[j2];
		x1i = a[1] - a[j2 + 1];
		x2r = a[j1] + a[j3];
		x2i = a[j1 + 1] + a[j3 + 1];
		x3r = a[j1] - a[j3];
		x3i = a[j1 + 1] - a[j3 + 1];
		a[0] = x0r;
		a[1] = x0i;
		a[j1] = x2r;
		a[j1 + 1] = x2i;
		a[j2] = x1r + x3i;
		a[j2 + 1] = x1i - x3r;
		a[j3] = x1r - x3i;
		a[j3 + 1] = x1i + x3r;
		// 回転因子の初期値-------------------------------------------------------------------------
		wn4r = w[1];
		csc1 = w[2];
		csc3 = w[3];
		wd1r = 1;
		wd1i = 0;
		wd3r = 1;
		wd3i = 0;
		k = 0;
		// 4要素ずつ、前側のバタフライ==============================================================
		for (j = 2; j < mh - 2; j += 4) {
			k += 4;
			wk1r = (float)(csc1 * (wd1r + w[k]));
			wk1i = (float)(csc1 * (wd1i + w[k + 1]));
			wk3r = csc3 * (wd3r + w[k + 2]);
			wk3i = csc3 * (wd3i + w[k + 3]);
			wd1r = w[k];
			wd1i = w[k + 1];
			wd3r = w[k + 2];
			wd3i = w[k + 3];
			j1 = j + m;
			j2 = j1 + m;
			j3 = j2 + m;
			x0r = a[j] + a[j2];
			x0i = a[j + 1] + a[j2 + 1];
			x1r = a[j] - a[j2];
			x1i = a[j + 1] - a[j2 + 1];
			y0r = a[j + 2] + a[j2 + 2];
			y0i = a[j + 3] + a[j2 + 3];
			y1r = a[j + 2] - a[j2 + 2];
			y1i = a[j + 3] - a[j2 + 3];
			x2r = a[j1] + a[j3];
			x2i = a[j1 + 1] + a[j3 + 1];
			x3r = a[j1] - a[j3];
			x3i = a[j1 + 1] - a[j3 + 1];
			y2r = a[j1 + 2] + a[j3 + 2];
			y2i = a[j1 + 3] + a[j3 + 3];
			y3r = a[j1 + 2] - a[j3 + 2];
			y3i = a[j1 + 3] - a[j3 + 3];
			a[j] = x0r;
			a[j + 1] = x0i;
			a[j + 2] = y0r;
			a[j + 3] = y0i;
			a[j1] = x2r;
			a[j1 + 1] = x2i;
			a[j1 + 2] = y2r;
			a[j1 + 3] = y2i;
			// 差の組に回転因子を掛ける
			x0r = x1r + x3i;
			x0i = x1i - x3r;
			a[j2] = wk1r * x0r + wk1i * x0i;
			a[j2 + 1] = wk1r * x0i - wk1i * x0r;
			x0r = y1r + y3i;
			x0i = y1i - y3r;
			a[j2 + 2] = wd1r * x0r + wd1i * x0i;
			a[j2 + 3] = wd1r * x0i - wd1i * x0r;
			x0r = x1r - x3i;
			x0i = x1i + x3r;
			a[j3] = wk3r * x0r + wk3i * x0i;
			a[j3 + 1] = wk3r * x0i - wk3i * x0r;
			x0r = y1r - y3i;
			x0i = y1i + y3r;
			a[j3 + 2] = wd3r * x0r + wd3i * x0i;
			a[j3 + 3] = wd3r * x0i - wd3i * x0r;
			// 折り返した後ろ側のバタフライ---------------------------------------------------------
			j0 = m - j;
			j1 = j0 + m;
			j2 = j1 + m;
			j3 = j2 + m;
			x0r = a[j0] + a[j2];
			x0i = a[j0 + 1] + a[j2 + 1];
			x1r = a[j0] - a[j2];
			x1i = a[j0 + 1] - a[j2 + 1];
			y0r = a[j0 - 2] + a[j2 - 2];
			y0i = a[j0 - 1] + a[j2 - 1];
			y1r = a[j0 - 2] - a[j2 - 2];
			y1i = a[j0 - 1] - a[j2 - 1];
			x2r = a[j1] + a[j3];
			x2i = a[j1 + 1] + a[j3 + 1];
			x3r = a[j1] - a[j3];
			x3i = a[j1 + 1] - a[j3 + 1];
			y2r = a[j1 - 2] + a[j3 - 2];
			y2i = a[j1 - 1] + a[j3 - 1];
			y3r = a[j1 - 2] - a[j3 - 2];
			y3i = a[j1 - 1] - a[j3 - 1];
			a[j0] = x0r;
			a[j0 + 1] = x0i;
			a[j0 - 2] = y0r;
			a[j0 - 1] = y0i;
			a[j1] = x2r;
			a[j1 + 1] = x2i;
			a[j1 - 2] = y2r;
			a[j1 - 1] = y2i;
			x0r = x1r + x3i;
			x0i = x1i - x3r;
			a[j2] = wk1i * x0r + wk1r * x0i;
			a[j2 + 1] = wk1i * x0i - wk1r * x0r;
			x0r = y1r + y3i;
			x0i = y1i - y3r;
			a[j2 - 2] = wd1i * x0r + wd1r * x0i;
			a[j2 - 1] = wd1i * x0i - wd1r * x0r;
			x0r = x1r - x3i;
			x0i = x1i + x3r;
			a[j3] = -wk3i * x0r - wk3r * x0i;
			a[j3 + 1] = -wk3i * x0i + wk3r * x0r;
			x0r = y1r - y3i;
			x0i = y1i + y3r;
			a[j3 - 2] = -wd3i * x0r - wd3r * x0i;
			a[j3 - 1] = -wd3i * x0i + wd3r * x0r;
		}
		// 中央の手前の点---------------------------------------------------------------------------
		wk1r = csc1 * (wd1r + wn4r);
		wk1i = csc1 * (wd1i + wn4r);
		wk3r = csc3 * (wd3r - wn4r);
		wk3i = csc3 * (wd3i + wn4r);
		j0 = mh;
		j1 = j0 + m;
		j2 = j1 + m;
		j3 = j2 + m;
		x0r = a[j0 - 2] + a[j2 - 2];
		x0i = a[j0 - 1] + a[j2 - 1];
		x1r = a[j0 - 2] - a[j2 - 2];
		x1i = a[j0 - 1] - a[j2 - 1];
		x2r = a[j1 - 2] + a[j3 - 2];
		x2i = a[j1 - 1] + a[j3 - 1];
		x3r = a[j1 - 2] - a[j3 - 2];
		x3i = a[j1 - 1] - a[j3 - 1];
		a[j0 - 2] = x0r;
		a[j0 - 1] = x0i;
		a[j1 - 2] = x2r;
		a[j1 - 1] = x2i;
		// 差の組に回転因子を掛ける
		x0r = x1r + x3i;
		x0i = x1i - x3r;
		a[j2 - 2] = wk1r * x0r + wk1i * x0i;
		a[j2 - 1] = wk1r * x0i - wk1i * x0r;
		x0r = x1r - x3i;
		x0i = x1i + x3r;
		a[j3 - 2] = wk3r * x0r + wk3i * x0i;
		a[j3 - 1] = wk3r * x0i - wk3i * x0r;
		// 中央の点---------------------------------------------------------------------------------
		x0r = a[j0] + a[j2];
		x0i = a[j0 + 1] + a[j2 + 1];
		x1r = a[j0] - a[j2];
		x1i = a[j0 + 1] - a[j2 + 1];
		x2r = a[j1] + a[j3];
		x2i = a[j1 + 1] + a[j3 + 1];
		x3r = a[j1] - a[j3];
		x3i = a[j1 + 1] - a[j3 + 1];
		a[j0] = x0r;
		a[j0 + 1] = x0i;
		a[j1] = x2r;
		a[j1 + 1] = x2i;
		x0r = x1r + x3i;
		x0i = x1i - x3r;
		a[j2] = wn4r * (x0r + x0i);
		a[j2 + 1] = wn4r * (x0i - x0r);
		x0r = x1r - x3i;
		x0i = x1i + x3r;
		a[j3] = -wn4r * (x0r - x0i);
		a[j3 + 1] = -wn4r * (x0i + x0r);
		// 中央の次の点-----------------------------------------------------------------------------
		x0r = a[j0 + 2] + a[j2 + 2];
		x0i = a[j0 + 3] + a[j2 + 3];
		x1r = a[j0 + 2] - a[j2 + 2];
		x1i = a[j0 + 3] - a[j2 + 3];
		x2r = a[j1 + 2] + a[j3 + 2];
		x2i = a[j1 + 3] + a[j3 + 3];
		x3r = a[j1 + 2] - a[j3 + 2];
		x3i = a[j1 + 3] - a[j3 + 3];
		a[j0 + 2] = x0r;
		a[j0 + 3] = x0i;
		a[j1 + 2] = x2r;
		a[j1 + 3] = x2i;
		x0r = x1r + x3i;
		x0i = x1i - x3r;
		a[j2 + 2] = wk1i * x0r + wk1r * x0i;
		a[j2 + 3] = wk1i * x0i - wk1r * x0r;
		x0r = x1r - x3i;
		x0i = x1i + x3r;
		a[j3 + 2] = -wk3i * x0r - wk3r * x0i;
		a[j3 + 3] = -wk3i * x0i + wk3r * x0r;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FftCftfmdl
	// [機能]	順変換の中間の段のバタフライ
	// [引数]	n	: a の要素数(実部と虚部を合わせた数)
	//			a	: データ(実部と虚部の交互)。結果で上書きする
	//			w	: 回転因子の表の、この段で使う位置
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void FftCftfmdl(int n, float* a, float* w)
	{
		int j, j0, j1, j2, j3, k, m, mh;
		float wn4r, wk1r, wk1i, wk3r, wk3i;
		float x1r, x1i, x2r, x2i, x3r, x3i;
		Reg x0r, x0i;

		// 先頭の点のバタフライ=====================================================================
		mh = n >> 3;
		m = 2 * mh;
		j1 = m;
		j2 = j1 + m;
		j3 = j2 + m;
		x0r = a[0] + a[j2];
		x0i = a[1] + a[j2 + 1];
		x1r = a[0] - a[j2];
		x1i = a[1] - a[j2 + 1];
		x2r = a[j1] + a[j3];
		x2i = a[j1 + 1] + a[j3 + 1];
		x3r = a[j1] - a[j3];
		x3i = a[j1 + 1] - a[j3 + 1];
		a[0] = x0r;
		a[1] = x0i;
		a[j1] = x2r;
		a[j1 + 1] = x2i;
		a[j2] = x1r - x3i;
		a[j2 + 1] = x1i + x3r;
		a[j3] = x1r + x3i;
		a[j3 + 1] = x1i - x3r;
		wn4r = w[1];
		k = 0;
		// 2要素ずつ、前側のバタフライ==============================================================
		for (j = 2; j < mh; j += 2) {
			k += 4;
			wk1r = w[k];
			wk1i = w[k + 1];
			wk3r = w[k + 2];
			wk3i = w[k + 3];
			j1 = j + m;
			j2 = j1 + m;
			j3 = j2 + m;
			x0r = a[j] + a[j2];
			x0i = a[j + 1] + a[j2 + 1];
			x1r = a[j] - a[j2];
			x1i = a[j + 1] - a[j2 + 1];
			x2r = a[j1] + a[j3];
			x2i = a[j1 + 1] + a[j3 + 1];
			x3r = a[j1] - a[j3];
			x3i = a[j1 + 1] - a[j3 + 1];
			a[j] = x0r;
			a[j + 1] = x0i;
			a[j1] = x2r;
			a[j1 + 1] = x2i;
			x0r = x1r - x3i;
			x0i = x1i + x3r;
			a[j2] = wk1r * x0r - wk1i * x0i;
			a[j2 + 1] = wk1r * x0i + wk1i * x0r;
			// 差の組に回転因子を掛ける
			x0r = x1r + x3i;
			x0i = x1i - x3r;
			a[j3] = wk3r * x0r - wk3i * x0i;
			a[j3 + 1] = wk3r * x0i + wk3i * x0r;
			// 折り返した後ろ側のバタフライ=========================================================
			j0 = m - j;
			j1 = j0 + m;
			j2 = j1 + m;
			j3 = j2 + m;
			x0r = a[j0] + a[j2];
			x0i = a[j0 + 1] + a[j2 + 1];
			x1r = a[j0] - a[j2];
			x1i = a[j0 + 1] - a[j2 + 1];
			x2r = a[j1] + a[j3];
			x2i = a[j1 + 1] + a[j3 + 1];
			x3r = a[j1] - a[j3];
			x3i = a[j1 + 1] - a[j3 + 1];
			a[j0] = x0r;
			a[j0 + 1] = x0i;
			a[j1] = x2r;
			a[j1 + 1] = x2i;
			x0r = x1r - x3i;
			x0i = x1i + x3r;
			a[j2] = wk1i * x0r - wk1r * x0i;
			a[j2 + 1] = wk1i * x0i + wk1r * x0r;
			// 差の組に回転因子を掛ける
			x0r = x1r + x3i;
			x0i = x1i - x3r;
			a[j3] = -wk3i * x0r + wk3r * x0i;
			a[j3 + 1] = -wk3i * x0i - wk3r * x0r;
		}
		// 中央の点=================================================================================
		j0 = mh;
		j1 = j0 + m;
		j2 = j1 + m;
		j3 = j2 + m;
		x0r = a[j0] + a[j2];
		x0i = a[j0 + 1] + a[j2 + 1];
		x1r = a[j0] - a[j2];
		x1i = a[j0 + 1] - a[j2 + 1];
		x2r = a[j1] + a[j3];
		x2i = a[j1 + 1] + a[j3 + 1];
		x3r = a[j1] - a[j3];
		x3i = a[j1 + 1] - a[j3 + 1];
		a[j0] = x0r;
		a[j0 + 1] = x0i;
		a[j1] = x2r;
		a[j1 + 1] = x2i;
		x0r = x1r - x3i;
		x0i = x1i + x3r;
		a[j2] = wn4r * (x0r - x0i);
		a[j2 + 1] = wn4r * (x0i + x0r);
		x0r = x1r + x3i;
		x0i = x1i - x3r;
		a[j3] = -wn4r * (x0r + x0i);
		a[j3 + 1] = -wn4r * (x0i - x0r);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FftCftbmdl
	// [機能]	逆変換の中間の段のバタフライ
	// [引数]	n	: a の要素数(実部と虚部を合わせた数)
	//			a	: データ(実部と虚部の交互)。結果で上書きする
	//			w	: 回転因子の表の、この段で使う位置
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void FftCftbmdl(int n, float* a, float* w)
	{
		int j, j0, j1, j2, j3, k, m, mh;
		float wn4r, wk1r, wk1i, wk3r, wk3i;
		float x1r, x1i, x2r, x2i, x3r, x3i;
		Reg x0r, x0i;

		// 先頭の点のバタフライ=====================================================================
		mh = n >> 3;
		m = 2 * mh;
		j1 = m;
		j2 = j1 + m;
		j3 = j2 + m;
		x0r = a[0] + a[j2];
		x0i = a[1] + a[j2 + 1];
		x1r = a[0] - a[j2];
		x1i = a[1] - a[j2 + 1];
		x2r = a[j1] + a[j3];
		x2i = a[j1 + 1] + a[j3 + 1];
		x3r = a[j1] - a[j3];
		x3i = a[j1 + 1] - a[j3 + 1];
		a[0] = x0r;
		a[1] = x0i;
		a[j1] = x2r;
		a[j1 + 1] = x2i;
		a[j2] = x1r + x3i;
		a[j2 + 1] = x1i - x3r;
		a[j3] = x1r - x3i;
		a[j3 + 1] = x1i + x3r;
		wn4r = w[1];
		k = 0;
		// 2要素ずつ、前側のバタフライ==============================================================
		for (j = 2; j < mh; j += 2) {
			k += 4;
			wk1r = w[k];
			wk1i = w[k + 1];
			wk3r = w[k + 2];
			wk3i = w[k + 3];
			j1 = j + m;
			j2 = j1 + m;
			j3 = j2 + m;
			x0r = a[j] + a[j2];
			x0i = a[j + 1] + a[j2 + 1];
			x1r = a[j] - a[j2];
			x1i = a[j + 1] - a[j2 + 1];
			x2r = a[j1] + a[j3];
			x2i = a[j1 + 1] + a[j3 + 1];
			x3r = a[j1] - a[j3];
			x3i = a[j1 + 1] - a[j3 + 1];
			a[j] = x0r;
			a[j + 1] = x0i;
			a[j1] = x2r;
			a[j1 + 1] = x2i;
			x0r = x1r + x3i;
			x0i = x1i - x3r;
			a[j2] = wk1r * x0r + wk1i * x0i;
			a[j2 + 1] = wk1r * x0i - wk1i * x0r;
			// 差の組に回転因子を掛ける
			x0r = x1r - x3i;
			x0i = x1i + x3r;
			a[j3] = wk3r * x0r + wk3i * x0i;
			a[j3 + 1] = wk3r * x0i - wk3i * x0r;
			// 折り返した後ろ側のバタフライ=========================================================
			j0 = m - j;
			j1 = j0 + m;
			j2 = j1 + m;
			j3 = j2 + m;
			x0r = a[j0] + a[j2];
			x0i = a[j0 + 1] + a[j2 + 1];
			x1r = a[j0] - a[j2];
			x1i = a[j0 + 1] - a[j2 + 1];
			x2r = a[j1] + a[j3];
			x2i = a[j1 + 1] + a[j3 + 1];
			x3r = a[j1] - a[j3];
			x3i = a[j1 + 1] - a[j3 + 1];
			a[j0] = x0r;
			a[j0 + 1] = x0i;
			a[j1] = x2r;
			a[j1 + 1] = x2i;
			x0r = x1r + x3i;
			x0i = x1i - x3r;
			a[j2] = wk1i * x0r + wk1r * x0i;
			a[j2 + 1] = wk1i * x0i - wk1r * x0r;
			// 差の組に回転因子を掛ける
			x0r = x1r - x3i;
			x0i = x1i + x3r;
			a[j3] = -wk3i * x0r - wk3r * x0i;
			a[j3 + 1] = -wk3i * x0i + wk3r * x0r;
		}
		// 中央の点=================================================================================
		j0 = mh;
		j1 = j0 + m;
		j2 = j1 + m;
		j3 = j2 + m;
		x0r = a[j0] + a[j2];
		x0i = a[j0 + 1] + a[j2 + 1];
		x1r = a[j0] - a[j2];
		x1i = a[j0 + 1] - a[j2 + 1];
		x2r = a[j1] + a[j3];
		x2i = a[j1 + 1] + a[j3 + 1];
		x3r = a[j1] - a[j3];
		x3i = a[j1 + 1] - a[j3 + 1];
		a[j0] = x0r;
		a[j0 + 1] = x0i;
		a[j1] = x2r;
		a[j1 + 1] = x2i;
		x0r = x1r + x3i;
		x0i = x1i - x3r;
		a[j2] = wn4r * (x0r + x0i);
		a[j2 + 1] = wn4r * (x0i - x0r);
		x0r = x1r - x3i;
		x0i = x1i + x3r;
		a[j3] = -wn4r * (x0r - x0i);
		a[j3 + 1] = -wn4r * (x0i + x0r);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FftCftffix
	// [機能]	順変換の末端の段。固定の大きさの組ごとに処理する
	// [引数]	n	: a の要素数(実部と虚部を合わせた数)
	//			a	: データ(実部と虚部の交互)。結果で上書きする
	//			w	: 回転因子の表の、この段で使う位置
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void FftCftffix(int n, float* a, float* w)
	{
		int j, k;
		float wn4r, wk1r, wk1i, x1r, x1i, x2i, x3r, x3i, y0r, y0i, y1i, y2i,
			y3r, y3i, y4r, y4i, y5r, y5i, y6r, y6i, y7r, y7i;
		Reg x0r, x0i, x2r, y1r, y2r;

		wn4r = w[1];
		// 32要素以上の場合の、回転因子を掛ける段===================================================
		if (n >= 32) {
			const Reg half = static_cast<Reg>(wn4r) * w[2];
			wk1i = static_cast<float>(half);
			wk1r = static_cast<float>(half + w[2]);
			for (k = 32; k <= n; k <<= 2) {
				for (j = k - 32; j < n; j += 2 * k) {
					// 組の 1 番目のバタフライ------------------------------------------------------
					x0r = a[j] + a[j + 16];
					x0i = a[j + 1] + a[j + 17];
					x1r = a[j] - a[j + 16];
					x1i = a[j + 1] - a[j + 17];
					x2r = (float)(a[j + 8] + a[j + 24]);
					x2i = a[j + 9] + a[j + 25];
					x3r = a[j + 8] - a[j + 24];
					x3i = a[j + 9] - a[j + 25];
					a[j] = x0r;
					a[j + 1] = x0i;
					a[j + 8] = x2r;
					a[j + 9] = x2i;
					a[j + 16] = x1r;
					a[j + 17] = x1i;
					a[j + 24] = -x3i;
					a[j + 25] = x3r;
					// 組の 2 番目のバタフライ------------------------------------------------------
					x0r = a[j + 2] + a[j + 18];
					x0i = a[j + 3] + a[j + 19];
					x1r = a[j + 2] - a[j + 18];
					x1i = a[j + 3] - a[j + 19];
					x2r = (float)(a[j + 10] + a[j + 26]);
					x2i = a[j + 11] + a[j + 27];
					x3r = a[j + 10] - a[j + 26];
					x3i = a[j + 11] - a[j + 27];
					a[j + 2] = x0r;
					a[j + 3] = x0i;
					a[j + 10] = x2r;
					a[j + 11] = x2i;
					a[j + 18] = wk1r * x1r - wk1i * x1i;
					a[j + 19] = wk1r * x1i + wk1i * x1r;
					a[j + 26] = -wk1i * x3r - wk1r * x3i;
					a[j + 27] = -wk1i * x3i + wk1r * x3r;
					// 組の 3 番目のバタフライ------------------------------------------------------
					x0r = a[j + 4] + a[j + 20];
					x0i = a[j + 5] + a[j + 21];
					x1r = a[j + 4] - a[j + 20];
					x1i = a[j + 5] - a[j + 21];
					x2r = (float)(a[j + 12] + a[j + 28]);
					x2i = a[j + 13] + a[j + 29];
					x3r = a[j + 12] - a[j + 28];
					x3i = a[j + 13] - a[j + 29];
					a[j + 4] = x0r;
					a[j + 5] = x0i;
					a[j + 12] = x2r;
					a[j + 13] = x2i;
					a[j + 20] = wn4r * (x1r - x1i);
					a[j + 21] = wn4r * (x1i + x1r);
					a[j + 28] = -wn4r * (x3r + x3i);
					a[j + 29] = -wn4r * (x3i - x3r);
					// 組の 4 番目のバタフライ------------------------------------------------------
					x0r = a[j + 6] + a[j + 22];
					x0i = a[j + 7] + a[j + 23];
					x1r = a[j + 6] - a[j + 22];
					x1i = a[j + 7] - a[j + 23];
					x2r = (float)(a[j + 14] + a[j + 30]);
					x2i = a[j + 15] + a[j + 31];
					x3r = a[j + 14] - a[j + 30];
					x3i = a[j + 15] - a[j + 31];
					a[j + 6] = x0r;
					a[j + 7] = x0i;
					a[j + 14] = x2r;
					a[j + 15] = x2i;
					a[j + 22] = wk1i * x1r - wk1r * x1i;
					a[j + 23] = wk1i * x1i + wk1r * x1r;
					a[j + 30] = -wk1r * x3r - wk1i * x3i;
					a[j + 31] = -wk1r * x3i + wk1i * x3r;
				}
			}
		}
		// 16要素ごとの最後の段=====================================================================
		for (j = 0; j < n; j += 16) {
			// 前半の4点----------------------------------------------------------------------------
			x0r = a[j] + a[j + 8];
			x0i = (float)(a[j + 1] + a[j + 9]);
			x1r = a[j] - a[j + 8];
			x1i = a[j + 1] - a[j + 9];
			x2r = a[j + 4] + a[j + 12];
			x2i = a[j + 5] + a[j + 13];
			x3r = a[j + 4] - a[j + 12];
			x3i = a[j + 5] - a[j + 13];
			y0r = x0r + x2r;
			y0i = x0i + x2i;
			y2r = x0r - x2r;
			y2i = x0i - x2i;
			y1r = x1r - x3i;
			y1i = x1i + x3r;
			y3r = x1r + x3i;
			y3i = x1i - x3r;
			// 後半の4点----------------------------------------------------------------------------
			x0r = a[j + 2] + a[j + 10];
			x0i = (float)(a[j + 3] + a[j + 11]);
			x1r = a[j + 2] - a[j + 10];
			x1i = a[j + 3] - a[j + 11];
			x2r = a[j + 6] + a[j + 14];
			x2i = a[j + 7] + a[j + 15];
			x3r = a[j + 6] - a[j + 14];
			x3i = a[j + 7] - a[j + 15];
			y4r = x0r + x2r;
			y4i = x0i + x2i;
			y6r = x0r - x2r;
			y6i = x0i - x2i;
			x0r = x1r - x3i;
			x0i = x1i + x3r;
			x2r = (float)(x1r + x3i);
			x2i = x1i - x3r;
			y5r = wn4r * (x0r - x0i);
			y5i = wn4r * (x0r + x0i);
			y7r = wn4r * (x2r - x2i);
			y7i = wn4r * (x2r + x2i);
			a[j + 8] = y1r + y5r;
			a[j + 9] = y1i + y5i;
			a[j + 10] = y1r - y5r;
			a[j + 11] = y1i - y5i;
			a[j + 12] = y3r - y7i;
			a[j + 13] = y3i + y7r;
			a[j + 14] = y3r + y7i;
			a[j + 15] = y3i - y7r;
			a[j] = y0r + y4r;
			a[j + 1] = y0i + y4i;
			a[j + 2] = y0r - y4r;
			a[j + 3] = y0i - y4i;
			a[j + 4] = y2r - y6i;
			a[j + 5] = y2i + y6r;
			a[j + 6] = y2r + y6i;
			a[j + 7] = y2i - y6r;
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FftCftbfix
	// [機能]	逆変換の末端の段。固定の大きさの組ごとに処理する
	// [引数]	n	: a の要素数(実部と虚部を合わせた数)
	//			a	: データ(実部と虚部の交互)。結果で上書きする
	//			w	: 回転因子の表の、この段で使う位置
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void FftCftbfix(int n, float* a, float* w)
	{
		int j, k;
		float wn4r, wk1r, wk1i, x1r, x1i, x2i, x3r, x3i, y0r, y0i, y1i, y2i,
			y3r, y3i, y4r, y4i, y5r, y5i, y6r, y6i, y7r, y7i;
		Reg x0r, x0i, x2r, y1r, y2r;

		wn4r = w[1];
		// 32要素以上の場合の、回転因子を掛ける段===================================================
		if (n >= 32) {
			const Reg half = static_cast<Reg>(wn4r) * w[2];
			wk1i = static_cast<float>(half);
			wk1r = static_cast<float>(half + w[2]);
			for (k = 32; k <= n; k <<= 2) {
				for (j = k - 32; j < n; j += 2 * k) {
					// 組の 1 番目のバタフライ------------------------------------------------------
					x0r = a[j] + a[j + 16];
					x0i = a[j + 1] + a[j + 17];
					x1r = a[j] - a[j + 16];
					x1i = a[j + 1] - a[j + 17];
					x2r = (float)(a[j + 8] + a[j + 24]);
					x2i = a[j + 9] + a[j + 25];
					x3r = a[j + 8] - a[j + 24];
					x3i = a[j + 9] - a[j + 25];
					a[j] = x0r;
					a[j + 1] = x0i;
					a[j + 8] = x2r;
					a[j + 9] = x2i;
					a[j + 16] = x1r;
					a[j + 17] = x1i;
					a[j + 24] = x3i;
					a[j + 25] = -x3r;
					// 組の 2 番目のバタフライ------------------------------------------------------
					x0r = a[j + 2] + a[j + 18];
					x0i = a[j + 3] + a[j + 19];
					x1r = a[j + 2] - a[j + 18];
					x1i = a[j + 3] - a[j + 19];
					x2r = (float)(a[j + 10] + a[j + 26]);
					x2i = a[j + 11] + a[j + 27];
					x3r = a[j + 10] - a[j + 26];
					x3i = a[j + 11] - a[j + 27];
					a[j + 2] = x0r;
					a[j + 3] = x0i;
					a[j + 10] = x2r;
					a[j + 11] = x2i;
					a[j + 18] = wk1r * x1r + wk1i * x1i;
					a[j + 19] = wk1r * x1i - wk1i * x1r;
					a[j + 26] = -wk1i * x3r + wk1r * x3i;
					a[j + 27] = -wk1i * x3i - wk1r * x3r;
					// 組の 3 番目のバタフライ------------------------------------------------------
					x0r = a[j + 4] + a[j + 20];
					x0i = a[j + 5] + a[j + 21];
					x1r = a[j + 4] - a[j + 20];
					x1i = a[j + 5] - a[j + 21];
					x2r = (float)(a[j + 12] + a[j + 28]);
					x2i = a[j + 13] + a[j + 29];
					x3r = a[j + 12] - a[j + 28];
					x3i = a[j + 13] - a[j + 29];
					a[j + 4] = x0r;
					a[j + 5] = x0i;
					a[j + 12] = x2r;
					a[j + 13] = x2i;
					a[j + 20] = wn4r * (x1r + x1i);
					a[j + 21] = wn4r * (x1i - x1r);
					a[j + 28] = -wn4r * (x3r - x3i);
					a[j + 29] = -wn4r * (x3i + x3r);
					// 組の 4 番目のバタフライ------------------------------------------------------
					x0r = a[j + 6] + a[j + 22];
					x0i = a[j + 7] + a[j + 23];
					x1r = a[j + 6] - a[j + 22];
					x1i = a[j + 7] - a[j + 23];
					x2r = (float)(a[j + 14] + a[j + 30]);
					x2i = a[j + 15] + a[j + 31];
					x3r = a[j + 14] - a[j + 30];
					x3i = a[j + 15] - a[j + 31];
					a[j + 6] = x0r;
					a[j + 7] = x0i;
					a[j + 14] = x2r;
					a[j + 15] = x2i;
					a[j + 22] = wk1i * x1r + wk1r * x1i;
					a[j + 23] = wk1i * x1i - wk1r * x1r;
					a[j + 30] = -wk1r * x3r + wk1i * x3i;
					a[j + 31] = -wk1r * x3i - wk1i * x3r;
				}
			}
		}
		// 16要素ごとの最後の段=====================================================================
		for (j = 0; j < n; j += 16) {
			// 前半の4点----------------------------------------------------------------------------
			x0r = a[j] + a[j + 8];
			x0i = (float)(a[j + 1] + a[j + 9]);
			x1r = a[j] - a[j + 8];
			x1i = a[j + 1] - a[j + 9];
			x2r = a[j + 4] + a[j + 12];
			x2i = a[j + 5] + a[j + 13];
			x3r = a[j + 4] - a[j + 12];
			x3i = a[j + 5] - a[j + 13];
			y0r = x0r + x2r;
			y0i = x0i + x2i;
			y2r = x0r - x2r;
			y2i = x0i - x2i;
			y1r = x1r + x3i;
			y1i = x1i - x3r;
			y3r = x1r - x3i;
			y3i = x1i + x3r;
			// 後半の4点----------------------------------------------------------------------------
			x0r = a[j + 2] + a[j + 10];
			x0i = (float)(a[j + 3] + a[j + 11]);
			x1r = a[j + 2] - a[j + 10];
			x1i = a[j + 3] - a[j + 11];
			x2r = a[j + 6] + a[j + 14];
			x2i = a[j + 7] + a[j + 15];
			x3r = a[j + 6] - a[j + 14];
			x3i = a[j + 7] - a[j + 15];
			y4r = x0r + x2r;
			y4i = x0i + x2i;
			y6r = x0r - x2r;
			y6i = x0i - x2i;
			x0r = x1r + x3i;
			x0i = x1i - x3r;
			x2r = (float)(x1r - x3i);
			x2i = x1i + x3r;
			y5r = wn4r * (x0r + x0i);
			y5i = wn4r * (x0i - x0r);
			y7r = wn4r * (x2r + x2i);
			y7i = wn4r * (x2i - x2r);
			a[j + 8] = y1r + y5r;
			a[j + 9] = y1i + y5i;
			a[j + 10] = y1r - y5r;
			a[j + 11] = y1i - y5i;
			a[j + 12] = y3r + y7i;
			a[j + 13] = y3i - y7r;
			a[j + 14] = y3r - y7i;
			a[j + 15] = y3i + y7r;
			a[j] = y0r + y4r;
			a[j + 1] = y0i + y4i;
			a[j + 2] = y0r - y4r;
			a[j + 3] = y0i - y4i;
			a[j + 4] = y2r + y6i;
			a[j + 5] = y2i - y6r;
			a[j + 6] = y2r - y6i;
			a[j + 7] = y2i + y6r;
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FftCftfsub
	// [機能]	順変換の複素FFTを、大きさに応じて分割して実行する
	// [引数]	n	: a の要素数(実部と虚部を合わせた数)
	//			a	: データ(実部と虚部の交互)。結果で上書きする
	//			nw	: 回転因子の表の大きさ
	//			w	: 回転因子の表
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void FftCftfsub(int n, float* a, int nw, float* w)
	{
		int j, k, l, m, m2;

		m = n >> 2;
		m2 = 2 * m;
		// 大きいときは、1段処理して再帰で分割する
		if (n > CDFT_RECURSIVE_N) {
			if (m2 > nw) {
				FftCftf1st(n, a, w);
			} else {
				FftCftfmdl(n, a, &w[nw - m2]);
			}
			FftCftfsub(m2, a, nw, w);
			FftCftfsub(m, &a[m2], nw, w);
			FftCftfsub(m, &a[m2 + m], nw, w);
		} else if (n > 32) {
			// 中くらいの大きさは、再帰せずに段を順に処理する
			if (m2 > nw) {
				FftCftf1st(n, a, w);
			} else {
				FftCftfmdl(n, a, &w[nw - m2]);
			}
			if (m2 > 32) {
				FftCftfmdl(m2, a, &w[nw - m]);
				for (l = m; l > 32; l >>= 1) {
					for (k = l; k <= n; k <<= 2) {
						for (j = k - l; j < n; j += 2 * k) {
							FftCftfmdl(l, &a[j], &w[nw - (l >> 1)]);
						}
					}
				}
			}
			FftCftffix(n, a, &w[nw - 8]);
		} else if (n > 8) {
			// 小さいときは、末端の段だけ
			FftCftffix(n, a, &w[nw - m]);
		} else {
			FftCftfle4(n, a);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FftCftbsub
	// [機能]	逆変換の複素FFTを、大きさに応じて分割して実行する
	// [引数]	n	: a の要素数(実部と虚部を合わせた数)
	//			a	: データ(実部と虚部の交互)。結果で上書きする
	//			nw	: 回転因子の表の大きさ
	//			w	: 回転因子の表
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void FftCftbsub(int n, float* a, int nw, float* w)
	{
		int j, k, l, m, m2;

		m = n >> 2;
		m2 = 2 * m;
		// 大きいときは、1段処理して再帰で分割する
		if (n > CDFT_RECURSIVE_N) {
			if (m2 > nw) {
				FftCftb1st(n, a, w);
			} else {
				FftCftbmdl(n, a, &w[nw - m2]);
			}
			FftCftbsub(m2, a, nw, w);
			FftCftbsub(m, &a[m2], nw, w);
			FftCftbsub(m, &a[m2 + m], nw, w);
		} else if (n > 32) {
			// 中くらいの大きさは、再帰せずに段を順に処理する
			if (m2 > nw) {
				FftCftb1st(n, a, w);
			} else {
				FftCftbmdl(n, a, &w[nw - m2]);
			}
			if (m2 > 32) {
				FftCftbmdl(m2, a, &w[nw - m]);
				for (l = m; l > 32; l >>= 1) {
					for (k = l; k <= n; k <<= 2) {
						for (j = k - l; j < n; j += 2 * k) {
							FftCftbmdl(l, &a[j], &w[nw - (l >> 1)]);
						}
					}
				}
			}
			FftCftbfix(n, a, &w[nw - 8]);
		} else if (n > 8) {
			// 小さいときは、末端の段だけ
			FftCftbfix(n, a, &w[nw - m]);
		} else {
			FftCftble4(n, a);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FftRftfsub
	// [機能]	順変換の後処理。複素FFTの結果を実数列の結果にする
	// [引数]	n	: a の要素数(実部と虚部を合わせた数)
	//			a	: データ(実部と虚部の交互)。結果で上書きする
	//			nc	: 表 c の大きさ
	//			c	: FftMakect の表
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void FftRftfsub(int n, float* a, int nc, float* c)
	{
		int j, k, kk, ks, m;
		float wki, yr;
		Reg wkr, xr, xi, yi;

		m = n >> 1;
		ks = 2 * nc / m;
		kk = 0;
		for (j = 2; j < m; j += 2) {
			k = n - j;
			kk += ks;
			wkr = (float)0.5 - c[nc - kk];
			wki = c[kk];
			xr = a[j] - a[k];
			xi = a[j + 1] + a[k + 1];
			yr = wkr * xr - wki * xi;
			yi = wkr * xi + wki * xr;
			a[j] -= yr;
			a[j + 1] -= yi;
			a[k] += yr;
			a[k + 1] -= yi;
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FftRftbsub
	// [機能]	逆変換の前処理。実数列の結果を複素FFTの入力にする
	// [引数]	n	: a の要素数(実部と虚部を合わせた数)
	//			a	: データ(実部と虚部の交互)。結果で上書きする
	//			nc	: 表 c の大きさ
	//			c	: FftMakect の表
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void FftRftbsub(int n, float* a, int nc, float* c)
	{
		int j, k, kk, ks, m;
		float wki, yr;
		Reg wkr, xr, xi, yi;

		m = n >> 1;
		ks = 2 * nc / m;
		kk = 0;
		for (j = 2; j < m; j += 2) {
			k = n - j;
			kk += ks;
			wkr = (float)0.5 - c[nc - kk];
			wki = c[kk];
			xr = a[j] - a[k];
			xi = a[j + 1] + a[k + 1];
			yr = wkr * xr + wki * xi;
			yi = wkr * xi - wki * xr;
			a[j] -= yr;
			a[j + 1] -= yi;
			a[k] += yr;
			a[k + 1] -= yi;
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FftRdft
	// [機能]	実数FFTの順変換と逆変換
	// [引数]	n		: a の要素数(実部と虚部を合わせた数)
	//			isgn	: 0 以上は順変換、負は逆変換
	//			a		: データ(実部と虚部の交互)。結果で上書きする
	//			ip		: 作業域。先頭の2つは表の大きさ、以降はビット反転の添字
	//			w		: 三角関数の表の作業域
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void FftRdft(int n, int isgn, float* a, int* ip, float* w)
	{
		int nw, nc;
		float xi;

		// 表がないか小さければ作る=================================================================
		nw = ip[0];
		if (n > (nw << 2)) {
			nw = n >> 2;
			FftMakewt(nw, ip, w);
		}
		nc = ip[1];
		if (n > (nc << 2)) {
			nc = n >> 2;
			FftMakect(nc, ip, w + nw);
		}
		// 順変換===================================================================================
		if (isgn >= 0) {
			if (n > 4) {
				FftCftfsub(n, a, nw, w);
				FftBitrv2(n, ip + 2, a);
				FftRftfsub(n, a, nc, w + nw);
			} else if (n == 4) {
				FftCftfsub(n, a, nw, w);
			}
			xi = a[0] - a[1];
			a[0] += a[1];
			a[1] = xi;
		} else {
			// 逆変換===============================================================================
			const Reg half = 0.5 * (static_cast<Reg>(a[0]) - a[1]);
			a[1] = static_cast<float>(half);
			a[0] = static_cast<float>(a[0] - half);
			if (n > 4) {
				FftRftbsub(n, a, nc, w + nw);
				FftCftbsub(n, a, nw, w);
				FftBitrv2(n, ip + 2, a);
			} else if (n == 4) {
				FftCftbsub(n, a, nw, w);
			}
		}
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsRealFFT
// [機能]	単精度の実数FFTを行う
// [引数]	pData		: データ。結果で上書きする
//			nSize		: 点数。2 の累乗(2以上)
//			bInverse	: true:逆変換
//			work		: 作業域
// [戻値]	false:引数が不正、または作業域の確保に失敗
// [備考]	変換後の並びは pData[2k]=実部、pData[2k+1]=虚部。pData[1] には最高周波数の実部が入る
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsRealFFT(float* pData, int nSize, bool bInverse, CHsFftWork& work)
{
	// 引数の確認===================================================================================
	if (!pData || nSize < 2 || (nSize & (nSize - 1)) != 0)
	{
		return false;
	}
	// 点数が変わったら、作業域を作り直す===========================================================
	if (work.m_nSize != nSize)
	{
		// ip の先頭が 0 なら、最初の呼出しで表を作る
		if (!work.m_anIp.SetSize(0) || !work.m_anIp.SetSize(2 + (1 << (static_cast<int>(std::log(nSize / 2 + 0.5) / std::log(2.0)) / 2)) + 2)
			|| !work.m_afWork.SetSize(0) || !work.m_afWork.SetSize(nSize * 5 / 4 + 1))
		{
			work.m_nSize = 0;
			return false;
		}
		work.m_nSize = nSize;
	}
	// 変換=========================================================================================
	FftRdft(nSize, bInverse ? -1 : 1, pData, work.m_anIp.GetData(), work.m_afWork.GetData());
	if (bInverse)
	{
		// 旧版の RealFFT と同じく、点数の半分で割る
		const float	fHalf	= static_cast<float>(nSize / 2);
		for (int i = 0; i < nSize; ++i)
		{
			pData[i] = pData[i] / fHalf;
		}
	}
	return true;
}
