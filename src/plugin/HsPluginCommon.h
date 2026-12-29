#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（取込みのプラグイン）
//	ファイル名	:	HsPluginCommon.h
//	目的		:	取込みの読込み関数(FuncHsImportRead)を、プラグインの境界の形に包む。各プラグインで共用する
//	作成		:	2026/12/28	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "import/HsImportCommon.h"
#include "import/HsImportPlugin.h"

// pfnRead で読み、境界の形で結果を返す。C++ の例外は外に出さない
// pfnReadZone を指定すると、pfnRead の代わりに本体の時間帯も渡して呼ぶ
using FuncHsImportReadZone = EHsImportResult (*)(const char* pszUtf8Path, CHsTmdImage& image, IHsProgress* pProgress,
	const char* pszCfgDir, const char* pszTimeZone);
int32_t	HsPluginRead(FuncHsImportRead pfnRead, const char* pszUtf8Path, const HsImportHost* pHost, HsImportImage* pImage,
			FuncHsImportReadZone pfnReadZone = nullptr);
// HsPluginRead が返したイメージを解放する
void	HsPluginFree(HsImportImage* pImage);

// 読込み関数 READ を HsImportPlugin::pfnRead の形にしたもの
template <FuncHsImportRead READ>
int32_t HsPluginReadAs(const char* pszUtf8Path, const HsImportHost* pHost, HsImportImage* pImage)
{
	return HsPluginRead(READ, pszUtf8Path, pHost, pImage);
}
