#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	HsTest.h
//	目的		:	試験用の最小限のマクロ。失敗しても続行し、最後に失敗数を返す
//	作成		:	2026/12/22	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdio>
#include <string>
#ifdef _WIN32
#include <process.h>
#include <share.h>
#else
#include <filesystem>
#include <unistd.h>
#endif

// 確認の回数
inline int	g_nHsTestCount	= 0;
// 失敗の回数
inline int	g_nHsTestFail	= 0;

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsTestTempName
// [機能]	試験の一時ファイルの名前を作る
// [引数]	pszBase	: 名前の元
// [戻値]	pszBase の後にプロセス番号を付けた名前
// [備考]	debugとreleaseの試験を同時に動かしても一時ファイルが衝突しないようにする
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
inline std::u8string HsTestTempName(const char8_t* pszBase)
{
#ifdef _WIN32
	const std::string	strPid	= std::to_string(_getpid());
#else
	const std::string	strPid	= std::to_string(getpid());
#endif
	return pszBase + std::u8string(strPid.begin(), strPid.end());
}

#ifndef _WIN32
// Windows の同じ名前の関数の代わり。ファイルを開き、失敗なら 0 以外を返す
inline int _wfopen_s(std::FILE** pfp, const std::filesystem::path& path, const std::filesystem::path& mode)
{
	*pfp = std::fopen(path.c_str(), mode.c_str());
	return *pfp ? 0 : 1;
}
constexpr int	_SH_DENYNO	= 0;	// 共有の指定。Linux では使わない
inline std::FILE* _wfsopen(const std::filesystem::path& path, const std::filesystem::path& mode, int)
{
	return std::fopen(path.c_str(), mode.c_str());
}
#endif

// 条件が偽なら失敗を数えて、ファイル名、行番号、式を表示する。試験は止めない
#define HS_CHECK(cond)																\
	do																				\
	{																				\
		++g_nHsTestCount;															\
		if (!(cond))																\
		{																			\
			++g_nHsTestFail;														\
			std::printf("NG %s:%d: %s\n", __FILE__, __LINE__, #cond);				\
		}																			\
	} while (0)
