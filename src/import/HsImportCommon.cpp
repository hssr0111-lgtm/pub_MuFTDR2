//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ取込み）
//	ファイル名	:	HsImportCommon.cpp
//	目的		:	取込みの各形式が共用するもの
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "import/HsImportCommon.h"

#include <algorithm>
#include <cfloat>
#include <cstdlib>
#include <cstring>
#include <limits>

#include "lib/base/HsConv.h"

namespace
{
	constexpr int64_t	TEXT_BUF_SIZE	= 64 * 1024;		// テキストの読込みのバッファの大きさ(byte)
	constexpr int64_t	TEXT_LINE_MAX	= 1024 * 1024;		// これより長い行はテキストとして扱わない
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsImportDouble
// [機能]	文字列の先頭を実数にする
// [引数]	str	: 文字列
// [戻値]	変換した値。数値でなければ 0
// [備考]	旧版(VC6)の strtod と同じく、"inf" "nan" "0x.." は数値とみなさない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
double HsImportDouble(const CHsString& str)
{
	const char*	p	= str.GetData();
	while (*p == ' ' || (*p >= '\t' && *p <= '\r'))
	{
		++p;
	}
	const char*	pNum	= (*p == '+' || *p == '-') ? p + 1 : p;
	if ((*pNum != '.' && (*pNum < '0' || *pNum > '9')) || (*pNum == '0' && (pNum[1] == 'x' || pNum[1] == 'X')))
	{
		return 0.0;
	}
	return std::strtod(p, nullptr);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsImportFloat
// [機能]	double を float にする
// [引数]	dValue	: 値
// [戻値]	変換した値。float の範囲外は符号の付いた無限大
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
float HsImportFloat(double dValue)
{
	if (dValue > FLT_MAX)
	{
		return std::numeric_limits<float>::infinity();
	}
	if (dValue < -FLT_MAX)
	{
		return -std::numeric_limits<float>::infinity();
	}
	return static_cast<float>(dValue);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsImportTrim
// [機能]	前後の空白とタブを除く。旧版が除くのはこの2つだけ
// [引数]	str	: 文字列
// [戻値]	除いた後の文字列
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString HsImportTrim(const CHsString& str)
{
	CHsString	strRet	= str;
	strRet.Trim(" \t");
	return strRet;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsImportMakeupData
// [機能]	データ名、タグ、単位の前後を除き、タグに使えない文字を '_' にする(旧版の MakeupData)
// [引数]	info	: 整えるチャンネル情報
// [戻値]	なし
// [備考]	空のタグは "DATA" にする
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void HsImportMakeupData(HSS_TMD_DATAINFO& info)
{
	// 欄の取出しと前後の除去-----------------------------------------------------------------------
	const CHsString	strDataName	= HsImportTrim(CHsTmdImage::GetField(info.szDataName, sizeof(info.szDataName)));
	const CHsString	strUnit		= HsImportTrim(CHsTmdImage::GetField(info.szUnit, sizeof(info.szUnit)));
	CHsString		strTag		= HsImportTrim(CHsTmdImage::GetField(info.szTagName, sizeof(info.szTagName)));
	// タグに使えない文字の置換え-------------------------------------------------------------------
	for (const char* p = " .,?@&#$!\\\"'~|-+*/^()%="; *p != '\0'; ++p)
	{
		strTag.Replace(*p, '_');
	}
	if (strTag.IsEmpty())
	{
		strTag = "DATA";
	}
	// 欄へ戻す-------------------------------------------------------------------------------------
	CHsTmdImage::PutField(info.szDataName, sizeof(info.szDataName), strDataName);
	CHsTmdImage::PutField(info.szTagName, sizeof(info.szTagName), strTag);
	CHsTmdImage::PutField(info.szUnit, sizeof(info.szUnit), strUnit);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsImportProgress::CHsImportProgress
// [機能]	進捗の通知の間隔を決める
// [引数]	pProgress	: 通知先。nullptr なら通知しない
//			nTotal		: 全体の量
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsImportProgress::CHsImportProgress(IHsProgress* pProgress, int64_t nTotal)
	: m_pProgress(pProgress)
	, m_nTotal(nTotal)
	, m_nInterval(std::max<int64_t>(1, nTotal / 200))
{
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsImportProgress::Notify
// [機能]	前の通知から間隔以上進んだか、完了したときに進捗を通知する
// [引数]	nDone	: 済んだ量
// [戻値]	true:続行、false:中止
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsImportProgress::Notify(int64_t nDone)
{
	if (!m_pProgress || (nDone < m_nNext && nDone < m_nTotal))
	{
		return true;
	}
	m_nNext = nDone + m_nInterval;
	return m_pProgress->OnProgress(nDone, m_nTotal);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsImportIsUtf8
// [機能]	cfg の内容が UTF-8 かを調べる
// [引数]	abText	: ファイルの内容
// [戻値]	true:ASCII以外の文字があり、全体が UTF-8 として正しい、false:それ以外(Shift_JIS として扱う)
// [備考]	設定ファイル(ini)の判定(CHsProfile)と同じ
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsImportIsUtf8(const CHsByteArray& abText)
{
	const uint8_t*	p		= abText.GetData();
	const int64_t	nSize	= abText.GetSize();
	return std::any_of(p, p + nSize, [](uint8_t c) { return c >= 0x80; })
		&& CHsConv::IsValidUtf8(reinterpret_cast<const char*>(p), static_cast<int>(nSize));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsImportUtf8ToSjis
// [機能]	UTF-8 の文字列を、似た文字への置換えをしてから Shift_JIS にする
// [引数]	pszUtf8	: UTF-8 の文字列
// [戻値]	Shift_JIS の文字列
// [備考]	² は 2、³ は 3、µ(U+00B5)は μ(U+03BC)。ほかの Shift_JIS にない文字は '?' になる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString HsImportUtf8ToSjis(const char* pszUtf8)
{
	// 置き換える文字の1byte目がなければ、写しを作らない
	if (!std::strchr(pszUtf8, '\xC2'))
	{
		return CHsConv::Utf8ToSjis(pszUtf8);
	}
	CHsString	str	= pszUtf8;
	str.Replace("\xC2\xB2", "2");
	str.Replace("\xC2\xB3", "3");
	str.Replace("\xC2\xB5", "\xCE\xBC");
	return CHsConv::Utf8ToSjis(str);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsImportTextReader::Open
// [機能]	ファイルを開き、読込みの状態を初期化する
// [引数]	pszUtf8Path	: ファイルのパス(UTF-8)
// [戻値]	true:成功、false:開けないか、バッファが確保できない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsImportTextReader::Open(const char* pszUtf8Path)
{
	if (!m_file.OpenRead(pszUtf8Path) || !m_abBuf.SetSize(TEXT_BUF_SIZE))
	{
		return false;
	}
	m_nSize		= m_file.GetSize();
	m_nBufLen	= 0;
	m_nBufPos	= 0;
	m_nPos		= 0;
	m_bUtf8		= false;
	m_bEnd		= false;
	m_nTail		= 0;
	m_eResult	= EHsImportResult::Ok;
	return m_nSize >= 0;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsImportTextReader::OpenCfg
// [機能]	cfg を開き、文字コードを内容で見分ける
// [引数]	pszUtf8Path	: ファイルのパス(UTF-8)
// [戻値]	true:成功、false:開けないか、バッファが確保できない
// [備考]	大きすぎるファイルは調べずに、Shift_JIS として読む
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsImportTextReader::OpenCfg(const char* pszUtf8Path)
{
	constexpr int64_t	CHECK_MAX	= 4 * 1024 * 1024;
	CHsByteArray		abText;
	CHsFile				file;
	const bool			bUtf8		= file.OpenRead(pszUtf8Path) && file.GetSize() > 0 && file.GetSize() <= CHECK_MAX
		&& abText.SetSize(file.GetSize()) && file.Read(abText.GetData(), abText.GetSize()) == abText.GetSize()
		&& HsImportIsUtf8(abText);
	if (!Open(pszUtf8Path))
	{
		return false;
	}
	m_bUtf8 = bUtf8;
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsImportTextReader::MakeLine
// [機能]	組み立てた行を UTF-8 の文字列にする
// [引数]	nLen	: 行の byte 数
// [戻値]	行の文字列。UTF-8 の BOM は除く
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString CHsImportTextReader::MakeLine(int64_t nLen) const
{
	const char*	p	= reinterpret_cast<const char*>(m_abLine.GetData());
	if (m_bUtf8 && nLen >= 3 && std::memcmp(p, "\xEF\xBB\xBF", 3) == 0)
	{
		p		+= 3;
		nLen	-= 3;
	}
	if (nLen <= 0)
	{
		return CHsString();
	}
	return m_bUtf8 ? CHsString(p, static_cast<int>(nLen)) : CHsConv::SjisToUtf8(p, static_cast<int>(nLen));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsImportTextReader::ReadLine
// [機能]	改行で終わる1行を読み、UTF-8 にする
// [引数]	strLine	: 行の出力先。改行と直前の CR は除き、'\0' があればそこまで
// [戻値]	true:1行を読んだ、false:終わりか失敗
// [備考]	Ctrl-Z 以降は読まない。改行のない最後の行は返さず、長さを m_nTail に残す。
//			長すぎる行とメモリ不足は、GetResult で分かる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsImportTextReader::ReadLine(CHsString& strLine)
{
	int64_t	nLen	= 0;
	while (!m_bEnd)
	{
		// バッファが尽きたら次を読む---------------------------------------------------------------
		if (m_nBufPos >= m_nBufLen)
		{
			m_nBufLen	= m_file.Read(m_abBuf.GetData(), m_abBuf.GetSize());
			m_nBufPos	= 0;
			if (m_nBufLen <= 0)
			{
				break;
			}
		}
		// 次の1byte。Ctrl-Z は終わり---------------------------------------------------------------
		const uint8_t	c	= m_abBuf[m_nBufPos++];
		++m_nPos;
		if (c == 0x1A)
		{
			break;
		}
		// 改行で1行が完成する----------------------------------------------------------------------
		if (c == '\n')
		{
			const char*	p	= reinterpret_cast<const char*>(m_abLine.GetData());
			if (nLen > 0 && p[nLen - 1] == '\r')
			{
				--nLen;
			}
			const void*	pNul	= nLen > 0 ? std::memchr(p, '\0', static_cast<size_t>(nLen)) : nullptr;
			if (pNul)
			{
				nLen = static_cast<const char*>(pNul) - p;
			}
			strLine = MakeLine(nLen);
			return true;
		}
		// 行のバッファに足す。長すぎる行とメモリ不足は、途中までの行を返さずに失敗とする-----------
		if (nLen >= TEXT_LINE_MAX)
		{
			m_eResult = EHsImportResult::Corrupt;
		}
		else if (nLen >= m_abLine.GetSize() && !m_abLine.SetSize(nLen * 2 + 256))
		{
			m_eResult = EHsImportResult::NoMemory;
		}
		if (m_eResult != EHsImportResult::Ok)
		{
			nLen = 0;
			break;
		}
		m_abLine[nLen++] = c;
	}
	// 読み終わり-----------------------------------------------------------------------------------
	m_bEnd	= true;
	m_nTail	= nLen;
	return false;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsImportTextReader::ReadLineOrTail
// [機能]	ReadLine に加えて、改行で終わらない最後の行も返す
// [引数]	strLine	: 行の出力先(UTF-8)
// [戻値]	true:1行を読んだ、false:終わりか失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsImportTextReader::ReadLineOrTail(CHsString& strLine)
{
	if (ReadLine(strLine))
	{
		return true;
	}
	// 残った最後の行-------------------------------------------------------------------------------
	if (m_nTail <= 0 || HasError())
	{
		return false;
	}
	const char*	p		= reinterpret_cast<const char*>(m_abLine.GetData());
	const void*	pNul	= std::memchr(p, '\0', static_cast<size_t>(m_nTail));
	const int64_t	nLen	= pNul ? static_cast<const char*>(pNul) - p : m_nTail;
	m_nTail	= 0;
	strLine	= MakeLine(nLen);
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsImportTextReader::GetResult
// [機能]	ここまでの読込みの結果を返す
// [引数]	なし
// [戻値]	Ok:失敗なし、ReadError:読込みの失敗、Corrupt:行が長すぎる、NoMemory:メモリ不足
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsImportResult CHsImportTextReader::GetResult() const
{
	return m_file.HasError() ? EHsImportResult::ReadError : m_eResult;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsImportInt
// [機能]	文字列の先頭を整数にする
// [引数]	psz	: 文字列
// [戻値]	変換した値。数字がなければ 0。32bit を超えた分は捨てる
// [備考]	旧版(VC6)の atoi と同じ
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int32_t HsImportInt(const char* psz)
{
	while (*psz == ' ' || (*psz >= '\t' && *psz <= '\r'))
	{
		++psz;
	}
	const bool	bMinus	= *psz == '-';
	if (*psz == '-' || *psz == '+')
	{
		++psz;
	}
	uint32_t	n	= 0;
	for (; *psz >= '0' && *psz <= '9'; ++psz)
	{
		n = n * 10u + static_cast<uint32_t>(*psz - '0');
	}
	return static_cast<int32_t>(bMinus ? 0u - n : n);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsImportSplit
// [機能]	区切り文字で項目に分ける
// [引数]	strLine	: 分ける行
//			cDelim	: 区切り文字
//			aField	: 項目の出力先。前の内容は消す
// [戻値]	なし
// [備考]	空の項目も数えるので、空の行は1項目
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void HsImportSplit(const CHsString& strLine, char cDelim, CHsArray<CHsString>& aField)
{
	aField.SetSize(0);
	const char*	p	= strLine.GetData();
	for (const char* pDelim; (pDelim = std::strchr(p, cDelim)) != nullptr; p = pDelim + 1)
	{
		aField.Add(CHsString(p, static_cast<int>(pDelim - p)));
	}
	aField.Add(CHsString(p));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsImportNewHeader
// [機能]	マジックだけを入れた、他が 0 の TMD のヘッダーを作る
// [引数]	なし
// [戻値]	ヘッダー
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
HSS_TMD_HEADER HsImportNewHeader()
{
	HSS_TMD_HEADER	header	= {};
	std::memcpy(header.szMagic, HS_TMD_MAGIC_MK1, sizeof(HS_TMD_MAGIC_MK1));
	return header;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsImportSetCh
// [機能]	チャンネル情報を 0 にしてから、型と範囲を設定する
// [引数]	info		: 設定先
//			nDataType	: データ型の番号(HS_TMD_TYPE_～)
//			fSlope		: 換算の傾き
//			fMin		: 表示の下限。fZero にも入れる
//			fMax		: 表示の上限。fFull にも入れる
//			nDigit		: 小数点以下の桁数(cDigit)
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void HsImportSetCh(HSS_TMD_DATAINFO& info, int nDataType, float fSlope, float fMin, float fMax, int nDigit)
{
	info			= {};
	info.cDataType	= static_cast<int8_t>(nDataType);
	info.fSlope		= fSlope;
	info.fMin		= info.fZero = fMin;
	info.fMax		= info.fFull = fMax;
	info.cDigit		= static_cast<int8_t>(nDigit);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsImportMatch
// [機能]	ワイルドカードと文字列を照合する
// [引数]	pszPattern	: '*'(0文字以上)と '?'(1文字)を使えるパターン
//			psz			: 調べる文字列
// [戻値]	true:一致
// [備考]	大文字小文字は区別しない(ASCII)
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsImportMatch(const char* pszPattern, const char* psz)
{
	const auto	Upper	= [](char c) { return c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c; };
	const char*	pStar	= nullptr;		// 直前の '*' の次
	const char*	pBack	= nullptr;		// '*' に含めた所の次
	while (*psz != '\0')
	{
		if (*pszPattern == '*')
		{
			pStar	= ++pszPattern;
			pBack	= psz;
		}
		else if (*pszPattern != '\0' && (*pszPattern == '?' || Upper(*pszPattern) == Upper(*psz)))
		{
			++pszPattern;
			++psz;
		}
		else if (pStar)
		{
			pszPattern	= pStar;
			psz			= ++pBack;
		}
		else
		{
			return false;
		}
	}
	while (*pszPattern == '*')
	{
		++pszPattern;
	}
	return *pszPattern == '\0';
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsImportPutRaw
// [機能]	固定長の欄へ、文字列を byte 単位で写す(旧版の SetString)
// [引数]	pField	: 欄の先頭。あらかじめ 0 にしておく
//			nSize	: 欄の大きさ(byte)
//			pszSjis	: 写す文字列(Shift_JIS)
// [戻値]	なし
// [備考]	入りきらなければ nSize-1 byte で切る
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void HsImportPutRaw(char* pField, int nSize, const char* pszSjis)
{
	const size_t	nLen	= std::strlen(pszSjis);
	std::memcpy(pField, pszSjis, nLen < static_cast<size_t>(nSize) ? nLen + 1 : static_cast<size_t>(nSize - 1));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsImportWithExt
// [機能]	拡張子(最後の '.' の後ろ)を替えたパスを作る。拡張子がなければ付ける
// [引数]	pszPath	: 元のパス
//			pszExt	: 新しい拡張子('.' なし)
// [戻値]	作ったパス
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString HsImportWithExt(const char* pszPath, const char* pszExt)
{
	// ファイル名の中の '.' を後ろから探す----------------------------------------------------------
	const char*	pEnd	= pszPath + std::strlen(pszPath);
	for (const char* p = pEnd; p != pszPath && p[-1] != '/' && p[-1] != '\\'; --p)
	{
		if (p[-1] == '.')
		{
			pEnd = p - 1;
			break;
		}
	}
	return CHsString(pszPath, static_cast<int>(pEnd - pszPath)) + "." + pszExt;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsImportSameDir
// [機能]	指定のファイルと同じフォルダーのパスを作る
// [引数]	pszPath	: 基準のファイルのパス
//			pszName	: ファイル名
// [戻値]	作ったパス
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString HsImportSameDir(const char* pszPath, const char* pszName)
{
	const char*	pName	= pszPath;
	for (const char* p = pszPath; *p != '\0'; ++p)
	{
		if (*p == '/' || *p == '\\')
		{
			pName = p + 1;
		}
	}
	return CHsString(pszPath, static_cast<int>(pName - pszPath)) + pszName;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsImportFindExt
// [機能]	拡張子を替えたファイルを探す
// [引数]	pszPath	: 基準のファイルのパス
//			pszExt	: 拡張子('.' なし)
//			strPath	: 見つかったパスの出力先
// [戻値]	true:見つかった、false:どれもない(strPath は変えない)
// [備考]	拡張子は、指定のとおり、小文字、大文字の順に試す
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsImportFindExt(const char* pszPath, const char* pszExt, CHsString& strPath)
{
	CHsString	astrExt[3]	= { pszExt, pszExt, pszExt };
	astrExt[1].MakeLower();
	astrExt[2].MakeUpper();
	for (const CHsString& strExt : astrExt)
	{
		const CHsString	str	= HsImportWithExt(pszPath, strExt);
		CHsFile			file;
		if (file.OpenRead(str))
		{
			strPath = str;
			return true;
		}
	}
	return false;
}
