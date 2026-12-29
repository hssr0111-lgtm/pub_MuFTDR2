#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	MargeDlg.h
//	目的		:	ファイルのマージの画面と、そのグラフ表示設定
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <wx/dialog.h>

#include "MargeGraph.h"
#include "lib/HsMeas/HsDataMF.h"

class CAppSettings;
class CHsNumberText;
class wxChoice;
class CHsColorButton;
class wxSizer;
class wxStaticText;

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CMargeDlgクラス、ファイルのマージの画面。現在データと追加データを並べ、結合する位置を読み取り線で指定する
// [備考]	読み取り線と曲線は CMargeGraph が持つ
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CMargeDlg : public wxDialog
{
public:
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	ファイルのマージの画面の項目のID
	//			i 番目(0 が現在データ、1 が追加データ)の項目は ID_xxx + i
	//-----------------------------------------------------------------------------------------------------------------
	enum
	{
		ID_NAME		= wxID_HIGHEST + 870,	// ファイル名
		ID_FREQ		= ID_NAME + 2,			// 収録周波数
		ID_CHANNELS	= ID_FREQ + 2,			// チャンネル数
		ID_STEPS	= ID_CHANNELS + 2,		// データ数
		ID_CH		= ID_STEPS + 2,			// 表示チャンネルの一覧
		ID_SEL		= ID_CH + 2,			// 「選択」(チャンネル)
		ID_TIME		= ID_SEL + 2,			// 読み取り線の時刻
		ID_VALUE	= ID_TIME + 2,			// 読み取り線の値
		ID_PV10		= ID_VALUE + 2,			// 線を10点戻す
		ID_PV1		= ID_PV10 + 2,			// 線を1点戻す
		ID_FW1		= ID_PV1 + 2,			// 線を1点進める
		ID_FW10		= ID_FW1 + 2,			// 線を10点進める
		ID_FILE		= ID_FW10 + 2,			// 追加データの「選択」(ファイル)
		ID_GRAPH,							// グラフ
	};

	// 画面の作成
	CMargeDlg(wxWindow* pParent, const CHsDataMF& org, CAppSettings& settings);

	//	追加データを読み込んでいるか
	bool				HasAddData() const		{ return m_add.GetSteps() > 0;	}
	//	周波数を現在データに合わせた追加データ
	const CHsDataMF&	GetAddData() const		{ return m_add;					}
	CMargeGraph&		GetGraph()				{ return *m_pGraph;				}

private:
	// 1つ分のデータの枠を作る
	wxSizer*			CreateDataBox(int i);
	//	「選択」。失敗と中止では、前の追加データを保つ
	void				OnFile();
	// 表示チャンネルの変更、選択、グラフ表示設定のイベント
	void				OnChannel(int i);
	void				OnSelect(int i);
	void				OnGraphSetup();
	//	読み取り線の時刻と値
	void				ShowLine(int i);
	// 項目の文字列を設定する
	void				SetText(int nId, const wxString& str);
	// i 番目のデータ
	const CHsDataMF&	Data(int i) const		{ return i == 0 ? m_org : m_add;	}
	//	チャンネルの一覧を作り直す
	void				FillChoice(int i);

	const CHsDataMF&	m_org;							// 現在データ
	CHsDataMF			m_add;							// 追加データ。未読込なら空
	CAppSettings&		m_settings;						// アプリの設定
	CMargeGraph*		m_pGraph		= nullptr;		// 子ウィンドウはwxが破棄する
	wxChoice*			m_apChoice[2]	= {};			// 表示チャンネルの一覧
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CMargeGraphSetupDlgクラス、ファイルのマージの「グラフ表示設定」の画面
// [備考]	旧版の「グラフ表示設定」(マージ)
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CMargeGraphSetupDlg : public wxDialog
{
public:
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	グラフ表示設定の画面の項目のID
	//			i 番目のデータの項目は ID_xxx + i
	//-----------------------------------------------------------------------------------------------------------------
	enum
	{
		ID_ITEM		= wxID_HIGHEST + 910,	// 表示している項目の名前
		ID_Y_FROM	= ID_ITEM + 2,			// Y軸の下端の値
		ID_Y_TO		= ID_Y_FROM + 2,		// Y軸の上端の値
		ID_COLOR	= ID_Y_TO + 2,			// 線の色
		ID_X_FROM	= ID_COLOR + 2,			// 横軸の開始
		ID_X_TO,							// 横軸の終了
		ID_X_UNIT,							// 横軸の単位
		ID_ALL,								// 「全域」
	};

	// 画面の作成
	CMargeGraphSetupDlg(wxWindow* pParent, const CHsDataMF& org, const CHsDataMF& add, const CMargeGraph& graph);

	//	OK で閉じた内容をグラフに反映する
	void			Apply(CMargeGraph& graph) const;

private:
	// 選んでいる単位
	int				GetMode() const;
	//	横軸の値を、単位を変えて表示する
	void			ShowAxis(int nMode, int64_t nStart, int64_t nEnd);
	// 単位の変更と「全域」のイベント
	void			OnUnit();
	void			OnAll();

	const CHsDataMF&		m_axis;						// 横軸の換算に使うデータ。グラフと同じ
	SMargeSeries			m_aSeries[2];				// 2本の系列の設定
	int						m_nMode			= 0;		// 表示している値の単位
	CHsNumberText*			m_apFrom[2]		= {};
	CHsNumberText*			m_apTo[2]		= {};		// Y軸の下端の入力欄
	CHsColorButton*			m_apColor[2]	= {};		// Y軸の上端の入力欄
	CHsNumberText*			m_pXFrom		= nullptr;	// 横軸の開始の入力欄
	CHsNumberText*			m_pXTo			= nullptr;	// 横軸の終了の入力欄
	wxChoice*				m_pUnit			= nullptr;
};
