#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	MargeGraph.h
//	目的		:	マージの画面のグラフ(旧版の CMargeGraphCtrl)。現在データと追加データを、それぞれの
//					データ番号のまま同じ横軸に重ね、重ね合わせる点の読み取り線を1本ずつ持つ
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include <wx/bitmap.h>
#include <wx/event.h>
#include <wx/window.h>

#include "lib/HsMeas/HsDataMF.h"
#include "lib/HsMeas/HsDateTime.h"

//	読み取り線の位置が変わったときに、親へ送る。GetInt() は線の番号
wxDECLARE_EVENT(HS_EVT_MARGE_LINE, wxCommandEvent);
//	右クリック
wxDECLARE_EVENT(HS_EVT_MARGE_SETUP, wxCommandEvent);

//---------------------------------------------------------------------------------------------------------------------
//	目的:	1本の曲線の表示の設定。添字 0 が現在データ、1 が追加データ
//---------------------------------------------------------------------------------------------------------------------
struct SMargeSeries
{
	int			nChannel	= 0;		// -1 は表示しない
	double		dFrom		= 0.0;		// Y軸の下端
	double		dTo			= 1.0;		// Y軸の上端
	uint32_t	dwColor		= 0;		// 0xRRGGBB
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CMargeGraphクラスの宣言、2つのデータの曲線と読み取り線を描き、
//			マウスとスクロールバーで操作するマージの画面のグラフ
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CMargeGraph : public wxWindow
{
public:
	static constexpr int	DATA_NUM	= 2;	// 重ねるデータの数

	// pParent の子ウィンドウとして作る
	CMargeGraph(wxWindow* pParent, wxWindowID nId);

	//	data は呼び出し元が持つ。読み込んでいないデータは表示しない。内容を替えたら呼び直す
	void				SetData(int i, const CHsDataMF* pData);
	//	下部の帯に書く日時の形式。呼び出し元が持つ
	void				SetDateStyle(const CHsDateTimeStyle* pStyle)	{ m_pDateStyle = pStyle;	}
	//	チャンネルを選び、Y軸を 0%点～100%点にする
	void				SetChannel(int i, int nChannel);
	const SMargeSeries&	GetSeries(int i) const		{ return m_aSeries[i];		}
	//	Y軸と色
	void				SetSeries(int i, const SMargeSeries& series);

	//	横軸。nMode は HS_TIME_MODE_xxx か HS_TMD_TIME_xxx
	int					GetTimeMode() const			{ return m_nMode;			}
	double				GetTimeFrom() const			{ return m_dFrom;			}
	double				GetTimeTo() const			{ return m_dTo;				}
	void				SetAxis(int nMode, double dFrom, double dTo);
	//	横軸の値から表示範囲を求め直す(旧版の ResetScrollBar)
	void				ResetView();
	//	表示範囲。両端はデータ番号で、nEnd の位置は右端の外
	int64_t				GetViewStart() const		{ return m_nStart;			}
	int64_t				GetViewEnd() const			{ return m_nEnd;			}
	//	横軸の値とデータ番号の換算に使うデータ。点数が多い方。なければ nullptr
	const CHsDataMF*	GetAxisData() const;

	int64_t				GetLine(int i) const		{ return m_anLine[i];		}
	//	位置は 0 以上、表示範囲の右端まで(旧版のボタンと同じ)
	void				MoveLine(int i, int64_t nStep);

	//	描き直しが要れば描き直した、曲線の画像(物理ピクセル)
	const wxBitmap&		GetBitmap();
	const wxRect&		GetPlotRect()				{ GetBitmap(); return m_rcPlot;		}
	//	画像の上の座標
	int					PosToX(int64_t nPos);
	int					ValueToY(int i, double dValue);
	int64_t				XToPos(int x);
	//	曲線を描いた回数
	int					GetRenderCount() const		{ return m_nRenderCount;	}

private:
	bool				HasData(int i) const;	// 読み込み済みで、ステップとチャンネルがあるか
	bool				IsDrawn(int i) const;	// 曲線を描けるか(チャンネルと Y軸が正しいか)
	//	点数が多い方のデータ番号。どちらもなければ -1
	int					LongestData() const;
	int64_t				MaxSteps() const;	// LongestData のステップ数。どちらもなければ 0
	//	m_rcPlot を使う座標の変換(画像を作り直さない)
	int					MapX(int64_t nPos) const;				// データ番号から画像の上の x を求める
	int					MapY(int i, double dValue) const;		// 値から画像の上の y を求める
	void				Invalidate();							// 画像を作り直すようにして、再描画を予約する
	void				Render(wxDC& dc, const wxSize& size);	// 画像の全体を描く
	void				DrawCurve(wxDC& dc, int i);				// データ i の曲線を描く
	void				UpdateScrollbar();						// 表示範囲に合わせて、スクロールバーを設定する
	void				ScrollTo(int64_t nStart);				// 表示の幅を変えずに、左端を nStart にする
	//	座標(物理ピクセル)の読み取り線。追加側を優先する。なければ -1
	int					HitLine(int x);
	void				NotifyLine(int i);		// 親へ HS_EVT_MARGE_LINE を送る
	void				EndDrag();				// ドラッグを終え、マウスの取り込みを解く
	int					ToPixel(int x) const;	// 論理座標を物理ピクセルにする
	int					PageWidth() const;		// スクロールバーの1ページ分のステップ数

	// 描画、スクロール、マウスのイベント
	void				OnPaint(wxPaintEvent& event);
	void				OnScroll(wxScrollWinEvent& event);
	void				OnLeftDown(wxMouseEvent& event);
	void				OnMotion(wxMouseEvent& event);
	void				OnLeftUp(wxMouseEvent& event);
	void				OnRightUp(wxMouseEvent& event);
	void				OnCaptureLost(wxMouseCaptureLostEvent& event);

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	ドラッグの種類。なし、読み取り線の移動、横軸の拡大
	//-----------------------------------------------------------------------------------------------------------------
	enum EDrag { DRAG_NONE, DRAG_LINE, DRAG_ZOOM };

	const CHsDateTimeStyle*	m_pDateStyle	= nullptr;	// 下部の帯の日時の形式
	const CHsDataMF*	m_apData[DATA_NUM]	= {};				// 呼び出し元が持つデータ。nullptr はなし
	SMargeSeries		m_aSeries[DATA_NUM];					// 曲線ごとの表示の設定
	int					m_nMode			= HS_TIME_MODE_PERCENT;	// 横軸の指定の方法
	double				m_dFrom			= 0.0;					// 横軸の左端の値
	double				m_dTo			= 100.0;				// 横軸の右端の値
	int64_t				m_nStart		= 0;					// 表示範囲の左端のデータ番号
	int64_t				m_nEnd			= 1;					// 表示範囲の右端のデータ番号
	int64_t				m_anLine[DATA_NUM]	= {};				// 読み取り線のデータ番号

	wxBitmap			m_bitmap;				// 曲線と軸を描いた画像。読み取り線は含まない
	wxRect				m_rcPlot;				// 曲線の領域(画像の物理ピクセル)
	bool				m_bDirty		= true;	// true:画像の作り直しが必要
	int					m_nRenderCount	= 0;	// 画像を作り直した回数

	EDrag				m_eDrag			= DRAG_NONE;	// ドラッグ中の操作
	int					m_nDragLine		= -1;			// ドラッグ中の読み取り線の番号。-1 はなし
	int					m_xDragStart	= 0;			// ドラッグを始めた x(物理ピクセル)
	int					m_xDragNow		= 0;			// ドラッグ中の現在の x(物理ピクセル)
	int					m_xDragOrgLine	= 0;			// ドラッグを始めたときの読み取り線の x
};
