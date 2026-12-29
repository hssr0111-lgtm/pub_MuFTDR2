#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ・計算）
//	ファイル名	:	HsDispLimit.h
//	目的		:	グラフの表示制限(旧 CDispLimitCfg)と .gdl の読み書き。
//					指定したチャンネルが条件に当たる位置は、どの系列も描かない
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include "lib/HsMeas/HsDataMF.h"
#include "lib/base/HsString.h"

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsDispLimitクラスの宣言、グラフの表示制限の条件と .gdl の読み書き
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsDispLimit
{
public:
	bool		m_bEnable		= false;	// 保存しない
	CHsString	m_strTag;					// 評価するチャンネルのタグ
	int			m_nItem			= 0;		// 評価するチャンネル番号
	//	0: 値 = 閾値  1: 値 >= 閾値  2: 値 > 閾値  3: 値 < 閾値  4: 3と同じ(旧版のまま)
	int			m_nCond			= 3;
	double		m_dThreshold	= 0.0;	// 閾値

	bool		IsLimit(double dValue) const;		// 無効にしている場合は false
	//	描画で使うチャンネル。無効、またはタグが見つからなければ -1
	int			FindChannel(const CHsDataMF& data) const;
	//	nCh は FindChannel の戻値。評価する値が有効で、条件に当たれば true
	bool		IsLimited(const CHsDataMF& data, int nCh, int64_t nPos, bool bCorrect = true) const;

	bool		Load(const char* pszUtf8Path, const CHsDataMF& data);	// .gdl の読込み
	// .gdl の保存
	bool		Save(const char* pszUtf8Path, const CHsDataMF& data);	// 旧版と同じく m_nItem が変わる
};
