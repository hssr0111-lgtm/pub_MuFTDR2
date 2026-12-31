#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ取込み）
//	ファイル名	:	HsTextCfg.h
//	目的		:	区切りテキストの読込設定(MF_TXT.cfg の区分)を作る。先頭の読取り、内容の推定、区分の文字列、
//					cfg への差し込み。画面に依存しない。文字列は、指定のない限り UTF-8
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include "lib/base/HsArray.h"
#include "lib/base/HsString.h"
#include "lib/base/HsStringArray.h"

// 読込み(HsReadMF_TXT)と共用する処理=============================================================
//	ISO 8601 の日時(T、Z、時差、日付だけ)を「日付 時刻」の形にする。nShift は日本時間との差[秒]
void		HsTextNormalizeIso(CHsString& str, int32_t& nShift);
//	見出しの項目(Shift_JIS)の一致を調べる値
uint32_t	HsTextTagHash(const CHsStringArray& astrTag);
//	見出しのない区分の条件。1文字が1列で、D:日時 N:数値か空 S:何でもよい。行(Shift_JIS)が合えば true
bool		HsTextMatchPattern(const CHsString& strLine, const CHsString& strDelim, const CHsString& strPattern);

// 読込設定の作成=================================================================================
// 日時の形
enum class EHsTextTime
{
	None,		// 日時の列がない
	One,		// 日時が1列目
	Two,		// 日付と時刻が1、2列目
	Unix,		// UNIX 時刻(秒)
	Excel,		// Excel の日時の数値
};

// 列の扱い
enum class EHsTextColumn
{
	Value,		// データ
	Time,		// 日時(TIME)
	Joined,		// 日時の一部。列にしない
	NoHead,		// 見出しが空。読まない
};

// 列の注意(HsTextColumn::dwNote)
inline constexpr uint32_t	HS_TEXT_NOTE_TEXT		= 0x01;		// 数値ではない
inline constexpr uint32_t	HS_TEXT_NOTE_SOME_TEXT	= 0x02;		// 数値でない欄がある
inline constexpr uint32_t	HS_TEXT_NOTE_COMMA		= 0x04;		// 小数点がカンマ
inline constexpr uint32_t	HS_TEXT_NOTE_SAME_HEAD	= 0x08;		// ほかの列と同じ見出し
inline constexpr uint32_t	HS_TEXT_NOTE_NO_DEF		= 0x10;		// 見出しに ; // = があり、設定を書けない

// 利用者が直した欄(HsTextColumn::dwEdit)
inline constexpr uint32_t	HS_TEXT_EDIT_NAME		= 0x01;
inline constexpr uint32_t	HS_TEXT_EDIT_TAG		= 0x02;
inline constexpr uint32_t	HS_TEXT_EDIT_UNIT		= 0x04;
inline constexpr uint32_t	HS_TEXT_EDIT_TYPE		= 0x08;
inline constexpr uint32_t	HS_TEXT_EDIT_MIN		= 0x10;
inline constexpr uint32_t	HS_TEXT_EDIT_MAX		= 0x20;
inline constexpr uint32_t	HS_TEXT_EDIT_DIGIT		= 0x40;

// 1列の設定
struct HsTextColumn
{
	CHsString		strHead;							// 見出し(読込みが見出しとする文字列)
	CHsString		strName;							// 名称
	CHsString		strTag;								// TAG
	CHsString		strUnit;							// 単位
	int				nType		= 6;					// HS_TMD_TYPE_xxx
	double			dMin		= 0.0;					// 縦軸の下限
	double			dMax		= 100.0;				// 縦軸の上限
	int				nDigit		= -1;					// 小数の桁数。-1 は指定なし
	EHsTextColumn	eKind		= EHsTextColumn::Value;	// 列の扱い
	uint32_t		dwNote		= 0;					// HS_TEXT_NOTE_xxx
	uint32_t		dwEdit		= 0;					// HS_TEXT_EDIT_xxx
};

// 利用者が決めた条件。初めの値は、推定する
struct HsTextHint
{
	CHsString	strDelim;				// 区切り。空は推定
	int			nTagLine	= -1;		// 見出しの行。0 は見出しなし、-1 は推定
	int			nDataLine	= 0;		// データの始まる行。0 は推定
	int			nTime		= -1;		// EHsTextTime。-1 は推定
	CHsString	strDayDelim;			// 日付の区切り。空は推定
};

// 1区分の設定
struct HsTextCfg
{
	CHsString				strName;								// 区分の名前
	CHsString				strDelim	= ",";						// 列の区切り(タブは "\t")
	CHsString				strDayDelim	= "/";						// 日付の区切り
	int						nTagLine	= 1;						// 見出しの行。0 は見出しなし
	int						nDataLine	= 2;						// データの始まる行
	EHsTextTime				eTime		= EHsTextTime::One;			// 日時の形
	bool					bIso		= false;					// true:ISO 8601 の形を含む
	bool					bFixed		= false;					// true:周期を指定する
	int						nFreqType	= 3;						// 指定する周期の単位(MeasFreqType)
	double					dFreq		= 1.0;						// 指定する周期の点数
	bool					bNeedFixed	= false;					// true:自動では周期を求められないので、書き出す
	double					dAutoFreqHz	= 0.0;						// 推定した周波数[Hz]。0 は不明
	bool					bMissing	= true;						// true:空の欄を欠測にする
	bool					bQuoteSplit	= false;					// true:引用符の中の区切りで分けている
	bool					bBadTime	= false;					// true:データの先頭の行の日時が読めない
	CHsArray<HsTextColumn>	aCol;									// 列
};

// 先頭の読取りの結果
enum class EHsTextLoad
{
	Ok,				// 成功
	OpenError,		// 開けない
	Empty,			// 内容がない
	Binary,			// テキストではない
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsTextSampleクラスの宣言、ファイルの先頭の行
// [備考]	行は、読込みと同じ方法で読む(Shift_JIS)。行の番号は1から
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsTextSample
{
public:
	EHsTextLoad		Load(const char* pszUtf8Path);
	int				GetLines() const		{ return static_cast<int>(m_astrLine.GetSize());	}
	bool			IsUtf8() const			{ return m_bUtf8;									}
	// 行(Shift_JIS)。範囲外は空
	CHsString		GetRawLine(int nLine) const;
	// 行を区切りで分けた項目(UTF-8)
	void			Split(int nLine, const CHsString& strDelim, CHsArray<CHsString>& aField) const;

private:
	CHsStringArray	m_astrLine;					// 先頭の行(Shift_JIS)
	bool			m_bUtf8		= false;		// true:ファイルは UTF-8
};

//	内容を推定して cfg に入れる。名前と、利用者が直した列の欄(見出しが同じ列)は残す
void		HsTextGuess(const CHsTextSample& sample, const HsTextHint& hint, HsTextCfg& cfg);
//	ファイルの名前から、区分の名前を作る
CHsString	HsTextMakeName(const char* pszUtf8Path);
//	区分の文字列。行の区切りは '\n'
CHsString	HsTextMakeSection(const CHsTextSample& sample, const HsTextCfg& cfg);

// cfg への差し込み===============================================================================
enum class EHsTextEdit
{
	Ok,				// 成功
	Exists,			// 同じ名前の区分がある(bReplace が false)
	CannotReplace,	// ほかの区分に設定を引き継いでいるので、置き換えられない
	Unwritable,		// Shift_JIS の cfg に書けない文字がある
	BadFile,		// 今の cfg がテキストではない
	NoMemory,		// メモリ不足
};

//	今の内容 abOld に区分を加えた内容を abNew にする。ほかの byte は変えない。bExists はファイルがあるか
EHsTextEdit	HsTextEditCfg(const CHsByteArray& abOld, bool bExists, const CHsString& strSection, bool bReplace,
				CHsByteArray& abNew);
