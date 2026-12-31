//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	SpectrumGraph.cpp
//	目的		:	スペクトルの図の部品
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "SpectrumGraph.h"

#include <algorithm>
#include <cmath>

#include <wx/brush.h>
#include <wx/control.h>
#include <wx/dcbuffer.h>
#include <wx/dcclient.h>
#include <wx/dcmemory.h>
#include <wx/dcsvg.h>
#include <wx/fontenum.h>
#include <wx/pen.h>
#include <wx/settings.h>

#include "GraphRenderer.h"
#include "WxText.h"
#include "platform/HsPlatformGraph.h"

wxDEFINE_EVENT(HS_EVT_SPEC_VIEW, wxCommandEvent);
wxDEFINE_EVENT(HS_EVT_SPEC_HOVER, wxCommandEvent);

namespace
{
	constexpr int		FONT_PIXEL		= 12;		// 文字の高さ(96dpi)。9ポイント
	constexpr int		MIN_DRAG		= 4;		// これより短いドラッグは拡大しない
	constexpr int		LEGEND_ROWS		= 4;		// 凡例の行の上限
	constexpr int		PICTURE_WIDTH	= 25000;	// 図のコピーの大きさ [0.01mm]
	constexpr int		PICTURE_HEIGHT	= 15000;
	constexpr int		PICTURE_DPI		= 300;

	wxColour Colour(uint32_t dw)
	{
		return wxColour((dw >> 16) & 0xFF, (dw >> 8) & 0xFF, dw & 0xFF);
	}

	// 図のコピーの大きさ(PICTURE_DPI の座標)
	wxSize PictureSize()
	{
		return wxSize(wxRound(PICTURE_WIDTH * PICTURE_DPI / 2540.0), wxRound(PICTURE_HEIGHT * PICTURE_DPI / 2540.0));
	}

	int Round(double d)
	{
		return static_cast<int>(std::lround(d));
	}

	// 図のコピーと SVG の文字の設定。高さは nPixel。
	// SVG の DC は文字の大きさを 96dpi のポイントで書き出すので、画面の倍率に関係なく高さから決める
	void SetPictureFont(wxDC& dc, wxFont font, int nPixel)
	{
		if (dynamic_cast<wxSVGFileDC*>(&dc))
		{
			font.SetFractionalPointSize(nPixel * 72.0 / 96.0);
			dc.SetFont(font);
		}
		else
		{
			HsSetPixelFont(dc, font, nPixel);
		}
	}

	// 書式のフォント。書体が使えなければ、画面の標準の書体
	wxFont PictureFont(const CHsGraphFont& font)
	{
		wxFont			result	= wxSystemSettings::GetFont(wxSYS_DEFAULT_GUI_FONT);
		const wxString	strFace	= HsPlatformFontFace(ToWx(font.strFace));
		if (!font.strFace.IsEmpty() && wxFontEnumerator::IsValidFacename(strFace))
		{
			result.SetFaceName(strFace);
		}
		result.SetNumericWeight(font.nWeight);
		result.SetStyle(font.byItalic != 0 ? wxFONTSTYLE_ITALIC : wxFONTSTYLE_NORMAL);
		return result;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	図のコピーを描く。大きさは wxDC の座標
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	template <class FUNC>
	class CPainter : public IHsPicturePainter
	{
	public:
		explicit CPainter(FUNC func) : m_func(func)	{}
		void	Paint(wxDC& dc) override	{ m_func(dc);	}

	private:
		FUNC	m_func;
	};
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSpectrumGraph::CSpectrumGraph
// [機能]	図の窓を作り、イベントを登録する
// [引数]	pParent	: 親のウィンドウ
//			nId		: ウィンドウの番号
//			colors	: 図の色
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CSpectrumGraph::CSpectrumGraph(wxWindow* pParent, wxWindowID nId, const SSpectrumColors& colors)
	: m_colors(colors)
{
	SetBackgroundStyle(wxBG_STYLE_PAINT);
	Create(pParent, nId, wxDefaultPosition, wxDefaultSize, wxBORDER_SUNKEN | wxFULL_REPAINT_ON_RESIZE);
	Bind(wxEVT_PAINT, &CSpectrumGraph::OnPaint, this);
	Bind(wxEVT_SIZE, &CSpectrumGraph::OnSize, this);
	Bind(wxEVT_LEFT_DOWN, &CSpectrumGraph::OnLeftDown, this);
	Bind(wxEVT_LEFT_UP, &CSpectrumGraph::OnLeftUp, this);
	Bind(wxEVT_LEFT_DCLICK, &CSpectrumGraph::OnDClick, this);
	Bind(wxEVT_MOTION, &CSpectrumGraph::OnMotion, this);
	Bind(wxEVT_LEAVE_WINDOW, &CSpectrumGraph::OnLeave, this);
	Bind(wxEVT_MOUSE_CAPTURE_LOST, &CSpectrumGraph::OnCaptureLost, this);
}

void CSpectrumGraph::Invalidate()
{
	m_bDirty = true;
	Refresh(false);
}

void CSpectrumGraph::SetResult(const CHsSpectrumResult* pResult, const CHsArray<uint32_t>& aColor,
	const CHsBoolArray& aShow)
{
	m_pResult	= pResult;
	m_aColor	= aColor;
	m_aShow		= aShow;
	Invalidate();
}

void CSpectrumGraph::SetShow(int nLine, bool bShow)
{
	if (nLine >= 0 && nLine < m_aShow.GetSize())
	{
		m_aShow[nLine] = bShow ? 1 : 0;
		Invalidate();
	}
}

void CSpectrumGraph::SetStyle(EHsSpecQuantity eQuantity, bool bLogX, bool bLogY)
{
	m_eQuantity	= eQuantity;
	m_bLogX		= bLogX;
	m_bLogY		= bLogY;
	Invalidate();
}

void CSpectrumGraph::SetCaption(const wxString& strCaption)
{
	m_strCaption = strCaption;
	Invalidate();
}

bool CSpectrumGraph::IsLineShown(int nLine) const
{
	return m_pResult && nLine < m_aShow.GetSize() && m_aShow[nLine] && m_pResult->aLine[nLine].IsValid();
}

double CSpectrumGraph::FirstFreq() const
{
	double	d	= 0.0;
	for (int i = 0; m_pResult && i < m_pResult->aLine.GetSize(); ++i)
	{
		if (IsLineShown(i) && (d <= 0.0 || m_pResult->aLine[i].GetFreq(1) < d))
		{
			d = m_pResult->aLine[i].GetFreq(1);
		}
	}
	return d;
}

double CSpectrumGraph::LastFreq() const
{
	double	d	= 0.0;
	for (int i = 0; m_pResult && i < m_pResult->aLine.GetSize(); ++i)
	{
		if (IsLineShown(i))
		{
			d = std::max(d, m_pResult->aLine[i].GetFreq(m_pResult->aLine[i].GetBins() - 1));
		}
	}
	return d;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSpectrumGraph::GetXRange
// [機能]	表示する周波数の範囲を返す
// [引数]	dLo	: 下端の出力先
//			dHi	: 上端の出力先
// [戻値]	なし
// [備考]	拡大していなければ、表示する線の全部。線がなければ 0.1～10
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSpectrumGraph::GetXRange(double& dLo, double& dHi) const
{
	const double	dFirst	= FirstFreq();
	dHi	= LastFreq();
	dLo	= m_bLogX ? dFirst : 0.0;
	if (!(dHi > dLo))
	{
		dLo	= m_bLogX ? 0.1 : 0.0;
		dHi	= 10.0;
	}
	if (m_bZoom)
	{
		const double	dZoomLo	= std::max(m_dZoomLo, dLo);
		const double	dZoomHi	= std::min(m_dZoomHi, dHi);
		if (dZoomHi > dZoomLo)
		{
			dLo	= dZoomLo;
			dHi	= dZoomHi;
		}
	}
}

void CSpectrumGraph::Zoom(double dLo, double dHi)
{
	const double	dFirst	= FirstFreq();
	dLo = std::max(dLo, 0.0);
	// 一番細かい線の 2 区間より狭くはしない
	if (!(dFirst > 0.0) || !(dHi - dLo >= 2.0 * dFirst))
	{
		return;
	}
	m_bZoom		= true;
	m_dZoomLo	= dLo;
	m_dZoomHi	= dHi;
	Invalidate();
	NotifyView();
}

void CSpectrumGraph::ResetZoom()
{
	m_bZoom = false;
	Invalidate();
	NotifyView();
}

void CSpectrumGraph::NotifyView()
{
	wxCommandEvent	event(HS_EVT_SPEC_VIEW, GetId());
	event.SetEventObject(this);
	ProcessWindowEvent(event);
}

void CSpectrumGraph::CalcYRange(double dLo, double dHi)
{
	double	dMin	= 0.0;
	double	dMax	= 0.0;
	bool	bFound	= false;
	for (int i = 0; m_pResult && i < m_pResult->aLine.GetSize(); ++i)
	{
		if (!IsLineShown(i))
		{
			continue;
		}
		const CHsSpectrumLine&	line	= m_pResult->aLine[i];
		for (int64_t k = m_bLogX ? 1 : 0; k < line.GetBins(); ++k)
		{
			const double	f	= line.GetFreq(k);
			if (f < dLo || f > dHi)
			{
				continue;
			}
			const double	d	= line.GetValue(m_eQuantity, k);
			if (!std::isfinite(d) || (m_bLogY && !(d > 0.0)))
			{
				continue;
			}
			dMin	= bFound ? std::min(dMin, d) : d;
			dMax	= bFound ? std::max(dMax, d) : d;
			bFound	= true;
		}
	}
	if (!m_bLogY)
	{
		m_dYLo	= 0.0;
		m_dYHi	= (bFound && dMax > 0.0) ? dMax * 1.05 : 1.0;
		return;
	}
	if (!bFound)
	{
		m_dYLo	= 0.1;
		m_dYHi	= 10.0;
		return;
	}
	// 丸めの誤差だけの小さい値で、縦軸がつぶれないようにする
	dMin = std::max(dMin, dMax * 1.0e-12);
	const double	dPad	= std::max(std::log10(dMax / dMin), 0.5) * 0.04;
	m_dYLo	= dMin * std::pow(10.0, -dPad);
	m_dYHi	= dMax * std::pow(10.0, dPad);
}

double CSpectrumGraph::XOfFreq(double dFreq) const
{
	const double	r	= m_bLogX ? std::log(std::max(dFreq, 1.0e-300) / m_dXLo) / std::log(m_dXHi / m_dXLo)
		: (dFreq - m_dXLo) / (m_dXHi - m_dXLo);
	return m_rcPlot.x + r * (m_rcPlot.width - 1);
}

double CSpectrumGraph::FreqOfX(double x) const
{
	const double	r	= (x - m_rcPlot.x) / std::max(m_rcPlot.width - 1, 1);
	return m_bLogX ? m_dXLo * std::pow(m_dXHi / m_dXLo, r) : m_dXLo + r * (m_dXHi - m_dXLo);
}

double CSpectrumGraph::YOfValue(double dValue) const
{
	double	r	= -1.0;		// 対数で 0 以下と、非数は下の外
	if (m_bLogY && dValue > 0.0)
	{
		r = std::log(dValue / m_dYLo) / std::log(m_dYHi / m_dYLo);
	}
	else if (!m_bLogY && std::isfinite(dValue))
	{
		r = (dValue - m_dYLo) / (m_dYHi - m_dYLo);
	}
	const double	y	= m_rcPlot.y + (1.0 - r) * (m_rcPlot.height - 1);
	return std::clamp(y, static_cast<double>(m_rcPlot.y) - 100.0,
		static_cast<double>(m_rcPlot.y + m_rcPlot.height) + 100.0);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSpectrumGraph::MakeTicks
// [機能]	軸の目盛りを作る
// [引数]	dLo		: 下端
//			dHi		: 上端
//			bLog	: true:対数の軸
//			nSpace	: 軸の長さ
//			nLabel	: 文字1つに要る長さ
//			aTick	: 出力先
// [戻値]	なし
// [備考]	対数の軸は 10 のべき乗と 2～9 の補助線。範囲が狭ければ、等間隔の目盛り
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSpectrumGraph::MakeTicks(double dLo, double dHi, bool bLog, int nSpace, int nLabel, CHsArray<STick>& aTick)
{
	aTick.RemoveAll();
	if (!(dHi > dLo) || !std::isfinite(dHi - dLo))
	{
		return;
	}
	const double	dDecade	= bLog ? std::log10(dHi / dLo) : 0.0;
	if (bLog && dDecade >= 0.75 && dDecade < 40.0)
	{
		const int	nLast	= static_cast<int>(std::floor(std::log10(dHi)));
		for (int e = static_cast<int>(std::floor(std::log10(dLo))); e <= nLast; ++e)
		{
			for (int m = 1; m <= 9; ++m)
			{
				const double	d	= m * std::pow(10.0, e);
				if (d >= dLo * (1.0 - 1.0e-9) && d <= dHi * (1.0 + 1.0e-9))
				{
					aTick.Add(STick{ d, m == 1 || dDecade < 1.2 || (dDecade < 3.0 && (m == 2 || m == 5)) });
				}
			}
		}
		return;
	}
	const double	dRaw	= (dHi - dLo) / std::max(nSpace / std::max(nLabel, 1), 1);
	double			dStep	= std::pow(10.0, std::floor(std::log10(dRaw)));
	dStep *= dStep >= dRaw ? 1.0 : 2.0 * dStep >= dRaw ? 2.0 : 5.0 * dStep >= dRaw ? 5.0 : 10.0;
	const double	dFirst	= std::ceil(dLo / dStep - 1.0e-9);
	for (int i = 0; i < 1000; ++i)
	{
		const double	d	= (dFirst + i) * dStep;
		if (d > dHi + dStep * 1.0e-9)
		{
			break;
		}
		aTick.Add(STick{ d, true });
	}
}

wxString CSpectrumGraph::QuantityLabel() const
{
	const wxString	strName	= U(m_eQuantity == EHsSpecQuantity::Amplitude ? "振幅"
		: m_eQuantity == EHsSpecQuantity::Asd ? "パワースペクトル密度の平方根" : "パワースペクトル密度");
	// 単位は、表示する線で同じときだけ書く
	CHsString	strUnit;
	bool		bFirst	= true;
	for (int i = 0; m_pResult && i < m_pResult->aLine.GetSize(); ++i)
	{
		if (!IsLineShown(i))
		{
			continue;
		}
		if (!bFirst && strUnit.Compare(m_pResult->aLine[i].strUnit) != 0)
		{
			return strName;
		}
		strUnit	= m_pResult->aLine[i].strUnit;
		bFirst	= false;
	}
	const CHsString	str	= HsSpectrumUnit(strUnit, m_eQuantity);
	return str.IsEmpty() ? strName : strName + " [" + ToWx(str) + "]";
}

int CSpectrumGraph::DrawLegend(wxDC& dc, const wxRect& rect, const SLayout& layout, bool bDraw)
{
	int			x		= rect.x;
	int			nRows	= 0;
	int			nRest	= 0;
	for (int i = 0; m_pResult && i < m_pResult->aLine.GetSize(); ++i)
	{
		if (!IsLineShown(i))
		{
			continue;
		}
		wxString	str		= ToWx(m_pResult->aLine[i].strName);
		if (layout.bEllipsize)
		{
			str = wxControl::Ellipsize(str, dc, wxELLIPSIZE_END,
				std::max(rect.width - layout.nMark - layout.nMarkGap, 1), wxELLIPSIZE_FLAGS_NONE);
		}
		const int		nWidth	= layout.nMark + layout.nMarkGap + dc.GetTextExtent(str).x;
		if (nRows == 0 || (x > rect.x && x + nWidth > rect.x + rect.width))
		{
			if (nRows >= layout.nRows)
			{
				++nRest;
				continue;
			}
			x = rect.x;
			++nRows;
		}
		const int	y	= rect.y + (nRows - 1) * layout.nRowHeight;
		if (bDraw)
		{
			dc.SetPen(wxPen(Colour(m_aColor[i]), layout.nMarkPen));
			dc.DrawLine(x, y + layout.nRowHeight / 2, x + layout.nMark, y + layout.nRowHeight / 2);
			dc.DrawText(str, x + layout.nMark + layout.nMarkGap, y + layout.nTextTop);
		}
		x += nWidth + layout.nEntryGap;
	}
	if (nRest > 0)
	{
		if (bDraw)
		{
			dc.DrawText(wxString::Format(U("ほか %d 本"), nRest), rect.x, rect.y + nRows * layout.nRowHeight + layout.nTextTop);
		}
		++nRows;
	}
	return nRows * layout.nRowHeight;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSpectrumGraph::PictureLayout
// [機能]	図のコピーと SVG の文字の大きさと余白を決める
// [引数]	dc		: 描画先
//			size	: 大きさ(dc の座標)
//			dScale	: 96dpi に対する倍率
//			style	: 書式
// [戻値]	文字の大きさと長さ。m_rcPlot、m_dXLo などの表示範囲も入れる
// [備考]	図の領域が縦横の 1/4 より狭くなるか、文字列が図に入らないときは、文字を小さくする
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CSpectrumGraph::SLayout CSpectrumGraph::PictureLayout(wxDC& dc, const wxSize& size, double dScale,
	const SSpectrumPictureStyle& style)
{
	constexpr int	PIXEL_MIN	= 8;		// これより小さくはしない(96dpi)
	const auto		Dip			= [dScale](int n) { return Round(n * dScale); };
	// 1/10ポイントから、描く先の画素
	const auto		Pixel		= [dScale](double dPoint) { return std::max(Round(dPoint * dScale * 96.0 / 72.0), 1); };
	SLayout	layout;
	layout.fontValue		= PictureFont(style.fontValue);
	layout.fontLabel		= PictureFont(style.fontLabel);
	layout.fontLegend		= PictureFont(style.fontLegend);
	layout.fontCaption		= PictureFont(style.fontCaption);
	layout.nValuePixel		= Pixel(std::abs(style.fontValue.nHeight) / 10.0);
	layout.nLabelPixel		= Pixel(std::abs(style.fontLabel.nHeight) / 10.0);
	layout.nLegendPixel		= Pixel(std::abs(style.fontLegend.nHeight) / 10.0);
	layout.nCaptionPixel	= Pixel(std::abs(style.fontCaption.nHeight) / 10.0);
	layout.nLinePen			= Pixel(style.dLineWidth);
	layout.nFramePen		= Pixel(style.dFrameWidth);
	layout.nGridPen			= Pixel(style.dGridWidth);
	layout.nMarkPen			= layout.nLinePen * 2;
	GetXRange(m_dXLo, m_dXHi);
	CalcYRange(m_dXLo, m_dXHi);
	const int		nPad		= Dip(8);
	const int		nHalf		= (layout.nFramePen + 1) / 2;		// 枠の線が、図の領域の外へ出る幅
	const wxString	strX		= U("周波数 [Hz]");
	// 下限まで、大きさを 1割小さくする。小さくできたら true
	const auto		Shrink		= [&Dip](int& nPixel)
	{
		const int	nNew	= std::max(nPixel * 9 / 10, std::min(nPixel, Dip(PIXEL_MIN)));
		const bool	bDone	= nNew < nPixel;
		nPixel = nNew;
		return bDone;
	};
	for (;;)
	{
		SetPictureFont(dc, layout.fontLabel, layout.nLabelPixel);
		const int	nLabel		= dc.GetCharHeight();
		const int	nTitleX		= dc.GetTextExtent(strX).x;
		const int	nTitleY		= dc.GetTextExtent(QuantityLabel()).x;
		SetPictureFont(dc, layout.fontCaption, layout.nCaptionPixel);
		layout.nCaptionHeight	= dc.GetCharHeight();
		const int	nCaption	= dc.GetTextExtent(m_strCaption).x;
		SetPictureFont(dc, layout.fontLegend, layout.nLegendPixel);
		const int	nLegend		= dc.GetCharHeight();
		layout.nMark		= std::max(Dip(18), nLegend);
		layout.nMarkGap		= std::max(Dip(3), nLegend / 5);
		layout.nEntryGap	= std::max(Dip(14), nLegend / 2);
		layout.nRowHeight	= std::max(nLegend + Dip(2), layout.nMarkPen + Dip(2));
		layout.nRows		= std::clamp(size.y / 4 / layout.nRowHeight, 1, LEGEND_ROWS);
		layout.nTextTop		= (layout.nRowHeight - nLegend) / 2;
		layout.bEllipsize	= true;
		const int	nLegendTop	= Dip(4) + layout.nCaptionHeight + Dip(2);
		SetPictureFont(dc, layout.fontValue, layout.nValuePixel);
		const int	nValue		= dc.GetCharHeight();
		layout.nTickGap		= std::max(Dip(4), nValue / 2) + nHalf;
		const int	nColumn	= Dip(6) + nLabel + Dip(4);		// 左の端の、縦軸の項目名の幅
		const int	nRight	= std::max({ Dip(28), dc.GetTextExtent("00000").x / 2, nHalf + Dip(2) });
		const int	nBottom	= size.y - Dip(6) - nLabel - Dip(2) - nValue - layout.nTickGap;
		// 凡例は図の左端にそろえる。左端は数値の幅で決まるので、2回で合わせる
		int	nLeft	= nColumn + dc.GetTextExtent("000").x + Dip(4) + nHalf;
		int	nTop	= 0;
		for (int nPass = 0; nPass < 2; ++nPass)
		{
			SetPictureFont(dc, layout.fontLegend, layout.nLegendPixel);
			nTop = nLegendTop + DrawLegend(dc, wxRect(nLeft, 0, std::max(size.x - nPad - nLeft, 1), 0), layout, false)
				+ std::max(Dip(6), nValue / 2 + Dip(2)) + nHalf;
			SetPictureFont(dc, layout.fontValue, layout.nValuePixel);
			CHsArray<STick>	aY;
			MakeTicks(m_dYLo, m_dYHi, m_bLogY, nBottom - nTop, nValue * 2, aY);
			for (int i = 0; i < aY.GetSize(); ++i)
			{
				if (aY[i].bMajor)
				{
					nLeft = std::max(nLeft, nColumn + dc.GetTextExtent(wxString::Format("%g", aY[i].dValue)).x
						+ Dip(4) + nHalf);
				}
			}
		}
		m_rcPlot = wxRect(nLeft, nTop, std::max(size.x - nLeft - nRight, 2), std::max(nBottom - nTop, 2));
		// 入らない文字だけを小さくする。小さくできるものがなければ、そのままにする
		bool	bAgain	= false;
		if (nBottom - nTop < size.y / 4 || size.x - nLeft - nRight < size.x / 4)
		{
			for (int* pPixel : { &layout.nValuePixel, &layout.nLabelPixel, &layout.nLegendPixel, &layout.nCaptionPixel })
			{
				bAgain = Shrink(*pPixel) || bAgain;
			}
		}
		else
		{
			if (nTitleX > size.x - nColumn - nPad || nTitleY > size.y - 2 * Dip(6))
			{
				bAgain = Shrink(layout.nLabelPixel);
			}
			if (nCaption > size.x - nPad - nLeft)
			{
				bAgain = Shrink(layout.nCaptionPixel) || bAgain;
			}
		}
		if (!bAgain)
		{
			return layout;
		}
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSpectrumGraph::DrawLine
// [機能]	1本の線を描く
// [引数]	dc		: 描画先
//			nLine	: 線の番号
// [戻値]	なし
// [備考]	同じ画素の列の点は、最初、最小、最大、最後だけを結ぶ(山を落とさない)
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSpectrumGraph::DrawLine(wxDC& dc, int nLine)
{
	const CHsSpectrumLine&	line	= m_pResult->aLine[nLine];
	const double			dStep	= line.dRate / line.nFft;
	const int64_t			nFirst	= std::clamp<int64_t>(static_cast<int64_t>(m_dXLo / dStep), m_bLogX ? 1 : 0,
		line.GetBins() - 1);
	const int64_t			nLast	= std::clamp<int64_t>(static_cast<int64_t>(std::ceil(m_dXHi / dStep)), nFirst,
		line.GetBins() - 1);
	CHsArray<wxPoint>		aPoint;
	int		xNow	= 0;
	int		yFirst	= 0;
	int		yMin	= 0;
	int		yMax	= 0;
	int		yLast	= 0;
	bool	bOpen	= false;
	const auto	Add	= [&aPoint](int x, int y)
	{
		if (aPoint.IsEmpty() || aPoint[aPoint.GetUpperBound()] != wxPoint(x, y))
		{
			aPoint.Add(wxPoint(x, y));
		}
	};
	const auto	Flush	= [&]()
	{
		Add(xNow, yFirst);
		Add(xNow, yMin);
		Add(xNow, yMax);
		Add(xNow, yLast);
	};
	for (int64_t k = nFirst; k <= nLast; ++k)
	{
		const int	x	= Round(std::clamp(XOfFreq(line.GetFreq(k)), m_rcPlot.x - 1.0e5, m_rcPlot.x + 1.0e5));
		const int	y	= Round(YOfValue(line.GetValue(m_eQuantity, k)));
		if (bOpen && x == xNow)
		{
			yMin	= std::min(yMin, y);
			yMax	= std::max(yMax, y);
			yLast	= y;
			continue;
		}
		if (bOpen)
		{
			Flush();
		}
		bOpen	= true;
		xNow	= x;
		yFirst	= yMin = yMax = yLast = y;
	}
	if (bOpen)
	{
		Flush();
	}
	if (aPoint.GetSize() == 1)
	{
		dc.DrawPoint(aPoint[0]);
	}
	else if (aPoint.GetSize() > 1)
	{
		dc.DrawLines(static_cast<int>(aPoint.GetSize()), aPoint.GetData());
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSpectrumGraph::Draw
// [機能]	図の全体を描く
// [引数]	dc		: 描画先
//			size	: 大きさ(dc の座標)
//			dScale	: 96dpi に対する倍率
//			pStyle	: 図のコピーと SVG の書式。nullptr は画面の描き方
// [戻値]	なし
// [備考]	図のコピーと SVG は、縦軸の項目名を左に回転して書く
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSpectrumGraph::Draw(wxDC& dc, const wxSize& size, double dScale, const SSpectrumPictureStyle* pStyle)
{
	const auto	Dip	= [dScale](int n) { return Round(n * dScale); };
	dc.SetPen(wxPen(Colour(m_colors.dwBack)));
	dc.SetBrush(wxBrush(Colour(m_colors.dwBack)));
	dc.DrawRectangle(0, 0, size.x, size.y);
	dc.SetBackgroundMode(wxBRUSHSTYLE_TRANSPARENT);
	dc.SetTextForeground(Colour(m_colors.dwText));
	const int		nPad	= Dip(8);
	const int		nPen	= std::max(Round(dScale), 1);		// 目盛りの線と枠の幅
	const wxString	strX	= U("周波数 [Hz]");
	SLayout	layout;
	if (pStyle)
	{
		// 図のコピーと SVG。上の行は条件と凡例------------------------------------------------------
		layout = PictureLayout(dc, size, dScale, *pStyle);
		SetPictureFont(dc, layout.fontCaption, layout.nCaptionPixel);
		dc.DrawText(m_strCaption, std::max(size.x - nPad - dc.GetTextExtent(m_strCaption).x, m_rcPlot.x), Dip(4));
		SetPictureFont(dc, layout.fontLegend, layout.nLegendPixel);
		DrawLegend(dc, wxRect(m_rcPlot.x, Dip(4) + layout.nCaptionHeight + Dip(2),
			std::max(size.x - nPad - m_rcPlot.x, 1), 0), layout, true);
		SetPictureFont(dc, layout.fontValue, layout.nValuePixel);
	}
	else
	{
		HsSetPixelFont(dc, wxSystemSettings::GetFont(wxSYS_DEFAULT_GUI_FONT), Dip(FONT_PIXEL));
		const int	nText	= dc.GetCharHeight();
		layout.nLinePen		= nPen;
		layout.nFramePen	= nPen;
		layout.nGridPen		= nPen;
		layout.nMarkPen		= std::max(Round(2 * dScale), 1);
		layout.nMark		= Dip(18);
		layout.nMarkGap		= Dip(3);
		layout.nEntryGap	= Dip(14);
		layout.nRowHeight	= nText + Dip(2);
		layout.nRows		= LEGEND_ROWS;
		layout.nTickGap		= Dip(4);

		// 上の行(量と単位、条件)と凡例-------------------------------------------------------------
		const wxString	strQuantity	= QuantityLabel();
		dc.DrawText(strQuantity, nPad, Dip(4));
		const int	nCaption	= dc.GetTextExtent(m_strCaption).x;
		int			nTop		= Dip(4) + nText + Dip(2);
		if (nPad + dc.GetTextExtent(strQuantity).x + nPad * 2 + nCaption + nPad <= size.x)
		{
			dc.DrawText(m_strCaption, size.x - nPad - nCaption, Dip(4));
		}
		else
		{
			dc.DrawText(m_strCaption, nPad, nTop);
			nTop += nText + Dip(2);
		}
		nTop += DrawLegend(dc, wxRect(nPad, nTop, size.x - 2 * nPad, 0), layout, true) + Dip(6);

		// 表示範囲と曲線の領域---------------------------------------------------------------------
		GetXRange(m_dXLo, m_dXHi);
		CalcYRange(m_dXLo, m_dXHi);
		const int	nBottom	= size.y - nText * 2 - Dip(12);
		CHsArray<STick>	aTick;
		MakeTicks(m_dYLo, m_dYHi, m_bLogY, nBottom - nTop, nText * 2, aTick);
		int	nLeft	= dc.GetTextExtent("000").x;
		for (int i = 0; i < aTick.GetSize(); ++i)
		{
			if (aTick[i].bMajor)
			{
				nLeft = std::max(nLeft, dc.GetTextExtent(wxString::Format("%g", aTick[i].dValue)).x);
			}
		}
		nLeft += nPad + Dip(5);
		const int	nRight	= Dip(28);
		m_rcPlot = wxRect(nLeft, nTop, std::max(size.x - nLeft - nRight, 2), std::max(nBottom - nTop, 2));
	}
	const int	nText	= dc.GetCharHeight();		// 数値の文字の高さ
	int			nColumn	= 0;						// 縦軸の項目名の列の右端
	if (pStyle)
	{
		SetPictureFont(dc, layout.fontLabel, layout.nLabelPixel);
		nColumn = Dip(6) + dc.GetCharHeight() + Dip(2);
		SetPictureFont(dc, layout.fontValue, layout.nValuePixel);
	}
	CHsArray<STick>	aY;
	MakeTicks(m_dYLo, m_dYHi, m_bLogY, m_rcPlot.height, nText * 2, aY);
	CHsArray<STick>	aX;
	MakeTicks(m_dXLo, m_dXHi, m_bLogX, m_rcPlot.width,
		pStyle ? std::max(Dip(70), dc.GetTextExtent("000000").x * 3 / 2) : Dip(70), aX);

	// 目盛りの線と文字-----------------------------------------------------------------------------
	const wxColour	colorGrid	= Colour(m_colors.dwGrid);
	const wxColour	colorBack	= Colour(m_colors.dwBack);
	// 補助線は、背景との中間の色
	const wxColour	colorMinor((colorGrid.Red() + colorBack.Red()) / 2, (colorGrid.Green() + colorBack.Green()) / 2,
		(colorGrid.Blue() + colorBack.Blue()) / 2);
	const auto		Grid		= [&](const CHsArray<STick>& aTick, bool bX)
	{
		for (int i = 0; i < aTick.GetSize(); ++i)
		{
			dc.SetPen(wxPen(aTick[i].bMajor ? colorGrid : colorMinor, layout.nGridPen));
			if (bX)
			{
				const int	x	= Round(XOfFreq(aTick[i].dValue));
				dc.DrawLine(x, m_rcPlot.y, x, m_rcPlot.y + m_rcPlot.height);
			}
			else
			{
				const int	y	= Round(YOfValue(aTick[i].dValue));
				dc.DrawLine(m_rcPlot.x, y, m_rcPlot.x + m_rcPlot.width, y);
			}
		}
	};
	if (pStyle)
	{
		// 太い線が図の領域の外へ出ないように切る
		wxDCClipper	clip(dc, m_rcPlot);
		Grid(aX, true);
		Grid(aY, false);
	}
	else
	{
		Grid(aX, true);
		Grid(aY, false);
	}
	const auto		Axis		= [&](const CHsArray<STick>& aTick, bool bX)
	{
		// 文字は、10 のべき乗を先に置き、重ならないものを足す
		CHsArray<wxRect>	aUsed;
		for (int nPass = 0; nPass < 2; ++nPass)
		{
			for (int i = 0; i < aTick.GetSize(); ++i)
			{
				const double	dLog	= aTick[i].dValue > 0.0 ? std::log10(aTick[i].dValue) : 0.5;
				const bool		bPower	= std::fabs(dLog - std::round(dLog)) < 1.0e-6;
				if (!aTick[i].bMajor || bPower != (nPass == 0))
				{
					continue;
				}
				const wxString	str		= wxString::Format("%g", aTick[i].dValue);
				const wxSize	extent	= dc.GetTextExtent(str);
				int				x		= Round(XOfFreq(aTick[i].dValue)) - extent.x / 2;
				if (bX && pStyle)
				{
					// 端の数値は図の中に寄せる。左の端は縦軸の項目名を避ける
					x = std::clamp(x, nColumn, std::max(size.x - extent.x, nColumn));
				}
				const wxRect	rc		= bX
					? wxRect(x, m_rcPlot.y + m_rcPlot.height + layout.nTickGap, extent.x, extent.y)
					: wxRect(m_rcPlot.x - Dip(4) - (pStyle ? (layout.nFramePen + 1) / 2 : 0) - extent.x, Round(YOfValue(aTick[i].dValue)) - extent.y / 2,
						extent.x, extent.y);
				wxRect	wide	= rc;
				wide.Inflate(!bX ? 0 : pStyle ? std::max(Dip(5), nText / 3) : Dip(5), 0);
				bool	bHit	= false;
				for (int j = 0; !bHit && j < aUsed.GetSize(); ++j)
				{
					bHit = aUsed[j].Intersects(wide);
				}
				if (!bHit)
				{
					dc.DrawText(str, rc.x, rc.y);
					aUsed.Add(rc);
				}
			}
		}
	};
	Axis(aX, true);
	Axis(aY, false);
	// 軸の項目名-----------------------------------------------------------------------------------
	if (pStyle)
	{
		SetPictureFont(dc, layout.fontLabel, layout.nLabelPixel);
		const wxSize	extentX	= dc.GetTextExtent(strX);
		dc.DrawText(strX, std::clamp(m_rcPlot.x + (m_rcPlot.width - extentX.x) / 2, nColumn,
			std::max(size.x - extentX.x, nColumn)),
			m_rcPlot.y + m_rcPlot.height + layout.nTickGap + nText + Dip(2));
		// 縦軸は下から上へ読む向き。指定の位置は、回転する前の左上
		const wxString	strY	= QuantityLabel();
		const int		nWidth	= dc.GetTextExtent(strY).x;
		dc.DrawRotatedText(strY, Dip(6),
			std::clamp(m_rcPlot.y + (m_rcPlot.height + nWidth) / 2, std::min(nWidth, size.y), size.y), 90.0);
	}
	else
	{
		dc.DrawText(strX, m_rcPlot.x + (m_rcPlot.width - dc.GetTextExtent(strX).x) / 2,
			m_rcPlot.y + m_rcPlot.height + Dip(6) + nText);
	}

	// 線と枠---------------------------------------------------------------------------------------
	{
		wxDCClipper	clip(dc, m_rcPlot);
		// 一覧の上の線が手前になるように、後ろから描く
		for (int i = m_pResult ? static_cast<int>(m_pResult->aLine.GetSize()) - 1 : -1; i >= 0; --i)
		{
			if (IsLineShown(i))
			{
				dc.SetPen(wxPen(Colour(m_aColor[i]), layout.nLinePen));
				DrawLine(dc, i);
			}
		}
	}
	dc.SetPen(wxPen(Colour(m_colors.dwText), layout.nFramePen));
	dc.SetBrush(*wxTRANSPARENT_BRUSH);
	dc.DrawRectangle(m_rcPlot);
}

wxPoint CSpectrumGraph::ToPixel(const wxPoint& pt) const
{
	const double	d	= GetContentScaleFactor();
	return wxPoint(Round(pt.x * d), Round(pt.y * d));
}

const wxBitmap& CSpectrumGraph::GetBitmap()
{
	const wxSize	client	= GetClientSize();
	const wxPoint	pt		= ToPixel(wxPoint(client.x, client.y));
	const wxSize	size(std::max(pt.x, 1), std::max(pt.y, 1));
	if (m_bDirty || !m_bitmap.IsOk() || m_bitmap.GetWidth() != size.x || m_bitmap.GetHeight() != size.y)
	{
		m_bitmap = wxBitmap();
		if (m_bitmap.Create(size.x, size.y, 24))
		{
			{
				wxMemoryDC	dc(m_bitmap);
				Draw(dc, size, FromDIP(96) / 96.0 * GetContentScaleFactor());
			}
			m_bitmap.SetScaleFactor(GetContentScaleFactor());
			m_bDirty = false;
		}
	}
	return m_bitmap;
}

bool CSpectrumGraph::CreatePicture(CHsGraphPicture& picture, const SSpectrumPictureStyle& style)
{
	const wxSize	size	= PictureSize();
	const auto		Paint	= [this, size, &style](wxDC& dc) { Draw(dc, size, PICTURE_DPI / 96.0, &style); };
	CPainter<decltype(Paint)>	painter(Paint);
	const bool		bOk		= HsPlatformCreatePicture(wxSize(PICTURE_WIDTH, PICTURE_HEIGHT), PICTURE_DPI, painter, picture);
	Invalidate();		// 描くときに決める値を、画面のものに戻す
	return bOk;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSpectrumGraph::CreateSvg
// [機能]	図を SVG にする
// [引数]	abSvg	: SVG の内容の出力先
//			style	: 書式
// [戻値]	false:失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CSpectrumGraph::CreateSvg(CHsByteArray& abSvg, const SSpectrumPictureStyle& style)
{
	const wxSize	size	= PictureSize();
	const auto		Paint	= [this, size, &style](wxDC& dc) { Draw(dc, size, PICTURE_DPI / 96.0, &style); };
	CPainter<decltype(Paint)>	painter(Paint);
	const bool		bOk		= HsPlatformCreateSvg(size, PICTURE_DPI, painter, abSvg);
	Invalidate();		// 描くときに決める値を、画面のものに戻す
	return bOk;
}

void CSpectrumGraph::OnPaint(wxPaintEvent&)
{
	wxAutoBufferedPaintDC	dc(this);
	const wxBitmap&			bitmap	= GetBitmap();
	if (bitmap.IsOk())
	{
		dc.DrawBitmap(bitmap, 0, 0);
	}
	// ドラッグ中の範囲
	if (m_bDrag)
	{
		const double	d	= GetContentScaleFactor();
		dc.SetPen(wxPen(Colour(m_colors.dwText), 1, wxPENSTYLE_SHORT_DASH));
		for (const int x : { m_xFrom, m_xTo })
		{
			dc.DrawLine(Round(x / d), Round(m_rcPlot.y / d), Round(x / d), Round((m_rcPlot.y + m_rcPlot.height) / d));
		}
	}
}

void CSpectrumGraph::OnSize(wxSizeEvent& event)
{
	Refresh(false);
	event.Skip();
}

void CSpectrumGraph::OnLeftDown(wxMouseEvent& event)
{
	const wxPoint	pt	= ToPixel(event.GetPosition());
	if (GetPlotRect().Contains(pt))
	{
		m_bDrag	= true;
		m_xFrom	= m_xTo = pt.x;
		CaptureMouse();
	}
	event.Skip();
}

void CSpectrumGraph::OnMotion(wxMouseEvent& event)
{
	const wxPoint	pt	= ToPixel(event.GetPosition());
	if (m_bDrag)
	{
		const wxRect&	rc	= GetPlotRect();
		m_xTo = std::clamp(pt.x, rc.x, rc.x + rc.width - 1);
		Refresh(false);
	}
	Hover(pt);
}

void CSpectrumGraph::OnLeftUp(wxMouseEvent& event)
{
	if (!m_bDrag)
	{
		event.Skip();
		return;
	}
	m_bDrag = false;
	if (HasCapture())
	{
		ReleaseMouse();
	}
	if (std::abs(m_xTo - m_xFrom) >= MIN_DRAG)
	{
		GetBitmap();
		Zoom(FreqOfX(std::min(m_xFrom, m_xTo)), FreqOfX(std::max(m_xFrom, m_xTo)));
	}
	Refresh(false);
}

void CSpectrumGraph::OnDClick(wxMouseEvent&)
{
	ResetZoom();
}

void CSpectrumGraph::OnLeave(wxMouseEvent& event)
{
	Hover(wxPoint(-1, -1));
	event.Skip();
}

void CSpectrumGraph::OnCaptureLost(wxMouseCaptureLostEvent&)
{
	m_bDrag = false;
	Refresh(false);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSpectrumGraph::Hover
// [機能]	マウスの位置の周波数と、一番近い線の値を親へ知らせる
// [引数]	pt	: マウスの位置(画像の画素)
// [戻値]	なし
// [備考]	マウスの列に点が複数あれば、縦の位置が一番近い点
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSpectrumGraph::Hover(const wxPoint& pt)
{
	wxString	str;
	if (GetPlotRect().Contains(pt))
	{
		int		nLine	= -1;
		int64_t	nBin	= 0;
		double	dBest	= 0.0;
		for (int i = 0; m_pResult && i < m_pResult->aLine.GetSize(); ++i)
		{
			if (!IsLineShown(i))
			{
				continue;
			}
			const CHsSpectrumLine&	line	= m_pResult->aLine[i];
			const double			dStep	= line.dRate / line.nFft;
			const int64_t			nMin	= m_bLogX ? 1 : 0;
			const int64_t			nMax	= line.GetBins() - 1;
			int64_t	nFrom	= static_cast<int64_t>(std::ceil(FreqOfX(pt.x - 0.5) / dStep));
			int64_t	nTo		= static_cast<int64_t>(std::floor(FreqOfX(pt.x + 0.5) / dStep));
			if (nFrom > nTo)
			{
				nFrom = nTo = std::llround(FreqOfX(pt.x) / dStep);
			}
			nFrom	= std::clamp(nFrom, nMin, nMax);
			nTo		= std::clamp(nTo, nMin, nMax);
			for (int64_t k = nFrom; k <= nTo; ++k)
			{
				const double	d	= std::fabs(YOfValue(line.GetValue(m_eQuantity, k)) - pt.y);
				if (nLine < 0 || d < dBest)
				{
					nLine	= i;
					nBin	= k;
					dBest	= d;
				}
			}
		}
		if (nLine >= 0)
		{
			const CHsSpectrumLine&	line	= m_pResult->aLine[nLine];
			const double			dFreq	= line.GetFreq(nBin);
			str = wxString::Format(U("周波数 %.6g Hz"), dFreq);
			if (dFreq > 0.0)
			{
				str += wxString::Format(U("　周期 %.4g s"), 1.0 / dFreq);
			}
			str += U("　") + ToWx(line.strName) + wxString::Format(": %.4g ", line.GetValue(m_eQuantity, nBin))
				+ ToWx(HsSpectrumUnit(line.strUnit, m_eQuantity));
		}
	}
	wxCommandEvent	event(HS_EVT_SPEC_HOVER, GetId());
	event.SetEventObject(this);
	event.SetString(str);
	ProcessWindowEvent(event);
}
