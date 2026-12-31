//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ取込み）
//	ファイル名	:	HsImportOld.cpp
//	目的		:	旧プラグインと同じ結果にするための共通処理
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "import/HsImportOld.h"

#include <algorithm>
#include <cfloat>
#include <cstring>

#include "lib/base/HsConv.h"

namespace
{
	constexpr int64_t	BUF_SIZE		= 64 * 1024;			// ファイルの読込みのバッファの大きさ(byte)
	constexpr int64_t	TEXT_LINE_MAX	= 64 * 1024 - 1;		// 旧版のバッファ。長い行はここで分かれる
	constexpr int64_t	RAW_LINE_MAX	= 1024 * 1024 - 1;		// ReadRawLine の1行の上限(byte)
	constexpr int64_t	STEP_PADDING	= 16;					// SetRaw が末尾を越える分
	constexpr int64_t	DETECT_SIZE		= 1024 * 1024;			// 文字コードを調べる先頭の大きさ(byte)

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	IsLead
	// [機能]	Shift_JIS の全角文字の1byte目かを調べる
	// [引数]	c	: 調べる byte
	// [戻値]	true:1byte目
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool IsLead(char c)
	{
		const uint8_t	u	= static_cast<uint8_t>(c);
		return (u >= 0x81 && u <= 0x9F) || (u >= 0xE0 && u <= 0xFC);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CharSize
	// [機能]	先頭の文字の byte 数を返す
	// [引数]	p	: Shift_JIS の文字列
	// [戻値]	2:全角文字、1:それ以外(2byte目がない場合を含む)
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int CharSize(const char* p)
	{
		return (IsLead(p[0]) && p[1] != '\0') ? 2 : 1;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FindDelim
	// [機能]	文字の境目だけを調べて区切りを探す
	// [引数]	p			: 検索する文字列(Shift_JIS)
	//			pszDelim	: 区切りの文字列
	// [戻値]	最初に見つかった位置。なければ nullptr(区切りが空の場合を含む)
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	const char* FindDelim(const char* p, const char* pszDelim)
	{
		const size_t	nLen	= std::strlen(pszDelim);
		for (; nLen > 0 && *p != '\0'; p += CharSize(p))
		{
			if (std::strncmp(p, pszDelim, nLen) == 0)
			{
				return p;
			}
		}
		return nullptr;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	LowerChar
	// [機能]	1文字を読み、英字は半角も全角も小文字にする
	// [引数]	p	: 読む位置。読んだ文字の次へ進める
	// [戻値]	文字コード。全角は2byteを上位、下位の順に詰めた値
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int LowerChar(const char*& p)
	{
		const int	nSize	= CharSize(p);
		int			c		= static_cast<uint8_t>(p[0]);
		if (nSize == 2)
		{
			c = (c << 8) | static_cast<uint8_t>(p[1]);
			if (c >= 0x8260 && c <= 0x8279)
			{
				c += 0x8281 - 0x8260;
			}
		}
		else if (c >= 'A' && c <= 'Z')
		{
			c += 'a' - 'A';
		}
		p += nSize;
		return c;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	DaysFromCivil
	// [機能]	年月日を 1970/01/01 からの日数にする
	// [引数]	nYear	: 年
	//			nMonth	: 月(1～12)
	//			nDay	: 日
	// [戻値]	日数
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int64_t DaysFromCivil(int64_t nYear, int64_t nMonth, int64_t nDay)
	{
		// 3月を年の始まりにして、400年の周期で数える-----------------------------------------------
		nYear -= nMonth <= 2 ? 1 : 0;
		const int64_t	nEra	= nYear / 400;
		const int64_t	nYoe	= nYear - nEra * 400;
		const int64_t	nDoy	= (153 * (nMonth + (nMonth > 2 ? -3 : 9)) + 2) / 5 + nDay - 1;
		return nEra * 146097 + nYoe * 365 + nYoe / 4 - nYoe / 100 + nDoy - 719468;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsImportLineReader::Open
// [機能]	ファイルを開いて、先頭から読めるようにする
// [引数]	pszUtf8Path	: ファイルのパス(UTF-8)
// [戻値]	true:成功、false:開けないか、バッファが確保できない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsImportLineReader::Open(const char* pszUtf8Path)
{
	m_file.Close();
	Reset();
	if (!m_file.OpenRead(pszUtf8Path) || !m_abBuf.SetSize(BUF_SIZE))
	{
		return false;
	}
	m_pData	= m_abBuf.GetData();
	m_nSize	= m_file.GetSize();
	return m_nSize >= 0;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsImportLineReader::OpenMemory
// [機能]	メモリ上の内容を、ファイルと同じように読めるようにする
// [引数]	pData	: 内容の先頭。読み終わるまで保つこと
//			nSize	: 大きさ(byte)
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsImportLineReader::OpenMemory(const uint8_t* pData, int64_t nSize)
{
	m_file.Close();
	Reset();
	m_pData		= pData;
	m_nDataLen	= nSize;
	m_nSize		= nSize;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsImportLineReader::Reset
// [機能]	読込みの状態を初期化する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsImportLineReader::Reset()
{
	m_pData		= nullptr;
	m_nDataLen	= 0;
	m_nDataPos	= 0;
	m_nPos		= 0;
	m_nSize		= 0;
	m_bEnd		= false;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsImportLineReader::Peek
// [機能]	次の1byteを、読み進めずに返す
// [引数]	なし
// [戻値]	次の byte。終わりと Ctrl-Z は -1
// [備考]	バッファが尽きていれば、ファイルから次を読む
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CHsImportLineReader::Peek()
{
	if (m_bEnd)
	{
		return -1;
	}
	// バッファの補充。メモリから読むときは、ここで終わり-------------------------------------------
	if (m_nDataPos >= m_nDataLen)
	{
		const int64_t	nRead	= m_file.IsOpen() ? m_file.Read(m_abBuf.GetData(), m_abBuf.GetSize()) : 0;
		if (nRead <= 0)
		{
			m_bEnd = true;
			return -1;
		}
		m_nDataLen	= nRead;
		m_nDataPos	= 0;
	}
	// Ctrl-Z は終わり------------------------------------------------------------------------------
	const uint8_t	c	= m_pData[m_nDataPos];
	if (c == 0x1A)
	{
		m_bEnd = true;
		return -1;
	}
	return c;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsImportLineReader::Read
// [機能]	改行か nMax byte までを、1行として読む
// [引数]	strLine	: 行の出力先(Shift_JIS)。改行は含まず、'\0' があればそこまで。UTF-8 の内容は直して返す
//			nMax	: 1行の上限(byte)
//			bEof	: 改行の前に終わりに達したら true
// [戻値]	true:1行を読んだ、false:読むものがないか、メモリ不足
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsImportLineReader::Read(CHsString& strLine, int64_t nMax, bool& bEof)
{
	int64_t	nLen	= 0;
	bool	bAny	= false;
	const bool	bTop	= m_nPos == 0;		// ファイルの先頭の行
	bEof = false;
	// 1byteずつ読む。CRLF は LF にする-------------------------------------------------------------
	while (nLen < nMax)
	{
		int	c	= Peek();
		if (c < 0)
		{
			bEof = true;
			break;
		}
		++m_nDataPos;
		++m_nPos;
		bAny = true;
		if (c == '\r' && Peek() == '\n')
		{
			++m_nDataPos;
			++m_nPos;
			c = '\n';
		}
		if (c == '\n')
		{
			break;
		}
		// 行のバッファに足す-----------------------------------------------------------------------
		if (nLen >= m_abLine.GetSize() && !m_abLine.SetSize(nLen * 2 + 256))
		{
			m_bEnd = true;
			return false;
		}
		m_abLine[nLen++] = static_cast<uint8_t>(c);
	}
	// 行の文字列を作る-----------------------------------------------------------------------------
	if (!bAny)
	{
		return false;
	}
	const char*	p		= reinterpret_cast<const char*>(m_abLine.GetData());
	const void*	pNul	= nLen > 0 ? std::memchr(p, '\0', static_cast<size_t>(nLen)) : nullptr;
	if (pNul)
	{
		nLen = static_cast<const char*>(pNul) - p;
	}
	if (m_bUtf8 && bTop && nLen >= 3 && std::memcmp(p, "\xEF\xBB\xBF", 3) == 0)
	{
		p		+= 3;
		nLen	-= 3;
	}
	strLine = nLen > 0 ? CHsString(p, static_cast<int>(nLen)) : CHsString();
	// ASCII だけの行は、変換しない
	if (m_bUtf8 && std::any_of(p, p + nLen, [](char c) { return static_cast<uint8_t>(c) >= 0x80; }))
	{
		strLine = HsImportUtf8ToSjis(strLine);
	}
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsImportLineReader::ReadTextLine
// [機能]	改行で終わる行を読む(旧版の ReadString(CHsString&))
// [引数]	strLine	: 行の出力先(Shift_JIS)
// [戻値]	true:成功、false:終わり。改行で終わらない最後の行は読まない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsImportLineReader::ReadTextLine(CHsString& strLine)
{
	bool	bEof	= false;
	strLine.Empty();
	return Read(strLine, TEXT_LINE_MAX, bEof) && !bEof;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsImportLineReader::ReadRawLine
// [機能]	改行で終わらない最後の行も含めて読む(旧版の ReadString())
// [引数]	strLine	: 行の出力先(Shift_JIS)
// [戻値]	true:成功、false:終わり
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsImportLineReader::ReadRawLine(CHsString& strLine)
{
	bool	bEof	= false;
	strLine.Empty();
	return Read(strLine, RAW_LINE_MAX, bEof);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsImportDetectUtf8
// [機能]	ファイルを UTF-8 として読むかを調べる
// [引数]	pszUtf8Path	: ファイルのパス(UTF-8)
// [戻値]	true:BOM があるか、先頭の 1MiB が ASCII 以外の文字を含み UTF-8 として正しい
// [備考]	1MiB より大きいファイルは、切れ目で途中になった文字を除いて調べる。読めなければ false。
//			半角カナだけの Shift_JIS とも取れる内容は false
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsImportDetectUtf8(const char* pszUtf8Path)
{
	CHsFile	file;
	if (!file.OpenRead(pszUtf8Path))
	{
		return false;
	}
	const int64_t	nSize	= file.GetSize();
	int64_t			nLen	= std::min(nSize, DETECT_SIZE);
	CHsByteArray	abTop;
	if (nLen <= 0 || !abTop.SetSize(nLen) || file.Read(abTop.GetData(), nLen) != nLen)
	{
		return false;
	}
	if (nLen >= 3 && std::memcmp(abTop.GetData(), "\xEF\xBB\xBF", 3) == 0)
	{
		return true;
	}
	// 切れ目で途中になった文字を除く---------------------------------------------------------------
	if (nSize > nLen)
	{
		int64_t	i	= nLen - 1;			// 最後の文字の先頭
		while (i > nLen - 4 && (abTop[i] & 0xC0) == 0x80)
		{
			--i;
		}
		const int	c		= abTop[i];
		const int	nChar	= c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
		if (i + nChar > nLen && !abTop.SetSize(i))
		{
			return false;
		}
	}
	if (!HsImportIsUtf8(abTop))
	{
		return false;
	}
	// 半角カナだけの Shift_JIS も、並びによっては UTF-8 として正しい。どちらとも取れるなら Shift_JIS にする。
	// ° ² µ μ Ω(1byte目が C2、CE、CF)だけなら、単位の記号とみて UTF-8 にする
	bool	bKana	= true;				// ASCII 以外が、すべて半角カナの範囲
	bool	bSymbol	= true;				// 1byte目が、記号とギリシャ文字だけ
	for (int64_t i = 0; bKana && i < abTop.GetSize(); ++i)
	{
		const uint8_t	c	= abTop[i];
		bKana	= c < 0x80 || (c >= 0xA1 && c <= 0xDF);
		bSymbol	= bSymbol && (c < 0xC0 || c == 0xC2 || c == 0xCE || c == 0xCF);
	}
	return !bKana || bSymbol;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsImportItems::Set
// [機能]	取り出す対象の行を写し、先頭に位置付ける
// [引数]	strLine	: 対象の行
// [戻値]	true:成功、false:メモリ不足
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsImportItems::Set(const CHsString& strLine)
{
	const int64_t	nLen	= strLine.GetLength();
	if (!m_abLine.SetSize(nLen + 1))
	{
		return false;
	}
	std::memcpy(m_abLine.GetData(), strLine.GetData(), static_cast<size_t>(nLen + 1));
	m_pItem	= m_pNext = reinterpret_cast<char*>(m_abLine.GetData());
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsImportItems::Read
// [機能]	次の項目を取り出す。区切りの位置は '\0' に置き換える
// [引数]	pszDelim	: 区切りの文字列
// [戻値]	項目の長さ(byte)。行の残りがなければ -1 で、項目は前のまま
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int64_t CHsImportItems::Read(const char* pszDelim)
{
	if (!m_pItem || !m_pNext || *m_pNext == '\0')
	{
		return -1;
	}
	// 次の区切りまでを1項目にする------------------------------------------------------------------
	m_pItem = m_pNext;
	char*	pPos	= const_cast<char*>(FindDelim(m_pItem, pszDelim));
	if (pPos)
	{
		m_pNext	= pPos + std::strlen(pszDelim);
		*pPos	= '\0';
		return pPos - m_pItem;
	}
	m_pNext = nullptr;
	return static_cast<int64_t>(std::strlen(m_pItem));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsImportItems::SkipQuote
// [機能]	項目の先頭の二重引用符を1つ飛ばす
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsImportItems::SkipQuote()
{
	if (m_pItem && *m_pItem == '"')
	{
		++m_pItem;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsImportGetField
// [機能]	区切りで分けた、指定の番号の項目を取り出す(旧版の GetField)
// [引数]	str			: 対象の文字列(Shift_JIS)
//			pszDelim	: 区切りの文字列
//			nField		: 項目の番号(0 から)
// [戻値]	項目。範囲外は空
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString HsImportGetField(const CHsString& str, const char* pszDelim, int nField)
{
	const char*		p		= str.GetData();
	const size_t	nDelim	= std::strlen(pszDelim);
	// 指定の番号まで区切りを進める-----------------------------------------------------------------
	for (; nField >= 0; --nField)
	{
		const char*	pNext	= FindDelim(p, pszDelim);
		if (nField == 0)
		{
			const int	nLen	= static_cast<int>(pNext ? static_cast<size_t>(pNext - p) : std::strlen(p));
			return str.Mid(static_cast<int>(p - str.GetData()), nLen);
		}
		if (!pNext)
		{
			break;
		}
		p = pNext + nDelim;
	}
	return CHsString();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsImportGetField
// [機能]	区切りが1文字の場合の項目の取出し
// [引数]	str		: 対象の文字列(Shift_JIS)
//			cDelim	: 区切りの文字
//			nField	: 項目の番号(0 から)
// [戻値]	項目。範囲外は空
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString HsImportGetField(const CHsString& str, char cDelim, int nField)
{
	const char	szDelim[2]	= { cDelim, '\0' };
	return HsImportGetField(str, szDelim, nField);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsImportGetFieldCount
// [機能]	項目の個数を数える
// [引数]	str			: 対象の文字列(Shift_JIS)
//			pszDelim	: 区切りの文字列
// [戻値]	個数。空文字列でも 1
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int HsImportGetFieldCount(const CHsString& str, const char* pszDelim)
{
	const size_t	nDelim	= std::strlen(pszDelim);
	int				nCount	= 1;
	for (const char* p = str.GetData(); (p = FindDelim(p, pszDelim)) != nullptr; p += nDelim)
	{
		++nCount;
	}
	return nCount;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsImportGetFieldCount
// [機能]	区切りが1文字の場合の項目の個数
// [引数]	str		: 対象の文字列(Shift_JIS)
//			cDelim	: 区切りの文字
// [戻値]	個数。空文字列でも 1
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int HsImportGetFieldCount(const CHsString& str, char cDelim)
{
	const char	szDelim[2]	= { cDelim, '\0' };
	return HsImportGetFieldCount(str, szDelim);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsImportEqualNoCase
// [機能]	大文字小文字を区別しない比較(旧版の _mbsicmp)で一致するかを調べる
// [引数]	a	: 文字列(Shift_JIS)
//			b	: 文字列(Shift_JIS)
// [戻値]	true:一致
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsImportEqualNoCase(const CHsString& a, const CHsString& b)
{
	const char*	pa	= a.GetData();
	const char*	pb	= b.GetData();
	while (*pa != '\0' && *pb != '\0')
	{
		if (LowerChar(pa) != LowerChar(pb))
		{
			return false;
		}
	}
	return *pa == *pb;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsImportSjis
// [機能]	UTF-8 の文字列を Shift_JIS にする。コード中の定数に使う
// [引数]	pszUtf8	: UTF-8 の文字列
// [戻値]	Shift_JIS の文字列
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString HsImportSjis(const char* pszUtf8)
{
	return CHsConv::Utf8ToSjis(pszUtf8);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsImportPutSjis
// [機能]	固定長の欄へ Shift_JIS の文字列を入れる(旧版の SetString)
// [引数]	pField	: 欄の先頭
//			nSize	: 欄の大きさ(byte)
//			str		: 入れる文字列(Shift_JIS)
// [戻値]	なし
// [備考]	欄を 0 にしてから写す。長ければ byte で切り、末尾は 0
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void HsImportPutSjis(char* pField, int nSize, const CHsString& str)
{
	std::memset(pField, 0, static_cast<size_t>(nSize));
	std::memcpy(pField, str.GetData(), static_cast<size_t>(std::min(str.GetLength(), nSize - 1)));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsImportRawField
// [機能]	固定長の欄の文字列を Shift_JIS のまま取り出す
// [引数]	pField	: 欄の先頭
//			nSize	: 欄の大きさ(byte)
// [戻値]	'\0' まで、なければ欄の全部の文字列
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString HsImportRawField(const char* pField, int nSize)
{
	const void*	pEnd	= std::memchr(pField, '\0', static_cast<size_t>(nSize));
	return CHsString(pField, pEnd ? static_cast<int>(static_cast<const char*>(pEnd) - pField) : nSize);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsImportReplace
// [機能]	文字列の置換(旧版の CHsString::Replace)
// [引数]	str		: 対象。置換の結果で書き換える
//			strOld	: 置換前の文字列
//			strNew	: 置換後の文字列
// [戻値]	なし
// [備考]	旧版と同じく、置換した直後の1文字は、次の一致の先頭にならない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void HsImportReplace(CHsString& str, const CHsString& strOld, const CHsString& strNew)
{
	// 置換の対象がなければ何もしない---------------------------------------------------------------
	const int	nLen	= str.GetLength();
	const int	nOld	= strOld.GetLength();
	if (nLen == 0 || nOld == 0 || str.Find(strOld.GetData()) < 0)
	{
		return;
	}
	// 一致した位置ごとに、その前の部分と置換後の文字列をつなぐ-------------------------------------
	const char*	p		= str.GetData();
	CHsString	strOut;
	int			nPos	= 0;
	for (int i = 0; i <= nLen - nOld; ++i)
	{
		if (std::memcmp(p + i, strOld.GetData(), static_cast<size_t>(nOld)) != 0)
		{
			continue;
		}
		strOut	+= str.Mid(nPos, i - nPos);
		strOut	+= strNew;
		i		+= nOld;
		nPos	= i;
	}
	strOut	+= str.Mid(nPos);
	str		= strOut;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsImportFtol
// [機能]	旧版の実数から整数への変換。64bit に切り捨てて下位の 32bit を使う
// [引数]	dValue	: 値
// [戻値]	変換した値
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int32_t HsImportFtol(double dValue)
{
	return HsFtolInt(dValue);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsImportMkTime
// [機能]	日本時間の日時を 1970/01/01 からの秒にする(旧版の mktime)
// [引数]	nYear	: 年
//			nMonth	: 月。範囲外は年に繰り上げ、繰り下げる
//			nDay	: 日。範囲外はそのまま日数に足す
//			nHour	: 時
//			nMin	: 分
//			nSec	: 秒
// [戻値]	秒。範囲外は -1
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int32_t HsImportMkTime(int nYear, int nMonth, int nDay, int nHour, int nMin, int nSec)
{
	// VC6 の mktime が扱う年は 1969～2039
	constexpr int64_t	YEAR_MIN	= 1969;
	constexpr int64_t	YEAR_MAX	= 2039;
	int64_t	y	= nYear;
	if (y < YEAR_MIN || y > YEAR_MAX)
	{
		return -1;
	}
	// 月を 0～11 にして年へ繰り込む----------------------------------------------------------------
	int64_t	m	= static_cast<int64_t>(nMonth) - 1;
	y	+= m / 12;
	m	%= 12;
	if (m < 0)
	{
		m += 12;
		--y;
	}
	if (y < YEAR_MIN || y > YEAR_MAX)
	{
		return -1;
	}
	// 日数から秒にして、日本時間の 9時間を引く-----------------------------------------------------
	const int64_t	nDays	= DaysFromCivil(y, m + 1, 1) + nDay - 1;
	const int64_t	nTime	= nDays * 86400 + static_cast<int64_t>(nHour) * 3600 + static_cast<int64_t>(nMin) * 60 + nSec
		- 9 * 3600;
	return (nTime >= 0 && nTime <= INT32_MAX) ? static_cast<int32_t>(nTime) : -1;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsImportTimeText
// [機能]	秒を日本時間の "YYYY/MM/DD-hh:mm:ss" にする
// [引数]	nTime	: 1970/01/01 からの秒
// [戻値]	文字列。負なら空(旧版の localtime は失敗する)
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString HsImportTimeText(int32_t nTime)
{
	CHsString	str;
	if (nTime < 0)
	{
		return str;
	}
	const int64_t	nLocal	= static_cast<int64_t>(nTime) + 9 * 3600;
	const int64_t	nDays	= nLocal / 86400;
	const int		nSec	= static_cast<int>(nLocal % 86400);
	// 日数から年月日へ
	const int64_t	z		= nDays + 719468;
	const int64_t	nEra	= z / 146097;
	const int64_t	nDoe	= z - nEra * 146097;
	const int64_t	nYoe	= (nDoe - nDoe / 1460 + nDoe / 36524 - nDoe / 146096) / 365;
	const int64_t	nDoy	= nDoe - (365 * nYoe + nYoe / 4 - nYoe / 100);
	const int64_t	mp		= (5 * nDoy + 2) / 153;
	const int		d		= static_cast<int>(nDoy - (153 * mp + 2) / 5 + 1);
	const int		m		= static_cast<int>(mp < 10 ? mp + 3 : mp - 9);
	const int		y		= static_cast<int>(nYoe + nEra * 400 + (m <= 2 ? 1 : 0));
	// 書式にする-----------------------------------------------------------------------------------
	str.Format("%04d/%02d/%02d-%02d:%02d:%02d", y, m, d, nSec / 3600, nSec / 60 % 60, nSec % 60);
	return str;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsImportStepData::Create
// [機能]	ヘッダーとチャンネル情報をイメージに置き、0 の作業領域を作る
// [引数]	image		: 出力するTMDイメージ
//			header		: ヘッダー
//			aCh			: チャンネル情報の配列
//			nBufSteps	: 作業領域のステップ数
// [戻値]	Ok:成功、Corrupt:周波数やチャンネル数、型、接点が不正、NoMemory:メモリ不足
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsImportResult CHsImportStepData::Create(CHsTmdImage& image, const HSS_TMD_HEADER& header,
	const CHsArray<HSS_TMD_DATAINFO>& aCh, int nBufSteps)
{
	// 条件チェック---------------------------------------------------------------------------------
	if (aCh.GetSize() < 1 || aCh.GetSize() > HS_IMPORT_CHANNEL_MAX || header.fSmpRate <= 0.0f)
	{
		return EHsImportResult::Corrupt;
	}
	if (!image.Create(header, aCh.GetSize()))
	{
		return EHsImportResult::NoMemory;
	}
	// チャンネル情報と換算の設定-------------------------------------------------------------------
	m_aScale.RemoveAll();
	for (int64_t i = 0; i < aCh.GetSize(); ++i)
	{
		image.SetChannel(i, aCh[i]);
		if (m_aScale.Add(CHsScaleData(aCh[i], false)) < 0)
		{
			return EHsImportResult::NoMemory;
		}
	}
	if (!m_aScale.MakeOffsetTable(m_nStepSize))
	{
		return EHsImportResult::Corrupt;
	}
	// 作業領域の確保-------------------------------------------------------------------------------
	m_nSteps = 0;
	m_abBuf.RemoveAll();
	return m_abBuf.SetSize(m_nStepSize * nBufSteps + STEP_PADDING) ? EHsImportResult::Ok : EHsImportResult::NoMemory;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsImportStepData::SetValue
// [機能]	工学値をチャンネルの型に合わせて作業領域に書く(旧版の SetData)
// [引数]	nCh		: チャンネル番号。範囲外は最後のチャンネル
//			nStep	: 作業領域のステップ
//			dValue	: 工学値
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsImportStepData::SetValue(int64_t nCh, int nStep, double dValue)
{
	m_aScale[Clamp(nCh)].SetValue(m_abBuf.GetData() + nStep * m_nStepSize, dValue);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsImportStepData::SetRaw
// [機能]	チャンネルの位置へ、型に関係なくそのまま書く
// [引数]	nCh		: チャンネル番号。範囲外は最後のチャンネル
//			nStep	: 作業領域のステップ
//			pData	: 書く内容
//			nBytes	: 大きさ(byte)
// [戻値]	なし
// [備考]	後ろのチャンネルへはみ出すのも旧版と同じ。作業領域の外へは書かない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsImportStepData::SetRaw(int64_t nCh, int nStep, const void* pData, int nBytes)
{
	const int64_t	nPos	= nStep * m_nStepSize + m_aScale[Clamp(nCh)].GetOffsetInStep();
	const int64_t	nCopy	= std::min<int64_t>(nBytes, m_abBuf.GetSize() - nPos);
	if (nCopy > 0)
	{
		std::memcpy(m_abBuf.GetData() + nPos, pData, static_cast<size_t>(nCopy));
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsImportStepData::Append
// [機能]	作業領域の1ステップを、データの末尾へ指定の回数加える
// [引数]	image	: 出力するTMDイメージ
//			nStep	: 作業領域のステップ
//			nCount	: 回数。0 以下なら何もしない
// [戻値]	Ok:成功、Corrupt:データ部の上限を超える、NoMemory:メモリ不足
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsImportResult CHsImportStepData::Append(CHsTmdImage& image, int nStep, int64_t nCount)
{
	if (nCount <= 0)
	{
		return EHsImportResult::Ok;
	}
	// 時刻の飛びで空きの行が膨らむ
	if (m_nStepSize <= 0 || nCount > (HS_IMPORT_DATA_MAX - m_nStepSize * m_nSteps) / m_nStepSize)
	{
		return EHsImportResult::Corrupt;
	}
	// 領域を足して写す-----------------------------------------------------------------------------
	uint8_t*	p	= image.AddData(m_nStepSize * nCount);
	if (!p)
	{
		return EHsImportResult::NoMemory;
	}
	for (int64_t i = 0; i < nCount; ++i)
	{
		std::memcpy(p + i * m_nStepSize, m_abBuf.GetData() + nStep * m_nStepSize, static_cast<size_t>(m_nStepSize));
	}
	m_nSteps += static_cast<uint32_t>(nCount);
	return EHsImportResult::Ok;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsImportPutRow
// [機能]	1行の項目を順に読み、作業領域のステップ 0 に書く(1行が1ステップの形式)
// [引数]	items		: 行を設定済みの項目の取出し。データでない先頭の項目は、呼ぶ側で読み飛ばす
//			step		: 書込み先
//			nChannels	: チャンネル数
//			pfnTime		: 時刻型の項目を秒にする関数
// [戻値]	なし
// [備考]	項目がない欄は、型が S16, R32, 時刻なら欠測の値にし、ほかは前の行の値が残る
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void HsImportPutRow(CHsImportItems& items, CHsImportStepData& step, int nChannels, int32_t (*pfnTime)(const char*))
{
	for (int i = 0; i < nChannels; ++i)
	{
		const int	nType	= step.GetDataType(i);
		if (items.Read(",") > 0)
		{
			if (nType == HS_TMD_TYPE_TIME)
			{
				const int32_t	t	= pfnTime(items.Item());
				step.SetRaw(i, 0, &t, sizeof(t));
			}
			else
			{
				step.SetValue(i, 0, HsImportDouble(items.Item()));
			}
		}
		else if (nType == HS_TMD_TYPE_S16)
		{
			step.SetValue(i, 0, -INT16_MAX);
		}
		else if (nType == HS_TMD_TYPE_R32)
		{
			step.SetValue(i, 0, -FLT_MAX);
		}
		else if (nType == HS_TMD_TYPE_TIME)
		{
			step.SetValue(i, 0, 0.0);
		}
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsImportFinish
// [機能]	データを読み終えた後に、ヘッダーを確定してイメージに置く(ステップ数を読み終えるまで決められない形式)
// [引数]	reader		: データを読んだファイル
//			step		: ステップの大きさと数を持つ作業領域
//			header		: ステップの大きさ、数、データの大きさを入れるヘッダー
//			image		: 出力するTMDイメージ
//			progress	: 進捗の通知
// [戻値]	Ok:成功、ReadError:読込みの失敗、Canceled:最後の通知で中止
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsImportResult HsImportFinish(const CHsImportLineReader& reader, const CHsImportStepData& step, HSS_TMD_HEADER& header,
	CHsTmdImage& image, CHsImportProgress& progress)
{
	if (reader.HasError())
	{
		return EHsImportResult::ReadError;
	}
	header.dwStepSize	= step.GetStepSize();
	header.dwStepNum	= step.GetStepNum();
	header.dwDataSize	= header.dwStepSize * header.dwStepNum;
	image.SetHeader(header);
	return progress.Notify(reader.GetSize()) ? EHsImportResult::Ok : EHsImportResult::Canceled;
}
