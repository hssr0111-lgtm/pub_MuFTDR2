//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	test_event.cpp
//	目的		:	イベント一覧の試験。区間の決め方、値、表の文字列、文書の扱い。合成したデータだけを使う
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <initializer_list>
#include <limits>
#include <set>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "core/HsAutoLine.h"
#include "core/HsEventList.h"
#include "core/HsStatAnal.h"
#include "doc/MuFTDRDoc.h"
#include "import/HsSeismicCalc.h"
#include "lib/HsMeas/HsSaveTmd.h"
#include "lib/HsMeas/HsValueText.h"
#include "HsTest.h"
#include "HsTestTmd.h"

namespace
{
	namespace fs = std::filesystem;

	const double	NaN	= std::numeric_limits<double>::quiet_NaN();

	fs::path	s_dir;		// 作業用のフォルダー

	using Ranges	= std::vector<std::pair<int64_t, int64_t>>;	// 区間の開始と点数

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Utf8
	// [機能]	パスを UTF-8 の文字列にする
	// [引数]	path	: パス
	// [戻値]	UTF-8 の文字列
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string Utf8(const fs::path& path)
	{
		const std::u8string	str	= path.u8string();
		return std::string(str.begin(), str.end());
	}

	// 実数のチャンネル情報。有効な値は非数でないもの
	CHsScaleData RealChannel(const char* pszTag, float fDelay = 0.0f)
	{
		HSS_TMD_DATAINFO	info	= HsTestInfo(pszTag);
		info.cDataType	= static_cast<int8_t>(HS_TMD_TYPE_R64);
		info.fMinLimit	= -1.0e30f;
		info.fMaxLimit	= 1.0e30f;
		info.fDelay		= fDelay;
		info.cDigit		= 2;
		return CHsScaleData(info, false);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Make
	// [機能]	10Hz の実数のデータを作る
	// [引数]	mf		: 作る先
	//			aCh		: チャンネル
	//			aValue	: チャンネルごとの値。長さは全部同じ
	// [戻値]	true:成功
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool Make(CHsDataMF& mf, const std::vector<CHsScaleData>& aCh, const std::vector<std::vector<double>>& aValue)
	{
		const int64_t	nSteps	= static_cast<int64_t>(aValue[0].size());
		CHsDataMF		base;
		if (!HsTestLoadU16(base, s_dir, { HsTestInfo("A") }, std::vector<uint16_t>(static_cast<size_t>(nSteps), 0)))
		{
			return false;
		}
		CHsScaleDataArray	channels;
		for (const CHsScaleData& channel : aCh)
		{
			channels.Add(channel);
		}
		if (mf.AssignBlank(base, channels) != EHsLoadResult::Ok)
		{
			return false;
		}
		for (int x = 0; x < static_cast<int>(aValue.size()); ++x)
		{
			for (int64_t y = 0; y < nSteps; ++y)
			{
				mf.SetData(x, y, aValue[x][static_cast<size_t>(y)], false);
			}
		}
		return true;
	}

	// 読み取り線の位置の配列
	CHsInt64Array Lines(std::initializer_list<int64_t> an)
	{
		CHsInt64Array	a;
		for (const int64_t n : an)
		{
			a.Add(n);
		}
		return a;
	}

	HsEventCond Cond(EHsEventKind eKind, int nChannel = 0, int nMissing = 1, int64_t nMinLength = 1)
	{
		return HsEventCond{ eKind, nChannel, nMissing, nMinLength };
	}

	Ranges RangesOf(const CHsEventResult& result)
	{
		Ranges	a;
		for (int64_t i = 0; i < result.aEvent.GetSize(); ++i)
		{
			a.emplace_back(result.aEvent[i].nStart, result.aEvent[i].nLength);
		}
		return a;
	}

	bool SameResult(const CHsEventResult& a, const CHsEventResult& b)
	{
		if (a.aEvent.GetSize() != b.aEvent.GetSize() || a.bTruncated != b.bTruncated)
		{
			return false;
		}
		for (int64_t i = 0; i < a.aEvent.GetSize(); ++i)
		{
			const HsEvent&	x	= a.aEvent[i];
			const HsEvent&	y	= b.aEvent[i];
			if (x.nStart != y.nStart || x.nLength != y.nLength || x.bValue != y.bValue || x.nStation != y.nStation
				|| (x.bValue && (x.dMin != y.dMin || x.dMax != y.dMax || x.dPeak != y.dPeak || x.nPeakPos != y.nPeakPos))
				|| (x.nStation >= 0 && x.dIntensity != y.dIntensity))
			{
				std::printf("  differ at %lld\n", static_cast<long long>(i));
				return false;
			}
		}
		return true;
	}

	// 区間の最大と最小が、統計の結果と同じかを調べる
	bool SameStat(const CHsDataMF& data, int nCh, bool bDelay, const CHsEventResult& result)
	{
		CHsStatSegmentArray	aSegment;
		for (int64_t i = 0; i < result.aEvent.GetSize(); ++i)
		{
			aSegment.Add(HsStatSegment{ result.aEvent[i].nStart, result.aEvent[i].nLength });
		}
		CHsStatResult	stat;
		if (aSegment.IsEmpty() || HsCalcStat(data, aSegment, bDelay, stat) != EHsAnalResult::Ok)
		{
			return false;
		}
		for (int64_t i = 0; i < result.aEvent.GetSize(); ++i)
		{
			const HsEvent&	event	= result.aEvent[i];
			const double	dMin	= stat.GetValue(HS_STAT_MIN, i, nCh);
			const double	dMax	= stat.GetValue(HS_STAT_MAX, i, nCh);
			const bool		bValue	= dMin <= dMax;		// 値がなければ、最小は最大より大きいまま
			if (event.bValue != bValue || (bValue && (event.dMin != dMin || event.dMax != dMax
				|| event.dPeak != std::max(std::fabs(dMin), std::fabs(dMax)))))
			{
				std::printf("  stat differs at %lld ch=%d\n", static_cast<long long>(i), nCh);
				return false;
			}
		}
		return true;
	}

	// 欠測の区切りが、読み取り線の自動追加(指定値の欠測)の位置と合うかを調べる。bEnd は終わりの位置も比べる
	bool SameAutoLine(const CHsDataMF& data, int nCh, int nMissing, bool bDelay, const CHsEventResult& result, bool bEnd)
	{
		HsAutoLineCond	cond;
		cond.nItem		= nCh;
		cond.bMissing	= true;
		cond.nMissing	= nMissing;
		cond.nCond		= HS_AUTOLINE_CROSS;
		CHsReadLine	lines;
		if (HsAutoLineSearchValue(data, cond, 0, bDelay, lines) != EHsAutoLineResult::Ok)
		{
			return false;
		}
		std::set<int64_t>	aLine;
		for (int64_t i = 0; i < lines.GetSize(); ++i)
		{
			aLine.insert(lines.GetAt(i));
		}
		std::set<int64_t>	aEvent;
		for (const auto& [nStart, nLength] : RangesOf(result))
		{
			aEvent.insert(nStart);
			if (bEnd)
			{
				aEvent.insert(nStart + nLength - 1);
			}
		}
		return bEnd ? aLine == aEvent : std::includes(aLine.begin(), aLine.end(), aEvent.begin(), aEvent.end());
	}

	CHsEventResult Find(const CHsDataMF& data, const HsEventCond& cond, const CHsInt64Array& aLine = CHsInt64Array(),
		bool bDelay = true, int nThreads = 0, int64_t nMax = HS_EVENT_MAX)
	{
		CHsEventResult	result;
		HS_CHECK(HsFindEvents(data, cond, aLine, bDelay, result, nullptr, nThreads, nMax) == EHsAnalResult::Ok);
		return result;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestRanges
	// [機能]	区間の決め方を調べる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestRanges()
	{
		// 位置     0    1  2  3    4  5  6    7    8    9  10 11 12
		const std::vector<double>	v	= { NaN, 1, 2, NaN, 3, 4, NaN, NaN, NaN, 5, -9, 7, NaN };
		CHsDataMF	data;
		HS_CHECK(Make(data, { RealChannel("V") }, { v }));
		// 欠測の長さ-------------------------------------------------------------------------------
		HS_CHECK((RangesOf(Find(data, Cond(EHsEventKind::Missing))) == Ranges{ { 1, 2 }, { 4, 2 }, { 9, 3 } }));
		HS_CHECK((RangesOf(Find(data, Cond(EHsEventKind::Missing, 0, 2))) == Ranges{ { 1, 5 }, { 9, 3 } }));
		HS_CHECK((RangesOf(Find(data, Cond(EHsEventKind::Missing, 0, 4))) == Ranges{ { 1, 11 } }));
		// 最小の長さ
		HS_CHECK((RangesOf(Find(data, Cond(EHsEventKind::Missing, 0, 1, 3))) == Ranges{ { 9, 3 } }));
		for (const int nMissing : { 1, 2, 4 })
		{
			HS_CHECK(SameAutoLine(data, 0, nMissing, true, Find(data, Cond(EHsEventKind::Missing, 0, nMissing)), true));
		}
		// 値
		const CHsEventResult	all	= Find(data, Cond(EHsEventKind::Missing, 0, 4));
		HS_CHECK(all.aEvent[0].bValue && all.aEvent[0].dMin == -9 && all.aEvent[0].dMax == 7 && all.aEvent[0].dPeak == 9
			&& all.aEvent[0].nPeakPos == 10 && all.astrStation.IsEmpty() && all.aEvent[0].nStation == -1);
		// 読み取り線から次の線---------------------------------------------------------------------
		const CHsInt64Array	aLine	= Lines({ 9, 2, 6, 6, 100 });
		HS_CHECK((RangesOf(Find(data, Cond(EHsEventKind::FromLine), aLine)) == Ranges{ { 2, 4 }, { 6, 3 }, { 9, 4 } }));
		HS_CHECK((RangesOf(Find(data, Cond(EHsEventKind::FromLine, 0, 1, 4), aLine)) == Ranges{ { 2, 4 }, { 9, 4 } }));
		HS_CHECK((RangesOf(Find(data, Cond(EHsEventKind::FromLine), Lines({ 11 }))) == Ranges{ { 11, 2 } }));
		HS_CHECK(Find(data, Cond(EHsEventKind::FromLine)).aEvent.IsEmpty());
		// 値のない区間
		const CHsEventResult	none	= Find(data, Cond(EHsEventKind::FromLine), Lines({ 6, 9 }));
		HS_CHECK(none.aEvent.GetSize() == 2 && !none.aEvent[0].bValue && none.aEvent[1].bValue);
		// 読み取り線の組。余った線は使わない-------------------------------------------------------
		HS_CHECK((RangesOf(Find(data, Cond(EHsEventKind::LinePair), Lines({ 10, 1, 4, 5, 11 })))
			== Ranges{ { 1, 3 }, { 5, 5 } }));
		HS_CHECK(Find(data, Cond(EHsEventKind::LinePair), Lines({ 3 })).aEvent.IsEmpty());
		// 上限-------------------------------------------------------------------------------------
		for (const EHsEventKind eKind : { EHsEventKind::Missing, EHsEventKind::FromLine, EHsEventKind::LinePair })
		{
			const CHsInt64Array		aMany	= Lines({ 0, 1, 2, 3, 4, 5, 6, 7 });
			const CHsEventResult	cut		= Find(data, Cond(eKind), aMany, true, 0, 2);
			const CHsEventResult	full	= Find(data, Cond(eKind), aMany);
			HS_CHECK(cut.aEvent.GetSize() == 2 && cut.bTruncated && !full.bTruncated);
			HS_CHECK(cut.aEvent[1].nStart == full.aEvent[1].nStart && cut.aEvent[1].bValue == full.aEvent[1].bValue);
			HS_CHECK(!Find(data, Cond(eKind), aMany, true, 0, full.aEvent.GetSize()).bTruncated);
		}
		// 使えない指定
		CHsEventResult	result;
		HS_CHECK(HsFindEvents(data, Cond(EHsEventKind::Missing, 1), aLine, true, result) == EHsAnalResult::BadArgument);
		HS_CHECK(HsFindEvents(CHsDataMF(), Cond(EHsEventKind::Missing), aLine, true, result) == EHsAnalResult::NoData);
		HS_CHECK(!result.bDone);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestDelay
	// [機能]	遅れ時間の補正が、統計と同じになることを調べる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestDelay()
	{
		std::vector<std::vector<double>>	a(3, std::vector<double>(400));
		for (int x = 0; x < 3; ++x)
		{
			for (int y = 0; y < 400; ++y)
			{
				a[x][y] = (y + x) % 37 < 3 ? NaN : std::sin(y * 0.31 + x) * (100 + (y * 7 + x) % 53);
			}
		}
		CHsDataMF	data;
		HS_CHECK(Make(data, { RealChannel("A"), RealChannel("B", 0.7f), RealChannel("C", -0.5f) }, a));
		HS_CHECK(data.GetDelaySteps(1) > 0 && data.GetDelaySteps(2) < 0 && data.GetSteps() < data.GetAbsSteps());
		const CHsInt64Array	aLine	= Lines({ 0, 13, 14, 100, 250, 390 });
		for (const bool bDelay : { false, true })
		{
			for (int nCh = 0; nCh < 3; ++nCh)
			{
				for (const EHsEventKind eKind : { EHsEventKind::Missing, EHsEventKind::FromLine, EHsEventKind::LinePair })
				{
					const CHsEventResult	result	= Find(data, Cond(eKind, nCh), aLine, bDelay);
					HS_CHECK(SameStat(data, nCh, bDelay, result));
					// 最大の振幅の位置の値
					for (int64_t i = 0; i < result.aEvent.GetSize(); ++i)
					{
						const HsEvent&	event	= result.aEvent[i];
						HS_CHECK(!event.bValue || std::fabs(data.GetData(nCh, event.nPeakPos, bDelay)) == event.dPeak);
					}
					if (eKind == EHsEventKind::Missing)
					{
						HS_CHECK(SameAutoLine(data, nCh, 1, bDelay, result, true));
					}
				}
			}
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MakeGrouped
	// [機能]	100Hz と 40Hz のチャンネルを持ち、欠測の塊のあるデータを作る
	// [引数]	data	: 作る先
	//			aBlank	: グループごとの欠測の行
	//			bDelay	: true:遅れのあるチャンネルにする
	// [戻値]	true:成功
	// [備考]	チャンネル 0:A(100Hz)、1:S1_INT(40Hz)、2:B(40Hz)
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool MakeGrouped(CHsDataMF& data, CHsArray<CHsByteArray>& aBlank, bool bDelay)
	{
		constexpr int64_t	STEPS	= 60000;
		CHsDataMF			base;
		if (!Make(base, { RealChannel("A") }, { std::vector<double>(1, 0.0) }))
		{
			return false;
		}
		CHsScaleDataArray	aCh;
		aCh.Add(RealChannel("A", bDelay ? 0.03f : 0.0f));
		aCh.Add(RealChannel("S1_INT"));
		aCh.Add(RealChannel("B", bDelay ? 0.1f : 0.0f));
		CHsIntArray	anGroup;
		anGroup.Add(0);
		anGroup.Add(1);
		anGroup.Add(1);
		CHsScaleDataArray	aOffset	= aCh;
		CHsDWordArray		adwStep;
		if (!CHsDataMF::MakeGroupOffsets(aOffset, anGroup, 2, adwStep))
		{
			return false;
		}
		CHsArray<HsDataGroupInput>	aInput;
		aInput.SetSize(2);
		aBlank.SetSize(2);
		for (int g = 0; g < 2; ++g)
		{
			HsDataGroupInput&	input	= aInput[g];
			input.dSmpRate	= g == 0 ? 100.0 : 40.0;
			input.nRateType	= HS_TMD_TIME_SEC;
			input.nRows		= g == 0 ? STEPS : STEPS * 2 / 5 + 1;
			input.abData.SetSize(input.nRows * adwStep[g]);
			aBlank[g].SetSize(adwStep[g]);
			for (int x = 0; x < 3; ++x)
			{
				if (anGroup[x] == g)
				{
					aOffset[x].SetValue(aBlank[g].GetData(), NaN);
				}
			}
			for (int64_t r = 0; r < input.nRows; ++r)
			{
				uint8_t*	pRow	= input.abData.GetData() + r * adwStep[g];
				const bool	bBlank	= (r / HS_SPARSE_ROWS) % 3 == 1 || r % 911 < 5;
				for (int x = 0; x < 3; ++x)
				{
					if (anGroup[x] == g)
					{
						aOffset[x].SetValue(pRow, bBlank ? NaN : std::sin(static_cast<double>(r) * 0.01 + x) * (10 + r % 101));
					}
				}
			}
		}
		HSS_TMD_HEADER	header	= base.GetFileHeader();
		header.cSmpRateType		= HS_TMD_TIME_SEC;
		return data.AssignGroups(header, aCh, anGroup, aInput, STEPS) == EHsLoadResult::Ok;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestGroups
	// [機能]	周波数の違うチャンネルと、省いた欠測を調べる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestGroups()
	{
		for (const bool bDelay : { false, true })
		{
			CHsDataMF				dense;
			CHsArray<CHsByteArray>	aBlank;
			HS_CHECK(MakeGrouped(dense, aBlank, bDelay));
			CHsDataMF	sparse	= dense;
			HS_CHECK(sparse.MakeSparse(0, aBlank[0].GetData()) && sparse.MakeSparse(1, aBlank[1].GetData())
				&& sparse.IsSparse());
			const CHsInt64Array	aLine	= Lines({ 3, 1001, 9000, 9001, 20000, 45001 });
			for (int nCh = 0; nCh < 3; ++nCh)
			{
				for (const EHsEventKind eKind : { EHsEventKind::Missing, EHsEventKind::FromLine })
				{
					const CHsEventResult	d	= Find(dense, Cond(eKind, nCh), aLine, bDelay);
					const CHsEventResult	s	= Find(sparse, Cond(eKind, nCh), aLine, bDelay);
					HS_CHECK(!d.aEvent.IsEmpty() && SameResult(d, s));
					HS_CHECK(SameStat(dense, nCh, bDelay, d));
					HS_CHECK(d.astrStation.GetSize() == 1);
					if (eKind == EHsEventKind::Missing)
					{
						HS_CHECK(SameAutoLine(sparse, nCh, 1, bDelay, s, nCh == 0));
					}
				}
			}
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	CCountクラスの宣言、進捗の通知を数え、指定の回数で中止する
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CCount : public IHsProgress
	{
	public:
		bool	OnProgress(int64_t nDone, int64_t nTotal) override
		{
			m_bOrder	= m_bOrder && nDone >= m_nLast && nDone <= nTotal;
			m_nLast		= nDone;
			return ++m_nCount != m_nStop;
		}
		int			m_nStop		= -1;		// 中止する回
		int			m_nCount	= 0;		// 通知の回数
		int64_t		m_nLast		= 0;		// 最後の進み
		bool		m_bOrder	= true;		// true:進みは戻らず、全体を超えない
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestThreads
	// [機能]	大きいデータで、スレッド数によらないことと、中止を調べる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestThreads()
	{
		constexpr int						STEPS	= 2500000;
		std::vector<std::vector<double>>	a(3, std::vector<double>(STEPS));
		uint32_t							dwSeed	= 7;
		for (int y = 0; y < STEPS; ++y)
		{
			for (int x = 0; x < 3; ++x)
			{
				dwSeed	= dwSeed * 1664525u + 1013904223u;
				// 値の種類を少なくして、同じ最大が何度も現れるようにする
				a[x][y]	= (y % 100000) < 100 ? NaN : static_cast<double>((dwSeed >> 8) % 101) - 50.0;
			}
		}
		CHsDataMF	data;
		HS_CHECK(Make(data, { RealChannel("A"), RealChannel("S1_INT"), RealChannel("S2_int") }, a));
		for (const EHsEventKind eKind : { EHsEventKind::Missing, EHsEventKind::FromLine })
		{
			const CHsInt64Array		aLine	= Lines({ 5, 1500000, 1500010, 1500020 });
			const CHsEventResult	one		= Find(data, Cond(eKind), aLine, true, 1);
			HS_CHECK(!one.aEvent.IsEmpty() && SameStat(data, 0, true, one) && one.astrStation.GetSize() == 2);
			for (const int nThreads : { 2, 3, 8, 0 })
			{
				HS_CHECK(SameResult(one, Find(data, Cond(eKind), aLine, true, nThreads)));
			}
			// 同じ値は、先の位置と、先の観測点
			for (int64_t i = 0; i < one.aEvent.GetSize(); ++i)
			{
				const HsEvent&	event	= one.aEvent[i];
				int64_t			nFirst	= event.nStart;
				while (nFirst < event.nPeakPos && !(std::fabs(data.GetData(0, nFirst)) >= event.dPeak))
				{
					++nFirst;
				}
				HS_CHECK(!event.bValue || nFirst == event.nPeakPos);
				HS_CHECK(event.nLength < 1000 || (event.nStation == 0 && event.dIntensity == 50.0));
			}
		}
		// 中止。前の結果は変えない
		CHsEventResult	kept	= Find(data, Cond(EHsEventKind::FromLine), Lines({ 1, 2 }));
		CCount			count;
		CHsEventResult	work;
		HS_CHECK(HsFindEvents(data, Cond(EHsEventKind::Missing), CHsInt64Array(), true, work, &count) == EHsAnalResult::Ok);
		HS_CHECK(count.m_bOrder && count.m_nCount > 3 && count.m_nLast == 1000);
		for (const int nStop : { 1, count.m_nCount / 2, count.m_nCount - 1, count.m_nCount })
		{
			CCount	stop;
			stop.m_nStop = nStop;
			HS_CHECK(HsFindEvents(data, Cond(EHsEventKind::Missing), CHsInt64Array(), true, kept, &stop)
				== EHsAnalResult::Canceled);
			HS_CHECK(kept.aEvent.GetSize() == 2);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestTable
	// [機能]	表の列と文字列を調べる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestTable()
	{
		CHsDataMF	data;
		HS_CHECK(Make(data, { RealChannel("V"), RealChannel("X_INT"), RealChannel("Y_INT") },
			{ { NaN, 1, -3, 2 }, { 0, 4.444, 1, NaN }, { 0, 2, 4.445, NaN } }));
		const CHsDateTimeStyle	style;
		CHsEventResult			result	= Find(data, Cond(EHsEventKind::FromLine), Lines({ 0, 1 }));
		CHsEventTable			table(data, result);
		table.SetDateTime(style);		// 開始日時がないので、秒になる
		HS_CHECK(table.GetRows() == 3 && table.GetCols() == CHsEventTable::COL_COUNT && table.GetFixedRows() == 1);
		HS_CHECK(table.GetText(0, CHsEventTable::COL_TIME) == "開始時間[秒]");
		HS_CHECK(table.GetText(0, CHsEventTable::COL_PEAK_TIME) == "最大振幅の時間[秒]");
		HS_CHECK(table.GetText(1, CHsEventTable::COL_MAX).IsEmpty() && table.GetText(1, CHsEventTable::COL_PEAK_TIME).IsEmpty());
		HS_CHECK(table.GetText(2, CHsEventTable::COL_NO) == "2" && table.GetText(2, CHsEventTable::COL_START) == "1");
		HS_CHECK(table.GetText(2, CHsEventTable::COL_TIME) == "0.1" && table.GetText(2, CHsEventTable::COL_LENGTH) == "0.3");
		HS_CHECK(table.GetText(2, CHsEventTable::COL_MAX) == "2.00" && table.GetText(2, CHsEventTable::COL_MIN) == "-3.00");
		HS_CHECK(table.GetText(2, CHsEventTable::COL_PEAK) == "3.00" && table.GetText(2, CHsEventTable::COL_PEAK_TIME) == "0.2");
		HS_CHECK(table.GetText(2, CHsEventTable::COL_INTENSITY) == "4.4");
		HS_CHECK(table.GetText(2, CHsEventTable::COL_STATION) == "Y_INT");
		HS_CHECK(table.GetText(3, 0).IsEmpty() && table.GetText(0, CHsEventTable::COL_COUNT).IsEmpty());
		// 開始日時があれば日時
		data.SetStartTimeText("2026/01/02-03:04:05");
		CHsEventTable	dated(data, result);
		dated.SetDateTime(style);
		HS_CHECK(dated.GetText(0, CHsEventTable::COL_TIME) == "開始日時");
		HS_CHECK(dated.GetText(2, CHsEventTable::COL_TIME) == HsFormatDateTime(data, 1, style));
		CHsDateTimeStyle	off	= style;
		off.m_bTable = false;
		CHsEventTable	seconds(data, result);
		seconds.SetDateTime(off);
		HS_CHECK(seconds.GetText(2, CHsEventTable::COL_TIME) == "0.1");
		// 震度の丸めは、計測震度と同じ
		bool	bSame	= true;
		for (int i = -3000; i <= 7000; ++i)
		{
			const double	d	= i * 0.001 + 0.0000001 * (i % 3);
			CHsEventResult	one	= result;
			one.aEvent[1].dIntensity = d;
			const CHsEventTable	t(data, one);
			bSame = bSame && t.GetText(2, CHsEventTable::COL_INTENSITY) == HsFormatByDigit(1, HsRoundIntensity(d));
		}
		HS_CHECK(bSame);
		// jma_int だけのチャンネルは、震度の列に出さない
		CHsDataMF	jma;
		HS_CHECK(Make(jma, { RealChannel("ACC") }, { { 1, 2 } }));
		CHsExtInfo	ext;
		ext.SetReal("jma_int", 5.0);
		HS_CHECK(jma.SetChannelExt(0, ext));
		const CHsEventResult	plain	= Find(jma, Cond(EHsEventKind::Missing));
		HS_CHECK(plain.astrStation.IsEmpty() && CHsEventTable(jma, plain).GetCols() == CHsEventTable::COL_INTENSITY);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	CRecorderクラスの宣言、受け取った知らせをまとめる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CRecorder : public IDocListener
	{
	public:
		void		OnDocChanged(unsigned nWhat) override	{ m_nWhat |= nWhat;	}
		unsigned	Take()									{ const unsigned n = m_nWhat; m_nWhat = 0; return n;	}

	private:
		unsigned	m_nWhat	= 0;	// 受け取った知らせの組
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestDoc
	// [機能]	文書の結果の扱い、区間の表示、前後の移動を調べる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestDoc()
	{
		std::vector<uint16_t>	v(2000, 100);
		for (const int nGap : { 0, 200, 600, 1999 })
		{
			v[static_cast<size_t>(nGap)] = 65535;
		}
		HSS_TMD_DATAINFO	info	= HsTestInfo("V");
		info.fMinLimit	= -1.0f;
		info.fMaxLimit	= 60000.0f;
		CHsDataMF	data;
		HS_CHECK(HsTestLoadU16(data, s_dir, { info }, v));
		const std::string	strPath	= Utf8(s_dir / "t.tmd");

		CMuFTDRDoc	doc;
		CRecorder	log;
		doc.SetListener(&log);
		HS_CHECK(doc.Load(strPath.c_str(), nullptr, "") == EHsImportResult::Ok);
		HS_CHECK(doc.FindEvent(true) == -1 && !doc.ShowEvent(0));
		log.Take();
		HS_CHECK(doc.RunEventList(nullptr) == EHsAnalResult::Ok && log.Take() == DOC_EVENT);
		const CHsEventResult&	event	= doc.Anal().event;
		HS_CHECK((RangesOf(event) == Ranges{ { 1, 199 }, { 201, 399 }, { 601, 1398 } }));

		// 区間の表示。長さの 5% の余白
		HS_CHECK(doc.ShowEvent(1) && doc.GetStart() == 182 && doc.GetEnd() == 618 && !doc.ShowEvent(3) && !doc.ShowEvent(-1));
		doc.RestorePrevious();
		HS_CHECK(doc.GetStart() == 0 && doc.GetEnd() == 1999);
		// 端では、幅を保ってデータの中に収める
		HS_CHECK(doc.ShowEvent(0) && doc.GetStart() == 0 && doc.GetEnd() == 216);
		// 前後への移動
		HS_CHECK(doc.FindEvent(false) == -1 && doc.FindEvent(true) == 1);
		doc.ShowEvent(1);
		HS_CHECK(doc.FindEvent(false) == 0 && doc.FindEvent(true) == 2);
		doc.ShowEvent(2);
		HS_CHECK(doc.FindEvent(false) == 1 && doc.FindEvent(true) == -1);
		doc.SetRange(390, 410);
		HS_CHECK(doc.FindEvent(false) == 0 && doc.FindEvent(true) == 2);

		// 読み取り線と値だけの変更では残る
		doc.GetLines().Add(300);
		doc.NotifyLines();
		doc.SetDelayEnabled(false);
		doc.SetDelayEnabled(true);
		HsFilterParam	param;
		param.nChannel = 0;
		doc.ApplyFilter(param, "F", nullptr);
		HS_CHECK(event.bDone && event.aEvent.GetSize() == 3);
		// 中止は前の結果を保つ
		class CStop : public IHsProgress
		{
			bool	OnProgress(int64_t, int64_t) override	{ return false;	}
		}	stop;
		doc.Anal().eventCond.eKind = EHsEventKind::FromLine;
		HS_CHECK(doc.RunEventList(&stop) == EHsAnalResult::Canceled && event.aEvent.GetSize() == 3);
		HS_CHECK(doc.RunEventList(nullptr) == EHsAnalResult::Ok && event.aEvent.GetSize() == 1);
		// チャンネルの挿入では条件の番号をずらす。点数が変わらなければ残る
		HS_CHECK(doc.InsertChannels(-1, HS_TMD_TYPE_U16, 1, nullptr) == EHsEditResult::Ok);
		HS_CHECK(doc.Anal().eventCond.nChannel == 1 && event.bDone);
		// 点数の変わる編集で消す
		HS_CHECK(doc.DeleteRange(10, 20, nullptr) == EHsEditResult::Ok && !event.bDone && event.aEvent.IsEmpty());
		HS_CHECK(doc.RunEventList(nullptr) == EHsAnalResult::Ok && event.bDone);
		HS_CHECK(doc.AppendBlank(5, nullptr) == EHsEditResult::Ok && !event.bDone);
		// 遅れ時間で点数が変わる編集
		HS_CHECK(doc.RunEventList(nullptr) == EHsAnalResult::Ok);
		log.Take();
		doc.EditChannelInfo(0, EHsChannelItem::Delay, "1");
		HS_CHECK(!event.bDone && (log.Take() & DOC_EVENT));
		// 読込みと消去で消す。条件は残る
		HS_CHECK(doc.RunEventList(nullptr) == EHsAnalResult::Ok);
		HS_CHECK(doc.Load(strPath.c_str(), nullptr, "") == EHsImportResult::Ok && !event.bDone);
		HS_CHECK(doc.Anal().eventCond.eKind == EHsEventKind::FromLine);
		doc.Anal().eventCond.nChannel = 0;
		HS_CHECK(doc.RunEventList(nullptr) == EHsAnalResult::Ok && event.bDone);
		doc.Clear();
		HS_CHECK(!event.bDone);
		doc.SetListener(nullptr);
	}
}

int main()
{
	s_dir = fs::temp_directory_path() / HsTestTempName(u8"hs_event_test_");
	std::error_code	ec;
	fs::create_directories(s_dir, ec);
	TestRanges();
	TestDelay();
	TestGroups();
	TestThreads();
	TestTable();
	TestDoc();
	fs::remove_all(s_dir, ec);
	std::printf("%d checks, %d failures\n", g_nHsTestCount, g_nHsTestFail);
	return g_nHsTestFail == 0 ? 0 : 1;
}
