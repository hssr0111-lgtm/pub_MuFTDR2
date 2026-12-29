//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（OS依存処理）
//	ファイル名	:	HsPlatformAppLinux.cpp
//	目的		:	HsPlatformApp.h の Linux 版
//	作成		:	2026/12/27	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <clocale>
#include <cstdio>
#include <cstring>

#include <gtk/gtk.h>

#include <wx/datetime.h>
#include <wx/filename.h>
#include <wx/icon.h>
#include <wx/image.h>
#include <wx/mstream.h>
#include <wx/toplevel.h>
#include <wx/utils.h>

#include "platform/HsPlatformApp.h"
#include "platform/HsPlatformResource.h"

namespace
{
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	LocaleTime
	// [機能]	今の日時を、利用者の地域の設定の形式にする
	// [引数]	pszLocale	: 地域の設定での形式
	//			pszPlain	: 地域の設定がないときの形式
	// [戻値]	日時の文字列
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString LocaleTime(const char* pszLocale, const char* pszPlain)
	{
		// 地域の設定がない(C)ときの標準の形式は月が先なので、日本の形式にする
		const char*	psz		= std::setlocale(LC_TIME, nullptr);
		const bool	bPlain	= !psz || std::strcmp(psz, "C") == 0 || std::strncmp(psz, "C.", 2) == 0 || std::strcmp(psz, "POSIX") == 0;
		return wxDateTime::Now().Format(bPlain ? pszPlain : pszLocale);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ProcValue
	// [機能]	/proc の下のファイルから、項目の値を読む
	// [引数]	pszPath	: ファイル名
	//			pszName	: 項目の名前
	// [戻値]	「:」の後の文字列(前後の空白を除く)。なければ空
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString ProcValue(const char* pszPath, const char* pszName)
	{
		// 長さが 0 と返るファイルなので、wxTextFile では読めない
		std::FILE*	fp	= std::fopen(pszPath, "r");
		if (!fp)
		{
			return wxString();
		}
		wxString	strValue;
		char		sz[1024];
		while (strValue.empty() && std::fgets(sz, sizeof(sz), fp))
		{
			const wxString	strLine	= wxString::FromUTF8(sz);
			if (strLine.BeforeFirst(':').Trim() == pszName)
			{
				strValue = strLine.AfterFirst(':').Trim().Trim(false);
			}
		}
		std::fclose(fp);
		return strValue;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MemoryValue
	// [機能]	/proc/meminfo の項目を読む
	// [引数]	pszName	: 項目の名前
	// [戻値]	値 [byte]。なければ 0
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	uint64_t MemoryValue(const char* pszName)
	{
		unsigned long long	nKb	= 0;
		return ProcValue("/proc/meminfo", pszName).BeforeFirst(' ').ToULongLong(&nKb) ? uint64_t(nKb) * 1024 : 0;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPlatformAllowForeground
// [機能]	ほかのプロセスが窓を前面に出すことを許す
// [引数]	なし
// [戻値]	なし
// [備考]	Linux では、許可の必要がないので何もしない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void HsPlatformAllowForeground()
{
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPlatformBringToFront
// [機能]	窓を前面に出してアクティブにする。最小化していれば戻す
// [引数]	window	: 対象の窓
// [戻値]	なし
// [備考]	設定の画面などを開いていれば、その画面をアクティブにする。前面に出すかは、最後はウィンドウマネージャーが決める
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void HsPlatformBringToFront(wxWindow& window)
{
	wxTopLevelWindow*	pTop	= wxDynamicCast(wxGetTopLevelParent(&window), wxTopLevelWindow);
	if (!pTop)
	{
		return;
	}
	if (pTop->IsIconized())
	{
		pTop->Iconize(false);
	}
	// 後に開いた画面ほど、一覧の後ろにある---------------------------------------------------------
	wxTopLevelWindow*	pFront	= pTop;
	for (wxWindow* p : wxTopLevelWindows)
	{
		wxTopLevelWindow*	pWindow	= wxDynamicCast(p, wxTopLevelWindow);
		if (pWindow && pWindow != pTop && pWindow->IsShown() && pWindow->IsEnabled() && wxGetTopLevelParent(pWindow->GetParent()) == pFront)
		{
			pFront = pWindow;
		}
	}
	pFront->Raise();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPlatformIsBlocked
// [機能]	ほかの画面を開いていて、ウィンドウの操作を受け付けないかを調べる
// [引数]	window	: 調べるウィンドウ
// [戻値]	true:受け付けない
// [備考]	GTK は、画面を開いてもほかのウィンドウを無効にせず、入力を画面だけに渡す
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsPlatformIsBlocked(const wxWindow& window)
{
	if (!window.IsEnabled())
	{
		return true;
	}
	// メニューも入力を受け取るので、モーダルの画面のときだけにする---------------------------------
	GtkWidget* const	pGrab	= gtk_grab_get_current();
	GtkWidget* const	pTop	= pGrab ? gtk_widget_get_toplevel(pGrab) : nullptr;
	return pTop && GTK_IS_WINDOW(pTop) && gtk_window_get_modal(GTK_WINDOW(pTop));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPlatformServiceName
// [機能]	起動どうしの通信に使う名前を返す
// [引数]	strName	: 識別名
// [戻値]	通信に使う名前
// [備考]	ソケットのファイル名にする。ほかの利用者が触れない場所に置く
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxString HsPlatformServiceName(const wxString& strName)
{
	wxString	strDir;
	if (!wxGetEnv("XDG_RUNTIME_DIR", &strDir) || !wxFileName::IsDirWritable(strDir))
	{
		return wxGetHomeDir() + "/." + strName;
	}
	return strDir + "/" + strName;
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
	return LocaleTime("%x", "%Y/%m/%d");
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
	return LocaleTime("%X", "%H:%M:%S");
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPlatformDefaultPrinter
// [機能]	既定のプリンターの名前を調べる
// [引数]	なし
// [戻値]	いつも空
// [備考]	名前が空でも、GTK の印刷の画面は用紙と向きの指定を使うので、調べる必要がない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxString HsPlatformDefaultPrinter()
{
	return wxString();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPlatformCpuName
// [機能]	CPU の名称を調べる
// [引数]	なし
// [戻値]	名称。読めなければ空
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxString HsPlatformCpuName()
{
	return ProcValue("/proc/cpuinfo", "model name");
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPlatformMemoryInfo
// [機能]	物理メモリとスワップの使用状況を調べる
// [引数]	なし
// [戻値]	メモリの使用状況 [byte]。失敗は全部 0
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
SHsMemoryInfo HsPlatformMemoryInfo()
{
	SHsMemoryInfo	info;
	info.nPhysTotal	= MemoryValue("MemTotal");
	info.nPhysFree	= MemoryValue("MemAvailable");
	info.nPageUsed	= info.nPhysTotal - info.nPhysFree + MemoryValue("SwapTotal") - MemoryValue("SwapFree");
	return info;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPlatformResourceImage
// [機能]	内蔵した画像を読む
// [引数]	pszName	: リソースの名前(MuFTDR2.rc と同じ)
// [戻値]	画像。なければ無効な画像
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxImage HsPlatformResourceImage(const char* pszName)
{
	const uint8_t*	pData	= nullptr;
	int64_t			nSize	= 0;
	wxImage			image;
	if (HsPlatformGetResource(std::strcmp(pszName, "hsMenuImage") == 0 ? "mainfram.bmp" : "Toolbar.bmp", pData, nSize))
	{
		wxMemoryInputStream	stream(pData, static_cast<size_t>(nSize));
		image.LoadFile(stream, wxBITMAP_TYPE_BMP);
	}
	return image;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPlatformAppIcon
// [機能]	内蔵したアプリのアイコンを読む
// [引数]	nSize	: 大きさ(画素)。16 か 32
// [戻値]	アイコン。なければ無効なアイコン
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxIcon HsPlatformAppIcon(int nSize)
{
	const uint8_t*	pData	= nullptr;
	int64_t			nBytes	= 0;
	wxIcon			icon;
	if (!HsPlatformGetResource("MuFTDR.ico", pData, nBytes))
	{
		return icon;
	}
	if (!wxImage::FindHandler(wxBITMAP_TYPE_ICO))
	{
		wxImage::AddHandler(new wxICOHandler);		// 破棄はwxが行う
	}
	// 1つのファイルに入っている絵から、大きさの合うものを選ぶ--------------------------------------
	wxMemoryInputStream	stream(pData, static_cast<size_t>(nBytes));
	const int			nCount	= wxImage::GetImageCount(stream, wxBITMAP_TYPE_ICO);
	for (int i = 0; i < nCount; ++i)
	{
		wxImage	image;
		stream.SeekI(0);
		if (image.LoadFile(stream, wxBITMAP_TYPE_ICO, i) && image.GetWidth() == nSize)
		{
			icon.CopyFromBitmap(wxBitmap(image));
			break;
		}
	}
	return icon;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPlatformCompactToolBar
// [機能]	ツールバーのボタンの余白を詰める
// [引数]	toolBar	: ツールバー。Realize の前に渡す
// [戻値]	なし
// [備考]	GTK の標準のテーマは余白が広い。名前を付けて、このツールバーだけに効かせる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void HsPlatformCompactToolBar(wxWindow& toolBar)
{
	static const char	CSS[]	=
		"#hs-toolbar, #hs-toolbar toolbar { padding: 1px; min-height: 0; }"
		"#hs-toolbar button { padding: 2px 3px; margin: 0; min-width: 0; min-height: 0; }"
		"#hs-toolbar separator { margin: 0 3px; }";
	GtkWidget* const		pWidget		= toolBar.GetHandle();
	GtkCssProvider* const	pProvider	= gtk_css_provider_new();
	gtk_css_provider_load_from_data(pProvider, CSS, -1, nullptr);
	gtk_widget_set_name(pWidget, "hs-toolbar");
	gtk_style_context_add_provider_for_screen(gtk_widget_get_screen(pWidget), GTK_STYLE_PROVIDER(pProvider),
		GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
	g_object_unref(pProvider);
}
