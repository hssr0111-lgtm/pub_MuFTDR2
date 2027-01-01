#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通）
//	ファイル名	:	HsTranslate.h
//	目的		:	画面と図の文を、言語ファイル(.po)の訳に置き換える
//	作成		:	2027/01/02	渡辺　裕朗
//	備考		:	見出しは日本語の文そのもの。訳がなければ日本語のまま使う
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include "lib/base/HsArray.h"
#include "lib/base/HsString.h"

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsTranslationクラスの宣言。1つの言語の訳
// [備考]	読んだ後は変わらないので、どのスレッドからも引ける
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsTranslation
{
public:
	//	UTF-8 の .po を読む。開けないか、形が正しくなければ false で、前の内容を残す
	bool			Load(const char* pszUtf8Path);
	//	メモリー上の .po を読む
	bool			Parse(const char* pData, int64_t nSize);
	void			Clear();

	//	訳。なければ nullptr。pszContext は msgctxt で、nullptr はなし
	const char*		Find(const char* psz, const char* pszContext = nullptr) const;
	//	先頭の見出し(msgid "")の項目の値。例: GetHeader("Language")。なければ空
	CHsString		GetHeader(const char* pszName) const;

	int64_t			GetCount() const				{ return m_aEntry.GetSize();	}
	//	見出し。msgctxt があれば「msgctxt、0x04、文」
	const CHsString&	GetKey(int64_t nIndex) const	{ return m_aEntry[nIndex].strKey;	}
	//	書式(%d など)の並びが日本語と違うので、使わない訳の見出し
	const CHsArray<CHsString>&	GetBadFormats() const	{ return m_astrBad;			}

private:
	// 1つの文
	struct SEntry
	{
		CHsString	strKey;		// 日本語の文。msgctxt があれば「msgctxt、0x04、文」
		CHsString	strText;	// 訳
	};

	CHsArray<SEntry>	m_aEntry;		// 見出しの順
	CHsArray<CHsString>	m_astrBad;
	CHsString			m_strHeader;	// 先頭の見出し
};

//	2つの文の書式の並びが同じか。同じでなければ、書式に渡す値と合わず、異常終了する
bool			HsSameFormat(const char* pszA, const char* pszB);

//	プログラムの全体で使う言語を読む。起動したとき、ほかのスレッドを始める前に1度だけ呼ぶ
bool			HsLoadLanguage(const char* pszUtf8Path);
//	日本語に戻す。前に HsTr で得た文は使えなくなる
void			HsClearLanguage();
//	訳した文。訳がなければ psz をそのまま返す
const char*		HsTr(const char* psz);
//	同じ日本語でも場所によって訳が違う文。pszContext は .po の msgctxt
const char*		HsTrIn(const char* pszContext, const char* psz);
