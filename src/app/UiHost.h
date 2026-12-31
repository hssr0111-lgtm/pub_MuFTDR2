#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	UiHost.h
//	目的		:	利用者の環境に触れる操作(メッセージ、クリップボード、マウスの移動など)の窓口。
//					試験では差し替えて、利用者の環境を変えないようにする
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include <wx/gdicmn.h>
#include <wx/prntbase.h>
#include <wx/string.h>

struct CHsGraphFont;
class wxArrayString;
struct CHsGraphPicture;
class wxDialog;
class wxMenu;
class wxWindow;

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CUiHostクラスの宣言、利用者の環境に触れる操作の窓口
//			メッセージ、クリップボード、印刷、ファイルや色の選択などを受け持つ
// [備考]	試験では派生クラスに差し替えて、利用者の環境を変えないようにする
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CUiHost
{
public:
	virtual ~CUiHost() = default;

	virtual void	Message(wxWindow* pParent, const wxString& str, long nIcon);	// メッセージを表示する
	virtual bool	Confirm(wxWindow* pParent, const wxString& str);		// はい/いいえ
	//	データが失われる操作の確認。既定は「いいえ」
	virtual bool	ConfirmNo(wxWindow* pParent, const wxString& str);
	//	保存する(wxYES)、保存しない(wxNO)、キャンセル(wxCANCEL)
	virtual int		AskSave(wxWindow* pParent, const wxString& str);
	virtual bool	GetClipboard(wxString& str);		// クリップボードの文字列を取得する
	virtual bool	SetClipboard(const wxString& str);	// クリップボードに文字列を入れる
	//	クリップボードの内容を図にする
	virtual bool	SetClipboardPicture(wxWindow* pOwner, const CHsGraphPicture& picture);
	//	印刷に使うプリンターがあるか
	virtual bool	IsPrinterReady(const wxPrintData& data);
	//	印刷の設定画面。OK なら data に反映して true
	virtual bool	ShowPrintDialog(wxWindow* pParent, wxPrintDialogData& data);
	//	プリンタの設定の画面。OK なら data に反映して true
	virtual bool	ShowPageSetup(wxWindow* pParent, wxPageSetupDialogData& data);
	//	画面を出さずに data のプリンターへ印刷する。途中の中止は wxPRINTER_CANCELLED
	virtual wxPrinterError	RunPrinter(wxWindow* pParent, wxPrintout& printout, wxPrintDialogData& data);
	//	プレビューを pParent の窓の中に出す。pPreview は画面が破棄する
	virtual void	ShowPreview(wxWindow* pParent, wxPrintPreview* pPreview, const wxString& strTitle);
	//	ファイルを、関連付けられたアプリケーションで開く
	virtual bool	OpenDocument(const wxString& strPath);
	virtual void	WarpPointer(wxWindow& window, const wxPoint& pt);	// マウスポインタを移す
	virtual bool	IsAltDown();										// Alt キーが押されているか
	virtual bool	IsShiftDown();										// Shift キーが押されているか
	virtual void	ShowPopup(wxWindow& window, wxMenu& menu);			// 右クリックのメニューを出す
	//	次の ShowPopup で出す位置(window のクライアント座標)。wxDefaultPosition ならマウスの位置
	void			SetPopupPosition(const wxPoint& pt)		{ m_ptPopup = pt;	}
	wxPoint			GetPopupPosition() const				{ return m_ptPopup;	}
	//	ファイルの読込の途中で呼ぶ。false なら中止
	virtual bool	OnLoadProgress(int64_t, int64_t)		{ return true;	}
	//	コピーの途中で呼ぶ。false なら中止
	virtual bool	OnCopyProgress(int64_t, int64_t)		{ return true;	}
	//	解析(演算、統計、積算、フィルター、2次元頻度)の途中で呼ぶ。false なら中止
	virtual bool	OnAnalProgress(int64_t, int64_t)		{ return true;	}
	//	保存の途中で呼ぶ。false なら中止
	virtual bool	OnSaveProgress(int64_t, int64_t)		{ return true;	}
	//	データの結合と編集、読み取り線の自動追加の途中で呼ぶ。false なら中止
	virtual bool	OnEditProgress(int64_t, int64_t)		{ return true;	}
	//	一括処理と一括追加の途中で呼ぶ。引数は処理中のファイル内の進み。false なら中止
	virtual bool	OnBatchProgress(int64_t, int64_t)		{ return true;	}
	//	window のクライアント座標で表したマウスの位置。分からなければ false
	virtual bool	GetMousePos(wxWindow& window, wxPoint& pt);
	//	読み込むファイルを複数選ぶ。取消は false
	virtual bool	AskFiles(wxWindow* pParent, const wxString& strTitle, const wxString& strFilter, const wxString& strDir,
							wxArrayString& astrPath);
	//	フォルダーの選択。取消は空
	virtual wxString	AskFolder(wxWindow* pParent, const wxString& strTitle, const wxString& strDir);
	//	設定画面を開く。戻値は ShowModal と同じ
	virtual int		ShowModal(wxDialog& dlg);
	//	ファイル選択。取消は空
	virtual wxString	AskFile(wxWindow* pParent, const wxString& strTitle, const wxString& strFilter, const wxString& strDir,
							const wxString& strName, bool bSave);
	//	保存先の選択。nFilter は 0 から始まるフィルターの番号で、選んだ番号を返す。取消は空
	virtual wxString	AskSaveFile(wxWindow* pParent, const wxString& strTitle, const wxString& strFilter, const wxString& strDir,
							const wxString& strName, int& nFilter);
	//	色(0xRRGGBB)の選択。取消は false
	virtual bool	AskColour(wxWindow* pParent, uint32_t& dwColor);
	//	図のフォント(LOGFONT の14欄)の選択。nHeight は 1/10ポイント。取消は false で、何も変えない。
	//	bEffects なら下線と取消し線も選べる
	virtual bool	AskFont(wxWindow* pParent, CHsGraphFont& font, bool bEffects);

private:
	wxPoint			m_ptPopup	= wxDefaultPosition;	// 次の ShowPopup で出す位置
};

//	フォントの選択の結果を取り込む。initial は選択の画面の初期値、chosen は選んだ値で、
//	利用者が変えた項目だけを font に写す
void	HsMergeFont(CHsGraphFont& font, const CHsGraphFont& initial, const CHsGraphFont& chosen);

CUiHost&	HsUi();	// 現在の窓口を取得する
//	nullptr なら標準に戻す
void		HsSetUi(CUiHost* pHost);
