//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ取込み）
//	ファイル名	:	HsMseedMeta.cpp
//	目的		:	miniSEED の取込みの、表(チャンネル、観測点、イベント)と震源の扱い
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "import/HsMseedMeta.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "import/HsImportCommon.h"
#include "core/HsSeismicCalc.h"
#include "lib/base/HsConv.h"
#include "lib/base/HsFile.h"

namespace
{
	// 全体が数なら value に入れる。空と数でない値は変えない
	void SetNumber(const CHsString& str, double& value)
	{
		const char*	p		= str.GetData();
		char*		pEnd	= nullptr;
		const double	d	= std::strtod(p, &pEnd);
		if (pEnd != p && *pEnd == '\0' && std::isfinite(d))
		{
			value = d;
		}
	}

	// "0" 以外の数なら true
	bool ToBool(const CHsString& str)
	{
		return HsImportDouble(str) != 0.0;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FindTable
	// [機能]	表のファイルを、cfg のフォルダー、データのフォルダーの順に探す
	// [引数]	strName		: ファイル名かパス(Shift_JIS)
	//			pszDataPath	: データのパス(UTF-8)
	//			pszCfgDir	: cfg のフォルダー。nullptr 可
	//			strPath		: 見つかったパス(UTF-8)の出力先
	// [戻値]	true:開けるファイルがある
	// [備考]	絶対パスはそのまま使う。cfg のフォルダーは、MSEED.cfg を探すのと同じ場所
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool FindTable(const CHsString& strName, const char* pszDataPath, const char* pszCfgDir, CHsString& strPath)
	{
		if (strName.IsEmpty())
		{
			return false;
		}
		const CHsString	name	= CHsConv::SjisToUtf8(strName);
		CHsArray<CHsString>	astrPath;
		if (name[0] == '/' || name[0] == '\\' || name[1] == ':')
		{
			astrPath.Add(name);
		}
		else
		{
			if (pszCfgDir && *pszCfgDir != '\0')
			{
				for (const char* pszSub : { "/", "/plugins/", "/plugin/" })
				{
					astrPath.Add(CHsString(pszCfgDir) + pszSub + name);
				}
			}
			int	nDir	= 0;		// データのパスの、フォルダーの部分の長さ
			for (int i = 0; pszDataPath[i] != '\0'; ++i)
			{
				if (pszDataPath[i] == '/' || pszDataPath[i] == '\\')
				{
					nDir = i + 1;
				}
			}
			astrPath.Add(CHsString(pszDataPath, nDir) + name);
		}
		for (int64_t i = 0; i < astrPath.GetSize(); ++i)
		{
			CHsFile	file;
			if (file.OpenRead(astrPath[i]))
			{
				strPath = astrPath[i];
				return true;
			}
		}
		return false;
	}

	// 有限の値なら足す
	void AddReal(CHsExtInfo& ext, const char* pszName, double dValue)
	{
		if (std::isfinite(dValue))
		{
			ext.SetReal(pszName, dValue);
		}
	}

	// 空でなければ足す。長すぎる文字列は、文字の区切りで切る
	void AddText(CHsExtInfo& ext, const char* pszName, const CHsString& str)
	{
		constexpr int	TEXT_MAX	= 4095;
		if (str.IsEmpty())
		{
			return;
		}
		int	nLen	= str.GetLength();
		if (nLen > TEXT_MAX)
		{
			nLen = TEXT_MAX;
			while (nLen > 0 && (static_cast<unsigned char>(str[nLen]) & 0xC0) == 0x80)
			{
				--nLen;
			}
		}
		ext.SetText(pszName, str.Left(nLen));
	}

	// 緯度と経度。チャンネルの表を先にして、なければ観測点の表の値
	void Position(const HsMseed::ChannelInfo& info, double& dLat, double& dLon, double& dElev)
	{
		const bool	bCh	= info.channel.bFound;
		const bool	bSt	= info.station.bFound;
		dLat	= bCh && std::isfinite(info.channel.dLat) ? info.channel.dLat : bSt ? info.station.dLat : HS_NO_VALUE;
		dLon	= bCh && std::isfinite(info.channel.dLon) ? info.channel.dLon : bSt ? info.station.dLon : HS_NO_VALUE;
		dElev	= bCh && std::isfinite(info.channel.dElev) ? info.channel.dElev : bSt ? info.station.dElev : HS_NO_VALUE;
	}
}

namespace HsMseed
{
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	IsMetaSection
// [機能]	cfg の節が、表と計算の設定かを調べる
// [引数]	strSection	: "[...]" の行
// [戻値]	true:[STATION] [BASELINE] [EVENT] [CALC] [CLIP] のどれか
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool IsMetaSection(const CHsString& strSection)
{
	for (const char* psz : { "[STATION]", "[BASELINE]", "[EVENT]", "[CALC]", "[CLIP]" })
	{
		if (strSection.CompareNoCase(psz) == 0)
		{
			return true;
		}
	}
	return false;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	SetMetaItem
// [機能]	cfg の1行を設定に入れる
// [引数]	strSection	: 節の行
//			strKey		: 項目の名前
//			strValue	: 値(Shift_JIS)
//			set			: 出力先
// [戻値]	なし
// [備考]	知らない項目と、範囲外の値は無視する
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void SetMetaItem(const CHsString& strSection, const CHsString& strKey, const CHsString& strValue, MetaSettings& set)
{
	const auto	Is	= [&strKey](const char* psz) { return strKey.CompareNoCase(psz) == 0; };
	double		d	= HS_NO_VALUE;
	SetNumber(strValue, d);
	if (strSection.CompareNoCase("[STATION]") == 0)
	{
		if (Is("Channels"))			set.strChannels = strValue;
		else if (Is("Stations"))	set.strStations = strValue;
		else if (Is("Events"))		set.strEvents = strValue;
	}
	else if (strSection.CompareNoCase("[BASELINE]") == 0)
	{
		if (Is("Enable"))							set.bBaseline = ToBool(strValue);
		else if (Is("StartSec") && d >= 0.0)		set.dBaseStartSec = d;
		else if (Is("LengthSec") && d > 0.0)		set.dBaseLengthSec = d;
	}
	else if (strSection.CompareNoCase("[EVENT]") == 0)
	{
		if (Is("Lat") && std::fabs(d) <= 90.0)		set.dLat = d;
		else if (Is("Lon") && std::fabs(d) <= 360.0)	set.dLon = d;
		else if (Is("Depth"))						SetNumber(strValue, set.dDepth);
		else if (Is("Mag"))							SetNumber(strValue, set.dMag);
		else if (Is("Time"))						set.strTime = strValue;
		else if (Is("Name"))						set.strName = strValue;
		else if (Is("BeforeMin") && d >= 0.0)		set.dBeforeMin = d;
	}
	else if (strSection.CompareNoCase("[CLIP]") == 0)
	{
		if (Is("Enable"))							set.bClip = ToBool(strValue);
		else if (Is("Limit") && d > 0.0)			set.dClipLimit = d;
		else if (Is("Run") && d >= 1.0)				set.nClipRun = static_cast<int64_t>(std::min(d, 1.0e9));
		else if (Is("RunMin") && d >= 0.0)			set.dClipRunMin = d;
	}
	else if (strSection.CompareNoCase("[CALC]") == 0)
	{
		if (Is("Acc"))								set.bAcc = ToBool(strValue);
		else if (Is("Disp"))						set.bDisp = ToBool(strValue);
		else if (Is("VectorAcc"))					set.bVectorAcc = ToBool(strValue);
		else if (Is("Intensity"))					set.bIntensity = ToBool(strValue);
		else if (Is("LowCutSec") && d > 0.0)		set.dLowCutSec = d;
		else if (Is("WindowSec") && d >= 1.0)		set.dWindowSec = d;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	LoadMeta
// [機能]	表でチャンネルを調べ、震源を選んで、震央距離と方位を求める
// [引数]	set			: cfg の内容
//			pszDataPath	: データのパス(UTF-8)
//			pszCfgDir	: cfg のフォルダー。nullptr 可
//			aQuery		: 調べるチャンネル
//			nFromUs		: データの最初の点の時刻
//			nToUs		: データの最後の点の時刻
//			nThreads	: 表を読むスレッド数。0 は自動
//			meta		: 出力先
// [戻値]	true:成功、false:メモリ不足
// [備考]	表が開けないか読めなければ、その表がないものとする。表を読む部品は、読込みの失敗と
//			表の中でのメモリ不足を区別しない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool LoadMeta(const MetaSettings& set, const char* pszDataPath, const char* pszCfgDir,
	const CHsArray<SHsChannelQuery>& aQuery, int64_t nFromUs, int64_t nToUs, int nThreads, Meta& meta)
{
	const int64_t	nCount	= aQuery.GetSize();
	meta = Meta();
	if (!meta.aCh.SetSize(nCount))
	{
		return false;
	}
	CHsString	strPath;
	// チャンネルの表-------------------------------------------------------------------------------
	CHsArray<SHsChannelMeta>	aChannel;
	if (nCount > 0 && FindTable(set.strChannels, pszDataPath, pszCfgDir, strPath)
		&& HsReadChannelTable(strPath, aQuery, aChannel, nThreads))
	{
		for (int64_t i = 0; i < nCount; ++i)
		{
			meta.aCh[i].channel = aChannel[i];
		}
	}
	// 観測点の表-----------------------------------------------------------------------------------
	if (nCount > 0 && FindTable(set.strStations, pszDataPath, pszCfgDir, strPath))
	{
		CHsArray<SHsStationQuery>	aStQuery;
		CHsArray<SHsStationMeta>	aStation;
		if (!aStQuery.SetSize(nCount))
		{
			return false;
		}
		for (int64_t i = 0; i < nCount; ++i)
		{
			aStQuery[i] = { aQuery[i].strNetwork, aQuery[i].strStation, aQuery[i].nTimeUs };
		}
		if (HsReadStationTable(strPath, aStQuery, aStation, nThreads))
		{
			for (int64_t i = 0; i < nCount; ++i)
			{
				meta.aCh[i].station = aStation[i];
			}
		}
	}
	// 震源。cfg の指定が先---------------------------------------------------------------------------
	if (std::isfinite(set.dLat) && std::isfinite(set.dLon))
	{
		SHsEvent&	event	= meta.event;
		event.dLat		= set.dLat;
		event.dLon		= set.dLon;
		event.dDepth	= set.dDepth;
		event.dMag		= set.dMag;
		event.strName	= CHsConv::SjisToUtf8(set.strName);
		event.strTime	= CHsConv::SjisToUtf8(set.strTime);
		meta.bEvent		= true;
	}
	else if (FindTable(set.strEvents, pszDataPath, pszCfgDir, strPath))
	{
		const int64_t	nBefore	= std::llround(std::fmin(set.dBeforeMin, 1.0e9) * 60.0e6);
		if (!HsReadEventTable(strPath, nFromUs - nBefore, nToUs, meta.event, meta.bEvent, nThreads))
		{
			meta.bEvent = false;
		}
	}
	// 震央距離と方位-------------------------------------------------------------------------------
	for (int64_t i = 0; meta.bEvent && i < nCount; ++i)
	{
		ChannelInfo&	info	= meta.aCh[i];
		double			dLat	= 0.0;
		double			dLon	= 0.0;
		double			dElev	= 0.0;
		double			dDist	= 0.0;
		double			dBaz	= 0.0;
		Position(info, dLat, dLon, dElev);
		if (HsEpicenterDistance(meta.event.dLat, meta.event.dLon, dLat, dLon, dDist, dBaz))
		{
			info.dDistKm	= dDist;
			info.dBaz		= dBaz;
		}
	}
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	AddPlaceExt
// [機能]	観測点の位置と名前、震源と震央距離の拡張情報を足す
// [引数]	meta	: 震源
//			info	: チャンネルの内容
//			ext		: 足し先
// [戻値]	なし
// [備考]	分からない項目は足さない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void AddPlaceExt(const Meta& meta, const ChannelInfo& info, CHsExtInfo& ext)
{
	double	dLat	= 0.0;
	double	dLon	= 0.0;
	double	dElev	= 0.0;
	Position(info, dLat, dLon, dElev);
	AddReal(ext, "lat", dLat);
	AddReal(ext, "lon", dLon);
	AddReal(ext, "elev", dElev);
	if (info.station.bFound)
	{
		AddText(ext, "site", info.station.strName);
	}
	if (meta.bEvent)
	{
		AddText(ext, "ev_name", meta.event.strName);
		AddText(ext, "ev_time", meta.event.strTime);
		ext.SetInt("utc_offset", meta.nOffsetMin);
		AddReal(ext, "ev_lat", meta.event.dLat);
		AddReal(ext, "ev_lon", meta.event.dLon);
		AddReal(ext, "ev_depth", meta.event.dDepth);
		AddReal(ext, "ev_mag", meta.event.dMag);
		AddReal(ext, "dist_km", info.dDistKm);
		AddReal(ext, "baz", info.dBaz);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	AddSensorExt
// [機能]	計測器の拡張情報を足す
// [引数]	info	: チャンネルの内容
//			ext		: 足し先
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void AddSensorExt(const ChannelInfo& info, CHsExtInfo& ext)
{
	if (info.channel.bFound)
	{
		AddReal(ext, "depth", info.channel.dDepth);
		AddReal(ext, "azimuth", info.channel.dAzimuth);
		AddReal(ext, "dip", info.channel.dDip);
		AddText(ext, "sensor", info.channel.strSensor);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	AddSensExt
// [機能]	表の感度の拡張情報を足す
// [引数]	info	: チャンネルの内容
//			ext		: 足し先
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void AddSensExt(const ChannelInfo& info, CHsExtInfo& ext)
{
	if (info.channel.bFound)
	{
		AddReal(ext, "sens", info.channel.dSens);
		AddReal(ext, "sens_freq", info.channel.dSensFreq);
	}
}
}
