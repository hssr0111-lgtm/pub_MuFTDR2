#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	AutoLineDlgs.h
//	目的		:	読み取り線の自動追加(指定条件、連続、指定値)の画面
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <wx/dialog.h>

#include "AppSettings.h"
#include "core/HsAutoLine.h"
#include "DlgGrid.h"

class CHsNumberText;
class wxCheckBox;
class wxChoice;
class wxSizer;

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CAutoLineDlgクラスの宣言、自動追加(Alt+A)と、自動追加(指定値)(Alt+V)の画面
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CAutoLineDlg : public wxDialog
{
public:
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	自動追加の画面の部品のID
	//-----------------------------------------------------------------------------------------------------------------
	enum
	{
		ID_ITEM	= wxID_HIGHEST + 870,
		ID_SEL,
		ID_COND,
		ID_THRESHOLD,
		ID_PARAM,			// 継続条件か、誤差
		ID_FROM_CURSOR,
		ID_NUM,
		ID_ADD,
		ID_DEL_AFTER,
		ID_LOAD,
		ID_SAVE,
		ID_MISSING,			// 指定値だけ。欠測の前後を探す
		ID_LENGTH,			// 指定値だけ。欠測の長さ
	};

	//	bValue なら指定値。条件のTAGのチャンネルがあれば選んで開く
	CAutoLineDlg(wxWindow* pParent, const CHsDataMF& data, const HsAutoLineCond& cond, bool bValue,
		CAppSettings& settings);

	// 画面の条件を返す
	HsAutoLineCond	GetCond() const;
	// 「現在位置以降の削除」のチェックの状態
	bool			IsDeleteAfter() const;
	//	条件ファイル。読み書きしたファイルは履歴に入れる
	bool			LoadFile(const wxString& strPath);
	bool			SaveFile(const wxString& strPath);

private:
	// m_cond の内容を画面に表示する
	void			ShowCond();
	// データ選択の画面で、条件のデータを選ぶ
	void			OnSelect();
	// 「現在位置以降の削除」と「欠測」に合わせて、欄の有効と無効を切り替える
	void			UpdateControls();
	// 「欠測」に合わせて、条件の選択肢と、誤差か欠測の長さの行を切り替える。指定値だけ
	void			ShowMissing();

	const CHsDataMF&	m_data;							// 対象のデータ
	CAppSettings&		m_settings;						// アプリの設定と履歴
	const bool			m_bValue;						// true:指定値、false:指定条件
	HsAutoLineCond		m_cond;							// 編集中の条件
	wxChoice*			m_pItem			= nullptr;		// 子ウィンドウはwxが破棄する
	wxChoice*			m_pCond			= nullptr;		// 条件
	CHsNumberText*		m_pThreshold	= nullptr;		// 閾値か、指定値
	CHsNumberText*		m_pParam		= nullptr;		// 継続条件か、誤差
	CHsNumberText*		m_pLength		= nullptr;		// 欠測の長さ。指定値だけ
	wxCheckBox*			m_pMissing		= nullptr;		// 欠測。指定値だけ
	wxSizer*			m_pBody			= nullptr;		// 条件の欄。画面が破棄する
	wxSizer*			m_pParamRow		= nullptr;		// m_pParam の行
	wxSizer*			m_pLengthRow	= nullptr;		// m_pLength の行
	CHsNumberText*		m_pNum			= nullptr;		// 検索数
	wxCheckBox*			m_pFromCursor	= nullptr;		// 現在位置から検索
	wxCheckBox*			m_pAdd			= nullptr;		// 読みとり線を追加
	wxCheckBox*			m_pDelAfter		= nullptr;		// 現在位置以降の削除
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CAutoLineMultiDlgクラスの宣言、自動追加(連続)(Alt+M)の画面
// [備考]	条件の表の1行が1つの条件
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CAutoLineMultiDlg : public wxDialog
{
public:
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	連続自動追加の画面の部品のID
	//-----------------------------------------------------------------------------------------------------------------
	enum
	{
		ID_GRID	= wxID_HIGHEST + 890,
		ID_ADD_ROW,
		ID_DEL_ROW,
		ID_LOAD,
		ID_SAVE,
		ID_FROM_CURSOR,
		ID_ADD,
		ID_DEL_AFTER,
	};

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	条件の表の列
	//-----------------------------------------------------------------------------------------------------------------
	enum
	{
		COL_NO,
		COL_ITEM,
		COL_COND,
		COL_THRESHOLD,
		COL_CONTINUE,
		COL_NUM,
		COLS,	// 列の数
	};

	// aCond の条件を表示して画面を作る
	CAutoLineMultiDlg(wxWindow* pParent, const CHsDataMF& data, const CHsAutoLineCondArray& aCond,
		CAppSettings& settings);

	//	画面の内容。「現在位置から検索」は1行目の値を全行に、2行目以降の「追加」はオンにする
	void			GetConds(CHsAutoLineCondArray& aCond) const;
	// 「現在位置以降の削除」のチェックの状態
	bool			IsDeleteAfter() const;
	// 条件の表
	wxGrid&			GetGrid()			{ return *m_pGrid;	}
	// 条件ファイルを読んで表示する
	bool			LoadFile(const wxString& strPath);
	// 画面の条件を条件ファイルに書く
	bool			SaveFile(const wxString& strPath);

private:
	// m_aCond の内容で表を作り直す
	void			ShowRows();
	//	グリッドの内容を m_aCond に取り込む
	void			ReadRows();
	// 最後の行を写して足す
	void			OnAddRow();
	// カーソルの行を削除する
	void			OnDeleteRow();
	//	項目の欄の右クリックで、項目の選択の画面を開く
	void			OnSelectItem(int nRow);
	// 「設定削除」ボタンの有効と無効を切り替える
	void			UpdateControls();

	const CHsDataMF&		m_data;						// 対象のデータ
	CAppSettings&			m_settings;					// アプリの設定と履歴
	CHsAutoLineCondArray	m_aCond;					// 編集中の条件の並び
	CHsDlgGrid*				m_pGrid			= nullptr;	// 条件の表
	wxCheckBox*				m_pFromCursor	= nullptr;	// 現在位置から検索
	wxCheckBox*				m_pAdd			= nullptr;	// 読みとり線を追加
	wxCheckBox*				m_pDelAfter		= nullptr;	// 現在位置以降の削除
};
