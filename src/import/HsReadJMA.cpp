//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ取込み）
//	ファイル名	:	HsReadJMA.cpp
//	目的		:	気象庁の強震観測データ(CSV。1ファイルが1地点の3成分)の取込み。
//					1行目が "SITE CODE"、2～6行目が位置、周波数、単位、開始日時、7行目が成分名で、8行目からデータ。
//					同じフォルダーの earthquake.txt があれば、震源の項目はそれを先に使い、なければ1行目から取る。
//					加速度(CSV のまま)に、速度、変位、合成加速度、震度を計算して加える(JMA.cfg の [CALC])。
//					欠測は -FLT_MAX。数でない値と足りない欄は欠測にする。改行のない最後の行は読まない(MF_TXT と同じ)
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <algorithm>
#include <cfloat>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "core/HsSeismicCalc.h"
#include "import/HsImportCfg.h"
#include "import/HsImportCommon.h"
#include "lib/HsMeas/HsEpicenter.h"
#include "lib/base/HsConv.h"
#include "lib/base/HsFile.h"
#include "lib/base/HsParallel.h"

namespace
{
	constexpr char		NETWORK[]			= "JMA";			// TAG の網の名前
	constexpr char		SIGNATURE[]			= "SITE CODE";		// 1行目の先頭
	constexpr char		DEVICE[]			= "JMA";			// ヘッダーの装置名
	constexpr char		CFG_NAME[]			= "JMA.cfg";
	constexpr char		EARTHQUAKE_NAME[]	= "earthquake.txt";
	constexpr int64_t	PROBE_SIZE			= 64;				// 形式を調べる前に読む byte 数
	constexpr int		COMPS				= 3;				// NS, EW, UD
	constexpr int64_t	ROW_MAX				= int64_t{ 1 } << 24;	// データの行数の上限
	constexpr double	RATE_MAX			= 10000.0;			// 周波数の上限 [Hz]
	constexpr float		MISSING				= -FLT_MAX;			// 欠測の値
	constexpr int		OFFSET_MIN			= 540;				// 日本時間と UTC の差 [分]
	constexpr int64_t	DAY_SEC				= 86400;
	constexpr int64_t	EXCEL_EPOCH_DAYS	= 25569;			// Excel の日付の通し値の 1970/01/01
	constexpr int64_t	ROWS_PER_REPORT		= 1000;				// 進捗を通知する行の間隔
	constexpr int64_t	POINTS_PER_THREAD	= 1 << 16;
	constexpr double	SHINDO_SEC			= 0.3;				// 震度が求まる区間の下限 [s]
	constexpr int		YEAR_MIN			= 1900;				// 日時に使える年の範囲
	constexpr int		YEAR_MAX			= 2100;
	constexpr int		ZONE_MIN			= -12 * 60;			// 時差の範囲 [分]
	constexpr int		ZONE_MAX			= 14 * 60;
	constexpr double	DEPTH_MIN			= -10.0;			// 震源の深さの範囲 [km]
	constexpr double	DEPTH_MAX			= 1000.0;
	constexpr double	MAG_MIN				= -5.0;				// マグニチュードの範囲
	constexpr double	MAG_MAX				= 10.0;

	// 成分の名前(TAG の末尾)と、向き(方位と下向きが正の傾き)
	constexpr const char*	CHANNEL_CODE[COMPS]	= { "HNN", "HNE", "HNZ" };
	constexpr const char*	COMP_NAME[COMPS]	= { "NS", "EW", "UD" };
	constexpr double		AZIMUTH[COMPS]		= { 0.0, 90.0, 0.0 };
	constexpr double		DIP[COMPS]			= { 0.0, 0.0, -90.0 };

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	cfg の内容
	//-----------------------------------------------------------------------------------------------------------------
	struct Settings
	{
		bool	bVel		= true;
		bool	bDisp		= true;
		bool	bVectorAcc	= true;
		bool	bIntensity	= true;
		double	dWindowSec	= 60.0;		// 震度を求める時間の幅 [s]
	};

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	震源。数の項目は、分からなければ NaN
	//-----------------------------------------------------------------------------------------------------------------
	struct Event
	{
		CHsString	strName;			// UTF-8
		double		dUtc		= NAN;	// 発生時刻。1970/01/01 からの秒
		double		dLat		= NAN;
		double		dLon		= NAN;
		double		dDepth		= NAN;	// [km]
		double		dMag		= NAN;
		double		dDistKm		= NAN;	// earthquake.txt の station の行の震央距離

		bool		IsEmpty() const
		{
			return strName.IsEmpty() && std::isnan(dUtc) && std::isnan(dLat) && std::isnan(dLon)
				&& std::isnan(dDepth) && std::isnan(dMag);
		}
	};

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	先頭の7行の内容
	//-----------------------------------------------------------------------------------------------------------------
	struct Header
	{
		CHsString	strCode;			// 観測点コード
		CHsString	strSite;			// 地点名
		double		dLat		= 0.0;
		double		dLon		= 0.0;
		double		dRate		= 0.0;
		int			anTime[6]	= {};	// 年月日時分秒(日本時間)
		int			nCenti		= 0;	// 秒の 1/100
		Event		event;				// 1行目の震源
	};

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	出力する1チャンネル
	//-----------------------------------------------------------------------------------------------------------------
	enum EKind
	{
		KIND_ACC,
		KIND_VEL,
		KIND_DISP,
		KIND_VECTOR,
		KIND_INTENSITY
	};

	struct Output
	{
		EKind			eKind	= KIND_ACC;
		int				nComp	= 0;		// 成分。合成と震度は 0
		CHsArray<float>	afValue;
	};

	// 空白とタブを飛ばす
	const char* SkipSpace(const char* p)
	{
		while (*p == ' ' || *p == '\t')
		{
			++p;
		}
		return p;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ToNumber
	// [機能]	文字列の全体を数にする
	// [引数]	pFirst, pEnd	: 文字列(前後の空白はなし)
	//			dValue			: 値の出力先
	// [戻値]	true:数(有限で、float の範囲の中)
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool ToNumber(const char* pFirst, const char* pEnd, double& dValue)
	{
		if (pFirst < pEnd && *pFirst == '+')
		{
			++pFirst;
		}
		double						d		= 0.0;
		const std::from_chars_result	result	= std::from_chars(pFirst, pEnd, d);
		if (pFirst >= pEnd || result.ec != std::errc() || result.ptr != pEnd || !(std::fabs(d) < FLT_MAX))
		{
			return false;
		}
		dValue = d;
		return true;
	}

	// 前後の空白を除いた文字列全体を数にする
	bool ToNumber(const CHsString& str, double& dValue)
	{
		CHsString	s	= str;
		s.Trim();
		return ToNumber(s.GetData(), s.GetData() + s.GetLength(), dValue);
	}

	// 行の終わりの空白とカンマを除く(表計算ソフトで保存した行)
	CHsString TrimTail(const CHsString& str)
	{
		CHsString	s	= str;
		s.TrimRight(" \t,\r");
		return s;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	KeyValue
	// [機能]	"キー= 値" の行の値を得る
	// [引数]	strLine	: 行
	//			pszKey	: キー。後ろに '.' があってもよい("LAT.=")
	//			strValue: 値(前後の空白とカンマを除く)
	// [戻値]	true:形が合う
	// [備考]	行の先頭の空白は許す
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool KeyValue(const CHsString& strLine, const char* pszKey, CHsString& strValue)
	{
		const CHsString	str		= TrimTail(strLine);
		const char*		p		= SkipSpace(str.GetData());
		const size_t	nLen	= std::strlen(pszKey);
		if (std::strncmp(p, pszKey, nLen) != 0)
		{
			return false;
		}
		p = SkipSpace(p + nLen);
		if (*p == '.')
		{
			p = SkipSpace(p + 1);
		}
		if (*p != '=')
		{
			return false;
		}
		strValue = SkipSpace(p + 1);
		return true;
	}

	// 緯度か経度の行
	bool ReadAngle(const CHsString& strLine, const char* pszKey, double dMax, double& dValue)
	{
		CHsString	str;
		return KeyValue(strLine, pszKey, str) && ToNumber(str, dValue) && std::fabs(dValue) <= dMax;
	}

	// 1970/01/01 からの日数
	int64_t DaysFromCivil(int nYear, int nMonth, int nDay)
	{
		const int	y		= nMonth <= 2 ? nYear - 1 : nYear;
		const int	nEra	= (y >= 0 ? y : y - 399) / 400;
		const int	nYoe	= y - nEra * 400;
		const int	nDoy	= (153 * (nMonth > 2 ? nMonth - 3 : nMonth + 9) + 2) / 5 + nDay - 1;
		const int	nDoe	= nYoe * 365 + nYoe / 4 - nYoe / 100 + nDoy;
		return int64_t{ nEra } * 146097 + nDoe - 719468;
	}

	// 1970/01/01 からの日数の年月日
	void CivilFromDays(int64_t nDays, int& nYear, int& nMonth, int& nDay)
	{
		const int64_t	z		= nDays + 719468;
		const int64_t	nEra	= (z >= 0 ? z : z - 146096) / 146097;
		const int64_t	nDoe	= z - nEra * 146097;
		const int64_t	nYoe	= (nDoe - nDoe / 1460 + nDoe / 36524 - nDoe / 146096) / 365;
		const int64_t	nDoy	= nDoe - (365 * nYoe + nYoe / 4 - nYoe / 100);
		const int64_t	mp		= (5 * nDoy + 2) / 153;
		nDay	= static_cast<int>(nDoy - (153 * mp + 2) / 5 + 1);
		nMonth	= static_cast<int>(mp < 10 ? mp + 3 : mp - 9);
		nYear	= static_cast<int>(nYoe + nEra * 400 + (nMonth <= 2 ? 1 : 0));
	}

	// 年の範囲の中の、実在する日付か
	bool IsDate(int nYear, int nMonth, int nDay)
	{
		if (nYear < YEAR_MIN || nYear > YEAR_MAX || nMonth < 1 || nMonth > 12 || nDay < 1 || nDay > 31)
		{
			return false;
		}
		// その月にない日は、次の月の日付になる
		int	y	= 0;
		int	m	= 0;
		int	d	= 0;
		CivilFromDays(DaysFromCivil(nYear, nMonth, nDay), y, m, d);
		return m == nMonth && d == nDay;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ParseStartTime
	// [機能]	INITIAL TIME の値 "年 月 日 時 分 秒 [1/100秒]" を読む
	// [引数]	str		: 値
	//			header	: 読んだ値の出力先
	// [戻値]	true:形が合う
	// [備考]	2桁の年は、70以上を 1900年代、ほかを 2000年代にする
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool ParseStartTime(const CHsString& str, Header& header)
	{
		int			an[7]	= {};
		int			nCount	= 0;
		const char*	p		= str.GetData();
		while (*(p = SkipSpace(p)) != '\0')
		{
			if (nCount >= 7 || *p < '0' || *p > '9')
			{
				return false;
			}
			const std::from_chars_result	result	= std::from_chars(p, p + std::strlen(p), an[nCount]);
			if (result.ec != std::errc() || (*result.ptr != '\0' && *result.ptr != ' ' && *result.ptr != '\t'))
			{
				return false;
			}
			p = result.ptr;
			++nCount;
		}
		if (nCount < 6)
		{
			return false;
		}
		if (an[0] < 100)
		{
			an[0] += an[0] >= 70 ? 1900 : 2000;
		}
		if (!IsDate(an[0], an[1], an[2]) || an[3] > 23 || an[4] > 59 || an[5] > 59 || an[6] > 99)
		{
			return false;
		}
		std::copy(an, an + 6, header.anTime);
		header.nCenti = an[6];
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ParseSite
	// [機能]	1行目を読む
	// [引数]	strLine	: 行
	//			header	: 読んだ値の出力先
	// [戻値]	true:形が合う
	// [備考]	"SITE CODE= コード地点名,震源の緯度,経度,深さ,M,発生時刻(Excel の通し値、日本時間),P,S"。
	//			後ろの項目はない年もある
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool ParseSite(const CHsString& strLine, Header& header)
	{
		CHsString	strValue;
		if (!KeyValue(strLine, SIGNATURE, strValue))
		{
			return false;
		}
		CHsArray<CHsString>	aField;
		HsImportSplit(strValue, ',', aField);
		CHsString	str		= HsImportAt(aField, 0);
		str.Trim();
		int			nCode	= 0;
		while (nCode < str.GetLength() && ((str[nCode] >= '0' && str[nCode] <= '9')
			|| (str[nCode] >= 'A' && str[nCode] <= 'Z') || (str[nCode] >= 'a' && str[nCode] <= 'z')))
		{
			++nCode;
		}
		if (nCode == 0)
		{
			return false;
		}
		header.strCode	= str.Left(nCode);
		header.strSite	= str.Mid(nCode);
		header.strSite.Trim();
		Event&	event	= header.event;
		double	d		= 0.0;
		if (ToNumber(HsImportAt(aField, 1), d) && std::fabs(d) <= 90.0)
		{
			event.dLat = d;
		}
		if (ToNumber(HsImportAt(aField, 2), d) && std::fabs(d) <= 180.0)
		{
			event.dLon = d;
		}
		if (ToNumber(HsImportAt(aField, 3), d) && d >= DEPTH_MIN && d <= DEPTH_MAX)
		{
			event.dDepth = d;
		}
		if (ToNumber(HsImportAt(aField, 4), d) && d >= MAG_MIN && d <= MAG_MAX)
		{
			event.dMag = d;
		}
		if (ToNumber(HsImportAt(aField, 5), d)
			&& d >= static_cast<double>(DaysFromCivil(YEAR_MIN, 1, 1) + EXCEL_EPOCH_DAYS)
			&& d < static_cast<double>(DaysFromCivil(YEAR_MAX + 1, 1, 1) + EXCEL_EPOCH_DAYS))
		{
			event.dUtc = (d - static_cast<double>(EXCEL_EPOCH_DAYS)) * static_cast<double>(DAY_SEC) - OFFSET_MIN * 60.0;
		}
		return true;
	}

	// 7行目の成分名。"NS,EW,UD" か空白区切り
	bool IsComponentLine(const CHsString& strLine)
	{
		const char*	p	= strLine.GetData();
		for (int c = 0; c < COMPS; ++c)
		{
			p = SkipSpace(p);
			while (*p == ',')
			{
				p = SkipSpace(p + 1);
			}
			if (std::strncmp(p, COMP_NAME[c], 2) != 0)
			{
				return false;
			}
			p += 2;
		}
		while (*p == ' ' || *p == '\t' || *p == ',' || *p == '\r')
		{
			++p;
		}
		return *p == '\0';
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ReadHeader
	// [機能]	先頭の7行を読み、この形式かを調べる
	// [引数]	reader	: 開いたファイル
	//			header	: 読んだ値の出力先
	// [戻値]	Ok:この形式、Unsupported:違う、ほか:読込みの失敗
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	EHsImportResult ReadHeader(CHsImportTextReader& reader, Header& header)
	{
		CHsString	astr[7];
		for (CHsString& str : astr)
		{
			if (!reader.ReadLine(str))
			{
				return reader.HasError() ? reader.GetResult() : EHsImportResult::Unsupported;
			}
		}
		CHsString	strRate;
		CHsString	strUnit;
		CHsString	strTime;
		if (!ParseSite(astr[0], header) || !ReadAngle(astr[1], "LAT", 90.0, header.dLat)
			|| !ReadAngle(astr[2], "LON", 180.0, header.dLon) || !KeyValue(astr[3], "SAMPLING RATE", strRate)
			|| !KeyValue(astr[4], "UNIT", strUnit) || !KeyValue(astr[5], "INITIAL TIME", strTime)
			|| strRate.GetLength() < 3 || strRate.Right(2).CompareNoCase("Hz") != 0
			|| !ToNumber(strRate.Left(strRate.GetLength() - 2), header.dRate) || !(header.dRate > 0.0)
			|| header.dRate > RATE_MAX || strUnit.Left(3).CompareNoCase("gal") != 0
			|| !ParseStartTime(strTime, header) || !IsComponentLine(astr[6]))
		{
			return EHsImportResult::Unsupported;
		}
		return EHsImportResult::Ok;
	}

	// データの行に、値の文字がないか(空の行と、カンマだけの行)
	bool IsBlankRow(const CHsString& str)
	{
		const char*	p	= str.GetData();
		while (*p == ' ' || *p == '\t' || *p == ',' || *p == '\r')
		{
			++p;
		}
		return *p == '\0';
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ParseRow
	// [機能]	データの1行を読む
	// [引数]	str		: 行。カンマ区切りか空白区切り
	//			afValue	: 3成分の値。数でない欄と足りない欄は欠測
	// [戻値]	true:3成分とも数
	// [備考]	4列目より後ろは読まない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool ParseRow(const CHsString& str, float (&afValue)[COMPS])
	{
		const bool	bComma	= str.Find(',') >= 0;
		const char*	p		= str.GetData();
		bool		bAll	= true;
		for (int c = 0; c < COMPS; ++c)
		{
			p = SkipSpace(p);
			const char*	pEnd	= p;
			while (*pEnd != '\0' && *pEnd != ',' && *pEnd != '\r' && (bComma || (*pEnd != ' ' && *pEnd != '\t')))
			{
				++pEnd;
			}
			const char*	pLast	= pEnd;
			while (pLast > p && (pLast[-1] == ' ' || pLast[-1] == '\t'))
			{
				--pLast;
			}
			double		d		= 0.0;
			const bool	bOk		= ToNumber(p, pLast, d);
			afValue[c]	= bOk ? static_cast<float>(d) : MISSING;
			bAll		= bAll && bOk;
			p			= *pEnd == ',' ? pEnd + 1 : pEnd;
		}
		return bAll;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ReadRows
	// [機能]	データの行を読む
	// [引数]	reader		: 7行目まで読んだファイル
	//			nLead		: 先頭に置く欠測の点数
	//			aafValue	: 3成分の値
	//			nBad		: 欠測の欄のある行の数
	//			progress	: 進捗の通知
	// [戻値]	Ok、Corrupt(データがない、行が多すぎる、長すぎる行)、NoMemory、ReadError、Canceled
	// [備考]	値のない行は、後ろに値のある行があれば欠測の行にする
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	EHsImportResult ReadRows(CHsImportTextReader& reader, int64_t nLead, CHsArray<float> (&aafValue)[COMPS],
		int64_t& nBad, CHsImportProgress& progress)
	{
		const float	afMissing[COMPS]	= { MISSING, MISSING, MISSING };
		const auto	Add					= [&aafValue](const float (&af)[COMPS])
		{
			return aafValue[0].Add(af[0]) >= 0 && aafValue[1].Add(af[1]) >= 0 && aafValue[2].Add(af[2]) >= 0;
		};
		for (int64_t i = 0; i < nLead; ++i)
		{
			if (!Add(afMissing))
			{
				return EHsImportResult::NoMemory;
			}
		}
		int64_t		nBlank	= 0;		// まだ置いていない、値のない行
		int64_t		nRead	= 0;
		bool		bAny	= false;
		CHsString	str;
		nBad = 0;
		while (reader.ReadLine(str))
		{
			if (++nRead % ROWS_PER_REPORT == 0 && !progress.Notify(reader.GetPos()))
			{
				return EHsImportResult::Canceled;
			}
			if (IsBlankRow(str))
			{
				++nBlank;
				continue;
			}
			if (aafValue[0].GetSize() + nBlank >= ROW_MAX)
			{
				return EHsImportResult::Corrupt;
			}
			for (; nBlank > 0; --nBlank, ++nBad)
			{
				if (!Add(afMissing))
				{
					return EHsImportResult::NoMemory;
				}
			}
			float	af[COMPS];
			nBad	+= ParseRow(str, af) ? 0 : 1;
			bAny	= bAny || af[0] != MISSING || af[1] != MISSING || af[2] != MISSING;
			if (!Add(af))
			{
				return EHsImportResult::NoMemory;
			}
		}
		if (reader.HasError())
		{
			return reader.GetResult();
		}
		return bAny ? EHsImportResult::Ok : EHsImportResult::Corrupt;
	}

	// nMin ～ nMax 桁の数字を読み、p を進める。続けて chNext があれば、それも飛ばす('\0' なら飛ばさない)
	bool ReadDigits(const char*& p, int nMin, int nMax, char chNext, int& nValue)
	{
		int	n	= 0;
		nValue = 0;
		for (; n < nMax && *p >= '0' && *p <= '9'; ++n, ++p)
		{
			nValue = nValue * 10 + (*p - '0');
		}
		if (n < nMin || (chNext != '\0' && *p != chNext))
		{
			return false;
		}
		p += chNext != '\0' ? 1 : 0;
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ParseZone
	// [機能]	日時の後ろの時差を読む
	// [引数]	p		: 秒の後ろから、文字列の終わりまで
	//			nOffset	: UTC との差 [分]
	// [戻値]	true:空(日本時間)、"Z"、範囲の中の "±HH:MM" か "±HHMM"
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool ParseZone(const char* p, int& nOffset)
	{
		if (*p == '\0')
		{
			nOffset = OFFSET_MIN;
			return true;
		}
		if (std::strcmp(p, "Z") == 0)
		{
			nOffset = 0;
			return true;
		}
		const int	nSign	= *p == '-' ? -1 : 1;
		if (*p != '+' && *p != '-')
		{
			return false;
		}
		++p;
		int		h	= 0;
		int		m	= 0;
		if (!ReadDigits(p, 2, 2, '\0', h))
		{
			return false;
		}
		p += *p == ':' ? 1 : 0;
		if (!ReadDigits(p, 2, 2, '\0', m) || *p != '\0' || m > 59)
		{
			return false;
		}
		nOffset = nSign * (h * 60 + m);
		return nOffset >= ZONE_MIN && nOffset <= ZONE_MAX;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ParseIsoTime
	// [機能]	"2026-07-28T16:27:16.6+09:00" の形を UTC の秒にする
	// [引数]	str		: 日時。秒未満と時差は省ける。時差がなければ日本時間
	//			dUtc	: 1970/01/01 からの秒
	// [戻値]	true:成功。実在しない日付と、後ろに余分な文字があるものは失敗
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool ParseIsoTime(const CHsString& str, double& dUtc)
	{
		int			nYear	= 0;
		int			nMonth	= 0;
		int			nDay	= 0;
		int			nHour	= 0;
		int			nMin	= 0;
		const char*	p		= str.GetData();
		if (!ReadDigits(p, 4, 4, '-', nYear) || !ReadDigits(p, 1, 2, '-', nMonth) || !ReadDigits(p, 1, 2, 'T', nDay)
			|| !ReadDigits(p, 1, 2, ':', nHour) || !ReadDigits(p, 1, 2, ':', nMin) || !IsDate(nYear, nMonth, nDay)
			|| nHour > 23 || nMin > 59 || *p < '0' || *p > '9')
		{
			return false;
		}
		// 秒。数字と小数点だけ
		double							dSec	= 0.0;
		const std::from_chars_result	result	= std::from_chars(p, p + std::strlen(p), dSec, std::chars_format::fixed);
		int								nOffset	= 0;
		if (result.ec != std::errc() || !(dSec >= 0.0 && dSec < 61.0) || !ParseZone(result.ptr, nOffset))
		{
			return false;
		}
		dUtc = static_cast<double>(DaysFromCivil(nYear, nMonth, nDay) * DAY_SEC + nHour * 3600 + nMin * 60
			- nOffset * 60) + dSec;
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ReadEarthquake
	// [機能]	同じフォルダーの earthquake.txt の項目で、震源を置き換える
	// [引数]	pszPath	: CSV のパス(UTF-8)
	//			event	: 震源。ある項目だけを置き換え、震央距離を入れる
	// [戻値]	なし
	// [備考]	ファイルがなければ何もしない。読めない項目は、ないのと同じ
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void ReadEarthquake(const char* pszPath, Event& event)
	{
		CHsImportTextReader	reader;
		if (!reader.OpenCfg(HsImportSameDir(pszPath, EARTHQUAKE_NAME)))
		{
			return;
		}
		const char*	pszFile	= pszPath;		// CSV のファイル名
		for (const char* p = pszPath; *p != '\0'; ++p)
		{
			if (*p == '/' || *p == '\\')
			{
				pszFile = p + 1;
			}
		}
		CHsString	str;
		while (reader.ReadLineOrTail(str))
		{
			const int	nAt	= str.Find('=');
			if (nAt < 0)
			{
				continue;
			}
			CHsString	strKey		= str.Left(nAt);
			CHsString	strValue	= str.Mid(nAt + 1);
			strKey.Trim();
			strValue.Trim();
			double		d			= 0.0;
			if (strKey == "name" && !strValue.IsEmpty())
			{
				event.strName = strValue;
			}
			else if (strKey == "time" && ParseIsoTime(strValue, d))
			{
				event.dUtc = d;
			}
			else if (strKey == "lat" && ToNumber(strValue, d) && std::fabs(d) <= 90.0)
			{
				event.dLat = d;
			}
			else if (strKey == "lon" && ToNumber(strValue, d) && std::fabs(d) <= 180.0)
			{
				event.dLon = d;
			}
			else if (strKey == "depth" && ToNumber(strValue, d) && d >= DEPTH_MIN && d <= DEPTH_MAX)
			{
				event.dDepth = d;
			}
			else if (strKey == "mag" && ToNumber(strValue, d) && d >= MAG_MIN && d <= MAG_MAX)
			{
				event.dMag = d;
			}
			else if (strKey == "station")
			{
				// "ファイル名,震央距離 km"
				const int	nComma	= strValue.ReverseFind(',');
				CHsString	strFile	= strValue.Left(std::max(nComma, 0));
				strFile.Trim();
				if (nComma > 0 && strFile.CompareNoCase(pszFile) == 0 && ToNumber(strValue.Mid(nComma + 1), d) && d >= 0.0)
				{
					event.dDistKm = d;
				}
			}
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	LoadSettings
	// [機能]	JMA.cfg の [CALC] を読む
	// [引数]	pszPath		: CSV のパス
	//			pszCfgDir	: cfg のフォルダー。nullptr 可
	//			set			: 出力先
	// [戻値]	読込みの結果
	// [備考]	ファイルがなければ、全部を計算する
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	EHsImportResult LoadSettings(const char* pszPath, const char* pszCfgDir, Settings& set)
	{
		CHsByteArray			abCfg;
		const EHsImportResult	eResult	= HsImportLoadCfg(pszPath, pszCfgDir, CFG_NAME, abCfg);
		if (eResult != EHsImportResult::Ok || abCfg.IsEmpty())
		{
			return eResult;
		}
		CHsArray<CHsString>	aLine;
		HsImportSplit(CHsString(reinterpret_cast<const char*>(abCfg.GetData()), static_cast<int>(abCfg.GetSize())),
			'\n', aLine);
		bool	bCalc	= false;
		for (int64_t i = 0; i < aLine.GetSize(); ++i)
		{
			CHsString	str	= aLine[i];
			str.Trim();
			if (str.IsEmpty() || str[0] == ';')
			{
				continue;
			}
			if (str[0] == '[')
			{
				bCalc = str.CompareNoCase("[CALC]") == 0;
				continue;
			}
			const int	nAt	= str.Find('=');
			if (!bCalc || nAt < 0)
			{
				continue;
			}
			CHsString	strKey		= str.Left(nAt);
			CHsString	strValue	= str.Mid(nAt + 1);
			strKey.Trim();
			strValue.Trim();
			double		d			= 0.0;
			if (!ToNumber(strValue, d))
			{
				continue;
			}
			if (strKey.CompareNoCase("Vel") == 0)					set.bVel		= d != 0.0;
			else if (strKey.CompareNoCase("Disp") == 0)				set.bDisp		= d != 0.0;
			else if (strKey.CompareNoCase("VectorAcc") == 0)		set.bVectorAcc	= d != 0.0;
			else if (strKey.CompareNoCase("Intensity") == 0)		set.bIntensity	= d != 0.0;
			else if (strKey.CompareNoCase("WindowSec") == 0 && d >= 1.0)	set.dWindowSec	= d;
		}
		return EHsImportResult::Ok;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ForEachRun
	// [機能]	nComp 本の値がそろって欠測でない区間ごとに、double にした値を渡す
	// [引数]	apValue	: 値の先頭
	//			nComp	: 本数
	//			nRows	: 点数
	//			func	: bool(int64_t nTop, int64_t nLen, double* const* ppValue)
	// [戻値]	false:メモリ不足か、func が false
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	template <class FUNC>
	bool ForEachRun(const float* const* apValue, int nComp, int64_t nRows, FUNC&& func)
	{
		const auto	Valid	= [&](int64_t i)
		{
			for (int c = 0; c < nComp; ++c)
			{
				if (apValue[c][i] == MISSING)
				{
					return false;
				}
			}
			return true;
		};
		CHsDoubleArray	aad[COMPS];
		for (int64_t i = 0; i < nRows;)
		{
			if (!Valid(i))
			{
				++i;
				continue;
			}
			int64_t	j	= i + 1;
			while (j < nRows && Valid(j))
			{
				++j;
			}
			double*	apData[COMPS]	= {};
			for (int c = 0; c < nComp; ++c)
			{
				if (!aad[c].SetSize(j - i))
				{
					return false;
				}
				apData[c] = aad[c].GetData();
				std::copy(apValue[c] + i, apValue[c] + j, apData[c]);
			}
			if (!func(i, j - i, apData))
			{
				return false;
			}
			i = j;
		}
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Calculate
	// [機能]	速度、変位、合成加速度、震度を求める
	// [引数]	set			: cfg の内容
	//			dRate		: 周波数 [Hz]
	//			aOut		: 出力するチャンネル。先頭の3つは加速度で、後ろは値を欠測で埋めてあること
	//			nThreads	: スレッド数。0 は自動
	//			dJma		: 震度の最大(丸める前)。求まらなければ -DBL_MAX
	// [戻値]	false:メモリ不足
	// [備考]	速度と変位は成分ごとの欠測のない区間、合成と震度は3成分のそろう区間。結果はスレッド数によらない。
	//			合成加速度は CSV の値のまま合成する
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool Calculate(const Settings& set, double dRate, CHsArray<Output>& aOut, int nThreads, double& dJma)
	{
		const int64_t	nRows		= aOut[0].afValue.GetSize();
		const float*	apAcc[COMPS]	= { aOut[0].afValue.GetData(), aOut[1].afValue.GetData(), aOut[2].afValue.GetData() };
		const int		nUse		= HsPickThreads(nThreads, nRows * COMPS * 3, POINTS_PER_THREAD);
		// 速度と変位-------------------------------------------------------------------------------
		bool	bOk	= HsParallelInvoke(aOut.GetSize(), nUse, [&](int64_t i, int)
		{
			Output&	out	= aOut[i];
			if (out.eKind != KIND_VEL && out.eKind != KIND_DISP)
			{
				return true;
			}
			const float* const	apOne[1]	= { apAcc[out.nComp] };
			return ForEachRun(apOne, 1, nRows, [&](int64_t nTop, int64_t n, double* const* pp)
			{
				double* const	p	= pp[0];
				if (!(out.eKind == KIND_VEL ? HsJmaVelocity(p, n, dRate, p) : HsJmaDisplacement(p, n, dRate, p)))
				{
					return false;
				}
				std::transform(p, p + n, out.afValue.GetData() + nTop, [](double d) { return static_cast<float>(d); });
				return true;
			});
		});
		if (!bOk)
		{
			return false;
		}
		// 合成加速度と震度-------------------------------------------------------------------------
		float*	pVector		= nullptr;
		float*	pIntensity	= nullptr;
		for (int64_t i = 0; i < aOut.GetSize(); ++i)
		{
			if (aOut[i].eKind == KIND_VECTOR)		pVector		= aOut[i].afValue.GetData();
			if (aOut[i].eKind == KIND_INTENSITY)	pIntensity	= aOut[i].afValue.GetData();
		}
		dJma = -DBL_MAX;
		if (!pVector && !pIntensity)
		{
			return true;
		}
		const int64_t	nShindo	= std::max(HS_SEISMIC_MIN_POINTS, static_cast<int64_t>(std::llround(SHINDO_SEC * dRate)));
		return ForEachRun(apAcc, COMPS, nRows, [&](int64_t nTop, int64_t n, double* const* pp)
		{
			CHsDoubleArray	adSum;
			if (!adSum.SetSize(n))
			{
				return false;
			}
			double* const	pSum	= adSum.GetData();
			if (pVector)
			{
				HsVectorSum(pp[0], pp[1], pp[2], n, pSum);
				std::transform(pSum, pSum + n, pVector + nTop, [](double d) { return static_cast<float>(d); });
			}
			if (!pIntensity || n < nShindo)
			{
				return true;
			}
			if (!HsParallelInvoke(COMPS, nUse, [&](int64_t c, int) { return HsIntensityFilter(pp[c], n, dRate, pp[c]); }))
			{
				return false;
			}
			HsVectorSum(pp[0], pp[1], pp[2], n, pSum);
			double	dMax	= 0.0;
			if (!HsIntensitySeries(pSum, n, dRate, set.dWindowSec, pSum, dMax))
			{
				return false;
			}
			dJma = std::max(dJma, dMax);
			std::transform(pSum, pSum + n, pIntensity + nTop, [](double d) { return static_cast<float>(d); });
			return true;
		});
	}

	// 拡張情報の、分かる項目だけを足す
	void AddReal(CHsExtInfo& ext, const char* pszName, double d)
	{
		if (std::isfinite(d))
		{
			ext.SetReal(pszName, d);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	PlaceExt
	// [機能]	位置、地点名、震源と震央距離の拡張情報を作る
	// [引数]	header	: 先頭の行の内容
	//			event	: 震源
	// [戻値]	全チャンネルに付ける拡張情報
	// [備考]	緯度と経度がともに 0 なら、位置はなし。震央距離は位置があれば計算し、なければ earthquake.txt の値
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	CHsExtInfo PlaceExt(const Header& header, const Event& event)
	{
		CHsExtInfo	ext;
		const bool	bPlace	= header.dLat != 0.0 || header.dLon != 0.0;
		if (bPlace)
		{
			ext.SetReal("lat", header.dLat);
			ext.SetReal("lon", header.dLon);
		}
		if (!header.strSite.IsEmpty())
		{
			ext.SetText("site", header.strSite);
		}
		if (!event.IsEmpty())
		{
			if (!event.strName.IsEmpty())
			{
				ext.SetText("ev_name", event.strName);
			}
			if (std::isfinite(event.dUtc))
			{
				const int64_t	nCenti	= std::llround(event.dUtc * 100.0);
				const int64_t	nDay	= DAY_SEC * 100;
				const int64_t	nDays	= (nCenti >= 0 ? nCenti : nCenti - nDay + 1) / nDay;
				const int64_t	nRest	= nCenti - nDays * nDay;
				int				y		= 0;
				int				m		= 0;
				int				d		= 0;
				CivilFromDays(nDays, y, m, d);
				char	sz[64];
				std::snprintf(sz, sizeof(sz), "%04d-%02d-%02dT%02d:%02d:%02d.%02d", y, m, d,
					static_cast<int>(nRest / 360000), static_cast<int>(nRest / 6000 % 60),
					static_cast<int>(nRest / 100 % 60), static_cast<int>(nRest % 100));
				ext.SetText("ev_time", sz);
			}
		}
		ext.SetInt("utc_offset", OFFSET_MIN);
		if (!event.IsEmpty())
		{
			AddReal(ext, "ev_lat", event.dLat);
			AddReal(ext, "ev_lon", event.dLon);
			AddReal(ext, "ev_depth", event.dDepth);
			AddReal(ext, "ev_mag", event.dMag);
			double	dDist	= 0.0;
			double	dBaz	= 0.0;
			if (bPlace && HsEpicenterDistance(event.dLat, event.dLon, header.dLat, header.dLon, dDist, dBaz))
			{
				ext.SetReal("dist_km", dDist);
				ext.SetReal("baz", dBaz);
			}
			else
			{
				AddReal(ext, "dist_km", event.dDistKm);
			}
		}
		return ext;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MakeInfo
	// [機能]	1チャンネルのチャンネル情報を作る
	// [引数]	header	: 先頭の行の内容
	//			out		: チャンネル
	// [戻値]	チャンネル情報
	// [備考]	TAG は miniSEED の読込みと同じく "JMA.コード..HNN" の '.' などを '_' にしたもの。
	//			表示範囲は値の最小と最大
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	HSS_TMD_DATAINFO MakeInfo(const Header& header, const Output& out)
	{
		static constexpr const char*	SUFFIX[]	= { "", "_VEL", "_DSP", "_VACC", "_INT" };
		static constexpr const char*	UNIT[]		= { "gal", "cm/s", "cm", "gal", "" };
		static constexpr const char*	NAME[]		= { "加速度", "速度", "変位", "合成加速度", "震度" };
		const bool	bEach	= out.eKind == KIND_ACC || out.eKind == KIND_VEL || out.eKind == KIND_DISP;
		float		fLo		= FLT_MAX;
		float		fHi		= -FLT_MAX;
		for (int64_t i = 0; i < out.afValue.GetSize(); ++i)
		{
			const float	f	= out.afValue[i];
			if (f != MISSING)
			{
				fLo	= std::min(fLo, f);
				fHi	= std::max(fHi, f);
			}
		}
		if (!(fLo <= fHi))
		{
			fLo	= 0.0f;
			fHi	= 1.0f;
		}
		if (!(fLo < fHi))
		{
			const float	fStep	= std::max(1.0f, std::fabs(fLo) * 1.0e-6f);
			fLo	-= fStep;
			fHi	+= fStep;
		}
		HSS_TMD_DATAINFO	info	= {};
		HsImportSetCh(info, HS_TMD_TYPE_R32, 1.0f, fLo, fHi, out.eKind == KIND_INTENSITY ? 2 : -1);
		info.fMinLimit	= -FLT_MAX;		// 限界の値(欠測)は有効でない
		info.fMaxLimit	= FLT_MAX;
		const CHsString	strTag	= CHsString(NETWORK) + "." + header.strCode + ".."
			+ (bEach ? CHsString(CHANNEL_CODE[out.nComp]) : CHsString(CHANNEL_CODE[0]).Left(2)) + SUFFIX[out.eKind];
		CHsString		strName	= (header.strSite.IsEmpty() ? header.strCode : header.strSite) + " " + NAME[out.eKind];
		if (bEach)
		{
			strName += COMP_NAME[out.nComp];
		}
		HsImportPut(info.szDeviceName, header.strCode);
		HsImportPut(info.szTagName, strTag);
		HsImportPut(info.szDataName, strName);
		HsImportPut(info.szUnit, UNIT[out.eKind]);
		HsImportMakeupData(info);
		return info;
	}

	// ヘッダーを作る。開始日時は日本時間のまま
	HSS_TMD_HEADER MakeHeader(const Header& header, const Event& event, int64_t nBad)
	{
		HSS_TMD_HEADER	head	= HsImportNewHeader();
		head.cSmpRateType	= HS_TMD_TIME_SEC;
		head.fSmpRate		= HsImportFloat(header.dRate);
		char	sz[64];
		std::snprintf(sz, sizeof(sz), "%04d/%02d/%02d-%02d:%02d:%02d", header.anTime[0], header.anTime[1],
			header.anTime[2], header.anTime[3], header.anTime[4], header.anTime[5]);
		HsImportPut(head.szTime, sz);
		HsImportPut(head.szDeviceName, DEVICE);
		int		nLine	= 0;
		CHsString	str	= "気象庁 強震観測データ " + header.strCode;
		if (!header.strSite.IsEmpty())
		{
			str += " " + header.strSite;
		}
		HsImportPut(head.szzComment[nLine++], str);
		if (!event.strName.IsEmpty() || std::isfinite(event.dMag))
		{
			str = "震源";
			if (std::isfinite(event.dMag))
			{
				str.AppendFormat(" M%.1f", event.dMag);
			}
			if (!event.strName.IsEmpty())
			{
				str += " " + event.strName;
			}
			HsImportPut(head.szzComment[nLine++], str);
		}
		if (nBad > 0)
		{
			str.Format("欠測のある行 %lld行", static_cast<long long>(nBad));
			HsImportPut(head.szzComment[nLine++], str);
		}
		return head;
	}

	// 先頭が SIGNATURE かを、少しだけ読んで調べる
	EHsImportResult Probe(const char* pszPath)
	{
		CHsFile	file;
		if (!file.OpenRead(pszPath))
		{
			return EHsImportResult::OpenError;
		}
		char			sz[PROBE_SIZE + 1]	= {};
		const int64_t	nRead				= file.Read(sz, PROBE_SIZE);
		if (nRead < 0)
		{
			return EHsImportResult::ReadError;
		}
		const char*	p	= sz;
		if (std::strncmp(p, "\xEF\xBB\xBF", 3) == 0)
		{
			p += 3;
		}
		return std::strncmp(SkipSpace(p), SIGNATURE, std::strlen(SIGNATURE)) == 0
			? EHsImportResult::Ok : EHsImportResult::Unsupported;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsReadJMAThreads
// [機能]	気象庁の強震観測データの CSV を読み、TMDイメージにする
// [引数]	pszUtf8Path	: データファイルのパス(UTF-8)
//			image		: 出力先
//			pProgress	: 進捗の通知先
//			pszCfgDir	: JMA.cfg を探すフォルダー
//			nThreads	: 計算のスレッド数。0 以下は自動
// [戻値]	読込みの結果
// [備考]	結果はスレッド数によらない。チャンネルの順は、加速度3、速度3、変位3、合成加速度、震度
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsImportResult HsReadJMAThreads(const char* pszUtf8Path, CHsTmdImage& image, IHsProgress* pProgress,
	const char* pszCfgDir, int nThreads)
{
	// 形式の判定===================================================================================
	EHsImportResult	eResult	= Probe(pszUtf8Path);
	if (eResult != EHsImportResult::Ok)
	{
		return eResult;
	}
	CHsImportTextReader	reader;
	if (!reader.OpenCfg(pszUtf8Path))		// UTF-8 か Shift_JIS かを内容で見分ける
	{
		return EHsImportResult::OpenError;
	}
	Header	header;
	eResult = ReadHeader(reader, header);
	if (eResult != EHsImportResult::Ok)
	{
		return eResult;
	}
	// 読込み=======================================================================================
	Settings	set;
	eResult = LoadSettings(pszUtf8Path, pszCfgDir, set);
	if (eResult != EHsImportResult::Ok)
	{
		return eResult;
	}
	Event	event	= header.event;
	ReadEarthquake(pszUtf8Path, event);
	// 秒未満の開始は、秒の初めからの欠測にする(miniSEED と同じ)
	const int64_t		nLead	= std::llround(header.nCenti * header.dRate / 100.0);
	const int64_t		nSize	= reader.GetSize();
	CHsImportProgress	progress(pProgress, nSize * 2);
	CHsArray<float>		aafValue[COMPS];
	int64_t				nBad	= 0;
	eResult = ReadRows(reader, nLead, aafValue, nBad, progress);
	if (eResult != EHsImportResult::Ok)
	{
		return eResult;
	}
	const int64_t	nRows	= aafValue[0].GetSize();
	// チャンネルを決めて計算する===================================================================
	CHsArray<Output>	aOut;
	const auto			Add	= [&aOut, nRows](EKind eKind, int nComp)
	{
		Output	out;
		out.eKind	= eKind;
		out.nComp	= nComp;
		if (aOut.Add(out) < 0)
		{
			return false;
		}
		CHsArray<float>&	af	= aOut[aOut.GetUpperBound()].afValue;
		if (!af.SetSize(nRows))
		{
			return false;
		}
		std::fill_n(af.GetData(), nRows, MISSING);
		return true;
	};
	bool	bOk	= true;
	for (int c = 0; bOk && c < COMPS; ++c)
	{
		bOk = Add(KIND_ACC, c);
		if (bOk)
		{
			std::copy(aafValue[c].GetData(), aafValue[c].GetData() + nRows, aOut[c].afValue.GetData());
			aafValue[c].RemoveAll();
		}
	}
	for (int c = 0; bOk && set.bVel && c < COMPS; ++c)
	{
		bOk = Add(KIND_VEL, c);
	}
	for (int c = 0; bOk && set.bDisp && c < COMPS; ++c)
	{
		bOk = Add(KIND_DISP, c);
	}
	bOk = bOk && (!set.bVectorAcc || Add(KIND_VECTOR, 0)) && (!set.bIntensity || Add(KIND_INTENSITY, 0));
	double	dJma	= -DBL_MAX;
	if (!bOk || !Calculate(set, header.dRate, aOut, nThreads, dJma))
	{
		return EHsImportResult::NoMemory;
	}
	if (!progress.Notify(nSize * 2))
	{
		return EHsImportResult::Canceled;
	}
	// イメージ=====================================================================================
	const int64_t	nChannels	= aOut.GetSize();
	const int64_t	nStep		= nChannels * static_cast<int64_t>(sizeof(float));
	HSS_TMD_HEADER	head		= MakeHeader(header, event, nBad);
	head.nType		= HS_TMD_COMPRESS_NONE;
	head.dwStepSize	= static_cast<uint32_t>(nStep);
	head.dwStepNum	= static_cast<uint32_t>(nRows);
	head.dwDataSize	= static_cast<uint32_t>(nRows * nStep);
	if (!image.Create(head, nChannels))
	{
		return EHsImportResult::NoMemory;
	}
	const CHsExtInfo	place	= PlaceExt(header, event);
	for (int64_t c = 0; c < nChannels; ++c)
	{
		const Output&	out	= aOut[c];
		CHsExtInfo		ext	= place;
		if (out.eKind == KIND_ACC || out.eKind == KIND_VEL || out.eKind == KIND_DISP)
		{
			ext.SetReal("azimuth", AZIMUTH[out.nComp]);
			ext.SetReal("dip", DIP[out.nComp]);
		}
		if (out.eKind == KIND_INTENSITY && dJma > -DBL_MAX)
		{
			ext.SetReal("jma_int", HsRoundIntensity(dJma));
		}
		if (!image.SetChannel(c, MakeInfo(header, out)) || !image.SetExt(c, ext))
		{
			return EHsImportResult::NoMemory;
		}
	}
	uint8_t* const	pData	= image.AddData(nRows * nStep);
	if (!pData)
	{
		return EHsImportResult::NoMemory;
	}
	for (int64_t c = 0; c < nChannels; ++c)
	{
		const float*	p	= aOut[c].afValue.GetData();
		uint8_t*		q	= pData + c * static_cast<int64_t>(sizeof(float));
		for (int64_t i = 0; i < nRows; ++i, q += nStep)
		{
			std::memcpy(q, p + i, sizeof(float));
		}
	}
	return EHsImportResult::Ok;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsReadJMA
// [機能]	気象庁の強震観測データの CSV を読み、TMDイメージにする
// [引数]	pszUtf8Path	: データファイルのパス(UTF-8)
//			image		: 出力先
//			pProgress	: 進捗の通知先
//			pszCfgDir	: JMA.cfg を探すフォルダー
// [戻値]	読込みの結果
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsImportResult HsReadJMA(const char* pszUtf8Path, CHsTmdImage& image, IHsProgress* pProgress, const char* pszCfgDir)
{
	return HsReadJMAThreads(pszUtf8Path, image, pProgress, pszCfgDir, 0);
}
