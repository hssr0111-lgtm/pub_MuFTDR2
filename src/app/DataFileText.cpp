//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	DataFileText.cpp
//	目的		:	データファイルの選択のフィルターと、読込と保存の失敗の理由の文面
//	作成		:	2026/12/25	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "DataFileText.h"

#include "WxText.h"

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsDataFileFilter
// [機能]	開くファイルの選択のフィルターを作る。対応ファイル、各形式、すべての順
// [引数]	なし
// [戻値]	フィルターの文字列
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxString HsDataFileFilter()
{
	wxString	strAll	= "*.tmd;*.smd";
	wxString	strEach	= "TMD Files(*.TMD;*.SMD)|*.tmd;*.smd";
	for (int i = 0; i < HsGetImportFormatCount(); ++i)
	{
		const HsImportPlugin&	format	= *HsGetImportFormat(i);
		strAll	+= ";" + wxString::FromUTF8(format.pszWild);
		strEach	+= "|" + wxString::FromUTF8(format.pszName) + "|" + wxString::FromUTF8(format.pszWild);
	}
	return U("対応ファイル|") + strAll + "|" + strEach + U("|全てのファイル|*.*");
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsLoadErrorText
// [機能]	読込の失敗の理由の文面を返す
// [引数]	eResult	: 読込の結果
// [戻値]	理由の文面
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxString HsLoadErrorText(EHsImportResult eResult)
{
	switch (eResult)
	{
	case EHsImportResult::OpenError:	return U("ファイルを開けません。");
	case EHsImportResult::Unsupported:
		// プラグインがないと、TMD のほかは読めない
		return HsGetImportFormatCount() == 0
			? U("TMD以外の形式を読むプラグインがありません。実行ファイルと同じ場所の plugins フォルダーを確認してください。")
			: U("対応していない形式か、ファイルの内容が壊れています。");
	case EHsImportResult::Corrupt:		return U("ファイルの内容が壊れているか、対応していない形式です。");
	case EHsImportResult::NoMemory:		return U("メモリが足りないため読み込めません。");
	case EHsImportResult::ReadError:	return U("ファイルの読込中にエラーが発生しました。");
	case EHsImportResult::NewFormat:	return U("このファイルは新しい形式なので、この版では開けません。");
	default:							return U("読み込めませんでした。");
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsSaveErrorText
// [機能]	保存の失敗の理由の文面を返す。中止は呼び出し元で扱う
// [引数]	eResult	: 保存の結果
// [戻値]	理由の文面
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxString HsSaveErrorText(EHsSaveResult eResult)
{
	const char*	psz	= "保存できませんでした。";
	switch (eResult)
	{
	case EHsSaveResult::OpenError:			psz = "保存先のファイルを作れません。";											break;
	case EHsSaveResult::WriteError:			psz = "ファイルの書き込みに失敗しました。ディスクの空きを確認してください。";	break;
	case EHsSaveResult::ReplaceError:		psz = "ファイルを置き換えられません。ほかのアプリで使用中か、読み取り専用です。";	break;
	case EHsSaveResult::NoChannel:			psz = "保存するチャンネルがありません。";											break;
	case EHsSaveResult::CannotCompress:		psz = "1ステップのデータが4097バイトを超えるため、この方式では圧縮できません。高速圧縮か非圧縮で保存してください。";	break;
	case EHsSaveResult::OddStepCompress:	psz = "1ステップのバイト数が奇数のため、この方式で圧縮するとデータが失われます。高速圧縮か非圧縮で保存してください。";	break;
	case EHsSaveResult::BadRange:			psz = "保存範囲にデータがありません。";											break;
	case EHsSaveResult::BadArgument:		psz = "保存の条件が正しくありません。";											break;
	case EHsSaveResult::NoMemory:			psz = "メモリが足りないため保存できません。";										break;
	default:								break;
	}
	return U(psz);
}
