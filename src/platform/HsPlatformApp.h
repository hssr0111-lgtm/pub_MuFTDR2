#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（OS依存処理）
//	ファイル名	:	HsPlatformApp.h
//	目的		:	画面のうち、OSに依存する処理の窓口。窓を前面に出す、日付と時刻の表示、計算機とプリンターの情報、内蔵した画像
//	作成		:	2026/12/24	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include <wx/icon.h>
#include <wx/image.h>
#include <wx/string.h>
#include <wx/window.h>

//	ほかのプロセスが窓を前面に出すことを許す(2つ目の起動が、先の起動に対して呼ぶ)
void		HsPlatformAllowForeground();
//	最小化していれば戻して、前面に出してアクティブにする
void		HsPlatformBringToFront(wxWindow& window);

// 設定の画面やメッセージなどを開いていて、window の操作を受け付けないときは true
bool		HsPlatformIsBlocked(const wxWindow& window);
// 起動どうしの通信に使う名前を返す。strName は識別名
wxString	HsPlatformServiceName(const wxString& strName);

//	利用者の地域の設定の、短い形式の日付と時刻(旧版の %x と %X)
wxString	HsPlatformDateText();
wxString	HsPlatformTimeText();

wxString	HsPlatformCpuName();	// CPU の名称。取得できなければ空

wxString	HsPlatformDefaultPrinter();	// 既定のプリンターの名前。なければ空

//---------------------------------------------------------------------------------------------------------------------
//	目的:	メモリの使用状況
//---------------------------------------------------------------------------------------------------------------------
struct SHsMemoryInfo
{
	uint64_t	nPhysTotal	= 0;		// バイト
	uint64_t	nPhysFree	= 0;		// バイト
	uint64_t	nPageUsed	= 0;		// ページングファイルを含む使用量
};
SHsMemoryInfo	HsPlatformMemoryInfo();	// メモリの使用状況を調べる。取得できなければ全部 0

wxImage		HsPlatformResourceImage(const char* pszName);	// 内蔵した画像を読む。名前は MuFTDR2.rc と同じ
wxIcon		HsPlatformAppIcon(int nSize);					// 内蔵したアプリのアイコンを読む。nSize は 16 か 32

// ツールバーのボタンの余白を、Windows の標準と同じくらいに詰める。Realize の前に呼ぶ
void		HsPlatformCompactToolBar(wxWindow& toolBar);
