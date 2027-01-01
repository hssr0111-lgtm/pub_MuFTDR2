//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	GraphRenderer.cpp
//	目的		:	グラフの描画
//	作成		:	2026/12/22	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "GraphRenderer.h"

#include <algorithm>
#include <cmath>

#include <wx/brush.h>
#include <wx/font.h>
#include <wx/pen.h>
#include <wx/settings.h>
#include <wx/string.h>
#include <wx/vector.h>

#include "WxText.h"
#include "core/HsDecimateMulti.h"
#include "core/HsSeismicWave.h"
#include "core/HsTravelTime.h"
#include "platform/HsPlatformGraph.h"

namespace
{
	constexpr int	CLAMP_MARGIN	= 100;		// 描画範囲の外に許す画素数
	constexpr int	FULL_DRAW_RATIO	= 3;		// 表示数が幅のこの倍未満なら全点を描く

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	DmmToDot
	// [機能]	0.1mm単位の長さを画素にする
	// [引数]	nDmm	: 長さ(0.1mm単位)
	//			nDpi	: 解像度
	// [戻値]	画素数。1以上
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int DmmToDot(int nDmm, int nDpi)
	{
		return std::max(1, (nDmm * nDpi + 127) / 254);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FormatValue
	// [機能]	値を凡例の文字列にする
	// [引数]	dValue	: 値
	//			nDigit	: 小数点以下の桁数(最大15)。負なら %g の形式
	// [戻値]	文字列
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString FormatValue(double dValue, int nDigit)
	{
		return nDigit < 0 ? wxString::Format("%g", dValue) : wxString::Format("%.*f", std::min(nDigit, 15), dValue);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	LegendText
	// [機能]	凡例の文字列を作る。名称やTAGの後に「(下限 ～ 上限 単位)」を付ける
	// [引数]	channel	: チャンネル
	//			cfg		: 系列の設定
	//			nMode	: 凡例の形(HS_LEGEND_～)
	// [戻値]	凡例の文字列
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString LegendText(const CHsScaleData& channel, const CHsLineChartCfg& cfg, int nMode)
	{
		wxString	strName;
		switch (nMode)
		{
		case HS_LEGEND_NAME_TAG:	strName = ToWx(channel.GetDataName()) + "(" + ToWx(channel.GetTagName()) + ")";	break;
		case HS_LEGEND_TAG:			strName = ToWx(channel.GetTagName());											break;
		case HS_LEGEND_TAG_NAME:	strName = ToWx(channel.GetTagName()) + "(" + ToWx(channel.GetDataName()) + ")";	break;
		default:					strName = ToWx(channel.GetDataName());											break;
		}
		strName += ToWx(channel.GetClipMark());
		wxString	str	= " " + strName + "(" + FormatValue(cfg.m_dFrom, cfg.m_nDigit) + wxString::FromUTF8(" ～ ")
			+ FormatValue(cfg.m_dTo, cfg.m_nDigit) + " " + ToWx(channel.GetUnit());
		str.Trim();
		return str + ")";
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	PercentY
	// [機能]	上端からの % を Y 座標にする
	// [引数]	rcPlot		: 曲線を描く矩形
	//			dPercent	: 上端からの %
	// [戻値]	Y 座標。0 ～ 100% に収める
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int PercentY(const wxRect& rcPlot, double dPercent)
	{
		return rcPlot.y + static_cast<int>(std::floor(rcPlot.height * std::clamp(dPercent, 0.0, 100.0) / 100.0 + 1.0e-6));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	BandRect
	// [機能]	系列の帯を求める。plot に対する位置と高さの%から求める
	// [引数]	rcPlot	: 曲線を描く矩形
	//			cfg		: 系列の設定
	// [戻値]	帯の矩形
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxRect BandRect(const wxRect& rcPlot, const CHsLineChartCfg& cfg)
	{
		// 細かい位置は、上端と下端を別々に画素にして、隣の帯とすき間ができないようにする
		if (cfg.m_dDispST >= 0.0 && cfg.m_dDispRNG >= 0.0)
		{
			const int	nTop	= PercentY(rcPlot, cfg.m_dDispST);
			return wxRect(rcPlot.x, nTop, rcPlot.width, PercentY(rcPlot, cfg.m_dDispST + cfg.m_dDispRNG) - nTop);
		}
		const int	nST		= std::clamp(cfg.m_nDispST, 0, 100);
		const int	nRNG	= std::clamp(cfg.m_nDispRNG, 0, 100);
		return wxRect(rcPlot.x, rcPlot.y + rcPlot.height * nST / 100, rcPlot.width, rcPlot.height * nRNG / 100);
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	値とY座標の変換
	//-----------------------------------------------------------------------------------------------------------------
	struct CPlotYMap
	{
		double	dFrom;			// 帯の下端の値
		double	dScale;			// 1の値が何画素か
		double	dBottom;		// 帯の下端の Y 座標
		double	dLow;			// 丸める範囲
		double	dHigh;			// 丸める範囲の上限(Y座標)

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CPlotYMap::CPlotYMap
		// [機能]	帯と値の範囲から、変換の係数を求める
		// [引数]	rcBand	: 系列の帯
		//			rcPlot	: 曲線を描く矩形
		//			from	: 帯の下端の値
		//			to		: 帯の上端の値
		// [戻値]	なし
		// [備考]	from と to が同じなら、値を帯の中央にする
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		CPlotYMap(const wxRect& rcBand, const wxRect& rcPlot, double from, double to)
		{
			if (from == to)		// 幅がなければ、値を帯の中央にする
			{
				from	-= 0.5;
				to		+= 0.5;
			}
			dFrom	= from;
			dScale	= (rcBand.height - 1) / (to - from);
			dBottom	= rcBand.y + rcBand.height - 1;
			dLow	= rcPlot.y - CLAMP_MARGIN;
			dHigh	= rcPlot.y + rcPlot.height + CLAMP_MARGIN;
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CPlotYMap::ToY
		// [機能]	値を Y 座標にする。描画範囲の外は、CLAMP_MARGIN の位置に丸める
		// [引数]	dValue	: 値
		//			y		: Y 座標の格納先
		// [戻値]	true:成功、false:表せない値(NaN)
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		bool ToY(double dValue, int& y) const
		{
			const double	d	= dBottom - (dValue - dFrom) * dScale;
			if (std::isnan(d))
			{
				return false;
			}
			y = static_cast<int>(std::lround(std::clamp(d, dLow, dHigh)));
			return true;
		}
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	DrawDot
	// [機能]	1画素の点を描く
	// [引数]	dc	: 描画先
	//			x	: X 座標
	//			y	: Y 座標
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void DrawDot(wxDC& dc, int x, int y)
	{
		dc.DrawLine(x, y, x + 1, y);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FlushLine
	// [機能]	ためた点を折れ線として描き、点を空にする
	// [引数]	dc		: 描画先
	//			points	: 点の並び。描いた後は空
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void FlushLine(wxDC& dc, wxVector<wxPoint>& points)
	{
		// 1点だけのときは、点を描く
		if (points.size() == 1)
		{
			DrawDot(dc, points[0].x, points[0].y);
		}
		else if (points.size() > 1)
		{
			dc.DrawLines(static_cast<int>(points.size()), &points[0]);
			DrawDot(dc, points.back().x, points.back().y);		// DrawLines は終点の画素を描かない
		}
		points.clear();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	DrawAllPoints
	// [機能]	表示範囲の全部の点を折れ線で描く
	// [引数]	dc		: 描画先
	//			data	: 対象のデータ
	//			nCh		: チャンネル番号
	//			map		: X座標の変換
	//			mapY	: Y座標の変換
	//			option	: 描画の条件
	//			nShift	: 画面の位置に足すと、データの位置
	// [戻値]	なし
	// [備考]	値がない点と、表示制限に当たる点で、線を切る
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void DrawAllPoints(wxDC& dc, const CHsDataMF& data, int nCh, const CPlotXMap& map, const CPlotYMap& mapY,
		const SRenderOption& option, int64_t nShift)
	{
		// 表示制限の判定に使うチャンネル-----------------------------------------------------------
		const int	nLimitCh	= option.pLimit ? option.pLimit->FindChannel(data) : -1;
		wxVector<wxPoint>	points;
		const int64_t	nFirst	= std::max(map.nStart, -nShift);
		const int64_t	nLast	= std::min(map.nEnd, data.GetSteps() - 1 - nShift);
		points.reserve(static_cast<size_t>(std::max<int64_t>(nLast - nFirst + 1, 0)));
		// 描ける点をためて、切れ目で描く-----------------------------------------------------------
		for (int64_t nPos = nFirst; nPos <= nLast; ++nPos)
		{
			double	dValue	= 0.0;
			int		y		= 0;
			if (data.GetData(nCh, nPos + nShift, dValue, option.bDelay) && mapY.ToY(dValue, y)
				&& !(nLimitCh >= 0 && option.pLimit->IsLimited(data, nLimitCh, nPos + nShift, option.bDelay)))
			{
				points.push_back(wxPoint(static_cast<int>(std::lround(map.ToX(nPos))), y));
			}
			else
			{
				FlushLine(dc, points);
			}
		}
		FlushLine(dc, points);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	DrawRows
	// [機能]	共通の時間軸でないグループのチャンネルを、元の点を結ぶ折れ線で描く
	// [引数]	dc		: 描画先
	//			data	: 対象のデータ
	//			nCh		: チャンネル番号
	//			map		: X座標の変換
	//			mapY	: Y座標の変換
	//			option	: 描画の条件
	//			nShift	: 画面の位置に足すと、データの位置
	// [戻値]	なし
	// [備考]	点の位置は行の始まる位置。画面の端は、外の隣の点と結ぶ(クリップで切る)。
	//			値がない点と、表示制限に当たる点で、線を切る
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void DrawRows(wxDC& dc, const CHsDataMF& data, int nCh, const CPlotXMap& map, const CPlotYMap& mapY,
		const SRenderOption& option, int64_t nShift)
	{
		const int			nLimitCh	= option.pLimit ? option.pLimit->FindChannel(data) : -1;
		const CHsDataGroup&	group		= data.GetGroup(data.GetChannelGroup(nCh));
		const CHsScaleData&	channel		= data.GetChannel(nCh);
		const int64_t		nDelay		= option.bDelay ? data.GetDelaySteps(nCh) : 0;
		const int64_t		nSteps		= data.GetSteps();
		const int64_t		nLast		= std::min(map.nEnd, nSteps - 1 - nShift);
		wxVector<wxPoint>	points;
		// 左端で表示している行から、右端の次の行まで-----------------------------------------------
		for (int64_t nRow = group.RowAt(std::max<int64_t>(map.nStart + nShift, 0) + nDelay); nRow < group.m_nRows; ++nRow)
		{
			const int64_t	nData	= std::max<int64_t>(group.RowStart(nRow) - nDelay, 0);
			if (nData >= nSteps)
			{
				break;
			}
			const int64_t	nPos	= nData - nShift;		// 画面の位置
			// ずらした行は、画面の位置がデータの外なら描かない
			if (nPos >= nSteps)
			{
				break;
			}
			if (nPos < 0)
			{
				continue;
			}
			const double	dValue	= data.GetRowValue(nCh, nRow);
			int				y		= 0;
			if (channel.IsValidValue(dValue) && mapY.ToY(dValue, y)
				&& !(nLimitCh >= 0 && option.pLimit->IsLimited(data, nLimitCh, nData, option.bDelay)))
			{
				points.push_back(wxPoint(static_cast<int>(std::lround(map.ToX(nPos))), y));
			}
			else
			{
				FlushLine(dc, points);
			}
			if (nPos > nLast)
			{
				break;
			}
		}
		FlushLine(dc, points);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	DrawColumns
	// [機能]	1列ごとに最小～最大の縦線と、隣の列との平均値の線を引く
	// [引数]	dc			: 描画先
	//			map			: X座標の変換
	//			mapY		: Y座標の変換
	//			pColumns	: 間引きの結果
	//			nColumns	: 列の数
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void DrawColumns(wxDC& dc, const CPlotXMap& map, const CPlotYMap& mapY, const HsPlotColumn* pColumns, int nColumns)
	{
		bool	bPrev	= false;
		int		yPrev	= 0;
		for (int i = 0; i < nColumns; ++i)
		{
			const HsPlotColumn&	col	= pColumns[i];
			int		yMin = 0, yMax = 0, yAvg = 0;
			const bool	bValid	= col.nValid > 0 && mapY.ToY(col.dMin, yMin) && mapY.ToY(col.dMax, yMax)
				&& mapY.ToY(col.dAvg, yAvg);
			const int	x		= map.nLeft + i;
			if (bValid)
			{
				// 上下が逆の軸でも描けるようにする。DrawLine は終点を描かないので1つ延ばす
				dc.DrawLine(x, std::min(yMin, yMax), x, std::max(yMin, yMax) + 1);
				if (bPrev)
				{
					dc.DrawLine(x - 1, yPrev, x, yAvg);
				}
				yPrev = yAvg;
			}
			bPrev = bValid;
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	DrawVerticalGrid
	// [機能]	目盛の間隔ごとに、縦のグリッド線を引く
	// [引数]	dc		: 描画先
	//			data	: 対象のデータ
	//			cfgX	: X軸の設定
	//			rcPlot	: 曲線を描く矩形
	//			map		: X座標の変換
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void DrawVerticalGrid(wxDC& dc, const CHsDataMF& data, const CHsLineChartCfg& cfgX, const wxRect& rcPlot,
		const CPlotXMap& map)
	{
		const int64_t	nTick	= data.GetPos(cfgX.m_nChannel, cfgX.m_dTick);
		if (nTick <= 0 || (map.nEnd - map.nStart) / nTick > rcPlot.width / 2)	// 細かすぎるものは描かない
		{
			return;
		}
		// 表示範囲の中の、間隔の倍数の位置に引く
		for (int64_t nPos = (map.nStart + nTick - 1) / nTick * nTick; nPos <= map.nEnd; nPos += nTick)
		{
			const int	x	= static_cast<int>(std::lround(map.ToX(nPos)));
			dc.DrawLine(x, rcPlot.y, x, rcPlot.y + rcPlot.height);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	DrawHorizontalGrid
	// [機能]	目盛の間隔ごとに、横のグリッド線を引く
	// [引数]	dc		: 描画先
	//			cfg		: 系列の設定
	//			rcBand	: 系列の帯
	//			mapY	: Y座標の変換
	// [戻値]	なし
	// [備考]	間隔がないか、線が帯の高さの半分より多いときは描かない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void DrawHorizontalGrid(wxDC& dc, const CHsLineChartCfg& cfg, const wxRect& rcBand, const CPlotYMap& mapY)
	{
		const double	dLow	= std::min(cfg.m_dFrom, cfg.m_dTo);
		const double	dHigh	= std::max(cfg.m_dFrom, cfg.m_dTo);
		const double	dStep	= std::fabs(cfg.m_dTick);
		const double	dCount	= (dHigh - dLow) / dStep;
		if (!(dStep > 0.0) || !(dCount > 0.0) || !(dCount <= rcBand.height / 2.0))
		{
			return;
		}
		// 下限から、間隔ごとに引く-----------------------------------------------------------------
		const int	nCount	= static_cast<int>(std::ceil(dCount - 1.0e-9));
		for (int i = 0; i < nCount; ++i)
		{
			int	y	= 0;
			if (mapY.ToY(dLow + i * dStep, y))
			{
				dc.DrawLine(rcBand.x, y, rcBand.x + rcBand.width, y);
			}
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	HasChannel
	// [機能]	系列が、表示するチャンネルを持つかを調べる
	// [引数]	data	: 対象のデータ
	//			cfg		: 系列の設定
	// [戻値]	true:表示する
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool HasChannel(const CHsDataMF& data, const CHsLineChartCfg& cfg)
	{
		return cfg.m_bDisp && cfg.m_nChannel >= 0 && cfg.m_nChannel < data.GetChannels();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	HasRange
	// [機能]	系列の下限と上限が、有限の値かを調べる
	// [引数]	cfg	: 系列の設定
	// [戻値]	true:有限
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool HasRange(const CHsLineChartCfg& cfg)
	{
		return std::isfinite(cfg.m_dFrom) && std::isfinite(cfg.m_dTo);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	IsVisible
	// [機能]	系列の曲線を描くかを調べる
	// [引数]	data	: 対象のデータ
	//			cfg		: グラフの設定
	//			nSeries	: 系列の番号(1～)
	//			rcPlot	: 曲線を描く矩形
	// [戻値]	true:描く
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool IsVisible(const CHsDataMF& data, const CHsLineChartCfgArray& cfg, int nSeries, const wxRect& rcPlot)
	{
		const CHsLineChartCfg&	series	= cfg[nSeries];
		if (!HasChannel(data, series) || !HasRange(series))
		{
			return false;
		}
		const wxRect	rcBand	= BandRect(rcPlot, series);
		return rcBand.height > 0 && !(cfg.m_bClip ? rcBand.Intersect(rcPlot) : rcPlot).IsEmpty();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	IsFullDraw
	// [機能]	間引かずに、全部の点を描くかを決める
	// [引数]	data	: 対象のデータ
	//			nCh		: チャンネル番号
	//			map		: X座標の変換
	//			bDelay	: true:遅れの補正をする
	// [戻値]	true:表示する点が少ないので全部描く、false:間引く
	// [備考]	共通の時間軸でないグループは、元の点の数で決める
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool IsFullDraw(const CHsDataMF& data, int nCh, const CPlotXMap& map, bool bDelay)
	{
		int64_t	nPoints	= map.nEnd - map.nStart + 1;
		if (!data.IsCommonAxisChannel(nCh))
		{
			const int64_t	nDelay	= bDelay ? data.GetDelaySteps(nCh) : 0;
			nPoints = data.RowFrom(nCh, std::min(map.nEnd, data.GetSteps() - 1) + 1 + nDelay)
				- data.RowFrom(nCh, map.nStart + nDelay);
		}
		return nPoints < static_cast<int64_t>(map.nWidth) * FULL_DRAW_RATIO;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ColumnCount
	// [機能]	間引く列の数を決める
	// [引数]	map		: X座標の変換
	//			nSteps	: データの数
	// [戻値]	列の数
	// [備考]	横軸の端がデータより後なら、データのある分の列だけにする
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int ColumnCount(const CPlotXMap& map, int64_t nSteps)
	{
		const int64_t	nLast	= std::min(map.nEnd, nSteps - 1);
		return nLast == map.nEnd ? map.nWidth : std::max(1, static_cast<int>(std::llround(
			static_cast<double>(map.nWidth) * static_cast<double>(nLast - map.nStart + 1)
			/ static_cast<double>(map.nEnd - map.nStart + 1))));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	DrawLegends
	// [機能]	各系列の帯の左上に、凡例を重ならないように描く
	// [引数]	dc		: 描画先
	//			data	: 対象のデータ
	//			cfg		: グラフの設定
	//			rcPlot	: 曲線を描く矩形
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void DrawLegends(wxDC& dc, const CHsDataMF& data, const CHsLineChartCfgArray& cfg, const wxRect& rcPlot)
	{
		const int			nLineHeight	= dc.GetCharHeight();
		const int			nGap		= HsPlatformMaxCharWidth(dc);		// 旧版と同じ間隔
		wxVector<wxRect>	used;
		// 系列ごとに描く。0番はX軸なので飛ばす-----------------------------------------------------
		for (int i = 1; i < cfg.GetSize(); ++i)
		{
			const CHsLineChartCfg&	series	= cfg[i];
			if (!HasChannel(data, series))
			{
				continue;
			}
			const wxString	str		= LegendText(data.GetChannel(series.m_nChannel), series, cfg.m_nLegendMode);
			const wxSize	size	= dc.GetTextExtent(str);
			const wxRect	rcBand	= BandRect(rcPlot, series);
			wxRect			rc(rcBand.x, rcBand.y + nLineHeight / 10, size.x, size.y);
			// 重なる凡例があれば右へ。右端を越えたら下の段へ
			for (bool bMoved = true; bMoved; )
			{
				bMoved = false;
				for (const wxRect& other : used)
				{
					if (!rc.Intersects(other))
					{
						continue;
					}
					rc.x = other.x + other.width + nGap;
					if (rc.x + rc.width > rcBand.x + rcBand.width)
					{
						rc.x = rcBand.x;
						rc.y = other.y + other.height;
					}
					bMoved = rc.y < rcPlot.y + rcPlot.height;
					break;
				}
			}
			used.push_back(rc);
			dc.SetTextForeground(HsToColour(series.m_dwColor));
			dc.DrawText(str, rc.x, rc.y);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TravelX
	// [機能]	P波、S波の到着の時刻を X 座標にする
	// [引数]	data	: 対象のデータ
	//			map		: X座標の変換
	//			dSec	: データの先頭からの秒
	//			x		: 出力先
	// [戻値]	true:表示範囲の中
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool TravelX(const CHsDataMF& data, const CPlotXMap& map, double dSec, int& x)
	{
		const double	dPos	= dSec * data.GetSmpRateHz();
		if (!(dPos >= static_cast<double>(map.nStart) && dPos <= static_cast<double>(map.nEnd)) || map.nEnd <= map.nStart)
		{
			return false;
		}
		x = map.nLeft + static_cast<int>(std::lround((dPos - static_cast<double>(map.nStart)) * (map.nWidth - 1)
			/ static_cast<double>(map.nEnd - map.nStart)));
		return true;
	}

	// P波、S波の線の色
	const wxColour	PWAVE_COLOR(0, 0, 176);
	const wxColour	SWAVE_COLOR(176, 0, 0);

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	DrawTravelMarks
	// [機能]	地点の帯ごとに、P波と S波の縦線を引く
	// [引数]	dc		: 描画先
	//			data	: 対象のデータ
	//			cfg		: グラフの設定
	//			aMark	: 帯ごとの印
	//			rcPlot	: 曲線を描く矩形
	//			map		: X座標の変換
	//			nWidth	: 線の太さ
	// [戻値]	なし
	// [備考]	帯は、系列の今の位置から決める。系列が全部、表示されないか別のチャンネルなら引かない。
	//			「P」「S」は、一番上の線の右、帯の下寄りに1回だけ書く
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void DrawTravelMarks(wxDC& dc, const CHsDataMF& data, const CHsLineChartCfgArray& cfg,
		const CHsTravelMarkArray& aMark, const wxRect& rcPlot, const CPlotXMap& map, int nWidth)
	{
		for (int w = 0; w < 2; ++w)
		{
			const wxColour&	colour	= w == 0 ? PWAVE_COLOR : SWAVE_COLOR;
			dc.SetPen(wxPen(colour, nWidth));
			int		xLabel	= 0;
			int		yLabel	= 0;
			bool	bLabel	= false;
			for (int64_t m = 0; m < aMark.GetSize(); ++m)
			{
				const HsTravelMark&	mark	= aMark[m];
				int		x		= 0;
				if (!TravelX(data, map, w == 0 ? mark.dPPos : mark.dSPos, x))
				{
					continue;
				}
				int		y0		= PercentY(rcPlot, mark.dTop);
				int		y1		= PercentY(rcPlot, mark.dTop + mark.dHeight);
				if (mark.nCount > 0)
				{
					int	nTop	= rcPlot.y + rcPlot.height;
					int	nBottom	= rcPlot.y;
					bool	bAny	= false;
					for (int k = 0; k < mark.nCount; ++k)
					{
						const int	i	= mark.anSeries[k];
						if (i <= 0 || i >= cfg.GetSize() || !HasChannel(data, cfg[i])
							|| cfg[i].m_nChannel != mark.anChannel[k])
						{
							continue;
						}
						const wxRect	rc	= BandRect(rcPlot, cfg[i]);
						// 配置のままなら、帯の全体。動かしていれば、系列の位置に合わせる
						const double	dST		= cfg[i].m_dDispST >= 0.0 ? cfg[i].m_dDispST : cfg[i].m_nDispST;
						const double	dRNG	= cfg[i].m_dDispRNG >= 0.0 ? cfg[i].m_dDispRNG : cfg[i].m_nDispRNG;
						const int		nUp		= k == 0 ? PercentY(rcPlot, dST - mark.dAbove) : rc.y;
						const int		nDown	= k == mark.nCount - 1
							? PercentY(rcPlot, dST + dRNG + mark.dBelow) : rc.y + rc.height;
						nTop	= std::min(nTop, nUp);
						nBottom	= std::max(nBottom, nDown);
						bAny	= true;
					}
					if (!bAny)
					{
						continue;
					}
					y0 = nTop;
					y1 = nBottom;
				}
				if (y1 <= y0)
				{
					continue;
				}
				dc.DrawLine(x, y0, x, y1);
				if (!bLabel || y1 < yLabel)
				{
					xLabel	= x;
					yLabel	= y1;
					bLabel	= true;
				}
			}
			if (bLabel)
			{
				dc.SetTextForeground(colour);
				dc.DrawText(w == 0 ? "P" : "S", xLabel + nWidth + 2, std::max(rcPlot.y, yLabel - dc.GetCharHeight()));
			}
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	DrawAlignedLabels
	// [機能]	下部の帯に、両端の P波の到着からの秒と、中央の説明を書く
	// [引数]	dc			: 描画先(フォントと色は設定済み)
	//			data		: 対象のデータ
	//			nStart		: 左端の画面の位置
	//			nEnd		: 右端の画面の位置
	//			dRefPos		: そろえた P波の到着の位置 [s]
	//			rect		: 帯の左端、上端、幅
	//			nSide		: 端からの空き
	//			strBottom	: 中央に書く文字列(印刷のファイル名)。空でもよい
	// [戻値]	なし
	// [備考]	説明が入らなければ省き、strBottom だけを書く
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void DrawAlignedLabels(wxDC& dc, const CHsDataMF& data, int64_t nStart, int64_t nEnd, double dRefPos,
		const wxRect& rect, int nSide, const wxString& strBottom)
	{
		const wxString	strStart	= HsAlignedText(data, nStart, dRefPos);
		const wxString	strEnd		= HsAlignedText(data, nEnd, dRefPos);
		const int		nStartWidth	= dc.GetTextExtent(strStart).x;
		const int		nEndWidth	= dc.GetTextExtent(strEnd).x;
		dc.DrawText(strStart, rect.x + nSide, rect.y);
		dc.DrawText(strEnd, rect.x + rect.width - nEndWidth - nSide, rect.y);
		const wxString	strTitle	= U("P波の到着からの秒");
		const wxString	strBoth		= strBottom.empty() ? strTitle
			: wxString::Format(U("%s  P波の到着からの秒"), strBottom);
		const int		nRoom		= rect.width - 2 * (std::max(nStartWidth, nEndWidth) + nSide + dc.GetCharWidth());
		const wxString&	strCenter	= dc.GetTextExtent(strBoth).x <= nRoom ? strBoth : strBottom;
		if (!strCenter.empty())
		{
			dc.DrawText(strCenter, rect.x + (rect.width - dc.GetTextExtent(strCenter).x) / 2, rect.y);
		}
	}

	// 目盛りの間隔にする、きりのよい値(1、2、5 の倍数)
	double TickStep(double dSpan)
	{
		const double	dBase	= std::pow(10.0, std::floor(std::log10(dSpan)));
		for (const double m : { 1.0, 2.0, 5.0 })
		{
			if (m * dBase >= dSpan)
			{
				return m * dBase;
			}
		}
		return 10.0 * dBase;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	DrawDistanceAxis
	// [機能]	距離に比例した配置の、走時の線と、右端の距離の目盛りを描く
	// [引数]	dc		: 描画先
	//			data	: 対象のデータ
	//			axis	: 距離の目盛り
	//			rcPlot	: 曲線を描く矩形
	//			map		: X座標の変換
	//			nWidth	: 線の太さ
	//			colour	: 目盛りの色
	//			pRefPos	: P波の到着にそろえたときは、その位置 [s]。そろえていなければ nullptr
	// [戻値]	なし
	// [備考]	距離の幅がなければ、目盛りは1つ。そろえたときは、P波は縦の直線、S波は走時の差
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void DrawDistanceAxis(wxDC& dc, const CHsDataMF& data, const HsDistanceAxis& axis, const wxRect& rcPlot,
		const CPlotXMap& map, int nWidth, const wxColour& colour, const double* pRefPos)
	{
		constexpr int	STEPS	= 200;		// 走時の線の分割の数
		constexpr int	TICKS	= 5;		// 目盛りの数の目安
		const bool		bSpan	= axis.dBottomPos > axis.dTopPos && axis.dBottomKm > axis.dTopKm;
		const double	dKmPerPos	= bSpan ? (axis.dBottomKm - axis.dTopKm) / (axis.dBottomPos - axis.dTopPos) : 0.0;
		const auto		KmAt	= [&](double dPos) { return axis.dTopKm + (dPos - axis.dTopPos) * dKmPerPos; };
		// 走時の線-------------------------------------------------------------------------------
		for (int w = 0; w < 2 && axis.bTravel; ++w)
		{
			const wxColour&		wave	= w == 0 ? PWAVE_COLOR : SWAVE_COLOR;
			wxVector<wxPoint>	points;
			wxPoint				ptLabel;
			bool				bLabel	= false;
			dc.SetPen(wxPen(wave, nWidth));
			for (int i = 0; i <= STEPS; ++i)
			{
				const double	dPos	= 100.0 * i / STEPS;
				const double	dKm		= KmAt(dPos);
				const double	dDeg	= dKm / HS_KM_PER_DEG;
				const double	dTime	= dKm < 0.0 ? -1.0
					: w == 0 ? HsTravelTimeP(dDeg, axis.dDepthKm) : HsTravelTimeS(dDeg, axis.dDepthKm);
				// 走時の線の時刻。そろえたときは、P波の走時を引いて、基準の位置に合わせる
				double			dSec	= axis.dEventPos + dTime;
				if (pRefPos && dTime >= 0.0)
				{
					const double	dP	= w == 0 ? dTime : HsTravelTimeP(dDeg, axis.dDepthKm);
					dSec = dP < 0.0 ? -1.0e30 : *pRefPos + dTime - dP;
				}
				int				x		= 0;
				if (dTime < 0.0 || !TravelX(data, map, dSec, x))
				{
					FlushLine(dc, points);
					continue;
				}
				const wxPoint	pt(x, PercentY(rcPlot, dPos));
				points.push_back(pt);
				ptLabel	= pt;		// 見える線の下の端
				bLabel	= true;
			}
			FlushLine(dc, points);
			if (bLabel)
			{
				dc.SetTextForeground(wave);
				dc.DrawText(w == 0 ? "P" : "S", ptLabel.x + nWidth + 2,
					std::clamp(ptLabel.y - dc.GetCharHeight(), rcPlot.y, rcPlot.y + rcPlot.height - dc.GetCharHeight()));
			}
		}
		// 距離の目盛り---------------------------------------------------------------------------
		const int	nRight	= rcPlot.x + rcPlot.width;
		const int	nTick	= dc.GetCharWidth();
		dc.SetPen(wxPen(colour, nWidth));
		dc.SetTextForeground(colour);
		const auto	Tick	= [&](double dKm, int y)
		{
			const wxString	str		= wxString::Format("%g km", dKm);
			const wxSize	size	= dc.GetTextExtent(str);
			dc.DrawLine(nRight - nTick, y, nRight, y);
			dc.DrawText(str, nRight - nTick - size.x - 2, y - size.y / 2);
		};
		if (!bSpan)
		{
			Tick(axis.dTopKm, PercentY(rcPlot, axis.dTopPos));
			return;
		}
		const double	dStep	= TickStep((KmAt(100.0) - KmAt(0.0)) / TICKS);
		const double	dLow	= std::max(KmAt(0.0), 0.0);
		for (int64_t i = static_cast<int64_t>(std::ceil(dLow / dStep)); i * dStep <= KmAt(100.0); ++i)
		{
			const double	dKm	= i * dStep;
			Tick(dKm, PercentY(rcPlot, axis.dTopPos + (dKm - axis.dTopKm) / dKmPerPos));
		}
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CPlotXMap::ToX
// [機能]	データ番号を X 座標にする
// [引数]	nPos	: データ番号
// [戻値]	X 座標。表示が1点以下か、幅が1以下なら左端
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
double CPlotXMap::ToX(int64_t nPos) const
{
	if (nEnd <= nStart || nWidth <= 1)
	{
		return nLeft;
	}
	return nLeft + static_cast<double>(nPos - nStart) * (nWidth - 1) / static_cast<double>(nEnd - nStart);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CPlotXMap::ToPos
// [機能]	X 座標を、一番近いデータ番号にする
// [引数]	x	: X 座標
// [戻値]	データ番号。nStart ～ nEnd に丸める
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int64_t CPlotXMap::ToPos(int x) const
{
	if (nEnd <= nStart || nWidth <= 1)
	{
		return nStart;
	}
	const double	d	= static_cast<double>(x - nLeft) * static_cast<double>(nEnd - nStart) / (nWidth - 1);
	return std::clamp<int64_t>(nStart + std::llround(d), nStart, nEnd);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsSetPixelFont
// [機能]	文字の高さを画素数で指定して、フォントを設定する
// [引数]	dc		: 描画先
//			font	: フォント
//			nPixel	: 文字の高さ [pixel]。1未満は1
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void HsSetPixelFont(wxDC& dc, wxFont font, int nPixel)
{
	HsPlatformSetPixelFont(dc, font, std::max(nPixel, 1));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsTimeText
// [機能]	位置の経過時間の文字列を作る
// [引数]	data	: 対象のデータ
//			nPos	: データ番号
// [戻値]	文字列
// [備考]	周波数が正でないデータは、GetTime の値のまま
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxString HsTimeText(const CHsDataMF& data, int64_t nPos)
{
	const double	dValue	= data.GetRate() > 0.0f ? HsTimeValue(data, nPos) : data.GetTime(HS_TIME_MODE_DEFAULT, nPos);
	return wxString::Format("%.*g", HsTimeDigits(dValue, HsTimeStep(data)), dValue);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsAlignedText
// [機能]	P波の到着にそろえた画面の位置を、到着からの秒の文字列にする
// [引数]	data	: 対象のデータ
//			nPos	: 画面の位置
//			dRefPos	: そろえた P波の到着の位置 [s]
// [戻値]	「-12.34 s」「+397.60 s」の形
// [備考]	小数点以下は、隣の点と区別できる桁数(6桁まで)
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxString HsAlignedText(const CHsDataMF& data, int64_t nPos, double dRefPos)
{
	const double	dRate	= data.GetSmpRateHz();
	if (!(dRate > 0.0))
	{
		return HsTimeText(data, nPos);
	}
	const int	nDigit	= std::clamp(static_cast<int>(std::ceil(std::log10(dRate) - 1.0e-9)), 0, 6);
	return wxString::Format("%+.*f s", nDigit, static_cast<double>(nPos) / dRate - dRefPos);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPositionText
// [機能]	位置を「日時  経過時間 単位[番号]」の文字にする
// [引数]	data	: 対象のデータ
//			nPos	: データ番号
//			pStyle	: 日時の形式。nullptr なら日時を省く
// [戻値]	文字列
// [備考]	開始日時が正しくなければ日時を省く
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxString HsPositionText(const CHsDataMF& data, int64_t nPos, const CHsDateTimeStyle* pStyle)
{
	wxString	str;
	if (pStyle)
	{
		const CHsString	strDate	= HsFormatDateTime(data, nPos, *pStyle);
		if (!strDate.IsEmpty())
		{
			str = ToWx(strDate) + "  ";
		}
	}
	return str + HsTimeText(data, nPos) + " " + ToWx(data.GetTimeUnit(HS_TIME_MODE_DEFAULT))
		+ wxString::Format("[%lld]", static_cast<long long>(nPos));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsDrawPositionLabels
// [機能]	下部の帯に、両端の番号と時刻、中央の文字を書く
// [引数]	dc			: 描画先(フォントと色は設定済み)
//			data		: 対象のデータ
//			nStart		: 左端のデータ番号
//			nEnd		: 右端のデータ番号
//			pStyle		: 日時の形式。nullptr なら日時を省く
//			rect		: 帯の左端、上端、幅
//			nSide		: 端からの空き
//			strCenter	: 中央に書く文字列
// [戻値]	なし
// [備考]	日時を足すと帯に収まらない場合は、左右とも日時を省く
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void HsDrawPositionLabels(wxDC& dc, const CHsDataMF& data, int64_t nStart, int64_t nEnd,
	const CHsDateTimeStyle* pStyle, const wxRect& rect, int nSide, const wxString& strCenter)
{
	const wxString	strUnit	= ToWx(data.GetTimeUnit(HS_TIME_MODE_DEFAULT));
	const auto		Label	= [&](int64_t nPos)
	{
		return wxString::Format("%lld(", static_cast<long long>(nPos)) + HsTimeText(data, nPos) + " " + strUnit + ")";
	};
	wxString	strStart	= Label(nStart);
	wxString	strEnd		= Label(nEnd);
	const int	nCenter		= strCenter.empty() ? 0 : dc.GetTextExtent(strCenter).x;
	bool		bDate	= false;		// 日時を足した
	// 日時を足しても重ならないか-------------------------------------------------------------------
	if (pStyle && HsHasDateTime(data))
	{
		const wxString	strStartDate	= strStart + " " + ToWx(HsFormatDateTime(data, nStart, *pStyle));
		const wxString	strEndDate		= strEnd + " " + ToWx(HsFormatDateTime(data, nEnd, *pStyle));
		const int		nLeft			= dc.GetTextExtent(strStartDate).x + nSide;
		const int		nRight			= dc.GetTextExtent(strEndDate).x + nSide;
		const int		nGap			= dc.GetCharWidth();
		if (nLeft + nGap + nRight + (nCenter > 0 ? nCenter + nGap : 0) <= rect.width)
		{
			strStart	= strStartDate;
			strEnd		= strEndDate;
			bDate		= true;
		}
	}
	// 書く-----------------------------------------------------------------------------------------
	dc.DrawText(strStart, rect.x + nSide, rect.y);
	dc.DrawText(strEnd, rect.x + rect.width - dc.GetTextExtent(strEnd).x - nSide, rect.y);
	if (!strCenter.empty())
	{
		int	x	= rect.x + (rect.width - nCenter) / 2;
		if (bDate)
		{
			// 中央では左右の日時に重なる場合は、左右の間に寄せる
			const int	nMin	= rect.x + nSide + dc.GetTextExtent(strStart).x + dc.GetCharWidth();
			const int	nMax	= rect.x + rect.width - nSide - dc.GetTextExtent(strEnd).x - dc.GetCharWidth() - nCenter;
			x = std::max(nMin, std::min(x, nMax));
		}
		dc.DrawText(strCenter, x, rect.y);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	Render
// [機能]	グラフ(背景、下部の番号と時刻、グリッド、凡例、曲線)を描く
// [引数]	dc		: 描画先
//			rect	: 描く範囲(物理ピクセル)
//			nDpi	: 解像度
//			data	: 対象のデータ
//			cfg		: グラフの設定
//			nStart	: 表示する最初のデータ番号
//			nEnd	: 表示する最後のデータ番号
//			option	: 描画の条件
// [戻値]	描画した配置
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
SGraphLayout Render(wxDC& dc, const wxRect& rect, int nDpi, const CHsDataMF& data,
	const CHsLineChartCfgArray& cfg, int64_t nStart, int64_t nEnd, const SRenderOption& option)
{
	// 条件チェックと背景===========================================================================
	SGraphLayout	layout;
	if (rect.width <= 0 || rect.height <= 0 || cfg.GetSize() == 0)
	{
		return layout;
	}
	if (option.bBackground)
	{
		dc.SetPen(*wxTRANSPARENT_PEN);
		dc.SetBrush(wxBrush(HsToColour(cfg.m_dwColorBG)));
		dc.DrawRectangle(rect);
	}

	// 表示範囲をデータの中に収める-----------------------------------------------------------------
	const int64_t	nSteps	= data.GetSteps();
	if (nSteps <= 0 || data.GetChannels() <= 0)
	{
		return layout;
	}
	nStart	= std::clamp<int64_t>(nStart, 0, nSteps - 1);
	nEnd	= std::clamp<int64_t>(nEnd, nStart, option.bKeepEnd ? std::max(nStart, nEnd) : nSteps - 1);

	// 文字と矩形の準備=============================================================================
	nDpi = std::clamp(nDpi, 48, 2400);
	wxFont	font	= wxSystemSettings::GetFont(wxSYS_DEFAULT_GUI_FONT);
	HsSetPixelFont(dc, font, (std::clamp(option.nFontSize, 10, 1000) * nDpi + 360) / 720);
	dc.SetBackgroundMode(wxBRUSHSTYLE_TRANSPARENT);

	const int	nTextHeight	= std::min(dc.GetCharHeight(), rect.height);
	layout.rcPlot		= wxRect(rect.x, rect.y, rect.width, rect.height - nTextHeight);
	layout.rcComment	= wxRect(rect.x, rect.y + layout.rcPlot.height, rect.width, nTextHeight);
	layout.map			= { layout.rcPlot.x, layout.rcPlot.width, nStart, nEnd };
	const wxRect&	rcPlot	= layout.rcPlot;

	const int		nThin	= DmmToDot(1, nDpi);
	const wxPen		penFrame(HsToColour(cfg.m_dwColorText), nThin);
	const wxPen		penGrid(HsToColour(cfg.m_dwColorGrid), nThin);

	// 下部の番号と時刻、外枠=======================================================================
	// 下部の番号と時刻
	dc.SetTextForeground(HsToColour(cfg.m_dwColorText));
	const wxRect	rcLabel(rect.x, layout.rcComment.y, rect.width, nTextHeight);
	if (option.pOverlay && option.pOverlay->bAligned)
	{
		DrawAlignedLabels(dc, data, nStart, nEnd, option.pOverlay->dRefPos, rcLabel, option.bLabelAtEdge ? 0 : 2,
			option.strBottom);
	}
	else
	{
		HsDrawPositionLabels(dc, data, nStart, nEnd, option.pDateStyle, rcLabel, option.bLabelAtEdge ? 0 : 2,
			option.strBottom);
	}
	dc.SetBrush(*wxTRANSPARENT_BRUSH);
	dc.SetPen(penFrame);
	dc.DrawRectangle(rect);

	if (rcPlot.width <= 0 || rcPlot.height <= 0)
	{
		return layout;
	}

	// グリッドと凡例===============================================================================
	// グリッド
	dc.SetClippingRegion(rcPlot);
	dc.SetPen(penGrid);
	DrawVerticalGrid(dc, data, cfg[HS_CHART_X], rcPlot, layout.map);
	// 距離に比例した配置は帯が重なるので、系列ごとの横の線を引かない
	const bool	bOverlap	= option.pOverlay && option.pOverlay->axis.bUse;
	for (int i = 1; i < cfg.GetSize() && !bOverlap; ++i)
	{
		const CHsLineChartCfg&	series	= cfg[i];
		if (!HasChannel(data, series))
		{
			continue;
		}
		const wxRect	rcBand	= BandRect(rcPlot, series);
		dc.SetPen(penGrid);
		if (HasRange(series))
		{
			DrawHorizontalGrid(dc, series, rcBand, CPlotYMap(rcBand, rcPlot, series.m_dFrom, series.m_dTo));
		}
		dc.SetPen(penFrame);
		dc.DrawLine(rcBand.x, rcBand.y, rcBand.x + rcBand.width, rcBand.y);
	}
	DrawLegends(dc, data, cfg, rcPlot);
	dc.DestroyClippingRegion();

	dc.SetPen(penFrame);
	dc.DrawRectangle(rcPlot);

	// 曲線=========================================================================================
	// 点の多い系列を、まとめて間引く---------------------------------------------------------------
	const int				nColumns	= ColumnCount(layout.map, nSteps);
	wxVector<HsDecimateJob>	jobs;
	for (int i = 1; i < cfg.GetSize(); ++i)
	{
		if (IsVisible(data, cfg, i, rcPlot)
			&& !IsFullDraw(data, cfg[i].m_nChannel, layout.map, option.bDelay))
		{
			HsDecimateJob	job;
			job.nCh		= cfg[i].m_nChannel;
			job.nShift	= cfg[i].m_nShift;
			jobs.push_back(job);
		}
	}
	wxVector<HsPlotColumn>	columns(jobs.size() * static_cast<size_t>(nColumns));
	for (size_t i = 0; i < jobs.size(); ++i)
	{
		jobs[i].pOut = &columns[i * static_cast<size_t>(nColumns)];
	}
	if (!jobs.empty())
	{
		HsDecimateChannels(data, &jobs[0], static_cast<int>(jobs.size()), nStart, std::min(nEnd, nSteps - 1) + 1,
			nColumns, option.pLimit, option.bDelay);
	}
	// 系列ごとに描く-------------------------------------------------------------------------------
	size_t	nJob	= 0;
	for (int i = 1; i < cfg.GetSize(); ++i)
	{
		if (!IsVisible(data, cfg, i, rcPlot))
		{
			continue;
		}
		const CHsLineChartCfg&	series	= cfg[i];
		const wxRect			rcBand	= BandRect(rcPlot, series);
		const wxRect			rcClip	= cfg.m_bClip ? rcBand.Intersect(rcPlot) : rcPlot;
		const CPlotYMap	mapY(rcBand, rcPlot, series.m_dFrom, series.m_dTo);
		dc.SetClippingRegion(rcClip);
		dc.SetPen(wxPen(HsToColour(series.m_dwColor), DmmToDot(series.m_nLineWidth, nDpi)));
		const CHsPlatformSharpLines	sharp(dc);
		const int	nCh		= series.m_nChannel;
		if (!IsFullDraw(data, nCh, layout.map, option.bDelay))
		{
			const HsDecimateJob&	job	= jobs[nJob++];
			if (job.bOk)
			{
				DrawColumns(dc, layout.map, mapY, job.pOut, nColumns);
			}
		}
		else if (data.IsCommonAxisChannel(nCh))
		{
			DrawAllPoints(dc, data, nCh, layout.map, mapY, option, series.m_nShift);
		}
		else
		{
			DrawRows(dc, data, nCh, layout.map, mapY, option, series.m_nShift);
		}
		dc.DestroyClippingRegion();
	}
	// P波・S波の線と距離の目盛り===================================================================
	if (option.pOverlay)
	{
		const int	nWidth	= DmmToDot(2, nDpi);
		dc.SetClippingRegion(rcPlot);
		DrawTravelMarks(dc, data, cfg, option.pOverlay->aMark, rcPlot, layout.map, nWidth);
		if (option.pOverlay->axis.bUse)
		{
			DrawDistanceAxis(dc, data, option.pOverlay->axis, rcPlot, layout.map, nWidth,
				HsToColour(cfg.m_dwColorText), option.pOverlay->bAligned ? &option.pOverlay->dRefPos : nullptr);
		}
		dc.DestroyClippingRegion();
	}
	return layout;
}
