#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	HsTestReaders.h
//	目的		:	取込みの各形式の読込み関数の一覧。プラグインを通さない読込みと、登録の並びの確認に使う
//	作成		:	2026/12/28	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <algorithm>
#include <cstring>
#include <iterator>
#include <vector>

#include "import/HsImportCommon.h"

//---------------------------------------------------------------------------------------------------------------------
//	目的:	取込みの1形式の情報と読込み関数
//---------------------------------------------------------------------------------------------------------------------
struct Reader
{
	const char*			pszId;		// 識別名
	const char*			pszName;	// 表示名
	const char*			pszWild;	// ワイルドカード
	int					nText;		// 0:バイナリ、1:テキスト
	FuncHsImportRead	pfnRead;	// 読込み関数
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	読込み関数の結果と比べるサンプル
//---------------------------------------------------------------------------------------------------------------------
struct HsTestSample
{
	const char*		pszId;		// 形式の識別名
	const char8_t*	pszFile;	// HS_SAMPLE_DIR からの相対パス
};

// 公開する形式。サンプルはないので、試験で作るファイルで確かめる
constexpr Reader	PUBLIC_READERS[]	=
{
	{ "JMA", "気象庁 強震観測データ(*.csv)", "*.csv",					1,	HsReadJMA		},
	{ "MSEED", "miniSEED Data(*.mseed)",   "*.mseed;*.ms;*.miniseed;*.seed",	0,	HsReadMSEED		},
	{ "NETCDF", "NetCDF Data(*.nc)",       "*.nc;*.nc4;*.cdf;*.netcdf",		0,	HsReadNETCDF	},
	{ "MF_TXT", "区切りテキスト(*.csv)", "*.csv",							1,	HsReadMF_TXT	},
};

// 非公開の形式があれば、一覧(PRIVATE_READERS、PRIVATE_SAMPLES)を加える
#if __has_include("plugin_priv/tests/HsTestReadersPriv.h")
#include "plugin_priv/tests/HsTestReadersPriv.h"
#endif

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsTestReaderList
// [機能]	全部の形式を、判定の順(種別、識別名の順。JMA だけはテキストの先頭)に並べた一覧を返す。プラグインの登録表も同じ並びになること
// [引数]	なし
// [戻値]	形式の一覧
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
inline const std::vector<Reader>& HsTestReaderList()
{
	static const std::vector<Reader>	list	= []
	{
		std::vector<Reader>	readers(std::begin(PUBLIC_READERS), std::end(PUBLIC_READERS));
#ifdef HS_TEST_PRIVATE_READERS
		readers.insert(readers.end(), std::begin(PRIVATE_READERS), std::end(PRIVATE_READERS));
#endif
		std::sort(readers.begin(), readers.end(), [](const Reader& a, const Reader& b)
		{
			const bool	bJmaA	= std::strcmp(a.pszId, "JMA") == 0;
			const bool	bJmaB	= std::strcmp(b.pszId, "JMA") == 0;
			return a.nText != b.nText ? a.nText < b.nText
				: bJmaA != bJmaB ? bJmaA : std::strcmp(a.pszId, b.pszId) < 0;
		});
		return readers;
	}();
	return list;
}

// 非公開の形式のサンプル。非公開の形式がなければ空
inline std::vector<HsTestSample> HsTestPrivateSamples()
{
#ifdef HS_TEST_PRIVATE_READERS
	return std::vector<HsTestSample>(std::begin(PRIVATE_SAMPLES), std::end(PRIVATE_SAMPLES));
#else
	return std::vector<HsTestSample>();
#endif
}

// 識別名の読込み関数で読む。cfg は、利用者が変えることのある plugins のものではなく、元の写しを使う。知らない識別名は Unsupported
inline EHsImportResult HsTestRead(const char* pszId, const char* pszUtf8Path, CHsTmdImage& image,
	const char* pszCfgDir = HS_CFG_DIR)
{
	for (const Reader& reader : HsTestReaderList())
	{
		if (std::strcmp(reader.pszId, pszId) == 0)
		{
			return reader.pfnRead(pszUtf8Path, image, nullptr, pszCfgDir);
		}
	}
	return EHsImportResult::Unsupported;
}
