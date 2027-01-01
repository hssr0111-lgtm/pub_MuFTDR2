#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	SeismicLayoutPanel.h
//	目的		:	グラフ表示設定の「地震」タブ。左に地点の一覧、右に横分割の配置の指定
//	作成		:	2027/01/01	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <wx/colourdata.h>
#include <wx/panel.h>

#include "core/HsSeismicLayout.h"
#include "lib/base/HsArray.h"

class wxButton;
class wxCheckBox;
class wxChoice;
class wxListCtrl;
class wxListEvent;
class wxSizer;
class wxStaticText;
class CHsNumberText;
class CMuFTDRDoc;

//---------------------------------------------------------------------------------------------------------------------
//	目的:	「地震」タブの部品の ID
//---------------------------------------------------------------------------------------------------------------------
enum
{
	ID_LAYOUT_LIST	= wxID_HIGHEST + 1300,	// 地点の一覧
	ID_LAYOUT_ALL,							// 全部
	ID_LAYOUT_NONE,							// 解除
	ID_LAYOUT_CSV,							// CSVに保存
	ID_LAYOUT_ARRANGE,						// 並べ方
	ID_LAYOUT_ORDER,						// 順
	ID_LAYOUT_SCALE,						// 縦軸
	ID_LAYOUT_TIME,							// 時間軸
	ID_LAYOUT_COLUMNS,						// 列数
	ID_LAYOUT_ROWS,							// 1列の地点数
	ID_LAYOUT_PROPORTIONAL,					// 距離に比例した位置
	ID_LAYOUT_WAVE,							// 1波の高さ
	ID_LAYOUT_TRAVEL,						// P波・S波の線
	ID_LAYOUT_PREV,							// 前のページ
	ID_LAYOUT_NEXT,							// 次のページ
	ID_LAYOUT_APPLY,						// 画面の指定ですぐ反映する(親の画面が受ける)
	ID_LAYOUT_ITEM,							// 項目の表示。HS_LAYOUT_ITEMS 個が続く
	ID_LAYOUT_HEIGHT	= ID_LAYOUT_ITEM + HS_LAYOUT_ITEMS,		// 高さの比。同じく続く
	ID_LAYOUT_COLOUR_MODE	= ID_LAYOUT_HEIGHT + HS_LAYOUT_ITEMS,	// 線の色を指定する。同じく続く
	ID_LAYOUT_COLOUR	= ID_LAYOUT_COLOUR_MODE + HS_LAYOUT_ITEMS,	// 指定する線の色。同じく続く
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CSeismicLayoutPanelクラスの宣言、横分割の配置の指定を編集する画面
// [備考]	最大値の一覧は Load で求める。反映は親の画面がする(ID_LAYOUT_APPLY のボタンのイベント)
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CSeismicLayoutPanel : public wxPanel
{
public:
	CSeismicLayoutPanel(wxWindow* pParent, CMuFTDRDoc& doc);

	//	最大値と地点の一覧を、まだなら作る。false は中止か失敗
	bool					Load();
	bool					IsLoaded() const		{ return m_bLoaded;	}
	//	画面の内容の指定
	HsSeismicLayoutOption	GetOption() const;
	//	反映した後に呼ぶ。実際のページにする
	void					OnApplied();

	//	試験用
	wxListCtrl&				GetList()				{ return *m_pList;		}
	wxString				GetPageText() const;
	//	一覧の行の地点の番号
	int						GetRowPoint(long nRow) const;

private:
	wxSizer*	CreateListSide();									// 地点の一覧の側を作る
	wxSizer*	CreateOptionSide(const bool (&abHas)[HS_LAYOUT_ITEMS]);	// 指定の側を作る
	void		FillList();											// 今の並びで一覧を作り直す
	void		SortPoints();										// 並びを作る
	wxString	CellText(int nPoint, int nColumn) const;			// 一覧の欄の文字
	void		SetAllChecks(bool bCheck);
	void		UpdateControls();									// 使えない組を無効にする
	void		UpdatePage();										// ページの表示を作り直す
	void		MoveTo(int nPage);									// ページを移って反映する
	void		SendApply();										// 親の画面に反映を頼む
	void		SaveCsv();
	void		AskItemColour(int nItem);							// 項目の線の色を選ぶ
	void		OnColumn(wxListEvent& event);
	void		OnActivate(wxListEvent& event);
	void		OnCheck(wxListEvent& event);
	void		OnKeyDown(wxKeyEvent& event);
	//	指定で配置した結果の情報。反映はしない
	bool		Preview(const HsSeismicLayoutOption& option, HsSeismicLayoutInfo& info) const;

	CMuFTDRDoc&		m_doc;									// 対象の文書
	// 子ウィンドウはwxが破棄する
	wxListCtrl*		m_pList			= nullptr;				// 地点の一覧
	wxCheckBox*		m_apItem[HS_LAYOUT_ITEMS]	= {};		// 項目の表示。データにない項目は nullptr
	CHsNumberText*	m_apHeight[HS_LAYOUT_ITEMS]	= {};		// 高さの比
	wxCheckBox*		m_apColourMode[HS_LAYOUT_ITEMS]	= {};	// 線の色を指定する。外すと自動
	wxButton*		m_apColour[HS_LAYOUT_ITEMS]	= {};		// 指定する線の色
	wxChoice*		m_pArrange		= nullptr;				// 並べ方
	wxChoice*		m_pOrder		= nullptr;				// 順
	wxChoice*		m_pScale		= nullptr;				// 縦軸
	wxChoice*		m_pTime			= nullptr;				// 時間軸
	wxChoice*		m_pColumns		= nullptr;				// 列数
	CHsNumberText*	m_pRows			= nullptr;				// 1列の地点数
	wxCheckBox*		m_pProportional	= nullptr;				// 距離に比例した位置
	CHsNumberText*	m_pWave			= nullptr;				// 1波の高さ
	wxCheckBox*		m_pTravel		= nullptr;				// P波・S波の線
	wxButton*		m_pPrev			= nullptr;
	wxButton*		m_pNext			= nullptr;
	wxStaticText*	m_pPage			= nullptr;				// 「ページ n / m」

	wxColourData	m_colours;								// 色の選択の画面に、前に作った色を残す
	CHsByteArray	m_abShow;								// 地点ごとの、表示のチェック
	CHsIntArray		m_anRow;								// 一覧の行の順の地点の番号
	bool			m_abInitial[HS_LAYOUT_ITEMS]	= {};	// 開いたときの項目のチェック
	int				m_nSort			= 2;					// 並べ替えの列(初めは距離)
	bool			m_bAscending	= true;
	bool			m_bEvent		= false;				// true:震源の分かる地点がある
	bool			m_bBlock		= true;					// true:並べ方に「項目ごとに全地点をまとめる」がある
	bool			m_bLoaded		= false;
	bool			m_bFilling		= false;				// true:一覧を作っている(チェックのイベントを無視する)
	int				m_nPage			= 0;					// 表示するページ
};
