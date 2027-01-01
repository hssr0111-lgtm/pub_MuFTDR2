//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ・計算）
//	ファイル名	:	HsFilterList.cpp
//	目的		:	フィルターの条件の並び。設定ファイル(.flc)に読み書きし、上から順に実行する
//	作成		:	2026/12/29	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "core/HsFilterList.h"

#include <cmath>
#include <cstdlib>
#include <utility>

#include "lib/base/HsConv.h"
#include "lib/HsMisc/HsProfile.h"
#include "lib/base/HsNumText.h"
#include "lib/base/HsTranslate.h"

namespace
{
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	設定ファイルのキー
	//-----------------------------------------------------------------------------------------------------------------
	constexpr char	SEC_MAIN[]		= "Main";
	constexpr char	SEC_FILTER[]	= "Filter";		// 後ろに 1 からの番号を付ける
	constexpr char	KEY_VERSION[]	= "Version";
	constexpr char	KEY_TYPE[]		= "Type";
	constexpr char	KEY_SOURCE[]	= "Source";
	constexpr char	KEY_TAG[]		= "Tag";
	constexpr char	KEY_COUNT[]		= "Count";
	constexpr char	KEY_VALUE1[]	= "Value1";
	constexpr char	KEY_VALUE2[]	= "Value2";

	constexpr int	FILE_VERSION	= 1;		// 設定ファイルの版
	constexpr int	MAX_TAG_BYTES	= 31;		// タグの最大の長さ(Shift_JIS)

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	種類ごとの名前。EHsFilterType の順
	//-----------------------------------------------------------------------------------------------------------------
	struct STypeName
	{
		const char*	pszName;	// 画面に出す名前
		const char*	pszKey;		// 設定ファイルの名前
	};
	constexpr STypeName	TYPE_NAMES[HS_FILTER_TYPES]	=
	{
		{ "移動平均",			"MovingAverage" },
		{ "中央値平均",			"Median" },
		{ "FFT(ローパス)",		"LowPass" },
		{ "FFT(ハイパス)",		"HighPass" },
		{ "FFT(バンドパス)",	"BandPass" },
		{ "微分",				"Differential" },
		{ "積分",				"Integral" },
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	IsSmooth
	// [機能]	点数で指定する種類か調べる
	// [引数]	eType	: フィルターの種類
	// [戻値]	true:移動平均か中央値
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool IsSmooth(EHsFilterType eType)
	{
		return eType == EHsFilterType::MovingAvg || eType == EHsFilterType::Median;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ReadValue
	// [機能]	設定ファイルから正の実数を読む
	// [引数]	prf		: 設定ファイル
	//			pszSec	: セクション
	//			pszKey	: キー
	//			dValue	: 読込み先
	// [戻値]	true:成功、false:キーがない、または正の実数でない
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool ReadValue(const CHsProfile& prf, const char* pszSec, const char* pszKey, double& dValue)
	{
		const CHsString	str		= prf.GetString(pszSec, pszKey);
		char*			pEnd	= nullptr;
		dValue = std::strtod(str, &pEnd);
		return pEnd != str.GetData() && *pEnd == '\0' && std::isfinite(dValue) && dValue > 0.0;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ReadCond
	// [機能]	設定ファイルから条件を1つ読む
	// [引数]	prf		: 設定ファイル
	//			pszSec	: セクション
	//			cond	: 読込み先
	// [戻値]	true:成功、false:使えない条件
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool ReadCond(const CHsProfile& prf, const char* pszSec, HsFilterCond& cond)
	{
		// 種類とタグ------------------------------------------------------------------------------
		const CHsString	strType	= prf.GetString(pszSec, KEY_TYPE);
		int				nType	= 0;
		while (nType < HS_FILTER_TYPES && strType.CompareNoCase(TYPE_NAMES[nType].pszKey) != 0)
		{
			++nType;
		}
		cond.strSource	= prf.GetString(pszSec, KEY_SOURCE);
		cond.strTag		= prf.GetString(pszSec, KEY_TAG);
		if (nType >= HS_FILTER_TYPES || cond.strSource.IsEmpty() || cond.strTag.IsEmpty())
		{
			return false;
		}
		cond.eType = static_cast<EHsFilterType>(nType);
		// 値--------------------------------------------------------------------------------------
		if (IsSmooth(cond.eType))
		{
			cond.nAvgCount = prf.GetInt(pszSec, KEY_COUNT, 0);
			return cond.nAvgCount >= (cond.eType == EHsFilterType::MovingAvg ? 2 : 3);
		}
		return ReadValue(prf, pszSec, KEY_VALUE1, cond.dValue1)
			&& (cond.eType != EHsFilterType::BandPass || ReadValue(prf, pszSec, KEY_VALUE2, cond.dValue2));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FailText
	// [機能]	フィルターをかけられなかった理由の文字列を返す
	// [引数]	eResult	: フィルターの結果
	// [戻値]	理由
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	const char* FailText(EHsAnalResult eResult)
	{
		switch (eResult)
		{
		case EHsAnalResult::NoMemory:	return HsTr("メモリが足りません");
		case EHsAnalResult::NoData:		return HsTr("データがありません");
		default:						return HsTr("この条件ではフィルターをかけられません");
		}
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsFilterTypeName
// [機能]	フィルターの種類の、画面に出す名前を返す
// [引数]	eType	: フィルターの種類
// [戻値]	名前
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
const char* HsFilterTypeName(EHsFilterType eType)
{
	return HsTr(TYPE_NAMES[static_cast<int>(eType)].pszName);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsFilterCondText
// [機能]	条件を1行の文字列にする
// [引数]	cond	: 条件
// [戻値]	「対象のタグ → 結果のタグ : 種類 値」
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString HsFilterCondText(const HsFilterCond& cond)
{
	CHsString	str	= cond.strSource + " → " + cond.strTag + " : " + HsFilterTypeName(cond.eType) + " ";
	switch (cond.eType)
	{
	case EHsFilterType::MovingAvg:
	case EHsFilterType::Median:			str.AppendFormat(HsTr("%d点"), cond.nAvgCount);						break;
	case EHsFilterType::LowPass:
	case EHsFilterType::HighPass:		str.AppendFormat("%gHz", cond.dValue1);							break;
	case EHsFilterType::BandPass:		str.AppendFormat("%gHz, %gHz", cond.dValue1, cond.dValue2);		break;
	case EHsFilterType::Differential:	str.AppendFormat("×%g", cond.dValue1);							break;
	case EHsFilterType::Integral:		str.AppendFormat("÷%g", cond.dValue1);							break;
	}
	return str;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsIsFilterTagLength
// [機能]	結果のタグに使える長さか調べる
// [引数]	pszTag	: タグ(UTF-8)
// [戻値]	true:Shift_JIS で31byteまで
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsIsFilterTagLength(const char* pszTag)
{
	return CHsConv::Utf8ToSjis(CHsString(pszTag)).GetLength() <= MAX_TAG_BYTES;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsLoadFilterList
// [機能]	設定ファイルから条件の並びを読む
// [引数]	pszUtf8Path	: ファイル名(UTF-8)
//			aCond		: 読込み先
//			pstrReason	: 読めない理由を返す。言葉にできる理由がなければ空。nullptr なら返さない
// [戻値]	true:成功、false:読めない、条件がない、多すぎる、使えない条件がある(aCond は変えない)
// [備考]	番号が途切れたところで終わる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsLoadFilterList(const char* pszUtf8Path, CHsFilterCondArray& aCond, CHsString* pstrReason)
{
	if (pstrReason)
	{
		pstrReason->Empty();
	}
	CHsProfile	prf;
	if (!prf.Load(pszUtf8Path) || prf.GetInt(SEC_MAIN, KEY_VERSION, 0) != FILE_VERSION)
	{
		return false;
	}
	CHsFilterCondArray	aRead;
	for (int nNo = 1; ; ++nNo)
	{
		CHsString	strSec;
		strSec.Format("%s%d", SEC_FILTER, nNo);
		if (!prf.HasKey(strSec, KEY_TYPE))
		{
			break;
		}
		if (nNo > HS_FILTER_CONDS_MAX)		// 一部だけを読むと、実行の結果が変わる
		{
			if (pstrReason)
			{
				pstrReason->Format(HsTr("条件が%d件を超えています。"), HS_FILTER_CONDS_MAX);
			}
			return false;
		}
		HsFilterCond	cond;
		if (!ReadCond(prf, strSec, cond) || aRead.Add(cond) < 0)
		{
			return false;
		}
	}
	if (aRead.IsEmpty())
	{
		return false;
	}
	aCond = std::move(aRead);
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsSaveFilterList
// [機能]	条件の並びを設定ファイルに書く
// [引数]	pszUtf8Path	: ファイル名(UTF-8)
//			aCond		: 書く条件
// [戻値]	true:成功、false:条件が多すぎるか、保存に失敗
// [備考]	その種類で使う値だけを書く
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsSaveFilterList(const char* pszUtf8Path, const CHsFilterCondArray& aCond)
{
	if (aCond.GetSize() > HS_FILTER_CONDS_MAX)
	{
		return false;
	}
	CHsProfile	prf;
	prf.Create(pszUtf8Path, EHsTextEncoding::Utf8);
	prf.Set(SEC_MAIN, KEY_VERSION, FILE_VERSION);
	for (int64_t i = 0; i < aCond.GetSize(); ++i)
	{
		const HsFilterCond&	cond	= aCond[i];
		CHsString			strSec;
		strSec.Format("%s%d", SEC_FILTER, static_cast<int>(i) + 1);
		// 種類とタグ------------------------------------------------------------------------------
		if (!prf.WriteString(strSec, KEY_TYPE, TYPE_NAMES[static_cast<int>(cond.eType)].pszKey)
			|| !prf.WriteString(strSec, KEY_SOURCE, CHsProfile::Quote(cond.strSource))
			|| !prf.WriteString(strSec, KEY_TAG, CHsProfile::Quote(cond.strTag)))
		{
			return false;
		}
		// 値--------------------------------------------------------------------------------------
		if (IsSmooth(cond.eType))
		{
			prf.Set(strSec, KEY_COUNT, cond.nAvgCount);
			continue;
		}
		prf.Set(strSec, KEY_VALUE1, HsFormatExact(cond.dValue1).GetData());
		if (cond.eType == EHsFilterType::BandPass)
		{
			prf.Set(strSec, KEY_VALUE2, HsFormatExact(cond.dValue2).GetData());
		}
	}
	return prf.Save();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsRunFilterList
// [機能]	条件の並びを、上から順にデータの全体にかける
// [引数]	data		: データ。結果のチャンネルが加わる
//			aCond		: 条件の並び
//			pProgress	: 進み具合の表示と中止。条件ごとに 0 から始まる
//			nDone		: かけた条件の数を返す
//			strError	: かけられなかった条件と理由を、1行ずつ返す
// [戻値]	全部かければ Ok、中止なら Canceled、メモリー不足なら NoMemory、ほかは最後の失敗
// [備考]	前の条件の結果を、後の条件の対象にできる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsAnalResult HsRunFilterList(CHsDataMF& data, const CHsFilterCondArray& aCond, IHsProgress* pProgress, int& nDone,
	CHsString& strError)
{
	EHsAnalResult	eResult	= EHsAnalResult::Ok;
	nDone = 0;
	strError.Empty();
	const auto	Fail	= [&](const HsFilterCond& cond, EHsAnalResult eFail, const char* pszReason)
	{
		eResult = eFail;
		strError += (strError.IsEmpty() ? "" : "\n") + HsFilterCondText(cond) + "\n    " + pszReason;
	};
	for (int64_t i = 0; i < aCond.GetSize(); ++i)
	{
		// 対象のチャンネルと結果のタグ------------------------------------------------------------
		const HsFilterCond&	cond	= aCond[i];
		HsFilterParam		param;
		param.eType		= cond.eType;
		param.nChannel	= data.Tag2Index(cond.strSource);
		param.nAvgCount	= cond.nAvgCount;
		param.dValue1	= cond.dValue1;
		param.dValue2	= cond.dValue2;
		if (param.nChannel < 0)
		{
			Fail(cond, EHsAnalResult::BadArgument, HsTr("対象のチャンネルがありません"));
			continue;
		}
		if (data.GetChannel(param.nChannel).IsBitData())
		{
			Fail(cond, EHsAnalResult::BadArgument, HsTr("接点のデータにはかけられません"));
			continue;
		}
		if (data.Tag2Index(cond.strTag) < 0 && !HsIsFilterTagLength(cond.strTag))
		{
			Fail(cond, EHsAnalResult::BadArgument, HsTr("タグは、Shift_JISで31byteまでにしてください"));
			continue;
		}
		// 実行------------------------------------------------------------------------------------
		const EHsAnalResult	e	= HsApplyFilter(data, param, cond.strTag, pProgress);
		if (e == EHsAnalResult::Ok)
		{
			++nDone;
			continue;
		}
		if (e == EHsAnalResult::Canceled)
		{
			return e;
		}
		Fail(cond, e, FailText(e));
		if (e == EHsAnalResult::NoMemory)
		{
			return e;
		}
	}
	return eResult;
}
