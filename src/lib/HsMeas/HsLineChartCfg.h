#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsLineChartCfg.h
//	目的		:	折れ線グラフの表示設定と、軸の範囲の計算
//	作成		:	2026/12/22	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include "lib/HsMeas/HsDataMF.h"
#include "lib/HsMisc/HsProfile.h"
#include "lib/base/HsArray.h"
#include "lib/base/HsString.h"

inline constexpr int	HS_CHART_SERIES		= 60;		// 系列の数
inline constexpr int	HS_CHART_X			= 0;		// X軸の位置。系列は 1 ～ HS_CHART_SERIES

//---------------------------------------------------------------------------------------------------------------------
//	目的:	凡例の表示内容
//---------------------------------------------------------------------------------------------------------------------
inline constexpr int	HS_LEGEND_NAME			= 0;	// データ名
inline constexpr int	HS_LEGEND_NAME_TAG		= 1;	// データ名(タグ名)
inline constexpr int	HS_LEGEND_TAG			= 2;	// タグ名
inline constexpr int	HS_LEGEND_TAG_NAME		= 3;	// タグ名(データ名)

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsLineChartCfgクラスの宣言、1系列(またはX軸)の設定
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsLineChartCfg
{
public:
	bool		m_bDisp			= true;		// true:系列を表示する
	int			m_nChannel		= 0;		// X軸では時間の単位 (HS_TIME_MODE_xxx か HS_TMD_TIME_xxx)
	CHsString	m_strTag;					// 空でなければ、読込時にタグでチャンネルを探す
	int			m_nData			= 0;		// 旧版のデータ番号。設定ファイルのタグが見つからなければ -1
	double		m_dFrom			= -100.0;	// 軸の下限
	double		m_dTo			= 100.0;	// 軸の上限
	double		m_dTick			= 100.0;	// 目盛りの間隔
	int			m_nDispST		= 0;		// 表示位置 (%)
	int			m_nDispRNG		= 100;		// 表示高さ (%)
	double		m_dDispST		= -1.0;		// 細かい表示位置 (%)。両方が 0 以上なら描画で使う。ファイルに書かない
	double		m_dDispRNG		= -1.0;		// 細かい表示高さ (%)
	int64_t		m_nShift		= 0;		// 画面の位置 p に描くのは、位置 p + m_nShift の値。ファイルに書かない
	uint32_t	m_dwColor		= 0xFFFFFF;	// 0xRRGGBB
	int			m_nLineWidth	= 1;		// 0.1mm単位
	int			m_nDigit		= 1;		// 凡例の小数点桁。負は指定なし

	//	軸の範囲と目盛りの間隔を、データの最小、最大に合うきりのよい値にする
	bool		FitRange(double dMin, double dMax, int nDigit);
	//	軸の範囲、目盛りの間隔、桁を、チャンネルの 0% と 100% の値から決める
	void		SetChannelRange(const CHsScaleData& channel);
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsLineChartCfgArrayクラスの宣言、グラフ全体の表示設定
// [備考]	[0] がX軸、[1] ～ [HS_CHART_SERIES] が系列
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsLineChartCfgArray : public CHsArray<CHsLineChartCfg>
{
public:
	// X軸と全系列を既定値で作る
	CHsLineChartCfgArray();

	//	データの読込後に呼ぶ。タグの一致するチャンネルを探し、m_bLockScale でなければ軸を初期化する。
	//	対応するチャンネルがない系列は番号を保つ(範囲外の番号は描画されない)
	void		AssignChannels(const CHsDataMF& data);
	//	旧版の .cfg の読み書き。ファイルにない項目や系列は変えない。
	//	データの番号は0だけが有効。タグが見つからない系列の番号は -1 になる
	void		LoadConfig(const CHsProfile& profile, const CHsDataMF& data);
	void		SaveConfig(CHsProfile& profile, const CHsDataMF& data) const;
	bool		LoadFile(const char* pszUtf8Path, const CHsDataMF& data);
	bool		SaveFile(const char* pszUtf8Path, const CHsDataMF& data) const;

	//	データの最小、最大から、きりのよい軸の範囲と目盛りの間隔を求める。
	//	値が使えなければ false を返し、格納先は変えない
	static bool	CalcAutoRange(double dMin, double dMax, double& dFrom, double& dTo, double& dTick, double dMinTick = 0.0);

	uint32_t	m_dwColorBG			= 0xFFFFFF;			// 背景の色 0xRRGGBB
	uint32_t	m_dwColorText		= 0x000000;			// 文字の色 0xRRGGBB
	uint32_t	m_dwColorGrid		= 0xC0C0C0;			// 目盛り線の色 0xRRGGBB
	uint32_t	m_dwColorReadLine	= 0x00FF00;			// 読み取り線の色 0xRRGGBB
	int			m_nLegendMode		= HS_LEGEND_NAME;	// 凡例の表示内容 (HS_LEGEND_xxx)
	bool		m_bClip				= true;		// 系列の表示範囲で曲線を切る
	bool		m_bLockScale		= false;	// 利用者が範囲を決めた。読込時に軸を変えない
	bool		m_bLockXScale		= false;	// 「横軸固定」。設定ファイルの読込でX軸を変えない。ファイルには書かない
};
