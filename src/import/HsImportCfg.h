#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ取込み）
//	ファイル名	:	HsImportCfg.h
//	目的		:	取込みの cfg の共通処理。探す順、チャンネル定義の行の解釈。import の中だけで使う
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include "import/HsImport.h"
#include "lib/HsMeas/HsTmdFormat.h"
#include "lib/base/HsArray.h"
#include "lib/base/HsString.h"
#include "lib/base/HsStringArray.h"

//	データと同じフォルダー、pszCfgDir、pszCfgDir/plugins、pszCfgDir/plugin(旧版の名前) の順に
//	pszName を探す。pszCfgDir は nullptr 可
bool				HsImportFindCfgFile(const char* pszDataPath, const char* pszCfgDir, const char* pszName, CHsString& strPath);

//	cfg の内容が UTF-8 なら Shift_JIS にする。false はメモリ不足。
//	bReplace が true なら、Shift_JIS にない ² ³ µ を似た文字にする(HsImportUtf8ToSjis)
bool				HsImportCfgToSjis(CHsByteArray& abText, bool bReplace = false);

//	cfg の内容を Shift_JIS で読む。ファイルは UTF-8 でもよい。ファイルがなければ空で Ok。大きすぎるファイルは Corrupt
EHsImportResult		HsImportLoadCfg(const char* pszDataPath, const char* pszCfgDir, const char* pszName, CHsByteArray& abCfg,
						bool bReplace = false);

//---------------------------------------------------------------------------------------------------------------------
//	目的:	cfg のチャンネル定義の1行(旧版の CHsScaleData::Set)。文字列は Shift_JIS のまま
//---------------------------------------------------------------------------------------------------------------------
struct HSS_IMPORT_CFG_CH
{
	HSS_TMD_DATAINFO	info;			// チャンネル情報
	CHsString			strFunc;		// 数式。なければ空
};

// 項目数が合わなければ false。ch は配列へ入れた後の状態(データ名と単位の前後を除いたもの)
bool				HsImportParseCfgChannel(const CHsString& strLine, HSS_IMPORT_CFG_CH& ch);

// タグの一致する最初の位置。大文字小文字は区別せず、指定の前後の空白は除く。なければ -1
int64_t				HsImportFindCfgTag(const CHsArray<HSS_IMPORT_CFG_CH>& aCh, const CHsString& strTag);

//	すべてのチャンネル定義の行を読む(区分のない cfg)
EHsImportResult		HsImportLoadCfgChannels(const char* pszDataPath, const char* pszCfgDir, const char* pszName,
						CHsArray<HSS_IMPORT_CFG_CH>& aCh);

//	"キー=値,値,..." の行の値を、前後を除いて astr に加える。空の値は加えない
void				HsImportAddList(const CHsString& strLine, CHsStringArray& astr);
//	8bit の型(U8, S8)を 16bit にする
void				HsImportWidenType(HSS_TMD_DATAINFO& info);
//	欠測とみなす下限を型に合わせる。型が S16 と R32 のときだけ変える
void				HsImportSetMinLimit(HSS_TMD_DATAINFO& info);
