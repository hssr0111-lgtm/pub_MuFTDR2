//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	test_analysis.cpp
//	目的		:	統計、積算、フィルター、2次元頻度の試験。旧コードの結果(golden_calc)と照合する
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <algorithm>
#include <cfloat>
#include <chrono>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <sstream>
#include <string>
#include <tuple>
#include <vector>

#include "core/HsAnalTable.h"
#include "core/HsDecimate.h"
#include "core/HsFilterList.h"
#include "core/HsFilterSetting.h"
#include "lib/HsMeas/HsFftBand.h"
#include "lib/HsMeas/HsFilter.h"
#include "lib/HsMeas/HsFormulaAnal.h"
#include "lib/HsMeas/HsSaveText.h"
#include "lib/HsMeas/HsValueText.h"
#include "lib/base/HsConv.h"
#include "HsTest.h"
#include "HsTestTmd.h"

namespace fs = std::filesystem;

namespace
{
	using Fields = std::vector<std::string>;	// 表の1行を分けた項目

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ToUtf8
	// [機能]	パスを UTF-8 の std::string にする
	// [引数]	path	: パス
	// [戻値]	UTF-8 の文字列
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string ToUtf8(const fs::path& path)
	{
		const std::u8string	str	= path.u8string();
		return std::string(str.begin(), str.end());
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ReadAll
	// [機能]	ファイルの内容をそのまま全部読む
	// [引数]	path	: ファイル
	// [戻値]	ファイルの内容。開けなければ空
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string ReadAll(const fs::path& path)
	{
		std::ifstream		file(path, std::ios::binary);
		std::ostringstream	out;
		out << file.rdbuf();
		return out.str();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FromSjis
	// [機能]	CP932 の文字列を UTF-8 にする。正解の一覧は CP932
	// [引数]	str	: CP932 の文字列
	// [戻値]	UTF-8 の文字列
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string FromSjis(const std::string& str)
	{
		return CHsConv::SjisToUtf8(str.c_str()).GetData();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Table
	// [機能]	正解の一覧(タブ区切り)を読む
	// [引数]	path	: ファイル
	// [戻値]	行ごとの項目。空の行は除く
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::vector<Fields> Table(const fs::path& path)
	{
		std::vector<Fields>	out;
		std::istringstream	in(FromSjis(ReadAll(path)));
		std::string			line;
		// 1行ずつタブで分ける----------------------------------------------------------------------
		while (std::getline(in, line))
		{
			if (!line.empty() && line.back() == '\r')
				line.pop_back();
			Fields	f;
			size_t	nPos	= 0;
			for (;;)
			{
				const size_t	n	= line.find('\t', nPos);
				f.push_back(line.substr(nPos, n - nPos));
				if (n == std::string::npos)
					break;
				nPos = n + 1;
			}
			if (!line.empty())
				out.push_back(f);
		}
		return out;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Path
	// [機能]	フォルダーに UTF-8 のファイル名をつなぐ
	// [引数]	dir		: フォルダー
	//			strUtf8	: ファイル名
	// [戻値]	パス
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	fs::path Path(const fs::path& dir, const std::string& strUtf8)
	{
		return dir / std::u8string(strUtf8.begin(), strUtf8.end());
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SameHex
	// [機能]	正解の16進数のビット列と実数が、ビット単位で同じかを調べる
	// [引数]	strGolden	: 正解のビット列(16進数)
	//			d			: 今の値
	// [戻値]	true:同じ
	// [備考]	非数は種類を問わない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool SameHex(const std::string& strGolden, double d)
	{
		const unsigned long long	n	= std::strtoull(strGolden.c_str(), nullptr, 16);
		double						g	= 0.0;
		std::memcpy(&g, &n, sizeof(g));
		return std::memcmp(&g, &d, sizeof(d)) == 0 || (std::isnan(g) && std::isnan(d));
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	照合した数と不一致の数
	//-----------------------------------------------------------------------------------------------------------------
	struct Count
	{
		int		nDone	= 0;	// 比べた数
		int		nBad	= 0;	// 不一致の数

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	Count::Check
		// [機能]	比較の結果を数える。不一致は最初の10件を表示する
		// [引数]	bSame		: true:一致
		//			strWhat		: 項目の説明
		//			d			: 今の値
		//			strGolden	: 正解の値
		// [戻値]	なし
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void	Check(bool bSame, const std::string& strWhat, double d = 0.0, const std::string& strGolden = "")
		{
			++nDone;
			if (bSame)
				return;
			if (++nBad <= 10)
				std::printf("NG %s: %.17g golden %s\n", strWhat.c_str(), d, strGolden.c_str());
		}
		// 数を表示し、比べた数があって不一致がないことを確かめる
		void	Report(const char* pszName) const
		{
			std::printf("%s: %d compared, %d mismatches\n", pszName, nDone, nBad);
			HS_CHECK(nDone > 0 && nBad == 0);
		}
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	LoadData
	// [機能]	TMDを読み込み、成功を確かめる
	// [引数]	data	: 読み込み先
	//			path	: ファイル
	// [戻値]	true:成功、false:失敗
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool LoadData(CHsDataMF& data, const fs::path& path)
	{
		const bool	bOk	= data.Load(ToUtf8(path).c_str()) == EHsLoadResult::Ok;
		HS_CHECK(bOk);
		return bOk;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	RunFormula
	// [機能]	計算式のファイルを読み、全範囲で計算する
	// [引数]	data	: 対象のデータ
	//			path	: 計算式のファイル
	// [戻値]	true:成功、false:失敗
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool RunFormula(CHsDataMF& data, const fs::path& path)
	{
		CHsFormulaAnal	FA;
		const bool	bOk	= FA.Load(ToUtf8(path).c_str()) && FA.CalcSingleData(data, 0, data.GetSteps()) == EHsCalcResult::Ok;
		HS_CHECK(bOk);
		return bOk;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Positions
	// [機能]	表の項目から読み取り線の位置の配列を作る
	// [引数]	f		: 表の1行
	//			nFirst	: 最初の項目の番号
	// [戻値]	位置の配列。空の項目は除く
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	CHsInt64Array Positions(const Fields& f, size_t nFirst)
	{
		CHsInt64Array	a;
		for (size_t i = nFirst; i < f.size(); ++i)
		{
			if (!f[i].empty())
				a.Add(std::atoll(f[i].c_str()));
		}
		return a;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	KindIndex
	// [機能]	統計の種類の名前を番号にする
	// [引数]	str	: 名前
	// [戻値]	番号。ない名前は -1
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int KindIndex(const std::string& str)
	{
		static const char* const	NAME[]	= { "avg", "min", "max", "stdev", "sum", "sum2" };
		for (int i = 0; i < HS_STAT_KINDS; ++i)
		{
			if (str == NAME[i])
				return i;
		}
		return -1;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CompareStat
	// [機能]	統計の結果を正解と照合する
	// [引数]	aRow	: 正解の行。項目は case、segment、channel、tag、kind、hex の順
	//			result	: 今の結果
	//			strCase	: ケース名
	//			count	: 照合の数を加える先
	// [戻値]	なし
	// [備考]	チャンネル番号が負の行は、区間の条件の値
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void CompareStat(const std::vector<const Fields*>& aRow, const CHsStatResult& result, const std::string& strCase, Count& count)
	{
		for (const Fields* p : aRow)
		{
			const Fields&	f		= *p;
			const int64_t	nSeg	= std::atoll(f[1].c_str());
			const int		nCh		= std::atoi(f[2].c_str());
			const std::string	strWhat	= strCase + " seg " + f[1] + " ch " + f[2] + " " + f[4];
			if (nSeg < 0 || nSeg >= result.GetSegmentCount() || nCh >= result.GetChannelCount())
			{
				count.Check(false, strWhat + " (no value)");
				continue;
			}
			const double	d	= nCh < 0 ? result.GetCond(nSeg, nCh + HS_STAT_CONDS) : result.GetValue(KindIndex(f[4]), nSeg, nCh);
			count.Check(SameHex(f[5], d), strWhat, d, f[6]);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ByCase
	// [機能]	正解の表の行をケース名ごとにまとめる
	// [引数]	table	: 正解の表。1行目は見出し
	// [戻値]	ケース名ごとの行
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::map<std::string, std::vector<const Fields*>> ByCase(const std::vector<Fields>& table)
	{
		std::map<std::string, std::vector<const Fields*>>	map;
		for (size_t i = 1; i < table.size(); ++i)
			map[table[i][0]].push_back(&table[i]);
		return map;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Thin
	// [機能]	旧版の ClipData と同じく、範囲を切り出して間引いたデータを作る
	// [引数]	src			: 元のデータ
	//			nStart		: 開始位置
	//			nRange		: 範囲の点の数。0 なら最後まで
	//			nStep		: 間引きの間隔
	//			bCorrect	: true:遅れの補正をする
	//			bAvg		: true:平均をとる、false:先頭の値を使う
	//			dst			: 出力先
	// [戻値]	true:成功、false:読み込みの失敗
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool Thin(const CHsDataMF& src, int64_t nStart, int64_t nRange, int nStep, bool bCorrect, bool bAvg,
		CHsDataMF& dst)
	{
		// ヘッダーを作る---------------------------------------------------------------------------
		HSS_TMD_HEADER		header	= {};
		std::memcpy(header.szMagic, HS_TMD_MAGIC_MK1, HS_TMD_MAGIC_LEN);
		header.cSmpRateType	= static_cast<int8_t>(src.GetRateType());
		header.dwChNum		= static_cast<uint32_t>(src.GetChannels());
		header.dwStepSize	= src.GetStepSize();
		// 旧版の ClipData は、遅れ補正ありのとき最大の遅れを2回引く
		const int64_t	nOrg	= bCorrect ? src.GetSteps() - (src.GetAbsSteps() - src.GetSteps()) : src.GetAbsSteps();
		if (nRange == 0)
			nRange = nOrg - nStart;
		const int64_t	nNew	= nRange / nStep;
		header.dwStepNum	= static_cast<uint32_t>(nNew);
		header.fSmpRate		= src.GetRate() / static_cast<float>(nStep);
		// チャンネル情報を写す---------------------------------------------------------------------
		const size_t	nInfo	= header.dwChNum * sizeof(HSS_TMD_DATAINFO);
		std::vector<uint8_t>	image(sizeof(header) + nInfo + static_cast<size_t>(nNew) * header.dwStepSize);
		std::memcpy(image.data(), &header, sizeof(header));
		for (int x = 0; x < src.GetChannels(); ++x)
		{
			const CHsScaleData&	SC		= src.GetChannel(x);
			HSS_TMD_DATAINFO	info	= {};
			const CHsString		strTag	= CHsConv::Utf8ToSjis(SC.GetTagName());
			std::memcpy(info.szTagName, strTag.GetData(), std::min<size_t>(sizeof(info.szTagName), strTag.GetLength()));
			info.cDataType	= static_cast<int8_t>(SC.GetDataType());
			info.fSlope		= SC.GetSlope();
			info.fOffset	= SC.GetOffset();
			info.fMin		= SC.GetMin();
			info.fMax		= SC.GetMax();
			info.fZero		= SC.GetZero();
			info.fFull		= SC.GetFull();
			info.cDigit		= static_cast<int8_t>(SC.GetDigit());
			info.fMinLimit	= SC.GetMinLimit();
			info.fMaxLimit	= SC.GetMaxLimit();
			std::memcpy(image.data() + sizeof(header) + x * sizeof(info), &info, sizeof(info));
		}
		// 平均をとらないときは、記録値を写す-------------------------------------------------------
		if (!bAvg)
		{
			uint8_t*	pData	= image.data() + sizeof(header) + nInfo;
			for (int x = 0; x < src.GetChannels(); ++x)
			{
				const CHsScaleData&	SC	= src.GetChannel(x);
				for (int64_t y = 0; y < nNew; ++y)
				{
					int64_t	nPos	= nStart + y * nStep + (bCorrect ? src.GetDelaySteps(x) : 0);
					nPos = std::min(nPos, src.GetAbsSteps() - 1);
					std::memcpy(pData + y * header.dwStepSize + SC.GetOffsetInStep(),
						src.GetRawData() + nPos * header.dwStepSize + SC.GetOffsetInStep(), SC.GetDataSize());
				}
			}
		}
		// 読み込んで、平均をとるときは値を書く-----------------------------------------------------
		if (dst.LoadImage(image.data(), static_cast<int64_t>(image.size()), "thin.tmd") != EHsLoadResult::Ok)
			return false;
		if (bAvg)
		{
			for (int64_t y = 0; y < nNew; ++y)
			{
				for (int x = 0; x < src.GetChannels(); ++x)
				{
					double	dSum	= 0.0;
					for (int yy = 0; yy < nStep; ++yy)
						dSum += src.GetData(x, nStart + y * nStep - yy, bCorrect);
					dst.SetData(x, y, dSum / nStep, false);
				}
			}
		}
		return true;
	}

	// 統計=========================================================================================
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestGoldenStat
	// [機能]	統計の結果を旧版の結果と照合する
	// [引数]	golden	: 正解のフォルダー
	//			sample	: サンプルデータのフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestGoldenStat(const fs::path& golden, const fs::path& sample)
	{
		// 正解とデータの読み込み-------------------------------------------------------------------
		const std::vector<Fields>	cases	= Table(golden / "stat" / "stat_cases.tsv");
		const std::vector<Fields>	table	= Table(golden / "stat" / "stat.tsv");
		auto						rows	= ByCase(table);
		CHsDataMF	data;
		if (!LoadData(data, sample / "M1015.tmd"))
			return;
		// 補正ありの計算は、旧版と同じ値が読める写しで行う
		const CHsDataMF	clamped	= HsTestClampTail(data);
		Count	count;
		int		nCases	= 0;
		// ケースごとの区間の指定-------------------------------------------------------------------
		for (const Fields& c : cases)
		{
			const std::string&	strCase	= c[0];
			const bool			bDelay	= c[2] == "1";
			const std::string&	strKind	= c[3];
			CHsStatSegmentArray	aSeg;
			CHsStatResult		result;
			CHsDataMF			thin;
			const CHsDataMF*	pData	= bDelay ? &clamped : &data;
			bool				bOk		= false;
			if (strKind == "range")
			{
				bOk = HsStatFromLines(data, bDelay, Positions(c, 6), std::atoi(c[4].c_str()), std::atoi(c[5].c_str()), aSeg);
			}
			else if (strKind == "dur")
			{
				bOk = HsStatBetweenLines(data, bDelay, Positions(c, 5), c[4] == "1", aSeg);
			}
			else if (strKind == "multi")
			{
				CHsCalcRangeInfo	info;
				HS_CHECK(info.Load(ToUtf8(Path(sample, c[4])).c_str(), true));
				bOk = HsStatMulti(data, bDelay, info, Positions(c, 5), aSeg);
			}
			// 範囲の切り出しと間引きをしたデータで計算する
			else
			{
				HS_CHECK(Thin(clamped, std::atoll(c[4].c_str()), std::atoll(c[5].c_str()),
					std::atoi(c[6].c_str()), true, c[7] == "1", thin));
				pData	= &thin;
				bOk		= aSeg.Add(HsStatSegment{ 0, thin.GetAbsSteps() }) == 0;
			}
			// 結果の照合---------------------------------------------------------------------------
			++nCases;
			const auto&	aRow	= rows[strCase];
			HS_CHECK(!aRow.empty());
			if (!aRow.empty() && (*aRow[0])[1] == "-1")
			{
				count.Check(!bOk, strCase + " (must fail)");
				continue;
			}
			if (!bOk || HsCalcStat(*pData, aSeg, bDelay, result) != EHsAnalResult::Ok)
			{
				count.Check(false, strCase + " (failed)");
				continue;
			}
			HS_CHECK(static_cast<int64_t>(aRow.size())
				== result.GetSegmentCount() * (result.GetChannelCount() * HS_STAT_KINDS + HS_STAT_CONDS));
			CompareStat(aRow, result, strCase, count);
		}
		std::printf("stat: %d cases\n", nCases);
		count.Report("stat");
	}

	// 積算=========================================================================================
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestGoldenInteg
	// [機能]	積算の結果を旧版の結果と照合する
	// [引数]	golden	: 正解のフォルダー
	//			sample	: サンプルデータのフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestGoldenInteg(const fs::path& golden, const fs::path& sample)
	{
		// 正解の読み込み---------------------------------------------------------------------------
		const std::vector<Fields>	cases	= Table(golden / "integ" / "integ_cases.tsv");
		const std::vector<Fields>	table	= Table(golden / "integ" / "integ.tsv");
		const std::vector<Fields>	stat	= Table(golden / "integ" / "integ_stat.tsv");
		auto	rows		= ByCase(table);
		auto	statRows	= ByCase(stat);
		Count	count, countStat;
		// ケースごとのデータと積算の定義の準備-----------------------------------------------------
		for (const Fields& c : cases)
		{
			const std::string&	strCase	= c[0];
			CHsDataMF			org;
			if (!LoadData(org, sample / c[1]))
				continue;
			// 計算式と、補正ありの積算は、旧版と同じ値が読める写しで行う
			CHsDataMF			data	= HsTestClampTail(org);
			if (!c[2].empty() && !RunFormula(data, Path(sample, c[2])))
				continue;
			if (c[4] != "1")
				HsTestRestoreTail(data, org);
			CHsIntegralDataArray	idc;
			const fs::path	idcPath	= c[3] == "limits.idc" ? golden / "synth" / c[3] : Path(sample, c[3]);
			HS_CHECK(idc.Load(ToUtf8(idcPath).c_str()));
			// 積算と照合---------------------------------------------------------------------------
			CHsIntegResult	result;
			CHsString		strError;
			const EHsAnalResult	eResult	= HsCalcIntegrate(data, idc, Positions(c, 5), c[4] == "1", result, nullptr, &strError);
			for (const Fields* p : rows[strCase])
			{
				const Fields&		f		= *p;
				const std::string&	kind	= f[5];
				const int			nPos	= std::atoi(f[1].c_str());
				const int			nStep	= std::atoi(f[2].c_str());
				const int			nItem	= std::atoi(f[3].c_str());
				const std::string	strWhat	= strCase + " " + f[1] + " " + f[2] + " " + f[3] + " " + kind;
				if (kind == "result")
				{
					count.Check((eResult == EHsAnalResult::Ok) == (f[6] == "1"), strWhat + " " + strError.GetData());
				}
				else if (kind == "step_start")
				{
					const bool	bOk	= nItem < result.GetStepStartCount() && result.GetStepStart(nItem) == std::atoll(f[6].c_str())
						&& result.GetStepType(nItem) + 1 == nStep;
					count.Check(bOk, strWhat);
				}
				else if (nPos >= result.GetPositionCount() || nStep >= result.GetStepCount() || nItem >= result.GetItemCount())
				{
					count.Check(false, strWhat + " (no value)");
				}
				else
				{
					const double	d	= kind == "sum" ? result.GetSum(nPos, nStep, nItem) : result.GetValue(nPos, nStep, nItem);
					count.Check(SameHex(f[6], d), strWhat, d, f[7]);
				}
			}
			if (!statRows[strCase].empty())
				CompareStat(statRows[strCase], result.GetStat(), strCase, countStat);
		}
		std::printf("integ: %d cases\n", static_cast<int>(cases.size()));
		count.Report("integ");
		countStat.Report("integ_stat");
	}

	// フィルター===================================================================================
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	NaiveSmooth
	// [機能]	移動平均と中央値を素朴に計算する
	// [引数]	data	: 対象のデータ
	//			param	: フィルターの指定
	//			k		: 出力の点の番号(開始位置から)
	//			fOut	: 結果を受け取る
	// [戻値]	true:成功、false:有効な値がない
	// [備考]	データの先頭より前、終わりより後ろ、無効値は含めない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool NaiveSmooth(const CHsDataMF& data, const HsFilterParam& param, int64_t k, float& fOut)
	{
		std::vector<float>	a;
		double				dTotal	= 0.0;
		const int64_t		nFirst	= param.nStart + k - param.nAvgCount / 2;
		for (int64_t nPos = std::max<int64_t>(0, nFirst); nPos < nFirst + param.nAvgCount && nPos < data.GetAbsSteps(); ++nPos)
		{
			double	d	= 0.0;
			if (data.GetData(param.nChannel, nPos, d, false) && static_cast<float>(d) != FLT_MAX)
			{
				a.push_back(static_cast<float>(d));
				dTotal += a.back();
			}
		}
		if (a.empty())
			return false;
		std::sort(a.begin(), a.end());
		fOut = param.eType == EHsFilterType::Median ? a[a.size() / 2]
			: static_cast<float>(dTotal / static_cast<double>(a.size()));
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	NaiveCalculus
	// [機能]	微分と積分を素朴に計算する
	// [引数]	data	: 対象のデータ
	//			param	: フィルターの指定
	//			k		: 出力の点の番号(開始位置から)
	//			fOut	: 結果を受け取る
	// [戻値]	true
	// [備考]	データの先頭の微分は、次の点と同じ
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool NaiveCalculus(const CHsDataMF& data, const HsFilterParam& param, int64_t k, float& fOut)
	{
		double	d1	= 0.0;
		double	d2	= 0.0;
		if (param.eType == EHsFilterType::Differential)
		{
			const int64_t	nPos	= std::max<int64_t>(param.nStart + k, 1);
			const bool		b1		= data.GetData(param.nChannel, nPos - 1, d1, false);
			const bool		b2		= data.GetData(param.nChannel, nPos, d2, false);
			fOut = b1 && b2 ? static_cast<float>((static_cast<double>(static_cast<float>(d2)) - static_cast<float>(d1)) * param.dValue1)
				: data.GetChannel(param.nChannel).GetMinLimit();
			return true;
		}
		for (int64_t i = param.nStart; i <= param.nStart + k; ++i)
		{
			d2 += data.GetData(param.nChannel, i, d1, false) ? static_cast<float>(d1) / param.dValue1 : 0.0;
		}
		fOut = static_cast<float>(d2);
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SimulateWrite
	// [機能]	フィルターの結果を書いた後のデータを、行を式で求めて作る
	// [引数]	data	: フィルターの後のデータ
	//			param	: フィルターの指定
	//			nDst	: 結果のチャンネル番号
	//			afVal	: 有効な点の値
	//			bOld	: true:旧版の行の式、false:今の行の式
	// [戻値]	作ったデータ
	// [備考]	有効範囲外の点は、遅れ補正をした位置に書く。遅れが正のチャンネルの末尾では、書く行が旧版と違う
	//			(旧版は行 GetSteps()-1 に重ねて書き、今は行 GetSteps()-1+遅れ までの行に書く)。
	//			新しいチャンネルが全部 0 の状態から書き直す。値は有効な点が afVal、無効な点は元の値
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	CHsDataMF SimulateWrite(const CHsDataMF& data, const HsFilterParam& param, int nDst, const CHsFloatArray& afVal, bool bOld)
	{
		// 結果のチャンネルを 0 にする--------------------------------------------------------------
		CHsDataMF			out		= data;
		const CHsScaleData&	SC		= data.GetChannel(nDst);
		const int64_t		nAbs	= data.GetAbsSteps();
		const int64_t		nSteps	= data.GetSteps();
		const int64_t		nOff	= data.GetDelaySteps(param.nChannel);
		const int64_t		nLast	= nSteps - 1 + (bOld ? 0 : std::max<int64_t>(nOff, 0));
		for (int64_t y = 0; y < nAbs; ++y)
			std::memset(out.GetStepData(y) + SC.GetOffsetInStep(), 0, static_cast<size_t>(SC.GetDataSize()));
		// 点ごとに書く行と値を決める---------------------------------------------------------------
		for (int64_t k = 0; k < afVal.GetSize(); ++k)
		{
			const int64_t	i		= param.nStart + k;
			double			dSrc	= 0.0;
			int64_t			nRow	= i;
			double			dVal	= afVal[k];
			if (!data.GetData(param.nChannel, i, dSrc, false))
			{
				nRow	= std::min(i + nOff, nLast);
				nRow	= nRow < 0 ? nAbs - 1 : nRow;
				dVal	= dSrc;
			}
			out.SetData(nDst, nRow, dVal, false);
		}
		return out;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestGoldenFilter
	// [機能]	フィルターの結果を旧版の結果と照合する
	// [引数]	golden	: 正解のフォルダー
	//			sample	: サンプルデータのフォルダー
	// [戻値]	なし
	// [備考]	周波数フィルターは正解と比べない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestGoldenFilter(const fs::path& golden, const fs::path& sample)
	{
		// 正解の読み込みと集計の準備---------------------------------------------------------------
		static const char* const	TYPE[]	= { "movavg", "median", "lopass", "hipass", "bandpass", "diff", "integ" };
		const std::vector<Fields>	cases	= Table(golden / "filter" / "filter_cases.tsv");
		const std::vector<Fields>	table	= Table(golden / "filter" / "filter.tsv");
		std::map<std::string, const Fields*>	info;
		for (size_t i = 1; i < table.size(); ++i)
			info[table[i][0]] = &table[i];
		std::map<std::string, CHsDataMF>	cache;
		int		nCases	= 0;
		int		nBad	= 0;
		int		nFreq	= 0;	// 周波数フィルターは旧版と結果が違うので、正解データとは比べない(TestFilterFixed)
		int		nTail	= 0;	// 正解データの代わりに素朴な計算と比べた末尾の点
		int		nHeadAll	= 0;	// 同じく先頭の点(旧版はデータの先頭より前に最後の値を使う)
		int		nPart		= 0;	// 終わりを指定した移動平均と中央値
		int		nMoved		= 0;	// 遅れの分の行に書くようになったので、旧版と違う行
		// ケースごとの処理-------------------------------------------------------------------------
		for (const Fields& c : cases)
		{
			const std::string&	strCase	= c[0];
			const std::string	strKey	= c[1] + "|" + (c.size() > 8 ? c[8] : "");
			// データは、ファイルと計算式の組ごとに1回だけ用意する
			if (!cache.count(strKey))
			{
				CHsDataMF	data;
				const fs::path	tmd	= c[1] == "synth_wave.tmd" ? golden / "synth" / c[1] : sample / c[1];
				if (!LoadData(data, tmd))
					continue;
				if (c.size() > 8 && !c[8].empty())
				{
					// 計算式は旧版と同じ値が読める写しで行う。フィルターは補正なしで読むので元に戻す
					CHsDataMF	work	= HsTestClampTail(data);
					RunFormula(work, Path(sample, c[8]));
					HsTestRestoreTail(work, data);
					data = work;
				}
				cache[strKey] = data;
			}
			// 条件の設定と実行---------------------------------------------------------------------
			CHsDataMF	data	= cache[strKey];
			HsFilterParam	param;
			for (int i = 0; i < 7; ++i)
			{
				if (c[3] == TYPE[i])
					param.eType = static_cast<EHsFilterType>(i);
			}
			param.nChannel	= data.Tag2Index(c[2].c_str());
			param.nStart	= std::atoll(c[4].c_str());
			param.nEnd		= std::atoll(c[5].c_str());
			param.nAvgCount	= std::atoi(c[6].c_str());
			param.dValue1	= std::atof(c[6].c_str());
			param.dValue2	= std::atof(c[7].c_str());
			const int	nChannels	= data.GetChannels();
			CHsFloatArray	values;
			++nCases;
			// 旧版の移動平均と中央値は、終わりの指定が効かない。最後までの結果を正解と比べ、終わりを指定した結果は、
			// その先頭の部分と同じで、範囲の外に書かないことを確かめる
			if ((param.eType == EHsFilterType::MovingAvg || param.eType == EHsFilterType::Median) && param.nEnd > 0)
			{
				CHsDataMF		part	= data;
				CHsDataMF		full	= data;
				CHsFloatArray	afPart, afFull;
				const int64_t	nEnd	= param.nEnd;
				HS_CHECK(nEnd < data.GetAbsSteps() && HsApplyFilter(part, param, "FLT_OUT", nullptr, &afPart) == EHsAnalResult::Ok);
				param.nEnd = 0;
				HS_CHECK(HsApplyFilter(full, param, "FLT_OUT", nullptr, &afFull) == EHsAnalResult::Ok);
				HS_CHECK(afPart.GetSize() == nEnd - param.nStart && afFull.GetSize() == data.GetAbsSteps() - param.nStart
					&& std::memcmp(afPart.GetData(), afFull.GetData(), static_cast<size_t>(afPart.GetSize()) * 4) == 0);
				const CHsScaleData&	SC		= part.GetChannel(nChannels);
				bool				bZero	= true;
				for (int64_t y = nEnd; y < part.GetAbsSteps() && data.GetDelaySteps(param.nChannel) == 0; ++y)
				{
					const uint8_t*	p	= part.GetRawData() + y * part.GetStepSize() + SC.GetOffsetInStep();
					for (int i = 0; i < SC.GetDataSize(); ++i)
						bZero = bZero && p[i] == 0;
				}
				HS_CHECK(bZero);
				++nPart;
			}
			const EHsAnalResult	eResult	= HsApplyFilter(data, param, "FLT_OUT", nullptr, &values);
			const Fields&		f		= *info[strCase];
			if (eResult != EHsAnalResult::Ok || data.GetChannels() != nChannels + 1)
			{
				std::printf("NG filter %s: failed %d\n", strCase.c_str(), static_cast<int>(eResult));
				++nBad;
				continue;
			}
			if (param.eType == EHsFilterType::LowPass || param.eType == EHsFilterType::HighPass
				|| param.eType == EHsFilterType::BandPass)
			{
				++nFreq;
				continue;
			}
			// 旧版と違う先頭と末尾の点の数---------------------------------------------------------
			const bool		bSmooth	= param.eType == EHsFilterType::MovingAvg || param.eType == EHsFilterType::Median;
			const bool		bDiff	= param.eType == EHsFilterType::Differential;
			// 移動平均と中央値は、末尾の「点数 - 1」点が末尾の余白の影響を受ける
			const int64_t	nSame	= bSmooth ? std::max<int64_t>(0, values.GetSize() - (param.nAvgCount - 1))
				: values.GetSize() - (bDiff ? 0 : 1);		// 旧版は、積分の末尾の点を計算しない
			// 窓がデータの先頭より前にかかる点は、旧版と違う
			const int64_t	nHead	= bSmooth ? std::clamp<int64_t>(param.nAvgCount / 2 - param.nStart, 0, values.GetSize())
				: bDiff ? 1 : 0;		// 旧版は、微分の先頭の点を計算しない
			nHeadAll += static_cast<int>(nHead);
			CHsDataMF		expect	= data;
			// 書き戻しの順も再現する(無効な点は遅れ補正をした位置に書くので、他の点に重なることがある)
			for (int64_t k = 0; (nHead > 0 || nSame < values.GetSize()) && k < values.GetSize(); ++k)
			{
				float	f	= values[k];
				if ((k < nHead || k >= nSame) && (bSmooth ? NaiveSmooth(data, param, k, f) : NaiveCalculus(data, param, k, f)))
				{
					nTail += k >= nSame;
					const float	v	= values[k];
					HS_CHECK(std::memcmp(&f, &v, 4) == 0 || (std::isnan(f) && std::isnan(v)));
				}
				double	dSrc	= 0.0;
				const bool	bValid	= data.GetData(param.nChannel, param.nStart + k, dSrc, false);
				expect.SetData(nChannels, param.nStart + k, bValid ? static_cast<double>(f) : dSrc, !bValid);
			}
			// 旧版の結果の読み込みと、大きさの確認-------------------------------------------------
			const std::string	res		= ReadAll(golden / "filter" / (strCase + ".res"));
			const std::string	raw		= ReadAll(golden / "filter" / (strCase + ".raw"));
			const CHsScaleData&	SC		= data.GetChannel(nChannels);
			const size_t		nSize	= static_cast<size_t>(SC.GetDataSize());
			HS_CHECK(values.GetSize() == std::atoll(f[9].c_str()));
			HS_CHECK(SC.GetDataType() == std::atoi(f[10].c_str()));
			HS_CHECK(data.GetAbsSteps() == std::atoll(f[11].c_str()));
			HS_CHECK(res.size() == static_cast<size_t>(values.GetSize()) * 4);
			HS_CHECK(raw.size() == static_cast<size_t>(data.GetAbsSteps()) * nSize);
			int64_t	nResDiff	= 0;
			double	dMaxDiff	= 0.0;
			double	dMaxRes		= 0.0;
			// 結果の値を比べる---------------------------------------------------------------------
			for (int64_t i = nHead; i < nSame && res.size() >= static_cast<size_t>(i + 1) * 4; ++i)
			{
				float	g	= 0.0f;
				std::memcpy(&g, res.data() + i * 4, 4);
				const float	v	= values[i];
				dMaxRes = std::max(dMaxRes, std::fabs(static_cast<double>(g)));
				if (std::memcmp(&g, &v, 4) != 0 && !(std::isnan(g) && std::isnan(v)))
				{
					++nResDiff;
					dMaxDiff = std::max(dMaxDiff, std::fabs(static_cast<double>(g) - v));
				}
			}
			// 旧版の行の式で正解データが再現でき、今の行の式で結果が再現できること
			CHsFloatArray	old;
			HS_CHECK(old.SetSize(values.GetSize()) && res.size() == static_cast<size_t>(old.GetSize()) * 4);
			std::memcpy(&old[0], res.data(), std::min(res.size(), static_cast<size_t>(old.GetSize()) * 4));
			const CHsDataMF	oldRows	= SimulateWrite(data, param, nChannels, old, true);
			const CHsDataMF	newRows	= SimulateWrite(data, param, nChannels, values, false);
			const int64_t	nDelay	= data.GetDelaySteps(param.nChannel);
			const auto		Row		= [&](const CHsDataMF& mf, int64_t y)
			{
				return mf.GetRawData() + y * mf.GetStepSize() + SC.GetOffsetInStep();
			};
			// 書き込まれた生の値を行ごとに比べる---------------------------------------------------
			int64_t	nRawDiff	= 0;
			int64_t	nRawMax		= 0;
			for (int64_t y = 0; y < data.GetAbsSteps() && raw.size() >= static_cast<size_t>(y + 1) * nSize; ++y)
			{
				const uint8_t*	p	= data.GetRawData() + y * data.GetStepSize() + SC.GetOffsetInStep();
				// 先頭と末尾は素朴な計算の値を書いたものと同じ
				const bool		bNew	= (y >= param.nStart && y < param.nStart + nHead)
					|| (y >= param.nStart + nSame && y < param.nStart + values.GetSize());
				const void*		pWant	= bNew
					? static_cast<const void*>(expect.GetRawData() + y * expect.GetStepSize() + SC.GetOffsetInStep())
					: static_cast<const void*>(raw.data() + y * nSize);
				HS_CHECK(std::memcmp(Row(oldRows, y), raw.data() + y * nSize, nSize) == 0);
				HS_CHECK(std::memcmp(Row(newRows, y), p, nSize) == 0);
				// 遅れの分の行に書くようになった行は、式の値と比べる
				if (!bNew && nDelay > 0 && y >= data.GetSteps() - 1 && y < data.GetSteps() + nDelay
					&& std::memcmp(Row(oldRows, y), Row(newRows, y), nSize) != 0)
				{
					pWant = Row(newRows, y);
					++nMoved;
				}
				if (std::memcmp(p, pWant, nSize) != 0)
				{
					++nRawDiff;
					if (SC.GetDataType() == HS_TMD_TYPE_S16)
					{
						int16_t	a, b;
						std::memcpy(&a, p, 2);
						std::memcpy(&b, raw.data() + y * 2, 2);
						nRawMax = std::max<int64_t>(nRawMax, std::abs(a - b));
					}
				}
			}
			// 不一致の表示-------------------------------------------------------------------------
			if (nResDiff || nRawDiff)
			{
				++nBad;
				std::printf("NG filter %s: res %lld diff max %.3g (ratio %.3g), raw %lld diff max %lld\n", strCase.c_str(),
					static_cast<long long>(nResDiff), dMaxDiff, dMaxRes > 0 ? dMaxDiff / dMaxRes : 0.0,
					static_cast<long long>(nRawDiff), static_cast<long long>(nRawMax));
			}
		}
		// 全体の集計-------------------------------------------------------------------------------
		std::printf("filter: %d cases (%d frequency cases not compared, %d head points, %d tail points, %d moved rows), %d mismatches\n",
			nCases, nFreq, nHeadAll, nTail, nMoved, nBad);
		HS_CHECK(nCases == 153 && nBad == 0 && nHeadAll > 0 && nTail > 0 && nMoved == 5 && nPart > 0);
	}

	// 2次元頻度====================================================================================
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestGoldenHist
	// [機能]	2次元頻度の結果を旧版の結果と照合する
	// [引数]	golden	: 正解のフォルダー
	//			sample	: サンプルデータのフォルダー
	// [戻値]	なし
	// [備考]	旧版は、Xが上限と等しい点を次の行の先頭に数え、Yが上限と等しい点や最後の行の点は数えない。
	//			その点を最後の区分に移してから比べる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestGoldenHist(const fs::path& golden, const fs::path& sample)
	{
		const std::vector<Fields>	cases	= Table(golden / "hist" / "hist_cases.tsv");
		int	nBad	= 0;
		int	nEdge	= 0;		// 旧版が隣の行に数えた点の数
		for (const Fields& c : cases)
		{
			CHsDataMF	data;
			const fs::path	tmd	= c[1] == "synth_hist.tmd" ? golden / "synth" / c[1] : sample / c[1];
			if (!LoadData(data, tmd))
				continue;
			// 軸の設定-----------------------------------------------------------------------------
			HsHist2DAxis	axis[2];
			for (int i = 0; i < 2; ++i)
			{
				const size_t	k	= 2 + i * 5;
				axis[i].nChannel	= data.Tag2Index(c[k].c_str());
				axis[i].dFrom		= std::atof(c[k + 1].c_str());
				axis[i].dTo			= std::atof(c[k + 2].c_str());
				axis[i].dTick		= std::atof(c[k + 3].c_str());
				axis[i].nBins		= std::atoi(c[k + 4].c_str());
				if (axis[i].nBins > 0)
					HsHist2DCalcTick(axis[i]);
				else
					HsHist2DCalcBins(axis[i]);
			}
			// 頻度の計算---------------------------------------------------------------------------
			const int64_t	nStart	= std::atoll(c[12].c_str());
			int64_t			nEnd	= std::atoll(c[13].c_str());
			if (nEnd == 0)
				nEnd = data.GetSteps();
			CHsHist2DResult	result;
			if (HsCalcHist2D(data, axis[0], axis[1], nStart, nEnd, result) != EHsAnalResult::Ok)
			{
				std::printf("NG hist %s: failed\n", c[0].c_str());
				++nBad;
				continue;
			}
			// 正解の度数と比べる-------------------------------------------------------------------
			const std::string	bin		= ReadAll(golden / "hist" / (c[0] + ".u32"));
			bool				bSame	= bin.size() == static_cast<size_t>(result.GetRows()) * result.GetColumns() * 4;
			std::vector<int64_t>	anMoved(static_cast<size_t>(result.GetRows()) * result.GetColumns(), 0);	// 旧版からの増減
			for (int64_t i = nStart; i < nEnd; ++i)
			{
				double	dX	= 0.0;
				double	dY	= 0.0;
				if (data.GetData(axis[0].nChannel, i, dX, true) && data.GetData(axis[1].nChannel, i, dY, true)
					&& (dX == axis[0].dTo || dY == axis[1].dTo))
				{
					// 旧版の番号。上限と等しい値は、区分の数と同じになる
					const auto		Old		= [](double d, const HsHist2DAxis& a)
					{
						return d < a.dFrom ? 0 : d > a.dTo ? a.nBins - 1 : static_cast<int>((d - a.dFrom) / a.dTick);
					};
					const int		nCol	= Old(dX, axis[0]);
					const int		nRow	= Old(dY, axis[1]);
					const size_t	nOld	= static_cast<size_t>(nRow) * axis[0].nBins + nCol;
					const size_t	nNew	= static_cast<size_t>(std::min(nRow, axis[1].nBins - 1)) * axis[0].nBins
						+ std::min(nCol, axis[0].nBins - 1);
					if (nOld != nNew)
					{
						if (nOld < anMoved.size())
							--anMoved[nOld];
						++anMoved[nNew];
						++nEdge;
					}
				}
			}
			for (int y = 0; bSame && y < result.GetRows(); ++y)
			{
				for (int x = 0; bSame && x < result.GetColumns(); ++x)
				{
					uint32_t	g	= 0;
					std::memcpy(&g, bin.data() + (static_cast<size_t>(y) * result.GetColumns() + x) * 4, 4);
					bSame = g + anMoved[static_cast<size_t>(y) * result.GetColumns() + x] == result.GetCount(y, x);
				}
			}
			if (!bSame)
			{
				std::printf("NG hist %s\n", c[0].c_str());
				++nBad;
			}
		}
		std::printf("hist: %d cases, %d points at the upper limit, %d mismatches\n", static_cast<int>(cases.size()), nEdge, nBad);
		HS_CHECK(cases.size() == 12 && nBad == 0 && nEdge > 0);
	}

	// 設定ファイル=================================================================================
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SameRange
	// [機能]	2つの計算範囲の指定が同じかを調べる
	// [引数]	a	: 比べる指定
	//			b	: 比べる指定
	// [戻値]	true:同じ
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool SameRange(const CHsCalcRangeInfo& a, const CHsCalcRangeInfo& b)
	{
		if (a.m_nRangeType != b.m_nRangeType || a.GetMultiCount() != b.GetMultiCount()
			|| a.m_nIntegrateStep != b.m_nIntegrateStep || a.m_nDispTrendStep != b.m_nDispTrendStep)
			return false;
		for (int i = 0; i <= a.GetMultiCount(); ++i)
		{
			// [0] の遅れは旧版の保存で失われる
			if ((i > 0 && a.m_daDelay[i] != b.m_daDelay[i]) || a.m_daRange[i] != b.m_daRange[i])
				return false;
		}
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SameIdc
	// [機能]	2つの積算の定義が同じかを調べる
	// [引数]	a	: 比べる定義
	//			b	: 比べる定義
	// [戻値]	true:同じ
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool SameIdc(const CHsIntegralDataArray& a, const CHsIntegralDataArray& b)
	{
		// 全体と計算範囲---------------------------------------------------------------------------
		if (a.GetSize() != b.GetSize() || a.StepCount() != b.StepCount() || a.m_naType.GetSize() != b.m_naType.GetSize()
			|| !SameRange(a.m_rngInfo, b.m_rngInfo))
			return false;
		// 項目ごと---------------------------------------------------------------------------------
		for (int64_t i = 0; i < a.GetSize(); ++i)
		{
			const CHsIntegralData&	x	= a[i];
			const CHsIntegralData&	y	= b[i];
			if (!(x.m_strName == y.m_strName) || !(x.m_strTag == y.m_strTag) || !(x.m_strUnit == y.m_strUnit)
				|| !(x.m_strFunc == y.m_strFunc) || x.m_fMulVal != y.m_fMulVal || x.m_fAddVal != y.m_fAddVal
				|| x.m_nDecimals != y.m_nDecimals || x.m_bUseLowLimit != y.m_bUseLowLimit
				|| x.m_bUseHighLimit != y.m_bUseHighLimit || x.m_fLowLimit != y.m_fLowLimit || x.m_fHighLimit != y.m_fHighLimit)
				return false;
		}
		// ステップ名と位置-------------------------------------------------------------------------
		for (int i = 0; i < a.StepCount(); ++i)
		{
			if (!(a.m_straStep[i] == b.m_straStep[i]))
				return false;
		}
		for (int64_t i = 0; i < a.m_naType.GetSize(); ++i)
		{
			if (a.m_naType[i] != b.m_naType[i] || a.m_daPos[i] != b.m_daPos[i])
				return false;
		}
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestConfigFiles
	// [機能]	設定ファイルを保存して読み直し、内容が同じことを確かめる
	// [引数]	sample	: サンプルデータのフォルダー
	// [戻値]	なし
	// [備考]	サンプルがないファイルは飛ばす
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestConfigFiles(const fs::path& sample)
	{
		const std::string	strTemp	= ToUtf8(fs::temp_directory_path() / HsTestTempName(u8"analysis.cfg"));
		int	nFiles	= 0;
		// 積算の定義-------------------------------------------------------------------------------
		for (const char* psz : { "M1015.idc", "M1015_2.idc" })
		{
			if (!fs::exists(sample / psz))
				continue;
			CHsIntegralDataArray	a, b;
			HS_CHECK(a.Load(ToUtf8(sample / psz).c_str()));
			HS_CHECK(a.Save(strTemp.c_str()));
			HS_CHECK(b.Load(strTemp.c_str()));
			HS_CHECK(SameIdc(a, b));
			++nFiles;
		}
		// 計算範囲の指定---------------------------------------------------------------------------
		for (const char* psz : { "M1015.mcc", "M1015off44.MCC", "TEST.mcc" })
		{
			if (!fs::exists(sample / psz))
				continue;
			CHsCalcRangeInfo	a, b;
			HS_CHECK(a.Load(ToUtf8(sample / psz).c_str(), true));
			HS_CHECK(a.Save(strTemp.c_str()));
			HS_CHECK(b.Load(strTemp.c_str(), true));
			HS_CHECK(a.IsMulti() && SameRange(a, b));
			++nFiles;
		}
		// 2次元頻度の軸----------------------------------------------------------------------------
		const fs::path	mhc	= Path(sample, "車速-エンジン回転.mhc");
		if (fs::exists(mhc) && fs::exists(sample / "M1015.tmd"))
		{
			CHsDataMF	data;
			HsHist2DAxis	x, y, x2, y2;
			LoadData(data, sample / "M1015.tmd");
			HS_CHECK(HsHist2DLoad(ToUtf8(mhc).c_str(), data, x, y));
			HS_CHECK(x.nChannel >= 0 && y.nChannel >= 0);
			HS_CHECK(HsHist2DSave(strTemp.c_str(), data, x, y));
			HS_CHECK(HsHist2DLoad(strTemp.c_str(), data, x2, y2));
			HS_CHECK(x.nChannel == x2.nChannel && x.dFrom == x2.dFrom && x.dTo == x2.dTo && x.dTick == x2.dTick && x.nBins == x2.nBins);
			HS_CHECK(y.nChannel == y2.nChannel && y.dFrom == y2.dFrom && y.dTo == y2.dTo && y.dTick == y2.dTick && y.nBins == y2.nBins);
			++nFiles;
		}
		std::printf("config: %d files\n", nFiles);
		std::error_code	ec;
		fs::remove(std::u8string(strTemp.begin(), strTemp.end()), ec);
	}

	// 異常な指定、表の文字列=======================================================================
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	CancelAtクラスの宣言、指定した回数の後に中止を返す進捗の受け手
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CancelAt : public IHsProgress
	{
	public:
		// 続行を返す回数を指定する
		explicit CancelAt(int n) : m_nLeft(n)		{}
		// 進捗の通知。残りの回数がなくなれば false(中止)を返す
		bool	OnProgress(int64_t, int64_t) override	{ return m_nLeft-- > 0;	}
	private:
		int		m_nLeft;	// 続行を返す残りの回数
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	StageLogクラスの宣言、段の通知を覚える進捗の受け手
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class StageLog : public IHsProgress
	{
	public:
		void	OnStage(const HsProgressStage& stage) override	{ m_last = stage; ++m_nStages;	}
		bool	OnProgress(int64_t, int64_t) override			{ return true;	}
		HsProgressStage	m_last;				// 最後の通知
		int				m_nStages	= 0;	// 通知の回数
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	WriteText
	// [機能]	文字列をファイルに書き出す
	// [引数]	strPath	: ファイル(UTF-8)
	//			psz		: 書き出す内容
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void WriteText(const std::string& strPath, const char* psz)
	{
		std::ofstream	file(fs::path(std::u8string(strPath.begin(), strPath.end())), std::ios::binary);
		file << psz;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestEdge
	// [機能]	区間、表、積算、2次元頻度、フィルターの異常な指定と端の場合を確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestEdge()
	{
		// フィルターの値の初期値。周波数に合うきりのよい値-----------------------------------------
		const auto	Initial	= [](EHsFilterType eType, int nIndex, double dRateHz)
		{
			return HsDefaultFilterValue(eType, nIndex, dRateHz);
		};
		HS_CHECK(Initial(EHsFilterType::LowPass, 0, 100.0) == 10.0);
		HS_CHECK(Initial(EHsFilterType::HighPass, 0, 100.0) == 1.0);
		HS_CHECK(Initial(EHsFilterType::BandPass, 0, 40.0) == 2.0 && Initial(EHsFilterType::BandPass, 1, 40.0) == 0.2);
		HS_CHECK(Initial(EHsFilterType::LowPass, 0, 1.0) == 0.1);
		HS_CHECK(Initial(EHsFilterType::LowPass, 0, 1.0 / 60.0) == 0.001);
		HS_CHECK(Initial(EHsFilterType::Differential, 0, 100.0) == 1.0 && Initial(EHsFilterType::Integral, 0, 100.0) == 1.0);
		for (const double dRate : { 0.0, -1.0, std::nan("") })
		{
			HS_CHECK(Initial(EHsFilterType::LowPass, 0, dRate) == 1.0);
		}

		// 並列に走る他の試験と重ならないフォルダー
		const fs::path	dir	= fs::temp_directory_path() / HsTestTempName(u8"hs_analysis");
		fs::create_directories(dir);
		// 有効範囲を持つ2チャンネルのデータ--------------------------------------------------------
		CHsDataMF		data;
		HSS_TMD_DATAINFO	a	= HsTestInfo("A");
		HSS_TMD_DATAINFO	b	= HsTestInfo("B");
		a.fMinLimit = b.fMinLimit = 0.0f;
		a.fMaxLimit = b.fMaxLimit = 100.0f;
		HS_CHECK(HsTestLoadU16(data, dir, { a, b }, { 1, 2, 3, 4, 5, 6, 7, 8 }));

		// 区間-------------------------------------------------------------------------------------
		CHsStatSegmentArray	aSeg;
		CHsInt64Array		aPos;
		CHsStatResult		result;
		HS_CHECK(!HsStatBetweenLines(data, true, aPos, false, aSeg));
		aPos.Add(3);
		aPos.Add(1);
		HS_CHECK(!HsStatBetweenLines(data, true, aPos, false, aSeg));				// 逆
		HS_CHECK(HsCalcStat(data, aSeg, true, result) == EHsAnalResult::NoData);
		HS_CHECK(!HsStatSplitPositions(0, 2, 10, aPos));
		HS_CHECK(!HsStatSplitPositions(0, INT64_MAX, 1, aPos));
		HS_CHECK(HsStatSplitPositions(0, 4, 2, aPos) && aPos.GetSize() == 1);		// 終わりに一致する区間は作らない
		aPos.RemoveAll();
		aPos.Add(0);
		HS_CHECK(!HsStatFromLines(data, true, aPos, 0, INT32_MAX, aSeg));
		HS_CHECK(HsStatFromLines(data, true, aPos, 0, 0, aSeg));
		HS_CHECK(HsCalcStat(data, aSeg, true, result) == EHsAnalResult::Ok);		// 有効な点なし
		HS_CHECK(std::isnan(result.GetValue(HS_STAT_AVG, 0, 0)));
		HS_CHECK(CHsStatTable(result, HS_STAT_AVG, true).GetText(5, 3) == "欠測");
		HS_CHECK(HsStatFromLines(data, true, aPos, 0, 1, aSeg));
		HS_CHECK(HsCalcStat(data, aSeg, true, result) == EHsAnalResult::Ok);
		HS_CHECK(result.GetValue(HS_STAT_AVG, 0, 0) == 1.0 && result.GetValue(HS_STAT_STDEV, 0, 0) < -1e300);

		// 位置が大きすぎても桁あふれせず、最後の値として数える-------------------------------------
		CHsStatResult	far;
		int64_t			nFarDone	= 0;
		HS_CHECK(far.Init(data, 1)
			&& far.Calc(data, 0, HsStatSegment{ INT64_MAX, 3 }, true, nullptr, nFarDone, 3) == EHsAnalResult::Ok);
		HS_CHECK(far.GetValue(HS_STAT_SUM, 0, 0) == 21.0 && far.GetValue(HS_STAT_SUM, 0, 1) == 24.0 && nFarDone == 3);
		// 一度に読む行数で割り切れない長さ(直す前は、ここで終わらない)
		nFarDone = 0;
		HS_CHECK(far.Calc(data, 0, HsStatSegment{ INT64_MAX, 5000 }, true, nullptr, nFarDone, 5000) == EHsAnalResult::Ok);
		HS_CHECK(far.GetValue(HS_STAT_SUM, 0, 0) == 35000.0 && far.GetValue(HS_STAT_SUM, 0, 1) == 40000.0 && nFarDone == 5000);

		// 時間の単位ごとの、範囲と区分の位置。1日は86400秒(旧版は21600秒)--------------------------
		for (const auto& [nType, dSec] : { std::pair<int, double>{ 2, 0.001 }, { 3, 1.0 }, { 4, 60.0 }, { 5, 3600.0 }, { 6, 86400.0 } })
		{
			CHsIntegralDataArray	unit;
			unit.m_rngInfo.m_nRangeType	= nType;
			unit.m_rngInfo.m_daRange[0]	= 2000.0;
			unit.m_rngInfo.m_daDelay[0]	= 1000.0;
			unit.m_naPos.Add(0);
			unit.m_daPos.Add(3000.0);
			unit.SetPos(10.0f);
			HS_CHECK(unit.m_rngInfo.m_naRange[0] == std::llround(dSec * 20000.0));
			HS_CHECK(unit.m_rngInfo.m_naDelay[0] == std::llround(dSec * 10000.0));
			HS_CHECK(unit.m_naPos[0] == std::llround(dSec * 30000.0));
		}

		// 中止したら、前の結果を保つ---------------------------------------------------------------
		CancelAt	stop(0);
		CHsStatResult	keep	= result;
		HS_CHECK(HsCalcStat(data, aSeg, true, keep, &stop) == EHsAnalResult::Canceled && keep.GetSegmentCount() == 1);

		// 進捗の段: 何番目の区間かと、その区間の中の進み-------------------------------------------
		StageLog		log;
		HS_CHECK(HsCalcStat(data, aSeg, true, keep, &log) == EHsAnalResult::Ok && log.m_nStages > 0);
		HS_CHECK(log.m_last.nJobs == aSeg.GetSize() && log.m_last.nJob == aSeg.GetSize() - 1 && log.m_last.nPhase == 0
			&& log.m_last.nDone == log.m_last.nTotal);

		// 表---------------------------------------------------------------------------------------
		const CHsStatTable	table(result, HS_STAT_AVG, true);
		const CHsStatTable	vertical(result, HS_STAT_AVG, false);
		HS_CHECK(table.GetRows() == 7 && table.GetCols() == 4 && vertical.GetRows() == 4 && vertical.GetCols() == 7);
		HS_CHECK(table.GetText(0, 0) == "タグ" && table.GetText(0, 3) == "1" && table.GetText(5, 0) == "A" && table.GetText(5, 3) == "1");
		HS_CHECK(table.GetText(2, 1) == "平均区間(データ)" && table.GetText(3, 2) == "sec." && table.GetText(3, 3) == "0");
		HS_CHECK(vertical.GetText(3, 5) == "1");
		const CHsString	strCopy	= HsStatAllCopyText(result, 2, 8, false);
		HS_CHECK(strCopy == "0\n1\n0\n0.1\n1\n2\n\n1\n0\n1\n0\n0.1\n1\n2\n\n");
		std::printf("copy text: %d bytes\n", static_cast<int>(HsStatAllCopyText(result, 4, 500, true).GetLength()));

		// 積算の定義-------------------------------------------------------------------------------
		const std::string	strTemp	= ToUtf8(dir / HsTestTempName(u8"broken.cfg"));
		CHsIntegralDataArray	idc;
		for (const char* psz : { "", "[Integrate Data]\nInfoCH1=a\tA\n", "[Range Setting]\nDuration Data Count=2\n",
			"[Range Setting]\nDuration Data Count=2\n[Multi Part Setting]\nCount=2000000000\n",
			"[Range Setting]\nDuration Data Count=2\n[Integrate Data]\nVersion=1\nInfoCH1=a\tA\n[Step Integration]\nStep1=s\n"
			"StartPos0=0\t-1\n" })
		{
			WriteText(strTemp, psz);
			HS_CHECK(!idc.Load(strTemp.c_str()));
		}
		WriteText(strTemp, "[Range Setting]\nDuration Data Count=2\n[Integrate Data]\nVersion=1\nInfoCH1=a\tA\tu\t2\n"
			"[Step Integration]\nStep1=s\nStartPos0=0\t0\n");
		HS_CHECK(idc.Load(strTemp.c_str()));
		CHsIntegResult	integ;
		HS_CHECK(HsCalcIntegrate(data, idc, aPos, true, integ) == EHsAnalResult::Ok);
		HS_CHECK(integ.GetValue(0, 0, 0) == 4.0 && integ.GetValue(0, 1, 0) == 4.0);
		HS_CHECK(CHsIntegTable(integ).GetText(1, 3) == "4.00" && CHsIntegTable(integ).GetText(0, 3) == "総計");
		aPos[0] = 3;
		HS_CHECK(HsCalcIntegrate(data, idc, aPos, true, integ) == EHsAnalResult::OutOfRange);

		// 2次元頻度--------------------------------------------------------------------------------
		HsHist2DAxis	x{ 0, 0, 10, 5, 2 };
		HsHist2DAxis	y{ 1, 0, 10, 5, 2 };
		CHsHist2DResult	hist;
		HS_CHECK(HsCalcHist2D(data, x, y, 0, 4, hist) == EHsAnalResult::Ok);
		HS_CHECK(CHsHist2DTable(hist).GetText(0, 1) == "2.5" && CHsHist2DTable(hist).GetText(1, 1) == "2");
		for (const HsHist2DAxis bad : { HsHist2DAxis{ 0, 0, 10, 0, 0 }, HsHist2DAxis{ 0, 10, 0, 1, 10 },
			HsHist2DAxis{ 0, 0, 10, 1, 0 }, HsHist2DAxis{ 0, 0, 10, 1, -5 }, HsHist2DAxis{ 1, 0, 10, 1, 10 } })
		{
			HS_CHECK(HsCalcHist2D(data, bad, y, 0, 4, hist) == EHsAnalResult::BadArgument);
		}
		// 上限と等しい値も、上限を超える値も、最後の区分に数える
		{
			CHsDataMF	edge;
			HS_CHECK(HsTestLoadU16(edge, dir, { a, b }, { 10, 2, 10, 7, 2, 10, 9, 9, 11, 2, 10, 10 }));
			const uint32_t	WANT[6][4]	= { { 0, 1, 0, 0 }, { 0, 0, 0, 1 }, { 0, 0, 1, 0 }, { 0, 0, 0, 1 }, { 0, 1, 0, 0 }, { 0, 0, 0, 1 } };
			for (int i = 0; i < 6; ++i)
			{
				HS_CHECK(HsCalcHist2D(edge, x, y, i, i + 1, hist) == EHsAnalResult::Ok);
				for (int k = 0; k < 4; ++k)
				{
					HS_CHECK(hist.GetCount(k / 2, k % 2) == WANT[i][k]);
				}
			}
		}
		// 保存して読み直しても、区分の数と度数が変わらない。引用符の付いたTAGも同じ項目になる
		{
			CHsDataMF	quoted;
			HS_CHECK(HsTestLoadU16(quoted, dir, { HsTestInfo("'A'"), HsTestInfo("A") }, { 1, 2, 3, 4, 5, 6, 7, 8 }));
			for (int n = 1; n <= 300; ++n)
			{
				HsHist2DAxis	x1{ 0, 0.1, 7.3, 0, n };
				HsHist2DAxis	y1{ 1, 0, 8, n / 7.0, 0 };
				HsHist2DCalcTick(x1);
				HsHist2DCalcBins(y1);
				HsHist2DAxis	x2, y2;
				HS_CHECK(HsHist2DSave(strTemp.c_str(), quoted, x1, y1) && HsHist2DLoad(strTemp.c_str(), quoted, x2, y2));
				HS_CHECK(x2.nChannel == 0 && x2.dFrom == 0.1 && x2.dTo == 7.3 && x2.dTick == x1.dTick && x2.nBins == n);
				HS_CHECK(y2.nChannel == 1 && y2.dTick == y1.dTick && y2.nBins == y1.nBins);
				CHsHist2DResult	h1, h2;
				HS_CHECK(HsCalcHist2D(quoted, x1, y1, 0, 4, h1) == EHsAnalResult::Ok
					&& HsCalcHist2D(quoted, x2, y2, 0, 4, h2) == EHsAnalResult::Ok);
				bool	bSame	= true;
				for (int k = 0; k < x1.nBins * y1.nBins; ++k)
				{
					bSame = bSame && h1.GetCount(k / x1.nBins, k % x1.nBins) == h2.GetCount(k / x1.nBins, k % x1.nBins);
				}
				HS_CHECK(bSame);
			}
		}
		x.nBins = INT32_MAX;
		HS_CHECK(HsCalcHist2D(data, x, y, 0, 4, hist) == EHsAnalResult::NoMemory);
		x = HsHist2DAxis{ 0, 0, 10, 0, 3 };				// 幅 0
		HS_CHECK(HsCalcHist2D(data, x, y, -5, INT64_MAX, hist) == EHsAnalResult::Ok);
		HsHist2DCalcBins(x);
		WriteText(strTemp, "[X-Axis]\nItem=NONE\nTick=0\n");
		HS_CHECK(HsHist2DLoad(strTemp.c_str(), data, x, y) && x.nChannel == -1);

		// フィルター-------------------------------------------------------------------------------
		for (int i = 0; i < 7; ++i)
		{
			HsFilterParam	param;
			param.eType		= static_cast<EHsFilterType>(i);
			param.nStart	= 3;						// 1点だけ
			param.dValue1	= param.dValue2 = 0.0;		// 周波数 0、除数 0
			CHsDataMF	work	= data;
			const EHsAnalResult	eZero	= HsApplyFilter(work, param, "F");
			HS_CHECK(eZero == EHsAnalResult::Ok || eZero == EHsAnalResult::BadArgument);
			param.nStart	= 0;
			param.dValue1	= param.dValue2 = 1e300;
			work = data;
			HS_CHECK(HsApplyFilter(work, param, "F") == EHsAnalResult::Ok && work.GetChannels() == 3);
			HS_CHECK(work.GetChannel(2).GetDeviceName() == HsFilterDeviceName(param.eType));
			param.nAvgCount = INT32_MAX;
			param.dValue1	= 1.0;
			param.nEnd		= INT64_MAX;
			work = data;
			HS_CHECK(HsApplyFilter(work, param, "F") != EHsAnalResult::Canceled);
			param.nAvgCount = 3;
			CancelAt	cancel(0);
			work = data;
			HS_CHECK(HsApplyFilter(work, param, "F", &cancel) == EHsAnalResult::Canceled && work.GetChannels() == 2);
		}
		// 長すぎるタグ名と、既定のタグ名
		HsFilterParam	param;
		HS_CHECK(HsApplyFilter(data, param, "0123456789012345678901234567890X") == EHsAnalResult::BadArgument);
		HS_CHECK(HsDefaultFilterTag(data.GetChannel(0)) == "A_FLT");
		std::error_code	ec;
		fs::remove(std::u8string(strTemp.begin(), strTemp.end()), ec);
		fs::remove_all(dir, ec);
	}

	// 旧版から直したフィルター=====================================================================
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Filter
	// [機能]	フィルターを掛けて、結果の値を返す
	// [引数]	data		: 対象のデータ
	//			eType		: フィルターの種類
	//			d1			: 指定値1
	//			d2			: 指定値2
	//			nChannel	: チャンネル番号
	//			nAvgCount	: 移動平均と中央値の点数
	// [戻値]	結果の値
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::vector<float> Filter(const CHsDataMF& data, EHsFilterType eType, double d1, double d2 = 1.0, int nChannel = 0,
		int nAvgCount = 3)
	{
		HsFilterParam	param;
		param.eType		= eType;
		param.nChannel	= nChannel;
		param.dValue1	= d1;
		param.dValue2	= d2;
		param.nAvgCount	= nAvgCount;
		CHsDataMF		work	= data;
		CHsFloatArray	values;
		HS_CHECK(HsApplyFilter(work, param, "F", nullptr, &values) == EHsAnalResult::Ok);
		return std::vector<float>(values.GetData(), values.GetData() + values.GetSize());
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	DftPass
	// [機能]	倍精度のDFTで、区画の番号 nFrom 以上 nTo 未満だけを残す
	// [引数]	x		: 入力の値
	//			nFrom	: 残す最初の区画の番号
	//			nTo		: 残す区画の終わりの番号(含まない)
	// [戻値]	残した成分の波形
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::vector<double> DftPass(const std::vector<double>& x, int nFrom, int nTo)
	{
		const int			n	= static_cast<int>(x.size());
		std::vector<double>	y(x.size(), 0.0);
		// 区画ごとに変換して、逆変換の結果を足す---------------------------------------------------
		for (int k = nFrom; k < std::min(nTo, n / 2 + 1); ++k)
		{
			double	dRe	= 0.0;
			double	dIm	= 0.0;
			for (int i = 0; i < n; ++i)
			{
				const double	a	= 2.0 * 3.14159265358979323846 * k * i / n;
				dRe += x[i] * std::cos(a);
				dIm += x[i] * std::sin(a);
			}
			const double	dScale	= (k == 0 || k == n / 2) ? 1.0 / n : 2.0 / n;
			for (int i = 0; i < n; ++i)
			{
				const double	a	= 2.0 * 3.14159265358979323846 * k * i / n;
				y[i] += dScale * (dRe * std::cos(a) + dIm * std::sin(a));
			}
		}
		return y;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Extend
	// [機能]	周波数フィルターが FFT にかける並びを、式のとおりに素朴に作る
	// [引数]	x	: 元の値
	// [戻値]	点数の2倍以上の、FFT の点数(HsFftSize)の長さの並び。後ろは、両端で折り返した値を混ぜたもの
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::vector<double> Extend(const std::vector<double>& x)
	{
		const int	n		= static_cast<int>(x.size());
		const int	nFft	= static_cast<int>(HsFftSize(n * 2));
		// 元の値、逆順、元の値…と並べたもの
		std::vector<double>	tile;
		while (static_cast<int>(tile.size()) < nFft * 2)
		{
			tile.insert(tile.end(), x.begin(), x.end());
			tile.insert(tile.end(), x.rbegin(), x.rend());
		}
		std::vector<double>	y(tile.begin(), tile.begin() + nFft);
		for (int i = n; i < nFft; ++i)
		{
			// 前から見た値と、次の繰り返しの先頭から逆に見た値(先頭での折り返しは、並びの先頭からと同じ)
			const double	dBack	= tile[nFft - 1 - i];
			const double	t		= std::clamp((i - n + 0.5) / (nFft - n) * 2.0 - 0.5, 0.0, 1.0);
			y[i] += (dBack - y[i]) * (3.0 * t * t - 2.0 * t * t * t);
		}
		return y;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	NearAll
	// [機能]	結果の値が、期待値と許容差の範囲で一致するかを調べる
	// [引数]	a		: 結果の値
	//			b		: 期待値。a より長くてよい
	//			dTol	: 許容差
	// [戻値]	true:全点が一致、false:a が空か長すぎるか、不一致
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool NearAll(const std::vector<float>& a, const std::vector<double>& b, double dTol)
	{
		if (a.empty() || a.size() > b.size())
			return false;
		for (size_t i = 0; i < a.size(); ++i)
		{
			if (!(std::fabs(a[i] - b[i]) <= dTol))
			{
				std::printf("NG value %zu: %.9g want %.9g\n", i, a[i], b[i]);
				return false;
			}
		}
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestFilterFixed
	// [機能]	旧版から直した周波数フィルターと移動平均、中央値の端を確かめる
	// [引数]	sample	: サンプルデータのフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestFilterFixed(const fs::path& sample)
	{
		const fs::path	dir	= fs::temp_directory_path() / HsTestTempName(u8"HS試験_filter_");
		fs::create_directories(dir);
		using F = EHsFilterType;

		// 10Hz、1024点。区画 32(0.31Hz), 128(1.25Hz), 320(3.1Hz)と最高周波数(5Hz)の波--------------
		constexpr int			N		= 1024;
		constexpr double		PI2		= 2.0 * 3.14159265358979323846;
		std::vector<uint16_t>	raw(N);
		std::vector<double>		dc(N), low(N), mid(N), high(N), top(N);
		for (int i = 0; i < N; ++i)
		{
			dc[i]	= 30000.0;
			low[i]	= 4000.0 * std::cos(PI2 * 32 * i / N);
			mid[i]	= 3000.0 * std::sin(PI2 * 128 * i / N);
			high[i]	= 2000.0 * std::cos(PI2 * 320 * i / N);
			top[i]	= (i % 2 == 0) ? 1000.0 : -1000.0;
			raw[i]	= static_cast<uint16_t>(std::lround(dc[i] + low[i] + mid[i] + high[i] + top[i]));
		}
		const auto	Sum	= [](std::initializer_list<const std::vector<double>*> parts)
		{
			std::vector<double>	out(N, 0.0);
			for (const std::vector<double>* p : parts)
				for (int i = 0; i < N; ++i)
					out[i] += (*p)[i];
			return out;
		};
		CHsDataMF	wave;
		HS_CHECK(HsTestLoadU16(wave, dir, { HsTestInfo("W") }, raw));
		constexpr double	TOL	= 2.0;		// 整数に丸めた分
		// 通過する成分の確認。端の折り返しで成分がわずかに漏れるので、両端の 1/8 を除いて比べる-----
		const auto	NearMid	= [](const std::vector<float>& a, const std::vector<double>& b)
		{
			double	dMax	= 0.0;
			for (int i = N / 8; i < N - N / 8; ++i)
				dMax = std::max(dMax, std::fabs(a[i] - b[i]));
			return a.size() == static_cast<size_t>(N) && dMax < 40.0;		// 成分の大きさは 1000 以上
		};
		HS_CHECK(NearMid(Filter(wave, F::LowPass, 2.0), Sum({ &dc, &low, &mid })));
		HS_CHECK(NearMid(Filter(wave, F::HighPass, 2.0), Sum({ &high, &top })));
		HS_CHECK(NearMid(Filter(wave, F::BandPass, 0.6, 2.0), mid));
		HS_CHECK(NearMid(Filter(wave, F::BandPass, 4.0, 100.0), top));
		HS_CHECK(Filter(wave, F::BandPass, 2.0, 0.6) == Filter(wave, F::BandPass, 0.6, 2.0));
		HS_CHECK(NearAll(Filter(wave, F::LowPass, 100.0), Sum({ &dc, &low, &mid, &high, &top }), TOL));
		HS_CHECK(NearAll(Filter(wave, F::HighPass, 100.0), std::vector<double>(N, 0.0), TOL));

		// 端。一定の値と、ゆっくり変わる値が、端でも崩れない(旧版は 0 で埋めるので、端で半分ほどになる)---------
		for (const int nCount : { 30, 600, 1000, 1024, 1025 })
		{
			std::vector<uint16_t>	flat(nCount, 20000), slow(nCount);
			for (int i = 0; i < nCount; ++i)
				slow[i] = static_cast<uint16_t>(std::lround(20000.0 + 5000.0 * i / nCount));
			CHsDataMF	mf;
			HS_CHECK(HsTestLoadU16(mf, dir, { HsTestInfo("E") }, flat));
			HS_CHECK(NearAll(Filter(mf, F::LowPass, 0.5), std::vector<double>(nCount, 20000.0), 0.05));
			HS_CHECK(NearAll(Filter(mf, F::HighPass, 0.5), std::vector<double>(nCount, 0.0), 0.05));
			CHsDataMF	mf2;
			HS_CHECK(HsTestLoadU16(mf2, dir, { HsTestInfo("E") }, slow));
			if (nCount >= 600)
				HS_CHECK(NearAll(Filter(mf2, F::LowPass, 0.5), std::vector<double>(slow.begin(), slow.end()), 60.0));
		}

		// 点数が2の累乗でないときも含めて、素朴に作った並びの DFT と比べる-------------------------
		std::vector<uint16_t>	noise(50);
		std::vector<double>		x(50, 0.0);
		for (int i = 0; i < 50; ++i)
		{
			noise[i]	= static_cast<uint16_t>((i * i * 37 + 11 * i) % 1009);
			x[i]		= noise[i];
		}
		CHsDataMF	rnd;
		HS_CHECK(HsTestLoadU16(rnd, dir, { HsTestInfo("N") }, noise));
		for (const int nCount : { 2, 31, 32, 33, 50 })
		{
			CHsDataMF	part;
			const std::vector<double>	ext		= Extend(std::vector<double>(x.begin(), x.begin() + nCount));
			const int					nHalf	= static_cast<int>(ext.size()) / 2;
			const double				dStep	= 5.0 / nHalf;
			HS_CHECK(HsTestLoadU16(part, dir, { HsTestInfo("N") },
				std::vector<uint16_t>(noise.begin(), noise.begin() + nCount)));
			// 指定より低い区画と、指定以上の区画に分かれる。1区画より低い指定でも、平均値は残る
			for (const int k : { 0, 1, nHalf / 3, nHalf - 1, nHalf, nHalf + 1 })
			{
				const double	f	= (k + 0.5) * dStep;
				HS_CHECK(NearAll(Filter(part, F::LowPass, f), DftPass(ext, 0, k + 1), 0.01));
				HS_CHECK(NearAll(Filter(part, F::HighPass, f), DftPass(ext, k + 1, nHalf + 1), 0.01));
			}
			// 1区画より狭いバンドパスは、一番近い1つの区画
			for (const auto& [k, dLow, dHigh] : { std::tuple<int, double, double>{ 1, 0.1, 0.2 }, { nHalf / 2, nHalf / 2 - 0.4, nHalf / 2 - 0.1 } })
			{
				if (k > 0)
					HS_CHECK(NearAll(Filter(part, F::BandPass, dLow * dStep, dHigh * dStep), DftPass(ext, k, k + 1), 0.01));
			}
			HS_CHECK(NearAll(Filter(part, F::BandPass, (nHalf * 3 / 4 + 0.5) * dStep, (nHalf / 4 + 0.5) * dStep),
				DftPass(ext, nHalf / 4 + 1, nHalf * 3 / 4 + 1), 0.01));
		}

		// FFT の点数、残す区画の選び方、スレッド数を変えて、素朴な DFT と比べる---------------------
		for (int64_t n = 2; n < 5000; ++n)
		{
			const int64_t	nSize	= HsFftSize(n);
			HS_CHECK(nSize >= n && nSize % 2 == 0 && nSize <= n * 2);
		}
		for (const int nMin : { 2, 3, 6, 34, 130, 500, 2100 })
		{
			const int			nSize	= static_cast<int>(HsFftSize(nMin));
			std::vector<double>	in(nSize);
			std::vector<float>	src(nSize);
			for (int i = 0; i < nSize; ++i)
			{
				src[i]	= static_cast<float>((static_cast<int64_t>(i) * i * 37 + 11 * i) % 1009);
				in[i]	= src[i];
			}
			for (const auto& [nFrom, nTo] : { std::pair<int, int>{ 0, 1 }, { 0, nSize / 2 }, { 1, nSize / 2 + 1 },
				{ nSize / 2, nSize / 2 + 1 }, { nSize / 5, nSize / 5 + 3 }, { nSize / 3, nSize / 2 }, { 0, nSize }, { 3, 3 } })
			{
				std::vector<float>	one	= src;
				std::vector<float>	two	= src;
				HS_CHECK(HsFftBand(one.data(), nSize, nFrom, nTo, nullptr, 1) == EHsAnalResult::Ok
					&& HsFftBand(two.data(), nSize, nFrom, nTo, nullptr, 3) == EHsAnalResult::Ok && one == two);
				// 残す方と残さない方の少ない方を DFT で求める
				const bool			bCut	= nTo - nFrom > nSize / 4;
				std::vector<double>	want	= bCut ? in : DftPass(in, nFrom, nTo);
				if (bCut)
				{
					const std::vector<double>	lo	= DftPass(in, 0, nFrom);
					const std::vector<double>	hi	= DftPass(in, nTo, nSize / 2 + 1);
					for (int i = 0; i < nSize; ++i)
						want[i] -= lo[i] + hi[i];
				}
				HS_CHECK(NearAll(one, want, 0.01));
			}
		}
		// 欠測の区間。直線の途中が抜けても、元の直線と同じ結果になる-------------------------------
		{
			std::vector<uint16_t>	full(200), lost(200);
			for (int i = 0; i < 200; ++i)
			{
				full[i]	= static_cast<uint16_t>(1000 + i * 10);
				lost[i]	= (i >= 50 && i < 60) || i == 100 || i < 3 || i >= 197 ? 65000 : full[i];
			}
			std::fill(full.begin(), full.begin() + 3, full[3]);
			std::fill(full.begin() + 197, full.end(), full[196]);
			HSS_TMD_DATAINFO	info	= HsTestInfo("L");
			info.fMinLimit	= -1.0f;
			info.fMaxLimit	= 60000.0f;
			CHsDataMF	a;
			CHsDataMF	b;
			HS_CHECK(HsTestLoadU16(a, dir, { info }, full) && HsTestLoadU16(b, dir, { info }, lost));
			const std::vector<float>	want	= Filter(a, F::LowPass, 1.0);
			HS_CHECK(NearAll(Filter(b, F::LowPass, 1.0), std::vector<double>(want.begin(), want.end()), 0.01));
		}

		// 移動平均と中央値の先頭と末尾。データの外は含めない---------------------------------------
		std::vector<uint16_t>	ramp(10);
		for (int i = 0; i < 10; ++i)
			ramp[i] = static_cast<uint16_t>((i + 1) * 10);
		CHsDataMF	line;
		HS_CHECK(HsTestLoadU16(line, dir, { HsTestInfo("R") }, ramp));
		const std::vector<float>	avg	= Filter(line, F::MovingAvg, 1.0, 1.0, 0, 5);
		HS_CHECK(avg == (std::vector<float>{ 20, 25, 30, 40, 50, 60, 70, 80, 85, 90 }));
		// 2点は、前の点との平均。旧版は何もしない
		const std::vector<float>	two	= Filter(line, F::MovingAvg, 1.0, 1.0, 0, 2);
		HS_CHECK(two == (std::vector<float>{ 10, 15, 25, 35, 45, 55, 65, 75, 85, 95 }));
		{
			HsFilterParam	param;
			CHsDataMF		work	= line;
			param.eType		= F::Median;
			param.nAvgCount	= 2;
			HS_CHECK(HsApplyFilter(work, param, "T") == EHsAnalResult::BadArgument && work.GetChannels() == 1);
		}
		const std::vector<float>	med	= Filter(line, F::Median, 1.0, 1.0, 0, 4);
		HS_CHECK(med.size() == 10 && med[0] == 20 && med[1] == 20 && med[2] == 30 && med[7] == 80 && med[8] == 90 && med[9] == 90);
		// 開始位置より前のデータは使う。足りない分だけを除く
		for (const auto& [nStart, fFirst] : { std::pair<int64_t, float>{ 1, 25.0f }, { 2, 30.0f }, { 3, 40.0f } })
		{
			HsFilterParam	param;
			param.nStart	= nStart;
			param.nAvgCount	= 5;
			CHsDataMF		work	= line;
			CHsFloatArray	values;
			HS_CHECK(HsApplyFilter(work, param, "F", nullptr, &values) == EHsAnalResult::Ok && values[0] == fFirst);
		}
		std::error_code	ec;
		fs::remove_all(dir, ec);

		// ローパス + ハイパス = 元の信号-----------------------------------------------------------
		if (!fs::exists(sample / "M1015.tmd"))
			return;
		CHsDataMF	data;
		if (!LoadData(data, sample / "M1015.tmd"))
			return;
		int	nDone	= 0;
		for (int ch = 0; ch < data.GetChannels() && nDone < 4; ++ch)
		{
			// 無効な点は補間されるので、全部が有効なチャンネルを使う
			bool	bAll	= !data.GetChannel(ch).IsBitData();
			for (int64_t i = 0; bAll && i < data.GetAbsSteps(); ++i)
			{
				double	d	= 0.0;
				bAll = data.GetData(ch, i, d, false);
			}
			if (!bAll)
				continue;
			++nDone;
			const double				f		= data.GetSmpRateHz() / 20.0;
			const std::vector<float>	lo		= Filter(data, F::LowPass, f, 1.0, ch);
			const std::vector<float>	hi		= Filter(data, F::HighPass, f, 1.0, ch);
			double						dMax	= 0.0;
			double						dDiff	= 0.0;
			for (size_t i = 0; i < lo.size(); ++i)
			{
				const double	d	= data.GetData(ch, static_cast<int64_t>(i), false);
				dMax	= std::max(dMax, std::fabs(d));
				dDiff	= std::max(dDiff, std::fabs(static_cast<double>(lo[i]) + hi[i] - d));
			}
			HS_CHECK(!lo.empty() && lo.size() == hi.size() && dDiff <= dMax * 1e-5);
		}
		HS_CHECK(nDone > 0);
	}

	// 遅れの補正===================================================================================
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CheckDelayTail
	// [機能]	遅れの補正をした値を使う処理が、右端まで、生の行 位置+遅れ の値を使うことを確かめる
	// [引数]	data	: 対象のデータ
	//			dir		: 一時ファイルを作るフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void CheckDelayTail(const CHsDataMF& data, const fs::path& dir)
	{
		// 比べる範囲-------------------------------------------------------------------------------
		const int64_t	nSteps	= data.GetSteps();
		const int64_t	nFirst	= data.GetMaxBackOffset();		// 全チャンネルで 位置+遅れ >= 0 になる最初の点
		HS_CHECK(nSteps > nFirst);
		if (nSteps <= nFirst)
			return;
		const auto	Raw	= [&data](int ch, int64_t p, double& d)
		{
			return data.GetData(ch, p + data.GetDelaySteps(ch), d, false);
		};

		// 統計-------------------------------------------------------------------------------------
		CHsStatSegmentArray	aSeg;
		aSeg.Add(HsStatSegment{ nFirst, nSteps - nFirst });
		CHsStatResult	stat;
		HS_CHECK(HsCalcStat(data, aSeg, true, stat) == EHsAnalResult::Ok);
		int	nBad	= 0;
		for (int ch = 0; ch < data.GetChannels() && ch < stat.GetChannelCount(); ++ch)
		{
			double	dMin	= DBL_MAX;
			double	dMax	= -DBL_MAX;
			double	dSum	= 0.0;
			int64_t	n		= 0;
			for (int64_t p = nFirst; p < nSteps; ++p)
			{
				double	d	= 0.0;
				if (!Raw(ch, p, d))
					continue;
				dMin	= std::min(dMin, d);
				dMax	= std::max(dMax, d);
				dSum	+= d;
				++n;
			}
			if (n > 0)
			{
				const double	dTol	= 1e-9 * (std::fabs(dSum) + 1.0);
				nBad += stat.GetValue(HS_STAT_MIN, 0, ch) != dMin || stat.GetValue(HS_STAT_MAX, 0, ch) != dMax
					|| !(std::fabs(stat.GetValue(HS_STAT_SUM, 0, ch) - dSum) <= dTol)
					|| !(std::fabs(stat.GetValue(HS_STAT_AVG, 0, ch) - dSum / static_cast<double>(n)) <= dTol);
			}
		}
		HS_CHECK(nBad == 0);

		// グラフの間引き。1点1列-------------------------------------------------------------------
		const int64_t	nCount	= nSteps - nFirst;
		std::vector<HsPlotColumn>	aColumn(static_cast<size_t>(nCount));
		nBad = 0;
		for (int ch = 0; ch < data.GetChannels(); ++ch)
		{
			HS_CHECK(HsDecimate(data, ch, nFirst, nSteps, static_cast<int>(nCount), aColumn.data()));
			for (int64_t i = 0; i < nCount; ++i)
			{
				double				d		= 0.0;
				const bool			bValid	= Raw(ch, nFirst + i, d);
				const HsPlotColumn&	col		= aColumn[static_cast<size_t>(i)];
				nBad += col.nValid != (bValid ? 1 : 0) || (bValid && (col.dMin != d || col.dMax != d));
			}
		}
		HS_CHECK(nBad == 0);

		// テキスト保存-----------------------------------------------------------------------------
		const fs::path		path	= dir / "tail.txt";
		HsTextSaveOption	option;
		option.eDelimiter	= EHsDelimiter::Tab;
		option.eEncoding	= EHsTmdMagic::Mk2;
		HS_CHECK(HsSaveText(data, ToUtf8(path).c_str(), option) == EHsSaveResult::Ok);
		std::istringstream	in(ReadAll(path));
		std::string			line;
		for (int i = 0; i < 3; ++i)
			std::getline(in, line);
		nBad = 0;
		int64_t	nRows	= 0;
		// 保存した行を1行ずつ照合する--------------------------------------------------------------
		for (; std::getline(in, line); ++nRows)
		{
			if (!line.empty() && line.back() == '\r')
				line.pop_back();
			size_t	nPos	= line.find('\t');
			for (int ch = 0; ch < data.GetChannels() && nPos != std::string::npos; ++ch)
			{
				const CHsScaleData&	SC	= data.GetChannel(ch);
				if (!SC.IsSave())
					continue;
				const size_t	nNext	= line.find('\t', nPos + 1);
				if (nRows + data.GetDelaySteps(ch) >= 0)
				{
					double	d	= 0.0;
					Raw(ch, nRows, d);
					// 欠測は空欄
					std::string	want;
					if (SC.IsValidValue(d))
					{
						want = SC.GetPreString().GetData();
						want += HsFormatByDigit(SC.GetDigit(), d).GetData();
						want += SC.GetPostString().GetData();
					}
					nBad += line.substr(nPos + 1, nNext - nPos - 1) != want;
				}
				nPos = nNext;
			}
		}
		HS_CHECK(nRows == nSteps && nBad == 0);

		// 計算式とフィルター。遅れが正のチャンネル-------------------------------------------------
		int	nFormula	= 0;
		int	nFilter		= 0;
		for (int ch = 0; ch < data.GetChannels() && (nFormula < 4 || nFilter < 4); ++ch)
		{
			const CHsScaleData&	SC	= data.GetChannel(ch);
			if (data.GetDelaySteps(ch) <= 0 || SC.IsBitData())
				continue;

			CHsFormulaAnal	FA;
			FA.AddOutput("ZZ_TAIL", "", "", 0, 100, -1);
			FA.SetFormaula((std::string("ZZ_TAIL=") + SC.GetTagName().GetData()).c_str());
			CHsDataMF	work	= data;
			if (nFormula < 4 && FA.CalcSingleData(work, 0, nSteps) == EHsCalcResult::Ok)
			{
				const int	nOut	= work.Tag2Index("ZZ_TAIL");
				nBad = 0;
				for (int64_t p = 0; p < nSteps; ++p)
				{
					double	d	= 0.0;
					Raw(ch, p, d);
					const float	f	= static_cast<float>(work.GetData(nOut, p));
					nBad += SC.IsValidValue(d) ? f != static_cast<float>(d) : !std::isnan(f);
				}
				HS_CHECK(nOut >= 0 && nBad == 0);
				++nFormula;
			}

			// フィルター---------------------------------------------------------------------------
			if (nFilter >= 4)
				continue;
			HsFilterParam	param;
			param.nChannel	= ch;
			param.nAvgCount	= 3;
			CHsDataMF		out		= data;
			HS_CHECK(HsApplyFilter(out, param, "ZZ_FLT") == EHsAnalResult::Ok);
			const int		nDst	= out.Tag2Index("ZZ_FLT");
			CHsFloatArray	values;
			HS_CHECK(nDst >= 0 && values.SetSize(data.GetAbsSteps()));
			for (int64_t k = 0; k < values.GetSize(); ++k)
			{
				float	f	= 0.0f;
				NaiveSmooth(data, param, k, f);
				values[k] = f;
			}
			const CHsDataMF	want	= SimulateWrite(out, param, nDst, values, false);
			HS_CHECK(std::memcmp(want.GetRawData(), out.GetRawData(), static_cast<size_t>(out.GetRawSize())) == 0);
			++nFilter;
		}
		HS_CHECK(nFormula > 0 && nFilter > 0);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestDelayTail
	// [機能]	遅れのある試験データとサンプルで、遅れの補正をした値の扱いを確かめる
	// [引数]	sample	: サンプルデータのフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestDelayTail(const fs::path& sample)
	{
		const fs::path	dir	= fs::temp_directory_path() / HsTestTempName(u8"hs_tail_");
		fs::create_directories(dir);
		// 遅れ 0、+0.5秒、-0.3秒、+0.2秒。B は末尾の点が有効範囲外---------------------------------
		std::vector<HSS_TMD_DATAINFO>	info	= { HsTestInfo("A"), HsTestInfo("B"), HsTestInfo("C"), HsTestInfo("D") };
		info[1].fDelay		= 0.5f;
		info[1].fMinLimit	= -1.0f;
		info[1].fMaxLimit	= 355.0f;
		info[2].fDelay		= -0.3f;
		info[3].fDelay		= 0.2f;
		std::vector<uint16_t>	values;
		for (int i = 0; i < 40; ++i)
		{
			for (int ch = 0; ch < 4; ++ch)
				values.push_back(static_cast<uint16_t>(i * 10 + ch));
		}
		CHsDataMF	data;
		HS_CHECK(HsTestLoadU16(data, dir, info, values) && data.GetSteps() == 32);
		CheckDelayTail(data, dir);

		// 計算式が遅れのあるチャンネルに書いた値は、右端まで同じ位置で読める-----------------------
		CHsFormulaAnal	FA;
		FA.SetFormaula("D=D*2");
		CHsDataMF	work	= data;
		HS_CHECK(FA.CalcSingleData(work, 0, work.GetSteps()) == EHsCalcResult::Ok);
		for (int64_t p = 0; p < data.GetSteps(); ++p)
			HS_CHECK(work.GetData(3, p) == 2 * data.GetData(3, p + 2, false));

		if (fs::exists(sample / "M1015.tmd") && LoadData(data, sample / "M1015.tmd"))
			CheckDelayTail(data, dir);
		std::error_code	ec;
		fs::remove_all(dir, ec);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MeasureStat
	// [機能]	4WD.tmd の全チャンネル、全範囲の統計の時間を表示する
	// [引数]	sample	: サンプルデータのフォルダー
	// [戻値]	なし
	// [備考]	ファイルがなければ何もしない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SameBytes
	// [機能]	2つの配列の中身が全部の bit で同じかを調べる
	// [引数]	a	: 配列
	//			b	: 配列
	// [戻値]	true:同じ
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	template <class ARRAY>
	bool SameBytes(const ARRAY& a, const ARRAY& b)
	{
		return a.GetSize() == b.GetSize()
			&& (a.GetSize() == 0 || std::memcmp(a.GetData(), b.GetData(), static_cast<size_t>(a.GetSize()) * sizeof(*a.GetData())) == 0);
	}

	// 展開後のデータが全部の bit で同じか
	bool SameData(const CHsDataMF& a, const CHsDataMF& b)
	{
		return a.GetRawSize() == b.GetRawSize()
			&& std::memcmp(a.GetRawData(), b.GetRawData(), static_cast<size_t>(a.GetRawSize())) == 0;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestFilterList
	// [機能]	フィルター設定の読み書きと、順番の実行を確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestFilterList()
	{
		const fs::path	dir		= fs::temp_directory_path() / HsTestTempName(u8"HS試験_flc_");
		fs::create_directories(dir);
		const std::string	strFile	= ToUtf8(dir / u8"条件.flc");
		using F = EHsFilterType;
		// 全部の種類の読み書き---------------------------------------------------------------------
		CHsFilterCondArray	aCond;
		for (int i = 0; i < HS_FILTER_TYPES; ++i)
		{
			HsFilterCond	cond;
			cond.eType		= static_cast<F>(i);
			cond.strSource	= "温度;1 =[a]";
			cond.strTag		= i == 0 ? "T_MA" : "結果_FLT";
			cond.nAvgCount	= 7;
			cond.dValue1	= 1.0 / 3.0;
			cond.dValue2	= 0.1;
			aCond.Add(cond);
		}
		HS_CHECK(HsSaveFilterList(strFile.c_str(), aCond));
		CHsFilterCondArray	got;
		HS_CHECK(HsLoadFilterList(strFile.c_str(), got) && got.GetSize() == HS_FILTER_TYPES);
		for (int i = 0; i < got.GetSize(); ++i)
		{
			const bool	bSmooth	= i < 2;
			HS_CHECK(got[i].eType == aCond[i].eType && got[i].strSource == aCond[i].strSource && got[i].strTag == aCond[i].strTag);
			HS_CHECK(bSmooth ? got[i].nAvgCount == 7 : got[i].dValue1 == 1.0 / 3.0);
			HS_CHECK(got[i].eType != F::BandPass || got[i].dValue2 == 0.1);
		}
		HS_CHECK(HsFilterCondText(got[0]) == "温度;1 =[a] → T_MA : 移動平均 7点");
		// 両端に引用符や空白のあるタグ
		for (const char* psz : { "'A'", "\"A\"", " A ", "'", "''" })
		{
			CHsFilterCondArray	aTag, aBack;
			HsFilterCond		cond;
			cond.strSource	= psz;
			cond.strTag		= psz;
			aTag.Add(cond);
			HS_CHECK(HsSaveFilterList(strFile.c_str(), aTag) && HsLoadFilterList(strFile.c_str(), aBack));
			HS_CHECK(aBack.GetSize() == 1 && aBack[0].strSource == psz && aBack[0].strTag == psz);
		}
		// 条件の数の上限。超えたら、保存も読込もしない
		{
			CHsFilterCondArray	aMany, aBack;
			CHsString			strReason;
			for (int i = 1; i <= HS_FILTER_CONDS_MAX + 1; ++i)
			{
				HsFilterCond	cond;
				cond.strSource = "A";
				cond.strTag.Format("OUT%d", i);
				aMany.Add(cond);
				if (i < HS_FILTER_CONDS_MAX - 1)
				{
					continue;
				}
				const bool	bOk	= i <= HS_FILTER_CONDS_MAX;
				HS_CHECK(HsSaveFilterList(strFile.c_str(), aMany) == bOk);
				if (!bOk)			// 前の版が書いた、多すぎるファイル
				{
					CHsProfile	prf;
					HS_CHECK(prf.Load(strFile.c_str()));
					prf.SetSN("Filter", "Type", i, "MovingAverage");
					prf.SetSN("Filter", "Source", i, "A");
					prf.SetSN("Filter", "Tag", i, "X");
					prf.SetSN("Filter", "Count", i, 5);
					HS_CHECK(prf.Save());
				}
				HS_CHECK(HsLoadFilterList(strFile.c_str(), aBack, &strReason) == bOk && strReason.IsEmpty() == bOk);
				const int	nWant	= std::min(i, HS_FILTER_CONDS_MAX);
				HS_CHECK(aBack.GetSize() == nWant && aBack[nWant - 1].strTag == aMany[nWant - 1].strTag);
			}
		}
		// 使えないファイル。前の条件は残る---------------------------------------------------------
		const std::string	strHead	= "[Main]\nVersion=1\n[Filter1]\nSource=A\nTag=B\n";
		for (const std::string& str : { std::string(), std::string("[Main]\nVersion=1\n"), std::string("[Filter1]\nType=LowPass\nSource=A\nTag=B\nValue1=1\n"),
			strHead + "Type=Other\nValue1=1\n", strHead + "Type=LowPass\n", strHead + "Type=LowPass\nValue1=-1\n",
			strHead + "Type=LowPass\nValue1=nan\n", strHead + "Type=LowPass\nValue1=1x\n", strHead + "Type=BandPass\nValue1=1\n",
			strHead + "Type=Median\nCount=2\n", std::string("[Main]\nVersion=1\n[Filter1]\nType=Median\nCount=3\nTag=B\n") })
		{
			WriteText(strFile, str.c_str());
			HS_CHECK(!HsLoadFilterList(strFile.c_str(), got) && got.GetSize() == HS_FILTER_TYPES);
		}
		HS_CHECK(!HsLoadFilterList(ToUtf8(dir / "none.flc").c_str(), got));
		// 順番に実行する。前の結果を後の条件で使い、かけられない条件は飛ばす-----------------------
		std::vector<uint16_t>	raw(100);
		for (int i = 0; i < 100; ++i)
			raw[i] = static_cast<uint16_t>(i * i);
		CHsDataMF	data;
		HS_CHECK(HsTestLoadU16(data, dir, { HsTestInfo("A") }, raw));
		const auto	Cond	= [](F eType, const char* pszSource, const char* pszTag)
		{
			HsFilterCond	cond;
			cond.eType		= eType;
			cond.strSource	= pszSource;
			cond.strTag		= pszTag;
			return cond;
		};
		CHsFilterCondArray	aRun;
		aRun.Add(Cond(F::Median, "A", "A_M"));
		aRun.Add(Cond(F::MovingAvg, "NONE", "N"));
		aRun.Add(Cond(F::Differential, "A", "0123456789012345678901234567890X"));
		aRun.Add(Cond(F::MovingAvg, "A_M", "A_MM"));
		CHsDataMF	want	= data;
		HsFilterParam	param;
		param.eType		= F::Median;
		param.nAvgCount	= 5;
		HS_CHECK(HsApplyFilter(want, param, "A_M") == EHsAnalResult::Ok);
		param.eType		= F::MovingAvg;
		param.nChannel	= 1;
		HS_CHECK(HsApplyFilter(want, param, "A_MM") == EHsAnalResult::Ok);
		CHsDataMF	work	= data;
		int			nDone	= 0;
		CHsString	strError;
		HS_CHECK(HsRunFilterList(work, aRun, nullptr, nDone, strError) == EHsAnalResult::BadArgument && nDone == 2);
		HS_CHECK(strError.Find("NONE") >= 0 && strError.Find("31byte") >= 0 && strError.Find("A_MM") < 0);
		HS_CHECK(work.GetChannels() == 3 && SameData(work, want));
		// もう一度かけると上書きする。中止すると止まる
		HS_CHECK(HsRunFilterList(work, aRun, nullptr, nDone, strError) == EHsAnalResult::BadArgument && SameData(work, want));
		CancelAt	cancel(0);
		HS_CHECK(HsRunFilterList(work, aRun, &cancel, nDone, strError) == EHsAnalResult::Canceled && nDone == 0);
		std::error_code	ec;
		fs::remove_all(dir, ec);
	}

	constexpr int	THREADS[]	= { 1, 2, 3, 8, 16 };	// 試すスレッド数

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CheckReadValues
	// [機能]	まとめて読む値が、1点ずつの GetData と同じことを確かめる
	// [引数]	data	: 対象のデータ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void CheckReadValues(const CHsDataMF& data)
	{
		const int64_t	nAbs	= data.GetAbsSteps();
		int				nBad	= 0;
		std::vector<double>	aValue;
		for (int x = -1; x <= data.GetChannels(); ++x)
		{
			for (const int64_t nPos : { static_cast<int64_t>(-12), static_cast<int64_t>(0), nAbs - 3, INT64_MAX - 100, INT64_MIN })
			{
				for (const bool bCorrect : { false, true })
				{
					aValue.assign(static_cast<size_t>(std::min<int64_t>(nAbs + 24, 90)), 0.0);
					data.ReadValues(x, nPos, static_cast<int64_t>(aValue.size()), aValue.data(), bCorrect);
					for (size_t i = 0; i < aValue.size(); ++i)
					{
						const double	d	= data.GetData(x, nPos + static_cast<int64_t>(i), bCorrect);
						nBad += std::memcmp(&d, &aValue[i], sizeof(d)) != 0;
					}
				}
			}
		}
		HS_CHECK(nBad == 0);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	RefStat
	// [機能]	変更前の実装と同じ手順(1ステップずつ、全チャンネルを GetData で読む)で、1区間の統計を求める
	// [引数]	data		: 対象のデータ
	//			segment		: 区間
	//			bDelay		: true:遅れの補正をする
	// [戻値]	チャンネル、統計の種類の順に並べた値
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::vector<double> RefStat(const CHsDataMF& data, const HsStatSegment& segment, bool bDelay)
	{
		const int			nCh		= data.GetChannels();
		std::vector<double>	v(static_cast<size_t>(nCh) * HS_STAT_KINDS, 0.0);
		std::vector<int>	n(static_cast<size_t>(nCh), 0);
		for (int x = 0; x < nCh; ++x)
		{
			v[x * HS_STAT_KINDS + HS_STAT_MIN] = DBL_MAX;
			v[x * HS_STAT_KINDS + HS_STAT_MAX] = -DBL_MAX;
		}
		for (int64_t y = 0; y < segment.nRange; ++y)
		{
			for (int x = 0; x < nCh; ++x)
			{
				double	d	= 0.0;
				if (!data.GetData(x, segment.nStart + y, d, bDelay))
					continue;
				double*	p	= &v[x * HS_STAT_KINDS];
				p[HS_STAT_SUM]	+= d;
				p[HS_STAT_SUM2]	+= (d * d);
				p[HS_STAT_MIN]	= d < p[HS_STAT_MIN] ? d : p[HS_STAT_MIN];
				p[HS_STAT_MAX]	= d > p[HS_STAT_MAX] ? d : p[HS_STAT_MAX];
				++n[x];
			}
		}
		for (int x = 0; x < nCh; ++x)
		{
			double*			p	= &v[x * HS_STAT_KINDS];
			const double	c	= n[x];
			p[HS_STAT_AVG]		= p[HS_STAT_SUM] / c;
			p[HS_STAT_STDEV]	= n[x] > 1
				? std::sqrt((c * p[HS_STAT_SUM2] - p[HS_STAT_SUM] * p[HS_STAT_SUM]) / (c * (c - 1))) : -DBL_MAX;
		}
		return v;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CheckStat
	// [機能]	区間の並びの統計が、どのスレッド数でも参照の実装と同じことを確かめる
	// [引数]	data		: 対象のデータ
	//			aSegment	: 区間の並び
	//			bDelay		: true:遅れの補正をする
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void CheckStat(const CHsDataMF& data, const CHsStatSegmentArray& aSegment, bool bDelay)
	{
		std::vector<std::vector<double>>	aRef;
		for (int64_t i = 0; i < aSegment.GetSize(); ++i)
			aRef.push_back(RefStat(data, aSegment[i], bDelay));
		for (const int nThreads : { 0, 1, 2, 3, 8, 16 })
		{
			for (const bool bProgress : { false, true })
			{
				CHsStatResult	result;
				StageLog		log;
				HS_CHECK(HsCalcStat(data, aSegment, bDelay, result, bProgress ? &log : nullptr, nThreads) == EHsAnalResult::Ok);
				int	nBad	= result.GetSegmentCount() != aSegment.GetSize();
				for (int64_t i = 0; nBad == 0 && i < aSegment.GetSize(); ++i)
				{
					for (int x = 0; x < data.GetChannels(); ++x)
					{
						for (int k = 0; k < HS_STAT_KINDS; ++k)
						{
							const double	d	= result.GetValue(k, i, x);
							nBad += std::memcmp(&d, &aRef[i][x * HS_STAT_KINDS + k], sizeof(d)) != 0;
						}
					}
				}
				HS_CHECK(nBad == 0);
			}
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	RefSmooth
	// [機能]	変更前の実装と同じ手順で、移動平均か中央値を求める(範囲は先頭から末尾まで)
	// [引数]	data	: 対象のデータ
	//			ch		: チャンネル番号
	//			nStart	: 開始の位置
	//			nCount	: 点数
	//			bMedian	: true:中央値
	// [戻値]	結果
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::vector<float> RefSmooth(const CHsDataMF& data, int ch, int64_t nStart, int64_t nCount, bool bMedian)
	{
		const int64_t		nAbs	= data.GetAbsSteps();
		const int64_t		nLen	= nAbs - nStart;
		const int64_t		nCenter	= nCount / 2;
		std::vector<float>	aVal, aTmp(static_cast<size_t>(nCount), 0.0f), aRes;
		for (int64_t p = nStart - nCenter; p < nStart - nCenter + nLen + nCount; ++p)
		{
			double	d	= 0.0;
			aVal.push_back(p >= 0 && p < nAbs && data.GetData(ch, p, d, false) ? static_cast<float>(d) : FLT_MAX);
		}
		for (int64_t i = 0; i < nLen; ++i)
		{
			double	dTotal	= 0.0;
			int64_t	n		= 0;
			for (int64_t j = 0; j < nCount; ++j)
			{
				const float	f	= aVal[i + j];
				if (f != FLT_MAX)
				{
					if (bMedian)
						aTmp[n] = f;
					else
						dTotal += f;
					++n;
				}
			}
			if (bMedian)
			{
				std::sort(aTmp.begin(), aTmp.begin() + n);
				aRes.push_back(aTmp[n / 2]);
			}
			else
				aRes.push_back(static_cast<float>(dTotal / static_cast<double>(n)));
		}
		return aRes;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CheckFilter
	// [機能]	フィルターの結果が、どのスレッド数でも同じで、移動平均と中央値は参照の実装と同じことを確かめる
	// [引数]	data	: 対象のデータ
	//			param	: フィルターの指定
	//			pszTag	: 結果の TAG
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void CheckFilter(const CHsDataMF& data, const HsFilterParam& param, const char* pszTag)
	{
		CHsDataMF			one		= data;
		CHsFloatArray		afOne;
		const EHsAnalResult	eOne	= HsApplyFilter(one, param, pszTag, nullptr, &afOne, 1);
		for (const int nThreads : THREADS)
		{
			CHsDataMF		work	= data;
			CHsFloatArray	af;
			StageLog		log;
			HS_CHECK(HsApplyFilter(work, param, pszTag, &log, &af, nThreads) == eOne);
			HS_CHECK(SameData(work, one) && SameBytes(af, afOne));
		}
		const bool	bMedian	= param.eType == EHsFilterType::Median;
		if (eOne == EHsAnalResult::Ok && (bMedian || param.eType == EHsFilterType::MovingAvg))
		{
			const std::vector<float>	ref	= RefSmooth(data, param.nChannel, param.nStart, param.nAvgCount, bMedian);
			HS_CHECK(static_cast<int64_t>(ref.size()) == afOne.GetSize()
				&& std::memcmp(ref.data(), afOne.GetData(), ref.size() * sizeof(float)) == 0);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestParallel
	// [機能]	複数のスレッドで行う統計、フィルター、積算の結果が、1スレッドと全部の bit で同じことを確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestParallel()
	{
		const fs::path	dir	= fs::temp_directory_path() / HsTestTempName(u8"hs_par_");
		fs::create_directories(dir);
		for (const int64_t nSteps : { 1, 2, 3, 5, 40, 3000, 40000 })
		{
			for (const bool bDelay : { false, true })
			{
				CHsDataMF	data;
				HS_CHECK(HsTestMixed(data, dir, nSteps, bDelay));
				CheckReadValues(data);

				// 統計: 全体、範囲外、0～2点、多数の小さい区間-------------------------------------
				CHsStatSegmentArray	aSeg;
				aSeg.Add(HsStatSegment{ 0, data.GetAbsSteps() });
				aSeg.Add(HsStatSegment{ -7, 30 });
				aSeg.Add(HsStatSegment{ nSteps - 2, 9 });
				for (int n = 0; n <= 2; ++n)
					aSeg.Add(HsStatSegment{ 0, n });
				for (const bool bCorrect : { false, true })
					CheckStat(data, aSeg, bCorrect);
				if (nSteps >= 3000)
				{
					CHsStatSegmentArray	aMany;
					for (int64_t i = 0; i * 24 < nSteps && i < 400; ++i)
						aMany.Add(HsStatSegment{ i * 24, 24 });
					aMany.Add(HsStatSegment{ 0, nSteps });
					CheckStat(data, aMany, true);
				}

				// フィルター-----------------------------------------------------------------------
				for (const int ch : { 0, 1, 6, 7 })
				{
					for (const EHsFilterType eType : { EHsFilterType::MovingAvg, EHsFilterType::Median,
						EHsFilterType::Differential, EHsFilterType::Integral, EHsFilterType::LowPass })
					{
						for (const int nCount : { 3, 24 })
						{
							HsFilterParam	param;
							param.eType		= eType;
							param.nChannel	= ch;
							param.nAvgCount	= nCount;
							param.nStart	= nSteps > 40 ? 17 : 0;
							CheckFilter(data, param, "F");
							if (nSteps <= 3000)
								CheckFilter(data, param, "C1");		// 既にあるチャンネルに書く
						}
					}
				}
				// 元のチャンネルに上書き、接点に書く
				HsFilterParam	self;
				self.nChannel = 0;
				CheckFilter(data, self, "C0");
				CheckFilter(data, self, "C12");

				// 積算-----------------------------------------------------------------------------
				if (nSteps >= 40)
				{
					CHsIntegralDataArray	idc;
					for (const char* psz : { "C0", "C6", "C7" })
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
					idc.m_rngInfo.m_daRange[0] = static_cast<double>(data.GetSteps() - 1);
					CHsInt64Array	aPos;
					aPos.Add(0);
					CHsIntegResult	one;
					HS_CHECK(HsCalcIntegrate(data, idc, aPos, true, one, nullptr, nullptr, 1) == EHsAnalResult::Ok);
					for (const int nThreads : THREADS)
					{
						CHsIntegResult	result;
						HS_CHECK(HsCalcIntegrate(data, idc, aPos, true, result, nullptr, nullptr, nThreads) == EHsAnalResult::Ok);
						int	nBad	= 0;
						for (int s = 0; s < 2; ++s)
						{
							for (int i = 0; i < 3; ++i)
							{
								const double	a[2]	= { result.GetSum(0, s, i), result.GetValue(0, s, i) };
								const double	b[2]	= { one.GetSum(0, s, i), one.GetValue(0, s, i) };
								nBad += std::memcmp(a, b, sizeof(a)) != 0;
							}
						}
						for (int x = 0; x < data.GetChannels(); ++x)
						{
							for (int k = 0; k < HS_STAT_KINDS; ++k)
							{
								const double	a	= result.GetStat().GetValue(k, 0, x);
								const double	b	= one.GetStat().GetValue(k, 0, x);
								nBad += std::memcmp(&a, &b, sizeof(a)) != 0;
							}
						}
						HS_CHECK(nBad == 0);
					}
				}
			}
		}

		// 途中の中止では、結果とデータを変えない---------------------------------------------------
		CHsDataMF	data;
		HS_CHECK(HsTestMixed(data, dir, 40000, false));
		CHsStatSegmentArray	aSeg;
		aSeg.Add(HsStatSegment{ 0, 100 });
		CHsStatResult	keep;
		HS_CHECK(HsCalcStat(data, aSeg, false, keep) == EHsAnalResult::Ok);
		for (int i = 0; i < 20; ++i)
			aSeg.Add(HsStatSegment{ 0, data.GetAbsSteps() });
		for (const int nThreads : THREADS)
		{
			CancelAt	stop(3);
			HS_CHECK(HsCalcStat(data, aSeg, false, keep, &stop, nThreads) == EHsAnalResult::Canceled && keep.GetSegmentCount() == 1);
			for (const EHsFilterType eType : { EHsFilterType::MovingAvg, EHsFilterType::Differential })
			{
				HsFilterParam	param;
				param.eType = eType;
				CHsDataMF	work	= data;
				int			nCalls	= 0;
				for (;; ++nCalls)		// 通知のどの回で中止しても、データは変わらない
				{
					CancelAt	cancel(nCalls);
					if (HsApplyFilter(work, param, "F", &cancel, nullptr, nThreads) == EHsAnalResult::Ok)
						break;
					HS_CHECK(SameData(work, data) && work.GetChannels() == data.GetChannels());
				}
				HS_CHECK(nCalls > 0);
			}
		}
		std::error_code	ec;
		fs::remove_all(dir, ec);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void MeasureStat(const fs::path& sample)
	{
		const fs::path	path	= sample / "4WD.tmd";
		if (!fs::exists(path))
			return;
		CHsDataMF	data;
		if (!LoadData(data, path))
			return;
		CHsStatSegmentArray	aSeg;
		aSeg.Add(HsStatSegment{ 0, data.GetSteps() });
		CHsStatResult	result;
		const auto	start	= std::chrono::steady_clock::now();
		HS_CHECK(HsCalcStat(data, aSeg, true, result) == EHsAnalResult::Ok);
		const double	dMs	= std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
		std::printf("stat 4WD.tmd: %lld steps x %d ch: %.1f ms\n", static_cast<long long>(data.GetSteps()), data.GetChannels(), dMs);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	main
// [機能]	統計、積算、フィルター、2次元頻度の試験を実行する
// [引数]	なし
// [戻値]	0:成功、1:失敗、77:正解かサンプルがない(照合を飛ばした)
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	TestIntegMissing
// [機能]	積算が欠測を足さないことと、上下限の置き換えが有効な点だけなことを確かめる
// [引数]	なし
// [戻値]	なし
// [備考]	A は記録値 0 が欠測の整数、B は非数を含む実数、C は全部が欠測
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void TestIntegMissing()
{
	const fs::path	dir	= fs::temp_directory_path() / HsTestTempName(u8"hs_integ_missing_");
	fs::create_directories(dir);
	HSS_TMD_DATAINFO	a	= HsTestInfo("A");
	a.fMinLimit	= 0.0f;
	a.fMaxLimit	= 60000.0f;
	HSS_TMD_DATAINFO	c	= a;
	std::strcpy(c.szTagName, "C");
	CHsDataMF	data;
	HS_CHECK(HsTestLoadU16(data, dir, { a, c }, { 1, 0, 0, 0, 3, 0, 0, 0, 5, 0, 9, 0 }));
	HSS_TMD_DATAINFO	b	= HsTestInfo("B");
	b.cDataType	= HS_TMD_TYPE_R32;
	CHsScaleDataArray	aAdd;
	aAdd.Add(CHsScaleData(b, false));
	CHsDataMF	work;
	HS_CHECK(work.AssignAppended(data, aAdd) == EHsLoadResult::Ok);
	const double	N			= std::numeric_limits<double>::quiet_NaN();
	const double	aValue[6]	= { N, 2, -4, N, 100, 1 };
	for (int i = 0; i < 6; ++i)
	{
		work.SetData(2, i, aValue[i]);
	}

	// 項目は A、A(下限 2、上限 4)、B、B(下限 0、上限 10)、C(下限 5)
	CHsIntegralDataArray	idc;
	const auto				Add	= [&idc](const char* pszTag, const float* pLow, const float* pHigh)
	{
		CHsIntegralData	item;
		item.m_strName = item.m_strTag = pszTag;
		item.m_fMulVal			= 1.0f;
		item.m_bUseLowLimit		= pLow != nullptr;
		item.m_fLowLimit		= pLow ? *pLow : 0.0f;
		item.m_bUseHighLimit	= pHigh != nullptr;
		item.m_fHighLimit		= pHigh ? *pHigh : 0.0f;
		idc.Add(item);
	};
	const float	LOW = 2, HIGH = 4, ZERO = 0, TEN = 10, FIVE = 5;
	Add("A", nullptr, nullptr);
	Add("A", &LOW, &HIGH);
	Add("B", nullptr, nullptr);
	Add("B", &ZERO, &TEN);
	Add("C", &FIVE, nullptr);
	idc.m_straStep.Add("total");
	idc.m_straStep.Add("part");
	idc.m_daPos.Add(0.0);
	idc.m_naPos.Add(0);
	idc.m_naType.Add(0);
	idc.m_rngInfo.m_daRange[0] = 5;
	CHsInt64Array	aPos;
	aPos.Add(0);
	CHsIntegResult	result;
	HS_CHECK(HsCalcIntegrate(work, idc, aPos, true, result) == EHsAnalResult::Ok);
	// 5 点を足す: A は 1,欠,3,欠,5。B は欠,2,-4,欠,100
	const double	aWant[5]	= { 9, 2 + 3 + 4, 98, 2 + 0 + 10, 0 };
	for (int i = 0; i < 5; ++i)
	{
		HS_CHECK(result.GetSum(0, 0, i) == aWant[i] && result.GetSum(0, 1, i) == aWant[i]);
	}
	std::error_code	ec;
	fs::remove_all(dir, ec);
}

int main()
{
	const fs::path	sample	= fs::path(std::u8string(reinterpret_cast<const char8_t*>(HS_SAMPLE_DIR))) / "DATA";
	const fs::path	golden	= std::u8string(reinterpret_cast<const char8_t*>(HS_GOLDEN_DIR));
	// 正解がなくても動く試験-----------------------------------------------------------------------
	TestEdge();
	TestIntegMissing();
	TestFilterFixed(sample);
	TestFilterList();
	TestConfigFiles(sample);
	TestDelayTail(sample);
	TestParallel();
	MeasureStat(sample);
	// 旧版の結果との照合---------------------------------------------------------------------------
	const bool	bGolden	= fs::exists(golden / "stat" / "stat.tsv") && fs::exists(sample / "M1015.tmd");
	if (bGolden)
	{
		TestGoldenStat(golden, sample);
		TestGoldenInteg(golden, sample);
		TestGoldenFilter(golden, sample);
		TestGoldenHist(golden, sample);
	}
	std::printf("%d checks, %d failed\n", g_nHsTestCount, g_nHsTestFail);
	if (g_nHsTestFail != 0)
		return 1;
	return bGolden ? 0 : 77;
}
