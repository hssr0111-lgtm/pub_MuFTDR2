//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	bench_tmd.cpp
//	目的		:	TMD の保存と読込みの計測。引数のTMDごとに、非圧縮、NIFSQ8、BLOSC2 の時間と大きさを表示する
//	作成		:	2026/12/28	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <string>
#include <system_error>

#include "lib/HsMeas/HsBlosc2.h"
#include "lib/HsMeas/HsSaveTmd.h"
#include "lib/base/HsParallel.h"

namespace
{
	namespace fs = std::filesystem;

	constexpr int		REPEAT		= 3;					// 計測の繰り返し回数
	constexpr int64_t	LARGE_SIZE	= 100 * 1000 * 1000;		// 展開後がこれより大きければ1回だけ [byte]

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	計測の結果。時間は秒
	//-----------------------------------------------------------------------------------------------------------------
	struct Result
	{
		double	dSave		= 0.0;	// 保存全体
		double	dEncode		= 0.0;	// 保存のうち圧縮
		double	dLoad		= 0.0;	// 読込み全体
		double	dDecode		= 0.0;	// 読込みのうち展開
		int64_t	nFileSize	= 0;	// ファイルの大きさ [byte]
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	U8
	// [機能]	パスを UTF-8 の文字列にする
	// [引数]	path	: パス
	// [戻値]	文字列
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string U8(const fs::path& path)
	{
		const std::u8string	str	= path.u8string();
		return std::string(str.begin(), str.end());
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Elapsed
	// [機能]	開始からの時間を返す
	// [引数]	start	: 開始の時刻
	// [戻値]	時間 [秒]
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double Elapsed(std::chrono::steady_clock::time_point start)
	{
		return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Median
	// [機能]	中央値を返す
	// [引数]	p	: 値。並べ替える
	//			n	: 個数
	// [戻値]	中央値
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double Median(double* p, int n)
	{
		std::sort(p, p + n);
		return p[n / 2];
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ReadBlosc2
	// [機能]	BLOSC2 で保存したファイルのデータ部だけを、指定のスレッド数で読む
	// [引数]	strPath		: ファイル
	//			data		: 保存したデータ
	//			nThreads	: スレッド数
	//			result		: 展開の結果
	//			dDecode		: 展開の時間の出力先
	// [戻値]	true:成功
	// [備考]	データ部の位置と、照合する値は、ヘッダーから求める
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool ReadBlosc2(const std::string& strPath, const CHsDataMF& data, int nThreads, HsBlosc2Data& result, double& dDecode)
	{
		CHsFile			file;
		HSS_TMD_HEADER	header;
		if (!file.OpenRead(strPath.c_str()) || file.Read(&header, sizeof(header)) != static_cast<int64_t>(sizeof(header)))
		{
			return false;
		}
		const int64_t	nTop	= sizeof(header) + sizeof(HSS_TMD_DATAINFO) * static_cast<int64_t>(header.dwChNum);
		HsBlosc2FileHeader	expect;
		expect.dwStepSize	= header.dwStepSize;
		expect.nSteps		= data.GetAbsSteps();
		expect.fSmpRate		= header.fSmpRate;
		expect.cSmpRateType	= header.cSmpRateType;
		HsBlosc2Option	option;
		option.nThreads		= nThreads;
		option.pdCodecSec	= &dDecode;
		return file.Seek(nTop) && HsBlosc2Read(file, file.GetSize() - nTop, expect, option, result, nullptr) == EHsBlosc2Result::Ok;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Measure
	// [機能]	1つの指定で保存と読込みを繰り返して、時間の中央値と大きさを求める
	// [引数]	data	: 保存するデータ
	//			strPath	: 出力するファイル
	//			option	: 保存の指定
	//			nRepeat	: 繰り返し回数
	//			result	: 結果の出力先
	// [戻値]	true:成功、false:保存か読込みの失敗、または読み直した内容が違う
	// [備考]	出力したファイルは消す。BLOSC2 の読込みは、データ部だけを option のスレッド数で読む
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool Measure(CHsDataMF& data, const std::string& strPath, HsTmdSaveOption option, int nRepeat, Result& result)
	{
		const bool	bBlosc	= option.nCompress == HS_TMD_COMPRESS_BLOSC2;
		double		adSave[REPEAT], adEncode[REPEAT] = {}, adLoad[REPEAT], adDecode[REPEAT] = {};
		bool		bOk		= true;
		for (int i = 0; i < nRepeat && bOk; ++i)
		{
			option.pdCodecSec	= &adEncode[i];
			auto	start		= std::chrono::steady_clock::now();
			bOk					= HsSaveTmd(data, strPath.c_str(), option) == EHsSaveResult::Ok;
			adSave[i]			= Elapsed(start);
			// 読込み。1回目は内容も確かめる
			const uint8_t*	pRead	= nullptr;
			int64_t			nRead	= 0;
			CHsDataMF		read;
			HsBlosc2Data	blosc;
			start = std::chrono::steady_clock::now();
			if (bBlosc)
			{
				bOk		= bOk && ReadBlosc2(strPath, data, option.nThreads, blosc, adDecode[i]);
				adLoad[i]	= Elapsed(start);
				pRead	= blosc.abData.GetData();
				nRead	= blosc.abData.GetSize();
			}
			else
			{
				bOk			= bOk && read.Load(strPath.c_str()) == EHsLoadResult::Ok;
				adLoad[i]	= Elapsed(start);
				pRead		= read.GetRawData();
				nRead		= read.GetRawSize();
			}
			bOk = bOk && nRead == data.GetRawSize() && (i > 0 || std::equal(pRead, pRead + nRead, data.GetRawData()));
		}
		std::error_code	ec;
		if (bOk)
		{
			result.dSave		= Median(adSave, nRepeat);
			result.dEncode		= Median(adEncode, nRepeat);
			result.dLoad		= Median(adLoad, nRepeat);
			result.dDecode		= Median(adDecode, nRepeat);
			result.nFileSize	= static_cast<int64_t>(fs::file_size(fs::path(std::u8string(strPath.begin(), strPath.end())), ec));
		}
		fs::remove(fs::path(std::u8string(strPath.begin(), strPath.end())), ec);
		return bOk;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Print
	// [機能]	結果を1行で表示する
	// [引数]	pszName	: 方式の名前
	//			result	: 結果
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Print(const char* pszName, const Result& result)
	{
		std::printf("  %-22s size %11lld  save %8.3f (encode %7.3f)  load %8.3f (decode %7.3f)\n", pszName,
			static_cast<long long>(result.nFileSize), result.dSave, result.dEncode, result.dLoad, result.dDecode);
		std::fflush(stdout);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Bench
	// [機能]	1つのTMDを、各方式で保存して読み込む時間を計測して表示する
	// [引数]	pszPath	: TMDファイル(UTF-8)
	//			dir		: 出力先のフォルダー
	// [戻値]	true:成功
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool Bench(const char* pszPath, const fs::path& dir)
	{
		// 元のファイルの読込み---------------------------------------------------------------------
		CHsDataMF	data;
		auto		start	= std::chrono::steady_clock::now();
		if (data.Load(pszPath) != EHsLoadResult::Ok)
		{
			std::printf("読込みに失敗: %s\n", pszPath);
			return false;
		}
		double		adLoad[REPEAT]	= { Elapsed(start) };
		const int	nRepeat			= data.GetRawSize() > LARGE_SIZE ? 1 : REPEAT;
		for (int i = 1; i < nRepeat; ++i)
		{
			CHsDataMF	again;
			start = std::chrono::steady_clock::now();
			if (again.Load(pszPath) != EHsLoadResult::Ok)
			{
				return false;
			}
			adLoad[i] = Elapsed(start);
		}
		std::error_code	ec;
		const std::string	strSource	= pszPath;
		std::printf("%s\n", pszPath);
		std::printf("  %d ch, %lld steps, step %u byte, raw %lld byte, repeat %d\n", data.GetChannels(),
			static_cast<long long>(data.GetAbsSteps()), data.GetStepSize(), static_cast<long long>(data.GetRawSize()), nRepeat);
		std::printf("  original (type %d)      size %11lld  load %8.3f\n", data.GetCompressType(),
			static_cast<long long>(fs::file_size(fs::path(std::u8string(strSource.begin(), strSource.end())), ec)),
			Median(adLoad, nRepeat));

		// 各方式の保存と読込み---------------------------------------------------------------------
		const std::string	strOut	= U8(dir / "bench.tmd");
		HsTmdSaveOption		option;
		// Mk3 は BLOSC2 だけで使えるので、ほかの方式は Mk2 で書く
		option.eMagic = data.GetMagicType() == EHsTmdMagic::Mk3 ? EHsTmdMagic::Mk2 : data.GetMagicType();
		Result	result;
		bool	bOk	= Measure(data, strOut, option, nRepeat, result);
		if (bOk)
		{
			Print("none", result);
		}
		option.nCompress = HS_TMD_COMPRESS_NIFSQ8;
		if (data.GetStepSize() % 2 == 0 && data.GetStepSize() <= 4096)
		{
			if (Measure(data, strOut, option, nRepeat, result))
			{
				Print("nifsq8", result);
			}
			else
			{
				bOk = false;
			}
		}
		option.nCompress = HS_TMD_COMPRESS_BLOSC2;
		for (const EHsBlosc2Delta eDelta : { EHsBlosc2Delta::Auto, EHsBlosc2Delta::Best })
		{
			for (const int nThreads : { 1, 8, 16 })
			{
				option.nThreads	= nThreads;
				option.eDelta	= eDelta;
				char	szName[32];
				std::snprintf(szName, sizeof(szName), "blosc2 %s t%d", eDelta == EHsBlosc2Delta::Auto ? "auto" : "best", nThreads);
				if (Measure(data, strOut, option, nRepeat, result))
				{
					Print(szName, result);
				}
				else
				{
					std::printf("  %s: 失敗\n", szName);
					bOk = false;
				}
			}
		}
		return bOk;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	main
// [機能]	引数の各TMDを計測する
// [引数]	argc	: 引数の数
//			argv	: 引数。1番目は作業用のフォルダー、2番目以降がTMDファイル
// [戻値]	0:すべて成功、1:引数がないか、失敗があった
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int main(int argc, char* argv[])
{
	if (argc < 3)
	{
		std::printf("usage: hs_bench_tmd workdir file.tmd ...\n");
		return 1;
	}
	const std::string	strDir	= argv[1];
	const fs::path		dir		= std::u8string(strDir.begin(), strDir.end());
	std::error_code		ec;
	fs::create_directories(dir, ec);
	std::printf("threads %d, time [s]\n", HsGetThreadCount());
	bool	bOk	= true;
	for (int i = 2; i < argc; ++i)
	{
		bOk = Bench(argv[i], dir) && bOk;
	}
	return bOk ? 0 : 1;
}
