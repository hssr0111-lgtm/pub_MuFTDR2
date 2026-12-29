//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ・計算）
//	ファイル名	:	HsSaveRange.cpp
//	目的		:	旧 CDataInfoPage3 の DoDataExchange と CMuFTDRDoc の CalcRange, CalcStep の換算
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "core/HsSaveRange.h"

#include "lib/HsMeas/HsDateTime.h"
#include "lib/base/HsNumText.h"

namespace
{
	// EHsRangeUnit の順の、時間の単位
	constexpr int	UNIT_MODE[]	= { HS_TIME_MODE_PERCENT, HS_TIME_MODE_DATANUM, HS_TIME_MODE_DEFAULT };

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ToCount
	// [機能]	実数を位置や個数にする
	// [引数]	d	: 変換する値
	// [戻値]	0 ～ 4294967295 に収めた整数。0 以下と非数は 0
	// [備考]	旧版の位置は DWORD
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int64_t ToCount(double d)
	{
		return d > 0.0 ? (d < 4294967295.0 ? static_cast<int64_t>(d) : int64_t(4294967295)) : 0;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Format
	// [機能]	値を欄の表示文字列にする
	// [引数]	data	: 対象のデータ
	//			nMode	: 値の単位
	//			dValue	: 値
	// [戻値]	データ番号は小数点以下なし、それ以外は %g の文字列
	// [備考]	時間の単位は、6桁で1点の違いが出ないときは桁を増やす
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	CHsString Format(const CHsDataMF& data, int nMode, double dValue)
	{
		if (nMode == HS_TIME_MODE_DATANUM)
		{
			return HsFormatF(dValue, 0);
		}
		return nMode == HS_TIME_MODE_PERCENT ? HsFormatG(dValue)
			: HsFormatG(dValue, HsTimeDigits(dValue, data.GetTime(nMode, 1)));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Parse
	// [機能]	欄の文字列を数値にする
	// [引数]	pszText	: 欄の文字列
	// [戻値]	数値
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double Parse(const char* pszText)
	{
		return CHsString(pszText).Double();
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsSavePos
// [機能]	単位を持つ値をデータの位置にする(旧 GetPos)
// [引数]	data		: 対象のデータ
//			nMode		: dPos の単位。HS_TIME_MODE_PERCENT、HS_TIME_MODE_DATANUM、HS_TIME_MODE_DEFAULT か HS_TMD_TIME_xxx
//			dPos		: 値
//			bCorrect	: true:遅れ補正後のデータ数を使う
// [戻値]	データの位置
// [備考]	データ№は範囲に丸めない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int64_t HsSavePos(const CHsDataMF& data, int nMode, double dPos, bool bCorrect)
{
	if (nMode == HS_TIME_MODE_DATANUM)
	{
		return ToCount(dPos);
	}
	const int64_t	nSteps	= bCorrect ? data.GetSteps() : data.GetAbsSteps();
	const double	dRate	= data.GetSmpRateHz();
	double			dRet	= 0.0;
	// 単位ごとの換算-------------------------------------------------------------------------------
	switch (nMode)
	{
	case HS_TIME_MODE_PERCENT:	dRet = static_cast<double>(nSteps) * dPos / 100.0;	break;
	case HS_TIME_MODE_DEFAULT:	dRet = dPos * data.GetRate();					break;
	case HS_TMD_TIME_NSEC:		dRet = dPos * dRate / 1000000000.0;				break;
	case HS_TMD_TIME_USEC:		dRet = dPos * dRate / 1000000.0;				break;
	case HS_TMD_TIME_MSEC:		dRet = dPos * dRate / 1000.0;					break;
	case HS_TMD_TIME_SEC:		dRet = dPos * dRate;							break;
	case HS_TMD_TIME_MIN:		dRet = dPos * dRate * 60.0;						break;
	case HS_TMD_TIME_HOUR:		dRet = dPos * dRate * 3600.0;					break;
	case HS_TMD_TIME_DAY:		dRet = dPos * dRate * 86400.0;					break;
	case HS_TMD_TIME_WEEK:		dRet = dPos * dRate * 604800.0;					break;
	}
	return std::min(ToCount(dRet), nSteps);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsSaveTime
// [機能]	データの位置を指定の単位の値にする(旧 GetTime)
// [引数]	data	: 対象のデータ
//			nMode	: 単位
//			nPos	: データの位置
// [戻値]	指定の単位の値
// [備考]	％は、位置が絶対でも遅れ補正後のデータ数を使う
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
double HsSaveTime(const CHsDataMF& data, int nMode, int64_t nPos)
{
	if (nMode == HS_TIME_MODE_PERCENT && data.GetSteps() <= 1)
	{
		return nPos > 0 ? 100.0 : 0.0;
	}
	return data.GetTime(nMode, nPos);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsCalcSaveRange
// [機能]	範囲を位置に直して、nNewMode の単位の値にする(旧 CalcRange)
// [引数]	data		: 対象のデータ
//			nMode		: 今の単位
//			dFrom		: 開始点の入出力
//			dTo			: 終了点の入出力
//			nNewMode	: 新しい単位
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void HsCalcSaveRange(const CHsDataMF& data, int nMode, double& dFrom, double& dTo, int nNewMode)
{
	// 終了点は開始点より前にしない
	const int64_t	nStart	= HsSavePos(data, nMode, dFrom, false);
	const int64_t	nEnd	= std::max(nStart, HsSavePos(data, nMode, dTo, false));
	dFrom	= HsSaveTime(data, nNewMode, nStart);
	dTo		= HsSaveTime(data, nNewMode, nEnd);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsSaveRange::Reset
// [機能]	ファイルを開いたときの状態(全部、間隔1)にする
// [引数]	data	: 対象のデータ
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsSaveRange::Reset(const CHsDataMF& data)
{
	*this = CHsSaveRange();
	CalcRange(data);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsSaveRange::Refresh
// [機能]	ページを表示するときの再計算
// [引数]	data	: 対象のデータ
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsSaveRange::Refresh(const CHsDataMF& data)
{
	CalcRange(data);
	Exchange(data, nullptr, false);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsSaveRange::CalcRange
// [機能]	今の単位のまま範囲を丸め直し、間隔も計算し直す(旧 CalcRange)
// [引数]	data	: 対象のデータ
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsSaveRange::CalcRange(const CHsDataMF& data)
{
	HsCalcSaveRange(data, m_nMode, m_dFrom, m_dTo, m_nMode);
	CalcStep(data);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsSaveRange::CalcStep
// [機能]	指定していない方の間隔を求める
// [引数]	data	: 対象のデータ
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsSaveRange::CalcStep(const CHsDataMF& data)
{
	const double	dRate	= data.GetRate();
	m_dPointTime = dRate > 0.0 ? 1.0 / dRate : 0.0;
	if (m_eStep == EHsStepMode::DataNum)
	{
		m_dStepT = static_cast<double>(m_nStepN) / dRate;
	}
	else
	{
		m_nStepN = ToCount(m_dStepT * dRate);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsSaveRange::Exchange
// [機能]	範囲を指定方法の単位に直し、入力中の値があれば反映する(旧 DoDataExchange)
// [引数]	data	: 対象のデータ
//			pszText	: 指定方法の欄に入力中の文字列。なければ nullptr
//			bTo		: true:終了点の欄、false:開始点の欄
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsSaveRange::Exchange(const CHsDataMF& data, const char* pszText, bool bTo)
{
	// 「すべて」は 0 ～ 100％======================================================================
	if (m_eRange == EHsRangeMode::All)
	{
		m_dFrom	= 0.0;
		m_dTo	= 100.0;
		m_nMode	= HS_TIME_MODE_PERCENT;
	}
	else
	{
		// 今の範囲を指定方法の単位に直す===========================================================
		const int		nMode	= UNIT_MODE[static_cast<int>(m_eRange) - 1];
		const int64_t	nStart	= HsSavePos(data, m_nMode, m_dFrom, false);
		const int64_t	nEnd	= HsSavePos(data, m_nMode, m_dTo, false);
		double			dFrom	= HsSaveTime(data, nMode, nStart);
		double			dTo		= HsSaveTime(data, nMode, nEnd);
		// 入力値を欄の範囲に収めて、表示の桁に丸める-----------------------------------------------
		if (pszText)
		{
			double&			dValue	= bTo ? dTo : dFrom;
			dValue = Parse(pszText);
			// 欄の範囲。上限が効くのは開始と％の終了だけ(旧版と同じ)
			const double	dMin	= bTo ? dFrom : 0.0;
			const double	dMax	= !bTo ? dTo : (nMode == HS_TIME_MODE_PERCENT ? 100.0 : 0.0);
			if (dMin < dMax)
			{
				dValue = std::min(std::max(dValue, dMin), dMax);
			}
			dValue = Parse(Format(data, nMode, dValue));
		}
		// 結果を反映する===========================================================================
		m_nMode	= nMode;
		m_dFrom	= dFrom;
		m_dTo	= dTo;
	}
	CalcRange(data);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsSaveRange::Commit
// [機能]	欄の入力を確定する
// [引数]	data	: 対象のデータ
//			pszText	: 入力した文字列。nullptr なら何もしない
//			bTo		: true:終了点の欄、false:開始点の欄
// [戻値]	なし
// [備考]	指定方法が「すべて」なら何もしない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsSaveRange::Commit(const CHsDataMF& data, const char* pszText, bool bTo)
{
	if (m_eRange == EHsRangeMode::All || !pszText)
	{
		return;
	}
	SetViewRange(-1, -1);
	Exchange(data, pszText, bTo);
	CalcRange(data);
	Exchange(data, nullptr, false);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsSaveRange::SetRangeMode
// [機能]	保存範囲の指定方法を切り替える
// [引数]	data	: 対象のデータ
//			eMode	: 新しい指定方法
// [戻値]	なし
// [備考]	指定方法を変えると、画面の範囲を忘れる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsSaveRange::SetRangeMode(const CHsDataMF& data, EHsRangeMode eMode)
{
	if (eMode != m_eRange)
	{
		SetViewRange(-1, -1);
	}
	m_eRange = eMode;
	// 旧版は、切り替え先の欄の表示(丸めた値)を読み直す
	if (eMode != EHsRangeMode::All)
	{
		const EHsRangeUnit	eUnit		= static_cast<EHsRangeUnit>(static_cast<int>(eMode) - 1);
		const CHsString		strFrom		= GetFromText(data, eUnit);
		const CHsString		strTo		= GetToText(data, eUnit);
		m_nMode	= UNIT_MODE[static_cast<int>(eUnit)];
		m_dFrom	= Parse(strFrom);
		m_dTo	= Parse(strTo);
		CalcRange(data);
	}
	else
	{
		Exchange(data, nullptr, false);
	}
	Exchange(data, nullptr, false);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsSaveRange::SetStepText
// [機能]	現在の指定方法の間隔の欄の入力を確定する
// [引数]	data	: 対象のデータ
//			pszText	: 入力した文字列
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsSaveRange::SetStepText(const CHsDataMF& data, const char* pszText)
{
	if (m_eStep == EHsStepMode::DataNum)
	{
		// 表示の桁に丸めた値を使う
		m_nStepN = ToCount(Parse(HsFormatF(Parse(pszText), 0)));
	}
	else
	{
		const double	dStepT	= Parse(pszText);
		m_dStepT = Parse(HsFormatG(dStepT, HsTimeDigits(dStepT, 1.0 / data.GetRate())));
	}
	CalcStep(data);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsSaveRange::SetDataRange
// [機能]	指定方法を「データ№」にして範囲を入れる(現在表示範囲を保存設定)
// [引数]	data	: 対象のデータ
//			nFrom	: 開始のデータ番号
//			nTo		: 終了のデータ番号
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsSaveRange::SetDataRange(const CHsDataMF& data, int64_t nFrom, int64_t nTo)
{
	m_eRange	= EHsRangeMode::DataNum;
	m_nMode		= HS_TIME_MODE_DATANUM;
	m_dFrom		= static_cast<double>(nFrom);
	m_dTo		= static_cast<double>(nTo);
	SetViewRange(-1, -1);
	Refresh(data);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsSaveRange::GetText
// [機能]	開始点か終了点の欄の表示文字列を作る
// [引数]	data	: 対象のデータ
//			eUnit	: 欄の単位
//			bTo		: true:終了点、false:開始点
// [戻値]	表示文字列
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString CHsSaveRange::GetText(const CHsDataMF& data, EHsRangeUnit eUnit, bool bTo) const
{
	const int		nMode	= UNIT_MODE[static_cast<int>(eUnit)];
	const int64_t	nPos	= HsSavePos(data, m_nMode, bTo ? m_dTo : m_dFrom, false);
	double			dValue	= HsSaveTime(data, nMode, nPos);
	// ％の終了は 100 を超えない
	if (nMode == HS_TIME_MODE_PERCENT)
	{
		dValue = std::min(dValue, 100.0);
	}
	return Format(data, nMode, dValue);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsSaveRange::GetStepText
// [機能]	間隔の欄の表示文字列を作る
// [引数]	eMode	: 間隔の指定方法
// [戻値]	表示文字列
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString CHsSaveRange::GetStepText(EHsStepMode eMode) const
{
	return eMode == EHsStepMode::DataNum ? HsFormatF(static_cast<double>(m_nStepN), 0)
		: HsFormatG(m_dStepT, HsTimeDigits(m_dStepT, m_dPointTime));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsSaveRange::GetPositions
// [機能]	保存する範囲のデータ番号を返す
// [引数]	data		: 対象のデータ
//			nStart		: 開始のデータ番号の出力先
//			nEnd		: 終了(含まない)のデータ番号の出力先
//			bCorrect	: true:テキスト保存(遅れ補正後の範囲)
// [戻値]	なし
// [備考]	bCorrect で画面の範囲を覚えていれば、その範囲
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsSaveRange::GetPositions(const CHsDataMF& data, int64_t& nStart, int64_t& nEnd, bool bCorrect) const
{
	if (bCorrect && m_nViewFirst >= 0)
	{
		nStart	= m_nViewFirst;
		nEnd	= m_nViewLast + 1;
		return;
	}
	nStart	= HsSavePos(data, m_nMode, m_dFrom, bCorrect);
	nEnd	= HsSavePos(data, m_nMode, m_dTo, bCorrect);
}
