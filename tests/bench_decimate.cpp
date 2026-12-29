//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	bench_decimate.cpp
//	目的		:	HsDecimate の計測。引数のTMDごとに、全チャンネル・全範囲を幅1920列で間引く時間を表示する
//	作成		:	2026/12/22	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <algorithm>
#include <chrono>
#include <cstdio>

#include "core/HsDecimate.h"

namespace
{
	constexpr int	COLUMNS	= 1920;	// 間引く列の数(画面の幅を想定)
	constexpr int	REPEAT	= 5;	// 計測の繰り返し回数

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Bench
	// [機能]	1つのTMDの全チャンネル・全範囲を間引く時間を計測して表示する
	// [引数]	pszPath	: TMDファイル(UTF-8)
	// [戻値]	true:成功、false:読み込みか間引きの失敗
	// [備考]	繰り返した時間の中央値を使う
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool Bench(const char* pszPath)
	{
		// 読み込み---------------------------------------------------------------------------------
		CHsDataMF	data;
		if (data.Load(pszPath) != EHsLoadResult::Ok)
		{
			std::printf("読込みに失敗: %s\n", pszPath);
			return false;
		}
		const int		nChannels	= data.GetChannels();
		const int64_t	nSteps		= data.GetSteps();

		// 全チャンネルの間引きを繰り返して計測する-------------------------------------------------
		static HsPlotColumn	aOut[COLUMNS];
		double				adSec[REPEAT]	= {};
		double				dCheck			= 0.0;		// 結果を使い、計算が省かれないようにする
		for (int r = 0; r < REPEAT; ++r)
		{
			const auto	start	= std::chrono::steady_clock::now();
			for (int nCh = 0; nCh < nChannels; ++nCh)
			{
				if (!HsDecimate(data, nCh, 0, nSteps, COLUMNS, aOut))
				{
					std::printf("間引きに失敗: ch %d\n", nCh);
					return false;
				}
				dCheck += aOut[COLUMNS - 1].dMax;
			}
			adSec[r] = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
		}
		// 中央値と処理速度の表示-------------------------------------------------------------------
		std::sort(adSec, adSec + REPEAT);
		const double	dSec		= adSec[REPEAT / 2];
		const double	dSamples	= static_cast<double>(nSteps) * nChannels;
		std::printf("%s\n", pszPath);
		std::printf("  %d ch, %lld steps, step %u byte\n", nChannels, static_cast<long long>(nSteps), data.GetStepSize());
		std::printf("  合計 %.3f ms (%d回の中央値), 1ch当たり %.4f ms, %.1f Msample/s (check %g)\n",
			dSec * 1000.0, REPEAT, dSec * 1000.0 / nChannels, dSamples / dSec / 1000000.0, dCheck);
		return true;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	main
// [機能]	引数の各TMDを計測する
// [引数]	argc	: 引数の数
//			argv	: 引数。2番目以降がTMDファイル
// [戻値]	0:すべて成功、1:引数がないか、失敗があった
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int main(int argc, char* argv[])
{
	if (argc < 2)
	{
		std::printf("usage: hs_bench file.tmd ...\n");
		return 1;
	}
	bool	bOk	= true;
	for (int i = 1; i < argc; ++i)
	{
		bOk = Bench(argv[i]) && bOk;
	}
	return bOk ? 0 : 1;
}
