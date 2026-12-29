#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	HsTestLinux.h
//	目的		:	画面の試験のうち、GTK と X11 を直接使う処理の宣言
//	作成		:	2026/12/27	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class wxDC;
class wxPrintout;
class wxString;
class wxWindow;

// 表示中のウィンドウを、キー入力を受ける状態にする
void	HsTestActivate(wxWindow& window);
// ウィンドウの内容を dc に描く
void	HsTestDraw(wxWindow& window, wxDC& dc);
// 画面を出さずに、A4 横の PDF のファイルへ印刷する。成功なら true
bool	HsTestPrintPdf(wxPrintout& printout, const wxString& strPath);
// GTK の標準の画面(メッセージなど)を閉じる
void	HsTestCloseNative();
