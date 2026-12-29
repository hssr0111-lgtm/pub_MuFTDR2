//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	bench_calc.cpp
//	目的		:	演算の計測。引数のTMDごとに、各演算の時間と、結果全体の CRC-32 を表示する。
//					CRC は、変更の前後で結果が同じことを確かめるのに使う
//	作成		:	2026/12/28	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>

#include "core/HsHist2D.h"
#include "core/HsIntegAnal.h"
#include "core/HsStatAnal.h"
#include "lib/HsMeas/HsFilter.h"
#include "lib/HsMeas/HsFormulaAnal.h"
#include "lib/base/HsCrc32.h"

namespace
{
	constexpr int64_t	BIG_DATA	= 50 * 1000 * 1000;	// これを超える大きさのデータは1回だけ計る [byte]

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Run
	// [機能]	処理を繰り返して時間の中央値を求め、CRC と一緒に表示する
	// [引数]	pszName	: 演算の名前
	//			nRepeat	: 繰り返しの回数(1 か 3)
	//			func	: 処理。引数の秒に演算だけの時間を入れ、CRC を返す
	// [戻値]	なし
	// [備考]	繰り返しで CRC が変わったら、その旨を表示する
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	template <class FUNC>
	void Run(const char* pszName, int nRepeat, FUNC func)
	{
		double		adSec[3]	= {};
		uint32_t	dwCrc		= 0;
		bool		bSame		= true;
		for (int r = 0; r < nRepeat; ++r)
		{
			const uint32_t	dw	= func(adSec[r]);
			bSame	= bSame && (r == 0 || dw == dwCrc);
			dwCrc	= dw;
		}
		std::sort(adSec, adSec + nRepeat);
		std::printf("  %-14s %10.1f ms  crc %08x%s\n", pszName, adSec[nRepeat / 2] * 1000.0, dwCrc, bSame ? "" : "  (揺れあり)");
		std::fflush(stdout);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Time
	// [機能]	処理の時間を計る
	// [引数]	dSec	: 時間の格納先 [秒]
	//			func	: 処理
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	template <class FUNC>
	void Time(double& dSec, FUNC func)
	{
		const auto	start	= std::chrono::steady_clock::now();
		func();
		dSec = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
	}

	// 展開後のデータの CRC
	uint32_t DataCrc(const CHsDataMF& data, uint32_t dwCrc = 0)
	{
		return HsCrc32(data.GetRawData(), data.GetRawSize(), dwCrc);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	StatCrc
	// [機能]	統計の結果の全部の値と条件列の CRC を求める
	// [引数]	result	: 統計の結果
	//			dwCrc	: 続きの元の値
	// [戻値]	CRC
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	uint32_t StatCrc(const CHsStatResult& result, uint32_t dwCrc = 0)
	{
		for (int64_t i = 0; i < result.GetSegmentCount(); ++i)
		{
			for (int x = 0; x < result.GetChannelCount(); ++x)
			{
				for (int k = 0; k < HS_STAT_KINDS; ++k)
				{
					const double	d	= result.GetValue(k, i, x);
					dwCrc = HsCrc32(&d, sizeof(d), dwCrc);
				}
			}
			for (int k = 0; k < HS_STAT_CONDS; ++k)
			{
				const double	d	= result.GetCond(i, k);
				dwCrc = HsCrc32(&d, sizeof(d), dwCrc);
			}
		}
		return dwCrc;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FindChannel
	// [機能]	接点でなく、TAG を式の変数名に使えるチャンネルを探す
	// [引数]	data	: 対象のデータ
	//			nFrom	: 探し始める番号
	// [戻値]	チャンネル番号。なければ -1
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int FindChannel(const CHsDataMF& data, int nFrom)
	{
		for (int x = nFrom; x < data.GetChannels(); ++x)
		{
			const CHsString&	strTag	= data.GetChannel(x).GetTagName();
			CHsFuncParser		parser;
			double				d		= 0.0;
			if (!data.GetChannel(x).IsBitData() && !strTag.IsEmpty()
				&& parser.Calculate(strTag + "=1", &d) == CHsFuncParser::STATEMENT_OK && parser.GetSymbol(strTag))
			{
				return x;
			}
		}
		return -1;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	BenchStat
	// [機能]	全範囲の1区間と、24点の多数の区間の統計を計る
	// [引数]	data	: 対象のデータ
	//			nRepeat	: 繰り返しの回数
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void BenchStat(const CHsDataMF& data, int nRepeat)
	{
		const auto	Measure	= [&data, nRepeat](const char* pszName, const CHsStatSegmentArray& aSegment)
		{
			Run(pszName, nRepeat, [&](double& dSec)
			{
				CHsStatResult	result;
				Time(dSec, [&] { HsCalcStat(data, aSegment, true, result); });
				return StatCrc(result);
			});
		};
		CHsStatSegmentArray	aSegment;
		HsStatAddSegment(data, true, 0, data.GetSteps(), aSegment);
		Measure("stat", aSegment);

		aSegment.RemoveAll();
		const int64_t	nMax	= std::min<int64_t>(20000, 1000000 / std::max(1, data.GetChannels()));
		for (int64_t i = 0; i < nMax && (i + 1) * 24 <= data.GetSteps(); ++i)
		{
			HsStatAddSegment(data, true, i * 24, (i + 1) * 24, aSegment);
		}
		if (!aSegment.IsEmpty())
		{
			Measure("stat split", aSegment);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	BenchFilter
	// [機能]	各フィルターを1本のチャンネルにかける時間を計る
	// [引数]	data	: 対象のデータ
	//			nRepeat	: 繰り返しの回数
	// [戻値]	なし
	// [備考]	時間には、データの写し(AssignAppended)も含む
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void BenchFilter(const CHsDataMF& data, int nRepeat)
	{
		static const char* const	NAME[]	= { "moving avg", "median", "lowpass", "highpass", "bandpass", "differential", "integral" };
		const int	nCh	= FindChannel(data, 0);
		if (nCh < 0)
		{
			return;
		}
		for (const EHsFilterType eType : { EHsFilterType::MovingAvg, EHsFilterType::Median, EHsFilterType::LowPass,
			EHsFilterType::Differential, EHsFilterType::Integral })
		{
			HsFilterParam	param;
			param.eType		= eType;
			param.nChannel	= nCh;
			param.nAvgCount	= 21;
			param.dValue1	= eType == EHsFilterType::LowPass ? data.GetSmpRateHz() / 10.0 : 3.0;
			Run(NAME[static_cast<int>(eType)], nRepeat, [&](double& dSec)
			{
				CHsDataMF		work;
				CHsFloatArray	afValues;
				work.AssignAppended(data, CHsScaleDataArray());
				Time(dSec, [&] { HsApplyFilter(work, param, "BENCH_FLT", nullptr, &afValues); });
				return DataCrc(work, HsCrc32(afValues.GetData(), afValues.GetSize() * 4));
			});
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	RunFormula
	// [機能]	計算式を全範囲に適用する時間を計る
	// [引数]	pszName	: 演算の名前
	//			data	: 対象のデータ
	//			src		: 式の設定
	//			nRepeat	: 繰り返しの回数
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void RunFormula(const char* pszName, const CHsDataMF& data, const CHsFormulaAnal& src, int nRepeat)
	{
		Run(pszName, nRepeat, [&](double& dSec)
		{
			CHsFormulaAnal	formula;
			CHsDataMF		work;
			EHsCalcResult	eResult	= EHsCalcResult::Ok;
			formula.CopySettings(src);
			work.AssignAppended(data, CHsScaleDataArray());
			Time(dSec, [&] { eResult = formula.CalcSingleData(work, 0, work.GetSteps()); });
			if (eResult != EHsCalcResult::Ok)
			{
				std::printf("  %s: 失敗 %s\n", pszName, formula.GetErrorText().GetData());
			}
			return DataCrc(work);
		});
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	BenchFormula
	// [機能]	作った式と、指定の定義ファイルの式の時間を計る
	// [引数]	data	: 対象のデータ
	//			pszFcf	: 定義のファイル。nullptr ならなし
	//			nRepeat	: 繰り返しの回数
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void BenchFormula(const CHsDataMF& data, const char* pszFcf, int nRepeat)
	{
		const int	nA	= FindChannel(data, 0);
		const int	nB	= nA < 0 ? -1 : FindChannel(data, nA + 1);
		if (nB >= 0)
		{
			const CHsString		strA	= data.GetChannel(nA).GetTagName();
			const CHsString		strB	= data.GetChannel(nB).GetTagName();
			CHsFormulaAnal		formula;
			formula.AddOutput("BENCH_OUT", "bench", "", 0.0, 0.0, -1);
			formula.AddOutput("BENCH_OUT2", "bench2", "", 0.0, 0.0, -1);
			formula.SetFormaula("BENCH_OUT=" + strA + "*2+" + strB + "\nBENCH_OUT2=sqrt(abs(BENCH_OUT))+avg(sin("
				+ strA + "),exp(" + strB + "/1000),pow(abs(" + strA + "),0.3))");
			RunFormula("formula", data, formula, nRepeat);
			formula.SetStep(10);
			RunFormula("formula step10", data, formula, nRepeat);
		}
		if (pszFcf)
		{
			CHsFormulaAnal	formula;
			if (formula.Load(pszFcf))
			{
				RunFormula("formula fcf", data, formula, nRepeat);
			}
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	BenchOther
	// [機能]	チャンネルの追加、2次元頻度、積算の時間を計る
	// [引数]	data	: 対象のデータ
	//			nRepeat	: 繰り返しの回数
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void BenchOther(const CHsDataMF& data, int nRepeat)
	{
		const int	nA	= FindChannel(data, 0);
		const int	nB	= nA < 0 ? -1 : FindChannel(data, nA + 1);
		if (nB < 0)
		{
			return;
		}
		// チャンネルの追加-------------------------------------------------------------------------
		CHsScaleDataArray	aAdd;
		aAdd.Add(data.GetChannel(nA));
		Run("append", nRepeat, [&](double& dSec)
		{
			CHsDataMF	work;
			Time(dSec, [&] { work.AssignAppended(data, aAdd); });
			return DataCrc(work);
		});
		// 2次元頻度--------------------------------------------------------------------------------
		HsHist2DAxis	aAxis[2];
		for (int i = 0; i < 2; ++i)
		{
			const CHsScaleData&	channel	= data.GetChannel(i == 0 ? nA : nB);
			aAxis[i].nChannel	= i == 0 ? nA : nB;
			aAxis[i].dFrom		= channel.GetZero();
			aAxis[i].dTo		= channel.GetFull() > channel.GetZero() ? channel.GetFull() : channel.GetZero() + 100.0;
			aAxis[i].nBins		= 100;
			HsHist2DCalcTick(aAxis[i]);
		}
		Run("hist2d", nRepeat, [&](double& dSec)
		{
			CHsHist2DResult	result;
			Time(dSec, [&] { HsCalcHist2D(data, aAxis[0], aAxis[1], 0, data.GetAbsSteps(), result); });
			uint32_t	dwCrc	= 0;
			for (int y = 0; y < result.GetRows(); ++y)
			{
				for (int x = 0; x < result.GetColumns(); ++x)
				{
					const uint32_t	dw	= result.GetCount(y, x);
					dwCrc = HsCrc32(&dw, sizeof(dw), dwCrc);
				}
			}
			return dwCrc;
		});
		// 積算-------------------------------------------------------------------------------------
		CHsIntegralDataArray	idc;
		for (int x = 0; x < std::min(5, data.GetChannels()); ++x)
		{
			CHsIntegralData	item;
			item.m_strName	= data.GetChannel(x).GetTagName();
			item.m_strTag	= data.GetChannel(x).GetTagName();
			item.m_fMulVal	= 1.0f;
			idc.Add(item);
		}
		idc.m_rngInfo.m_daRange[0] = static_cast<double>(data.GetSteps() - 1);
		idc.m_straStep.Add("total");
		idc.m_straStep.Add("part");
		idc.m_daPos.Add(0.0);
		idc.m_naPos.Add(0);
		idc.m_naType.Add(0);
		CHsInt64Array	anPos;
		anPos.Add(0);
		Run("integrate", nRepeat, [&](double& dSec)
		{
			CHsIntegResult	result;
			Time(dSec, [&] { HsCalcIntegrate(data, idc, anPos, true, result); });
			uint32_t	dwCrc	= StatCrc(result.GetStat());
			for (int s = 0; s < result.GetStepCount(); ++s)
			{
				for (int i = 0; i < result.GetItemCount(); ++i)
				{
					const double	ad[2]	= { result.GetSum(0, s, i), result.GetValue(0, s, i) };
					dwCrc = HsCrc32(ad, sizeof(ad), dwCrc);
				}
			}
			return dwCrc;
		});
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	main
// [機能]	引数の各TMDを計測する
// [引数]	argc	: 引数の数
//			argv	: 引数。TMDファイル。-f 定義 は、次の TMD で使う計算式のファイル
// [戻値]	0:すべて成功、1:引数がないか、読込みの失敗があった
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int main(int argc, char* argv[])
{
	if (argc < 2)
	{
		std::printf("usage: hs_bench_calc [-f file.fcf] file.tmd ...\n");
		return 1;
	}
	bool		bOk		= true;
	const char*	pszFcf	= nullptr;
	for (int i = 1; i < argc; ++i)
	{
		if (std::strcmp(argv[i], "-f") == 0 && i + 1 < argc)
		{
			pszFcf = argv[++i];
			continue;
		}
		CHsDataMF	data;
		double		dLoad	= 0.0;
		EHsLoadResult	eLoad	= EHsLoadResult::Ok;
		Time(dLoad, [&] { eLoad = data.Load(argv[i]); });
		if (eLoad != EHsLoadResult::Ok)
		{
			std::printf("読込みに失敗: %s\n", argv[i]);
			bOk = false;
			continue;
		}
		const int	nRepeat	= data.GetRawSize() > BIG_DATA ? 1 : 3;
		std::printf("%s\n  %d ch, %lld steps, step %u byte, load %.0f ms\n", argv[i], data.GetChannels(),
			static_cast<long long>(data.GetSteps()), data.GetStepSize(), dLoad * 1000.0);
		BenchStat(data, nRepeat);
		BenchFilter(data, nRepeat);
		BenchFormula(data, pszFcf, nRepeat);
		BenchOther(data, nRepeat);
		pszFcf = nullptr;
	}
	return bOk ? 0 : 1;
}
