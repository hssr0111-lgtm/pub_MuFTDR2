//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	MargeGraph.cpp
//	目的		:	マージの画面のグラフ
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "MargeGraph.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include <wx/brush.h>
#include <wx/dcbuffer.h>
#include <wx/dcmemory.h>
#include <wx/pen.h>
#include <wx/settings.h>
#include <wx/vector.h>

#include "GraphRenderer.h"
#include "core/HsDecimate.h"
#include "platform/HsPlatformGraph.h"

wxDEFINE_EVENT(HS_EVT_MARGE_LINE, wxCommandEvent);
wxDEFINE_EVENT(HS_EVT_MARGE_SETUP, wxCommandEvent);

namespace
{
	constexpr int		HIT_WIDTH		= 10;			// 読み取り線をつかめる幅(旧版と同じ)
	constexpr int		MIN_ZOOM		= 3;			// これより狭い範囲は拡大しない(旧版と同じ)
	constexpr int		SCROLL_MAX		= 1000000;		// スクロールバーの目盛の上限
	constexpr int		COLUMN_RATIO	= 2;			// 表示数が幅のこの倍以上なら間引く(旧版と同じ)
	constexpr int		CLAMP_MARGIN	= 100;			// 画面の外の点の座標を、領域からこの画素数までに抑える

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MulDivRound
	// [機能]	a * b / c を四捨五入して求める。旧版の MulDiv と同じ
	// [引数]	a	: 掛けられる数(0 以上)
	//			b	: 掛ける数(0 以上)
	//			c	: 割る数。0 以下なら結果は 0
	// [戻値]	計算の結果
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int64_t MulDivRound(int64_t a, int64_t b, int64_t c)
	{
		return c > 0 ? static_cast<int64_t>(std::llround(static_cast<double>(a) * static_cast<double>(b) / c)) : 0;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMargeGraph::CMargeGraph
// [機能]	グラフのウィンドウを作り、曲線の色の初期値を設定して、イベントを登録する
// [引数]	pParent	: 親ウィンドウ
//			nId		: ウィンドウの番号
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CMargeGraph::CMargeGraph(wxWindow* pParent, wxWindowID nId)
{
	SetBackgroundStyle(wxBG_STYLE_PAINT);
	Create(pParent, nId, wxDefaultPosition, wxDefaultSize, wxHSCROLL | wxBORDER_SUNKEN | wxFULL_REPAINT_ON_RESIZE);
	// 曲線の色の初期値(現在は赤、追加は青)---------------------------------------------------------
	m_aSeries[0].dwColor = 0xFF0000;
	m_aSeries[1].dwColor = 0x0000FF;

	// 描画とスクロールのイベント-------------------------------------------------------------------
	Bind(wxEVT_PAINT, &CMargeGraph::OnPaint, this);
	for (const auto& type : { wxEVT_SCROLLWIN_TOP, wxEVT_SCROLLWIN_BOTTOM, wxEVT_SCROLLWIN_LINEUP,
		wxEVT_SCROLLWIN_LINEDOWN, wxEVT_SCROLLWIN_PAGEUP, wxEVT_SCROLLWIN_PAGEDOWN, wxEVT_SCROLLWIN_THUMBTRACK,
		wxEVT_SCROLLWIN_THUMBRELEASE })
	{
		Bind(type, &CMargeGraph::OnScroll, this);
	}
	// マウスのイベント-----------------------------------------------------------------------------
	Bind(wxEVT_LEFT_DOWN, &CMargeGraph::OnLeftDown, this);
	Bind(wxEVT_LEFT_DCLICK, &CMargeGraph::OnLeftDown, this);
	Bind(wxEVT_MOTION, &CMargeGraph::OnMotion, this);
	Bind(wxEVT_LEFT_UP, &CMargeGraph::OnLeftUp, this);
	Bind(wxEVT_RIGHT_UP, &CMargeGraph::OnRightUp, this);
	Bind(wxEVT_MOUSE_CAPTURE_LOST, &CMargeGraph::OnCaptureLost, this);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMargeGraph::HasData
// [機能]	データが読み込まれていて、ステップとチャンネルがあるかを調べる
// [引数]	i	: データの添字(0:現在、1:追加)
// [戻値]	true:あり、false:なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CMargeGraph::HasData(int i) const
{
	return m_apData[i] && m_apData[i]->GetSteps() > 0 && m_apData[i]->GetChannels() > 0;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMargeGraph::IsDrawn
// [機能]	曲線を描けるかを調べる
// [引数]	i	: データの添字
// [戻値]	true:データがあり、チャンネルが範囲内で、Y軸の両端が有限の値
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CMargeGraph::IsDrawn(int i) const
{
	const SMargeSeries&	series	= m_aSeries[i];
	return HasData(i) && series.nChannel >= 0 && series.nChannel < m_apData[i]->GetChannels()
		&& std::isfinite(series.dFrom) && std::isfinite(series.dTo);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMargeGraph::LongestData
// [機能]	ステップ数が多い方のデータの添字を求める。同じ数なら現在データ
// [引数]	なし
// [戻値]	データの添字。どちらにもデータがなければ -1
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CMargeGraph::LongestData() const
{
	int		nData	= -1;
	int64_t	nMax	= 0;
	for (int i = 0; i < DATA_NUM; ++i)
	{
		if (HasData(i) && m_apData[i]->GetSteps() > nMax)
		{
			nMax	= m_apData[i]->GetSteps();
			nData	= i;
		}
	}
	return nData;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMargeGraph::MaxSteps
// [機能]	2つのデータのステップ数の大きい方を求める
// [引数]	なし
// [戻値]	ステップ数。データがなければ 0
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int64_t CMargeGraph::MaxSteps() const
{
	const int	n	= LongestData();
	return n < 0 ? 0 : m_apData[n]->GetSteps();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMargeGraph::GetAxisData
// [機能]	横軸の値とデータ番号の換算に使うデータを返す
// [引数]	なし
// [戻値]	点数が多い方のデータ。どちらにもデータがなければ nullptr
// [備考]	換算は全部これで行う。別のデータを混ぜると、点数の比だけ範囲がずれる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
const CHsDataMF* CMargeGraph::GetAxisData() const
{
	const int	n	= LongestData();
	return n < 0 ? nullptr : m_apData[n];
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMargeGraph::Invalidate
// [機能]	画像を作り直すようにして、再描画を予約する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMargeGraph::Invalidate()
{
	m_bDirty = true;
	Refresh(false);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMargeGraph::SetData
// [機能]	表示するデータを設定し、選択中のチャンネルで Y軸を設定し直す
// [引数]	i		: データの添字
//			pData	: データ。呼び出し元が持つ。nullptr はなし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMargeGraph::SetData(int i, const CHsDataMF* pData)
{
	m_apData[i] = pData;
	SetChannel(i, m_aSeries[i].nChannel);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMargeGraph::SetChannel
// [機能]	チャンネルを選び、Y軸を 0%点～100%点にする
// [引数]	i			: データの添字
//			nChannel	: チャンネル番号。-1 は表示しない
// [戻値]	なし
// [備考]	データがないか番号が範囲外なら、Y軸は変えない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMargeGraph::SetChannel(int i, int nChannel)
{
	m_aSeries[i].nChannel = nChannel;
	if (HasData(i) && nChannel >= 0 && nChannel < m_apData[i]->GetChannels())
	{
		m_aSeries[i].dFrom	= m_apData[i]->GetChannel(nChannel).GetZero();
		m_aSeries[i].dTo	= m_apData[i]->GetChannel(nChannel).GetFull();
	}
	Invalidate();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMargeGraph::SetSeries
// [機能]	曲線の表示の設定(チャンネル、Y軸、色)を置き換える
// [引数]	i		: データの添字
//			series	: 表示の設定
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMargeGraph::SetSeries(int i, const SMargeSeries& series)
{
	m_aSeries[i] = series;
	Invalidate();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMargeGraph::SetAxis
// [機能]	横軸を設定し、表示範囲を求め直す
// [引数]	nMode	: 横軸の指定の方法(HS_TIME_MODE_xxx か HS_TMD_TIME_xxx)
//			dFrom	: 左端の値
//			dTo		: 右端の値
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMargeGraph::SetAxis(int nMode, double dFrom, double dTo)
{
	m_nMode	= nMode;
	m_dFrom	= dFrom;
	m_dTo	= dTo;
	ResetView();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMargeGraph::ResetView
// [機能]	横軸の値から表示範囲を求め直し、スクロールバーと画像を更新する。旧版の ResetScrollBar
// [引数]	なし
// [戻値]	なし
// [備考]	データがなければ、表示範囲は 0～1
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMargeGraph::ResetView()
{
	m_nStart	= 0;
	m_nEnd		= 1;
	const int	nData	= LongestData();
	if (nData >= 0)
	{
		// 旧版と同じく、点数が多い方のデータで番号にする
		// 左端と右端の値をデータ番号にする---------------------------------------------------------
		const CHsDataMF&	data	= *m_apData[nData];
		const int64_t		nSteps	= data.GetSteps();
		const auto			Pos		= [&](double d)
		{
			return data.GetPos(m_nMode, d);
		};
		m_nStart	= std::min(Pos(m_dFrom), nSteps - 1);
		// 旧版は幅が 0 になると異常終了する。1点は表示する
		m_nEnd		= std::max(Pos(m_dTo), m_nStart + 1);
	}
	UpdateScrollbar();
	Invalidate();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMargeGraph::MoveLine
// [機能]	読み取り線を移動し、位置が変われば親へ知らせる
// [引数]	i		: データの添字
//			nStep	: 移動するステップ数。負は左へ
// [戻値]	なし
// [備考]	位置は 0 以上、表示範囲の右端まで(旧版のボタンと同じ)
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMargeGraph::MoveLine(int i, int64_t nStep)
{
	const int64_t	nPos	= std::min(std::max<int64_t>(m_anLine[i] + nStep, 0), m_nEnd);
	if (nPos != m_anLine[i])
	{
		m_anLine[i] = nPos;
		Refresh(false);
		NotifyLine(i);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMargeGraph::NotifyLine
// [機能]	読み取り線の位置が変わったことを、HS_EVT_MARGE_LINE で親へ知らせる
// [引数]	i	: 移動した読み取り線の番号
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMargeGraph::NotifyLine(int i)
{
	wxCommandEvent	event(HS_EVT_MARGE_LINE, GetId());
	event.SetEventObject(this);
	event.SetInt(i);
	ProcessWindowEvent(event);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMargeGraph::ToPixel
// [機能]	論理座標を物理ピクセルにする
// [引数]	x	: 論理座標の値
// [戻値]	物理ピクセルの値
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CMargeGraph::ToPixel(int x) const
{
	return static_cast<int>(std::lround(x * GetContentScaleFactor()));
}

//---------------------------------------------------------------------------------------------------------------------
//	描画
//---------------------------------------------------------------------------------------------------------------------

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMargeGraph::GetBitmap
// [機能]	曲線と軸の画像を返す。内容か大きさが変わっていれば描き直す
// [引数]	なし
// [戻値]	画像(物理ピクセル)。作成に失敗すると無効な画像
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
const wxBitmap& CMargeGraph::GetBitmap()
{
	const double	dScale	= GetContentScaleFactor();
	const wxSize	client	= GetClientSize();
	const wxSize	size(std::max(ToPixel(client.x), 1), std::max(ToPixel(client.y), 1));
	// 画像の作り直し-------------------------------------------------------------------------------
	if (m_bDirty || !m_bitmap.IsOk() || m_bitmap.GetWidth() != size.x || m_bitmap.GetHeight() != size.y)
	{
		m_bitmap = wxBitmap();
		if (m_bitmap.Create(size.x, size.y, 24))
		{
			{
				wxMemoryDC	dc(m_bitmap);
				Render(dc, size);
			}
			m_bitmap.SetScaleFactor(dScale);
			m_bDirty = false;
			++m_nRenderCount;
		}
	}
	return m_bitmap;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMargeGraph::PosToX
// [機能]	データ番号から画像の上の x を求める
// [引数]	nPos	: データ番号
// [戻値]	x 座標(物理ピクセル)
// [備考]	必要なら先に画像を作り直す
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CMargeGraph::PosToX(int64_t nPos)
{
	GetBitmap();
	return MapX(nPos);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMargeGraph::MapX
// [機能]	m_rcPlot を使って、データ番号を x 座標にする。画像は作り直さない
// [引数]	nPos	: データ番号
// [戻値]	x 座標。領域の外は CLAMP_MARGIN までに抑える
// [備考]	点の画素は、間引きの列の区切りと合わせる(切り捨て)
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CMargeGraph::MapX(int64_t nPos) const
{
	const int64_t	nWidth	= m_rcPlot.width;
	const int64_t	nRange	= m_nEnd - m_nStart;
	if (nWidth <= 0 || nRange <= 0)
	{
		return m_rcPlot.x;
	}
	const double	d	= std::floor(static_cast<double>(nPos - m_nStart) * static_cast<double>(nWidth) / nRange);
	return m_rcPlot.x + static_cast<int>(std::clamp(d, -static_cast<double>(CLAMP_MARGIN),
		static_cast<double>(nWidth + CLAMP_MARGIN)));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMargeGraph::XToPos
// [機能]	画像の上の x をデータ番号にする
// [引数]	x	: x 座標(物理ピクセル)。曲線の領域の外は端とする
// [戻値]	データ番号
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int64_t CMargeGraph::XToPos(int x)
{
	GetBitmap();
	const int	nOffset	= std::clamp(x - m_rcPlot.x, 0, std::max(m_rcPlot.width - 1, 0));
	return m_nStart + MulDivRound(nOffset, m_nEnd - m_nStart, m_rcPlot.width);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMargeGraph::ValueToY
// [機能]	値を画像の上の y にする
// [引数]	i		: データの添字
//			dValue	: 値
// [戻値]	y 座標(物理ピクセル)
// [備考]	必要なら先に画像を作り直す
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CMargeGraph::ValueToY(int i, double dValue)
{
	GetBitmap();
	return MapY(i, dValue);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMargeGraph::MapY
// [機能]	m_rcPlot とデータ i の Y軸を使って、値を y 座標にする
// [引数]	i		: データの添字
//			dValue	: 値
// [戻値]	y 座標。領域の外は CLAMP_MARGIN までに抑える。NaN は領域の上の外
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CMargeGraph::MapY(int i, double dValue) const
{
	double	dFrom	= m_aSeries[i].dFrom;
	double	dTo		= m_aSeries[i].dTo;
	if (dFrom == dTo)		// 幅がなければ、値を中央にする
	{
		dFrom	-= 0.5;
		dTo		+= 0.5;
	}
	// 下端を dFrom、上端を dTo とする一次変換------------------------------------------------------
	const double	d	= m_rcPlot.y + m_rcPlot.height - 1 - (dValue - dFrom) * (m_rcPlot.height - 1) / (dTo - dFrom);
	if (std::isnan(d))
	{
		return m_rcPlot.y - CLAMP_MARGIN;
	}
	return static_cast<int>(std::lround(std::clamp(d, static_cast<double>(m_rcPlot.y - CLAMP_MARGIN),
		static_cast<double>(m_rcPlot.y + m_rcPlot.height + CLAMP_MARGIN))));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMargeGraph::Render
// [機能]	画像の全体(背景、両端の番号と時刻、区切りの線、2本の曲線)を描く
// [引数]	dc		: 描画先
//			size	: 画像の大きさ(物理ピクセル)
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMargeGraph::Render(wxDC& dc, const wxSize& size)
{
	// 背景とフォント-------------------------------------------------------------------------------
	dc.SetBackground(*wxWHITE_BRUSH);
	dc.Clear();
	const wxFont	font	= wxSystemSettings::GetFont(wxSYS_DEFAULT_GUI_FONT);
	HsSetPixelFont(dc, font, ToPixel(FromDIP(12)));		// 9ポイント
	const int	nText	= std::min(dc.GetCharHeight() + 2, size.y);
	// 下の帯は、番号と時刻の表示と、横軸を拡大するドラッグに使う
	m_rcPlot = wxRect(0, 0, size.x, size.y - nText);
	// 両端のデータ番号と時刻。現在データがなければ追加データの時刻を使う
	if (MaxSteps() > 0)
	{
		const int	nData	= HasData(0) ? 0 : 1;
		dc.SetTextForeground(*wxBLACK);
		HsDrawPositionLabels(dc, *m_apData[nData], m_nStart, m_nEnd, m_pDateStyle,
			wxRect(0, m_rcPlot.height, size.x, nText), 2);
	}
	// 区切りの線と曲線-----------------------------------------------------------------------------
	dc.SetPen(*wxGREY_PEN);
	dc.DrawLine(0, m_rcPlot.height, size.x, m_rcPlot.height);
	if (m_rcPlot.width > 0 && m_rcPlot.height > 0)
	{
		dc.SetClippingRegion(m_rcPlot);
		for (int i = 0; i < DATA_NUM; ++i)
		{
			if (IsDrawn(i))
			{
				DrawCurve(dc, i);
			}
		}
		dc.DestroyClippingRegion();
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMargeGraph::DrawCurve
// [機能]	データ i の表示範囲の曲線を描く
// [引数]	dc	: 描画先
//			i	: データの添字
// [戻値]	なし
// [備考]	表示数が幅の COLUMN_RATIO 倍より少なければ全点を結び、多ければ間引く
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMargeGraph::DrawCurve(wxDC& dc, int i)
{
	const CHsDataMF&	data	= *m_apData[i];
	const int			nCh		= m_aSeries[i].nChannel;
	const int			nWidth	= m_rcPlot.width;
	const int64_t		nRange	= m_nEnd - m_nStart;
	const int64_t		nLast	= std::min(m_nEnd, data.GetSteps());		// 旧版と同じく、右端の位置は含まない
	if (nRange <= 0 || m_nStart >= nLast)
	{
		return;
	}
	const wxPen	pen(HsToColour(m_aSeries[i].dwColor), 1);
	dc.SetPen(pen);
	const CHsPlatformSharpLines	sharp(dc);

	// 共通の時間軸でないグループは、元の点の数で決める。点を結ぶときは、点の位置は行の始まる位置
	const bool		bRows	= !data.IsCommonAxisChannel(nCh);
	const int64_t	nDelay	= bRows ? data.GetDelaySteps(nCh) : 0;
	const int64_t	nPoints	= bRows ? data.RowFrom(nCh, nLast + nDelay) - data.RowFrom(nCh, m_nStart + nDelay) : nRange;
	if (nPoints < static_cast<int64_t>(nWidth) * COLUMN_RATIO)
	{
		// 全部の点を結ぶ
		wxVector<wxPoint>	points;
		points.reserve(static_cast<size_t>(nLast - m_nStart));
		const auto	Flush	= [&]
		{
			if (points.size() > 1)
			{
				dc.DrawLines(static_cast<int>(points.size()), &points[0]);
			}
			if (!points.empty())		// DrawLines は終点の画素を描かない
			{
				dc.DrawLine(points.back().x, points.back().y, points.back().x + 1, points.back().y);
			}
			points.clear();
		};
		// 値が NaN の点で線を切る
		const auto	Add		= [&](int64_t nPos, double dValue)
		{
			if (std::isnan(dValue))
			{
				Flush();
				return;
			}
			const int	x	= m_rcPlot.x + static_cast<int>((nPos - m_nStart) * nWidth / nRange);
			points.push_back(wxPoint(x, MapY(i, dValue)));
		};
		if (!bRows)
		{
			for (int64_t nPos = m_nStart; nPos < nLast; ++nPos)
			{
				Add(nPos, data.GetData(nCh, nPos));
			}
		}
		else
		{
			// 左端で表示している行から、右端の次の行まで(外の分はクリップで切る)
			const CHsDataGroup&	group	= data.GetGroup(data.GetChannelGroup(nCh));
			for (int64_t nRow = group.RowAt(m_nStart + nDelay); nRow < group.m_nRows; ++nRow)
			{
				const int64_t	nPos	= std::max<int64_t>(group.RowStart(nRow) - nDelay, 0);
				if (nPos >= data.GetSteps())
				{
					break;
				}
				Add(nPos, data.GetRowValue(nCh, nRow));
				if (nPos >= nLast)
				{
					break;
				}
			}
		}
		Flush();
		return;
	}

	// 1画素ごとに最小～最大の縦線と、隣の画素との平均値の線
	bool	bPrev	= false;
	int		yPrev	= 0;
	for (int x = 0; x < nWidth; ++x)
	{
		// 列の区切りは切り上げ。MapX(切り捨て)で同じ列になる点を集める
		const int64_t	nFrom	= m_nStart + (x * nRange + nWidth - 1) / nWidth;
		const int64_t	nTo		= std::min(m_nStart + ((x + 1) * nRange + nWidth - 1) / nWidth, nLast);
		HsPlotColumn	col;
		if (nFrom >= nTo || !HsDecimate(data, nCh, nFrom, nTo, 1, &col, nullptr, true, false) || col.nValid == 0)
		{
			bPrev = false;
			continue;
		}
		const int	yMin	= MapY(i, col.dMin);
		const int	yMax	= MapY(i, col.dMax);
		const int	yAvg	= MapY(i, col.dAvg);
		const int	xPlot	= m_rcPlot.x + x;
		// 上下が逆の軸でも描けるようにする。DrawLine は終点を描かないので1つ延ばす
		dc.DrawLine(xPlot, std::min(yMin, yMax), xPlot, std::max(yMin, yMax) + 1);
		if (bPrev)
		{
			dc.DrawLine(xPlot - 1, yPrev, xPlot, yAvg);
		}
		yPrev	= yAvg;
		bPrev	= true;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMargeGraph::OnPaint
// [機能]	画像を写し、その上に読み取り線と拡大の枠を描く
// [引数]	event	: 描画のイベント(使わない)
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMargeGraph::OnPaint(wxPaintEvent& WXUNUSED(event))
{
	wxAutoBufferedPaintDC	dc(this);
	const wxBitmap&			bitmap	= GetBitmap();
	if (!bitmap.IsOk())
	{
		return;
	}
	dc.DrawBitmap(bitmap, 0, 0);

	// 画像は物理ピクセルなので、重ねる線は論理座標にする-------------------------------------------
	const double	dScale	= GetContentScaleFactor();
	const auto		Dip		= [dScale](int x) { return static_cast<int>(std::lround(x / dScale)); };
	const wxSize	client	= GetClientSize();
	// 読み取り線。表示範囲の中のものだけ描く-------------------------------------------------------
	for (int i = 0; i < DATA_NUM; ++i)
	{
		if (m_anLine[i] >= m_nStart && m_anLine[i] <= m_nEnd)
		{
			const int	x	= Dip(std::min(PosToX(m_anLine[i]), m_rcPlot.x + m_rcPlot.width - 1));
			dc.SetPen(wxPen(i == 0 ? wxColour(255, 0, 0) : wxColour(0, 0, 255)));
			dc.DrawLine(x, 0, x, client.y);
		}
	}
	// 拡大する範囲の点線の枠-----------------------------------------------------------------------
	if (m_eDrag == DRAG_ZOOM)
	{
		dc.SetPen(wxPen(*wxBLACK, 1, wxPENSTYLE_DOT));
		dc.SetBrush(*wxTRANSPARENT_BRUSH);
		dc.DrawRectangle(Dip(std::min(m_xDragStart, m_xDragNow)), 0,
			std::max(1, Dip(std::abs(m_xDragNow - m_xDragStart))), client.y);
	}
}

//---------------------------------------------------------------------------------------------------------------------
//	スクロール
//---------------------------------------------------------------------------------------------------------------------

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMargeGraph::UpdateScrollbar
// [機能]	表示範囲に合わせて、横のスクロールバーを設定する
// [引数]	なし
// [戻値]	なし
// [備考]	ステップ数が多いときは、nUnit ステップを1目盛にして目盛を SCROLL_MAX 以下にする
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMargeGraph::UpdateScrollbar()
{
	const int64_t	nSteps	= MaxSteps();
	const int64_t	nWidth	= m_nEnd - m_nStart;
	if (nSteps <= 0 || nWidth >= nSteps)
	{
		SetScrollbar(wxHORIZONTAL, 0, 1, 1);
		return;
	}
	const int64_t	nUnit	= (nSteps + SCROLL_MAX - 1) / SCROLL_MAX;
	const int		nRange	= static_cast<int>(nSteps / nUnit);
	const int		nThumb	= std::clamp(static_cast<int>(nWidth / nUnit), 1, std::max(1, nRange - 1));
	const int		nPos	= m_nEnd >= nSteps ? nRange - nThumb
		: static_cast<int>(std::min<int64_t>(m_nStart / nUnit, nRange - nThumb));
	SetScrollbar(wxHORIZONTAL, nPos, nThumb, nRange);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMargeGraph::PageWidth
// [機能]	スクロールバーの1ページ分の移動量(表示幅の 1/4)を求める
// [引数]	なし
// [戻値]	ステップ数
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CMargeGraph::PageWidth() const
{
	return static_cast<int>(std::min<int64_t>((m_nEnd - m_nStart) / 4, std::numeric_limits<int>::max()));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMargeGraph::ScrollTo
// [機能]	表示の幅を変えずに左端を移し、横軸の値も合わせる
// [引数]	nStart	: 左端のデータ番号。データの範囲内に抑える
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMargeGraph::ScrollTo(int64_t nStart)
{
	const int	nData	= LongestData();
	if (nData < 0)
	{
		return;
	}
	const CHsDataMF&	data	= *m_apData[nData];
	const int64_t		nRange	= m_nEnd - m_nStart;
	nStart		= std::max<int64_t>(std::min(nStart, data.GetSteps() - nRange), 0);
	if (nStart == m_nStart)
	{
		return;
	}
	m_nStart	= nStart;
	m_nEnd		= nStart + nRange;
	m_dFrom		= data.GetTime(m_nMode, m_nStart);
	m_dTo		= data.GetTime(m_nMode, m_nEnd);
	UpdateScrollbar();
	Invalidate();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMargeGraph::OnScroll
// [機能]	スクロールバーの操作に合わせて、表示範囲を移す
// [引数]	event	: スクロールのイベント
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMargeGraph::OnScroll(wxScrollWinEvent& event)
{
	const wxEventType	type	= event.GetEventType();
	const int64_t		nSteps	= MaxSteps();
	if (type == wxEVT_SCROLLWIN_TOP)			{ ScrollTo(0);							}
	else if (type == wxEVT_SCROLLWIN_BOTTOM)	{ ScrollTo(nSteps);						}
	else if (type == wxEVT_SCROLLWIN_LINEUP)	{ ScrollTo(m_nStart - 1);				}
	else if (type == wxEVT_SCROLLWIN_LINEDOWN)	{ ScrollTo(m_nStart + 1);				}
	else if (type == wxEVT_SCROLLWIN_PAGEUP)	{ ScrollTo(m_nStart - PageWidth());		}
	else if (type == wxEVT_SCROLLWIN_PAGEDOWN)	{ ScrollTo(m_nStart + PageWidth());		}
	// つまみの移動。右端まで動かしたときは、データの終わりまで移す
	else if (nSteps > 0)
	{
		const int64_t	nUnit	= (nSteps + SCROLL_MAX - 1) / SCROLL_MAX;
		const int		nMax	= GetScrollRange(wxHORIZONTAL) - GetScrollThumb(wxHORIZONTAL);
		ScrollTo(event.GetPosition() >= nMax ? nSteps : event.GetPosition() * nUnit);
	}
	Update();
}

//---------------------------------------------------------------------------------------------------------------------
//	マウス
//---------------------------------------------------------------------------------------------------------------------

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMargeGraph::HitLine
// [機能]	x の位置でつかめる読み取り線を探す。追加データの線を優先する
// [引数]	x	: x 座標(物理ピクセル)
// [戻値]	読み取り線の番号。なければ -1
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CMargeGraph::HitLine(int x)
{
	const int	nHit	= ToPixel(FromDIP(HIT_WIDTH));
	for (int i = DATA_NUM - 1; i >= 0; --i)
	{
		if (HasData(i) && m_anLine[i] >= m_nStart && m_anLine[i] <= m_nEnd
			&& std::abs(x - std::min(PosToX(m_anLine[i]), m_rcPlot.x + m_rcPlot.width - 1)) <= nHit)
		{
			return i;
		}
	}
	return -1;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMargeGraph::OnLeftDown
// [機能]	読み取り線の移動か、横軸を拡大するドラッグを始める
// [引数]	event	: マウスのイベント
// [戻値]	なし
// [備考]	Shift を押すか下の帯から始めると拡大。Ctrl を押すと読み取り線はつかまない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMargeGraph::OnLeftDown(wxMouseEvent& event)
{
	SetFocus();
	if (m_eDrag != DRAG_NONE || MaxSteps() <= 0)
	{
		return;
	}
	// ドラッグの種類を決める-----------------------------------------------------------------------
	const wxPoint	pt(ToPixel(event.GetX()), ToPixel(event.GetY()));
	GetBitmap();
	m_xDragStart = m_xDragNow = pt.x;
	if (event.ShiftDown() || pt.y >= m_rcPlot.height)
	{
		m_eDrag = DRAG_ZOOM;
	}
	else
	{
		m_nDragLine = event.ControlDown() ? -1 : HitLine(pt.x);
		if (m_nDragLine < 0)
		{
			return;
		}
		m_eDrag			= DRAG_LINE;
		m_xDragOrgLine	= std::min(PosToX(m_anLine[m_nDragLine]), m_rcPlot.x + m_rcPlot.width - 1);
		SetCursor(wxCursor(wxCURSOR_SIZEWE));
	}
	CaptureMouse();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMargeGraph::OnMotion
// [機能]	ドラッグ中は読み取り線か拡大の枠を動かし、それ以外はカーソルの形を変える
// [引数]	event	: マウスのイベント
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMargeGraph::OnMotion(wxMouseEvent& event)
{
	const int	x	= ToPixel(event.GetX());
	if (m_eDrag == DRAG_LINE)
	{
		if (x != m_xDragNow)
		{
			m_xDragNow = x;
			const int64_t	nPos	= XToPos(m_xDragOrgLine + x - m_xDragStart);
			if (nPos != m_anLine[m_nDragLine])
			{
				m_anLine[m_nDragLine] = nPos;
				Refresh(false);
				NotifyLine(m_nDragLine);
				Update();
			}
		}
	}
	else if (m_eDrag == DRAG_ZOOM)
	{
		m_xDragNow = x;
		Refresh(false);
	}
	else
	{
		// つかめる線の上では、左右の矢印にする
		const bool	bOnLine	= !event.ShiftDown() && !event.ControlDown() && MaxSteps() > 0 && HitLine(x) >= 0;
		SetCursor(bOnLine ? wxCursor(wxCURSOR_SIZEWE) : wxNullCursor);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMargeGraph::EndDrag
// [機能]	ドラッグを終え、マウスの取り込みとカーソルを戻す
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMargeGraph::EndDrag()
{
	m_eDrag		= DRAG_NONE;
	m_nDragLine	= -1;
	if (HasCapture())
	{
		ReleaseMouse();
	}
	SetCursor(wxNullCursor);
	Refresh(false);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMargeGraph::OnLeftUp
// [機能]	ドラッグを終える。拡大のドラッグなら、選んだ範囲を横軸にする
// [引数]	event	: マウスのイベント
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMargeGraph::OnLeftUp(wxMouseEvent& event)
{
	const EDrag	eDrag	= m_eDrag;
	if (eDrag == DRAG_LINE)
	{
		OnMotion(event);
	}
	const int	x	= ToPixel(event.GetX());
	EndDrag();
	const CHsDataMF*	pData	= GetAxisData();
	if (eDrag != DRAG_ZOOM || !pData)
	{
		return;
	}
	// 選んだ範囲をデータ番号にする-----------------------------------------------------------------
	const int	nWidth	= m_rcPlot.width;
	const auto	Offset	= [&](int n) { return std::clamp(n - m_rcPlot.x, 0, nWidth); };
	const int64_t	nRange	= m_nEnd - m_nStart;
	const int64_t	nFrom	= m_nStart + MulDivRound(Offset(std::min(m_xDragStart, x)), nRange, nWidth);
	const int64_t	nTo		= m_nStart + MulDivRound(Offset(std::max(m_xDragStart, x)), nRange, nWidth);
	if (nTo - nFrom < MIN_ZOOM)
	{
		return;
	}
	// 旧版は現在データで値を作るため、追加データの方が長いと、囲んだ範囲とずれる
	SetAxis(m_nMode, pData->GetTime(m_nMode, nFrom), pData->GetTime(m_nMode, nTo));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMargeGraph::OnRightUp
// [機能]	右クリックを HS_EVT_MARGE_SETUP で親へ知らせる
// [引数]	event	: マウスのイベント(使わない)
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMargeGraph::OnRightUp(wxMouseEvent& WXUNUSED(event))
{
	if (m_eDrag != DRAG_NONE)
	{
		return;
	}
	wxCommandEvent	event(HS_EVT_MARGE_SETUP, GetId());
	event.SetEventObject(this);
	ProcessWindowEvent(event);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMargeGraph::OnCaptureLost
// [機能]	マウスの取り込みを失ったら、ドラッグを終える
// [引数]	event	: イベント(使わない)
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMargeGraph::OnCaptureLost(wxMouseCaptureLostEvent& WXUNUSED(event))
{
	EndDrag();
}
