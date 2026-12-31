#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	DataViews.h
//	目的		:	情報の画面と結果の画面。ページを増やすときは、ページの番号と CreateTable に足す
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <wx/panel.h>

#include <wx/scopedptr.h>

#include "TableGrid.h"
#include "doc/MuFTDRDoc.h"

class CSaveInfoPage;
class CHsTabBook;

//---------------------------------------------------------------------------------------------------------------------
//	目的:	情報の画面のページ
//---------------------------------------------------------------------------------------------------------------------
enum
{
	INFO_FILE,			// ファイル情報
	INFO_CHANNEL,		// チャンネル情報
	INFO_SAVE,			// 表ではない
	INFO_SAVE_CHANNEL,	// 保存情報(チャンネル)
	INFO_PAGES,			// ページ数
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	結果の画面のページ
//			並びは旧版の順
//---------------------------------------------------------------------------------------------------------------------
enum
{
	RESULT_ALL_TREND,		// 全域トレンド
	RESULT_CLIP_TREND,		// 部分トレンド
	RESULT_ALL_TREND_SEL,	// 全域トレンド(選択)
	RESULT_CLIP_TREND_SEL,	// 部分トレンド(選択)
	RESULT_INTEG,			// 積算
	RESULT_AVG,				// 平均
	RESULT_MIN,				// 最小
	RESULT_MAX,				// 最大
	RESULT_STDEV,			// 標準偏差
	RESULT_READ_LINE,		// データ読み取り
	RESULT_HIST2D,			// 2次元頻度
	RESULT_EVENT,			// イベント一覧
	RESULT_PAGES,			// ページ数
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CTableViewクラスの宣言、タブに表を並べる画面
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CTableView : public wxPanel
{
public:
	// 表示しているページの番号
	int				GetPage() const;
	// ページを切り替える。切替の通知は出さない
	void			SelectPage(int nPage);
	//	表のないページには使わない
	CTableGrid&		GetGrid(int nPage)			{ return *m_apGrid[nPage];	}
	bool			HasGrid() const				{ return m_apGrid[GetPage()] != nullptr;	}
	CTableGrid&		GetActiveGrid()				{ return GetGrid(GetPage());	}

protected:
	// タブの部品を作る
	explicit CTableView(wxWindow* pParent);
	// 表のページを末尾に加える
	void			AddPage(const char* pszTitle, unsigned nStyle);
	//	表でないページ。ページは wxWindow の子として作ったものを渡す
	void			AddPanel(wxWindow* pPage, const char* pszTitle);
	CHsTabBook&		GetBook()					{ return *m_pBook;	}

	static constexpr int	MAX_PAGES	= 16;	// ページ数の上限

private:
	// 子ウィンドウはwxが破棄する
	CHsTabBook*		m_pBook				= nullptr;	// タブの部品
	CTableGrid*		m_apGrid[MAX_PAGES]	= {};		// ページごとの表。表のないページは nullptr
	int				m_nPages			= 0;		// 加えたページ数
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CInfoViewクラスの宣言、情報の画面
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CInfoView : public CTableView
{
public:
	//	bAdvanced は拡張編集モード
	// 情報の画面の4ページを作る
	CInfoView(wxWindow* pParent, CMuFTDRDoc& doc, const bool& bAdvanced);
	~CInfoView() override;
	//	表を作り直す
	void			UpdateTables();
	//	編集の後。選択を保ったまま読み直す
	void			Reread();
	//	ページの切替の通知も出す
	void			SelectPage(int nPage);
	//	入力中の内容を確定する
	void			CommitPending();
	//	保存などの後の更新(旧版の UpdateInfoView)。チャンネル情報を表示したことがあれば、軸の範囲を戻す
	void			Renew();
	CSaveInfoPage&	GetSavePage()				{ return *m_pSave;	}

private:
	CMuFTDRDoc&							m_doc;					// 対象の文書
	wxScopedPtr<IHsTableEditor>			m_pFileEditor;			// ファイル情報の表の編集
	wxScopedPtr<IHsTableEditor>			m_pChannelEditor;		// チャンネル情報の表の編集
	wxScopedPtr<IHsTableEditor>			m_pSaveEditor;			// 保存情報(チャンネル)の表の編集
	CSaveInfoPage*						m_pSave	= nullptr;		// 子ウィンドウはwxが破棄する
	bool								m_bChannelShown	= false;	// チャンネル情報を表示したことがある
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CResultViewクラスの宣言、結果の画面
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CResultView : public CTableView
{
public:
	// 結果の画面の全ページを作る
	CResultView(wxWindow* pParent, const CMuFTDRDoc& doc, const bool& bHorizontal, const CHsDateTimeStyle& style);
	// 全ページの表を作り直す
	void			UpdateTables();
	// 1ページの表を作り直す
	void			UpdatePage(int nPage);
	// 4つのトレンドのページを作り直す
	void			UpdateTrendPages();
	void			UpdateStatPages();			// 平均、最小、最大、標準偏差

private:
	// ページの番号に合わせた表を作る
	CHsTableText*	CreateTable(int nPage) const;

	const CMuFTDRDoc&	m_doc;				// 対象の文書
	const bool&			m_bHorizontal;		// 読み取り表の横表示(設定)
	const CHsDateTimeStyle&	m_style;		// 日時の形式(設定)
};
