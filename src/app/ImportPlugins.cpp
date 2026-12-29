//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	ImportPlugins.cpp
//	目的		:	取込みのプラグインの読込み
//	作成		:	2026/12/28	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "ImportPlugins.h"

#include <wx/dir.h>
#include <wx/dynlib.h>
#include <wx/filename.h>
#include <wx/log.h>

#include "import/HsImport.h"

namespace
{
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	LoadPlugin
	// [機能]	プラグインを1つ読み込んで登録する
	// [引数]	strPath	: プラグインのファイル
	// [戻値]	失敗の理由。登録できたら空
	// [備考]	登録できたプラグインは、終了まで読み込んだままにする
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString LoadPlugin(const wxString& strPath)
	{
		// ライブラリと入口の関数-------------------------------------------------------------------
		// wxDL_GLOBAL を付けないので、プラグインの名前は本体やほかのプラグインから見えない
		wxDynamicLibrary	library;
		if (!library.Load(strPath, wxDL_NOW | wxDL_VERBATIM))
		{
			return wxString::FromUTF8("読み込めません");
		}
		bool		bFound	= false;
		void*		pSymbol	= library.GetSymbol(HS_IMPORT_PLUGIN_ENTRY, &bFound);
		if (!bFound || !pSymbol)
		{
			return wxString::FromUTF8("取込みのプラグインではありません");
		}
		// 登録-------------------------------------------------------------------------------------
		if (!HsImportAddPlugin(reinterpret_cast<FuncHsImportGetPlugin>(pSymbol)()))
		{
			return wxString::FromUTF8("登録できません(版か内容が合わないか、数が上限を超えます)");
		}
		library.Detach();		// 登録した情報と関数を使い続けるので、解放しない
		return wxString();
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsLoadImportPlugins
// [機能]	フォルダーのプラグインを名前順に読み込んで登録する。下のフォルダーは見ない
// [引数]	strDir		: プラグインのフォルダー
//			astrError	: 失敗を「ファイル名: 理由」で足す
// [戻値]	登録した数。フォルダーがなければ 0
// [備考]	起動時だけに呼ぶ。失敗しても続ける。画面にエラーは出さない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int HsLoadImportPlugins(const wxString& strDir, wxArrayString& astrError)
{
	const wxLogNull	noLog;
	if (!wxDir::Exists(strDir))
	{
		return 0;
	}
	wxArrayString	astrFile;
	wxDir::GetAllFiles(strDir, &astrFile, "*" + wxDynamicLibrary::GetDllExt(wxDL_MODULE), wxDIR_FILES);
	astrFile.Sort();
	int	nCount	= 0;
	for (const wxString& strFile : astrFile)
	{
		const wxString	strError	= LoadPlugin(strFile);
		if (strError.empty())
		{
			++nCount;
		}
		else
		{
			astrError.Add(wxFileName(strFile).GetFullName() + ": " + strError);
		}
	}
	return nCount;
}
