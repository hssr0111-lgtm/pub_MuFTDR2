#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	SetupGraphDlg.h
//	目的		:	グラフ表示設定
//	作成		:	2026/12/22	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <wx/colourdata.h>
#include <wx/dialog.h>

#include "core/HsDistanceLayout.h"
#include "core/HsSeismicLayout.h"
#include "lib/HsMeas/HsDataMF.h"
#include "lib/HsMeas/HsLineChartCfg.h"

class wxCheckBox;
class wxChoice;
class wxComboBox;
class wxButton;
class wxGridEvent;
class wxNotebook;
class CHsDlgGrid;
class CHsNumberText;
class CMuFTDRDoc;
class CSeismicLayoutPanel;

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	「適用」と「OK」で設定を受け取る側のインターフェース
//			設定ファイルの選択と、画面・印刷・複写の文字の大きさの受け渡しも受け持つ
// [備考]	印刷と複写の文字の大きさは、実装しなければ固定値を返し、設定は無視する
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class IGraphCfgTarget
{
public:
	virtual ~IGraphCfgTarget() = default;
	virtual void	ApplyGraphCfg(const CHsLineChartCfgArray& cfg) = 0;	// 画面の設定をグラフへ反映する
	//	設定ファイルを選ぶ。取消は空
	virtual wxString	AskGraphCfgPath(wxWindow* pParent, bool bSave) = 0;
	virtual void		OnGraphCfgFile(const wxString& strPath) = 0;		// 読み書きしたファイル
	virtual int			GetGraphFontSize() const = 0;						// 1/10ポイント
	virtual void		SetGraphFontSize(int nSize) = 0;
	//	印刷と図のコピーの文字の大きさ
	virtual int			GetPrintFontSize() const		{ return 110;	}
	virtual void		SetPrintFontSize(int)			{}
	virtual int			GetClipFontSize() const			{ return 200;	}
	virtual void		SetClipFontSize(int)			{}
	//	true:グラフは遅れ時間を補正して描く
	virtual bool		IsGraphDelayCorrected() const	{ return true;	}
	//	距離順の配置の指定。実装しなければ既定値を返し、設定は無視する
	virtual HsDistanceOption	GetDistanceOption() const			{ return HsDistanceOption();	}
	virtual void				SetDistanceOption(const HsDistanceOption&)	{}
	//	「地震」タブの対象の文書。nullptr ならタブを出さない
	virtual CMuFTDRDoc*			GetSeismicDoc()								{ return nullptr;	}
	//	指定で横分割に配置して表示する。pParent は進捗の窓の親。失敗や中止は false
	virtual bool				ApplySeismic(const HsSeismicLayoutOption&, wxWindow* /* pParent */)	{ return false;	}
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CSetupGraphDlgクラスの宣言、グラフ表示設定の画面
//			時間軸、色、文字の大きさと、線ごとの表示設定を編集する
// [備考]	編集中の設定は m_cfg に持ち、「OK」か「適用」で受け取る側へ渡す
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CSetupGraphDlg : public wxDialog
{
public:
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	画面の部品の ID
	//-----------------------------------------------------------------------------------------------------------------
	enum
	{
		ID_GRID	= wxID_HIGHEST + 960,	// 線ごとの表
		ID_FROM,						// 開始位置
		ID_TO,							// 終了位置
		ID_RANGE,						// レンジ
		ID_UNIT,						// 時間軸の単位
		ID_ALL_RANGE,					// 全域
		ID_TICK,						// 刻み間隔
		ID_LEGEND,						// 項目名表示
		ID_LOCK_X,						// 横軸固定
		ID_SELECT_TAG,					// 項目の選択
		ID_LOAD,						// 設定読込
		ID_SAVE,						// 設定保存
		ID_AUTOSCALE,					// オートスケール
		ID_COLOUR,						// 背景、テキスト、グリッド、読み取り線の4個が続く
		ID_DISTANCE	= ID_COLOUR + 4,	// 距離順
	};
	static constexpr int	COLOURS	= 4;	// 色のボタンの数

	// 設定の写しを持って画面を組み立てる
	CSetupGraphDlg(wxWindow* pParent, const CHsDataMF& data, const CHsLineChartCfgArray& cfg, IGraphCfgTarget& target);

	//	試験用。タブがないか、まだ作っていなければ nullptr
	wxNotebook*				GetBook()			{ return m_pBook;		}
	CSeismicLayoutPanel*	GetSeismicPanel()	{ return m_pSeismic;	}

	//	設定ファイルの内容を画面に取り込む。反映は「OK」か「適用」で行う
	bool		LoadCfgFile(const wxString& strPath);
	bool		SaveCfgFile(const wxString& strPath);	// 画面の設定をファイルに書き出す

private:
	void		CreateGraphPage();								// 線ごとの表と下の欄を作る
	wxSizer*	CreateAxisControls();							// 時間軸の行を作る
	wxSizer*	CreateStyleControls();							// 色と文字の大きさの行を作る
	void		CreateGrid();									// 線ごとの表を作る
	void		FitGrid();										// 表の列の幅を合わせる
	void		ShowSeismicTab();								// 「地震」タブの中身を用意する
	void		ShowTab(int nPage);								// 表示したタブの中身を用意する
	bool		ApplySeismic();									// 「地震」タブの内容を反映する
	void		LoadControls();									// m_cfg を画面に表示する
	void		ShowAxisX();									// 時間軸の欄を表示する
	void		ShowRange();									// レンジの欄を表示し直す
	void		ShowColour(int i, uint32_t dwColor);			// 色のボタンに色を付ける
	void		ShowSeries(int nRow);							// 表の1行を表示する
	void		EnableRow(int nRow, bool bEnable);				// 表の1行の入力の可否を切り替える
	wxString	ItemText(int nChannel) const;					// 項目の欄の文字列
	int			AxisDigit() const;								// 時間軸の値の小数点の桁
	double		AxisMax() const;								// 現在の単位での時間軸の終端
	void		CommitEditor();									// 表の編集中の値を確定する
	bool		Apply();										// 画面の内容を反映する
	bool		ReadAxisX(CHsLineChartCfg& cfgX) const;			// 時間軸の欄を読み取る
	bool		ReadControls(CHsLineChartCfgArray& cfg);		// 画面全体を読み取る
	bool		ReadSeries(int nRow, CHsLineChartCfg& series);	// 表の1行を読み取る
	bool		Fail(const wxString& strMessage);				// 誤りを知らせて false を返す
	void		SetItem(int nRow, int nChannel);				// 行の項目を入れ替える
	void		SelectTag(int nRow);							// 項目の選択の画面を開く
	bool		AskColour(uint32_t& dwColor);					// 色の選択の画面を開く
	void		SelectColor(int nRow);							// 行の線色を選ぶ
	// 操作のイベント
	void		OnRangeText();
	void		OnAllRange();
	void		OnAutoScale();
	void		OnDistance();
	void		OnCellClick(wxGridEvent& event);
	void		OnCellChanged(wxGridEvent& event);
	void		OnSelectButton(wxCommandEvent& event);
	void		OnUnitChanged(wxCommandEvent& event);

	const CHsDataMF&		m_data;		// 対象のデータ
	CHsLineChartCfgArray	m_cfg;		// 編集中の設定
	IGraphCfgTarget&		m_target;	// 設定を受け取る側
	wxColourData			m_colours;	// 色の選択の画面の状態(作った色を含む)

	// 子ウィンドウはwxが破棄する
	wxWindow*				m_pPage				= nullptr;		// グラフの設定を置く窓。タブがなければこの画面
	wxNotebook*				m_pBook				= nullptr;		// 「グラフ」「地震」のタブ。地点のないデータはなし
	wxWindow*				m_pSeismicPage		= nullptr;		// 「地震」タブの窓
	CSeismicLayoutPanel*	m_pSeismic			= nullptr;		// 「地震」タブの中身。初めて表示するときに作る
	CHsDlgGrid*				m_pGrid				= nullptr;		// 線ごとの表
	wxChoice*				m_pUnit				= nullptr;		// 時間軸の単位
	CHsNumberText*			m_pFrom				= nullptr;		// 開始位置
	CHsNumberText*			m_pTo				= nullptr;		// 終了位置
	CHsNumberText*			m_pRange			= nullptr;		// レンジ
	CHsNumberText*			m_pTick				= nullptr;		// 刻み間隔
	wxChoice*				m_pLegend			= nullptr;		// 項目名表示
	wxComboBox*				m_pFontSize			= nullptr;		// 画面
	wxComboBox*				m_pPrintFontSize	= nullptr;		// 印刷時の文字の大きさ
	wxComboBox*				m_pClipFontSize		= nullptr;		// 複写時の文字の大きさ
	wxCheckBox*				m_pClip				= nullptr;		// 表示範囲でクリップ
	wxCheckBox*				m_pLockX			= nullptr;		// 横軸固定
	wxButton*				m_apColour[COLOURS]	= {};			// 背景、テキスト、グリッド、読み取り線の色
};
