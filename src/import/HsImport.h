#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ取込み）
//	ファイル名	:	HsImport.h
//	目的		:	計測データの取込み。TMD以外の形式(プラグイン)の登録表と、形式を判定して読む関数
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "import/HsImportPlugin.h"
#include "lib/HsMeas/HsDataMF.h"
#include "lib/base/HsStringArray.h"
#include "lib/HsMisc/HsProgress.h"

//---------------------------------------------------------------------------------------------------------------------
//	目的:	取込みの結果
//---------------------------------------------------------------------------------------------------------------------
enum class EHsImportResult
{
	Ok,					// 成功
	OpenError,			// ファイルが開けない
	Unsupported,		// どの形式でもない
	Corrupt,			// 内容が壊れているか、扱える範囲を超える
	NoMemory,			// メモリ不足
	Canceled,			// 利用者による中止
	ReadError,			// 読込みの失敗
	NewFormat,			// 新しい形式の TMD で、この版では開けない
};

//	登録されている形式。並びが判定の順。指定(HsImportSetOrder)がなければ初めの順
int							HsGetImportFormatCount();
const HsImportPlugin*		HsGetImportFormat(int nIndex);		// 0 ～ 個数-1。範囲外は nullptr
//	初めの順。バイナリ、テキストの順で、それぞれ識別名の順。ただしテキストの先頭は JMA
const HsImportPlugin*		HsGetDefaultImportFormat(int nIndex);
//	判定の順を識別名の並びで指定する。並びにない形式は、初めの順での位置に入れる。空なら初めの順。
//	登録されていない識別名は無視するが、覚えておき、後で登録されたら並びのとおりにする
void						HsImportSetOrder(const CHsStringArray& astrId);

//	プラグインの形式を登録する。同じ識別名の形式があれば置き換える。起動時だけに呼ぶ
bool						HsImportAddPlugin(const HsImportPlugin* pPlugin);

//	UTC で記録された形式を読むときに直す時間帯("local" "UTC" "+09:00")。プラグインに渡す。起動時に指定する。
//	指定しないか空なら、UTC のまま
void						HsImportSetTimeZone(const char* pszTimeZone);

//	TMDとして読み、TMDでなければ登録順に試して最初に受理した形式で読む。失敗や中止では data を変えない。
//	ppFormat には採用した形式を返す。TMDと失敗は nullptr
EHsImportResult				HsImportFile(const char* pszUtf8Path, CHsDataMF& data, IHsProgress* pProgress = nullptr,
								const char* pszCfgDir = nullptr, const HsImportPlugin** ppFormat = nullptr);
