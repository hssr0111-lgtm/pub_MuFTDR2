#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（文書）
//	ファイル名	:	AnalysisState.h
//	目的		:	解析の条件と結果。旧版で文書、グラフ画面、アプリが持っていたもの。wxには依存しない。
//					データを読み直しても、統計とイベント一覧の結果のほかは残る(旧版と同じ)
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "core/HsEventList.h"
#include "core/HsFilterList.h"
#include "core/HsFilterSetting.h"
#include "core/HsHist2D.h"
#include "core/HsIntegAnal.h"
#include "core/HsSpectrum.h"
#include "core/HsStatAnal.h"
#include "lib/HsMeas/HsFormulaAnal.h"
#include "lib/base/HsString.h"

//---------------------------------------------------------------------------------------------------------------------
//	目的:	解析の条件と結果をまとめて持つ
//---------------------------------------------------------------------------------------------------------------------
struct CAnalysisState
{
	// 計算式
	CHsFormulaAnal			formula;					// 計算式
	CHsString				strFormulaPath;				// 最後に読み書きした .fcf
	bool					bRecalcAuto		= false;	// 設定の画面のOKで演算する
	bool					bRecalcLoad		= false;	// データの読込で演算する
	bool					bCalcInRange	= false;	// 表示範囲のみ演算

	// 統計
	int						nAvgOffset		= 0;		// 読み取り線間の平均の、読み取り線からのずれ
	int						nAvgRange		= 1;		// 平均する範囲
	int						nAvgStep		= 1;		// 平均の刻み
	bool					bAlternate		= false;	// 読み取り線間統計処理を交互に
	int						nClipOffset		= 0;		// データクリップの前回の値
	int						nClipRange		= 0;		// 0 で最後まで
	int						nClipStep		= 1;		// データクリップの刻み
	CHsStatResult			stat;						// 統計の結果
	bool					bShowSelected	= false;	// 統計データ選択表示
	int						nCopyTypes		= 4;		// 統計データ全コピー
	int						nCopySkip		= 500;		// 全コピーで飛ばす間隔
	CHsCalcRangeInfo		multi;						// 複数区間解析

	// 積算。integ は bIntegCalculated でなくても、前に表示した内容のまま残る
	CHsIntegralDataArray	idc;							// 積算の条件
	CHsIntegResult			integ;							// 積算の結果
	bool					bIntegCalculated	= false;	// true:積算の結果が有効

	// フィルター
	HsFilterSetting			filter;						// フィルターの画面の前回の値
	CHsFilterCondArray		filterList;					// フィルター設定。上から順にかける条件
	CHsString				strFilterPath;				// 最後に読み書きした .flc
	bool					bFilterAuto		= false;	// 設定の画面のOKでかける
	bool					bFilterLoad		= false;	// データの読込でかける

	// イベント一覧
	HsEventCond				eventCond;					// 条件
	CHsEventResult			event;						// 結果

	// スペクトル
	HsSpectrumSetting		spectrum;					// 画面の条件
	int						nSpectrumList	= 0;		// 線の一覧の幅 [DIP]。0 は既定

	// 2次元頻度
	HsHist2DAxis			histX;	// 2次元頻度の横軸
	HsHist2DAxis			histY;	// 2次元頻度の縦軸
	CHsHist2DResult			hist;	// 2次元頻度の結果
};
