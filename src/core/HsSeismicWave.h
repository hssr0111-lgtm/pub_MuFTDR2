#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ・計算）
//	ファイル名	:	HsSeismicWave.h
//	目的		:	1観測点の3成分から、地震波形の図に使う値(加速度、速度、変位、震度、スペクトル)を求める
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>
#include <limits>

#include "lib/HsMeas/HsAnalResult.h"
#include "lib/HsMeas/HsDataMF.h"
#include "lib/HsMisc/HsProgress.h"
#include "lib/base/HsArray.h"
#include "lib/base/HsString.h"

inline constexpr double		HS_KM_PER_DEG		= 6371.0 * (3.14159265358979323846 / 180.0);	// 地表の1度の長さ [km]
inline constexpr int		HS_WAVE_NS			= 0;		// 成分の番号
inline constexpr int		HS_WAVE_EW			= 1;
inline constexpr int		HS_WAVE_UD			= 2;
inline constexpr int		HS_WAVE_COMP		= 3;
inline constexpr double		HS_WAVE_WINDOW_SEC	= 5.0;		// 震度の時間変化で、さかのぼる長さ [s]
inline constexpr double		HS_WAVE_DAMPING		= 0.05;		// 応答スペクトルの減衰定数
inline constexpr int64_t	HS_WAVE_MAX_POINTS	= 1 << 21;	// 表示する範囲の、1成分の点数の上限

//---------------------------------------------------------------------------------------------------------------------
//	目的:	P波の到着の位置の決め方
//---------------------------------------------------------------------------------------------------------------------
enum class EHsArrival
{
	None,		// 分からない
	Theory,		// 震源からの計算値
	Origin,		// 計算値。発生時刻の秒がないので、多くの観測点の波形から求めた発生時刻を使う
	Picked,		// 波形から見つけた
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	3成分のそろった、1つの観測点の記録
//---------------------------------------------------------------------------------------------------------------------
struct HsWaveStation
{
	int			anCh[HS_WAVE_COMP]	= { -1, -1, -1 };	// 元のチャンネル。{N,E,Z} {1,2,Z} {1,2,3} {X,Y,Z} の順
	CHsString	strCode;				// 網.観測点.位置.チャンネルの先頭2文字
	CHsString	strSite;				// 地点名。なければ空
	double		dRate		= 0.0;		// 周波数 [Hz]
	bool		bAccel		= false;	// true:加速度計、false:速度計
	bool		bOriented	= false;	// true:3成分の向き(azimuth、dip)が分かり、N・E・上下に直せる
	bool		bNorthEast	= false;	// true:チャンネルの名前が N・E
	int64_t		nClip		= 0;		// 振り切れた点の数(3成分の合計)
	bool		bEvent		= false;	// true:震源と観測点の位置が分かる。以下は bEvent のときだけ使う
	double		dDistKm		= 0.0;		// 震央距離 [km]
	double		dDistDeg	= 0.0;		// 震央距離 [度]
	double		dBaz		= 0.0;		// 観測点から見た震央の方位 [度]
	double		dEventPos	= 0.0;		// 発生時刻の位置(データの先頭からの秒。負もある)
	double		dDepthKm	= 0.0;		// 震源の深さ
	double		dMag		= 0.0;		// 0 は不明
	CHsString	strEvent;				// 震源の場所の名前
	double		dPSec		= -1.0;		// 発生からP波の到着までの秒。求められなければ負
	double		dSSec		= -1.0;		// 同じくS波
	bool		bOriginMinute	= false;	// true:発生時刻の秒が 0 で、分までしか分からないらしい
	double		dOriginShift	= 0.0;		// 波形から求めて、発生時刻に足した秒(HsPickArrivals)
	EHsArrival	eArrival	= EHsArrival::None;		// 以下の到着の決め方
	double		dPPos		= std::numeric_limits<double>::quiet_NaN();	// P波の到着(データの先頭からの秒)。NaN はなし
	double		dSPos		= std::numeric_limits<double>::quiet_NaN();	// 同じくS波
};
typedef CHsArray<HsWaveStation>	CHsWaveStationArray;

//	読込時に計算して加えたチャンネル(TAG が _ACC、_VEL、_DSP、_VACC、_INT で終わる)か
bool	HsIsCalculatedTag(const CHsString& strTag);
//	チャンネル nCh の拡張情報から、震源と震央距離を station に入れる。足りなければ bEvent は false のまま
void	HsSetWaveEvent(const CHsDataMF& data, int nCh, HsWaveStation& station);
//	発生時刻と走時から、到着の位置(dPPos、dSPos、eArrival)を計算値にする
void	HsSetTheoryArrival(HsWaveStation& station);

//	3成分のそろう観測点を探し、震央距離の近い順に並べる(分からないものは後ろに、元の順で)。
//	対象は、拡張情報に位置(lat、lon)か地点名(site)があり、単位が m/s か m/s2 か gal(加速度計)で、周波数が
//	同じ3成分のチャンネル。読込時に計算して加えたチャンネル(_ACC、_VEL など)は含めない
void	HsFindWaveStations(const CHsDataMF& data, CHsWaveStationArray& aStation);

//---------------------------------------------------------------------------------------------------------------------
//	目的:	図にする範囲
//---------------------------------------------------------------------------------------------------------------------
enum class EHsWaveRange
{
	Auto,		// P波の前から。震源が分からなければ全体
	View,		// グラフの表示範囲
	All,		// 全体
	PWave,		// P波の前 dPreSec 秒から、後 dPostSec 秒まで。P波が分からなければ全体
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	図の時間軸の目盛の種類。設定に番号で保存する
//---------------------------------------------------------------------------------------------------------------------
enum class EHsWaveAxis
{
	Elapsed,	// P波の到着からの秒。P波が分からなければ図の左端から
	Clock,		// 時刻
};

inline constexpr double		HS_WAVE_PRE_MAX		= 3600.0;	// dPreSec、dPostSec の上限 [s]
inline constexpr double		HS_WAVE_POST_MAX	= 36000.0;

//---------------------------------------------------------------------------------------------------------------------
//	目的:	速度と変位の求め方
//---------------------------------------------------------------------------------------------------------------------
enum class EHsWaveInteg
{
	Auto,		// 気象庁の強震観測データ(網の名前が JMA)は Jma、ほかは HS_WAVE_AUTO_LOWCUT_SEC の LowCut
	Jma,		// 気象庁の図に合わせる(HsJmaVelocity、HsJmaDisplacement)
	LowCut,		// dLowCutSec より長い周期を除いて積分する
};

inline constexpr double		HS_WAVE_AUTO_LOWCUT_SEC	= 100.0;

//---------------------------------------------------------------------------------------------------------------------
//	目的:	計算の条件
//---------------------------------------------------------------------------------------------------------------------
struct HsWaveSetting
{
	EHsWaveRange	eRange		= EHsWaveRange::Auto;
	double			dPreSec		= 10.0;		// eRange が PWave のときの、P波の前の長さ [s]。0 以上
	double			dPostSec	= 60.0;		// 同じく後の長さ [s]。正
	EHsWaveInteg	eInteg		= EHsWaveInteg::Auto;
	double			dLowCutSec	= 100.0;	// eInteg が LowCut のとき、積分で、これより長い周期を除く [s]
	double			dSmoothHz	= 0.4;		// フーリエスペクトルの平滑化の幅(HsFourierSpectrum) [Hz]。0 はしない
	bool			bRotate		= true;		// 向きが分かれば、N・E・上下に直す
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	1観測点の計算の結果。波形の先頭は dStartSec で、間隔は 1 / dRate
//---------------------------------------------------------------------------------------------------------------------
struct HsWaveResult
{
	double			dRate		= 0.0;
	double			dStartSec	= 0.0;				// 波形の先頭(データの先頭からの秒)
	double			dAxisStart	= 0.0;				// 図の時間軸の範囲(データの先頭からの秒)。記録のない所も含む
	double			dAxisEnd	= 0.0;
	bool			bRotated	= false;			// true:N・E・上下に直した。または元から N・E
	bool			bPartial	= false;			// true:欠測があり、範囲の中の途切れのない一番長い所だけを計算した
													// (記録の前後の、3成分とも欠測の所は数えない)
	bool			bJma		= false;			// true:気象庁の方法で速度と変位を求めた
	CHsDoubleArray	adAcc[HS_WAVE_COMP];			// 加速度 [gal]。成分は HS_WAVE_*
	CHsDoubleArray	adVel[HS_WAVE_COMP];			// 速度 [cm/s]
	CHsDoubleArray	adDisp[HS_WAVE_COMP];			// 変位 [cm]
	CHsDoubleArray	adIntensity;					// 直前5秒の震度。点ごと
	double			adMaxAcc[HS_WAVE_COMP]	= {};	// 絶対値の最大
	double			adMaxVel[HS_WAVE_COMP]	= {};
	double			adMaxDisp[HS_WAVE_COMP]	= {};
	double			dMaxVector	= 0.0;				// 3成分合成の加速度の最大 [gal]
	double			dIntensity	= 0.0;				// 範囲全体の計測震度に相当する値(丸める前)
	double			dMaxShort	= 0.0;				// 直前5秒の震度の最大(丸める前)
	CHsDoubleArray	adFreq;							// フーリエスペクトルの周波数 [Hz]。0 は含まない
	CHsDoubleArray	adFourier[HS_WAVE_COMP];		// 加速度のフーリエ振幅 [gal・s]
	CHsDoubleArray	adPeriod;						// 応答スペクトルの周期 [s]
	CHsDoubleArray	adResponse[HS_WAVE_COMP];		// 相対速度応答 [cm/s]
	CHsDoubleArray	adHorizontal;					// 水平2成分を合成した相対速度応答 [cm/s]
};

//	1観測点を計算する。[nViewStart, nViewEnd] は、eRange が View のときの範囲(共通の時間軸の位置)。
//	Ok 以外では result を変えない。結果はスレッド数によらない
EHsAnalResult	HsCalcWave(const CHsDataMF& data, const HsWaveStation& station, const HsWaveSetting& setting,
					int64_t nViewStart, int64_t nViewEnd, HsWaveResult& result, IHsProgress* pProgress = nullptr,
					int nThreads = 0);

//	以下は HsCalcWave の部品。試験で直接調べる-------------------------------------------------------

//	加速度のフーリエ振幅 |X(f)|・dt。pAcc は平均を引いてから使う。パワーを、バンド幅 dSmoothHz の Parzen の窓で
//	ならす。バンド幅は、窓の長さ u [s] に対し 280 / (151u)。//	false は引数の誤り、数でない値、メモリ不足
bool	HsFourierSpectrum(const double* pAcc, int64_t nCount, double dRate, double dSmoothHz, CHsDoubleArray& adFreq,
			CHsDoubleArray& adAmp);

//	1質点の振動系の、地面に対する速度の最大。加速度は点の間を直線とみなし、厳密解で進める。
//	pAcc2 があれば、2方向の応答を点ごとに合成した大きさの最大。周期 dPeriod [s]、減衰定数 dDamping
double	HsResponseVelocity(const double* pAcc1, const double* pAcc2, int64_t nCount, double dRate, double dPeriod,
			double dDamping);

//	3成分の向き(方位と、下向きが正の傾き [度])から、N・E・上に直す 3×3 の行列を求める。行が N、E、上。
//	向きが独立でなければ false
bool	HsOrientMatrix(const double adAzimuth[3], const double adDip[3], double aadMatrix[3][3]);
