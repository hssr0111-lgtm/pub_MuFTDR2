//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	test_sparse.cpp
//	目的		:	欠測の塊を省いた疎な表の試験。密にしたデータと、全部の結果が同じになること
//	作成		:	2026/12/30	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <string>
#include <system_error>
#include <vector>

#include "core/HsAutoLine.h"
#include "core/HsBatch.h"
#include "core/HsDecimate.h"
#include "core/HsHist2D.h"
#include "core/HsIntegAnal.h"
#include "core/HsStatAnal.h"
#include "import/HsTmdImage.h"
#include "lib/HsMeas/HsDataEdit.h"
#include "lib/HsMeas/HsFilter.h"
#include "lib/HsMeas/HsFormulaAnal.h"
#include "lib/HsMeas/HsReadLine.h"
#include "lib/HsMeas/HsSaveText.h"
#include "lib/HsMeas/HsSaveTmd.h"
#include "lib/base/HsCrc32.h"
#include "HsTest.h"
#include "HsTestAutoLine.h"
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
		double	dRate;			// サンプリングの周波数 [Hz]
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
		bool				bOutside;	// true:欠測の値を、有効範囲の外になりうる値(-999、非数)にする
		bool				bHead;		// true:先頭の塊も欠測
	};

	//---------------------------------------------------------------------------------------------------------------------
	//	目的:	密なデータと、同じ内容の疎なデータ
	//---------------------------------------------------------------------------------------------------------------------
	struct Pair
	{
		CHsDataMF	dense;
		CHsDataMF	sparse;
	};

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	密にするのを断る
	//-----------------------------------------------------------------------------------------------------------------
	class NoExpand : public IHsProgress
	{
	public:
		bool OnProgress(int64_t, int64_t) override				{ return true;	}
		bool OnExpand(int64_t nNow, int64_t nExpanded) override	{ m_bAsked = nNow < nExpanded; return false;	}
		bool	m_bAsked	= false;	// true:大きさを知らせて聞かれた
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
	//			p, n	: 内容と大きさ [byte]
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
	// [機能]	2つのデータの全チャンネル・全位置の値を、区間の読出しで調べる
	// [引数]	a, b	: データ
	//			nChunk	: 1回に読む点数。0 は全部
	// [戻値]	true:同じ
	// [備考]	範囲の外の位置と、遅れ補正のあり、なしを含む
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool Same(const CHsDataMF& a, const CHsDataMF& b, int64_t nChunk = 0)
	{
		if (a.GetChannels() != b.GetChannels() || a.GetAbsSteps() != b.GetAbsSteps() || a.GetSteps() != b.GetSteps()
			|| a.GetRate() != b.GetRate() || a.GetRateType() != b.GetRateType())
		{
			return false;
		}
		const int64_t		n		= a.GetAbsSteps();
		const int64_t		nBlock	= nChunk > 0 ? nChunk : n + 20;
		std::vector<double>	va(static_cast<size_t>(nBlock));
		std::vector<double>	vb(va.size());
		for (int ch = 0; ch < a.GetChannels(); ++ch)
		{
			if (std::strcmp(a.GetChannel(ch).GetTagName().GetData(), b.GetChannel(ch).GetTagName().GetData()) != 0
				|| a.GetDelaySteps(ch) != b.GetDelaySteps(ch))
			{
				std::printf("Same: tag or delay ch=%d\n", ch);
				return false;
			}
			for (const bool bCorrect : { false, true })
			{
				for (int64_t nTop = -10; nTop < n + 10; nTop += nBlock)
				{
					const int64_t	nCount	= std::min(nBlock, n + 10 - nTop);
					a.ReadValues(ch, nTop, nCount, va.data(), bCorrect);
					b.ReadValues(ch, nTop, nCount, vb.data(), bCorrect);
					if (std::memcmp(va.data(), vb.data(), static_cast<size_t>(nCount) * sizeof(double)) != 0)
					{
						std::printf("Same: ch=%d top=%lld correct=%d\n", ch, static_cast<long long>(nTop), bCorrect);
						return false;
					}
				}
			}
		}
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SamePoints
	// [機能]	2つのデータの全位置の値と有効判定を、1点ずつの読出しで調べる
	// [引数]	a, b	: データ
	// [戻値]	true:同じ
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool SamePoints(const CHsDataMF& a, const CHsDataMF& b)
	{
		for (int ch = 0; ch < a.GetChannels(); ++ch)
		{
			for (const bool bCorrect : { false, true })
			{
				for (int64_t p = -4; p < a.GetAbsSteps() + 4; ++p)
				{
					double		da	= 0.0;
					double		db	= 0.0;
					const bool	ba	= a.GetData(ch, p, da, bCorrect);
					const bool	bb	= b.GetData(ch, p, db, bCorrect);
					if (ba != bb || !SameBits(da, db) || !SameBits(a.GetData(ch, p, bCorrect), da))
					{
						std::printf("SamePoints: ch=%d p=%lld\n", ch, static_cast<long long>(p));
						return false;
					}
				}
			}
		}
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	IsBlankRow
	// [機能]	試験で欠測にする行かを返す
	// [引数]	r		: 行
	//			nRows	: 行数
	//			bHead	: true:先頭の塊も欠測
	// [戻値]	true:欠測にする
	// [備考]	塊1、2、4と最後の端数の塊を省けるようにし、塊1の手前の一部(省けない塊)も欠測の値にする
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool IsBlankRow(int64_t r, int64_t nRows, bool bHead)
	{
		const int64_t	c	= r / HS_SPARSE_ROWS;
		return c == 1 || c == 2 || c == 4 || (bHead && c == 0) || (r >= HS_SPARSE_ROWS - 100 && r < HS_SPARSE_ROWS)
			|| (c > 0 && c == (nRows - 1) / HS_SPARSE_ROWS && c != 3);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SetBlankValue
	// [機能]	欠測の1行の、1つのチャンネルの値を書く
	// [引数]	ch		: チャンネル(行の中の位置を持つ)
	//			pRow	: 行
	//			bOutside: true:有効範囲の外になりうる値にする
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void SetBlankValue(const CHsScaleData& ch, uint8_t* pRow, bool bOutside)
	{
		const int	nType	= ch.GetDataType();
		if (ch.IsBitData())
		{
			ch.SetValue(pRow, bOutside ? 1.0 : 0.0);
		}
		else if (nType == HS_TMD_TYPE_R32 || nType == HS_TMD_TYPE_R64)
		{
			ch.SetValue(pRow, bOutside ? std::numeric_limits<double>::quiet_NaN() : 25.0);
		}
		else
		{
			ch.SetValue(pRow, bOutside ? -999.0 : 25.0);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	RowStart
	// [機能]	定義の式のとおりに、行の始まる位置を求める
	// [引数]	spec	: グループ
	//			dTopHz	: 共通の時間軸の周波数
	//			nRow	: 行
	// [戻値]	位置
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int64_t RowStart(const Spec& spec, double dTopHz, int64_t nRow)
	{
		const double	dOffset	= static_cast<double>(spec.nOffset) * dTopHz / 1.0e9;
		const double	dRow	= static_cast<double>(nRow);
		return static_cast<int64_t>(std::floor(dOffset + (spec.dRate == dTopHz ? dRow : dRow * dTopHz / spec.dRate)
			+ 0.5 + 1.0e-6));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Build
	// [機能]	密なデータと、疎なデータを作る
	// [引数]	pair	: 出力先
	//			dir		: 作業用のフォルダー
	//			c		: 指定
	// [戻値]	true:成功
	// [備考]	チャンネルは HsTestMixed と同じ並び。グループが複数なら、単位(接点は組)ごとに順に割り当てる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool Build(Pair& pair, const fs::path& dir, const Case& c)
	{
		const int	nGroups	= static_cast<int>(c.aSpec.size());
		CHsDataMF	mixed;
		if (!HsTestMixed(mixed, dir, nGroups == 1 ? c.nSteps : 1, c.bDelay))
		{
			return false;
		}
		CHsArray<CHsByteArray>	aBlank;
		if (!aBlank.SetSize(nGroups))
		{
			return false;
		}
		if (nGroups == 1)
		{
			const int64_t	nStepSize	= mixed.GetRawSize() / c.nSteps;
			aBlank[0].SetSize(nStepSize);
			for (int i = 0; i < mixed.GetChannels(); ++i)
			{
				SetBlankValue(mixed.GetChannel(i), aBlank[0].GetData(), c.bOutside);
			}
			for (int64_t r = 0; r < c.nSteps; ++r)
			{
				if (IsBlankRow(r, c.nSteps, c.bHead))
				{
					std::memcpy(mixed.GetStepData(r), aBlank[0].GetData(), static_cast<size_t>(nStepSize));
				}
			}
			pair.dense = mixed;
		}
		else
		{
			CHsScaleDataArray	aCh;
			CHsIntArray			anGroup;
			for (int i = 0, nUnit = 0; i < mixed.GetChannels(); ++nUnit)
			{
				const int	nCount	= std::max(1, mixed.GetChannel(i).GetBitCount());
				for (int j = 0; j < nCount; ++j)
				{
					aCh.Add(mixed.GetChannel(i + j));
					anGroup.Add(nUnit % nGroups);
				}
				i += nCount;
			}
			CHsScaleDataArray	aOffset	= aCh;
			CHsDWordArray		adwStep;
			if (!CHsDataMF::MakeGroupOffsets(aOffset, anGroup, nGroups, adwStep))
			{
				return false;
			}
			double	dTopHz	= 0.0;
			for (const Spec& spec : c.aSpec)
			{
				dTopHz = std::max(dTopHz, spec.dRate);
			}
			CHsArray<HsDataGroupInput>	aInput;
			aInput.SetSize(nGroups);
			uint32_t	dwSeed	= 99;
			for (int g = 0; g < nGroups; ++g)
			{
				const Spec&	spec	= c.aSpec[g];
				int64_t		nRows	= static_cast<int64_t>(static_cast<double>(c.nSteps) * spec.dRate / dTopHz) - 2;
				while (RowStart(spec, dTopHz, nRows) < c.nSteps)
				{
					++nRows;
				}
				aBlank[g].SetSize(adwStep[g]);
				for (int i = 0; i < static_cast<int>(aOffset.GetSize()); ++i)
				{
					if (anGroup[i] == g)
					{
						SetBlankValue(aOffset[i], aBlank[g].GetData(), c.bOutside);
					}
				}
				HsDataGroupInput&	input	= aInput[g];
				input.dSmpRate		= spec.dRate;
				input.nRateType		= HS_TMD_TIME_SEC;
				input.nStartOffset	= spec.nOffset;
				input.nRows			= nRows;
				input.abData.SetSize(nRows * adwStep[g]);
				for (int64_t r = 0; r < nRows; ++r)
				{
					uint8_t*	pRow	= input.abData.GetData() + r * adwStep[g];
					if (IsBlankRow(r, nRows, c.bHead))
					{
						std::memcpy(pRow, aBlank[g].GetData(), adwStep[g]);
						continue;
					}
					for (int i = 0; i < static_cast<int>(aOffset.GetSize()); ++i)
					{
						if (anGroup[i] == g)
						{
							dwSeed = dwSeed * 1664525u + 1013904223u;
							const uint32_t	v	= dwSeed >> 8;
							aOffset[i].SetValue(pRow, aOffset[i].IsBitData() ? static_cast<double>(v & 1)
								: static_cast<double>(v % 2000) - 1000.0 + static_cast<double>(v % 7) / 7.0);
						}
					}
				}
			}
			HSS_TMD_HEADER	header	= mixed.GetFileHeader();
			header.cSmpRateType		= HS_TMD_TIME_SEC;
			if (pair.dense.AssignGroups(header, aCh, anGroup, aInput, c.nSteps) != EHsLoadResult::Ok)
			{
				return false;
			}
		}
		pair.sparse = pair.dense;
		for (int g = 0; g < nGroups; ++g)
		{
			if (!pair.sparse.MakeSparse(g, aBlank[g].GetData()))
			{
				return false;
			}
		}
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestRead
	// [機能]	読出し、密にする操作、間引きを調べる
	// [引数]	pair	: データ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestRead(const Pair& pair)
	{
		const CHsDataMF&	d	= pair.dense;
		const CHsDataMF&	s	= pair.sparse;
		HS_CHECK(s.IsSparse() && s.IsGrouped() && s.GetRawData() == nullptr && !d.IsSparse());
		HS_CHECK(s.GetRawSize() < d.GetRawSize() && s.GetDenseSize() == d.GetRawSize());
		HS_CHECK(SamePoints(s, d));
		for (const int64_t nChunk : { INT64_C(0), INT64_C(511), INT64_C(4097) })
		{
			HS_CHECK(Same(s, d, nChunk));
		}
		CHsDataMF	x	= s;
		NoExpand	no;
		HS_CHECK(x.AskMakeDense(&no) == EHsLoadResult::Canceled && no.m_bAsked && x.GetRawSize() == s.GetRawSize());
		HS_CHECK(x.MakeDense() == EHsLoadResult::Ok && !x.IsSparse() && x.IsGrouped() == d.IsGrouped());
		HS_CHECK(x.GetRawSize() == d.GetRawSize() && Same(x, d));
		if (!d.IsGrouped())
		{
			HS_CHECK(std::memcmp(x.GetRawData(), d.GetRawData(), static_cast<size_t>(d.GetRawSize())) == 0);
		}
		CHsDataMF	flat;
		CHsDataMF	ref;
		HS_CHECK(flat.AssignExpanded(s) == EHsLoadResult::Ok && ref.AssignExpanded(d) == EHsLoadResult::Ok);
		HS_CHECK(!flat.IsGrouped() && flat.GetRawSize() == ref.GetRawSize() && Same(flat, ref));
		// 間引き
		HS_CHECK(HsTestDecimateChannels(s));
		CHsDispLimit	limit;
		limit.m_bEnable		= true;
		limit.m_dThreshold	= 1.0;
		limit.m_strTag		= d.GetChannel(1).GetTagName();
		const int64_t	n		= d.GetSteps();
		bool			bSame	= true;
		for (int ch = 0; ch < d.GetChannels(); ++ch)
		{
			for (const int nColumns : { 1, 3, 17, 640, 3001 })
			{
				for (int nCase = 0; nCase < 4; ++nCase)
				{
					const int64_t	aRange[][2]	= { { 0, n }, { 4000, n - 3 }, { 4096, 12288 }, { 5000, 9000 } };
					for (const auto& r : aRange)
					{
						const int64_t				nEnd	= std::min<int64_t>(r[1], n);
						std::vector<HsPlotColumn>	a(nColumns);
						std::vector<HsPlotColumn>	b(nColumns);
						const CHsDispLimit*			pLimit	= (nCase & 1) != 0 ? &limit : nullptr;
						const bool					bOk		= HsDecimate(s, ch, r[0], nEnd, nColumns, a.data(), pLimit, (nCase & 2) != 0);
						bSame = bSame && bOk == HsDecimate(d, ch, r[0], nEnd, nColumns, b.data(), pLimit, (nCase & 2) != 0)
							&& std::memcmp(a.data(), b.data(), a.size() * sizeof(HsPlotColumn)) == 0;
					}
				}
			}
		}
		HS_CHECK(bSame);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestAnal
	// [機能]	統計、積算、2次元頻度、読み取り線の自動追加を調べる
	// [引数]	pair	: データ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestAnal(const Pair& pair)
	{
		const CHsDataMF&	d	= pair.dense;
		const CHsDataMF&	s	= pair.sparse;
		const int64_t		n	= d.GetAbsSteps();
		// 統計
		CHsStatSegmentArray	aSeg;
		aSeg.Add(HsStatSegment{ 0, n });
		aSeg.Add(HsStatSegment{ 4000, 9000 });
		aSeg.Add(HsStatSegment{ 5000, 100 });
		for (int64_t a = 0; a < n; a += 3000)
		{
			aSeg.Add(HsStatSegment{ a, std::min<int64_t>(3000, n - a) });
		}
		for (const bool bDelay : { false, true })
		{
			CHsStatResult	ra;
			CHsStatResult	rb;
			HS_CHECK(HsCalcStat(s, aSeg, bDelay, ra) == EHsAnalResult::Ok);
			HS_CHECK(HsCalcStat(d, aSeg, bDelay, rb) == EHsAnalResult::Ok);
			bool	bOk	= true;
			for (int64_t g = 0; g < aSeg.GetSize(); ++g)
			{
				for (int ch = 0; ch < d.GetChannels(); ++ch)
				{
					for (int k = 0; k < HS_STAT_KINDS; ++k)
					{
						bOk = bOk && SameBits(ra.GetValue(k, g, ch), rb.GetValue(k, g, ch));
					}
				}
				for (int k = 0; k < HS_STAT_CONDS; ++k)
				{
					bOk = bOk && SameBits(ra.GetCond(g, k), rb.GetCond(g, k));
				}
			}
			HS_CHECK(bOk);
		}
		// 積算
		CHsIntegralDataArray	idc;
		for (const char* psz : { "C0", "C1", "C3", "C4", "C7" })
		{
			CHsIntegralData	item;
			item.m_strName = item.m_strTag = psz;
			item.m_fMulVal = 1.0f;
			idc.Add(item);
		}
		idc.m_straStep.Add("total");
		idc.m_straStep.Add("part");
		idc.m_daPos.Add(5.0);
		idc.m_naPos.Add(5000);
		idc.m_naType.Add(0);
		idc.m_rngInfo.m_daRange[0] = static_cast<double>(n - 10);
		CHsInt64Array	aPos;
		aPos.Add(2);
		for (const bool bDelay : { false, true })
		{
			CHsIntegResult	a;
			CHsIntegResult	b;
			const EHsAnalResult	e	= HsCalcIntegrate(s, idc, aPos, bDelay, a);
			HS_CHECK(e == HsCalcIntegrate(d, idc, aPos, bDelay, b));
			bool	bOk	= e != EHsAnalResult::Ok || a.GetStepCount() == b.GetStepCount();
			for (int j = 0; bOk && e == EHsAnalResult::Ok && j < a.GetItemCount(); ++j)
			{
				for (int k = 0; k < a.GetStepCount(); ++k)
				{
					bOk = bOk && SameBits(a.GetValue(0, k, j), b.GetValue(0, k, j))
						&& SameBits(a.GetSum(0, k, j), b.GetSum(0, k, j));
				}
			}
			HS_CHECK(bOk);
		}
		// 2次元頻度
		for (const auto& [nX, nY] : { std::pair<int, int>{ 0, 1 }, { 1, 2 }, { 3, 7 }, { 7, 4 } })
		{
			HsHist2DAxis	x;
			HsHist2DAxis	y;
			x.nChannel	= nX;
			y.nChannel	= nY;
			x.dFrom = y.dFrom = -1000.0;
			x.dTo = y.dTo = 1000.0;
			x.dTick = y.dTick = 125.0;
			HsHist2DCalcBins(x);
			HsHist2DCalcBins(y);
			CHsHist2DResult	a;
			CHsHist2DResult	b;
			const EHsAnalResult	e	= HsCalcHist2D(s, x, y, 100, n - 100, a);
			HS_CHECK(e == HsCalcHist2D(d, x, y, 100, n - 100, b));
			bool	bOk	= a.GetRows() == b.GetRows() && a.GetColumns() == b.GetColumns();
			for (int r = 0; bOk && r < a.GetRows(); ++r)
			{
				for (int k = 0; k < a.GetColumns(); ++k)
				{
					bOk = bOk && a.GetCount(r, k) == b.GetCount(r, k);
				}
			}
			HS_CHECK(bOk);
		}
		// 読み取り線の自動追加
		for (const int ch : { 0, 1, 6, 10 })
		{
			for (const int nCond : { HS_AUTOLINE_CROSS, HS_AUTOLINE_ABOVE, HS_AUTOLINE_BELOW })
			{
				for (const bool bValue : { false, true })
				{
					HsAutoLineCond	cond;
					cond.nItem		= ch;
					cond.nCond		= nCond;
					cond.dThreshold	= 25.0;
					cond.dBand		= 0.5;
					cond.nContinue	= 2;
					cond.nSearchNum	= 2000;
					CHsReadLine	a;
					CHsReadLine	b;
					const auto	func	= bValue ? HsAutoLineSearchValue : HsAutoLineSearch;
					HS_CHECK(func(s, cond, 7, ch == 1, a, nullptr) == func(d, cond, 7, ch == 1, b, nullptr));
					bool	bOk	= a.GetSize() == b.GetSize();
					for (int64_t i = 0; bOk && i < a.GetSize(); ++i)
					{
						bOk = a.GetAt(i) == b.GetAt(i);
					}
					HS_CHECK(bOk);
				}
			}
		}
		// 欠測の前後。密と疎が同じで、素朴な手順とも同じ
		for (const int ch : { 0, 1, 6, 7, 10 })
		{
			for (int k = 0; k < 18; ++k)
			{
				HsAutoLineCond	cond;
				cond.nItem		= ch;
				cond.bMissing	= true;
				cond.nCond		= k % 3;
				cond.nMissing	= k / 3 % 3 == 0 ? 1 : (k / 3 % 3 == 1 ? 100 : 5000);
				cond.nSearchNum	= k % 5 == 4 ? 7 : 0;
				const int64_t	nFrom	= k / 9 == 0 ? 0 : (k % 2 == 0 ? 4096 + 13 : d.GetSteps() / 2);
				for (const bool bDelay : { false, true })
				{
					CHsReadLine	a;
					CHsReadLine	b;
					HS_CHECK(HsAutoLineSearchValue(s, cond, nFrom, bDelay, a) == EHsAutoLineResult::Ok);
					HS_CHECK(HsAutoLineSearchValue(d, cond, nFrom, bDelay, b) == EHsAutoLineResult::Ok);
					bool	bOk	= a.GetSize() == b.GetSize();
					for (int64_t i = 0; bOk && i < a.GetSize(); ++i)
					{
						bOk = a.GetAt(i) == b.GetAt(i);
					}
					HS_CHECK(bOk);
					HS_CHECK(HsTestSameMissing(s, cond, nFrom, bDelay));
				}
			}
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestCalc
	// [機能]	フィルターと計算式の、新しい出力と上書きを調べる
	// [引数]	pair	: データ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestCalc(const Pair& pair)
	{
		const CHsDataMF&	d		= pair.dense;
		const CHsDataMF&	s		= pair.sparse;
		const int64_t		nSteps	= d.GetSteps();
		// フィルター。新しい出力と、自分、ほかのチャンネルへの上書き
		for (int nType = 0; nType < 7; ++nType)
		{
			for (const int nTarget : { 0, 1, 7 })
			{
				const std::string	aOut[]	= { "F", "C" + std::to_string(nTarget), "C3" };
				const char* const	pszOut	= aOut[(nType + nTarget) % 3].c_str();
				HsFilterParam		param;
				param.eType		= static_cast<EHsFilterType>(nType);
				param.nChannel	= nTarget;
				param.nStart	= 5;
				param.nEnd		= nSteps - 7;
				param.nAvgCount	= 5;
				param.dValue1	= nType <= 4 ? 2.0 : 3.0;
				param.dValue2	= 9.0;
				CHsDataMF			x	= s;
				CHsDataMF			y	= d;
				const EHsAnalResult	e	= HsApplyFilter(x, param, pszOut);
				HS_CHECK(e == HsApplyFilter(y, param, pszOut));
				HS_CHECK(Same(x, y));
			}
		}
		// 上書きを断ると変えない
		{
			CHsDataMF		x	= s;
			NoExpand		no;
			HsFilterParam	param;
			param.nChannel	= 0;
			HS_CHECK(HsApplyFilter(x, param, "C1", &no) == EHsAnalResult::Canceled && no.m_bAsked && x.IsSparse());
			HS_CHECK(x.GetRawSize() == s.GetRawSize() && Same(x, d));
			CHsFormulaAnal	fa;
			fa.SetFormaula("C1=C0+1");
			no.m_bAsked = false;
			HS_CHECK(fa.CalcSingleData(x, 0, x.GetSteps(), &no) == EHsCalcResult::Canceled && no.m_bAsked);
			HS_CHECK(x.GetRawSize() == s.GetRawSize() && Same(x, d));
		}
		// 計算式
		for (const char* pszText : { "X=C0+C1", "X=C7*2+C3", "C1=C0+1", "C3=C3+C2", "C0=C1+C7", "X=C10+C4" })
		{
			for (const uint32_t dwStep : { 1u, 3u })
			{
				CHsDataMF	x	= s;
				CHsDataMF	y	= d;
				CHsFormulaAnal	fa;
				CHsFormulaAnal	fb;
				for (CHsFormulaAnal* p : { &fa, &fb })
				{
					if (pszText[0] == 'X')
					{
						p->AddOutput("X", "x", "", 0, 100, -1);
					}
					p->SetFormaula(pszText);
					p->SetStep(dwStep);
				}
				HS_CHECK(fa.CalcSingleData(x, 3, nSteps - 2) == fb.CalcSingleData(y, 3, nSteps - 2));
				HS_CHECK(Same(x, y));
			}
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestEdit
	// [機能]	編集と抽出の全操作を調べる
	// [引数]	pair	: データ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestEdit(const Pair& pair)
	{
		const CHsDataMF&	d	= pair.dense;
		const CHsDataMF&	s	= pair.sparse;
		const int64_t		n	= d.GetAbsSteps();
		const auto			Check	= [&](auto func, bool bCancel = true)
		{
			CHsDataMF	x	= s;
			CHsDataMF	y	= d;
			const auto	ex	= func(x, nullptr);
			const auto	ey	= func(y, nullptr);
			if (ex != ey || !Same(x, y))
			{
				return false;
			}
			if (bCancel && ex == EHsEditResult::Ok)
			{
				CHsDataMF	z	= s;
				NoExpand	no;
				return func(z, &no) == EHsEditResult::Canceled && no.m_bAsked && z.GetRawSize() == s.GetRawSize()
					&& Same(z, d);
			}
			return true;
		};
		HS_CHECK(Check([](CHsDataMF& m, IHsProgress* p) { return CHsDataEdit::ChangeFreq(m, 50.0f, p); }));
		HS_CHECK(Check([](CHsDataMF& m, IHsProgress* p) { return CHsDataEdit::AppendBlank(m, 100, p); }));
		HS_CHECK(Check([](CHsDataMF& m, IHsProgress* p) { return CHsDataEdit::DeleteRange(m, 100, 9000, p); }));
		HS_CHECK(Check([&](CHsDataMF& m, IHsProgress* p) { return CHsDataEdit::DeleteRange(m, n / 2, n - 1, p); }));
		HS_CHECK(Check([](CHsDataMF& m, IHsProgress* p) { return CHsDataEdit::RemoveNoData(m, 1, 0.0, nullptr, p); }));
		HS_CHECK(Check([](CHsDataMF& m, IHsProgress* p) { return CHsDataEdit::Append(m, CHsDataMF(m), 0, p); }));
		HS_CHECK(Check([](CHsDataMF& m, IHsProgress*)
			{ return CHsDataEdit::InsertChannels(m, 2, HS_TMD_TYPE_R32, 2); }, false));
		CHsIntArray	anChannel;
		anChannel.Add(0);
		anChannel.Add(1);
		HS_CHECK(Check([&](CHsDataMF& m, IHsProgress* p) { return CHsDataEdit::ChangeToReal(m, anChannel, p); }));
		CHsDataMF	add	= d;
		for (int i = 0; i < add.GetChannels(); ++i)
		{
			add.SetChannelText(i, EHsChannelText::TagName, ("N" + std::to_string(i)).c_str());
		}
		HS_CHECK(Check([&](CHsDataMF& m, IHsProgress* p)
			{ return CHsDataEdit::Marge(m, add, 0, 100, p, true).eResult; }));
		// 抽出
		CHsScaleDataArray	aCh;
		for (int ch = d.GetChannels() - 1; ch >= 0; --ch)
		{
			aCh.Add(d.GetChannel(ch));
		}
		CHsDataMF		p;
		CHsDataMF		q;
		CHsStringArray	aMissing;
		NoExpand		no;
		HS_CHECK(HsPickupWillExpand(s, aCh));
		HS_CHECK(HsPickupData(s, aCh, p, aMissing, &no) == EHsPickupResult::Canceled && no.m_bAsked);
		HS_CHECK(HsPickupData(s, aCh, p, aMissing) == EHsPickupResult::Ok);
		HS_CHECK(HsPickupData(d, aCh, q, aMissing) == EHsPickupResult::Ok);
		HS_CHECK(Same(p, q) && !p.IsSparse());
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestSave
	// [機能]	テキスト保存と、TMD の保存と読み直しを調べる
	// [引数]	pair	: データ
	//			dir		: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestSave(const Pair& pair, const fs::path& dir)
	{
		CHsDataMF		d	= pair.dense;
		CHsDataMF		s	= pair.sparse;
		const int64_t	n	= d.GetAbsSteps();
		const fs::path	a	= dir / "a.dat";
		const fs::path	b	= dir / "b.dat";
		// テキスト
		HsTextSaveOption	text;
		text.nStart	= 3000;
		text.nEnd	= std::min<int64_t>(n, 9000);
		for (const int64_t nStep : { INT64_C(1), INT64_C(7) })
		{
			text.nStep = nStep;
			HS_CHECK(HsSaveText(s, Path(a).c_str(), text) == EHsSaveResult::Ok);
			HS_CHECK(HsSaveText(d, Path(b).c_str(), text) == EHsSaveResult::Ok);
			HS_CHECK(ReadAll(a) == ReadAll(b));
		}
		// TMD。始まりが塊の途中、欠測の塊だけの範囲、間引き、ほかの形式、一部のチャンネル
		const auto	Check	= [&](int nCompress, int64_t nStart, int64_t nEnd, int64_t nStep)
		{
			HsTmdSaveOption	option;
			option.nCompress	= nCompress;
			option.nStart		= nStart;
			option.nEnd			= nEnd;
			option.nStep		= nStep;
			CHsDataMF	x;
			CHsDataMF	y;
			return HsSaveTmd(s, Path(a).c_str(), option) == EHsSaveResult::Ok && x.Load(Path(a).c_str()) == EHsLoadResult::Ok
				&& HsSaveTmd(d, Path(b).c_str(), option) == EHsSaveResult::Ok && y.Load(Path(b).c_str()) == EHsLoadResult::Ok
				&& !y.IsSparse() && Same(x, y);
		};
		for (const auto& [nStart, nEnd] : { std::pair<int64_t, int64_t>{ 0, 0 }, { 5000, 25001 }, { 4096, 12288 },
			{ 4100, 8000 }, { 100, 4200 }, { 8192, 0 }, { 12000, 13000 } })
		{
			HS_CHECK(Check(HS_TMD_COMPRESS_BLOSC2, nStart, nEnd, 1));
		}
		HS_CHECK(Check(HS_TMD_COMPRESS_BLOSC2, 0, 0, 2));
		HS_CHECK(Check(HS_TMD_COMPRESS_NONE, 0, 0, 1));
		for (int i = 1; i < s.GetChannels(); i += 2)
		{
			s.SetChannelSave(i, false);
			d.SetChannelSave(i, false);
		}
		HS_CHECK(Check(HS_TMD_COMPRESS_BLOSC2, 0, 0, 1));
		// 全部を保存すると疎なまま読める
		s = pair.sparse;
		HsTmdSaveOption	option;
		option.nCompress = HS_TMD_COMPRESS_BLOSC2;
		CHsDataMF	x;
		CHsDataMF	y;
		HS_CHECK(HsSaveTmd(s, Path(a).c_str(), option) == EHsSaveResult::Ok && x.Load(Path(a).c_str()) == EHsLoadResult::Ok);
		HS_CHECK(x.IsSparse() && x.GetRawSize() == s.GetRawSize() && SamePoints(x, pair.dense));
		HS_CHECK(HsSaveTmd(x, Path(b).c_str(), option) == EHsSaveResult::Ok && y.Load(Path(b).c_str()) == EHsLoadResult::Ok);
		HS_CHECK(y.IsSparse() && Same(y, pair.dense));
		const std::vector<uint8_t>	image	= ReadAll(a);
		// 壊れた疎の表。CRC は作り直す
		const size_t			nTop	= sizeof(HSS_TMD3_HEADER) + s.GetChannels() * sizeof(HSS_TMD3_CHANNEL);
		HSS_TMD_BLOCK_HEADER	header;
		HS_CHECK(image.size() > nTop + sizeof(header));
		std::memcpy(&header, image.data() + nTop, sizeof(header));
		HS_CHECK(header.wVersion == 2 && header.qwSparseSize > 0);
		const size_t	nGroupTop	= nTop + sizeof(header);
		const size_t	nSparseTop	= nGroupTop + header.dwGroups * sizeof(HSS_TMD_BLOCK_GROUP)
			+ header.dwColumns * sizeof(HSS_TMD_BLOCK_COLUMN);
		const size_t	nLead		= nSparseTop + static_cast<size_t>(header.qwSparseSize)
			+ header.dwIndexCount * sizeof(HSS_TMD_BLOCK_INDEX) - nTop;
		const auto	Patch	= [&](size_t nPos, const void* p, size_t nSize)
		{
			std::vector<uint8_t>	bad	= image;
			std::memcpy(bad.data() + nPos, p, nSize);
			std::memset(bad.data() + nTop + offsetof(HSS_TMD_BLOCK_HEADER, dwCrc32), 0, 4);
			const uint32_t	dwCrc	= HsCrc32(bad.data() + nTop, static_cast<int64_t>(nLead));
			std::memcpy(bad.data() + nTop + offsetof(HSS_TMD_BLOCK_HEADER, dwCrc32), &dwCrc, 4);
			WriteAll(b, bad.data(), bad.size());
			CHsDataMF	t;
			return t.Load(Path(b).c_str());
		};
		HSS_TMD_BLOCK_GROUP	group;
		std::memcpy(&group, image.data() + nGroupTop, sizeof(group));
		HS_CHECK(group.ucSparse == 1 && group.dwChunks > 0);
		const uint8_t	ucBits	= image[nSparseTop];
		for (const uint8_t v : { static_cast<uint8_t>(0), static_cast<uint8_t>(ucBits ^ 1), static_cast<uint8_t>(ucBits ^ 2),
			static_cast<uint8_t>(0xff) })
		{
			HS_CHECK(v == ucBits || Patch(nSparseTop, &v, 1) == EHsLoadResult::Corrupt);
		}
		for (const uint32_t v : { 0u, group.dwChunks + 1, group.dwChunks - 1, 0xffffffffu })
		{
			HS_CHECK(Patch(nGroupTop + offsetof(HSS_TMD_BLOCK_GROUP, dwChunks), &v, 4) == EHsLoadResult::Corrupt);
		}
		for (const uint64_t v : { UINT64_C(0), UINT64_C(1), header.qwSparseSize - 1, header.qwSparseSize + 1,
			UINT64_C(1) << 40, UINT64_MAX })
		{
			HS_CHECK(Patch(nTop + offsetof(HSS_TMD_BLOCK_HEADER, qwSparseSize), &v, 8) != EHsLoadResult::Ok);
		}
		for (const uint64_t v : { UINT64_C(1), group.qwSteps * 8, UINT64_C(1) << 40, UINT64_C(1) << 62, UINT64_MAX })
		{
			HS_CHECK(Patch(nGroupTop + offsetof(HSS_TMD_BLOCK_GROUP, qwSteps), &v, 8) != EHsLoadResult::Ok);
		}
		const uint8_t	ucZero	= 0;
		HS_CHECK(Patch(nGroupTop + offsetof(HSS_TMD_BLOCK_GROUP, ucSparse), &ucZero, 1) != EHsLoadResult::Ok);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestTruncated
	// [機能]	途中で切れた疎なファイルは、読めた位置の値が同じになることを調べる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	行ブロックが複数になる長さにする
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestTruncated(const fs::path& dir)
	{
		for (const Case& c : { Case{ { { 100, 0 } }, 300'000, false, false, false },
			Case{ { { 100, 0 }, { 40, 0 } }, 300'000, false, false, false } })
		{
			Pair	pair;
			HS_CHECK(Build(pair, dir, c));
			const fs::path	a	= dir / "a.dat";
			const fs::path	b	= dir / "b.dat";
			HsTmdSaveOption	option;
			option.nCompress = HS_TMD_COMPRESS_BLOSC2;
			HS_CHECK(HsSaveTmd(pair.sparse, Path(a).c_str(), option) == EHsSaveResult::Ok);
			const std::vector<uint8_t>	image	= ReadAll(a);
			int							nRead	= 0;
			for (const size_t nPercent : { 99, 90, 75, 60, 40, 20 })
			{
				WriteAll(b, image.data(), image.size() * nPercent / 100);
				CHsDataMF	t;
				if (t.Load(Path(b).c_str()) != EHsLoadResult::Ok)
				{
					continue;
				}
				++nRead;
				const int64_t	n	= t.GetAbsSteps();
				HS_CHECK(t.IsTruncated() && n > 0 && n < c.nSteps);
				bool	bOk	= true;
				for (int ch = 0; ch < t.GetChannels(); ++ch)
				{
					std::vector<double>	x(static_cast<size_t>(n));
					std::vector<double>	y(x.size());
					t.ReadValues(ch, 0, n, x.data(), false);
					pair.dense.ReadValues(ch, 0, n, y.data(), false);
					bOk = bOk && std::memcmp(x.data(), y.data(), x.size() * sizeof(double)) == 0;
				}
				HS_CHECK(bOk);
			}
			HS_CHECK(nRead > 0);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestImage
	// [機能]	プラグインが返す、疎なグループのイメージを調べる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	グループ1つ。塊は、先頭と最後(端数)だけを持つ
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestImage(const fs::path& dir)
	{
		CHsDataMF	base;
		HS_CHECK(HsTestLoadU16(base, dir, { HsTestInfo("A") }, std::vector<uint16_t>(1, 0)));
		const int64_t				nRows	= 30'000;
		const int64_t				nStored	= HS_SPARSE_ROWS + nRows % HS_SPARSE_ROWS;
		CHsArray<HsTmdImageGroup>	aGroup;
		aGroup.SetSize(1);
		HsTmdImageGroup&	group	= aGroup[0];
		group.dSmpRate		= 100.0;
		group.nRateType		= HS_TMD_TIME_SEC;
		group.nRows			= nRows;
		group.dwColumns		= 1;
		group.dwStepSize	= 2;
		group.abHeld.SetSize(8);
		group.abHeld[0]		= 1;
		group.abHeld[7]		= 1;
		group.abBlank.SetSize(2);
		group.abBlank[0]	= 7;
		CHsByteArray	abWidth;
		CHsDWordArray	adwChannel;
		abWidth.Add(2);
		adwChannel.Add(0);
		CHsTmdImage		image;
		HSS_TMD_HEADER	header	= base.GetFileHeader();
		header.fSmpRate		= 100.0f;
		header.cSmpRateType	= HS_TMD_TIME_SEC;
		HS_CHECK(image.Create(header, 1) && image.SetChannel(0, HsTestInfo("A")));
		uint8_t*	pData	= image.AddGroups(aGroup, abWidth, adwChannel);
		HS_CHECK(pData != nullptr);
		if (!pData)
		{
			return;
		}
		for (int64_t i = 0; i < nStored; ++i)
		{
			const uint16_t	v	= static_cast<uint16_t>(i % 1000 + 10);
			std::memcpy(pData + i * 2, &v, sizeof(v));
		}
		header				= image.GetHeader();
		header.nType		= HS_TMD_COMPRESS_GROUPS;
		header.dwStepSize	= 2;
		header.dwStepNum	= static_cast<uint32_t>(nRows);
		image.SetHeader(header);
		CHsDataMF	mf;
		HS_CHECK(mf.LoadImage(image.GetData(), image.GetSize(), "a") == EHsLoadResult::Ok);
		HS_CHECK(mf.IsSparse() && mf.GetAbsSteps() == nRows && mf.GetRawSize() < nRows * 2);
		if (mf.GetAbsSteps() != nRows)
		{
			return;
		}
		bool	bOk	= true;
		for (int64_t p = 0; p < nRows; ++p)
		{
			const int64_t	c		= p / HS_SPARSE_ROWS;
			const int64_t	nRow	= c == 0 ? p : p - 6 * HS_SPARSE_ROWS;
			bOk = bOk && mf.GetData(0, p, false) == (c > 0 && c < 7 ? 7.0 : static_cast<double>(nRow % 1000 + 10));
		}
		HS_CHECK(bOk);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	main
// [機能]	全部の試験を行う
// [引数]	なし
// [戻値]	失敗があれば 1
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// 引数に 0 ～ 3 を付けると、その番号のデータだけを調べる(ctest で並列に走らせるため)。なければ全部
int main(int argc, char* argv[])
{
	const int		nPart	= argc > 1 ? std::atoi(argv[1]) : -1;
	const fs::path	dir	= fs::temp_directory_path() / HsTestTempName(u8"hs_sparse_test_");
	std::error_code	ec;
	fs::create_directories(dir, ec);
	const Case	aCase[]	= {
		{ { { 100, 0 } }, 30'000, false, false, false },
		{ { { 100, 0 } }, 20'480, true, true, false },
		{ { { 100, 0 }, { 40, -3'300'000 } }, 33'333, false, true, true },
		{ { { 100, -5'000'000 }, { 100, 0 }, { 33, 0 } }, 25'000, true, false, false },
	};
	const int	nCases	= static_cast<int>(std::size(aCase));
	HS_CHECK(nPart < nCases);
	for (int i = 0; i < nCases; ++i)
	{
		if (nPart >= 0 && i != nPart)
		{
			continue;
		}
		Pair	pair;
		HS_CHECK(Build(pair, dir, aCase[i]));
		TestRead(pair);
		TestAnal(pair);
		TestCalc(pair);
		TestEdit(pair);
		TestSave(pair, dir);
	}
	if (nPart <= 0)
	{
		TestTruncated(dir);
		TestImage(dir);
	}
	fs::remove_all(dir, ec);
	std::printf("%d checks, %d failed\n", g_nHsTestCount, g_nHsTestFail);
	return g_nHsTestFail == 0 ? 0 : 1;
}
