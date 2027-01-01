//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	test_timemerge.cpp
//	目的		:	開始日時の違うデータをまとめる処理(CHsTimeMerge)を、試験の側で素直に作った表と比べる
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <string>
#include <tuple>
#include <vector>

#include "HsTest.h"
#include "lib/HsMeas/HsSaveTmd.h"
#include "lib/HsMeas/HsTimeMerge.h"

namespace
{
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	試験のデータの1チャンネル
	//-----------------------------------------------------------------------------------------------------------------
	struct SCh
	{
		std::string		strTag;
		int				nType	= HS_TMD_TYPE_R32;
		std::string		strUnit	= "gal";
		float			fSlope	= 1.0f;
	};

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	試験のデータの元
	//-----------------------------------------------------------------------------------------------------------------
	struct SFile
	{
		int					nSec		= 0;		// 16:00:00 からの開始 [秒]
		float				fRate		= 100.0f;
		int					nRows		= 0;
		std::vector<SCh>	aCh;
		int					nSeed		= 0;		// 値を作る種
		int					nRateType	= HS_TMD_TIME_SEC;
		bool				bNoTime		= false;
	};

	// チャンネル c の行 r の値。どの型でも表せる整数
	double ValueOf(const SFile& file, int c, int r)
	{
		if (file.aCh[c].nType == HS_TMD_TYPE_B8)
		{
			return 1.0;
		}
		return static_cast<double>((file.nSeed * 1000 + c * 100 + r) % 30000);
	}

	int SizeOfType(int nType)
	{
		switch (nType)
		{
		case HS_TMD_TYPE_R64:	return 8;
		case HS_TMD_TYPE_R32:
		case HS_TMD_TYPE_S32:
		case HS_TMD_TYPE_U32:	return 4;
		default:				return 2;
		}
	}

	// TMD のイメージを作って読み込む。接点のチャンネルは、8本続けて並べる(1バイトの組)
	bool MakeData(const SFile& file, CHsDataMF& data, const std::string& strExt = std::string())
	{
		HSS_TMD_HEADER	header	= {};
		std::memcpy(header.szMagic, HS_TMD_MAGIC_MK1, HS_TMD_MAGIC_LEN);
		header.fSmpRate		= file.fRate;
		header.cSmpRateType	= static_cast<int8_t>(file.nRateType);
		header.dwChNum		= static_cast<uint32_t>(file.aCh.size());
		header.dwStepNum	= static_cast<uint32_t>(file.nRows);
		if (!file.bNoTime)
		{
			const int	nSec	= 16 * 3600 + file.nSec;
			std::snprintf(header.szTime, sizeof(header.szTime), "2026/07/%02d-%02d:%02d:%02d", 28 + nSec / 86400,
				nSec / 3600 % 24, nSec / 60 % 60, nSec % 60);
		}
		std::vector<HSS_TMD_DATAINFO>	aInfo;
		uint32_t						dwStep	= 0;
		for (const SCh& ch : file.aCh)
		{
			HSS_TMD_DATAINFO	info	= {};
			std::strncpy(info.szTagName, ch.strTag.c_str(), sizeof(info.szTagName) - 1);
			std::strncpy(info.szDataName, ch.strTag.c_str(), sizeof(info.szDataName) - 1);
			std::strncpy(info.szUnit, ch.strUnit.c_str(), sizeof(info.szUnit) - 1);
			info.cDataType	= static_cast<int8_t>(ch.nType);
			info.fSlope		= ch.fSlope;
			info.fMin		= 0.0f;
			info.fMax		= 1000.0f;
			info.fZero		= 0.0f;
			info.fFull		= 1000.0f;
			info.cDigit		= -1;
			aInfo.push_back(info);
			dwStep += ch.nType == HS_TMD_TYPE_B8 ? 0 : SizeOfType(ch.nType);
			if (ch.nType == HS_TMD_TYPE_B8 && aInfo.size() % 8 == 0)
			{
				++dwStep;
			}
		}
		header.dwStepSize	= dwStep;
		std::string	image(reinterpret_cast<const char*>(&header), sizeof(header));
		image.append(reinterpret_cast<const char*>(aInfo.data()), aInfo.size() * sizeof(HSS_TMD_DATAINFO));
		for (int r = 0; r < file.nRows; ++r)
		{
			for (int c = 0; c < static_cast<int>(file.aCh.size()); ++c)
			{
				const double	d	= ValueOf(file, c, r);
				const auto		Put	= [&image](auto v) { image.append(reinterpret_cast<const char*>(&v), sizeof(v)); };
				switch (file.aCh[c].nType)
				{
				case HS_TMD_TYPE_R64:	Put(d);								break;
				case HS_TMD_TYPE_R32:	Put(static_cast<float>(d));			break;
				case HS_TMD_TYPE_S32:	Put(static_cast<int32_t>(d));		break;
				case HS_TMD_TYPE_S16:	Put(static_cast<int16_t>(d));		break;
				case HS_TMD_TYPE_B8:
					if (c % 8 == 0)
					{
						Put(static_cast<uint8_t>(0xFF));
					}
					break;
				default:				Put(static_cast<uint16_t>(d));		break;
				}
			}
		}
		return data.LoadImage(reinterpret_cast<const uint8_t*>(image.data()), static_cast<int64_t>(image.size()),
			"t.tmd", reinterpret_cast<const uint8_t*>(strExt.data()), static_cast<int64_t>(strExt.size()))
			== EHsLoadResult::Ok;
	}

	// まとめた後のチャンネル c の行 n。行がないグループは nullptr
	const uint8_t* RowOf(const CHsDataMF& data, int c, int64_t n)
	{
		if (!data.IsGrouped())
		{
			return data.GetRawData() + n * data.GetStepSize();
		}
		const CHsDataGroup&	group	= data.GetGroup(data.GetChannelGroup(c));
		return n < group.m_nRows ? group.RowTop(n) : nullptr;
	}

	int64_t RowsOf(const CHsDataMF& data, int c)
	{
		return data.IsGrouped() ? data.GetGroup(data.GetChannelGroup(c)).m_nRows : data.GetAbsSteps();
	}

	int FindChannel(const CHsDataMF& data, const std::string& strTag)
	{
		for (int c = 0; c < data.GetChannels(); ++c)
		{
			if (strTag == data.GetChannel(c).GetTagName().GetData())
			{
				return c;
			}
		}
		return -1;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CheckAgainst
	// [機能]	まとめた結果を、素直に作った表と比べる
	// [引数]	aFile		: 元(加えた順)
	//			data		: まとめた結果
	//			nOverlap	: まとめた結果の重なりの数
	// [戻値]	違った点の数
	// [備考]	表は、TAG ごとの「行 → 値」。先のファイルの値を残す
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int64_t CheckAgainst(const std::vector<SFile>& aFile, const CHsDataMF& data, int64_t nOverlap)
	{
		int	nFirstSec	= aFile[0].nSec;
		for (const SFile& file : aFile)
		{
			nFirstSec = std::min(nFirstSec, file.nSec);
		}
		std::map<std::string, std::map<int64_t, double>>	truth;
		std::map<std::string, double>						rate;
		int64_t												nTruthOverlap	= 0;
		for (const SFile& file : aFile)
		{
			const int64_t	nTop	= std::llround((file.nSec - nFirstSec) * static_cast<double>(file.fRate));
			for (int c = 0; c < static_cast<int>(file.aCh.size()); ++c)
			{
				auto&	column	= truth[file.aCh[c].strTag];
				rate[file.aCh[c].strTag] = file.fRate;
				for (int r = 0; r < file.nRows; ++r)
				{
					const double	dValue	= ValueOf(file, c, r) * file.aCh[c].fSlope;
					if (!column.emplace(nTop + r, dValue).second)
					{
						++nTruthOverlap;
					}
				}
			}
		}
		int64_t	nWrong	= nTruthOverlap == nOverlap ? 0 : 1;
		if (static_cast<size_t>(data.GetChannels()) != truth.size())
		{
			return nWrong + 1;
		}
		for (const auto& [strTag, column] : truth)
		{
			const int	c	= FindChannel(data, strTag);
			if (c < 0)
			{
				return nWrong + 1;
			}
			const CHsScaleData&	channel	= data.GetChannel(c);
			const int64_t		nRows	= RowsOf(data, c);
			if (column.rbegin()->first >= nRows)
			{
				++nWrong;
			}
			for (int64_t n = 0; n < nRows; ++n)
			{
				const double	d		= channel.GetValue(RowOf(data, c, n));
				const auto		it		= column.find(n);
				const bool		bValid	= channel.IsValidValue(d);
				if (bValid != (it != column.end()) || (bValid && d != it->second))
				{
					++nWrong;
				}
			}
		}
		return nWrong;
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	まとめる操作の一式
	//-----------------------------------------------------------------------------------------------------------------
	struct SRun
	{
		std::vector<CHsDataMF>	aData;
		CHsDataMF				out;
		HsTimeMergeSize			size;
		HsTimeMergeResult		result;
		EHsEditResult			eResult	= EHsEditResult::NoData;

		explicit SRun(const std::vector<SFile>& aFile, IHsProgress* pProgress = nullptr)
			: aData(aFile.size())
		{
			CHsTimeMerge	merge;
			for (size_t i = 0; i < aFile.size(); ++i)
			{
				HS_CHECK(MakeData(aFile[i], aData[i]));
				HS_CHECK(merge.Add(aData[i]) == EHsMergeCheck::Ok);
			}
			eResult = merge.Prepare(size);
			if (eResult == EHsEditResult::Ok)
			{
				eResult = merge.Build(out, result, pProgress);
			}
		}
	};

	//	BLOSC2 で保存して開き直し、全部の値と欠測が同じことを確かめる
	void CheckSaved(CHsDataMF& data, const std::filesystem::path& dir)
	{
		const std::u8string	u8		= (dir / "m.tmd").u8string();
		const std::string	strPath(u8.begin(), u8.end());
		HsTmdSaveOption		option;
		option.eMagic		= EHsTmdMagic::Mk3;
		option.nCompress	= HS_TMD_COMPRESS_BLOSC2;
		HS_CHECK(HsSaveTmd(data, strPath.c_str(), option) == EHsSaveResult::Ok);
		CHsDataMF	load;
		HS_CHECK(load.Load(strPath.c_str()) == EHsLoadResult::Ok);
		HS_CHECK(load.GetChannels() == data.GetChannels() && load.GetAbsSteps() == data.GetAbsSteps()
			&& load.GetStartTimeText() == data.GetStartTimeText());
		int64_t	nWrong	= 0;
		for (int c = 0; c < load.GetChannels() && c < data.GetChannels(); ++c)
		{
			const CHsScaleData&	a	= data.GetChannel(c);
			const CHsScaleData&	b	= load.GetChannel(c);
			HS_CHECK(RowsOf(load, c) == RowsOf(data, c) && a.GetTagName() == b.GetTagName());
			for (int64_t n = 0; n < std::min(RowsOf(load, c), RowsOf(data, c)); ++n)
			{
				const double	d		= a.GetValue(RowOf(data, c, n));
				const double	e		= b.GetValue(RowOf(load, c, n));
				const bool		bValid	= a.IsValidValue(d);
				nWrong += bValid != b.IsValidValue(e) || (bValid && d != e) ? 1 : 0;
			}
		}
		HS_CHECK(nWrong == 0);
	}

	const std::vector<SCh>	AB	= { { "A", HS_TMD_TYPE_R32 }, { "B", HS_TMD_TYPE_S32 } };

	// 前、後、重なり、離れている。型と同じ TAG の結合
	void TestBasic(const std::filesystem::path& dir)
	{
		const std::vector<SFile>	aFile	=
		{
			{ 10, 100.0f, 500, AB, 1 },
			{ 13, 100.0f, 500, { { "B", HS_TMD_TYPE_S32 }, { "C", HS_TMD_TYPE_R64 } }, 2 },		// 重なる
			{ 8, 100.0f, 300, { { "A", HS_TMD_TYPE_R32 }, { "D", HS_TMD_TYPE_U16 } }, 3 },		// 前
			{ 40, 100.0f, 200, { { "A", HS_TMD_TYPE_R32 }, { "D", HS_TMD_TYPE_U16 } }, 4 },		// 離れている
		};
		SRun	run(aFile);
		HS_CHECK(run.eResult == EHsEditResult::Ok);
		HS_CHECK(run.out.GetStartTimeText() == "2026/07/28-16:00:08");
		HS_CHECK(run.out.GetAbsSteps() == 3400 && run.size.nSteps == 3400);
		HS_CHECK(!run.out.IsGrouped());
		HS_CHECK(CheckAgainst(aFile, run.out, run.result.nOverlap) == 0);
		HS_CHECK(run.result.nOverlap == 100 + 200);		// A は 10～11 秒、B は 13～15 秒
		HS_CHECK(run.result.dMaxShift == 0.0);
		// D は整数なので実数にする。S32 はそのまま
		HS_CHECK(run.result.aRealTag.GetSize() == 1 && run.result.aRealTag[0] == "D");
		HS_CHECK(run.out.GetChannel(FindChannel(run.out, "B")).GetDataType() == HS_TMD_TYPE_S32);
		HS_CHECK(run.out.GetChannel(FindChannel(run.out, "D")).GetDataType() == HS_TMD_TYPE_R32);
		HS_CHECK(run.result.aZeroTag.IsEmpty());
		HS_CHECK(run.result.dFirstPos == 200.0 && run.result.dFirstRatio == 1.0);
		CheckSaved(run.out, dir);
	}

	// 欠測がなければ、型も値もそのまま
	void TestNoGap()
	{
		const std::vector<SFile>	aFile	=
		{
			{ 0, 10.0f, 50, { { "U", HS_TMD_TYPE_U16 } }, 1 },
			{ 5, 10.0f, 50, { { "U", HS_TMD_TYPE_U16 } }, 2 },
		};
		SRun	run(aFile);
		HS_CHECK(run.eResult == EHsEditResult::Ok && run.out.GetAbsSteps() == 100);
		HS_CHECK(run.out.GetChannel(0).GetDataType() == HS_TMD_TYPE_U16);
		HS_CHECK(run.result.aRealTag.IsEmpty() && run.result.nOverlap == 0);
		HS_CHECK(CheckAgainst(aFile, run.out, run.result.nOverlap) == 0);
	}

	// 周波数の違いと、点の間隔の途中の開始
	void TestRates(const std::filesystem::path& dir)
	{
		const std::vector<SFile>	aFile	=
		{
			{ 0, 100.0f, 1000, AB, 1 },
			{ 3, 50.0f, 600, { { "E", HS_TMD_TYPE_R32 } }, 2 },
			{ 20, 50.0f, 100, { { "E", HS_TMD_TYPE_R32 } }, 3 },
		};
		SRun	run(aFile);
		HS_CHECK(run.eResult == EHsEditResult::Ok);
		HS_CHECK(run.out.IsGrouped() && run.out.GetGroupCount() == 2);
		HS_CHECK(run.out.GetAbsSteps() == 2200 && run.out.GetRate() == 100.0f);
		HS_CHECK(CheckAgainst(aFile, run.out, run.result.nOverlap) == 0);
		CheckSaved(run.out, dir);

		const std::vector<SFile>	aSlow	=
		{
			{ 0, 0.4f, 10, { { "A", HS_TMD_TYPE_R32 } }, 1 },
			{ 31, 0.4f, 10, { { "A", HS_TMD_TYPE_R32 } }, 2 },		// 12.4 点目。12 点目に置く
		};
		SRun	slow(aSlow);
		HS_CHECK(slow.eResult == EHsEditResult::Ok);
		HS_CHECK(std::fabs(slow.result.dMaxShift - 1.0) < 1.0e-6);
		HS_CHECK(slow.out.GetAbsSteps() == 22);
	}

	// 空きが長いと疎な表になる
	void TestSparse(const std::filesystem::path& dir)
	{
		const std::vector<SFile>	aFile	=
		{
			{ 0, 100.0f, 5000, AB, 1 },
			{ 86400, 100.0f, 5000, AB, 2 },
		};
		SRun	run(aFile);
		HS_CHECK(run.eResult == EHsEditResult::Ok);
		HS_CHECK(run.out.IsSparse() && run.out.GetAbsSteps() == 8645000);
		HS_CHECK(run.size.nHeld < run.size.nDense / 100);
		HS_CHECK(CheckAgainst(aFile, run.out, run.result.nOverlap) == 0);
		CheckSaved(run.out, dir);
	}

	// 拡張情報とチャンネル情報は、最初に出たデータのもの
	void TestExtInfo(const std::filesystem::path& dir)
	{
		const auto	Region	= [](const char* pszName, int nChannels)
		{
			std::string	str;
			for (int c = 0; c < nChannels; ++c)
			{
				CHsExtInfo	ext;
				HS_CHECK(ext.SetText("site", pszName) && ext.SetReal("lat", 32.5 + c));
				CHsByteArray	ab;
				HS_CHECK(ext.Encode(ab));
				str.append(reinterpret_cast<const char*>(ab.GetData()), static_cast<size_t>(ab.GetSize()));
			}
			return str;
		};
		CHsDataMF	a, b;
		HS_CHECK(MakeData({ 0, 100.0f, 10, AB, 1 }, a, Region("first", 2)));
		HS_CHECK(MakeData({ 5, 100.0f, 10, { { "B", HS_TMD_TYPE_S32 }, { "C", HS_TMD_TYPE_R32 } }, 2 }, b,
			Region("second", 2)));
		CHsTimeMerge		merge;
		HsTimeMergeSize		size;
		HsTimeMergeResult	result;
		CHsDataMF			out;
		HS_CHECK(merge.Add(a) == EHsMergeCheck::Ok && merge.Add(b) == EHsMergeCheck::Ok);
		HS_CHECK(merge.Prepare(size) == EHsEditResult::Ok && merge.Build(out, result) == EHsEditResult::Ok);
		const auto	Check	= [](const CHsDataMF& data)
		{
			for (const auto& [pszTag, pszSite, dLat] : { std::tuple("A", "first", 32.5), std::tuple("B", "first", 33.5),
				std::tuple("C", "second", 33.5) })
			{
				const int	c	= FindChannel(data, pszTag);
				CHsString	strSite;
				double		d	= 0.0;
				HS_CHECK(c >= 0 && data.GetChannel(c).GetExt().GetText("site", strSite) && strSite == pszSite
					&& data.GetChannel(c).GetExt().GetReal("lat", d) && d == dLat
					&& data.GetChannel(c).GetUnit() == "gal");
			}
		};
		Check(out);
		CheckSaved(out, dir);
		const std::u8string	u8	= (dir / "m.tmd").u8string();
		CHsDataMF			load;
		HS_CHECK(load.Load(std::string(u8.begin(), u8.end()).c_str()) == EHsLoadResult::Ok);
		Check(load);
	}

	// 欠測を表せないチャンネル(接点)
	void TestBit()
	{
		std::vector<SCh>	aBit;
		for (int i = 0; i < 8; ++i)
		{
			aBit.push_back({ "S" + std::to_string(i), HS_TMD_TYPE_B8 });
		}
		aBit.push_back({ "A", HS_TMD_TYPE_R32 });
		const std::vector<SFile>	aFile	=
		{
			{ 0, 10.0f, 20, aBit, 1 },
			{ 5, 10.0f, 20, { { "A", HS_TMD_TYPE_R32 } }, 2 },
		};
		SRun	run(aFile);
		HS_CHECK(run.eResult == EHsEditResult::Ok);
		HS_CHECK(run.result.aZeroTag.GetSize() == 8 && run.result.aZeroTag[0] == "S0");
		const int	c	= FindChannel(run.out, "S3");
		HS_CHECK(run.out.GetChannel(c).GetValue(RowOf(run.out, c, 0)) == 1.0);
		HS_CHECK(run.out.GetChannel(c).GetValue(RowOf(run.out, c, 60)) == 0.0);
	}

	// 加えない条件
	void TestReject()
	{
		CHsDataMF	base, other;
		HS_CHECK(MakeData({ 0, 100.0f, 10, AB, 1 }, base));
		const auto	Check	= [&base, &other](const SFile& file, EHsMergeCheck eExpect)
		{
			CHsTimeMerge	merge;
			CHsString		strTag;
			HS_CHECK(merge.Add(base) == EHsMergeCheck::Ok);
			HS_CHECK(MakeData(file, other));
			HS_CHECK(merge.Add(other, &strTag) == eExpect);
			HS_CHECK(merge.GetCount() == 1);
		};
		Check({ 0, 100.0f, 10, { { "A", HS_TMD_TYPE_R32, "m" } }, 2 }, EHsMergeCheck::Unit);
		Check({ 0, 100.0f, 10, { { "A", HS_TMD_TYPE_R64 } }, 2 }, EHsMergeCheck::DataType);
		Check({ 0, 100.0f, 10, { { "A", HS_TMD_TYPE_R32, "gal", 2.0f } }, 2 }, EHsMergeCheck::Scale);
		Check({ 0, 50.0f, 10, { { "A", HS_TMD_TYPE_R32 } }, 2 }, EHsMergeCheck::Rate);
		Check({ 0, 100.0f, 10, AB, 2, HS_TMD_TIME_MSEC }, EHsMergeCheck::TimeUnit);
		Check({ 0, 100.0f, 10, AB, 2, HS_TMD_TIME_SEC, true }, EHsMergeCheck::NoStartTime);
		// 空きが長すぎる
		CHsTimeMerge	merge;
		HsTimeMergeSize	size;
		HS_CHECK(merge.Prepare(size) == EHsEditResult::NoData);
		SFile			fast{ 0, 100000.0f, 10, AB, 1 };
		CHsDataMF		a, b;
		HS_CHECK(MakeData(fast, a));
		fast.nSec = 100000;
		HS_CHECK(MakeData(fast, b));
		HS_CHECK(merge.Add(a) == EHsMergeCheck::Ok && merge.Add(b) == EHsMergeCheck::Ok);
		HS_CHECK(merge.Prepare(size) == EHsEditResult::TooLarge);
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	すぐに中止する進捗
	//-----------------------------------------------------------------------------------------------------------------
	class CCancel : public IHsProgress
	{
	public:
		bool OnProgress(int64_t, int64_t) override	{ return false;	}
	};

	void TestCancel()
	{
		CCancel	cancel;
		SRun	run({ { 0, 100.0f, 10, AB, 1 }, { 5, 100.0f, 10, AB, 2 } }, &cancel);
		HS_CHECK(run.eResult == EHsEditResult::Canceled);
		HS_CHECK(run.out.GetChannels() == 0);
		HS_CHECK(run.aData[0].GetAbsSteps() == 10);
	}

	// 大きなデータの時間と大きさ。197 ファイル x 11 チャンネル x 3万点
	void TestLarge(const std::filesystem::path& dir)
	{
		constexpr int	FILES = 197, CHANNELS = 11, ROWS = 30000;
		std::vector<CHsDataMF>	aData(FILES);
		for (int f = 0; f < FILES; ++f)
		{
			SFile	file{ (f * 37) % 300, 100.0f, ROWS, {}, f };
			for (int c = 0; c < CHANNELS; ++c)
			{
				file.aCh.push_back({ "S" + std::to_string(f) + "_" + std::to_string(c), HS_TMD_TYPE_R32 });
			}
			HS_CHECK(MakeData(file, aData[f]));
		}
		using Clock = std::chrono::steady_clock;
		const auto		t0	= Clock::now();
		CHsTimeMerge	merge;
		for (const CHsDataMF& data : aData)
		{
			HS_CHECK(merge.Add(data) == EHsMergeCheck::Ok);
		}
		HsTimeMergeSize		size;
		HsTimeMergeResult	result;
		CHsDataMF			out;
		HS_CHECK(merge.Prepare(size) == EHsEditResult::Ok);
		const auto	t1	= Clock::now();
		HS_CHECK(merge.Build(out, result) == EHsEditResult::Ok);
		const auto	t2	= Clock::now();
		HS_CHECK(out.GetChannels() == FILES * CHANNELS && result.nOverlap == 0);
		const auto	Sec	= [](auto d) { return std::chrono::duration<double>(d).count(); };
		std::printf("large: %d ch x %lld steps, held %.1f MB (dense %.1f MB), add+prepare %.2f s, build %.2f s\n",
			out.GetChannels(), static_cast<long long>(out.GetAbsSteps()), size.nHeld / 1048576.0,
			size.nDense / 1048576.0, Sec(t1 - t0), Sec(t2 - t1));
		aData.clear();
		const std::u8string	u8		= (dir / "large.tmd").u8string();
		const std::string	strPath(u8.begin(), u8.end());
		HsTmdSaveOption		option;
		option.eMagic		= EHsTmdMagic::Mk3;
		option.nCompress	= HS_TMD_COMPRESS_BLOSC2;
		const auto	t3	= Clock::now();
		HS_CHECK(HsSaveTmd(out, strPath.c_str(), option) == EHsSaveResult::Ok);
		std::printf("large: save BLOSC2 %.2f s\n", Sec(Clock::now() - t3));
	}
}

int main()
{
	const std::filesystem::path	dir	= std::filesystem::temp_directory_path() / HsTestTempName(u8"hs_timemerge_");
	std::filesystem::create_directories(dir);
	TestBasic(dir);
	TestNoGap();
	TestRates(dir);
	TestSparse(dir);
	TestExtInfo(dir);
	TestBit();
	TestReject();
	TestCancel();
	TestLarge(dir);
	std::filesystem::remove_all(dir);
	std::printf("%d checks, %d failed\n", g_nHsTestCount, g_nHsTestFail);
	return g_nHsTestFail == 0 ? 0 : 1;
}
