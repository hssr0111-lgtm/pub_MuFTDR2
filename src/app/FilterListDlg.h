#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	FilterListDlg.h
//	目的		:	フィルターの条件の並びの設定画面
//	作成		:	2026/12/29	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <wx/dialog.h>

#include "AppSettings.h"
#include "core/HsFilterList.h"
#include "doc/AnalysisState.h"

class wxCheckBox;
class wxListBox;

inline constexpr char	FLC_FILTER[]	= "フィルター設定ファイル(*.flc)|*.flc|All Files(*.*)|*.*";	// ファイル選択の画面の絞り込み

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CFilterListDlgクラスの宣言、フィルターの条件の並びの設定画面
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CFilterListDlg : public wxDialog
{
public:
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	画面の部品のID
	//-----------------------------------------------------------------------------------------------------------------
	enum
	{
		ID_LIST	= wxID_HIGHEST + 700,
		ID_RUN_OK,
		ID_RUN_LOAD,
		ID_EDIT,
		ID_ADD,
		ID_DEL,
		ID_UP,
		ID_DOWN,
		ID_LOAD,
		ID_SAVE,
	};

	// anal の今の設定を写して画面を作る
	CFilterListDlg(wxWindow* pParent, const CAnalysisState& anal, const CHsDataMF& data, CAppSettings& settings,
		const wxString& strDataDir);

	//	画面の内容を anal に写す。OK で閉じたときに呼ぶ
	void				Apply(CAnalysisState& anal) const;

private:
	// 画面の部品を、まとまりごとに作る
	wxSizer*			CreateTopRow(const CAnalysisState& anal);
	wxSizer*			CreateButtons();
	void				BindEvents();
	// 一覧を作り直して、nSelect 番目を選ぶ
	void				ShowList(int nSelect);
	// 条件を編集、または追加する
	void				OnEdit(bool bAdd);
	void				OnDelete();
	// 選んでいる条件を、nMove だけ下に動かす
	void				OnMove(int nMove);
	// 設定ファイルの読込と保存
	void				OnLoad(wxCommandEvent& event);
	void				OnSave(wxCommandEvent& event);

	const CHsDataMF&	m_data;					// 対象のデータ
	CAppSettings&		m_settings;				// アプリの設定と履歴
	wxString			m_strDataDir;			// 読込の画面の最初のフォルダー
	CHsFilterCondArray	m_aCond;				// 編集中の条件。OK で anal に写す
	CHsString			m_strPath;				// 最後に読み書きした設定ファイル
	HsFilterSetting		m_last;					// 「追加」の画面の前回の値
	wxCheckBox*			m_pRunOk	= nullptr;	// OK時に実行
	wxCheckBox*			m_pRunLoad	= nullptr;	// 読み込み時に自動実行
	wxListBox*			m_pList		= nullptr;	// 条件の一覧
};
