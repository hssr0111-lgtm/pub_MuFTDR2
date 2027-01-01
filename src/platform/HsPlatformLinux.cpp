//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（OS依存処理）
//	ファイル名	:	HsPlatformLinux.cpp
//	目的		:	OSに依存する処理(Linux)。結果は HsPlatformWin.cpp と同じにする
//	作成		:	2026/12/27	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "platform/HsPlatform.h"

#include <cerrno>
#include <climits>
#include <cstring>
#include <fcntl.h>
#include <iconv.h>
#include <new>
#include <string>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

#include "lib/base/HsConv.h"

namespace
{
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	文字コードの変換の定数
	//-----------------------------------------------------------------------------------------------------------------
	constexpr char32_t	REPLACEMENT_CHAR	= 0xFFFD;			// 変換できない文字の代わり
	constexpr int		MAX_CONVERT_LEN		= INT_MAX / 4;		// 変換後の長さが int に収まる範囲
	constexpr int		CODE_COUNT			= 0x10000;			// 変換表の要素数(2バイトで表せる数)

	// Shift_JIS の先行バイト、後続バイト、1バイト文字の判定
	bool IsSjisLead(unsigned char c)	{ return (c >= 0x81 && c <= 0x9F) || (c >= 0xE0 && c <= 0xFC);	}
	bool IsSjisTrail(unsigned char c)	{ return (c >= 0x40 && c <= 0x7E) || (c >= 0x80 && c <= 0xFC);	}
	bool IsSjisSingle(unsigned char c)	{ return c < 0x80 || (c >= 0xA1 && c <= 0xDF);					}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	Shift_JIS(CP932) と Unicode の変換表
	// [備考]	iconv で1回だけ作る。1文字ごとに iconv を呼ぶより速い
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CSjisTable
	{
	public:
		CSjisTable();

		char16_t	m_awcUnicode[CODE_COUNT]	= {};	// Shift_JIS のコード(先行バイトが上位)から Unicode。0 は変換できない
		uint16_t	m_awSjis[CODE_COUNT]		= {};	// Unicode から Shift_JIS のコード。0 は変換できない
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CSjisTable::CSjisTable
	// [機能]	変換表を作る
	// [引数]	なし
	// [戻値]	なし
	// [備考]	iconv が CP932 を扱えない環境では ASCII だけの表になる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	CSjisTable::CSjisTable()
	{
		// ASCII はそのまま-------------------------------------------------------------------------
		for (int i = 0; i < 0x80; ++i)
		{
			m_awcUnicode[i]	= static_cast<char16_t>(i);
			m_awSjis[i]		= static_cast<uint16_t>(i);
		}
		// Shift_JIS から Unicode-------------------------------------------------------------------
		const iconv_t	cd	= ::iconv_open("UTF-16LE", "CP932");
		if (cd == reinterpret_cast<iconv_t>(-1))
		{
			return;
		}
		for (int i = 0x80; i < CODE_COUNT; ++i)
		{
			const unsigned char	cHigh	= static_cast<unsigned char>(i >> 8);
			const unsigned char	cLow	= static_cast<unsigned char>(i & 0xFF);
			const bool			bSingle	= cHigh == 0;
			if (bSingle ? !IsSjisSingle(cLow) : !IsSjisLead(cHigh) || !IsSjisTrail(cLow))
			{
				continue;
			}
			char		szIn[2]	= { static_cast<char>(bSingle ? cLow : cHigh), static_cast<char>(cLow) };
			char16_t	wcOut	= 0;
			char*		pIn		= szIn;
			char*		pOut	= reinterpret_cast<char*>(&wcOut);
			size_t		nIn		= bSingle ? 1 : 2;
			size_t		nOut	= sizeof(wcOut);
			::iconv(cd, nullptr, nullptr, nullptr, nullptr);
			if (::iconv(cd, &pIn, &nIn, &pOut, &nOut) != static_cast<size_t>(-1) && nIn == 0 && nOut == 0)
			{
				m_awcUnicode[i] = wcOut;
			}
		}
		::iconv_close(cd);
		// Unicode から Shift_JIS-------------------------------------------------------------------
		// 同じ文字が複数のコードにあるときは Windows と同じものを選ぶ。IBM拡張文字(FA40～)は NEC選定(ED40～)より、
		// NEC特殊文字(8740～)は IBM拡張文字より、JIS の記号(81xx)は NEC特殊文字より優先する
		for (int i = 0x80; i < CODE_COUNT; ++i)
		{
			const char16_t	wc			= m_awcUnicode[i];
			const bool		bNecSelect	= i >= 0xED40 && i <= 0xEEFC;
			if (wc != 0 && !bNecSelect && m_awSjis[wc] == 0)
			{
				m_awSjis[wc] = static_cast<uint16_t>(i);
			}
		}
	}

	// 変換表。最初に使うときに作る
	const CSjisTable& GetSjisTable()
	{
		static const CSjisTable	table;
		return table;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	AppendUtf8
	// [機能]	1文字を UTF-8 にして後ろに足す
	// [引数]	strOut	: 足す先
	//			wc		: 文字(U+FFFF まで)
	// [戻値]	なし
	// [備考]	Shift_JIS にある文字は U+FFFF までなので、3バイトで足りる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void AppendUtf8(std::string& strOut, char32_t wc)
	{
		if (wc < 0x80)
		{
			strOut += static_cast<char>(wc);
		}
		else if (wc < 0x800)
		{
			strOut += static_cast<char>(0xC0 | (wc >> 6));
			strOut += static_cast<char>(0x80 | (wc & 0x3F));
		}
		else
		{
			strOut += static_cast<char>(0xE0 | (wc >> 12));
			strOut += static_cast<char>(0x80 | ((wc >> 6) & 0x3F));
			strOut += static_cast<char>(0x80 | (wc & 0x3F));
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	NextUtf8
	// [機能]	UTF-8 の1文字を読み、位置を進める
	// [引数]	p		: 文字列
	//			nLen	: バイト数
	//			i		: 読む位置。読んだ分だけ進める
	// [戻値]	文字。不正なバイトは U+FFFD
	// [備考]	不正なバイトをいくつの U+FFFD にするかは、Windows の MultiByteToWideChar と同じ
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	char32_t NextUtf8(const char* p, int nLen, int& i)
	{
		// 先頭のバイトで長さを決める---------------------------------------------------------------
		const unsigned char	c		= static_cast<unsigned char>(p[i++]);
		if (c < 0x80)
		{
			return c;
		}
		const int			nFollow	= c >= 0xC2 && c <= 0xDF ? 1 : c >= 0xE0 && c <= 0xEF ? 2 : c >= 0xF0 && c <= 0xF4 ? 3 : 0;
		if (nFollow == 0)
		{
			return REPLACEMENT_CHAR;
		}
		// 続きのバイト-----------------------------------------------------------------------------
		char32_t	wc	= c & (0x3F >> nFollow);
		for (int n = 0; n < nFollow; ++n)
		{
			const unsigned char	cNext	= i < nLen ? static_cast<unsigned char>(p[i]) : 0;
			if ((cNext & 0xC0) != 0x80)
			{
				return REPLACEMENT_CHAR;
			}
			++i;
			// 冗長な表現、サロゲート、U+10FFFF を超える値は、2バイト目で分かる
			if (n == 0 && ((c == 0xE0 && cNext < 0xA0) || (c == 0xED && cNext > 0x9F) || (c == 0xF0 && cNext < 0x90)
				|| (c == 0xF4 && cNext > 0x8F)))
			{
				return REPLACEMENT_CHAR;
			}
			wc = (wc << 6) | (cNext & 0x3F);
		}
		return wc;
	}

	// パスが空でなく、UTF-8 として正しいか
	bool IsValidPath(const char* pszUtf8Path)
	{
		return pszUtf8Path && *pszUtf8Path != '\0' && CHsConv::IsValidUtf8(pszUtf8Path);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	IsReplaceable
	// [機能]	削除や置き換えをしてよいファイルかを調べる
	// [引数]	pszUtf8Path	: パス(UTF-8)
	// [戻値]	true:よい、false:ない、フォルダー、または書込みを許していない
	// [備考]	Linux は書込み禁止のファイルでも削除できるが、Windows と同じく拒否する
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool IsReplaceable(const char* pszUtf8Path)
	{
		struct stat	st	= {};
		return ::stat(pszUtf8Path, &st) == 0 && !S_ISDIR(st.st_mode) && ::access(pszUtf8Path, W_OK) == 0;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPlatformOpenFile
// [機能]	ファイルを開く。他者には読取りだけを許す
// [引数]	pszUtf8Path	: パス(UTF-8)
//			pszMode		: fopen と同じ形式のモード
// [戻値]	開いたファイル。失敗は nullptr
// [備考]	flock を使うので、拒否できるのは同じ方法で開くプログラムだけ(このアプリどうしでは Windows と同じ)
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
FILE* HsPlatformOpenFile(const char* pszUtf8Path, const char* pszMode)
{
	if (!IsValidPath(pszUtf8Path) || !pszMode)
	{
		return nullptr;
	}
	// モードを調べる-------------------------------------------------------------------------------
	const bool	bUpdate	= std::strchr(pszMode, '+') != nullptr;
	const bool	bWrite	= *pszMode != 'r' || bUpdate;
	int			nFlags	= O_CLOEXEC | (!bWrite ? O_RDONLY : bUpdate ? O_RDWR : O_WRONLY);
	switch (*pszMode)
	{
	case 'r':	break;
	case 'w':	nFlags |= O_CREAT;				break;		// 中身を消すのは、ロックできてから
	case 'a':	nFlags |= O_CREAT | O_APPEND;	break;
	default:	return nullptr;
	}
	if (std::strchr(pszMode, 'x'))
	{
		nFlags |= O_EXCL;
	}
	// 開いてロックする-----------------------------------------------------------------------------
	const int	fd	= ::open(pszUtf8Path, nFlags, 0666);
	if (fd < 0)
	{
		return nullptr;
	}
	struct stat	st		= {};
	bool		bOk		= ::fstat(fd, &st) == 0 && !S_ISDIR(st.st_mode);
	// ロックに対応していないファイルシステムでは、ロックせずに使う
	bOk = bOk && (::flock(fd, (bWrite ? LOCK_EX : LOCK_SH) | LOCK_NB) == 0 || errno != EWOULDBLOCK);
	bOk = bOk && (*pszMode != 'w' || ::ftruncate(fd, 0) == 0);
	FILE*		fp		= bOk ? ::fdopen(fd, pszMode) : nullptr;
	if (!fp)
	{
		::close(fd);
	}
	return fp;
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
	static_assert(sizeof(off_t) == sizeof(int64_t));
	return ::fseeko(fp, nOffset, nOrigin) == 0;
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
	return ::ftello(fp);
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
	return std::fflush(fp) == 0 && ::fsync(::fileno(fp)) == 0;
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
		const CSjisTable&	table	= GetSjisTable();
		std::string			strOut;
		strOut.reserve(static_cast<size_t>(nLen));
		int	i	= 0;
		while (i < nLen)
		{
			// 1文字のコードを決めて変換する。不正なバイトは1バイトずつ U+FFFD にする
			const unsigned char	c		= static_cast<unsigned char>(p[i++]);
			int					nCode	= -1;
			if (IsSjisSingle(c))
			{
				nCode = c;
			}
			else if (IsSjisLead(c) && i < nLen && IsSjisTrail(static_cast<unsigned char>(p[i])))
			{
				nCode = (c << 8) | static_cast<unsigned char>(p[i++]);
			}
			const bool	bValid	= nCode == 0 || (nCode > 0 && table.m_awcUnicode[nCode] != 0);
			AppendUtf8(strOut, bValid ? static_cast<char32_t>(table.m_awcUnicode[nCode]) : REPLACEMENT_CHAR);
		}
		return CHsString(strOut.data(), static_cast<int>(strOut.size()));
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
		const CSjisTable&	table	= GetSjisTable();
		std::string			strOut;
		strOut.reserve(static_cast<size_t>(nLen));
		bool	bLossy	= false;
		int		i		= 0;
		while (i < nLen)
		{
			const char32_t	wc		= NextUtf8(p, nLen, i);
			const uint16_t	wSjis	= wc < CODE_COUNT ? table.m_awSjis[wc] : uint16_t(0);
			if (wSjis == 0 && wc != 0)
			{
				// U+FFFF を超える文字は UTF-16 で2つになるので、Windows では '?' も2つになる
				strOut += wc < CODE_COUNT ? "?" : "??";
				bLossy = true;
				continue;
			}
			if (wSjis > 0xFF)
			{
				strOut += static_cast<char>(wSjis >> 8);
			}
			strOut += static_cast<char>(wSjis & 0xFF);
		}
		if (pbLossy)
		{
			*pbLossy = bLossy;
		}
		return CHsString(strOut.data(), static_cast<int>(strOut.size()));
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
// [備考]	Linux では '\' もファイル名に使える文字なので、区切りにならない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
char HsPlatformPathSeparator()
{
	return '/';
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
	struct stat	st	= {};
	return IsValidPath(pszUtf8Path) && ::lstat(pszUtf8Path, &st) == 0;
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
	return IsValidPath(pszUtf8Path) && IsReplaceable(pszUtf8Path) && ::unlink(pszUtf8Path) == 0;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPlatformIsLink
// [機能]	ほかの場所を指すリンクかを調べる
// [引数]	pszUtf8Path	: パス(UTF-8)
// [戻値]	true:リンク、false:リンクでないか、ない
// [備考]	シンボリックリンク
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsPlatformIsLink(const char* pszUtf8Path)
{
	struct stat	info	= {};
	return IsValidPath(pszUtf8Path) && ::lstat(pszUtf8Path, &info) == 0 && S_ISLNK(info.st_mode);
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
	return IsValidPath(pszUtf8From) && IsValidPath(pszUtf8To)
		&& (!HsPlatformFileExists(pszUtf8To) || IsReplaceable(pszUtf8To)) && ::rename(pszUtf8From, pszUtf8To) == 0;
}
