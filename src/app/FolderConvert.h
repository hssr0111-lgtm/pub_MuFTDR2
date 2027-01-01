#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	FolderConvert.h
//	目的		:	引数 -convert の一括変換。root/csv の下のフォルダーごとに、CSV を1つの TMD にする
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <wx/arrstr.h>
#include <wx/string.h>

class wxWindow;

//---------------------------------------------------------------------------------------------------------------------
//	目的:	一括変換の結果
//---------------------------------------------------------------------------------------------------------------------
struct HsFolderConvertResult
{
	int				nDone		= 0;		// 変換した数
	wxArrayString	astrFail;				// 変換できなかったフォルダーと理由
	wxArrayString	astrNote;				// 変換したが、知らせること
	bool			bCanceled	= false;	// true:中止された

	// true:全部成功
	bool	IsOk() const		{ return astrFail.empty() && !bCanceled;	}
};

//	strRoot/csv の下の、earthquake.txt のあるフォルダーを順に strRoot/<フォルダー名>.tmd にする。
//	earthquake.txt に station があれば、その CSV だけを変換し、数が count と違うか、ない名前があれば失敗。
//	station がなければ、CSV の数が count と同じときだけ変換する。
//	書けた TMD を開き直して確かめてから、変換した CSV と earthquake.txt を消し、空になればフォルダーも消す。
//	失敗と中止では、そのフォルダーは変えない。strCfgDir はプラグインが cfg を探すフォルダー。
//	pParent は進捗の画面の親。nullptr 可
HsFolderConvertResult	HsConvertFolders(const wxString& strRoot, const wxString& strCfgDir, wxWindow* pParent);

//	結果の画面の文
wxString				HsFolderConvertText(const HsFolderConvertResult& result);
