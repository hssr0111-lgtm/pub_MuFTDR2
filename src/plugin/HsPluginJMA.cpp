//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（取込みのプラグイン）
//	ファイル名	:	HsPluginJMA.cpp
//	目的		:	気象庁の強震観測データ(CSV)の取込みのプラグイン
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "HsPluginCommon.h"
#include "import/HsImportCommon.h"

namespace
{
	// HsImportPlugin::pfnRead の形
	int32_t Read(const char* pszUtf8Path, const HsImportHost* pHost, HsImportImage* pImage)
	{
		return HsPluginRead(HsReadJMA, pszUtf8Path, pHost, pImage);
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
		1,							// テキスト
		"JMA",						// 識別名
		"気象庁 強震観測データ(*.csv)",	// 表示名
		"*.csv",					// ワイルドカード
		"1.0.0",					// 版
		Read,
		HsPluginFree,
	};
	return &PLUGIN;
}
