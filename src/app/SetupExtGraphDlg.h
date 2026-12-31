#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	SetupExtGraphDlg.h
//	目的		:	詳細グラフの表示設定と、軸線の設定
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include <wx/dialog.h>
#include <wx/dynarray.h>

#include "lib/HsGraph/HsExtGraph.h"
#include "lib/HsMeas/HsDataMF.h"

class wxButton;
class wxCheckBox;
class wxChoice;
class CHsDlgGrid;
class wxGridEvent;
class wxSizer;
class wxTextCtrl;

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	IExtGraphCfgTargetクラスの宣言、設定の画面がファイルを扱うときの相手
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class IExtGraphCfgTarget
{
public:
	virtual ~IExtGraphCfgTarget() = default;
	//	.grp ファイルを選ぶ。取消は空
	virtual wxString	AskExtGraphPath(wxWindow* pParent, bool bSave) = 0;
	//	読み込んだ(bLoaded)か保存したファイル。履歴に加える
	virtual void		OnExtGraphFile(const wxString& strPath, bool bLoaded) = 0;
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CExtAxisStyleDlgクラスの宣言、軸線の太さ、目盛の長さと色を設定する
// [備考]	全軸で共通
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CExtAxisStyleDlg : public wxDialog
{
public:
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	入力欄の数とコントロールの番号
	//-----------------------------------------------------------------------------------------------------------------
	enum
	{
		FIELDS		= 5,						// 数値の入力欄の数
		ID_FIELD	= wxID_HIGHEST + 940,		// FIELDS 個が続く
		ID_COLOR	= ID_FIELD + FIELDS,
	};

	// style の内容を表示する
	CExtAxisStyleDlg(wxWindow* pParent, const CHsExtGraphStyle& style);

	const CHsExtGraphStyle&	GetStyle() const	{ return m_style;	}	// ShowModal() が wxID_OK のとき有効

private:
	// 入力欄を m_style に取り込む。誤りがあれば知らせて false
	bool	ReadControls();

	CHsExtGraphStyle	m_style;						// 編集中の設定
	wxTextCtrl*			m_apField[FIELDS]	= {};		// 子ウィンドウはwxが破棄する
	wxString			m_astrShown[FIELDS];			// 表示した文字列。変わっていない欄は元の値を保つ
	wxButton*			m_pColor			= nullptr;	// 色を選ぶボタン
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CSetupExtGraphDlgクラスの宣言、詳細グラフの表示設定の画面
// [備考]	設定の写しを編集し、呼び出し元は ShowModal() が wxID_OK のときだけ取り出す
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CSetupExtGraphDlg : public wxDialog
{
public:
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	コントロールの番号
	//-----------------------------------------------------------------------------------------------------------------
	enum
	{
		ID_LAYER_GRID	= wxID_HIGHEST + 950,
		ID_SERIES_GRID,
		ID_FROM,
		ID_UNIT,
		ID_ADD_LAYER,
		ID_DEL_LAYER,
		ID_ADD_DATA,
		ID_DEL_DATA,
		ID_LEGEND_FONT,
		ID_AXIS_STYLE,
		ID_LABEL_FONT,
		ID_TICK_FONT,
		ID_SELECT_TAG,
		ID_SELECT_COLOR,
		ID_LOAD,
		ID_SAVE,
		ID_PAPER,
		ID_DEFAULT,
		ID_ALIGN_TITLES,
	};

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	層の表の列。0行目はX軸で、位置と高さは全層の左端と幅
	//-----------------------------------------------------------------------------------------------------------------
	enum
	{
		LAYER_POS,
		LAYER_HEIGHT,
		LAYER_TITLE,
		LAYER_FROM,
		LAYER_TO,
		LAYER_INC,
		LAYER_MINOR,
		LAYER_FORMAT,
		LAYER_DECIMAL,
		LAYER_LABEL_FONT,
		LAYER_TICK_FONT,
		LAYER_COLS,
	};

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	データの表の欄。読み取り線の列は読取り線詳細グラフだけにある(GetSeriesColumn)
	//-----------------------------------------------------------------------------------------------------------------
	enum
	{
		SERIES_ITEM,
		SERIES_LINE,
		SERIES_LAYER,
		SERIES_SLOPE,
		SERIES_OFFSET,
		SERIES_COLOR,
		SERIES_WIDTH,
		SERIES_COMMENT,
		SERIES_FIELDS,
	};

	//	nStart は時間軸の開始位置(データ番号)。data は1点以上あること
	CSetupExtGraphDlg(wxWindow* pParent, const CHsDataMF& data, const CHsExtGraph& graph, int nViewMode,
		int nTimeMode, int64_t nStart, IExtGraphCfgTarget& target);

	const CHsExtGraph&	GetGraph() const		{ return m_graph;		}	// 編集した設定
	int					GetTimeMode() const		{ return m_nTimeMode;	}	// 時間軸の単位
	int64_t				GetStartPos() const		{ return m_nStart;		}	// 時間軸の開始位置(データ番号)

	//	設定ファイルの内容を画面に取り込む。読めなければ false
	bool		LoadGrpFile(const wxString& strPath);
	//	入力に誤りがあれば知らせて true。書けなければ false
	bool		SaveGrpFile(const wxString& strPath);
	int			GetSeriesColumn(int nField) const	{ return m_anColumn.Index(nField);	}	// なければ -1

private:
	// 層の表とデータの表を作る
	void		CreateLayerGrid();
	void		CreateSeriesGrid();
	// 中段と、その中の時間軸の行、凡例フォントの行、追加と削除のボタンを作る
	wxSizer*	CreateMiddle();
	wxSizer*	CreateTimeRow();
	wxSizer*	CreatePaperRow();
	wxSizer*	CreateLegendRow();
	wxSizer*	CreateAddButtons();
	// フォント、項目、線色を選ぶボタンの行を作る
	wxSizer*	CreateExtraButtons();
	// 下のボタン列を作る。pOk に OK ボタンを返す
	wxSizer*	CreateBottom(wxButton*& pOk);
	// イベントの登録
	void		BindEvents();
	void		BindGridEvents();
	// 設定の読込と保存のボタン
	void		OnLoad(wxCommandEvent& event);
	void		OnSave(wxCommandEvent& event);
	// 表のクリックとダブルクリック
	void		OnLayerDClick(wxGridEvent& event);
	void		OnSeriesClick(wxGridEvent& event);
	// m_graph と開始位置を画面に表示する
	void		ShowAll();
	void		ShowLayers();
	void		ShowSeries();
	// 項目の欄の変更
	void		OnSeriesChanged(wxGridEvent& event);
	// 時間軸開始位置と凡例フォントの表示
	void		ShowFrom();
	void		ShowLegendFont();
	//	用紙の選択を表示する
	void		ShowPaper();
	//	用紙の選択と「既定に戻す」
	void		OnPaper();
	void		LoadBuiltinSettings();
	//	読み込んだ設定と X軸の単位を画面に取り込む
	void		TakeSettings(const CHsExtGraph& graph, int nTimeMode);
	//	表と入力欄の内容を m_graph に取り込む。誤りがあれば知らせて false で、何も変えない
	bool		ReadControls();
	//	文字列が表示したままなら何もしない。受け付けない入力は、条件を strError に入れて false
	bool		ApplyLayerCell(int nRow, int nCol, const wxString& str, CHsExtGraph& graph, wxString& strError) const;
	bool		ApplySeriesCell(int nRow, int nField, const wxString& str, CHsExtGraph& graph, wxString& strError) const;
	//	nRow 行を graph に取り込む。誤りがあれば、その列を nCol に入れて false
	bool		ReadLayerRow(int nRow, CHsExtGraph& graph, int& nCol, wxString& strError) const;
	// 表のセルに表示する文字列
	wxString	LayerText(const CHsExtGraph& graph, int nRow, int nCol) const;
	wxString	SeriesText(const CHsExtGraph& graph, int nRow, int nField) const;
	// 項目の欄の文字列
	wxString	ItemText(int nChannel) const;
	double		MaxFrom() const;					// 時間軸開始位置の上限(現在の単位)
	bool		Fail(const wxString& strMessage);	// 警告を出して false を返す
	void		CommitEditors();					// 表の編集中の値を確定する

	// フォント、項目、色、軸線の設定の画面を開く
	void		SelectFont(int nRow, int nCol);
	void		SelectLegendFont();
	void		SelectTag(int nRow);
	void		SelectColor(int nRow);
	void		SetAxisStyle();
	// 層とデータの追加と削除
	void		AddLayer();
	void		DeleteLayer();
	void		AddSeries();
	void		DeleteSeries();
	// 設定単位、開始位置、層の表の変更
	void		OnUnit();
	void		OnFromText();
	void		OnLayerChanged(wxGridEvent& event);

	const CHsDataMF&		m_data;						// 表示するデータ
	IExtGraphCfgTarget&		m_target;					// 設定ファイルを扱う相手
	CHsExtGraph				m_graph;					// 編集中の設定の写し
	const int				m_nViewMode;				// グラフの表示の種類(HS_EXT_VIEW_～)
	int						m_nTimeMode;				// 時間軸の単位
	int64_t					m_nStart;					// 時間軸の開始位置(データ番号)
	int64_t					m_nShownStart	= 0;		// m_strShownFrom を表示したときの開始位置
	wxString				m_strShownFrom;				// 開始位置の欄に表示した文字列
	wxArrayInt				m_anColumn;					// データの表の列ごとの欄
	// 利用者が選んだ行。一度も選んでいなければ -1
	int						m_nLayerRow		= -1;
	int						m_nSeriesRow	= -1;
	bool					m_bBuilding		= false;	// true:表を作成中で、行の選択を覚えない

	// 子ウィンドウはwxが破棄する
	CHsDlgGrid*					m_pLayers		= nullptr;	// 層の表
	CHsDlgGrid*					m_pSeries		= nullptr;	// データの表
	wxTextCtrl*				m_pFrom			= nullptr;		// 時間軸開始位置の欄
	wxChoice*				m_pUnit			= nullptr;		// 設定単位の選択
	wxButton*				m_pLegendFont	= nullptr;		// 凡例フォントのボタン
	wxChoice*				m_pPaper		= nullptr;		// 用紙の選択
	wxCheckBox*				m_pAlignTitles	= nullptr;		// 縦軸の項目名をそろえる
};
