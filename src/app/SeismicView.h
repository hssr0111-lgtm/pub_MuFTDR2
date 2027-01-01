#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	SeismicView.h
//	目的		:	地震波形の画面。左に条件と観測点の一覧、右に選んだ観測点の図
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include <wx/bitmap.h>
#include <wx/panel.h>

#include "AppSettings.h"
#include "ExtGraphRenderer.h"
#include "Printing.h"
#include "core/HsSeismicFigure.h"
#include "doc/MuFTDRDoc.h"

class CHsNumberText;
class wxCheckBox;
class wxChoice;
class wxListCtrl;
class wxListEvent;
class wxSplitterWindow;

//---------------------------------------------------------------------------------------------------------------------
//	目的:	地震波形の画面の部品のIDと、親へ知らせるイベント(wxEVT_MENU)の ID
//---------------------------------------------------------------------------------------------------------------------
enum
{
	ID_SEISMIC_POPUP	= wxID_HIGHEST + 340,	// 右クリックメニューを出す
	ID_SEISMIC_RANGE	= wxID_HIGHEST + 1200,	// 範囲
	ID_SEISMIC_LOWCUT,							// 積分で除く周期
	ID_SEISMIC_SMOOTH,							// 平滑化
	ID_SEISMIC_ROTATE,							// 向きを直す
	ID_SEISMIC_LIST,							// 観測点の一覧
	ID_SEISMIC_PRE,								// P波の前の長さ
	ID_SEISMIC_POST,							// P波の後の長さ
	ID_SEISMIC_AXIS,							// 横軸の種類
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CSeismicContentクラスの宣言、1観測点の図の中身。画面、印刷、コピー、SVG で同じものを描く
// [備考]	計算の結果を持つので、印刷は複製する
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CSeismicContent : public IHsPageContent
{
public:
	//	地震波形の図を描く
	void Draw(IHsExtGraphCanvas& canvas, int nPageWidth, int nPageHeight) const override
	{
		HsDrawSeismicFigure(canvas, nPageWidth, nPageHeight, station, result, caption, strFace.GetData());
	}

	HsWaveStation		station;	// 観測点
	HsWaveResult		result;		// 計算の結果
	HsSeismicCaption	caption;	// 図に書く文字
	CHsString			strFace;	// 書体名
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsSeismicPrintoutクラスの宣言、地震波形の図を1ページで印刷する
// [備考]	図の中身を複製して持つ
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsSeismicPrintout : public CHsPrintout
{
public:
	CHsSeismicPrintout(const CSeismicContent& content, const wxString& strTitle)
		: CHsPrintout(strTitle), m_content(content) {}

	CHsPrintout*	Clone() const override				{ return new CHsSeismicPrintout(m_content, GetTitle());	}
	bool			ForcesLandscape() const override	{ return true;	}
	int				GetDialogMaxPage() const override	{ return 1;		}

protected:
	int64_t			Prepare(wxDC&, const wxSize&, const wxSize&) override		{ return 1;	}
	void			DrawPage(wxDC& dc, int64_t nPage, const wxSize& sizePage, const wxSize& sizePpi) override;

private:
	CSeismicContent	m_content;	// 図の中身の複製
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CSeismicFigureWindowクラスの宣言、地震波形の図かエラーの理由を表示するウィンドウ
//			図はビットマップに描いて持ち、大きさが変わっても計算はし直さない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CSeismicFigureWindow : public wxWindow
{
public:
	explicit CSeismicFigureWindow(wxWindow* pParent);

	//	pContent の図を表示する。nullptr なら strMessage を表示する。pContent は、次の呼び出しまで残ること
	void			SetContent(const CSeismicContent* pContent, const wxString& strMessage);
	//	図のビットマップを最新にする
	void			EnsureBitmap();
	const wxBitmap&	GetBitmap()				{ EnsureBitmap(); return m_bitmap;	}
	int				GetRenderCount() const	{ return m_nRenderCount;			}	// 描き直した回数

private:
	void			OnPaint(wxPaintEvent& event);
	void			OnMouseDown(wxMouseEvent& event);
	void			OnContextMenu(wxContextMenuEvent& event);

	const CSeismicContent*	m_pContent	= nullptr;	// 表示する図
	wxString				m_strMessage;			// 図がないときの文字
	wxBitmap				m_bitmap;				// 描いた図
	bool					m_bDirty		= true;	// true:描き直しが必要
	int						m_nRenderCount	= 0;	// 図を描き直した回数
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CSeismicViewクラスの宣言、地震波形の画面
// [備考]	観測点の検索は、データが変わった後に1度だけする。P波の到着の検出と計算は、表示するときにする
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CSeismicView : public wxPanel
{
public:
	CSeismicView(wxWindow* pParent, const CMuFTDRDoc& doc, CAppSettings& settings);

	//	データが変わったことを知らせる。観測点は次に使うときに探し直す
	void			Invalidate();
	//	3成分のそろう観測点があるか
	bool			HasStations();
	//	画面に表示している(表示する)ときに呼ぶ。必要なら一覧を作り直して、計算する
	void			UpdateView();

	//	図があるか(計算に成功しているか)
	bool			HasFigure() const				{ return m_bFigure;			}
	const CSeismicContent&	GetContent() const		{ return m_content;			}
	//	SVG の最初の名前(データ名_観測点.svg)
	wxString		GetSvgName() const;

	//	試験用
	wxListCtrl&		GetList()						{ return *m_pList;			}
	CSeismicFigureWindow&	GetFigure()				{ return *m_pFigure;		}
	wxSplitterWindow&	GetSplitter()				{ return *m_pSplitter;		}
	int				GetCalcCount() const			{ return m_nCalcCount;		}
	int				GetSearchCount() const			{ return m_nSearchCount;	}
	const wxString&	GetErrorText() const			{ return m_strError;		}
	//	一覧の行の観測点の番号。行が範囲外なら -1
	int				GetRowStation(long nRow) const;

private:
	// 観測点を、必要なら探し直す
	void			FindStations();
	// 一覧を作り直す。選んでいた観測点(コードが同じもの)を選ぶ
	void			FillList();
	// 並べ替えの順を作る
	void			SortStations();
	// 選んでいる観測点を計算して、図を表示する
	void			Calculate();
	// 図に書く日時を作る
	void			MakeCaption(HsSeismicCaption& caption, const HsWaveStation& station, const HsWaveResult& result) const;
	// 条件のコントロールに、今の設定を表示する
	void			ShowSetting();

	// P波の前後の欄の値を設定にして、変わっていれば計算し直す
	void			CommitWindow();

	void			OnSetting(wxCommandEvent& event);
	void			OnAxis(wxCommandEvent& event);
	void			OnSelect(wxListEvent& event);
	void			OnColumn(wxListEvent& event);

	const CMuFTDRDoc&		m_doc;						// 表示する文書
	CAppSettings&			m_settings;					// アプリの設定
	wxSplitterWindow*		m_pSplitter	= nullptr;		// 左右の境目
	wxListCtrl*				m_pList		= nullptr;		// 観測点の一覧
	wxChoice*				m_pRange	= nullptr;
	wxChoice*				m_pLowCut	= nullptr;
	wxChoice*				m_pSmooth	= nullptr;
	wxCheckBox*				m_pRotate	= nullptr;
	CHsNumberText*			m_pPre		= nullptr;		// P波の前の長さ
	CHsNumberText*			m_pPost		= nullptr;		// P波の後の長さ
	wxChoice*				m_pAxis		= nullptr;		// 横軸の種類
	CSeismicFigureWindow*	m_pFigure	= nullptr;		// 図

	CHsWaveStationArray		m_aStation;					// 観測点
	CHsIntArray				m_anOrder;					// 一覧の行の順の観測点の番号
	int						m_nSort		= -1;			// 並べ替えの列。-1 は見つけた順(距離順)
	bool					m_bAscending	= true;
	CHsString				m_strSelected;				// 選んでいる観測点のコード
	bool					m_bSearch	= true;			// true:観測点を探し直す
	bool					m_bPick		= false;		// true:P波の到着を波形から見つける
	bool					m_bList		= true;			// true:一覧を作り直す
	bool					m_bCalc		= true;			// true:計算し直す
	bool					m_bFilling	= false;		// true:一覧を作っている(選択のイベントを無視する)
	int64_t					m_nViewStart	= 0;		// 計算したときの表示範囲
	int64_t					m_nViewEnd		= 0;
	CSeismicContent			m_content;					// 表示する図
	bool					m_bFigure	= false;		// true:図がある
	wxString				m_strError;					// 図がないときの理由
	int						m_nCalcCount	= 0;
	int						m_nSearchCount	= 0;
};
