//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsValueText.cpp
//	目的		:	データの値の文字列化
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "lib/HsMeas/HsValueText.h"

#include <cmath>
#include <ctime>

namespace
{
	constexpr double	TIME_LIMIT	= 1.0e15;	// time_t に変換してよい範囲

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FormatTime
	// [機能]	time_t の値をローカル時刻の文字列にする
	// [引数]	dTime		: time_t の値
	//			pszFormat	: strftime の書式
	// [戻値]	日時の文字列。変換できなければ空
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	CHsString FormatTime(double dTime, const char* pszFormat)
	{
		if (!(std::fabs(dTime) < TIME_LIMIT))
		{
			return CHsString();
		}
		const std::time_t	t	= static_cast<std::time_t>(dTime);
		const std::tm*		p	= std::localtime(&t);
		char				sz[64];
		if (!p || std::strftime(sz, sizeof(sz), pszFormat, p) == 0)
		{
			return CHsString();
		}
		return CHsString(sz);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FormatExcelTime
	// [機能]	Excelシリアル値を日時の文字列にする
	// [引数]	dValue		: Excelシリアル値
	//			pszFormat	: strftime の書式
	// [戻値]	日時の文字列
	// [備考]	旧版は日本時間(+9時間)の固定で time_t にする
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	CHsString FormatExcelTime(double dValue, const char* pszFormat)
	{
		return FormatTime((dValue - 25569) * 86400 - 32400, pszFormat);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FormatSerial
	// [機能]	Excelシリアル値の型(TIME2)の値を、単位に応じた文字列にする
	// [引数]	channel	: チャンネル情報
	//			dValue	: Excelシリアル値
	// [戻値]	文字列
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	CHsString FormatSerial(const CHsScaleData& channel, double dValue)
	{
		const char*			DATE_TIME	= "%Y/%m/%d %H:%M:%S";
		const CHsString&	strUnit		= channel.GetUnit();
		const int			nDigit		= channel.GetDigit();
		// 単位が空なら日時=========================================================================
		if (strUnit.IsEmpty())
		{
			return FormatExcelTime(dValue, DATE_TIME);
		}
		// 経過時間の単位は換算した数値=============================================================
		if (strUnit.CompareNoCase("sec") == 0 || strUnit == "秒")
		{
			return HsFormatF(dValue * (24.0 * 60.0 * 60.0), nDigit);
		}
		if (strUnit.CompareNoCase("min") == 0 || strUnit == "分")
		{
			return HsFormatF(dValue * (24.0 * 60.0), nDigit);
		}
		if (strUnit.CompareNoCase("hour") == 0 || strUnit == "時間")
		{
			return HsFormatF(dValue * 24.0, nDigit);
		}
		if (strUnit.CompareNoCase("day") == 0 || strUnit == "日")
		{
			return HsFormatByDigit(nDigit, dValue);
		}
		// 日付や時刻の書式の単位===================================================================
		if (strUnit.CompareNoCase("y/m/d") == 0)
		{
			return FormatExcelTime(dValue, "%Y/%m/%d");
		}
		if (strUnit.CompareNoCase("h:m:s") == 0)
		{
			CHsString	str	= FormatExcelTime(dValue, "%H:%M:%S");
			// 1日を超える場合は、時の欄を通算の時間にする
			if (dValue > 1.0)
			{
				CHsString	strHours;
				strHours.Format("%d:%s:%s", HsValueToInt(dValue * 24.0),
					str.GetField(':', 1).GetData(), str.GetField(':', 2).GetData());
				str = strHours;
			}
			return str;
		}
		if (strUnit.CompareNoCase("hh:m:s") == 0)
		{
			CHsString	str;
			str.Format("%d:%02d:%02d", HsValueToInt(dValue * 24.0),
				HsValueToInt(dValue * 24.0 * 60.0) % 60, HsValueToInt(dValue * 24.0 * 3600.0) % 60);
			return str;
		}
		return FormatExcelTime(dValue, DATE_TIME);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsValueToInt
// [機能]	実数を整数にする。VC6の (int) と同じで、int の範囲を超えた分は下位32bit
// [引数]	d	: 変換する値
// [戻値]	変換した値。絶対値が 9.0e18 以上、または数でなければ 0
// [備考]	HsFtolInt とは、絶対値が 9.0e18 から 9.2e18 の範囲だけ結果が違う
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int HsValueToInt(double d)
{
	return std::fabs(d) < 9.0e18 ? static_cast<int>(static_cast<uint32_t>(static_cast<int64_t>(d))) : 0;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsFormatByDigit
// [機能]	小数点指定に応じて値を文字列にする
// [引数]	nDigit	: 小数点以下の桁数。負なら %g
//			dValue	: 値
// [戻値]	文字列
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString HsFormatByDigit(int nDigit, double dValue)
{
	return nDigit < 0 ? HsFormatG(dValue) : HsFormatF(dValue, nDigit);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsFormatValue
// [機能]	チャンネルの型に応じて、値を文字列にする
// [引数]	channel		: チャンネル情報
//			dValue		: 値
//			pszInvalid	: 値が無効なときの文字列
// [戻値]	文字列
// [備考]	有効範囲外は pszInvalid。時刻型は日時や経過時間にする
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString HsFormatValue(const CHsScaleData& channel, double dValue, const char* pszInvalid)
{
	const CHsString	strInvalid	= pszInvalid;
	// 時刻型---------------------------------------------------------------------------------------
	if (channel.GetDataType() == HS_TMD_TYPE_TIME)
	{
		return (dValue < 0.0 || std::isnan(dValue)) ? strInvalid : FormatTime(dValue, "%Y/%m/%d %H:%M:%S");
	}
	if (channel.GetDataType() == HS_TMD_TYPE_TIME2)
	{
		return (dValue < 0.0 || std::isnan(dValue)) ? strInvalid : FormatSerial(channel, dValue);
	}
	// 数値は有効範囲内だけ-------------------------------------------------------------------------
	if (channel.GetMinLimit() < channel.GetMaxLimit() && channel.IsValidValue(dValue))
	{
		return HsFormatByDigit(channel.GetDigit(), dValue);
	}
	return strInvalid;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsFormatData
// [機能]	データの1点を文字列にする
// [引数]	data		: 対象のデータ
//			nCh			: チャンネル番号。範囲外なら最後のチャンネル
//			nPos		: データの位置
//			bCorrect	: true:遅れの補正をする
//			pszInvalid	: 値が無効なときの文字列
// [戻値]	文字列
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString HsFormatData(const CHsDataMF& data, int nCh, int64_t nPos, bool bCorrect, const char* pszInvalid)
{
	if (nCh < 0 || nCh >= data.GetChannels())
	{
		nCh = data.GetChannels() - 1;
	}
	return HsFormatValue(data.GetChannel(nCh), data.GetData(nCh, nPos, bCorrect), pszInvalid);
}
