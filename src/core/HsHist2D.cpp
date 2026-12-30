//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ・計算）
//	ファイル名	:	HsHist2D.cpp
//	目的		:	2次元頻度解析
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "core/HsHist2D.h"

#include <algorithm>
#include <cfloat>
#include <utility>

#include "lib/HsMath/HsMathVC6.h"
#include "lib/HsMisc/HsProfile.h"
#include "lib/base/HsNumText.h"

namespace
{
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	定義のファイル(.mhc)の区間名とキー名
	//-----------------------------------------------------------------------------------------------------------------
	const char	SEC_X[]		= "X-Axis";
	const char	SEC_Y[]		= "Y-Axis";
	const char	KEY_ITEM[]	= "Item";
	const char	KEY_FROM[]	= "From";
	const char	KEY_TO[]	= "To";
	const char	KEY_TICK[]	= "Tick";

	constexpr int64_t	MAX_CELLS	= 16 * 1024 * 1024;	// 区分の総数の上限

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	LoadAxis
	// [機能]	定義のファイルから軸の指定を読み、区分の数を幅から決め直す
	// [引数]	profile	: 読み込んだ定義のファイル
	//			pszSec	: 区間名
	//			data	: TAGを調べるデータ
	//			axis	: 読み込み先。ファイルにない値は変えない。TAGがデータになければ nChannel は -1
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void LoadAxis(const CHsProfile& profile, const char* pszSec, const CHsDataMF& data, HsHist2DAxis& axis)
	{
		CHsString	strTag;
		profile.Get(pszSec, KEY_ITEM, strTag);
		axis.nChannel = data.Tag2Index(strTag);
		profile.Get(pszSec, KEY_FROM, axis.dFrom);
		profile.Get(pszSec, KEY_TO, axis.dTo);
		profile.Get(pszSec, KEY_TICK, axis.dTick);
		HsHist2DCalcBins(axis);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SaveAxis
	// [機能]	軸の指定を、読み直して同じ値になる桁数で定義のファイルに書き込む
	// [引数]	profile	: 定義のファイル
	//			pszSec	: 区間名
	//			data	: TAGを得るデータ
	//			axis	: 書く指定
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void SaveAxis(CHsProfile& profile, const char* pszSec, const CHsDataMF& data, const HsHist2DAxis& axis)
	{
		profile.Set(pszSec, KEY_ITEM, CHsProfile::Quote(data.GetChannel(axis.nChannel).GetTagName()).GetData());
		profile.Set(pszSec, KEY_FROM, HsFormatExact(axis.dFrom).GetData());
		profile.Set(pszSec, KEY_TO, HsFormatExact(axis.dTo).GetData());
		profile.Set(pszSec, KEY_TICK, HsFormatExact(axis.dTick).GetData());
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CheckAxis
	// [機能]	軸の指定が集計に使えるかを調べる
	// [引数]	axis	: 軸の指定
	//			data	: 対象のデータ
	// [戻値]	true:使える、false:使えない
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool CheckAxis(const HsHist2DAxis& axis, const CHsDataMF& data)
	{
		return axis.nChannel >= 0 && axis.nChannel < data.GetChannels() && !(axis.dTo <= axis.dFrom)
			&& !(axis.dTick < DBL_EPSILON && axis.nBins < 1) && axis.nBins >= 1;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsHist2DCalcBins
// [機能]	幅から区分の数を決める(端数があれば1つ増やす)
// [引数]	axis	: 軸の指定。nBins を書き換える
// [戻値]	なし
// [備考]	幅が範囲を区分の数で割った値そのものなら、計算誤差の端数では増やさない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void HsHist2DCalcBins(HsHist2DAxis& axis)
{
	const double	dRange	= axis.dTo - axis.dFrom;
	axis.nBins = HsFtolInt(dRange / axis.dTick);
	if (dRange > axis.nBins * axis.dTick && axis.nBins < INT32_MAX && dRange / axis.nBins != axis.dTick)
	{
		++axis.nBins;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsHist2DCalcTick
// [機能]	区分の数から幅を決める
// [引数]	axis	: 軸の指定。dTick を書き換える
// [戻値]	なし
// [備考]	区分の数が 0 以下のときは何もしない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void HsHist2DCalcTick(HsHist2DAxis& axis)
{
	if (axis.nBins > 0)
	{
		axis.dTick = (axis.dTo - axis.dFrom) / axis.nBins;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsHist2DLoad
// [機能]	2次元頻度の定義(.mhc)を読む
// [引数]	pszUtf8Path	: ファイル名
//			data		: TAGを調べるデータ
//			x			: X軸の指定の読み込み先
//			y			: Y軸の指定の読み込み先
// [戻値]	true:成功、false:読めない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsHist2DLoad(const char* pszUtf8Path, const CHsDataMF& data, HsHist2DAxis& x, HsHist2DAxis& y)
{
	CHsProfile	profile;
	if (!profile.Load(pszUtf8Path))
	{
		return false;
	}
	LoadAxis(profile, SEC_X, data, x);
	LoadAxis(profile, SEC_Y, data, y);
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsHist2DSave
// [機能]	2次元頻度の定義(.mhc)を書く
// [引数]	pszUtf8Path	: ファイル名
//			data		: TAGを得るデータ
//			x			: X軸の指定
//			y			: Y軸の指定
// [戻値]	true:成功、false:チャンネルが範囲外か、書き込みの失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsHist2DSave(const char* pszUtf8Path, const CHsDataMF& data, const HsHist2DAxis& x, const HsHist2DAxis& y)
{
	if (x.nChannel < 0 || x.nChannel >= data.GetChannels() || y.nChannel < 0 || y.nChannel >= data.GetChannels())
	{
		return false;
	}
	CHsProfile	profile;
	profile.Create(pszUtf8Path);
	SaveAxis(profile, SEC_X, data, x);
	SaveAxis(profile, SEC_Y, data, y);
	return profile.Save();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsCalcHist2D
// [機能]	位置 nStart 以上 nEnd 未満の2つのチャンネルの値を、区分ごとに数える(遅れ補正あり)
// [引数]	data		: 対象のデータ
//			x			: X軸の指定
//			y			: Y軸の指定
//			nStart		: 開始のデータ番号
//			nEnd		: 終了のデータ番号(含まない)
//			result		: 結果。Ok 以外では変えない
//			pProgress	: 進捗の通知先。nullptr なら通知しない
// [戻値]	Ok、NoData、BadArgument、NoMemory、Canceled
// [備考]	周波数ごとの表を持つデータでは、周波数の高い方(同じならX)のチャンネルの行で数え、もう一方は
//			その行の始まる位置の値を使う。数える行は、始まる位置が [nStart, nEnd) のもの
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsAnalResult HsCalcHist2D(const CHsDataMF& data, const HsHist2DAxis& x, const HsHist2DAxis& y, int64_t nStart, int64_t nEnd,
	CHsHist2DResult& result, IHsProgress* pProgress)
{
	// 条件チェック=================================================================================
	if (data.GetAbsSteps() <= 0)
	{
		return EHsAnalResult::NoData;
	}
	if (!CheckAxis(x, data) || !CheckAxis(y, data) || x.nChannel == y.nChannel)
	{
		return EHsAnalResult::BadArgument;
	}
	// 結果の準備===================================================================================
	const int64_t	nCells	= static_cast<int64_t>(x.nBins) * y.nBins;
	CHsHist2DResult	work;
	if (x.nBins > MAX_CELLS || y.nBins > MAX_CELLS || nCells > MAX_CELLS || !work.m_adwCount.SetSize(nCells))
	{
		return EHsAnalResult::NoMemory;
	}
	work.m_x		= x;
	work.m_y		= y;
	work.m_nDigitX	= data.GetChannel(x.nChannel).GetDigit();
	work.m_nDigitY	= data.GetChannel(y.nChannel).GetDigit();

	// 範囲の制限と、区分の番号の求め方=============================================================
	nStart	= std::max<int64_t>(nStart, 0);
	nEnd	= std::min(nEnd, data.GetAbsSteps());
	// 上限と等しい値は、割り算では区分の数と同じ番号になるので、最後の区分に数える
	const auto	Index	= [](double d, const HsHist2DAxis& axis) -> int32_t
	{
		if (HsVcLt(d, axis.dFrom))
		{
			return 0;
		}
		const int32_t	n	= d > axis.dTo ? axis.nBins : HsFtolInt((d - axis.dFrom) / axis.dTick);
		return n >= 0 && n < axis.nBins ? n : axis.nBins - 1;
	};
	// 数える点を決める=============================================================================
	// 周波数の高い方のチャンネルが共通の時間軸でなければ、そのグループの行で数える
	const auto	Rate	= [&data](int nCh)
	{
		const CHsDataGroup&	group	= data.GetGroup(data.GetChannelGroup(nCh));
		return group.GetRatioDen() / group.GetRatioNum();
	};
	const bool		bHighY	= data.IsGrouped() && Rate(y.nChannel) > Rate(x.nChannel);
	const int		nHigh	= bHighY ? y.nChannel : x.nChannel;
	CHsGroupViews	views;
	if (!views.Init(data))
	{
		return EHsAnalResult::NoMemory;
	}
	const CHsDataMF*	pView	= views.Find(nHigh);
	if (pView)
	{
		nStart	= data.RowFrom(nHigh, nStart);
		nEnd	= data.RowFrom(nHigh, nEnd);
	}
	// i 番目の点の値
	const auto	Read	= [&](int nCh, int64_t i, double& dVal)
	{
		if (!pView)
		{
			return data.GetData(nCh, i, dVal, true);
		}
		// 同じ時間軸のグループは、行の単位で読む
		if (data.GetGroup(data.GetChannelGroup(nCh)).IsSameAxis(data.GetGroup(data.GetChannelGroup(nHigh))))
		{
			return views.Find(nCh)->GetData(views.Column(nCh), i, dVal, true);
		}
		const int64_t	nPos	= data.GetGroup(data.GetChannelGroup(nHigh)).RowStart(i);
		return data.GetData(nCh, std::max<int64_t>(nPos, 0), dVal, true);
	};
	// データを数える===============================================================================
	for (int64_t i = nStart; i < nEnd; ++i)
	{
		if (pProgress && (i - nStart) % 4096 == 0 && !pProgress->OnProgress(i - nStart, nEnd - nStart))
		{
			return EHsAnalResult::Canceled;
		}
		double	dX	= 0.0;
		double	dY	= 0.0;
		if (Read(x.nChannel, i, dX) && Read(y.nChannel, i, dY))
		{
			work.m_adwCount[static_cast<int64_t>(Index(dY, y)) * x.nBins + Index(dX, x)]++;
		}
	}
	// 結果の受け渡し===============================================================================
	result = std::move(work);
	return EHsAnalResult::Ok;
}
