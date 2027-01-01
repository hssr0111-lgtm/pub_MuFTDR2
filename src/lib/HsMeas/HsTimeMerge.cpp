//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsTimeMerge.cpp
//	目的		:	開始日時の違うデータを、1つの時間軸にまとめる。
//					欠測は miniSEED の取込みと同じ表し方にする(実数は -FLT_MAX、S32 は INT32_MIN を、有効範囲の外にする)
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "lib/HsMeas/HsTimeMerge.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <new>

#include "lib/HsMeas/HsDateTime.h"

namespace
{
	constexpr int64_t	NS_PER_SEC			= 1000000000;			// 1秒のナノ秒
	constexpr double	RATE_EPSILON		= 1.0e-6;				// 同じ周波数とみなす、比の違い
	constexpr int32_t	MISSING_S32			= INT32_MIN;			// S32 の欠測の値(miniSEED の取込みと同じ)
	constexpr int32_t	LIMIT_S32			= INT32_MIN + 128;		// これ以下の S32 は欠測(同じ)
	constexpr int64_t	SPARSE_GAIN_MIN		= 1 << 20;				// 欠測の塊を省くのは、これ以上減るとき [byte]
	constexpr int64_t	SPARSE_GAIN_RATIO	= 10;					// 欠測の塊を省くのは、この分の1以上減るとき

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	行の区間。nEnd は含まない
	//-----------------------------------------------------------------------------------------------------------------
	struct SSpan
	{
		int64_t	nBegin	= 0;
		int64_t	nEnd	= 0;
	};

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	写し元の1つの表
	//-----------------------------------------------------------------------------------------------------------------
	struct SRowSource
	{
		const CHsDataGroup*	pGroup	= nullptr;	// グループ。普通の表なら nullptr
		const uint8_t*		pTop	= nullptr;	// 普通の表の先頭
		int64_t				nStep	= 0;		// 1行の大きさ [byte]
		int64_t				nRows	= 0;		// 行数

		const uint8_t*	Row(int64_t n) const		{ return pGroup ? pGroup->RowTop(n) : pTop + n * nStep;	}
		int64_t			Run(int64_t n, int64_t nMax) const	{ return pGroup ? pGroup->RunLength(n, nMax) : nRows - n;	}
	};

	// チャンネル nCh の値がある表
	SRowSource RowSourceOf(const CHsDataMF& data, int nCh)
	{
		SRowSource	source;
		if (data.IsGrouped())
		{
			source.pGroup	= &data.GetGroup(data.GetChannelGroup(nCh));
			source.nStep	= source.pGroup->m_dwStepSize;
			source.nRows	= source.pGroup->m_nRows;
		}
		else
		{
			source.pTop		= data.GetRawData();
			source.nStep	= data.GetStepSize();
			source.nRows	= data.GetAbsSteps();
		}
		return source;
	}

	// TAG を比べる形(前後の空白を除く)
	CHsString TagKey(const CHsScaleData& channel)
	{
		CHsString	str	= channel.GetTagName();
		str.Trim();
		return str;
	}

	// 時刻型か
	bool IsTimeType(const CHsScaleData& channel)
	{
		return channel.GetDataType() == HS_TMD_TYPE_TIME || channel.GetDataType() == HS_TMD_TYPE_TIME2;
	}

	// d 以上の最小の float
	float UpFloat(double d)
	{
		if (!(d > -FLT_MAX))
		{
			return -FLT_MAX;
		}
		if (d >= FLT_MAX)
		{
			return FLT_MAX;
		}
		const float	f	= static_cast<float>(d);
		return f >= d ? f : std::nextafter(f, FLT_MAX);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	PutBlank
	// [機能]	1行の中の、チャンネルの位置に欠測の値を書く
	// [引数]	pRow	: 行の先頭
	//			channel	: まとめた後のチャンネル
	// [戻値]	なし
	// [備考]	欠測を表せない型は、0 のままにする
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void PutBlank(uint8_t* pRow, const CHsScaleData& channel)
	{
		uint8_t*	p	= pRow + channel.GetOffsetInStep();
		switch (channel.GetDataType())
		{
		case HS_TMD_TYPE_S32:
			std::memcpy(p, &MISSING_S32, sizeof(MISSING_S32));
			break;
		case HS_TMD_TYPE_R32:
		{
			const float	f	= -FLT_MAX;
			std::memcpy(p, &f, sizeof(f));
			break;
		}
		case HS_TMD_TYPE_R64:
		case HS_TMD_TYPE_TIME2:
		{
			const double	d	= -static_cast<double>(FLT_MAX);
			std::memcpy(p, &d, sizeof(d));
			break;
		}
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ExcludeBlank
	// [機能]	欠測の値を換算した値が有効範囲の外になるように、範囲を狭める
	// [引数]	channel	: まとめた後のチャンネル(型は決まっていること)
	//			fMin	: 有効範囲の下限。狭めて返す
	//			fMax	: 上限。狭めて返す
	// [戻値]	false:欠測を表せない型か換算
	// [備考]	時刻型は換算しない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool ExcludeBlank(const CHsScaleData& channel, float& fMin, float& fMax)
	{
		const int		nType	= channel.GetDataType();
		const bool		bTime	= IsTimeType(channel);
		const double	dA		= bTime ? 1.0 : channel.GetScaleA();
		const double	dB		= bTime ? 0.0 : channel.GetScaleB();
		double			dRaw	= -static_cast<double>(FLT_MAX);
		switch (nType)
		{
		case HS_TMD_TYPE_S32:	dRaw = LIMIT_S32;	break;
		case HS_TMD_TYPE_TIME:	dRaw = 0.0;			break;
		case HS_TMD_TYPE_R32:
		case HS_TMD_TYPE_R64:
		case HS_TMD_TYPE_TIME2:						break;
		default:				return false;
		}
		const double	dLimit	= dRaw * dA + dB;
		if (dA > 0.0)
		{
			fMin = std::max(fMin, UpFloat(dLimit));
		}
		else if (dA < 0.0)
		{
			fMax = std::min(fMax, -UpFloat(-dLimit));
		}
		return dA != 0.0 && std::isfinite(dA) && std::isfinite(dB);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CopyRaw
	// [機能]	1つのチャンネルの値を、記録した形のまま写す
	// [引数]	pSrc	: 写し元の最初の行
	//			nSrc	: 写し元の1行の大きさ [byte]
	//			from	: 写し元のチャンネル
	//			pDst	: 写し先の最初の行
	//			nDst	: 写し先の1行の大きさ [byte]
	//			to		: 写し先のチャンネル。型は from と同じ
	//			nRows	: 行数
	// [戻値]	なし
	// [備考]	接点は1bitだけを写す
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void CopyRaw(const uint8_t* pSrc, int64_t nSrc, const CHsScaleData& from, uint8_t* pDst, int64_t nDst,
		const CHsScaleData& to, int64_t nRows)
	{
		if (from.IsBitData())
		{
			for (int64_t r = 0; r < nRows; ++r, pSrc += nSrc, pDst += nDst)
			{
				to.SetBit(pDst, from.GetBit(pSrc));
			}
			return;
		}
		pSrc	+= from.GetOffsetInStep();
		pDst	+= to.GetOffsetInStep();
		const auto	Copy	= [&](auto value)
		{
			for (int64_t r = 0; r < nRows; ++r, pSrc += nSrc, pDst += nDst)
			{
				std::memcpy(&value, pSrc, sizeof(value));
				std::memcpy(pDst, &value, sizeof(value));
			}
		};
		switch (from.GetDataSize())
		{
		case 1:	Copy(uint8_t());	break;
		case 2:	Copy(uint16_t());	break;
		case 4:	Copy(uint32_t());	break;
		case 8:	Copy(uint64_t());	break;
		}
	}

	//	昇順で重ならない区間の並びに、区間を加える。失敗は false
	bool AddSpan(CHsArray<SSpan>& aSpan, SSpan span)
	{
		int64_t	nFirst	= 0;
		while (nFirst < aSpan.GetSize() && aSpan[nFirst].nEnd < span.nBegin)
		{
			++nFirst;
		}
		int64_t	nLast	= nFirst;
		for (; nLast < aSpan.GetSize() && aSpan[nLast].nBegin <= span.nEnd; ++nLast)
		{
			span.nBegin	= std::min(span.nBegin, aSpan[nLast].nBegin);
			span.nEnd	= std::max(span.nEnd, aSpan[nLast].nEnd);
		}
		if (nLast == nFirst)
		{
			return aSpan.InsertAt(nFirst, span);
		}
		aSpan[nFirst] = span;
		aSpan.RemoveAt(nFirst + 1, nLast - nFirst - 1);
		return true;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsTimeMerge::Add
// [機能]	まとめるデータを加える
// [引数]	data	: データ。Build が終わるまで保つこと
//			pstrTag	: 同じ TAG の違いで断るときの、TAG の格納先。nullptr 可
// [戻値]	Ok 以外は何も変えない
// [備考]	同じデータの中に同じ TAG が複数あれば、n 番目どうしをつなぐ。TAG が空のチャンネルはつながない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsMergeCheck CHsTimeMerge::Add(const CHsDataMF& data, CHsString* pstrTag)
{
	try
	{
		// データ全体の確認=========================================================================
		const int	nChannels	= data.GetChannels();
		if (nChannels <= 0 || data.GetAbsSteps() <= 0)
		{
			return EHsMergeCheck::NoData;
		}
		SSource	source;
		source.pData	= &data;
		if (!HsStartTimeNs(data, source.nStartNs))
		{
			return EHsMergeCheck::NoStartTime;
		}
		const double	dFileHz	= HsSampleRateToHz(data.GetRate(), data.GetRateType());
		if (!(dFileHz > 0.0) || !std::isfinite(dFileHz))
		{
			return EHsMergeCheck::BadRate;
		}
		if (!m_aSource.IsEmpty() && m_aSource[0].pData->GetRateType() != data.GetRateType())
		{
			return EHsMergeCheck::TimeUnit;
		}
		if (!source.anOut.SetSize(nChannels))
		{
			return EHsMergeCheck::NoMemory;
		}
		// チャンネルの対応と、同じ TAG の違い======================================================
		const int64_t		nOld	= m_aChannel.GetSize();
		CHsArray<SChannel>	aNew;
		CHsByteArray		abUsed;
		if (!abUsed.SetSize(nOld))
		{
			return EHsMergeCheck::NoMemory;
		}
		CHsStringArray	aOldTag;
		if (!aOldTag.SetSize(nOld))
		{
			return EHsMergeCheck::NoMemory;
		}
		for (int64_t i = 0; i < nOld; ++i)
		{
			aOldTag[i] = TagKey(m_aChannel[i].scale);
		}
		bool	bBit	= false;
		for (int c = 0; c < nChannels; ++c)
		{
			const CHsScaleData&	ch	= data.GetChannel(c);
			SChannel			out;
			out.scale		= ch;
			out.dRate		= data.IsGrouped() ? data.GetGroup(data.GetChannelGroup(c)).m_dSmpRate : data.GetRate();
			out.nRateType	= data.IsGrouped() ? data.GetGroup(data.GetChannelGroup(c)).m_nRateType : data.GetRateType();
			out.dHz			= HsSampleRateToHz(out.dRate, out.nRateType);
			out.fMinLimit	= ch.GetMinLimit();
			out.fMaxLimit	= ch.GetMaxLimit();
			out.fLo			= ch.GetZero();
			out.fHi			= ch.GetFull();
			out.bRange		= ch.GetMin() == ch.GetZero() && ch.GetMax() == ch.GetFull();
			if (!(out.dHz > 0.0) || !std::isfinite(out.dHz))
			{
				return EHsMergeCheck::BadRate;
			}
			bBit = bBit || ch.IsBitData();
			const CHsString	strTag	= TagKey(ch);
			int64_t			nFound	= -1;
			for (int64_t i = 0; i < nOld && !strTag.IsEmpty(); ++i)
			{
				if (!abUsed[i] && aOldTag[i].CompareNoCase(strTag) == 0)
				{
					nFound = i;
					break;
				}
			}
			if (nFound < 0)
			{
				source.anOut[c] = static_cast<int>(nOld + aNew.GetSize());
				if (aNew.Add(out) < 0)
				{
					return EHsMergeCheck::NoMemory;
				}
				continue;
			}
			abUsed[nFound]	= 1;
			source.anOut[c]	= static_cast<int>(nFound);
			const SChannel&	old	= m_aChannel[nFound];
			EHsMergeCheck	eCheck	= EHsMergeCheck::Ok;
			if (std::fabs(out.dHz - old.dHz) > old.dHz * RATE_EPSILON)
			{
				eCheck = EHsMergeCheck::Rate;
			}
			else if (!(ch.GetUnit() == old.scale.GetUnit()))
			{
				eCheck = EHsMergeCheck::Unit;
			}
			else if (ch.GetDataType() != old.scale.GetDataType())
			{
				eCheck = EHsMergeCheck::DataType;
			}
			else if (ch.GetScaleA() != old.scale.GetScaleA() || ch.GetScaleB() != old.scale.GetScaleB())
			{
				eCheck = EHsMergeCheck::Scale;
			}
			else if (ch.GetDelay() != old.scale.GetDelay())
			{
				eCheck = EHsMergeCheck::Delay;
			}
			if (eCheck != EHsMergeCheck::Ok)
			{
				if (pstrTag)
				{
					*pstrTag = strTag;
				}
				return eCheck;
			}
		}
		// 接点の組が崩れないか。組は、同じ周波数の続いたチャンネル---------------------------------
		if (bBit)
		{
			CHsScaleDataArray	aScale;
			CHsIntArray			anGroup;
			CHsDoubleArray		adHz;
			CHsDWordArray		adwStepSize;
			for (int64_t i = 0; i < nOld + aNew.GetSize(); ++i)
			{
				const SChannel&	ch		= i < nOld ? m_aChannel[i] : aNew[i - nOld];
				int64_t			nGroup	= 0;
				while (nGroup < adHz.GetSize() && std::fabs(adHz[nGroup] - ch.dHz) > ch.dHz * RATE_EPSILON)
				{
					++nGroup;
				}
				if ((nGroup == adHz.GetSize() && adHz.Add(ch.dHz) < 0) || aScale.Add(ch.scale) < 0
					|| anGroup.Add(static_cast<int>(nGroup)) < 0)
				{
					return EHsMergeCheck::NoMemory;
				}
			}
			if (!CHsDataMF::MakeGroupOffsets(aScale, anGroup, static_cast<int>(adHz.GetSize()), adwStepSize))
			{
				return EHsMergeCheck::BitGroup;
			}
		}
		// 加える。場所を先に確保して、途中で失敗しないようにする===================================
		if (!m_aChannel.Reserve(std::max(nOld + aNew.GetSize(), nOld * 2)) || m_aSource.Add(source) < 0)
		{
			return EHsMergeCheck::NoMemory;
		}
		for (int c = 0; c < nChannels; ++c)
		{
			if (source.anOut[c] >= nOld)
			{
				continue;
			}
			const CHsScaleData&	ch	= data.GetChannel(c);
			SChannel&			old	= m_aChannel[source.anOut[c]];
			old.bLimitDiff	= old.bLimitDiff || ch.GetMinLimit() != old.scale.GetMinLimit()
				|| ch.GetMaxLimit() != old.scale.GetMaxLimit();
			old.fMinLimit	= std::min(old.fMinLimit, ch.GetMinLimit());
			old.fMaxLimit	= std::max(old.fMaxLimit, ch.GetMaxLimit());
			old.fLo			= std::min(old.fLo, ch.GetZero());
			old.fHi			= std::max(old.fHi, ch.GetFull());
			old.bRange		= old.bRange && ch.GetMin() == ch.GetZero() && ch.GetMax() == ch.GetFull();
			old.bBits		= old.bBits || ch.GetValidBits() != old.scale.GetValidBits();
		}
		if (m_aChannel.Append(aNew) < 0)
		{
			m_aSource.RemoveAt(m_aSource.GetUpperBound());
			return EHsMergeCheck::NoMemory;
		}
		return EHsMergeCheck::Ok;
	}
	catch (const std::bad_alloc&)
	{
		return EHsMergeCheck::NoMemory;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsTimeMerge::Prepare
// [機能]	開始日時、時間軸、行の位置、チャンネルの型、表の持ち方を決める
// [引数]	size	: まとめた後の大きさを返す
// [戻値]	Ok、NoData、TooLarge(長すぎる)、BadArgument(時間軸が作れない)、NoMemory
// [備考]	開始の位相が点の間隔の途中のデータは、一番近い点に置く
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsEditResult CHsTimeMerge::Prepare(HsTimeMergeSize& size)
{
	try
	{
		if (m_aSource.IsEmpty())
		{
			return EHsEditResult::NoData;
		}
		// 開始日時。一番早いデータの文字列をそのまま使う===========================================
		int64_t	nStartNs	= INT64_MAX;
		for (int64_t s = 0; s < m_aSource.GetSize(); ++s)
		{
			const CHsDataMF&	data	= *m_aSource[s].pData;
			int64_t				nOffset	= 0;
			for (int g = 0; g < data.GetGroupCount(); ++g)
			{
				nOffset = std::min(nOffset, data.GetGroup(g).m_nStartOffset);
			}
			nStartNs = std::min(nStartNs, m_aSource[s].nStartNs + nOffset);
		}
		m_strStartTime.Empty();
		for (int64_t s = 0; s < m_aSource.GetSize() && m_strStartTime.IsEmpty(); ++s)
		{
			if (m_aSource[s].nStartNs == nStartNs)
			{
				m_strStartTime = m_aSource[s].pData->GetStartTimeText();
			}
		}
		// グループの開始が、どの開始日時よりも早いときは、ちょうどの秒から始める
		if (m_strStartTime.IsEmpty())
		{
			nStartNs		-= nStartNs % NS_PER_SEC;
			m_strStartTime	= HsStartTimeText(nStartNs);
		}
		m_nStartNs	= nStartNs;
		// 周波数ごとのグループ=====================================================================
		m_aAxis.RemoveAll();
		if (!m_anGroup.SetSize(m_aChannel.GetSize()))
		{
			return EHsEditResult::NoMemory;
		}
		for (int64_t c = 0; c < m_aChannel.GetSize(); ++c)
		{
			SChannel&	ch		= m_aChannel[c];
			int64_t		nGroup	= 0;
			while (nGroup < m_aAxis.GetSize()
				&& std::fabs(HsSampleRateToHz(m_aAxis[nGroup].m_dSmpRate, m_aAxis[nGroup].m_nRateType) - ch.dHz) > ch.dHz * RATE_EPSILON)
			{
				++nGroup;
			}
			if (nGroup == m_aAxis.GetSize())
			{
				CHsDataGroup	axis;
				axis.m_dSmpRate		= ch.dRate;
				axis.m_nRateType	= ch.nRateType;
				if (m_aAxis.Add(axis) < 0)
				{
					return EHsEditResult::NoMemory;
				}
			}
			ch.nGroup		= static_cast<int>(nGroup);
			m_anGroup[c]	= ch.nGroup;
		}
		if (!HsSetGroupAxes(m_aAxis, m_aSource[0].pData->GetRateType(), m_dTopRate, m_nTopType))
		{
			return EHsEditResult::BadArgument;
		}
		const double	dTopHz	= HsSampleRateToHz(m_dTopRate, m_nTopType);
		// 行の位置と、全体の長さ===================================================================
		int64_t	nSteps	= 0;
		m_dMaxShift		= 0.0;
		for (int64_t s = 0; s < m_aSource.GetSize(); ++s)
		{
			SSource&			source		= m_aSource[s];
			const CHsDataMF&	data		= *source.pData;
			const int			nChannels	= data.GetChannels();
			const double		dFrom		= static_cast<double>(source.nStartNs - m_nStartNs) * 1.0e-9;
			const double		dEnd		= dFrom * dTopHz + static_cast<double>(data.GetAbsSteps()) * dTopHz
				/ HsSampleRateToHz(data.GetRate(), data.GetRateType());
			if (!(dEnd < static_cast<double>(HS_EDIT_MAX_STEPS) + 0.5))
			{
				return EHsEditResult::TooLarge;
			}
			nSteps = std::max<int64_t>(nSteps, std::llround(dEnd));
			if (!source.anFirst.SetSize(nChannels) || !source.anRows.SetSize(nChannels))
			{
				return EHsEditResult::NoMemory;
			}
			for (int c = 0; c < nChannels; ++c)
			{
				const CHsDataGroup&	axis	= m_aAxis[m_aChannel[source.anOut[c]].nGroup];
				const double		dHz		= HsSampleRateToHz(axis.m_dSmpRate, axis.m_nRateType);
				const int64_t		nOffset	= data.IsGrouped() ? data.GetGroup(data.GetChannelGroup(c)).m_nStartOffset : 0;
				const double		dRel	= static_cast<double>(source.nStartNs - m_nStartNs + nOffset) * 1.0e-9;
				const int64_t		nRows	= RowSourceOf(data, c).nRows;
				if (!(dRel * dHz + static_cast<double>(nRows) < static_cast<double>(HS_EDIT_MAX_STEPS) * 2.0))
				{
					return EHsEditResult::TooLarge;
				}
				const int64_t	nFirst	= std::max<int64_t>(0, std::llround(dRel * dHz));
				source.anFirst[c]	= nFirst;
				source.anRows[c]	= nRows;
				m_dMaxShift			= std::max(m_dMaxShift, std::fabs(dRel - static_cast<double>(nFirst) / dHz));
				nSteps				= std::max(nSteps, axis.RowStart(nFirst + nRows - 1) + 1);
			}
		}
		if (nSteps <= 0 || nSteps > HS_EDIT_MAX_STEPS)
		{
			return nSteps <= 0 ? EHsEditResult::NoData : EHsEditResult::TooLarge;
		}
		m_nSteps = nSteps;
		for (int64_t g = 0; g < m_aAxis.GetSize(); ++g)
		{
			m_aAxis[g].m_nRows	= HS_EDIT_MAX_STEPS + 2;
			m_aAxis[g].m_nRows	= m_aAxis[g].RowAt(nSteps - 1) + 1;
		}
		for (int64_t s = 0; s < m_aSource.GetSize(); ++s)
		{
			SSource&	source	= m_aSource[s];
			for (int c = 0; c < source.pData->GetChannels(); ++c)
			{
				const int64_t	nRows	= m_aAxis[m_aChannel[source.anOut[c]].nGroup].m_nRows;
				source.anRows[c]	= std::max<int64_t>(0, std::min(source.anRows[c], nRows - source.anFirst[c]));
			}
		}
		// 値のない所があるチャンネル===============================================================
		CHsArray<CHsArray<SSpan>>	aaSpan;
		if (!aaSpan.SetSize(m_aChannel.GetSize()))
		{
			return EHsEditResult::NoMemory;
		}
		for (int64_t s = 0; s < m_aSource.GetSize(); ++s)
		{
			const SSource&	source	= m_aSource[s];
			for (int c = 0; c < source.pData->GetChannels(); ++c)
			{
				const SSpan	span	= { source.anFirst[c], source.anFirst[c] + source.anRows[c] };
				if (span.nEnd > span.nBegin && !AddSpan(aaSpan[source.anOut[c]], span))
				{
					return EHsEditResult::NoMemory;
				}
			}
		}
		// チャンネルの型と有効範囲=================================================================
		m_aScale.RemoveAll();
		for (int64_t c = 0; c < m_aChannel.GetSize(); ++c)
		{
			SChannel&				ch		= m_aChannel[c];
			const CHsArray<SSpan>&	aSpan	= aaSpan[c];
			ch.bGap	= aSpan.GetSize() != 1 || aSpan[0].nBegin > 0 || aSpan[0].nEnd < m_aAxis[ch.nGroup].m_nRows;
			CHsScaleData	scale	= ch.scale;
			const bool		bNeed	= ch.bGap || ch.bLimitDiff;
			ch.bConvert	= bNeed && scale.IsInteger() && scale.GetDataType() != HS_TMD_TYPE_S32;
			if (ch.bConvert)
			{
				scale.ChangeToReal();
			}
			// 計測と工学値の範囲が同じなら、広げても換算は変わらない
			if (ch.bRange)
			{
				scale.SetMin(ch.fLo);
				scale.SetZero(ch.fLo);
				scale.SetMax(ch.fHi);
				scale.SetFull(ch.fHi);
			}
			float	fMin	= ch.fMinLimit;
			float	fMax	= ch.fMaxLimit;
			ch.bBlank	= bNeed && ExcludeBlank(scale, fMin, fMax);
			ch.bRemap	= ch.bBlank && ch.bLimitDiff;
			scale.SetLimit(fMin, fMax);
			if (ch.bBits || bNeed)
			{
				scale.SetValidBits(0);
			}
			if (m_aScale.Add(scale) < 0)
			{
				return EHsEditResult::NoMemory;
			}
		}
		if (!CHsDataMF::MakeGroupOffsets(m_aScale, m_anGroup, static_cast<int>(m_aAxis.GetSize()), m_adwStepSize))
		{
			return EHsEditResult::BadArgument;
		}
		// 欠測の塊を省くか。同じ周波数のチャンネルのどれかに値がある塊は持つ=======================
		m_aGroup.RemoveAll();
		if (!m_aGroup.SetSize(m_aAxis.GetSize()))
		{
			return EHsEditResult::NoMemory;
		}
		for (int64_t g = 0; g < m_aGroup.GetSize(); ++g)
		{
			if (!m_aGroup[g].abHeld.SetSize(CHsDataGroup::ChunkCount(m_aAxis[g].m_nRows)))
			{
				return EHsEditResult::NoMemory;
			}
		}
		for (int64_t c = 0; c < m_aChannel.GetSize(); ++c)
		{
			SGroup&	group	= m_aGroup[m_aChannel[c].nGroup];
			for (int64_t i = 0; i < aaSpan[c].GetSize(); ++i)
			{
				for (int64_t k = aaSpan[c][i].nBegin / HS_SPARSE_ROWS; k <= (aaSpan[c][i].nEnd - 1) / HS_SPARSE_ROWS; ++k)
				{
					group.abHeld[k] = 1;
				}
			}
		}
		HsTimeMergeSize	result;
		result.nSteps	= nSteps;
		result.dSec		= static_cast<double>(nSteps) / dTopHz;
		for (int64_t g = 0; g < m_aGroup.GetSize(); ++g)
		{
			SGroup&			group	= m_aGroup[g];
			const int64_t	nRows	= m_aAxis[g].m_nRows;
			const int64_t	nStep	= m_adwStepSize[g];
			group.nStored	= 0;
			for (int64_t k = 0; k < group.abHeld.GetSize(); ++k)
			{
				group.nStored += group.abHeld[k] ? std::min(HS_SPARSE_ROWS, nRows - k * HS_SPARSE_ROWS) : 0;
			}
			const int64_t	nDense	= nRows * nStep;
			const int64_t	nGain	= nDense - (group.nStored + HS_SPARSE_ROWS) * nStep;
			group.bSparse	= group.nStored > 0 && group.nStored < nRows && nGain >= SPARSE_GAIN_MIN
				&& nGain >= nDense / SPARSE_GAIN_RATIO;
			if (!group.bSparse)
			{
				group.nStored = nRows;
			}
			result.nHeld	+= (group.nStored + (group.bSparse ? HS_SPARSE_ROWS : 0)) * nStep;
			result.nDense	+= nDense;
		}
		size = result;
		return EHsEditResult::Ok;
	}
	catch (const std::bad_alloc&)
	{
		return EHsEditResult::NoMemory;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsTimeMerge::Build
// [機能]	表を作り、全部を欠測にしてから、データを順に写す
// [引数]	out			: まとめたデータを返す。ヘッダーと文字列は最初のデータのもの
//			result		: 重なりなどの結果を返す
//			pProgress	: 進み具合の通知先。nullptr 可
// [戻値]	Ok 以外は out と result を変えない
// [備考]	Prepare が Ok の後に呼ぶ
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsEditResult CHsTimeMerge::Build(CHsDataMF& out, HsTimeMergeResult& result, IHsProgress* pProgress)
{
	try
	{
		if (m_aSource.IsEmpty() || m_nSteps <= 0)
		{
			return EHsEditResult::NoData;
		}
		HsTimeMergeResult	done;
		// 表の確保と、欠測の行=====================================================================
		CHsArray<CHsDataGroup>	aGroup;
		aGroup = m_aAxis;
		for (int64_t g = 0; g < aGroup.GetSize(); ++g)
		{
			CHsDataGroup&	group	= aGroup[g];
			const SGroup&	held	= m_aGroup[g];
			const int64_t	nStep	= m_adwStepSize[g];
			const int64_t	nSize	= held.nStored * nStep;
			group.m_dwStepSize		= m_adwStepSize[g];
			CHsByteArray	abBlank, abData;
			// 疎な表は、欠測の塊の分も先に確保して、後で写し直さないようにする
			if (!abBlank.SetSize(nStep) || (held.bSparse && !abData.Reserve((held.nStored + HS_SPARSE_ROWS) * nStep))
				|| !abData.SetSize(nSize))
			{
				return EHsEditResult::NoMemory;
			}
			for (int64_t c = 0; c < m_aScale.GetSize(); ++c)
			{
				if (m_anGroup[c] == g && m_aChannel[c].bBlank)
				{
					PutBlank(abBlank.GetData(), m_aScale[c]);
				}
			}
			std::memcpy(abData.GetData(), abBlank.GetData(), static_cast<size_t>(nStep));
			for (int64_t n = nStep; n < nSize; n *= 2)
			{
				std::memcpy(abData.GetData() + n, abData.GetData(), static_cast<size_t>(std::min(n, nSize - n)));
			}
			if (!held.bSparse)
			{
				group.m_abData = std::move(abData);
			}
			else if (!group.AssignSparse(held.abHeld, abData, abBlank.GetData()))
			{
				return EHsEditResult::NoMemory;
			}
		}
		// データを順に写す=========================================================================
		int64_t	nTotal	= 0;
		int64_t	nCount	= 0;
		for (int64_t s = 0; s < m_aSource.GetSize(); ++s)
		{
			for (int c = 0; c < m_aSource[s].pData->GetChannels(); ++c)
			{
				nTotal += m_aSource[s].anRows[c];
			}
		}
		CHsArray<CHsArray<SSpan>>	aaDone;		// チャンネルごとの、値を写した区間
		if (!aaDone.SetSize(m_aChannel.GetSize()))
		{
			return EHsEditResult::NoMemory;
		}
		for (int64_t s = 0; s < m_aSource.GetSize(); ++s)
		{
			const SSource&		source	= m_aSource[s];
			const CHsDataMF&	data	= *source.pData;
			for (int c = 0; c < data.GetChannels(); ++c)
			{
				const int			nOut	= source.anOut[c];
				const SChannel&		channel	= m_aChannel[nOut];
				const CHsScaleData&	from	= data.GetChannel(c);
				const CHsScaleData&	to		= m_aScale[nOut];
				CHsDataGroup&		group	= aGroup[channel.nGroup];
				const SRowSource	rows	= RowSourceOf(data, c);
				const int64_t		nFirst	= source.anFirst[c];
				const int64_t		nEnd	= nFirst + source.anRows[c];
				const int64_t		nStep	= group.m_dwStepSize;
				CHsArray<SSpan>&	aDone	= aaDone[nOut];
				// 1行を写す。型を変えるときと、有効範囲が違うときは、範囲の外の値を欠測にする
				const auto	Put	= [&](const uint8_t* pSrc, uint8_t* pDst)
				{
					if (channel.bConvert || channel.bRemap)
					{
						const double	d	= from.GetValue(pSrc);
						if (!from.IsValidValue(d))
						{
							PutBlank(pDst, to);
							return;
						}
						if (channel.bConvert)
						{
							to.SetValue(pDst, d);
							return;
						}
					}
					CopyRaw(pSrc, rows.nStep, from, pDst, nStep, to, 1);
				};
				int64_t	nPos	= nFirst;
				int64_t	nSpan	= 0;
				while (nPos < nEnd)
				{
					while (nSpan < aDone.GetSize() && aDone[nSpan].nEnd <= nPos)
					{
						++nSpan;
					}
					const bool	bOver	= nSpan < aDone.GetSize() && aDone[nSpan].nBegin <= nPos;
					int64_t		n		= (bOver ? std::min(nEnd, aDone[nSpan].nEnd)
						: nSpan < aDone.GetSize() ? std::min(nEnd, aDone[nSpan].nBegin) : nEnd) - nPos;
					n = std::min(n, std::min(rows.Run(nPos - nFirst, n), group.RunLength(nPos, n)));
					const uint8_t*	pSrc	= rows.Row(nPos - nFirst);
					uint8_t*		pDst	= group.RowTop(nPos);
					if (!bOver && !channel.bConvert && !channel.bRemap)
					{
						CopyRaw(pSrc, rows.nStep, from, pDst, nStep, to, n);
					}
					else if (!bOver)
					{
						for (int64_t r = 0; r < n; ++r)
						{
							Put(pSrc + r * rows.nStep, pDst + r * nStep);
						}
					}
					else
					{
						// 先の値を残す。先が欠測なら、後の値で埋める
						for (int64_t r = 0; r < n; ++r)
						{
							const uint8_t*	pFrom	= pSrc + r * rows.nStep;
							uint8_t*		pTo		= pDst + r * nStep;
							if (!channel.bBlank)
							{
								++done.nOverlap;
							}
							else if (from.IsValidValue(from.GetValue(pFrom)))
							{
								if (to.IsValidValue(to.GetValue(pTo)))
								{
									++done.nOverlap;
								}
								else
								{
									Put(pFrom, pTo);
								}
							}
						}
					}
					nPos += n;
				}
				if (nEnd > nFirst && !AddSpan(aDone, { nFirst, nEnd }))
				{
					return EHsEditResult::NoMemory;
				}
				nCount += nEnd - nFirst;
				if (pProgress && !pProgress->OnProgress(nCount, std::max<int64_t>(1, nTotal)))
				{
					return EHsEditResult::Canceled;
				}
			}
		}
		// 結果のデータ=============================================================================
		const CHsDataMF&	first	= *m_aSource[0].pData;
		CHsDataMF			work;
		work.CopyAttributes(first);
		work.m_aScale	= m_aScale;
		int64_t	nStepSize	= 0;
		for (int64_t g = 0; g < m_adwStepSize.GetSize(); ++g)
		{
			nStepSize += m_adwStepSize[g];
		}
		if (nStepSize <= 0 || nStepSize > static_cast<int64_t>(UINT32_MAX))
		{
			return EHsEditResult::TooLarge;
		}
		work.m_fSmpRate			= static_cast<float>(m_dTopRate);
		work.m_nSmpRateType		= m_nTopType;
		work.m_dwStepSize		= static_cast<uint32_t>(nStepSize);
		work.m_nDeclaredSteps	= m_nSteps;
		work.m_nAbsSteps		= m_nSteps;
		work.m_bTruncated		= false;
		work.m_strStartTime		= m_strStartTime;
		work.m_header.fSmpRate		= work.m_fSmpRate;
		work.m_header.cSmpRateType	= static_cast<int8_t>(m_nTopType);
		work.m_header.dwChNum		= static_cast<uint32_t>(m_aScale.GetSize());
		work.m_header.dwStepNum		= static_cast<uint32_t>(m_nSteps);
		work.m_header.dwStepSize	= work.m_dwStepSize;
		work.m_aScale.CalcOffset(work.m_fSmpRate, work.m_nSmpRateType);
		if (aGroup.GetSize() == 1 && !aGroup[0].IsSparse())
		{
			work.m_abData = std::move(aGroup[0].m_abData);
		}
		else
		{
			work.m_aGroup	= std::move(aGroup);
			work.m_anGroup	= m_anGroup;
			work.m_dTopRate	= m_dTopRate;
		}
		// 知らせる内容=============================================================================
		done.dMaxShift	= m_dMaxShift;
		for (int64_t c = 0; c < m_aChannel.GetSize(); ++c)
		{
			const SChannel&	ch	= m_aChannel[c];
			if ((ch.bConvert && done.aRealTag.Add(TagKey(ch.scale)) < 0)
				|| (ch.bGap && !ch.bBlank && done.aZeroTag.Add(TagKey(ch.scale)) < 0))
			{
				return EHsEditResult::NoMemory;
			}
		}
		const double	dTopHz	= HsSampleRateToHz(m_dTopRate, m_nTopType);
		done.dFirstPos		= static_cast<double>(m_aSource[0].nStartNs - m_nStartNs) * 1.0e-9 * dTopHz;
		done.dFirstRatio	= dTopHz / HsSampleRateToHz(first.GetRate(), first.GetRateType());
		out		= std::move(work);
		result	= std::move(done);
		return EHsEditResult::Ok;
	}
	catch (const std::bad_alloc&)
	{
		return EHsEditResult::NoMemory;
	}
}
