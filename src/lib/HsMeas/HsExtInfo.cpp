//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsExtInfo.cpp
//	目的		:	チャンネルの拡張情報(名前と値の組)と、そのバイト列
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "lib/HsMeas/HsExtInfo.h"

#include <cstring>

namespace
{
	constexpr int64_t	SIZE_LEN	= 4;	// 領域の大きさの欄 [byte]
	constexpr int64_t	ITEM_LEN	= 4;	// 項目の先頭の欄(型、名前の長さ、値の長さ) [byte]
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsExtInfo::IsValidName
// [機能]	名前が決まりに合うかを調べる
// [引数]	pszName	: 名前。nullptr 可
// [戻値]	true:英数字と _ の 1～31 文字
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsExtInfo::IsValidName(const char* pszName)
{
	if (!pszName)
	{
		return false;
	}
	int	n	= 0;
	for (; pszName[n] != '\0'; ++n)
	{
		const char	c	= pszName[n];
		if (n >= HS_EXT_NAME_MAX || !((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'))
		{
			return false;
		}
	}
	return n > 0;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsExtInfo::Find
// [機能]	名前の項目の番号を返す
// [引数]	pszName	: 名前(大文字小文字は区別しない)
// [戻値]	番号。なければ -1
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CHsExtInfo::Find(const char* pszName) const
{
	for (int i = 0; pszName && i < GetCount(); ++i)
	{
		if (m_aItem[i].strName.CompareNoCase(pszName) == 0)
		{
			return i;
		}
	}
	return -1;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsExtInfo::Set
// [機能]	項目を置き換えるか、末尾に加える
// [引数]	pszName	: 名前
//			nType	: 型
//			pValue	: 値のバイト列。nSize が 0 なら nullptr 可
//			nSize	: 値の大きさ [byte]
// [戻値]	true:成功、false:名前が決まりに合わないか、確保の失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsExtInfo::Set(const char* pszName, int nType, const void* pValue, int64_t nSize)
{
	if (!IsValidName(pszName))
	{
		return false;
	}
	SItem	item;
	item.strName	= pszName;
	item.ucType		= static_cast<uint8_t>(nType);
	if (!item.abValue.SetSize(nSize))
	{
		return false;
	}
	if (nSize > 0)
	{
		std::memcpy(item.abValue.GetData(), pValue, static_cast<size_t>(nSize));
	}
	const int	nIndex	= Find(pszName);
	if (nIndex < 0)
	{
		return m_aItem.Add(item) >= 0;
	}
	m_aItem[nIndex] = std::move(item);
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsExtInfo::SetReal
// [機能]	実数の値を設定する
// [引数]	pszName	: 名前
//			dValue	: 値
// [戻値]	true:成功
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsExtInfo::SetReal(const char* pszName, double dValue)
{
	return Set(pszName, HS_EXT_TYPE_REAL, &dValue, sizeof(dValue));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsExtInfo::SetInt
// [機能]	整数の値を設定する
// [引数]	pszName	: 名前
//			nValue	: 値
// [戻値]	true:成功
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsExtInfo::SetInt(const char* pszName, int64_t nValue)
{
	return Set(pszName, HS_EXT_TYPE_INT, &nValue, sizeof(nValue));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsExtInfo::SetText
// [機能]	文字列の値を設定する
// [引数]	pszName	: 名前
//			pszUtf8	: 値(UTF-8)。nullptr は空
// [戻値]	true:成功、false:長すぎる値、名前の誤り、確保の失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsExtInfo::SetText(const char* pszName, const char* pszUtf8)
{
	const size_t	nLength	= pszUtf8 ? std::strlen(pszUtf8) : 0;
	return nLength <= HS_EXT_TEXT_MAX && Set(pszName, HS_EXT_TYPE_TEXT, pszUtf8, static_cast<int64_t>(nLength));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsExtInfo::CopyItem
// [機能]	別の拡張情報の項目を、型と値のバイト列のまま写す
// [引数]	src		: 写し元
//			nIndex	: 写し元の番号
// [戻値]	true:成功、false:番号が範囲外か、確保の失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsExtInfo::CopyItem(const CHsExtInfo& src, int nIndex)
{
	if (nIndex < 0 || nIndex >= src.GetCount())
	{
		return false;
	}
	const SItem	item	= src.m_aItem[nIndex];		// src が自分でもよいように写しを持つ
	return Set(item.strName, item.ucType, item.abValue.GetData(), item.abValue.GetSize());
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsExtInfo::FindItem
// [機能]	名前と型の合う項目を返す
// [引数]	pszName	: 名前
//			nType	: 型
// [戻値]	項目。なければ nullptr
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
const CHsExtInfo::SItem* CHsExtInfo::FindItem(const char* pszName, int nType) const
{
	const int	nIndex	= Find(pszName);
	return nIndex >= 0 && m_aItem[nIndex].ucType == nType ? &m_aItem[nIndex] : nullptr;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsExtInfo::GetReal
// [機能]	数値を実数で読む
// [引数]	pszName	: 名前
//			dValue	: 値の出力先
// [戻値]	true:成功、false:名前がないか、数値でない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsExtInfo::GetReal(const char* pszName, double& dValue) const
{
	if (const SItem* pItem = FindItem(pszName, HS_EXT_TYPE_REAL))
	{
		std::memcpy(&dValue, pItem->abValue.GetData(), sizeof(dValue));
		return true;
	}
	int64_t	nValue	= 0;
	if (!GetInt(pszName, nValue))
	{
		return false;
	}
	dValue = static_cast<double>(nValue);
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsExtInfo::GetInt
// [機能]	整数の値を読む
// [引数]	pszName	: 名前
//			nValue	: 値の出力先
// [戻値]	true:成功、false:名前がないか、整数でない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsExtInfo::GetInt(const char* pszName, int64_t& nValue) const
{
	const SItem*	pItem	= FindItem(pszName, HS_EXT_TYPE_INT);
	if (!pItem)
	{
		return false;
	}
	std::memcpy(&nValue, pItem->abValue.GetData(), sizeof(nValue));
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsExtInfo::GetText
// [機能]	文字列の値を読む
// [引数]	pszName	: 名前
//			strValue	: 値(UTF-8)の出力先
// [戻値]	true:成功、false:名前がないか、文字列でない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsExtInfo::GetText(const char* pszName, CHsString& strValue) const
{
	const SItem*	pItem	= FindItem(pszName, HS_EXT_TYPE_TEXT);
	if (!pItem)
	{
		return false;
	}
	strValue = CHsString(reinterpret_cast<const char*>(pItem->abValue.GetData()), static_cast<int>(pItem->abValue.GetSize()));
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsExtInfo::Remove
// [機能]	名前の項目を削除する
// [引数]	pszName	: 名前
// [戻値]	true:削除した、false:なかった
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsExtInfo::Remove(const char* pszName)
{
	const int	nIndex	= Find(pszName);
	if (nIndex < 0)
	{
		return false;
	}
	m_aItem.RemoveAt(nIndex);
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsExtInfo::GetName
// [機能]	項目の名前を返す
// [引数]	nIndex	: 番号
// [戻値]	名前。範囲外は空
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString CHsExtInfo::GetName(int nIndex) const
{
	return nIndex >= 0 && nIndex < GetCount() ? m_aItem[nIndex].strName : CHsString();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsExtInfo::GetType
// [機能]	項目の型を返す
// [引数]	nIndex	: 番号
// [戻値]	型の番号。範囲外は -1
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CHsExtInfo::GetType(int nIndex) const
{
	return nIndex >= 0 && nIndex < GetCount() ? m_aItem[nIndex].ucType : -1;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsExtInfo::Encode
// [機能]	拡張情報の領域(バイト列)を作る
// [引数]	abRegion	: 出力先
//			nMax		: 領域の大きさの上限 [byte]
// [戻値]	true:成功、false:上限が 4 未満か、確保の失敗
// [備考]	入らない項目があれば、その項目から後ろを捨てる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsExtInfo::Encode(CHsByteArray& abRegion, int64_t nMax) const
{
	// 入る項目の数と、領域の大きさ-----------------------------------------------------------------
	int64_t	nSize	= SIZE_LEN;
	int		nCount	= 0;
	for (; nCount < GetCount(); ++nCount)
	{
		const SItem&	item	= m_aItem[nCount];
		const int64_t	nItem	= ITEM_LEN + item.strName.GetLength() + item.abValue.GetSize();
		if (nItem > nMax - nSize)
		{
			break;
		}
		nSize += nItem;
	}
	abRegion.RemoveAll();
	if (nMax < SIZE_LEN || !abRegion.SetSize(nSize))
	{
		return false;
	}
	// 書き出し-------------------------------------------------------------------------------------
	uint8_t*		p		= abRegion.GetData();
	const uint32_t	dwSize	= static_cast<uint32_t>(nSize);
	std::memcpy(p, &dwSize, sizeof(dwSize));
	p += SIZE_LEN;
	for (int i = 0; i < nCount; ++i)
	{
		const SItem&	item	= m_aItem[i];
		const int		nName	= item.strName.GetLength();
		const uint16_t	wValue	= static_cast<uint16_t>(item.abValue.GetSize());
		p[0]	= item.ucType;
		p[1]	= static_cast<uint8_t>(nName);
		std::memcpy(p + 2, &wValue, sizeof(wValue));
		std::memcpy(p + ITEM_LEN, item.strName.GetData(), static_cast<size_t>(nName));
		p += ITEM_LEN + nName;
		if (wValue > 0)
		{
			std::memcpy(p, item.abValue.GetData(), wValue);
		}
		p += wValue;
	}
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsExtInfo::Decode
// [機能]	拡張情報の領域を読む。前の内容は捨てる
// [引数]	pData	: 領域の先頭。nullptr 可
//			nSize	: 読んでよい大きさ [byte]。領域より後ろがあってもよい
// [戻値]	true:領域の全部が正しい、false:壊れている(読めた所までを持つ)
// [備考]	nSize より後ろは読まない。同じ名前が2つあれば、後の値にする
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsExtInfo::Decode(const uint8_t* pData, int64_t nSize)
{
	RemoveAll();
	if (!pData || nSize < SIZE_LEN)
	{
		return false;
	}
	uint32_t	dwRegion	= 0;
	std::memcpy(&dwRegion, pData, sizeof(dwRegion));
	if (dwRegion < SIZE_LEN)
	{
		return false;
	}
	// 項目を順に読む-------------------------------------------------------------------------------
	const int64_t	nEnd	= std::min<int64_t>(dwRegion, nSize);
	int64_t			nPos	= SIZE_LEN;
	while (nPos < nEnd)
	{
		if (nEnd - nPos < ITEM_LEN)
		{
			return false;
		}
		const int	nType	= pData[nPos];
		const int	nName	= pData[nPos + 1];
		uint16_t	wValue	= 0;
		std::memcpy(&wValue, pData + nPos + 2, sizeof(wValue));
		if (nName < 1 || nName > HS_EXT_NAME_MAX || nEnd - nPos - ITEM_LEN < nName + wValue)
		{
			return false;
		}
		// 型ごとの値の長さ
		if (((nType == HS_EXT_TYPE_REAL || nType == HS_EXT_TYPE_INT) && wValue != 8)
			|| (nType == HS_EXT_TYPE_TEXT && wValue > HS_EXT_TEXT_MAX))
		{
			return false;
		}
		const uint8_t*	pName	= pData + nPos + ITEM_LEN;
		char			szName[HS_EXT_NAME_MAX + 1]	= {};
		std::memcpy(szName, pName, static_cast<size_t>(nName));
		if (std::strlen(szName) != static_cast<size_t>(nName) || !Set(szName, nType, pName + nName, wValue))
		{
			return false;
		}
		nPos += ITEM_LEN + nName + wValue;
	}
	return static_cast<int64_t>(dwRegion) <= nSize;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsExtInfo::operator==
// [機能]	項目の並び、名前、型、値が全部同じかを調べる
// [引数]	other	: 比べる相手
// [戻値]	true:同じ
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsExtInfo::operator==(const CHsExtInfo& other) const
{
	if (GetCount() != other.GetCount())
	{
		return false;
	}
	for (int i = 0; i < GetCount(); ++i)
	{
		const SItem&	a	= m_aItem[i];
		const SItem&	b	= other.m_aItem[i];
		if (a.strName != b.strName || a.ucType != b.ucType || a.abValue.GetSize() != b.abValue.GetSize()
			|| !std::equal(a.abValue.GetData(), a.abValue.GetData() + a.abValue.GetSize(), b.abValue.GetData()))
		{
			return false;
		}
	}
	return true;
}
