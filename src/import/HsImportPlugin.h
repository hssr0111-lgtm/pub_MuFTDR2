#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ取込み）
//	ファイル名	:	HsImportPlugin.h
//	目的		:	取込みのプラグイン(Windows は .dll、Linux は .so)と本体の境界。C や Rust からも使える形にする
//					プラグインは HsImportGetPlugin だけを公開する。C++ のクラスと例外は境界を越えさせない
//	作成		:	2026/12/28	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <stdint.h>

#ifdef _WIN32
#define HS_IMPORT_PLUGIN_EXPORT	__declspec(dllexport)
#else
#define HS_IMPORT_PLUGIN_EXPORT	__attribute__((visibility("default")))
#endif

#define HS_IMPORT_PLUGIN_ABI		4					// 境界の版。下の構造体や意味を変えたら増やす
#define HS_IMPORT_PLUGIN_ABI_MIN	1					// 本体が受け入れる一番古い版
#define HS_IMPORT_PLUGIN_ABI_GROUPS	2					// イメージがグループを持てる(HS_TMD_COMPRESS_GROUPS)版
#define HS_IMPORT_PLUGIN_ABI_SPARSE	3					// グループのイメージが疎な表(データ部の版2)を持てる版
#define HS_IMPORT_PLUGIN_ABI_EXT	4					// HsImportImage に拡張情報(pExt)がある版
#define HS_IMPORT_PLUGIN_ENTRY	"HsImportGetPlugin"		// 公開する関数の名前

#ifdef __cplusplus
extern "C" {
#endif

//---------------------------------------------------------------------------------------------------------------------
//	目的:	読込みの結果の番号。並びは EHsImportResult と同じ
//---------------------------------------------------------------------------------------------------------------------
enum
{
	HS_IMPORT_PLUGIN_OK				= 0,	// 成功
	HS_IMPORT_PLUGIN_OPEN_ERROR		= 1,	// ファイルが開けない
	HS_IMPORT_PLUGIN_UNSUPPORTED	= 2,	// この形式ではない。本体は次の形式を試す
	HS_IMPORT_PLUGIN_CORRUPT		= 3,	// 内容が壊れている。本体は次の形式を試す
	HS_IMPORT_PLUGIN_NO_MEMORY		= 4,	// メモリ不足
	HS_IMPORT_PLUGIN_CANCELED		= 5,	// 利用者による中止
	HS_IMPORT_PLUGIN_READ_ERROR		= 6		// 読込みの失敗
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	本体からプラグインに渡すもの。読込みの間だけ有効
//---------------------------------------------------------------------------------------------------------------------
typedef struct HsImportHost
{
	void*		pUser;														// pfnProgress にそのまま渡す値
	int32_t		(*pfnProgress)(void* pUser, int64_t nDone, int64_t nTotal);	// 進捗の通知。0 が返れば中止する
	const char*	pszCfgDir;													// cfg を探すフォルダー(UTF-8)。NULL もある
	// UTC で記録されたデータの日時を直す時間帯("local" "UTC" "+09:00")。NULL は UTC のまま。版2から
	const char*	pszTimeZone;
} HsImportHost;

//---------------------------------------------------------------------------------------------------------------------
//	目的:	読み込んだデータ。非圧縮の TMD ファイルと同じ並びで、文字列は Shift_JIS。
//			版2からは、データ部がグループごとの表のイメージ(nType が HS_TMD_COMPRESS_GROUPS)も返せる。
//			版1～3の構造体は pOwner まで。版4で後ろに拡張情報を足した。本体は呼ぶ前に全体を 0 にする
//---------------------------------------------------------------------------------------------------------------------
typedef struct HsImportImage
{
	const uint8_t*	pData;		// 先頭
	int64_t			nSize;		// 大きさ [byte]
	void*			pOwner;		// プラグインが解放に使う値。本体は触らない
	// 版4から。チャンネルの順に拡張情報の領域(HsExtInfo.h)を隙間なく並べたもの。なければ NULL と 0。
	// 解放は pfnFree でまとめて行う
	const uint8_t*	pExt;
	int64_t			nExt;		// pExt の大きさ [byte]
} HsImportImage;

//---------------------------------------------------------------------------------------------------------------------
//	目的:	プラグインの情報。文字列は UTF-8 で、プラグインが読み込まれている間は変わらないこと
//---------------------------------------------------------------------------------------------------------------------
typedef struct HsImportPlugin
{
	uint32_t	nAbi;			// 作ったときの HS_IMPORT_PLUGIN_ABI。必ず先頭に置く
	int32_t		nText;			// 0:バイナリ、1:テキスト
	const char*	pszId;			// 識別名。判定の順にも使う。空にしない
	const char*	pszName;		// ファイル選択に出す表示名
	const char*	pszWild;		// ';' 区切りのワイルドカード
	const char*	pszVersion;		// プラグインの版
	// 読込み。戻値は HS_IMPORT_PLUGIN_xxx。成功のときだけ pImage を設定する
	int32_t		(*pfnRead)(const char* pszUtf8Path, const HsImportHost* pHost, HsImportImage* pImage);
	// 成功した pfnRead の pImage を解放する。確保した側(プラグイン)で解放するため
	void		(*pfnFree)(HsImportImage* pImage);
} HsImportPlugin;

// 公開する関数の型
typedef const HsImportPlugin* (*FuncHsImportGetPlugin)(void);

#ifdef __cplusplus
}
#endif
