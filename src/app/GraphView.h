#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	GraphView.h
//	目的		:	グラフを表示し、範囲と読み取り線の操作を受け付けるウィンドウ。
//					曲線はビットマップに描いて持ち、読み取り線などはその上に重ねる。
//					自分の番号の面(文書の GRAPH_*)を表示し、操作を受けるとその面を操作中にする
//	作成		:	2026/12/22	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <wx/arrstr.h>
#include <wx/bitmap.h>
#include <wx/window.h>

#include "AppSettings.h"
#include "GraphRenderer.h"
#include "doc/MuFTDRDoc.h"

class CBalloonTip;

//---------------------------------------------------------------------------------------------------------------------
//	目的:	ステータスバーの欄
//---------------------------------------------------------------------------------------------------------------------
enum
{
	STATUS_MESSAGE,			// マウスの位置もここに出す
	STATUS_DRAW_TIME,		// 曲線の描画にかかった時間
	STATUS_DATA_SIZE,		// データの大きさ
	STATUS_CAP,				// CapsLock の状態
	STATUS_NUM,				// NumLock の状態
	STATUS_DATE,			// 日付
	STATUS_TIME,			// 時刻
	STATUS_FIELDS,			// 欄の数
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	グラフから親へ知らせるイベント(wxEVT_MENU)の ID
//---------------------------------------------------------------------------------------------------------------------
enum
{
	ID_GRAPH_POPUP		= wxID_HIGHEST + 300,		// 右クリックメニューを出す
	ID_GRAPH_LINES_DONE,							// 読み取り線を操作した(読み取り表を選ぶ)
	ID_GRAPH_LINES_MOVING,							// 読み取り線をドラッグしている(ほかの面も描き直す)
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CGraphViewクラスの宣言、グラフを表示し、範囲と読み取り線の操作を受け付けるウィンドウ
// [備考]	曲線はビットマップに描いて持ち、読み取り線などはその上に重ねる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CGraphView : public wxWindow
{
public:
	// コンストラクター。nGraph は表示する面(文書の GRAPH_*)
	CGraphView(wxWindow* pParent, CMuFTDRDoc& doc, const CAppSettings& settings, int nGraph = GRAPH_SINGLE);

	int			GetGraphIndex() const			{ return m_nGraph;	}	// 表示する面の番号
	//	2面の表示で左端に描く、操作中の面の印の幅。1面は 0
	int			GetMarkerWidth() const;
	//	印が押された見た目か
	bool		IsMarkerPressed() const			{ return m_doc.GetActiveGraph() == m_nGraph;	}
	// 値の吹き出しを閉じる
	void		CloseBalloon();
	//	右クリックメニューを出す位置。キーボードからなら左上の近く、マウスなら wxDefaultPosition
	wxPoint		GetPopupPosition() const		{ return m_ptPopup;	}
	//	吹き出しの窓。出したことがなければ nullptr
	wxWindow*	GetBalloonWindow() const;

	//	曲線が変わった後に呼ぶ。スクロールバーを合わせて描き直す
	void		UpdateView();
	//	曲線のビットマップと座標を最新にする
	void		EnsureBitmap();
	const SGraphLayout&	GetLayout()				{ EnsureBitmap(); return m_layout;	}
	//	曲線を描き直した回数
	int			GetRenderCount() const			{ return m_nRenderCount;			}
	int			ToPixel(int x) const;			// ウィンドウ座標からビットマップの画素

	//	読み取り線。座標はビットマップの画素
	int			LineX(int64_t nPos) const;
	//	pt の近くの線の番号。なければ -1。bFromLast なら末尾の線を優先する
	int64_t		HitLine(const wxPoint& pt, bool bFromLast);
	void		AddLineAtCenter();				// 表示範囲の中央に読み取り線を加える
	void		DeleteLinesAtCursor();			// マウスの位置の読み取り線を消す
	void		DeleteLinesAtContext();			// 最後に右クリックした位置
	void		DeleteAllLines();				// 全ての読み取り線を消す
	// 表示範囲の外の読み取り線へ移る。bNext は先か前か、eType と nOffset は移った線の表示位置
	void		JumpLine(bool bNext, EHsJumpType eType, int64_t nOffset);
	//	JumpLine で最後に移った線の番号。表示範囲や設定を変えるか、線を消すか動かすと -1
	int64_t		GetJumpedLine() const;

	const wxArrayString&	GetBalloon() const	{ return m_astrBalloon;				}	// 表示していなければ空

private:
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	ドラッグの種類
	//-----------------------------------------------------------------------------------------------------------------
	enum EDrag
	{
		DRAG_NONE,	// ドラッグしていない
		DRAG_ZOOM,	// 拡大する範囲の指定
		DRAG_LINE,	// 読み取り線の移動
	};

	// 描画、大きさ、スクロール、ホイール、キー、マウスのイベント
	void	OnPaint(wxPaintEvent& event);
	void	OnSize(wxSizeEvent& event);
	void	OnDpiChanged(wxDPIChangedEvent& event);
	void	OnScroll(wxScrollWinEvent& event);
	void	OnWheel(wxMouseEvent& event);
	void	OnKeyDown(wxKeyEvent& event);
	bool	OnLineKey(wxKeyEvent& event);
	void	OnLeftDown(wxMouseEvent& event);
	void	OnLeftUp(wxMouseEvent& event);
	void	OnRightDown(wxMouseEvent& event);
	void	OnRightUp(wxMouseEvent& event);
	void	OnMotion(wxMouseEvent& event);
	void	OnLeave(wxMouseEvent& event);
	void	OnCaptureLost(wxMouseCaptureLostEvent& event);
	void	OnContextMenu(wxContextMenuEvent& event);

	void	RebuildBitmap(const wxSize& size, double dScale, int nDpi);			// 曲線のビットマップを描き直す
	void	UpdateScrollbar();													// 表示範囲に合わせてスクロールバーを設定する
	void	ScrollTo(int64_t nStart, bool bRemember = true);					// 開始位置を変える。bRemember は「前の表示」に残すか
	void	CancelDrag(bool bKeepButton);										// ドラッグを取り消す
	void	EndLineDrag(bool bCanceled);										// 線のドラッグを終える
	void	MoveDragLine(int x);												// ドラッグ中の線をマウスの位置へ動かす
	void	DeleteLinesAt(const wxPoint& pt);									// pt の近くの線を全部消す
	void	NotifyLinesDone();													// 線の操作が終わったことを文書と親へ知らせる
	void	ShowBalloon(const wxPoint& pt, int64_t nPos, bool bCloseOnLeftUp);	// 値の吹き出しを出す
	void	OnSetFocus(wxFocusEvent& event);									// フォーカスを受けたら、この面を操作中にする
	void	DrawMarker(wxDC& dc);												// 操作中の面の印を描く
	//	この面を操作中にする。bFocus なら、2面の表示ではフォーカスも移す
	void	Activate(bool bFocus);
	int64_t	Start() const							{ return m_doc.GetStart(m_nGraph);	}	// この面の表示開始位置
	int64_t	End() const								{ return m_doc.GetEnd(m_nGraph);	}	// この面の表示終了位置
	const CHsLineChartCfgArray&	Cfg() const			{ return m_doc.GetCfg(m_nGraph);	}	// この面のグラフの設定
	void	OnBalloonMouse(wxMouseEvent& event);											// 吹き出しの上のマウスの操作
	void	OnKillFocus(wxFocusEvent& event);												// フォーカスを失ったら吹き出しを閉じる
	//	pt(ビットマップの画素)が、吹き出しを出した位置から動いたか
	bool	IsFarFromBalloon(const wxPoint& pt) const;
	//	ステータスバーのメッセージ欄に出し、RestoreStatus で元の文字に戻す
	void	ShowMessage(const wxString& str);
	void	RestoreMessage();							// ステータスバーのメッセージ欄を元の文字に戻す
	wxString	PositionText(int64_t nPos) const;		// 「時刻 単位[番号]」
	wxString	ValueText(const CHsLineChartCfg& series, int64_t nPos) const;	// 画面の位置の系列の値
	void	ShowLineValues(int64_t nPos);				// 線の位置の値をメッセージ欄に出す
	void	UpdateCursorShape(bool bModifier);			// 線の上なら、左右の矢印のカーソルにする
	void	SetStatus(int nField, const wxString& str);	// ステータスバーの欄に出す
	void	SendToParent(int nId);						// 親へイベントを送る

	CMuFTDRDoc&			m_doc;							// 表示する文書
	const CAppSettings&	m_settings;						// 画面の設定
	const int			m_nGraph;						// 表示する面の番号(GRAPH_*)
	wxBitmap			m_bitmap;						// 曲線を描いたビットマップ
	SGraphLayout		m_layout;						// 描いた配置
	uint64_t			m_nDrawnRevision	= 0;		// 描いたときの文書の図の番号
	bool				m_bDirty			= true;		// DPIの変更など、番号によらず描き直す
	int					m_nDrawnDpi			= 0;		// 描いたときの DPI
	int					m_nDrawnFontSize	= 0;		// 描いたときの文字の大きさ
	int					m_nRenderCount		= 0;		// 曲線を描き直した回数

	EDrag				m_eDrag				= DRAG_NONE;	// ドラッグの状態
	int					m_xDragStart		= 0;		// ビットマップの画素
	int					m_xDragNow			= 0;		// ドラッグ中のマウスの X 座標
	int64_t				m_nDragLine			= -1;		// ドラッグ中の線の番号。-1 はなし
	int64_t				m_nDragOrgPos		= 0;		// ドラッグを始めたときの線の位置(データ番号)
	int					m_xDragOrgLine		= 0;		// ドラッグを始めたときの線の X 座標

	wxPoint				m_ptMouse;						// 最後のマウスの位置(ビットマップの画素)
	bool				m_bMouseIn			= false;	// true:マウスがこのウィンドウの中にある
	wxPoint				m_ptContext;					// 最後に右クリックした位置
	bool				m_bSkipRightUp		= false;	// true:次の右ボタンを離す操作は無視する

	wxArrayString		m_astrBalloon;					// 吹き出しの文字。空なら表示していない
	wxPoint				m_ptBalloon;					// 吹き出しを出した位置(ビットマップの画素)
	bool				m_bBalloonOnLeftUp	= false;	// 左ボタンを離すと閉じる
	CBalloonTip*		m_pBalloon			= nullptr;	// このウィンドウの子。破棄はwxが行う
	wxPoint				m_ptPopup			= wxDefaultPosition;	// 右クリックメニューを出す位置

	int					m_yDragStart		= 0;		// 拡大の枠。ビットマップの画素
	int					m_yDragNow			= 0;

	int64_t				m_nJumpPos			= -1;		// 最後に移った線の位置と、移った後の図の番号
	uint64_t			m_nJumpRevision		= 0;
	EHsJumpType			m_eJumpType			= EHsJumpType::Center;	// 最後に移ったときの表示位置の種類
	int64_t				m_nJumpOffset		= 0;					// 最後に移ったときの位置の指定値

	bool				m_bMessage			= false;	// メッセージ欄に出している
	wxString			m_strMessage;					// 出した文字
	wxString			m_strMessageOld;				// 出す前の文字

	double				m_dDrawMsPerSample	= 0.0;		// 描画時間の平均。待ちカーソルの判断に使う
	int					m_nDrawCount		= 0;		// 測った描画の回数

	int64_t				m_nScrollUnit		= 1;		// スクロールバー1目盛のサンプル数
	bool				m_bTracking			= false;	// つまみのドラッグ中

	// ホイールの端数。回転量×移動するサンプル数で持ち、1回分の回転量で割った余り
	int64_t				m_nWheelRest		= 0;
	bool				m_bWheelCtrl		= false;	// 端数をためているときの Ctrl の状態
	uint64_t			m_nWheelSerial		= 0;		// 端数をためているデータの番号
};
