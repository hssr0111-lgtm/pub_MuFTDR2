//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsScaleData.cpp
//	目的		:	チャンネル情報と、記録値から工学値への換算
//	作成		:	2026/12/22	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "lib/HsMeas/HsScaleData.h"

#include <cmath>
#include <cstring>
#include <new>

#include "lib/base/HsConv.h"
#include "lib/base/HsTranslate.h"

namespace
{
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	データの型の名前と番号の対応
	//-----------------------------------------------------------------------------------------------------------------
	constexpr struct { const char* pszName; int nType; }	TYPE_NAMES[]	=
	{
		{ "U16", HS_TMD_TYPE_U16 }, { "S16", HS_TMD_TYPE_S16 }, { "U32", HS_TMD_TYPE_U32 }, { "S32", HS_TMD_TYPE_S32 },
		{ "U8", HS_TMD_TYPE_U8 }, { "S8", HS_TMD_TYPE_S8 }, { "R32", HS_TMD_TYPE_R32 }, { "R64", HS_TMD_TYPE_R64 },
		{ "B8", HS_TMD_TYPE_B8 }, { "B16", HS_TMD_TYPE_B16 }, { "B32", HS_TMD_TYPE_B32 }, { "T32", HS_TMD_TYPE_TIME },
		{ "T64", HS_TMD_TYPE_TIME2 },
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FieldToString
	// [機能]	固定長の欄を文字列にする
	// [引数]	pField	: 欄の先頭
	//			nSize	: 欄の大きさ [byte]
	//			bUtf8	: true:欄は UTF-8、false:Shift_JIS
	// [戻値]	UTF-8 の文字列
	// [備考]	'\0' がなければ欄の全長を使う
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	CHsString FieldToString(const char* pField, int nSize, bool bUtf8)
	{
		const void*	pEnd	= std::memchr(pField, '\0', static_cast<size_t>(nSize));
		const int	nLen	= pEnd ? static_cast<int>(static_cast<const char*>(pEnd) - pField) : nSize;
		return bUtf8 ? CHsString(pField, nLen) : CHsConv::SjisToUtf8(pField, nLen);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ToInfo
	// [機能]	TMD_MK3 のチャンネルの、数値の欄と予約領域を写したデータ情報を作る
	// [引数]	channel	: TMD_MK3 のチャンネル
	// [戻値]	データ情報。文字列の欄は空
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	HSS_TMD_DATAINFO ToInfo(const HSS_TMD3_CHANNEL& channel)
	{
		HSS_TMD_DATAINFO	info	= {};
		std::memcpy(info.szReserve1, channel.szReserve1, sizeof(info.szReserve1));
		std::memcpy(info.szReserve2, channel.szReserve2, sizeof(info.szReserve2));
		info.cDataType	= channel.cDataType;
		info.fSlope		= channel.fSlope;
		info.fOffset	= channel.fOffset;
		info.fMin		= channel.fMin;
		info.fMax		= channel.fMax;
		info.fZero		= channel.fZero;
		info.fFull		= channel.fFull;
		info.cDigit		= channel.cDigit;
		info.fDelay		= channel.fDelay;
		info.fFilter	= channel.fFilter;
		info.fMinLimit	= channel.fMinLimit;
		info.fMaxLimit	= channel.fMaxLimit;
		return info;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Load
	// [機能]	位置合わせされていない byte 列から、TYPE の値を1つ読む
	// [引数]	p	: 読み出す位置
	// [戻値]	読んだ値
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	template <class TYPE>
	TYPE Load(const uint8_t* p)
	{
		TYPE	value;
		std::memcpy(&value, p, sizeof(value));
		return value;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Store
	// [機能]	位置合わせされていない byte 列へ、TYPE の値を1つ書く
	// [引数]	p		: 書き込む位置
	//			value	: 書く値
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	template <class TYPE>
	void Store(uint8_t* p, TYPE value)
	{
		std::memcpy(p, &value, sizeof(value));
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsTmdTypeFromName
// [機能]	型の名前を、TMD のデータ型の番号にする
// [引数]	str	: 型の名前("U16" など。大文字小文字は区別しない)
// [戻値]	データ型の番号(HS_TMD_TYPE_～)。名前でなければ -1
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int HsTmdTypeFromName(const CHsString& str)
{
	for (const auto& type : TYPE_NAMES)
	{
		if (str.CompareNoCase(type.pszName) == 0)
		{
			return type.nType;
		}
	}
	return -1;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsTmdTypeName
// [機能]	TMD のデータ型の番号を、型の名前にする
// [引数]	nType	: データ型の番号(HS_TMD_TYPE_～)
// [戻値]	型の名前。知らない番号は "UNKNOWN"
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
const char* HsTmdTypeName(int nType)
{
	for (const auto& type : TYPE_NAMES)
	{
		if (type.nType == nType)
		{
			return type.pszName;
		}
	}
	return "UNKNOWN";
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsScaleData::CHsScaleData
// [機能]	既定値のチャンネルを作り、換算の係数を計算する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsScaleData::CHsScaleData()
{
	Calc();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsScaleData::CHsScaleData
// [機能]	TMD のデータ情報からチャンネルを作る
// [引数]	info	: TMD のデータ情報
//			bUtf8	: true:文字列は UTF-8、false:Shift_JIS
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsScaleData::CHsScaleData(const HSS_TMD_DATAINFO& info, bool bUtf8)
	: m_strDeviceName(FieldToString(info.szDeviceName, sizeof(info.szDeviceName), bUtf8))
	, m_strTagName(FieldToString(info.szTagName, sizeof(info.szTagName), bUtf8))
	, m_strDataName(FieldToString(info.szDataName, sizeof(info.szDataName), bUtf8))
	, m_strUnit(FieldToString(info.szUnit, sizeof(info.szUnit), bUtf8))
	, m_strMeasUnit(FieldToString(info.szMeasUnit, sizeof(info.szMeasUnit), bUtf8))
	, m_nDataType(info.cDataType)
	, m_fSlope(info.fSlope)
	, m_fOffset(info.fOffset)
	, m_fMin(info.fMin)
	, m_fMax(info.fMax)
	, m_fZero(info.fZero)
	, m_fFull(info.fFull)
	, m_nDigit(info.cDigit)
	, m_fDelay(info.fDelay)
	, m_fFilter(info.fFilter)
	, m_fMinLimit(info.fMinLimit)
	, m_fMaxLimit(info.fMaxLimit)
	, m_bSourceUtf8(bUtf8)
	, m_info(info)
{
	// 旧版が前後の空白を除いて書き戻すのは、データ名と単位だけ
	m_strDataName.Trim();
	m_strUnit.Trim();
	Calc();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsScaleData::CHsScaleData
// [機能]	TMD_MK3 のチャンネルからチャンネルを作る
// [引数]	channel	: TMD_MK3 のチャンネル
// [戻値]	なし
// [備考]	欄の内容(GetSourceInfo)は、文字列を空にして持つ
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsScaleData::CHsScaleData(const HSS_TMD3_CHANNEL& channel)
	: CHsScaleData(ToInfo(channel), true)
{
	m_strDeviceName	= FieldToString(channel.szDeviceName, sizeof(channel.szDeviceName), true);
	m_strTagName	= FieldToString(channel.szTagName, sizeof(channel.szTagName), true);
	m_strDataName	= FieldToString(channel.szDataName, sizeof(channel.szDataName), true);
	m_strUnit		= FieldToString(channel.szUnit, sizeof(channel.szUnit), true);
	m_strMeasUnit	= FieldToString(channel.szMeasUnit, sizeof(channel.szMeasUnit), true);
	m_strDataName.Trim();
	m_strUnit.Trim();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsScaleData::Calc
// [機能]	換算の係数を計算し、有効範囲を整える
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsScaleData::Calc()
{
	const double	dSlope	= m_fSlope;
	const double	dOffset	= m_fOffset;
	const double	dMin	= m_fMin;
	const double	dMax	= m_fMax;
	const double	dZero	= m_fZero;
	const double	dFull	= m_fFull;
	// 工学値と計測の幅が同じなら、割り算をしない---------------------------------------------------
	if ((dFull - dZero) == (dMax - dMin))
	{
		m_dScaleA	= dSlope;
		m_dScaleB	= (dOffset - dMin) + dZero;
	}
	else
	{
		m_dScaleA	= dSlope * (dFull - dZero) / (dMax - dMin);
		m_dScaleB	= (dOffset - dMin) * (dFull - dZero) / (dMax - dMin) + dZero;
	}
	// 下限が上限より小さくなければ制限なし。
	// NaN を含む場合も制限なし
	if (!(m_fMinLimit < m_fMaxLimit))
	{
		m_fMinLimit	= -FLT_MAX;
		m_fMaxLimit	= FLT_MAX;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsScaleData::IsBitData
// [機能]	接点の型かを返す
// [引数]	なし
// [戻値]	true:接点の型
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsScaleData::IsBitData() const
{
	return m_nDataType == HS_TMD_TYPE_B8 || m_nDataType == HS_TMD_TYPE_B16 || m_nDataType == HS_TMD_TYPE_B32;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsScaleData::GetDataSize
// [機能]	型から1語の大きさを返す
// [引数]	なし
// [戻値]	byte 数。未知の型は 0
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CHsScaleData::GetDataSize() const
{
	switch (m_nDataType)
	{
	case HS_TMD_TYPE_U8:
	case HS_TMD_TYPE_S8:
	case HS_TMD_TYPE_B8:
		return 1;
	case HS_TMD_TYPE_U16:
	case HS_TMD_TYPE_S16:
	case HS_TMD_TYPE_B16:
		return 2;
	case HS_TMD_TYPE_U32:
	case HS_TMD_TYPE_S32:
	case HS_TMD_TYPE_B32:
	case HS_TMD_TYPE_R32:
	case HS_TMD_TYPE_TIME:
		return 4;
	case HS_TMD_TYPE_R64:
	case HS_TMD_TYPE_TIME2:
		return 8;
	}
	return 0;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsScaleData::ChangeToReal
// [機能]	整数の型を、工学値をそのまま記録する実数の型にする
// [引数]	なし
// [戻値]	なし
// [備考]	桁落ちしないように、16bitまでは R32、32bitは R64 にする。換算は A = 1、B = 0 になる。
//			TAG、名称、単位、工学値の上下限、遅れ、有効範囲は変えない。記録値と行の中の位置は、呼ぶ側で直す
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsScaleData::ChangeToReal()
{
	if (!IsInteger())
	{
		return;
	}
	m_nDataType		= GetDataSize() > 2 ? HS_TMD_TYPE_R64 : HS_TMD_TYPE_R32;
	m_nValidBits	= 0;
	m_fSlope		= 1.0f;
	m_fOffset		= 0.0f;
	m_fMin			= m_fZero;
	m_fMax			= m_fFull;
	Calc();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsScaleData::GetValue
// [機能]	1ステップの中から自分の値を読んで、工学値にする
// [引数]	pStep	: 1ステップの先頭
// [戻値]	工学値。未知の型は 0
// [備考]	時刻型は換算しない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
double CHsScaleData::GetValue(const uint8_t* pStep) const
{
	const uint8_t*	p	= pStep + m_dwOffsetInStep;
	// 8bitは n、16bitは n^8、32bitは n^24
	switch (m_nDataType)
	{
	case HS_TMD_TYPE_U16:	return Convert(Load<uint16_t>(p));
	case HS_TMD_TYPE_S16:	return Convert(Load<int16_t>(p));
	case HS_TMD_TYPE_U32:	return Convert(Load<uint32_t>(p));
	case HS_TMD_TYPE_S32:	return Convert(Load<int32_t>(p));
	case HS_TMD_TYPE_U8:	return Convert(Load<uint8_t>(p));
	case HS_TMD_TYPE_S8:	return Convert(Load<int8_t>(p));
	case HS_TMD_TYPE_R32:	return Convert(Load<float>(p));
	case HS_TMD_TYPE_R64:	return Convert(Load<double>(p));
	case HS_TMD_TYPE_B8:	return Convert((Load<uint8_t>(p) >> m_nBitIndex) & 1);
	case HS_TMD_TYPE_B16:	return Convert((Load<uint16_t>(p) >> (m_nBitIndex ^ 8)) & 1);
	case HS_TMD_TYPE_B32:	return Convert((Load<uint32_t>(p) >> (m_nBitIndex ^ 24)) & 1u);
	case HS_TMD_TYPE_TIME:	return Load<uint32_t>(p);
	case HS_TMD_TYPE_TIME2:	return Load<double>(p);
	}
	return 0.0;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsScaleData::ReadRows
// [機能]	複数の行の自分の値を読んで、工学値にする
// [引数]	nCount	: 行数
//			pOut	: 値の格納先(nCount 個)
//			At		: 番号から、行の先頭を返す関数
// [戻値]	なし
// [備考]	結果は GetValue と全部の bit が同じ。型の判定を繰り返しの外に出して速くする
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
template <class AT>
void CHsScaleData::ReadRows(int64_t nCount, double* pOut, AT At) const
{
	// read の値を並べる
	const auto	Fill	= [nCount, pOut, At, nTop = m_dwOffsetInStep](auto read)
	{
		for (int64_t i = 0; i < nCount; ++i)
		{
			pOut[i] = read(At(i) + nTop);
		}
	};
	// 係数が非数や無限大のときは、非数の bit が計算の書き方で変わらないように、GetValue で読む
	if (!std::isfinite(m_dScaleA) || !std::isfinite(m_dScaleB))
	{
		for (int64_t i = 0; i < nCount; ++i)
		{
			pOut[i] = GetValue(At(i));
		}
		return;
	}
	const double	dA		= m_dScaleA;
	const double	dB		= m_dScaleB;
	const int		nBit	= m_nBitIndex;
	switch (m_nDataType)
	{
	case HS_TMD_TYPE_U16:	Fill([=](const uint8_t* p) { return dA * Load<uint16_t>(p) + dB; });		break;
	case HS_TMD_TYPE_S16:	Fill([=](const uint8_t* p) { return dA * Load<int16_t>(p) + dB; });			break;
	case HS_TMD_TYPE_U32:	Fill([=](const uint8_t* p) { return dA * Load<uint32_t>(p) + dB; });		break;
	case HS_TMD_TYPE_S32:	Fill([=](const uint8_t* p) { return dA * Load<int32_t>(p) + dB; });			break;
	case HS_TMD_TYPE_U8:	Fill([=](const uint8_t* p) { return dA * Load<uint8_t>(p) + dB; });			break;
	case HS_TMD_TYPE_S8:	Fill([=](const uint8_t* p) { return dA * Load<int8_t>(p) + dB; });			break;
	case HS_TMD_TYPE_R32:	Fill([=](const uint8_t* p) { return dA * Load<float>(p) + dB; });			break;
	case HS_TMD_TYPE_R64:	Fill([=](const uint8_t* p) { return dA * Load<double>(p) + dB; });			break;
	// 接点。bit の位置は GetValue と同じ
	case HS_TMD_TYPE_B8:	Fill([=](const uint8_t* p) { return dA * ((Load<uint8_t>(p) >> nBit) & 1) + dB; });				break;
	case HS_TMD_TYPE_B16:	Fill([=](const uint8_t* p) { return dA * ((Load<uint16_t>(p) >> (nBit ^ 8)) & 1) + dB; });		break;
	case HS_TMD_TYPE_B32:	Fill([=](const uint8_t* p) { return dA * ((Load<uint32_t>(p) >> (nBit ^ 24)) & 1u) + dB; });	break;
	case HS_TMD_TYPE_TIME:	Fill([](const uint8_t* p) { return static_cast<double>(Load<uint32_t>(p)); });	break;
	case HS_TMD_TYPE_TIME2:	Fill([](const uint8_t* p) { return Load<double>(p); });							break;
	default:				Fill([](const uint8_t*) { return 0.0; });										break;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsScaleData::GetValues
// [機能]	連続するステップの自分の値を読んで、工学値にする
// [引数]	pStep	: 最初のステップの先頭
//			nStride	: 1ステップの大きさ [byte]
//			nCount	: ステップ数
//			pOut	: 値の格納先(nCount 個)
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsScaleData::GetValues(const uint8_t* pStep, int64_t nStride, int64_t nCount, double* pOut) const
{
	ReadRows(nCount, pOut, [=](int64_t i) { return pStep + i * nStride; });
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsScaleData::GetValuesAt
// [機能]	番号で指定した行の自分の値を読んで、工学値にする
// [引数]	pTop	: 行 0 の先頭
//			nStride	: 1行の大きさ [byte]
//			pRow	: 行の番号(nCount 個)
//			nCount	: 行数
//			pOut	: 値の格納先(nCount 個)
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsScaleData::GetValuesAt(const uint8_t* pTop, int64_t nStride, const int64_t* pRow, int64_t nCount, double* pOut) const
{
	ReadRows(nCount, pOut, [=](int64_t i) { return pTop + pRow[i] * nStride; });
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsScaleData::SetValuesAt
// [機能]	工学値を記録値にして、番号で指定した行に書く
// [引数]	pTop	: 行 0 の先頭
//			nStride	: 1行の大きさ [byte]
//			pRow	: 行の番号(nCount 個)
//			nCount	: 行数
//			pValue	: 工学値(nCount 個)
// [戻値]	なし
// [備考]	結果は SetValue と同じ。よく使う整数型と実数型だけ、型の判定を繰り返しの外に出す
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsScaleData::SetValuesAt(uint8_t* pTop, int64_t nStride, const int64_t* pRow, int64_t nCount, const double* pValue) const
{
	const auto	Fill	= [=, nTop = m_dwOffsetInStep](auto cast)
	{
		for (int64_t i = 0; i < nCount; ++i)
		{
			Store(pTop + pRow[i] * nStride + nTop, cast(pValue[i]));
		}
	};
	const double	dA	= m_dScaleA;
	const double	dB	= m_dScaleB;
	switch (m_nDataType)
	{
	case HS_TMD_TYPE_U16:
	case HS_TMD_TYPE_S16:	Fill([=](double d) { return static_cast<uint16_t>(HsFtol((d - dB) / dA)); });	break;
	case HS_TMD_TYPE_U32:
	case HS_TMD_TYPE_S32:	Fill([=](double d) { return static_cast<uint32_t>(HsFtol((d - dB) / dA)); });	break;
	case HS_TMD_TYPE_R32:	Fill([](double d) { return static_cast<float>(d); });							break;
	case HS_TMD_TYPE_R64:	Fill([](double d) { return d; });												break;
	default:
		for (int64_t i = 0; i < nCount; ++i)
		{
			SetValue(pTop + pRow[i] * nStride, pValue[i]);
		}
		break;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsScaleData::GetBit
// [機能]	接点の型で、自分の bit を読む(換算しない)
// [引数]	pStep	: 1ステップの先頭
// [戻値]	bit の値。接点の型でなければ false
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsScaleData::GetBit(const uint8_t* pStep) const
{
	const uint8_t*	p	= pStep + m_dwOffsetInStep;
	switch (m_nDataType)
	{
		// 語の中の bit の位置は GetValue と同じ
	case HS_TMD_TYPE_B8:	return ((Load<uint8_t>(p) >> m_nBitIndex) & 1) != 0;
	case HS_TMD_TYPE_B16:	return ((Load<uint16_t>(p) >> (m_nBitIndex ^ 8)) & 1) != 0;
	case HS_TMD_TYPE_B32:	return ((Load<uint32_t>(p) >> (m_nBitIndex ^ 24)) & 1u) != 0;
	}
	return false;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsScaleData::SetValue
// [機能]	工学値を記録値にして書く
// [引数]	pStep	: 1ステップの先頭
//			dValue	: 工学値
// [戻値]	なし
// [備考]	R32, R64, 時刻型は換算しない。接点は 0 より大きければ 1
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsScaleData::SetValue(uint8_t* pStep, double dValue) const
{
	uint8_t*	p	= pStep + m_dwOffsetInStep;
	// 整数型は、切り捨てた値の下位bitを書く(旧版の型変換と同じ)
	const auto	Raw	= [this, dValue] { return static_cast<uint64_t>(HsFtol((dValue - m_dScaleB) / m_dScaleA)); };
	// 接点は、語の自分の bit だけを立てるか落とす--------------------------------------------------
	const auto	Bit	= [p, dValue](auto word, int nBit)
	{
		using TYPE = decltype(word);
		word = Load<TYPE>(p);
		const TYPE	mask	= static_cast<TYPE>(TYPE(1) << nBit);
		Store(p, static_cast<TYPE>(dValue > 0 ? (word | mask) : (word & ~mask)));
	};
	// 型ごとに書く---------------------------------------------------------------------------------
	switch (m_nDataType)
	{
	case HS_TMD_TYPE_U16:
	case HS_TMD_TYPE_S16:	Store(p, static_cast<uint16_t>(Raw()));				break;
	case HS_TMD_TYPE_U32:
	case HS_TMD_TYPE_S32:
	case HS_TMD_TYPE_TIME:	Store(p, static_cast<uint32_t>(Raw()));				break;
	case HS_TMD_TYPE_U8:
	case HS_TMD_TYPE_S8:	Store(p, static_cast<uint8_t>(Raw()));				break;
	case HS_TMD_TYPE_R32:	Store(p, static_cast<float>(dValue));				break;
	case HS_TMD_TYPE_R64:
	case HS_TMD_TYPE_TIME2:	Store(p, dValue);									break;
	case HS_TMD_TYPE_B8:	Bit(uint8_t(), m_nBitIndex);						break;
	case HS_TMD_TYPE_B16:	Bit(uint16_t(), m_nBitIndex ^ 8);					break;
	case HS_TMD_TYPE_B32:	Bit(uint32_t(), m_nBitIndex ^ 24);					break;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsScaleDataArray::MakeOffsetTable
// [機能]	各チャンネルの1ステップ内の位置を割り当てる
// [引数]	nStepSize	: 1ステップの byte 数の出力先
// [戻値]	true:成功、false:未知の型、接点の本数の不足や型の混在
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsScaleDataArray::MakeOffsetTable(int64_t& nStepSize)
{
	nStepSize = 0;
	for (int64_t i = 0; i < GetSize(); )
	{
		// 接点は bit 数分のチャンネルで1語を共有する
		const int	nSize	= ElementAt(i).GetDataSize();
		const int	nBits	= ElementAt(i).GetBitCount();
		const int	nCount	= nBits > 0 ? nBits : 1;
		if (nSize <= 0 || nCount > GetSize() - i)
		{
			return false;
		}
		for (int j = 0; j < nCount; ++j)
		{
			CHsScaleData&	data	= ElementAt(i + j);
			// 型が違うと、共有する語の外を読むことになる
			if (data.GetDataType() != ElementAt(i).GetDataType())
			{
				return false;
			}
			data.SetOffsetInStep(static_cast<uint32_t>(nStepSize));
			data.SetOffsetInData(j);
		}
		nStepSize	+= nSize;
		i			+= nCount;
	}
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsScaleDataArray::CalcSamplingRate
// [機能]	サンプリング周波数を Hz にする
// [引数]	fFreq		: 周波数
//			nFreqMode	: 周波数の時間の単位 (HS_TMD_TIME_xxx)
// [戻値]	周波数 [Hz]。float の範囲を超えたら ±FLT_MAX
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
float CHsScaleDataArray::CalcSamplingRate(float fFreq, int nFreqMode)
{
	double	dRate	= fFreq;
	switch (nFreqMode)
	{
	case HS_TMD_TIME_NSEC:	dRate *= 1000000000.0;		break;
	case HS_TMD_TIME_USEC:	dRate *= 1000000.0;			break;
	case HS_TMD_TIME_MSEC:	dRate *= 1000.0;			break;
	case HS_TMD_TIME_MIN:	dRate /= 60.0;				break;
	case HS_TMD_TIME_HOUR:	dRate /= 3600.0;			break;
	case HS_TMD_TIME_DAY:	dRate /= 24 * 3600.0;		break;
	}
	// float の範囲外からの変換は未定義
	if (dRate > FLT_MAX)
	{
		return FLT_MAX;
	}
	if (dRate < -FLT_MAX)
	{
		return -FLT_MAX;
	}
	return static_cast<float>(dRate);		// 旧版と同じく float に丸める
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsScaleDataArray::CalcOffset
// [機能]	各チャンネルの遅れ時間をステップ数にし、最大の遅れを求める
// [引数]	fFreq		: サンプリング周波数
//			nFreqMode	: 周波数の時間の単位 (HS_TMD_TIME_xxx)
// [戻値]	なし
// [備考]	確保の失敗は std::bad_alloc
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsScaleDataArray::CalcOffset(float fFreq, int nFreqMode)
{
	// 初期化=======================================================================================
	m_nMaxOffsetF	= 0;
	m_nMaxOffsetB	= 0;
	m_anOffset.RemoveAll();
	if (!m_anOffset.SetSize(GetSize()))
	{
		throw std::bad_alloc();
	}
	// チャンネルごとの遅れ=========================================================================
	const double	dRate	= CalcSamplingRate(fFreq, nFreqMode);
	for (int64_t i = 0; i < GetSize(); ++i)
	{
		const double	dOffset	= static_cast<double>(ElementAt(i).GetDelay()) * dRate;
		int32_t			nOffset	= 0;
		// int32_t の範囲に収める-------------------------------------------------------------------
		if (dOffset >= INT32_MAX)
		{
			nOffset = INT32_MAX;
		}
		else if (dOffset <= -INT32_MAX)
		{
			nOffset = -INT32_MAX;
		}
		else if (dOffset == dOffset)		// NaN は 0
		{
			nOffset = static_cast<int32_t>(dOffset);
		}
		m_anOffset[i]	= nOffset;
		m_nMaxOffsetF	= std::max<int64_t>(m_nMaxOffsetF, nOffset);
		m_nMaxOffsetB	= std::max<int64_t>(m_nMaxOffsetB, -static_cast<int64_t>(nOffset));
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsScaleDataArray::GetOffset
// [機能]	チャンネルの遅れのステップ数を返す
// [引数]	nCh	: チャンネル番号
// [戻値]	遅れのステップ数。範囲外は 0
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int32_t CHsScaleDataArray::GetOffset(int64_t nCh) const
{
	return (nCh >= 0 && nCh < m_anOffset.GetSize()) ? m_anOffset[nCh] : 0;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsScaleData::GetClipMark
// [機能]	凡例に付ける振り切れの印を返す
// [引数]	なし
// [戻値]	拡張情報 clip_n が 1 以上なら " [振り切れ]"(UTF-8)、ほかは空
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString CHsScaleData::GetClipMark() const
{
	int64_t	n	= 0;
	return m_ext.GetInt("clip_n", n) && n > 0 ? CHsString(HsTr(" [振り切れ]")) : CHsString();
}
