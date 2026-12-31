#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsExtInfo.h
//	目的		:	チャンネルの拡張情報(名前と値の組)と、そのバイト列
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include "lib/base/HsArray.h"
#include "lib/base/HsString.h"

//---------------------------------------------------------------------------------------------------------------------
//	目的:	拡張情報の値の型と、大きさの上限
//---------------------------------------------------------------------------------------------------------------------
constexpr int		HS_EXT_TYPE_REAL	= 1;		// 実数(double)
constexpr int		HS_EXT_TYPE_INT		= 2;		// 整数(int64_t)
constexpr int		HS_EXT_TYPE_TEXT	= 3;		// 文字列(UTF-8)
constexpr int		HS_EXT_NAME_MAX		= 31;		// 名前の長さの上限
constexpr int		HS_EXT_TEXT_MAX		= 4095;		// 文字列の値の上限 [byte]
// 1チャンネルの領域の上限 [byte]。TMD_MK3 の wChannelSize(16の倍数で65,535まで)から、チャンネルの768を引いた値
constexpr int64_t	HS_EXT_REGION_MAX	= 65520 - 768;

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsExtInfoクラスの宣言、1チャンネルの拡張情報。名前は大文字小文字を区別せず、加えた順を保つ
// [備考]	知らない型の項目は、値のバイト列のまま持って、書き戻す。
//			バイト列(領域)は [uint32 領域の大きさ(この4byteを含む)][項目]…、項目は
//			[uint8 型][uint8 名前の長さ][uint16 値の長さ][名前][値]。リトルエンディアン
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsExtInfo
{
public:
	// 名前の決まり(英数字と _、1～31文字)に合うか
	static bool		IsValidName(const char* pszName);

	// 同じ名前があれば置き換え、なければ末尾に加える。名前が決まりに合わない、確保の失敗は false
	bool			SetReal(const char* pszName, double dValue);
	bool			SetInt(const char* pszName, int64_t nValue);
	bool			SetText(const char* pszName, const char* pszUtf8);		// 4,095byteを超える値も false
	// src の nIndex 番の項目を、型によらずそのまま写す
	bool			CopyItem(const CHsExtInfo& src, int nIndex);

	// 値を読む。名前がないか、型が違えば false(value は変えない)
	bool			GetReal(const char* pszName, double& dValue) const;		// 整数の値も実数で返す
	bool			GetInt(const char* pszName, int64_t& nValue) const;
	bool			GetText(const char* pszName, CHsString& strValue) const;

	bool			Remove(const char* pszName);							// なければ false
	void			RemoveAll()							{ m_aItem.RemoveAll();	}
	int				GetCount() const					{ return static_cast<int>(m_aItem.GetSize());	}
	bool			IsEmpty() const						{ return m_aItem.IsEmpty();	}
	int				Find(const char* pszName) const;						// 番号。なければ -1
	CHsString		GetName(int nIndex) const;								// 範囲外は空
	int				GetType(int nIndex) const;								// HS_EXT_TYPE_xxx か知らない型の番号。範囲外は -1

	// 領域を作る。nMax byte に入らない項目からは捨てる。項目がなければ大きさ 4。失敗は false
	bool			Encode(CHsByteArray& abRegion, int64_t nMax = HS_EXT_REGION_MAX) const;
	// 領域を読む。壊れていれば、読めた所までを持って false
	bool			Decode(const uint8_t* pData, int64_t nSize);

	bool			operator==(const CHsExtInfo& other) const;
	bool			operator!=(const CHsExtInfo& other) const		{ return !(*this == other);	}

private:
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	1つの項目
	//-----------------------------------------------------------------------------------------------------------------
	struct SItem
	{
		CHsString		strName;		// 名前
		uint8_t			ucType	= 0;	// 型
		CHsByteArray	abValue;		// 値のバイト列(領域の中の形のまま)
	};

	// 項目を置き換えるか、末尾に加える
	bool			Set(const char* pszName, int nType, const void* pValue, int64_t nSize);
	// 型が nType の項目。なければ nullptr
	const SItem*	FindItem(const char* pszName, int nType) const;

	CHsArray<SItem>	m_aItem;	// 項目。加えた順
};
