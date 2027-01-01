//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ・計算）
//	ファイル名	:	HsSeismicWave.cpp
//	目的		:	1観測点の3成分から、地震波形の図に使う値(加速度、速度、変位、震度、スペクトル)を求める
//	アルゴリズム:	向き:計測器の感じる向きの単位ベクトルを行に持つ行列の逆行列で、N・E・上に直す。
//					フーリエ振幅の平滑化:パワーを逆変換して自己相関にし、Parzen の遅れの窓を掛けて変換し直す。
//					周波数の窓を畳み込むのと同じで、0 Hz と最高周波数の折り返しも含む。
//					応答:加速度を点の間で直線とみなした厳密解(Nigam-Jennings)
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "core/HsSeismicWave.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <exception>
#include <limits>
#include <utility>

#include "core/HsSeismicCalc.h"
#include "core/HsTravelTime.h"
#include "lib/HsMeas/HsFftBand.h"
#include "lib/base/HsParallel.h"

// スレッドは使わない。設定は HsFftBand.cpp と同じにする
#define POCKETFFT_NO_MULTITHREADING
#include "pocketfft_hdronly.h"

namespace
{
	constexpr double	PI					= 3.14159265358979323846;
	constexpr double	RAD					= PI / 180.0;
	constexpr double	NaN					= std::numeric_limits<double>::quiet_NaN();
	constexpr double	AXIS_TOLERANCE		= 0.1;			// 元から N・E とみなす方位の差 [度]
	constexpr double	MIN_DETERMINANT		= 0.05;			// 3方向が独立とみなす行列式の下限(直交なら 1)
	constexpr double	AUTO_MIN_SEC		= 60.0;			// 自動の範囲の、P波の後の長さの下限 [s]
	constexpr double	AUTO_PRE_MIN_SEC	= 10.0;			// 同じく、P波の前の長さの下限 [s]
	constexpr double	AUTO_NO_S_SEC		= 2400.0;		// S波が分からないときの、P波の後の長さ [s]
	constexpr double	AUTO_BLANK_SEC		= 60.0;			// 自動の範囲で、記録の前の P波まで時間軸を広げる長さの上限 [s]
	constexpr double	AUTO_BLANK_PRE_SEC	= 2.0;			// そのときの、P波の前の長さ [s]
	constexpr double	EXTEND_MIN_SEC		= 10.0;			// 計算で広げる長さの下限 [s]
	constexpr double	TAPER_RATIO			= 0.05;			// テーパーの割合と上限。HsSeismicCalc と同じ
	constexpr double	TAPER_MAX_SEC		= 10.0;
	constexpr double	LOWCUT_PAD_RATIO	= 4.0;			// 足す 0 の長さの、ローカットの周期に対する割合
	constexpr int64_t	PAD_MIN				= 64;
	constexpr int64_t	PAD_MAX				= 1 << 23;
	constexpr int		PERIODS				= 120;			// 応答スペクトルの周期の数と範囲
	constexpr double	PERIOD_MIN			= 0.05;
	constexpr double	PERIOD_MAX			= 50.0;
	constexpr double	PERIOD_STEPS		= 5.0;			// 1周期の点数の下限
	constexpr int64_t	FREQ_POINTS			= 4096;			// 平滑化したスペクトルを間引く目安の点数
	constexpr int64_t	WORK_PER_THREAD		= 1 << 16;		// 1スレッドに持たせる点数の下限
	constexpr int64_t	SCAN_ROWS			= 1 << 14;		// 記録のある範囲を調べるときに、1回に読む行数
	constexpr char		JMA_NETWORK[]		= "JMA.";		// 気象庁の強震観測データの観測点のコードの先頭

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	チャンネル名の4つの欄
	//-----------------------------------------------------------------------------------------------------------------
	struct SName
	{
		CHsString	strKey;			// 網.観測点.位置.チャンネルの先頭2文字
		char		cComp	= 0;	// チャンネルの3文字目(大文字)
	};

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	1成分の読み方
	//-----------------------------------------------------------------------------------------------------------------
	struct SComp
	{
		const CHsDataMF*	pData	= nullptr;	// 読むデータ(グループの表か、元のデータ)
		int					nColumn	= 0;		// pData の中のチャンネル番号
		int					nCh		= 0;		// 元のチャンネル番号
		int64_t				nRows	= 0;		// 読める行数
		int64_t				nShift	= 0;		// 最初の成分の行に足すと、この成分の行になる
		double				dOffset	= 0.0;		// グループのずれ(共通のステップ数)
		double				dRate	= 0.0;		// 周波数 [Hz]
		double				dScale	= 100.0;	// m を cm にする。gal は 1
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ParseName
	// [機能]	チャンネルの TAG とデータ名から、網、観測点、位置、チャンネルの名前を得る
	// [引数]	channel	: チャンネル
	//			name	: 出力先
	// [戻値]	true:4つの欄があり、チャンネルが3文字
	// [備考]	TAG は読込みで '.' などが '_' になるので、データ名の先頭の語が TAG に対応すれば、そちらを使う
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool ParseName(const CHsScaleData& channel, SName& name)
	{
		const CHsString&	strTag	= channel.GetTagName();
		const CHsString		strWord	= channel.GetDataName().GetField(' ', 0);
		CHsString			strAsTag	= strWord;
		for (const char* p = " .,?@&#$!\\\"'~|-+*/^()%="; *p != '\0'; ++p)
		{
			strAsTag.Replace(*p, '_');
		}
		CHsString	str		= strWord;
		char		cDelim	= '.';
		if (strAsTag != strTag || str.GetFieldCount('.') != 4)
		{
			str		= strTag;
			cDelim	= '_';
		}
		if (str.GetFieldCount(cDelim) != 4)
		{
			return false;
		}
		const CHsString	strCha	= str.GetField(cDelim, 3);
		if (strCha.GetLength() != 3 || str.GetField(cDelim, 1).IsEmpty())
		{
			return false;
		}
		name.strKey	= str.GetField(cDelim, 0) + "." + str.GetField(cDelim, 1) + "." + str.GetField(cDelim, 2) + "."
			+ strCha.Left(2);
		const char	c	= strCha[2];
		name.cComp	= c >= 'a' && c <= 'z' ? static_cast<char>(c - 'a' + 'A') : c;
		return true;
	}

	// チャンネルの周波数 [Hz]
	double ChannelRate(const CHsDataMF& data, int nCh)
	{
		if (!data.IsGrouped())
		{
			return data.GetSmpRateHz();
		}
		const CHsDataGroup&	group	= data.GetGroup(data.GetChannelGroup(nCh));
		return HsSampleRateToHz(group.m_dSmpRate, group.m_nRateType);
	}

	// 1970/01/01 からの日数
	int64_t DaysFromCivil(int nYear, int nMonth, int nDay)
	{
		const int		y		= nMonth <= 2 ? nYear - 1 : nYear;
		const int		nEra	= (y >= 0 ? y : y - 399) / 400;
		const int		nYoe	= y - nEra * 400;
		const int		nDoy	= (153 * (nMonth > 2 ? nMonth - 3 : nMonth + 9) + 2) / 5 + nDay - 1;
		const int		nDoe	= nYoe * 365 + nYoe / 4 - nYoe / 100 + nDoy;
		return int64_t{ nEra } * 146097 + nDoe - 719468;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ParseEventTime
	// [機能]	発生の日時(UTC。ISO 8601)を読む
	// [引数]	str		: "YYYY-MM-DDThh:mm:ss"。秒未満と、末尾の Z が付いてもよい
	//			dSec	: 1970/01/01 からの秒
	// [戻値]	true:成功
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool ParseEventTime(const CHsString& str, double& dSec)
	{
		int		nYear	= 0;
		int		nMonth	= 0;
		int		nDay	= 0;
		int		nHour	= 0;
		int		nMin	= 0;
		double	d		= 0.0;
		if (std::sscanf(str.GetData(), "%4d-%2d-%2dT%2d:%2d:%lf", &nYear, &nMonth, &nDay, &nHour, &nMin, &d) != 6
			|| nMonth < 1 || nMonth > 12 || nDay < 1 || nDay > 31 || nHour < 0 || nHour > 23 || nMin < 0 || nMin > 59
			|| !(d >= 0.0 && d < 61.0))
		{
			return false;
		}
		dSec = static_cast<double>(DaysFromCivil(nYear, nMonth, nDay) * 86400 + nHour * 3600 + nMin * 60) + d;
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	DataStartUtc
	// [機能]	データの先頭の位置の UTC の時刻を求める
	// [引数]	data	: データ
	//			ext		: 観測点のチャンネルの拡張情報
	//			dSec	: 1970/01/01 からの秒
	// [戻値]	true:成功、false:開始日時が不正か、時差が分からない
	// [備考]	開始日時は、読込みで時差を足した地方時。時差は、拡張情報の utc_offset [分]。なければ、
	//			読込みが書くコメント "開始 … (UTC) 時刻は+09:00" にある(時差がなければ "時刻は" 以降がない)
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool DataStartUtc(const CHsDataMF& data, const CHsExtInfo& ext, double& dSec)
	{
		int		nYear, nMonth, nDay, nHour, nMin;
		double	d	= 0.0;
		if (!data.GetStartTime(nYear, nMonth, nDay, nHour, nMin, d) || nMonth < 1 || nDay < 1)
		{
			return false;
		}
		const double	dLocal	= static_cast<double>(DaysFromCivil(nYear, nMonth, nDay) * 86400 + nHour * 3600 + nMin * 60) + d;
		double			dOffset	= 0.0;
		if (ext.GetReal("utc_offset", dOffset) && std::isfinite(dOffset))
		{
			dSec = dLocal - dOffset * 60.0;
			return true;
		}
		const CHsString	strTop	= "開始 ";
		const CHsString	strZone	= "時刻は";
		for (int i = 0; i < 4; ++i)
		{
			const CHsString&	str	= data.GetComment(i);
			if (str.Left(strTop.GetLength()) != strTop || str.Find("(UTC)") < 0)
			{
				continue;
			}
			int			nOffset	= 0;
			const int	nAt		= str.Find(strZone.GetData());
			if (nAt >= 0)
			{
				char	cSign	= 0;
				int		h		= 0;
				int		m		= 0;
				if (std::sscanf(str.GetData() + nAt + strZone.GetLength(), "%c%2d:%2d", &cSign, &h, &m) != 3
					|| (cSign != '+' && cSign != '-'))
				{
					return false;
				}
				nOffset = (cSign == '-' ? -1 : 1) * (h * 3600 + m * 60);
			}
			dSec = dLocal - nOffset;
			return true;
		}
		return false;
	}

	// 震源と震央距離を、拡張情報から入れる。足りなければ bEvent は false のまま
	void SetEvent(const CHsDataMF& data, const CHsExtInfo& ext, bool bPlace, double dLat, double dLon,
		HsWaveStation& station)
	{
		CHsString	strTime;
		double		dEvent	= 0.0;
		double		dStart	= 0.0;
		if (!ext.GetText("ev_time", strTime) || !ParseEventTime(strTime, dEvent) || !DataStartUtc(data, ext, dStart))
		{
			return;
		}
		double		dDist	= 0.0;
		double		dBaz	= 0.0;
		const bool	bDist	= ext.GetReal("dist_km", dDist);
		if (!bDist || !ext.GetReal("baz", dBaz))
		{
			// 観測点の位置がなければ、震央距離だけを使う
			double	dEvLat	= 0.0;
			double	dEvLon	= 0.0;
			if (bPlace && ext.GetReal("ev_lat", dEvLat) && ext.GetReal("ev_lon", dEvLon))
			{
				if (!HsEpicenterDistance(dEvLat, dEvLon, dLat, dLon, dDist, dBaz))
				{
					return;
				}
			}
			else if (!bDist)
			{
				return;
			}
		}
		if (!(dDist >= 0.0) || !std::isfinite(dDist))
		{
			return;
		}
		station.bEvent		= true;
		station.dDistKm		= dDist;
		station.dDistDeg	= dDist / HS_KM_PER_DEG;
		station.dBaz		= dBaz;
		station.dEventPos	= dEvent - dStart;
		ext.GetReal("ev_depth", station.dDepthKm);
		ext.GetReal("ev_mag", station.dMag);
		ext.GetText("ev_name", station.strEvent);
		station.dPSec		= HsTravelTimeP(station.dDistDeg, station.dDepthKm);
		station.dSSec		= HsTravelTimeS(station.dDistDeg, station.dDepthKm);
		station.bOriginMinute	= std::fmod(dEvent, 60.0) == 0.0;
		HsSetTheoryArrival(station);
	}

	// 3成分の azimuth と dip が分かれば true
	bool GetDirections(const CHsDataMF& data, const int anCh[3], double adAzimuth[3], double adDip[3])
	{
		bool	bAll	= true;
		for (int c = 0; c < 3; ++c)
		{
			const CHsExtInfo&	ext	= data.GetChannel(anCh[c]).GetExt();
			bAll = ext.GetReal("azimuth", adAzimuth[c]) && ext.GetReal("dip", adDip[c]) && bAll;
		}
		return bAll;
	}

	// 方位が dWant [度] に近いか、分からなければ true
	bool IsAxis(const CHsDataMF& data, int nCh, double dWant)
	{
		double	d	= 0.0;
		if (!data.GetChannel(nCh).GetExt().GetReal("azimuth", d))
		{
			return true;
		}
		return std::fabs(std::remainder(d - dWant, 360.0)) <= AXIS_TOLERANCE;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ReadComponent
	// [機能]	1成分の値を cm の単位で読む
	// [引数]	comp	: 読み方
	//			channel	: チャンネル
	//			nFirst	: 最初の成分の行で数えた開始
	//			nCount	: 行数
	//			pOut	: 出力先。欠測と範囲の外は NaN
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void ReadComponent(const SComp& comp, const CHsScaleData& channel, int64_t nFirst, int64_t nCount, double* pOut)
	{
		std::fill_n(pOut, nCount, NaN);
		const int64_t	nTop	= nFirst + comp.nShift;
		const int64_t	nFrom	= std::max<int64_t>(0, nTop);
		const int64_t	nTo		= std::min(comp.nRows, nTop + nCount);
		if (nFrom >= nTo)
		{
			return;
		}
		double* const	p	= pOut + (nFrom - nTop);
		comp.pData->ReadValues(comp.nColumn, nFrom, nTo - nFrom, p, true);
		for (int64_t i = 0; i < nTo - nFrom; ++i)
		{
			p[i] = channel.IsValidValue(p[i]) ? p[i] * comp.dScale : NaN;
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FindExtent
	// [機能]	観測点の記録がある行の範囲(どれかの成分が有効な最初と最後)を求める
	// [引数]	data	: データ
	//			aComp	: 3成分の読み方
	//			nRows	: 最初の成分の行数
	//			nFirst	: 最初の行の出力先
	//			nLast	: 最後の行の次の出力先。記録がなければ nFirst と同じ
	// [戻値]	false はメモリ不足
	// [備考]	時刻を合わせてまとめたデータは、地点ごとに前後が欠測になる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool FindExtent(const CHsDataMF& data, const SComp* aComp, int64_t nRows, int64_t& nFirst, int64_t& nLast)
	{
		CHsDoubleArray	aad[HS_WAVE_COMP];
		for (CHsDoubleArray& a : aad)
		{
			if (!a.SetSize(SCAN_ROWS))
			{
				return false;
			}
		}
		// nTop から n 行の中の、有効な行。bLast なら後ろから探す。なければ -1
		const auto	Search	= [&](int64_t nTop, int64_t n, bool bLast) -> int64_t
		{
			for (int c = 0; c < HS_WAVE_COMP; ++c)
			{
				ReadComponent(aComp[c], data.GetChannel(aComp[c].nCh), nTop, n, aad[c].GetData());
			}
			for (int64_t i = 0; i < n; ++i)
			{
				const int64_t	k	= bLast ? n - 1 - i : i;
				if (!std::isnan(aad[0][k]) || !std::isnan(aad[1][k]) || !std::isnan(aad[2][k]))
				{
					return nTop + k;
				}
			}
			return -1;
		};
		nFirst	= -1;
		for (int64_t nTop = 0; nTop < nRows && nFirst < 0; nTop += SCAN_ROWS)
		{
			nFirst = Search(nTop, std::min(SCAN_ROWS, nRows - nTop), false);
		}
		if (nFirst < 0)
		{
			nFirst = nLast = 0;
			return true;
		}
		int64_t	nFound	= -1;
		for (int64_t nEnd = nRows; nFound < 0; nEnd -= SCAN_ROWS)
		{
			const int64_t	nTop	= std::max<int64_t>(0, nEnd - SCAN_ROWS);
			nFound = Search(nTop, nEnd - nTop, true);
		}
		nLast = nFound + 1;
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	LowCut
	// [機能]	平均を引いて、周期 dLowCutSec 秒より長い成分を除く
	// [引数]	pIn			: 入力
	//			nCount		: 点数
	//			dRate		: 周波数 [Hz]
	//			dLowCutSec	: ローカットの周期 [s]
	//			pOut		: 出力先
	// [戻値]	false はメモリ不足
	// [備考]	特性、テーパー、足す 0 の長さは HsIntegrate と同じで、積分をしないだけ
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool LowCut(const double* pIn, int64_t nCount, double dRate, double dLowCutSec, double* pOut)
	{
		const int64_t	nPad	= static_cast<int64_t>(std::clamp(LOWCUT_PAD_RATIO * dLowCutSec * dRate,
			static_cast<double>(PAD_MIN), static_cast<double>(PAD_MAX)));
		const int64_t	nSize	= HsFftSize(nCount + nPad);
		CHsDoubleArray	aWork;
		if (!aWork.SetSize(nSize))
		{
			return false;
		}
		double* const	p		= aWork.GetData();
		double			dSum	= 0.0;
		for (int64_t i = 0; i < nCount; ++i)
		{
			dSum += pIn[i];
		}
		const double	dMean	= dSum / static_cast<double>(nCount);
		for (int64_t i = 0; i < nCount; ++i)
		{
			p[i] = pIn[i] - dMean;
		}
		const int64_t	nTaper	= std::max<int64_t>(1, static_cast<int64_t>(
			std::min(TAPER_RATIO * static_cast<double>(nCount), TAPER_MAX_SEC * dRate)));
		for (int64_t i = 0; i < nTaper; ++i)
		{
			const double	w	= 0.5 - 0.5 * std::cos(PI * static_cast<double>(i + 1) / static_cast<double>(nTaper + 1));
			p[i] *= w;
			p[nCount - 1 - i] *= w;
		}
		try
		{
			// 結果の並びは r0, r1, i1, r2, i2, ...
			const pocketfft::detail::pocketfft_r<double>	plan(static_cast<size_t>(nSize));
			plan.exec(p, 1.0, true);
			p[0] = 0.0;
			for (int64_t k = 1; 2 * k - 1 < nSize; ++k)
			{
				const double	r	= dRate * static_cast<double>(k) / static_cast<double>(nSize) * dLowCutSec;
				const double	r3	= r * r * r;
				const double	g	= r > 1.0e4 ? 1.0 : r3 / std::sqrt(1.0 + r3 * r3);
				p[2 * k - 1] *= g;
				if (2 * k < nSize)
				{
					p[2 * k] *= g;
				}
			}
			plan.exec(p, 1.0 / static_cast<double>(nSize), false);
		}
		catch (const std::exception&)
		{
			return false;
		}
		std::copy(p, p + nCount, pOut);
		return true;
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	1質点の振動系の、1点分の進め方。x'' + 2hω x' + ω² x = -a(t) で、a は点の間を直線とする
	//-----------------------------------------------------------------------------------------------------------------
	class COscillator
	{
	public:
		COscillator(double dRate, double dPeriod, double dDamping)
			: m_dRate(dRate)
		{
			const double	w	= 2.0 * PI / dPeriod;
			const double	wd	= w * std::sqrt(1.0 - dDamping * dDamping);
			const double	e	= std::exp(-dDamping * w / dRate);
			const double	c	= std::cos(wd / dRate);
			const double	s	= std::sin(wd / dRate);
			m_a11	= e * (c + dDamping * w / wd * s);
			m_a12	= e * s / wd;
			m_a21	= -e * w * w / wd * s;
			m_a22	= e * (c - dDamping * w / wd * s);
			m_dInv2	= 1.0 / (w * w);
			m_dRamp	= 2.0 * dDamping / (w * w * w);
		}
		// 加速度が a0 から a1 になる1区間を進めて、速度を返す。x と v は相対変位と相対速度
		double	Step(double a0, double a1, double& x, double& v) const
		{
			const double	dSlope	= (a1 - a0) * m_dRate;
			const double	vp		= -dSlope * m_dInv2;
			const double	y		= x - (-a0 * m_dInv2 + dSlope * m_dRamp);
			const double	yv		= v - vp;
			x = m_a11 * y + m_a12 * yv + (-a1 * m_dInv2 + dSlope * m_dRamp);
			v = m_a21 * y + m_a22 * yv + vp;
			return v;
		}

	private:
		double	m_dRate	= 0.0;
		double	m_a11	= 0.0, m_a12	= 0.0, m_a21	= 0.0, m_a22	= 0.0;
		double	m_dInv2	= 0.0;		// 1/ω²
		double	m_dRamp	= 0.0;		// 2h/ω³
	};

	// 2方向の相対速度の最大と、合成した大きさの最大。静止した状態から始める
	void Response2(const double* pAcc1, const double* pAcc2, int64_t nCount, double dRate, double dPeriod,
		double dDamping, double& dMax1, double& dMax2, double& dMaxBoth)
	{
		const COscillator	osc(dRate, dPeriod, dDamping);
		double	x1	= 0.0, v1	= 0.0, x2	= 0.0, v2	= 0.0;
		double	d1	= 0.0, d2	= 0.0, d	= 0.0;
		for (int64_t i = 1; i < nCount; ++i)
		{
			osc.Step(pAcc1[i - 1], pAcc1[i], x1, v1);
			osc.Step(pAcc2[i - 1], pAcc2[i], x2, v2);
			d1	= std::max(d1, std::fabs(v1));
			d2	= std::max(d2, std::fabs(v2));
			d	= std::max(d, v1 * v1 + v2 * v2);
		}
		dMax1		= d1;
		dMax2		= d2;
		dMaxBoth	= std::sqrt(d);
	}

	// Parzen の遅れの窓。u は窓の長さ [s]
	double ParzenLag(double dLag, double u)
	{
		const double	x	= dLag / u;
		if (x <= 0.5)
		{
			return 1.0 - 6.0 * x * x + 6.0 * x * x * x;
		}
		return x < 1.0 ? 2.0 * (1.0 - x) * (1.0 - x) * (1.0 - x) : 0.0;
	}

	// 絶対値の最大
	double MaxAbs(const CHsDoubleArray& a)
	{
		double	d	= 0.0;
		for (int64_t i = 0; i < a.GetSize(); ++i)
		{
			d = std::max(d, std::fabs(a[i]));
		}
		return d;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CalcComponent
	// [機能]	1成分の加速度、速度、変位と、震度のフィルターを掛けた加速度を求める
	// [引数]	pRaw		: 記録の値 [cm/s] か [gal]。nCount 点
	//			nCount		: 計算する点数
	//			nFrom		: 結果に入れる最初の点
	//			nUse		: 結果に入れる点数
	//			dRate		: 周波数 [Hz]
	//			bAccel		: true:加速度計
	//			bJma		: true:気象庁の方法
	//			dLowCutSec	: ローカットの周期 [s](気象庁の方法でないとき)
	//			adAcc		: 加速度 [gal]
	//			adVel		: 速度 [cm/s]
	//			adDisp		: 変位 [cm]
	//			adFiltered	: 震度のフィルターを掛けた加速度。nCount 点
	// [戻値]	false はメモリ不足
	// [備考]	気象庁の方法の加速度は記録のまま(公表の最大加速度と比べられる)。震度のフィルターは平均を引く
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool CalcComponent(const double* pRaw, int64_t nCount, int64_t nFrom, int64_t nUse, double dRate, bool bAccel,
		bool bJma, double dLowCutSec, CHsDoubleArray& adAcc, CHsDoubleArray& adVel, CHsDoubleArray& adDisp,
		CHsDoubleArray& adFiltered)
	{
		CHsDoubleArray	aAcc;
		CHsDoubleArray	aWork;
		if (!aAcc.SetSize(nCount) || !aWork.SetSize(nCount) || !adFiltered.SetSize(nCount) || !adAcc.SetSize(nUse)
			|| !adVel.SetSize(nUse) || !adDisp.SetSize(nUse))
		{
			return false;
		}
		double* const	pAcc	= aAcc.GetData();
		double* const	p		= aWork.GetData();
		if (bJma)
		{
			if (bAccel)
			{
				std::copy(pRaw, pRaw + nCount, pAcc);
			}
			else if (!HsDifferentiate(pRaw, nCount, dRate, pAcc))
			{
				return false;
			}
			std::copy(pAcc + nFrom, pAcc + nFrom + nUse, adAcc.GetData());
			if (!HsJmaVelocity(pAcc, nCount, dRate, p))
			{
				return false;
			}
			std::copy(p + nFrom, p + nFrom + nUse, adVel.GetData());
			if (!HsJmaDisplacement(pAcc, nCount, dRate, p))
			{
				return false;
			}
			std::copy(p + nFrom, p + nFrom + nUse, adDisp.GetData());
			return HsIntensityFilter(pAcc, nCount, dRate, adFiltered.GetData());
		}
		if (bAccel)
		{
			double	dSum	= 0.0;
			for (int64_t i = 0; i < nCount; ++i)
			{
				dSum += pRaw[i];
			}
			const double	dMean	= dSum / static_cast<double>(nCount);
			for (int64_t i = 0; i < nCount; ++i)
			{
				pAcc[i] = pRaw[i] - dMean;
			}
		}
		else if (!HsDifferentiate(pRaw, nCount, dRate, pAcc))
		{
			return false;
		}
		std::copy(pAcc + nFrom, pAcc + nFrom + nUse, adAcc.GetData());
		if (bAccel ? !HsIntegrate(pRaw, nCount, dRate, dLowCutSec, 1, p) : !LowCut(pRaw, nCount, dRate, dLowCutSec, p))
		{
			return false;
		}
		std::copy(p + nFrom, p + nFrom + nUse, adVel.GetData());
		if (!HsIntegrate(pRaw, nCount, dRate, dLowCutSec, bAccel ? 2 : 1, p))
		{
			return false;
		}
		std::copy(p + nFrom, p + nFrom + nUse, adDisp.GetData());
		return HsIntensityFilter(pAcc, nCount, dRate, adFiltered.GetData());
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsOrientMatrix
// [機能]	3成分の向きから、N・E・上に直す行列を求める
// [引数]	adAzimuth	: 方位(北から時計回り)[度]
//			adDip		: 傾き(下向きが正)[度]
//			aadMatrix	: 出力先。行が N、E、上。列が成分
// [戻値]	false:向きが独立でないか、数でない
// [備考]	成分 c の記録は、向きの単位ベクトルと地面の動きの内積。3本を連立して解く
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsOrientMatrix(const double adAzimuth[3], const double adDip[3], double aadMatrix[3][3])
{
	double	a[3][3];
	for (int c = 0; c < 3; ++c)
	{
		const double	dCos	= std::cos(adDip[c] * RAD);
		a[c][0] = dCos * std::cos(adAzimuth[c] * RAD);
		a[c][1] = dCos * std::sin(adAzimuth[c] * RAD);
		a[c][2] = -std::sin(adDip[c] * RAD);
	}
	// 余因子。cof[i][j] は a[i][j] の余因子
	double	cof[3][3];
	for (int i = 0; i < 3; ++i)
	{
		for (int j = 0; j < 3; ++j)
		{
			cof[i][j] = a[(i + 1) % 3][(j + 1) % 3] * a[(i + 2) % 3][(j + 2) % 3]
				- a[(i + 1) % 3][(j + 2) % 3] * a[(i + 2) % 3][(j + 1) % 3];
		}
	}
	const double	dDet	= a[0][0] * cof[0][0] + a[0][1] * cof[0][1] + a[0][2] * cof[0][2];
	if (!(std::fabs(dDet) >= MIN_DETERMINANT))
	{
		return false;
	}
	for (int i = 0; i < 3; ++i)
	{
		for (int j = 0; j < 3; ++j)
		{
			aadMatrix[i][j] = cof[j][i] / dDet;
		}
	}
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsIsCalculatedTag
// [機能]	読込時に計算して加えたチャンネルの TAG かを調べる
// [引数]	strTag	: TAG
// [戻値]	true:計算して加えたチャンネル
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsIsCalculatedTag(const CHsString& strTag)
{
	for (const char* psz : { "_ACC", "_VEL", "_DSP", "_VACC", "_INT" })
	{
		const int	nLen	= static_cast<int>(std::strlen(psz));
		if (strTag.GetLength() >= nLen && strTag.Right(nLen).CompareNoCase(psz) == 0)
		{
			return true;
		}
	}
	return false;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsSetWaveEvent
// [機能]	チャンネルの拡張情報から、震源と震央距離を入れる
// [引数]	data	: データ
//			nCh		: チャンネル番号(範囲内)
//			station	: 出力先。足りなければ bEvent は false のまま
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void HsSetWaveEvent(const CHsDataMF& data, int nCh, HsWaveStation& station)
{
	const CHsExtInfo&	ext		= data.GetChannel(nCh).GetExt();
	double				dLat	= 0.0;
	double				dLon	= 0.0;
	const bool			bPlace	= ext.GetReal("lat", dLat) && ext.GetReal("lon", dLon);
	SetEvent(data, ext, bPlace, dLat, dLon, station);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsSetTheoryArrival
// [機能]	発生時刻と走時から、P波とS波の到着の位置を求める
// [引数]	station	: 観測点。bEvent、dEventPos、dPSec、dSSec を使う
// [戻値]	なし
// [備考]	求められない到着は NaN
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void HsSetTheoryArrival(HsWaveStation& station)
{
	station.dPPos		= station.bEvent && station.dPSec >= 0.0 ? station.dEventPos + station.dPSec : NaN;
	station.dSPos		= station.bEvent && station.dSSec >= 0.0 ? station.dEventPos + station.dSSec : NaN;
	station.eArrival	= std::isnan(station.dPPos) ? EHsArrival::None : EHsArrival::Theory;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsFindWaveStations
// [機能]	3成分のそろう観測点を探し、震央距離の近い順に並べる
// [引数]	data		: 対象のデータ
//			aStation	: 出力先
// [戻値]	なし
// [備考]	震源は、拡張情報の ev_time と震央距離があり、データの時差が分かるときに使う
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void HsFindWaveStations(const CHsDataMF& data, CHsWaveStationArray& aStation)
{
	aStation.RemoveAll();
	// 対象のチャンネル=============================================================================
	CHsArray<SName>	aName;
	CHsIntArray		anCh;
	for (int c = 0; c < data.GetChannels(); ++c)
	{
		const CHsScaleData&	channel	= data.GetChannel(c);
		double				dLat	= 0.0;
		double				dLon	= 0.0;
		CHsString			strSite;
		SName				name;
		const bool			bUnit	= channel.GetUnit().CompareNoCase("m/s") == 0
			|| channel.GetUnit().CompareNoCase("m/s2") == 0 || channel.GetUnit().CompareNoCase("gal") == 0;
		const bool			bPlace	= (channel.GetExt().GetReal("lat", dLat) && channel.GetExt().GetReal("lon", dLon))
			|| (channel.GetExt().GetText("site", strSite) && !strSite.IsEmpty());
		if (!bUnit || HsIsCalculatedTag(channel.GetTagName()) || !bPlace || !ParseName(channel, name)
			|| !(ChannelRate(data, c) > 0.0))
		{
			continue;
		}
		if (aName.Add(name) < 0 || anCh.Add(c) < 0)
		{
			return;
		}
	}
	// 3成分の組====================================================================================
	for (int64_t i = 0; i < aName.GetSize(); ++i)
	{
		bool	bDone	= false;
		for (int64_t k = 0; k < i && !bDone; ++k)
		{
			bDone = aName[k].strKey == aName[i].strKey;
		}
		if (bDone)
		{
			continue;
		}
		for (const char* pszSet : { "NEZ", "12Z", "123", "XYZ" })
		{
			HsWaveStation	station;
			for (int n = 0; n < HS_WAVE_COMP; ++n)
			{
				for (int64_t k = i; k < aName.GetSize() && station.anCh[n] < 0; ++k)
				{
					if (aName[k].cComp == pszSet[n] && aName[k].strKey == aName[i].strKey)
					{
						station.anCh[n] = anCh[k];
					}
				}
			}
			if (station.anCh[0] < 0 || station.anCh[1] < 0 || station.anCh[2] < 0)
			{
				continue;
			}
			const CHsScaleData&	first	= data.GetChannel(station.anCh[0]);
			station.dRate = ChannelRate(data, station.anCh[0]);
			bool	bSame	= true;
			for (int n = 1; n < HS_WAVE_COMP; ++n)
			{
				bSame = bSame && ChannelRate(data, station.anCh[n]) == station.dRate
					&& data.GetChannel(station.anCh[n]).GetUnit().CompareNoCase(first.GetUnit()) == 0;
			}
			if (!bSame)
			{
				continue;
			}
			station.strCode		= aName[i].strKey;
			station.bAccel		= first.GetUnit().CompareNoCase("m/s") != 0;
			station.bNorthEast	= pszSet[0] == 'N';
			first.GetExt().GetText("site", station.strSite);
			for (int n = 0; n < HS_WAVE_COMP; ++n)
			{
				int64_t	nClip	= 0;
				if (data.GetChannel(station.anCh[n]).GetExt().GetInt("clip_n", nClip) && nClip > 0)
				{
					station.nClip += nClip;
				}
			}
			double	adAzimuth[3];
			double	adDip[3];
			double	aadMatrix[3][3];
			station.bOriented = GetDirections(data, station.anCh, adAzimuth, adDip)
				&& HsOrientMatrix(adAzimuth, adDip, aadMatrix);
			HsSetWaveEvent(data, station.anCh[0], station);
			if (aStation.Add(station) < 0)
			{
				return;
			}
			break;
		}
	}
	std::stable_sort(aStation.GetData(), aStation.GetData() + aStation.GetSize(),
		[](const HsWaveStation& a, const HsWaveStation& b)
		{
			return a.bEvent && (!b.bEvent || a.dDistKm < b.dDistKm);
		});
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsFourierSpectrum
// [機能]	加速度のフーリエ振幅を求める
// [引数]	pAcc		: 加速度
//			nCount		: 点数
//			dRate		: 周波数 [Hz]
//			dSmoothHz	: Parzen の窓のバンド幅 280 / (151u) [Hz]。u は遅れの窓の長さ。0 は平滑化しない
//			adFreq		: 周波数 [Hz]。0 は含まない
//			adAmp		: 振幅 |X(f)|・dt
// [戻値]	false:引数の誤り、数でない値、メモリ不足
// [備考]	周波数の窓 (3/4)u(sin(πuf/2)/(πuf/2))^4 (u = 280 / (151 × 幅)) を畳み込むことは、自己相関に長さ u の
//			Parzen の遅れの窓を掛けるのと同じ。u の分の 0 を足して、巡回した分が混ざらないようにする。
//			平滑化して点数が FREQ_POINTS を超えるときは、対数に近い間隔(窓の幅の 1/4 まで)で間引く
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsFourierSpectrum(const double* pAcc, int64_t nCount, double dRate, double dSmoothHz, CHsDoubleArray& adFreq,
	CHsDoubleArray& adAmp)
{
	if (!pAcc || nCount < 2 || nCount > HS_WAVE_MAX_POINTS * 4 || !(dRate > 0.0) || !std::isfinite(dRate)
		|| !(dSmoothHz >= 0.0) || !std::isfinite(dSmoothHz)
		|| !std::all_of(pAcc, pAcc + nCount, [](double d) { return std::isfinite(d); }))
	{
		return false;
	}
	// 窓の長さと、FFT の点数=======================================================================
	const bool		bSmooth	= dSmoothHz > 0.0;
	const double	u		= bSmooth ? 280.0 / (151.0 * dSmoothHz) : 0.0;
	const int64_t	nLag	= static_cast<int64_t>(std::min(std::ceil(u * dRate), static_cast<double>(nCount)));
	const int64_t	nSize	= HsFftSize(bSmooth ? nCount + nLag + 1 : nCount);
	const int64_t	nHalf	= nSize / 2;
	CHsDoubleArray	aWork;
	CHsDoubleArray	aPower;
	if (!aWork.SetSize(nSize) || !aPower.SetSize(nHalf + 1))
	{
		return false;
	}
	double* const	p		= aWork.GetData();
	double			dSum	= 0.0;
	for (int64_t i = 0; i < nCount; ++i)
	{
		dSum += pAcc[i];
	}
	const double	dMean	= dSum / static_cast<double>(nCount);
	for (int64_t i = 0; i < nCount; ++i)
	{
		p[i] = pAcc[i] - dMean;
	}
	try
	{
		// 結果の並びは r0, r1, i1, r2, i2, ...
		const pocketfft::detail::pocketfft_r<double>	plan(static_cast<size_t>(nSize));
		const auto	Power	= [&](int64_t k)
		{
			if (k == 0)
			{
				return p[0] * p[0];
			}
			const double	dRe	= p[2 * k - 1];
			const double	dIm	= 2 * k < nSize ? p[2 * k] : 0.0;
			return dRe * dRe + dIm * dIm;
		};
		plan.exec(p, 1.0, true);
		for (int64_t k = 0; k <= nHalf; ++k)
		{
			aPower[k] = Power(k);
		}
		if (bSmooth)
		{
			// パワーから自己相関にして、遅れの窓を掛ける-------------------------------------------
			std::fill_n(p, nSize, 0.0);
			p[0] = aPower[0];
			for (int64_t k = 1; k <= nHalf; ++k)
			{
				p[2 * k - 1] = aPower[k];
			}
			plan.exec(p, 1.0 / static_cast<double>(nSize), false);
			for (int64_t i = 0; i < nSize; ++i)
			{
				p[i] *= ParzenLag(static_cast<double>(std::min(i, nSize - i)) / dRate, u);
			}
			plan.exec(p, 1.0, true);
			aPower[0] = std::max(0.0, p[0]);
			for (int64_t k = 1; k <= nHalf; ++k)
			{
				aPower[k] = std::max(0.0, p[2 * k - 1]);
			}
		}
	}
	catch (const std::exception&)
	{
		return false;
	}
	// 出力する周波数を選ぶ=========================================================================
	const double	df		= dRate / static_cast<double>(nSize);
	const bool		bThin	= bSmooth && nHalf > FREQ_POINTS;
	const double	dRatio	= bThin ? std::pow(static_cast<double>(nHalf), 1.0 / (FREQ_POINTS - 1)) - 1.0 : 0.0;
	const int64_t	nMaxStep	= std::max<int64_t>(1, static_cast<int64_t>(std::min(dSmoothHz * 0.25 / df,
		static_cast<double>(nHalf))));
	CHsDoubleArray	aFreq;
	CHsDoubleArray	aAmp;
	for (int64_t k = 1; k <= nHalf;)
	{
		if (aFreq.Add(df * static_cast<double>(k)) < 0 || aAmp.Add(std::sqrt(aPower[k]) / dRate) < 0)
		{
			return false;
		}
		int64_t	nStep	= 1;
		if (bThin)
		{
			nStep = std::clamp<int64_t>(static_cast<int64_t>(static_cast<double>(k) * dRatio), 1, nMaxStep);
			if (k < nHalf)
			{
				nStep = std::min(nStep, nHalf - k);		// 最高周波数は必ず入れる
			}
		}
		k += nStep;
	}
	adFreq	= std::move(aFreq);
	adAmp	= std::move(aAmp);
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsResponseVelocity
// [機能]	1質点の振動系の、地面に対する速度の最大を求める
// [引数]	pAcc1		: 加速度
//			pAcc2		: 直交する方向の加速度。nullptr は1方向
//			nCount		: 点数
//			dRate		: 周波数 [Hz]
//			dPeriod		: 固有周期 [s]
//			dDamping	: 減衰定数。0 以上 1 未満
// [戻値]	速度の最大。引数の誤りは 0
// [備考]	最初の点で静止しているものとする。記録の後の自由振動は計算しない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
double HsResponseVelocity(const double* pAcc1, const double* pAcc2, int64_t nCount, double dRate, double dPeriod,
	double dDamping)
{
	if (!pAcc1 || nCount < 1 || !(dRate > 0.0) || !std::isfinite(dRate) || !(dPeriod > 0.0) || !std::isfinite(dPeriod)
		|| !(dDamping >= 0.0 && dDamping < 1.0))
	{
		return 0.0;
	}
	double	d1		= 0.0;
	double	d2		= 0.0;
	double	dBoth	= 0.0;
	Response2(pAcc1, pAcc2 ? pAcc2 : pAcc1, nCount, dRate, dPeriod, dDamping, d1, d2, dBoth);
	return pAcc2 ? dBoth : d1;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsCalcWave
// [機能]	1観測点の波形、震度、スペクトルを求める
// [引数]	data		: 対象のデータ
//			station		: HsFindWaveStations で得た観測点
//			setting		: 計算の条件
//			nViewStart	: 表示範囲の最初の位置
//			nViewEnd	: 表示範囲の最後の位置
//			result		: 結果の出力先
//			pProgress	: 進捗の通知先。nullptr なら通知しない
//			nThreads	: スレッド数。0 は自動
// [戻値]	Ok、NoData、BadArgument、OutOfRange(点数が多すぎる)、NoMemory、Canceled
// [備考]	積分の端の影響を避けるため、前後に広げた範囲で計算して、表示の範囲だけを結果にする
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsAnalResult HsCalcWave(const CHsDataMF& data, const HsWaveStation& station, const HsWaveSetting& setting,
	int64_t nViewStart, int64_t nViewEnd, HsWaveResult& result, IHsProgress* pProgress, int nThreads)
{
	const int64_t	nSteps	= data.GetSteps();
	if (nSteps <= 0)
	{
		return EHsAnalResult::NoData;
	}
	for (int c = 0; c < HS_WAVE_COMP; ++c)
	{
		if (station.anCh[c] < 0 || station.anCh[c] >= data.GetChannels())
		{
			return EHsAnalResult::BadArgument;
		}
	}
	const bool		bJma		= setting.eInteg == EHsWaveInteg::Jma || (setting.eInteg == EHsWaveInteg::Auto
		&& station.strCode.Left(static_cast<int>(std::strlen(JMA_NETWORK))) == JMA_NETWORK);
	const double	dLowCutSec	= setting.eInteg == EHsWaveInteg::Auto ? HS_WAVE_AUTO_LOWCUT_SEC : setting.dLowCutSec;
	const bool		bPWave		= setting.eRange == EHsWaveRange::PWave && !std::isnan(station.dPPos);
	if (bPWave && (!(setting.dPreSec >= 0.0 && setting.dPreSec <= HS_WAVE_PRE_MAX)
		|| !(setting.dPostSec > 0.0 && setting.dPostSec <= HS_WAVE_POST_MAX)))
	{
		return EHsAnalResult::BadArgument;
	}
	if (!(dLowCutSec > 0.0) || !std::isfinite(dLowCutSec) || !(setting.dSmoothHz >= 0.0)
		|| !std::isfinite(setting.dSmoothHz))
	{
		return EHsAnalResult::BadArgument;
	}
	// 成分ごとの読み方=============================================================================
	CHsGroupViews	views;
	if (!views.Init(data))
	{
		return EHsAnalResult::NoMemory;
	}
	const double	dTopRate	= data.GetSmpRateHz();
	SComp			aComp[HS_WAVE_COMP];
	for (int c = 0; c < HS_WAVE_COMP; ++c)
	{
		SComp&				comp	= aComp[c];
		const int			nCh		= station.anCh[c];
		const CHsDataMF*	pView	= views.Find(nCh);
		comp.nCh		= nCh;
		comp.pData		= pView ? pView : &data;
		comp.nColumn	= pView ? views.Column(nCh) : nCh;
		comp.nRows		= pView ? pView->GetSteps() : nSteps;
		comp.dOffset	= data.IsGrouped() ? data.GetGroup(data.GetChannelGroup(nCh)).GetOffsetSteps() : 0.0;
		comp.dRate		= ChannelRate(data, nCh);
		comp.dScale		= data.GetChannel(nCh).GetUnit().CompareNoCase("gal") == 0 ? 1.0 : 100.0;
		if (!(comp.dRate > 0.0) || !std::isfinite(comp.dRate) || comp.dRate != ChannelRate(data, station.anCh[0]))
		{
			return EHsAnalResult::BadArgument;
		}
		comp.nShift = std::llround((aComp[0].dOffset - comp.dOffset) * comp.dRate / dTopRate);
	}
	aComp[0].nShift = 0;
	const double	dRate	= aComp[0].dRate;
	const int		nFirst	= aComp[0].nCh;
	// 表示する範囲(最初の成分の行)=================================================================
	const int64_t	nRows	= std::min(aComp[0].nRows, data.RowFrom(nFirst, nSteps));
	const auto		RowOf	= [&](int64_t nPos)
	{
		return std::min(nRows, data.RowFrom(nFirst, std::clamp<int64_t>(nPos, 0, nSteps)));
	};
	int64_t	nExtentTop	= 0;		// 記録がある行
	int64_t	nExtentEnd	= nRows;
	if (!FindExtent(data, aComp, nRows, nExtentTop, nExtentEnd))
	{
		return EHsAnalResult::NoMemory;
	}
	int64_t	nTop	= 0;
	int64_t	nEnd	= nRows;
	if (setting.eRange == EHsWaveRange::View)
	{
		nTop	= RowOf(std::min(nViewStart, nViewEnd));
		nEnd	= RowOf(std::min(std::max(nViewStart, nViewEnd), nSteps) + 1);
	}
	else if (bPWave || (setting.eRange == EHsWaveRange::Auto && !std::isnan(station.dPPos)))
	{
		const double	dP		= station.dPPos;
		const double	dLength	= bPWave ? setting.dPostSec
			: station.dSSec >= 0.0 ? std::max(AUTO_MIN_SEC, 4.0 * (station.dSSec - station.dPSec)) : AUTO_NO_S_SEC;
		const double	dBefore	= bPWave ? setting.dPreSec : std::max(AUTO_PRE_MIN_SEC, 0.1 * dLength);
		const auto		PosOf	= [&](double dSec)
		{
			return std::clamp(dSec * dTopRate, -1.0e15, 1.0e15);
		};
		const int64_t	a		= RowOf(static_cast<int64_t>(std::ceil(PosOf(dP - dBefore))));
		const double	dLast	= std::floor(PosOf(dP + dLength));
		const int64_t	b		= dLast < 0.0 ? 0 : RowOf(static_cast<int64_t>(dLast) + 1);
		// 記録のある所に重ならなければ、記録の全体
		if (std::max(a, nExtentTop) < std::min(b, nExtentEnd))
		{
			nTop	= a;
			nEnd	= b;
		}
		else if (bPWave)
		{
			return EHsAnalResult::NoData;		// 指定の範囲に記録がない
		}
	}
	nTop	= std::max(nTop, nExtentTop);
	nEnd	= std::min(nEnd, nExtentEnd);
	const int64_t	nWant	= nEnd - nTop;
	if (nWant <= 0)
	{
		return EHsAnalResult::NoData;
	}
	if (nWant > HS_WAVE_MAX_POINTS)
	{
		return EHsAnalResult::OutOfRange;
	}
	// 広げた範囲を読む=============================================================================
	const int64_t	nExtend	= static_cast<int64_t>(std::min(std::max(bJma ? 0.0 : dLowCutSec, EXTEND_MIN_SEC) * dRate + 0.5,
		static_cast<double>(HS_WAVE_MAX_POINTS / 2)));
	// 気象庁の方法の漸化式は記録の初めから掛けるので、前は全部読む(長すぎる記録は HS_WAVE_MAX_POINTS 点まで)
	const int64_t	nReadTop	= std::max<int64_t>(0, nTop - (bJma ? HS_WAVE_MAX_POINTS : nExtend));
	const int64_t	nRead		= std::min(nRows, nEnd + nExtend) - nReadTop;
	const int64_t	nPeriodsMax	= PERIODS;
	const int64_t	nTotal		= 4 + nPeriodsMax;
	const auto		Report		= [&](int64_t nDone)
	{
		return !pProgress || pProgress->OnProgress(nDone, nTotal);
	};
	if (!Report(0))
	{
		return EHsAnalResult::Canceled;
	}
	CHsDoubleArray	aRaw[HS_WAVE_COMP];
	for (int c = 0; c < HS_WAVE_COMP; ++c)
	{
		if (!aRaw[c].SetSize(nRead))
		{
			return EHsAnalResult::NoMemory;
		}
		ReadComponent(aComp[c], data.GetChannel(aComp[c].nCh), nReadTop, nRead, aRaw[c].GetData());
	}
	double* const	apRaw[HS_WAVE_COMP]	= { aRaw[0].GetData(), aRaw[1].GetData(), aRaw[2].GetData() };
	// 3成分とも有効な区間のうち、表示の範囲の中が一番長いもの======================================
	const int64_t	nViewTop	= nTop - nReadTop;
	const int64_t	nViewLast	= nEnd - nReadTop;
	int64_t			nRunTop		= 0;
	int64_t			nRunEnd		= 0;
	int64_t			nBest		= 0;
	for (int64_t i = 0; i < nRead;)
	{
		const auto	Valid	= [&](int64_t k)
		{
			return !std::isnan(apRaw[0][k]) && !std::isnan(apRaw[1][k]) && !std::isnan(apRaw[2][k]);
		};
		if (!Valid(i))
		{
			++i;
			continue;
		}
		int64_t	j	= i + 1;
		while (j < nRead && Valid(j))
		{
			++j;
		}
		const int64_t	nUse	= std::min(j, nViewLast) - std::max(i, nViewTop);
		if (nUse > nBest)
		{
			nBest	= nUse;
			nRunTop	= i;
			nRunEnd	= j;
		}
		i = j;
	}
	const int64_t	nShindo	= std::max<int64_t>(1, std::llround(std::min(0.3 * dRate, 1.0e12)));
	if (nBest < std::max(HS_SEISMIC_MIN_POINTS, nShindo))
	{
		return EHsAnalResult::NoData;
	}
	const int64_t	nCount	= nRunEnd - nRunTop;			// 計算する点数
	const int64_t	nFrom	= std::max<int64_t>(0, nViewTop - nRunTop);		// その中の、表示する最初の点
	const int64_t	nUse	= nBest;

	HsWaveResult	work;
	work.dRate		= dRate;
	work.dStartSec	= static_cast<double>(data.IsGrouped()
		? data.GetGroup(data.GetChannelGroup(nFirst)).RowStart(nReadTop + nRunTop + nFrom)
		: nReadTop + nRunTop + nFrom) / dTopRate;
	work.bPartial	= nUse < nWant;
	// 時間軸。自動で P波が記録の少し前なら、そこから始めて P波を図に入れる
	work.dAxisStart	= bPWave ? station.dPPos - setting.dPreSec : work.dStartSec;
	work.dAxisEnd	= bPWave ? station.dPPos + setting.dPostSec : work.dStartSec + static_cast<double>(nUse - 1) / dRate;
	if (setting.eRange == EHsWaveRange::Auto && station.dPPos < work.dAxisStart
		&& work.dAxisStart - station.dPPos <= AUTO_BLANK_SEC)
	{
		work.dAxisStart = station.dPPos - AUTO_BLANK_PRE_SEC;
	}
	work.bJma		= bJma;
	// 向きを直す===================================================================================
	double	adAzimuth[3];
	double	adDip[3];
	double	aadMatrix[3][3];
	if (setting.bRotate && GetDirections(data, station.anCh, adAzimuth, adDip)
		&& HsOrientMatrix(adAzimuth, adDip, aadMatrix))
	{
		for (int64_t i = nRunTop; i < nRunEnd; ++i)
		{
			const double	a	= apRaw[0][i];
			const double	b	= apRaw[1][i];
			const double	c	= apRaw[2][i];
			for (int k = 0; k < HS_WAVE_COMP; ++k)
			{
				apRaw[k][i] = aadMatrix[k][0] * a + aadMatrix[k][1] * b + aadMatrix[k][2] * c;
			}
		}
		work.bRotated = true;
	}
	else
	{
		work.bRotated = station.bNorthEast && IsAxis(data, station.anCh[HS_WAVE_NS], 0.0)
			&& IsAxis(data, station.anCh[HS_WAVE_EW], 90.0);
	}
	if (!Report(1))
	{
		return EHsAnalResult::Canceled;
	}
	// 波形=========================================================================================
	const int		nWaveThreads	= HsPickThreads(nThreads, nCount * HS_WAVE_COMP, WORK_PER_THREAD);
	CHsDoubleArray	aFiltered[HS_WAVE_COMP];
	bool			bOk				= HsParallelInvoke(HS_WAVE_COMP, nWaveThreads, [&](int64_t c, int)
	{
		try
		{
			return CalcComponent(apRaw[c] + nRunTop, nCount, nFrom, nUse, dRate, station.bAccel, bJma, dLowCutSec,
				work.adAcc[c], work.adVel[c], work.adDisp[c], aFiltered[c]);
		}
		catch (const std::exception&)
		{
			return false;
		}
	});
	if (!bOk)
	{
		return EHsAnalResult::NoMemory;
	}
	for (int c = 0; c < HS_WAVE_COMP; ++c)
	{
		if (!bJma)
		{
			aRaw[c].RemoveAll();		// 気象庁の方法は、後で基準を求める
		}
		work.adMaxAcc[c]	= MaxAbs(work.adAcc[c]);
		work.adMaxVel[c]	= MaxAbs(work.adVel[c]);
		work.adMaxDisp[c]	= MaxAbs(work.adDisp[c]);
	}
	const double*	apAcc[HS_WAVE_COMP]	= { work.adAcc[0].GetData(), work.adAcc[1].GetData(), work.adAcc[2].GetData() };
	for (int64_t i = 0; i < nUse; ++i)
	{
		work.dMaxVector = std::max(work.dMaxVector, std::sqrt(apAcc[0][i] * apAcc[0][i] + apAcc[1][i] * apAcc[1][i]
			+ apAcc[2][i] * apAcc[2][i]));
	}
	if (!Report(2))
	{
		return EHsAnalResult::Canceled;
	}
	// 震度=========================================================================================
	{
		CHsDoubleArray	aSum;
		if (!aSum.SetSize(nCount) || !work.adIntensity.SetSize(nUse))
		{
			return EHsAnalResult::NoMemory;
		}
		HsVectorSum(aFiltered[0].GetData(), aFiltered[1].GetData(), aFiltered[2].GetData(), nCount, aSum.GetData());
		for (CHsDoubleArray& a : aFiltered)
		{
			a.RemoveAll();
		}
		if (!HsIntensityOf(aSum.GetData() + nFrom, nUse, dRate, work.dIntensity)
			|| !HsIntensitySeries(aSum.GetData() + nFrom, nUse, dRate, HS_WAVE_WINDOW_SEC, work.adIntensity.GetData(),
				work.dMaxShort))
		{
			return EHsAnalResult::NoMemory;
		}
	}
	if (!Report(3))
	{
		return EHsAnalResult::Canceled;
	}
	// 気象庁の方法は加速度を記録のまま持つので、スペクトルは基準を引いた写しで求める
	CHsDoubleArray	aShifted[HS_WAVE_COMP];
	for (int c = 0; bJma && c < HS_WAVE_COMP; ++c)
	{
		if (!aShifted[c].SetSize(nUse))
		{
			return EHsAnalResult::NoMemory;
		}
		const double	dBase	= HsJmaBaseline(apRaw[c] + nRunTop, nCount, dRate);
		const double	dShift	= station.bAccel ? dBase : 0.0;		// 速度計は微分した値に偏りがない
		for (int64_t i = 0; i < nUse; ++i)
		{
			aShifted[c][i] = apAcc[c][i] - dShift;
		}
		apAcc[c] = aShifted[c].GetData();
	}
	// フーリエスペクトル===========================================================================
	CHsDoubleArray	aFreq[HS_WAVE_COMP];
	bOk = HsParallelInvoke(HS_WAVE_COMP, nWaveThreads, [&](int64_t c, int)
	{
		try
		{
			return HsFourierSpectrum(apAcc[c], nUse, dRate, setting.dSmoothHz, aFreq[c], work.adFourier[c]);
		}
		catch (const std::exception&)
		{
			return false;
		}
	});
	if (!bOk)
	{
		return EHsAnalResult::NoMemory;
	}
	work.adFreq = std::move(aFreq[0]);
	if (!Report(4))
	{
		return EHsAnalResult::Canceled;
	}
	// 応答スペクトル===============================================================================
	const double	dLength	= static_cast<double>(nUse) / dRate;
	for (int i = 0; i < PERIODS; ++i)
	{
		const double	dPeriod	= PERIOD_MIN * std::pow(PERIOD_MAX / PERIOD_MIN, static_cast<double>(i) / (PERIODS - 1));
		if (dPeriod >= PERIOD_STEPS / dRate && dPeriod <= dLength && work.adPeriod.Add(dPeriod) < 0)
		{
			return EHsAnalResult::NoMemory;
		}
	}
	const int64_t	nPeriods	= work.adPeriod.GetSize();
	for (CHsDoubleArray& a : work.adResponse)
	{
		if (!a.SetSize(nPeriods))
		{
			return EHsAnalResult::NoMemory;
		}
	}
	if (!work.adHorizontal.SetSize(nPeriods))
	{
		return EHsAnalResult::NoMemory;
	}
	const int		nUseThreads	= HsPickThreads(nThreads, nPeriods * nUse, WORK_PER_THREAD);
	const int64_t	nBatch		= std::max(nUseThreads, 1) * int64_t{ 4 };
	for (int64_t nDone = 0; nDone < nPeriods; nDone += nBatch)
	{
		HsParallelInvoke(std::min(nBatch, nPeriods - nDone), nUseThreads, [&](int64_t j, int)
		{
			const int64_t	i		= nDone + j;
			const double	dPeriod	= work.adPeriod[i];
			Response2(apAcc[HS_WAVE_NS], apAcc[HS_WAVE_EW], nUse, dRate, dPeriod, HS_WAVE_DAMPING,
				work.adResponse[HS_WAVE_NS][i], work.adResponse[HS_WAVE_EW][i], work.adHorizontal[i]);
			work.adResponse[HS_WAVE_UD][i] = HsResponseVelocity(apAcc[HS_WAVE_UD], nullptr, nUse, dRate, dPeriod,
				HS_WAVE_DAMPING);
			return true;
		});
		if (!Report(4 + std::min(nDone + nBatch, nPeriods)))
		{
			return EHsAnalResult::Canceled;
		}
	}
	if (nPeriods < nPeriodsMax && !Report(nTotal))
	{
		return EHsAnalResult::Canceled;
	}
	result = std::move(work);
	return EHsAnalResult::Ok;
}
