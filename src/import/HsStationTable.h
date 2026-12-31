#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ取込み）
//	ファイル名	:	HsStationTable.h
//	目的		:	FDSN のテキスト形式の、チャンネル、観測点、イベントの表を読む。単位の表記をそろえる
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>
#include <limits>

#include "lib/base/HsArray.h"
#include "lib/base/HsString.h"

//	時刻は、1601/01/01 からのマイクロ秒(UTC)
constexpr int64_t	HS_TIME_OPEN	= std::numeric_limits<int64_t>::max();		// 終了の時刻が空(続いている)
constexpr double	HS_NO_VALUE		= std::numeric_limits<double>::quiet_NaN();	// 空か、数でない項目

//---------------------------------------------------------------------------------------------------------------------
//	目的:	チャンネルの表で調べるチャンネル
//---------------------------------------------------------------------------------------------------------------------
struct SHsChannelQuery
{
	CHsString	strNetwork;
	CHsString	strStation;
	CHsString	strLocation;			// 空と "--" は同じ
	CHsString	strChannel;
	int64_t		nTimeUs		= 0;		// 最初の点の時刻
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	チャンネルの表の1行の内容。数の項目は、空か数でなければ HS_NO_VALUE
//---------------------------------------------------------------------------------------------------------------------
struct SHsChannelMeta
{
	bool		bFound		= false;		// false なら、ほかの項目は使わない
	double		dLat		= HS_NO_VALUE;	// 緯度 [度]
	double		dLon		= HS_NO_VALUE;	// 経度 [度]
	double		dElev		= HS_NO_VALUE;	// 標高 [m]
	double		dDepth		= HS_NO_VALUE;	// 地表からの深さ [m]
	double		dAzimuth	= HS_NO_VALUE;	// 方位 [度]
	double		dDip		= HS_NO_VALUE;	// 傾き [度]
	double		dSens		= HS_NO_VALUE;	// 感度 [count / strUnit]
	double		dSensFreq	= HS_NO_VALUE;	// 感度の周波数 [Hz]
	CHsString	strSensor;					// 計測器の名前。中の区切りのタブは空白にする
	CHsString	strUnit;					// 単位(表のまま。そろえるのは HsNormalizeUnit)
	int64_t		nStartUs	= 0;			// 開始
	int64_t		nEndUs		= HS_TIME_OPEN;	// 終了(この時刻は含まない)
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	観測点の表で調べる観測点
//---------------------------------------------------------------------------------------------------------------------
struct SHsStationQuery
{
	CHsString	strNetwork;
	CHsString	strStation;
	int64_t		nTimeUs		= 0;
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	観測点の表の1行の内容
//---------------------------------------------------------------------------------------------------------------------
struct SHsStationMeta
{
	bool		bFound		= false;		// false なら、ほかの項目は使わない
	double		dLat		= HS_NO_VALUE;
	double		dLon		= HS_NO_VALUE;
	double		dElev		= HS_NO_VALUE;
	CHsString	strName;					// 観測点名
	int64_t		nStartUs	= 0;
	int64_t		nEndUs		= HS_TIME_OPEN;
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	イベントの表の1件
//---------------------------------------------------------------------------------------------------------------------
struct SHsEvent
{
	CHsString	strName;					// 震源の場所の名前
	CHsString	strTime;					// 発生の日時(表の文字列のまま)
	int64_t		nTimeUs		= 0;			// 発生の日時
	double		dLat		= HS_NO_VALUE;	// [度]
	double		dLon		= HS_NO_VALUE;	// [度]
	double		dDepth		= HS_NO_VALUE;	// 深さ [km]
	double		dMag		= HS_NO_VALUE;	// マグニチュード
};

//	表を読む関数は、ファイルを開けないか、読めないか、メモリが足りなければ false。
//	壊れた行は読み飛ばす。nThreads は 0 なら自動。結果はスレッド数で変わらない

// aMeta は aQuery と同じ数になる。期間の合う行が複数あれば、開始が一番新しいもの(同じなら先の行)
bool	HsReadChannelTable(const char* pszUtf8Path, const CHsArray<SHsChannelQuery>& aQuery,
			CHsArray<SHsChannelMeta>& aMeta, int nThreads = 0);

// 観測点名と位置。選び方は HsReadChannelTable と同じ
bool	HsReadStationTable(const char* pszUtf8Path, const CHsArray<SHsStationQuery>& aQuery,
			CHsArray<SHsStationMeta>& aMeta, int nThreads = 0);

// 発生が nFromUs 以上 nToUs 以下のうち、マグニチュードが一番大きいもの(同じなら先の行)。なければ bFound は false
bool	HsReadEventTable(const char* pszUtf8Path, int64_t nFromUs, int64_t nToUs, SHsEvent& event, bool& bFound,
			int nThreads = 0);

// ISO 8601 の日時(YYYY-MM-DDTHH:MM:SS[.ffffff][Z]、UTC)を、1601/01/01 からのマイクロ秒にする。
// nLength は byte 数(負なら '\0' まで)。形が違えば false。マイクロ秒より細かい桁は捨てる
bool	HsParseIsoTime(const char* pText, int64_t nLength, int64_t& nTimeUs);

// 単位の表記をそろえる(M/S → m/s、M/S**2 → m/s2 など)。知らないものはそのまま返す
CHsString	HsNormalizeUnit(const char* pszUnit);
