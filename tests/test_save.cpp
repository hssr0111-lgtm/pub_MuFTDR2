//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	test_save.cpp
//	目的		:	保存、抽出、換算の試験。旧コードの出力(golden_save/)があれば照合する
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <system_error>
#include <vector>

#include "core/HsBatch.h"
#include "core/HsSaveRange.h"
#include "lib/HsMeas/HsBlosc2.h"
#include "lib/HsMeas/HsNifsq8.h"
#include "lib/HsMeas/HsSaveText.h"
#include "lib/HsMeas/HsTmdText.h"
#include "lib/HsMeas/HsValueText.h"
#include "lib/base/HsConv.h"
#include "lib/base/HsCrc32.h"
#include "lib/base/HsNumText.h"
#include "lib/base/HsParallel.h"
#include "HsTest.h"
#include "HsTestGolden.h"
#include "HsTestTmd.h"
#include "platform/HsPlatform.h"

namespace
{
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Load
	// [機能]	TMDファイルを読む
	// [引数]	data	: 読み込み先
	//			path	: ファイル名
	// [戻値]	true:成功
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool Load(CHsDataMF& data, const fs::path& path)
	{
		return data.Load(U8(path).c_str()) == EHsLoadResult::Ok;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Option
	// [機能]	TMDの保存の条件を作る
	// [引数]	nCompress	: HS_TMD_COMPRESS_xxx
	//			nStart		: 開始ステップ
	//			nEnd		: 終了ステップ(このステップは含まない)、0 なら最後まで
	//			nStep		: 間引きの間隔
	// [戻値]	保存の条件
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	HsTmdSaveOption Option(int nCompress, int64_t nStart = 0, int64_t nEnd = 0, int64_t nStep = 1)
	{
		HsTmdSaveOption	option;
		option.nCompress	= nCompress;
		option.nStart		= nStart;
		option.nEnd			= nEnd;
		option.nStep		= nStep;
		return option;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CountFiles
	// [機能]	フォルダー内の項目の数を数える
	// [引数]	dir	: フォルダー
	// [戻値]	項目の数
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int CountFiles(const fs::path& dir)
	{
		int	n	= 0;
		for ([[maybe_unused]] const auto& entry : fs::directory_iterator(dir))
		{
			++n;
		}
		return n;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MakeSmall
	// [機能]	U16、100ステップの小さいデータを作って読む
	// [引数]	data		: 読み込み先
	//			dir			: 作業用のフォルダー
	//			nChannels	: チャンネル数。TAG は T0、T1、…
	// [戻値]	true:成功
	// [備考]	値は、先頭からの通し番号の37倍
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool MakeSmall(CHsDataMF& data, const fs::path& dir, int nChannels = 2)
	{
		std::vector<HSS_TMD_DATAINFO>	info;
		for (int i = 0; i < nChannels; ++i)
		{
			info.push_back(HsTestInfo(("T" + std::to_string(i)).c_str()));
		}
		std::vector<uint16_t>	values;
		for (int i = 0; i < 100 * nChannels; ++i)
		{
			values.push_back(static_cast<uint16_t>(i * 37));
		}
		return HsTestLoadU16(data, dir, info, values);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestRoundTrip
	// [機能]	サンプルのTMDを非圧縮、NIFSQ8、BLOSC2 で保存し、読み直して同じ内容になることを確かめる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	サンプルがなければ省略する
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestRoundTrip(const fs::path& dir)
	{
		const fs::path	sample	= P(HS_SAMPLE_DIR);
		std::error_code	ec;
		if (!fs::exists(sample, ec))
		{
			std::printf("skip: no sample\n");
			return;
		}
		int	nFiles = 0, nData = 0, nSameData = 0;
		// サンプルのTMD(100MB 以下)を順に処理------------------------------------------------------
		for (const auto& entry : fs::recursive_directory_iterator(sample))
		{
			std::string	ext	= U8(entry.path().extension());
			std::transform(ext.begin(), ext.end(), ext.begin(), [](char c) { return static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c); });
			CHsDataMF	src;
			if (ext != ".tmd" || entry.file_size() > 100 * 1000 * 1000 || !Load(src, entry.path()) || src.IsTruncated())
			{
				continue;
			}
			++nFiles;
			// 非圧縮、NIFSQ8、BLOSC2 で保存して比べる---------------------------------------------------------
			for (int nCompress = 0; nCompress <= HS_TMD_COMPRESS_BLOSC2; ++nCompress)
			{
				const fs::path	out	= dir / "round.tmd";
				HsTmdSaveOption	option	= Option(nCompress);
				option.eMagic	= src.GetMagicType();
				const EHsSaveResult	eResult	= HsSaveTmd(src, U8(out).c_str(), option);
				HS_CHECK(eResult == EHsSaveResult::Ok);
				CHsDataMF	dst;
				HS_CHECK(eResult == EHsSaveResult::Ok && Load(dst, out));
				const std::string	diff	= Diff(src, dst);
				HS_CHECK(diff.empty());
				if (!diff.empty())
				{
					std::printf("  %s (%d): %s\n", U8(entry.path()).c_str(), nCompress, diff.c_str());
				}
				// 元も圧縮なら、圧縮データが同じ数を数える(不一致は表示だけ)-----------------------
				if (nCompress == 1 && src.GetCompressType() == HS_TMD_COMPRESS_NIFSQ8)
				{
					const size_t		nTop	= sizeof(HSS_TMD_HEADER) + sizeof(HSS_TMD_DATAINFO) * src.GetChannels();
					const std::string	a		= ReadAll(entry.path()).substr(nTop);
					const std::string	b		= ReadAll(out).substr(nTop);
					++nData;
					nSameData += a == b;
					if (a != b)
					{
						std::printf("  compressed data differs: %s (%zu -> %zu)\n", U8(entry.path()).c_str(), a.size(), b.size());
					}
				}
			}
		}
		std::printf("round trip: %d files, compressed data same %d/%d\n", nFiles, nSameData, nData);
		HS_CHECK(nFiles > 0);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestNifsq8
	// [機能]	NIFSQ8 の符号化と復号の往復を確かめる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	符号の特別な値を通る値の列で確かめる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestNifsq8(const fs::path& dir)
	{
		const std::string	path	= U8(dir / "n.bin");
		for (const int nSteps : { 1, 2, 3, 17, 100000 })
		{
			// 値の列を作る(特別な値の区間と、小さい値の区間)---------------------------------------
			const int				nWords	= 3;
			std::vector<uint16_t>	values;
			uint32_t				seed	= 1;
			for (int i = 0; i < nSteps * nWords; ++i)
			{
				seed = seed * 1103515245u + 12345u;
				const uint16_t	special[]	= { 0, 32767, 32768, 32769, 65535, 1, 49151, 16384 };
				values.push_back((i / 97) % 3 == 0 ? special[(seed >> 16) % 8] : static_cast<uint16_t>((seed >> 16) % ((i / 500) % 7 * 40 + 1)));
			}
			// 符号化する---------------------------------------------------------------------------
			CHsFile				file;
			CHsNifsq8Encoder	encoder;
			HS_CHECK(file.OpenWrite(path.c_str()) && encoder.Open(file, nWords));
			for (int i = 0; i < nSteps; ++i)
			{
				HS_CHECK(encoder.EncodeStep(&values[static_cast<size_t>(i) * nWords]));
			}
			HS_CHECK(encoder.Close() && file.Close());
			// 復号して比べる-----------------------------------------------------------------------
			CHsNifsq8Decoder	decoder;
			HS_CHECK(file.OpenRead(path.c_str()) && decoder.Open(file) == EHsDecodeResult::Step);
			uint16_t	word[3];
			int			n	= 0;
			bool		bSame	= true;
			EHsDecodeResult	eResult;
			while ((eResult = decoder.DecodeStep(word)) == EHsDecodeResult::Step && n < nSteps)
			{
				bSame = bSame && std::memcmp(word, &values[static_cast<size_t>(n) * nWords], 6) == 0;
				++n;
			}
			HS_CHECK(eResult == EHsDecodeResult::End && n == nSteps && bSame);
		}
		// 語数の範囲(1～2048)----------------------------------------------------------------------
		CHsFile				file;
		CHsNifsq8Encoder	encoder;
		HS_CHECK(file.OpenWrite(path.c_str()) && !encoder.Open(file, 0) && !encoder.Open(file, 2049) && encoder.Open(file, 2048));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SetCrc
	// [機能]	ファイルの内容の、BLOSC2 の先頭部の CRC を計算し直す
	// [引数]	image	: ファイルの内容
	//			nTop	: データ部の先頭の位置
	// [戻値]	なし
	// [備考]	先頭部の大きさは、ヘッダーの数から求める。ファイルに収まらなければ何もしない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void SetCrc(std::string& image, size_t nTop)
	{
		HSS_TMD_BLOCK_HEADER	header;
		std::memcpy(&header, image.data() + nTop, sizeof(header));
		const uint64_t	nLead	= sizeof(header) + uint64_t(header.dwGroups) * sizeof(HSS_TMD_BLOCK_GROUP)
			+ uint64_t(header.dwColumns) * sizeof(HSS_TMD_BLOCK_COLUMN) + uint64_t(header.dwIndexCount) * sizeof(HSS_TMD_BLOCK_INDEX);
		if (nLead > image.size() - nTop)
		{
			return;
		}
		header.dwCrc32 = 0;
		std::memcpy(image.data() + nTop, &header, sizeof(header));
		header.dwCrc32 = HsCrc32(image.data() + nTop, static_cast<int64_t>(nLead));
		std::memcpy(image.data() + nTop, &header, sizeof(header));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestCrc32
	// [機能]	CRC-32 の値が zlib と同じで、分けて計算しても同じことを確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestCrc32()
	{
		HS_CHECK(HsCrc32("123456789", 9) == 0xCBF43926u);
		HS_CHECK(HsCrc32("", 0) == 0);
		HS_CHECK(HsCrc32("a", 1) == 0xE8B7BE43u);
		HS_CHECK(HsCrc32("The quick brown fox jumps over the lazy dog", 43) == 0x414FA339u);
		// 1bit ずつの計算と比べる
		std::string	str;
		for (int i = 0; i < 100; ++i)
		{
			str += static_cast<char>(i * 37 + 11);
			uint32_t	c	= 0xFFFFFFFFu;
			for (const char ch : str)
			{
				c ^= static_cast<uint8_t>(ch);
				for (int b = 0; b < 8; ++b)
				{
					c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1)));
				}
			}
			const int64_t	nSize	= static_cast<int64_t>(str.size());
			HS_CHECK(HsCrc32(str.data(), nSize) == ~c);
			HS_CHECK(HsCrc32(str.data() + nSize / 3, nSize - nSize / 3, HsCrc32(str.data(), nSize / 3)) == ~c);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestParallelFor
	// [機能]	並列の繰り返しが、全部の番号を1回ずつ処理し、失敗で false を返すことを確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestParallelFor()
	{
		struct Count
		{
			std::vector<std::atomic<int>>	anDone;			// 番号ごとの処理の回数
			std::atomic<int>				nBadThread{ 0 };	// 範囲外のスレッド番号の回数
			int								nThreads	= 0;
			int64_t							nFail		= -1;	// 失敗にする番号
		};
		const auto	Func	= [](void* pArg, int64_t nIndex, int nThread)
		{
			Count&	count	= *static_cast<Count*>(pArg);
			count.nBadThread += nThread < 0 || nThread >= count.nThreads;
			++count.anDone[static_cast<size_t>(nIndex)];
			return nIndex != count.nFail;
		};
		HS_CHECK(HsGetThreadCount() >= 1);
		for (const int nThreads : { 0, 1, 3, 100 })
		{
			for (const int nSize : { 0, 1, 2, 1000 })
			{
				Count	count;
				count.anDone	= std::vector<std::atomic<int>>(static_cast<size_t>(nSize));
				count.nThreads	= nThreads > 0 ? nThreads : HsGetThreadCount();
				HS_CHECK(HsParallelFor(nSize, nThreads, Func, &count));
				HS_CHECK(count.nBadThread == 0 && std::all_of(count.anDone.begin(), count.anDone.end(), [](const std::atomic<int>& n) { return n == 1; }));
			}
			Count	count;
			count.anDone	= std::vector<std::atomic<int>>(1000);
			count.nThreads	= nThreads > 0 ? nThreads : HsGetThreadCount();
			count.nFail		= 10;
			HS_CHECK(!HsParallelFor(1000, nThreads, Func, &count));
			HS_CHECK(std::all_of(count.anDone.begin(), count.anDone.end(), [](const std::atomic<int>& n) { return n <= 1; }));
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MakeTyped
	// [機能]	指定の型のチャンネルを持つ非圧縮の TMD を作って読む
	// [引数]	data	: 読み込み先
	//			dir		: 作業用のフォルダー
	//			types	: 列(データ)ごとの型。接点の型は、bit の数のチャンネルになる
	//			nRows	: ステップ数
	// [戻値]	true:成功
	// [備考]	値は、列ごとに、少しずつ増える値、乱数、一定の値を順に使う
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool MakeTyped(CHsDataMF& data, const fs::path& dir, const std::vector<int>& types, int64_t nRows)
	{
		std::vector<HSS_TMD_DATAINFO>	info;
		std::vector<int>				widths;
		for (const int nType : types)
		{
			const bool	bBit	= nType >= HS_TMD_TYPE_B8 && nType <= HS_TMD_TYPE_B32;
			const int	nWidth	= nType == HS_TMD_TYPE_U8 || nType == HS_TMD_TYPE_S8 || nType == HS_TMD_TYPE_B8 ? 1
				: nType == HS_TMD_TYPE_U16 || nType == HS_TMD_TYPE_S16 || nType == HS_TMD_TYPE_B16 ? 2
				: nType == HS_TMD_TYPE_R64 || nType == HS_TMD_TYPE_TIME2 ? 8 : 4;
			widths.push_back(nWidth);
			for (int i = 0; i < (bBit ? nWidth * 8 : 1); ++i)
			{
				HSS_TMD_DATAINFO	one	= HsTestInfo(("C" + std::to_string(info.size())).c_str());
				one.cDataType = static_cast<int8_t>(nType);
				info.push_back(one);
			}
		}
		HSS_TMD_HEADER	header	= {};
		std::memcpy(header.szMagic, HS_TMD_MAGIC_MK1, HS_TMD_MAGIC_LEN);
		header.fSmpRate		= 10.0f;
		header.cSmpRateType	= HS_TMD_TIME_SEC;
		for (const int nWidth : widths)
		{
			header.dwStepSize += static_cast<uint32_t>(nWidth);
		}
		header.dwStepNum	= static_cast<uint32_t>(nRows);
		header.dwChNum		= static_cast<uint32_t>(info.size());
		std::string	image(reinterpret_cast<const char*>(&header), sizeof(header));
		image.append(reinterpret_cast<const char*>(info.data()), info.size() * sizeof(HSS_TMD_DATAINFO));
		image.reserve(image.size() + static_cast<size_t>(nRows) * header.dwStepSize);
		uint32_t	seed	= 1;
		uint64_t	walk	= 0;
		for (int64_t r = 0; r < nRows; ++r)
		{
			for (size_t c = 0; c < widths.size(); ++c)
			{
				seed = seed * 1103515245u + 12345u;
				walk += c == 0 ? seed >> 30 : 0;
				// 乱数は、下位の bit に周期が出ないように混ぜる(splitmix64)
				uint64_t	mix	= (static_cast<uint64_t>(r) * widths.size() + c + 1) * 0x9E3779B97F4A7C15u;
				mix = (mix ^ (mix >> 30)) * 0xBF58476D1CE4E5B9u;
				mix = (mix ^ (mix >> 27)) * 0x94D049BB133111EBu;
				const uint64_t	v	= c % 3 == 0 ? walk : c % 3 == 1 ? mix ^ (mix >> 31) : static_cast<uint64_t>(c);
				image.append(reinterpret_cast<const char*>(&v), static_cast<size_t>(widths[c]));
			}
		}
		WriteAll(dir / "typed.tmd", image);
		return Load(data, dir / "typed.tmd");
	}

	// 全部の型を1つずつ。1ステップは 45 byte
	const std::vector<int>	ALL_TYPES	= { HS_TMD_TYPE_U16, HS_TMD_TYPE_S16, HS_TMD_TYPE_U32, HS_TMD_TYPE_S32, HS_TMD_TYPE_U8,
		HS_TMD_TYPE_S8, HS_TMD_TYPE_R32, HS_TMD_TYPE_R64, HS_TMD_TYPE_TIME, HS_TMD_TYPE_TIME2, HS_TMD_TYPE_B8, HS_TMD_TYPE_B16,
		HS_TMD_TYPE_B32 };

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SameAsRaw
	// [機能]	同じ指定で非圧縮と BLOSC2 の保存をして、読み直した内容が同じかを調べる
	// [引数]	data	: 保存するデータ
	//			dir		: 作業用のフォルダー
	//			option	: 保存の指定(圧縮の方式は無視する)
	// [戻値]	true:同じ
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool SameAsRaw(CHsDataMF& data, const fs::path& dir, HsTmdSaveOption option)
	{
		CHsDataMF	raw, packed;
		option.nCompress = HS_TMD_COMPRESS_NONE;
		if (HsSaveTmd(data, U8(dir / "raw.tmd").c_str(), option) != EHsSaveResult::Ok || !Load(raw, dir / "raw.tmd"))
		{
			return false;
		}
		option.nCompress = HS_TMD_COMPRESS_BLOSC2;
		if (HsSaveTmd(data, U8(dir / "b2.tmd").c_str(), option) != EHsSaveResult::Ok || !Load(packed, dir / "b2.tmd"))
		{
			return false;
		}
		return packed.GetCompressType() == HS_TMD_COMPRESS_BLOSC2 && !packed.IsTruncated() && Diff(raw, packed).empty()
			&& raw.GetRawSize() == packed.GetRawSize()
			&& std::memcmp(raw.GetRawData(), packed.GetRawData(), static_cast<size_t>(raw.GetRawSize())) == 0;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	DataTop
	// [機能]	ファイルの中の、データ部の先頭の位置を返す
	// [引数]	data	: 保存したデータ
	//			bOld	: true:前の版の形(MK1、MK2)、false:MK3
	// [戻値]	位置 [byte]
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	size_t DataTop(const CHsDataMF& data, bool bOld = false)
	{
		const size_t	nChannels	= static_cast<size_t>(data.GetChannels());
		return bOld ? sizeof(HSS_TMD_HEADER) + sizeof(HSS_TMD_DATAINFO) * nChannels
			: sizeof(HSS_TMD3_HEADER) + sizeof(HSS_TMD3_CHANNEL) * nChannels;
	}

	// 差分の5つの方式
	constexpr EHsBlosc2Delta	DELTAS[]	= { EHsBlosc2Delta::Auto, EHsBlosc2Delta::Best, EHsBlosc2Delta::Off,
		EHsBlosc2Delta::First, EHsBlosc2Delta::Second };

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestBlosc2
	// [機能]	BLOSC2 の保存と読込みで、値が変わらないことを確かめる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	型、行ブロックの境目、範囲と間引き、大きいステップ、差分の方式、スレッド数
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestBlosc2(const fs::path& dir)
	{
		const HsTmdSaveOption	option	= Option(HS_TMD_COMPRESS_BLOSC2);
		CHsDataMF				data;
		// 行ブロックの境目-------------------------------------------------------------------------
		for (const int64_t nRows : { 1, 2, 65535, 65536, 65537 })
		{
			HS_CHECK(MakeTyped(data, dir, ALL_TYPES, nRows) && data.GetStepSize() == 45);
			HS_CHECK(SameAsRaw(data, dir, option));
		}
		// 範囲、間引き、一部の列-------------------------------------------------------------------
		HS_CHECK(MakeTyped(data, dir, ALL_TYPES, 200000));
		for (const int64_t nStep : { 1, 2, 7, 1000 })
		{
			HS_CHECK(SameAsRaw(data, dir, Option(0, 3, 150001, nStep)));
		}
		HS_CHECK(data.SetChannelSave(0, false) && data.SetChannelSave(2, false) && data.SetChannelSave(7, false));
		HS_CHECK(SameAsRaw(data, dir, option));
		HS_CHECK(SameAsRaw(data, dir, Option(0, 65000, 140000, 3)));

		// 1ステップが 4097 byte 超、まとまりが複数-------------------------------------------------
		HS_CHECK(MakeTyped(data, dir, std::vector<int>(600, HS_TMD_TYPE_R64), 1000) && SameAsRaw(data, dir, option));
		HS_CHECK(MakeTyped(data, dir, std::vector<int>(75, HS_TMD_TYPE_R64), 65537) && SameAsRaw(data, dir, option));
		HS_CHECK(SameAsRaw(data, dir, Option(0, 1, 0, 1)));

		// 差分の5つの方式--------------------------------------------------------------------------
		HS_CHECK(MakeTyped(data, dir, ALL_TYPES, 70000));
		const size_t	nIndexTop	= DataTop(data) + sizeof(HSS_TMD_BLOCK_HEADER) + sizeof(HSS_TMD_BLOCK_GROUP)
			+ ALL_TYPES.size() * sizeof(HSS_TMD_BLOCK_COLUMN);
		std::array<size_t, 5>	aSize	= {};
		for (const EHsBlosc2Delta eDelta : DELTAS)
		{
			HsTmdSaveOption	opt	= option;
			opt.eDelta = eDelta;
			HS_CHECK(SameAsRaw(data, dir, opt));
			const std::string	file	= ReadAll(dir / "b2.tmd");
			aSize[static_cast<size_t>(eDelta)] = file.size();
			std::array<int, 3>	anCount	= {};
			for (size_t i = 0; i < ALL_TYPES.size() * 2; ++i)
			{
				HSS_TMD_BLOCK_INDEX	index;
				std::memcpy(&index, file.data() + nIndexTop + i * sizeof(index), sizeof(index));
				HS_CHECK(index.ucFilter < 3);
				++anCount[index.ucFilter % 3];
			}
			const int	nAll	= static_cast<int>(ALL_TYPES.size() * 2);
			HS_CHECK(eDelta != EHsBlosc2Delta::Off || anCount[0] == nAll);
			HS_CHECK(eDelta != EHsBlosc2Delta::First || anCount[1] == nAll);
			HS_CHECK(eDelta != EHsBlosc2Delta::Second || anCount[2] == nAll);
			HS_CHECK((eDelta != EHsBlosc2Delta::Best && eDelta != EHsBlosc2Delta::Auto) || (anCount[0] > 0 && anCount[0] < nAll));
		}
		for (const size_t nSize : aSize)
		{
			HS_CHECK(aSize[static_cast<size_t>(EHsBlosc2Delta::Best)] <= nSize);
		}

		// 各幅の最小値、最大値、符号の境目、交互の極値---------------------------------------------
		const std::vector<int>	widthTypes	= { HS_TMD_TYPE_U8, HS_TMD_TYPE_S16, HS_TMD_TYPE_U32, HS_TMD_TYPE_R64 };
		HS_CHECK(MakeTyped(data, dir, widthTypes, 70000));
		for (int64_t r = 0; r < data.GetAbsSteps(); ++r)
		{
			uint8_t*	p	= data.GetStepData(r);
			for (const int nWidth : { 1, 2, 4, 8 })
			{
				const uint64_t	nAll	= nWidth == 8 ? UINT64_MAX : (uint64_t(1) << (nWidth * 8)) - 1;
				const uint64_t	nHigh	= (nAll >> 1) + 1;		// 符号つきの最小値
				const uint64_t	values[]	= { 0, nAll, nHigh - 1, nHigh, 1, nHigh + 1 };
				// 一定、2つの値の交互、全部の値の繰り返しを、区間ごとに変える
				const int64_t	nPart	= r / 997 % 4;
				const uint64_t	v		= nPart == 0 ? values[r / 997 / 4 % 6] : nPart == 1 ? (r % 2 ? nAll : 0)
					: nPart == 2 ? (r % 2 ? nHigh : nHigh - 1) : values[r % 6];
				std::memcpy(p, &v, static_cast<size_t>(nWidth));
				p += nWidth;
			}
		}
		for (const EHsBlosc2Delta eDelta : DELTAS)
		{
			HsTmdSaveOption	opt	= option;
			opt.eDelta = eDelta;
			HS_CHECK(SameAsRaw(data, dir, opt));
		}

		// 大きいステップでは、行ブロックの行数を減らす---------------------------------------------
		const auto	BlockRows	= [&](const std::vector<int>& types, int64_t nRows)
		{
			if (!MakeTyped(data, dir, types, nRows) || !SameAsRaw(data, dir, option))
			{
				return uint32_t(0);
			}
			const std::string	file	= ReadAll(dir / "b2.tmd");
			HSS_TMD_BLOCK_GROUP	group;
			std::memcpy(&group, file.data() + DataTop(data) + sizeof(HSS_TMD_BLOCK_HEADER), sizeof(group));
			return group.dwBlockRows;
		};
		HS_CHECK(BlockRows(std::vector<int>(384, HS_TMD_TYPE_R64), 10) == 65536);		// 3072 byte
		HS_CHECK(BlockRows(std::vector<int>(388, HS_TMD_TYPE_R64), 33000) == 32768);	// 3104 byte。2ブロック
		HS_CHECK(BlockRows(std::vector<int>(25000, HS_TMD_TYPE_R64), 3) == 1024);		// 下限

		// スレッド数によらず、出力と読込みの結果が同じ---------------------------------------------
		for (const int nCase : { 0, 1 })
		{
			HS_CHECK(MakeTyped(data, dir, nCase == 0 ? ALL_TYPES : std::vector<int>(40, HS_TMD_TYPE_S16), 300000));
			std::string	first;
			for (const int nThreads : { 1, 2, 8, 0 })
			{
				HsTmdSaveOption	opt	= option;
				opt.nThreads = nThreads;
				HS_CHECK(SameAsRaw(data, dir, opt));
				const std::string	file	= ReadAll(dir / "b2.tmd");
				HS_CHECK(first.empty() || file == first);
				first = file;
			}
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestValidBits
	// [機能]	有効ビット数が、BLOSC2 の保存と読込み、チャンネルの写しで残ることを確かめる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestValidBits(const fs::path& dir)
	{
		CHsDataMF	data;
		HS_CHECK(MakeTyped(data, dir, { HS_TMD_TYPE_U16, HS_TMD_TYPE_U8, HS_TMD_TYPE_B8, HS_TMD_TYPE_R64 }, 100));
		// チャンネルは U16, U8, 接点8本, R64
		HS_CHECK(data.GetChannels() == 11 && data.GetChannel(0).GetValidBits() == 0);
		CHsDataMF	copy;
		CHsDataMF	out;
		const auto	Save	= [&](CHsDataMF& src, int nCompress)
		{
			return HsSaveTmd(src, U8(dir / "bits.tmd").c_str(), Option(nCompress)) == EHsSaveResult::Ok && Load(out, dir / "bits.tmd");
		};
		// 設定できる範囲は 0～64
		CHsScaleData	scale;
		scale.SetValidBits(100);
		HS_CHECK(scale.GetValidBits() == 64);
		scale.SetValidBits(-1);
		HS_CHECK(scale.GetValidBits() == 0);

		// データ情報から作り直すと消えるので、チャンネルを写して設定する
		CHsScaleDataArray	aCh;
		for (int i = 0; i < data.GetChannels(); ++i)
		{
			CHsScaleData	one	= data.GetChannel(i);
			one.SetValidBits(i == 0 ? 12 : i == 1 ? 9 : i == 10 ? 64 : 3);
			HS_CHECK(aCh.Add(one) >= 0);
		}
		HS_CHECK(copy.AssignBlank(data, aCh) == EHsLoadResult::Ok);
		HS_CHECK(Save(copy, HS_TMD_COMPRESS_BLOSC2));
		// U8 の 9 は幅を超えるので不明、接点は 0
		HS_CHECK(out.GetChannels() == 11 && out.GetChannel(0).GetValidBits() == 12 && out.GetChannel(1).GetValidBits() == 0
			&& out.GetChannel(2).GetValidBits() == 0 && out.GetChannel(10).GetValidBits() == 64);
		CHsDataMF	again	= out;
		HS_CHECK(Save(again, HS_TMD_COMPRESS_BLOSC2) && out.GetChannel(0).GetValidBits() == 12);
		CHsDataMF	added;
		CHsScaleDataArray	add;
		add.Add(again.GetChannel(0));
		HS_CHECK(added.AssignAppended(again, add) == EHsLoadResult::Ok && added.GetChannel(0).GetValidBits() == 12
			&& added.GetChannel(11).GetValidBits() == 12);
		// 接点の列に値があるものは壊れている
		std::string			image	= ReadAll(dir / "bits.tmd");
		const size_t		nTop	= DataTop(out);
		image[nTop + sizeof(HSS_TMD_BLOCK_HEADER) + sizeof(HSS_TMD_BLOCK_GROUP) + 2 * sizeof(HSS_TMD_BLOCK_COLUMN) + 1] = 1;
		SetCrc(image, nTop);
		WriteAll(dir / "bits.tmd", image);
		CHsDataMF	bad;
		HS_CHECK(bad.Load(U8(dir / "bits.tmd").c_str()) == EHsLoadResult::Corrupt);
		// ほかの方式には記録しない
		HS_CHECK(Save(again, HS_TMD_COMPRESS_NONE) && out.GetChannel(0).GetValidBits() == 0);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestBlosc2Damage
	// [機能]	途中で切れたファイル、壊れたファイル、保存の中止を確かめる
	// [引数]	dir		: 作業用のフォルダー
	//			bOld	: true:前の版の形(MK1、データ部の版1)、false:MK3
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestBlosc2Damage(const fs::path& dir, bool bOld)
	{
		constexpr int64_t	ROWS	= 65536 * 2 + 100;
		const std::vector<int>	types	= { HS_TMD_TYPE_U16, HS_TMD_TYPE_R32, HS_TMD_TYPE_U8 };
		const fs::path	target	= dir / "damage.tmd";
		CHsDataMF		data;
		HS_CHECK(MakeTyped(data, dir, types, ROWS));
		HsTmdSaveOption	save	= Option(HS_TMD_COMPRESS_BLOSC2);
		save.bBlosc2V1 = bOld;
		HS_CHECK(HsSaveTmd(data, U8(target).c_str(), save) == EHsSaveResult::Ok);
		const std::string	good	= ReadAll(target);
		const size_t		nTop	= DataTop(data, bOld);
		const size_t		nColumn	= nTop + sizeof(HSS_TMD_BLOCK_HEADER) + sizeof(HSS_TMD_BLOCK_GROUP);
		const size_t		nIndex	= nColumn + types.size() * sizeof(HSS_TMD_BLOCK_COLUMN);
		const size_t		nChunk	= nIndex + sizeof(HSS_TMD_BLOCK_INDEX) * 9;	// 最初の圧縮データ
		const auto	LoadImage	= [&](const std::string& image, CHsDataMF& out)
		{
			WriteAll(dir / "bad.tmd", image);
			return out.Load(U8(dir / "bad.tmd").c_str());
		};
		// 途中で切れたファイル---------------------------------------------------------------------
		const auto	BlockEnd	= [&](int nBlock)
		{
			HSS_TMD_BLOCK_INDEX	index;
			std::memcpy(&index, good.data() + nIndex + sizeof(index) * static_cast<size_t>(nBlock * 3 + 2), sizeof(index));
			return nTop + static_cast<size_t>(index.qwOffset) + index.dwSize;
		};
		HS_CHECK(BlockEnd(2) == good.size());
		const auto	Truncated	= [&](size_t nSize, int64_t nRows)
		{
			CHsDataMF	out;
			const EHsLoadResult	eResult	= LoadImage(good.substr(0, nSize), out);
			if (nRows == 0)
			{
				return eResult == EHsLoadResult::Corrupt;
			}
			return eResult == EHsLoadResult::Ok && out.IsTruncated() && out.GetAbsSteps() == nRows
				&& std::memcmp(out.GetRawData(), data.GetRawData(), static_cast<size_t>(out.GetRawSize())) == 0;
		};
		HS_CHECK(Truncated(good.size() - 1, 65536 * 2));
		HS_CHECK(Truncated(BlockEnd(1), 65536 * 2));
		HS_CHECK(Truncated(BlockEnd(1) - 1, 65536));
		HS_CHECK(Truncated(BlockEnd(0), 65536));
		HS_CHECK(Truncated(BlockEnd(0) - 1, 0));
		HS_CHECK(Truncated(nChunk, 0));
		HS_CHECK(Truncated(nChunk - 1, 0));
		HS_CHECK(Truncated(nIndex, 0));
		HS_CHECK(Truncated(nTop + 10, 0));
		HS_CHECK(Truncated(nTop, 0));

		// 項目を壊して CRC を合わせる。CRC の後の検査を確かめる-----------------------------------
		const auto	Result	= [&](size_t nPos, uint64_t qwValue, size_t nSize)
		{
			std::string	image	= good;
			std::memcpy(image.data() + nPos, &qwValue, nSize);
			SetCrc(image, nTop);
			CHsDataMF	out;
			return image != good ? LoadImage(image, out) : EHsLoadResult::Ok;
		};
		const auto	Broken	= [&](size_t nPos, uint64_t qwValue, size_t nSize)
		{
			const bool	bOk	= Result(nPos, qwValue, nSize) == EHsLoadResult::Corrupt;
			if (!bOk)
			{
				std::printf("  not corrupt: pos %zu value %llu\n", nPos - nTop, static_cast<unsigned long long>(qwValue));
			}
			return bOk;
		};
		// ヘッダー
		HS_CHECK(Broken(nTop + 0, 'X', 1));
		HS_CHECK(Broken(nTop + 4, 0, 2) && Broken(nTop + 6, 60, 2));
		for (const uint64_t n : { 0u, 0xFFFFFFFFu })
		{
			HS_CHECK(Broken(nTop + 8, n, 4) && Broken(nTop + 12, n, 4) && Broken(nTop + 16, n, 4));
		}
		HS_CHECK(Broken(nTop + 12, 2, 4) && Broken(nTop + 12, 4, 4) && Broken(nTop + 16, 8, 4) && Broken(nTop + 16, 10, 4));
		HS_CHECK(Broken(nTop + 24, 1, 4) && Broken(nTop + 60, 1, 4));
		// 版2で足した欄: 構造体の大きさ、予約、疎の表の大きさ、塊の行数
		if (!bOld)
		{
			HS_CHECK(Broken(nTop + 24, 63, 2) && Broken(nTop + 26, 7, 2) && Broken(nTop + 28, 23, 2) && Broken(nTop + 30, 1, 2));
			HS_CHECK(Broken(nTop + 32, 1, 8) && Broken(nTop + 40, 4095, 4) && Broken(nTop + 44, 1, 4));
		}
		// ヘッダーの版と合わない版は壊れている。版が新しいものは未対応。グループの数だけを増やしたものは壊れている
		HS_CHECK(Result(nTop + 4, bOld ? 2 : 1, 2) == EHsLoadResult::Corrupt);
		HS_CHECK(Result(nTop + 4, 3, 2) == EHsLoadResult::Unsupported);
		HS_CHECK(Broken(nTop + 8, 2, 4));
		// 正しい2グループのファイルは開ける
		{
			CHsScaleDataArray	aCh;
			CHsIntArray			anGroup;
			CHsArray<HsDataGroupInput>	aGroup;
			HS_CHECK(aGroup.SetSize(2));
			for (int g = 0; g < 2; ++g)
			{
				aCh.Add(CHsScaleData(HsTestInfo(g == 0 ? "F" : "S"), false));
				anGroup.Add(g);
				aGroup[g].dSmpRate	= g == 0 ? 10.0 : 5.0;
				aGroup[g].nRows		= g == 0 ? 100 : 50;
				HS_CHECK(aGroup[g].abData.SetSize(aGroup[g].nRows * 2));
			}
			CHsDataMF	two;
			HS_CHECK(two.AssignGroups(data.GetFileHeader(), aCh, anGroup, aGroup, 100) == EHsLoadResult::Ok);
			HS_CHECK(HsSaveTmd(two, U8(dir / "two.tmd").c_str(), Option(HS_TMD_COMPRESS_BLOSC2)) == EHsSaveResult::Ok);
			CHsDataMF	out;
			HS_CHECK(out.Load(U8(dir / "two.tmd").c_str()) == EHsLoadResult::Ok && out.GetGroupCount() == 2
				&& out.GetAbsSteps() == 100);
		}
		// グループ: ステップ数、開始のずれ、周波数、単位、列の数、ステップの大きさ、行数、予約
		const size_t	nGroup	= nTop + sizeof(HSS_TMD_BLOCK_HEADER);
		for (const uint64_t n : { uint64_t(0), uint64_t(ROWS - 1), uint64_t(ROWS + 1), UINT64_MAX })
		{
			HS_CHECK(Broken(nGroup + 0, n, 8));
		}
		HS_CHECK(Broken(nGroup + 8, 1, 8) && Broken(nGroup + 16, 0, 8) && Broken(nGroup + 24, 2, 1) && Broken(nGroup + 25, 1, 1));
		HS_CHECK(Broken(nGroup + 28, 2, 4) && Broken(nGroup + 32, 8, 4) && Broken(nGroup + 40, 1, 4));
		for (const uint64_t n : { 0u, 1u, 1000u, 65535u, 1048577u, 0xFFFFFFFFu })
		{
			HS_CHECK(Broken(nGroup + 36, n, 4));
		}
		// 列: 幅、有効ビット数、グループ番号、予約
		HS_CHECK(Broken(nColumn, 3, 1) && Broken(nColumn, 0, 1) && Broken(nColumn, 4, 1));
		HS_CHECK(Broken(nColumn + 1, 17, 1) && Broken(nColumn + 2, 1, 2) && Broken(nColumn + 4, 1, 4));
		// 索引: 位置、大きさ、CRC、前処理、予約
		for (const size_t nEntry : { size_t(0), size_t(5), size_t(8) })
		{
			const size_t	p	= nIndex + nEntry * sizeof(HSS_TMD_BLOCK_INDEX);
			HS_CHECK(Broken(p, 0, 8) && Broken(p, UINT64_MAX, 8) && Broken(p, 12345, 8));
			HS_CHECK(Broken(p + 8, 0, 4) && Broken(p + 8, 31, 4) && Broken(p + 8, 0xFFFFFFFFu, 4));
			HS_CHECK(Broken(p + 12, 12345, 4));
			HS_CHECK(Broken(p + 16, 3, 1) && Broken(p + 17, 1, 1) && Broken(p + 23, 1, 1));
		}
		// 圧縮データの先頭(2つの CRC を合わせて、先頭の形の検査を確かめる)
		for (const size_t nPos : { 3, 4, 12, 16, 21, 22 })
		{
			std::string	image	= good;
			image[nChunk + nPos] = 0x7F;
			HSS_TMD_BLOCK_INDEX	index;
			std::memcpy(&index, image.data() + nIndex, sizeof(index));
			index.dwCrc32 = HsCrc32(image.data() + nChunk, index.dwSize);
			std::memcpy(image.data() + nIndex, &index, sizeof(index));
			SetCrc(image, nTop);
			CHsDataMF	out;
			HS_CHECK(LoadImage(image, out) == EHsLoadResult::Corrupt);
		}

		// 1byteの書換え。データ部のどこでも、開かないこと-----------------------------------------
		uint32_t	seed	= 7;
		const auto	Random	= [&](size_t n)
		{
			seed = seed * 1103515245u + 12345u;
			const uint32_t	high	= seed >> 16;
			seed = seed * 1103515245u + 12345u;
			return static_cast<size_t>((high << 16 | seed >> 16) % n);
		};
		int			anResult[2]	= {};
		int			nOther		= 0;
		const int	nLead		= static_cast<int>(nChunk - nTop);
		for (int i = 0; i < 900; ++i)
		{
			// 先頭部は全byteを1回ずつ、残りは圧縮データの中
			const size_t	nPos	= i < nLead ? nTop + static_cast<size_t>(i) : nChunk + Random(good.size() - nChunk);
			std::string		image	= good;
			image[nPos] = static_cast<char>(image[nPos] ^ (1 + Random(255)));
			CHsDataMF			out;
			const EHsLoadResult	eResult	= LoadImage(image, out);
			if (eResult == EHsLoadResult::Corrupt || eResult == EHsLoadResult::Unsupported)
			{
				++anResult[eResult == EHsLoadResult::Unsupported];
			}
			else
			{
				++nOther;
			}
		}
		HS_CHECK(nLead < 900 && nOther == 0);
		std::printf("blosc2 damage: lead %d byte, corrupt %d, unsupported %d, other %d\n", nLead, anResult[0], anResult[1], nOther);

		// 中止と失敗で、元のファイルが残る。まとまりが2つになる大きさ------------------------------
		HS_CHECK(MakeTyped(data, dir, std::vector<int>(75, HS_TMD_TYPE_R64), 65537));
		const fs::path	work	= dir / "b2fail";
		fs::create_directories(work);
		const std::string	path	= U8(work / "keep.tmd");
		WriteAll(work / "keep.tmd", "original");
		for (int nAfter = 0; nAfter < 3; ++nAfter)
		{
			Cancel	cancel(nAfter);
			HS_CHECK(HsSaveTmd(data, path.c_str(), Option(HS_TMD_COMPRESS_BLOSC2), &cancel) == EHsSaveResult::Canceled);
			HS_CHECK(ReadAll(work / "keep.tmd") == "original" && CountFiles(work) == 1);
		}
		Cancel	all(3);
		HS_CHECK(HsSaveTmd(data, path.c_str(), Option(HS_TMD_COMPRESS_BLOSC2), &all) == EHsSaveResult::Ok);
		for (int nAfter = 0; nAfter < 3; ++nAfter)
		{
			Cancel		cancel(nAfter);
			CHsDataMF	out;
			HS_CHECK(out.Load(path.c_str(), &cancel) == EHsLoadResult::Canceled && out.GetChannels() == 0);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Repeat
	// [機能]	文字列を繰り返す
	// [引数]	psz		: 文字列
	//			nCount	: 回数
	// [戻値]	繰り返した文字列
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string Repeat(const char* psz, int nCount)
	{
		std::string	str;
		for (int i = 0; i < nCount; ++i)
		{
			str += psz;
		}
		return str;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SameText
	// [機能]	ヘッダーとチャンネルの文字列が全部同じかを調べる
	// [引数]	a, b	: 比べるデータ
	// [戻値]	true:同じ
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool SameText(const CHsDataMF& a, const CHsDataMF& b)
	{
		bool	bSame	= a.GetStartTimeText() == b.GetStartTimeText() && Diff(a, b).empty();
		for (int i = 0; i < a.GetChannels() && i < b.GetChannels(); ++i)
		{
			bSame = bSame && a.GetChannel(i).GetMeasUnit() == b.GetChannel(i).GetMeasUnit();
		}
		return bSame;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestMk3Text
	// [機能]	MK3 の文字の欄の往復と、ほかの形式への保存を確かめる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestMk3Text(const fs::path& dir)
	{
		const fs::path		target	= dir / "mk3.tmd";
		const std::string	path	= U8(target);
		const char*	KANJI	= "\xE6\xB8\xA9";		// 温
		const char*	KANA	= "\xEF\xBD\xB1";		// 半角の ア。Shift_JIS は 1 byte、UTF-8 は 3 byte
		CHsDataMF	small;
		HS_CHECK(MakeSmall(small, dir));

		// Shift_JIS の欄がいっぱいの文字は、MK3 で全部残り、Shift_JIS に戻せる---------------------
		small.SetStartTimeText("2000/01/02-03:04:05");
		small.SetMeasDeviceName(Repeat(KANA, 64).c_str());
		for (int i = 0; i < 4; ++i)
		{
			small.SetComment(i, (i % 2 == 0 ? Repeat(KANA, 128) : Repeat(KANJI, 64)).c_str());
		}
		HS_CHECK(small.SetChannelText(0, EHsChannelText::DeviceName, Repeat(KANA, 31).c_str()));
		HS_CHECK(small.SetChannelText(0, EHsChannelText::TagName, Repeat(KANJI, 15).c_str()));
		HS_CHECK(small.SetChannelText(0, EHsChannelText::DataName, Repeat(KANA, 63).c_str()));
		HS_CHECK(small.SetChannelText(0, EHsChannelText::Unit, Repeat(KANA, 15).c_str()));
		HsTmdSaveOption	raw;
		HS_CHECK(HsSaveTmd(small, path.c_str(), raw) == EHsSaveResult::Ok);
		CHsDataMF	sjis;
		HS_CHECK(Load(sjis, target) && SameText(small, sjis));
		CHsArray<HsTmdTextIssue>	issues;
		HS_CHECK(HsCheckTmdText(sjis, EHsTmdMagic::Mk3, issues) && issues.IsEmpty());
		HS_CHECK(HsSaveTmd(sjis, path.c_str(), Option(HS_TMD_COMPRESS_BLOSC2)) == EHsSaveResult::Ok);
		CHsDataMF	mk3;
		HS_CHECK(Load(mk3, target) && mk3.GetMagicType() == EHsTmdMagic::Mk3 && SameText(sjis, mk3));
		HS_CHECK(std::memcmp(mk3.GetFileHeader().szMagic, HS_TMD_MAGIC_MK3, HS_TMD_MAGIC_LEN) == 0);
		HS_CHECK(HsCheckTmdText(mk3, EHsTmdMagic::Mk1, issues) && issues.IsEmpty());
		HS_CHECK(HsSaveTmd(mk3, path.c_str(), raw) == EHsSaveResult::Ok);
		CHsDataMF	back;
		HS_CHECK(Load(back, target) && back.GetMagicType() == EHsTmdMagic::Mk1 && SameText(small, back));
		// UTF-8 の無圧縮(MK2)には入らない
		HS_CHECK(HsCheckTmdText(mk3, EHsTmdMagic::Mk2, issues) && !issues.IsEmpty() && issues[0].nFlags == HS_FIELD_TOO_LONG);

		// MK3 の欄の上限---------------------------------------------------------------------------
		mk3.SetStartTimeText(std::string(40, 'a').c_str());
		HS_CHECK(mk3.GetStartTimeText().GetLength() == 31);
		mk3.SetMeasDeviceName(Repeat(KANJI, 100).c_str());
		HS_CHECK(mk3.GetDeviceName().GetLength() == 85 * 3);
		for (int i = 0; i < 4; ++i)
		{
			mk3.SetComment(i, ("a" + Repeat(KANJI, 200)).c_str());
			HS_CHECK(mk3.GetComment(i).GetLength() == 1 + 170 * 3);
		}
		HS_CHECK(mk3.SetChannelText(1, EHsChannelText::DeviceName, std::string(126, 'd').c_str()));
		HS_CHECK(!mk3.SetChannelText(1, EHsChannelText::DeviceName, std::string(127, 'd').c_str()));
		HS_CHECK(mk3.SetChannelText(1, EHsChannelText::TagName, Repeat(KANJI, 42).c_str()));
		HS_CHECK(!mk3.SetChannelText(1, EHsChannelText::TagName, std::string(127, 't').c_str()));
		HS_CHECK(mk3.SetChannelText(1, EHsChannelText::DataName, std::string(254, 'n').c_str()));
		HS_CHECK(!mk3.SetChannelText(1, EHsChannelText::DataName, std::string(255, 'n').c_str()));
		HS_CHECK(mk3.SetChannelText(1, EHsChannelText::Unit, std::string(62, 'u').c_str()));
		HS_CHECK(!mk3.SetChannelText(1, EHsChannelText::Unit, std::string(63, 'u').c_str()));

		// 欄いっぱいの文字の往復。読み直して保存すると byte 単位で同じ-----------------------------
		HS_CHECK(HsCheckTmdText(mk3, EHsTmdMagic::Mk3, issues) && issues.IsEmpty());
		HS_CHECK(HsSaveTmd(mk3, path.c_str(), Option(HS_TMD_COMPRESS_BLOSC2)) == EHsSaveResult::Ok);
		CHsDataMF	full;
		HS_CHECK(Load(full, target) && SameText(mk3, full));
		const std::string	first	= ReadAll(target);
		HS_CHECK(HsSaveTmd(full, path.c_str(), Option(HS_TMD_COMPRESS_BLOSC2)) == EHsSaveResult::Ok && ReadAll(target) == first);

		// 無圧縮と NIFSQ8 に入らない文字は知らせる-------------------------------------------------
		for (const EHsTmdMagic eMagic : { EHsTmdMagic::Mk1, EHsTmdMagic::Mk2 })
		{
			// 日時、装置名、コメント4行、チャンネル 1 の4項目、チャンネル 0 の欄を超えるもの
			HS_CHECK(HsCheckTmdText(full, eMagic, issues) && issues.GetSize() >= 10);
			bool	bTooLong	= true;
			int		nSecond		= 0;
			for (int64_t i = 0; i < issues.GetSize(); ++i)
			{
				bTooLong = bTooLong && issues[i].nFlags == HS_FIELD_TOO_LONG;
				nSecond += issues[i].eItem >= EHsTmdTextItem::DeviceName && issues[i].nIndex == 1;
			}
			HS_CHECK(bTooLong && nSecond == 4);
		}
		// MK3 は BLOSC2 だけ
		HsTmdSaveOption	wrong;
		wrong.eMagic = EHsTmdMagic::Mk3;
		for (const int nCompress : { HS_TMD_COMPRESS_NONE, HS_TMD_COMPRESS_NIFSQ8 })
		{
			wrong.nCompress = nCompress;
			HS_CHECK(HsSaveTmd(full, path.c_str(), wrong) == EHsSaveResult::BadArgument && ReadAll(target) == first);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SetCrc3
	// [機能]	ファイルの内容の、MK3 のヘッダーの CRC を計算し直す
	// [引数]	image	: ファイルの内容
	// [戻値]	なし
	// [備考]	大きさは、ヘッダーの値から求める。ファイルに収まらなければ何もしない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void SetCrc3(std::string& image)
	{
		HSS_TMD3_HEADER	header;
		std::memcpy(&header, image.data(), sizeof(header));
		const uint64_t	nLead	= header.wHeaderSize + uint64_t(header.dwChNum) * header.wChannelSize;
		if (nLead > image.size() || nLead < sizeof(header))
		{
			return;
		}
		std::memset(image.data() + offsetof(HSS_TMD3_HEADER, dwCrc32), 0, 4);
		const uint32_t	dwCrc	= HsCrc32(image.data(), static_cast<int64_t>(nLead));
		std::memcpy(image.data() + offsetof(HSS_TMD3_HEADER, dwCrc32), &dwCrc, 4);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestMk3Damage
	// [機能]	MK3 のヘッダーとチャンネルの欄の壊れ方を確かめる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestMk3Damage(const fs::path& dir)
	{
		const fs::path	target	= dir / "mk3bad.tmd";
		CHsDataMF		data;
		HS_CHECK(MakeSmall(data, dir));
		data.SetComment(0, "comment");
		HS_CHECK(HsSaveTmd(data, U8(target).c_str(), Option(HS_TMD_COMPRESS_BLOSC2)) == EHsSaveResult::Ok);
		const std::string	good	= ReadAll(target);
		const size_t		nLead	= DataTop(data);
		const auto	LoadImage	= [&](const std::string& image, CHsDataMF& out)
		{
			WriteAll(dir / "bad.tmd", image);
			return out.Load(U8(dir / "bad.tmd").c_str());
		};
		// 欄を書き換えて CRC を合わせる
		const auto	Result	= [&](size_t nPos, uint64_t qwValue, size_t nSize)
		{
			std::string	image	= good;
			std::memcpy(image.data() + nPos, &qwValue, nSize);
			SetCrc3(image);
			CHsDataMF	out;
			return LoadImage(image, out);
		};
		const auto	Broken	= [&](size_t nPos, uint64_t qwValue, size_t nSize)
		{
			const bool	bOk	= Result(nPos, qwValue, nSize) == EHsLoadResult::Corrupt;
			if (!bOk)
			{
				std::printf("  mk3 not corrupt: pos %zu value %llu\n", nPos, static_cast<unsigned long long>(qwValue));
			}
			return bOk;
		};
		// マジックと版
		HS_CHECK(Result(6, '9', 1) == EHsLoadResult::NotTmd);
		HS_CHECK(Broken(offsetof(HSS_TMD3_HEADER, wVersion), 0, 2));
		for (const uint64_t n : { 2u, 0xFFFFu })
		{
			HS_CHECK(Result(offsetof(HSS_TMD3_HEADER, wVersion), n, 2) == EHsLoadResult::Unsupported);
		}
		// 構造体の大きさ
		for (const uint64_t n : { 0u, 2559u, 0xFFFFu })
		{
			HS_CHECK(Broken(offsetof(HSS_TMD3_HEADER, wHeaderSize), n, 2));
		}
		for (const uint64_t n : { 0u, 767u, 769u, 0xFFFFu })
		{
			HS_CHECK(Broken(offsetof(HSS_TMD3_HEADER, wChannelSize), n, 2));
		}
		// 圧縮の方式、チャンネル数、ステップ数、周波数、単位、ステップの大きさ
		for (const uint64_t n : { 0u, 1u, 3u, 0xFFFFFFFFu })
		{
			HS_CHECK(Broken(offsetof(HSS_TMD3_HEADER, nCompress), n, 4));
		}
		for (const uint64_t n : { 0u, 1u, 3u, 1000u, 0x7FFFFFFFu, 0xFFFFFFFFu })
		{
			HS_CHECK(Broken(offsetof(HSS_TMD3_HEADER, dwChNum), n, 4));
		}
		for (const uint64_t n : { uint64_t(0), uint64_t(99), uint64_t(101), uint64_t(1) << 32, uint64_t(INT64_MAX), UINT64_MAX })
		{
			HS_CHECK(Broken(offsetof(HSS_TMD3_HEADER, qwSteps), n, 8));
		}
		HS_CHECK(Broken(offsetof(HSS_TMD3_HEADER, dSmpRate), 0, 8) && Broken(offsetof(HSS_TMD3_HEADER, dSmpRate), UINT64_MAX, 8));
		HS_CHECK(Broken(offsetof(HSS_TMD3_HEADER, cSmpRateType), 2, 1));
		for (const uint64_t n : { uint64_t(0), uint64_t(3), uint64_t(5), (uint64_t(1) << 32) + 4, UINT64_MAX })
		{
			HS_CHECK(Broken(offsetof(HSS_TMD3_HEADER, qwStepSize), n, 8));
		}
		// チャンネルの型
		HS_CHECK(Broken(sizeof(HSS_TMD3_HEADER) + offsetof(HSS_TMD3_CHANNEL, cDataType), 99, 1));
		// 終端のない欄は、欄の全部を文字列にする
		{
			std::string	image	= good;
			std::memset(image.data() + offsetof(HSS_TMD3_HEADER, szDeviceName), 'x', 256);
			std::memset(image.data() + sizeof(HSS_TMD3_HEADER) + offsetof(HSS_TMD3_CHANNEL, szTagName), 'y', 128);
			SetCrc3(image);
			CHsDataMF	out;
			HS_CHECK(LoadImage(image, out) == EHsLoadResult::Ok && out.GetDeviceName().GetLength() == 256
				&& out.GetChannel(0).GetTagName().GetLength() == 128);
		}
		// CRC。ヘッダーとチャンネルのどの byte を変えても開かない-----------------------------------
		int	nOpened	= 0;
		for (size_t i = 0; i < nLead; i += 7)
		{
			std::string	image	= good;
			image[i] = static_cast<char>(image[i] ^ 0x41);
			CHsDataMF	out;
			nOpened += LoadImage(image, out) == EHsLoadResult::Ok;
		}
		HS_CHECK(nOpened == 0);
		// 途中で切れたファイル---------------------------------------------------------------------
		for (size_t n = 0; n <= nLead; n += n + 40 < nLead ? 37 : 1)
		{
			CHsDataMF	out;
			const EHsLoadResult	eResult	= LoadImage(good.substr(0, n), out);
			HS_CHECK(eResult == (n < HS_TMD_MAGIC_LEN ? EHsLoadResult::NotTmd : EHsLoadResult::Corrupt));
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestMk3Skip
	// [機能]	知っているより大きい構造体は、余りを読み飛ばすことを確かめる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	ヘッダー、チャンネル、データ部の版2の構造体に、0 でない byte を足したファイルを作る
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestMk3Skip(const fs::path& dir)
	{
		const fs::path	target	= dir / "mk3skip.tmd";
		CHsDataMF		data;
		HS_CHECK(MakeTyped(data, dir, ALL_TYPES, 70000));
		data.SetComment(2, "skip");
		HS_CHECK(HsSaveTmd(data, U8(target).c_str(), Option(HS_TMD_COMPRESS_BLOSC2)) == EHsSaveResult::Ok);
		const std::string	good	= ReadAll(target);
		CHsDataMF			org;
		HS_CHECK(Load(org, target));
		const size_t	nTop		= DataTop(data);
		const size_t	nColumns	= ALL_TYPES.size();
		const size_t	nEntries	= nColumns * 2;

		for (const int nAdd : { 1, 16, 1000 })
		{
			// 1つの構造体を足しながら写す
			std::string	image;
			size_t		nPos	= 0;
			const auto	Copy	= [&](size_t nSize)
			{
				image.append(good, nPos, nSize);
				image.append(static_cast<size_t>(nAdd), '\x5A');
				nPos += nSize;
			};
			Copy(sizeof(HSS_TMD3_HEADER));
			for (int i = 0; i < data.GetChannels(); ++i)
			{
				Copy(sizeof(HSS_TMD3_CHANNEL));
			}
			const size_t	nNewTop	= image.size();
			Copy(sizeof(HSS_TMD_BLOCK_HEADER));
			Copy(sizeof(HSS_TMD_BLOCK_GROUP));
			for (size_t i = 0; i < nColumns; ++i)
			{
				Copy(sizeof(HSS_TMD_BLOCK_COLUMN));
			}
			const size_t	nIndexTop	= image.size();
			for (size_t i = 0; i < nEntries; ++i)
			{
				Copy(sizeof(HSS_TMD_BLOCK_INDEX));
			}
			const size_t	nLead	= image.size() - nNewTop;
			image.append(good, nPos, std::string::npos);
			// 大きさ、圧縮データの位置、CRC
			const auto	Put	= [&](size_t nAt, uint64_t qwValue, size_t nSize) { std::memcpy(image.data() + nAt, &qwValue, nSize); };
			Put(offsetof(HSS_TMD3_HEADER, wHeaderSize), sizeof(HSS_TMD3_HEADER) + nAdd, 2);
			Put(offsetof(HSS_TMD3_HEADER, wChannelSize), sizeof(HSS_TMD3_CHANNEL) + nAdd, 2);
			SetCrc3(image);
			Put(nNewTop + offsetof(HSS_TMD_BLOCK_HEADER, wHeaderSize), sizeof(HSS_TMD_BLOCK_HEADER) + nAdd, 2);
			Put(nNewTop + offsetof(HSS_TMD_BLOCK_HEADER, wGroupSize), sizeof(HSS_TMD_BLOCK_GROUP) + nAdd, 2);
			Put(nNewTop + offsetof(HSS_TMD_BLOCK_HEADER, wColumnSize), sizeof(HSS_TMD_BLOCK_COLUMN) + nAdd, 2);
			Put(nNewTop + offsetof(HSS_TMD_BLOCK_HEADER, wIndexSize), sizeof(HSS_TMD_BLOCK_INDEX) + nAdd, 2);
			const size_t	nGrow	= nLead - (nPos - nTop);
			for (size_t i = 0; i < nEntries; ++i)
			{
				const size_t	nAt	= nIndexTop + i * (sizeof(HSS_TMD_BLOCK_INDEX) + nAdd);
				uint64_t		qwOffset;
				std::memcpy(&qwOffset, image.data() + nAt, sizeof(qwOffset));
				Put(nAt, qwOffset + nGrow, 8);
			}
			Put(nNewTop + offsetof(HSS_TMD_BLOCK_HEADER, dwCrc32), 0, 4);
			Put(nNewTop + offsetof(HSS_TMD_BLOCK_HEADER, dwCrc32), HsCrc32(image.data() + nNewTop, static_cast<int64_t>(nLead)), 4);

			WriteAll(dir / "skip.tmd", image);
			CHsDataMF	out;
			HS_CHECK(Load(out, dir / "skip.tmd") && !out.IsTruncated() && SameText(org, out)
				&& out.GetRawSize() == org.GetRawSize()
				&& std::memcmp(out.GetRawData(), org.GetRawData(), static_cast<size_t>(org.GetRawSize())) == 0);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestOldBlosc2
	// [機能]	前の版の BLOSC2(MK1、MK2 とデータ部の版1)が読めることを確かめる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestOldBlosc2(const fs::path& dir)
	{
		const fs::path	target	= dir / "old.tmd";
		CHsDataMF		data;
		HS_CHECK(MakeTyped(data, dir, ALL_TYPES, 70000));
		data.SetComment(0, "\xE6\xB8\xA9");
		// 2つのグループ
		CHsScaleDataArray			aCh;
		CHsIntArray					anGroup;
		CHsArray<HsDataGroupInput>	aGroup;
		HS_CHECK(aGroup.SetSize(2));
		for (int g = 0; g < 2; ++g)
		{
			aCh.Add(CHsScaleData(HsTestInfo(g == 0 ? "F" : "S"), false));
			anGroup.Add(g);
			aGroup[g].dSmpRate	= g == 0 ? 10.0 : 5.0;
			aGroup[g].nRows		= g == 0 ? 100 : 50;
			HS_CHECK(aGroup[g].abData.SetSize(aGroup[g].nRows * 2));
			std::memset(aGroup[g].abData.GetData(), g + 1, static_cast<size_t>(aGroup[g].abData.GetSize()));
		}
		CHsDataMF	two;
		HS_CHECK(two.AssignGroups(data.GetFileHeader(), aCh, anGroup, aGroup, 100) == EHsLoadResult::Ok);

		for (const EHsTmdMagic eMagic : { EHsTmdMagic::Mk1, EHsTmdMagic::Mk2 })
		{
			for (CHsDataMF* pSrc : { &data, &two })
			{
				HsTmdSaveOption	option	= Option(HS_TMD_COMPRESS_BLOSC2);
				option.eMagic		= eMagic;
				option.bBlosc2V1	= true;
				HS_CHECK(HsSaveTmd(*pSrc, U8(target).c_str(), option) == EHsSaveResult::Ok);
				const std::string	image	= ReadAll(target);
				const size_t		nTop	= DataTop(*pSrc, true);
				uint16_t			wVersion	= 0;
				std::memcpy(&wVersion, image.data() + nTop + offsetof(HSS_TMD_BLOCK_HEADER, wVersion), 2);
				HS_CHECK(image.substr(0, HS_TMD_MAGIC_LEN) == (eMagic == EHsTmdMagic::Mk1 ? "TMD_MK1" : "TMD_MK2") && wVersion == 1);
				CHsDataMF	out;
				HS_CHECK(Load(out, target) && out.GetMagicType() == eMagic && out.GetComment(0) == pSrc->GetComment(0)
					&& out.GetGroupCount() == pSrc->GetGroupCount() && out.GetAbsSteps() == pSrc->GetAbsSteps());
				bool	bSame	= out.GetChannels() == pSrc->GetChannels();
				for (int c = 0; bSame && c < out.GetChannels(); ++c)
				{
					for (int64_t i = 0; i < out.GetAbsSteps(); ++i)
					{
						const double	a	= out.GetData(c, i, false);
						const double	b	= pSrc->GetData(c, i, false);
						bSame = bSame && std::memcmp(&a, &b, sizeof(a)) == 0;
					}
				}
				HS_CHECK(bSame);
			}
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestFailures
	// [機能]	保存が失敗や中止のときに元のファイルが残ることと、エラーの種類を確かめる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestFailures(const fs::path& dir)
	{
		// 読取り専用にするには、書込みの権限を全部外す
		// 残すファイルを用意する-------------------------------------------------------------------
		constexpr fs::perms	WRITE_PERMS	= fs::perms::owner_write | fs::perms::group_write | fs::perms::others_write;
		const fs::path	work	= dir / "fail";
		fs::create_directories(work);
		CHsDataMF	data;
		HS_CHECK(MakeSmall(data, dir));
		const fs::path		target	= work / "keep.tmd";
		const std::string	path	= U8(target);
		const std::string	keep	= "original";
		WriteAll(target, keep);
		const auto	Unchanged	= [&] { return ReadAll(target) == keep && CountFiles(work) == 1;	};

		// 開けない、置き換えられない、中止---------------------------------------------------------
		for (int nCompress = 0; nCompress < 2; ++nCompress)
		{
			const HsTmdSaveOption	option	= Option(nCompress);
			HS_CHECK(HsSaveTmd(data, U8(work / "none" / "a.tmd").c_str(), option) == EHsSaveResult::OpenError);
#ifdef _WIN32
			// Linux では、ほかのプログラムが読んでいるファイルも置き換えられる
			{
				std::ifstream	busy(target, std::ios::binary);		// 削除の共有を許さずに開く
				HS_CHECK(HsSaveTmd(data, path.c_str(), option) == EHsSaveResult::ReplaceError);
			}
#endif
			HS_CHECK(Unchanged());
			fs::permissions(target, WRITE_PERMS, fs::perm_options::remove);
			HS_CHECK(HsSaveTmd(data, path.c_str(), option) == EHsSaveResult::ReplaceError);
			fs::permissions(target, WRITE_PERMS, fs::perm_options::add);
			HS_CHECK(Unchanged());
			for (int nAfter : { 0, 50 })
			{
				Cancel	cancel(nAfter);
				HS_CHECK(HsSaveTmd(data, path.c_str(), option, &cancel) == EHsSaveResult::Canceled);
				HS_CHECK(Unchanged());
			}
		}
		// 範囲と引数の誤り-------------------------------------------------------------------------
		HS_CHECK(HsSaveTmd(data, path.c_str(), Option(0, 5, 5)) == EHsSaveResult::BadRange);
		HS_CHECK(HsSaveTmd(data, path.c_str(), Option(0, 200)) == EHsSaveResult::BadRange);
		HS_CHECK(HsSaveTmd(data, path.c_str(), Option(3)) == EHsSaveResult::BadArgument);
		Cancel	cancel(0);
		HsTextSaveOption	text;
		HS_CHECK(HsSaveText(data, path.c_str(), text, &cancel) == EHsSaveResult::Canceled);
		HS_CHECK(HsSaveText(data, U8(work / "none" / "a.csv").c_str(), text) == EHsSaveResult::OpenError);
		HS_CHECK(Unchanged());

		// 保存するチャンネルの指定と、失われるデータの判定-----------------------------------------
		data.SetChannelSave(0, false);
		data.SetChannelSave(1, false);
		HS_CHECK(HsSaveTmd(data, path.c_str(), Option(1)) == EHsSaveResult::NoChannel);
		HS_CHECK(Unchanged());
		data.SetChannelSave(1, true);
		HS_CHECK(HsSaveLosesData(data, Option(0)));
		HS_CHECK(HsSaveTmd(data, path.c_str(), Option(0)) == EHsSaveResult::Ok && CountFiles(work) == 1);
		CHsDataMF	one;
		HS_CHECK(Load(one, target) && one.GetChannels() == 1 && one.GetChannel(0).GetTagName() == "T1");
		data.SetChannelSave(0, true);
		HS_CHECK(!HsSaveLosesData(data, Option(0)));
		HS_CHECK(HsSaveLosesData(data, Option(0, 1)) && HsSaveLosesData(data, Option(0, 0, 99)) && HsSaveLosesData(data, Option(0, 0, 0, 2)));
		// 間引きが範囲と同じでも、ステップ数は 1 以上
		HS_CHECK(HsSaveTmd(data, path.c_str(), Option(1, 0, 0, 1000)) == EHsSaveResult::Ok && Load(one, target) && one.GetAbsSteps() == 1);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestOddStep
	// [機能]	1ステップが奇数 byte のデータは圧縮できないことを確かめる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestOddStep(const fs::path& dir)
	{
		CHsDataMF						data;
		const std::vector<HSS_TMD_DATAINFO>	info	= { HsTestInfo("W") };
		HS_CHECK(HsTestLoadU16(data, dir, info, std::vector<uint16_t>(10, 5)));
		HSS_TMD_DATAINFO	byte	= HsTestInfo("C");
		byte.cDataType = HS_TMD_TYPE_U8;
		CHsScaleDataArray	add;
		add.Add(CHsScaleData(byte, false));
		CHsDataMF	odd;
		HS_CHECK(odd.AssignAppended(data, add) == EHsLoadResult::Ok);
		const std::string	path	= U8(dir / "odd.tmd");
		HS_CHECK(HsSaveTmd(odd, path.c_str(), Option(1)) == EHsSaveResult::OddStepCompress && !fs::exists(dir / "odd.tmd"));
		HS_CHECK(HsSaveTmd(odd, path.c_str(), Option(0)) == EHsSaveResult::Ok);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestText
	// [機能]	文字の欄の長さの上限、文字コードの変換、切り詰めを確かめる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestText(const fs::path& dir)
	{
		const fs::path		target	= dir / "text.tmd";
		const std::string	path	= U8(target);
		CHsDataMF			data;
		HS_CHECK(MakeSmall(data, dir));
		const char*	KANJI	= "\xE6\xB8\xA9";		// 温
		const char*	EMOJI	= "\xF0\x9F\x98\x80";	// Shift_JIS にない文字
		std::string	kanji40;
		for (int i = 0; i < 70; ++i)
		{
			kanji40 += KANJI;
		}
		// 上限: TAG と装置名 31、名称 63、単位 15 byte
		// チャンネルの文字の欄の長さの上限---------------------------------------------------------
		HS_CHECK(data.SetChannelText(0, EHsChannelText::TagName, std::string(31, 'a').c_str()));
		HS_CHECK(!data.SetChannelText(0, EHsChannelText::TagName, std::string(32, 'a').c_str()));
		HS_CHECK(data.SetChannelText(0, EHsChannelText::DataName, std::string(63, 'a').c_str()));
		HS_CHECK(!data.SetChannelText(0, EHsChannelText::DataName, std::string(64, 'a').c_str()));
		HS_CHECK(data.SetChannelText(0, EHsChannelText::Unit, std::string(15, 'a').c_str()));
		HS_CHECK(!data.SetChannelText(0, EHsChannelText::Unit, std::string(16, 'a').c_str()));
		// コメント、日時、装置名-------------------------------------------------------------------
		data.SetComment(0, kanji40.c_str());		// Shift_JIS 140 byte → 128 byte
		HS_CHECK(data.GetComment(0).GetLength() == 64 * 3);
		data.SetComment(1, (std::string("a") + kanji40).c_str());
		HS_CHECK(data.GetComment(1).GetLength() == 1 + 63 * 3);
		data.SetStartTimeText("2000/01/02-03:04:05 extra");
		HS_CHECK(data.GetStartTimeText() == "2000/01/02-03:04:05");
		data.SetMeasDeviceName((std::string("dev") + EMOJI).c_str());
		data.SetChannelText(1, EHsChannelText::DataName, (std::string(KANJI) + EMOJI).c_str());

		// 保存で失われる文字の検査-----------------------------------------------------------------
		CHsArray<HsTmdTextIssue>	issues;
		HS_CHECK(HsCheckTmdText(data, EHsTmdMagic::Mk1, issues) && issues.GetSize() == 2);
		HS_CHECK(issues.GetSize() == 2 && issues[0].eItem == EHsTmdTextItem::MeasDeviceName && issues[0].nFlags == HS_FIELD_UNREPRESENTABLE);
		HS_CHECK(issues.GetSize() == 2 && issues[1].eItem == EHsTmdTextItem::DataName && issues[1].nIndex == 1);
		// UTF-8 ではコメントが欄に入らなくなる
		HS_CHECK(HsCheckTmdText(data, EHsTmdMagic::Mk2, issues) && issues.GetSize() == 2
			&& issues[0].nFlags == HS_FIELD_TOO_LONG && issues[1].nFlags == HS_FIELD_TOO_LONG);
		data.SetComment(0, KANJI);
		data.SetComment(1, "");
		HS_CHECK(HsCheckTmdText(data, EHsTmdMagic::Mk2, issues) && issues.IsEmpty());

		// UTF-8 と Shift_JIS の保存と読み直し------------------------------------------------------
		HsTmdSaveOption	option;
		option.eMagic = EHsTmdMagic::Mk2;
		HS_CHECK(HsSaveTmd(data, path.c_str(), option) == EHsSaveResult::Ok);
		CHsDataMF	utf;
		HS_CHECK(Load(utf, target) && utf.GetMagicType() == EHsTmdMagic::Mk2 && Diff(data, utf).empty());
		// UTF-8 のファイルの往復は byte 単位で同じ
		const std::string	first	= ReadAll(target);
		HS_CHECK(HsSaveTmd(utf, path.c_str(), option) == EHsSaveResult::Ok && ReadAll(target) == first);
		// Shift_JIS に戻すと、表せる文字は残る
		option.eMagic = EHsTmdMagic::Mk1;
		HS_CHECK(HsSaveTmd(utf, path.c_str(), option) == EHsSaveResult::Ok);
		CHsDataMF	sjis;
		HS_CHECK(Load(sjis, target) && sjis.GetComment(0) == KANJI && sjis.GetDeviceName() == "dev??");

		// 欄への書き込み---------------------------------------------------------------------------
		char	field[6]	= {};
		HS_CHECK(HsSetTmdField(field, sizeof(field), CHsString((std::string(KANJI) + KANJI + KANJI).c_str()), false, false) == HS_FIELD_TOO_LONG);
		HS_CHECK(std::strlen(field) == 4);
		HS_CHECK(HsSetTmdField(field, sizeof(field), CHsString((std::string(KANJI) + KANJI).c_str()), true, false) == HS_FIELD_TOO_LONG);
		HS_CHECK(std::strlen(field) == 3);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestTextMissing
	// [機能]	欠測の空欄、有効な点だけの平均、全部が欠測の区間を確かめる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	A は記録値 0 と 60000 が欠測の整数。B は非数を含む実数。記録は 10Hz
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestTextMissing(const fs::path& dir)
	{
		HSS_TMD_DATAINFO	a	= HsTestInfo("A");
		a.fMinLimit	= 0.0f;
		a.fMaxLimit	= 60000.0f;
		a.cDigit	= 1;
		CHsDataMF	data;
		HS_CHECK(HsTestLoadU16(data, dir, { a }, { 1, 0, 3, 60000, 0, 0, 7, 8 }));
		// 非数のチャンネルを加える-----------------------------------------------------------------
		HSS_TMD_DATAINFO	b	= HsTestInfo("B");
		b.cDataType	= HS_TMD_TYPE_R32;
		b.cDigit	= 0;
		CHsScaleDataArray	aAdd;
		aAdd.Add(CHsScaleData(b, false));
		CHsDataMF	work;
		HS_CHECK(work.AssignAppended(data, aAdd) == EHsLoadResult::Ok);
		const double	N			= std::numeric_limits<double>::quiet_NaN();
		const double	aValue[8]	= { 2, 4, N, N, N, N, 6, N };
		for (int i = 0; i < 8; ++i)
		{
			work.SetData(1, i, aValue[i]);
		}
		HS_CHECK(work.SetChannelAffix(0, "<", ">"));

		const fs::path		out	= dir / "missing.csv";
		const auto			Save	= [&](int64_t nStep)
		{
			HsTextSaveOption	option;
			option.nStep = nStep;
			HS_CHECK(HsSaveText(work, U8(out).c_str(), option) == EHsSaveResult::Ok);
			// 見出し3行を除く
			std::string	str	= ReadAll(out);
			size_t		nTop	= 0;
			for (int i = 0; i < 3; ++i)
			{
				nTop = str.find('\n', nTop) + 1;
			}
			return str.substr(nTop);
		};
		HS_CHECK(Save(1) == "0,<1.0>,2\r\n0.1,,4\r\n0.2,<3.0>,\r\n0.3,,\r\n0.4,,\r\n0.5,,\r\n0.6,<7.0>,6\r\n0.7,<8.0>,\r\n");
		// 2行の平均。時刻は区間の中央
		HS_CHECK(Save(2) == "0.1,<1.0>,3\r\n0.3,<3.0>,\r\n0.5,,\r\n0.7,<7.5>,6\r\n");
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestEdit
	// [機能]	保存の指定、前後の文字、換算の値、遅れ、サンプリング周波数の変更を確かめる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestEdit(const fs::path& dir)
	{
		CHsDataMF	data;
		HS_CHECK(MakeSmall(data, dir));
		HS_CHECK(data.GetChannel(0).IsSave() && data.GetChannel(0).GetPreString().IsEmpty());
		// 保存の指定と前後の文字の引き継ぎ---------------------------------------------------------
		data.SetChannelSave(0, false);
		data.SetChannelAffix(0, "<", ">");
		CHsDataMF	copy;
		HS_CHECK(copy.AssignAppended(data, CHsScaleDataArray()) == EHsLoadResult::Ok);
		HS_CHECK(!copy.GetChannel(0).IsSave() && copy.GetChannel(0).GetPreString() == "<" && copy.GetChannel(0).GetPostString() == ">");
		CHsScaleDataArray	add;
		add.Add(data.GetChannel(0));
		HS_CHECK(copy.AssignAppended(data, add) == EHsLoadResult::Ok);
		HS_CHECK(!copy.GetChannel(2).IsSave() && copy.GetChannel(2).GetPostString() == ">");

		// 換算の値と遅れの変更---------------------------------------------------------------------
		const double	dBefore	= data.GetData(1, 3);
		HS_CHECK(data.SetChannelValue(1, EHsChannelValue::Full, 2.0));
		HS_CHECK(data.GetData(1, 3) == dBefore * 2);
		HS_CHECK(data.SetChannelDelay(1, 0.5) && data.GetDelaySteps(1) == 5 && data.GetSteps() == 95);
		HS_CHECK(data.ChangeSamplingRate(HS_TMD_TIME_SEC, 20.0f) && data.GetDelaySteps(1) == 10);
		HS_CHECK(!data.ChangeSamplingRate(7, 20.0f) && !data.ChangeSamplingRate(HS_TMD_TIME_SEC, 0.0f));
		HS_CHECK(!data.SetChannelDigit(2, 1) && data.SetChannelDigit(1, 3) && data.GetChannel(1).GetDigit() == 3);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestRangeAndBatch
	// [機能]	保存範囲の指定、出力ファイル名、範囲の抽出、チャンネルの抽出、dpc の読み書きを確かめる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestRangeAndBatch(const fs::path& dir)
	{
		CHsDataMF	data;
		HS_CHECK(MakeSmall(data, dir));		// 100点、10Hz
		// 範囲の指定方法ごとの位置-----------------------------------------------------------------
		CHsSaveRange	range;
		range.Reset(data);
		int64_t	nStart, nEnd;
		range.GetPositions(data, nStart, nEnd);
		HS_CHECK(nStart == 0 && nEnd == 100 && range.GetStep() == 1 && range.GetStepText(EHsStepMode::Time) == "0.1");
		range.SetRangeMode(data, EHsRangeMode::Percent);
		range.SetFrom(data, "50");
		// 旧版は往復で一致しない
		HS_CHECK(range.GetFromText(data, EHsRangeUnit::Percent) == "50.5051");
		HS_CHECK(range.GetFromText(data, EHsRangeUnit::DataNum) == "50");
		range.SetRangeMode(data, EHsRangeMode::Time);
		range.SetTo(data, "8");
		range.GetPositions(data, nStart, nEnd);
		HS_CHECK(nStart == 50 && nEnd == 80);
		range.SetRangeMode(data, EHsRangeMode::DataNum);
		range.SetTo(data, "10");		// 開始より前は開始に揃う
		range.GetPositions(data, nStart, nEnd);
		HS_CHECK(nStart == 50 && nEnd == 50);
		range.SetDataRange(data, 10, 20);
		range.GetPositions(data, nStart, nEnd);
		HS_CHECK(nStart == 10 && nEnd == 20);
		// 間隔の指定-------------------------------------------------------------------------------
		range.SetStepMode(EHsStepMode::Time);
		range.SetStepText(data, "0.55");
		HS_CHECK(range.GetStep() == 5);
		range.SetRangeMode(data, EHsRangeMode::All);
		range.GetPositions(data, nStart, nEnd);
		HS_CHECK(nStart == 0 && nEnd == 100);

		// 画面の範囲を覚えると、テキスト保存の位置だけがその範囲(右端を含む)になる-----------------
		const auto	Check	= [&](bool bCorrect, int64_t nFrom, int64_t nTo)
		{
			range.GetPositions(data, nStart, nEnd, bCorrect);
			HS_CHECK(nStart == nFrom && nEnd == nTo);
		};
		const auto	SetView	= [&]
		{
			range.SetDataRange(data, 7, 26);
			range.SetViewRange(10, 20);
		};
		// 指定を変えたときに、画面の範囲を忘れるか-------------------------------------------------
		SetView();
		Check(true, 10, 21);
		Check(false, 7, 26);
		HS_CHECK(range.GetFromText(data, EHsRangeUnit::DataNum) == "7" && range.GetToText(data, EHsRangeUnit::DataNum) == "26");
		range.Refresh(data);
		range.SetRangeMode(data, EHsRangeMode::DataNum);		// 同じ指定方法と、間隔の変更では忘れない
		range.SetStepText(data, "2");
		Check(true, 10, 21);
		range.SetFrom(data, "8");
		Check(true, 8, 26);
		SetView();
		range.SetTo(data, "25");
		Check(true, 7, 25);
		SetView();
		range.SetRangeMode(data, EHsRangeMode::Time);
		Check(true, 7, 26);
		SetView();
		range.SetDataRange(data, 30, 40);
		Check(true, 30, 40);
		SetView();
		range.Reset(data);
		Check(true, 0, 100);
		range.SetDataRange(data, 0, 1);
		range.SetViewRange(0, 0);
		Check(true, 0, 1);

		// 出力ファイル名と抽出の範囲---------------------------------------------------------------
		HS_CHECK(HsConvertOutputName("C:\\a\\b.csv") == "C:\\a\\b.csv.tmd");
		HS_CHECK(HsPickupOutputName("D:\\out", "C:\\a.b\\c.d.tmd") == CHsString("D:\\out") + HsPlatformPathSeparator() + "c.d.pu.tmd");
		HS_CHECK(HsCutOutputName("D:\\out\\", "C:\\a.b\\c") == "D:\\out\\c.cut.tmd");
		HS_CHECK(HsCutRange(data, 10, 3600, nStart, nEnd) && nStart == 10 && nEnd == 100);
		HS_CHECK(HsCutRange(data, 0, 0, nStart, nEnd) && nStart == 0 && nEnd == 100);
		HS_CHECK(!HsCutRange(data, 20, 10, nStart, nEnd) && !HsCutRange(data, 100, 0, nStart, nEnd));

		// チャンネルの抽出-------------------------------------------------------------------------
		CHsScaleDataArray	config;
		config.Add(data.GetChannel(1));
		CHsScaleData	none	= data.GetChannel(0);
		none.SetTagName("NONE");
		config.Add(none);
		CHsDataMF		out;
		CHsStringArray	missing;
		HS_CHECK(HsPickupData(data, config, out, missing) == EHsPickupResult::Ok);
		HS_CHECK(missing.GetSize() == 1 && missing[0] == "NONE" && out.GetData(0, 7) == data.GetData(1, 7) && out.GetData(1, 7) == 0.0);
		HS_CHECK(HsPickupData(data, CHsScaleDataArray(), out, missing) == EHsPickupResult::BadConfig && out.GetChannels() == 2);
		Cancel	cancel(1);
		HS_CHECK(HsPickupData(data, config, out, missing, &cancel) == EHsPickupResult::Canceled);

		// dpc の遅れ時間は実数で往復する。長い文字列は欄の大きさで切る-----------------------------
		CHsScaleData	delayed	= data.GetChannel(0);
		delayed.SetDelay(-0.25f);
		CHsScaleDataArray	dpc, read;
		dpc.Add(delayed);
		const std::string	path	= U8(dir / "a.dpc");
		HS_CHECK(HsSaveDpc(path.c_str(), dpc) && HsLoadDpc(path.c_str(), read) && read.GetSize() == 1 && read[0].GetDelay() == -0.25f);
		WriteAll(dir / "a.dpc", "[Config]\r\nType=Pickup Data Config\r\n[Data]\r\nname\t" + std::string(100, 'T')
			+ "\tu\t0\t0\t1\t0\t1\t1\t0\t-1\t0\r\nx\ty\tz\t99\t0\t1\t0\t1\t1\t0\t-1\t0\r\n");
		HS_CHECK(HsLoadDpc(path.c_str(), read) && read.GetSize() == 1 && read[0].GetTagName().GetLength() == 32);
		WriteAll(dir / "a.dpc", "[Config]\r\nType=Other\r\n");
		HS_CHECK(!HsLoadDpc(path.c_str(), read) && read.GetSize() == 1);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestStepNum
	// [機能]	間引いて保存したステップ数が、書いた行数になることを確かめる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestStepNum(const fs::path& dir)
	{
		CHsDataMF	data;
		HS_CHECK(MakeSmall(data, dir));		// 100点
		const fs::path	out	= dir / "step.tmd";
		// 間隔と、保存される行数の組---------------------------------------------------------------
		const std::pair<int64_t, int64_t>	CASES[]	=
		{
			{ 1, 100 }, { 2, 50 }, { 3, 34 }, { 7, 15 }, { 99, 2 }, { 100, 1 }, { 1000, 1 },
		};
		for (int nCompress = 0; nCompress < 2; ++nCompress)
		{
			for (const auto& [nStep, nRows] : CASES)
			{
				HS_CHECK(HsSaveTmd(data, U8(out).c_str(), Option(nCompress, 0, 0, nStep)) == EHsSaveResult::Ok);
				CHsDataMF	saved;
				HS_CHECK(Load(saved, out) && saved.GetFileHeader().dwStepNum == static_cast<uint32_t>(nRows)
					&& saved.GetAbsSteps() == nRows && !saved.IsTruncated());
				HS_CHECK(saved.GetRate() == data.GetRate() / static_cast<float>(std::min<int64_t>(nStep, 100)));
				for (int64_t i = 0; i < std::min(saved.GetAbsSteps(), nRows); ++i)
				{
					HS_CHECK(saved.GetData(1, i) == data.GetData(1, i * std::min<int64_t>(nStep, 100)));
				}
			}
			// 範囲の指定と端数---------------------------------------------------------------------
			HS_CHECK(HsSaveTmd(data, U8(out).c_str(), Option(nCompress, 10, 21, 5)) == EHsSaveResult::Ok);
			CHsDataMF	saved;
			HS_CHECK(Load(saved, out) && saved.GetAbsSteps() == 3 && saved.GetData(0, 2) == data.GetData(0, 20));
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestDisplayRange
	// [機能]	表示範囲の保存が、右端の点と、遅れのあるチャンネルが使う行を含むことを確かめる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestDisplayRange(const fs::path& dir)
	{
		CHsDataMF	data;
		HS_CHECK(MakeSmall(data, dir));
		const auto	Check	= [&](int64_t nFirst, int64_t nLast, int64_t nFrom, int64_t nTo)
		{
			int64_t	nStart, nEnd;
			HsDisplaySaveRange(data, nFirst, nLast, nStart, nEnd);
			HS_CHECK(nStart == nFrom && nEnd == nTo);
		};
		// 遅れなし---------------------------------------------------------------------------------
		Check(0, 99, 0, 100);
		Check(10, 20, 10, 21);
		Check(99, 99, 99, 100);
		Check(0, 0, 0, 1);
		Check(50, 200, 50, 100);

		// 遅れ +0.5秒(5点)と -0.3秒(3点)-----------------------------------------------------------
		HS_CHECK(data.SetChannelDelay(1, 0.5));
		const fs::path	out	= dir / "range.tmd";
		int64_t			nStart, nEnd;
		HsDisplaySaveRange(data, 10, 20, nStart, nEnd);
		HS_CHECK(nStart == 10 && nEnd == 26);
		HS_CHECK(HsSaveTmd(data, U8(out).c_str(), Option(0, nStart, nEnd)) == EHsSaveResult::Ok);
		CHsDataMF	saved;
		// 右端(10番)の点と、遅れたチャンネルがそこで使う行(5行後)がある。
		HS_CHECK(Load(saved, out) && saved.GetSteps() == 11 && saved.GetAbsSteps() == 16
			&& saved.GetData(0, 10) == data.GetData(0, 20) && saved.GetData(1, 10) == data.GetData(1, 20));
		for (int64_t p = 0; p < saved.GetSteps(); ++p)
		{
			HS_CHECK(saved.GetData(0, p) == data.GetData(0, 10 + p) && saved.GetData(1, p) == data.GetData(1, 10 + p));
		}
		Check(0, data.GetSteps() - 1, 0, 100);
		HS_CHECK(data.SetChannelDelay(0, -0.3));
		Check(10, 20, 7, 29);
		Check(0, data.GetSteps() - 1, 0, 100);
		Check(0, 99, 0, 100);
		Check(0, 0, 0, 9);

		// 全体を表示していれば全点を保存し、失われるものはない-------------------------------------
		HsDisplaySaveRange(data, 0, data.GetSteps() - 1, nStart, nEnd);
		HS_CHECK(!HsSaveLosesData(data, Option(0, nStart, nEnd)));

		// 負の遅れのチャンネルも右端まで見える。開始は負の遅れの分だけ前で、開始日時はその行のもの
		data.SetStartTimeText("2026/01/02-03:04:05");
		HsDisplaySaveRange(data, 43, 60, nStart, nEnd);
		HS_CHECK(nStart == 40 && nEnd == 69);
		HS_CHECK(HsSaveTmd(data, U8(out).c_str(), Option(0, nStart, nEnd)) == EHsSaveResult::Ok);
		HS_CHECK(Load(saved, out) && saved.GetAbsSteps() == 29 && saved.GetSteps() == 21);
		HS_CHECK(saved.GetData(0, 60 - 40) == data.GetData(0, 60));
		HS_CHECK(saved.GetData(1, 60 - 40 + 5, false) == data.GetData(1, 60, true));
		for (int ch = 0; ch < 2; ++ch)
		{
			// 読む行が 0 以上の点は、右端まで同じ
			for (int64_t p = std::max<int64_t>(0, -saved.GetDelaySteps(ch)); p < saved.GetSteps(); ++p)
			{
				HS_CHECK(saved.GetData(ch, p) == data.GetData(ch, nStart + p));
			}
		}
		int64_t	nBefore = 0, nAfter = 0;
		HS_CHECK(data.GetStartTimeSec(nBefore) && saved.GetStartTimeSec(nAfter) && nAfter - nBefore == 4);		// 40行、10Hz
		for (int64_t i = 0; i < saved.GetAbsSteps(); ++i)
		{
			HS_CHECK(saved.GetData(0, i, false) == data.GetData(0, nStart + i, false)
				&& saved.GetData(1, i, false) == data.GetData(1, nStart + i, false));
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestTextDigit
	// [機能]	テキストの小数点の桁が、そのチャンネルのものになることを確かめる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestTextDigit(const fs::path& dir)
	{
		CHsDataMF	data;
		HS_CHECK(MakeSmall(data, dir, 4));		// 値は (行*4+列)*37
		for (int i = 0; i < 4; ++i)
		{
			HS_CHECK(data.SetChannelDigit(i, i));
		}
		data.SetChannelSave(0, false);
		data.SetChannelSave(2, false);
		const fs::path		out	= dir / "digit.txt";
		HsTextSaveOption	option;
		option.eDelimiter	= EHsDelimiter::Tab;
		option.nEnd			= 2;
		HS_CHECK(HsSaveText(data, U8(out).c_str(), option) == EHsSaveResult::Ok);
		std::vector<std::string>	lines	= Lines(out);
		HS_CHECK(lines.size() > 4 && lines[3] == "0\t37.0\t111.000" && lines[4] == "0.1\t185.0\t259.000");
		option.nStep = 2;
		HS_CHECK(HsSaveText(data, U8(out).c_str(), option) == EHsSaveResult::Ok);
		lines = Lines(out);
		HS_CHECK(lines.size() > 3 && lines[3] == "0.1\t111.0\t185.000");
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestPickupContacts
	// [機能]	抽出した接点が、同じTAGの接点の値になることを確かめる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestPickupContacts(const fs::path& dir)
	{
		CHsDataMF	base;
		HS_CHECK(MakeSmall(base, dir));
		// TAGの列と型から抽出の設定を作る補助------------------------------------------------------
		const auto	Contacts	= [](CHsScaleDataArray& aCh, int nType, const std::vector<std::string>& tags)
		{
			for (const std::string& tag : tags)
			{
				HSS_TMD_DATAINFO	info	= HsTestInfo(tag.c_str());
				info.cDataType	= static_cast<int8_t>(nType);
				aCh.Add(CHsScaleData(info, false));
			}
		};
		const auto	Tags	= [](int nFirst, int nCount, int nDir = 1)
		{
			std::vector<std::string>	tags;
			for (int i = 0; i < nCount; ++i)
			{
				tags.push_back("C" + std::to_string(nFirst + i * nDir));
			}
			return tags;
		};
		// 元は B16 の語が2つ(C0～C31)--------------------------------------------------------------
		CHsScaleDataArray	add;
		Contacts(add, HS_TMD_TYPE_B16, Tags(0, 32));
		CHsDataMF	src;
		HS_CHECK(src.AssignAppended(base, add) == EHsLoadResult::Ok && src.GetChannels() == 34);
		const auto	Bit	= [](int64_t n, int i) { return ((n * 7 + i * i * 3 + i / 3) % 5) < 2; };
		for (int64_t n = 0; n < src.GetAbsSteps(); ++n)
		{
			for (int i = 0; i < 32; ++i)
			{
				src.GetChannel(2 + i).SetBit(src.GetStepData(n), Bit(n, i));
			}
		}
		// 期待値は、工学値の読み出し(表示や保存と同じ)でも確かめる
		for (int i = 0; i < 32; ++i)
		{
			HS_CHECK(src.GetData(2 + i, 3, false) == (Bit(3, i) ? 1.0 : 0.0));
		}
		// 抽出の設定(順序、型の違い)---------------------------------------------------------------
		const std::vector<std::pair<int, std::vector<std::string>>>	CONFIGS	=
		{
			{ HS_TMD_TYPE_B16,	Tags(15, 16, -1) },		// 逆順
			{ HS_TMD_TYPE_B16,	Tags(16, 16) },			// 別の語
			{ HS_TMD_TYPE_B8,	Tags(31, 8, -1) },		// 型違い
			{ HS_TMD_TYPE_B32,	Tags(0, 32) },
			{ HS_TMD_TYPE_B32,	Tags(31, 32, -1) },
		};
		// 抽出して、TAGごとの値を照合--------------------------------------------------------------
		for (const auto& [nType, tags] : CONFIGS)
		{
			CHsScaleDataArray	config;
			std::vector<std::string>	use	= tags;
			use[1] = "NONE";		// 元にないTAGは 0
			Contacts(config, nType, use);
			CHsDataMF		dst;
			CHsStringArray	missing;
			HS_CHECK(HsPickupData(src, config, dst, missing) == EHsPickupResult::Ok && missing.GetSize() == 1);
			bool	bSame	= dst.GetChannels() == static_cast<int>(use.size());
			for (int i = 0; bSame && i < dst.GetChannels(); ++i)
			{
				const int	nTag	= use[static_cast<size_t>(i)] == "NONE" ? -1 : std::stoi(use[static_cast<size_t>(i)].substr(1));
				for (int64_t n = 0; n < dst.GetAbsSteps(); ++n)
				{
					bSame = bSame && dst.GetData(i, n, false) == (nTag >= 0 && Bit(n, nTag) ? 1.0 : 0.0);
				}
			}
			HS_CHECK(bSame);
		}
	}

	// 旧コードの出力との照合=======================================================================
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	旧版の出力(golden_save/)との照合の状態と、比較の処理
	//-----------------------------------------------------------------------------------------------------------------
	struct Golden
	{
		fs::path	root;	// 正解データのフォルダー
		fs::path	dir;	// 作業用のフォルダー
		// files.tsv の1行。bKept は正解のファイル自体があること
		struct FileInfo { std::string name, sha, infoSha; bool bKept; };
		std::vector<FileInfo>	files;
		int			nCompared	= 0;	// 比べた数
		int			nSkipped	= 0;	// 比べなかった数
		// 旧版の不具合を直したので、期待値を旧版の値から求め直した項目の数
		int			nStepNum	= 0;	// 間引きのステップ数
		int			nDispRange	= 0;	// 表示範囲の右端
		int			nDigit		= 0;	// テキストの小数点の桁
		int			nContact	= 0;	// 抽出の接点
		int			nMissing	= 0;	// テキストの欠測の欄

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	Golden::Find
		// [機能]	files.tsv の項目を名前で探す
		// [引数]	name	: files.tsv の path
		// [戻値]	項目、なければ nullptr
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		const FileInfo*	Find(const std::string& name) const
		{
			for (const FileInfo& info : files)
			{
				if (info.name == name)
				{
					return &info;
				}
			}
			return nullptr;
		}
		// 入力のファイルの場所。in/bundle/ で始まるものはサンプルのフォルダー
		fs::path Input(const std::string& name) const
		{
			const std::string	bundle	= "in/bundle/";
			return name.rfind(bundle, 0) == 0 ? P(HS_SAMPLE_DIR) / P(name.substr(bundle.size())) : root / P(name);
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	Golden::PatchU8
		// [機能]	U8、S8 から型を変えて換算した列を、旧版の出力の値に揃える
		// [引数]	name	: files.tsv の path
		//			actual	: 新版の出力(書き換える)
		//			src		: 抽出元のデータ
		//			dst		: 抽出したデータ
		// [戻値]	なし
		// [備考]	旧版は U8 を常に 0 として換算する(新版は直した)。非圧縮の出力だけを直す
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void PatchU8(const std::string& name, const fs::path& actual, const CHsDataMF& src, const CHsDataMF& dst) const
		{
			// 正解と同じ大きさの非圧縮の出力だけ---------------------------------------------------
			const FileInfo*	info	= Find(name);
			std::string		a		= ReadAll(actual);
			const std::string	e	= info && info->bKept ? ReadAll(root / P(name)) : std::string();
			if (a.size() != e.size() || a[8] != HS_TMD_COMPRESS_NONE)
			{
				return;
			}
			// 該当するチャンネルの値を写す---------------------------------------------------------
			const size_t	nTop	= sizeof(HSS_TMD_HEADER) + sizeof(HSS_TMD_DATAINFO) * dst.GetChannels();
			for (int i = 0; i < dst.GetChannels(); ++i)
			{
				const CHsScaleData&	scale	= dst.GetChannel(i);
				const int			nSrc	= src.Tag2Index(scale.GetTagName());
				const int			nType	= nSrc < 0 ? -1 : src.GetChannel(nSrc).GetDataType();
				if ((nType != HS_TMD_TYPE_U8 && nType != HS_TMD_TYPE_S8) || nType == scale.GetDataType())
				{
					continue;
				}
				for (size_t n = nTop + scale.GetOffsetInStep(); n < a.size(); n += dst.GetStepSize())
				{
					a.replace(n, scale.GetDataSize(), e, n, scale.GetDataSize());
				}
			}
			WriteAll(actual, a);
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	Golden::CompareText
		// [機能]	テキストの出力を、U8、S8 の列を除いて旧版と比べる
		// [引数]	strCase	: 試験の名前
		//			name	: files.tsv の path
		//			actual	: 新版の出力
		//			data	: 出力したデータ
		//			option	: テキストの保存の条件
		//			cDelim	: 区切り文字
		// [戻値]	なし
		// [備考]	旧版は S8 も符号なしにする。該当の列があって正解のファイルがないときは、比べない。
		//			欠測を含む欄は、旧版(値か 1.#QNAN を書く、平均に欠測も入れる)と違ってよい。
		//			間引かない欠測の欄は空欄であること。新しい値は CheckTextCells で確かめる
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void CompareText(const std::string& strCase, const std::string& name, const fs::path& actual,
			const CHsDataMF& data, const HsTextSaveOption& option, char cDelim)
		{
			// 除く列を求める-----------------------------------------------------------------------
			std::vector<size_t>	columns;
			std::vector<int>	channels;		// 時間の次の列からの、チャンネル番号
			size_t				nColumn	= 0;
			for (int i = 0; i < data.GetChannels(); ++i)
			{
				const CHsScaleData&	scale	= data.GetChannel(i);
				if (scale.IsSave())
				{
					channels.push_back(i);
					++nColumn;
					if (scale.GetDataType() == HS_TMD_TYPE_U8 || scale.GetDataType() == HS_TMD_TYPE_S8)
					{
						columns.push_back(nColumn);
					}
				}
			}
			// 除く列がないか、比べられない場合-----------------------------------------------------
			const FileInfo*	info	= Find(name);
			const bool	bKept	= info && info->bKept;
			if (!columns.empty() && !bKept)
			{
				++nSkipped;
				return;
			}
			if (!bKept || ReadAll(actual) == ReadAll(root / P(name)))
			{
				Compare(strCase, name, actual);
				return;
			}
			const int64_t	nSteps	= data.GetSteps();
			const int64_t	nStart	= std::clamp<int64_t>(option.nStart, 0, nSteps);
			const int64_t	nEnd	= (option.nEnd <= 0 || option.nEnd > nSteps) ? nSteps : option.nEnd;
			const int64_t	nStep	= nEnd > nStart ? std::max<int64_t>(1, std::min(option.nStep, nEnd - nStart)) : 1;
			// 行ごとに列を比べる(見出しの3行の後は、除く列を正解の値にする)------------------------
			std::vector<std::string>		a	= Lines(actual);
			const std::vector<std::string>	e	= Lines(root / P(name));
			bool	bSame	= a.size() == e.size();
			for (size_t n = 0; bSame && n < a.size(); ++n)
			{
				std::vector<std::string>	x	= Split(a[n], cDelim);
				std::vector<std::string>	y	= Split(e[n], cDelim);
				bSame = x.size() == y.size();
				for (size_t col : columns)
				{
					if (bSame && n >= 3 && col < x.size())
					{
						x[col] = y[col];
					}
				}
				// 欠測を含む欄
				for (size_t col = 1; bSame && n >= 3 && col < x.size() && col <= channels.size(); ++col)
				{
					if (x[col] == y[col])
					{
						continue;
					}
					const int		ch		= channels[col - 1];
					const int64_t	nTop	= nStart + static_cast<int64_t>(n - 3) * nStep;
					bool			bHas	= false;
					for (int64_t l = 0; !bHas && l < std::min(nStep, nSteps - nTop); ++l)
					{
						double	d	= 0.0;
						bHas = !data.GetData(ch, nTop + l, d);
					}
					if (bHas && (nStep > 1 || x[col].empty()))
					{
						x[col] = y[col];
						++nMissing;
					}
				}
				bSame = bSame && x == y;
				if (!bSame)
				{
					std::printf("  %s: line %zu\n    [%s]\n    [%s]\n", strCase.c_str(), n, a[n].c_str(), e[n].c_str());
				}
			}
			HS_CHECK(bSame);
			++nCompared;
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	Golden::RestoreOldStepNum
		// [機能]	出力の間引きのステップ数を確かめてから、旧版の値に書き換える
		// [引数]	actual	: 新版の出力(書き換える)
		//			nRange	: 保存した範囲の行数
		//			nStep	: 間引きの間隔
		// [戻値]	なし
		// [備考]	旧版の間引き時のステップ数は (行数-間隔)/間隔
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void RestoreOldStepNum(const fs::path& actual, int64_t nRange, int64_t nStep)
		{
			nStep = std::max<int64_t>(1, std::min(nStep, nRange));
			if (nStep <= 1)
			{
				return;
			}
			std::string	a		= ReadAll(actual);
			uint32_t	nNew	= 0;
			HS_CHECK(a.size() >= sizeof(HSS_TMD_HEADER));
			std::memcpy(&nNew, &a[21], 4);
			HS_CHECK(nNew == static_cast<uint32_t>((nRange + nStep - 1) / nStep));
			const uint32_t	nOld	= static_cast<uint32_t>((nRange - nStep) / nStep);
			std::memcpy(&a[21], &nOld, 4);
			WriteAll(actual, a);
			++nStepNum;
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	Golden::RestoreOldContacts
		// [機能]	接点の値が同じTAGの接点の値であることを確かめてから、旧版の byte に揃える
		// [引数]	name	: files.tsv の path
		//			actual	: 新版の出力(書き換える)
		//			src		: 抽出元のデータ
		//			dst		: 抽出したデータ
		// [戻値]	なし
		// [備考]	旧版は接点を語ごと写すので、組の中の位置が違うと別の接点の値になる
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void RestoreOldContacts(const std::string& name, const fs::path& actual, const CHsDataMF& src, const CHsDataMF& dst)
		{
			const FileInfo*		info	= Find(name);
			std::string			a		= ReadAll(actual);
			const std::string	e		= info && info->bKept ? ReadAll(root / P(name)) : std::string();
			const size_t		nTop	= sizeof(HSS_TMD_HEADER) + sizeof(HSS_TMD_DATAINFO) * dst.GetChannels();
			const std::string	before	= a;
			bool				bSame	= true;
			// 接点のチャンネルごとに値を確かめる---------------------------------------------------
			for (int i = 0; i < dst.GetChannels(); ++i)
			{
				const CHsScaleData&	scale	= dst.GetChannel(i);
				if (!scale.IsBitData())
				{
					continue;
				}
				const int	nSrc	= src.Tag2Index(scale.GetTagName());
				if (nSrc >= 0 && !src.GetChannel(nSrc).IsBitData())
				{
					continue;
				}
				for (int64_t n = 0; n < dst.GetAbsSteps(); ++n)
				{
					const bool	bSrc	= nSrc >= 0 && src.GetChannel(nSrc).GetBit(src.GetRawData() + n * src.GetStepSize());
					bSame = bSame && scale.GetBit(dst.GetRawData() + n * dst.GetStepSize()) == bSrc;
				}
				// 非圧縮なら、旧版の byte を写す---------------------------------------------------
				if (a.size() == e.size() && a.size() > nTop && a[8] == HS_TMD_COMPRESS_NONE)
				{
					for (size_t n = nTop + scale.GetOffsetInStep(); n < a.size(); n += dst.GetStepSize())
					{
						a.replace(n, scale.GetDataSize(), e, n, scale.GetDataSize());
					}
				}
			}
			HS_CHECK(bSame);
			if (a != before)
			{
				WriteAll(actual, a);
				++nContact;
			}
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	Golden::CheckTextCells
		// [機能]	テキストの値の欄が、そのチャンネル自身の桁で書かれていることを確かめる
		// [引数]	actual	: 新版の出力
		//			data	: 出力したデータ
		//			option	: テキストの保存の条件
		//			cDelim	: 区切り文字
		// [戻値]	なし
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void CheckTextCells(const fs::path& actual, const CHsDataMF& data, const HsTextSaveOption& option, char cDelim)
		{
			const std::vector<std::string>	lines	= Lines(actual);
			// 保存の範囲と行数を求める-------------------------------------------------------------
			const int64_t	nSteps	= data.GetSteps();
			const int64_t	nStart	= std::clamp<int64_t>(option.nStart, 0, nSteps);
			const int64_t	nEnd	= (option.nEnd <= 0 || option.nEnd > nSteps) ? nSteps : option.nEnd;
			const int64_t	nStep	= nEnd > nStart ? std::max<int64_t>(1, std::min(option.nStep, nEnd - nStart)) : 1;
			const int64_t	nRows	= nEnd > nStart ? (nEnd - nStart + nStep - 1) / nStep : 0;
			bool			bSame	= static_cast<int64_t>(lines.size()) >= nRows + 3;
			// 行ごとに、期待する欄を作って比べる---------------------------------------------------
			for (int64_t r = 0; bSame && r < nRows; ++r)
			{
				const int64_t	y	= nStart + r * nStep;
				std::string		expected;
				for (int i = 0; i < data.GetChannels(); ++i)
				{
					const CHsScaleData&	scale	= data.GetChannel(i);
					if (!scale.IsSave())
					{
						continue;
					}
					// 間引きのときは、区間の平均
					const int64_t	nCount	= std::min(nStep, nSteps - y);
					double			dSum	= 0.0;
					int64_t			nValid	= 0;
					for (int64_t l = 0; l < (nStep > 1 ? nCount : 1); ++l)
					{
						double	d	= 0.0;
						if (data.GetData(i, y + l, d))
						{
							dSum += d;
							++nValid;
						}
					}
					expected += cDelim;
					// 有効な点がなければ空欄
					if (nValid == 0)
					{
						continue;
					}
					expected += CHsConv::Utf8ToSjis(scale.GetPreString()).GetData();
					expected += HsFormatByDigit(scale.GetDigit(), nStep > 1 ? dSum / static_cast<double>(nValid) : dSum).GetData();
					expected += CHsConv::Utf8ToSjis(scale.GetPostString()).GetData();
				}
				const std::string&	line	= lines[static_cast<size_t>(r) + 3];
				const size_t		nTime	= line.find(cDelim);
				bSame = (nTime == std::string::npos ? std::string() : line.substr(nTime)) == expected;
			}
			HS_CHECK(bSame);
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	Golden::CompareInfo
		// [機能]	出力のチャンネル情報だけを、正解のハッシュと比べる
		// [引数]	strCase	: 試験の名前
		//			name	: files.tsv の path
		//			actual	: 新版の出力
		// [戻値]	なし
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void CompareInfo(const std::string& strCase, const std::string& name, const fs::path& actual)
		{
			const FileInfo*		info	= Find(name);
			const std::string	a		= ReadAll(actual);
			HS_CHECK(info && a.size() >= sizeof(HSS_TMD_HEADER));
			if (info && a.size() >= sizeof(HSS_TMD_HEADER))
			{
				uint32_t	nChannels	= 0;
				std::memcpy(&nChannels, &a[17], 4);
				const bool	bSame	= Sha256(a.substr(sizeof(HSS_TMD_HEADER), sizeof(HSS_TMD_DATAINFO) * nChannels)) == info->infoSha;
				HS_CHECK(bSame);
				if (!bSame)
				{
					std::printf("  %s: channel info differs\n", strCase.c_str());
				}
				++nCompared;
			}
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	Golden::Compare
		// [機能]	出力を正解と比べる。正解のファイルがあれば内容を、なければ SHA-256 を比べる
		// [引数]	strCase	: 試験の名前
		//			name	: files.tsv の path
		//			actual	: 新版の出力
		// [戻値]	なし
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void Compare(const std::string& strCase, const std::string& name, const fs::path& actual)
		{
			// 一覧から項目を探す-------------------------------------------------------------------
			const FileInfo*	info	= Find(name);
			HS_CHECK(info != nullptr);
			if (!info)
			{
				std::printf("  %s: not in files.tsv: %s\n", strCase.c_str(), name.c_str());
				return;
			}
			std::string	a		= ReadAll(actual);
			bool		bSame	= false;
			++nCompared;
			// 正解のファイルがあれば内容を比べて、最初の違いの位置を表示---------------------------
			if (info->bKept)
			{
				const std::string	e	= ReadAll(root / P(name));
				bSame = a == e;
				if (!bSame)
				{
					size_t	i	= 0;
					while (i < a.size() && i < e.size() && a[i] == e[i])
					{
						++i;
					}
					std::printf("  %s: size %zu / %zu, first diff at %zu\n", strCase.c_str(), a.size(), e.size(), i);
				}
			}
			else
			{
				// ファイルがないときはハッシュで比べる
				bSame = Sha256(a) == info->sha;
				if (!bSame)
				{
					std::printf("  %s: hash differs (size %zu)\n", strCase.c_str(), a.size());
				}
			}
			HS_CHECK(bSame);
		}
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Num
	// [機能]	文字列を数値にする
	// [引数]	str	: 数値の文字列
	// [戻値]	数値
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double Num(const std::string& str)
	{
		return CHsString(str.c_str()).Double();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Bits
	// [機能]	16進の文字列を、そのビット列の double にする
	// [引数]	str	: 16進の文字列
	// [戻値]	値
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double Bits(const std::string& str)
	{
		const uint64_t	n	= std::stoull(str, nullptr, 16);
		double			d;
		std::memcpy(&d, &n, sizeof(d));
		return d;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	WriteSlowTmd
	// [機能]	正解データの入力 slow.tmd(U32、120万ステップ)を作る
	// [引数]	path	: 書くファイル
	// [戻値]	なし
	// [備考]	make_save_golden.py の slow.tmd は大きいので golden_save/in に置かれていない。同じ内容を作る
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void WriteSlowTmd(const fs::path& path)
	{
		HSS_TMD_HEADER	header	= {};
		std::memcpy(header.szMagic, HS_TMD_MAGIC_MK1, HS_TMD_MAGIC_LEN);
		header.fSmpRate		= 3.0f;
		header.cSmpRateType	= HS_TMD_TIME_SEC;
		header.dwChNum		= 1;
		header.dwStepNum	= 1200000;
		header.dwStepSize	= 4;
		header.dwDataSize	= header.dwStepNum * header.dwStepSize;
		HSS_TMD_DATAINFO	info	= HsTestInfo("IDX");
		info.cDataType	= HS_TMD_TYPE_U32;
		info.fSlope		= 1.0f;
		info.fOffset	= 0.0f;
		info.cDigit		= -1;
		std::strcpy(info.szDataName, "name IDX");
		std::strcpy(info.szUnit, "V");
		std::ofstream	file(path, std::ios::binary);
		file.write(reinterpret_cast<const char*>(&header), sizeof(header));
		file.write(reinterpret_cast<const char*>(&info), sizeof(info));
		for (uint32_t i = 0; i < header.dwStepNum; ++i)
		{
			file.write(reinterpret_cast<const char*>(&i), sizeof(i));
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	RunCase
	// [機能]	旧版の試験の1件分の命令を新版で実行し、結果を照合する
	// [引数]	g			: 照合の状態
	//			name		: 試験の名前
	//			commands	: 命令の列(script.tsv の行を分けたもの)
	//			results		: この試験の旧版の結果の行
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void RunCase(Golden& g, const std::string& name, const std::vector<std::vector<std::string>>& commands,
		const std::vector<std::vector<std::string>>& results)
	{
		CHsDataMF			data;
		CHsScaleDataArray	config;
		std::string			input;
		size_t				nResult	= 0;
		// 同じ項目の結果を順に取り出す-------------------------------------------------------------
		const auto	Result	= [&](const char* key) -> const std::vector<std::string>*
		{
			while (nResult < results.size())
			{
				const std::vector<std::string>&	r	= results[nResult++];
				if (r.size() > 1 && r[1] == key)
				{
					return &r;
				}
			}
			return nullptr;
		};
		const fs::path	out	= g.dir / "golden.out";
		// 命令を順に実行===========================================================================
		for (const std::vector<std::string>& c : commands)
		{
			const std::string&	cmd	= c[0];
			// 読み込みと、保存の指定---------------------------------------------------------------
			if (cmd == "load")
			{
				input = c[1];
				fs::path	source	= g.Input(input);
				if (input == "in/slow.tmd")
				{
					source = g.dir / "slow.tmd";
					WriteSlowTmd(source);
				}
				if (!Load(data, source))
				{
					std::printf("  %s: cannot load %s\n", name.c_str(), input.c_str());
					HS_CHECK(false);
					return;
				}
			}
			else if (cmd == "flag")
			{
				data.SetChannelSave(std::stoi(c[1]), c[2] == "1");
			}
			else if (cmd == "affix")
			{
				data.SetChannelAffix(std::stoi(c[1]), c[2].c_str(), c.size() > 3 ? c[3].c_str() : "");
			}
			// TMDの保存----------------------------------------------------------------------------
			else if (cmd == "savetmd")
			{
				const HsTmdSaveOption	option	= Option(std::stoi(c[2]), std::stoll(c[3]), std::stoll(c[4]), std::stoll(c[5]));
				const int64_t	nEnd	= option.nEnd == 0 ? data.GetAbsSteps() : option.nEnd;
				const EHsSaveResult	e	= HsSaveTmd(data, U8(out).c_str(), option);
				if (nEnd > data.GetAbsSteps() || option.nStart >= nEnd)
				{
					// 新版は、終了を丸め、開始が終了以上ならエラー
					HS_CHECK(e == (option.nStart >= std::min(nEnd, data.GetAbsSteps()) ? EHsSaveResult::BadRange : EHsSaveResult::Ok));
					++g.nSkipped;
					continue;
				}
				if (e == EHsSaveResult::OddStepCompress)
				{
					++g.nSkipped;
					continue;
				}
				HS_CHECK(e == EHsSaveResult::Ok);
				// 圧縮データが宣言より少ないファイル。旧版は宣言の数だけ書くので、行は比べない
				if (data.GetAbsSteps() < static_cast<int64_t>(data.GetFileHeader().dwStepNum))
				{
					g.CompareInfo(name, c[1].substr(4), out);
				}
				else
				{
					const int64_t	nFrom	= std::max<int64_t>(0, option.nStart);
					const int64_t	nTo		= (nEnd <= 0 || nEnd > data.GetAbsSteps()) ? data.GetAbsSteps() : nEnd;
					g.RestoreOldStepNum(out, nTo - nFrom, option.nStep);
					g.Compare(name, c[1].substr(4), out);
				}
				if (const auto* r = Result("flags"))
				{
					std::string	flags;
					for (int i = 0; i < data.GetChannels(); ++i)
					{
						flags += data.GetChannel(i).IsSave() ? '1' : '0';
					}
					HS_CHECK(flags == (*r)[2]);
				}
			}
			// テキストの保存-----------------------------------------------------------------------
			else if (cmd == "savetext")
			{
				HsTextSaveOption	option;
				option.nStart		= std::stoll(c[2]);
				option.nEnd			= std::stoll(c[3]);
				option.nStep		= std::stoll(c[4]);
				option.bFromZero	= c[5] == "1";
				option.eDelimiter	= static_cast<EHsDelimiter>(std::stoi(c[6]));
				const char	cDelim	= "\t, ;"[static_cast<int>(option.eDelimiter)];
				// 旧版は小数点の桁を「保存する順番」のチャンネルから取る。桁をそうし、旧版と同じ値が読める写しの出力は
				// 旧版と同じになる
				const CHsDataMF	clamped	= HsTestClampTail(data);
				CHsDataMF	old			= clamped;
				bool		bChanged	= false;
				for (int i = 0, x = 0; i < data.GetChannels(); ++i)
				{
					if (data.GetChannel(i).IsSave())
					{
						const int	nDigit	= data.GetChannel(x++).GetDigit();
						if (nDigit != data.GetChannel(i).GetDigit())
						{
							HS_CHECK(old.SetChannelDigit(i, nDigit));
							bChanged = true;
						}
					}
				}
				HS_CHECK(HsSaveText(old, U8(out).c_str(), option) == EHsSaveResult::Ok);
				g.CompareText(name, c[1].substr(4), out, old, option, cDelim);
				const std::string	strOld	= ReadAll(out);
				HS_CHECK(HsSaveText(clamped, U8(out).c_str(), option) == EHsSaveResult::Ok);
				g.nDigit += bChanged && ReadAll(out) != strOld;
				HS_CHECK(HsSaveText(data, U8(out).c_str(), option) == EHsSaveResult::Ok);
				g.CheckTextCells(out, data, option, cDelim);
			}
			// 表示範囲の保存-----------------------------------------------------------------------
			else if (cmd == "dispsave")
			{
				int64_t	nStart, nEnd;
				HsDisplaySaveRange(data, std::stoll(c[3]), std::stoll(c[4]), nStart, nEnd);
				const auto*	r	= Result("dispsave");
				HS_CHECK(r != nullptr);
				if (!r)
				{
					continue;
				}
				// 新版は右端の点を含み、負の遅れの分も足すので、終了は旧版の次 + 負の遅れ(データ数まで)
				const int64_t	nOldStart	= std::stoll((*r)[3]);
				const int64_t	nOldEnd		= std::stoll((*r)[4]);
				HS_CHECK(nStart == nOldStart && nEnd == std::min(nOldEnd + 1 + data.GetMaxBackOffset(), data.GetAbsSteps()));
				// 旧版の範囲で保存した内容は旧版と同じ
				HS_CHECK(HsSaveTmd(data, U8(out).c_str(), Option(std::stoi(c[2]), nOldStart, nOldEnd)) == EHsSaveResult::Ok);
				g.Compare(name, c[1].substr(4), out);
				HS_CHECK(HsSaveTmd(data, U8(out).c_str(), Option(std::stoi(c[2]), nStart, nEnd)) == EHsSaveResult::Ok);
				CHsDataMF	saved;
				HS_CHECK(Load(saved, out) && saved.GetAbsSteps() == nEnd - nStart && saved.GetStepSize() == data.GetStepSize()
					&& std::memcmp(saved.GetRawData(), data.GetRawData() + nStart * data.GetStepSize(),
						static_cast<size_t>(saved.GetRawSize())) == 0);
				++g.nDispRange;
			}
			// 位置と時刻の換算---------------------------------------------------------------------
			else if (cmd == "getpos")
			{
				const auto*		r	= Result("getpos");
				const int64_t	n	= HsSavePos(data, std::stoi(c[1]), Num(c[2]), c[3] == "1");
				HS_CHECK(r && (*r)[5] == std::to_string(n));
				if (r && (*r)[5] != std::to_string(n))
				{
					std::printf("  %s: getpos %s %s %s: %lld / %s\n", name.c_str(), c[1].c_str(), c[2].c_str(), c[3].c_str(), static_cast<long long>(n), (*r)[5].c_str());
				}
				++g.nCompared;
			}
			else if (cmd == "gettime")
			{
				const auto*		r	= Result("gettime");
				const double	d	= HsSaveTime(data, std::stoi(c[1]), std::stoll(c[2]));
				HS_CHECK(r && Bits((*r)[4]) == d);
				++g.nCompared;
			}
			// 範囲と間隔の換算---------------------------------------------------------------------
			else if (cmd == "calcrange")
			{
				const auto*	r	= Result("calcrange");
				double		dFrom	= Num(c[2]), dTo = Num(c[3]);
				const int	nNew	= std::stoi(c[4]);
				HsCalcSaveRange(data, std::stoi(c[1]), dFrom, dTo, nNew);
				HS_CHECK(r && r->size() >= 16 && Bits((*r)[8]) == dFrom && Bits((*r)[9]) == dTo);
				HS_CHECK(r && r->size() >= 16 && (*r)[14] == std::to_string(HsSavePos(data, nNew, dFrom, false))
					&& (*r)[15] == std::to_string(HsSavePos(data, nNew, dTo, false)));
				++g.nCompared;
			}
			else if (cmd == "calcstep")
			{
				const auto*		r	= Result("calcstep");
				CHsSaveRange	range;
				range.Reset(data);
				range.SetStepMode(static_cast<EHsStepMode>(std::stoi(c[1])));
				range.SetStepText(data, c[1] == "0" ? c[2].c_str() : c[3].c_str());
				// 欄の%gを通るので、旧版の値も%gにして比べる
				HS_CHECK(r && r->size() >= 7 && (*r)[5] == std::to_string(range.GetStep()));
				HS_CHECK(r && r->size() >= 7 && HsFormatG(Bits((*r)[6])) == range.GetStepText(EHsStepMode::Time));
				++g.nCompared;
			}
			// dpc の読み込みと保存-----------------------------------------------------------------
			else if (cmd == "dpcload")
			{
				input = c[1];
				const bool	bLoaded	= HsLoadDpc(U8(g.root / P(c[1])).c_str(), config);
				HS_CHECK(bLoaded || name == "dpc/badtype");		// Type が違う設定は読まない
				if (const auto* r = Result("dpccount"))
				{
					HS_CHECK((*r)[2] == std::to_string(config.GetSize()));
					if ((*r)[2] != std::to_string(config.GetSize()))
					{
						std::printf("  %s: dpccount %lld / %s\n", name.c_str(), static_cast<long long>(config.GetSize()), (*r)[2].c_str());
					}
				}
			}
			else if (cmd == "dpcsave")
			{
				HS_CHECK(HsSaveDpc(U8(out).c_str(), config));
				// 旧版は遅れ時間(行の最後)を %d で書くので、その欄は 0 のときだけ比べる
				const std::vector<std::string>	a	= Lines(out);
				const std::vector<std::string>	e	= Lines(g.root / P(c[1].substr(4)));
				bool	bSame	= a.size() == e.size();
				for (size_t i = 0; bSame && i < a.size(); ++i)
				{
					const bool	bDelay	= i >= 3 && i - 3 < static_cast<size_t>(config.GetSize()) && config[static_cast<int64_t>(i) - 3].GetDelay() != 0.0f;
					bSame = bDelay ? a[i].substr(0, a[i].rfind('\t')) == e[i].substr(0, e[i].rfind('\t')) : a[i] == e[i];
					if (!bSame)
					{
						std::printf("  %s: line %zu [%s] [%s]\n", name.c_str(), i, a[i].c_str(), e[i].c_str());
					}
				}
				HS_CHECK(bSame);
				++g.nCompared;
			}
			// チャンネルの抽出と範囲の抽出---------------------------------------------------------
			else if (cmd == "pickup" || cmd == "cut")
			{
				const bool		bCut	= cmd == "cut";
				const std::string&	src	= c[bCut ? 5 : 3];
				HS_CHECK(Load(data, g.Input(src)));
				CHsDataMF		dst;
				HsTmdSaveOption	option	= Option(std::stoi(c[2]));
				if (bCut)
				{
					int64_t		nStart, nEnd;
					const int64_t	nTo	= std::stoll(c[4]);
					const bool	bOk	= HsCutRange(data, std::stoll(c[3]), nTo, nStart, nEnd);
					// 旧版の抽出の終了の既定値 3600 などはデータ数を超える
					if (!bOk || (nTo != 0 && nTo > data.GetAbsSteps()))
					{
						++g.nSkipped;
						continue;
					}
					option.nStart	= nStart;
					option.nEnd		= nEnd;
				}
				else
				{
					CHsStringArray	missing;
					const EHsPickupResult	e	= HsPickupData(data, config, dst, missing);
					HS_CHECK(e == EHsPickupResult::Ok);
					if (e != EHsPickupResult::Ok)
					{
						std::printf("  %s: pickup %d\n", name.c_str(), static_cast<int>(e));
						continue;
					}
				}
				// 出力ファイル名を作り、保存して照合-----------------------------------------------
				const fs::path	outDir	= P(c[1].substr(4));
				const std::string	outName	= bCut ? HsCutOutputName(U8(outDir).c_str(), src.c_str()).GetData()
												: HsPickupOutputName(U8(outDir).c_str(), src.c_str()).GetData();
				std::string	key	= outName;
				std::replace(key.begin(), key.end(), '\\', '/');
				const EHsSaveResult	e	= HsSaveTmd(bCut ? data : dst, U8(out).c_str(), option);
				if (e == EHsSaveResult::OddStepCompress)
				{
					++g.nSkipped;		// 旧版は末尾の byte を捨てて圧縮する
					continue;
				}
				HS_CHECK(e == EHsSaveResult::Ok);
				if (e == EHsSaveResult::Ok)
				{
					if (!bCut)
					{
						g.PatchU8(key, out, data, dst);
						g.RestoreOldContacts(key, out, data, dst);
					}
					g.Compare(name, key, out);
				}
			}
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestGolden
	// [機能]	旧版の出力(golden_save/)との照合を実行する
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	正解データがなければ省略する
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestGolden(const fs::path& dir)
	{
		Golden	g;
		g.root	= P(HS_GOLDEN_DIR);
		g.dir	= dir;
		std::error_code	ec;
		if (!fs::exists(g.root / "README.txt", ec))
		{
			std::printf("skip: no golden_save\n");
			return;
		}
		// ファイルの一覧と、旧版の結果を読む-------------------------------------------------------
		for (const std::string& line : Lines(g.root / "files.tsv"))
		{
			const std::vector<std::string>	f	= Split(line);
			if (f.size() > 3)
			{
				g.files.push_back({ f[0], f[2], f.size() > 12 ? f[12] : "", f[3] == "1" });
			}
		}
		std::vector<std::vector<std::string>>	results;
		for (const char* group : { "savetmd", "savetext", "dispsave", "pos", "dpc", "pickup" })
		{
			for (const std::string& line : Lines(g.root / (std::string(group) + ".tsv")))
			{
				results.push_back(Split(line));
			}
		}
		// 1件分を実行する処理----------------------------------------------------------------------
		std::string								name;
		std::vector<std::vector<std::string>>	commands;
		int			nCases	= 0;
		const auto	Run		= [&]
		{
			const std::string	group	= name.substr(0, name.find('/'));
			for (const char* target : { "savetmd", "savetext", "dispsave", "pos", "dpc", "pickup", "cut" })
			{
				if (group == target)
				{
					std::vector<std::vector<std::string>>	mine;
					for (const auto& r : results)
					{
						if (r[0] == name)
						{
							mine.push_back(r);
						}
					}
					RunCase(g, name, commands, mine);
					++nCases;
				}
			}
			commands.clear();
		};
		// script.tsv を case ごとに区切って実行----------------------------------------------------
		for (const std::string& line : Lines(g.root / "script.tsv"))
		{
			std::vector<std::string>	f	= Split(line);
			if (f[0] == "case")
			{
				Run();
				name = f[1];
			}
			else if (!line.empty())
			{
				commands.push_back(f);
			}
		}
		Run();
		// 件数の表示-------------------------------------------------------------------------------
		std::printf("golden: %d cases, %d compared, %d skipped (changed behavior)\n", nCases, g.nCompared, g.nSkipped);
		std::printf("golden adjusted: step number %d, display range %d, text digit %d, contacts %d, missing cells %d\n",
			g.nStepNum, g.nDispRange, g.nDigit, g.nContact, g.nMissing);
		HS_CHECK(nCases > 0);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	main
// [機能]	保存、抽出、換算の試験を一時フォルダーで実行する
// [引数]	なし
// [戻値]	0:成功、1:失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int main()
{
	const fs::path	dir	= fs::temp_directory_path() / HsTestTempName(u8"HS試験_save_");
	fs::create_directories(dir);
	TestNifsq8(dir);
	TestParallelFor();
	TestCrc32();
	TestBlosc2(dir);
	TestValidBits(dir);
	TestBlosc2Damage(dir, false);
	TestBlosc2Damage(dir, true);
	TestMk3Text(dir);
	TestMk3Damage(dir);
	TestMk3Skip(dir);
	TestOldBlosc2(dir);
	TestFailures(dir);
	TestOddStep(dir);
	TestText(dir);
	TestTextMissing(dir);
	TestEdit(dir);
	TestRangeAndBatch(dir);
	TestStepNum(dir);
	TestDisplayRange(dir);
	TestTextDigit(dir);
	TestPickupContacts(dir);
	TestRoundTrip(dir);
	TestGolden(dir);
	std::error_code	ec;
	fs::remove_all(dir, ec);
	std::printf("%d checks, %d failed\n", g_nHsTestCount, g_nHsTestFail);
	return g_nHsTestFail == 0 ? 0 : 1;
}
