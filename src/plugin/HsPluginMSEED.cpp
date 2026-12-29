//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（取込みのプラグイン）
//	ファイル名	:	HsPluginMSEED.cpp
//	目的		:	地震波形 miniSEED 2 の取込みのプラグイン
//	作成		:	2026/12/28	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "HsPluginCommon.h"
#include "import/HsImportCommon.h"

namespace
{
	// 開始日時を直す時間帯を受け取って読む
	EHsImportResult ReadZone(const char* pszUtf8Path, CHsTmdImage& image, IHsProgress* pProgress, const char* pszCfgDir,
		const char* pszTimeZone)
	{
		return HsReadMSEEDThreads(pszUtf8Path, image, pProgress, pszCfgDir, 0, pszTimeZone);
	}

	// HsImportPlugin::pfnRead の形
	int32_t Read(const char* pszUtf8Path, const HsImportHost* pHost, HsImportImage* pImage)
	{
		return HsPluginRead(HsReadMSEED, pszUtf8Path, pHost, pImage, ReadZone);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsImportGetPlugin
// [機能]	このプラグインの情報を返す。プラグインが公開する唯一の関数
// [引数]	なし
// [戻値]	プラグインの情報。読み込まれている間は変わらない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
extern "C" HS_IMPORT_PLUGIN_EXPORT const HsImportPlugin* HsImportGetPlugin(void)
{
	static const HsImportPlugin	PLUGIN	=
	{
		HS_IMPORT_PLUGIN_ABI,
		0,							// バイナリ
		"MSEED",					// 識別名
		"miniSEED Data(*.mseed)",	// 表示名
		"*.mseed;*.ms;*.miniseed;*.seed",	// ワイルドカード
		"1.0.0",					// 版
		Read,
		HsPluginFree,
	};
	return &PLUGIN;
}
