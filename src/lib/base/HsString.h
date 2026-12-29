#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsString.h
//	目的		:	文字列クラス。中身はUTF-8で、位置と長さはすべてバイト単位
//	作成		:	2026/12/22	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdarg>
#include <string>

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsStringクラスの宣言。UTF-8 の文字列。位置と長さはすべてバイト単位
// [備考]	中身は std::string。const char* へ暗黙に変換できる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsString
{
public:
	CHsString() = default;
	CHsString(const char* psz);						// nullptr は空文字列
	CHsString(const char* pData, int nLength);		// 固定長の欄の読込み用。途中の '\0' も保持する
	explicit CHsString(char ch, int nRepeat = 1);	// 同じ文字を nRepeat 個並べる

	CHsString&		operator=(const char* psz);
	CHsString&		operator=(char ch);
	CHsString&		operator+=(const CHsString& str);
	CHsString&		operator+=(const char* psz);
	CHsString&		operator+=(char ch);

	//	基本属性と文字アクセス
	int				GetLength() const						{ return static_cast<int>(m_str.size());	}
	bool			IsEmpty() const							{ return m_str.empty();						}
	void			Empty()									{ m_str.clear();							}
	char			GetAt(int nIndex) const;	// 範囲外は '\0'
	void			SetAt(int nIndex, char ch);	// 範囲外は何もしない
	char			operator[](int nIndex) const			{ return GetAt(nIndex);						}
	const char*		GetData() const							{ return m_str.c_str();						}
	operator		const char*() const						{ return m_str.c_str();						}

	//	比較
	int				Compare(const char* psz) const;			// 戻値は -1、0、1
	int				CompareNoCase(const char* psz) const;	// 大文字小文字を同一視するのはASCIIだけ

	//	部分文字列。負の文字数は0とみなす
	CHsString		Mid(int nFirst) const;
	CHsString		Mid(int nFirst, int nCount) const;
	CHsString		Left(int nCount) const;
	CHsString		Right(int nCount) const;

	//	検索。なければ -1
	int				Find(char ch, int nStart = 0) const;
	int				Find(const char* psz, int nStart = 0) const;
	int				ReverseFind(char ch) const;
	int				FindOneOf(const char* pszCharSet) const;

	//	変換
	void			MakeUpper();
	void			MakeLower();
	int				Replace(const char* pszOld, const char* pszNew);	// 戻値は置換回数
	int				Replace(char chOld, char chNew);
	int				Remove(char ch);									// 戻値は削除した数
	int				Insert(int nIndex, const char* psz);				// 戻値は挿入後の長さ
	int				Insert(int nIndex, char ch);
	int				Delete(int nIndex, int nCount = 1);					// 戻値は削除した数

	//	空白・タブ・改行と全角空白を取り除く
	void			TrimLeft();
	void			TrimRight();
	void			Trim();
	//	指定した文字を取り除く。指定できるのはASCII文字だけ
	void			TrimLeft(const char* pszTargets);
	void			TrimRight(const char* pszTargets);
	void			Trim(const char* pszTargets);

	//	書式化。失敗したら false を返し、内容は変えない
	bool			Format(const char* pszFormat, ...);
	bool			AppendFormat(const char* pszFormat, ...);

	//	数値への変換。変換できなければ 0
	int				Int() const;
	double			Double() const;
	float			Float() const;

	//	区切りで分けた項目。区切りが文字列の場合は、その全体で1つの区切り。
	//	空の項目も1つと数える。範囲外は空文字。個数は空文字列でも1
	CHsString		GetField(char cDelim, int nFieldNum, bool bSkipEmpty = false) const;
	CHsString		GetField(const char* pszDelim, int nFieldNum, bool bSkipEmpty = false) const;
	int				GetFieldCount(char cDelim, bool bSkipEmpty = false) const;
	int				GetFieldCount(const char* pszDelim, bool bSkipEmpty = false) const;

private:
	CHsString		FieldImpl(const char* pDelim, int nDelimLen, int nFieldNum, bool bSkipEmpty) const;	// GetField の本体
	int				FieldCountImpl(const char* pDelim, int nDelimLen, bool bSkipEmpty) const;			// GetFieldCount の本体
	bool			FormatImpl(bool bAppend, const char* pszFormat, va_list args);						// Format と AppendFormat の本体

	std::string		m_str;	// 文字列の本体
};

//	const char* との混在があいまいにならないように、左右の組合せをすべて用意する
bool		operator==(const CHsString& a, const CHsString& b);
inline bool operator==(const CHsString& a, const char* b)		{ return a.Compare(b) == 0;			}
inline bool operator==(const char* a, const CHsString& b)		{ return b.Compare(a) == 0;			}
inline bool operator!=(const CHsString& a, const CHsString& b)	{ return !(a == b);					}
inline bool operator!=(const CHsString& a, const char* b)		{ return !(a == b);					}
inline bool operator!=(const char* a, const CHsString& b)		{ return !(a == b);					}
bool		operator< (const CHsString& a, const CHsString& b);
inline bool operator< (const CHsString& a, const char* b)		{ return a.Compare(b) < 0;			}
inline bool operator< (const char* a, const CHsString& b)		{ return b.Compare(a) > 0;			}
inline bool operator> (const CHsString& a, const CHsString& b)	{ return b < a;						}
inline bool operator> (const CHsString& a, const char* b)		{ return a.Compare(b) > 0;			}
inline bool operator> (const char* a, const CHsString& b)		{ return b.Compare(a) < 0;			}
inline bool operator<=(const CHsString& a, const CHsString& b)	{ return !(b < a);					}
inline bool operator<=(const CHsString& a, const char* b)		{ return !(a > b);					}
inline bool operator<=(const char* a, const CHsString& b)		{ return !(a > b);					}
inline bool operator>=(const CHsString& a, const CHsString& b)	{ return !(a < b);					}
inline bool operator>=(const CHsString& a, const char* b)		{ return !(a < b);					}
inline bool operator>=(const char* a, const CHsString& b)		{ return !(a < b);					}

// 連結
CHsString	operator+(const CHsString& a, const CHsString& b);
CHsString	operator+(const CHsString& a, const char* b);
CHsString	operator+(const char* a, const CHsString& b);
CHsString	operator+(const CHsString& a, char b);
CHsString	operator+(char a, const CHsString& b);
