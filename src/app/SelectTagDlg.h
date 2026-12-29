#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	SelectTagDlg.h
//	目的		:	表示するチャンネルを選ぶ(旧版の「データ選択」)
//	作成		:	2026/12/22	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <wx/dialog.h>
#include <wx/dynarray.h>

#include "lib/HsMeas/HsDataMF.h"

class CAppSettings;
class CHsDlgGrid;
class wxButton;
class wxChoice;
class wxSizer;
class wxSpinCtrl;
class wxTextCtrl;

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CSelectTagDlgクラスの宣言、表示するチャンネルを選ぶ画面(旧版の「データ選択」)
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CSelectTagDlg : public wxDialog
{
public:
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	コントロールの番号
	//-----------------------------------------------------------------------------------------------------------------
	enum
	{
		ID_GRID	= wxID_HIGHEST + 970,	// チャンネルの表
		ID_FIND_TEXT,					// 検索の文字列
		ID_FIND,						// 「検索」ボタン
		ID_ITEM_MODE,					// 項目名表示の選択
		ID_COLUMNS,						// 列数
	};

	//	bMulti なら複数のチャンネルを選べる
	CSelectTagDlg(wxWindow* pParent, const CHsDataMF& data, int nChannel, bool bMulti = false);
	//	旧版と同じく、取消でも項目名表示と列数を保存する
	~CSelectTagDlg() override;

	int		GetChannel() const			{ return m_nChannel;	}	// ShowModal() が wxID_OK のとき有効
	const wxArrayInt&	GetChannels() const	{ return m_anChannel;	}

private:
	// 表と、下の操作の列を作る。pFind に「検索」ボタンを返す
	void		CreateGrid();
	wxSizer*	CreateButtonRow(wxButton*& pFind);
	// イベントの登録と、表のキー操作
	void		BindEvents(wxButton& find);
	void		OnGridKey(wxKeyEvent& event);
	//	一覧を作り直す。番号は列を上から下へ並べる
	void	BuildGrid();
	// 表のセルに表示する文字列
	wxString	ItemText(int nChannel) const;
	//	nChannel のセルへ移して選ぶ
	void	Select(int nChannel);
	//	セルのチャンネル。なければ -1
	int		ChannelAt(int nRow, int nCol) const;
	// 「検索」の処理
	void	Find();
	// 選択を確定して画面を閉じる
	void	Accept();

	const CHsDataMF&	m_data;						// 一覧にするデータ
	CAppSettings*		m_pSettings	= nullptr;		// 親をたどって見つける。なければ保存しない
	bool				m_bMulti;					// true:複数のチャンネルを選べる
	int					m_nMode		= 1;			// 項目名表示(0:データ名、1:データ名(タグ名)、2:タグ名、3:タグ名(データ名))
	int					m_nColumns	= 5;			// 列の数
	CHsDlgGrid*			m_pGrid		= nullptr;		// 子ウィンドウはwxが破棄する
	wxChoice*			m_pMode		= nullptr;		// 項目名表示の選択
	wxSpinCtrl*			m_pColumns	= nullptr;		// 列数の入力
	wxTextCtrl*			m_pFind		= nullptr;		// 検索の文字列の入力
	int					m_nChannel	= -1;			// 選んだチャンネル。-1 はなし
	wxArrayInt			m_anChannel;				// 選んだチャンネルの一覧
};
