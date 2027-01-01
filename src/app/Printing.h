#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	Printing.h
//	目的		:	グラフの印刷とプレビュー、プリンタの設定、図としてのコピー。
//					印刷とプレビューは、文書と表示範囲を書き換えない。画面とプリンターに触れる操作は HsUi() を通す
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include <wx/cmndata.h>
#include <wx/print.h>
#include <wx/string.h>

#include "ExtGraphRenderer.h"
#include "GraphRenderer.h"
#include "core/HsDispLimit.h"

constexpr int		HS_PRINT_FONT_SIZE	= 110;		// 印刷の文字の大きさ(1/10ポイント)の既定
constexpr int		HS_CLIP_FONT_SIZE	= 200;		// 図のコピーの文字の大きさの既定
constexpr int64_t	HS_PRINT_MAX_PAGES	= 999999;	// これを超える印刷はしない

// ---- 通常グラフのページの範囲 ----
//	全域印刷(bFull)は、表示中の幅ずつデータの先頭から。そうでなければ1ページ
int64_t	HsGraphPrintPages(int64_t nSteps, int64_t nStart, int64_t nEnd, bool bFull);
//	nPage(1から)に描くデータ番号(両端を含む)。nTo はデータより後のことがある。ページがなければ false
bool	HsGraphPrintRange(int64_t nSteps, int64_t nStart, int64_t nEnd, bool bFull, int64_t nPage,
			int64_t& nFrom, int64_t& nTo);
//	通常グラフを描く矩形。上に10mmを空ける。nPpiY は縦の解像度
wxRect	HsGraphPrintRect(const wxSize& sizePage, int nPpiY);

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsPrintSettingsクラスの宣言、印刷の用紙の設定を持つ
// [備考]	起動時は A4 の横。INIには保存しない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsPrintSettings
{
public:
	CHsPrintSettings();

	const wxPrintData&	GetPrintData() const					{ return m_data;	}	// 保持している設定
	void				SetPrintData(const wxPrintData& data)	{ m_data = data;	}	// 設定を置き換える
	//	印刷に使う設定。bLandscape なら横向き、bPortrait なら縦向きにする(設定は変えない)
	wxPrintData			MakePrintData(bool bLandscape, bool bPortrait = false) const;

private:
	wxPrintData			m_data;	// 用紙の設定
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsPrintoutクラスの宣言、通常グラフ、詳細グラフ、表の印刷の基底クラス
// [備考]	ページは、プリンターの画素の座標で描く。プレビューもプリンターと同じ座標になる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsPrintout : public wxPrintout
{
public:
	explicit CHsPrintout(const wxString& strTitle) : wxPrintout(strTitle) {}

	//	同じ内容の新しい印刷。呼び出し元が破棄する
	virtual CHsPrintout*	Clone() const = 0;
	//	印刷するものがない(データがない)
	virtual bool			IsEmpty() const				{ return false;	}
	virtual bool			ForcesLandscape() const		{ return false;	}
	virtual bool			ForcesPortrait() const		{ return false;	}
	//	印刷の設定画面で指定できる最後のページ
	virtual int				GetDialogMaxPage() const	{ return static_cast<int>(HS_PRINT_MAX_PAGES);	}

	//	用意した後のページ数。HS_PRINT_MAX_PAGES を超えることがある
	int64_t					GetPageCount() const		{ return m_nPages;			}
	bool					IsTooLarge() const			{ return m_nPages > HS_PRINT_MAX_PAGES;	}
	bool					IsOutOfMemory() const		{ return m_bOutOfMemory;	}

	void					OnPreparePrinting() override;
	bool					OnBeginDocument(int nStartPage, int nEndPage) override;
	void					GetPageInfo(int* pnMin, int* pnMax, int* pnFrom, int* pnTo) override;
	bool					HasPage(int nPage) override;
	bool					OnPrintPage(int nPage) override;

protected:
	//	ページ数を求める(1以上)。sizePage は画素、sizePpi は解像度
	virtual int64_t			Prepare(wxDC& dc, const wxSize& sizePage, const wxSize& sizePpi) = 0;
	//	nPage は 1 ～ ページ数
	virtual void			DrawPage(wxDC& dc, int64_t nPage, const wxSize& sizePage, const wxSize& sizePpi) = 0;

private:
	int64_t					m_nPages		= 1;		// ページ数
	bool					m_bOutOfMemory	= false;	// true:描くメモリが足りなかった
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsGraphPrintoutクラスの宣言、通常グラフを印刷する
// [備考]	data は印刷とプレビューの間、変えないこと。cfg と表示制限は複製して持つ
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsGraphPrintout : public CHsPrintout
{
public:
	//	option の pLimit、bDelay、nFontSize(印刷用の大きさ)、pDateStyle、pOverlay を使う
	CHsGraphPrintout(const CHsDataMF& data, const CHsLineChartCfgArray& cfg, int64_t nStart, int64_t nEnd,
		const SRenderOption& option, const wxString& strPath, bool bFull);

	// 内容の複製、ダイアログの最後のページ、ページ数、描画
	CHsPrintout*	Clone() const override;
	bool			IsEmpty() const override			{ return m_data.GetChannels() <= 0 || m_data.GetSteps() <= 0;	}
	bool			ForcesLandscape() const override	{ return true;	}
	int				GetDialogMaxPage() const override;

protected:
	int64_t			Prepare(wxDC& dc, const wxSize& sizePage, const wxSize& sizePpi) override;
	void			DrawPage(wxDC& dc, int64_t nPage, const wxSize& sizePage, const wxSize& sizePpi) override;

private:
	const CHsDataMF&		m_data;			// 印刷するデータ
	CHsLineChartCfgArray	m_cfg;			// 表示設定の複製
	CHsDispLimit			m_limit;		// 表示制限の複製
	bool					m_bLimit;		// true:表示制限がある
	int64_t					m_nStart;		// 表示範囲の最初のデータ番号
	int64_t					m_nEnd;			// 表示範囲の最後のデータ番号
	bool					m_bDelay;		// true:遅れ時間を補正する
	int						m_nFontSize;	// 文字の大きさ(1/10ポイント)
	wxString				m_strPath;		// データのパス。ページの下に書く
	bool					m_bFull;		// true:全域印刷
	CHsDateTimeStyle		m_dateStyle;	// 日時の形式の複製
	bool					m_bDate;		// true:下部に日時も書く
	bool					m_bOverlay;		// true:重ねて描くものがある
	HsSeismicOverlay		m_overlay;		// 重ねて描くものの複製
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsExtGraphPrintoutクラスの宣言、詳細グラフを1ページで印刷する
// [備考]	pData と context の参照先は印刷とプレビューの間、変えないこと
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsExtGraphPrintout : public CHsPrintout
{
public:
	CHsExtGraphPrintout(const CHsExtGraph& graph, const CHsDataMF* pData, const CHsExtGraphContext& context,
		const wxString& strPath);

	CHsPrintout*	Clone() const override;
	bool			IsEmpty() const override			{ return !m_pData || m_pData->GetChannels() <= 0;	}
	//	向きは、図の用紙に合わせる
	bool			ForcesLandscape() const override	{ return !ForcesPortrait();	}
	bool			ForcesPortrait() const override;
	int				GetDialogMaxPage() const override	{ return 1;		}

protected:
	int64_t			Prepare(wxDC&, const wxSize&, const wxSize&) override		{ return 1;	}
	void			DrawPage(wxDC& dc, int64_t nPage, const wxSize& sizePage, const wxSize& sizePpi) override;

private:
	CHsExtGraph				m_graph;		// 詳細グラフの定義の複製
	const CHsDataMF*		m_pData;		// データ。nullptr はなし
	CHsExtGraphContext		m_context;		// 詳細グラフを描くときの情報
	wxString				m_strPath;		// 印刷ジョブの名前にする
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsPrintPreviewクラスの宣言、印刷プレビュー
// [備考]	「印刷」は HsPrint と同じ手順にする(横向きの強制を保つ)
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsPrintPreview : public wxPrintPreview
{
public:
	//	pView、pForPrint は破棄を引き受ける。settings はプレビューより長く残ること
	CHsPrintPreview(CHsPrintout* pView, CHsPrintout* pForPrint, const wxPrintData& data, CHsPrintSettings& settings);

	bool	Print(bool bInteractive) override;

private:
	CHsPrintSettings&	m_settings;		// 印刷の設定の参照先
	const CHsPrintout*	m_pSource;		// 基底クラスが破棄する
};

// ---- メニューから呼ぶ操作。失敗はここで知らせる ----
//	印刷の設定画面を出して印刷する。印刷したら true。取消とデータがないときは何も知らせない
bool	HsPrint(wxWindow* pParent, const CHsPrintout& source, CHsPrintSettings& settings);
//	プレビューの窓を開く。settings は窓より長く残ること
bool	HsPrintPreview(wxWindow* pParent, const CHsPrintout& source, CHsPrintSettings& settings);
//	プリンタの設定
bool	HsPrinterSetup(wxWindow* pParent, CHsPrintSettings& settings);

//	通常グラフの「図としてコピー」。option.nFontSize にはコピー用の大きさを指定する
bool	HsCopyGraphPicture(wxWindow* pParent, const CHsDataMF& data, const CHsLineChartCfgArray& cfg, int64_t nStart,
			int64_t nEnd, const SRenderOption& option);
//	1ページの図の「図としてコピー」。大きさは sizeHm (0.01mm)
bool	HsCopyPagePicture(wxWindow* pParent, const IHsPageContent& content, const wxSize& sizeHm);
//	詳細グラフの「図としてコピー」
bool	HsCopyExtGraphPicture(wxWindow* pParent, const CHsExtGraph& graph, const CHsDataMF* pData,
			const CHsExtGraphContext& context);
