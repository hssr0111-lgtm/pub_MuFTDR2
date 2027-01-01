//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsLineChartCfg.cpp
//	目的		:	折れ線グラフの表示設定と、軸の範囲の計算
//	作成		:	2026/12/22	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "lib/HsMeas/HsLineChartCfg.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <utility>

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
			cfg.SetChannelRange(channel);
		}
		else
		{
			cfg.m_nDigit = channel.GetDigit();
		}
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
			cfg.m_dDispST	= -1.0;
			cfg.m_dDispRNG	= -1.0;
			cfg.m_nShift	= 0;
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
// [機能]	データの最小、最大から、きりのよい軸の範囲と目盛りの間隔を求める
// [引数]	dMin		: データの最小値
//			dMax		: データの最大値
//			dFrom		: 軸の下限の格納先
//			dTo			: 軸の上限の格納先
//			dTick		: 目盛りの間隔の格納先
//			dMinTick	: 目盛りの間隔の下限。0 なら決めない
// [戻値]	true:求めた、false:最小値と最大値が使えない(格納先は変えない)
// [備考]	間隔は 1、2、5 に10の累乗を掛けた値で、範囲を DIVISIONS 個以下に分ける最小のもの。
//			下限と上限は間隔の倍数で、データの全体を含む
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsLineChartCfgArray::CalcAutoRange(double dMin, double dMax, double& dFrom, double& dTo, double& dTick,
	double dMinTick)
{
	constexpr double	DIVISIONS	= 10.0;		// 目盛りの数の上限
	constexpr double	MIN_TICK	= 1.0e-300;	// 計算できる間隔の下限
	constexpr double	RESOLUTION	= 1.0e-14;	// 値に対する間隔の比の下限。double の桁に収める
	constexpr double	BASE[]		= { 1.0, 2.0, 5.0 };
	if (!std::isfinite(dMin) || !std::isfinite(dMax) || dMin > dMax)
	{
		return false;
	}
	// 間隔の目安。幅のないデータは、値の大きさから決める===========================================
	const double	dAbs	= std::max(std::fabs(dMin), std::fabs(dMax));
	double			dRough	= dMax / DIVISIONS - dMin / DIVISIONS;
	if (dMin == dMax)
	{
		dRough = dAbs > 0.0 ? dAbs / DIVISIONS : 1.0;
	}
	dRough = std::max({ dRough, dMinTick, dAbs * RESOLUTION, MIN_TICK });

	// 目安に近い間隔から順に、目盛りの数が収まるまで広げる=========================================
	for (int nExp = static_cast<int>(std::floor(std::log10(dRough))); ; ++nExp)
	{
		for (const double dBase : BASE)
		{
			// 10の負の累乗は割り算で掛ける。0.3 のような値に余分な端数を付けないため
			const double	dPower	= Pow10(std::abs(nExp));
			const auto		Value	= [=](double dCount)
			{
				const double	d	= nExp < 0 ? dCount * dBase / dPower : dCount * dBase * dPower;
				return std::clamp(d, -DBL_MAX, DBL_MAX) + 0.0;		// -0 を 0 にする
			};
			const double	dStep	= Value(1.0);
			// float の換算の端数は、ここでも無視する
			if (dStep < dRough * (1.0 - 1.0e-6))
			{
				continue;
			}
			// float の換算で付いた端数のために、目盛りを1つ増やさない------------------------------
			const double	dMargin	= std::min(1.0e-3, 1.0e-6 + dAbs / dStep * 1.2e-7);
			double			dLower	= std::floor(dMin / dStep + dMargin);
			double			dUpper	= std::ceil(dMax / dStep - dMargin);
			if (dLower >= dUpper)
			{
				--dLower;
				++dUpper;
			}
			if (dUpper - dLower <= DIVISIONS)
			{
				dFrom	= Value(dLower);
				dTo		= Value(dUpper);
				dTick	= dStep;
				return true;
			}
		}
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsLineChartCfg::FitRange
// [機能]	軸の範囲と目盛りの間隔を、データの最小、最大に合うきりのよい値にする
// [引数]	dMin	: データの最小値
//			dMax	: データの最大値
//			nDigit	: チャンネルの小数点桁。間隔を表せないときは、凡例の桁を増やす
// [戻値]	true:変えた、false:最小値と最大値が使えない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsLineChartCfg::FitRange(double dMin, double dMax, int nDigit)
{
	constexpr int	MAX_DIGIT	= 10;		// 凡例の桁の上限
	if (!CHsLineChartCfgArray::CalcAutoRange(dMin, dMax, m_dFrom, m_dTo, m_dTick))
	{
		return false;
	}
	const int	nNeed	= std::clamp(-static_cast<int>(std::floor(std::log10(m_dTick) + 1.0e-9)), 0, MAX_DIGIT);
	m_nDigit = nDigit < 0 ? nDigit : std::max(nDigit, nNeed);
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsLineChartCfg::SetChannelRange
// [機能]	軸の範囲、目盛りの間隔、桁を、チャンネルの 0% と 100% の値から決める
// [引数]	channel	: チャンネル
// [戻値]	なし
// [備考]	きりのよい値に広げる。0% が 100% より大きいチャンネルは、上下を逆にしたままにする
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsLineChartCfg::SetChannelRange(const CHsScaleData& channel)
{
	const double	dZero	= channel.GetZero();
	const double	dFull	= channel.GetFull();
	const double	dLower	= std::min(dZero, dFull);
	const double	dUpper	= std::max(dZero, dFull);
	m_nDigit = channel.GetDigit();
	// 桁で表せない細かい間隔にはしない。範囲がそれより狭いときは除く
	const double	dUnit	= m_nDigit >= 0 ? 1.0 / Pow10(m_nDigit) : 0.0;
	if (!CHsLineChartCfgArray::CalcAutoRange(dLower, dUpper, m_dFrom, m_dTo, m_dTick,
		dUpper - dLower >= dUnit * (1.0 - 1.0e-6) ? dUnit : 0.0))
	{
		m_dFrom	= dZero;
		m_dTo	= dFull;
		m_dTick	= dFull - dZero;
	}
	else if (dZero > dFull)
	{
		std::swap(m_dFrom, m_dTo);
	}
}
