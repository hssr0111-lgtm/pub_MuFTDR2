#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsDateTime.h
//	目的		:	データの位置の日時と経過時間の文字列化、時間帯の指定。
//					日時は、TMD の計測開始日時(そのデータの地方時)に経過時間を足したもので、時間帯の変換はしない
//	作成		:	2026/12/29	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include "lib/HsMeas/HsDataMF.h"
#include "lib/base/HsString.h"

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsDateTimeStyleクラスの宣言、日時の表示の形式
// [備考]	m_strFormat は strftime の形(%Y %y %m %d %e %H %k %I %l %M %S %p %%)。秒未満は %S の直後に付ける
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsDateTimeStyle
{
public:
	static constexpr int	SUBSEC_AUTO	= -1;	// 秒未満の桁数を周波数に合わせる
	static constexpr int	SUBSEC_MAX	= 6;	// 秒未満の桁数の上限

	// YYYY MM DD HH MM SS を並べた形式にする。MM は、直前が HH か直後が SS なら分、ほかは月。使えなければ false で変えない
	bool		SetPattern(const char* pszPattern);
	// strftime の形(地域の設定)にする。扱えない指定があれば false で変えない
	bool		SetStrftime(const char* pszFormat);

	CHsString	m_strFormat		= "%Y/%m/%d %H:%M:%S";	// 表示の形式
	int			m_nSubSecond	= 0;					// 秒未満の桁数(0～6)か SUBSEC_AUTO
	bool		m_bTable		= true;					// 結果の表に日時を出す
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	UTC で記録されたデータを読むときに直す先の時間帯
//---------------------------------------------------------------------------------------------------------------------
struct HsTimeZone
{
	bool	bLocal		= false;	// true:PCの時間帯
	int		nOffsetMin	= 0;		// UTC との差 [分]。bLocal が false のとき使う
};

//	"local"、"UTC"、"±hh:mm" を読む。大文字と小文字は区別しない。ほかは false で変えない
bool		HsParseTimeZone(const char* pszText, HsTimeZone& zone);
//	UTC の時刻(1970/01/01 からの秒)での、UTC との差 [秒]。local は、その日時の夏時間も含む
int			HsZoneOffsetSec(const HsTimeZone& zone, int64_t nUtcSec);

//	開始日時を、時間帯を考えない 1970/01/01 からのナノ秒にする。開始日時が正しくなければ false
bool		HsStartTimeNs(const CHsDataMF& data, int64_t& nNs);
//	そのナノ秒を、TMD の開始日時の形(YYYY/MM/DD-hh:mm:ss)にする。秒未満は捨てる。負は空
CHsString	HsStartTimeText(int64_t nNs);
//	位置の経過時間 [ns] を整数の計算で求める(四捨五入)。周波数は float を往復できる最短の10進数とみなす。
//	周波数が正でないか、値が大きすぎれば false
bool		HsElapsedNs(float fRate, int nRateType, int64_t nPos, int64_t& nNs);
//	データの開始日時が正しく、日時を作れるか
bool		HsHasDateTime(const CHsDataMF& data);
//	位置の日時の文字列。開始日時が正しくなければ空
CHsString	HsFormatDateTime(const CHsDataMF& data, int64_t nPos, const CHsDateTimeStyle& style);
//	開始日時から nElapsedNs [ns] の日時の文字列。開始より前(負)も扱う。開始日時が正しくないか、
//	1970年より前になれば空
CHsString	HsFormatElapsedDateTime(const CHsDataMF& data, int64_t nElapsedNs, const CHsDateTimeStyle& style);

//	位置の経過時間(サンプリングの単位)。周波数が正でないか nPos が負なら 0
double		HsTimeValue(const CHsDataMF& data, int64_t nPos);
//	1点の時間(サンプリングの単位)。周波数が正でなければ 0
double		HsTimeStep(const CHsDataMF& data);
//	時間 dValue を、間隔 dStep の隣の値と区別して表示する %g の有効桁数(6～15)
int			HsTimeDigits(double dValue, double dStep);
