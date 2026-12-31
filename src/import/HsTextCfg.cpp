//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ取込み）
//	ファイル名	:	HsTextCfg.cpp
//	目的		:	区切りテキストの読込設定(MF_TXT.cfg の区分)を作る
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "import/HsTextCfg.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "import/HsImportCommon.h"
#include "import/HsImportOld.h"
#include "lib/HsMeas/HsTmdFormat.h"
#include "lib/base/HsConv.h"
#include "lib/base/HsFile.h"

namespace
{
	constexpr int		SAMPLE_LINES	= 2000;			// 推定に使う行の上限
	constexpr int64_t	SAMPLE_BYTES	= 4 * 1024 * 1024;	// 推定に読む大きさの上限(byte)
	constexpr int		DELIM_LINES		= 200;			// 区切りの推定に使う行
	constexpr int		NAME_SIZE		= 64;			// 名称の上限(Shift_JIS の byte)
	constexpr int		TAG_SIZE		= 32;			// TAG の上限
	constexpr int		UNIT_SIZE		= 16;			// 単位の上限

	// 欄の内容の種類
	enum class EKind
	{
		Empty,
		Number,
		DateTime,	// 日付と時刻
		Date,		// 日付だけ
		Time,		// 時刻だけ
		Text,
	};

	// 欄を調べた結果
	struct Value
	{
		EKind	eKind	= EKind::Empty;
		double	dValue	= 0.0;			// 数値か、秒(日時)
		char	cDayDelim	= '\0';		// 日付の区切り
		bool	bIso	= false;		// true:ISO 8601 の形(T、時差)
		bool	bRange	= true;			// false:読込みが扱えない年(1970～2038 の外)
	};

	// 前後の空白とタブと、引用符を除く
	CHsString Unquote(const CHsString& str)
	{
		CHsString	s	= HsImportTrim(str);
		s.Remove('"');
		return HsImportTrim(s);
	}

	// 全体が数値か。読込みと同じく "inf" "nan" "0x.." は数値としない
	bool ParseNumber(const char* psz, double& dValue)
	{
		const char*	p	= (*psz == '+' || *psz == '-') ? psz + 1 : psz;
		if ((*p != '.' && (*p < '0' || *p > '9')) || (*p == '0' && (p[1] == 'x' || p[1] == 'X')))
		{
			return false;
		}
		char*	pEnd	= nullptr;
		dValue = std::strtod(psz, &pEnd);
		return *pEnd == '\0';
	}

	// 数字の並びを読む。戻値は桁数
	int ReadDigits(const char*& p, int& n)
	{
		int	nCount	= 0;
		for (n = 0; *p >= '0' && *p <= '9'; ++p, ++nCount)
		{
			if (n < 1000000)
			{
				n = n * 10 + (*p - '0');
			}
		}
		return nCount;
	}

	// "h:m[:s[.f]]" を秒にする。全体が時刻でなければ false
	bool ParseClock(const char* p, double& dSec)
	{
		int	nHour	= 0;
		int	nMin	= 0;
		int	nSec	= 0;
		if (ReadDigits(p, nHour) == 0 || *p++ != ':' || ReadDigits(p, nMin) == 0)
		{
			return false;
		}
		double	dFraction	= 0.0;
		if (*p == ':')
		{
			++p;
			if (ReadDigits(p, nSec) == 0)
			{
				return false;
			}
			if (*p == '.')
			{
				double	dScale	= 0.1;
				for (++p; *p >= '0' && *p <= '9'; ++p, dScale *= 0.1)
				{
					dFraction += (*p - '0') * dScale;
				}
			}
		}
		dSec = nHour * 3600.0 + nMin * 60.0 + nSec + dFraction;
		return *p == '\0';
	}

	// 日付を読む。"年/月/日" か "月/日/年"
	bool ParseDay(const char* psz, char& cDelim, int& nYear, int& nMonth, int& nDay)
	{
		const char*	p		= psz;
		int			an[3]	= {};
		int			anLen[3]	= {};
		anLen[0] = ReadDigits(p, an[0]);
		cDelim = *p;
		if (anLen[0] < 1 || anLen[0] > 4 || (cDelim != '/' && cDelim != '-' && cDelim != '.'))
		{
			return false;
		}
		for (int i = 1; i < 3; ++i)
		{
			if (*p++ != cDelim)
			{
				return false;
			}
			anLen[i] = ReadDigits(p, an[i]);
			if (anLen[i] < 1 || anLen[i] > 4)
			{
				return false;
			}
		}
		// "1.2.3" のような版の番号と区別する
		if (*p != '\0' || anLen[1] > 2 || (cDelim != '/' && anLen[0] != 4 && anLen[2] != 4))
		{
			return false;
		}
		nYear	= an[0] < 70 ? an[0] + 2000 : an[0] < 100 ? an[0] + 1900 : an[0];
		nMonth	= an[1];
		nDay	= an[2];
		if (nDay > 33)		// 月/日/年
		{
			nYear	= an[2];
			nMonth	= an[0];
			nDay	= an[1];
		}
		return nMonth >= 1 && nMonth <= 12 && nDay >= 1 && nDay <= 31;
	}

	// 欄の内容を調べる
	Value Classify(const CHsString& strField)
	{
		Value			v;
		const CHsString	str	= Unquote(strField);
		if (str.IsEmpty())
		{
			return v;
		}
		if (ParseNumber(str, v.dValue))
		{
			v.eKind = EKind::Number;
			return v;
		}
		double	dSec	= 0.0;
		if (ParseClock(str, dSec))
		{
			v.eKind		= EKind::Time;
			v.dValue	= dSec;
			return v;
		}
		// 日付と時刻
		v.eKind = EKind::Text;
		CHsString	strNorm	= str;
		int32_t		nShift	= 0;
		HsTextNormalizeIso(strNorm, nShift);
		const int	nSpace	= strNorm.Find(' ');
		CHsString	strDay	= nSpace < 0 ? strNorm : strNorm.Left(nSpace);
		int			nYear	= 0;
		int			nMonth	= 0;
		int			nDay	= 0;
		char		cDelim	= '\0';
		if (!ParseDay(strDay, cDelim, nYear, nMonth, nDay))
		{
			return v;
		}
		dSec = 0.0;
		if (nSpace >= 0)
		{
			CHsString	strClock	= HsImportTrim(strNorm.Mid(nSpace + 1));
			if (!ParseClock(strClock, dSec))
			{
				return v;
			}
		}
		// ISO でない日付だけの欄は、元の文字列に ' ' がない
		const bool	bDateOnly	= str.Find(' ') < 0 && str.Find('T') < 0;
		v.eKind		= bDateOnly ? EKind::Date : EKind::DateTime;
		v.cDayDelim	= cDelim;
		v.bIso		= bDateOnly || str.Find('T') >= 0 || nShift != 0 || str.Find('Z') >= 0 || str.Find('+') >= 0;
		v.bRange	= nYear >= 1970 && nYear <= 2037;
		const int32_t	nBase	= HsImportMkTime(nYear, nMonth, nDay, 0, 0, 0);
		v.dValue	= nBase + dSec + nShift;
		return v;
	}

	// 日時の欄を含むか
	bool IsDay(const Value& v)		{ return v.eKind == EKind::DateTime || v.eKind == EKind::Date;	}

	// Shift_JIS の byte 数で切る
	CHsString Cut(const CHsString& strUtf8, int nMax)
	{
		const CHsString	str	= HsImportUtf8ToSjis(strUtf8);
		if (str.GetLength() <= nMax)
		{
			return strUtf8;
		}
		int	n	= 0;
		while (n < str.GetLength())
		{
			const uint8_t	c		= static_cast<uint8_t>(str[n]);
			const int		nChar	= ((c >= 0x81 && c <= 0x9F) || (c >= 0xE0 && c <= 0xFC)) ? 2 : 1;
			if (n + nChar > nMax)
			{
				break;
			}
			n += nChar;
		}
		return HsImportTrim(CHsConv::SjisToUtf8(str.GetData(), n));
	}

	// cfg の行に書けない文字を置き換える
	CHsString Clean(const CHsString& str)
	{
		CHsString	s	= str;
		s.Replace('\t', ' ');
		s.Replace('\r', ' ');
		s.Replace('\n', ' ');
		s.Replace(';', ' ');
		s.Replace("//", "/ /");
		return HsImportTrim(s);
	}

	// 行の先頭が、区分の始まりやキーと解釈される名称か
	bool IsKeyLike(const CHsString& str)
	{
		static constexpr const char*	KEYS[]	=
		{
			"[", "Device", "Delimita", "TimeType", "DayDelimita", "DayCol", "TimeCol", "MeasFreqType", "MeasFreq",
			"StartDay", "EqualTime", "Check Line", "Check String", "Tag Line", "Data Line", "Comment Line",
			"Include=", "Exclude=", "DirectInt", "EmptyMissing", "IsoTime", "StartTime", "NoTime", "JoinTime", "NoTag",
			"TagHash",
		};
		return std::any_of(std::begin(KEYS), std::end(KEYS), [&str](const char* psz) { return str.Find(psz) == 0; });
	}

	// 見出し "名前(単位)" "名前[単位]" を分ける
	void SplitHead(const CHsString& strHead, CHsString& strName, CHsString& strUnit)
	{
		static constexpr const char*	PAIRS[][2]	=
		{
			{ "(", ")" }, { "[", "]" }, { "\xEF\xBC\x88", "\xEF\xBC\x89" }, { "\xEF\xBC\xBB", "\xEF\xBC\xBD" },
		};
		strName	= strHead;
		strUnit.Empty();
		for (const auto& pair : PAIRS)
		{
			const int	nClose	= static_cast<int>(std::strlen(pair[1]));
			if (strHead.GetLength() <= nClose || strHead.Right(nClose) != CHsString(pair[1]))
			{
				continue;
			}
			const int	nOpen	= strHead.Find(pair[0]);
			if (nOpen > 0)
			{
				const int	nLen	= static_cast<int>(std::strlen(pair[0]));
				strName	= HsImportTrim(strHead.Left(nOpen));
				strUnit	= HsImportTrim(strHead.Mid(nOpen + nLen, strHead.GetLength() - nOpen - nLen - nClose));
			}
			return;
		}
	}

	// 名前から TAG を作る。英数字と _ だけ。日本語を含む名前は、空
	CHsString MakeTag(const CHsString& strName)
	{
		CHsString	str;
		for (int i = 0; i < strName.GetLength(); ++i)
		{
			const char	c	= strName[i];
			if (static_cast<uint8_t>(c) >= 0x80)
			{
				return CHsString();
			}
			const bool	bOk	= (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_';
			if (bOk)
			{
				str += c;
			}
			else if (!str.IsEmpty() && str[str.GetLength() - 1] != '_')
			{
				str += '_';
			}
		}
		str.TrimRight("_");
		if (!str.IsEmpty() && str[0] >= '0' && str[0] <= '9')
		{
			str = CHsString("C") + str;
		}
		return str.Left(TAG_SIZE);
	}

	// 数値の文字列から、有効桁数と小数の桁数を調べる
	void CountDigits(const CHsString& str, int& nSignificant, int& nDecimal)
	{
		int		nFirst	= -1;
		int		nLast	= -1;
		int		nPos	= 0;
		bool	bPoint	= false;
		nDecimal		= 0;
		bool	bExp	= false;
		for (int i = 0; i < str.GetLength(); ++i)
		{
			const char	c	= str[i];
			if (c >= '0' && c <= '9')
			{
				if (c != '0')
				{
					nFirst	= nFirst < 0 ? nPos : nFirst;
					nLast	= nPos;
				}
				++nPos;
				nDecimal += bPoint ? 1 : 0;
			}
			else if (c == '.')
			{
				bPoint = true;
			}
			else if (c == 'e' || c == 'E')
			{
				bExp = true;
				break;
			}
		}
		nSignificant	= nFirst < 0 ? 0 : nLast - nFirst + 1;
		nDecimal		= bExp ? -1 : std::min(nDecimal, 6);
	}

	// 値の範囲から、きりのよい縦軸の範囲にする
	void NiceRange(double dMin, double dMax, double& dLow, double& dHigh)
	{
		dLow	= 0.0;
		dHigh	= 100.0;
		if (!(dMin <= dMax) || !std::isfinite(dMin) || !std::isfinite(dMax))
		{
			return;
		}
		if (dMin >= 0.0 && dMin < dMax * 0.5)
		{
			dMin = 0.0;
		}
		double	dSpan	= dMax - dMin;
		if (dSpan <= 0.0)
		{
			dSpan = dMax != 0.0 ? std::fabs(dMax) : 1.0;
		}
		const double	dStep	= std::pow(10.0, std::floor(std::log10(dSpan))) * 0.5;
		dLow	= std::floor(dMin / dStep) * dStep;
		dHigh	= std::ceil(dMax / dStep) * dStep;
		if (dHigh <= dLow)
		{
			dHigh = dLow + dStep * 2;
		}
		if (!std::isfinite(dLow) || !std::isfinite(dHigh) || std::fabs(dLow) > FLT_MAX || std::fabs(dHigh) > FLT_MAX)
		{
			dLow	= 0.0;
			dHigh	= 100.0;
		}
	}

	// 区切りで分けた項目の数
	int CountFields(const CHsString& strLine, const CHsString& strDelim)
	{
		return HsImportGetFieldCount(strLine, strDelim.GetData());
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	GuessDelim
	// [機能]	区切りを推定する
	// [引数]	sample	: 先頭の行
	// [戻値]	区切り。分けられなければ ","
	// [備考]	タブ、';'、','、空白の順に、項目の数がそろうものを選ぶ
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	CHsString GuessDelim(const CHsTextSample& sample)
	{
		static constexpr const char*	DELIM[]	= { "\t", ";", ",", " " };
		double	adShare[4]	= {};
		const int	nLines	= std::min(sample.GetLines(), DELIM_LINES);
		for (int d = 0; d < 4; ++d)
		{
			CHsArray<int>	an;
			for (int i = 1; i <= nLines; ++i)
			{
				const CHsString	str	= sample.GetRawLine(i);
				if (!str.IsEmpty())
				{
					an.Add(CountFields(str, DELIM[d]));
				}
			}
			if (an.IsEmpty())
			{
				return ",";
			}
			std::sort(an.GetData(), an.GetData() + an.GetSize());
			// 一番多い項目の数(2以上)の割合
			int64_t	nBest	= 0;
			for (int64_t i = 0, j = 0; i < an.GetSize(); i = j)
			{
				for (j = i; j < an.GetSize() && an[j] == an[i]; ++j) {}
				if (an[i] >= 2)
				{
					nBest = std::max(nBest, j - i);
				}
			}
			adShare[d] = static_cast<double>(nBest) / static_cast<double>(an.GetSize());
		}
		for (int d = 0; d < 3; ++d)
		{
			if (adShare[d] >= 0.75)
			{
				return DELIM[d];
			}
		}
		if (adShare[3] >= 0.75)
		{
			return DELIM[3];
		}
		const int	nMax	= static_cast<int>(std::max_element(adShare, adShare + 3) - adShare);
		return adShare[nMax] >= 0.3 ? DELIM[nMax] : ",";
	}

	// データの行らしいか。数値や日時の欄が、文字の欄以上にある
	bool IsDataLine(const CHsTextSample& sample, int nLine, const CHsString& strDelim)
	{
		CHsArray<CHsString>	aField;
		sample.Split(nLine, strDelim, aField);
		int	nValue	= 0;
		int	nText	= 0;
		for (int64_t i = 0; i < aField.GetSize(); ++i)
		{
			const EKind	e	= Classify(aField[i]).eKind;
			nText	+= e == EKind::Text;
			nValue	+= e != EKind::Text && e != EKind::Empty;
		}
		return nValue > 0 && nValue >= nText;
	}

	// 空でない次の行。なければ 0
	int NextLine(const CHsTextSample& sample, int nLine, int nStep)
	{
		for (int i = nLine + nStep; i >= 1 && i <= sample.GetLines(); i += nStep)
		{
			if (!HsImportTrim(sample.GetRawLine(i)).IsEmpty())
			{
				return i;
			}
		}
		return 0;
	}

	// データの始まる行を推定する。項目の数は、多くの行と同じであること
	int GuessDataLine(const CHsTextSample& sample, const CHsString& strDelim, int nFrom)
	{
		// 多くの行の項目の数
		CHsArray<int>	an;
		for (int i = 1; i <= std::min(sample.GetLines(), DELIM_LINES); ++i)
		{
			if (!sample.GetRawLine(i).IsEmpty())
			{
				an.Add(CountFields(sample.GetRawLine(i), strDelim));
			}
		}
		std::sort(an.GetData(), an.GetData() + an.GetSize());
		int		nMode	= 1;
		int64_t	nBest	= 0;
		for (int64_t i = 0, j = 0; i < an.GetSize(); i = j)
		{
			for (j = i; j < an.GetSize() && an[j] == an[i]; ++j) {}
			if (j - i >= nBest)
			{
				nBest	= j - i;
				nMode	= an[i];
			}
		}
		for (const bool bStrict : { true, false })
		{
			for (int i = nFrom; i <= sample.GetLines(); ++i)
			{
				if (!sample.GetRawLine(i).IsEmpty() && (!bStrict || CountFields(sample.GetRawLine(i), strDelim) == nMode)
					&& IsDataLine(sample, i, strDelim))
				{
					return i;
				}
			}
		}
		return 0;
	}

	// データの行の番号を集める。空行で終わる(読込みと同じ)
	void DataLines(const CHsTextSample& sample, int nDataLine, CHsArray<int>& anLine)
	{
		for (int i = std::max(nDataLine, 1); i <= sample.GetLines() && !sample.GetRawLine(i).IsEmpty(); ++i)
		{
			anLine.Add(i);
		}
	}

	// 1列の調査の結果
	struct ColStat
	{
		int		nRows		= 0;		// 行の数
		int		nEmpty		= 0;
		int		nNumber		= 0;
		int		nDateTime	= 0;
		int		nDate		= 0;
		int		nTime		= 0;
		int		nText		= 0;
		int		nComma		= 0;		// 小数点がカンマの欄
		double	dMin		= DBL_MAX;
		double	dMax		= -DBL_MAX;
		int		nSignificant	= 0;
		int		nDecimal	= 0;
		bool	bExp		= false;
		bool	bIso		= false;
		bool	bRise		= true;		// 数値が減らない
		double	dPrev		= -DBL_MAX;
		char	cDayDelim	= '\0';

		int		Filled() const		{ return nRows - nEmpty;	}
		// ほとんどが、指定の数の種類
		bool	Most(int n) const	{ return n > 0 && n * 10 >= Filled() * 9;	}
	};

	// データの行を調べて、列ごとに集める
	void Survey(const CHsTextSample& sample, const CHsString& strDelim, const CHsArray<int>& anLine, int nColumns,
		CHsArray<ColStat>& aStat, bool& bQuoteSplit)
	{
		aStat.SetSize(nColumns);
		CHsArray<CHsString>	aField;
		for (int64_t r = 0; r < anLine.GetSize(); ++r)
		{
			sample.Split(anLine[r], strDelim, aField);
			for (int c = 0; c < nColumns; ++c)
			{
				const CHsString	strField	= c < aField.GetSize() ? aField[c] : CHsString();
				const CHsString	str			= HsImportTrim(strField);
				// 引用符が片側にしかなければ、引用符の中の区切りで分かれている
				const bool	bOpen	= str.GetLength() > 0 && str[0] == '"';
				const bool	bClose	= str.GetLength() > 0 && str[str.GetLength() - 1] == '"';
				bQuoteSplit = bQuoteSplit || bOpen != bClose || str == CHsString("\"");
				ColStat&		stat	= aStat[c];
				const Value		v		= Classify(strField);
				++stat.nRows;
				switch (v.eKind)
				{
				case EKind::Empty:		++stat.nEmpty;		break;
				case EKind::Number:		++stat.nNumber;		break;
				case EKind::DateTime:	++stat.nDateTime;	break;
				case EKind::Date:		++stat.nDate;		break;
				case EKind::Time:		++stat.nTime;		break;
				case EKind::Text:
				{
					++stat.nText;
					CHsString	strComma	= Unquote(strField);
					double		d			= 0.0;
					stat.nComma += strDelim != CHsString(",") && strComma.Replace(",", ".") == 1
						&& ParseNumber(strComma, d);
					break;
				}
				}
				if (IsDay(v))
				{
					stat.cDayDelim	= v.cDayDelim;
					stat.bIso		= stat.bIso || v.bIso;
				}
				if (v.eKind == EKind::Number)
				{
					stat.dMin	= std::min(stat.dMin, v.dValue);
					stat.dMax	= std::max(stat.dMax, v.dValue);
					stat.bRise	= stat.bRise && v.dValue >= stat.dPrev;
					stat.dPrev	= v.dValue;
					int	nSignificant	= 0;
					int	nDecimal		= 0;
					CountDigits(Unquote(strField), nSignificant, nDecimal);
					stat.nSignificant	= std::max(stat.nSignificant, nSignificant);
					stat.bExp			= stat.bExp || nDecimal < 0;
					stat.nDecimal		= std::max(stat.nDecimal, nDecimal);
				}
			}
		}
	}

	// 見出しが日時らしいか
	bool IsTimeHead(const CHsString& strHead)
	{
		CHsString	str	= strHead;
		str.MakeLower();
		return str.Find("time") >= 0 || str.Find("date") >= 0 || str.Find("\xE6\x97\xA5") >= 0		// 日
			|| str.Find("\xE6\x99\x82") >= 0;														// 時
	}

	// 1列目と2列目の内容から、日時の形を推定する
	EHsTextTime GuessTime(const CHsArray<ColStat>& aStat, const CHsString& strHead0)
	{
		if (aStat.IsEmpty())
		{
			return EHsTextTime::None;
		}
		const ColStat&	a	= aStat[0];
		if (aStat.GetSize() >= 2)
		{
			const ColStat&	b	= aStat[1];
			if ((a.Most(a.nDate) && b.Most(b.nTime)) || (a.Most(a.nTime) && b.Most(b.nDate)))
			{
				return EHsTextTime::Two;
			}
		}
		if (a.Most(a.nDateTime + a.nDate))
		{
			return EHsTextTime::One;
		}
		if (a.Most(a.nNumber) && a.bRise)
		{
			if (a.dMin >= 9e8 && a.dMax < 2.14e9)
			{
				return EHsTextTime::Unix;
			}
			if (a.dMin > 25569.0 && a.dMax < 73000.0 && IsTimeHead(strHead0))
			{
				return EHsTextTime::Excel;
			}
		}
		return EHsTextTime::None;
	}

	// 1行の時刻[秒]。読めなければ false
	bool RowTime(const CHsTextSample& sample, const HsTextCfg& cfg, int nDayCol, int nLine, double& dTime, bool& bRange)
	{
		CHsArray<CHsString>	aField;
		sample.Split(nLine, cfg.strDelim, aField);
		bRange = true;
		if (cfg.eTime == EHsTextTime::Two)
		{
			const Value	day		= Classify(HsImportAt(aField, nDayCol));
			const Value	clock	= Classify(HsImportAt(aField, 1 - nDayCol));
			if (!IsDay(day) || clock.eKind != EKind::Time)
			{
				return false;
			}
			dTime	= day.dValue + clock.dValue;
			bRange	= day.bRange;
			return true;
		}
		const Value	v	= Classify(HsImportAt(aField, 0));
		if (cfg.eTime == EHsTextTime::One)
		{
			dTime	= v.dValue;
			bRange	= v.bRange;
			return IsDay(v);
		}
		if (v.eKind != EKind::Number)
		{
			return false;
		}
		dTime = cfg.eTime == EHsTextTime::Excel ? (v.dValue - 25569.0) * 86400.0 - 32400.0 : v.dValue;
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	GuessFreq
	// [機能]	データの行の時刻から、周波数と、周期を書き出す必要があるかを調べる
	// [引数]	sample	: 先頭の行
	//			anLine	: データの行
	//			nDayCol	: 日付の列(0 から)
	//			cfg		: 設定先
	// [戻値]	なし
	// [備考]	読込みの自動は、行が3項目以上で、整数の秒の時刻が要る
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void GuessFreq(const CHsTextSample& sample, const CHsArray<int>& anLine, int nDayCol, HsTextCfg& cfg)
	{
		cfg.dAutoFreqHz	= 0.0;
		cfg.bNeedFixed	= true;
		cfg.bBadTime	= false;
		if (cfg.eTime == EHsTextTime::None || anLine.IsEmpty())
		{
			return;
		}
		double	dTime	= 0.0;
		bool	bRange	= true;
		cfg.bBadTime = !RowTime(sample, cfg, nDayCol, anLine[0], dTime, bRange) || !bRange;
		CHsArray<double>	adTime;
		bool				bWhole	= true;
		for (int64_t i = 0; i < anLine.GetSize(); ++i)
		{
			if (RowTime(sample, cfg, nDayCol, anLine[i], dTime, bRange))
			{
				adTime.Add(dTime);
				bWhole = bWhole && std::fabs(dTime - std::floor(dTime + 0.5)) < 1e-4;
			}
		}
		if (adTime.GetSize() < 2)
		{
			return;
		}
		CHsArray<double>	adDiff;
		bool				bZero	= false;
		bool				bBack	= false;
		for (int64_t i = 1; i < adTime.GetSize(); ++i)
		{
			const double	d	= adTime[i] - adTime[i - 1];
			bZero	= bZero || std::fabs(d) < 1e-7;
			bBack	= bBack || d < -1e-7;
			if (d > 1e-7)
			{
				adDiff.Add(d);
			}
		}
		if (adDiff.IsEmpty())
		{
			return;
		}
		double	dInterval	= 0.0;
		const double	dSpan	= adTime[adTime.GetSize() - 1] - adTime[0];
		if (bZero && !bBack && dSpan > 0.0)
		{
			// 時刻の刻みが粗い(秒で切り捨てた高速の記録など)
			// 時刻の変わる所の間で数えると、端の途中の区切りに左右されない
			int64_t	nFirst	= 0;
			int64_t	nLast	= 0;
			for (int64_t i = 1; i < adTime.GetSize(); ++i)
			{
				if (adTime[i] - adTime[i - 1] > 1e-7)
				{
					nFirst	= nFirst == 0 ? i : nFirst;
					nLast	= i;
				}
			}
			dInterval = nLast > nFirst ? (adTime[nLast] - adTime[nFirst]) / static_cast<double>(nLast - nFirst)
				: dSpan / static_cast<double>(adTime.GetSize() - 1);
		}
		else
		{
			std::sort(adDiff.GetData(), adDiff.GetData() + adDiff.GetSize());
			const double	dMedian	= adDiff[adDiff.GetSize() / 2];
			double			dSum	= 0.0;
			int64_t			nCount	= 0;
			for (int64_t i = 0; i < adDiff.GetSize(); ++i)
			{
				if (adDiff[i] >= dMedian * 0.5 && adDiff[i] <= dMedian * 1.5)
				{
					dSum += adDiff[i];
					++nCount;
				}
			}
			dInterval = dSum / static_cast<double>(nCount);
		}
		double	dFreq	= 1.0 / dInterval;
		if (dFreq > 1.5 && std::fabs(dFreq - std::floor(dFreq + 0.5)) < dFreq * 0.005)
		{
			dFreq = std::floor(dFreq + 0.5);
		}
		else if (dFreq < 1.0 && std::fabs(dInterval - std::floor(dInterval + 0.5)) < dInterval * 0.001)
		{
			dFreq = 1.0 / std::floor(dInterval + 0.5);
		}
		cfg.dAutoFreqHz = dFreq;
		// 読込みの自動で同じ結果になるのは、整数の秒の間隔だけ
		cfg.bNeedFixed = !bWhole || bZero || dInterval < 0.999 || cfg.eTime == EHsTextTime::Excel
			|| CountFields(sample.GetRawLine(anLine[0]), cfg.strDelim) < 3;
	}

	// 周波数[Hz]を、cfg の単位と点数にする
	void ToFreqType(double dHz, int& nType, double& dFreq)
	{
		static constexpr double	UNIT_SEC[]	= { 1.0, 60.0, 3600.0, 86400.0 };
		int	i	= 0;
		while (i < 3 && dHz * UNIT_SEC[i] < 0.9999)
		{
			++i;
		}
		nType	= HS_TMD_TIME_SEC + i;
		dFreq	= dHz * UNIT_SEC[i];
		if (std::fabs(dFreq - std::floor(dFreq + 0.5)) < 1e-6 * dFreq)
		{
			dFreq = std::floor(dFreq + 0.5);
		}
	}

	// 利用者が直した欄を、前の列から写す
	void KeepEdit(HsTextColumn& col, const CHsArray<HsTextColumn>& aOld, int64_t nIndex)
	{
		if (nIndex >= aOld.GetSize() || aOld[nIndex].strHead != col.strHead || col.eKind != aOld[nIndex].eKind)
		{
			return;
		}
		const HsTextColumn&	old	= aOld[nIndex];
		col.dwEdit = old.dwEdit;
		if (old.dwEdit & HS_TEXT_EDIT_NAME)		{ col.strName	= old.strName;	}
		if (old.dwEdit & HS_TEXT_EDIT_TAG)		{ col.strTag	= old.strTag;	}
		if (old.dwEdit & HS_TEXT_EDIT_UNIT)		{ col.strUnit	= old.strUnit;	}
		if (old.dwEdit & HS_TEXT_EDIT_TYPE)		{ col.nType		= old.nType;	}
		if (old.dwEdit & HS_TEXT_EDIT_MIN)		{ col.dMin		= old.dMin;		}
		if (old.dwEdit & HS_TEXT_EDIT_MAX)		{ col.dMax		= old.dMax;		}
		if (old.dwEdit & HS_TEXT_EDIT_DIGIT)	{ col.nDigit	= old.nDigit;	}
	}

	// TAG を重ならないようにする
	CHsString UniqueTag(const CHsString& strTag, const CHsStringArray& astrUsed)
	{
		CHsString	str	= strTag;
		for (int n = 2; astrUsed.Find(str) >= 0; ++n)
		{
			char	sz[16];
			std::snprintf(sz, sizeof(sz), "_%d", n);
			str = strTag.Left(TAG_SIZE - static_cast<int>(std::strlen(sz))) + sz;
		}
		return str;
	}

	// 見出しのない区分の条件の1文字
	char PatternChar(const CHsString& strField)
	{
		const Value	v	= Classify(strField);
		if (IsDay(v) || v.eKind == EKind::Time)
		{
			return 'D';
		}
		return v.eKind == EKind::Number || v.eKind == EKind::Empty ? 'N' : 'S';
	}

	// 区切りの cfg の書き方
	const char* DelimText(const CHsString& strDelim)
	{
		return strDelim == CHsString("\t") ? "\\t" : strDelim == CHsString(" ") ? "\\space"
			: strDelim == CHsString(";") ? "\\semicolon" : strDelim.GetData();
	}

	// cfg の行の、コメントと前後の空白を除く(読込みと同じ)
	CHsString CfgContent(const CHsString& strLine)
	{
		CHsString	str	= strLine;
		if (str.Find(';') >= 0)
		{
			str = str.Left(str.Find(';'));
		}
		if (str.Find("//") >= 0)
		{
			str = str.Left(str.Find("//"));
		}
		str.TrimRight("\r\n \t");
		str.TrimLeft(" \t");
		return str;
	}

	// cfg の1区分の範囲
	struct Block
	{
		int64_t		nTop		= 0;		// 区分の行の先頭(byte)
		int64_t		nContentEnd	= 0;		// 内容のある最後の行の末尾(byte)
		bool		bChannel	= false;	// チャンネルの行がある
		bool		bSetting	= false;	// 設定の行がある
		bool		bDelim		= false;	// 区切りの指定がある
		CHsString	strName;				// 区分の名前(UTF-8)
	};
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsTextNormalizeIso
// [機能]	ISO 8601 の日時を、「日付 時刻」の形にする
// [引数]	str		: 日時の文字列。'"' は除き、'T' は空白にする。時刻がなければ "0:00" を付ける
//			nShift	: 'Z' か時差があれば、日本時間に直すために足す秒数。なければ 0
// [戻値]	なし
// [備考]	日本時間とみなして秒にした値に、nShift を足す
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void HsTextNormalizeIso(CHsString& str, int32_t& nShift)
{
	nShift = 0;
	str.Remove('"');
	str = HsImportTrim(str);
	const int	nT	= str.Find('T');
	if (nT > 0 && str[nT - 1] >= '0' && str[nT - 1] <= '9')
	{
		str.SetAt(nT, ' ');
	}
	const int	nSpace	= str.Find(' ');
	if (nSpace < 0)
	{
		if (!str.IsEmpty())
		{
			str += " 0:00";
		}
		return;
	}
	// 時刻の後ろの 'Z' か "+hh:mm" "+hhmm" "+hh"
	const int	nLen	= str.GetLength();
	int			nZone	= -1;
	for (int i = nSpace + 1; i < nLen && nZone < 0; ++i)
	{
		if (str[i] == 'Z' || str[i] == 'z' || str[i] == '+' || str[i] == '-')
		{
			nZone = i;
		}
	}
	if (nZone < 0)
	{
		return;
	}
	int32_t	nOffset	= 0;
	if (str[nZone] == '+' || str[nZone] == '-')
	{
		CHsString	strZone	= str.Mid(nZone + 1);
		strZone.Remove(':');
		const int	n		= HsImportInt(strZone);
		const int	nHour	= strZone.GetLength() > 2 ? n / 100 : n;
		const int	nMin	= strZone.GetLength() > 2 ? n % 100 : 0;
		nOffset = (nHour * 3600 + nMin * 60) * (str[nZone] == '-' ? -1 : 1);
	}
	nShift	= 9 * 3600 - nOffset;
	str		= HsImportTrim(str.Left(nZone));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsTextTagHash
// [機能]	見出しの項目の一覧の値(FNV-1a)を求める
// [引数]	astrTag	: 読込みが分けた見出しの項目(Shift_JIS)
// [戻値]	値
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
uint32_t HsTextTagHash(const CHsStringArray& astrTag)
{
	uint32_t	n	= 2166136261u;
	for (int64_t i = 0; i < astrTag.GetSize(); ++i)
	{
		for (const char* p = astrTag[i].GetData(); *p != '\0'; ++p)
		{
			n = (n ^ static_cast<uint8_t>(*p)) * 16777619u;
		}
		n = (n ^ static_cast<uint8_t>('\n')) * 16777619u;
	}
	return n;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsTextMatchPattern
// [機能]	データの行が、見出しのない区分の条件に合うかを調べる
// [引数]	strLine		: データの行(Shift_JIS)
//			strDelim	: 区切り
//			strPattern	: 列ごとの D、N、S
// [戻値]	true:合う
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsTextMatchPattern(const CHsString& strLine, const CHsString& strDelim, const CHsString& strPattern)
{
	if (CountFields(strLine, strDelim) != strPattern.GetLength())
	{
		return false;
	}
	for (int i = 0; i < strPattern.GetLength(); ++i)
	{
		const CHsString	str	= Unquote(HsImportGetField(strLine, strDelim.GetData(), i));
		double			d	= 0.0;
		if (strPattern[i] == 'D' && !(str[0] >= '0' && str[0] <= '9'))
		{
			return false;
		}
		if (strPattern[i] == 'N' && !str.IsEmpty() && !ParseNumber(str, d))
		{
			return false;
		}
	}
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsTextSample::Load
// [機能]	ファイルの先頭の行を読む
// [引数]	pszUtf8Path	: ファイルのパス(UTF-8)
// [戻値]	結果
// [備考]	文字コードの判定と行の分け方は、読込みと同じ
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsTextLoad CHsTextSample::Load(const char* pszUtf8Path)
{
	m_astrLine.RemoveAll();
	CHsFile	file;
	if (!file.OpenRead(pszUtf8Path))
	{
		return EHsTextLoad::OpenError;
	}
	const int64_t	nSize	= file.GetSize();
	if (nSize <= 0)
	{
		return EHsTextLoad::Empty;
	}
	// NUL があればテキストではない(UTF-16 を含む)
	CHsByteArray	abTop;
	if (!abTop.SetSize(std::min<int64_t>(nSize, 4096)) || file.Read(abTop.GetData(), abTop.GetSize()) != abTop.GetSize())
	{
		return EHsTextLoad::OpenError;
	}
	if (std::memchr(abTop.GetData(), '\0', static_cast<size_t>(abTop.GetSize())))
	{
		return EHsTextLoad::Binary;
	}
	file.Close();
	CHsImportLineReader	reader;
	if (!reader.Open(pszUtf8Path))
	{
		return EHsTextLoad::OpenError;
	}
	m_bUtf8 = HsImportDetectUtf8(pszUtf8Path);
	reader.SetUtf8(m_bUtf8);
	CHsString	strLine;
	while (m_astrLine.GetSize() < SAMPLE_LINES && reader.GetPos() < SAMPLE_BYTES && reader.ReadRawLine(strLine))
	{
		m_astrLine.Add(strLine);
	}
	return m_astrLine.IsEmpty() ? EHsTextLoad::Empty : EHsTextLoad::Ok;
}

// 行(Shift_JIS)。範囲外は空
CHsString CHsTextSample::GetRawLine(int nLine) const
{
	return nLine >= 1 && nLine <= GetLines() ? m_astrLine[nLine - 1] : CHsString();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsTextSample::Split
// [機能]	行を区切りで分ける。読込みと同じく、引用符の中の区切りでも分ける
// [引数]	nLine		: 行の番号(1から)
//			strDelim	: 区切り
//			aField		: 項目(UTF-8)の出力先
// [戻値]	なし
// [備考]	範囲外と空の行は、0項目
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsTextSample::Split(int nLine, const CHsString& strDelim, CHsArray<CHsString>& aField) const
{
	aField.SetSize(0);
	const CHsString	str	= GetRawLine(nLine);
	if (str.IsEmpty() || strDelim.IsEmpty())
	{
		return;
	}
	CHsArray<CHsString>	aSjis;
	HsImportSplit(str, strDelim[0], aSjis);
	for (int64_t i = 0; i < aSjis.GetSize(); ++i)
	{
		aField.Add(CHsConv::SjisToUtf8(aSjis[i].GetData(), aSjis[i].GetLength()));
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsTextGuess
// [機能]	先頭の行から、読込設定を推定する
// [引数]	sample	: 先頭の行
//			hint	: 利用者が決めた条件
//			cfg		: 出力先。区分の名前、周期の指定、空欄の扱いは変えず、直した列の欄は残す
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void HsTextGuess(const CHsTextSample& sample, const HsTextHint& hint, HsTextCfg& cfg)
{
	cfg.strDelim	= hint.strDelim.IsEmpty() ? GuessDelim(sample) : hint.strDelim;
	cfg.bQuoteSplit	= false;
	// 見出しとデータの行---------------------------------------------------------------------------
	int	nData	= hint.nDataLine;
	if (nData <= 0)
	{
		nData = GuessDataLine(sample, cfg.strDelim, hint.nTagLine > 0 ? hint.nTagLine + 1 : 1);
		if (nData <= 0)		// データらしい行がなければ、2行目
		{
			const int	nFirst	= NextLine(sample, 0, 1);
			nData = hint.nTagLine > 0 ? hint.nTagLine + 1 : std::max(NextLine(sample, nFirst, 1), 1);
		}
	}
	int	nTag	= hint.nTagLine;
	if (nTag < 0)
	{
		nTag = NextLine(sample, nData, -1);
		if (nTag > 0 && CountFields(sample.GetRawLine(nTag), cfg.strDelim) < 2
			&& CountFields(sample.GetRawLine(nData), cfg.strDelim) >= 2)
		{
			nTag = 0;
		}
	}
	cfg.nTagLine	= nTag;
	cfg.nDataLine	= nData;

	// 列の数と見出し。見出しの項目は、読込みと同じく引用符を除いて分ける---------------------------
	CHsStringArray	astrHead;
	CHsArray<CHsString>	aField;
	if (nTag > 0)
	{
		CHsString	str	= sample.GetRawLine(nTag);
		str.Remove('"');
		CHsArray<CHsString>	aSjis;
		HsImportSplit(str, cfg.strDelim[0], aSjis);
		for (int64_t i = 0; i < aSjis.GetSize(); ++i)
		{
			astrHead.Add(HsImportTrim(CHsConv::SjisToUtf8(aSjis[i].GetData(), aSjis[i].GetLength())));
		}
	}
	else
	{
		sample.Split(nData, cfg.strDelim, aField);
		for (int64_t i = 0; i < aField.GetSize(); ++i)
		{
			char	sz[16];
			std::snprintf(sz, sizeof(sz), "CH%d", static_cast<int>(i + 1));
			astrHead.Add(sz);
		}
	}
	const int	nColumns	= static_cast<int>(std::min<int64_t>(astrHead.GetSize(), HS_IMPORT_CHANNEL_MAX));

	// 列の内容と日時の形---------------------------------------------------------------------------
	CHsArray<int>		anLine;
	DataLines(sample, nData, anLine);
	CHsArray<ColStat>	aStat;
	Survey(sample, cfg.strDelim, anLine, nColumns, aStat, cfg.bQuoteSplit);
	cfg.eTime = hint.nTime >= 0 ? static_cast<EHsTextTime>(hint.nTime)
		: GuessTime(aStat, nColumns > 0 ? astrHead[0] : CHsString());
	if (cfg.eTime == EHsTextTime::Two && nColumns < 2)
	{
		cfg.eTime = EHsTextTime::One;
	}
	const int	nDayCol	= cfg.eTime == EHsTextTime::Two && aStat[1].nDate + aStat[1].nDateTime
		> aStat[0].nDate + aStat[0].nDateTime ? 1 : 0;
	cfg.bIso		= false;
	char	cDayDelim	= '\0';
	for (int i = 0; i < nColumns; ++i)
	{
		cfg.bIso	= cfg.bIso || aStat[i].bIso;
		if (cDayDelim == '\0' || i == nDayCol)
		{
			cDayDelim = aStat[i].cDayDelim != '\0' ? aStat[i].cDayDelim : cDayDelim;
		}
	}
	cfg.strDayDelim	= !hint.strDayDelim.IsEmpty() ? hint.strDayDelim
		: cDayDelim != '\0' ? CHsString(cDayDelim) : CHsString("/");

	// 周期-----------------------------------------------------------------------------------------
	GuessFreq(sample, anLine, nDayCol, cfg);

	// 列の設定-------------------------------------------------------------------------------------
	const CHsArray<HsTextColumn>	aOld	= cfg.aCol;
	cfg.aCol.SetSize(0);
	CHsStringArray	astrTag;
	if (cfg.eTime != EHsTextTime::None)
	{
		astrTag.Add("TIME");
	}
	int	nSeq	= 0;
	for (int i = 0; i < nColumns; ++i)
	{
		const ColStat&	stat	= aStat[i];
		HsTextColumn	col;
		col.strHead	= astrHead[i];
		if (cfg.eTime != EHsTextTime::None && i == 0)
		{
			col.eKind	= EHsTextColumn::Time;
			col.strName	= "\xE6\x97\xA5\xE6\x99\x82";		// 日時
			col.strTag	= "TIME";
			col.nType	= cfg.eTime == EHsTextTime::Excel ? HS_TMD_TYPE_TIME2 : HS_TMD_TYPE_TIME;
			col.dMin	= 0.0;
			col.dMax	= 1.0;
			col.nDigit	= 0;
		}
		else if (cfg.eTime == EHsTextTime::Two && i == 1)
		{
			col.eKind = EHsTextColumn::Joined;
		}
		else if (col.strHead.IsEmpty())
		{
			col.eKind = EHsTextColumn::NoHead;
		}
		else
		{
			++nSeq;
			SplitHead(col.strHead, col.strName, col.strUnit);
			col.strName	= Cut(Clean(col.strName), NAME_SIZE);
			col.strUnit	= Cut(Clean(col.strUnit), UNIT_SIZE);
			col.strTag	= nTag > 0 ? MakeTag(col.strName) : CHsString();
			if (col.strTag.IsEmpty())
			{
				char	sz[16];
				std::snprintf(sz, sizeof(sz), "CH%d", nSeq);
				col.strTag = sz;
			}
			col.strTag = UniqueTag(col.strTag, astrTag);
			astrTag.Add(col.strTag);
			if (col.strName.IsEmpty())
			{
				col.strName = col.strTag;
			}
			// 型と範囲
			if (stat.Most(stat.nDateTime + (cfg.bIso ? stat.nDate : 0)))
			{
				col.nType	= HS_TMD_TYPE_TIME;
				col.dMax	= 1.0;
				col.nDigit	= 0;
			}
			else
			{
				col.nType	= stat.nSignificant > 7 ? HS_TMD_TYPE_R64 : HS_TMD_TYPE_R32;
				col.nDigit	= stat.bExp || stat.nNumber == 0 ? -1 : stat.nDecimal;
				NiceRange(stat.dMin, stat.dMax, col.dMin, col.dMax);
				const int	nOther	= stat.Filled() - stat.nNumber;
				if (nOther > 0)
				{
					col.dwNote |= stat.nNumber == 0 || nOther > stat.nNumber
						? HS_TEXT_NOTE_TEXT : HS_TEXT_NOTE_SOME_TEXT;
				}
				if (stat.nComma > 0)
				{
					col.dwNote |= HS_TEXT_NOTE_COMMA;
				}
			}
		}
		if (col.eKind == EHsTextColumn::Time || col.eKind == EHsTextColumn::Value)
		{
			if (nTag > 0 && col.strHead.FindOneOf(";=") >= 0)
			{
				col.dwNote |= HS_TEXT_NOTE_NO_DEF;
			}
			if (nTag > 0 && col.strHead.Find("//") >= 0)
			{
				col.dwNote |= HS_TEXT_NOTE_NO_DEF;
			}
		}
		for (int j = 0; j < nColumns; ++j)
		{
			if (j != i && !col.strHead.IsEmpty() && astrHead[j] == col.strHead)
			{
				col.dwNote |= HS_TEXT_NOTE_SAME_HEAD;
			}
		}
		KeepEdit(col, aOld, i);
		cfg.aCol.Add(col);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsTextMakeName
// [機能]	ファイルの名前(拡張子を除く)から、区分の名前を作る
// [引数]	pszUtf8Path	: ファイルのパス(UTF-8)
// [戻値]	区分の名前
// [備考]	区分の行に書けない文字は '_' にする
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString HsTextMakeName(const char* pszUtf8Path)
{
	const char*	pName	= pszUtf8Path;
	for (const char* p = pszUtf8Path; *p != '\0'; ++p)
	{
		if (*p == '/' || *p == '\\')
		{
			pName = p + 1;
		}
	}
	CHsString	str	= pName;
	const int	nDot	= str.ReverseFind('.');
	if (nDot > 0)
	{
		str = str.Left(nDot);
	}
	for (const char c : { '[', ']', ';', '=' })
	{
		str.Replace(c, '_');
	}
	str = Cut(Clean(str), 100);
	return str.IsEmpty() ? CHsString("TEXT") : str;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsTextMakeSection
// [機能]	MF_TXT.cfg の区分の文字列を作る
// [引数]	sample	: 先頭の行
//			cfg		: 読込設定
// [戻値]	区分の文字列(UTF-8、行の区切りは '\n')
// [備考]	ほかのファイルと取り違えないように、見出しの値(TagHash)か、列の内容(NoTag)を条件にする
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString HsTextMakeSection(const CHsTextSample& sample, const HsTextCfg& cfg)
{
	CHsString	str	= "[";
	str += cfg.strName;
	str += "]\n";
	const auto	Line	= [&str](const char* pszKey, const char* pszValue)
	{
		str += pszKey;
		str += "=";
		str += pszValue;
		str += "\n";
	};
	const auto	Number	= [&Line](const char* pszKey, double dValue)
	{
		char	sz[32];
		std::snprintf(sz, sizeof(sz), "%.10g", dValue);
		Line(pszKey, sz);
	};
	const bool	bTime	= cfg.eTime != EHsTextTime::None;
	int			nDayCol	= 0;
	if (cfg.eTime == EHsTextTime::Two)
	{
		CHsArray<CHsString>	aField;
		sample.Split(cfg.nDataLine, cfg.strDelim, aField);
		nDayCol = !IsDay(Classify(HsImportAt(aField, 0))) && IsDay(Classify(HsImportAt(aField, 1))) ? 1 : 0;
	}
	// 区切りと日時---------------------------------------------------------------------------------
	Line("Delimita", DelimText(cfg.strDelim));
	Number("TimeType", cfg.eTime == EHsTextTime::Unix ? 1 : cfg.eTime == EHsTextTime::Excel ? 2 : 0);
	Line("DayDelimita", DelimText(cfg.strDayDelim));
	Number("DayCol", cfg.eTime == EHsTextTime::Two ? nDayCol + 1 : 1);
	Number("TimeCol", cfg.eTime == EHsTextTime::Two ? 2 - nDayCol : 0);
	if (cfg.eTime == EHsTextTime::Two)
	{
		Line("JoinTime", "1");
	}
	if (cfg.bIso)
	{
		Line("IsoTime", "1");
	}
	if (!bTime)
	{
		Line("NoTime", "1");
	}
	Number("Data Line", cfg.nDataLine);
	Line("Comment Line", "0");

	// 周期-----------------------------------------------------------------------------------------
	if (cfg.bFixed || cfg.bNeedFixed || !bTime)
	{
		int		nType	= cfg.nFreqType;
		double	dFreq	= cfg.dFreq;
		if (!cfg.bFixed)
		{
			ToFreqType(cfg.dAutoFreqHz > 0.0 ? cfg.dAutoFreqHz : 1.0, nType, dFreq);
		}
		Number("MeasFreqType", nType);
		Number("MeasFreq", dFreq);
		if (bTime)
		{
			Line("StartTime", "1");
		}
	}
	Line("EmptyMissing", cfg.bMissing ? "1" : "0");

	// ファイルの識別-------------------------------------------------------------------------------
	CHsString	strInclude;
	if (cfg.nTagLine > 0)
	{
		Number("Tag Line", cfg.nTagLine);
		const CHsString	strRaw	= sample.GetRawLine(cfg.nTagLine);
		CHsString		strHead	= CHsConv::SjisToUtf8(strRaw.GetData(), strRaw.GetLength());
		// cfg の行は ';' "//" から後ろがコメント、'=' の後ろは別の値になる
		for (const char* psz : { ";", "//", "=" })
		{
			if (strHead.Find(psz) >= 0)
			{
				strHead = strHead.Left(strHead.Find(psz));
			}
		}
		strHead.TrimRight(" \t");
		if (!strHead.IsEmpty())
		{
			Number("Check Line", cfg.nTagLine);
			Line("Check String", strHead);
		}
		// 含むべき見出し。区切りになる文字を含まない、一番長いもの
		CHsStringArray	astrTag;
		CHsString		strLine	= strRaw;
		strLine.Remove('"');
		CHsArray<CHsString>	aSjis;
		HsImportSplit(strLine, cfg.strDelim[0], aSjis);
		for (int64_t i = 0; i < aSjis.GetSize(); ++i)
		{
			astrTag.Add(HsImportTrim(aSjis[i]));
		}
		for (int64_t i = 0; i < cfg.aCol.GetSize(); ++i)
		{
			const CHsString&	strTag	= cfg.aCol[i].strHead;
			if (strTag.FindOneOf(",;=") < 0 && strTag.Find("//") < 0 && strTag.GetLength() > strInclude.GetLength())
			{
				strInclude = strTag;
			}
		}
		Line("Include", strInclude);
		char	sz[16];
		std::snprintf(sz, sizeof(sz), "%08X", static_cast<unsigned int>(HsTextTagHash(astrTag)));
		Line("TagHash", sz);
	}
	else
	{
		Line("Tag Line", "0");
		CHsString			strPattern;
		CHsArray<CHsString>	aField;
		sample.Split(cfg.nDataLine, cfg.strDelim, aField);
		for (int64_t i = 0; i < aField.GetSize(); ++i)
		{
			strPattern += PatternChar(aField[i]);
		}
		Line("Include", "CH");
		Line("NoTag", strPattern);
	}
	Line("Exclude", "");

	// チャンネルの行-------------------------------------------------------------------------------
	str += ";\xE5\x90\x8D\xE7\xA7\xB0\tTAG\t\xE5\x8D\x98\xE4\xBD\x8D\t\xE5\x9E\x8B\tZERO\tSPAN\tMIN\tMAX\tSLOPE\t"
		"OFFSET\tDIGIT\tDELAY\t\xE5\x85\x83\xE3\x81\xAE\xE8\xA6\x8B\xE5\x87\xBA\xE3\x81\x97\n";
	for (int64_t i = 0; i < cfg.aCol.GetSize(); ++i)
	{
		const HsTextColumn&	col	= cfg.aCol[i];
		if ((col.eKind != EHsTextColumn::Value && col.eKind != EHsTextColumn::Time)
			|| (col.dwNote & HS_TEXT_NOTE_NO_DEF))
		{
			continue;
		}
		CHsString	strName	= Cut(Clean(col.strName), NAME_SIZE);
		CHsString	strTag	= Cut(Clean(col.strTag), TAG_SIZE);
		if (strName.IsEmpty())
		{
			strName = strTag.IsEmpty() ? CHsString("_") : strTag;
		}
		if (IsKeyLike(strName))
		{
			strName = CHsString("_") + strName;
		}
		double	dMin	= col.dMin;
		double	dMax	= col.dMax;
		if (!(dMin < dMax))
		{
			dMax = dMin + 1.0;
		}
		char	szLine[256];
		std::snprintf(szLine, sizeof(szLine), "\t%d\t%.9g\t%.9g\t%.9g\t%.9g\t1\t0\t%d\t0", col.nType, dMin, dMax, dMin,
			dMax, col.nDigit);
		str += strName;
		str += "\t";
		str += strTag;
		str += "\t";
		str += Cut(Clean(col.strUnit), UNIT_SIZE);
		str += szLine;
		if (!col.strHead.IsEmpty())
		{
			str += "\t";
			str += col.strHead;
		}
		str += "\n";
	}
	return str;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsTextEditCfg
// [機能]	今の cfg の内容の先頭に区分を加える。同じ名前の区分は取り除く
// [引数]	abOld		: 今の内容
//			bExists		: true:ファイルがある
//			strSection	: 区分の文字列(UTF-8、行の区切りは '\n')。先頭の行は [名前]
//			bReplace	: true:同じ名前の区分があれば置き換える
//			abNew		: 新しい内容の出力先
// [戻値]	結果
// [備考]	ほかの byte は変えない。文字コードと改行は今のファイルに合わせ、新しいファイルは UTF-8 と CRLF。
//			区分の前に設定の行があるときは、区分の後に "[]" を置いて、その扱いを変えない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsTextEdit HsTextEditCfg(const CHsByteArray& abOld, bool bExists, const CHsString& strSection, bool bReplace,
	CHsByteArray& abNew)
{
	const char*		pOld	= reinterpret_cast<const char*>(abOld.GetData());
	const int64_t	nOld	= abOld.GetSize();
	if (nOld > 0 && std::memchr(pOld, '\0', static_cast<size_t>(nOld)))
	{
		return EHsTextEdit::BadFile;
	}
	// 文字コードと改行-----------------------------------------------------------------------------
	const bool	bUtf8	= !bExists || HsImportIsUtf8(abOld)
		|| std::all_of(abOld.GetData(), abOld.GetData() + nOld, [](uint8_t c) { return c < 0x80; });
	const int64_t	nBom	= bUtf8 && nOld >= 3 && std::memcmp(pOld, "\xEF\xBB\xBF", 3) == 0 ? 3 : 0;
	bool	bCrLf	= !bExists;
	for (int64_t i = 0; i < nOld; ++i)
	{
		if (pOld[i] == '\n')
		{
			bCrLf = i > 0 && pOld[i - 1] == '\r';
			break;
		}
	}
	// 区分の文字列をファイルの形にする-------------------------------------------------------------
	CHsString	strNew	= strSection;
	if (!bUtf8)
	{
		const CHsString	strSjis	= HsImportUtf8ToSjis(strSection);
		CHsString		strBack	= strSection;
		strBack.Replace("\xC2\xB2", "2");
		strBack.Replace("\xC2\xB3", "3");
		strBack.Replace("\xC2\xB5", "\xCE\xBC");
		if (CHsConv::SjisToUtf8(strSjis.GetData(), strSjis.GetLength()) != strBack)
		{
			return EHsTextEdit::Unwritable;
		}
		strNew = strSjis;
	}
	const auto	Decode	= [bUtf8](const char* p, int64_t n)
	{
		return bUtf8 ? CHsString(p, static_cast<int>(n)) : CHsConv::SjisToUtf8(p, static_cast<int>(n));
	};
	if (bCrLf)
	{
		strNew.Replace("\n", "\r\n");
	}

	// 今の内容を区分に分ける。先頭の要素は、最初の区分より前---------------------------------------
	CHsArray<Block>	aBlock;
	aBlock.Add(Block());
	for (int64_t nTop = nBom; nTop < nOld; )
	{
		const void*		pLf		= std::memchr(pOld + nTop, '\n', static_cast<size_t>(nOld - nTop));
		const int64_t	nNext	= pLf ? static_cast<const char*>(pLf) - pOld + 1 : nOld;
		const CHsString	str		= CfgContent(Decode(pOld + nTop, nNext - nTop));
		if (str.Find("[") == 0)
		{
			Block	block;
			block.nTop			= nTop;
			block.nContentEnd	= nNext;
			block.strName		= HsImportGetField(HsImportGetField(str, '[', 1), ']', 0);
			aBlock.Add(block);
		}
		else if (!str.IsEmpty())
		{
			Block&	block	= aBlock[aBlock.GetSize() - 1];
			const int	nFields	= HsImportGetFieldCount(str, '\t');
			if (str.Find("Check String") != 0 && (nFields == 4 || nFields > 10))
			{
				block.bChannel = true;
			}
			else
			{
				block.bSetting	= true;
				block.bDelim	= block.bDelim || str.Find("Delimita") == 0;
			}
			block.nContentEnd = nNext;
		}
		nTop = nNext;
	}

	// 同じ名前の区分-------------------------------------------------------------------------------
	const int		nEnd	= strSection.Find("]\n");
	const CHsString	strName	= strSection.Mid(1, nEnd - 1);
	int64_t			nSame	= -1;
	bool			bCarry	= false;		// 前の区分の設定が、調べている区分へ引き継がれる
	for (int64_t i = 1; i < aBlock.GetSize() && nSame < 0; ++i)
	{
		const Block&	prev	= aBlock[i - 1];
		bCarry = !prev.bChannel && (bCarry || prev.bSetting);
		if (aBlock[i].strName == strName)
		{
			nSame = i;
		}
	}
	if (nSame >= 0)
	{
		if (!bReplace)
		{
			return EHsTextEdit::Exists;
		}
		const Block&	block	= aBlock[nSame];
		const Block&	prev	= aBlock[nSame - 1];
		const bool		bLast	= nSame == aBlock.GetSize() - 1;
		if (bCarry || !block.bChannel || (bLast && nSame > 1 && prev.bChannel && !prev.bDelim))
		{
			return EHsTextEdit::CannotReplace;
		}
	}

	// 組み立て-------------------------------------------------------------------------------------
	const bool	bPreamble	= aBlock[0].bSetting || aBlock[0].bChannel;
	int64_t		nCutTop		= nSame >= 0 ? aBlock[nSame].nTop : 0;
	int64_t		nCutEnd		= nSame >= 0 ? aBlock[nSame].nContentEnd : 0;
	const bool	bInPlace	= nSame >= 0 && nCutTop == nBom;
	CHsString	strHead		= strNew;
	if (!bInPlace)
	{
		if (bPreamble)
		{
			strHead += bCrLf ? "[]\r\n" : "[]\n";
		}
		if (nOld > nBom)
		{
			strHead += bCrLf ? "\r\n" : "\n";
		}
	}
	const int64_t	nHead	= strHead.GetLength();
	const int64_t	nSkip	= nSame >= 0 ? nCutEnd - nCutTop : 0;
	if (!abNew.SetSize(nOld + nHead - nSkip))
	{
		return EHsTextEdit::NoMemory;
	}
	char*		p	= reinterpret_cast<char*>(abNew.GetData());
	const auto	Put	= [&p](const char* pFrom, int64_t n)
	{
		if (n > 0)
		{
			std::memcpy(p, pFrom, static_cast<size_t>(n));
			p += n;
		}
	};
	Put(pOld, nBom);
	Put(strHead.GetData(), nHead);
	if (nSame >= 0)
	{
		Put(pOld + nBom, nCutTop - nBom);
		Put(pOld + nCutEnd, nOld - nCutEnd);
	}
	else
	{
		Put(pOld + nBom, nOld - nBom);
	}
	return EHsTextEdit::Ok;
}
