#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ取込み）
//	ファイル名	:	HsMseedMeta.h
//	目的		:	miniSEED の取込みの、表(チャンネル、観測点、イベント)と震源の扱い。MSEED.cfg の
//					[STATION] [BASELINE] [EVENT] [CALC] の節を読む。取込みの中だけで使う
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include "import/HsStationTable.h"
#include "lib/HsMeas/HsExtInfo.h"
#include "lib/base/HsArray.h"
#include "lib/base/HsString.h"

namespace HsMseed
{
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	[STATION] [BASELINE] [EVENT] [CALC] の内容。初期値が、指定がないときの既定
	//-----------------------------------------------------------------------------------------------------------------
	struct MetaSettings
	{
		// [STATION] 表のファイル名(Shift_JIS)。空なら使わない
		CHsString	strChannels		= "earthscope_channels.tsv";
		CHsString	strStations		= "earthscope_stations.tsv";
		CHsString	strEvents		= "earthscope_events.tsv";
		// [BASELINE]
		bool		bBaseline		= false;
		double		dBaseStartSec	= 0.0;		// 最初の有効な点からの時間
		double		dBaseLengthSec	= 10.0;		// 平均を求める長さ
		// [EVENT] 緯度と経度の両方があれば、表の代わりに使う。数の項目は、指定がなければ HS_NO_VALUE
		double		dLat			= HS_NO_VALUE;
		double		dLon			= HS_NO_VALUE;
		double		dDepth			= HS_NO_VALUE;	// [km]
		double		dMag			= HS_NO_VALUE;
		CHsString	strTime;							// 発生の日時(UTC、ISO 8601)
		CHsString	strName;							// 震源の名前(Shift_JIS)
		double		dBeforeMin		= 60.0;			// データの開始の何分前からの地震を選ぶか
		// [CLIP] 振り切れの検出。整数の記録だけを調べる
		bool		bClip			= true;
		double		dClipLimit		= 8388607.0;	// 記録値の絶対値がこれ以上なら振り切れ(24bit の上限)
		int64_t		nClipRun		= 3;			// 最大値か最小値がこの点数以上続けば振り切れ
		double		dClipRunMin		= 1048576.0;	// 続く値の絶対値の下限
		// [CALC]
		bool		bAcc			= false;
		bool		bDisp			= false;
		bool		bVectorAcc		= false;
		bool		bIntensity		= false;
		double		dLowCutSec		= 100.0;		// 変位で除く周期の下限
		double		dWindowSec		= 60.0;			// 震度を求める時間の幅

		// どれかの計算をするなら true
		bool		IsCalc() const	{ return bAcc || bDisp || bVectorAcc || bIntensity;	}
	};

	// cfg の節が、ここで読むものなら true
	bool	IsMetaSection(const CHsString& strSection);
	// cfg の1行を読む。strKey と strValue は前後を除いたもの(Shift_JIS)。解釈できない値は無視する
	void	SetMetaItem(const CHsString& strSection, const CHsString& strKey, const CHsString& strValue,
				MetaSettings& set);

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	1チャンネルの、表で調べた内容
	//-----------------------------------------------------------------------------------------------------------------
	struct ChannelInfo
	{
		SHsChannelMeta	channel;
		SHsStationMeta	station;
		double			dDistKm		= HS_NO_VALUE;	// 震央距離 [km]
		double			dBaz		= HS_NO_VALUE;	// 震央の方位 [度]
	};

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	表と cfg から決まる内容
	//-----------------------------------------------------------------------------------------------------------------
	struct Meta
	{
		CHsArray<ChannelInfo>	aCh;				// 調べるチャンネルの順
		bool					bEvent	= false;	// true:震源がある
		SHsEvent				event;				// 震源(文字列は UTF-8)
		int						nOffsetMin	= 0;	// 開始日時に足した、UTC との時差 [分]
	};

	//	aQuery のチャンネルを表で調べ、震源を選ぶ。表がないか読めなければ、その表は使わない。
	//	nFromUs と nToUs は、データの最初と最後の点の時刻。nThreads は表を読むスレッド数。false はメモリ不足
	bool	LoadMeta(const MetaSettings& set, const char* pszDataPath, const char* pszCfgDir,
				const CHsArray<SHsChannelQuery>& aQuery, int64_t nFromUs, int64_t nToUs, int nThreads, Meta& meta);

	// 位置と震源の拡張情報(lat lon elev site ev_* utc_offset dist_km baz)を足す
	void	AddPlaceExt(const Meta& meta, const ChannelInfo& info, CHsExtInfo& ext);
	// 計測器の拡張情報(depth azimuth dip sensor)を足す
	void	AddSensorExt(const ChannelInfo& info, CHsExtInfo& ext);
	// 感度の拡張情報(sens sens_freq)を足す
	void	AddSensExt(const ChannelInfo& info, CHsExtInfo& ext);
}
