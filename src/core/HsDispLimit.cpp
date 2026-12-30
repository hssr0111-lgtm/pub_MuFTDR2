//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ・計算）
//	ファイル名	:	HsDispLimit.cpp
//	目的		:	グラフの表示制限と .gdl の読み書き
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "core/HsDispLimit.h"

#include "lib/HsMisc/HsProfile.h"

namespace
{
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	.gdl のセクション名とキー名
	//-----------------------------------------------------------------------------------------------------------------
	const char	SECTION[]		= "Disp Graph Limit";
	const char	KEY_TAG[]		= "Tag";
	const char	KEY_ITEM[]		= "Item";
	const char	KEY_COND[]		= "Condition";
	const char	KEY_THRESHOLD[]	= "Threshold";
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDispLimit::IsLimit
// [機能]	値が制限の条件に当たるかを調べる
// [引数]	dValue	: 値
// [戻値]	true:当たる。無効にしている場合は false
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsDispLimit::IsLimit(double dValue) const
{
	if (!m_bEnable)
	{
		return false;
	}
	switch (m_nCond)
	{
	case 0:		return m_dThreshold == dValue;
	case 1:		return m_dThreshold <= dValue;
	case 2:		return m_dThreshold < dValue;
	case 3:		return m_dThreshold > dValue;
	case 4:		return m_dThreshold >= dValue;
	}
	return false;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDispLimit::FindChannel
// [機能]	描画で評価するチャンネルを探す
// [引数]	data	: 対象のデータ
// [戻値]	チャンネル番号。無効、またはタグが見つからなければ -1
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CHsDispLimit::FindChannel(const CHsDataMF& data) const
{
	return m_bEnable ? data.Tag2Index(m_strTag) : -1;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDispLimit::IsLimited
// [機能]	指定の位置が表示制限に当たるかを調べる
// [引数]	data		: 対象のデータ
//			nCh			: FindChannel の戻値
//			nPos		: 位置
//			bCorrect	: true:遅れの補正をする
// [戻値]	true:評価する値が有効で、条件に当たる
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsDispLimit::IsLimited(const CHsDataMF& data, int nCh, int64_t nPos, bool bCorrect) const
{
	double	dValue	= 0.0;
	return nCh >= 0 && nCh < data.GetChannels() && data.GetData(nCh, nPos, dValue, bCorrect) && IsLimit(dValue);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDispLimit::Load
// [機能]	表示制限の設定(.gdl)を読み込む
// [引数]	pszUtf8Path	: ファイル名(UTF-8)
//			data		: タグから番号を引くデータ
// [戻値]	true:ファイルの読込みに成功
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsDispLimit::Load(const char* pszUtf8Path, const CHsDataMF& data)
{
	CHsProfile	prf;
	const bool	bResult	= prf.Load(pszUtf8Path);
	// タグで探し、見つからなければ番号を読む-------------------------------------------------------
	m_nItem = -1;
	prf.GetSN(SECTION, KEY_TAG, 1, m_strTag);
	if (!m_strTag.IsEmpty())
	{
		m_nItem = data.Tag2Index(m_strTag);
	}
	if (m_nItem < 0)
	{
		prf.GetSN(SECTION, KEY_ITEM, 1, m_nItem);
	}
	prf.GetSN(SECTION, KEY_COND, 1, m_nCond);
	prf.GetSN(SECTION, KEY_THRESHOLD, 1, m_dThreshold);
	return bResult;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDispLimit::Save
// [機能]	表示制限の設定(.gdl)を保存する
// [引数]	pszUtf8Path	: ファイル名(UTF-8)
//			data		: タグから番号を引くデータ
// [戻値]	true:成功
// [備考]	旧版と同じく m_nItem が変わる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsDispLimit::Save(const char* pszUtf8Path, const CHsDataMF& data)
{
	CHsProfile	prf;
	if (!prf.Load(pszUtf8Path))
	{
		return false;
	}
	m_nItem = -1;
	prf.SetSN(SECTION, KEY_TAG, 1, m_strTag);
	if (!m_strTag.IsEmpty())
	{
		m_nItem = data.Tag2Index(m_strTag);
	}
	// 旧版が番号を書くのは、タグで見つからないときだけ
	if (m_nItem < 0)
	{
		prf.SetSN(SECTION, KEY_ITEM, 1, m_nItem);
	}
	prf.SetSN(SECTION, KEY_COND, 1, m_nCond);
	prf.SetSN(SECTION, KEY_THRESHOLD, 1, m_dThreshold);
	return prf.Save();
}
