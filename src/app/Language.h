#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	Language.h
//	目的		:	表示の言語の選択。EXE と同じ場所の lang フォルダーの言語ファイル(.po)を使う
//	作成		:	2027/01/02	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <wx/arrstr.h>
#include <wx/string.h>

inline constexpr char	HS_LANG_AUTO[]		= "auto";	// PCの言語に合わせる
inline constexpr char	HS_LANG_JAPANESE[]	= "ja";		// 日本語。言語ファイルは使わない
inline constexpr int	HS_LANG_MAX			= 30;		// 選べる言語の数の上限(自動と日本語を含む)

//	言語ファイルのフォルダー
wxString	HsLanguageDir();
//	選べる言語。先頭から自動、日本語、言語ファイルの順。astrCode は設定に保存する値、astrName は表示名
void		HsListLanguages(const wxString& strDir, wxArrayString& astrCode, wxArrayString& astrName);
//	使う言語を決める。strSetting は設定の値、astrSystem は PC の言語(優先の順。"ja-JP" など)、
//	astrCode は言語ファイルのある言語。戻値は "ja" か astrCode の1つ
wxString	HsPickLanguage(const wxString& strSetting, const wxArrayString& astrSystem, const wxArrayString& astrCode);
//	設定の言語を、strDir の言語ファイルから読み込む。画面を作る前に呼ぶ。言語ファイルを読めなければ日本語で、false
bool		HsApplyLanguage(const wxString& strSetting, const wxString& strDir = HsLanguageDir());
//	説明のファイル。strDir は EXE のフォルダー。画面が日本語でなければ英語の説明(help/en)、なければ日本語(help)
wxString	HsHelpFile(const wxString& strDir);
