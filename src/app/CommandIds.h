#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	CommandIds.h
//	目的		:	メニューとツールバーのコマンドのIDと、履歴の項目のIDの計算
//	作成		:	2026/12/25	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <wx/defs.h>

#include "AppSettings.h"

//---------------------------------------------------------------------------------------------------------------------
//	目的:	メニューのID
//			wxWidgets の標準のIDにないコマンドの番号
//---------------------------------------------------------------------------------------------------------------------
enum
{
	ID_FILE_REOPEN		= wxID_HIGHEST + 100,	// 再度開く
	ID_COPY_ALL,								// 全コピー
	ID_INCLUDE_FIXED,							// コピーに行列名を含む
	ID_LINE_ADD,								// 読み取り線の追加
	ID_LINE_ADD_MULTI,							// 読み取り線を等間隔で追加
	ID_LINE_JUMP_SETUP,							// 読み取り線移動設定
	ID_LINE_JUMP_LEFT,							// 移動先の位置:先頭
	ID_LINE_JUMP_CENTER,						// 移動先の位置:中央
	ID_LINE_JUMP_RIGHT,							// 移動先の位置:後端
	ID_LINE_PREV,								// 前の読み取り線へ移動
	ID_LINE_NEXT,								// 次の読み取り線へ移動
	ID_LINE_SAVE,								// 読み取り線の保存
	ID_LINE_OPEN,								// 読み取り線を開く
	ID_LINE_DELETE,								// 読み取り線の削除
	ID_LINE_DELETE_ALL,							// 読み取り線の全削除
	ID_CLIP_RANGE,								// 表示範囲をクリップ
	ID_CLIP_DATA,								// 読み取り線の位置でのデータクリップ
	ID_VIEW_INFO,								// 情報の画面
	ID_VIEW_RESULT,								// 結果の画面
	ID_VIEW_GRAPH,								// グラフの画面
	ID_VIEW_GRAPH_DUAL,							// グラフ2面の画面
	ID_VIEW_SETUP,								// グラフ表示設定
	ID_LIMIT_ENABLE,							// グラフ表示制限の有効と無効
	ID_LIMIT_SETUP,								// グラフ表示制限設定
	ID_VIEW_PREVIOUS,							// 前の表示に戻す
	ID_VIEW_ALL,								// 全域表示
	ID_VIEW_LOCK_SCALE,							// 軸スケールをホールド
	ID_VIEW_AUTOSCALE,							// オートスケール
	ID_VIEW_HORIZONTAL,							// データ横表示
	ID_DISPCH_SETUP,							// 数値表示データ設定
	ID_VIEW_IGNORE_DELAY,						// 遅れ時間を無視
	ID_VIEW_SHOW_SELECTED,						// 統計データ選択表示
	ID_COPY_STAT,								// 統計データ全コピー
	ID_STAT,									// 統計
	ID_STAT_BETWEEN,							// 読み取り線の間の統計
	ID_STAT_ALTERNATE,							// 1区間おきの統計の切替
	ID_STAT_RANGE,								// 範囲を指定した統計
	ID_FILTER,									// フィルター
	ID_FILTER_OPEN,								// フィルター設定を開く
	ID_FILTER_SETUP,							// フィルター設定の編集
	ID_FILTER_RUN,								// フィルター設定の実行
	ID_FILTER_ON_LOAD,							// 読込時の自動実行の切替
	ID_HIST2D,									// 2次元頻度
	ID_FORMULA_OPEN,							// 演算式を開く
	ID_FORMULA_SETUP,							// 演算式の設定
	ID_FORMULA_RUN,								// 演算の実行
	ID_FORMULA_RECALC,							// 読込時の再計算の切替
	ID_FORMULA_IN_RANGE,						// 範囲内だけ演算の切替
	ID_MULTI_OPEN,								// 複数区間解析の設定を開く
	ID_MULTI_EDIT,								// 複数区間解析の設定の編集
	ID_MULTI_RUN,								// 複数区間解析の実行
	ID_INTEG_OPEN,								// 特殊積算の設定を開く
	ID_INTEG_CLOSE,								// 特殊積算の設定を閉じる
	ID_INTEG_RUN,								// 特殊積算の実行
	ID_SAVE_TEXT,								// テキストで保存
	ID_SAVE_DISPLAY,							// 表示範囲を保存
	ID_SET_SAVE_RANGE,							// 現在表示範囲を保存設定
	ID_ADVANCED_EDIT,							// 拡張編集モード
	ID_BATCH_CONVERT,							// 一括変換
	ID_BATCH_PICKUP,							// 一括データ抽出
	ID_BATCH_CUT,								// 一括データ部分抽出
	ID_MARGE_FILE,								// ファイルのマージ
	ID_APPEND_FILE,								// ファイルの追加
	ID_APPEND_FILES,							// 一括ファイルの追加
	ID_DELETE_RANGE,							// 表示範囲の削除
	ID_ADD_BLANK,								// ブランクデータの追加
	ID_ADD_CHANNEL,								// データチャンネルの追加
	ID_REMOVE_NODATA,							// 欠測データ除去
	ID_AUTOLINE,								// 読み取り線の自動追加
	ID_AUTOLINE_MULTI,							// 自動追加(連続)
	ID_AUTOLINE_VALUE,							// 自動追加(指定値)
	ID_VIEW_GRAPH_EXT,							// 詳細グラフ
	ID_VIEW_GRAPH_LINE_EXT,						// 読み取り線詳細グラフ
	ID_PRINT,									// 印刷
	ID_PRINT_PREVIEW,							// 印刷プレビュー
	ID_PRINT_SETUP,								// プリンターの設定
	ID_PRINT_ALL,								// 全域印刷
	ID_COPY_PICTURE,							// 図としてコピー
	ID_FORCE_COPY,								// コピーしてから開く
	ID_SINGLE_RUNNING,							// 単一起動
	ID_VIEW_TOOLBAR,							// ツールバーの表示
	ID_VIEW_STATUSBAR,							// ステータスバーの表示
	ID_HELP_MANUAL,								// ヘルプ
	ID_PLUGIN_INFO,								// プラグイン情報
	ID_NEXT_PANE,								// F6 で2面の上下、横分割の列を移る
	ID_CHANNEL_EXT,								// チャンネルの拡張情報
	ID_EVENT_LIST,								// イベント一覧
	ID_EVENT_PREV,								// 前のイベント
	ID_EVENT_NEXT,								// 次のイベント
	ID_SPECTRUM,								// スペクトル
	ID_TEXT_CFG,								// CSV の読込設定の作成
	ID_EXT_SAVE_SVG,								// 詳細グラフを SVG で保存
	ID_VIEW_SEISMIC,							// 地震波形の画面
	ID_APPEND_BY_TIME,							// 時刻を合わせて一括追加
	ID_VIEW_GRAPH_COLUMNS,						// 地震用の横分割の画面
	ID_HISTORY_EMPTY,	// 履歴がないときの灰色の項目
	// 履歴。種類ごとに HISTORY_MAX 個
	ID_HISTORY_FIRST	= wxID_HIGHEST + 1000,									// 履歴の先頭のID
	ID_HISTORY_LAST		= ID_HISTORY_FIRST + HISTORY_COUNT * HISTORY_MAX - 1,	// 履歴の最後のID
	// 表示の言語。HS_LANG_MAX 個
	ID_LANGUAGE_FIRST	= wxID_HIGHEST + 1400,									// 先頭のID(自動)
};

//	履歴の項目のメニューIDを返す。nIndex は履歴の中の番号(0から)
inline int HsHistoryId(EHsHistory eKind, int nIndex)
{
	return ID_HISTORY_FIRST + eKind * HISTORY_MAX + nIndex;
}

//	メニューIDの履歴の種類(EHsHistory)を返す。履歴の項目でなければ -1
inline int HsHistoryKind(int nId)
{
	return nId >= ID_HISTORY_FIRST && nId <= ID_HISTORY_LAST ? (nId - ID_HISTORY_FIRST) / HISTORY_MAX : -1;
}
