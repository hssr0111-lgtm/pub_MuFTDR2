//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通）
//	ファイル名	:	HsTranslate.cpp
//	目的		:	画面と図の文を、言語ファイル(.po)の訳に置き換える
//	作成		:	2027/01/02	渡辺　裕朗
//	備考		:	複数形(msgid_plural)、確認前(fuzzy)、古い文(#~)の項目は使わない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "lib/base/HsTranslate.h"

#include <algorithm>
#include <cstring>

#include "lib/base/HsFile.h"

namespace
{
	constexpr int64_t	FILE_MAX	= 16 * 1024 * 1024;		// 読むファイルの大きさの上限
	constexpr char		CONTEXT_END	= '\x04';				// msgctxt と文の区切り

	CHsTranslation		s_language;		// 今の言語。空なら日本語

	// 読んでいる項目の、文字列をつなぐ先
	enum class EPart { None, Context, Id, Plural, Text, Skip };

	// 読んでいる項目
	struct SItem
	{
		CHsString	strContext;
		CHsString	strId;
		CHsString	strText;
		bool		bContext	= false;	// msgctxt がある
		bool		bText		= false;	// msgstr がある
		bool		bPlural		= false;	// msgid_plural がある
		bool		bFuzzy		= false;	// 確認前の印がある
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Quoted
	// [機能]	引用符で囲んだ文字列を読んで、後ろにつなぐ
	// [引数]	p		: 文字列の先頭
	//			pEnd	: 行の終わり
	//			str		: つなぐ先
	// [戻値]	true:成功、false:閉じていないか、後ろに余分な文字がある
	// [備考]	\n \t \r \" \\ を元の文字に戻す
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool Quoted(const char* p, const char* pEnd, CHsString& str)
	{
		if (p >= pEnd || *p != '"')
		{
			return false;
		}
		for (++p; p < pEnd && *p != '"'; ++p)
		{
			char	ch	= *p;
			if (ch == '\\')
			{
				if (++p >= pEnd)
				{
					return false;
				}
				ch = *p == 'n' ? '\n' : *p == 't' ? '\t' : *p == 'r' ? '\r' : *p;
				if (!std::strchr("ntr\"\\", *p))
				{
					return false;
				}
			}
			str += ch;
		}
		if (p >= pEnd)
		{
			return false;
		}
		for (++p; p < pEnd; ++p)
		{
			if (*p != ' ' && *p != '\t')
			{
				return false;
			}
		}
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	NextSpec
	// [機能]	書式の指定(%d など)を1つ進めて、値の受け渡しに関わる部分を取り出す
	// [引数]	p	: 文の中の位置。次の位置に進める
	// [戻値]	「* の数、長さの指定、変換の文字」。書式でない % は「?」。終わりなら空
	// [備考]	幅、桁、符号は訳で変えてよいので含めない。%% は値を使わないので飛ばす
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	CHsString NextSpec(const char*& p)
	{
		CHsString	str;
		while ((p = std::strchr(p, '%')) != nullptr)
		{
			++p;
			if (*p == '%')
			{
				++p;
				continue;
			}
			// 幅、桁、符号
			while (*p && std::strchr("-+ #0123456789.*", *p))
			{
				if (*p == '*')
				{
					str += '*';
				}
				++p;
			}
			// 長さの指定
			while (*p && std::strchr("hlLqjzt", *p))
			{
				str += *p++;
			}
			// 書式でない % (「100%点」など)は "?"
			if (!*p || !std::strchr("diouxXeEfFgGaAcsSpn", *p))
			{
				return "?";
			}
			str += *p++;
			return str;
		}
		p = "";
		return str;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsSameFormat
// [機能]	2つの文の、書式の指定の並びが同じかを調べる
// [引数]	pszA	: 文
//			pszB	: 比べる文
// [戻値]	true:同じ
// [備考]	並びの順も同じであること
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsSameFormat(const char* pszA, const char* pszB)
{
	// 値を使わず、%% もない文は、書式としては使われない。% を自由に書ける
	const auto	IsPlain	= [](const char* psz)
	{
		const bool	bEscape	= std::strstr(psz, "%%") != nullptr;
		CHsString	str;
		do
		{
			str = NextSpec(psz);
		} while (str == "?");
		return str.IsEmpty() && !bEscape;
	};
	if (IsPlain(pszA) && IsPlain(pszB))
	{
		return true;
	}
	for (;;)
	{
		const CHsString	strA	= NextSpec(pszA);
		const CHsString	strB	= NextSpec(pszB);
		if (strA != strB)
		{
			return false;
		}
		if (strA.IsEmpty())
		{
			return true;
		}
	}
}

// 空にする
void CHsTranslation::Clear()
{
	m_aEntry.RemoveAll();
	m_astrBad.RemoveAll();
	m_strHeader.Empty();
}

// ファイルを読む
bool CHsTranslation::Load(const char* pszUtf8Path)
{
	CHsFile			file;
	CHsArray<char>	aText;
	if (!file.OpenRead(pszUtf8Path))
	{
		return false;
	}
	const int64_t	nSize	= file.GetSize();
	return nSize >= 0 && nSize <= FILE_MAX && aText.SetSize(nSize) && file.Read(aText.GetData(), nSize) == nSize
		&& Parse(aText.GetData(), nSize);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsTranslation::Parse
// [機能]	.po の内容を読む
// [引数]	pData	: 内容。UTF-8。BOM は読み飛ばす
//			nSize	: バイト数
// [戻値]	true:成功、false:形が正しくない(前の内容を残す)
// [備考]	同じ見出しが2つあれば、先のものを使う
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsTranslation::Parse(const char* pData, int64_t nSize)
{
	CHsTranslation	work;
	SItem			item;
	EPart			ePart	= EPart::None;
	// 読み終えた項目を加える=======================================================================
	const auto		Commit	= [&]
	{
		bool	bOk	= true;
		if (item.bText && !item.bPlural && !item.bFuzzy && !item.strText.IsEmpty())
		{
			if (item.strId.IsEmpty() && !item.bContext)
			{
				work.m_strHeader = item.strText;
			}
			else
			{
				const CHsString	strKey	= item.bContext ? item.strContext + CONTEXT_END + item.strId : item.strId;
				bOk = HsSameFormat(item.strId, item.strText) ? work.m_aEntry.Add({ strKey, item.strText }) >= 0
					: work.m_astrBad.Add(strKey) >= 0;
			}
		}
		item	= SItem();
		ePart	= EPart::None;
		return bOk;
	};
	// 1行ずつ読む==================================================================================
	const char*			p		= pData;
	const char* const	pEnd	= pData + nSize;
	if (nSize >= 3 && std::memcmp(p, "\xEF\xBB\xBF", 3) == 0)
	{
		p += 3;
	}
	while (p < pEnd)
	{
		const char*	pNext	= static_cast<const char*>(std::memchr(p, '\n', static_cast<size_t>(pEnd - p)));
		const char*	pLast	= pNext ? pNext : pEnd;
		const char*	pTop	= p;
		p = pNext ? pNext + 1 : pEnd;
		while (pTop < pLast && (*pTop == ' ' || *pTop == '\t'))
		{
			++pTop;
		}
		while (pTop < pLast && (pLast[-1] == '\r' || pLast[-1] == ' ' || pLast[-1] == '\t'))
		{
			--pLast;
		}
		if (pTop == pLast)
		{
			continue;
		}
		// 次の項目の始まり。msgstr の後に来る
		const auto	Word	= [&](const char* psz)
		{
			const int64_t	n	= static_cast<int64_t>(std::strlen(psz));
			return pLast - pTop >= n && std::memcmp(pTop, psz, static_cast<size_t>(n)) == 0;
		};
		if (item.bText && (*pTop == '#' || Word("msgctxt ") || Word("msgid ")) && !Commit())
		{
			return false;
		}
		if (*pTop == '#')
		{
			if (Word("#,") && CHsString(pTop, static_cast<int>(pLast - pTop)).Find("fuzzy") >= 0)
			{
				item.bFuzzy = true;
			}
			continue;
		}
		if (*pTop != '"')
		{
			if (Word("msgctxt "))			{ ePart = EPart::Context;	item.bContext = true;	}
			else if (Word("msgid_plural "))	{ ePart = EPart::Plural;	item.bPlural = true;	}
			else if (Word("msgid "))		{ ePart = EPart::Id;		}
			else if (Word("msgstr["))		{ ePart = EPart::Skip;		item.bText = true;		}
			else if (Word("msgstr "))		{ ePart = EPart::Text;		item.bText = true;		}
			else							{ return false;				}
			pTop = static_cast<const char*>(std::memchr(pTop, '"', static_cast<size_t>(pLast - pTop)));
		}
		CHsString	strSkip;
		CHsString&	str	= ePart == EPart::Context ? item.strContext : ePart == EPart::Id ? item.strId
			: ePart == EPart::Text ? item.strText : strSkip;
		if (ePart == EPart::None || !pTop || !Quoted(pTop, pLast, str))
		{
			return false;
		}
	}
	if (!Commit())
	{
		return false;
	}
	std::stable_sort(work.m_aEntry.GetData(), work.m_aEntry.GetData() + work.m_aEntry.GetSize(),
		[](const SEntry& a, const SEntry& b) { return a.strKey < b.strKey; });
	*this = work;
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsTranslation::Find
// [機能]	訳を探す
// [引数]	psz			: 日本語の文
//			pszContext	: msgctxt。nullptr はなし
// [戻値]	訳。なければ nullptr
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
const char* CHsTranslation::Find(const char* psz, const char* pszContext) const
{
	if (m_aEntry.IsEmpty() || !psz || !*psz)
	{
		return nullptr;
	}
	CHsString	strKey;
	if (pszContext)
	{
		strKey	= CHsString(pszContext) + CONTEXT_END + psz;
		psz		= strKey;
	}
	const SEntry* const	pEnd	= m_aEntry.GetData() + m_aEntry.GetSize();
	const SEntry* const	pFound	= std::lower_bound(m_aEntry.GetData(), pEnd, psz,
		[](const SEntry& entry, const char* pszKey) { return std::strcmp(entry.strKey, pszKey) < 0; });
	return pFound != pEnd && std::strcmp(pFound->strKey, psz) == 0 ? pFound->strText.GetData() : nullptr;
}

// 先頭の見出しの、1つの項目の値
CHsString CHsTranslation::GetHeader(const char* pszName) const
{
	const CHsString	strName	= CHsString(pszName) + ":";
	for (int i = 0; i < m_strHeader.GetFieldCount('\n'); ++i)
	{
		const CHsString	strLine	= m_strHeader.GetField('\n', i);
		if (strLine.Left(strName.GetLength()) == strName)
		{
			CHsString	str	= strLine.Mid(strName.GetLength());
			str.Trim();
			return str;
		}
	}
	return CHsString();
}

// 全体で使う言語を読む
bool HsLoadLanguage(const char* pszUtf8Path)
{
	return s_language.Load(pszUtf8Path);
}

// 日本語に戻す
void HsClearLanguage()
{
	s_language.Clear();
}

// 訳した文
const char* HsTr(const char* psz)
{
	const char*	pszText	= s_language.Find(psz);
	return pszText ? pszText : psz;
}

// 場所によって訳が違う文。その場所の訳がなければ、共通の訳を使う
const char* HsTrIn(const char* pszContext, const char* psz)
{
	const char*	pszText	= s_language.Find(psz, pszContext);
	return pszText ? pszText : HsTr(psz);
}
