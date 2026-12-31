//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	UiHost.cpp
//	目的		:	利用者の環境に触れる操作の標準の実装
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "UiHost.h"

#include <cmath>
#include <cstdlib>

#include <wx/clipbrd.h>
#include <wx/colordlg.h>
#include <wx/dataobj.h>
#include <wx/dcprint.h>
#include <wx/dialog.h>
#include <wx/dirdlg.h>
#include <wx/filedlg.h>
#include <wx/log.h>
#include <wx/fontdlg.h>
#include <wx/fontutil.h>
#include <wx/frame.h>
#include <wx/msgdlg.h>
#include <wx/print.h>
#include <wx/printdlg.h>
#include <wx/utils.h>
#include <wx/window.h>

#include "lib/HsGraph/HsExtGraph.h"
#include "platform/HsPlatformGraph.h"
#include "PrintPreview.h"

namespace
{
	CUiHost		s_default;				// 標準の窓口
	CUiHost*	s_pHost	= &s_default;	// 現在の窓口

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ToWxFont
	// [機能]	選択の画面に渡すフォントを作る。大きさは整数のポイントにする
	// [引数]	font	: 図のフォント
	// [戻値]	wxWidgets のフォント
	// [備考]	大きさが 0 なら 10 ポイント、太さが範囲外なら 400 にする
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxFont ToWxFont(const CHsGraphFont& font)
	{
		const int	nPoint	= (std::abs(font.nHeight) + 5) / 10;
		wxFontInfo	info(nPoint > 0 ? nPoint : 10);
		if (!font.strFace.IsEmpty())
		{
			info.FaceName(wxString::FromUTF8(font.strFace.GetData()));
		}
		info.Weight(font.nWeight >= 1 && font.nWeight <= 1000 ? font.nWeight : 400)
			.Italic(font.byItalic != 0).Underlined(font.byUnderline != 0).Strikethrough(font.byStrikeOut != 0);
		return wxFont(info);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FromWxFont
	// [機能]	選んだフォントを図のフォントにする
	// [引数]	font	: wxWidgets のフォント
	// [戻値]	図のフォント。大きさは 1/10ポイント
	// [備考]	文字セットと書体の分類は、Windows でだけ写す
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	CHsGraphFont FromWxFont(const wxFont& font)
	{
		CHsGraphFont	result;
		// 選んだ大きさは画素を経るので、整数のポイントに戻す
		result.nHeight		= static_cast<int>(std::lround(font.GetFractionalPointSize())) * 10;
		result.strFace		= font.GetFaceName().utf8_str().data();
		result.nWeight		= font.GetNumericWeight();
		result.byItalic		= font.GetStyle() == wxFONTSTYLE_NORMAL ? 0 : 255;
		result.byUnderline	= font.GetUnderlined() ? 1 : 0;
		result.byStrikeOut	= font.GetStrikethrough() ? 1 : 0;
#ifdef __WXMSW__
		if (const wxNativeFontInfo* pInfo = font.GetNativeFontInfo())
		{
			result.byCharSet		= pInfo->lf.lfCharSet;
			result.byPitchAndFamily	= pInfo->lf.lfPitchAndFamily;
		}
#endif
		return result;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsMergeFont
// [機能]	フォントの選択の結果を取り込む。利用者が変えた項目だけを font に写す
// [引数]	font	: 書き換えるフォント
//			initial	: 選択の画面の初期値
//			chosen	: 選んだ値
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void HsMergeFont(CHsGraphFont& font, const CHsGraphFont& initial, const CHsGraphFont& chosen)
{
	if (chosen.nHeight != initial.nHeight)
	{
		font.nHeight = chosen.nHeight;
	}
	if (chosen.strFace.Compare(initial.strFace) != 0)
	{
		// 文字セットと書体の分類は、書体とともに変わる
		font.strFace			= chosen.strFace;
		font.byCharSet			= chosen.byCharSet;
		font.byPitchAndFamily	= chosen.byPitchAndFamily;
	}
	if (chosen.nWeight != initial.nWeight)
	{
		font.nWeight = chosen.nWeight;
	}
	if (chosen.byItalic != initial.byItalic)
	{
		font.byItalic = chosen.byItalic;
	}
	if (chosen.byUnderline != initial.byUnderline)
	{
		font.byUnderline = chosen.byUnderline;
	}
	if (chosen.byStrikeOut != initial.byStrikeOut)
	{
		font.byStrikeOut = chosen.byStrikeOut;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsUi
// [機能]	現在の窓口を取得する
// [引数]	なし
// [戻値]	窓口
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CUiHost& HsUi()
{
	return *s_pHost;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsSetUi
// [機能]	窓口を差し替える
// [引数]	pHost	: 使う窓口(所有しない)。nullptr なら標準に戻す
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void HsSetUi(CUiHost* pHost)
{
	s_pHost = pHost ? pHost : &s_default;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CUiHost::Message
// [機能]	メッセージを表示する
// [引数]	pParent	: 親ウィンドウ
//			str		: 表示する文章
//			nIcon	: wxICON_～ のアイコンの指定
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CUiHost::Message(wxWindow* pParent, const wxString& str, long nIcon)
{
	wxMessageBox(str, "MuFTDR2", wxOK | nIcon, pParent);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CUiHost::Confirm
// [機能]	はい/いいえで確認する
// [引数]	pParent	: 親ウィンドウ
//			str		: 表示する文章
// [戻値]	true:はい
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CUiHost::Confirm(wxWindow* pParent, const wxString& str)
{
	return wxMessageBox(str, "MuFTDR2", wxYES_NO | wxICON_QUESTION, pParent) == wxYES;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CUiHost::ConfirmNo
// [機能]	データが失われる操作を確認する。既定は「いいえ」
// [引数]	pParent	: 親ウィンドウ
//			str		: 表示する文章
// [戻値]	true:はい
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CUiHost::ConfirmNo(wxWindow* pParent, const wxString& str)
{
	return wxMessageBox(str, "MuFTDR2", wxYES_NO | wxNO_DEFAULT | wxICON_QUESTION, pParent) == wxYES;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CUiHost::AskSave
// [機能]	保存するかを確認する
// [引数]	pParent	: 親ウィンドウ
//			str		: 表示する文章
// [戻値]	wxYES:保存する、wxNO:保存しない、wxCANCEL:キャンセル
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CUiHost::AskSave(wxWindow* pParent, const wxString& str)
{
	wxMessageDialog	dlg(pParent, str, "MuFTDR2", wxYES_NO | wxCANCEL | wxICON_QUESTION);
	const int	nRet	= dlg.ShowModal();
	return nRet == wxID_YES ? wxYES : nRet == wxID_NO ? wxNO : wxCANCEL;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CUiHost::GetClipboard
// [機能]	クリップボードの文字列を取得する
// [引数]	str	: 文字列の格納先
// [戻値]	true:成功、false:開けないか文字列がない(str は変えない)
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CUiHost::GetClipboard(wxString& str)
{
	if (!wxTheClipboard->Open())
	{
		return false;
	}
	wxTextDataObject	data;
	const bool			bOk	= wxTheClipboard->GetData(data);
	wxTheClipboard->Close();
	if (bOk)
	{
		str = data.GetText();
	}
	return bOk;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CUiHost::SetClipboard
// [機能]	クリップボードに文字列を入れる
// [引数]	str	: 文字列
// [戻値]	true:成功、false:失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CUiHost::SetClipboard(const wxString& str)
{
	if (!wxTheClipboard->Open())
	{
		return false;
	}
	const bool	bOk	= wxTheClipboard->SetData(new wxTextDataObject(str));		// 破棄はwxが行う
	wxTheClipboard->Close();
	return bOk;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CUiHost::SetClipboardPicture
// [機能]	クリップボードに図を入れる
// [引数]	pOwner	: クリップボードの持ち主のウィンドウ。拡張メタファイルのときは必須
//			picture	: 図
// [戻値]	true:成功、false:失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CUiHost::SetClipboardPicture(wxWindow* pOwner, const CHsGraphPicture& picture)
{
	if (!picture.abEmf.IsEmpty() || !picture.abSvg.IsEmpty())
	{
		return pOwner && HsPlatformSetClipboardPicture(*pOwner, picture);
	}
	// ベクターの図がなければ、ビットマップを入れる
	if (!picture.bitmap.IsOk() || !wxTheClipboard->Open())
	{
		return false;
	}
	const bool	bOk	= wxTheClipboard->SetData(new wxBitmapDataObject(picture.bitmap));		// 破棄はwxが行う
	wxTheClipboard->Close();
	return bOk;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CUiHost::IsPrinterReady
// [機能]	印刷に使うプリンターがあるかを調べる
// [引数]	data	: 印刷の設定
// [戻値]	true:ある
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CUiHost::IsPrinterReady([[maybe_unused]] const wxPrintData& data)
{
#ifdef __WXGTK__
	return true;		// 印刷の間しか調べられない。プリンターがなくても、ファイルには印刷できる
#else
	const wxLogNull	noLog;		// 失敗は呼び出し元が知らせる
	wxPrinterDC		dc(data);
	return dc.IsOk();
#endif
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CUiHost::ShowPrintDialog
// [機能]	印刷の設定画面を出す
// [引数]	pParent	: 親ウィンドウ
//			data	: 印刷の設定。OK なら結果を反映する
// [戻値]	true:OK、false:取消
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CUiHost::ShowPrintDialog([[maybe_unused]] wxWindow* pParent, [[maybe_unused]] wxPrintDialogData& data)
{
#ifdef __WXGTK__
	return true;		// GTK は設定と印刷を1つの処理で行うので、RunPrinter が画面を出す
#else
	wxPrintDialog	dlg(pParent, &data);
	if (dlg.ShowModal() != wxID_OK)
	{
		return false;
	}
	data = dlg.GetPrintDialogData();		// 画面が作ったDCは画面が破棄する
	return true;
#endif
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CUiHost::ShowPageSetup
// [機能]	プリンタの設定の画面を出す
// [引数]	pParent	: 親ウィンドウ
//			data	: 用紙などの設定。OK なら結果を反映する
// [戻値]	true:OK、false:取消
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CUiHost::ShowPageSetup(wxWindow* pParent, wxPageSetupDialogData& data)
{
	wxPageSetupDialog	dlg(pParent, &data);
	if (dlg.ShowModal() != wxID_OK)
	{
		return false;
	}
	data = dlg.GetPageSetupDialogData();
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CUiHost::RunPrinter
// [機能]	data のプリンターへ印刷する。Windows は画面を出さず、Linux は設定の画面を出してから印刷する
// [引数]	pParent		: 親ウィンドウ
//			printout	: 印刷する内容
//			data		: 印刷の設定
// [戻値]	wxPrinter の結果。途中の中止は wxPRINTER_CANCELLED
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxPrinterError CUiHost::RunPrinter(wxWindow* pParent, wxPrintout& printout, wxPrintDialogData& data)
{
	const wxLogNull	noLog;		// 失敗は呼び出し元が知らせる
	wxPrinter		printer(&data);
#ifdef __WXGTK__
	if (printer.Print(pParent, &printout, true))
	{
		data = printer.GetPrintDialogData();		// 画面で選んだ設定を、次の印刷でも使う
	}
#else
	printer.Print(pParent, &printout, false);
#endif
	return wxPrinter::GetLastError();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CUiHost::ShowPreview
// [機能]	プレビューを pParent の窓の中に出す
// [引数]	pParent		: 対象のウィンドウ
//			pPreview	: プレビュー。画面が破棄する
// [戻値]	なし
// [備考]	親の窓が wxFrame でなければ、pPreview を破棄して何も出さない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CUiHost::ShowPreview(wxWindow* pParent, wxPrintPreview* pPreview, const wxString&)
{
	wxFrame*	pFrame	= wxDynamicCast(wxGetTopLevelParent(pParent), wxFrame);
	if (!pFrame)
	{
		delete pPreview;
		return;
	}
	new CHsPreviewPanel(*pFrame, pPreview);		// pFrame の子になる
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CUiHost::OpenDocument
// [機能]	ファイルを、関連付けられたアプリケーションで開く
// [引数]	strPath	: ファイルのパス
// [戻値]	true:開いた、false:開けない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CUiHost::OpenDocument(const wxString& strPath)
{
	return wxLaunchDefaultApplication(strPath);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CUiHost::WarpPointer
// [機能]	マウスポインタを移す
// [引数]	window	: 座標の基準のウィンドウ
//			pt		: クライアント座標
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CUiHost::WarpPointer(wxWindow& window, const wxPoint& pt)
{
	window.WarpPointer(pt.x, pt.y);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CUiHost::ShowPopup
// [機能]	右クリックのメニューを出し、指定の位置を元に戻す
// [引数]	window	: メニューを出すウィンドウ
//			menu	: メニュー
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CUiHost::ShowPopup(wxWindow& window, wxMenu& menu)
{
	window.PopupMenu(&menu, m_ptPopup);
	m_ptPopup = wxDefaultPosition;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CUiHost::GetMousePos
// [機能]	window のクライアント座標で表したマウスの位置を取得する
// [引数]	window	: 座標の基準のウィンドウ
//			pt		: 位置の格納先
// [戻値]	常に true
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CUiHost::GetMousePos(wxWindow& window, wxPoint& pt)
{
	pt = window.ScreenToClient(wxGetMousePosition());
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CUiHost::AskFiles
// [機能]	読み込むファイルを複数選ぶ
// [引数]	pParent		: 親ウィンドウ
//			strTitle	: 画面の見出し
//			strFilter	: 拡張子のフィルター
//			strDir		: 最初のフォルダー
//			astrPath	: 選んだパスの格納先
// [戻値]	true:選んだ、false:取消
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CUiHost::AskFiles(wxWindow* pParent, const wxString& strTitle, const wxString& strFilter, const wxString& strDir,
	wxArrayString& astrPath)
{
	wxFileDialog	dlg(pParent, strTitle, strDir, wxString(), strFilter,
		wxFD_OPEN | wxFD_FILE_MUST_EXIST | wxFD_MULTIPLE);
	if (dlg.ShowModal() != wxID_OK)
	{
		return false;
	}
	dlg.GetPaths(astrPath);
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CUiHost::AskFolder
// [機能]	フォルダーを選ぶ
// [引数]	pParent		: 親ウィンドウ
//			strTitle	: 画面の見出し
//			strDir		: 最初のフォルダー
// [戻値]	選んだフォルダー。取消は空
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxString CUiHost::AskFolder(wxWindow* pParent, const wxString& strTitle, const wxString& strDir)
{
	wxDirDialog	dlg(pParent, strTitle, strDir);
	return dlg.ShowModal() == wxID_OK ? dlg.GetPath() : wxString();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CUiHost::ShowModal
// [機能]	設定画面を開く
// [引数]	dlg	: 画面
// [戻値]	wxDialog::ShowModal の戻値
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CUiHost::ShowModal(wxDialog& dlg)
{
	return dlg.ShowModal();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CUiHost::AskFile
// [機能]	ファイルを1つ選ぶ
// [引数]	pParent		: 親ウィンドウ
//			strTitle	: 画面の見出し
//			strFilter	: 拡張子のフィルター
//			strDir		: 最初のフォルダー
//			strName		: 最初のファイル名
//			bSave		: true:保存先の選択(上書きは確認する)、false:読み込むファイルの選択
// [戻値]	選んだパス。取消は空
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxString CUiHost::AskFile(wxWindow* pParent, const wxString& strTitle, const wxString& strFilter, const wxString& strDir,
	const wxString& strName, bool bSave)
{
	wxFileDialog	dlg(pParent, strTitle, strDir, strName, strFilter,
		bSave ? wxFD_SAVE | wxFD_OVERWRITE_PROMPT : wxFD_OPEN | wxFD_FILE_MUST_EXIST);
	return dlg.ShowModal() == wxID_OK ? dlg.GetPath() : wxString();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CUiHost::AskSaveFile
// [機能]	保存先を選ぶ
// [引数]	pParent		: 親ウィンドウ
//			strTitle	: 画面の見出し
//			strFilter	: 拡張子のフィルター
//			strDir		: 最初のフォルダー
//			strName		: 最初のファイル名
//			nFilter		: 0 から始まるフィルターの番号。選んだ番号を返す
// [戻値]	選んだパス。取消は空(nFilter は変えない)
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxString CUiHost::AskSaveFile(wxWindow* pParent, const wxString& strTitle, const wxString& strFilter,
	const wxString& strDir, const wxString& strName, int& nFilter)
{
	wxFileDialog	dlg(pParent, strTitle, strDir, strName, strFilter, wxFD_SAVE | wxFD_OVERWRITE_PROMPT);
	dlg.SetFilterIndex(nFilter);
	if (dlg.ShowModal() != wxID_OK)
	{
		return wxString();
	}
	nFilter = dlg.GetFilterIndex();
	return dlg.GetPath();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CUiHost::IsAltDown
// [機能]	Alt キーが押されているかを調べる
// [引数]	なし
// [戻値]	true:押されている
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CUiHost::IsAltDown()
{
	return wxGetKeyState(WXK_ALT);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CUiHost::IsShiftDown
// [機能]	Shift キーが押されているかを調べる
// [引数]	なし
// [戻値]	true:押されている
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CUiHost::IsShiftDown()
{
	return wxGetKeyState(WXK_SHIFT);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CUiHost::AskColour
// [機能]	色を選ぶ
// [引数]	pParent	: 親ウィンドウ
//			dwColor	: 入力は現在の色、出力は選んだ色(0xRRGGBB)
// [戻値]	true:選んだ、false:取消
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CUiHost::AskColour(wxWindow* pParent, uint32_t& dwColor)
{
	wxColourData	data;
	data.SetColour(wxColour((dwColor >> 16) & 0xFF, (dwColor >> 8) & 0xFF, dwColor & 0xFF));
	data.SetChooseFull(true);
	wxColourDialog	dlg(pParent, &data);
	if (dlg.ShowModal() != wxID_OK)
	{
		return false;
	}
	const wxColour	colour	= dlg.GetColourData().GetColour();
	dwColor = (static_cast<uint32_t>(colour.Red()) << 16) | (static_cast<uint32_t>(colour.Green()) << 8) | colour.Blue();
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CUiHost::AskFont
// [機能]	図のフォント(LOGFONT の14欄)を選ぶ
// [引数]	pParent		: 親ウィンドウ
//			font		: 入力は現在のフォント、出力は変えた項目を反映したフォント。大きさは 1/10ポイント
//			bEffects	: true:下線と取消し線も選べる
// [戻値]	true:選んだ、false:取消(font は変えない)
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CUiHost::AskFont(wxWindow* pParent, CHsGraphFont& font, bool bEffects)
{
	wxFontData		data;
	const wxFont	initial	= ToWxFont(font);
	data.SetInitialFont(initial);
	data.EnableEffects(bEffects);
	wxFontDialog	dlg(pParent, data);
	if (dlg.ShowModal() != wxID_OK)
	{
		return false;
	}
	HsMergeFont(font, FromWxFont(initial), FromWxFont(dlg.GetFontData().GetChosenFont()));
	return true;
}
