//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	Language.cpp
//	目的		:	表示の言語の選択
//	作成		:	2027/01/02	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "Language.h"

#include <wx/dir.h>
#include <wx/filename.h>
#include <wx/stdpaths.h>
#include <wx/uilocale.h>
#include <wx/utils.h>

#include "WxText.h"

namespace
{
	bool	s_bJapanese	= true;		// 画面が日本語

	// 言語のコードの、地域より前。"ja-JP" や "ja_JP.UTF-8" は "ja"
	wxString MainCode(const wxString& str)
	{
		return str.BeforeFirst('-').BeforeFirst('_').BeforeFirst('.').Lower();
	}

	// PCの言語。優先の順。Linux で指定がなければ(C)空
	wxArrayString SystemLanguages()
	{
		wxArrayString	astr;
#ifdef __WXMSW__
		for (const wxString& str : wxUILocale::GetPreferredUILanguages())
		{
			astr.Add(str);
		}
#else
		// gettext と同じ順に環境変数を見る
		for (const char* psz : { "LANGUAGE", "LC_ALL", "LC_MESSAGES", "LANG" })
		{
			wxString	str;
			if (!wxGetEnv(psz, &str) || str.empty())
			{
				continue;
			}
			for (const wxString& strOne : wxSplit(str, ':', 0))
			{
				const wxString	strMain	= MainCode(strOne);
				if (!strMain.empty() && strMain != "c" && strMain != "posix")
				{
					astr.Add(strOne);
				}
			}
			if (!astr.empty() || wxString(psz) != "LANGUAGE")
			{
				break;
			}
		}
#endif
		return astr;
	}
}

// 言語ファイルのフォルダー
wxString HsLanguageDir()
{
	return wxFileName(wxStandardPaths::Get().GetExecutablePath()).GetPathWithSep() + "lang";
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsListLanguages
// [機能]	選べる言語を並べる
// [引数]	strDir		: 言語ファイルのフォルダー
//			astrCode	: 設定に保存する値。言語ファイルは、拡張子のない名前
//			astrName	: 表示名。言語ファイルは、中に書かれた X-Language-Name
// [戻値]	なし
// [備考]	読めない言語ファイルは並べない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void HsListLanguages(const wxString& strDir, wxArrayString& astrCode, wxArrayString& astrName)
{
	astrCode.Clear();
	astrName.Clear();
	astrCode.Add(HS_LANG_AUTO);
	astrName.Add(U("自動 (Auto)"));
	astrCode.Add(HS_LANG_JAPANESE);
	astrName.Add(wxString::FromUTF8("日本語"));		// 言語の名前は、その言語で書く
	wxArrayString	astrFile;
	if (wxDir::Exists(strDir))
	{
		wxDir::GetAllFiles(strDir, &astrFile, "*.po", wxDIR_FILES);
	}
	astrFile.Sort();
	for (const wxString& strFile : astrFile)
	{
		const wxString	strCode	= wxFileName(strFile).GetName();
		CHsTranslation	language;
		if (astrCode.size() < HS_LANG_MAX && astrCode.Index(strCode) == wxNOT_FOUND && language.Load(strFile.utf8_str()))
		{
			const wxString	strName	= ToWx(language.GetHeader("X-Language-Name"));
			astrCode.Add(strCode);
			astrName.Add(strName.empty() ? strCode : strName);
		}
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPickLanguage
// [機能]	使う言語を決める
// [引数]	strSetting	: 設定の値
//			astrSystem	: PCの言語。優先の順
//			astrCode	: 選べる言語(HsListLanguages)
// [戻値]	"ja" か、astrCode の言語ファイルの1つ
// [備考]	自動で PC の言語のファイルがなければ英語。PC の言語が分からないか、英語もなければ日本語
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxString HsPickLanguage(const wxString& strSetting, const wxArrayString& astrSystem, const wxArrayString& astrCode)
{
	if (strSetting != HS_LANG_AUTO && astrCode.Index(strSetting) != wxNOT_FOUND)
	{
		return strSetting;
	}
	for (const wxString& strSystem : astrSystem)
	{
		// 地域まで同じものを優先する
		for (const bool bMain : { false, true })
		{
			for (const wxString& strCode : astrCode)
			{
				const wxString	str	= bMain ? MainCode(strSystem) : strSystem.BeforeFirst('.');
				if (strCode != HS_LANG_AUTO && strCode.IsSameAs(str, false))
				{
					return strCode;
				}
			}
		}
	}
	return !astrSystem.empty() && astrCode.Index("en") != wxNOT_FOUND ? wxString("en") : wxString(HS_LANG_JAPANESE);
}

// 設定の言語を読み込む
bool HsApplyLanguage(const wxString& strSetting, const wxString& strDir)
{
	wxArrayString	astrCode;
	wxArrayString	astrName;
	HsListLanguages(strDir, astrCode, astrName);
	const wxString	strCode	= HsPickLanguage(strSetting, SystemLanguages(), astrCode);
	HsClearLanguage();
	s_bJapanese = strCode == HS_LANG_JAPANESE
		|| !HsLoadLanguage((strDir + wxFileName::GetPathSeparator() + strCode + ".po").utf8_str());
	return strCode == HS_LANG_JAPANESE || !s_bJapanese;
}

// 説明のファイル
wxString HsHelpFile(const wxString& strDir)
{
	wxFileName	help(strDir, "index.html");
	help.AppendDir("help");
	wxFileName	english(help);
	english.AppendDir("en");
	return (!s_bJapanese && english.FileExists() ? english : help).GetFullPath();
}
