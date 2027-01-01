#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（OS依存処理）
//	ファイル名	:	HsPlatform.h
//	目的		:	OSに依存する処理の窓口。base の実装だけが使う
//	作成		:	2026/12/22	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>
#include <cstdio>

#include "lib/base/HsString.h"

// 他者には読取りだけを許して開く。失敗は nullptr。モードは fopen と同じで、"wbx" は新しく作るときだけ成功する
FILE*		HsPlatformOpenFile(const char* pszUtf8Path, const char* pszMode);

bool		HsPlatformSeek(FILE* fp, int64_t nOffset, int nOrigin);		// nOrigin は SEEK_SET 等
int64_t		HsPlatformTell(FILE* fp);									// 失敗は -1
bool		HsPlatformSync(FILE* fp);									// バッファの内容をディスクまで書き出す

CHsString	HsPlatformSjisToUtf8(const char* p, int nLen);					// Shift_JIS(CP932)から UTF-8 への変換
CHsString	HsPlatformUtf8ToSjis(const char* p, int nLen, bool* pbLossy);	// UTF-8 から Shift_JIS への変換。変換できない文字があれば *pbLossy が true

char		HsPlatformPathSeparator();						// フォルダーの区切り文字
bool		HsPlatformFileExists(const char* pszUtf8Path);	// ファイル(フォルダーを含む)があるか
bool		HsPlatformDeleteFile(const char* pszUtf8Path);	// ファイルを削除する
//	ほかの場所を指すリンク(シンボリックリンク、ジャンクション)か。なければ false
bool		HsPlatformIsLink(const char* pszUtf8Path);
// pszFrom を pszTo に置き換える。pszTo がなければ名前の変更。失敗したら両方とも元のまま
bool		HsPlatformReplaceFile(const char* pszUtf8From, const char* pszUtf8To);
