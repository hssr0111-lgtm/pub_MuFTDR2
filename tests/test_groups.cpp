//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	test_groups.cpp
//	目的		:	1つのファイルに複数の周波数を持つデータの試験。共通の時間軸に引き伸ばしたデータと同じ結果になること
//	作成		:	2026/12/29	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "core/HsBatch.h"
#include "core/HsAutoLine.h"
#include "core/HsDecimate.h"
#include "core/HsIntegAnal.h"
#include "core/HsStatAnal.h"
#include "core/HsTableText.h"
#include "lib/HsMeas/HsDataEdit.h"
#include "lib/HsMeas/HsFilter.h"
#include "lib/HsMeas/HsFormulaAnal.h"
#include "lib/HsMeas/HsSaveTmd.h"
#include "lib/base/HsCrc32.h"
#include "HsTest.h"
#include "HsTestDecimate.h"
#include "HsTestTmd.h"

namespace fs = std::filesystem;

namespace
{
	//---------------------------------------------------------------------------------------------------------------------
	//	目的:	試験のグループ1つの指定
	//---------------------------------------------------------------------------------------------------------------------
	struct Spec
	{
		double	dRate;			// サンプリングの値
		int		nType;			// 時間の単位
		int64_t	nOffset;		// ずれ [ns]
	};

	//---------------------------------------------------------------------------------------------------------------------
	//	目的:	試験の組
	//---------------------------------------------------------------------------------------------------------------------
	struct Case
	{
		std::vector<Spec>	aSpec;		// グループ
		int64_t				nSteps;		// 共通の時間軸のステップ数
		bool				bDelay;		// 遅れのあるチャンネルを混ぜる
	};

	//---------------------------------------------------------------------------------------------------------------------
	//	目的:	グループのデータと、定義の式で引き伸ばした参照
	//---------------------------------------------------------------------------------------------------------------------
	struct Sample
	{
		CHsDataMF	data;		// グループのまま
		CHsDataMF	ref;		// 参照
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Path
	// [機能]	UTF-8 のパスにする
	// [引数]	path	: パス
	// [戻値]	UTF-8 の文字列
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string Path(const fs::path& path)
	{
		const std::u8string	str	= path.u8string();
		return std::string(str.begin(), str.end());
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ReadAll
	// [機能]	ファイル全体を読む
	// [引数]	path	: ファイル名
	// [戻値]	内容。開けなければ空
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::vector<uint8_t> ReadAll(const fs::path& path)
	{
		std::ifstream	file(path, std::ios::binary);
		return std::vector<uint8_t>(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	WriteAll
	// [機能]	ファイル全体を書く
	// [引数]	path	: ファイル名
	//			p	: 内容
	//			n	: 大きさ [byte]
	// [戻値]	true:成功
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool WriteAll(const fs::path& path, const uint8_t* p, size_t n)
	{
		std::ofstream	file(path, std::ios::binary | std::ios::trunc);
		file.write(reinterpret_cast<const char*>(p), static_cast<std::streamsize>(n));
		return static_cast<bool>(file);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	NaiveStart
	// [機能]	定義の式のとおりに、行の始まる位置を求める
	// [引数]	spec	: グループ
	//			dTopHz	: 共通の時間軸の周波数
	//			nRow	: 行
	// [戻値]	位置
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int64_t NaiveStart(const Spec& spec, double dTopHz, int64_t nRow)
	{
		const double	dHz		= HsSampleRateToHz(spec.dRate, spec.nType);
		const double	dOffset	= static_cast<double>(spec.nOffset) * dTopHz / 1.0e9;
		const double	dRow	= static_cast<double>(nRow);
		return static_cast<int64_t>(std::floor(dOffset + (dHz == dTopHz ? dRow : dRow * dTopHz / dHz) + 0.5 + 1.0e-6));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TopSpec
	// [機能]	一番高い周波数のグループを探す
	// [引数]	aSpec	: グループ
	// [戻値]	番号
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	size_t TopSpec(const std::vector<Spec>& aSpec)
	{
		size_t	nTop	= 0;
		for (size_t i = 1; i < aSpec.size(); ++i)
		{
			if (HsSampleRateToHz(aSpec[i].dRate, aSpec[i].nType) > HsSampleRateToHz(aSpec[nTop].dRate, aSpec[nTop].nType))
			{
				nTop = i;
			}
		}
		return nTop;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MakeValue
	// [機能]	書く値を乱数から作る
	// [引数]	nType	: データの型
	//			r	: 乱数
	// [戻値]	値
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double MakeValue(int nType, uint32_t r)
	{
		if (nType == HS_TMD_TYPE_B8 || nType == HS_TMD_TYPE_B16 || nType == HS_TMD_TYPE_B32)
		{
			return r & 1;
		}
		if ((nType == HS_TMD_TYPE_R32 || nType == HS_TMD_TYPE_R64) && r % 13 == 0)
		{
			return std::numeric_limits<double>::quiet_NaN();
		}
		return static_cast<double>(r % 2000) - 1000.0 + static_cast<double>(r % 7) / 7.0;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Build
	// [機能]	グループのデータと、参照を作る
	// [引数]	sample	: 出力先
	//			dir		: 作業用のフォルダー
	//			c		: 指定
	//			anUnit	: 単位ごとのグループの番号を決めるときの、ずらし
	// [戻値]	true:成功
	// [備考]	チャンネルは HsTestMixed と同じ並び。単位(接点は組)ごとにグループを順に割り当てる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool Build(Sample& sample, const fs::path& dir, const Case& c, int nShift = 0)
	{
		CHsDataMF	mixed;
		if (!HsTestMixed(mixed, dir, 1, c.bDelay))
		{
			return false;
		}
		CHsScaleDataArray	aCh;
		CHsIntArray			anGroup;
		const int			nGroups	= static_cast<int>(c.aSpec.size());
		int					nUnit	= 0;
		for (int i = 0; i < mixed.GetChannels(); )
		{
			const int	nCount	= std::max(1, mixed.GetChannel(i).GetBitCount());
			for (int j = 0; j < nCount; ++j)
			{
				aCh.Add(mixed.GetChannel(i + j));
				anGroup.Add((nUnit + nShift) % nGroups);
			}
			i += nCount;
			++nUnit;
		}
		CHsDWordArray	adwStep;
		CHsScaleDataArray	aOffset	= aCh;
		if (!CHsDataMF::MakeGroupOffsets(aOffset, anGroup, nGroups, adwStep))
		{
			return false;
		}
		const size_t	nTop	= TopSpec(c.aSpec);
		const double	dTopHz	= HsSampleRateToHz(c.aSpec[nTop].dRate, c.aSpec[nTop].nType);

		// グループの表
		CHsArray<HsDataGroupInput>	aInput;
		aInput.SetSize(nGroups);
		uint32_t	dwSeed	= 99;
		for (int g = 0; g < nGroups; ++g)
		{
			const Spec&	spec	= c.aSpec[g];
			int64_t		nRows	= 1;
			while (NaiveStart(spec, dTopHz, nRows) < c.nSteps)
			{
				++nRows;
			}
			HsDataGroupInput&	input	= aInput[g];
			input.dSmpRate		= spec.dRate;
			input.nRateType		= spec.nType;
			input.nStartOffset	= spec.nOffset;
			input.nRows			= nRows;
			input.abData.SetSize(nRows * adwStep[g]);
			for (int64_t r = 0; r < nRows; ++r)
			{
				for (int i = 0; i < static_cast<int>(aOffset.GetSize()); ++i)
				{
					if (anGroup[i] == g)
					{
						dwSeed = dwSeed * 1664525u + 1013904223u;
						aOffset[i].SetValue(input.abData.GetData() + r * adwStep[g],
							MakeValue(aOffset[i].GetDataType(), dwSeed >> 8));
					}
				}
			}
		}

		// 参照
		CHsDataMF	base;
		if (!HsTestLoadU16(base, dir, { HsTestInfo("A") }, std::vector<uint16_t>(static_cast<size_t>(c.nSteps), 0))
			|| !base.ChangeSamplingRate(c.aSpec[nTop].nType, static_cast<float>(c.aSpec[nTop].dRate))
			|| sample.ref.AssignBlank(base, aCh) != EHsLoadResult::Ok)
		{
			return false;
		}
		for (int g = 0; g < nGroups; ++g)
		{
			int64_t	nRow	= 0;
			for (int64_t k = 0; k < c.nSteps; ++k)
			{
				while (nRow + 1 < aInput[g].nRows && NaiveStart(c.aSpec[g], dTopHz, nRow + 1) <= k)
				{
					++nRow;
				}
				const uint8_t*	pSrc	= aInput[g].abData.GetData() + nRow * adwStep[g];
				uint8_t*		pDst	= sample.ref.GetStepData(k);
				for (int i = 0; i < static_cast<int>(aOffset.GetSize()); i += std::max(1, aOffset[i].GetBitCount()))
				{
					if (anGroup[i] == g)
					{
						std::memcpy(pDst + sample.ref.GetChannel(i).GetOffsetInStep(), pSrc + aOffset[i].GetOffsetInStep(),
							static_cast<size_t>(aOffset[i].GetDataSize()));
					}
				}
			}
		}
		HSS_TMD_HEADER	header	= sample.ref.GetFileHeader();
		header.cSmpRateType		= static_cast<int8_t>(c.aSpec[nTop].nType);
		return sample.data.AssignGroups(header, aCh, anGroup, aInput, c.nSteps) == EHsLoadResult::Ok;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SameBits
	// [機能]	2つの値の bit が同じかを調べる
	// [引数]	a, b	: 値
	// [戻値]	true:同じ
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool SameBits(double a, double b)
	{
		return std::memcmp(&a, &b, sizeof(a)) == 0;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Same
	// [機能]	2つのデータの全チャンネル・全位置の値と有効判定が同じかを調べる
	// [引数]	a, b	: データ
	// [戻値]	true:同じ
	// [備考]	範囲の外の位置と、遅れ補正のあり、なしを含む
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool Same(const CHsDataMF& a, const CHsDataMF& b)
	{
		if (a.GetChannels() != b.GetChannels() || a.GetAbsSteps() != b.GetAbsSteps() || a.GetSteps() != b.GetSteps()
			|| a.GetRate() != b.GetRate() || a.GetRateType() != b.GetRateType())
		{
			return false;
		}
		const int64_t	n	= a.GetAbsSteps();
		for (int ch = 0; ch < a.GetChannels(); ++ch)
		{
			if (std::strcmp(a.GetChannel(ch).GetTagName().GetData(), b.GetChannel(ch).GetTagName().GetData()) != 0
				|| a.GetDelaySteps(ch) != b.GetDelaySteps(ch))
			{
				return false;
			}
			for (const bool bCorrect : { false, true })
			{
				for (int64_t p = -4; p < n + 4; ++p)
				{
					double		da	= 0.0;
					double		db	= 0.0;
					const bool	ba	= a.GetData(ch, p, da, bCorrect);
					const bool	bb	= b.GetData(ch, p, db, bCorrect);
					if (ba != bb || !SameBits(da, db) || !SameBits(a.GetData(ch, p, bCorrect), da))
					{
						return false;
					}
				}
			}
		}
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SameRead
	// [機能]	ReadValues が参照と同じかを、区切りを変えて調べる
	// [引数]	data	: 対象
	//			ref	: 参照
	// [戻値]	true:同じ
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool SameRead(const CHsDataMF& data, const CHsDataMF& ref)
	{
		const int64_t		n	= ref.GetAbsSteps();
		std::vector<double>	a(static_cast<size_t>(n) + 20);
		std::vector<double>	b(a.size());
		for (int ch = 0; ch < ref.GetChannels(); ++ch)
		{
			for (const bool bCorrect : { false, true })
			{
				for (const int64_t nChunk : { INT64_C(1), INT64_C(7), INT64_C(511), n + 20 })
				{
					for (int64_t nTop = -10; nTop < n + 10; nTop += nChunk)
					{
						const int64_t	nCount	= std::min(nChunk, n + 10 - nTop);
						data.ReadValues(ch, nTop, nCount, a.data(), bCorrect);
						ref.ReadValues(ch, nTop, nCount, b.data(), bCorrect);
						if (std::memcmp(a.data(), b.data(), static_cast<size_t>(nCount) * sizeof(double)) != 0)
						{
							return false;
						}
					}
				}
			}
		}
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Cases
	// [機能]	試験の組を返す
	// [引数]	なし
	// [戻値]	組の並び
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::vector<Case> Cases()
	{
		return {
			{ { { 100, HS_TMD_TIME_SEC, 0 }, { 20, HS_TMD_TIME_SEC, 0 } }, 1000, true },
			{ { { 100, HS_TMD_TIME_SEC, 0 }, { 40, HS_TMD_TIME_SEC, 3'300'000 } }, 999, true },
			{ { { 40, HS_TMD_TIME_SEC, -17'000'000 }, { 100, HS_TMD_TIME_SEC, 0 } }, 1001, false },
			{ { { 3, HS_TMD_TIME_SEC, -100'000'000 }, { 7, HS_TMD_TIME_SEC, 0 } }, 500, true },
			{ { { 1, HS_TMD_TIME_MIN, -12'345'678'901 }, { 1, HS_TMD_TIME_MSEC, 0 } }, 130'000, false },
			{ { { 100, HS_TMD_TIME_SEC, -5'000'000 }, { 100, HS_TMD_TIME_SEC, 0 }, { 33, HS_TMD_TIME_SEC, 0 },
				{ 1, HS_TMD_TIME_SEC, -999'999'999 } }, 1234, true },
		};
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestRead
	// [機能]	全部の組で、読出しと引き伸ばしを調べる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestRead(const fs::path& dir)
	{
		int	n	= 0;
		for (const Case& c : Cases())
		{
			for (const int nShift : { 0, 1 })
			{
				if (nShift != 0 && c.nSteps > 100'000)
				{
					continue;
				}
				Sample	s;
				HS_CHECK(Build(s, dir, c, nShift));
				HS_CHECK(s.data.IsGrouped() && s.data.GetRawData() == nullptr && s.data.GetStepData(0) == nullptr);
				HS_CHECK(Same(s.data, s.ref));
				if (c.nSteps <= 100'000)
				{
					HS_CHECK(SameRead(s.data, s.ref));
				}
				CHsDataMF	flat;
				HS_CHECK(flat.AssignExpanded(s.data) == EHsLoadResult::Ok && !flat.IsGrouped() && Same(flat, s.ref));
				HS_CHECK(s.data.GetExpandedSize() == s.ref.GetRawSize() && flat.GetRawSize() == s.ref.GetRawSize());
				HS_CHECK(std::memcmp(flat.GetRawData(), s.ref.GetRawData(), static_cast<size_t>(flat.GetRawSize())) == 0);
				HS_CHECK(s.data.GetRawSize() < s.ref.GetRawSize() || c.aSpec.size() > 3);
				++n;
			}
		}
		HS_CHECK(n > 8);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestLongAxis
	// [機能]	長い時間軸でも行の対応がずれないことを、整数の計算と比べる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestLongAxis()
	{
		CHsArray<CHsDataGroup>	aGroup;
		aGroup.SetSize(2);
		aGroup[0].m_dSmpRate	= 1000.0;
		aGroup[1].m_dSmpRate	= 7.0;
		double	dTop	= 0.0;
		int		nType	= 0;
		HS_CHECK(HsSetGroupAxes(aGroup, HS_TMD_TIME_SEC, dTop, nType) && dTop == 1000.0);
		for (const int64_t nBase : { INT64_C(0), INT64_C(20'000'000), INT64_C(4'000'000'000) })
		{
			const int64_t	nRowBase	= nBase * 7 / 1000;
			aGroup[1].m_nRows			= nRowBase + 100'000;
			bool			bOk			= true;
			int64_t			nRow		= std::max<int64_t>(0, nRowBase - 3);
			for (int64_t k = nBase; k < nBase + 100'000; ++k)
			{
				// 行 i の始まりは floor(i*1000/7 + 0.5 + 1e-6) = (2000 i + 7) / 14
				while ((2000 * (nRow + 1) + 7) / 14 <= k)
				{
					++nRow;
				}
				bOk = bOk && aGroup[1].RowAt(k) == nRow && aGroup[1].RowStart(nRow) == (2000 * nRow + 7) / 14;
			}
			HS_CHECK(bOk);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestLongData
	// [機能]	1000万ステップを超えるデータの読出しを調べる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestLongData(const fs::path& dir)
	{
		constexpr int64_t			STEPS	= 12'000'000;
		CHsDataMF					base;
		HS_CHECK(HsTestLoadU16(base, dir, { HsTestInfo("A") }, std::vector<uint16_t>(1, 0)));
		CHsScaleDataArray			aCh;
		CHsIntArray					anGroup;
		CHsArray<HsDataGroupInput>	aInput;
		aInput.SetSize(2);
		for (int g = 0; g < 2; ++g)
		{
			HSS_TMD_DATAINFO	info	= HsTestInfo(g == 0 ? "F" : "S");
			info.cDataType				= static_cast<int8_t>(HS_TMD_TYPE_S32);
			aCh.Add(CHsScaleData(info, false));
			anGroup.Add(g);
			aInput[g].dSmpRate	= g == 0 ? 1000.0 : 7.0;
			aInput[g].nRows		= g == 0 ? STEPS : STEPS * 7 / 1000 + 1;
			aInput[g].abData.SetSize(aInput[g].nRows * 4);
			for (int64_t r = 0; r < aInput[g].nRows; ++r)
			{
				const int32_t	v	= static_cast<int32_t>(r);
				std::memcpy(aInput[g].abData.GetData() + r * 4, &v, 4);
			}
		}
		CHsDataMF	data;
		HS_CHECK(data.AssignGroups(base.GetFileHeader(), aCh, anGroup, aInput, STEPS) == EHsLoadResult::Ok);
		std::vector<double>	a(static_cast<size_t>(STEPS));
		data.ReadValues(1, 0, STEPS, a.data(), false);
		bool	bOk		= true;
		int64_t	nRow	= 0;
		for (int64_t k = 0; k < STEPS; ++k)
		{
			while ((2000 * (nRow + 1) + 7) / 14 <= k)
			{
				++nRow;
			}
			bOk = bOk && a[static_cast<size_t>(k)] == static_cast<double>(nRow);
		}
		HS_CHECK(bOk);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Option
	// [機能]	保存の条件を作る
	// [引数]	nCompress	: 圧縮の方式
	//			nStart, nEnd	: 範囲
	//			nStep	: 間引き
	//			nThreads	: スレッド数
	// [戻値]	保存の条件
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	HsTmdSaveOption Option(int nCompress, int64_t nStart = 0, int64_t nEnd = 0, int64_t nStep = 1, int nThreads = 0)
	{
		HsTmdSaveOption	option;
		option.nCompress	= nCompress;
		option.nStart		= nStart;
		option.nEnd			= nEnd;
		option.nStep		= nStep;
		option.nThreads		= nThreads;
		return option;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SaveLoad
	// [機能]	保存して読み直す
	// [引数]	data	: 保存するデータ
	//			path	: ファイル名
	//			option	: 保存の条件
	//			dst	: 読み直し先
	// [戻値]	true:成功
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool SaveLoad(CHsDataMF& data, const fs::path& path, const HsTmdSaveOption& option, CHsDataMF& dst)
	{
		return HsSaveTmd(data, Path(path).c_str(), option) == EHsSaveResult::Ok
			&& dst.Load(Path(path).c_str()) == EHsLoadResult::Ok;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestSave
	// [機能]	全範囲の保存、引き伸ばして保存する形式、スレッド数を調べる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestSave(const fs::path& dir)
	{
		const fs::path	a	= dir / "a.tmd";
		const fs::path	b	= dir / "b.tmd";
		for (const Case& c : Cases())
		{
			Sample	s;
			HS_CHECK(Build(s, dir, c));
			CHsDataMF	got;
			HS_CHECK(SaveLoad(s.data, a, Option(HS_TMD_COMPRESS_BLOSC2), got));
			HS_CHECK(got.IsGrouped() && !got.IsTruncated() && Same(got, s.ref));
			// 読んだものを保存し直しても、同じ byte 列
			const std::vector<uint8_t>	first	= ReadAll(a);
			HS_CHECK(HsSaveTmd(got, Path(b).c_str(), Option(HS_TMD_COMPRESS_BLOSC2)) == EHsSaveResult::Ok);
			HS_CHECK(ReadAll(b) == first);
			for (const int nThreads : { 1, 2, 8 })
			{
				HS_CHECK(HsSaveTmd(s.data, Path(b).c_str(), Option(HS_TMD_COMPRESS_BLOSC2, 0, 0, 1, nThreads))
					== EHsSaveResult::Ok);
				HS_CHECK(ReadAll(b) == first);
			}
			// 引き伸ばして保存するものは、参照を保存したものと同じ
			for (const HsTmdSaveOption& option : { Option(HS_TMD_COMPRESS_NONE), Option(HS_TMD_COMPRESS_NIFSQ8),
				Option(HS_TMD_COMPRESS_BLOSC2, 0, 0, 3), Option(HS_TMD_COMPRESS_NONE, 13, 700) })
			{
				const EHsSaveResult	ea	= HsSaveTmd(s.data, Path(a).c_str(), option);
				const EHsSaveResult	eb	= HsSaveTmd(s.ref, Path(b).c_str(), option);
				HS_CHECK(ea == eb);
				HS_CHECK(ea != EHsSaveResult::Ok || ReadAll(a) == ReadAll(b));
			}
			HS_CHECK(s.data.IsGrouped());
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestRange
	// [機能]	範囲を選んだ保存が、参照の同じ範囲の保存と同じ値になることを調べる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestRange(const fs::path& dir)
	{
		const fs::path	a		= dir / "a.tmd";
		const fs::path	b		= dir / "b.tmd";
		int				nKept	= 0;
		for (const Case& c : Cases())
		{
			Sample	s;
			HS_CHECK(Build(s, dir, c));
			const int64_t	n	= c.nSteps;
			const int64_t	aaRange[][2]	= { { 0, n }, { 1, n }, { 7, n - 3 }, { 13, 14 }, { 100, 200 }, { n / 2 + 1, n },
				{ n - 1, n }, { 0, 1 }, { 251, 252 } };
			for (const auto& range : aaRange)
			{
				CHsDataMF	got;
				CHsDataMF	want;
				const auto	option	= Option(HS_TMD_COMPRESS_BLOSC2, range[0], range[1]);
				HS_CHECK(SaveLoad(s.data, a, option, got) && SaveLoad(s.ref, b, option, want));
				HS_CHECK(std::strcmp(got.GetStartTimeText().GetData(), want.GetStartTimeText().GetData()) == 0);
				HS_CHECK(Same(got, want));
				nKept += got.IsGrouped() ? 1 : 0;
				HS_CHECK(HsSaveTmd(s.data, Path(b).c_str(), Option(HS_TMD_COMPRESS_BLOSC2, range[0], range[1], 1, 1))
					== EHsSaveResult::Ok);
				HS_CHECK(ReadAll(a) == ReadAll(b));
			}
		}
		HS_CHECK(nKept > 30);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestDropChannels
	// [機能]	チャンネルを保存しないとき。一番高い周波数のグループがなくなる場合も
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	周波数は 100, 20, 10 Hz。残りの一番高い周波数の位置 j は、元の位置 nStart + j × 比
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestDropChannels(const fs::path& dir)
	{
		const fs::path	a	= dir / "a.tmd";
		const Case		c	= { { { 100, HS_TMD_TIME_SEC, 0 }, { 20, HS_TMD_TIME_SEC, 0 }, { 10, HS_TMD_TIME_SEC, 0 } },
			1000, false };
		for (const int nKeep : { 1, 2, 4, 3, 5, 6 })		// bit g が 1 ならグループ g を残す
		{
			for (const int64_t nStart : { INT64_C(0), INT64_C(200), INT64_C(130) })
			{
				Sample	s;
				HS_CHECK(Build(s, dir, c));
				std::vector<int>	anKept;
				for (int i = 0; i < s.data.GetChannels(); ++i)
				{
					const bool	bSave	= (nKeep >> s.data.GetChannelGroup(i)) & 1;
					s.data.SetChannelSave(i, bSave);
					if (bSave)
					{
						anKept.push_back(i);
					}
				}
				CHsDataMF	got;
				HS_CHECK(SaveLoad(s.data, a, Option(HS_TMD_COMPRESS_BLOSC2, nStart), got));
				const int64_t	nRatio	= (nKeep & 1) ? 1 : ((nKeep & 2) ? 5 : 10);
				HS_CHECK(got.GetChannels() == static_cast<int>(anKept.size()));
				HS_CHECK(got.GetRate() == static_cast<float>(100 / nRatio));
				HS_CHECK(got.GetAbsSteps() == (1000 - nStart + nRatio - 1) / nRatio);
				HS_CHECK(got.IsGrouped() == (nKeep == 3 || nKeep == 5 || nKeep == 6));
				bool	bOk	= true;
				for (int k = 0; k < got.GetChannels() && k < static_cast<int>(anKept.size()); ++k)
				{
					for (int64_t j = 0; j < got.GetAbsSteps(); ++j)
					{
						bOk = bOk && SameBits(got.GetData(k, j, false), s.ref.GetData(anKept[k], nStart + j * nRatio, false));
					}
				}
				HS_CHECK(bOk);
			}
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	LoadPatched
	// [機能]	先頭部を書き換えて CRC を直したファイルを読む
	// [引数]	path	: 書き出すファイル
	//			image	: 元の内容
	//			nTop	: データ部の位置
	//			nPos	: 書き換える位置
	//			p, n	: 書く内容と大きさ
	//			got	: 読込み先
	// [戻値]	読込みの結果
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	EHsLoadResult LoadPatched(const fs::path& path, std::vector<uint8_t> image, size_t nTop, size_t nPos, const void* p,
		size_t n, CHsDataMF& got)
	{
		std::memcpy(image.data() + nPos, p, n);
		HSS_TMD_BLOCK_HEADER	header;
		std::memcpy(&header, image.data() + nTop, sizeof(header));
		const uint64_t	nLead	= sizeof(header) + static_cast<uint64_t>(header.dwGroups) * sizeof(HSS_TMD_BLOCK_GROUP)
			+ static_cast<uint64_t>(header.dwColumns) * sizeof(HSS_TMD_BLOCK_COLUMN)
			+ static_cast<uint64_t>(header.dwIndexCount) * sizeof(HSS_TMD_BLOCK_INDEX);
		if (nTop + nLead <= image.size())
		{
			std::memset(image.data() + nTop + offsetof(HSS_TMD_BLOCK_HEADER, dwCrc32), 0, 4);
			const uint32_t	dwCrc	= HsCrc32(image.data() + nTop, static_cast<int64_t>(nLead));
			std::memcpy(image.data() + nTop + offsetof(HSS_TMD_BLOCK_HEADER, dwCrc32), &dwCrc, 4);
		}
		WriteAll(path, image.data(), image.size());
		return got.Load(Path(path).c_str());
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Touch
	// [機能]	読めたデータの端まで読めることを確かめる
	// [引数]	data	: データ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Touch(const CHsDataMF& data)
	{
		const int64_t	n	= std::min<int64_t>(data.GetAbsSteps(), 3000);
		for (int ch = 0; ch < data.GetChannels(); ++ch)
		{
			std::vector<double>	a(static_cast<size_t>(n));
			data.ReadValues(ch, data.GetAbsSteps() - n, n, a.data(), false);
			data.ReadValues(ch, 0, n, a.data());
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestCorrupt
	// [機能]	1byteの変更、切り詰め、欄の改ざんを調べる
	// [引数]	dir		: 作業用のフォルダー
	//			nPart	: 組の番号(0～3)。1byteの変更は、4byteのうちの1つだけを行う。負なら全部
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestCorrupt(const fs::path& dir, int nPart)
	{
		const fs::path	a	= dir / "a.tmd";
		const fs::path	b	= dir / "b.tmd";
		const Case		c	= { { { 100, HS_TMD_TIME_SEC, 0 }, { 40, HS_TMD_TIME_SEC, -3'000'000 } }, 200, true };
		Sample			s;
		HS_CHECK(Build(s, dir, c));
		HS_CHECK(HsSaveTmd(s.data, Path(a).c_str(), Option(HS_TMD_COMPRESS_BLOSC2)) == EHsSaveResult::Ok);
		const std::vector<uint8_t>	image	= ReadAll(a);
		const size_t	nTop	= sizeof(HSS_TMD3_HEADER) + s.data.GetChannels() * sizeof(HSS_TMD3_CHANNEL);
		HSS_TMD_BLOCK_HEADER	header;
		HS_CHECK(image.size() > nTop + sizeof(header));
		std::memcpy(&header, image.data() + nTop, sizeof(header));
		HS_CHECK(header.dwGroups == 2 && header.wVersion == 2);
		const size_t	nGroupTop	= nTop + sizeof(header);
		const size_t	nColumnTop	= nGroupTop + 2 * sizeof(HSS_TMD_BLOCK_GROUP);
		const size_t	nDataTop	= nColumnTop + header.dwColumns * sizeof(HSS_TMD_BLOCK_COLUMN)
			+ header.dwIndexCount * sizeof(HSS_TMD_BLOCK_INDEX);
		CHsDataMF		got;
		// 1byte の変更。先頭部は CRC で必ず分かる
		for (size_t i = nTop + static_cast<size_t>(std::max(nPart, 0)); i < image.size(); i += nPart < 0 ? 1 : 4)
		{
			std::vector<uint8_t>	bad	= image;
			bad[i] ^= 0x41;
			WriteAll(b, bad.data(), bad.size());
			const EHsLoadResult	e	= got.Load(Path(b).c_str());
			HS_CHECK(i >= nDataTop || e != EHsLoadResult::Ok);
			if (e == EHsLoadResult::Ok)
			{
				Touch(got);
			}
		}
		if (nPart > 0)
		{
			return;		// 残りは最初の組だけが行う
		}
		// 切り詰め
		for (size_t n = 0; n < image.size(); n += 1 + n / 97)
		{
			WriteAll(b, image.data(), n);
			HS_CHECK(got.Load(Path(b).c_str()) != EHsLoadResult::Ok || got.IsTruncated());
		}
		// 欄の改ざん
		const auto	Patch64	= [&](size_t nPos, uint64_t v)
		{
			return LoadPatched(b, image, nTop, nPos, &v, sizeof(v), got);
		};
		const auto	PatchD	= [&](size_t nPos, double v)
		{
			return LoadPatched(b, image, nTop, nPos, &v, sizeof(v), got);
		};
		const auto	Patch32	= [&](size_t nPos, uint32_t v)
		{
			return LoadPatched(b, image, nTop, nPos, &v, sizeof(v), got);
		};
		HS_CHECK(Patch32(nColumnTop + 4, 0x7fffffffu) == EHsLoadResult::Corrupt);
		HS_CHECK(Patch32(nColumnTop + 4, 1) == EHsLoadResult::Corrupt);		// 2列目と重なる
		HS_CHECK(Patch32(nColumnTop + sizeof(HSS_TMD_BLOCK_COLUMN) + 4, 0) == EHsLoadResult::Corrupt);
		for (int g = 0; g < 2; ++g)
		{
			const size_t	n	= nGroupTop + g * sizeof(HSS_TMD_BLOCK_GROUP);
			for (const uint64_t v : { UINT64_C(0), UINT64_C(1), UINT64_C(0x7fffffffffffffff), UINT64_MAX, UINT64_C(100'000) })
			{
				HS_CHECK(Patch64(n + offsetof(HSS_TMD_BLOCK_GROUP, qwSteps), v) != EHsLoadResult::Ok);
			}
			for (const uint64_t v : { static_cast<uint64_t>(INT64_MIN), static_cast<uint64_t>(INT64_MAX),
				UINT64_C(1'000'000'000) })
			{
				HS_CHECK(Patch64(n + offsetof(HSS_TMD_BLOCK_GROUP, nStartOffset), v) != EHsLoadResult::Ok);
			}
			for (const double v : { 0.0, -100.0, 1.0e300, 1.0e-300, std::numeric_limits<double>::infinity(),
				std::numeric_limits<double>::quiet_NaN() })
			{
				HS_CHECK(PatchD(n + offsetof(HSS_TMD_BLOCK_GROUP, dSmpRate), v) != EHsLoadResult::Ok);
			}
			for (const size_t nField : { offsetof(HSS_TMD_BLOCK_GROUP, dwColumns), offsetof(HSS_TMD_BLOCK_GROUP, dwStepSize),
				offsetof(HSS_TMD_BLOCK_GROUP, dwBlockRows) })
			{
				HS_CHECK(Patch32(n + nField, 0) != EHsLoadResult::Ok);
				HS_CHECK(Patch32(n + nField, 0xffffffffu) != EHsLoadResult::Ok);
			}
		}
		// 版が新しいものは Unsupported のまま。MK3 の版1は壊れている
		const auto	Version	= [&](uint16_t wVersion)
		{
			return LoadPatched(b, image, nTop, nTop + offsetof(HSS_TMD_BLOCK_HEADER, wVersion), &wVersion, 2, got);
		};
		HS_CHECK(Version(3) == EHsLoadResult::Unsupported && Version(1) == EHsLoadResult::Corrupt);
		// 先頭部の乱数の書換え
		uint32_t	dwSeed	= 7;
		for (int i = 0; i < 3000; ++i)
		{
			dwSeed = dwSeed * 1664525u + 1013904223u;
			const size_t	nPos	= nTop + 8 + (dwSeed >> 8) % (nDataTop - nTop - 16);
			dwSeed = dwSeed * 1664525u + 1013904223u;
			const uint64_t	v		= (i % 3 == 0) ? (dwSeed >> 24) : ((i % 3 == 1) ? dwSeed : static_cast<uint64_t>(dwSeed) << 33);
			if (LoadPatched(b, image, nTop, nPos, &v, i % 2 == 0 ? 1 : 4, got) == EHsLoadResult::Ok)
			{
				Touch(got);
			}
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestTruncated
	// [機能]	途中で切れたファイルは、全グループで読める所までになることを調べる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestTruncated(const fs::path& dir)
	{
		const fs::path	a	= dir / "a.tmd";
		const fs::path	b	= dir / "b.tmd";
		const Case		c	= { { { 100, HS_TMD_TIME_SEC, 0 }, { 1000, HS_TMD_TIME_SEC, 0 } }, 200'000, false };
		Sample			s;
		HS_CHECK(Build(s, dir, c));
		HS_CHECK(HsSaveTmd(s.data, Path(a).c_str(), Option(HS_TMD_COMPRESS_BLOSC2)) == EHsSaveResult::Ok);
		const std::vector<uint8_t>	image	= ReadAll(a);
		int	nPartial	= 0;
		for (const size_t nCut : { size_t{ 1 }, image.size() / 10, image.size() / 3, image.size() / 2 })
		{
			WriteAll(b, image.data(), image.size() - nCut);
			CHsDataMF	got;
			if (got.Load(Path(b).c_str()) != EHsLoadResult::Ok)
			{
				continue;
			}
			++nPartial;
			const int64_t	n	= got.GetAbsSteps();
			HS_CHECK(got.IsTruncated() && got.GetDeclaredSteps() == 200'000 && n > 0 && n < 200'000);
			bool	bOk	= true;
			for (int ch = 0; ch < got.GetChannels(); ++ch)
			{
				std::vector<double>	x(static_cast<size_t>(n));
				std::vector<double>	y(x.size());
				got.ReadValues(ch, 0, n, x.data(), false);
				s.ref.ReadValues(ch, 0, n, y.data(), false);
				bOk = bOk && std::memcmp(x.data(), y.data(), x.size() * sizeof(double)) == 0;
			}
			HS_CHECK(bOk);
		}
		HS_CHECK(nPartial > 0);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	CancelAllクラスの宣言、最初の通知で中止する
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CancelAll : public IHsProgress
	{
	public:
		bool OnProgress(int64_t, int64_t) override
		{
			return false;
		}
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestEdit
	// [機能]	編集、値の書込み、チャンネルの追加が、参照と同じ結果になることを調べる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestEdit(const fs::path& dir)
	{
		// 情報の画面の、周波数の内訳と、チャンネルごとの周波数とデータ数---------------------------
		{
			const Case	c	= { { { 100, HS_TMD_TIME_SEC, 0 }, { 40, HS_TMD_TIME_SEC, 3'000'000 } }, 500, true };
			Sample		s;
			HS_CHECK(Build(s, dir, c));
			int			anCount[2]	= {};
			const CHsChannelInfoTable	table(s.data);
			const CHsChannelInfoTable	flat(s.ref);
			for (int ch = 0; ch < s.data.GetChannels(); ++ch)
			{
				const int	nGroup	= s.data.GetChannelGroup(ch);
				++anCount[nGroup];
				HS_CHECK(table.GetText(ch + 1, static_cast<int>(EHsChannelItem::Rate)) == (nGroup == 0 ? "100" : "40"));
				HS_CHECK(table.GetText(ch + 1, static_cast<int>(EHsChannelItem::Steps)).Int()
					== s.data.GetGroup(nGroup).m_nRows);
				HS_CHECK(flat.GetText(ch + 1, static_cast<int>(EHsChannelItem::Rate)) == "100");
				HS_CHECK(flat.GetText(ch + 1, static_cast<int>(EHsChannelItem::Steps)) == "500");
			}
			CHsString	strWant;
			strWant.Format("100Hz：%dch、40Hz：%dch", anCount[0], anCount[1]);
			HS_CHECK(HsRateSummary(s.data) == strWant && HsRateSummary(s.ref).IsEmpty());
			const int	nRate	= static_cast<int>(EHsFileItem::Rate);
			HS_CHECK(CHsFileInfoTable(s.data).GetText(nRate, 1) == "100 / sec.（" + strWant + "）");
			HS_CHECK(CHsFileInfoTable(s.ref).GetText(nRate, 1) == "100 / sec.");
		}
		const Case	c	= { { { 100, HS_TMD_TIME_SEC, 0 }, { 40, HS_TMD_TIME_SEC, 3'000'000 } }, 500, true };
		Sample		s;
		Sample		add;
		HS_CHECK(Build(s, dir, c) && Build(add, dir, c, 1));
		for (int i = 0; i < add.data.GetChannels(); i += 2)
		{
			const std::string	tag	= "N" + std::to_string(i);
			add.data.SetChannelText(i, EHsChannelText::TagName, tag.c_str());
			add.ref.SetChannelText(i, EHsChannelText::TagName, tag.c_str());
		}
		const auto	Check	= [&](auto func, bool bGrouped = true)
		{
			CHsDataMF	x	= s.data;
			CHsDataMF	y	= s.ref;
			const auto	ex	= func(x);
			const auto	ey	= func(y);
			return ex == ey && x.IsGrouped() == bGrouped && Same(x, y);
		};
		HS_CHECK(Check([](CHsDataMF& d) { return CHsDataEdit::ChangeFreq(d, 30.0f); }, false));
		HS_CHECK(Check([&](CHsDataMF& d) { return CHsDataEdit::Marge(d, add.data, 0, 0).eResult; }));
		HS_CHECK(Check([&](CHsDataMF& d) { return CHsDataEdit::Marge(d, add.data, 7, 2).eResult; }));
		HS_CHECK(Check([&](CHsDataMF& d) { return CHsDataEdit::Marge(d, add.ref, 3, 5).eResult; }));
		// 低い周波数の点の間隔(2.5)の倍数なら、低い周波数も参照と同じ
		HS_CHECK(Check([&](CHsDataMF& d) { return CHsDataEdit::Append(d, d.IsGrouped() ? s.data : s.ref, 0); }));
		HS_CHECK(Check([&](CHsDataMF& d) { return CHsDataEdit::Append(d, d.IsGrouped() ? s.data : s.ref, 5); }));
		// 片方だけにグループがあれば、引き伸ばす
		HS_CHECK(Check([&](CHsDataMF& d) { return CHsDataEdit::Append(d, s.ref, 4); }, false));
		HS_CHECK(CHsDataEdit::WillExpandAppend(s.data, s.ref) && CHsDataEdit::WillExpandAppend(s.ref, s.data)
			&& !CHsDataEdit::WillExpandAppend(s.data, s.data) && !CHsDataEdit::WillExpandAppend(s.ref, s.ref));
		HS_CHECK(Check([](CHsDataMF& d) { return CHsDataEdit::AppendBlank(d, 10); }));
		HS_CHECK(Check([](CHsDataMF& d) { return CHsDataEdit::InsertChannels(d, 2, HS_TMD_TYPE_R32, 2); }));
		HS_CHECK(Check([](CHsDataMF& d) { return CHsDataEdit::DeleteRange(d, 10, 59, nullptr, false); }));
		// 失敗と中止では、グループのまま
		CHsDataMF	x	= s.data;
		CancelAll	cancel;
		HS_CHECK(CHsDataEdit::DeleteRange(x, 10, 50, &cancel) == EHsEditResult::Canceled && x.IsGrouped());
		HS_CHECK(x.ExpandGroups(&cancel) == EHsLoadResult::Canceled && x.IsGrouped() && Same(x, s.ref));
		HS_CHECK(CHsDataEdit::DeleteRange(x, 50, 10) != EHsEditResult::Ok && x.IsGrouped());
		// サンプリングの変更。保存して読み直しても同じ
		for (const Case& r : Cases())
		{
			for (const auto& [nType, fRate] : { std::pair<int, float>{ HS_TMD_TIME_SEC, 3.0f },
				std::pair<int, float>{ HS_TMD_TIME_MSEC, 0.7f }, std::pair<int, float>{ HS_TMD_TIME_MIN, 12345.678f } })
			{
				Sample		t;
				HS_CHECK(Build(t, dir, r));
				HS_CHECK(t.data.ChangeSamplingRate(nType, fRate) && t.ref.ChangeSamplingRate(nType, fRate));
				HS_CHECK(t.data.GetAbsSteps() > 100'000 || Same(t.data, t.ref));
				CHsDataMF	got;
				HS_CHECK(SaveLoad(t.data, dir / "r.tmd", Option(HS_TMD_COMPRESS_BLOSC2), got));
				HS_CHECK(got.GetRate() == fRate && got.GetRateType() == nType);
				HS_CHECK(got.GetAbsSteps() > 100'000 || Same(got, t.ref));
			}
		}
		// 値の書込みは、その位置の行に書く
		for (int ch = 0; ch < x.GetChannels(); ++ch)
		{
			x.SetData(ch, 77, 1.0);
			HS_CHECK(SameBits(x.GetData(ch, 77), (s.ref.SetData(ch, 77, 1.0), s.ref.GetData(ch, 77))));
		}
		HS_CHECK(x.IsGrouped());
		// チャンネルの追加
		CHsScaleDataArray	aNew;
		aNew.Add(s.data.GetChannel(0));
		aNew.Add(s.data.GetChannel(3));
		for (const int nShift : { 0, 1 })
		{
			Sample		t;
			HS_CHECK(Build(t, dir, c, nShift));
			CHsDataMF	p;
			CHsDataMF	q;
			HS_CHECK(p.AssignAppended(t.data, aNew) == EHsLoadResult::Ok && q.AssignAppended(t.ref, aNew) == EHsLoadResult::Ok);
			HS_CHECK(p.IsGrouped() && p.IsCommonAxisChannel(p.GetChannels() - 1) && Same(p, q));
		}
		// 共通の時間軸のグループがない(ずれがある)ときは、作る
		const Case	shifted	= { { { 100, HS_TMD_TIME_SEC, -1'000'000 }, { 40, HS_TMD_TIME_SEC, 0 } }, 300, false };
		Sample		u;
		HS_CHECK(Build(u, dir, shifted));
		CHsDataMF	p;
		CHsDataMF	q;
		HS_CHECK(p.AssignAppended(u.data, aNew) == EHsLoadResult::Ok && q.AssignAppended(u.ref, aNew) == EHsLoadResult::Ok);
		HS_CHECK(p.GetGroupCount() == 3 && p.IsCommonAxisChannel(p.GetChannels() - 1) && Same(p, q));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Near
	// [機能]	編集した結果を、引き伸ばした参照を編集した結果と比べる
	// [引数]	x		: グループのままの結果
	//			y		: 参照の結果
	//			org		: 編集の前の参照。境目の行は、除く範囲の端の値になることがある
	//			nCut	: 除いた数
	// [戻値]	true:共通の時間軸のチャンネルは同じ、低い周波数のチャンネルは1点の間隔以内のずれ
	// [備考]	行がデータの始めと終わりを覆うことも調べる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool Near(const CHsDataMF& x, const CHsDataMF& y, const CHsDataMF& org, int64_t nCut = 0)
	{
		const int64_t	nSteps	= y.GetAbsSteps();
		if (!x.IsGrouped() || x.GetAbsSteps() != nSteps || x.GetChannels() != y.GetChannels())
		{
			return false;
		}
		for (int g = 0; g < x.GetGroupCount(); ++g)
		{
			const CHsDataGroup&	group	= x.GetGroup(g);
			if (group.RowStart(0) > 0 || group.RowStart(group.m_nRows) < nSteps
				|| group.m_abData.GetSize() != group.m_nRows * group.m_dwStepSize)
			{
				return false;
			}
		}
		for (int ch = 0; ch < x.GetChannels(); ++ch)
		{
			const CHsDataGroup&	group	= x.GetGroup(x.GetChannelGroup(ch));
			const double		dRatio	= group.GetRatioNum() / group.GetRatioDen();
			const int64_t		nLimit	= x.IsCommonAxisChannel(ch) ? 0 : static_cast<int64_t>(std::ceil(dRatio)) + 1;
			for (int64_t k = 0; k < nSteps; ++k)
			{
				const double	d		= x.GetData(ch, k, false);
				bool			bFound	= false;
				for (int64_t n = 0; n <= nLimit && !bFound; ++n)
				{
					bFound = (k + n < nSteps && SameBits(d, y.GetData(ch, k + n, false)))
						|| (k >= n && SameBits(d, y.GetData(ch, k - n, false)))
						|| (nCut > 0 && nLimit > 0 && k + nCut >= n && SameBits(d, org.GetData(ch, k + nCut - n, false)));
				}
				if (!bFound)
				{
					std::printf("Near: ch=%d k=%lld\n", ch, static_cast<long long>(k));
					return false;
				}
			}
		}
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestEditNear
	// [機能]	半端な長さの編集で、一番高い周波数は指定どおり、低い周波数のずれは1点以内になることを調べる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	結果を保存して読み直せることも調べる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestEditNear(const fs::path& dir)
	{
		int	nCase	= 0;
		for (const Case& c : Cases())
		{
			Sample	s;
			Sample	add;
			if (c.nSteps > 5'000 || c.nSteps < 40)
			{
				continue;
			}
			++nCase;
			HS_CHECK(Build(s, dir, c) && Build(add, dir, c, 1));
			if (!s.data.IsGrouped())
			{
				continue;
			}
			for (int i = 0; i < add.data.GetChannels(); ++i)
			{
				const std::string	tag	= "N" + std::to_string(i);
				add.data.SetChannelText(i, EHsChannelText::TagName, tag.c_str());
				add.ref.SetChannelText(i, EHsChannelText::TagName, tag.c_str());
			}
			const auto	Check	= [&](auto func, int64_t nCut = 0)
			{
				CHsDataMF	x	= s.data;
				CHsDataMF	y	= s.ref;
				const auto	ex	= func(x);
				const auto	ey	= func(y);
				CHsDataMF	got;
				if (ex != EHsEditResult::Ok || ey != ex || !Near(x, y, s.ref, nCut)
					|| !SaveLoad(x, dir / "e.tmd", Option(HS_TMD_COMPRESS_BLOSC2), got))
				{
					return false;
				}
				return got.IsGrouped() && Same(got, x);
			};
			const int64_t	n	= c.nSteps;
			for (const auto& [nStart, nEnd] : { std::pair<int64_t, int64_t>{ 0, 0 }, { 0, n / 2 }, { 3, 9 }, { 7, n / 3 },
				{ n / 2, n - 2 }, { n / 2, n - 1 }, { n - 1, n - 1 } })
			{
				if (CHsDataEdit::CheckDeleteRange(s.ref, nStart, nEnd) != EHsEditResult::Ok)
				{
					continue;
				}
				for (const bool bDelay : { false, true })
				{
					HS_CHECK(Check([&](CHsDataMF& d) { return CHsDataEdit::DeleteRange(d, nStart, nEnd, nullptr, bDelay); },
						nEnd - nStart + 1));
				}
			}
			for (const int64_t nGap : { 0, 1, 3, 17 })
			{
				HS_CHECK(Check([&](CHsDataMF& d) { return CHsDataEdit::Append(d, d.IsGrouped() ? s.data : s.ref, nGap); }));
				HS_CHECK(Check([&](CHsDataMF& d) { return CHsDataEdit::AppendBlank(d, nGap + 1); }));
			}
			for (const auto& [nOrg, nAdd] : { std::pair<int64_t, int64_t>{ 0, 0 }, { 3, 5 }, { 11, 0 }, { 0, n - 1 }, { n - 1, 0 } })
			{
				HS_CHECK(Check([&](CHsDataMF& d) { return CHsDataEdit::Marge(d, add.data, nOrg, nAdd).eResult; }));
				// 現在側にグループがない
				CHsDataMF	x	= s.ref;
				CHsDataMF	y	= s.ref;
				HS_CHECK(CHsDataEdit::Marge(x, add.data, nOrg, nAdd).eResult == EHsEditResult::Ok
					&& CHsDataEdit::Marge(y, add.ref, nOrg, nAdd).eResult == EHsEditResult::Ok && Near(x, y, s.ref));
			}
			for (const int nAfter : { -1, 1, 1000 })
			{
				HS_CHECK(Check([&](CHsDataMF& d) { return CHsDataEdit::InsertChannels(d, nAfter, HS_TMD_TYPE_S16, 3); }));
			}
			// 欠測の除去。低い周波数の行の始まりには、参照と同じ値がある---------------------------
			CHsDataMF		x	= s.data;
			CHsDataMF		y	= s.ref;
			CHsInt64Array	anX;
			CHsInt64Array	anY;
			for (const int64_t nLine : { n - 1, int64_t{ 5 }, int64_t{ 6 }, int64_t{ 20 } })
			{
				anX.Add(nLine);
				anY.Add(nLine);
			}
			int64_t	nX	= 0;
			int64_t	nY	= 0;
			HS_CHECK(CHsDataEdit::RemoveNoData(x, 1, 0.0, &nX, nullptr, &anX) == EHsEditResult::Ok
				&& CHsDataEdit::RemoveNoData(y, 1, 0.0, &nY, nullptr, &anY) == EHsEditResult::Ok);
			HS_CHECK(nX == nY && nX > 0 && x.IsGrouped() && x.GetAbsSteps() == y.GetAbsSteps() && anX.GetSize() == anY.GetSize());
			for (int64_t i = 0; i < anX.GetSize() && i < anY.GetSize(); ++i)
			{
				HS_CHECK(anX[i] == anY[i]);
			}
			bool	bSame	= true;
			for (int ch = 0; ch < x.GetChannels(); ++ch)
			{
				const CHsDataGroup&	group	= x.GetGroup(x.GetChannelGroup(ch));
				for (int64_t r = 0; r < group.m_nRows; ++r)
				{
					const int64_t	k	= std::max<int64_t>(0, group.RowStart(r));
					bSame = bSame && SameBits(x.GetData(ch, k, false), y.GetData(ch, k, false));
				}
			}
			HS_CHECK(bSame);
			// 中止と失敗では変わらない-------------------------------------------------------------
			CancelAll	cancel;
			x = s.data;
			HS_CHECK(CHsDataEdit::Append(x, s.data, 1, &cancel) == EHsEditResult::Canceled);
			HS_CHECK(CHsDataEdit::AppendBlank(x, 5, &cancel) == EHsEditResult::Canceled);
			HS_CHECK(CHsDataEdit::Marge(x, add.data, 0, 0, &cancel).eResult == EHsEditResult::Canceled);
			HS_CHECK(CHsDataEdit::InsertChannels(x, 0, HS_TMD_TYPE_S16, 1, &cancel) == EHsEditResult::Canceled);
			HS_CHECK(CHsDataEdit::RemoveNoData(x, 1, 0.0, nullptr, &cancel) == EHsEditResult::Canceled);
			HS_CHECK(x.IsGrouped() && Same(x, s.ref));
		}
		HS_CHECK(nCase >= 3);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Extract
	// [機能]	グループ g の行だけを取り出した、1つの周波数の普通のデータを作る(正しさの基準)
	// [引数]	data	: グループのあるデータ
	//			nGroup	: グループ
	//			one		: 作る先
	//			anCh	: one のチャンネルごとの、data の番号
	// [戻値]	true:成功
	// [備考]	行の表は写して、AssignGroups に1つだけのグループとして渡す(CHsDataMF::AssignGroupView は使わない)
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool Extract(const CHsDataMF& data, int nGroup, CHsDataMF& one, std::vector<int>& anCh)
	{
		const CHsDataGroup&	group	= data.GetGroup(nGroup);
		CHsScaleDataArray	aCh;
		CHsIntArray			anGroup;
		anCh.clear();
		for (int i = 0; i < data.GetChannels(); ++i)
		{
			if (data.GetChannelGroup(i) == nGroup)
			{
				aCh.Add(data.GetChannel(i));
				anGroup.Add(0);
				anCh.push_back(i);
			}
		}
		CHsArray<HsDataGroupInput>	a;
		a.SetSize(1);
		a[0].dSmpRate	= group.m_dSmpRate;
		a[0].nRateType	= group.m_nRateType;
		a[0].nRows		= group.m_nRows;
		a[0].abData		= group.m_abData;
		return one.AssignGroups(data.GetFileHeader(), aCh, anGroup, a, group.m_nRows) == EHsLoadResult::Ok
			&& !one.IsGrouped() && one.GetAbsSteps() == group.m_nRows;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	NaiveRowFrom
	// [機能]	始まる位置(0 より前は 0)が nPos 以上の最初の行を、定義のとおりに順に探す
	// [引数]	group	: グループ
	//			nPos	: 位置
	// [戻値]	行の番号。なければ行の数
	// [備考]	CHsDataGroup::RowFrom を使わない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int64_t NaiveRowFrom(const CHsDataGroup& group, int64_t nPos)
	{
		int64_t	nRow	= 0;
		while (nRow < group.m_nRows && std::max<int64_t>(group.RowStart(nRow), 0) < nPos)
		{
			++nRow;
		}
		return nRow;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestPickupEach
	// [機能]	グループごとに、そのチャンネルだけを抽出して、元の点のままかを調べる
	// [引数]	data	: グループのあるデータ
	// [戻値]	なし
	// [備考]	換算の違う設定と、抽出元にない TAG を含める
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestPickupEach(const CHsDataMF& data)
	{
		for (int g = 0; g < data.GetGroupCount(); ++g)
		{
			// 設定。最後に、抽出元にない TAG を加える----------------------------------------------
			const CHsDataGroup&	group	= data.GetGroup(g);
			CHsScaleDataArray	aCh;
			std::vector<int>	anSrc;
			for (int i = 0; i < data.GetChannels(); ++i)
			{
				if (data.GetChannelGroup(i) == g)
				{
					aCh.Add(data.GetChannel(i));
					anSrc.push_back(i);
				}
			}
			aCh.Add(CHsScaleData(HsTestInfo("NO_SUCH"), false));
			CHsDataMF		one;
			CHsStringArray	aMissing;
			HS_CHECK(HsPickupData(data, aCh, one, aMissing) == EHsPickupResult::Ok);
			HS_CHECK(aMissing.GetSize() == 1 && aMissing[0] == "NO_SUCH");
			// 1つの周波数の普通の表。値は元の行のまま----------------------------------------------
			// 始まりが先頭より半点以上前の行は、入らない(位置は一番近い点に合わせる)
			const double	dShift	= group.GetOffsetSteps() * group.GetRatioDen() / group.GetRatioNum();
			const int64_t	nSkip	= std::max<int64_t>(0, -static_cast<int64_t>(std::floor(dShift + 0.5 + 1.0e-6)));
			HS_CHECK(nSkip <= 1);
			HS_CHECK(!one.IsGrouped() && one.GetRate() == static_cast<float>(group.m_dSmpRate)
				&& one.GetRateType() == group.m_nRateType);
			HS_CHECK(std::llabs(one.GetAbsSteps() - group.m_nRows) <= 1);
			for (size_t k = 0; k < anSrc.size(); ++k)
			{
				bool	bOk	= true;
				for (int64_t r = 0; r < std::min(one.GetAbsSteps(), group.m_nRows - nSkip); ++r)
				{
					bOk = bOk && SameBits(one.GetData(static_cast<int>(k), r, false), data.GetRowValue(anSrc[k], r + nSkip));
				}
				HS_CHECK(bOk);
			}
			// 記録の型が違う設定。換算した値で写す------------------------------------------------
			if (!data.GetChannel(anSrc[0]).IsBitData())
			{
				HSS_TMD_DATAINFO	info	= HsTestInfo(data.GetChannel(anSrc[0]).GetTagName().GetData());
				info.fFull	= 2.0f;
				CHsScaleDataArray	aConv;
				aConv.Add(CHsScaleData(info, false));
				CHsDataMF	conv;
				HS_CHECK(HsPickupData(data, aConv, conv, aMissing) == EHsPickupResult::Ok && !conv.IsGrouped());
				CHsDataMF	ref;
				HS_CHECK(HsPickupData(one, aConv, ref, aMissing) == EHsPickupResult::Ok && Same(conv, ref));
			}
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestAnal
	// [機能]	共通の時間軸でないグループの統計、フィルター、計算式、間引き、積算、読み取り線の自動追加が、
	//			グループの行だけを取り出したデータの結果と同じになることを調べる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	共通の時間軸のグループは、引き伸ばした参照と同じこと
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestAnal(const fs::path& dir)
	{
		for (const Case& c : Cases())
		{
			if (c.nSteps > 100'000)
			{
				continue;
			}
			Sample	s;
			HS_CHECK(Build(s, dir, c));
			const int		nCh		= s.data.GetChannels();
			const int64_t	nSteps	= s.data.GetSteps();
			// 統計。区間を細かく分けた和は全体の和と同じ(整数の列)
			CHsStatSegmentArray	aSeg;
			aSeg.Add(HsStatSegment{ 0, s.data.GetAbsSteps() });
			aSeg.Add(HsStatSegment{ 10, 50 });
			aSeg.Add(HsStatSegment{ 3, 1 });
			for (int64_t a = 0; a < s.data.GetAbsSteps(); a += 7)
			{
				aSeg.Add(HsStatSegment{ a, std::min<int64_t>(7, s.data.GetAbsSteps() - a) });
			}
			for (const bool bDelay : { false, true })
			{
				CHsStatResult	ra;
				CHsStatResult	rb;
				HS_CHECK(HsCalcStat(s.data, aSeg, bDelay, ra) == EHsAnalResult::Ok);
				HS_CHECK(HsCalcStat(s.ref, aSeg, bDelay, rb) == EHsAnalResult::Ok);
				for (int ch = 0; ch < nCh; ++ch)
				{
					bool	bOk	= true;
					if (s.data.IsCommonAxisChannel(ch))
					{
						for (int64_t g = 0; g < aSeg.GetSize(); ++g)
						{
							for (int k = 0; k < HS_STAT_KINDS; ++k)
							{
								bOk = bOk && SameBits(ra.GetValue(k, g, ch), rb.GetValue(k, g, ch));
							}
						}
						HS_CHECK(bOk);
						continue;
					}
					CHsDataMF			one;
					std::vector<int>	anCh;
					HS_CHECK(Extract(s.data, s.data.GetChannelGroup(ch), one, anCh));
					const CHsDataGroup&		group	= s.data.GetGroup(s.data.GetChannelGroup(ch));
					CHsStatSegmentArray		aRows;
					for (int64_t g = 0; g < aSeg.GetSize(); ++g)
					{
						const int64_t	a	= NaiveRowFrom(group, aSeg[g].nStart);
						const int64_t	b	= NaiveRowFrom(group, aSeg[g].nStart + aSeg[g].nRange);
						aRows.Add(HsStatSegment{ a, b - a });
					}
					CHsStatResult	re;
					HS_CHECK(HsCalcStat(one, aRows, bDelay, re) == EHsAnalResult::Ok);
					const int	nColumn	= static_cast<int>(std::find(anCh.begin(), anCh.end(), ch) - anCh.begin());
					double		dParts	= 0.0;
					for (int64_t g = 0; g < aSeg.GetSize(); ++g)
					{
						for (int k = 0; k < HS_STAT_KINDS; ++k)
						{
							bOk = bOk && SameBits(ra.GetValue(k, g, ch), re.GetValue(k, g, nColumn));
						}
						dParts += g >= 3 ? ra.GetValue(HS_STAT_SUM, g, ch) : 0.0;
					}
					HS_CHECK(bOk);
					// 接点と整数の型は、分けて足しても丸めが出ない
					if (ch < 6 && !bDelay)
					{
						HS_CHECK(dParts == ra.GetValue(HS_STAT_SUM, 0, ch));
					}
				}
			}
			// フィルター。新しいチャンネルは同じグループに入り、引き伸ばさない
			for (const int nTarget : { 0, 1, 6, 7 })
			{
				for (int nType = 0; nType < 7; ++nType)
				{
					HsFilterParam	param;
					param.eType		= static_cast<EHsFilterType>(nType);
					param.nChannel	= nTarget;
					param.nStart	= 5;
					param.nEnd		= nSteps - 7;
					param.nAvgCount	= 5;
					param.dValue1	= nType <= 4 ? 2.0 : 3.0;
					param.dValue2	= 9.0;
					CHsDataMF			x		= s.data;
					const EHsAnalResult	ex		= HsApplyFilter(x, param, "F");
					if (s.data.IsCommonAxisChannel(nTarget))
					{
						CHsDataMF	y	= s.ref;
						HS_CHECK(ex == HsApplyFilter(y, param, "F") && Same(x, y));
						continue;
					}
					CHsDataMF			one;
					std::vector<int>	anCh;
					HS_CHECK(Extract(s.data, s.data.GetChannelGroup(nTarget), one, anCh));
					const CHsDataGroup&	group	= s.data.GetGroup(s.data.GetChannelGroup(nTarget));
					HsFilterParam		rows	= param;
					rows.nChannel	= static_cast<int>(std::find(anCh.begin(), anCh.end(), nTarget) - anCh.begin());
					rows.nStart		= NaiveRowFrom(group, param.nStart);
					rows.nEnd		= NaiveRowFrom(group, param.nEnd);
					if (rows.nStart >= rows.nEnd)
					{
						HS_CHECK(ex == EHsAnalResult::BadArgument);
						continue;
					}
					HS_CHECK(ex == HsApplyFilter(one, rows, "F"));
					if (ex != EHsAnalResult::Ok)
					{
						continue;
					}
					const int	nNew	= x.Tag2Index("F");
					HS_CHECK(x.IsGrouped() && nNew == nCh && x.GetChannelGroup(nNew) == x.GetChannelGroup(nTarget));
					bool	bOk	= true;
					for (int64_t r = 0; r < group.m_nRows; ++r)
					{
						bOk = bOk && SameBits(x.GetRowValue(nNew, r), one.GetData(one.Tag2Index("F"), r, false));
					}
					HS_CHECK(bOk);
					// 同じグループへの上書きは引き伸ばさない。違うグループへの上書きは引き伸ばす
					CHsDataMF	w	= x;
					HS_CHECK(HsApplyFilter(w, param, "F") == EHsAnalResult::Ok && w.IsGrouped());
					int	nOther	= -1;
					for (int i = 0; i < nCh; ++i)
					{
						if (nOther < 0 && s.data.GetChannelGroup(i) != s.data.GetChannelGroup(nTarget)
							&& !s.data.IsCommonAxisChannel(i) && !s.data.GetChannel(i).IsBitData())
						{
							nOther = i;
						}
					}
					if (nOther >= 0)
					{
						CHsDataMF	v	= s.data;
						HS_CHECK(HsApplyFilter(v, param, s.data.GetChannel(nOther).GetTagName().GetData()) == EHsAnalResult::Ok
							&& !v.IsGrouped());
					}
				}
			}
			// 計算式。使うチャンネルの中で一番高い周波数のグループの行で計算する
			for (const int nA : { 0, 1 })
			{
				for (const int nB : { 0, 3, 7 })
				{
					for (const uint32_t dwStep : { 1u, 3u })
					{
						const std::string	a		= "C" + std::to_string(nA);
						const std::string	b		= "C" + std::to_string(nB);
						const std::string	text	= "X=" + a + "+" + b;
						CHsFormulaAnal		fa;
						fa.AddOutput("X", "x", "", 0, 100, -1);
						fa.SetFormaula(text.c_str());
						fa.SetStep(dwStep);
						CHsDataMF	x	= s.data;
						HS_CHECK(fa.CalcSingleData(x, 0, nSteps) == EHsCalcResult::Ok);
						const int	nNew	= x.Tag2Index("X");
						HS_CHECK(x.IsGrouped() && nNew == nCh);
						// 周波数の高い方(同じなら番号の小さい方)。共通の時間軸のチャンネルがあれば共通の時間軸
						const auto	Rate	= [&](int ch)
						{
							const CHsDataGroup&	group	= s.data.GetGroup(s.data.GetChannelGroup(ch));
							return group.GetRatioDen() / group.GetRatioNum();
						};
						const int	nLow	= std::min(nA, nB);
						const int	nHigh	= std::max(nA, nB);
						const int	nTop	= Rate(nHigh) > Rate(nLow) ? nHigh : nLow;
						if (s.data.IsCommonAxisChannel(nA) || s.data.IsCommonAxisChannel(nB))
						{
							CHsFormulaAnal	fb;
							fb.AddOutput("X", "x", "", 0, 100, -1);
							fb.SetFormaula(text.c_str());
							fb.SetStep(dwStep);
							CHsDataMF	y	= s.ref;
							HS_CHECK(fb.CalcSingleData(y, 0, nSteps) == EHsCalcResult::Ok && Same(x, y));
							continue;
						}
						HS_CHECK(x.GetChannelGroup(nNew) == x.GetChannelGroup(nTop));
						const CHsDataGroup&	group	= s.data.GetGroup(s.data.GetChannelGroup(nTop));
						if (s.data.GetChannelGroup(nA) == s.data.GetChannelGroup(nB))
						{
							CHsDataMF			one;
							std::vector<int>	anCh;
							HS_CHECK(Extract(s.data, s.data.GetChannelGroup(nTop), one, anCh));
							CHsFormulaAnal	fb;
							fb.AddOutput("X", "x", "", 0, 100, -1);
							fb.SetFormaula(text.c_str());
							fb.SetStep(dwStep);
							HS_CHECK(fb.CalcSingleData(one, 0, one.GetSteps()) == EHsCalcResult::Ok);
							bool	bOk	= true;
							for (int64_t r = 0; r < group.m_nRows; ++r)
							{
								bOk = bOk && SameBits(x.GetRowValue(nNew, r), one.GetData(one.Tag2Index("X"), r, false));
							}
							HS_CHECK(bOk);
							continue;
						}
						if (dwStep != 1 || c.bDelay)
						{
							continue;
						}
						// 低い方は、行の始まる位置の値
						bool	bOk	= true;
						for (int64_t r = 0; r < group.m_nRows; ++r)
						{
							const int64_t	nPos	= std::max<int64_t>(group.RowStart(r), 0);
							if (nPos >= nSteps)
							{
								continue;
							}
							const auto	Value	= [&](int ch)
							{
								return s.data.GetChannelGroup(ch) == s.data.GetChannelGroup(nTop)
									? s.data.GetRowValue(ch, r) : s.ref.GetData(ch, nPos);
							};
							const double	dWant	= static_cast<float>(Value(nA) + Value(nB));
							const double	dGot	= x.GetRowValue(nNew, r);
							bOk = bOk && (SameBits(dGot, dWant) || (std::isnan(dGot) && std::isnan(dWant)));
						}
						HS_CHECK(bOk);
					}
				}
			}
			// 前の点を覚える式は、行の単位で続く
			{
				CHsFormulaAnal	fa;
				fa.AddOutput("X", "x", "", 0, 100, -1);
				fa.SetPreFormaula("P=0");
				fa.SetFormaula("X=C3-P\nP=C3");
				CHsDataMF	x	= s.data;
				HS_CHECK(fa.CalcSingleData(x, 0, nSteps) == EHsCalcResult::Ok);
				if (!s.data.IsCommonAxisChannel(3) && !c.bDelay)
				{
					const CHsDataGroup&	group	= s.data.GetGroup(s.data.GetChannelGroup(3));
					double				dPrev	= 0.0;
					bool				bOk		= x.IsGrouped();
					for (int64_t r = 0; r < group.m_nRows && std::max<int64_t>(group.RowStart(r), 0) < nSteps; ++r)
					{
						bOk = bOk && x.GetRowValue(nCh, r) == static_cast<float>(s.data.GetRowValue(3, r) - dPrev);
						dPrev = s.data.GetRowValue(3, r);
					}
					HS_CHECK(bOk);
				}
			}
			// 違うグループへの出力は引き伸ばして、参照と同じ
			{
				CHsFormulaAnal	fa;
				CHsFormulaAnal	fb;
				for (CHsFormulaAnal* p : { &fa, &fb })
				{
					p->SetFormaula("C1=C0+C3");
				}
				if (s.data.IsCommonAxisChannel(0) && !s.data.IsCommonAxisChannel(1))
				{
					CHsDataMF	x	= s.data;
					CHsDataMF	y	= s.ref;
					HS_CHECK(fa.CalcSingleData(x, 0, nSteps) == EHsCalcResult::Ok
						&& fb.CalcSingleData(y, 0, nSteps) == EHsCalcResult::Ok && !x.IsGrouped() && Same(x, y));
				}
			}
			// 間引き。まとめて行っても、1つずつと同じ
			HS_CHECK(HsTestDecimateChannels(s.data));
			// 列に始まる行を数える
			CHsDispLimit	limit;
			for (int ch = 0; ch < nCh; ++ch)
			{
				for (const int nColumns : { 1, 7, 320 })
				{
					for (const bool bCorrect : { false, true })
					{
						const int64_t				nStart	= 11;
						const int64_t				nEnd	= nSteps - 3;
						std::vector<HsPlotColumn>	a(nColumns);
						std::vector<HsPlotColumn>	b(nColumns);
						HS_CHECK(HsDecimate(s.data, ch, nStart, nEnd, nColumns, a.data(), nullptr, bCorrect));
						if (s.data.IsCommonAxisChannel(ch))
						{
							HS_CHECK(HsDecimate(s.ref, ch, nStart, nEnd, nColumns, b.data(), nullptr, bCorrect));
							HS_CHECK(std::memcmp(a.data(), b.data(), a.size() * sizeof(HsPlotColumn)) == 0);
							continue;
						}
						const CHsDataGroup&	group	= s.data.GetGroup(s.data.GetChannelGroup(ch));
						const int64_t		nDelay	= bCorrect ? s.data.GetDelaySteps(ch) : 0;
						bool				bOk		= true;
						for (int i = 0; i < nColumns; ++i)
						{
							const int64_t	pa		= nStart + static_cast<int64_t>(i) * (nEnd - nStart) / nColumns + nDelay;
							const int64_t	pb		= nStart + static_cast<int64_t>(i + 1) * (nEnd - nStart) / nColumns + nDelay;
							int64_t			ra		= NaiveRowFrom(group, pa);
							int64_t			rb		= NaiveRowFrom(group, pb);
							if (nColumns == 1 && ra >= rb)
							{
								continue;
							}
							int64_t	n		= 0;
							double	dMax	= -std::numeric_limits<double>::infinity();
							for (; ra < rb; ++ra)
							{
								const double	d	= s.data.GetRowValue(ch, ra);
								if (s.data.GetChannel(ch).IsValidValue(d))
								{
									++n;
									dMax = std::max(dMax, d);
								}
							}
							bOk = bOk && a[i].nValid == n && (n == 0 || a[i].dMax == dMax);
						}
						HS_CHECK(bOk);
					}
				}
			}
			// 積算。元の点の合計に、1点の時間の比を掛ける
			{
				CHsIntegralDataArray	idc;
				for (const char* psz : { "C0", "C3", "C4" })
				{
					CHsIntegralData	item;
					item.m_strName = item.m_strTag = psz;
					item.m_fMulVal = 1.0f;
					idc.Add(item);
				}
				idc.m_straStep.Add("total");
				idc.m_straStep.Add("part");
				idc.m_daPos.Add(5.0);
				idc.m_naPos.Add(5);
				idc.m_naType.Add(0);
				idc.m_rngInfo.m_daRange[0] = static_cast<double>(nSteps - 5);
				CHsInt64Array	aPos;
				aPos.Add(2);
				CHsIntegResult	result;
				CHsIntegResult	whole;
				HS_CHECK(HsCalcIntegrate(s.data, idc, aPos, false, result) == EHsAnalResult::Ok);
				HS_CHECK(HsCalcIntegrate(s.ref, idc, aPos, false, whole) == EHsAnalResult::Ok);
				const char* const	TAG[]	= { "C0", "C3", "C4" };
				for (int j = 0; j < 3; ++j)
				{
					const int	ch	= s.data.Tag2Index(TAG[j]);
					if (s.data.IsCommonAxisChannel(ch))
					{
						HS_CHECK(SameBits(result.GetValue(0, 0, j), whole.GetValue(0, 0, j)));
						continue;
					}
					const CHsDataGroup&	group	= s.data.GetGroup(s.data.GetChannelGroup(ch));
					double				dSum	= 0.0;
					const int64_t		nStart	= result.GetStart(0);
					for (int64_t r = NaiveRowFrom(group, nStart); r < NaiveRowFrom(group, nStart + nSteps - 5); ++r)
					{
						// 欠測は足さない
						const double	d	= s.data.GetRowValue(ch, r);
						if (s.data.GetChannel(ch).IsValidValue(d))
						{
							dSum += d;
						}
					}
					HS_CHECK(result.GetValue(0, 0, j) == dSum * (group.GetRatioNum() / group.GetRatioDen()));
				}
			}
			// 2次元頻度。高い方の行で数える。読み取り線の自動追加は元の点ごと
			for (int ch = 0; ch < nCh && ch < 8; ++ch)
			{
				if (s.data.IsCommonAxisChannel(ch) || c.bDelay)
				{
					continue;
				}
				CHsDataMF			one;
				std::vector<int>	anCh;
				HS_CHECK(Extract(s.data, s.data.GetChannelGroup(ch), one, anCh));
				const CHsDataGroup&	group	= s.data.GetGroup(s.data.GetChannelGroup(ch));
				const int			nColumn	= static_cast<int>(std::find(anCh.begin(), anCh.end(), ch) - anCh.begin());
				HsAutoLineCond		cond;
				cond.nItem		= ch;
				cond.nCond		= HS_AUTOLINE_CROSS;
				cond.dThreshold	= 100.0;
				cond.nContinue	= 2;
				CHsReadLine	a;
				CHsReadLine	b;
				HS_CHECK(HsAutoLineSearch(s.data, cond, 0, false, a) == EHsAutoLineResult::Ok);
				cond.nItem = nColumn;
				HS_CHECK(HsAutoLineSearch(one, cond, 0, false, b) == EHsAutoLineResult::Ok);
				std::vector<int64_t>	want;
				for (int64_t i = 0; i < b.GetSize(); ++i)
				{
					const int64_t	nPos	= std::max<int64_t>(group.RowStart(b.GetAt(i)), 0);
					if (nPos < nSteps && (want.empty() || want.back() != nPos))
					{
						want.push_back(nPos);
					}
				}
				bool	bOk	= a.GetSize() == static_cast<int64_t>(want.size());
				for (int64_t i = 0; bOk && i < a.GetSize(); ++i)
				{
					bOk = a.GetAt(i) == want[static_cast<size_t>(i)];
				}
				HS_CHECK(bOk);
			}
			// 抽出
			CHsScaleDataArray	aCh;
			for (int ch = nCh - 1; ch >= 0; --ch)
			{
				aCh.Add(s.ref.GetChannel(ch));
			}
			CHsDataMF		p;
			CHsDataMF		q;
			CHsStringArray	aMissing;
			HS_CHECK(HsPickupData(s.data, aCh, p, aMissing) == EHsPickupResult::Ok);
			HS_CHECK(HsPickupData(s.ref, aCh, q, aMissing) == EHsPickupResult::Ok);
			HS_CHECK(Same(p, q) && s.data.IsGrouped() && p.IsGrouped() && p.GetGroupCount() == s.data.GetGroupCount());
			HS_CHECK(!HsPickupWillExpand(s.data, aCh));
			TestPickupEach(s.data);
			// ファイル情報の「データサイズ」は、実際に持っている大きさ
			const CHsFileInfoTable	ta(s.data);
			const CHsFileInfoTable	tb(s.ref);
			HS_CHECK(ta.GetRows() == tb.GetRows());
			// 違う行は「データサイズ」と、内訳の付く「計測周波数」だけ(小さいデータは表示の丸めで同じになる)
			int	nDiff	= 0;
			for (int64_t r = 0; r < ta.GetRows(); ++r)
			{
				if (r == static_cast<int>(EHsFileItem::Rate))
				{
					continue;
				}
				nDiff += std::strcmp(ta.GetText(r, 1).GetData(), tb.GetText(r, 1).GetData()) != 0 ? 1 : 0;
			}
			HS_CHECK(nDiff <= 1);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestAssign
	// [機能]	指定が使えないグループと、1つだけのグループを調べる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestAssign(const fs::path& dir)
	{
		CHsDataMF	base;
		HS_CHECK(HsTestLoadU16(base, dir, { HsTestInfo("A") }, std::vector<uint16_t>(10, 0)));
		CHsScaleDataArray	aCh;
		aCh.Add(CHsScaleData(HsTestInfo("A"), false));
		aCh.Add(CHsScaleData(HsTestInfo("B"), false));
		CHsIntArray	anGroup;
		anGroup.Add(0);
		anGroup.Add(1);
		const auto	Try	= [&](double dRate, int64_t nOffset, int64_t nRows, int64_t nSteps)
		{
			CHsArray<HsDataGroupInput>	a;
			a.SetSize(2);
			a[0].dSmpRate		= 10.0;
			a[0].nRows			= 10;
			a[0].abData.SetSize(20);
			a[1].dSmpRate		= dRate;
			a[1].nStartOffset	= nOffset;
			a[1].nRows			= nRows;
			a[1].abData.SetSize(std::max<int64_t>(0, nRows) * 2);
			CHsDataMF	x	= base;
			const EHsLoadResult	e	= x.AssignGroups(base.GetFileHeader(), aCh, anGroup, a, nSteps);
			HS_CHECK(e == EHsLoadResult::Ok || (x.GetChannels() == 1 && !x.IsGrouped()));
			return e;
		};
		HS_CHECK(Try(5.0, 0, 5, 10) == EHsLoadResult::Ok);
		HS_CHECK(Try(5.0, 0, 4, 10) == EHsLoadResult::Corrupt);					// 後ろが覆えない
		HS_CHECK(Try(5.0, 100'000'000, 5, 10) == EHsLoadResult::Corrupt);		// 先頭が覆えない
		HS_CHECK(Try(0.0, 0, 5, 10) == EHsLoadResult::Corrupt);
		HS_CHECK(Try(5.0, 0, 0, 10) == EHsLoadResult::Corrupt);
		HS_CHECK(Try(5.0, 0, 5, 0) == EHsLoadResult::Corrupt);
		HS_CHECK(Try(std::numeric_limits<double>::quiet_NaN(), 0, 5, 10) == EHsLoadResult::Corrupt);
		// グループが1つなら普通の表
		CHsArray<HsDataGroupInput>	one;
		one.SetSize(1);
		one[0].dSmpRate	= 10.0;
		one[0].nRows	= 10;
		one[0].abData.SetSize(40);
		CHsIntArray	anOne;
		anOne.Add(0);
		anOne.Add(0);
		CHsDataMF	x;
		HS_CHECK(x.AssignGroups(base.GetFileHeader(), aCh, anOne, one, 10) == EHsLoadResult::Ok && !x.IsGrouped()
			&& x.GetAbsSteps() == 10 && x.GetRawData() != nullptr);
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	引き伸ばしを断る
	//-----------------------------------------------------------------------------------------------------------------
	class NoExpand : public IHsProgress
	{
	public:
		bool OnProgress(int64_t, int64_t) override				{ return true;	}
		bool OnExpand(int64_t nNow, int64_t nExpanded) override	{ m_bAsked = nNow < nExpanded; return false;	}
		bool	m_bAsked	= false;	// true:大きさを知らせて聞かれた
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestExpandAsk
	// [機能]	引き伸ばしを断ると何も変わらないことと、保存で引き伸ばすかの判定を調べる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestExpandAsk(const fs::path& dir)
	{
		const Case	c	= { { { 100, HS_TMD_TIME_SEC, 0 }, { 20, HS_TMD_TIME_SEC, 0 } }, 500, false };
		Sample		s;
		HS_CHECK(Build(s, dir, c));
		HS_CHECK(s.data.GetRawSize() < s.data.GetExpandedSize());
		// 遅いグループのチャンネル C1 を、共通の時間軸でない別の内容で上書きするフィルターと計算式
		CHsDataMF	x	= s.data;
		NoExpand	no;
		CHsFormulaAnal	fa;
		fa.SetFormaula("C1=C0+1");
		HS_CHECK(fa.CalcSingleData(x, 0, x.GetSteps(), &no) == EHsCalcResult::Canceled && no.m_bAsked);
		HS_CHECK(x.IsGrouped() && x.GetRawSize() == s.data.GetRawSize() && Same(x, s.ref));
		HsFilterParam	param;
		param.nChannel	= 0;
		no.m_bAsked		= false;
		HS_CHECK(HsApplyFilter(x, param, "C1", &no) == EHsAnalResult::Canceled && no.m_bAsked && Same(x, s.ref));
		// 保存。BLOSC2 で間引かなければ引き伸ばさない
		HS_CHECK(!HsSaveWillExpand(x, Option(HS_TMD_COMPRESS_BLOSC2)));
		HS_CHECK(HsSaveWillExpand(x, Option(HS_TMD_COMPRESS_NONE)));
		HS_CHECK(HsSaveWillExpand(x, Option(HS_TMD_COMPRESS_NIFSQ8)));
		HS_CHECK(HsSaveWillExpand(x, Option(HS_TMD_COMPRESS_BLOSC2, 0, 0, 2)));
		HS_CHECK(!HsSaveWillExpand(s.ref, Option(HS_TMD_COMPRESS_NONE)));
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	main
// [機能]	全部の試験を行う
// [引数]	argc, argv	: 組の番号(0～3)。なければ全部
// [戻値]	失敗があれば 1
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int main(int argc, char** argv)
{
	const fs::path	dir	= fs::temp_directory_path() / HsTestTempName(u8"hs_groups_test_");
	std::error_code	ec;
	fs::create_directories(dir, ec);
	// 引数があれば、その組だけを行う
	const int	nPart	= argc > 1 ? std::atoi(argv[1]) : -1;
	const auto	Run		= [nPart](int n, auto func)
	{
		if (nPart < 0 || nPart == n)
		{
			const auto	start	= std::chrono::steady_clock::now();
			func();
			std::printf("part %d: %.1f s\n", n, std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
		}
	};
	Run(0, [&] { TestRead(dir); });
	Run(0, [&] { TestLongAxis(); });
	Run(0, [&] { TestLongData(dir); });
	Run(0, [&] { TestAssign(dir); });
	Run(1, [&] { TestSave(dir); });
	Run(1, [&] { TestRange(dir); });
	Run(1, [&] { TestDropChannels(dir); });
	Run(1, [&] { TestTruncated(dir); });
	Run(2, [&] { TestEdit(dir); });
	Run(2, [&] { TestEditNear(dir); });
	Run(3, [&] { TestAnal(dir); });
	Run(3, [&] { TestExpandAsk(dir); });
	Run(nPart, [&] { TestCorrupt(dir, nPart); });		// どの組も一部を受け持つ
	fs::remove_all(dir, ec);
	std::printf("%d checks, %d failed\n", g_nHsTestCount, g_nHsTestFail);
	return g_nHsTestFail == 0 ? 0 : 1;
}
