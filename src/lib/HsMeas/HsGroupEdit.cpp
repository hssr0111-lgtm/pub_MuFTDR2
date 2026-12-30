//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsGroupEdit.cpp
//	目的		:	周波数の違うチャンネルを持つデータの編集。周波数ごとの表のまま行う
//	作成		:	2026/12/29	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "lib/HsMeas/HsGroupEdit.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <new>

namespace
{
	constexpr int64_t	CHUNK_BYTES		= 16 * 1024 * 1024;		// 進み具合を知らせる間隔 [byte]
	constexpr int64_t	PROGRESS_STEPS	= 1 << 20;				// 進み具合を知らせる間隔 [ステップ]
	constexpr double	RATE_EPSILON	= 1.0e-9;				// 同じ周波数とみなす、比の違い
	constexpr double	OFFSET_EPSILON	= 1.0e-3;				// 同じ開始位置とみなす違い(共通の時間軸のステップ数)
	constexpr double	OFFSET_LIMIT	= 9.0e18;				// 開始のずれの上限 [ns]

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	写した量を数えて、進み具合を知らせる
	//-----------------------------------------------------------------------------------------------------------------
	struct Counter
	{
		IHsProgress*	pProgress;		// 通知先、nullptr なら何もしない
		int64_t			nTotal;			// 全体の量 [byte]
		int64_t			nDone	= 0;	// 済んだ量 [byte]

		// 済んだ量を加えて知らせる。false なら中止
		bool			Add(int64_t n)
		{
			nDone = std::min(nDone + n, nTotal);
			return !pProgress || pProgress->OnProgress(nDone, std::max<int64_t>(1, nTotal));
		}
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Ratio
	// [機能]	グループの1行が、共通の時間軸の何ステップにあたるかを返す
	// [引数]	group	: グループ
	// [戻値]	ステップ数。1 以上
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double Ratio(const CHsDataGroup& group)
	{
		return group.GetRatioNum() / group.GetRatioDen();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SameRatio
	// [機能]	2つのグループの周波数が同じかを調べる
	// [引数]	a	: グループ
	//			b	: グループ
	// [戻値]	true:同じ
	// [備考]	共通の時間軸の周波数が同じデータどうしで使う
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool SameRatio(const CHsDataGroup& a, const CHsDataGroup& b)
	{
		return std::fabs(Ratio(a) - Ratio(b)) <= Ratio(b) * RATE_EPSILON;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SetRows
	// [機能]	共通の時間軸の nSteps を覆う行数にして、表を 0 で作る
	// [引数]	group	: 時間軸と1行の大きさの決まったグループ
	//			nSteps	: 共通の時間軸のステップ数
	// [戻値]	true:成功、false:確保の失敗
	// [備考]	始まりが終わりより後になる行は作らない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool SetRows(CHsDataGroup& group, int64_t nSteps)
	{
		group.m_nRows	= HS_EDIT_MAX_STEPS + 2;
		group.m_nRows	= group.RowAt(nSteps - 1) + 1;
		return (group.m_dwStepSize == 0 || group.m_nRows <= INT64_MAX / group.m_dwStepSize)
			&& group.m_abData.SetSize(group.m_nRows * group.m_dwStepSize);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CopyRows
	// [機能]	行を、先頭から同じ欄に写す
	// [引数]	src		: 写し元
	//			nFrom	: 写し元の最初の行
	//			dst		: 写し先。1行の大きさは src 以上
	//			nTo		: 写し先の最初の行
	//			nRows	: 行数
	//			counter	: 進み具合
	// [戻値]	true:成功、false:中止
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool CopyRows(const CHsDataGroup& src, int64_t nFrom, CHsDataGroup& dst, int64_t nTo, int64_t nRows, Counter& counter)
	{
		const int64_t	nSrc	= src.m_dwStepSize;
		const int64_t	nDst	= dst.m_dwStepSize;
		const int64_t	nChunk	= std::max<int64_t>(1, CHUNK_BYTES / std::max<int64_t>(1, nDst));
		for (int64_t i = 0; i < nRows && nSrc > 0; i += nChunk)
		{
			const int64_t	nCount	= std::min(nChunk, nRows - i);
			const uint8_t*	pSrc	= src.m_abData.GetData() + (nFrom + i) * nSrc;
			uint8_t*		pDst	= dst.m_abData.GetData() + (nTo + i) * nDst;
			if (nSrc == nDst)
			{
				std::memcpy(pDst, pSrc, static_cast<size_t>(nCount * nSrc));
			}
			else
			{
				for (int64_t r = 0; r < nCount; ++r)
				{
					std::memcpy(pDst + r * nDst, pSrc + r * nSrc, static_cast<size_t>(nSrc));
				}
			}
			if (!counter.Add(nCount * nSrc))
			{
				return false;
			}
		}
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CopyColumn
	// [機能]	1つのチャンネルの値を、記録した形のまま写す
	// [引数]	src			: 写し元のグループ
	//			from		: 写し元のチャンネル
	//			nFrom		: 写し元の最初の行
	//			dst			: 写し先のグループ
	//			to			: 写し先のチャンネル。型は from と同じ
	//			nTo			: 写し先の最初の行
	//			nRows		: 行数。0 以下なら何もしない
	// [戻値]	なし
	// [備考]	接点は1bitだけを写す
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void CopyColumn(const CHsDataGroup& src, const CHsScaleData& from, int64_t nFrom, CHsDataGroup& dst, const CHsScaleData& to,
		int64_t nTo, int64_t nRows)
	{
		if (nRows <= 0)
		{
			return;
		}
		const uint8_t*	pSrc	= src.m_abData.GetData() + nFrom * src.m_dwStepSize;
		uint8_t*		pDst	= dst.m_abData.GetData() + nTo * dst.m_dwStepSize;
		if (from.IsBitData())
		{
			for (int64_t r = 0; r < nRows; ++r, pSrc += src.m_dwStepSize, pDst += dst.m_dwStepSize)
			{
				to.SetBit(pDst, from.GetBit(pSrc));
			}
			return;
		}
		// 大きさを定数にして、1行ごとの関数の呼出しをなくす----------------------------------------
		pSrc	+= from.GetOffsetInStep();
		pDst	+= to.GetOffsetInStep();
		const auto	Copy	= [&](auto value)
		{
			for (int64_t r = 0; r < nRows; ++r, pSrc += src.m_dwStepSize, pDst += dst.m_dwStepSize)
			{
				std::memcpy(&value, pSrc, sizeof(value));
				std::memcpy(pDst, &value, sizeof(value));
			}
		};
		switch (from.GetDataSize())
		{
		case 1:	Copy(uint8_t());	return;
		case 2:	Copy(uint16_t());	return;
		case 4:	Copy(uint32_t());	return;
		case 8:	Copy(uint64_t());	return;
		}
		for (int64_t r = 0; r < nRows; ++r, pSrc += src.m_dwStepSize, pDst += dst.m_dwStepSize)
		{
			std::memcpy(pDst, pSrc, static_cast<size_t>(from.GetDataSize()));
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SameLayout
	// [機能]	グループ nGroup のチャンネルが、追加側でも1つのグループにまとまっていて、行の並びも同じかを調べる
	// [引数]	data	: 現在のデータ
	//			add		: 追加するデータ
	//			nGroup	: 現在のデータのグループ
	//			nFirst	: そのグループの最初のチャンネル
	// [戻値]	true:行ごと写せる
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool SameLayout(const CHsDataMF& data, const CHsDataMF& add, int nGroup, int nFirst)
	{
		const int	nAdd	= add.GetChannelGroup(nFirst);
		bool		bSame	= data.GetGroup(nGroup).m_dwStepSize == add.GetGroup(nAdd).m_dwStepSize;
		for (int ch = nFirst; bSame && ch < data.GetChannels(); ++ch)
		{
			bSame = data.GetChannelGroup(ch) != nGroup || (add.GetChannelGroup(ch) == nAdd
				&& data.GetChannel(ch).GetOffsetInStep() == add.GetChannel(ch).GetOffsetInStep());
		}
		return bSame;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsGroupEdit::MakeAxis
// [機能]	表のないグループを、work の共通の時間軸に合わせて作る
// [引数]	work	: 時間軸の決まったデータ
//			src		: 周波数、開始のずれ、1行の大きさの元
//			dst		: 作ったグループ。行数は 0
// [戻値]	true:成功、false:周波数やずれが扱えない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsGroupEdit::MakeAxis(const CHsDataMF& work, const CHsDataGroup& src, CHsDataGroup& dst)
{
	dst.m_dSmpRate		= src.m_dSmpRate;
	dst.m_nRateType		= src.m_nRateType;
	dst.m_nStartOffset	= src.m_nStartOffset;
	dst.m_dwStepSize	= src.m_dwStepSize;
	dst.m_nRows			= 0;
	return dst.SetAxis(work.m_dTopRate, work.m_nSmpRateType);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsGroupEdit::CopyShape
// [機能]	属性、チャンネル、表のないグループを写す
// [引数]	data	: 写し元
//			work	: 写し先
//			nSteps	: 写し先のステップ数
// [戻値]	true:成功、false:確保の失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsGroupEdit::CopyShape(const CHsDataMF& data, CHsDataMF& work, int64_t nSteps)
{
	work.CopyAttributes(data);
	work.m_nAbsSteps		= nSteps;
	work.m_nDeclaredSteps	= nSteps;
	work.m_aScale			= data.m_aScale;
	work.m_anGroup			= data.m_anGroup;
	bool	bOk	= work.m_aGroup.SetSize(data.GetGroupCount());
	for (int g = 0; bOk && g < data.GetGroupCount(); ++g)
	{
		bOk = MakeAxis(work, data.m_aGroup[g], work.m_aGroup[g]);
	}
	return bOk;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsGroupEdit::CanAppend
// [機能]	周波数ごとの表のまま連結できるかを調べる
// [引数]	data	: 現在のデータ
//			add		: 追加するデータ。CHsDataEdit::CheckAppend で違いがないこと
// [戻値]	true:両方にグループがあり、どのチャンネルも周波数が同じ
// [備考]	グループの分け方と開始のずれは違ってもよい
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsGroupEdit::CanAppend(const CHsDataMF& data, const CHsDataMF& add)
{
	bool	bSame	= data.IsGrouped() && add.IsGrouped() && data.GetChannels() == add.GetChannels();
	for (int ch = 0; bSame && ch < data.GetChannels(); ++ch)
	{
		bSame = SameRatio(data.GetGroup(data.GetChannelGroup(ch)), add.GetGroup(add.GetChannelGroup(ch)));
	}
	return bSame;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsGroupEdit::CanMarge
// [機能]	周波数ごとの表のままマージできるかを調べる
// [引数]	data	: 現在のデータ。グループがなくてもよい
//			add		: 加えるデータ
// [戻値]	true:add にグループがあり、一番高い周波数が data と同じ
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsGroupEdit::CanMarge(const CHsDataMF& data, const CHsDataMF& add)
{
	return add.IsGrouped() && data.GetSmpRateHz() == add.GetSmpRateHz();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsGroupEdit::DeleteRange
// [機能]	nStart から nEnd まで(両端を含む)の行を、グループごとに除く
// [引数]	data		: 対象のデータ。グループがあること
//			nStart		: 除く最初の位置
//			nEnd		: 除く最後の位置
//			pProgress	: 進み具合の通知先、nullptr なら通知しない
//			bDelay		: true:遅れのあるチャンネルは、遅れのステップ数だけずれた行を除く
// [戻値]	Ok、NoMemory、Canceled
// [備考]	除く行数は、範囲の長さに一番近い整数。残りが終わりを覆えないときは、覆えるまで減らす
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsEditResult CHsGroupEdit::DeleteRange(CHsDataMF& data, int64_t nStart, int64_t nEnd, IHsProgress* pProgress, bool bDelay)
{
	const int64_t	nRemove	= nEnd - nStart + 1;
	const int64_t	nNew	= data.m_nAbsSteps - nRemove;
	try
	{
		CHsDataMF	work;
		if (!CopyShape(data, work, nNew))
		{
			return EHsEditResult::NoMemory;
		}
		Counter	counter{ pProgress, data.GetRawSize() };
		for (int g = 0; g < data.GetGroupCount(); ++g)
		{
			const CHsDataGroup&	src	= data.m_aGroup[g];
			CHsDataGroup&		dst	= work.m_aGroup[g];
			// 除く行数=============================================================================
			int64_t	nCut	= std::llround(static_cast<double>(nRemove) / Ratio(src));
			while (nCut > 0 && src.RowStart(src.m_nRows - nCut) < nNew)
			{
				--nCut;
			}
			if (!SetRows(dst, nNew))
			{
				return EHsEditResult::NoMemory;
			}
			// 位置 nPos の前の行を残し、その後ろは nCut 行だけ後から取る
			const auto		RowOf	= [&](int64_t nPos) { return std::clamp<int64_t>(src.RowFrom(nPos), 0, dst.m_nRows); };
			// 行ごとの写し=========================================================================
			const int64_t	nFront	= RowOf(nStart);
			if (!CopyRows(src, 0, dst, 0, nFront, counter)
				|| !CopyRows(src, nFront + nCut, dst, nFront, dst.m_nRows - nFront, counter))
			{
				return EHsEditResult::Canceled;
			}
			// 遅れのあるチャンネルの、違う行だけの写し直し=========================================
			for (int ch = 0; bDelay && ch < data.GetChannels(); ++ch)
			{
				const int64_t	nOffset	= data.m_aScale.GetOffset(ch);
				if (data.m_anGroup[ch] != g || nOffset == 0)
				{
					continue;
				}
				const CHsScaleData&	scale	= data.m_aScale[ch];
				const int64_t		nRow	= RowOf(nStart + nOffset);
				// nFront より後ろまで残すか、前から除く
				CopyColumn(src, scale, nFront, dst, scale, nFront, nRow - nFront);
				CopyColumn(src, scale, nRow + nCut, dst, scale, nRow, nFront - nRow);
			}
		}
		if (!counter.Add(counter.nTotal))
		{
			return EHsEditResult::Canceled;
		}
		data = std::move(work);
		return EHsEditResult::Ok;
	}
	catch (const std::bad_alloc&)
	{
		return EHsEditResult::NoMemory;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsGroupEdit::Append
// [機能]	後ろに空きと pAdd を連結する
// [引数]	data		: 対象のデータ。グループがあること
//			pAdd		: 追加するデータ。CanAppend であること。nullptr なら空きだけ
//			nGapSteps	: 空きのステップ数
//			pProgress	: 進み具合の通知先、nullptr なら通知しない
// [戻値]	Ok、NoMemory、Canceled
// [備考]	グループの分け方は data のまま。追加側の行は、時刻の一番近い行に置く。今ある行に重なる行は入れない。
//			最後の行が終わりに届かないときは、最後の値を続ける(画面の表と同じ見え方)
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsEditResult CHsGroupEdit::Append(CHsDataMF& data, const CHsDataMF* pAdd, int64_t nGapSteps, IHsProgress* pProgress)
{
	const int64_t	nOld	= data.m_nAbsSteps;
	const int64_t	nBase	= nOld + nGapSteps;
	try
	{
		CHsDataMF	work;
		if (!CopyShape(data, work, nBase + (pAdd ? pAdd->m_nAbsSteps : 0)))
		{
			return EHsEditResult::NoMemory;
		}
		Counter	counter{ pProgress, data.GetRawSize() + (pAdd ? pAdd->GetRawSize() : 0) };
		for (int g = 0; g < data.GetGroupCount(); ++g)
		{
			// 今の行の写し=========================================================================
			const CHsDataGroup&	src		= data.m_aGroup[g];
			CHsDataGroup&		dst		= work.m_aGroup[g];
			const int64_t		nHave	= src.RowAt(nOld - 1) + 1;		// 終わりより後に始まる行は除く
			if (!SetRows(dst, work.m_nAbsSteps))
			{
				return EHsEditResult::NoMemory;
			}
			if (!CopyRows(src, 0, dst, 0, nHave, counter))
			{
				return EHsEditResult::Canceled;
			}
			// 追加側の行の写し=====================================================================
			bool	bWhole	= false;
			for (int ch = 0; pAdd && !bWhole && ch < data.GetChannels(); ++ch)
			{
				if (data.m_anGroup[ch] != g)
				{
					continue;
				}
				const CHsDataGroup&	add		= pAdd->GetGroup(pAdd->GetChannelGroup(ch));
				const CHsScaleData&	from	= pAdd->GetChannel(ch);
				const CHsScaleData&	to		= data.m_aScale[ch];
				// 追加側の行 0 にあたる行に置く。見えない行と、今ある行に重なる行は除く
				const double		dRow	= (static_cast<double>(nBase) + add.GetOffsetSteps() - src.GetOffsetSteps()) / Ratio(src);
				const int64_t		nRow0	= std::llround(dRow);
				const int64_t		nFrom	= std::max(add.RowAt(0), nHave - nRow0);
				const int64_t		nTop	= nRow0 + nFrom;
				const int64_t		nRows	= std::min(dst.m_nRows - nTop, add.RowAt(pAdd->m_nAbsSteps - 1) + 1 - nFrom);
				if (nRows <= 0)
				{
					continue;
				}
				// 並びが同じなら行ごと、違えばチャンネルごとに写す---------------------------------
				bWhole = SameLayout(data, *pAdd, g, ch);
				if (bWhole ? !CopyRows(add, nFrom, dst, nTop, nRows, counter)
					: (CopyColumn(add, from, nFrom, dst, to, nTop, nRows), !counter.Add(nRows * from.GetDataSize())))
				{
					return EHsEditResult::Canceled;
				}
				// 終わりに届かない分は、最後の値を続ける-------------------------------------------
				for (int64_t r = nTop + nRows; r < dst.m_nRows; ++r)
				{
					if (bWhole)
					{
						std::memcpy(dst.m_abData.GetData() + r * dst.m_dwStepSize,
							dst.m_abData.GetData() + (r - 1) * dst.m_dwStepSize, dst.m_dwStepSize);
					}
					else
					{
						CopyColumn(dst, to, r - 1, dst, to, r, 1);
					}
				}
			}
		}
		if (!counter.Add(counter.nTotal))
		{
			return EHsEditResult::Canceled;
		}
		data = std::move(work);
		return EHsEditResult::Ok;
	}
	catch (const std::bad_alloc&)
	{
		return EHsEditResult::NoMemory;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsGroupEdit::KeepSteps
// [機能]	abKept が 0 でない位置だけを残したデータを作る
// [引数]	data		: 元のデータ。グループがあること
//			work		: 作ったデータ
//			abKept		: 位置ごとに、残すなら 0 以外
//			nKept		: 残す数。1 以上
//			pProgress	: 進み具合の通知先、nullptr なら通知しない。全体の後ろ半分として知らせる
// [戻値]	Ok、NoMemory、Canceled
// [備考]	低い周波数の行には、その行の始まる位置に見えていた値を入れる。一番近い行を選ぶと、除く位置の値(欠測)が
//			入ることがあるため
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsEditResult CHsGroupEdit::KeepSteps(const CHsDataMF& data, CHsDataMF& work, const CHsByteArray& abKept, int64_t nKept,
	IHsProgress* pProgress)
{
	if (!CopyShape(data, work, nKept))
	{
		return EHsEditResult::NoMemory;
	}
	const int64_t	nSteps	= data.m_nAbsSteps;
	const int		nGroups	= data.GetGroupCount();
	for (int g = 0; g < nGroups; ++g)
	{
		const CHsDataGroup&	src		= data.m_aGroup[g];
		CHsDataGroup&		dst		= work.m_aGroup[g];
		const int64_t		nSize	= src.m_dwStepSize;
		if (!SetRows(dst, nKept))
		{
			return EHsEditResult::NoMemory;
		}
		int64_t	nPos	= 0;		// 除いた後の位置
		int64_t	nRow	= 0;		// 次に入れる行
		int64_t	nStart	= dst.RowStart(0);
		for (int64_t i = 0; i < nSteps; ++i)
		{
			if (i % PROGRESS_STEPS == 0 && pProgress
				&& !pProgress->OnProgress(nSteps + (nSteps * g + i) / nGroups, nSteps * 2))
			{
				return EHsEditResult::Canceled;
			}
			if (!abKept[i])
			{
				continue;
			}
			for (; nRow < dst.m_nRows && nStart <= nPos; nStart = dst.RowStart(++nRow))
			{
				std::memcpy(dst.m_abData.GetData() + nRow * nSize, src.m_abData.GetData() + src.RowAt(i) * nSize,
					static_cast<size_t>(nSize));
			}
			++nPos;
		}
	}
	return EHsEditResult::Ok;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsGroupEdit::InsertChannels
// [機能]	新しいチャンネルを、共通の時間軸の表に入れる
// [引数]	data		: 対象のデータ。グループがあること
//			aScale		: 挿入した後の全チャンネル
//			nAt			: 新しいチャンネルの最初の番号
//			nCount		: 新しいチャンネルの数
//			pProgress	: 進み具合の通知先、nullptr なら通知しない
// [戻値]	Ok、NoMemory、Canceled、TooLarge
// [備考]	値は 0。共通の時間軸の密な表がなければ作る。行の中の位置は、今の行の後ろ
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsEditResult CHsGroupEdit::InsertChannels(CHsDataMF& data, const CHsScaleDataArray& aScale, int nAt, int nCount,
	IHsProgress* pProgress)
{
	try
	{
		// 入れるグループ===========================================================================
		CHsDataMF	work;
		work.CopyAttributes(data);
		work.m_aScale	= aScale;
		work.m_anGroup	= data.m_anGroup;
		int	nGroup	= 0;
		while (nGroup < data.GetGroupCount()
			&& (data.m_aGroup[nGroup].IsSparse() || !data.m_aGroup[nGroup].IsCommon(data.m_nAbsSteps)))
		{
			++nGroup;
		}
		CHsDataGroup	none;		// 共通の時間軸の表がないときの、空の表
		none.m_dSmpRate		= data.m_dTopRate;
		none.m_nRateType	= data.m_nSmpRateType;
		const CHsDataGroup&	src	= nGroup < data.GetGroupCount() ? data.m_aGroup[nGroup] : none;
		// 新しいチャンネルの位置と、大きさ=========================================================
		int64_t	nStep	= src.m_dwStepSize;
		for (int i = nAt; i < nAt + nCount; ++i)
		{
			work.m_aScale[i].SetOffsetInStep(static_cast<uint32_t>(nStep));
			nStep += work.m_aScale[i].GetDataSize();
		}
		const int64_t	nTotal	= data.m_dwStepSize + nStep - src.m_dwStepSize;
		if (nTotal > static_cast<int64_t>(UINT32_MAX))
		{
			return EHsEditResult::TooLarge;
		}
		work.m_dwStepSize	= static_cast<uint32_t>(nTotal);
		work.m_aScale.CalcOffset(work.m_fSmpRate, work.m_nSmpRateType);
		CHsDataGroup	dst;
		if (!MakeAxis(work, src, dst) || !work.m_anGroup.InsertAt(nAt, nGroup, nCount))
		{
			return EHsEditResult::NoMemory;
		}
		dst.m_dwStepSize	= static_cast<uint32_t>(nStep);
		Counter	counter{ pProgress, src.m_nRows * src.m_dwStepSize };
		if (!SetRows(dst, work.m_nAbsSteps))
		{
			return EHsEditResult::NoMemory;
		}
		// 今の行の写し=============================================================================
		if (!CopyRows(src, 0, dst, 0, src.m_nRows, counter))
		{
			return EHsEditResult::Canceled;
		}
		work.m_aGroup = data.m_aGroup;
		if (nGroup == work.GetGroupCount() && work.m_aGroup.Add(CHsDataGroup()) < 0)
		{
			return EHsEditResult::NoMemory;
		}
		work.m_aGroup[nGroup]	= std::move(dst);
		data					= std::move(work);
		return EHsEditResult::Ok;
	}
	catch (const std::bad_alloc&)
	{
		return EHsEditResult::NoMemory;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsGroupEdit::Marge
// [機能]	add のチャンネルを、周波数ごとの表のまま加える
// [引数]	data		: 対象のデータ。グループがなければ、1つのグループとして扱う
//			add			: 加えるデータ。CanMarge であること
//			anSrc		: 加えるチャンネルの番号。接点は組ごと
//			nOffset		: add の位置 0 を重ねる、data の位置
//			pProgress	: 進み具合の通知先、nullptr なら通知しない
// [戻値]	Ok、NoMemory、Canceled、TooLarge(開始のずれが大きすぎるときも)
// [備考]	開始のずれをグループに持たせるので、低い周波数の点の時刻もずれない。add のない所は記録値 0。
//			周波数と開始のずれが同じグループがあれば、その表に加える
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsEditResult CHsGroupEdit::Marge(CHsDataMF& data, const CHsDataMF& add, const CHsIntArray& anSrc, int64_t nOffset,
	IHsProgress* pProgress)
{
	//---------------------------------------------------------------------------------------------
	//	目的:	追加側のグループの入れ先
	//---------------------------------------------------------------------------------------------
	struct Target
	{
		int		nGroup	= -1;	// 入れ先のグループ。-1 は使わない
		int64_t	nRow	= 0;	// 入れ先の行 0 にあたる、追加側の行。負もある
	};
	try
	{
		// 現在側の用意=============================================================================
		CHsDataMF	work;
		work.CopyAttributes(data);
		work.m_nDeclaredSteps	= work.m_nAbsSteps;
		work.m_aScale			= data.m_aScale;
		work.m_aGroup			= data.m_aGroup;
		work.m_anGroup			= data.m_anGroup;
		if (!data.IsGrouped())
		{
			// 追加側の値の方が桁が多いので、同じ周波数ならそれを使う
			const bool		bSameRate	= add.m_nSmpRateType == data.m_nSmpRateType && add.m_fSmpRate == data.m_fSmpRate;
			CHsDataGroup	own;
			work.m_dTopRate		= bSameRate ? add.m_dTopRate : static_cast<double>(data.m_fSmpRate);
			own.m_dSmpRate		= work.m_dTopRate;
			own.m_nRateType		= work.m_nSmpRateType;
			own.m_nRows			= work.m_nAbsSteps;
			own.m_dwStepSize	= work.m_dwStepSize;
			own.m_abData		= data.m_abData;
			if (!own.SetAxis(work.m_dTopRate, work.m_nSmpRateType) || work.m_aGroup.Add(own) < 0
				|| !work.m_anGroup.SetSize(data.GetChannels()))		// 番号は全部 0
			{
				return EHsEditResult::NoMemory;
			}
		}
		// 追加側のグループごとの入れ先=============================================================
		const double		dTopNs	= 1.0e9 / HsSampleRateToHz(work.m_dTopRate, work.m_nSmpRateType);		// 1ステップ [ns]
		CHsArray<Target>	aTarget;
		CHsArray<int64_t>	anOldStep;		// 加える前の1行の大きさ。新しいグループは 0
		if (!aTarget.SetSize(add.GetGroupCount()) || !anOldStep.SetSize(work.GetGroupCount()))
		{
			return EHsEditResult::NoMemory;
		}
		for (int g = 0; g < work.GetGroupCount(); ++g)
		{
			anOldStep[g] = work.m_aGroup[g].m_dwStepSize;
		}
		for (int64_t k = 0; k < anSrc.GetSize(); ++k)
		{
			const int			nFrom	= add.GetChannelGroup(anSrc[k]);
			const CHsDataGroup&	src		= add.GetGroup(nFrom);
			Target&				target	= aTarget[nFrom];
			if (target.nGroup >= 0)
			{
				continue;
			}
			// data の位置 0 にかかる行を探す-------------------------------------------------------
			const double	dRatio	= Ratio(src);
			const double	dOffset	= src.GetOffsetSteps() + static_cast<double>(nOffset);
			const auto		Start	= [&](int64_t nRow) { return std::floor(dOffset + static_cast<double>(nRow) * dRatio + 0.5 + 1.0e-6); };
			target.nRow = static_cast<int64_t>(std::floor(-dOffset / dRatio));
			while (Start(target.nRow) > 0.0)
			{
				--target.nRow;
			}
			while (Start(target.nRow + 1) <= 0.0)
			{
				++target.nRow;
			}
			// その行から始まるグループ-------------------------------------------------------------
			const double	dNs	= static_cast<double>(src.m_nStartOffset)
				+ (static_cast<double>(nOffset) + static_cast<double>(target.nRow) * dRatio) * dTopNs;
			if (!(std::fabs(dNs) < OFFSET_LIMIT))
			{
				return EHsEditResult::TooLarge;
			}
			CHsDataGroup	group;
			const bool		bTop	= src.GetRatioNum() == src.GetRatioDen();
			group.m_dSmpRate		= bTop ? work.m_dTopRate : src.m_dSmpRate;
			group.m_nRateType		= bTop ? work.m_nSmpRateType : src.m_nRateType;
			group.m_nStartOffset	= std::llround(dNs);
			if (!group.SetAxis(work.m_dTopRate, work.m_nSmpRateType) || !SetRows(group, work.m_nAbsSteps) || group.RowStart(0) > 0)
			{
				return EHsEditResult::TooLarge;
			}
			// 同じ周波数と開始のグループがあれば、それに加える-------------------------------------
			int	n	= 0;
			while (n < work.GetGroupCount() && !(SameRatio(work.m_aGroup[n], group) && work.m_aGroup[n].m_nRows >= group.m_nRows
				&& std::fabs(work.m_aGroup[n].GetOffsetSteps() - group.GetOffsetSteps()) < OFFSET_EPSILON))
			{
				++n;
			}
			if (n == work.GetGroupCount() && (work.m_aGroup.Add(group) < 0 || anOldStep.Add(0) < 0))
			{
				return EHsEditResult::NoMemory;
			}
			target.nGroup = n;
		}
		// チャンネルの追加と、行の中の位置=========================================================
		const int	nOrg		= data.GetChannels();
		int64_t		nTotal		= work.m_dwStepSize;
		int64_t		nCopyBytes	= 0;
		for (int64_t k = 0; k < anSrc.GetSize(); )
		{
			const CHsScaleData&	from	= add.GetChannel(anSrc[k]);
			const int			nGroup	= aTarget[add.GetChannelGroup(anSrc[k])].nGroup;
			CHsDataGroup&		group	= work.m_aGroup[nGroup];
			const int64_t		nCount	= from.IsBitData() ? from.GetBitCount() : 1;
			// 接点の組は1語を共有する
			for (int64_t j = 0; j < nCount; ++j, ++k)
			{
				CHsScaleData	scale	= add.GetChannel(anSrc[k]);
				scale.SetOffsetInStep(group.m_dwStepSize);
				if (work.m_aScale.Add(scale) < 0 || work.m_anGroup.Add(nGroup) < 0)
				{
					return EHsEditResult::NoMemory;
				}
			}
			nTotal				+= from.GetDataSize();
			nCopyBytes			+= from.GetDataSize() * group.m_nRows;
			if (nTotal > static_cast<int64_t>(UINT32_MAX))
			{
				return EHsEditResult::TooLarge;
			}
			group.m_dwStepSize	+= static_cast<uint32_t>(from.GetDataSize());
		}
		work.m_dwStepSize = static_cast<uint32_t>(nTotal);
		work.m_aScale.CalcOffset(work.m_fSmpRate, work.m_nSmpRateType);
		// 表の作成=================================================================================
		Counter	counter{ pProgress, data.GetRawSize() + nCopyBytes };
		for (int g = 0; g < work.GetGroupCount(); ++g)
		{
			CHsDataGroup&	group	= work.m_aGroup[g];
			const int64_t	nNew	= group.m_dwStepSize;
			if (anOldStep[g] == nNew)
			{
				continue;		// 加えるチャンネルがない
			}
			CHsDataGroup	old;
			old.m_dwStepSize	= static_cast<uint32_t>(anOldStep[g]);
			old.m_abData		= std::move(group.m_abData);
			group.m_abData		= CHsByteArray();
			if (group.m_nRows > INT64_MAX / nNew || !group.m_abData.SetSize(group.m_nRows * nNew))
			{
				return EHsEditResult::NoMemory;
			}
			if (!CopyRows(old, 0, group, 0, group.m_nRows, counter))
			{
				return EHsEditResult::Canceled;
			}
		}
		for (int64_t k = 0; k < anSrc.GetSize(); ++k)
		{
			const CHsDataGroup&	src		= add.GetGroup(add.GetChannelGroup(anSrc[k]));
			const Target&		target	= aTarget[add.GetChannelGroup(anSrc[k])];
			CHsDataGroup&		dst		= work.m_aGroup[target.nGroup];
			// add の中で見えない、端の行は写さない
			const int64_t		nFrom	= std::max(src.RowAt(0), target.nRow);
			const int64_t		nTo		= nFrom - target.nRow;
			const int64_t		nRows	= std::min(dst.m_nRows - nTo, src.RowAt(add.m_nAbsSteps - 1) + 1 - nFrom);
			CopyColumn(src, add.GetChannel(anSrc[k]), nFrom, dst, work.m_aScale[nOrg + k], nTo, nRows);
			if (!counter.Add(std::max<int64_t>(0, nRows) * work.m_aScale[nOrg + k].GetDataSize()))
			{
				return EHsEditResult::Canceled;
			}
		}
		if (!counter.Add(counter.nTotal))
		{
			return EHsEditResult::Canceled;
		}
		// 1つの周波数だけになったら、普通の表に戻す
		if (work.GetGroupCount() == 1 && work.ExpandGroups() != EHsLoadResult::Ok)
		{
			return EHsEditResult::NoMemory;
		}
		data = std::move(work);
		return EHsEditResult::Ok;
	}
	catch (const std::bad_alloc&)
	{
		return EHsEditResult::NoMemory;
	}
}
