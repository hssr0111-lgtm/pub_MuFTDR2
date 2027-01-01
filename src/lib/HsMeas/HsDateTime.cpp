//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsDateTime.cpp
//	目的		:	データの位置の日時と経過時間の文字列化、時間帯の指定
//	作成		:	2026/12/29	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "lib/HsMeas/HsDateTime.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstring>
#include <ctime>

#include "lib/HsMeas/HsTmdFormat.h"

namespace
{
	constexpr int64_t	NS				= 1000000000;			// 1秒のナノ秒
	constexpr int64_t	DAY_SEC			= 86400;				// 1日の秒数
	constexpr int64_t	ELAPSED_MAX		= 4000000000000000000;	// 経過時間の上限 [ns](約126年)
	constexpr int64_t	MANTISSA_MAX	= 1000000000;			// 周波数の仮数の上限(float の最短の表記は9桁まで)
	constexpr int		PATTERN_MAX		= 64;					// 形式の指定の長さの上限

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	周波数の10進の表記。値は nMantissa × 10^nExp
	//-----------------------------------------------------------------------------------------------------------------
	struct Decimal
	{
		int64_t		nMantissa	= 0;	// 仮数
		int			nExp		= 0;	// 指数。正の値は仮数に掛けて 0 にしてある
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ToDecimal
	// [機能]	float の周波数を、往復できる最短の10進数にする
	// [引数]	fRate	: 周波数
	//			dec		: 出力先
	// [戻値]	false:正の有限の値でないか、1e9 を超える整数
	// [備考]	0.1f は 0.100000001… ではなく 0.1 とする。長いデータで時刻がずれないようにするため
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool ToDecimal(float fRate, Decimal& dec)
	{
		if (!(fRate > 0.0f) || !std::isfinite(fRate))
		{
			return false;
		}
		char		sz[64];
		const auto	res	= std::to_chars(sz, sz + sizeof(sz), fRate, std::chars_format::scientific);
		// 仮数部の数字を整数にして、小数点より後の桁数を指数から引く
		const char*	p		= sz;
		int64_t		n		= 0;
		int			nFract	= 0;
		for (bool bPoint = false; p < res.ptr && *p != 'e'; ++p)
		{
			if (*p == '.')
			{
				bPoint = true;
				continue;
			}
			n		= n * 10 + (*p - '0');
			nFract	+= bPoint ? 1 : 0;
		}
		++p;								// 'e'
		const bool	bMinus	= *p == '-';
		int			nExp	= 0;
		for (++p; p < res.ptr; ++p)
		{
			nExp = nExp * 10 + (*p - '0');
		}
		nExp = (bMinus ? -nExp : nExp) - nFract;
		for (; nExp > 0; --nExp)
		{
			n *= 10;
			if (n > MANTISSA_MAX)
			{
				return false;
			}
		}
		dec = { n, nExp };
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	RateValue
	// [機能]	周波数を、10進の表記に一番近い double にする
	// [引数]	fRate	: 周波数
	// [戻値]	周波数。正の有限の値でなければ 0
	// [備考]	1e9 を超える値は float のままの値
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double RateValue(float fRate)
	{
		Decimal	dec;
		if (ToDecimal(fRate, dec))
		{
			return static_cast<double>(dec.nMantissa) / std::pow(10.0, -dec.nExp);
		}
		return fRate > 0.0f && std::isfinite(fRate) ? fRate : 0.0;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	UnitNs
	// [機能]	周波数の時間の単位1つ分のナノ秒を返す
	// [引数]	nRateType	: HS_TMD_TIME_xxx
	// [戻値]	ナノ秒。知らない単位は 0
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int64_t UnitNs(int nRateType)
	{
		static constexpr int64_t	UNIT[]	=
		{
			1, 1000, 1000000, NS, 60 * NS, 3600 * NS, DAY_SEC * NS, 7 * DAY_SEC * NS,
		};
		return nRateType >= HS_TMD_TIME_NSEC && nRateType <= HS_TMD_TIME_WEEK ? UNIT[nRateType] : 0;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	DaysFromCivil
	// [機能]	年月日を 1970/01/01 からの日数にする
	// [引数]	nYear, nMonth, nDay	: 年(1 以上)、月(1～12)、日
	// [戻値]	日数
	// [備考]	グレゴリオ暦。3月を年の始めとして数える
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int64_t DaysFromCivil(int nYear, int nMonth, int nDay)
	{
		const int64_t	y		= nMonth <= 2 ? nYear - 1 : nYear;
		const int64_t	nEra	= y / 400;
		const int64_t	yoe		= y - nEra * 400;
		const int64_t	doy		= (153 * (nMonth > 2 ? nMonth - 3 : nMonth + 9) + 2) / 5 + nDay - 1;
		const int64_t	doe		= yoe * 365 + yoe / 4 - yoe / 100 + doy;
		return nEra * 146097 + doe - 719468;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CivilFromDays
	// [機能]	1970/01/01 からの日数を年月日にする
	// [引数]	nDays				: 日数(0 以上)
	//			nYear, nMonth, nDay	: 年月日を返す
	// [戻値]	なし
	// [備考]	DaysFromCivil の逆
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void CivilFromDays(int64_t nDays, int& nYear, int& nMonth, int& nDay)
	{
		const int64_t	z		= nDays + 719468;
		const int64_t	nEra	= z / 146097;
		const int64_t	doe		= z - nEra * 146097;
		const int64_t	yoe		= (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
		const int64_t	doy		= doe - (365 * yoe + yoe / 4 - yoe / 100);
		const int64_t	mp		= (5 * doy + 2) / 153;
		nDay	= static_cast<int>(doy - (153 * mp + 2) / 5 + 1);
		nMonth	= static_cast<int>(mp < 10 ? mp + 3 : mp - 9);
		nYear	= static_cast<int>(yoe + nEra * 400 + (nMonth <= 2 ? 1 : 0));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	StartNs
	// [機能]	計測開始日時を、時間帯を考えない 1970/01/01 からのナノ秒にする
	// [引数]	data	: 対象のデータ
	//			nNs		: 出力先
	// [戻値]	false:開始日時が正しくない(月か日が 0 のものも含む)
	// [備考]	年は 1970～2100(2桁の年は GetStartTime の扱い)
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool StartNs(const CHsDataMF& data, int64_t& nNs)
	{
		int		nYear, nMonth, nDay, nHour, nMin;
		double	dSec;
		if (!data.GetStartTime(nYear, nMonth, nDay, nHour, nMin, dSec) || nYear < 1970 || nMonth < 1 || nDay < 1
			|| !(dSec >= 0.0))
		{
			return false;
		}
		nNs = (DaysFromCivil(nYear, nMonth, nDay) * DAY_SEC + nHour * 3600 + nMin * 60) * NS
			+ std::llround(dSec * 1.0e6) * 1000;
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	AutoDigits
	// [機能]	1点の間隔が分かる、秒未満の桁数を求める
	// [引数]	data	: 対象のデータ
	// [戻値]	0～6
	// [備考]	間隔を割り切れる最小の桁数。6桁までで割り切れなければ、刻みが間隔以下になる最小の桁数
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int AutoDigits(const CHsDataMF& data)
	{
		int64_t	nStep	= 0;
		int64_t	nTwo	= 0;
		if (!HsElapsedNs(data.GetRate(), data.GetRateType(), 1, nStep)
			|| !HsElapsedNs(data.GetRate(), data.GetRateType(), 1000, nTwo))
		{
			return 0;
		}
		int64_t	nUnit	= NS;
		for (int d = 0; d <= CHsDateTimeStyle::SUBSEC_MAX; ++d, nUnit /= 10)
		{
			// 1000点の時間でも割り切れることで、間隔がナノ秒で割り切れないものを除く
			if (nStep % nUnit == 0 && nTwo == nStep * 1000)
			{
				return d;
			}
		}
		nUnit = NS;
		for (int d = 0; d < CHsDateTimeStyle::SUBSEC_MAX; ++d, nUnit /= 10)
		{
			if (nUnit <= nStep)
			{
				return d;
			}
		}
		return CHsDateTimeStyle::SUBSEC_MAX;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDateTimeStyle::SetPattern
// [機能]	YYYY MM DD HH MM SS を並べた形式を、表示の形式にする
// [引数]	pszPattern	: 形式(UTF-8)。ほかの文字はそのまま出す
// [戻値]	false:空、長すぎる、制御文字(タブと改行を含む)がある、または日時の指定が1つもない
// [備考]	MM は、直前の指定が HH か、直後の指定が SS なら分、ほかは月
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsDateTimeStyle::SetPattern(const char* pszPattern)
{
	static const char* const	TOKEN[]	= { "YYYY", "MM", "DD", "HH", "SS" };
	static const char* const	CODE[]	= { "%Y", "%m", "%d", "%H", "%S" };
	enum { NONE = -1, TOKEN_MM = 1, TOKEN_HH = 3, TOKEN_SS = 4 };
	if (!pszPattern || std::strlen(pszPattern) > PATTERN_MAX)
	{
		return false;
	}
	// 位置 p にある指定の番号
	const auto	Find	= [](const char* p)
	{
		for (int i = 0; i < 5; ++i)
		{
			if (std::strncmp(p, TOKEN[i], std::strlen(TOKEN[i])) == 0)
			{
				return i;
			}
		}
		return static_cast<int>(NONE);
	};
	CHsString	str;
	int			nPrev	= NONE;		// 直前の指定
	for (const char* p = pszPattern; *p != '\0'; )
	{
		const int	n	= Find(p);
		if (n == NONE)
		{
			if (static_cast<unsigned char>(*p) < 0x20)
			{
				return false;
			}
			if (*p == '%')
			{
				str += '%';
			}
			str += *p++;
			continue;
		}
		p += std::strlen(TOKEN[n]);
		if (n == TOKEN_MM)
		{
			// 後ろの最初の指定を調べる
			const char*	q	= p;
			while (*q != '\0' && Find(q) == NONE)
			{
				++q;
			}
			str += nPrev == TOKEN_HH || (*q != '\0' && Find(q) == TOKEN_SS) ? "%M" : "%m";
		}
		else
		{
			str += CODE[n];
		}
		nPrev = n;
	}
	if (nPrev == NONE)
	{
		return false;
	}
	m_strFormat = str;
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDateTimeStyle::SetStrftime
// [機能]	strftime の形の形式を、表示の形式にする
// [引数]	pszFormat	: 形式(UTF-8)
// [戻値]	false:空、制御文字がある、扱えない指定(月の名前など)がある、または指定が1つもない
// [備考]	%- と %# の指定の文字は無視する
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsDateTimeStyle::SetStrftime(const char* pszFormat)
{
	if (!pszFormat)
	{
		return false;
	}
	CHsString	str;
	bool		bCode	= false;
	for (const char* p = pszFormat; *p != '\0'; ++p)
	{
		if (static_cast<unsigned char>(*p) < 0x20)
		{
			return false;
		}
		str += *p;
		if (*p != '%')
		{
			continue;
		}
		++p;
		if (*p == '-' || *p == '#')
		{
			++p;
		}
		if (*p == '\0' || !std::strchr("YymdeHkIlMSp%", *p))
		{
			return false;
		}
		str		+= *p;
		bCode	= bCode || *p != '%';
	}
	if (!bCode)
	{
		return false;
	}
	m_strFormat = str;
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsParseTimeZone
// [機能]	時間帯の指定の文字列を読む
// [引数]	pszText	: "local"、"UTC"、"+09:00" の形
//			zone	: 出力先
// [戻値]	false:読めない。zone は変えない
// [備考]	差は ±18:00 まで
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsParseTimeZone(const char* pszText, HsTimeZone& zone)
{
	CHsString	str	= pszText;
	str.Trim();
	if (str.CompareNoCase("local") == 0)
	{
		zone = { true, 0 };
		return true;
	}
	if (str.CompareNoCase("UTC") == 0)
	{
		zone = { false, 0 };
		return true;
	}
	// ±hh:mm
	const auto	Digit	= [&str](int i) { return str[i] >= '0' && str[i] <= '9' ? str[i] - '0' : -100; };
	if (str.GetLength() != 6 || (str[0] != '+' && str[0] != '-') || str[3] != ':')
	{
		return false;
	}
	const int	nHour	= Digit(1) * 10 + Digit(2);
	const int	nMin	= Digit(4) * 10 + Digit(5);
	if (nHour < 0 || nMin < 0 || nMin > 59 || nHour * 60 + nMin > 18 * 60)
	{
		return false;
	}
	zone = { false, (str[0] == '-' ? -1 : 1) * (nHour * 60 + nMin) };
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsZoneOffsetSec
// [機能]	指定の時刻での、時間帯の UTC との差を返す
// [引数]	zone	: 時間帯
//			nUtcSec	: 1970/01/01 からの秒(UTC)
// [戻値]	差 [秒]
// [備考]	local で、C の関数が扱えない時刻(Windows の 1970年より前)は、1970/01/01 の差
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int HsZoneOffsetSec(const HsTimeZone& zone, int64_t nUtcSec)
{
	if (!zone.bLocal)
	{
		return zone.nOffsetMin * 60;
	}
	std::time_t	t	= static_cast<std::time_t>(nUtcSec);
	std::tm		tmLocal	= {};
#ifdef _WIN32
	if (localtime_s(&tmLocal, &t) != 0)
	{
		t = DAY_SEC;
		if (localtime_s(&tmLocal, &t) != 0)
		{
			return 0;
		}
	}
#else
	if (!localtime_r(&t, &tmLocal))
	{
		return 0;
	}
#endif
	const int64_t	nLocal	= DaysFromCivil(tmLocal.tm_year + 1900, tmLocal.tm_mon + 1, tmLocal.tm_mday) * DAY_SEC
		+ tmLocal.tm_hour * 3600 + tmLocal.tm_min * 60 + tmLocal.tm_sec;
	return static_cast<int>(nLocal - static_cast<int64_t>(t));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsElapsedNs
// [機能]	位置の経過時間を整数の計算で求める
// [引数]	fRate		: 周波数(nRateType の単位あたりの点数)
//			nRateType	: HS_TMD_TIME_xxx
//			nPos		: データ番号(0 以上)
//			nNs			: 経過時間 [ns] の出力先
// [戻値]	false:周波数か単位が扱えないか、nPos が負か、約126年を超える
// [備考]	nPos / 周波数 を、商と余りに分けて掛けるので、途中であふれず、累積の誤差もない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsElapsedNs(float fRate, int nRateType, int64_t nPos, int64_t& nNs)
{
	Decimal			dec;
	const int64_t	nUnit	= UnitNs(nRateType);
	if (nUnit == 0 || nPos < 0 || !ToDecimal(fRate, dec))
	{
		return false;
	}
	// nPos × nUnit / 仮数。仮数は 1e9 以下なので、余り同士の積は int64 に収まる
	const int64_t	m		= dec.nMantissa;
	const int64_t	q		= nPos / m;
	const int64_t	r		= nPos % m;
	if (q > ELAPSED_MAX / nUnit)
	{
		return false;
	}
	const int64_t	nLow	= r * (nUnit % m);
	int64_t			nValue	= q * nUnit + r * (nUnit / m) + nLow / m;
	int64_t			nRest	= nLow % m;
	// 仮数の指数の分は、筆算で1桁ずつ増やす
	for (int i = dec.nExp; i < 0; ++i)
	{
		if (nValue > ELAPSED_MAX / 10)
		{
			return false;
		}
		nRest	*= 10;
		nValue	= nValue * 10 + nRest / m;
		nRest	%= m;
	}
	nValue += nRest * 2 >= m ? 1 : 0;
	if (nValue > ELAPSED_MAX)
	{
		return false;
	}
	nNs = nValue;
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsHasDateTime
// [機能]	データに、日時を作れる開始日時があるかを調べる
// [引数]	data	: 対象のデータ
// [戻値]	true:ある
// [備考]	周波数が正でないデータは false
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsHasDateTime(const CHsDataMF& data)
{
	int64_t	nStart	= 0;
	int64_t	nNs		= 0;
	return StartNs(data, nStart) && HsElapsedNs(data.GetRate(), data.GetRateType(), 0, nNs);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsFormatDateTime
// [機能]	位置の日時を文字列にする
// [引数]	data	: 対象のデータ
//			nPos	: データ番号
//			style	: 表示の形式
// [戻値]	日時の文字列。開始日時が正しくないか、経過時間が求められなければ空
// [備考]	秒未満の桁があればその桁で四捨五入して繰り上げる。桁がなければ切り捨て(時計の表示と同じ)
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString HsFormatDateTime(const CHsDataMF& data, int64_t nPos, const CHsDateTimeStyle& style)
{
	int64_t	nElapsed	= 0;
	return HsElapsedNs(data.GetRate(), data.GetRateType(), nPos, nElapsed)
		? HsFormatElapsedDateTime(data, nElapsed, style) : CHsString();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsFormatElapsedDateTime
// [機能]	開始日時からの経過時間の日時を文字列にする
// [引数]	data		: 対象のデータ
//			nElapsedNs	: 開始日時からの時間 [ns]。負は開始より前
//			style		: 表示の形式
// [戻値]	日時の文字列。開始日時が正しくないか、1970年より前になれば空
// [備考]	丸め方は HsFormatDateTime と同じ
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString HsFormatElapsedDateTime(const CHsDataMF& data, int64_t nElapsedNs, const CHsDateTimeStyle& style)
{
	// 時刻を求める=================================================================================
	int64_t	nStart		= 0;
	if (!StartNs(data, nStart) || nElapsedNs < -nStart)
	{
		return CHsString();
	}
	const int	nDigits	= style.m_nSubSecond == CHsDateTimeStyle::SUBSEC_AUTO ? AutoDigits(data)
		: std::clamp(style.m_nSubSecond, 0, CHsDateTimeStyle::SUBSEC_MAX);
	int64_t		nUnit	= NS;		// 表示する一番小さい刻み [ns]
	for (int i = 0; i < nDigits; ++i)
	{
		nUnit /= 10;
	}
	int64_t	nTime	= nStart + nElapsedNs;
	if (nDigits > 0)
	{
		nTime += nUnit / 2;			// 年月日に分ける前に丸めて、繰り上がりを正しくする
	}
	// 年月日と時分秒に分ける=======================================================================
	const int64_t	nSecAll	= nTime / NS;
	const int		nSec	= static_cast<int>(nSecAll % DAY_SEC);
	const int		nHour	= nSec / 3600;
	const int		nHour12	= nHour % 12 == 0 ? 12 : nHour % 12;
	int				nYear, nMonth, nDay;
	CivilFromDays(nSecAll / DAY_SEC, nYear, nMonth, nDay);
	// 形式に合わせて並べる=========================================================================
	CHsString	str;
	for (const char* p = style.m_strFormat.GetData(); *p != '\0'; ++p)
	{
		if (*p != '%' || p[1] == '\0')
		{
			str += *p;
			continue;
		}
		switch (*++p)
		{
		case 'Y':	str.AppendFormat("%04d", nYear);				break;
		case 'y':	str.AppendFormat("%02d", nYear % 100);			break;
		case 'm':	str.AppendFormat("%02d", nMonth);				break;
		case 'd':	str.AppendFormat("%02d", nDay);					break;
		case 'e':	str.AppendFormat("%2d", nDay);					break;
		case 'H':	str.AppendFormat("%02d", nHour);				break;
		case 'k':	str.AppendFormat("%2d", nHour);					break;
		case 'I':	str.AppendFormat("%02d", nHour12);				break;
		case 'l':	str.AppendFormat("%2d", nHour12);				break;
		case 'M':	str.AppendFormat("%02d", nSec / 60 % 60);		break;
		case 'p':	str += nHour < 12 ? "AM" : "PM";				break;
		case 'S':
			str.AppendFormat("%02d", nSec % 60);
			if (nDigits > 0)
			{
				str.AppendFormat(".%0*lld", nDigits, static_cast<long long>(nTime % NS / nUnit));
			}
			break;
		default:	str += *p;										break;
		}
	}
	return str;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsTimeValue
// [機能]	位置の経過時間を、サンプリングの単位で返す
// [引数]	data	: 対象のデータ
//			nPos	: データ番号
// [戻値]	経過時間。周波数が正でないか nPos が負なら 0
// [備考]	周波数は10進の表記の値(0.1f は 0.1)
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
double HsTimeValue(const CHsDataMF& data, int64_t nPos)
{
	const double	dRate	= RateValue(data.GetRate());
	return dRate > 0.0 && nPos > 0 ? static_cast<double>(nPos) / dRate : 0.0;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsTimeStep
// [機能]	1点の時間を、サンプリングの単位で返す
// [引数]	data	: 対象のデータ
// [戻値]	時間。周波数が正でなければ 0
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
double HsTimeStep(const CHsDataMF& data)
{
	const double	dRate	= RateValue(data.GetRate());
	return dRate > 0.0 ? 1.0 / dRate : 0.0;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsTimeDigits
// [機能]	隣の値と区別できる %g の有効桁数を求める
// [引数]	dValue	: 表示する値
//			dStep	: 隣の値との差
// [戻値]	6～15。6桁で区別できる間は 6(今までと同じ表示)
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int HsTimeDigits(double dValue, double dStep)
{
	const double	dAbs	= std::fabs(dValue);
	const double	dDiff	= std::fabs(dStep);
	if (!(dAbs > 0.0) || !(dDiff > 0.0) || !std::isfinite(dAbs) || !std::isfinite(dDiff))
	{
		return 6;
	}
	// 値の一番上の桁から、差の一番上の桁まで
	const double	dDigits	= std::floor(std::log10(dAbs)) - std::floor(std::log10(dDiff) + 1.0e-9) + 1.0;
	return static_cast<int>(std::clamp(dDigits, 6.0, 15.0));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsStartTimeNs
// [機能]	開始日時を、時間帯を考えない 1970/01/01 からのナノ秒にする
// [引数]	data	: 対象のデータ
//			nNs		: 出力先
// [戻値]	false:開始日時が正しくない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsStartTimeNs(const CHsDataMF& data, int64_t& nNs)
{
	return StartNs(data, nNs);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsStartTimeText
// [機能]	ナノ秒を、TMD の開始日時の形にする
// [引数]	nNs	: 1970/01/01 からのナノ秒
// [戻値]	YYYY/MM/DD-hh:mm:ss。負は空
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString HsStartTimeText(int64_t nNs)
{
	CHsString	str;
	if (nNs >= 0)
	{
		const int64_t	nSec	= nNs / NS;
		const int		nDay	= static_cast<int>(nSec % DAY_SEC);
		int				nYear, nMonth, nDate;
		CivilFromDays(nSec / DAY_SEC, nYear, nMonth, nDate);
		str.Format("%04d/%02d/%02d-%02d:%02d:%02d", nYear, nMonth, nDate, nDay / 3600, nDay / 60 % 60, nDay % 60);
	}
	return str;
}
