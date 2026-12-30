#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	AnalysisDlgs.h
//	目的		:	解析の設定画面(演算処理、複数区間解析、フィルター、2次元頻度)
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include <wx/dialog.h>

#include "AppSettings.h"
#include "doc/AnalysisState.h"
#include "lib/HsMeas/HsDataMF.h"
#include "DlgGrid.h"

class wxButton;
class wxCheckBox;
class wxBoxSizer;
class wxChoice;
class CHsNumberText;
class wxListBox;
class wxSizer;
class wxStaticText;
class wxTextCtrl;

//---------------------------------------------------------------------------------------------------------------------
//	目的:	出力データの1項目
//---------------------------------------------------------------------------------------------------------------------
struct SOutputData
{
	wxString	strTag;				// タグ名
	wxString	strName;			// 名称
	wxString	strUnit;			// 単位
	double		dZero	= 0.0;		// 範囲の下限
	double		dFull	= 100.0;	// 範囲の上限
	int			nDigit	= -1;		// 小数点以下の桁数。-1 から 10
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	COutputDataDlgクラスの宣言、演算処理の出力データ1項目の設定画面
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class COutputDataDlg : public wxDialog
{
public:
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	出力データ設定の画面の部品のID
	//-----------------------------------------------------------------------------------------------------------------
	enum
	{
		ID_TAG	= wxID_HIGHEST + 600,
		ID_NAME,
		ID_UNIT,
		ID_ZERO,
		ID_FULL,
		ID_DIGIT,
	};

	// data は、欄に最初に表示する内容
	COutputDataDlg(wxWindow* pParent, const SOutputData& data);

	// 画面の内容を取り出す
	SOutputData		GetData() const;

private:
	wxTextCtrl*		m_apEdit[3]	= {};		// タグ、名称、単位。子ウィンドウはwxが破棄する
	CHsNumberText*	m_apNum[3]	= {};		// 下限、上限、小数点
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CSelectDataDlgクラスの宣言、式に入れるデータを選ぶ画面
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CSelectDataDlg : public wxDialog
{
public:
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	データ選択の画面の部品のID
	//-----------------------------------------------------------------------------------------------------------------
	enum
	{
		ID_LIST	= wxID_HIGHEST + 620,
	};

	// サンプリング周波数とチャンネルの一覧を作る
	CSelectDataDlg(wxWindow* pParent, const CHsDataMF& data);

	//	選んだタグ。先頭の項目と、何も選ばないときは Sys_SmpRateHz
	wxString		GetText() const;

private:
	const CHsDataMF&	m_data;				// 対象のデータ
	wxListBox*			m_pList	= nullptr;	// 一覧
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CFormulaDlgクラスの宣言、演算処理(事前計算、時系列計算、出力データ)の設定画面
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CFormulaDlg : public wxDialog
{
public:
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	演算データ設定の画面の部品のID
	//-----------------------------------------------------------------------------------------------------------------
	enum
	{
		ID_STEP	= wxID_HIGHEST + 640,
		ID_RECALC_AUTO,
		ID_RECALC_LOAD,
		ID_OUTPUTS,
		ID_EDIT,
		ID_ADD,
		ID_DEL,
		ID_PRE,
		ID_INSERT_PRE,
		ID_CALC,
		ID_INSERT_CALC,
		ID_LOAD,
		ID_SAVE,
	};

	// anal の今の設定を写して画面を作る
	CFormulaDlg(wxWindow* pParent, const CAnalysisState& anal, const CHsDataMF& data, CAppSettings& settings,
		const wxString& strDataDir);

	//	画面の内容を anal に写す。OK で閉じたときに呼ぶ
	void			Apply(CAnalysisState& anal) const;
	// 演算処理の設定ファイルを読んで表示する
	bool			LoadFile(const wxString& strPath);
	// 画面の内容を演算処理の設定ファイルに書く
	bool			SaveFile(const wxString& strPath);

private:
	// 画面の部品を、まとまりごとに作る
	wxSizer*		CreateTopRow(const CAnalysisState& anal);
	wxSizer*		CreateMiddle();
	void			CreateCalcArea(wxBoxSizer* pBody);
	wxSizer*		CreateButtons();
	// イベントの登録と、読込と保存のボタン
	void			BindEvents();
	void			OnLoad(wxCommandEvent& event);
	void			OnSave(wxCommandEvent& event);
	//	入力欄を m_work に取り込む。Step が正しくなければ知らせて false
	bool			ReadControls();
	// m_work の内容を画面に表示する
	void			ShowControls();
	// 出力データの一覧を作り直す
	void			ShowOutputs();
	// 出力データを編集、または追加する
	void			OnEditOutput(bool bAdd);
	// 選んでいる出力データを削除する
	void			OnDeleteOutput();
	// データを選んで、式の入力欄に挿入する
	void			OnInsert(wxTextCtrl& edit);

	const CHsDataMF&	m_data;						// 対象のデータ
	CAppSettings&		m_settings;					// アプリの設定と履歴
	wxString			m_strDataDir;				// 読込の画面の最初のフォルダー
	CHsFormulaAnal		m_work;						// 編集中の演算処理の設定。OK で anal に写す
	CHsString			m_strPath;					// 最後に読み書きした設定ファイル
	wxTextCtrl*			m_pStep			= nullptr;	// 計算ステップの欄
	wxCheckBox*			m_pRecalcAuto	= nullptr;	// OK時に再計算
	wxCheckBox*			m_pRecalcLoad	= nullptr;	// データ読込時に再計算
	wxListBox*			m_pOutputs		= nullptr;	// 出力データの一覧
	wxTextCtrl*			m_pPre			= nullptr;	// 事前計算の式の欄
	wxTextCtrl*			m_pCalc			= nullptr;	// 時系列計算の式の欄
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CMultiRangeDlgクラスの宣言、複数区間解析の条件の設定画面
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CMultiRangeDlg : public wxDialog
{
public:
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	複数区間解析条件の画面の部品のID
	//-----------------------------------------------------------------------------------------------------------------
	enum
	{
		ID_UNIT	= wxID_HIGHEST + 660,
		ID_OFFSET,
		ID_COUNT,
		ID_GRID,
		ID_LOAD,
		ID_SAVE,
	};

	// info を写して画面を作る
	CMultiRangeDlg(wxWindow* pParent, const CHsCalcRangeInfo& info, const wxString& strDataDir,
		const wxString& strLastLoad);

	// 画面の条件を返す
	const CHsCalcRangeInfo&	GetInfo() const		{ return m_info;	}
	//	分割数の欄の値を表に反映する
	void			ApplyCount();
	// 条件ファイルを読んで表示する
	bool			LoadFile(const wxString& strPath);
	// 画面の内容を条件ファイルに書く
	bool			SaveFile(const wxString& strPath);
	// 区間の表
	wxGrid&			GetGrid()					{ return *m_pGrid;	}

private:
	// 画面の部品を、まとまりごとに作る
	wxSizer*		CreateHead();
	void			CreateGrid();
	wxSizer*		CreateButtons();
	// イベントの登録と、保存と読込のボタン
	void			BindEvents();
	void			OnSave(wxCommandEvent& event);
	void			OnLoad(wxCommandEvent& event);
	// m_info の内容を画面に表示する
	void			ShowControls();
	// m_info の区間の値で表を作り直す
	void			ShowGrid();
	// 画面の内容を m_info に取り込む
	void			ReadControls();
	// 表の1セルの値を m_info に取り込む
	void			SetCell(int nRow, int nCol);

	CHsCalcRangeInfo	m_info;					// 編集中の条件
	wxString			m_strDataDir;			// 設定読込の画面の最初のフォルダー
	wxString			m_strLastLoad;			// 設定保存の画面の最初のフォルダー
	wxChoice*			m_pUnit		= nullptr;	// 設定単位
	CHsNumberText*		m_pOffset	= nullptr;	// 基準点オフセット
	CHsNumberText*		m_pCount	= nullptr;	// 分割数
	CHsDlgGrid*			m_pGrid		= nullptr;	// 区間ごとのオフセットと計算範囲の表
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CFilterDlgクラスの宣言、フィルターの設定画面
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CFilterDlg : public wxDialog
{
public:
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	フィルタ設定の画面の部品のID
	//-----------------------------------------------------------------------------------------------------------------
	enum
	{
		ID_TYPE	= wxID_HIGHEST + 680,
		ID_ALL,
		ID_VALUE1,
		ID_VALUE2,
		ID_ITEM,
		ID_SELECT,
		ID_NAME,
		ID_TAG,
	};

	// setting は、欄に最初に表示する内容
	CFilterDlg(wxWindow* pParent, const CHsDataMF& data, const HsFilterSetting& setting);

	//	OK で閉じたときの内容
	const HsFilterSetting&	GetSetting() const	{ return m_setting;	}
	// 結果のチャンネルのタグ名
	wxString				GetNewTag() const;
	// 対象のタグ名
	wxString				GetSourceTag() const;
	//	フィルター設定の条件の入力に使う。aCond の nCount 個目までの結果も対象に選べる。pEdit があれば、その内容を表示する
	void					UseForList(const CHsFilterCondArray& aCond, int64_t nCount, const HsFilterCond* pEdit);

private:
	// 画面の部品を、行ごとに作る
	void			CreateTypeRow(wxBoxSizer* pBody);
	void			CreateValueRows(wxBoxSizer* pBody);
	void			CreateItemRow(wxBoxSizer* pBody);
	void			CreateNameRows(wxBoxSizer* pBody);
	wxSizer*		CreateButtons();
	// イベントの登録と、「選択」のボタン
	void			BindEvents();
	void			OnSelectItem(wxCommandEvent& event);
	// 選んだ種類に合わせて、欄の見出しと表示を切り替える
	void			OnType();
	// 選んだ項目に合わせて、名称、タグ、OK ボタンを更新する
	void			OnItem();
	//	入力欄の値を、表示している種類の値として取り込む
	void			ReadValues();
	// 表示している種類の値を欄に表示する
	void			ShowValues();
	// 選んでいる項目の、元になるチャンネルの番号
	int				GetSourceChannel() const;

	const CHsDataMF&	m_data;					// 対象のデータ
	HsFilterSetting		m_setting;				// 画面の設定内容
	wxArrayString		m_astrExtra;			// まだデータにない、前の条件の結果のタグ。項目の後ろに並べる
	wxArrayInt			m_anExtra;				// 同じく、元になるチャンネルの番号。わからなければ -1
	double				m_adInitial[2]	= {};	// 表示している値の初期値
	wxChoice*			m_pType		= nullptr;	// フィルターの種類
	wxCheckBox*			m_pAll		= nullptr;	// 全域適用
	wxStaticText*		m_apLabel[2]	= {};	// 値の欄の見出し。2つ目は FFT(バンドパス)だけ
	CHsNumberText*		m_apValue[2]	= {};	// 値の欄
	wxChoice*			m_pItem		= nullptr;	// 対象の項目
	wxStaticText*		m_pSource	= nullptr;	// 対象の項目のタグ名の表示
	wxTextCtrl*			m_pName		= nullptr;	// 結果の名称
	wxTextCtrl*			m_pTag		= nullptr;	// 結果のタグ名
	wxWindow*			m_pOk		= nullptr;	// OK ボタン。対象にできない項目では使えなくする
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHist2DDlgクラスの宣言、2次元頻度解析の設定画面
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHist2DDlg : public wxDialog
{
public:
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	２次元頻度解析設定の画面の部品のID
	//			軸ごとの項目は、Y が X の ID_AXIS 後
	//-----------------------------------------------------------------------------------------------------------------
	enum
	{
		ID_ITEM	= wxID_HIGHEST + 700,
		ID_SELECT,
		ID_FROM,
		ID_TO,
		ID_TICK,
		ID_BINS,
		ID_AXIS,
		ID_LOAD		= ID_ITEM + 2 * (ID_AXIS - ID_ITEM),
		ID_SAVE,
		ID_CHECK,
	};

	//	nStart 以上 nEnd 未満が解析の範囲
	CHist2DDlg(wxWindow* pParent, const CHsDataMF& data, const HsHist2DAxis& x, const HsHist2DAxis& y, int64_t nStart,
		int64_t nEnd, const wxString& strLastLoad);

	// 画面の X 軸と Y 軸の条件
	const HsHist2DAxis&	GetAxisX() const	{ return m_aAxis[0];	}
	const HsHist2DAxis&	GetAxisY() const	{ return m_aAxis[1];	}
	bool			LoadFile(const wxString& strPath);
	bool			SaveFile(const wxString& strPath);
	//	項目ごとの、解析の範囲の最小と最大を表示する
	void			CheckRange();
	// 最小の表示の文字列。nAxis は 0:X軸、1:Y軸
	wxString		GetMinText(int nAxis) const;
	wxString		GetMaxText(int nAxis) const;

private:
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	1つの軸の部品
	//-----------------------------------------------------------------------------------------------------------------
	struct SControls
	{
		wxChoice*		pItem	= nullptr;	// 項目
		CHsNumberText*	pFrom	= nullptr;	// 範囲の下限
		CHsNumberText*	pTo		= nullptr;	// 範囲の上限
		CHsNumberText*	pTick	= nullptr;	// ビン幅
		CHsNumberText*	pBins	= nullptr;	// ビン数
		wxStaticText*	pMin	= nullptr;	// 最小の表示
		wxStaticText*	pMax	= nullptr;	// 最大の表示
	};

	// 画面の部品を、まとまりごとに作る
	wxSizer*		CreateAxisGroup(int a);
	wxSizer*		CreateRangeInfo();
	wxSizer*		CreateButtons();
	// イベントの登録と、読込と保存のボタン
	void			BindAxisEvents(int a);
	void			BindEvents();
	void			OnLoad(wxCommandEvent& event);
	void			OnSave(wxCommandEvent& event);
	// 2軸の条件を画面に表示する
	void			ShowControls();
	//	欄の値を範囲に収めて取り込む。数値でない欄があれば false
	void			ReadAxis(int nAxis);
	// 欄を変えたときに、ビン幅かビン数を計算し直す
	void			OnValue(bool bBins);
	// 条件がそろっているときだけ、実行ボタンを使えるようにする
	void			Validate2D();

	const CHsDataMF&	m_data;				// 対象のデータ
	int64_t				m_nStart;			// 解析の範囲の最初の位置
	int64_t				m_nEnd;				// 解析の範囲の終わりの位置(この位置は含まない)
	wxString			m_strLastLoad;		// 設定の読込と保存の画面の最初のフォルダー
	HsHist2DAxis		m_aAxis[2];			// 軸の条件。0:X軸、1:Y軸
	SControls			m_aCtrl[2];			// 軸の部品。0:X軸、1:Y軸
	wxWindow*			m_pOk	= nullptr;	// 実行ボタン
};
