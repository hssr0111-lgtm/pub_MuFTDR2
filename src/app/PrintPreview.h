#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	PrintPreview.h
//	目的		:	メインウィンドウの中に出す印刷プレビュー。画面の構成と操作は MFC の CPreviewView に合わせる
//	作成		:	2026/12/24	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <wx/bitmap.h>
#include <wx/panel.h>
#include <wx/print.h>
#include <wx/scopedptr.h>

class wxButton;
class wxFrame;
class wxMenuBar;

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsPreviewPanelクラスの宣言、メインウィンドウの中に印刷プレビューを表示して操作する
// [備考]	開いている間は、frame のメニュー、ツールバー、通常の画面を隠す。閉じると元に戻して自分を破棄する
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsPreviewPanel : public wxPanel
{
public:
	static constexpr int	ID_PAGES	= wxID_PREVIEW_FIRST;	// 1ページと2ページの切替え
	// 表示の倍率。全体、中間、拡大の順
	enum EZoom { ZOOM_OUT, ZOOM_MIDDLE, ZOOM_IN };

	//	pPreview は破棄を引き受ける
	CHsPreviewPanel(wxFrame& frame, wxPrintPreview* pPreview);
	~CHsPreviewPanel() override;

	//	2ページ表示の設定。変えると nPages(1か2)に書き戻す。nPages はこの画面より長く残ること
	void		UsePageSetting(int& nPages);
	// 画面を元に戻して閉じる
	void		ClosePreview();
	bool		IsClosed() const			{ return m_bClosed;	}	// 閉じる処理を始めたか

	int			GetCurrentPage() const		{ return m_nPage;	}	// 表示中の(左の)ページ番号
	//	画面に並べるページ数
	int			GetShownPages() const		{ return m_eZoom == ZOOM_OUT ? m_nPages : 1;	}
	EZoom		GetZoom() const				{ return m_eZoom;	}		// 表示の倍率
	wxWindow&	GetCanvas() const			{ return *m_pCanvas;	}	// 用紙を描く部分

private:
	//	画面に置いた用紙。rect は枠を含み、origin は画面の上の位置
	struct SPaper
	{
		wxRect		rect;		// 枠を含む用紙の位置
		wxRect		page;		// 印字できる範囲
		double		dScale;		// 画面の上の実寸に対する比
	};

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	画面の位置ごとに、描いたページの画像を覚えておく
	//-----------------------------------------------------------------------------------------------------------------
	struct SCache
	{
		int			nPage	= 0;	// 描いてあるページ番号。0 はなし
		wxBitmap	bitmap;			// ページの画像
	};

	// 画面の上のボタンを作る
	wxButton*	NewButton(int nId, const char* pszLabel);
	// メニュー、ツールバー、通常の画面を隠して、この画面を出す
	void		HideFrame();
	// HideFrame で隠したものを元に戻す
	void		RestoreFrame();
	// 印刷して、プレビューを閉じる
	void		Print();
	// nDelta ページ進む。負は戻る
	void		TurnPage(int nDelta);
	// 1ページと2ページの表示を切り替える
	void		TogglePages();
	//	nSlot は画面の何枚目か。pt は用紙の左上からの位置(実寸)で、拡大するときに中央にする
	void		SetZoom(EZoom eZoom, int nSlot = 0, const wxPoint2DDouble& pt = wxPoint2DDouble());
	//	ボタン、スクロールバー、ステータスバーを合わせて描き直す
	void		UpdateView();
	// 倍率に合わせて、スクロールバーを設定する
	void		UpdateScrollbars();
	// 画面の nSlot 枚目の用紙の位置と大きさ
	SPaper		Paper(int nSlot, EZoom eZoom) const;
	//	画面の上の用紙の位置(スクロールと中央寄せを含む)
	wxPoint		Origin() const;
	int			FindPaper(const wxPoint& pt) const;		// なければ -1
	// ページを size の画像に描く
	wxBitmap	Render(int nPage, const wxSize& size);

	// 描画、スクロール、キーのイベント
	void		OnPaint(wxPaintEvent& event);
	void		OnScroll(wxScrollWinEvent& event);
	void		OnKey(wxKeyEvent& event);

	wxFrame&						m_frame;				// 表示先のウィンドウ
	wxScopedPtr<wxPrintPreview>		m_pPreview;				// プレビュー。印刷の内容と用紙の情報を持つ
	wxWindow*						m_pCanvas	= nullptr;	// 用紙を描く部分
	wxButton*						m_pPrint	= nullptr;	// 「印刷」ボタン
	wxButton*						m_pNext		= nullptr;	// 「次ページ」ボタン
	wxButton*						m_pPrev		= nullptr;	// 「前ページ」ボタン
	wxButton*						m_pTwo		= nullptr;	// 1ページと2ページの切替えのボタン
	wxButton*						m_pZoomIn	= nullptr;	// 「拡大」ボタン
	wxButton*						m_pZoomOut	= nullptr;	// 「縮小」ボタン

	// 隠したもの
	wxMenuBar*						m_pMenu		= nullptr;	// frame から外したメニューバー
	wxWindowList					m_hidden;				// 隠した子ウィンドウ
	bool							m_bToolBar	= false;	// ツールバーを表示していたか
	bool							m_bRestored	= false;	// true:画面を元に戻した
	wxString						m_strStatus;			// 開く前のステータスバーの文字列

	int*							m_pnSetting	= nullptr;	// 2ページ表示の設定の書き戻し先。nullptr はなし
	int								m_nPages	= 1;		// 全体表示で並べる数
	int								m_nPage		= 1;		// 表示中の(左の)ページ番号
	int								m_nMin		= 1;		// 最初のページ番号
	int								m_nMax		= 1;		// 最後のページ番号
	EZoom							m_eZoom		= ZOOM_OUT;	// 表示の倍率
	wxPoint							m_scroll;				// 拡大中のスクロール位置(画素)
	SCache							m_aCache[2];			// 左右のページの画像
	bool							m_bClosed	= false;	// true:閉じる処理を始めた
};
