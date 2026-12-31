//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ取込み）
//	ファイル名	:	HsMseedClip.cpp
//	目的		:	miniSEED の読込時の、振り切れの検出
//	作成		:	2026/12/31	渡辺　裕朗
//	アルゴリズム:	振り切れは、記録値の絶対値が上限以上の点と、チャンネルの最大値か最小値が何点も続く所の点。
//					後の条件は、最大値と最小値が決まってからでないと分からないので、復号の時はレコードごとに
//					「調べる必要があるか」だけを見て、印のあるレコードを持つチャンネルだけを、もう一度復号して
//					調べる。重なりと途切れは、読込時の計算と同じ並び(BuildRuns)で扱い、途切れ、欠測、整数でない
//					記録をまたぐ並びは続いているとみなさない。
//					24bit より広く記録できる記録計もあるので、最大の絶対値が上限の 1.125倍を超えるチャンネルは、
//					上限以上の値を全部は数えず、上限ちょうどの値が Run 点以上あるときに、その点だけを数える。
//					(24bit の記録計の頭打ちは、間引きのフィルターで上限の前後に揺れても、超える量は1割ほど)
//					大きな揺れが上限を少し超えただけの波を除くため、上限の近くの点が、すぐ下の同じ幅の所より
//					ずっと多いことも確かめる(滑らかな波なら、どちらも同じくらいになる)
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "import/HsMseedClip.h"

#include <algorithm>
#include <cmath>

#include "lib/base/HsParallel.h"

namespace
{
	using namespace HsMseed;

	constexpr double	OVER_RATIO	= 1.125;		// 上限をこの倍より超える値があれば、記録計はもっと広い
	constexpr double	BAND_RATIO	= 0.001;		// 上限の近くとみなす幅の、上限に対する割合
	constexpr int64_t	BAND_GAIN	= 3;			// 上限の近くの点が、すぐ下の点のこの倍以上なら頭打ち

	// 整数の符号化なら true
	bool IsInteger(const Record& rec)
	{
		return rec.nEncoding == ENC_INT16 || rec.nEncoding == ENC_INT32 || rec.nEncoding == ENC_STEIM1
			|| rec.nEncoding == ENC_STEIM2;
	}

	// 欠測の値でなければ true
	bool IsData(double d)
	{
		return d > static_cast<double>(LIMIT_S32);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ForEachSample
	// [機能]	チャンネルの元の点を順に渡す
	// [引数]	src		: 元の点を読むのに使うもの
	//			runs	: 並び
	//			pRecord	: 作業域(SAMPLES_MAX 個)
	//			point	: void(double d, const Record& rec, int64_t nIndex)。nIndex はレコードの中の番号
	//			cut		: void()。続きが切れる所(並びの終わり、欠測、整数でないか壊れた記録)
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	template <class POINT, class CUT>
	void ForEachSample(const SourceData& src, const Runs& runs, double* pRecord, POINT&& point, CUT&& cut)
	{
		for (int64_t r = 0; r < runs.aRun.GetSize(); ++r)
		{
			const Run&	run	= runs.aRun[r];
			for (int64_t p = run.nPiece; p < run.nPiece + run.nPieces; ++p)
			{
				const Piece&	piece	= runs.aPiece[p];
				const Record&	rec		= src.pScan->aRec[piece.nRec];
				if (!IsInteger(rec) || !Decode(rec, src.pFile + rec.nData, pRecord))
				{
					cut();
					continue;
				}
				for (int64_t i = piece.nFirst; i < piece.nFirst + piece.nCount; ++i)
				{
					if (IsData(pRecord[i]))
					{
						point(pRecord[i], rec, i);
					}
					else
					{
						cut();
					}
				}
			}
			cut();
		}
	}
}

namespace HsMseed
{
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	MakeClipHint
// [機能]	レコードに振り切れの点がありうるかを調べる
// [引数]	set		: 条件
//			rec		: レコード
//			pValue	: 復号した値
//			hint	: 出力先
// [戻値]	なし
// [備考]	続く値の条件は、レコードの最大値か最小値が、中で2点続くか、端にある場合に合いうる(端はレコードを
//			またいで続くことがある)。その値がチャンネルの最大値か最小値かは、復号を終えてから調べる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void MakeClipHint(const MetaSettings& set, const Record& rec, const double* pValue, ClipHint& hint)
{
	const int	n	= rec.nSamples;
	if (!IsInteger(rec) || n <= 0)
	{
		return;
	}
	double	dHi	= -DBL_MAX;
	double	dLo	= DBL_MAX;
	for (int i = 0; i < n; ++i)
	{
		const double	d	= pValue[i];
		dHi = d > dHi && IsData(d) ? d : dHi;
		dLo = d < dLo && IsData(d) ? d : dLo;
	}
	hint.bOver	= dHi >= set.dClipLimit || (dLo <= -set.dClipLimit && dLo < DBL_MAX);
	const bool	bHi	= dHi > -DBL_MAX && std::fabs(dHi) >= set.dClipRunMin;
	const bool	bLo	= dLo < DBL_MAX && std::fabs(dLo) >= set.dClipRunMin;
	if (!bHi && !bLo)
	{
		return;
	}
	const auto	Found	= [&](double d)
	{
		if (bHi && d == dHi)
		{
			hint.dFlatHi	= d;
		}
		if (bLo && d == dLo)
		{
			hint.dFlatLo	= d;
		}
	};
	if (set.nClipRun < 2)
	{
		Found(dHi);
		Found(dLo);
		return;
	}
	Found(pValue[0]);
	Found(pValue[n - 1]);
	for (int i = 1; i < n; ++i)
	{
		if (pValue[i] == pValue[i - 1])
		{
			Found(pValue[i]);
		}
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	DetectClip
// [機能]	振り切れた点の数と最初の時刻を求める
// [引数]	set			: 条件
//			src			: 元の点を読むのに使うもの
//			aCh			: チャンネル
//			aHint		: レコードごとの手がかり
//			nThreads	: スレッド数
//			aClip		: チャンネルごとの出力先
// [戻値]	true:成功、false:メモリ不足
// [備考]	最大値と最小値が同じチャンネル(動きがない)は、続く値の条件を調べない。両方の条件に合う点は
//			1回だけ数える。結果はスレッド数で変わらない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool DetectClip(const MetaSettings& set, const SourceData& src, const CHsArray<Channel>& aCh,
	const CHsArray<ClipHint>& aHint, int nThreads, CHsArray<ClipInfo>& aClip)
{
	if (!aClip.SetSize(aCh.GetSize()))
	{
		return false;
	}
	CHsInt64Array	anCh;		// 調べるチャンネル
	for (int64_t c = 0; c < aCh.GetSize(); ++c)
	{
		const Channel&	ch	= aCh[c];
		for (int64_t i = 0; i < ch.nCount; ++i)
		{
			const ClipHint&	hint	= aHint[(*src.panOrder)[ch.nFirst + i]];
			if (hint.bOver || (ch.dMax > ch.dMin && (hint.dFlatHi == ch.dMax || hint.dFlatLo == ch.dMin)))
			{
				if (anCh.Add(c) < 0)
				{
					return false;
				}
				break;
			}
		}
	}
	ClipInfo* const	pClip	= aClip.GetData();
	return HsParallelInvoke(anCh.GetSize(), nThreads, [&](int64_t k, int)
	{
		const int64_t		c	= anCh[k];
		Runs				runs;
		CHsArray<double>	aRecord;
		if (!BuildRuns(src, aCh[c], runs) || !aRecord.SetSize(SAMPLES_MAX))
		{
			return false;
		}
		// 最大値と最小値---------------------------------------------------------------------------
		double	dHi	= -DBL_MAX;
		double	dLo	= DBL_MAX;
		ForEachSample(src, runs, aRecord.GetData(), [&](double d, const Record&, int64_t)
		{
			dHi = std::max(dHi, d);
			dLo = std::min(dLo, d);
		}, [] {});
		// 上限ちょうどの値(正の側と、2の補数の負の側)
		const auto	Exact	= [&](double d)
		{
			return std::fabs(d) == set.dClipLimit || d == -(set.dClipLimit + 1.0);
		};
		const double	dTop	= std::max(std::fabs(dHi), std::fabs(dLo));
		const bool		bWide	= dTop > set.dClipLimit * OVER_RATIO;
		int64_t			nExact	= 0;
		// 上限の近くと、すぐ下の同じ幅の所の点の数。上限で止まっている(超えない)チャンネルは調べない
		bool			bLimit	= dTop >= set.dClipLimit;
		if (bLimit && !Exact(dTop) && !Exact(-dTop))
		{
			const double	dBand	= set.dClipLimit * BAND_RATIO;
			int64_t			nNear	= 0;
			int64_t			nBelow	= 0;
			ForEachSample(src, runs, aRecord.GetData(), [&](double d, const Record&, int64_t)
			{
				const double	dOver	= std::fabs(d) - set.dClipLimit;
				nExact	+= Exact(d);
				nNear	+= std::fabs(dOver) < dBand;
				nBelow	+= dOver <= -dBand && dOver > -3.0 * dBand;
			}, [] {});
			bLimit = nNear >= set.nClipRun && nNear >= BAND_GAIN * nBelow;
		}
		// 上限の条件で数える値なら true
		const auto	IsOver	= [&](double d)
		{
			return bLimit && std::fabs(d) >= set.dClipLimit && (!bWide || (Exact(d) && nExact >= set.nClipRun));
		};
		// 数える-----------------------------------------------------------------------------------
		ClipInfo&	info	= pClip[c];
		double		dRun	= 0.0;		// 続いている値
		int64_t		nRun	= 0;		// その点数
		int64_t		nRunUs	= 0;		// その最初の時刻
		const auto	Add		= [&](int64_t nPoints, int64_t nUs)
		{
			info.nFirstUs	= info.nCount == 0 ? nUs : std::min(info.nFirstUs, nUs);
			info.nCount		+= nPoints;
		};
		const auto	End		= [&]
		{
			// 上限の条件で数えた点は除く
			if (dHi > dLo && nRun >= set.nClipRun && (dRun == dHi || dRun == dLo) && std::fabs(dRun) >= set.dClipRunMin && !IsOver(dRun))
			{
				Add(nRun, nRunUs);
			}
			nRun = 0;
		};
		ForEachSample(src, runs, aRecord.GetData(), [&](double d, const Record& rec, int64_t nIndex)
		{
			const auto	Time	= [&]
			{
				return rec.nTimeUs + std::llround(static_cast<double>(nIndex) * static_cast<double>(US) / rec.dRate);
			};
			if (IsOver(d))
			{
				Add(1, Time());
			}
			if (nRun > 0 && d == dRun)
			{
				++nRun;
				return;
			}
			End();
			dRun	= d;
			nRun	= 1;
			nRunUs	= d == dHi || d == dLo ? Time() : 0;
		}, End);
		return true;
	});
}
}
