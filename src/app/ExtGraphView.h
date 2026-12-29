#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	ExtGraphView.h
//	目的		:	詳細グラフと読取り線詳細グラフを表示するウィンドウ。図はビットマップに描いて持つ
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include <wx/bitmap.h>
#include <wx/window.h>

#include "doc/MuFTDRDoc.h"
#include "lib/HsGraph/HsExtGraph.h"

class IExtGraphCfgTarget;

//---------------------------------------------------------------------------------------------------------------------
//	目的:	詳細グラフから親へ知らせるイベント(wxEVT_MENU)の ID
//---------------------------------------------------------------------------------------------------------------------
enum
{
	ID_EXTGRAPH_POPUP	= wxID_HIGHEST + 320,		// 右クリックメニューを出す
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CExtGraphViewクラスの宣言、詳細グラフと読取り線詳細グラフを表示するウィンドウ
//			図はビットマップに描いて持つ
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CExtGraphView : public wxWindow
{
public:
	//	nViewMode は HS_EXT_VIEW_NORMAL か HS_EXT_VIEW_READLINE。
	//	nTimeMode(X軸の単位)と nStartOverride は両方の表示で共有し、呼び出し元が持つ。
	//	nStartOverride は設定の画面で指定した時間軸の開始位置(データ番号)で、負なら文書の表示開始位置を使う。
	//	呼び出し元は、通常グラフを表示するときとデータを開くときに -1 にする。
	//	strIniPath が空なら、既定の .grp はINIのフォルダーを探さず、保存もしない。
	//	strExeDir が空なら EXE のフォルダー
	CExtGraphView(wxWindow* pParent, int nViewMode, const CMuFTDRDoc& doc, int& nTimeMode, int64_t& nStartOverride,
		const wxString& strIniPath, const wxString& strExeDir = wxString());

	//	既定の .grp を読み直す。起動時と、データを開くたびに呼ぶ(再読込では呼ばない)
	void		ReloadDefault();
	//	.grp を読んで反映する(履歴から開くとき)。読めなければ false で、何も変えない
	bool		LoadGrp(const wxString& strPath);
	//	既定の .grp をINIのフォルダーに書く。INIを使わないときは何もせず true
	bool		SaveDefault() const;
	//	設定の画面を開き、OKなら反映して既定の .grp を保存する。データがなければ開かず wxID_CANCEL
	int			ShowSetupDialog(IExtGraphCfgTarget& target);

	//	表示し直す。データの値や名前が変わったときは bData を true にする。
	//	大きさ、単位、起点、読み取り線の変化は、呼ばれたときに調べる
	void		UpdateView(bool bData = false);

	//	図のビットマップを最新にする
	void		EnsureBitmap();
	// 最新の図のビットマップを返す
	const wxBitmap&	GetBitmap()				{ EnsureBitmap(); return m_bitmap;	}
	//	図を描き直した回数
	int			GetRenderCount() const		{ return m_nRenderCount;			}

	// ---- 図のコピーと印刷 ----
	// 表示中の詳細グラフの設定
	const CHsExtGraph&	GetGraph() const	{ return m_graph;					}
	// 描画に使う表示の状態
	CHsExtGraphContext	GetContext() const;
	const CHsDataMF*	GetDrawData() const;		// データがなければ nullptr

private:
	// 描画、大きさ、DPI、マウスのイベント
	void		OnPaint(wxPaintEvent& event);
	void		OnSize(wxSizeEvent& event);
	void		OnDpiChanged(wxDPIChangedEvent& event);
	void		OnMouseDown(wxMouseEvent& event);
	void		OnContextMenu(wxContextMenuEvent& event);

	// 表示の種類に応じた、既定の .grp のファイル名
	wxString	DefaultName() const;
	//	描いた内容から、起点か読み取り線が変わったか
	bool		IsStale() const;

	const CMuFTDRDoc&	m_doc;					// 表示する文書
	const int			m_nViewMode;			// HS_EXT_VIEW_NORMAL か HS_EXT_VIEW_READLINE
	int&				m_nTimeMode;			// X軸の単位。呼び出し元が持つ
	int64_t&			m_nStartOverride;		// 時間軸の開始位置の指定。負なら文書の表示開始位置。呼び出し元が持つ
	wxString			m_strIniDir;			// 空ならINIを使わない
	wxString			m_strExeDir;			// EXE のフォルダー
	CHsExtGraph			m_graph;				// 詳細グラフの設定

	wxBitmap			m_bitmap;				// 描いた図
	bool				m_bDirty		= true;	// true:描き直しが必要
	int					m_nRenderCount	= 0;	// 図を描き直した回数
	// 描いたときの状態
	int					m_nDrawnUnit	= 0;		// X軸の単位
	int64_t				m_nDrawnStart	= 0;		// 時間軸の開始位置
	CHsInt64Array		m_anDrawnLine;				// 読み取り線の位置
	int64_t				m_nDrawnSteps	= 0;		// データのステップ数
	int					m_nDrawnChannels	= 0;	// データのチャンネル数
};
