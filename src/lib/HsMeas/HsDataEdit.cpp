//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsDataEdit.cpp
//	目的		:	計測データの結合と編集。結果は旧版と同じ。ただし範囲の削除は右端の点も除き、遅れの補正に合わせる
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "lib/HsMeas/HsDataEdit.h"

#include <cmath>
#include <cstring>
#include <new>
#include <utility>

#include "lib/HsMeas/HsGroupEdit.h"

namespace
{
	constexpr int64_t	PROGRESS_COUNT		= 200;					// 1回の操作で進み具合を知らせる回数の目安
	constexpr int64_t	BLANK_CHUNK_BYTES	= 16 * 1024 * 1024;		// ブランクの追加で、一度に増やす大きさ

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Notify
	// [機能]	進み具合を知らせる
	// [引数]	pProgress	: 通知先、nullptr なら何もしない
	//			nDone		: 済んだ数
	//			nTotal		: 全体の数
	// [戻値]	false:中止する
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool Notify(IHsProgress* pProgress, int64_t nDone, int64_t nTotal)
	{
		return !pProgress || pProgress->OnProgress(nDone, nTotal);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Interval
	// [機能]	進捗を知らせる間隔を求める
	// [引数]	nTotal	: 全体の数
	// [戻値]	間隔。点数が少なくても 1 以上
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int64_t Interval(int64_t nTotal)
	{
		return std::max<int64_t>(1, nTotal / PROGRESS_COUNT);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FitsSize
	// [機能]	ステップ数とbyte数が扱える範囲かを調べる
	// [引数]	nSteps		: ステップ数
	//			nStepSize	: 1ステップの大きさ [byte]
	// [戻値]	true:扱える
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool FitsSize(int64_t nSteps, int64_t nStepSize)
	{
		return nSteps >= 0 && nSteps <= HS_EDIT_MAX_STEPS && (nStepSize <= 0 || nSteps <= INT64_MAX / nStepSize);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FromLoadResult
	// [機能]	読込みの結果を編集の結果にする
	// [引数]	eResult	: 読込みの結果
	// [戻値]	編集の結果
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	EHsEditResult FromLoadResult(EHsLoadResult eResult)
	{
		switch (eResult)
		{
		case EHsLoadResult::Ok:			return EHsEditResult::Ok;
		case EHsLoadResult::Canceled:	return EHsEditResult::Canceled;
		case EHsLoadResult::NoMemory:	return EHsEditResult::NoMemory;
		default:						return EHsEditResult::BadArgument;
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	RunExpanded
	// [機能]	グループのあるデータを引き伸ばした写しに操作をして、成功したら入れ替える
	// [引数]	data		: 対象のデータ
	//			pProgress	: 進み具合の通知先、nullptr なら通知しない
	//			func		: 写しに行う操作。EHsEditResult(CHsDataMF&)
	// [戻値]	操作の結果。引き伸ばしの失敗や中止を含め、Ok 以外は data を変えない
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	template <class FUNC>
	EHsEditResult RunExpanded(CHsDataMF& data, IHsProgress* pProgress, FUNC func)
	{
		CHsDataMF			flat;
		const EHsLoadResult	eExpand	= flat.AssignExpanded(data, pProgress);
		if (eExpand != EHsLoadResult::Ok)
		{
			return FromLoadResult(eExpand);
		}
		const EHsEditResult	eResult	= func(flat);
		if (eResult == EHsEditResult::Ok)
		{
			data = std::move(flat);
		}
		return eResult;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	RunDense
	// [機能]	疎な表を持つデータは、聞いてから密にした写しに操作をして、成功したら入れ替える
	// [引数]	data		: 対象のデータ
	//			pProgress	: 進み具合と確認の通知先、nullptr なら聞かない
	//			func		: 写しに行う操作。EHsEditResult(CHsDataMF&)
	// [戻値]	操作の結果。断られたら Canceled。Ok 以外は data を変えない
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	template <class FUNC>
	EHsEditResult RunDense(CHsDataMF& data, IHsProgress* pProgress, FUNC func)
	{
		try
		{
			CHsDataMF			dense	= data;
			const EHsLoadResult	eDense	= dense.AskMakeDense(pProgress);
			if (eDense != EHsLoadResult::Ok)
			{
				return FromLoadResult(eDense);
			}
			const EHsEditResult	eResult	= func(dense);
			if (eResult == EHsEditResult::Ok)
			{
				data = std::move(dense);
			}
			return eResult;
		}
		catch (const std::bad_alloc&)
		{
			return EHsEditResult::NoMemory;
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	IsOutOfRatio
	// [機能]	2つの値が、比で 0.00001 を超えて違うかを調べる
	// [引数]	d1	: 比べる値
	//			d2	: 基準の値
	// [戻値]	true:違う。d2 が 0 のときは d1 が 0 でなければ true
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	template <class TYPE>
	bool IsOutOfRatio(TYPE d1, TYPE d2)
	{
		return (d2 != 0.0 && (d1 / d2 < (1.0 - 0.00001) || d1 / d2 > (1.0 + 0.00001))) || (d2 == 0.0 && d1 != 0.0);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataEdit::CopyHeader
// [機能]	データ(m_abData)とチャンネル以外を写す
// [引数]	src		: 写し元
//			dst		: 写し先
//			nSteps	: 写し先のステップ数
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsDataEdit::CopyHeader(const CHsDataMF& src, CHsDataMF& dst, int64_t nSteps)
{
	dst.m_eMagic			= src.m_eMagic;
	dst.m_nCompress			= src.m_nCompress;
	dst.m_fSmpRate			= src.m_fSmpRate;
	dst.m_nSmpRateType		= src.m_nSmpRateType;
	dst.m_dwStepSize		= src.m_dwStepSize;
	dst.m_nDeclaredSteps	= nSteps;
	dst.m_nAbsSteps			= nSteps;
	dst.m_bTruncated		= src.m_bTruncated;
	dst.m_strStartTime		= src.m_strStartTime;
	dst.m_strDeviceName		= src.m_strDeviceName;
	for (int i = 0; i < 4; ++i)
	{
		dst.m_astrComment[i] = src.m_astrComment[i];
	}
	dst.m_strFileName		= src.m_strFileName;
	dst.m_header			= src.m_header;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataEdit::ChangeFreq
// [機能]	周波数を線形補間で変換する。開始時刻は変えない
// [引数]	data		: 対象のデータ
//			fFreqHz		: 変換後の周波数 [Hz]
//			pProgress	: 進み具合の通知先、nullptr なら通知しない
// [戻値]	Ok 以外は data を変えない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsEditResult CHsDataEdit::ChangeFreq(CHsDataMF& data, float fFreqHz, IHsProgress* pProgress)
{
	if (data.IsSparse())
	{
		return RunDense(data, pProgress, [&](CHsDataMF& dense) { return ChangeFreq(dense, fFreqHz, pProgress); });
	}
	if (data.IsGrouped())
	{
		return RunExpanded(data, pProgress, [&](CHsDataMF& flat) { return ChangeFreq(flat, fFreqHz, pProgress); });
	}
	// 条件チェック=================================================================================
	if (data.m_nAbsSteps <= 0 || data.GetChannels() <= 0)
	{
		return EHsEditResult::NoData;
	}
	const float	fOldFreq	= data.GetSmpRateHz();
	if (!(fFreqHz > 0.0f) || !std::isfinite(fFreqHz) || !(fOldFreq > 0.0f))
	{
		return EHsEditResult::BadArgument;
	}
	// 変換後のステップ数と周波数===================================================================
	// 旧版と丸めを合わせる。比は float、途中の計算は double
	const float		fRatio	= fOldFreq / fFreqHz;
	const double	dSteps	= static_cast<double>(static_cast<float>(data.m_nAbsSteps)) / static_cast<double>(fRatio);
	if (!(dSteps < static_cast<double>(HS_EDIT_MAX_STEPS) + 1.0))
	{
		return EHsEditResult::TooLarge;
	}
	const int64_t	nSteps		= static_cast<int64_t>(dSteps);
	const int64_t	nStepSize	= data.m_dwStepSize;
	const float		fSmpRate	= static_cast<float>(static_cast<double>(data.m_fSmpRate) / static_cast<double>(fRatio));
	if (nSteps <= 0 || !(fSmpRate > 0.0f) || !std::isfinite(fSmpRate))
	{
		return EHsEditResult::BadArgument;
	}
	if (!FitsSize(nSteps, nStepSize))
	{
		return EHsEditResult::TooLarge;
	}
	// 変換後のデータの作成=========================================================================
	try
	{
		CHsDataMF	work;
		// ヘッダーとチャンネルの設定、領域の確保---------------------------------------------------
		CopyHeader(data, work, nSteps);
		work.m_fSmpRate	= fSmpRate;
		work.m_aScale	= data.m_aScale;
		work.m_aScale.CalcOffset(work.m_fSmpRate, work.m_nSmpRateType);
		if (!work.m_abData.SetSize(nSteps * nStepSize))
		{
			return EHsEditResult::NoMemory;
		}
		const int		nChannels	= data.GetChannels();
		const int64_t	nInterval	= Interval(nSteps);
		const int64_t	nLast		= data.m_nAbsSteps - 1;
		const uint8_t*	pSrc		= data.m_abData.GetData();
		uint8_t*		pDst		= work.m_abData.GetData();
		// 全ステップの補間。行のまとまりごとに、チャンネルを順に計算する---------------------------
		constexpr int64_t	BLOCK	= 64;			// 全チャンネルを読む間、行がキャッシュに残る行数
		int64_t				anRow[BLOCK], anPos1[BLOCK], anPos2[BLOCK];		// 補間する行と、前後の元の行
		double				adRatio[BLOCK], adV1[BLOCK], adV2[BLOCK];		// 補間の割合と、前後の値
		int64_t				nEnd	= 0;
		for (int64_t nTop = 0; nTop < nSteps; nTop = nEnd)
		{
			if (nTop % nInterval == 0 && !Notify(pProgress, nTop, nSteps))
			{
				return EHsEditResult::Canceled;
			}
			// 進み具合を知らせる行で区切る
			nEnd = std::min({ nTop + BLOCK, (nTop / nInterval + 1) * nInterval, nSteps });
			int64_t	nCount	= 0;					// 補間する行の数
			for (int64_t i = nTop; i < nEnd; ++i)
			{
				// 旧版の実行ファイルと同じ丸め。元の行は double の位置で選び、補間の割合は float の位置から作る
				const double	dPos	= static_cast<double>(fRatio) * static_cast<double>(i);
				const int64_t	nPos1	= static_cast<int64_t>(std::floor(dPos));
				const int64_t	nPos2	= static_cast<int64_t>(std::ceil(dPos));
				// 元の行に重なる位置は、行をそのまま写す。元の点数に達した位置は末尾の行
				if (nPos1 == nPos2)
				{
					std::memcpy(pDst + i * nStepSize, pSrc + std::min(nPos1, nLast) * nStepSize, static_cast<size_t>(nStepSize));
					continue;
				}
				anRow[nCount]	= i;
				anPos1[nCount]	= std::min(nPos1, nLast);
				anPos2[nCount]	= std::min(nPos2, nLast);
				adRatio[nCount]	= static_cast<double>(static_cast<float>(dPos)) - static_cast<double>(static_cast<float>(nPos1));
				++nCount;
			}
			for (int j = 0; j < nChannels; ++j)
			{
				const CHsScaleData&	scale	= data.m_aScale[j];
				scale.GetValuesAt(pSrc, nStepSize, anPos1, nCount, adV1);
				scale.GetValuesAt(pSrc, nStepSize, anPos2, nCount, adV2);
				for (int64_t k = 0; k < nCount; ++k)
				{
					adV1[k] += (adV2[k] - adV1[k]) * adRatio[k];
				}
				work.m_aScale[j].SetValuesAt(pDst, nStepSize, anRow, nCount, adV1);
			}
		}
		if (!Notify(pProgress, nSteps, nSteps))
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
// [関数]	CHsDataEdit::Marge
// [機能]	nPosOrg(data)と nPosAdd(add)を重ねて、add のチャンネルを data の後ろに加える
// [引数]	data			: 対象のデータ。点数は変わらない
//			add				: 加えるデータ
//			nPosOrg			: data の重ねる位置
//			nPosAdd			: add の重ねる位置(周波数を変換した後の位置)
//			pProgress		: 進み具合の通知先、nullptr なら通知しない
//			bConvertRate	: true:周波数が違えば add の写しを変換してから使う
// [戻値]	結果と、加えた本数など。失敗では data を変えない
// [備考]	画面で変換後の波形を見せるときは、先に ChangeFreq(add, data.GetSmpRateHz()) を呼ぶ。
//			変換済みの波形は周波数が丸めで一致しないことがあるので、bConvertRate を false にすると、そのまま使う
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
HsMargeResult CHsDataEdit::Marge(CHsDataMF& data, const CHsDataMF& add, int64_t nPosOrg, int64_t nPosAdd,
	IHsProgress* pProgress, bool bConvertRate)
{
	HsMargeResult	result;
	const auto		Fail	= [&result](EHsEditResult e)
	{
		result.eResult	= e;
		result.nAdded	= 0;
		return result;
	};
	if (data.m_nAbsSteps <= 0 || data.GetChannels() <= 0 || add.m_nAbsSteps <= 0 || add.GetChannels() <= 0)
	{
		return Fail(EHsEditResult::NoData);
	}
	try
	{
		// 疎な表は、聞いてから両方を密にした写しで重ねる===========================================
		if (data.IsSparse() || add.IsSparse())
		{
			if (pProgress && !pProgress->OnExpand(data.GetRawSize() + add.GetRawSize(), data.GetDenseSize() + add.GetDenseSize()))
			{
				return Fail(EHsEditResult::Canceled);
			}
			CHsDataMF		dense		= data;
			CHsDataMF		denseAdd	= add;
			EHsLoadResult	eDense		= dense.MakeDense(-1, pProgress);
			if (eDense == EHsLoadResult::Ok)
			{
				eDense = denseAdd.MakeDense(-1, pProgress);
			}
			if (eDense != EHsLoadResult::Ok)
			{
				return Fail(FromLoadResult(eDense));
			}
			result = Marge(dense, denseAdd, nPosOrg, nPosAdd, pProgress, bConvertRate);
			if (result.eResult == EHsEditResult::Ok)
			{
				data = std::move(dense);
			}
			return result;
		}

		// 周波数の変換が要るグループは、引き伸ばしてから重ねる=====================================
		const bool	bGroups	= CHsGroupEdit::CanMarge(data, add);
		if (add.IsGrouped() && !bGroups)
		{
			CHsDataMF			flat;
			const EHsLoadResult	eExpand	= flat.AssignExpanded(add, pProgress);
			return eExpand != EHsLoadResult::Ok ? Fail(FromLoadResult(eExpand))
				: Marge(data, flat, nPosOrg, nPosAdd, pProgress, bConvertRate);
		}

		// 周波数の変換=============================================================================
		CHsDataMF			converted;
		const CHsDataMF*	pAdd	= &add;
		if (bConvertRate && data.GetSmpRateHz() != add.GetSmpRateHz())
		{
			converted	= add;
			const EHsEditResult	eResult	= ChangeFreq(converted, data.GetSmpRateHz(), pProgress);
			if (eResult != EHsEditResult::Ok)
			{
				return Fail(eResult);
			}
			pAdd					= &converted;
			result.bRateConverted	= true;
		}

		// 加えるチャンネルの選択===================================================================
		// 加えるチャンネル。接点は組ごとで、TAGを調べない
		CHsScaleDataArray	aAdd;
		CHsIntArray			anSrc;
		for (int i = 0; i < pAdd->GetChannels(); )
		{
			const CHsScaleData&	scale	= pAdd->GetChannel(i);
			const int			nCount	= scale.IsBitData() ? std::min(scale.GetBitCount(), pAdd->GetChannels() - i) : 1;
			if (!scale.IsBitData() && data.Tag2Index(scale.GetTagName()) >= 0)
			{
				++result.nSameTag;
			}
			else
			{
				for (int j = 0; j < nCount; ++j)
				{
					if (aAdd.Add(pAdd->GetChannel(i + j)) < 0 || anSrc.Add(i + j) < 0)
					{
						return Fail(EHsEditResult::NoMemory);
					}
				}
			}
			i += nCount;
		}
		if (aAdd.IsEmpty())
		{
			return Fail(EHsEditResult::NothingToDo);
		}
		if (nPosOrg < 0 || nPosOrg >= data.m_nAbsSteps || nPosAdd < 0 || nPosAdd >= pAdd->m_nAbsSteps)
		{
			return Fail(EHsEditResult::OutOfRange);
		}

		// 追加側にグループがあれば、周波数ごとの表のまま加える=====================================
		if (bGroups)
		{
			const EHsEditResult	eMarge	= CHsGroupEdit::Marge(data, add, anSrc, nPosOrg - nPosAdd, pProgress);
			result.nAdded = static_cast<int>(aAdd.GetSize());
			return eMarge == EHsEditResult::Ok ? result : Fail(eMarge);
		}

		// data の後ろにチャンネルを増やした領域の作成==============================================
		CHsDataMF			work;
		const EHsLoadResult	eLoad	= work.AssignAppended(data, aAdd, pProgress);
		if (eLoad != EHsLoadResult::Ok)
		{
			return Fail(FromLoadResult(eLoad));
		}
		work.m_nDeclaredSteps	= work.m_nAbsSteps;

		// 追加側の値を、重ねる位置に合わせて写す===================================================
		const int		nOrg		= data.GetChannels();
		const int64_t	nOffset		= nPosOrg - nPosAdd;
		const int64_t	nSteps		= work.m_nAbsSteps;
		const int64_t	nInterval	= Interval(nSteps);
		// data にグループがあれば、共通の時間軸の表に入っている
		CHsDataGroup*	pGroup		= work.IsGrouped() ? &work.m_aGroup[work.m_anGroup[nOrg]] : nullptr;
		uint8_t*		pTable		= pGroup ? pGroup->m_abData.GetData() : work.m_abData.GetData();
		const int64_t	nRowSize	= pGroup ? pGroup->m_dwStepSize : work.m_dwStepSize;
		for (int64_t y = 0; y < nSteps; ++y)
		{
			if (y % nInterval == 0 && !Notify(pProgress, y, nSteps))
			{
				return Fail(EHsEditResult::Canceled);
			}
			// 追加側にない位置は写さない
			const int64_t	nPos	= y - nOffset;
			if (nPos < 0 || nPos >= pAdd->m_nAbsSteps)
			{
				continue;
			}
			const uint8_t*	pSrc	= pAdd->m_abData.GetData() + nPos * static_cast<int64_t>(pAdd->m_dwStepSize);
			uint8_t*		pDst	= pTable + y * nRowSize;
			for (int k = 0; k < static_cast<int>(anSrc.GetSize()); )
			{
				const CHsScaleData&	src	= pAdd->GetChannel(anSrc[k]);
				std::memcpy(pDst + work.GetChannel(nOrg + k).GetOffsetInStep(), pSrc + src.GetOffsetInStep(),
					static_cast<size_t>(src.GetDataSize()));
				k += src.IsBitData() ? src.GetBitCount() : 1;
			}
		}
		// 結果の反映===============================================================================
		if (!Notify(pProgress, nSteps, nSteps))
		{
			return Fail(EHsEditResult::Canceled);
		}
		result.nAdded	= static_cast<int>(aAdd.GetSize());
		data			= std::move(work);
		return result;
	}
	catch (const std::bad_alloc&)
	{
		return Fail(EHsEditResult::NoMemory);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataEdit::CheckAppend
// [機能]	data の後ろに add を追加できるかを調べる
// [引数]	data	: 現在のデータ
//			add		: 追加するデータ
// [戻値]	違いの内容。nDiff が 0 なら追加できる
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
HsAppendCheck CHsDataEdit::CheckAppend(const CHsDataMF& data, const CHsDataMF& add)
{
	HsAppendCheck	check;
	// ファイル全体の違い---------------------------------------------------------------------------
	if (data.GetChannels() != add.GetChannels())		check.nDiff |= HS_APPEND_CHANNELS;
	if (data.GetStepSize() != add.GetStepSize())		check.nDiff |= HS_APPEND_STEP_SIZE;
	if (data.GetRateType() != add.GetRateType())		check.nDiff |= HS_APPEND_RATE_TYPE;
	if (data.GetRate() != add.GetRate())				check.nDiff |= HS_APPEND_RATE;
	if (check.nDiff != 0)
	{
		return check;
	}
	// チャンネルごとの違い。最初に違ったチャンネルで打ち切る---------------------------------------
	for (int i = 0; i < data.GetChannels(); ++i)
	{
		const CHsScaleData*	ap[2]	= { &data.GetChannel(i), &add.GetChannel(i) };
		double				adA[2], adB[2];
		// 換算の傾き A と切片 B
		for (int k = 0; k < 2; ++k)
		{
			adA[k]	= (static_cast<double>(ap[k]->GetFull()) - ap[k]->GetZero())
				/ (static_cast<double>(ap[k]->GetMax()) - ap[k]->GetMin());
			adB[k]	= ap[k]->GetZero() - adA[k] * ap[k]->GetMin();
		}
		uint32_t	nDiff	= 0;
		if (ap[0]->GetDataType() != ap[1]->GetDataType())	nDiff |= HS_APPEND_DATA_TYPE;
		if (ap[0]->GetUnit() != ap[1]->GetUnit())			nDiff |= HS_APPEND_UNIT;
		if (ap[0]->GetTagName() != ap[1]->GetTagName())		nDiff |= HS_APPEND_TAG;
		if (ap[0]->GetSlope() != ap[1]->GetSlope())			nDiff |= HS_APPEND_SLOPE;
		if (ap[0]->GetOffset() != ap[1]->GetOffset())		nDiff |= HS_APPEND_OFFSET;
		if (IsOutOfRatio(adA[0], adA[1]))					nDiff |= HS_APPEND_SCALE_A;
		if (IsOutOfRatio(adB[0], adB[1]))					nDiff |= HS_APPEND_SCALE_B;
		if (nDiff != 0)
		{
			check.nDiff		= nDiff;
			check.nChannel	= i;
			for (int k = 0; k < 2; ++k)
			{
				check.adA[k]	= adA[k];
				check.adB[k]	= adB[k];
			}
			return check;
		}
	}
	return check;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataEdit::CalcAppendGap
// [機能]	追加の前に埋めるステップ数を求める
// [引数]	data	: 現在のデータ
//			add		: 追加するデータ
// [戻値]	ステップ数。1Hz以下で開始時刻が正しいときだけ 0 より大きくなる
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int64_t CHsDataEdit::CalcAppendGap(const CHsDataMF& data, const CHsDataMF& add)
{
	// 開始時刻の取り出し---------------------------------------------------------------------------
	const float	fRate	= data.GetSmpRateHz();
	int64_t		nStart	= 0;
	if (!(fRate <= 1.0f && fRate > 0.0f) || !data.GetStartTimeSec(nStart))
	{
		return 0;
	}
	int64_t	nAdd	= 0;
	if (!add.GetStartTimeSec(nAdd))
	{
		return 0;
	}
	// 現在のデータの終了時刻から、追加データの開始時刻までの間-------------------------------------
	const double	dEnd	= static_cast<double>(nStart) + data.GetTime(HS_TMD_TIME_SEC, data.m_nAbsSteps);
	if (!(dEnd < 1.0e15))
	{
		return 0;
	}
	const double	dStepSec	= 1.0 / fRate;
	const double	dSteps		= static_cast<double>(nAdd - static_cast<int64_t>(dEnd)) / dStepSec;
	// 旧版のまま、1少ない
	return dSteps >= 2.0 ? static_cast<int64_t>(std::min(dSteps, 1.0e15)) - 1 : 0;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataEdit::WillExpandAppend
// [機能]	連結で、周波数ごとの表を引き伸ばすかを調べる
// [引数]	data	: 現在のデータ
//			add		: 追加するデータ
// [戻値]	true:引き伸ばすか密にする(グループの周波数の並びが違う、疎な表がある)
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsDataEdit::WillExpandAppend(const CHsDataMF& data, const CHsDataMF& add)
{
	return data.IsSparse() || add.IsSparse()
		|| ((data.IsGrouped() || add.IsGrouped()) && !CHsGroupEdit::CanAppend(data, add));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataEdit::Append
// [機能]	data の後ろに nGapSteps の空き(生値0)と add を連結する
// [引数]	data		: 対象のデータ
//			add			: 追加するデータ
//			nGapSteps	: 空きのステップ数。埋めないなら 0
//			pProgress	: 進み具合の通知先、nullptr なら通知しない
// [戻値]	Ok 以外は data を変えない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsEditResult CHsDataEdit::Append(CHsDataMF& data, const CHsDataMF& add, int64_t nGapSteps, IHsProgress* pProgress)
{
	// 条件チェック=================================================================================
	if (data.m_nAbsSteps <= 0 || add.m_nAbsSteps <= 0)
	{
		return EHsEditResult::NoData;
	}
	if (nGapSteps < 0)
	{
		return EHsEditResult::BadArgument;
	}
	if (CheckAppend(data, add).nDiff != 0)
	{
		return EHsEditResult::Incompatible;
	}
	const int64_t	nStepSize	= data.m_dwStepSize;
	const int64_t	nOld		= data.m_nAbsSteps;
	if (nGapSteps > HS_EDIT_MAX_STEPS || !FitsSize(nOld + nGapSteps + add.m_nAbsSteps, nStepSize))
	{
		return EHsEditResult::TooLarge;
	}
	const int64_t	nTotal	= nOld + nGapSteps + add.m_nAbsSteps;
	// 疎な表は、聞いてから密にする
	if (data.IsSparse() || add.IsSparse())
	{
		if (pProgress && !pProgress->OnExpand(data.GetRawSize() + add.GetRawSize(), data.GetDenseSize() + add.GetDenseSize()))
		{
			return EHsEditResult::Canceled;
		}
		try
		{
			CHsDataMF		dense		= data;
			CHsDataMF		denseAdd	= add;
			EHsLoadResult	eDense		= dense.MakeDense(-1, pProgress);
			if (eDense == EHsLoadResult::Ok)
			{
				eDense = denseAdd.MakeDense(-1, pProgress);
			}
			if (eDense != EHsLoadResult::Ok)
			{
				return FromLoadResult(eDense);
			}
			const EHsEditResult	eResult	= Append(dense, denseAdd, nGapSteps, pProgress);
			if (eResult == EHsEditResult::Ok)
			{
				data = std::move(dense);
			}
			return eResult;
		}
		catch (const std::bad_alloc&)
		{
			return EHsEditResult::NoMemory;
		}
	}
	// 周波数の並びが同じなら、周波数ごとの表のまま連結する。違えば、引き伸ばしてから連結する=======
	if (CHsGroupEdit::CanAppend(data, add))
	{
		return CHsGroupEdit::Append(data, &add, nGapSteps, pProgress);
	}
	if (data.IsGrouped())
	{
		return RunExpanded(data, pProgress, [&](CHsDataMF& flat) { return Append(flat, add, nGapSteps, pProgress); });
	}
	if (add.IsGrouped())
	{
		CHsDataMF			flat;
		const EHsLoadResult	eExpand	= flat.AssignExpanded(add, pProgress);
		return eExpand != EHsLoadResult::Ok ? FromLoadResult(eExpand) : Append(data, flat, nGapSteps, pProgress);
	}
	// 連結後のデータの作成=========================================================================
	try
	{
		CHsDataMF	work;
		CopyHeader(data, work, nTotal);
		work.m_aScale	= data.m_aScale;
		if (!work.m_abData.SetSize(nTotal * nStepSize))
		{
			return EHsEditResult::NoMemory;
		}
		// 現在側と追加側を、分けて写す-------------------------------------------------------------
		const int64_t	nRows		= nOld + add.m_nAbsSteps;
		const int64_t	nChunk		= Interval(nRows);
		for (int64_t i = 0; i < nRows; )
		{
			if (!Notify(pProgress, i, nRows))
			{
				return EHsEditResult::Canceled;
			}
			const bool		bOld	= i < nOld;
			const int64_t	nCount	= std::min(nChunk, (bOld ? nOld : nRows) - i);
			const uint8_t*	pSrc	= bOld ? data.m_abData.GetData() + i * nStepSize
											: add.m_abData.GetData() + (i - nOld) * nStepSize;
			std::memcpy(work.m_abData.GetData() + (bOld ? i : i + nGapSteps) * nStepSize, pSrc,
				static_cast<size_t>(nCount * nStepSize));
			i += nCount;
		}
		if (!Notify(pProgress, nRows, nRows))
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
// [関数]	CHsDataEdit::AppendBlank
// [機能]	末尾に生値 0 のステップを加える
// [引数]	data		: 対象のデータ
//			nSteps		: 加えるステップ数
//			pProgress	: 進み具合の通知先、nullptr なら通知しない
// [戻値]	Ok 以外は data を変えない。nSteps が 0 なら NothingToDo
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsEditResult CHsDataEdit::AppendBlank(CHsDataMF& data, int64_t nSteps, IHsProgress* pProgress)
{
	// 条件チェック=================================================================================
	if (data.m_nAbsSteps <= 0)
	{
		return EHsEditResult::NoData;
	}
	if (nSteps <= 0)
	{
		return nSteps == 0 ? EHsEditResult::NothingToDo : EHsEditResult::BadArgument;
	}
	const int64_t	nStepSize	= data.m_dwStepSize;
	if (nSteps > HS_EDIT_MAX_STEPS || !FitsSize(data.m_nAbsSteps + nSteps, nStepSize))
	{
		return EHsEditResult::TooLarge;
	}
	if (data.IsSparse())
	{
		return RunDense(data, pProgress, [&](CHsDataMF& dense) { return AppendBlank(dense, nSteps, pProgress); });
	}
	if (!Notify(pProgress, 0, nSteps))
	{
		return EHsEditResult::Canceled;
	}
	if (data.IsGrouped())
	{
		return CHsGroupEdit::Append(data, nullptr, nSteps, pProgress);
	}
	// 領域の追加===================================================================================
	// 失敗や中止では内容は変わらない。大きな指定でも進捗の表示と中止ができるように、分けて増やす
	const int64_t	nOldSize	= data.m_abData.GetSize();
	if (!data.m_abData.Reserve((data.m_nAbsSteps + nSteps) * nStepSize))
	{
		return EHsEditResult::NoMemory;
	}
	const int64_t	nChunk	= std::max<int64_t>(1, BLANK_CHUNK_BYTES / std::max<int64_t>(1, nStepSize));
	for (int64_t i = 0; i < nSteps; )
	{
		i = std::min(nSteps, i + nChunk);
		const bool	bOk	= data.m_abData.SetSize((data.m_nAbsSteps + i) * nStepSize);
		if (!bOk || !Notify(pProgress, i, nSteps))
		{
			data.m_abData.SetSize(nOldSize);
			data.m_abData.FreeExtra();
			return bOk ? EHsEditResult::Canceled : EHsEditResult::NoMemory;
		}
	}
	data.m_nAbsSteps		+= nSteps;
	data.m_nDeclaredSteps	= data.m_nAbsSteps;
	return EHsEditResult::Ok;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataEdit::InsertChannels
// [機能]	nAfter 番のチャンネルの後に、nType のチャンネルを nCount 本挿入する
// [引数]	data		: 対象のデータ
//			nAfter		: 挿入する位置の前のチャンネル番号。-1 は先頭、チャンネル数-1 以上は最後
//			nType		: 型。U16, S16, U32, S32, R32, R64, TIME, TIME2
//			nCount		: 本数。1～HS_EDIT_MAX_INSERT
//			pProgress	: 進み具合の通知先、nullptr なら通知しない
// [戻値]	Ok 以外は data を変えない
// [備考]	TAG は Add1～
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsEditResult CHsDataEdit::InsertChannels(CHsDataMF& data, int nAfter, int nType, int nCount, IHsProgress* pProgress)
{
	const int	nChannels	= data.GetChannels();
	// 条件チェック=================================================================================
	if (data.m_nAbsSteps <= 0 || nChannels <= 0)
	{
		return EHsEditResult::NoData;
	}
	switch (nType)
	{
	case HS_TMD_TYPE_U16:	case HS_TMD_TYPE_S16:	case HS_TMD_TYPE_U32:	case HS_TMD_TYPE_S32:
	case HS_TMD_TYPE_R32:	case HS_TMD_TYPE_R64:	case HS_TMD_TYPE_TIME:	case HS_TMD_TYPE_TIME2:
		break;
	default:
		return EHsEditResult::BadArgument;
	}
	if (nCount < 1 || nCount > HS_EDIT_MAX_INSERT || nChannels > INT32_MAX - nCount)
	{
		return EHsEditResult::BadArgument;
	}
	const int	nNext	= InsertPos(nAfter, nChannels);
	// 接点の組の途中なら、前後で同じ語を共有している
	if (nNext > 0 && nNext < nChannels && data.GetChannel(nNext).IsBitData() && data.GetChannel(nNext).GetOffsetInData() != 0)
	{
		return EHsEditResult::SplitBitGroup;
	}
	// 挿入するチャンネルを含む設定の作成===========================================================
	try
	{
		HSS_TMD_DATAINFO	info	= {};
		info.cDataType	= static_cast<int8_t>(nType);
		info.fSlope		= 1.0f;
		info.fMax		= 100.0f;
		info.fFull		= 100.0f;
		info.cDigit		= -1;
		CHsScaleData	add(info, false);

		CHsDataMF	work;
		CopyHeader(data, work, data.m_nAbsSteps);
		// 元のチャンネルの間に、新しいチャンネルを入れる-------------------------------------------
		for (int i = 0; i <= nChannels; ++i)
		{
			if (i == nNext)
			{
				for (int k = 0; k < nCount; ++k)
				{
					CHsString	strTag;
					strTag.Format("Add%d", k + 1);
					add.SetTagName(strTag);
					if (work.m_aScale.Add(add) < 0)
					{
						return EHsEditResult::NoMemory;
					}
				}
			}
			if (i < nChannels && work.m_aScale.Add(data.GetChannel(i)) < 0)
			{
				return EHsEditResult::NoMemory;
			}
		}

		if (data.IsGrouped())
		{
			return CHsGroupEdit::InsertChannels(data, work.m_aScale, nNext, nCount, pProgress);
		}

		// 1ステップの大きさと、各チャンネルの位置==================================================
		// 今のチャンネルが使っている大きさ。後ろの余りは引き継がない
		CHsScaleDataArray	aOld	= data.m_aScale;
		int64_t				nUsed	= 0;
		int64_t				nNew	= 0;
		if (!aOld.MakeOffsetTable(nUsed) || !work.m_aScale.MakeOffsetTable(nNew))
		{
			return EHsEditResult::BadArgument;
		}
		if (nNew > static_cast<int64_t>(UINT32_MAX) || !FitsSize(data.m_nAbsSteps, nNew))
		{
			return EHsEditResult::TooLarge;
		}
		work.m_aScale.CalcOffset(work.m_fSmpRate, work.m_nSmpRateType);
		work.m_dwStepSize = static_cast<uint32_t>(nNew);
		if (!work.m_abData.SetSize(data.m_nAbsSteps * nNew))
		{
			return EHsEditResult::NoMemory;
		}
		// 全ステップの写し。挿入した欄は 0 のまま==================================================
		const int64_t	nPre		= nNext < nChannels ? static_cast<int64_t>(data.GetChannel(nNext).GetOffsetInStep()) : nUsed;
		const int64_t	nPost		= nUsed - nPre;
		const int64_t	nAdded		= nNew - nUsed;
		const int64_t	nOld		= data.m_dwStepSize;
		const int64_t	nInterval	= Interval(data.m_nAbsSteps);
		for (int64_t i = 0; i < data.m_nAbsSteps; ++i)
		{
			if (i % nInterval == 0 && !Notify(pProgress, i, data.m_nAbsSteps))
			{
				return EHsEditResult::Canceled;
			}
			const uint8_t*	pSrc	= data.m_abData.GetData() + i * nOld;
			uint8_t*		pDst	= work.m_abData.GetData() + i * nNew;
			std::memcpy(pDst, pSrc, static_cast<size_t>(nPre));
			std::memcpy(pDst + nPre + nAdded, pSrc + nPre, static_cast<size_t>(nPost));
		}
		if (!Notify(pProgress, data.m_nAbsSteps, data.m_nAbsSteps))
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
// [関数]	CHsDataEdit::ChangeToReal
// [機能]	整数のチャンネルを、値を変えずに実数のチャンネルにする
// [引数]	data		: 対象のデータ
//			anChannel	: チャンネルの番号の並び。整数でないものは変えない
//			pProgress	: 進み具合の通知先、nullptr なら通知しない
// [戻値]	Ok、BadArgument、TooLarge、NoMemory、Canceled。Ok 以外は data を変えない
// [備考]	周波数ごとの表を持つデータでは、変えるチャンネルのある表だけを作り直す
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsEditResult CHsDataEdit::ChangeToReal(CHsDataMF& data, const CHsIntArray& anChannel, IHsProgress* pProgress)
{
	// 元の行の続いた範囲を、新しい行のどこに写すか
	struct Run
	{
		uint32_t	dwFrom	= 0;		// 元の行の中の位置
		uint32_t	dwTo	= 0;		// 新しい行の中の位置
		uint32_t	dwSize	= 0;		// 大きさ [byte]
	};
	const int	nChannels	= data.GetChannels();
	const int	nTables		= std::max(1, data.GetGroupCount());
	try
	{
		// 変えるチャンネルのある疎な表は、聞いてから密にする=======================================
		CHsIntArray	anSparse;
		for (int64_t i = 0; data.IsSparse() && i < anChannel.GetSize(); ++i)
		{
			const int	nCh	= anChannel[i];
			if (nCh >= 0 && nCh < nChannels && data.m_aScale[nCh].IsInteger()
				&& data.m_aGroup[data.m_anGroup[nCh]].IsSparse() && anSparse.Add(nCh) < 0)
			{
				return EHsEditResult::NoMemory;
			}
		}
		if (!anSparse.IsEmpty())
		{
			CHsDataMF			dense	= data;
			const EHsLoadResult	eDense	= dense.AskMakeDense(anSparse, pProgress);
			if (eDense != EHsLoadResult::Ok)
			{
				return FromLoadResult(eDense);
			}
			const EHsEditResult	eResult	= ChangeToReal(dense, anChannel, pProgress);
			if (eResult == EHsEditResult::Ok)
			{
				data = std::move(dense);
			}
			return eResult;
		}
		// チャンネルの設定と、新しい行の中の位置===================================================
		CHsScaleDataArray	aScale	= data.m_aScale;
		CHsIntArray			anTable;
		CHsIntArray			anChange;		// 表ごとの、変えるチャンネルの数
		CHsDWordArray		adwStep;
		if (!anTable.SetSize(nChannels) || !anChange.SetSize(nTables))
		{
			return EHsEditResult::NoMemory;
		}
		for (int i = 0; i < nChannels; ++i)
		{
			anTable[i] = data.GetChannelGroup(i);
		}
		bool	bChange	= false;
		for (int64_t i = 0; i < anChannel.GetSize(); ++i)
		{
			const int	nCh	= anChannel[i];
			if (nCh < 0 || nCh >= nChannels)
			{
				return EHsEditResult::BadArgument;
			}
			if (aScale[nCh].IsInteger())
			{
				aScale[nCh].ChangeToReal();
				++anChange[anTable[nCh]];
				bChange = true;
			}
		}
		if (!bChange)
		{
			return EHsEditResult::Ok;
		}
		if (!CHsDataMF::MakeGroupOffsets(aScale, anTable, nTables, adwStep))
		{
			return EHsEditResult::TooLarge;
		}
		// 表を作り直す=============================================================================
		CHsArray<CHsByteArray>	aTable;
		if (!aTable.SetSize(nTables))
		{
			return EHsEditResult::NoMemory;
		}
		for (int t = 0; t < nTables; ++t)
		{
			// 変えるチャンネルのない表は、そのまま使う(普通の表では起きない)
			if (anChange[t] == 0)
			{
				for (int i = 0; i < nChannels; ++i)
				{
					if (anTable[i] == t)
					{
						aScale[i].SetOffsetInStep(data.m_aScale[i].GetOffsetInStep());
					}
				}
				adwStep[t] = data.m_aGroup[t].m_dwStepSize;
				continue;
			}
			const CHsDataGroup*	pGroup	= data.IsGrouped() ? &data.m_aGroup[t] : nullptr;
			const uint8_t*		pFrom	= pGroup ? pGroup->m_abData.GetData() : data.TableTop();
			const int64_t		nRows	= pGroup ? pGroup->m_nRows : data.m_nAbsSteps;
			const int64_t		nOld	= pGroup ? pGroup->m_dwStepSize : data.m_dwStepSize;
			const int64_t		nNew	= adwStep[t];
			if (!FitsSize(nRows, nNew))
			{
				return EHsEditResult::TooLarge;
			}
			// 写す範囲と、変えるチャンネル---------------------------------------------------------
			CHsArray<Run>	aRun;
			CHsIntArray		anReal;
			for (int i = 0; i < nChannels; i += std::max(1, aScale[i].GetBitCount()))
			{
				if (anTable[i] != t)
				{
					continue;
				}
				const CHsScaleData&	src	= data.m_aScale[i];
				if (src.GetDataType() != aScale[i].GetDataType())
				{
					if (anReal.Add(i) < 0)
					{
						return EHsEditResult::NoMemory;
					}
					continue;
				}
				const Run	run		= { src.GetOffsetInStep(), aScale[i].GetOffsetInStep(), static_cast<uint32_t>(src.GetDataSize()) };
				Run*		pLast	= aRun.IsEmpty() ? nullptr : &aRun[aRun.GetSize() - 1];
				if (pLast && pLast->dwFrom + pLast->dwSize == run.dwFrom && pLast->dwTo + pLast->dwSize == run.dwTo)
				{
					pLast->dwSize += run.dwSize;
				}
				else if (aRun.Add(run) < 0)
				{
					return EHsEditResult::NoMemory;
				}
			}
			// 全部の行を写す-----------------------------------------------------------------------
			if (!aTable[t].SetSize(nRows * nNew))
			{
				return EHsEditResult::NoMemory;
			}
			const int64_t	nInterval	= Interval(nRows);
			for (int64_t y = 0; y < nRows; ++y)
			{
				if (y % nInterval == 0 && !Notify(pProgress, y, nRows))
				{
					return EHsEditResult::Canceled;
				}
				const uint8_t*	pSrc	= pFrom + y * nOld;
				uint8_t*		pDst	= aTable[t].GetData() + y * nNew;
				for (int64_t i = 0; i < aRun.GetSize(); ++i)
				{
					std::memcpy(pDst + aRun[i].dwTo, pSrc + aRun[i].dwFrom, aRun[i].dwSize);
				}
				for (int64_t i = 0; i < anReal.GetSize(); ++i)
				{
					aScale[anReal[i]].SetValue(pDst, data.m_aScale[anReal[i]].GetValue(pSrc));
				}
			}
		}
		// 結果の反映===============================================================================
		int64_t	nTotal	= 0;
		for (int t = 0; t < nTables; ++t)
		{
			nTotal += adwStep[t];
		}
		if (nTotal > static_cast<int64_t>(UINT32_MAX))
		{
			return EHsEditResult::TooLarge;
		}
		for (int t = 0; t < nTables; ++t)
		{
			if (anChange[t] > 0 && data.IsGrouped())
			{
				data.m_aGroup[t].m_abData		= std::move(aTable[t]);
				data.m_aGroup[t].m_dwStepSize	= adwStep[t];
			}
			else if (anChange[t] > 0)
			{
				data.m_abData	= std::move(aTable[t]);
				data.m_pView	= nullptr;
			}
		}
		data.m_aScale		= std::move(aScale);
		data.m_dwStepSize	= static_cast<uint32_t>(nTotal);
		return EHsEditResult::Ok;
	}
	catch (const std::bad_alloc&)
	{
		return EHsEditResult::NoMemory;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataEdit::InsertPos
// [機能]	挿入する最初のチャンネルの番号を求める
// [引数]	nAfter		: 挿入する位置の前のチャンネル番号
//			nChannels	: 挿入前の本数
// [戻値]	番号。0～nChannels
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CHsDataEdit::InsertPos(int nAfter, int nChannels)
{
	return std::clamp(nAfter, -1, nChannels - 1) + 1;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataEdit::CheckDeleteRange
// [機能]	範囲の削除ができる指定かを調べる
// [引数]	data	: 対象のデータ
//			nStart	: 削除する最初の位置
//			nEnd	: 削除する最後の位置(この位置も除く)
// [戻値]	Ok、全点が除かれる指定は AllRemoved、合わなければ OutOfRange
// [備考]	条件は旧版の「表示範囲を削除」と同じ
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsEditResult CHsDataEdit::CheckDeleteRange(const CHsDataMF& data, int64_t nStart, int64_t nEnd)
{
	const int64_t	nSteps	= data.GetSteps();
	if (data.m_nAbsSteps <= 0 || nStart < 0 || nStart >= nEnd || nEnd > nSteps || nEnd >= data.m_nAbsSteps)
	{
		return EHsEditResult::OutOfRange;
	}
	return nEnd - nStart + 1 >= nSteps ? EHsEditResult::AllRemoved : EHsEditResult::Ok;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataEdit::DeleteRange
// [機能]	nStart から nEnd まで(両端を含む)の行を除く
// [引数]	data		: 対象のデータ
//			nStart		: 削除する最初の位置
//			nEnd		: 削除する最後の位置
//			pProgress	: 進み具合の通知先、nullptr なら通知しない
//			bDelay		: true:遅れの補正をする
// [戻値]	Ok 以外は data を変えない
// [備考]	補正するときは、画面の区間が除かれるように、遅れのあるチャンネルは遅れのステップ数だけずれた行を除く。
//			補正しないときは行ごと除く
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsEditResult CHsDataEdit::DeleteRange(CHsDataMF& data, int64_t nStart, int64_t nEnd, IHsProgress* pProgress,
	bool bDelay)
{
	// 条件チェック=================================================================================
	if (data.m_nAbsSteps <= 0)
	{
		return EHsEditResult::NoData;
	}
	const EHsEditResult	eCheck	= CheckDeleteRange(data, nStart, nEnd);
	if (eCheck != EHsEditResult::Ok)
	{
		return eCheck;
	}
	if (data.IsSparse())
	{
		return RunDense(data, pProgress,
			[&](CHsDataMF& dense) { return DeleteRange(dense, nStart, nEnd, pProgress, bDelay); });
	}
	if (data.IsGrouped())
	{
		return CHsGroupEdit::DeleteRange(data, nStart, nEnd, pProgress, bDelay);
	}
	const int64_t	nStepSize	= data.m_dwStepSize;
	const int64_t	nRemove		= nEnd - nStart + 1;
	const int64_t	nNew		= data.m_nAbsSteps - nRemove;
	// 削除後のデータの作成=========================================================================
	try
	{
		CHsDataMF	work;
		CopyHeader(data, work, nNew);
		work.m_aScale	= data.m_aScale;
		if (!work.m_abData.SetSize(nNew * nStepSize))
		{
			return EHsEditResult::NoMemory;
		}
		// 範囲の前と後ろを、行ごと写す-------------------------------------------------------------
		const int64_t	nChunk	= Interval(nNew);
		for (int64_t i = 0; i < nNew; )
		{
			if (!Notify(pProgress, i, nNew))
			{
				return EHsEditResult::Canceled;
			}
			const bool		bFront	= i < nStart;
			const int64_t	nCount	= std::min(nChunk, (bFront ? nStart : nNew) - i);
			const int64_t	nSrc	= bFront ? i : i + nRemove;
			std::memcpy(work.m_abData.GetData() + i * nStepSize, data.m_abData.GetData() + nSrc * nStepSize,
				static_cast<size_t>(nCount * nStepSize));
			i += nCount;
		}
		// 遅れのあるチャンネルの写し直し===========================================================
		// 遅れ off のチャンネルは、行 nStart + off より前を残し、以後は nRemove 行後ろから取る。
		// 上の行ごとの写しと違う行だけを、そのチャンネルの欄(接点は1bit)について写し直す
		for (int ch = 0; bDelay && ch < data.GetChannels(); ++ch)
		{
			const CHsScaleData&	scale	= data.m_aScale[ch];
			const int64_t		nCut	= std::clamp<int64_t>(nStart + data.m_aScale.GetOffset(ch), 0, nNew);
			const int64_t		nFrom	= std::min(nStart, nCut);
			const int64_t		nTo		= std::max(nStart, nCut);
			for (int64_t r = nFrom; r < nTo; ++r)
			{
				if ((r - nFrom) % nChunk == 0 && !Notify(pProgress, nNew, nNew))
				{
					return EHsEditResult::Canceled;
				}
				const uint8_t*	pSrc	= data.m_abData.GetData() + (r < nCut ? r : r + nRemove) * nStepSize;
				uint8_t*		pDst	= work.m_abData.GetData() + r * nStepSize;
				if (scale.IsBitData())
				{
					scale.SetBit(pDst, scale.GetBit(pSrc));
				}
				else
				{
					std::memcpy(pDst + scale.GetOffsetInStep(), pSrc + scale.GetOffsetInStep(),
						static_cast<size_t>(scale.GetDataSize()));
				}
			}
		}
		// 結果の反映===============================================================================
		if (!Notify(pProgress, nNew, nNew))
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
// [関数]	CHsDataEdit::RemoveNoData
// [機能]	nCh の値(遅れの補正なし)が dThreshold 以下の行を除く
// [引数]	data		: 対象のデータ
//			nCh			: 判定するチャンネル番号
//			dThreshold	: この値以下の行を除く
//			pnRemoved	: 除いた行数を返す。nullptr なら返さない
//			pProgress	: 進み具合の通知先、nullptr なら通知しない
//			panLine		: 読み取り線の位置(データ番号)。成功したときだけ、除いた後の位置にする。nullptr なら何もしない
// [戻値]	Ok 以外は data を変えない。全点が除かれるときは AllRemoved
// [備考]	除いた行にある線は一覧から消し、残りの並びは保つ
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsEditResult CHsDataEdit::RemoveNoData(CHsDataMF& data, int nCh, double dThreshold, int64_t* pnRemoved,
	IHsProgress* pProgress, CHsInt64Array* panLine)
{
	// 条件チェック=================================================================================
	if (pnRemoved)
	{
		*pnRemoved = 0;
	}
	if (data.m_nAbsSteps <= 0)
	{
		return EHsEditResult::NoData;
	}
	if (nCh < 0 || nCh >= data.GetChannels())
	{
		return EHsEditResult::BadArgument;
	}
	if (data.IsSparse())
	{
		return RunDense(data, pProgress, [&](CHsDataMF& dense)
			{ return RemoveNoData(dense, nCh, dThreshold, pnRemoved, pProgress, panLine); });
	}
	// 読み取り線の位置の準備=======================================================================
	const int64_t	nSteps		= data.m_nAbsSteps;
	const int64_t	nStepSize	= data.m_dwStepSize;
	const int64_t	nInterval	= Interval(nSteps);
	const auto		IsKept		= [&](int64_t i) { return data.GetData(nCh, i, false) > dThreshold; };
	// 線の位置は昇順の写しを作り、行を数えながら新しい位置を求める。-1 は除く行
	const int64_t	nLines	= panLine ? panLine->GetSize() : 0;
	CHsInt64Array	anSorted, anNew;
	if (!anSorted.SetSize(nLines) || !anNew.SetSize(nLines))
	{
		return EHsEditResult::NoMemory;
	}
	for (int64_t i = 0; i < nLines; ++i)
	{
		anSorted[i] = (*panLine)[i];
	}
	anSorted.QuickSort();
	// 負の位置の線は、そのままにする
	int64_t	nNext	= 0;
	while (nNext < nLines && anSorted[nNext] < 0)
	{
		anNew[nNext] = anSorted[nNext];
		++nNext;
	}
	// 残る行数と、線の新しい位置===================================================================
	// 1回目で残る行数を数え、2回目で写す
	int64_t	nKept	= 0;
	for (int64_t i = 0; i < nSteps; ++i)
	{
		if (i % nInterval == 0 && !Notify(pProgress, i, nSteps * 2))
		{
			return EHsEditResult::Canceled;
		}
		const bool	bKept	= IsKept(i);
		for (; nNext < nLines && anSorted[nNext] == i; ++nNext)
		{
			anNew[nNext] = bKept ? nKept : -1;
		}
		nKept += bKept;
	}
	// データより後ろの線は、除いた行数だけ前へ
	for (; nNext < nLines; ++nNext)
	{
		anNew[nNext] = anSorted[nNext] - (nSteps - nKept);
	}
	if (nKept == 0)
	{
		return EHsEditResult::AllRemoved;
	}
	// 残る行の写し=================================================================================
	try
	{
		CHsDataMF	work;
		// グループがあれば、残る位置の一覧から周波数ごとに写す-------------------------------------
		if (data.IsGrouped())
		{
			CHsByteArray	abKept;
			if (!abKept.SetSize(nSteps))
			{
				return EHsEditResult::NoMemory;
			}
			for (int64_t i = 0; i < nSteps; ++i)
			{
				abKept[i] = IsKept(i);
			}
			const EHsEditResult	eKeep	= CHsGroupEdit::KeepSteps(data, work, abKept, nKept, pProgress);
			if (eKeep != EHsEditResult::Ok)
			{
				return eKeep;
			}
		}
		else
		{
			CopyHeader(data, work, nKept);
			work.m_aScale	= data.m_aScale;
			if (!work.m_abData.SetSize(nKept * nStepSize))
			{
				return EHsEditResult::NoMemory;
			}
		}
		int64_t	nPos	= 0;
		for (int64_t i = 0; i < nSteps && !data.IsGrouped(); ++i)
		{
			if (i % nInterval == 0 && !Notify(pProgress, nSteps + i, nSteps * 2))
			{
				return EHsEditResult::Canceled;
			}
			if (IsKept(i))
			{
				std::memcpy(work.m_abData.GetData() + nPos * nStepSize, data.m_abData.GetData() + i * nStepSize,
					static_cast<size_t>(nStepSize));
				++nPos;
			}
		}
		if (!Notify(pProgress, nSteps * 2, nSteps * 2))
		{
			return EHsEditResult::Canceled;
		}
		// 結果の反映===============================================================================
		data = std::move(work);
		if (pnRemoved)
		{
			*pnRemoved = nSteps - nKept;
		}
		// 読み取り線の位置を、元の並びの順に置き換える---------------------------------------------
		if (panLine)
		{
			int64_t	nLeft	= 0;
			for (int64_t i = 0; i < nLines; ++i)
			{
				const int64_t	nPos	= (*panLine)[i];
				const int64_t	n		= std::lower_bound(anSorted.GetData(), anSorted.GetData() + nLines, nPos)
					- anSorted.GetData();
				// 負の位置の線は元の値のまま残すので、-1 が「除く」なのは0以上の位置だけ
				if (anNew[n] != -1 || nPos < 0)
				{
					(*panLine)[nLeft++] = anNew[n];
				}
			}
			panLine->SetSize(nLeft);
		}
		return EHsEditResult::Ok;
	}
	catch (const std::bad_alloc&)
	{
		return EHsEditResult::NoMemory;
	}
}
