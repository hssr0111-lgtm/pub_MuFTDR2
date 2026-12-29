//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsLineChartCfg.cpp
//	目的		:	折れ線グラフの表示設定と、軸の範囲の計算
//	作成		:	2026/12/22	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "lib/HsMeas/HsLineChartCfg.h"

#include <cmath>

#include "lib/HsMeas/HsValueText.h"

namespace
{
	constexpr int	DEFAULT_DISP_SERIES	= 4;	// 初期状態で表示する系列の数
	constexpr int	COLORS				= 8;	// 系列の既定色の数
	// 系列の既定色 (0xRRGGBB)。系列の順に繰り返して使う
	constexpr uint32_t	COLOR_TABLE[COLORS]	=
	{
		0xFF0000, 0x008000, 0x0000FF, 0xFF00FF, 0x800000, 0x808000, 0x800080, 0xFF8000,
	};

	constexpr int	CALC_LIMIT	= 1000000;	// 旧版で終わらない入力を打ち切る回数

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Pow10
	// [機能]	10の nExp 乗を求める。VC6の pow(double, int) と同じく、掛け算の繰返しで求める
	// [引数]	nExp	: 指数。負でもよい
	// [戻値]	10の nExp 乗
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double Pow10(int nExp)
	{
		// 指数の絶対値。INT_MIN でもあふれないように符号なしで反転する
		unsigned int	n		= nExp >= 0 ? static_cast<unsigned int>(nExp) : 0u - static_cast<unsigned int>(nExp);
		double			dBase	= 10.0;
		double			dResult	= 1.0;
		// 指数を下位ビットから調べ、底を2乗しながら掛ける------------------------------------------
		for (;; dBase *= dBase)
		{
			if (n & 1)
			{
				dResult *= dBase;
			}
			if ((n >>= 1) == 0)
			{
				break;
			}
		}
		return nExp < 0 ? 1.0 / dResult : dResult;
	}

}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsLineChartCfgArray::CHsLineChartCfgArray
// [機能]	X軸と全系列の設定を作り、既定値を入れる
// [引数]	なし
// [戻値]	なし
// [備考]	配列を確保できなければ何もしない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsLineChartCfgArray::CHsLineChartCfgArray()
{
	SetSize(HS_CHART_SERIES + 1);
	if (GetSize() != HS_CHART_SERIES + 1)
	{
		return;
	}
	// X軸はパーセント表示の 0 ～ 100---------------------------------------------------------------
	CHsLineChartCfg&	cfgX	= (*this)[HS_CHART_X];
	cfgX.m_nChannel	= HS_TIME_MODE_PERCENT;
	cfgX.m_dFrom	= 0.0;
	cfgX.m_dTo		= 100.0;
	// 系列は番号順のチャンネル。先頭の DEFAULT_DISP_SERIES 個だけ表示する--------------------------
	for (int i = 1; i <= HS_CHART_SERIES; ++i)
	{
		CHsLineChartCfg&	cfg	= (*this)[i];
		cfg.m_nChannel	= i - 1;
		cfg.m_dwColor	= COLOR_TABLE[(i - 1) % COLORS];
		cfg.m_bDisp		= i <= DEFAULT_DISP_SERIES;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsLineChartCfgArray::AssignChannels
// [機能]	データの読込後に、系列のチャンネルと軸の範囲を決める
// [引数]	data	: 読み込んだデータ
// [戻値]	なし
// [備考]	タグの一致するチャンネルを探し、m_bLockScale でなければ軸を初期化する。
//			対応するチャンネルがない系列は番号を保つ(範囲外の番号は描画されない)
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsLineChartCfgArray::AssignChannels(const CHsDataMF& data)
{
	if (GetSize() <= HS_CHART_SERIES)
	{
		return;
	}
	// 系列のチャンネルと軸=========================================================================
	for (int i = 1; i <= HS_CHART_SERIES; ++i)
	{
		CHsLineChartCfg&	cfg		= (*this)[i];
		// タグが一致すれば、そのチャンネルに付け替える
		const int			nFound	= data.Tag2Index(cfg.m_strTag);
		if (nFound >= 0)
		{
			cfg.m_nChannel	= nFound;
			cfg.m_nData		= 0;
		}
		if (cfg.m_nChannel < 0 || cfg.m_nChannel >= data.GetChannels())
		{
			continue;
		}
		// 軸は有効範囲ではなく、チャンネルの下限と上限に合わせる-----------------------------------
		const CHsScaleData&	channel	= data.GetChannel(cfg.m_nChannel);
		if (!m_bLockScale)
		{
			cfg.m_dFrom	= channel.GetZero();
			cfg.m_dTo	= channel.GetFull();
			cfg.m_dTick	= cfg.m_dTo - cfg.m_dFrom;
		}
		cfg.m_nDigit = channel.GetDigit();
	}

	// X軸==========================================================================================
	CHsLineChartCfg&	cfgX	= (*this)[HS_CHART_X];
	// データの最後の時間
	const double		dMax	= data.GetTime(cfgX.m_nChannel, data.GetSteps());
	if (!m_bLockScale)
	{
		cfgX.m_dFrom	= 0.0;
		cfgX.m_dTo		= dMax;
		cfgX.m_dTick	= dMax;
	}
	// 利用者の範囲がデータより長いときは、幅を保って末尾に寄せる
	else if (cfgX.m_dTo > dMax)
	{
		const double	dRange	= cfgX.m_dTo - cfgX.m_dFrom;
		cfgX.m_dTo		= dMax;
		cfgX.m_dFrom	= std::max(0.0, dMax - dRange);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsLineChartCfgArray::LoadConfig
// [機能]	旧版の .cfg の内容を設定に読み込む
// [引数]	profile	: 読み込んだ設定ファイル
//			data	: 対象のデータ
// [戻値]	なし
// [備考]	ファイルにない項目や系列は変えない(凡例の表示内容だけは 0 に戻す)。
//			データの番号は0だけが有効。タグが見つからない系列の番号は -1 になる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsLineChartCfgArray::LoadConfig(const CHsProfile& profile, const CHsDataMF& data)
{
	if (GetSize() <= HS_CHART_SERIES)
	{
		return;
	}
	// 色と凡例=====================================================================================
	const char*	SECTION	= "Graph";
	profile.GetCol(SECTION, "BG Color", m_dwColorBG);
	profile.GetCol(SECTION, "Text Color", m_dwColorText);
	profile.GetCol(SECTION, "Grid Color", m_dwColorGrid);
	profile.GetCol(SECTION, "ReadLine Color", m_dwColorReadLine);
	m_nLegendMode = 0;
	profile.Get(SECTION, "Disp Item Mode", m_nLegendMode);

	// X軸の設定====================================================================================
	CHsString	str;
	profile.Get(SECTION, "X Axis", str);
	if (!str.IsEmpty())
	{
		CHsLineChartCfg&	cfgX	= (*this)[HS_CHART_X];
		// 項目はタブ区切りで、単位、下限、上限、目盛りの順
		cfgX.m_nChannel	= str.GetField('\t', 1).Int();
		cfgX.m_dFrom	= str.GetField('\t', 2).Double();
		cfgX.m_dTo		= str.GetField('\t', 3).Double();
		cfgX.m_dTick	= str.GetField('\t', 4).Double();
	}

	// 系列の設定===================================================================================
	for (int i = 1; i <= HS_CHART_SERIES; ++i)
	{
		CHsLineChartCfg&	cfg	= (*this)[i];
		str.Empty();
		profile.GetKN(SECTION, "CH", i, str);
		const int	nFields	= str.GetFieldCount('\t');
		// 項目が 8 個以上ある行だけを読む----------------------------------------------------------
		if (nFields > 7)
		{
			CHsString	strTag	= str.GetField('\t', 1);
			cfg.m_nChannel	= -1;
			cfg.m_nData		= -1;
			// タグの項目は「$番号$タグ名」の形もある
			int	nData		= -1;	// $番号$ がなければ指定なし
			if (strTag.Find('$') == 0)
			{
				nData	= strTag.GetField('$', 1).Int();
				strTag	= strTag.GetField('$', 2);
			}
			else
			{
				nData	= 0;
			}
			// データの番号が 0 のときだけ、タグでチャンネルを探す----------------------------------
			cfg.m_strTag = strTag;
			const int	nFound	= nData == 0 ? data.Tag2Index(strTag) : -1;
			if (nFound >= 0)
			{
				cfg.m_nData		= 0;
				cfg.m_nChannel	= nFound;
			}
			if (cfg.m_strTag.IsEmpty())
			{
				continue;
			}
			if (cfg.m_nData >= 0)
			{
				cfg.m_nDigit = data.GetChannel(cfg.m_nChannel).GetDigit();
			}
			// 軸の範囲、表示位置と高さ、色---------------------------------------------------------
			cfg.m_dFrom		= str.GetField('\t', 2).Double();
			cfg.m_dTo		= str.GetField('\t', 3).Double();
			cfg.m_dTick		= str.GetField('\t', 4).Double();
			// 旧版の型は WORD
			cfg.m_nDispST	= static_cast<uint16_t>(str.GetField('\t', 5).Int());
			cfg.m_nDispRNG	= static_cast<uint16_t>(str.GetField('\t', 6).Int());
			// 色は「赤:緑:青」
			const CHsString	strColor	= str.GetField('\t', 7);
			cfg.m_dwColor	= (static_cast<uint32_t>(strColor.GetField(':', 0).Int() & 0xFF) << 16)
				| (static_cast<uint32_t>(strColor.GetField(':', 1).Int() & 0xFF) << 8)
				| static_cast<uint32_t>(strColor.GetField(':', 2).Int() & 0xFF);
		}
		// 項目があれば、表示の有無と線の太さ-------------------------------------------------------
		if (nFields > 8)
		{
			cfg.m_bDisp = str.GetField('\t', 8).Int() > 0;
		}
		if (nFields > 9)
		{
			cfg.m_nLineWidth = std::max(str.GetField('\t', 9).Int(), 1);
		}
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsLineChartCfgArray::SaveConfig
// [機能]	設定を旧版の .cfg の形式で設定ファイルに書き込む
// [引数]	profile	: 書き込み先の設定ファイル
//			data	: 対象のデータ
// [戻値]	なし
// [備考]	ファイルへの保存はしない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsLineChartCfgArray::SaveConfig(CHsProfile& profile, const CHsDataMF& data) const
{
	if (GetSize() <= HS_CHART_SERIES)
	{
		return;
	}
	// 色と凡例=====================================================================================
	const char*	SECTION	= "Graph";
	profile.SetCol(SECTION, "BG Color", m_dwColorBG);
	profile.SetCol(SECTION, "Text Color", m_dwColorText);
	profile.SetCol(SECTION, "Grid Color", m_dwColorGrid);
	profile.SetCol(SECTION, "ReadLine Color", m_dwColorReadLine);
	profile.Set(SECTION, "Disp Item Mode", m_nLegendMode);

	// X軸の設定====================================================================================
	const CHsLineChartCfg&	cfgX	= (*this)[HS_CHART_X];
	CHsString				str;
	str.Format("#\t%d\t%s\t%s\t%s", cfgX.m_nChannel, HsFormatG(cfgX.m_dFrom).GetData(), HsFormatG(cfgX.m_dTo).GetData(),
		HsFormatG(cfgX.m_dTick).GetData());
	profile.Set(SECTION, "X Axis", str.GetData());

	// 系列の設定===================================================================================
	for (int i = 1; i <= HS_CHART_SERIES; ++i)
	{
		const CHsLineChartCfg&	cfg	= (*this)[i];
		// チャンネルが有効ならそのタグ。無効なら読み込んだときのタグを残す
		const bool		bValid	= cfg.m_nChannel >= 0 && cfg.m_nChannel < data.GetChannels();
		const CHsString	strTag	= bValid ? data.GetChannel(cfg.m_nChannel).GetTagName() : cfg.m_strTag;
		// タグ、下限、上限、目盛り、表示位置、高さ、色、表示の有無、線の太さの順-------------------
		str.Format("#\t$%d$%s\t%s\t%s\t%s\t%d\t%d\t%d:%d:%d\t%d\t%d", bValid ? 0 : cfg.m_nData, strTag.GetData(),
			HsFormatG(cfg.m_dFrom).GetData(), HsFormatG(cfg.m_dTo).GetData(), HsFormatG(cfg.m_dTick).GetData(),
			cfg.m_nDispST, cfg.m_nDispRNG,
			static_cast<int>((cfg.m_dwColor >> 16) & 0xFF), static_cast<int>((cfg.m_dwColor >> 8) & 0xFF),
			static_cast<int>(cfg.m_dwColor & 0xFF), cfg.m_bDisp ? 1 : 0, cfg.m_nLineWidth);
		profile.SetKN(SECTION, "CH", i, str.GetData());
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsLineChartCfgArray::LoadFile
// [機能]	設定ファイルを読み込んで、設定に反映する
// [引数]	pszUtf8Path	: ファイル名(UTF-8)
//			data		: 対象のデータ
// [戻値]	true:成功、false:読込失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsLineChartCfgArray::LoadFile(const char* pszUtf8Path, const CHsDataMF& data)
{
	CHsProfile	profile;
	if (!profile.Load(pszUtf8Path))
	{
		return false;
	}
	LoadConfig(profile, data);
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsLineChartCfgArray::SaveFile
// [機能]	設定を設定ファイルに保存する
// [引数]	pszUtf8Path	: ファイル名(UTF-8)
//			data		: 対象のデータ
// [戻値]	true:成功、false:読込または保存の失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsLineChartCfgArray::SaveFile(const char* pszUtf8Path, const CHsDataMF& data) const
{
	// 旧版と同じく、既存のファイルの他の内容は残す
	CHsProfile	profile;
	if (!profile.Load(pszUtf8Path))
	{
		return false;
	}
	SaveConfig(profile, data);
	return profile.Save();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsLineChartCfgArray::CalcAutoRange
// [機能]	データの最小、最大から軸の範囲を求める(旧版の式)
// [引数]	dMin	: データの最小値
//			dMax	: データの最大値
//			dFrom	: 軸の下限の入出力
//			dTo		: 軸の上限の入出力
// [戻値]	true:下限か上限を変えた、false:最小値と最大値が使えない
// [備考]	求められない側は変えない。下限は、最小値が負のときに最小値より上になることがある
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsLineChartCfgArray::CalcAutoRange(double dMin, double dMax, double& dFrom, double& dTo)
{
	constexpr double	RATIO	= 0.8;
	if (!std::isfinite(dMin) || !std::isfinite(dMax) || dMin > dMax)
	{
		return false;
	}
	// 上限。有効数字2桁に切り上げる================================================================
	// RATIO の分だけ、最大値より外側、最小値より内側を目安にする
	double			dUpper	= dMax + (dMax - dMin) * (1.0 - RATIO) / 2.0;
	double			dLower	= dMin + (dMax - dMin) * (1.0 - RATIO) / 2.0;
	// 指数表記の仮数部と指数部から、2桁の整数と 10 の指数を作る
	const CHsString	str		= HsFormatE(dUpper, 1, true);
	int				nValue	= HsValueToInt(str.GetField('E', 0).Double() * 10.0);
	int				nExp	= str.GetField('E', 1).Int() - 1;
	bool			bResult	= false;

	// 上限の RATIO 倍が最大値を超えるまで、1ずつ増やす---------------------------------------------
	dUpper = nValue * Pow10(nExp);
	int	nCount	= 0;
	for (; nCount < CALC_LIMIT && dUpper * RATIO <= dMax; ++nCount)
	{
		++nValue;
		dUpper = nValue * Pow10(nExp);
	}
	if (nCount < CALC_LIMIT && std::isfinite(dUpper))
	{
		dTo		= dUpper;
		bResult	= true;
	}

	// 下限。上限と同じ指数で表し、2桁以内にする====================================================
	nValue = HsValueToInt(dLower / Pow10(nExp));
	while (nValue > 99)
	{
		nValue /= 10;
		++nExp;
	}
	dLower = nValue * Pow10(nExp);
	// 下限が条件に合うまで、1ずつ減らす------------------------------------------------------------
	// 旧版の条件だけでは、最小値が負のとき下限が最小値より上になることがある
	for (nCount = 0; nCount < CALC_LIMIT && (dLower > dMin || dLower >= dMin * RATIO); ++nCount)
	{
		nValue = static_cast<int>(static_cast<uint32_t>(nValue) - 1u);
		dLower = nValue * Pow10(nExp);
	}
	if (nCount < CALC_LIMIT && std::isfinite(dLower))
	{
		dFrom	= dLower;
		bResult	= true;
	}
	else
	{
		dFrom	= dMin;		// 打ち切ったときも、下限は最小値を超えない
		bResult	= true;
	}
	return bResult;
}
