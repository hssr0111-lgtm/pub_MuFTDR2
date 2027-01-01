#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	BatchDlgs.h
//	目的		:	一括変換、一括データ抽出、一括データ部分抽出、一括ファイルの追加の画面
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include <wx/arrstr.h>
#include <wx/dialog.h>
#include <wx/panel.h>

#include "lib/HsMeas/HsDataMF.h"
#include "DlgGrid.h"

class CHsNumberText;
class wxCheckBox;
class wxChoice;
class wxListBox;
class wxTextCtrl;

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CFileListPanelクラスの宣言、ファイルの一覧と、追加、削除、ソート、上、下の部品
// [備考]	ファイルのドロップもできる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CFileListPanel : public wxPanel
{
public:
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	ファイルの一覧の部品のID
	//-----------------------------------------------------------------------------------------------------------------
	enum
	{
		ID_LIST	= wxID_HIGHEST + 800,
		ID_ADD,
		ID_DEL,
		ID_SORT,
		ID_UP,
		ID_DOWN,
	};

	// strDir は、追加の画面の最初のフォルダー
	CFileListPanel(wxWindow* pParent, const wxString& strDir);

	// 一覧の末尾に加える
	void			AddFiles(const wxArrayString& astrFiles);
	// 一覧の順にファイルを返す
	wxArrayString	GetFiles() const;
	wxListBox&		GetList()				{ return *m_pList;	}

private:
	// ファイルを選んで追加する
	void			OnAdd();
	// 選択の行を消す
	void			OnDelete();
	// 昇順か降順に並べ替える
	void			OnSort();
	//	選択の行を1つ上(-1)か下(+1)へ
	void			Move(int nDir);

	wxListBox*		m_pList			= nullptr;		// 子ウィンドウはwxが破棄する
	wxString		m_strDir;						// 追加の画面の最初のフォルダー
	bool			m_bReverse		= false;		// 次の「ソート」は降順
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CConvertDlgクラスの宣言、一括変換の画面
// [備考]	保存形式(無圧縮、圧縮の方式)を持つ
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CConvertDlg : public wxDialog
{
public:
	// 一括変換の画面の部品のID
	enum { ID_FORMAT = wxID_HIGHEST + 810 };

	CConvertDlg(wxWindow* pParent, const wxString& strDir);

	CFileListPanel&	GetFilePanel()			{ return *m_pFiles;	}
	// 選んだ圧縮の方式(HS_TMD_COMPRESS_xxx)
	int32_t			GetCompressType() const;

private:
	CFileListPanel*	m_pFiles		= nullptr;	// 変換するファイルの一覧
	wxChoice*		m_pFormat		= nullptr;	// 保存形式
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CCutDlgクラスの宣言、一括データ部分抽出の画面
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CCutDlg : public wxDialog
{
public:
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	一括データ部分抽出の画面の部品のID
	//-----------------------------------------------------------------------------------------------------------------
	enum
	{
		ID_FROM	= wxID_HIGHEST + 820,
		ID_TO,
		ID_FORMAT,
		ID_FOLDER,
	};

	CCutDlg(wxWindow* pParent, const wxString& strDir, const wxString& strSaveDir);

	CFileListPanel&	GetFilePanel()			{ return *m_pFiles;	}
	// 保存範囲の開始位置と終了位置(データの個数)
	int64_t			GetFrom() const;
	int64_t			GetTo() const;
	// 保存先のフォルダー
	wxString		GetSaveDir() const;
	int32_t			GetCompressType() const;

private:
	CFileListPanel*	m_pFiles		= nullptr;	// 抽出するファイルの一覧
	CHsNumberText*	m_pFrom			= nullptr;	// 開始位置
	CHsNumberText*	m_pTo			= nullptr;	// 終了位置
	wxTextCtrl*		m_pDir			= nullptr;	// 保存先
	wxChoice*		m_pFormat		= nullptr;	// 保存形式
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CPickupDlgクラスの宣言、一括データ抽出の画面
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CPickupDlg : public wxDialog
{
public:
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	一括データ抽出の画面の部品のID
	//-----------------------------------------------------------------------------------------------------------------
	enum
	{
		ID_GRID	= wxID_HIGHEST + 830,
		ID_ADD,
		ID_INSERT,
		ID_DEL,
		ID_LOAD,
		ID_SAVE,
		ID_FOLDER,
		ID_FORMAT,
	};

	//	data は開いている文書。チャンネルがなければ追加と挿入はできない
	CPickupDlg(wxWindow* pParent, const CHsDataMF& data, const CHsScaleDataArray& aCh, const wxString& strDir,
		const wxString& strSaveDir);

	CFileListPanel&				GetFilePanel()			{ return *m_pFiles;	}
	// 抽出するチャンネルの定義
	const CHsScaleDataArray&	GetChannels() const		{ return m_aCh;		}
	wxString					GetSaveDir() const;
	int32_t						GetCompressType() const;
	wxGrid&						GetGrid()				{ return *m_pGrid;	}

private:
	//	bInsert なら選択の最後の行の前に入れる。同じタグがあれば何もしない
	void						OnAdd(bool bInsert);
	void						OnDelete();
	// 抽出の定義ファイル(.dpc)を読む
	void						OnLoad();
	// 抽出の定義ファイル(.dpc)に書く
	void						OnSave();
	//	選択している最後の行。なければ -1
	int							SelectedRow() const;
	// m_aCh の内容で表を作り直す
	void						ShowChannels();

	const CHsDataMF&			m_data;					// 開いている文書のデータ
	CHsScaleDataArray			m_aCh;					// 抽出するチャンネルの定義
	CFileListPanel*				m_pFiles	= nullptr;	// 抽出するファイルの一覧
	CHsDlgGrid*					m_pGrid		= nullptr;	// 抽出するチャンネルの表
	wxTextCtrl*					m_pDir		= nullptr;	// 保存先
	wxChoice*					m_pFormat	= nullptr;	// 保存形式
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CAppendFilesDlgクラスの宣言、一括ファイルの追加の画面
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CAppendFilesDlg : public wxDialog
{
public:
	// 一括ファイルの追加の画面の部品のID
	enum { ID_GAP = wxID_HIGHEST + 840 };

	//	bByTime なら「時刻を合わせて一括追加」の画面。欠測補間の指定はない
	CAppendFilesDlg(wxWindow* pParent, const wxString& strDir, bool bByTime = false);

	CFileListPanel&	GetFilePanel()			{ return *m_pFiles;	}
	// true:欠測補間をする(bByTime の画面では呼ばない)
	bool			IsFillGap() const;

private:
	CFileListPanel*	m_pFiles		= nullptr;	// 追加するファイルの一覧
	wxCheckBox*		m_pGap			= nullptr;	// 欠測補間あり
};
