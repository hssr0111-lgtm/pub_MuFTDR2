//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（OS依存処理）
//	ファイル名	:	HsPlatformAppWin.cpp
//	目的		:	HsPlatformApp.h の Windows 版
//	作成		:	2026/12/24	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <wx/msw/wrapwin.h>
#include <winspool.h>

#include <wx/bitmap.h>
#include <wx/buffer.h>
#include <wx/string.h>
#include <wx/msw/registry.h>

#include "platform/HsPlatformApp.h"

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPlatformAllowForeground
// [機能]	ほかのプロセスが窓を前面に出すことを許す
// [引数]	なし
// [戻値]	なし
// [備考]	2つ目の起動が、先の起動に対して呼ぶ
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void HsPlatformAllowForeground()
{
	::AllowSetForegroundWindow(ASFW_ANY);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPlatformBringToFront
// [機能]	窓を前面に出してアクティブにする。最小化していれば戻す
// [引数]	window	: 対象の窓
// [戻値]	なし
// [備考]	設定の画面などを開いていれば、その画面をアクティブにする(旧版と同じ)
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void HsPlatformBringToFront(wxWindow& window)
{
	const HWND	hWnd	= static_cast<HWND>(window.GetHandle());
	const HWND	hPopup	= ::GetLastActivePopup(hWnd);		// 本体を前面にすると、本体に変わる
	if (::IsIconic(hWnd))
	{
		::ShowWindow(hWnd, SW_RESTORE);		// 最大化していた窓は、最大化に戻る
	}
	// 無効な本体をアクティブにすると、開いている画面をクリックするまでキーが効かない
	::SetForegroundWindow(::IsWindowVisible(hPopup) && ::IsWindowEnabled(hPopup) ? hPopup : hWnd);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPlatformIsBlocked
// [機能]	ほかの画面を開いていて、ウィンドウの操作を受け付けないかを調べる
// [引数]	window	: 調べるウィンドウ
// [戻値]	true:受け付けない
// [備考]	開いた画面が、ほかのウィンドウを無効にする
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsPlatformIsBlocked(const wxWindow& window)
{
	return !window.IsEnabled();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPlatformServiceName
// [機能]	起動どうしの通信に使う名前を返す
// [引数]	strName	: 識別名
// [戻値]	通信に使う名前
// [備考]	DDE のサービス名なので、そのまま使う
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxString HsPlatformServiceName(const wxString& strName)
{
	return strName;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPlatformDateText
// [機能]	今の日付を、利用者の地域の設定の短い形式にする
// [引数]	なし
// [戻値]	日付の文字列
// [備考]	旧版の %x にあたる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxString HsPlatformDateText()
{
	wchar_t	sz[80]	= {};
	::GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, DATE_SHORTDATE, nullptr, nullptr, sz, 80, nullptr);
	return wxString(sz);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPlatformTimeText
// [機能]	今の時刻を、利用者の地域の設定の形式にする
// [引数]	なし
// [戻値]	時刻の文字列
// [備考]	旧版の %X にあたる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxString HsPlatformTimeText()
{
	wchar_t	sz[80]	= {};
	::GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, 0, nullptr, nullptr, sz, 80);
	return wxString(sz);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPlatformDefaultPrinter
// [機能]	既定のプリンターの名前を調べる
// [引数]	なし
// [戻値]	名前。既定のプリンターがなければ空
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxString HsPlatformDefaultPrinter()
{
	wchar_t	sz[512]	= {};
	DWORD	dwSize	= 512;
	return ::GetDefaultPrinterW(sz, &dwSize) ? wxString(sz) : wxString();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPlatformCpuName
// [機能]	CPU の名称をレジストリから読む
// [引数]	なし
// [戻値]	前後の空白を除いた名称。読めなければ空
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxString HsPlatformCpuName()
{
	wxString	str;
	wxRegKey	key(wxRegKey::HKLM, "HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0");
	if (key.Exists() && key.Open(wxRegKey::Read) && key.HasValue("ProcessorNameString"))
	{
		key.QueryValue("ProcessorNameString", str);
	}
	return str.Trim().Trim(false);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPlatformMemoryInfo
// [機能]	物理メモリとページの使用状況を調べる
// [引数]	なし
// [戻値]	メモリの使用状況 [byte]。失敗は全部 0
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
SHsMemoryInfo HsPlatformMemoryInfo()
{
	SHsMemoryInfo	info;
	MEMORYSTATUSEX	status	= {};
	status.dwLength = sizeof(status);
	if (::GlobalMemoryStatusEx(&status))
	{
		info.nPhysTotal	= status.ullTotalPhys;
		info.nPhysFree	= status.ullAvailPhys;
		info.nPageUsed	= status.ullTotalPageFile - status.ullAvailPageFile;
	}
	return info;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPlatformResourceImage
// [機能]	内蔵した画像を読む
// [引数]	pszName	: リソースの名前
// [戻値]	画像。なければ無効な画像
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxImage HsPlatformResourceImage(const char* pszName)
{
	return wxBitmap(pszName, wxBITMAP_TYPE_BMP_RESOURCE).ConvertToImage();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPlatformAppIcon
// [機能]	内蔵したアプリのアイコンを読む
// [引数]	nSize	: 大きさ(画素)
// [戻値]	アイコン。なければ無効なアイコン
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxIcon HsPlatformAppIcon(int nSize)
{
	return wxIcon("aaaMuFTDR", wxBITMAP_TYPE_ICO_RESOURCE, nSize, nSize);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPlatformCompactToolBar
// [機能]	ツールバーのボタンの余白を詰める
// [引数]	toolBar	: ツールバー。Realize の前に渡す
// [戻値]	なし
// [備考]	OS の標準のままでよいので、何もしない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void HsPlatformCompactToolBar(wxWindow&)
{
}
