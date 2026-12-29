//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	test_decimate.cpp
//	目的		:	HsDecimate の試験。GetData を1点ずつ呼ぶ素朴な計算と比べる
//	作成		:	2026/12/22	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <limits>
#include <random>
#include <string>
#include <vector>

#include "core/HsDecimateMulti.h"
#include "HsTestDecimate.h"
#include "lib/base/HsFile.h"
#include "HsTest.h"

namespace
{
	namespace fs = std::filesystem;
	using Bytes = std::vector<uint8_t>;

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestDir
	// [機能]	試験の一時フォルダーのパスを返す
	// [引数]	なし
	// [戻値]	パス
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	fs::path TestDir()
	{
		return fs::temp_directory_path() / HsTestTempName(u8"HS試験_decimate_");
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Info
	// [機能]	試験用のチャンネル情報を作る
	// [引数]	nType	: データ型(HS_TMD_TYPE_～)
	//			fSlope	: 傾き
	//			fDelay	: 遅れ [秒]
	// [戻値]	チャンネル情報
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	HSS_TMD_DATAINFO Info(int nType, float fSlope = 1.0f, float fDelay = 0.0f)
	{
		HSS_TMD_DATAINFO	info	= {};
		info.cDataType	= static_cast<int8_t>(nType);
		info.fSlope		= fSlope;
		info.fMax		= 1.0f;
		info.fFull		= 1.0f;
		info.cDigit		= -1;
		info.fDelay		= fDelay;		// サンプリングは 10Hz なので、0.1 秒が1ステップ
		return info;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	LoadTmd
	// [機能]	TMDを組み立てて一時ファイルに書き、読み込む。サンプリングは10Hz
	// [引数]	mf			: 読み込み先
	//			info		: チャンネル情報
	//			dwStepSize	: 1ステップの大きさ [byte]
	//			data		: 全ステップの記録値
	// [戻値]	true:成功、false:書き出しか読み込みの失敗
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool LoadTmd(CHsDataMF& mf, const std::vector<HSS_TMD_DATAINFO>& info, uint32_t dwStepSize, const Bytes& data)
	{
		// ヘッダーを組み立てる---------------------------------------------------------------------
		HSS_TMD_HEADER	header	= {};
		std::memcpy(header.szMagic, HS_TMD_MAGIC_MK1, HS_TMD_MAGIC_LEN);
		header.fSmpRate		= 10.0f;
		header.cSmpRateType	= HS_TMD_TIME_SEC;
		header.dwStepSize	= dwStepSize;
		header.dwStepNum	= static_cast<uint32_t>(data.size() / dwStepSize);
		header.dwChNum		= static_cast<uint32_t>(info.size());

		// 書き出して読み込む-----------------------------------------------------------------------
		const std::u8string	str		= (TestDir() / "d.tmd").u8string();
		const std::string	strPath(str.begin(), str.end());
		CHsFile				file;
		if (!file.OpenWrite(strPath.c_str()))
		{
			return false;
		}
		file.Write(&header, sizeof(header));
		file.Write(info.data(), static_cast<int64_t>(info.size() * sizeof(HSS_TMD_DATAINFO)));
		file.Write(data.data(), static_cast<int64_t>(data.size()));
		return file.Close() && mf.Load(strPath.c_str()) == EHsLoadResult::Ok;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Matches
	// [機能]	HsDecimate の結果が、GetData を1点ずつ呼んだ計算と一致するかを調べる
	// [引数]	mf			: 対象のデータ
	//			nCh			: チャンネル番号
	//			nStart		: 範囲の最初の位置
	//			nEnd		: 範囲の終わりの位置(含まない)
	//			nColumns	: 列の数
	// [戻値]	true:全列が一致、false:失敗か不一致(不一致の位置を表示する)
	// [備考]	平均は、大きい方の絶対値に対する相対誤差 1e-12 まで許す
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool Matches(const CHsDataMF& mf, int nCh, int64_t nStart, int64_t nEnd, int nColumns)
	{
		// 間引きの実行-----------------------------------------------------------------------------
		std::vector<HsPlotColumn>	aOut(static_cast<size_t>(nColumns), { 1.0, 2.0, 3.0, -1 });
		if (!HsDecimate(mf, nCh, nStart, nEnd, nColumns, aOut.data()))
		{
			return false;
		}
		// 列ごとに1点ずつ集計する------------------------------------------------------------------
		const int64_t	nCount	= nEnd - nStart;
		for (int i = 0; i < nColumns; ++i)
		{
			const int64_t	nFirst	= nStart + i * nCount / nColumns;
			const int64_t	nLast	= nStart + (i + 1) * nCount / nColumns;
			double			dMin	= 0.0;
			double			dMax	= 0.0;
			double			dSum	= 0.0;
			int64_t			nValid	= 0;
			for (int64_t nPos = nFirst; nPos < nLast; ++nPos)
			{
				double	dVal	= 0.0;
				if (mf.GetData(nCh, nPos, dVal, true))
				{
					dMin	= (nValid == 0 || dVal < dMin) ? dVal : dMin;
					dMax	= (nValid == 0 || dVal > dMax) ? dVal : dMax;
					dSum	+= dVal;
					++nValid;
				}
			}
			// 比較---------------------------------------------------------------------------------
			const double			dAvg	= nValid > 0 ? dSum / static_cast<double>(nValid) : 0.0;
			const double			dTol	= 1e-12 * std::max(std::fabs(dMin), std::fabs(dMax));
			const HsPlotColumn&		out		= aOut[static_cast<size_t>(i)];
			if (out.nValid != nValid || out.dMin != dMin || out.dMax != dMax || !(std::fabs(out.dAvg - dAvg) <= dTol))
			{
				std::printf("不一致 ch %d [%lld,%lld) 列 %d/%d\n", nCh,
					static_cast<long long>(nStart), static_cast<long long>(nEnd), i, nColumns);
				return false;
			}
		}
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MatchesAll
	// [機能]	全チャンネルについて、列の数と範囲を変えて一致を調べる
	// [引数]	mf	: 対象のデータ
	// [戻値]	true:すべて一致、false:不一致があるか、データがない
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool MatchesAll(const CHsDataMF& mf)
	{
		const int64_t	nSteps	= mf.GetSteps();
		if (nSteps <= 0)
		{
			return false;
		}
		const int	n	= static_cast<int>(nSteps);
		for (int nCh = 0; nCh < mf.GetChannels(); ++nCh)
		{
			// 列の数を変えて全範囲
			for (int nColumns : { 1, 2, 3, 7, 64, n - 1, n, n + 1, 2 * n + 3 })
			{
				if (nColumns > 0 && !Matches(mf, nCh, 0, nSteps, nColumns))
				{
					return false;
				}
			}
			// 範囲の一部、端、1サンプル------------------------------------------------------------
			const int64_t	aRange[][2]	= { { 1, nSteps - 1 }, { nSteps / 3, nSteps / 2 }, { 0, 1 },
											{ nSteps - 1, nSteps }, { nSteps / 2, nSteps / 2 + 1 } };
			for (const auto& range : aRange)
			{
				if (range[0] >= 0 && range[0] < range[1] && range[1] <= nSteps
					&& (!Matches(mf, nCh, range[0], range[1], 1) || !Matches(mf, nCh, range[0], range[1], 5)))
				{
					return false;
				}
			}
		}
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestAllTypes
	// [機能]	全データ型を持つ乱数のデータで、間引きの結果を確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestAllTypes()
	{
		// データ型と大きさ
		struct Type
		{
			int	nType;
			int	nSize;
			int	nCount;		// 語を共有するチャンネル数
		};
		static constexpr Type	TYPES[]	=
		{
			{ HS_TMD_TYPE_U8, 1, 1 },		{ HS_TMD_TYPE_S8, 1, 1 },		{ HS_TMD_TYPE_U16, 2, 1 },
			{ HS_TMD_TYPE_S16, 2, 1 },		{ HS_TMD_TYPE_U32, 4, 1 },		{ HS_TMD_TYPE_S32, 4, 1 },
			{ HS_TMD_TYPE_R32, 4, 1 },		{ HS_TMD_TYPE_R64, 8, 1 },		{ HS_TMD_TYPE_TIME, 4, 1 },
			{ HS_TMD_TYPE_TIME2, 8, 1 },	{ HS_TMD_TYPE_B8, 1, 8 },		{ HS_TMD_TYPE_B16, 2, 16 },
			{ HS_TMD_TYPE_B32, 4, 32 },
		};
		constexpr int	STEPS	= 257;

		// 遅れ(秒)は、なし、正、負、混在、範囲の大半を超える大きさ
		static constexpr float	DELAYS[][3]	=
		{
			{ 0.0f, 0.0f, 0.0f },	{ 0.0f, 0.3f, 1.7f },	{ 0.0f, -0.3f, -1.7f },
			{ 2.0f, -3.0f, 0.1f },	{ 12.0f, -12.0f, 0.0f },
		};
		static constexpr float	SLOPES[]	= { 1.0f, -0.37f, 0.001f };

		std::mt19937							rand(12345);
		std::uniform_real_distribution<float>	real(-100.0f, 100.0f);
		// 遅れと有効範囲の有無の組合せごと---------------------------------------------------------
		for (const auto& delay : DELAYS)
		{
			for (bool bLimit : { false, true })
			{
				// 全型のチャンネルを並べる
				std::vector<HSS_TMD_DATAINFO>	info;
				uint32_t						dwStepSize	= 0;
				for (const Type& type : TYPES)
				{
					for (int j = 0; j < type.nCount; ++j)
					{
						const size_t		n	= info.size();
						HSS_TMD_DATAINFO	i	= Info(type.nType, SLOPES[n % 3], delay[n % 3]);
						i.fOffset	= 0.25f;
						std::snprintf(i.szTagName, sizeof(i.szTagName), "CH%d", static_cast<int>(n));		// 表示制限で使う
						if (bLimit)
						{
							i.fMinLimit	= -20.0f;
							i.fMaxLimit	= 40.0f;
						}
						info.push_back(i);
					}
					dwStepSize += type.nSize;
				}

				// 乱数の記録値
				Bytes	data(static_cast<size_t>(dwStepSize) * STEPS);
				for (uint8_t& b : data)
				{
					b = static_cast<uint8_t>(rand());
				}
				// 実数型は、普通の大きさの値と非数、無限大にする。14byte目から R32、18byte目から R64
				for (int s = 0; s < STEPS; ++s)
				{
					uint8_t*	p	= data.data() + static_cast<size_t>(dwStepSize) * s;
					float		f	= real(rand);
					double		d	= real(rand);
					if (s % 11 == 0)	{ f = std::numeric_limits<float>::quiet_NaN();	d = std::numeric_limits<double>::infinity();	}
					if (s % 13 == 0)	{ f = -std::numeric_limits<float>::infinity();	d = std::numeric_limits<double>::quiet_NaN();	}
					std::memcpy(p + 14, &f, sizeof(f));
					std::memcpy(p + 18, &d, sizeof(d));
				}

				CHsDataMF	mf;
				HS_CHECK(LoadTmd(mf, info, dwStepSize, data));
				HS_CHECK(MatchesAll(mf));
				HS_CHECK(HsTestDecimateChannels(mf));
			}
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestSpecial
	// [機能]	有効な点が1つだけ、傾きが非数、不正な引数、長い遅れの場合を確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestSpecial()
	{
		// 値が1点だけのデータ----------------------------------------------------------------------
		constexpr int	STEPS	= 100;
		Bytes			data(STEPS * 4);
		for (int s = 0; s < STEPS; ++s)
		{
			const float	f	= s == 42 ? 5.0f : std::numeric_limits<float>::quiet_NaN();
			std::memcpy(data.data() + s * 4, &f, sizeof(f));
		}

		// 有効1点だけ------------------------------------------------------------------------------
		CHsDataMF	mf;
		HS_CHECK(LoadTmd(mf, { Info(HS_TMD_TYPE_R32, -2.0f) }, 4, data));
		HS_CHECK(MatchesAll(mf));
		HsPlotColumn	aOut[10]	= {};
		HS_CHECK(HsDecimate(mf, 0, 0, STEPS, 10, aOut));
		HS_CHECK(aOut[4].nValid == 1 && aOut[4].dMin == -10.0 && aOut[4].dMax == -10.0 && aOut[4].dAvg == -10.0);
		HS_CHECK(aOut[3].nValid == 0 && aOut[3].dMin == 0.0 && aOut[3].dMax == 0.0 && aOut[3].dAvg == 0.0);

		// 傾きが非数なら全部無効-------------------------------------------------------------------
		HS_CHECK(LoadTmd(mf, { Info(HS_TMD_TYPE_R32, std::numeric_limits<float>::quiet_NaN()) }, 4, data));
		HS_CHECK(MatchesAll(mf));
		HS_CHECK(HsDecimate(mf, 0, 0, STEPS, 1, aOut) && aOut[0].nValid == 0);

		// 不正な引数は false で、出力を変えない----------------------------------------------------
		HsPlotColumn	out	= { 1.0, 2.0, 3.0, 4 };
		HS_CHECK(!HsDecimate(mf, -1, 0, STEPS, 1, &out));
		HS_CHECK(!HsDecimate(mf, 1, 0, STEPS, 1, &out));
		HS_CHECK(!HsDecimate(mf, 0, -1, STEPS, 1, &out));
		HS_CHECK(!HsDecimate(mf, 0, 0, STEPS + 1, 1, &out));
		HS_CHECK(!HsDecimate(mf, 0, 5, 5, 1, &out));
		HS_CHECK(!HsDecimate(mf, 0, 6, 5, 1, &out));
		HS_CHECK(!HsDecimate(mf, 0, 0, STEPS, 0, &out));
		HS_CHECK(!HsDecimate(mf, 0, 0, STEPS, -1, &out));
		HS_CHECK(!HsDecimate(mf, 0, 0, STEPS, 1, nullptr));
		HS_CHECK(out.dMin == 1.0 && out.dMax == 2.0 && out.dAvg == 3.0 && out.nValid == 4);
		HS_CHECK(!HsDecimate(CHsDataMF(), 0, 0, 1, 1, &out));

		// 遅れがデータより長いと、使える範囲がない-------------------------------------------------
		HS_CHECK(LoadTmd(mf, { Info(HS_TMD_TYPE_R32, 1.0f, 20.0f) }, 4, data));
		HS_CHECK(!HsDecimate(mf, 0, 0, 1, 1, &out));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestSpike
	// [機能]	平坦なデータの1点だけのスパイクが、必ずどれか1列に現れることを確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestSpike()
	{
		// 試す列の数-------------------------------------------------------------------------------
		constexpr int		STEPS	= 5003;
		constexpr uint16_t	FLAT	= 1000;

		std::mt19937		rand(20261222);
		std::vector<int>	anColumns	= { 1, 2, 3, 7, 100, 640, 1919, 1920, 3999, 4000 };
		for (int i = 0; i < 6; ++i)
		{
			anColumns.push_back(1 + static_cast<int>(rand() % 4000));
		}
		// スパイクを置く位置。端、列の境目、乱数---------------------------------------------------
		std::vector<int>	anPos	= { 0, 1, STEPS - 2, STEPS - 1 };
		for (int nColumns : { 3, 7, 1920, 4000 })
		{
			for (int i : { 1, nColumns / 2, nColumns - 1 })
			{
				const int	nTop	= static_cast<int>(static_cast<int64_t>(i) * STEPS / nColumns);
				anPos.push_back(nTop - 1);
				anPos.push_back(nTop);
			}
		}
		for (int i = 0; i < 150; ++i)
		{
			anPos.push_back(static_cast<int>(rand() % STEPS));
		}

		// 平坦なデータ-----------------------------------------------------------------------------
		Bytes	data(STEPS * 2);
		for (int s = 0; s < STEPS; ++s)
		{
			std::memcpy(data.data() + s * 2, &FLAT, sizeof(FLAT));
		}
		std::vector<HsPlotColumn>	aOut(4000);
		// nColumns 列で集計し、スパイクが1列だけに現れ、有効数の合計が合うことを確かめる
		auto	check	= [&aOut](const CHsDataMF& mf, int nColumns, double dSpike)
		{
			if (!HsDecimate(mf, 0, 0, mf.GetSteps(), nColumns, aOut.data()))
			{
				return false;
			}
			int		nFound	= 0;
			int64_t	nValid	= 0;
			for (int i = 0; i < nColumns; ++i)
			{
				const HsPlotColumn&	out	= aOut[static_cast<size_t>(i)];
				nValid	+= out.nValid;
				if (out.nValid > 0 && (dSpike > FLAT ? out.dMax : out.dMin) == dSpike)
				{
					++nFound;
				}
			}
			return nFound == 1 && nValid == mf.GetSteps();
		};

		// 位置ごとに、上向きと下向きのスパイクを交互に置く-----------------------------------------
		bool	bOk	= true;
		for (size_t n = 0; n < anPos.size(); ++n)
		{
			const int		nPos	= anPos[n];
			const uint16_t	wSpike	= n % 2 == 0 ? 60000 : 1;
			std::memcpy(data.data() + nPos * 2, &wSpike, sizeof(wSpike));
			CHsDataMF	mf;
			bOk = bOk && LoadTmd(mf, { Info(HS_TMD_TYPE_U16) }, 2, data);
			for (int nColumns : anColumns)
			{
				bOk = bOk && check(mf, nColumns, wSpike);
			}
			// 一部の位置は、列数を全部試す
			if (n < 4)
			{
				for (int nColumns = 1; nColumns <= 4000; ++nColumns)
				{
					bOk = bOk && check(mf, nColumns, wSpike);
				}
			}
			std::memcpy(data.data() + nPos * 2, &FLAT, sizeof(FLAT));
		}
		HS_CHECK(bOk);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	TestDecimate
// [機能]	HsDecimate の試験をすべて実行する
// [引数]	なし
// [戻値]	なし
// [備考]	一時フォルダーを作り、終わったら消す
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void TestDecimate()
{
	std::error_code	ec;
	fs::create_directories(TestDir(), ec);
	TestAllTypes();
	TestSpecial();
	TestSpike();
	fs::remove_all(TestDir(), ec);
}
