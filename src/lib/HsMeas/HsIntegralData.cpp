//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsIntegralData.cpp
//	目的		:	区間解析の条件(.mcc)と、積算の定義(.idc)
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "lib/HsMeas/HsIntegralData.h"

#include <algorithm>
#include <utility>

#include "lib/HsMeas/HsScaleData.h"
#include "lib/HsMeas/HsTmdFormat.h"
#include "lib/HsMisc/HsProfile.h"
#include "lib/base/HsNumText.h"
#include "lib/base/HsTranslate.h"

namespace
{
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	設定ファイルのセクション名とキー名
	//-----------------------------------------------------------------------------------------------------------------
	const char	SEC_RANGE[]			= "Range Setting";
	const char	KEY_POS_UNIT[]		= "Position Unit";
	const char	KEY_DELAY[]			= "Select Delay Count";
	const char	KEY_RANGE[]			= "Duration Data Count";
	const char	KEY_INTEG_STEP[]	= "Integrate Step";
	const char	KEY_DISP_STEP[]		= "Display Trend Step";
	const char	SEC_MULTI[]			= "Multi Part Setting";
	const char	KEY_COUNT[]			= "Count";
	const char	KEY_PART[]			= "Part";

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	定義のファイル(.idc)の区間名とキー名
	//-----------------------------------------------------------------------------------------------------------------
	const char	SEC_DATA[]	= "Integrate Data";
	const char	KEY_CH[]	= "InfoCH";
	const char	KEY_VER[]	= "Version";
	const char	SEC_STEP[]	= "Step Integration";
	const char	KEY_STEP[]	= "Step";
	const char	KEY_POS[]	= "StartPos";

	constexpr int	MAX_PARTS		= 10000;		// 壊れたファイルの確保を防ぐ
	constexpr int	MAX_ITEMS		= 10000;		// 壊れたファイルの確保を防ぐ
	constexpr int	MAX_STEPS		= 1000;			// 区分の名前の数の上限
	constexpr int	MAX_STARTS		= 1000000;		// 区分の開始位置の数の上限

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ParseItem
	// [機能]	定義の1行(タブ区切り)を1項目にする
	// [引数]	str			: 定義の行
	//			nVersion	: 定義の版。1 は乗数と定数の欄がない
	//			item		: 読み込み先
	// [戻値]	true:成功、false:TAGが空
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool ParseItem(const CHsString& str, int nVersion, CHsIntegralData& item)
	{
		int	i	= 0;
		const auto	Next	= [&str, &i] { return str.GetField('\t', i++); };
		item.m_strName	= Next();
		item.m_strTag	= Next();
		item.m_strUnit	= Next();
		if (nVersion == 1)
		{
			item.m_fMulVal	= 1.0f;
			item.m_fAddVal	= 0.0f;
		}
		else
		{
			item.m_fMulVal	= Next().Float();
			item.m_fAddVal	= Next().Float();
		}
		item.m_nDecimals		= Next().Int();
		const uint8_t	byLimit	= static_cast<uint8_t>(Next().Int());
		item.m_bUseLowLimit		= (byLimit & 0x01) != 0;
		item.m_bUseHighLimit	= (byLimit & 0x02) != 0;
		item.m_fLowLimit		= Next().Float();
		item.m_fHighLimit		= Next().Float();
		item.m_strFunc			= Next();
		return !item.m_strTag.IsEmpty();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ToDword
	// [機能]	旧版の (int) と同じ変換。範囲外は下位32bit
	// [引数]	d	: 値
	// [戻値]	下位32bit を符号なしにした値
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int64_t ToDword(double d)
	{
		return static_cast<uint32_t>(HsFtol(d));
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsCalcRangeInfo::Init
// [機能]	条件を初期状態(区分なし、値は 0)にする
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsCalcRangeInfo::Init()
{
	m_nRangeType = -1;
	m_naDelay.RemoveAll();
	m_naRange.RemoveAll();
	m_daDelay.RemoveAll();
	m_daRange.RemoveAll();
	m_naDelay.SetSize(1);
	m_naRange.SetSize(1);
	m_daDelay.SetSize(1);
	m_daRange.SetSize(1);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsCalcRangeInfo::SetMultiCount
// [機能]	区分の数を変える
// [引数]	nCount	: 区分の数。0 ～ MAX_PARTS に収める
// [戻値]	true:成功、false:確保の失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsCalcRangeInfo::SetMultiCount(int nCount)
{
	const int64_t	nSize	= std::clamp(nCount, 0, MAX_PARTS) + 1;
	const int64_t	nOld	= m_naDelay.GetSize();
	if (!m_naDelay.SetSize(nSize) || !m_naRange.SetSize(nSize) || !m_daDelay.SetSize(nSize) || !m_daRange.SetSize(nSize))
	{
		return false;
	}
	// 増えた区分の長さは 1 にする
	for (int64_t i = nOld; i < nSize; ++i)
	{
		m_naRange[i] = 1;
		m_daRange[i] = 1.0;
	}
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsCalcRangeInfo::Load
// [機能]	ファイルから条件を読み込む
// [引数]	pszUtf8Path	: ファイル名(UTF-8)
//			bMulti		: true:.mcc (区分だけを使う。全体の長さは読まない)、false:全体の長さがないと失敗
// [戻値]	true:成功、false:失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsCalcRangeInfo::Load(const char* pszUtf8Path, bool bMulti)
{
	Init();
	CHsProfile	profile;
	if (!profile.Load(pszUtf8Path))
	{
		return false;
	}
	// 全体の条件===================================================================================
	profile.Get(SEC_RANGE, KEY_POS_UNIT, m_nRangeType);
	// 旧版は m_naDelay[0] だけに読むので、SetPos で 0 に上書きされる(直すときは m_daDelay[0] にも入れる)
	profile.Get(SEC_RANGE, KEY_DELAY, m_naDelay[0]);
	if (!bMulti)
	{
		profile.Get(SEC_RANGE, KEY_RANGE, m_daRange[0]);
		profile.Get(SEC_RANGE, KEY_INTEG_STEP, m_nIntegrateStep);
	}
	profile.Get(SEC_RANGE, KEY_DISP_STEP, m_nDispTrendStep);
	if (!bMulti && !(m_daRange[0] >= 1))
	{
		Init();
		return false;
	}
	// 区分の条件===================================================================================
	int	nCount	= 0;
	profile.Get(SEC_MULTI, KEY_COUNT, nCount);
	if (nCount > 0)
	{
		if (nCount > MAX_PARTS || !SetMultiCount(nCount))
		{
			Init();
			return false;
		}
		// 1区分は「ずれ(タブ)長さ」----------------------------------------------------------------
		for (int i = 1; i <= nCount; ++i)
		{
			CHsString	str;
			profile.GetKN(SEC_MULTI, KEY_PART, i, str);
			m_naDelay[i]	= str.GetField('\t', 0).Int();
			m_naRange[i]	= str.GetField('\t', 1).Int();
			m_daDelay[i]	= m_naDelay[i];
			m_daRange[i]	= m_naRange[i];
		}
	}
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsCalcRangeInfo::Write
// [機能]	条件を設定ファイルに書き込む
// [引数]	profile	: 書き込み先の設定ファイル
// [戻値]	なし
// [備考]	Save の中身。.idc の保存にも使う
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsCalcRangeInfo::Write(CHsProfile& profile) const
{
	profile.Set(SEC_RANGE, KEY_POS_UNIT, m_nRangeType);
	profile.Set(SEC_RANGE, KEY_DELAY, m_daDelay[0]);
	profile.Set(SEC_RANGE, KEY_RANGE, m_daRange[0]);
	profile.Set(SEC_RANGE, KEY_INTEG_STEP, m_nIntegrateStep);
	profile.Set(SEC_RANGE, KEY_DISP_STEP, m_nDispTrendStep);
	const int	nCount	= GetMultiCount();
	profile.Set(SEC_MULTI, KEY_COUNT, nCount);
	for (int i = 1; i <= nCount; ++i)
	{
		const CHsString	str	= HsFormatG(m_daDelay[i]) + "\t" + HsFormatG(m_daRange[i]);
		profile.SetKN(SEC_MULTI, KEY_PART, i, str);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsCalcRangeInfo::Save
// [機能]	条件をファイルに保存する
// [引数]	pszUtf8Path	: ファイル名(UTF-8)
// [戻値]	true:成功、false:失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsCalcRangeInfo::Save(const char* pszUtf8Path) const
{
	CHsProfile	profile;
	profile.Create(pszUtf8Path);
	Write(profile);
	return profile.Save();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsCalcRangeInfo::SetPos
// [機能]	ファイルの値をデータ番号にする
// [引数]	fSmpRate	: サンプリング周波数 [Hz]
// [戻値]	なし
// [備考]	m_nRangeType が時間の単位でなければ、値をそのままデータ番号にする
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsCalcRangeInfo::SetPos(float fSmpRate)
{
	for (int64_t i = 0; i < m_naRange.GetSize(); ++i)
	{
		const double	dRange	= m_daRange[i] * fSmpRate;
		const double	dDelay	= m_daDelay[i] * fSmpRate;
		double			dScale	= 0.0;
		double			dDiv	= 0.0;
		// 単位を秒にするための除数か乗数-----------------------------------------------------------
		switch (m_nRangeType)
		{
		case HS_TMD_TIME_NSEC:	dDiv	= 1000000000.0;	break;
		case HS_TMD_TIME_USEC:	dDiv	= 1000000.0;	break;
		case HS_TMD_TIME_MSEC:	dDiv	= 1000.0;		break;
		case HS_TMD_TIME_SEC:	dScale	= 1.0;			break;
		case HS_TMD_TIME_MIN:	dScale	= 60.0;			break;
		case HS_TMD_TIME_HOUR:	dScale	= 3600.0;		break;
		case HS_TMD_TIME_DAY:	dScale	= 86400.0;		break;		// 旧版は21600秒とする
		default:
			m_naRange[i]	= HsFtolInt(m_daRange[i]);
			m_naDelay[i]	= HsFtolInt(m_daDelay[i]);
			continue;
		}
		// データ数への換算-------------------------------------------------------------------------
		m_naRange[i]	= HsFtolInt(dDiv > 0.0 ? dRange / dDiv : dRange * dScale);
		m_naDelay[i]	= HsFtolInt(dDiv > 0.0 ? dDelay / dDiv : dDelay * dScale);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsIntegralDataArray::Init
// [機能]	定義を空にする
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsIntegralDataArray::Init()
{
	m_rngInfo.Init();
	RemoveAll();
	m_straStep.RemoveAll();
	m_naPos.RemoveAll();
	m_daPos.RemoveAll();
	m_naType.RemoveAll();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsIntegralDataArray::Load
// [機能]	積算の定義(.idc)を読む
// [引数]	pszUtf8Path	: ファイル名
// [戻値]	true:成功、false:失敗(定義は空になる)
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsIntegralDataArray::Load(const char* pszUtf8Path)
{
	// 範囲の指定と、版の読み込み===================================================================
	Init();
	CHsProfile	profile;
	if (!m_rngInfo.Load(pszUtf8Path, false) || !profile.Load(pszUtf8Path))
	{
		Init();
		return false;
	}
	int	nVersion	= 0;
	profile.Get(SEC_DATA, KEY_VER, nVersion);
	// 項目の読み込み===============================================================================
	for (int n = 1; n <= MAX_ITEMS; ++n)
	{
		CHsString	str;
		profile.GetKN(SEC_DATA, KEY_CH, n, str);
		if (str.IsEmpty())
		{
			break;
		}
		CHsIntegralData	item;
		if (!ParseItem(str, nVersion, item) || Add(item) < 0)
		{
			Init();
			return false;
		}
	}
	if (IsEmpty())
	{
		Init();
		return false;
	}

	// 区分の名前の読み込み=========================================================================
	m_straStep.Add(HsTr("総計"));
	for (int n = 1; n <= MAX_STEPS; ++n)
	{
		CHsString	str;
		profile.GetKN(SEC_STEP, KEY_STEP, n, str);
		if (str.IsEmpty())
		{
			break;
		}
		m_straStep.Add(str);
	}
	const int	nMaxStep	= StepCount() - 1;
	if (nMaxStep < 1)
	{
		Init();
		return false;
	}
	// 区分の開始位置の読み込み。位置は増える順=====================================================
	for (int n = 0; n < MAX_STARTS; ++n)
	{
		CHsString	str;
		profile.GetKN(SEC_STEP, KEY_POS, n, str);
		if (str.IsEmpty())
		{
			break;
		}
		const CHsString	strPos	= str.GetField('\t', 0);
		const int64_t	nPos	= static_cast<uint32_t>(strPos.Int());
		const uint32_t	nType	= static_cast<uint32_t>(str.GetField('\t', 1).Int());
		if (nType >= static_cast<uint32_t>(nMaxStep) || (m_naPos.GetSize() > 0 && m_naPos[m_naPos.GetUpperBound()] >= nPos))
		{
			Init();
			return false;
		}
		m_naPos.Add(nPos);
		m_daPos.Add(strPos.Double());
		m_naType.Add(static_cast<int>(nType));
	}
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsIntegralDataArray::Save
// [機能]	積算の定義(.idc)を書く。読み直すと同じ内容になる形にする
// [引数]	pszUtf8Path	: ファイル名
// [戻値]	true:成功、false:失敗
// [備考]	旧版に保存の機能はない。コメント行は残らない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsIntegralDataArray::Save(const char* pszUtf8Path) const
{
	// 全部の乗数が 1、定数が 0 なら Version 1 にする===============================================
	bool	bVersion1	= true;
	for (int64_t i = 0; i < GetSize(); ++i)
	{
		bVersion1 = bVersion1 && (*this)[i].m_fMulVal == 1.0f && (*this)[i].m_fAddVal == 0.0f;
	}
	CHsProfile	profile;
	profile.Create(pszUtf8Path);
	profile.Set(SEC_DATA, KEY_VER, bVersion1 ? 1 : 0);
	// 項目の書き込み===============================================================================
	for (int64_t i = 0; i < GetSize(); ++i)
	{
		const CHsIntegralData&	item	= (*this)[i];
		const auto				Num		= [](float f) { return HsFormatG(f, 9); };
		CHsString				str		= item.m_strName + "\t" + item.m_strTag + "\t" + item.m_strUnit + "\t";
		if (!bVersion1)
		{
			str += Num(item.m_fMulVal) + "\t" + Num(item.m_fAddVal) + "\t";
		}
		CHsString	strNum;
		strNum.Format("%d\t%d\t", item.m_nDecimals, (item.m_bUseLowLimit ? 1 : 0) | (item.m_bUseHighLimit ? 2 : 0));
		str += strNum;
		str += Num(item.m_fLowLimit) + "\t" + Num(item.m_fHighLimit) + "\t" + item.m_strFunc;
		profile.SetKN(SEC_DATA, KEY_CH, static_cast<int>(i + 1), str);
	}
	// 範囲の指定と区分の書き込み===================================================================
	m_rngInfo.Write(profile);
	for (int i = 1; i < StepCount(); ++i)
	{
		profile.SetKN(SEC_STEP, KEY_STEP, i, m_straStep[i]);
	}
	for (int64_t i = 0; i < m_naType.GetSize(); ++i)
	{
		CHsString	str;
		str.Format("\t%d", m_naType[i]);
		profile.SetKN(SEC_STEP, KEY_POS, static_cast<int>(i), HsFormatG(m_daPos[i], 17) + str);
	}
	return profile.Save();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsIntegralDataArray::SetPos
// [機能]	範囲と区分の開始位置を、データ番号にする
// [引数]	fSmpRate	: サンプリング周波数 [Hz]
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsIntegralDataArray::SetPos(float fSmpRate)
{
	m_rngInfo.SetPos(fSmpRate);
	// 位置の単位に合わせて秒に換算し、データ番号にする---------------------------------------------
	for (int64_t i = 0; i < m_daPos.GetSize(); ++i)
	{
		const double	dPos	= m_daPos[i] * fSmpRate;
		double			d		= 0.0;
		switch (m_rngInfo.m_nRangeType)
		{
		case HS_TMD_TIME_NSEC:	d = dPos / 1000000000.0;	break;
		case HS_TMD_TIME_USEC:	d = dPos / 1000000.0;		break;
		case HS_TMD_TIME_MSEC:	d = dPos / 1000.0;			break;
		case HS_TMD_TIME_SEC:	d = dPos;					break;
		case HS_TMD_TIME_MIN:	d = dPos * 60.0;			break;
		case HS_TMD_TIME_HOUR:	d = dPos * 3600.0;			break;
		case HS_TMD_TIME_DAY:	d = dPos * 86400.0;			break;		// 旧版は21600秒とする
		default:				d = m_daPos[i];				break;
		}
		m_naPos[i] = ToDword(d);
	}
}
