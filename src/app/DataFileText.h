#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	DataFileText.h
//	目的		:	データファイルの選択のフィルターと、読込と保存の失敗の理由の文面
//	作成		:	2026/12/25	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <wx/string.h>

#include "import/HsImport.h"
#include "lib/HsMeas/HsSaveTmd.h"
#include "lib/HsMeas/HsTimeMerge.h"

// 開くファイルの選択のフィルター
wxString	HsDataFileFilter();
// 読込の失敗の理由
wxString	HsLoadErrorText(EHsImportResult eResult);
//	保存の失敗の理由。中止は呼び出し元で扱う
wxString	HsSaveErrorText(EHsSaveResult eResult);
//	時刻を合わせてまとめられない理由。strTag は、同じ TAG の違いで断ったときの TAG
wxString	HsMergeCheckText(EHsMergeCheck eCheck, const CHsString& strTag);
