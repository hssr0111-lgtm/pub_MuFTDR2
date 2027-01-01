#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ取込み）
//	ファイル名	:	HsImportCommon.h
//	目的		:	取込みの各形式の読込みと、共用するもの。プラグインが使う
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include "import/HsImport.h"
#include "import/HsTmdImage.h"
#include "lib/base/HsArray.h"
#include "lib/base/HsFile.h"
#include "lib/base/HsString.h"
#include "lib/base/HsStringArray.h"

// 1形式の読込み。pszCfgDir は、データと同じフォルダーにcfgがないときに探すフォルダー(nullptr可)。
// Ok 以外では image の内容を使わない
using FuncHsImportRead = EHsImportResult (*)(const char* pszUtf8Path, CHsTmdImage& image, IHsProgress* pProgress,
	const char* pszCfgDir);

//	公開する各形式の読込み。HsReadNETCDF は NetCDF のライブラリ(hs_import_netcdf)にある
// 気象庁の強震観測データ(CSV)。HsReadJMAThreads は計算のスレッド数を指定する版(0 以下は自動)
EHsImportResult	HsReadJMA(const char* pszUtf8Path, CHsTmdImage& image, IHsProgress* pProgress, const char* pszCfgDir);
EHsImportResult	HsReadJMAThreads(const char* pszUtf8Path, CHsTmdImage& image, IHsProgress* pProgress,
	const char* pszCfgDir, int nThreads);
EHsImportResult	HsReadMF_TXT(const char* pszUtf8Path, CHsTmdImage& image, IHsProgress* pProgress, const char* pszCfgDir);
// 区切りテキストの共用の読込み。pszId は cfg の名前とヘッダーの装置名に使う。bReadUnmatched は、
// どの区分にも合わないときに、調べた最後の区分で読むか(false は Unsupported)
EHsImportResult	HsReadDelimText(const char* pszUtf8Path, CHsTmdImage& image, IHsProgress* pProgress,
	const char* pszCfgDir, const char* pszId, bool bReadUnmatched);
EHsImportResult	HsReadMSEED(const char* pszUtf8Path, CHsTmdImage& image, IHsProgress* pProgress, const char* pszCfgDir);
// HsReadMSEED の復号のスレッド数を指定する版(0 以下は自動)。試験と計測が使う
// pszTimeZone は開始日時を直す時間帯("local" "UTC" "+09:00")。nullptr は UTC のまま。
// bSparse が false なら、欠測の塊を省かない(試験と計測が、比べる相手に使う)
EHsImportResult	HsReadMSEEDThreads(const char* pszUtf8Path, CHsTmdImage& image, IHsProgress* pProgress,
	const char* pszCfgDir, int nThreads, const char* pszTimeZone = nullptr, bool bSparse = true);
EHsImportResult	HsReadNETCDF(const char* pszUtf8Path, CHsTmdImage& image, IHsProgress* pProgress, const char* pszCfgDir);
// HsReadNETCDF の並べ替えのスレッド数を指定する版(0 以下は自動)。試験と計測が使う
// pszTimeZone は開始日時を直す時間帯("local" "UTC" "+09:00")。nullptr はファイルの日時のまま
EHsImportResult	HsReadNETCDFThreads(const char* pszUtf8Path, CHsTmdImage& image, IHsProgress* pProgress,
	const char* pszCfgDir, int nThreads, const char* pszTimeZone = nullptr);

// 旧版(VC6)の strtod と同じく、"inf" "nan" "0x.." は数値とみなさない
double			HsImportDouble(const CHsString& str);
float			HsImportFloat(double dValue);			// float の範囲外は無限大
CHsString		HsImportTrim(const CHsString& str);		// 旧版の前後の除去は空白とタブだけ

// 旧版の MakeupData。データ名、タグ、単位の前後を除き、タグに使えない文字を '_' にする
void			HsImportMakeupData(HSS_TMD_DATAINFO& info);

// ワイルドカード('*' は0文字以上、'?' は1文字)との照合。大文字小文字は区別しない(ASCII)
bool			HsImportMatch(const char* pszPattern, const char* psz);

// 旧版(VC6)の atoi と同じく、32bitを超えた分は捨てる
int32_t			HsImportInt(const char* psz);

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsImportStrFloat
// [機能]	文字列を float にする(旧版の CHsString::Float)
// [引数]	str	: 文字列
// [戻値]	変換した値。数値でなければ 0
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
inline float	HsImportStrFloat(const CHsString& str)		{ return HsImportFloat(HsImportDouble(str)); }

// マジックだけを入れた、他が0のヘッダー
HSS_TMD_HEADER	HsImportNewHeader();
void			HsImportSetCh(HSS_TMD_DATAINFO& info, int nDataType, float fSlope, float fMin, float fMax, int nDigit);

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsImportPut
// [機能]	固定長の欄へ UTF-8 の文字列を入れる
// [引数]	szField	: 欄
//			pszUtf8	: 入れる文字列
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
template <int SIZE>
void			HsImportPut(char (&szField)[SIZE], const char* pszUtf8)		{ CHsTmdImage::PutField(szField, SIZE, pszUtf8); }

// 旧版の SetString と同じ byte 単位の写し(Shift_JIS)。入りきらなければ nSize-1 byte で切る。残りは 0 のまま
void			HsImportPutRaw(char* pField, int nSize, const char* pszSjis);

// 拡張子(最後の '.' の後ろ)を替えたパス。拡張子がなければ付ける
CHsString		HsImportWithExt(const char* pszPath, const char* pszExt);
// 同じフォルダーのパス
CHsString		HsImportSameDir(const char* pszPath, const char* pszName);
// 指定のとおり、小文字、大文字の順に探して strPath を置き換える。どれもなければ false
bool			HsImportFindExt(const char* pszPath, const char* pszExt, CHsString& strPath);

// cDelim で分ける。空の項目も数えるので、空の行は1項目
void			HsImportSplit(const CHsString& strLine, char cDelim, CHsArray<CHsString>& aField);

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsImportAt
// [機能]	配列の項目を取り出す
// [引数]	aField	: 項目の配列
//			nIndex	: 番号(0 から)
// [戻値]	項目。範囲外は空文字
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
inline CHsString	HsImportAt(const CHsArray<CHsString>& aField, int64_t nIndex)
{
	return nIndex >= 0 && nIndex < aField.GetSize() ? aField[nIndex] : CHsString();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	進捗の通知。多くても200回程度に間引く
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsImportProgress
{
public:
	CHsImportProgress(IHsProgress* pProgress, int64_t nTotal);
	bool		Notify(int64_t nDone);					// false は中止

private:
	IHsProgress*	m_pProgress;		// 通知先。nullptr なら通知しない
	int64_t			m_nTotal;			// 全体の量
	int64_t			m_nInterval;		// 通知の間隔
	int64_t			m_nNext		= 0;	// 次に通知する量
};

//	cfg の内容が UTF-8 かを調べる。ASCII だけなら false(Shift_JIS として読んでも同じ)
bool			HsImportIsUtf8(const CHsByteArray& abText);
//	UTF-8 を Shift_JIS にする。Shift_JIS にない ² ³ µ は、2 3 μ に置き換える(区切りテキストの cfg とデータ)
CHsString		HsImportUtf8ToSjis(const char* pszUtf8);

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	Shift_JIS のテキストを1行ずつ読み、UTF-8 にする。cfg は UTF-8 でもよい
// [備考]	旧版と同じく、改行で終わらない最後の行と Ctrl-Z 以降は読まない(最後の行は ReadLineOrTail で読める)
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsImportTextReader
{
public:
	bool		Open(const char* pszUtf8Path);			// ファイルを開く
	bool		OpenCfg(const char* pszUtf8Path);		// cfg を開く。UTF-8 か Shift_JIS かを内容で見分ける
	bool		ReadLine(CHsString& strLine);			// false は終わりか失敗
	// ReadLine に加えて、改行で終わらない最後の行も返す
	bool		ReadLineOrTail(CHsString& strLine);
	int64_t		GetPos() const			{ return m_nPos;				}	// 読んだ byte 数
	int64_t		GetSize() const			{ return m_nSize;				}	// ファイルの大きさ(byte)
	bool		HasError() const		{ return GetResult() != EHsImportResult::Ok;	}	// 途中で読めなくなっていれば true
	EHsImportResult	GetResult() const;						// ここまでの読込みの結果

private:
	CHsString		MakeLine(int64_t nLen) const;			// 組み立てた行を UTF-8 の文字列にする

	CHsFile			m_file;					// 読込み中のファイル
	CHsByteArray	m_abBuf;				// 読込みのバッファ
	CHsByteArray	m_abLine;				// 組立て中の行(ファイルの文字コードのまま)
	int64_t			m_nBufLen	= 0;		// バッファの有効な byte 数
	int64_t			m_nBufPos	= 0;		// バッファの次に読む位置
	int64_t			m_nPos		= 0;		// 読んだ byte 数
	int64_t			m_nSize		= 0;		// ファイルの大きさ(byte)
	bool			m_bUtf8		= false;	// true:UTF-8、false:Shift_JIS
	bool			m_bEnd		= false;	// true:読み終わり
	int64_t			m_nTail		= 0;		// 改行のない最後の行のbyte数
	EHsImportResult	m_eResult	= EHsImportResult::Ok;	// 行が長すぎるか、メモリ不足のときの結果
};
