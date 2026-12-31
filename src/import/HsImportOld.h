#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ取込み）
//	ファイル名	:	HsImportOld.h
//	目的		:	旧プラグインと同じ結果にするための、行の読み方、文字列、日時、TMDイメージの組立て。
//					旧版は Shift_JIS のバイト列のまま処理するので、ここの文字列も Shift_JIS。import の中だけで使う
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include "import/HsImport.h"
#include "import/HsImportCommon.h"
#include "import/HsTmdImage.h"
#include "lib/HsMeas/HsScaleData.h"
#include "lib/HsMeas/HsTmdFormat.h"
#include "lib/base/HsArray.h"
#include "lib/base/HsFile.h"
#include "lib/base/HsString.h"

inline constexpr int64_t	HS_IMPORT_CHANNEL_MAX	= 10000;			// 列数の上限。行数との掛け算で確保が膨らむ
inline constexpr int64_t	HS_IMPORT_DATA_MAX		= 1 << 30;			// データ部の上限(byte)

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	旧版の fgets による行の読込み(テキストモード)。CRLF は LF になり、Ctrl-Z 以降は読まない
// [備考]	SetUtf8(true) のときは、BOM を除き、行を Shift_JIS に直して返す
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsImportLineReader
{
public:
	bool		Open(const char* pszUtf8Path);							// ファイルを開く
	void		OpenMemory(const uint8_t* pData, int64_t nSize);		// pData は読み終わるまで保つこと
	void		SetUtf8(bool bUtf8)		{ m_bUtf8 = bUtf8;		}		// 内容を UTF-8 とする。開き直しても変わらない

	//	旧版の ReadString(CHsString&)。改行で終わらない最後の行は読まない
	bool		ReadTextLine(CHsString& strLine);
	//	旧版の ReadString()。改行で終わらない最後の行も読む
	bool		ReadRawLine(CHsString& strLine);

	int64_t		GetPos() const			{ return m_nPos;				}	// 読んだ byte 数
	int64_t		GetSize() const			{ return m_nSize;				}	// 全体の大きさ(byte)
	bool		HasError() const		{ return m_file.HasError();		}	// 読込みの失敗があれば true
	// 形式が合わないときの結果。読めなかったのなら ReadError、それ以外は Unsupported
	EHsImportResult	GetReject() const
	{
		return HasError() ? EHsImportResult::ReadError : EHsImportResult::Unsupported;
	}

private:
	bool		Read(CHsString& strLine, int64_t nMax, bool& bEof);	// nMax byte までの1行を読む
	int			Peek();												// 次の1byte。終わりは -1
	void		Reset();											// 読込みの状態の初期化

	CHsFile			m_file;					// 読込み中のファイル
	CHsByteArray	m_abBuf;				// ファイルの読込みのバッファ
	CHsByteArray	m_abLine;				// 組立て中の行
	const uint8_t*	m_pData		= nullptr;	// 読む内容。バッファか、OpenMemory の指定
	int64_t			m_nDataLen	= 0;		// m_pData の有効な byte 数
	int64_t			m_nDataPos	= 0;		// m_pData の次に読む位置
	int64_t			m_nPos		= 0;		// 読んだ byte 数
	int64_t			m_nSize		= 0;		// 全体の大きさ(byte)
	bool			m_bEnd		= false;	// true:読み終わり
	bool			m_bUtf8		= false;	// true:内容は UTF-8
};

//	ファイルを UTF-8 として読むか。BOM があるか、先頭の 1MiB が ASCII 以外を含み UTF-8 として正しければ true
bool			HsImportDetectUtf8(const char* pszUtf8Path);

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	旧版の ReadItem。1行を区切りごとに取り出す
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsImportItems
{
public:
	bool		Set(const CHsString& strLine);		// 対象の行を設定する
	int64_t		Read(const char* pszDelim);			// 戻値は項目の長さ。行の残りがなければ -1 で、項目は前のまま
	void		SkipQuote();						// 項目の先頭の '"' を1つ飛ばす
	const char*	Item() const		{ return m_pItem;	}		// 現在の項目
	const char*	Next() const		{ return m_pNext;	}		// 残り。なければ nullptr

private:
	CHsByteArray	m_abLine;				// 行の写し。区切りは '\0' に置き換わる
	char*			m_pItem		= nullptr;	// 現在の項目の先頭
	char*			m_pNext		= nullptr;	// 残りの先頭。なければ nullptr
};

// 旧版は _MBCS で作られ、区切りの検索は全角文字の2byte目に一致しない('[' と "ー" など)
//	項目の取出し(旧版の GetField)。範囲外は空
CHsString		HsImportGetField(const CHsString& str, const char* pszDelim, int nField);
CHsString		HsImportGetField(const CHsString& str, char cDelim, int nField);
//	項目の個数。空文字列でも 1
int				HsImportGetFieldCount(const CHsString& str, const char* pszDelim);
int				HsImportGetFieldCount(const CHsString& str, char cDelim);
//	大文字小文字を区別しない比較(旧版の _mbsicmp)で一致するか
bool			HsImportEqualNoCase(const CHsString& a, const CHsString& b);

//	UTF-8の定数を Shift_JIS にする
CHsString		HsImportSjis(const char* pszUtf8);
//	固定長の欄へ Shift_JIS の文字列を入れる(旧版の SetString)。長ければ byte で切り、末尾は 0
void			HsImportPutSjis(char* pField, int nSize, const CHsString& str);
//	固定長の欄の文字列を Shift_JIS のまま取り出す
CHsString		HsImportRawField(const char* pField, int nSize);
//	旧版の CHsString::Replace(文字列)。置換した直後の1文字は、次の一致の先頭にならない
void			HsImportReplace(CHsString& str, const CHsString& strOld, const CHsString& strNew);
//	旧版の実数から整数への変換(64bitに切り捨てて下位を使う)
int32_t			HsImportFtol(double dValue);

//	日本時間の日時を 1970/01/01 からの秒にする(旧版の mktime)。範囲外は -1
int32_t			HsImportMkTime(int nYear, int nMonth, int nDay, int nHour, int nMin, int nSec);
//	秒を日本時間の "YYYY/MM/DD-hh:mm:ss" にする。負なら空(旧版の localtime は失敗する)
CHsString		HsImportTimeText(int32_t nTime);

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	出力するTMDイメージと、1ステップの作業領域(旧版の DT)
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsImportStepData
{
public:
	//	ヘッダーとチャンネル情報を置き、nBufSteps ステップ分の 0 の作業領域を作る。
	//	周波数が 0 以下、チャンネルなし、未知の型、接点の不足は Corrupt(旧版は異常終了する)
	EHsImportResult	Create(CHsTmdImage& image, const HSS_TMD_HEADER& header, const CHsArray<HSS_TMD_DATAINFO>& aCh,
						int nBufSteps);

	int			GetDataType(int64_t nCh) const		{ return m_aScale[Clamp(nCh)].GetDataType();	}	// チャンネルのデータ型
	uint32_t	GetStepSize() const					{ return static_cast<uint32_t>(m_nStepSize);	}	// 1ステップの大きさ(byte)
	uint32_t	GetStepNum() const					{ return m_nSteps;								}	// 追加したステップ数

	//	工学値を型に合わせて書く(旧版の SetData)
	void		SetValue(int64_t nCh, int nStep, double dValue);
	//	チャンネルの位置へ、型に関係なくそのまま書く。後ろのチャンネルへはみ出すのも旧版と同じ
	void		SetRaw(int64_t nCh, int nStep, const void* pData, int nBytes);

	//	作業領域の nStep をデータの末尾へ nCount 回加える
	EHsImportResult	Append(CHsTmdImage& image, int nStep, int64_t nCount = 1);

private:
	int64_t		Clamp(int64_t nCh) const			{ return (nCh >= 0 && nCh < m_aScale.GetSize()) ? nCh : m_aScale.GetSize() - 1;	}	// 範囲外は最後のチャンネル

	CHsScaleDataArray	m_aScale;			// チャンネルごとの換算
	CHsByteArray		m_abBuf;			// 作業領域
	int64_t				m_nStepSize	= 0;	// 1ステップの大きさ(byte)
	uint32_t			m_nSteps	= 0;	// 追加したステップ数
};

// 1行(items に設定済み)の残りを nChannels の項目に分け、作業領域のステップ 0 に書く。pfnTime は時刻の欄の読み方
void			HsImportPutRow(CHsImportItems& items, CHsImportStepData& step, int nChannels,
					int32_t (*pfnTime)(const char*));
// データを読み終えた後の、読込みの誤りの確認、ヘッダーの確定、最後の進捗の通知。戻値は取込みの結果
EHsImportResult	HsImportFinish(const CHsImportLineReader& reader, const CHsImportStepData& step, HSS_TMD_HEADER& header,
					CHsTmdImage& image, CHsImportProgress& progress);
