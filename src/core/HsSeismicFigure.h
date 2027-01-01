#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ・計算）
//	ファイル名	:	HsSeismicFigure.h
//	目的		:	地震波形の図(波形、震度、2つのスペクトル)を、詳細グラフの描画先に描く
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "core/HsSeismicWave.h"
#include "lib/HsGraph/HsExtGraph.h"

//---------------------------------------------------------------------------------------------------------------------
//	目的:	図に書く文字のうち、計算の結果にないもの
//---------------------------------------------------------------------------------------------------------------------
struct HsSeismicCaption
{
	CHsString	strStart;		// 時間軸の左端(result.dAxisStart)の日時
	CHsString	strZero;		// P波からの秒の軸で 0 になる日時(P波が分からなければ左端)。空なら strStart
	double		dStartOfMinute	= 0.0;	// 左端の日時の秒(0 以上 60 未満)。時刻の横軸に使う
	int			nStartMinute	= 0;	// 左端の日時の0時からの分(0～1439)
	EHsWaveAxis	eAxis			= EHsWaveAxis::Elapsed;	// 時間軸の目盛の種類
	double		dSmoothHz		= 0.4;	// フーリエスペクトルの平滑化の幅 [Hz]。0 はなし
};

inline constexpr int	HS_SEISMIC_PAGE_WIDTH	= 29700;	// 図の大きさ(A4 横)。0.01mm
inline constexpr int	HS_SEISMIC_PAGE_HEIGHT	= 21000;

//	図を描く。背景は塗らない。座標は用紙の左上が原点の画素。用紙の画素数は、A4 横の縦横比にして渡す
void	HsDrawSeismicFigure(IHsExtGraphCanvas& canvas, int nPageWidth, int nPageHeight, const HsWaveStation& station,
			const HsWaveResult& result, const HsSeismicCaption& caption, const char* pszFace);
