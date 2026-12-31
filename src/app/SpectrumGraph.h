#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	SpectrumGraph.h
//	目的		:	スペクトルの図の部品。対数と等間隔の軸、ドラッグの拡大、マウスの位置の値、図のコピー
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include <wx/bitmap.h>
#include <wx/colour.h>
#include <wx/event.h>
#include <wx/font.h>
#include <wx/window.h>

#include "AppSettings.h"
#include "core/HsSpectrum.h"

struct CHsGraphPicture;

//	表示する周波数の範囲が変わったときに、親へ送る
wxDECLARE_EVENT(HS_EVT_SPEC_VIEW, wxCommandEvent);
//	マウスの位置の値が変わったときに、親へ送る。GetString() は表示する文字列
wxDECLARE_EVENT(HS_EVT_SPEC_HOVER, wxCommandEvent);

//---------------------------------------------------------------------------------------------------------------------
//	目的:	図の色。0xRRGGBB
//---------------------------------------------------------------------------------------------------------------------
struct SSpectrumColors
{
	uint32_t	dwBack	= 0xFFFFFF;
	uint32_t	dwText	= 0x000000;
	uint32_t	dwGrid	= 0xC0C0C0;
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CSpectrumGraphクラスの宣言、スペクトルの線を描き、拡大とマウスの位置の表示をする
// [備考]	結果は呼び出し元が持つ。内容を替えたら SetResult を呼ぶ。線の番号は result.aLine の番号
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CSpectrumGraph : public wxWindow
{
public:
	CSpectrumGraph(wxWindow* pParent, wxWindowID nId, const SSpectrumColors& colors);

	//	aColor は線ごとの色、aShow は表示の有無。どちらも result.aLine と同じ数
	void			SetResult(const CHsSpectrumResult* pResult, const CHsArray<uint32_t>& aColor,
						const CHsBoolArray& aShow);
	void			SetShow(int nLine, bool bShow);
	void			SetStyle(EHsSpecQuantity eQuantity, bool bLogX, bool bLogY);
	//	条件の文字列。図の上に書く
	void			SetCaption(const wxString& strCaption);

	//	表示する周波数の範囲 [Hz]。対数の軸では、下端は 0 より大きい
	void			GetXRange(double& dLo, double& dHi) const;
	void			Zoom(double dLo, double dHi);		// 範囲を拡大する
	void			ResetZoom();						// 全体に戻す
	bool			IsZoomed() const			{ return m_bZoom;			}
	//	縦軸の範囲。描いた後に有効
	void			GetYRange(double& dLo, double& dHi)	{ GetBitmap(); dLo = m_dYLo; dHi = m_dYHi;	}

	//	描き直しが要れば描き直した画像(物理ピクセル)
	const wxBitmap&	GetBitmap();
	const wxRect&	GetPlotRect()				{ GetBitmap(); return m_rcPlot;	}
	//	図としてのコピーの内容を作る
	bool			CreatePicture(CHsGraphPicture& picture, const SSpectrumPictureStyle& style);
	//	図を SVG にする。大きさはコピーの図と同じ
	bool			CreateSvg(CHsByteArray& abSvg, const SSpectrumPictureStyle& style);

private:
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	軸の目盛り1本
	//-----------------------------------------------------------------------------------------------------------------
	struct STick
	{
		double	dValue	= 0.0;
		bool	bMajor	= false;	// true:文字を書く
	};

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	文字の大きさと、それに合わせた長さ(描く先の座標)
	//-----------------------------------------------------------------------------------------------------------------
	struct SLayout
	{
		wxFont		fontValue;				// 軸の数値
		wxFont		fontLabel;				// 軸の項目名
		wxFont		fontLegend;				// 凡例
		wxFont		fontCaption;			// 条件の文字
		int			nValuePixel	= 0;		// 文字の高さ
		int			nLabelPixel	= 0;
		int			nLegendPixel	= 0;
		int			nCaptionPixel	= 0;
		int			nCaptionHeight	= 0;	// 条件の行の高さ
		int			nLinePen	= 1;		// スペクトルの線の幅
		int			nFramePen	= 1;		// 枠の幅
		int			nGridPen	= 1;		// 目盛りの線の幅
		int			nMarkPen	= 1;		// 凡例の見本の線の幅
		int			nMark		= 0;		// 凡例の見本の長さ
		int			nMarkGap	= 0;		// 凡例の見本と名前の間
		int			nEntryGap	= 0;		// 凡例の項目の間
		int			nRowHeight	= 0;		// 凡例の行の高さ
		int			nRows		= 0;		// 凡例の行の上限
		int			nTextTop	= 0;		// 凡例の行の中の、名前の上の空き
		bool		bEllipsize	= false;	// 幅に入らない名前の後ろを省く
		int			nTickGap	= 0;		// 横軸の数値の上の空き
	};

	//	軸の目盛りを作る。bLog なら 10 のべき乗と補助線
	static void		MakeTicks(double dLo, double dHi, bool bLog, int nSpace, int nLabel, CHsArray<STick>& aTick);

	bool			IsLineShown(int nLine) const;			// 描く線か
	double			FirstFreq() const;					// 表示する線の一番低い 0 でない周波数
	double			LastFreq() const;					// 表示する線の一番高い周波数
	void			CalcYRange(double dLo, double dHi);	// 表示範囲の値に合わせて、縦軸の範囲を決める
	double			XOfFreq(double dFreq) const;		// 周波数の x 座標
	double			FreqOfX(double x) const;			// x 座標の周波数
	double			YOfValue(double dValue) const;		// 値の y 座標
	wxString		QuantityLabel() const;				// 縦軸の量と単位
	//	図の全体を描く。pStyle はコピーと SVG の書式で、nullptr は画面の描き方
	void			Draw(wxDC& dc, const wxSize& size, double dScale, const SSpectrumPictureStyle* pStyle = nullptr);
	//	図のコピーと SVG の文字の大きさと余白を決めて、m_rcPlot などを入れる
	SLayout			PictureLayout(wxDC& dc, const wxSize& size, double dScale, const SSpectrumPictureStyle& style);
	//	凡例。使った高さを返す。bDraw が false なら高さを測るだけ
	int				DrawLegend(wxDC& dc, const wxRect& rect, const SLayout& layout, bool bDraw);
	void			DrawLine(wxDC& dc, int nLine);		// 1本の線
	void			Invalidate();						// 画像を作り直すようにする
	void			NotifyView();
	void			Hover(const wxPoint& pt);			// pt は物理ピクセル
	wxPoint			ToPixel(const wxPoint& pt) const;

	void			OnPaint(wxPaintEvent& event);
	void			OnSize(wxSizeEvent& event);
	void			OnLeftDown(wxMouseEvent& event);
	void			OnLeftUp(wxMouseEvent& event);
	void			OnDClick(wxMouseEvent& event);
	void			OnMotion(wxMouseEvent& event);
	void			OnLeave(wxMouseEvent& event);
	void			OnCaptureLost(wxMouseCaptureLostEvent& event);

	const CHsSpectrumResult*	m_pResult	= nullptr;
	CHsArray<uint32_t>	m_aColor;
	CHsBoolArray		m_aShow;
	SSpectrumColors		m_colors;
	wxString			m_strCaption;
	EHsSpecQuantity		m_eQuantity	= EHsSpecQuantity::Amplitude;
	bool				m_bLogX		= true;
	bool				m_bLogY		= true;
	bool				m_bZoom		= false;	// true:m_dZoomLo ～ m_dZoomHi を表示する
	double				m_dZoomLo	= 0.0;
	double				m_dZoomHi	= 0.0;

	// 描くときに決める値(画像の物理ピクセル)
	wxRect				m_rcPlot;
	double				m_dXLo		= 0.0;
	double				m_dXHi		= 1.0;
	double				m_dYLo		= 0.0;
	double				m_dYHi		= 1.0;

	wxBitmap			m_bitmap;
	bool				m_bDirty	= true;
	bool				m_bDrag		= false;
	int					m_xFrom		= 0;		// ドラッグの始まりと今の x(物理ピクセル)
	int					m_xTo		= 0;
};
