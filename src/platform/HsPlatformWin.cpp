//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（OS依存処理）
//	ファイル名	:	HsPlatformWin.cpp
//	目的		:	OSに依存する処理(Windows)
//	作成		:	2026/12/22	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "platform/HsPlatform.h"

#include <climits>
#include <cstring>
#include <io.h>
#include <new>
#include <share.h>
#include <stdexcept>
#include <string>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace
{
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	文字コードの変換の定数
	//-----------------------------------------------------------------------------------------------------------------
	const UINT		CP_SJIS				= 932;				// Shift_JIS のコードページ
	const wchar_t	REPLACEMENT_CHAR	= 0xFFFD;			// 変換できない文字の代わり
	const int		MAX_CONVERT_LEN		= INT_MAX / 4;		// 変換後の長さが int に収まる範囲

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Utf8ToWide
	// [機能]	UTF-8 を UTF-16 にする
	// [引数]	p		: 変換元
	//			nLen	: バイト数
	//			bStrict	: true:不正なバイトがあれば失敗、false:U+FFFD にする
	//			strOut	: 変換結果を返す
	// [戻値]	true:成功、false:失敗
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool Utf8ToWide(const char* p, int nLen, bool bStrict, std::wstring& strOut)
	{
		strOut.clear();
		if (nLen == 0)
		{
			return true;
		}
		const DWORD	dwFlags	= bStrict ? MB_ERR_INVALID_CHARS : 0;
		const int	nSize	= ::MultiByteToWideChar(CP_UTF8, dwFlags, p, nLen, nullptr, 0);
		if (nSize <= 0)
		{
			return false;
		}
		strOut.resize(static_cast<size_t>(nSize));
		return ::MultiByteToWideChar(CP_UTF8, dwFlags, p, nLen, strOut.data(), nSize) == nSize;
	}

	// Shift_JIS の先行バイト、後続バイト、1バイト文字の判定
	bool IsSjisLead(unsigned char c)	{ return (c >= 0x81 && c <= 0x9F) || (c >= 0xE0 && c <= 0xFC);	}
	bool IsSjisTrail(unsigned char c)	{ return (c >= 0x40 && c <= 0x7E) || (c >= 0x80 && c <= 0xFC);	}
	bool IsSjisSingle(unsigned char c)	{ return c < 0x80 || (c >= 0xA1 && c <= 0xDF);					}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SjisToWide
	// [機能]	Shift_JIS を UTF-16 にする。変換できないバイトは U+FFFD にする
	// [引数]	p		: 変換元
	//			nLen	: バイト数
	// [戻値]	変換結果
	// [備考]	1文字ずつ変換する。APIに任せると、不正な先行バイトが後ろの '\0' や改行を巻き込む
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::wstring SjisToWide(const char* p, int nLen)
	{
		std::wstring	strOut;
		strOut.reserve(static_cast<size_t>(nLen));
		int	i	= 0;
		while (i < nLen)
		{
			// 1文字のバイト数を決める--------------------------------------------------------------
			const unsigned char	c		= static_cast<unsigned char>(p[i]);
			int					nBytes	= 0;
			if (IsSjisSingle(c))
			{
				nBytes = 1;
			}
			else if (IsSjisLead(c) && i + 1 < nLen && IsSjisTrail(static_cast<unsigned char>(p[i + 1])))
			{
				nBytes = 2;
			}
			// 変換する-----------------------------------------------------------------------------
			wchar_t	wc[2]	= {};
			if (nBytes > 0 && ::MultiByteToWideChar(CP_SJIS, MB_ERR_INVALID_CHARS, p + i, nBytes, wc, 2) == 1)
			{
				strOut += wc[0];
			}
			else
			{
				strOut += REPLACEMENT_CHAR;
			}
			i += nBytes > 0 ? nBytes : 1;
		}
		return strOut;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	WideToMulti
	// [機能]	UTF-16 を指定のコードページの文字列にする
	// [引数]	nCodePage		: コードページ
	//			dwFlags			: WideCharToMultiByte のフラグ
	//			strWide			: 変換元
	//			pbUsedDefault	: 代わりの文字を使ったかを返す。不要なら nullptr
	// [戻値]	変換結果。空か失敗は空文字列
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	CHsString WideToMulti(UINT nCodePage, DWORD dwFlags, const std::wstring& strWide, BOOL* pbUsedDefault)
	{
		if (strWide.empty())
		{
			return CHsString();
		}
		// 長さを調べてから変換する-----------------------------------------------------------------
		const int	nWide	= static_cast<int>(strWide.size());
		const int	nSize	= ::WideCharToMultiByte(nCodePage, dwFlags, strWide.data(), nWide, nullptr, 0, nullptr, pbUsedDefault);
		if (nSize <= 0)
		{
			return CHsString();
		}
		// 最後が「µ」などのとき、API は '?' の1バイトと答えるのに、変換には2バイト分の場所が要る。1バイト余分に渡す
		std::string	strOut(static_cast<size_t>(nSize) + 1, '\0');
		const int	nWritten	= ::WideCharToMultiByte(nCodePage, dwFlags, strWide.data(), nWide, strOut.data(), nSize + 1,
			nullptr, pbUsedDefault);
		return nWritten > 0 ? CHsString(strOut.data(), nWritten) : CHsString();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	PathToWide
	// [機能]	パスを UTF-16 にする
	// [引数]	pszUtf8Path	: パス(UTF-8)
	//			strOut		: 変換結果を返す
	// [戻値]	true:成功、false:パスが空、または UTF-8 として不正
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool PathToWide(const char* pszUtf8Path, std::wstring& strOut)
	{
		return pszUtf8Path && *pszUtf8Path != '\0'
			&& Utf8ToWide(pszUtf8Path, static_cast<int>(::strlen(pszUtf8Path)), true, strOut);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPlatformOpenFile
// [機能]	ファイルを開く。他者には読取りだけを許す
// [引数]	pszUtf8Path	: パス(UTF-8)
//			pszMode		: fopen と同じ形式のモード
// [戻値]	開いたファイル。失敗は nullptr
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
FILE* HsPlatformOpenFile(const char* pszUtf8Path, const char* pszMode)
{
	if (!pszUtf8Path || *pszUtf8Path == '\0' || !pszMode)
	{
		return nullptr;
	}
	// UTF-16 にして開く----------------------------------------------------------------------------
	try
	{
		std::wstring	strPath;
		std::wstring	strMode;
		if (!Utf8ToWide(pszUtf8Path, static_cast<int>(::strlen(pszUtf8Path)), true, strPath)
			|| !Utf8ToWide(pszMode, static_cast<int>(::strlen(pszMode)), true, strMode))
		{
			return nullptr;
		}
		return ::_wfsopen(strPath.c_str(), strMode.c_str(), _SH_DENYWR);
	}
	catch (const std::bad_alloc&)
	{
		return nullptr;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPlatformSeek
// [機能]	読み書きの位置を移動する(64bit)
// [引数]	fp		: ファイル
//			nOffset	: 移動量 [byte]
//			nOrigin	: 基準の位置(SEEK_SET 等)
// [戻値]	true:成功、false:失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsPlatformSeek(FILE* fp, int64_t nOffset, int nOrigin)
{
	return ::_fseeki64(fp, nOffset, nOrigin) == 0;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPlatformTell
// [機能]	現在の位置を返す(64bit)
// [引数]	fp	: ファイル
// [戻値]	先頭からのバイト数。失敗は -1
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int64_t HsPlatformTell(FILE* fp)
{
	return ::_ftelli64(fp);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPlatformSync
// [機能]	バッファの内容をディスクまで書き出す
// [引数]	fp	: ファイル
// [戻値]	true:成功、false:失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsPlatformSync(FILE* fp)
{
	return std::fflush(fp) == 0 && ::_commit(::_fileno(fp)) == 0;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPlatformSjisToUtf8
// [機能]	Shift_JIS を UTF-8 にする
// [引数]	p		: 変換元
//			nLen	: バイト数
// [戻値]	変換結果。長さが範囲外かメモリ不足は空文字列
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString HsPlatformSjisToUtf8(const char* p, int nLen)
{
	if (nLen <= 0 || nLen > MAX_CONVERT_LEN)
	{
		return CHsString();
	}
	try
	{
		return WideToMulti(CP_UTF8, 0, SjisToWide(p, nLen), nullptr);
	}
	catch (const std::bad_alloc&)
	{
		return CHsString();
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPlatformUtf8ToSjis
// [機能]	UTF-8 を Shift_JIS にする
// [引数]	p		: 変換元
//			nLen	: バイト数
//			pbLossy	: 変換できない文字があったかを返す。不要なら nullptr
// [戻値]	変換結果。長さが範囲外か失敗は空文字列
// [備考]	失敗の場合は *pbLossy を変えない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString HsPlatformUtf8ToSjis(const char* p, int nLen, bool* pbLossy)
{
	if (nLen <= 0 || nLen > MAX_CONVERT_LEN)
	{
		return CHsString();
	}
	try
	{
		// UTF-16 を経由して変換する----------------------------------------------------------------
		std::wstring	strWide;
		if (!Utf8ToWide(p, nLen, false, strWide))
		{
			return CHsString();
		}
		BOOL			bUsedDefault	= FALSE;
		const CHsString	strResult		= WideToMulti(CP_SJIS, WC_NO_BEST_FIT_CHARS, strWide, &bUsedDefault);
		if (pbLossy)
		{
			*pbLossy = bUsedDefault != FALSE;
		}
		return strResult;
	}
	catch (const std::bad_alloc&)
	{
		return CHsString();
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPlatformPathSeparator
// [機能]	フォルダーの区切り文字を返す
// [引数]	なし
// [戻値]	区切り文字
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
char HsPlatformPathSeparator()
{
	return '\\';
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPlatformFileExists
// [機能]	ファイルがあるかを調べる
// [引数]	pszUtf8Path	: パス(UTF-8)
// [戻値]	true:ある(フォルダーを含む)、false:ない、または調べられない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsPlatformFileExists(const char* pszUtf8Path)
{
	try
	{
		std::wstring	strPath;
		return PathToWide(pszUtf8Path, strPath) && ::GetFileAttributesW(strPath.c_str()) != INVALID_FILE_ATTRIBUTES;
	}
	catch (const std::bad_alloc&)
	{
		return false;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPlatformDeleteFile
// [機能]	ファイルを削除する
// [引数]	pszUtf8Path	: パス(UTF-8)
// [戻値]	true:成功、false:失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsPlatformDeleteFile(const char* pszUtf8Path)
{
	try
	{
		std::wstring	strPath;
		return PathToWide(pszUtf8Path, strPath) && ::DeleteFileW(strPath.c_str()) != FALSE;
	}
	catch (const std::bad_alloc&)
	{
		return false;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPlatformIsLink
// [機能]	ほかの場所を指すリンクかを調べる
// [引数]	pszUtf8Path	: パス(UTF-8)
// [戻値]	true:リンク、false:リンクでないか、ない
// [備考]	シンボリックリンクとジャンクション。クラウドの同期のような、同じ場所を表す再解析ポイントは含めない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsPlatformIsLink(const char* pszUtf8Path)
{
	try
	{
		std::wstring	strPath;
		if (!PathToWide(pszUtf8Path, strPath))
		{
			return false;
		}
		WIN32_FIND_DATAW	find	= {};
		const HANDLE		hFind	= ::FindFirstFileW(strPath.c_str(), &find);
		if (hFind == INVALID_HANDLE_VALUE)
		{
			return false;
		}
		::FindClose(hFind);
		return (find.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0 && IsReparseTagNameSurrogate(find.dwReserved0);
	}
	catch (const std::bad_alloc&)
	{
		return false;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPlatformReplaceFile
// [機能]	ファイルを置き換える。置き換え先がなければ名前の変更になる
// [引数]	pszUtf8From	: 置き換えるファイル(UTF-8)
//			pszUtf8To	: 置き換え先(UTF-8)
// [戻値]	true:成功、false:失敗(両方とも元のまま)
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsPlatformReplaceFile(const char* pszUtf8From, const char* pszUtf8To)
{
	try
	{
		std::wstring	strFrom;
		std::wstring	strTo;
		return PathToWide(pszUtf8From, strFrom) && PathToWide(pszUtf8To, strTo)
			&& ::MoveFileExW(strFrom.c_str(), strTo.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE;
	}
	catch (const std::bad_alloc&)
	{
		return false;
	}
}
