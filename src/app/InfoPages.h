#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	InfoPages.h
//	目的		:	情報の画面の編集と、「保存情報」「保存情報(チャンネル)」のページ
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <wx/panel.h>

#include "TableGrid.h"
#include "doc/MuFTDRDoc.h"

class CHsNumberText;
class wxChoice;
class wxSizer;
class wxSpinButton;
class wxTextCtrl;

// 編集の内容。呼び出し元が破棄する
IHsTableEditor*	HsNewFileInfoEditor(CMuFTDRDoc& doc, const bool& bAdvanced);		// ページ1
IHsTableEditor*	HsNewChannelInfoEditor(CMuFTDRDoc& doc, const bool& bAdvanced);		// ページ2
IHsTableEditor*	HsNewSaveChannelEditor(CMuFTDRDoc& doc);							// ページ4
//	ページ4の表。呼び出し元(CTableGrid)が破棄する
CHsTableText*	HsNewSaveChannelTable(const CHsDataMF& data);

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CSaveInfoPageクラスの宣言、情報の画面の「保存情報」のページ
// [備考]	旧版の IDD_DataInfoPage3
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CSaveInfoPage : public wxPanel
{
public:
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	「保存情報」のページの部品の ID
	//-----------------------------------------------------------------------------------------------------------------
	enum
	{
		ID_TEXT_PATH	= wxID_HIGHEST + 600,
		ID_RANGE_MODE,
		ID_FROM,								// ％、データ№、時間の順
		ID_TO			= ID_FROM + 3,
		ID_STEP_MODE	= ID_TO + 3,
		ID_STEP,								// データ№、時間の順
		ID_DELIMITER	= ID_STEP + 2,
		ID_START_TIME,
		ID_SPIN,								// 欄の順に8個
	};

	// コンストラクター
	CSaveInfoPage(wxWindow* pParent, CMuFTDRDoc& doc);

	//	ページを表示するときの再計算
	void		OnShown();
	//	文書の内容を欄に表示する
	void		ShowValues();
	//	入力中の欄を確定する
	void		CommitPending();

private:
	//	範囲の欄(0～5)と間隔の欄(6, 7)
	static constexpr int	FIELDS	= 8;

	bool		HasData() const		{ return m_doc.GetData().GetChannels() > 0;	}	// true:データを読み込んでいる
	// 画面の部品を、まとまりごとに作る
	wxSizer*	CreatePathRow();
	wxSizer*	CreateRangeBox();
	wxSizer*	CreateStepBox();
	wxSizer*	CreateTextOptions();
	// イベントの登録
	void		BindEvents();
	// 欄の入力中の処理
	void		OnFieldText(int i);
	// 欄の内容を文書に確定する
	void		Commit(int i);
	//	数値の欄と上下ボタン。nWidth は両方を合わせた幅
	wxSizer*	NewField(wxWindow* pParent, int i, wxWindowID nId, int nDecimal, int nWidth);
	//	上下ボタン。1 だけ増減して確定する
	void		Spin(int i, int nDelta);
	//	nSkip の欄は書き換えない
	void		ShowRange(const CHsSaveRange& range, int nSkip);

	CMuFTDRDoc&		m_doc;	// 文書
	// 子ウィンドウはwxが破棄する
	wxTextCtrl*		m_pTextPath		= nullptr;		// 保存するファイル名
	wxChoice*		m_pRangeMode	= nullptr;		// 保存範囲の指定方法
	wxChoice*		m_pStepMode		= nullptr;		// 保存間隔の指定方法
	wxChoice*		m_pDelimiter	= nullptr;		// デリミタ
	wxChoice*		m_pStartTime	= nullptr;		// 保存時間
	CHsNumberText*	m_apField[FIELDS]	= {};		// 数値の欄
	wxSpinButton*	m_apSpin[FIELDS]	= {};		// 数値の欄の上下ボタン
	wxString		m_astrShown[FIELDS];			// 欄に表示した内容。違えば入力中
};
