//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ・計算）
//	ファイル名	:	HsFilterSetting.cpp
//	目的		:	フィルターの画面の設定と、値の初期値
//	作成		:	2026/12/29	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "core/HsFilterSetting.h"

#include <cmath>

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsFilterSetting::GetValue
// [機能]	今の種類の値を返す
// [引数]	data	: 対象のデータ
//			nIndex	: 0:1つ目の値、1:バンドパスの2つ目の値
// [戻値]	値。決めていなければ、対象のチャンネルの初期値
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
double HsFilterSetting::GetValue(const CHsDataMF& data, int nIndex) const
{
	const double	dValue	= aadValue[static_cast<int>(eType)][nIndex];
	return dValue > 0.0 ? dValue : HsDefaultFilterValue(eType, nIndex, HsChannelRateHz(data, nChannel));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsChannelRateHz
// [機能]	チャンネルのサンプリング周波数を求める
// [引数]	data	: データ
//			nCh		: チャンネル番号。範囲外なら共通の時間軸の周波数
// [戻値]	周波数 [Hz]
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
double HsChannelRateHz(const CHsDataMF& data, int nCh)
{
	// グループが1つ(疎な表だけのデータ)は、普通の表と同じ値にする
	if (data.GetGroupCount() <= 1 || nCh < 0 || nCh >= data.GetChannels())
	{
		return data.GetSmpRateHz();
	}
	const CHsDataGroup&	group	= data.GetGroup(data.GetChannelGroup(nCh));
	return HsSampleRateToHz(group.m_dSmpRate, group.m_nRateType);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsDefaultFilterValue
// [機能]	フィルターの値の初期値を求める
// [引数]	eType	: フィルターの種類
//			nIndex	: 0:1つ目の値、1:バンドパスの2つ目(下)の値
//			dRateHz	: サンプリング周波数 [Hz]
// [戻値]	ローパスとバンドパスの上は周波数の 1/10、ハイパスとバンドパスの下は 1/100 を、
//			1、2、5 に10の累乗を掛けた値に切り下げたもの。乗数と除数は 1
// [備考]	周波数が使えないときは 1
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
double HsDefaultFilterValue(EHsFilterType eType, int nIndex, double dRateHz)
{
	const bool	bUpper	= eType == EHsFilterType::LowPass || (eType == EHsFilterType::BandPass && nIndex == 0);
	const bool	bLower	= eType == EHsFilterType::HighPass || (eType == EHsFilterType::BandPass && nIndex == 1);
	if ((!bUpper && !bLower) || !std::isfinite(dRateHz) || !(dRateHz > 0.0))
	{
		return 1.0;
	}
	// 仮数を 1、2、5 に切り下げる。100Hz の 1/10 のような値が、丸め誤差で1段下がらないようにする
	const double	dRough	= dRateHz / (bUpper ? 10.0 : 100.0) * (1.0 + 1.0e-6);
	const int		nExp	= static_cast<int>(std::floor(std::log10(dRough)));
	const double	dPower	= std::pow(10.0, std::abs(nExp));
	const double	dDigit	= nExp < 0 ? dRough * dPower : dRough / dPower;
	const double	dBase	= dDigit >= 5.0 ? 5.0 : (dDigit >= 2.0 ? 2.0 : 1.0);
	return nExp < 0 ? dBase / dPower : dBase * dPower;
}
