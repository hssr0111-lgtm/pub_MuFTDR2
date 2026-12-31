#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	SpectrumDlg.h
//	目的		:	スペクトルの画面
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <wx/dialog.h>

#include "core/HsSpectrum.h"
#include "doc/MuFTDRDoc.h"

class CAppSettings;
class CSpectrumGraph;
class wxSplitterWindow;
class wxCheckBox;
class wxChoice;
class wxStaticText;

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CSpectrumDlgクラスの宣言、操作中の面に表示している線のスペクトルの画面
// [備考]	作った後に Calculate が true なら開く。モーダルなので、開いている間は文書は変わらない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CSpectrumDlg : public wxDialog
{
public:
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	画面の部品のID
	//-----------------------------------------------------------------------------------------------------------------
	enum
	{
		ID_RANGE	= wxID_HIGHEST + 950,
		ID_FFT,
		ID_WINDOW,
		ID_QUANTITY,
		ID_LOG_X,
		ID_LOG_Y,
		ID_GRAPH,
		ID_HOVER,
		ID_COPY_VALUE,
		ID_COPY_GRAPH,
		ID_SAVE_SVG,
		ID_SPLITTER,
		ID_COPY_LIST,
		ID_PICTURE_SETTING,
		ID_LINE_FIRST,									// 線の表示のチェック。HS_SPEC_LINES_MAX 個
		ID_INFO_FIRST	= ID_LINE_FIRST + HS_SPEC_LINES_MAX,	// 線ごとの説明
	};

	//	setting は、欄に最初に表示する条件。nListWidth は線の一覧の幅 [DIP]で、0 は既定
	//	settings は図の設定の読み書きに使う
	CSpectrumDlg(wxWindow* pParent, const CMuFTDRDoc& doc, const HsSpectrumSetting& setting, int nListWidth,
		CAppSettings& settings);

	//	条件で計算して表示する。中止と失敗は false で、前の表示のまま。pParent は進捗の窓の親
	bool						Calculate(wxWindow* pParent);

	const HsSpectrumSetting&	GetSetting() const		{ return m_setting;				}
	const CHsSpectrumResult&	GetResult() const		{ return m_result;				}
	int							GetListWidth() const;		// 線の一覧の幅 [DIP]
	//	表示している線の数(上限で切る前の数)
	static int					CountLines(const CMuFTDRDoc& doc);

private:
	void			CreateLines(wxWindow* pList);		// 線の一覧を作る
	void			ShowSetting();						// m_setting を欄に入れる
	HsSpectrumSetting	ReadSetting() const;			// 欄の条件
	void			ShowResult();						// 結果を図と一覧に出す
	void			UpdateInfo();						// 線ごとの説明を更新する

	void			OnCondition(wxCommandEvent& event);	// 範囲、点数、窓を変えた
	void			OnStyle(wxCommandEvent& event);		// 量と軸を変えた
	void			OnCopyValue(wxCommandEvent& event);
	void			OnCopyList(wxCommandEvent& event);
	void			OnPictureSetting(wxCommandEvent& event);
	void			CopyTable(const CHsTableText& table);	// 表をクリップボードへ
	void			OnCopyGraph(wxCommandEvent& event);
	void			OnSaveSvg(wxCommandEvent& event);

	const CMuFTDRDoc&	m_doc;
	CAppSettings&		m_appSettings;
	HsSpectrumSetting	m_setting;			// 表示している条件
	CHsSpectrumResult	m_result;
	CHsIntArray			m_anChannel;		// 線ごとのチャンネル
	CHsArray<uint32_t>	m_adwColor;			// 線ごとの色
	CHsInt64Array		m_anLinePos;		// 読み取り線の位置(昇順)
	bool				m_bBusy	= false;	// 計算中

	// 子ウィンドウはwxが破棄する
	wxChoice*			m_pRange	= nullptr;
	wxChoice*			m_pFft		= nullptr;
	wxChoice*			m_pWindow	= nullptr;
	wxChoice*			m_pQuantity	= nullptr;
	wxCheckBox*			m_pLogX		= nullptr;
	wxCheckBox*			m_pLogY		= nullptr;
	CSpectrumGraph*		m_pGraph	= nullptr;
	wxStaticText*		m_pHover	= nullptr;
	wxSplitterWindow*	m_pSplitter	= nullptr;	// 左が図、右が線の一覧
};
