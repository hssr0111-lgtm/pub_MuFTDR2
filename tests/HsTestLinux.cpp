//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	HsTestLinux.cpp
//	目的		:	画面の試験のうち、GTK と X11 を直接使う処理。Linux だけでビルドする
//	作成		:	2026/12/27	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <gdk/gdkx.h>
#include <gtk/gtk.h>

#include <wx/dc.h>
#include <wx/graphics.h>
#include <wx/gtk/print.h>
#include <wx/print.h>
#include <wx/printdlg.h>
#include <wx/window.h>

#include "HsTestLinux.h"

namespace
{
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	印刷の処理の途中で使うもの
	//-----------------------------------------------------------------------------------------------------------------
	struct SPrintJob
	{
		wxGtkPrinter	printer;		// 印刷の処理
		wxPrintout*		pPrintout;		// 印刷する内容
	};

	// 印刷の開始を wxGtkPrinter に伝える
	void OnBeginPrint(GtkPrintOperation* pOperation, GtkPrintContext* pContext, gpointer pData)
	{
		SPrintJob&	job	= *static_cast<SPrintJob*>(pData);
		job.printer.BeginPrint(job.pPrintout, pOperation, pContext);
	}

	// ページの描画を wxGtkPrinter に伝える
	void OnDrawPage(GtkPrintOperation* pOperation, GtkPrintContext* pContext, gint nPage, gpointer pData)
	{
		SPrintJob&	job	= *static_cast<SPrintJob*>(pData);
		job.printer.DrawPage(job.pPrintout, pOperation, pContext, nPage);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsTestActivate
// [機能]	ウィンドウを、キー入力を受ける状態にする
// [引数]	window	: 表示中のウィンドウ
// [戻値]	なし
// [備考]	仮想の画面にはウィンドウマネージャーがないので、X11 で直接指定する
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void HsTestActivate(wxWindow& window)
{
	GtkWidget* const	pTop	= gtk_widget_get_toplevel(window.GetHandle());
	GdkWindow* const	pWindow	= pTop ? gtk_widget_get_window(pTop) : nullptr;
	if (pWindow && gdk_window_is_visible(pWindow))
	{
		gdk_display_sync(gdk_window_get_display(pWindow));
		XSetInputFocus(GDK_WINDOW_XDISPLAY(pWindow), GDK_WINDOW_XID(pWindow), RevertToParent, CurrentTime);
		gdk_display_sync(gdk_window_get_display(pWindow));
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsTestDraw
// [機能]	ウィンドウの内容を dc に描く
// [引数]	window	: ウィンドウ
//			dc		: 描く先
// [戻値]	なし
// [備考]	上に重なっているほかのウィンドウは描かない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void HsTestDraw(wxWindow& window, wxDC& dc)
{
	wxGraphicsContext* const	pContext	= dc.GetGraphicsContext();
	if (pContext)
	{
		cairo_t* const	cr	= static_cast<cairo_t*>(pContext->GetNativeContext());
		cairo_save(cr);
		gtk_widget_draw(window.GetHandle(), cr);
		cairo_restore(cr);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsTestCloseNative
// [機能]	GTK の標準の画面(メッセージなど)を閉じる
// [引数]	なし
// [戻値]	なし
// [備考]	開いていなければ何もしない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void HsTestCloseNative()
{
	GtkWidget* const	pGrab	= gtk_grab_get_current();
	GtkWidget* const	pTop	= pGrab ? gtk_widget_get_toplevel(pGrab) : nullptr;
	if (pTop && GTK_IS_DIALOG(pTop))
	{
		gtk_dialog_response(GTK_DIALOG(pTop), GTK_RESPONSE_OK);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsTestPrintPdf
// [機能]	画面を出さずに、A4 横の PDF のファイルへ印刷する
// [引数]	printout	: 印刷する内容
//			strPath		: PDF のファイル名(絶対パス)
// [戻値]	true:成功、false:失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsTestPrintPdf(wxPrintout& printout, const wxString& strPath)
{
	printout.SetPPIPrinter(0, 0);		// 画像の書き出しで使った解像度を消し、プリンターの値を使わせる
	// 印刷の設定-----------------------------------------------------------------------------------
	wxPrintData	data;
	data.SetPaperId(wxPAPER_A4);
	data.SetOrientation(wxLANDSCAPE);
	data.ConvertToNative();
	GtkPrintSettings* const	pSettings	= static_cast<wxGtkPrintNativeData*>(data.GetNativeData())->GetPrintConfig();
	GtkPageSetup* const		pSetup		= gtk_page_setup_new();
	GtkPaperSize* const		pPaper		= gtk_paper_size_new(GTK_PAPER_NAME_A4);
	gtk_page_setup_set_paper_size_and_default_margins(pSetup, pPaper);
	gtk_page_setup_set_orientation(pSetup, GTK_PAGE_ORIENTATION_LANDSCAPE);
	gtk_paper_size_free(pPaper);
	// 印刷の処理は、アプリと同じ wxGtkPrinter を使う-----------------------------------------------
	wxPrintDialogData	dialogData(data);
	SPrintJob			job	= { wxGtkPrinter(&dialogData), &printout };
	GtkPrintOperation* const	pOperation	= gtk_print_operation_new();
	gtk_print_operation_set_print_settings(pOperation, pSettings);
	gtk_print_operation_set_default_page_setup(pOperation, pSetup);
	gtk_print_operation_set_use_full_page(pOperation, TRUE);
	gtk_print_operation_set_export_filename(pOperation, strPath.utf8_str());
	g_signal_connect(pOperation, "begin-print", G_CALLBACK(OnBeginPrint), &job);
	g_signal_connect(pOperation, "draw-page", G_CALLBACK(OnDrawPage), &job);
	const bool	bResult	= gtk_print_operation_run(pOperation, GTK_PRINT_OPERATION_ACTION_EXPORT, nullptr, nullptr)
		== GTK_PRINT_OPERATION_RESULT_APPLY;
	printout.SetDC(nullptr);
	g_object_unref(pOperation);
	g_object_unref(pSetup);
	return bResult;
}
