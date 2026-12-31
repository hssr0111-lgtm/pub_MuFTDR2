//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ取込み）
//	ファイル名	:	HsMseedCalc.cpp
//	目的		:	miniSEED の読込時の計算と基線の補正
//	作成		:	2026/12/31	渡辺　裕朗
//	アルゴリズム:	表の値は次の点まで同じ値が続くので使わず、レコードを復号し直して元の点で計算する。
//					元の点は、途切れのない並びにしてから、数でない値と欠測の値の所でも区切る。3成分は、点の時刻で
//					対応させて、3成分ともある区間だけを計算する。結果は、元の点を書くのと同じ決まりで行に書く。
//					1回の計算(1成分か3成分)を単位に、大きいものからスレッドに分け、作業域の見積りの合計が上限を
//					超えないように待つ。3成分の区間が各成分の全体と同じときは、1回の計算にまとめる。計算の数が
//					スレッドより少ないときは、1回の計算の中の成分ごとの処理も分ける。1回の計算の中の書込みは、
//					隣の列を同時に書かないように、1本ずつ行う
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "import/HsMseedCalc.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cmath>
#include <cstring>
#include <mutex>
#include <system_error>
#include <thread>

#include "import/HsSeismicCalc.h"
#include "import/HsStationTable.h"
#include "lib/base/HsConv.h"
#include "lib/base/HsParallel.h"

namespace
{
	using namespace HsMseed;

	// 同時に動かす計算の作業域の合計の目安 [byte]。一番大きい計算の CALC_AT_ONCE 個分を、下の範囲に収める。
	// 小さい計算は、多く同時に動かしても速くならず、メモリだけが増える
	constexpr int64_t	CALC_MEMORY_MIN	= int64_t{ 64 } << 20;
	constexpr int64_t	CALC_MEMORY_MAX	= int64_t{ 768 } << 20;
	constexpr int64_t	CALC_AT_ONCE	= 8;
	constexpr int64_t	BASE_STEP		= 65536;				// 基線の補正で1回に読む点数
	constexpr int64_t	WRITE_STEP		= 4096;					// 書くときに、1つの列を続けて書く点数
	constexpr double	SHINDO_SEC		= 0.3;					// 震度が求まる区間の下限 [s]
	constexpr double	MISS_VALUE		= std::numeric_limits<double>::quiet_NaN();

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	UnitScale
	// [機能]	単位が速度か加速度なら、m/s か m/s2 にする係数を求める
	// [引数]	strUnit	: 単位(Shift_JIS)
	//			dScale	: 係数の出力先
	//			bAcc	: true なら加速度
	// [戻値]	true:速度か加速度
	// [備考]	長さの接頭語は、なし、c、m、u(μ)、n。gal は cm/s2
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool UnitScale(const CHsString& strUnit, double& dScale, bool& bAcc)
	{
		CHsString	str	= HsNormalizeUnit(CHsConv::SjisToUtf8(strUnit));
		if (str.CompareNoCase("gal") == 0)
		{
			dScale	= 0.01;
			bAcc	= true;
			return true;
		}
		str.Replace("\xC2\xB5", "u");		// µ
		str.Replace("\xCE\xBC", "u");		// μ
		static constexpr struct { const char* pszPrefix; double dScale; }	PREFIX[]	=
		{
			{ "", 1.0 }, { "c", 1.0e-2 }, { "m", 1.0e-3 }, { "u", 1.0e-6 }, { "n", 1.0e-9 }
		};
		static constexpr struct { const char* pszTail; bool bAcc; }	TAIL[]	=
		{
			{ "m/s", false }, { "m/sec", false }, { "m/s2", true }, { "m/s**2", true }, { "m/s^2", true },
			{ "m/s/s", true }
		};
		for (const auto& prefix : PREFIX)
		{
			for (const auto& tail : TAIL)
			{
				if (str == CHsString(prefix.pszPrefix) + tail.pszTail)
				{
					dScale	= prefix.dScale;
					bAcc	= tail.bAcc;
					return true;
				}
			}
		}
		return false;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Load
	// [機能]	並びの一部の元の点を読んで、換算する
	// [引数]	src			: 元の点を読むのに使うもの
	//			ch			: チャンネル
	//			runs		: チャンネルの並び
	//			run			: 読む並び
	//			nTop		: 並びの中の最初の点
	//			nCount		: 点数
	//			dSlope		: 傾き
	//			dOffset		: 切片
	//			dScale		: 換算の後に掛ける値
	//			pRecord		: 作業域(SAMPLES_MAX 個)
	//			pOut		: 出力先(nCount 個)。数でない値と欠測の値は NaN
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Load(const SourceData& src, const Channel& ch, const Runs& runs, const Run& run, int64_t nTop, int64_t nCount,
		double dSlope, double dOffset, double dScale, double* pRecord, double* pOut)
	{
		const Piece*	pBegin	= runs.aPiece.GetData() + run.nPiece;
		const Piece*	pEnd	= pBegin + run.nPieces;
		const Piece*	pPiece	= std::upper_bound(pBegin, pEnd, nTop,
			[](int64_t n, const Piece& piece) { return n < piece.nTop + piece.nCount; });
		const double	dLow	= ch.nKind == KIND_INT ? static_cast<double>(LIMIT_S32) : -static_cast<double>(FLT_MAX);
		for (int64_t nDone = 0; nDone < nCount && pPiece < pEnd; ++pPiece)
		{
			const Record&	rec		= src.pScan->aRec[pPiece->nRec];
			const int64_t	nSkip	= nTop + nDone - pPiece->nTop;
			const int64_t	nUse	= std::min<int64_t>(pPiece->nCount - nSkip, nCount - nDone);
			const bool		bGood	= Decode(rec, src.pFile + rec.nData, pRecord);
			for (int64_t i = 0; i < nUse; ++i)
			{
				const double	d	= bGood ? pRecord[pPiece->nFirst + nSkip + i] : MISS_VALUE;
				pOut[nDone + i]		= std::isfinite(d) && d > dLow ? (dSlope * d + dOffset) * dScale : MISS_VALUE;
			}
			nDone += nUse;
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ForEachRow
	// [機能]	並びの一部の点ごとに、その点を書く行の範囲を渡す
	// [引数]	src		: 元の点を読むのに使うもの
	//			runs	: 並び
	//			run		: 並び
	//			nTop	: 最初の点
	//			nCount	: 点数
	//			table	: 書く表
	//			func	: void(int64_t i, int64_t nBegin, int64_t nEnd)。i は nTop からの番号
	// [戻値]	なし
	// [備考]	元の点を書くのと同じ決まり。行は表の行数までに切る
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	template <class FUNC>
	void ForEachRow(const SourceData& src, const Runs& runs, const Run& run, int64_t nTop, int64_t nCount,
		const Table& table, FUNC&& func)
	{
		const Piece*	pBegin	= runs.aPiece.GetData() + run.nPiece;
		const Piece*	pEnd	= pBegin + run.nPieces;
		const Piece*	pPiece	= std::upper_bound(pBegin, pEnd, nTop,
			[](int64_t n, const Piece& piece) { return n < piece.nTop + piece.nCount; });
		const int64_t	nRows	= table.axis.m_nRows;
		for (int64_t nDone = 0; nDone < nCount && pPiece < pEnd; ++pPiece)
		{
			const Record&	rec		= src.pScan->aRec[pPiece->nRec];
			const int64_t	nSkip	= nTop + nDone - pPiece->nTop;
			const int64_t	nUse	= std::min<int64_t>(pPiece->nCount - nSkip, nCount - nDone);
			int64_t			nBegin	= SampleRow(rec, src.axis, table, pPiece->nFirst + nSkip);
			for (int64_t i = 0; i < nUse; ++i)
			{
				const int64_t	nEnd	= SampleRow(rec, src.axis, table, pPiece->nFirst + nSkip + i + 1);
				func(nDone + i, nBegin, std::min(nEnd, nRows));
				nBegin = nEnd;
			}
			nDone += nUse;
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Write
	// [機能]	計算した値を表に書き、最小と最大を更新する
	// [引数]	src		: 元の点を読むのに使うもの
	//			runs	: 行を決める並び(3成分は Z に相当するもの)
	//			run		: 並び
	//			nTop	: 最初の点
	//			pValue	: 値
	//			nCount	: 点数
	//			table	: 書く表
	//			nOffset	: 行の中の位置
	//			out		: 最小と最大の更新先
	// [戻値]	なし
	// [備考]	数でない値は書かない(欠測のまま)。持たない塊の行には書かない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Write(const SourceData& src, const Runs& runs, const Run& run, int64_t nTop, const double* pValue,
		int64_t nCount, const Table& table, int64_t nOffset, CalcOutput& out)
	{
		const int64_t*	pnChunk	= table.anChunk.IsEmpty() ? nullptr : table.anChunk.GetData();
		ForEachRow(src, runs, run, nTop, nCount, table, [&](int64_t i, int64_t nBegin, int64_t nEnd)
		{
			if (!std::isfinite(pValue[i]))
			{
				return;
			}
			// float の範囲に収める。-FLT_MAX は欠測の値なので使わない
			const float	f	= static_cast<float>(std::clamp(pValue[i], -3.0e38, 3.0e38));
			out.dMin	= std::min(out.dMin, static_cast<double>(f));
			out.dMax	= std::max(out.dMax, static_cast<double>(f));
			for (int64_t s = nBegin; s < nEnd; ++s)
			{
				int64_t	nRow	= s;
				if (pnChunk)
				{
					const int64_t	nChunk	= pnChunk[s / HS_SPARSE_ROWS];
					if (nChunk < 0)
					{
						continue;
					}
					nRow = nChunk + s % HS_SPARSE_ROWS;
				}
				std::memcpy(table.pData + nRow * table.nStepSize + nOffset, &f, sizeof(f));
			}
		});
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MarkChunks
	// [機能]	並びの一部の点を書く行の塊の bit を立てる
	// [引数]	src		: 元の点を読むのに使うもの
	//			runs	: 並び
	//			run		: 並び
	//			nTop	: 最初の点
	//			nCount	: 点数
	//			table	: 書く表
	//			abBits	: 塊ごとの bit
	// [戻値]	なし
	// [備考]	行は ForEachRow と同じ。1つの Piece の点の行は続くので、最初と最後の行だけを求める
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void MarkChunks(const SourceData& src, const Runs& runs, const Run& run, int64_t nTop, int64_t nCount,
		const Table& table, CHsByteArray& abBits)
	{
		const Piece*	pBegin	= runs.aPiece.GetData() + run.nPiece;
		const Piece*	pEnd	= pBegin + run.nPieces;
		const Piece*	pPiece	= std::upper_bound(pBegin, pEnd, nTop,
			[](int64_t n, const Piece& piece) { return n < piece.nTop + piece.nCount; });
		for (int64_t nDone = 0; nDone < nCount && pPiece < pEnd; ++pPiece)
		{
			const Record&	rec		= src.pScan->aRec[pPiece->nRec];
			const int64_t	nSkip	= nTop + nDone - pPiece->nTop;
			const int64_t	nUse	= std::min<int64_t>(pPiece->nCount - nSkip, nCount - nDone);
			const int64_t	nBegin	= SampleRow(rec, src.axis, table, pPiece->nFirst + nSkip);
			const int64_t	nEnd	= std::min(SampleRow(rec, src.axis, table, pPiece->nFirst + nSkip + nUse),
				table.axis.m_nRows);
			for (int64_t k = nBegin / HS_SPARSE_ROWS; nBegin < nEnd && k <= (nEnd - 1) / HS_SPARSE_ROWS; ++k)
			{
				abBits[k / 8] |= static_cast<uint8_t>(1u << (k % 8));
			}
			nDone += nUse;
		}
	}

	// 3成分のどれかが数でない点で区切って、len 以上の区間ごとに func(先頭, 点数) を呼ぶ。false で中止
	template <class FUNC>
	bool ForEachValid(const double* const* ppValue, int nComp, int64_t nCount, int64_t nLen, FUNC&& func)
	{
		int64_t	nTop	= 0;
		for (int64_t i = 0; i <= nCount; ++i)
		{
			bool	bGood	= i < nCount;
			for (int c = 0; c < nComp && bGood; ++c)
			{
				bGood = std::isfinite(ppValue[c][i]);
			}
			if (!bGood)
			{
				if (i - nTop >= nLen && !func(nTop, i - nTop))
				{
					return false;
				}
				nTop = i + 1;
			}
		}
		return true;
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	同時に動かす計算の、作業域の合計を抑える
	//-----------------------------------------------------------------------------------------------------------------
	struct MemoryGate
	{
		std::mutex				lock;
		std::condition_variable	cv;
		int64_t					nUsed	= 0;	// 使っている量の見積り
		int64_t					nLimit	= CALC_MEMORY_MIN;

		// 上限に収まるまで待つ。何も動いていなければ、上限を超える量も通す
		void Acquire(int64_t n)
		{
			std::unique_lock<std::mutex>	guard(lock);
			cv.wait(guard, [&] { return nUsed == 0 || nUsed + n <= nLimit; });
			nUsed += n;
		}
		void Release(int64_t n)
		{
			{
				const std::lock_guard<std::mutex>	guard(lock);
				nUsed -= n;
			}
			cv.notify_all();
		}
	};

	// 震度が求まる点数の下限
	int64_t IntensityCount(double dRate)
	{
		return std::max<int64_t>(HS_SEISMIC_MIN_POINTS, std::llround(SHINDO_SEC * dRate));
	}
}

namespace HsMseed
{
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	BuildRuns
// [機能]	チャンネルのレコードを、途切れのない元の点の並びにする
// [引数]	src		: 元の点を読むのに使うもの
//			ch		: チャンネル
//			runs	: 出力先
// [戻値]	true:成功、false:メモリ不足
// [備考]	ファイルの後のレコードから順に、まだ使っていない時刻の点を取る。前の並びの次の点の位置との差が
//			半周期以内で、周波数が同じなら、同じ並びにする
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool BuildRuns(const SourceData& src, const Channel& ch, Runs& runs)
{
	// 使っている時刻の範囲(位置の順、重ならない)
	struct Used { double dTop, dEnd; };
	CHsArray<Used>	aUsed;
	CHsArray<Piece>	aPiece;
	const double	dGridRate	= src.axis.dRate;
	for (int64_t i = ch.nCount - 1; i >= 0; --i)
	{
		const int64_t	nRec	= (*src.panOrder)[ch.nFirst + i];
		const Record&	rec		= src.pScan->aRec[nRec];
		if (src.pBroken && src.pBroken[nRec])
		{
			continue;
		}
		const double	dPeriod	= dGridRate / rec.dRate;
		const double	dHalf	= dPeriod * 0.5;
		const double	dTop	= rec.dAnchor + static_cast<double>(rec.nSkew) * dPeriod;
		const double	dEnd	= dTop + rec.nSamples * dPeriod;
		// 重なる範囲の最初
		int64_t	nAt	= std::partition_point(aUsed.GetData(), aUsed.GetData() + aUsed.GetSize(),
			[&](const Used& used) { return used.dEnd < dTop - dHalf; }) - aUsed.GetData();
		// 使っていない点を Piece にする-----------------------------------------------------------
		int64_t	k	= 0;
		for (int64_t u = nAt; k < rec.nSamples; ++u)
		{
			const bool	bUsed	= u < aUsed.GetSize() && aUsed[u].dTop - dHalf < dEnd;
			const auto	IndexOf	= [&](double dPos)		// 位置 dPos - 半周期 以降の最初の点
			{
				const double	d	= std::ceil((dPos - dHalf - dTop) / dPeriod - SNAP_EPSILON);
				return static_cast<int64_t>(std::clamp(d, 0.0, static_cast<double>(rec.nSamples)));
			};
			const int64_t	nStop	= bUsed ? IndexOf(aUsed[u].dTop) : rec.nSamples;
			if (nStop > k)
			{
				Piece	piece;
				piece.nRec		= nRec;
				piece.nFirst	= static_cast<int32_t>(k);
				piece.nCount	= static_cast<int32_t>(nStop - k);
				piece.dPos		= dTop + static_cast<double>(k) * dPeriod;
				if (aPiece.Add(piece) < 0)
				{
					return false;
				}
			}
			if (!bUsed)
			{
				break;
			}
			k = std::max(k, IndexOf(aUsed[u].dEnd));
		}
		// このレコードの範囲を足して、つながる範囲はまとめる---------------------------------------
		Used	add		= { dTop, dEnd };
		int64_t	nLast	= nAt;
		while (nLast < aUsed.GetSize() && aUsed[nLast].dTop <= dEnd + dHalf)
		{
			add.dTop	= std::min(add.dTop, aUsed[nLast].dTop);
			add.dEnd	= std::max(add.dEnd, aUsed[nLast].dEnd);
			++nLast;
		}
		if (nLast > nAt)
		{
			aUsed[nAt] = add;
			aUsed.RemoveAt(nAt + 1, nLast - nAt - 1);
		}
		else if (!aUsed.InsertAt(nAt, add))
		{
			return false;
		}
	}
	// 位置の順に並べて、つながるものを1つの並びにする===============================================
	std::sort(aPiece.GetData(), aPiece.GetData() + aPiece.GetSize(),
		[](const Piece& a, const Piece& b) { return a.dPos < b.dPos; });
	runs.aPiece	= aPiece;
	runs.aRun.RemoveAll();
	for (int64_t i = 0; i < runs.aPiece.GetSize(); ++i)
	{
		Piece&			piece	= runs.aPiece[i];
		const double	dRate	= src.pScan->aRec[piece.nRec].dRate;
		const double	dPeriod	= dGridRate / dRate;
		bool			bJoin	= false;
		if (!runs.aRun.IsEmpty())
		{
			const Run&		run		= runs.aRun[runs.aRun.GetUpperBound()];
			const Piece&	prev	= runs.aPiece[i - 1];
			bJoin = run.dRate == dRate
				&& std::fabs(piece.dPos - (prev.dPos + prev.nCount * dPeriod)) <= dPeriod * 0.5 + SNAP_EPSILON;
		}
		if (!bJoin)
		{
			Run	run;
			run.nPiece	= i;
			run.dPos	= piece.dPos;
			run.dRate	= dRate;
			if (runs.aRun.Add(run) < 0)
			{
				return false;
			}
		}
		Run&	run	= runs.aRun[runs.aRun.GetUpperBound()];
		piece.nTop	= run.nLen;
		run.nLen	+= piece.nCount;
		++run.nPieces;
	}
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	ApplyBaseline
// [機能]	指定の範囲の平均が 0 になるように、チャンネルの切片を決める
// [引数]	set			: 範囲
//			src			: 元の点を読むのに使うもの
//			aCh			: チャンネル。fSlope は決めておく。fOffset を書き換える
//			nThreads	: スレッド数
// [戻値]	true:成功、false:メモリ不足
// [備考]	範囲は、最初の有効な点から dBaseStartSec 後の dBaseLengthSec 間。有効な点がなければ変えない。
//			切片は -傾き × 記録値の平均で、cfg の切片は使わない(平均が 0 になるようにするため)
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool ApplyBaseline(const MetaSettings& set, const SourceData& src, CHsArray<Channel>& aCh, int nThreads)
{
	Channel* const	pCh	= aCh.GetData();
	return HsParallelInvoke(aCh.GetSize(), nThreads, [&](int64_t c, int)
	{
		Channel&	ch	= pCh[c];
		if (ch.nCount == 0)
		{
			return true;
		}
		Runs				runs;
		CHsArray<double>	aValue;
		CHsArray<double>	aRecord;
		if (!BuildRuns(src, ch, runs) || !aValue.SetSize(BASE_STEP) || !aRecord.SetSize(SAMPLES_MAX))
		{
			return false;
		}
		double	dFirst	= -1.0;			// 最初の有効な点の時刻 [s]。-1 はまだ
		double	dSum	= 0.0;
		int64_t	nSum	= 0;
		bool	bEnd	= false;
		for (int64_t r = 0; r < runs.aRun.GetSize() && !bEnd; ++r)
		{
			const Run&	run	= runs.aRun[r];
			for (int64_t nTop = 0; nTop < run.nLen && !bEnd; nTop += BASE_STEP)
			{
				const int64_t	nCount	= std::min(BASE_STEP, run.nLen - nTop);
				Load(src, ch, runs, run, nTop, nCount, 1.0, 0.0, 1.0, aRecord.GetData(), aValue.GetData());
				for (int64_t i = 0; i < nCount && !bEnd; ++i)
				{
					const double	dTime	= run.dPos / src.axis.dRate + static_cast<double>(nTop + i) / run.dRate;
					if (!std::isfinite(aValue[i]))
					{
						continue;
					}
					dFirst = dFirst < 0.0 ? dTime : dFirst;
					const double	dFrom	= dFirst + set.dBaseStartSec - 1.0e-7;
					if (dTime >= dFrom + set.dBaseLengthSec)
					{
						bEnd = true;
					}
					else if (dTime >= dFrom)
					{
						dSum += aValue[i];
						++nSum;
					}
				}
			}
		}
		if (nSum > 0)
		{
			const float	fOffset	= static_cast<float>(-static_cast<double>(ch.fSlope) * (dSum / static_cast<double>(nSum)));
			if (std::isfinite(fOffset))
			{
				ch.fOffset		= fOffset;
				ch.bConverted	= true;
			}
		}
		return true;
	});
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsMseedCalc::MakeSpans
// [機能]	計算する区間を求める
// [引数]	job			: 計算
//			ppRuns		: 元のチャンネルごとの並び
//			dGridRate	: 位置の単位の周波数 [Hz]
//			aSpan		: 出力先
// [戻値]	true:成功、false:メモリ不足
// [備考]	1成分は並びそのもの。3成分は、周波数が同じ並びの、点の時刻が重なる部分。各成分の点は、Z の点に
//			時刻の一番近いものを対応させる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsMseedCalc::MakeSpans(const Job& job, const Runs* const* ppRuns, double dGridRate, CHsArray<Span>& aSpan)
{
	aSpan.RemoveAll();
	const Runs&	z	= *ppRuns[0];
	if (job.anSrc[1] < 0)
	{
		for (int64_t r = 0; r < z.aRun.GetSize(); ++r)
		{
			Span	span;
			span.anRun[0]	= r;
			span.nLen		= z.aRun[r].nLen;
			if (aSpan.Add(span) < 0)
			{
				return false;
			}
		}
		return true;
	}
	int64_t	an[3]	= {};		// 調べている並び
	while (an[0] < z.aRun.GetSize() && an[1] < ppRuns[1]->aRun.GetSize() && an[2] < ppRuns[2]->aRun.GetSize())
	{
		const Run&	a			= z.aRun[an[0]];
		int64_t		anShift[3]	= {};		// 成分 c の点の番号 = Z の番号 + anShift[c]
		int64_t		nLo			= 0;
		int64_t		nHi			= a.nLen;
		bool		bRate		= true;
		int			nFirstEnd	= 0;		// 終わりが一番早い成分
		double		dFirstEnd	= 0.0;
		for (int c = 0; c < 3; ++c)
		{
			const Run&		run		= ppRuns[c]->aRun[an[c]];
			const double	dEnd	= run.dPos + static_cast<double>(run.nLen) * dGridRate / run.dRate;
			if (c == 0 || dEnd < dFirstEnd)
			{
				nFirstEnd	= c;
				dFirstEnd	= dEnd;
			}
			bRate		= bRate && run.dRate == a.dRate;
			anShift[c]	= std::llround((a.dPos - run.dPos) * a.dRate / dGridRate);
			nLo			= std::max(nLo, -anShift[c]);
			nHi			= std::min(nHi, run.nLen - anShift[c]);
		}
		if (bRate && nLo < nHi)
		{
			Span	span;
			span.nLen	= nHi - nLo;
			for (int c = 0; c < 3; ++c)
			{
				span.anRun[c]	= an[c];
				span.anTop[c]	= nLo + anShift[c];
			}
			if (aSpan.Add(span) < 0)
			{
				return false;
			}
		}
		++an[nFirstEnd];
	}
	return true;
}

// 3成分の区間が、各成分の並びの全体と同じなら true
bool CHsMseedCalc::IsWhole(const Job& job, const Runs* const* ppRuns, const CHsArray<Span>& aSpan)
{
	for (int c = 0; c < 3 && job.anSrc[c] >= 0; ++c)
	{
		if (ppRuns[c]->aRun.GetSize() != aSpan.GetSize())
		{
			return false;
		}
		for (int64_t s = 0; s < aSpan.GetSize(); ++s)
		{
			if (aSpan[s].anRun[c] != s || aSpan[s].anTop[c] != 0 || aSpan[s].nLen != ppRuns[c]->aRun[s].nLen)
			{
				return false;
			}
		}
	}
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsMseedCalc::Merge
// [機能]	最後に足した3成分の計算に、同じ区間の1成分の計算をまとめる
// [引数]	dGridRate	: 位置の単位の周波数 [Hz]
// [戻値]	true:成功、false:メモリ不足
// [備考]	区間が違うときは何もしない。加えたチャンネルの並びは変わらない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsMseedCalc::Merge(double dGridRate)
{
	Job			set			= m_aJob[m_aJob.GetUpperBound()];
	const Runs*	apRuns[3]	= { &m_aRuns[set.anSrc[0]], &m_aRuns[set.anSrc[1]], &m_aRuns[set.anSrc[2]] };
	CHsArray<Span>	aSpan;
	if (!MakeSpans(set, apRuns, dGridRate, aSpan))
	{
		return false;
	}
	if (!IsWhole(set, apRuns, aSpan))
	{
		return true;
	}
	for (int c = 0; c < 3; ++c)
	{
		for (int64_t j = 0; j < m_aJob.GetUpperBound(); ++j)
		{
			if (m_aJob[j].anSrc[0] == set.anSrc[c] && m_aJob[j].anSrc[1] < 0)
			{
				set.aanOwn[c][0]	= m_aJob[j].anOut[0];
				set.aanOwn[c][1]	= m_aJob[j].anOut[1];
				m_aJob.RemoveAt(j);
				break;
			}
		}
	}
	m_aJob[m_aJob.GetUpperBound()] = set;
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsMseedCalc::AddJob
// [機能]	計算できる長さの区間があれば、加えるチャンネルと計算を登録する
// [引数]	src		: 元の点を読むのに使うもの
//			scan	: チャンネルの足し先
//			job		: 元のチャンネル。anOut を設定する
//			peKind	: 2つの出力の種類
//			pbWant	: 2つの出力を作る指定
// [戻値]	true:成功、false:メモリ不足
// [備考]	震度は 0.3 秒以上の区間が要る
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsMseedCalc::AddJob(const SourceData& src, Scan& scan, Job& job, const ECalcKind* peKind, const bool* pbWant)
{
	const Runs*	apRuns[3]	= {};
	for (int c = 0; c < 3 && job.anSrc[c] >= 0; ++c)
	{
		apRuns[c] = &m_aRuns[job.anSrc[c]];
	}
	CHsArray<Span>	aSpan;
	if (!MakeSpans(job, apRuns, src.axis.dRate, aSpan))
	{
		return false;
	}
	bool	bAny	= false;
	for (int i = 0; i < 2; ++i)
	{
		bool	bLong	= false;
		for (int64_t s = 0; pbWant[i] && s < aSpan.GetSize() && !bLong; ++s)
		{
			const double	dRate	= apRuns[0]->aRun[aSpan[s].anRun[0]].dRate;
			bLong = aSpan[s].nLen >= (peKind[i] == CALC_INTENSITY ? IntensityCount(dRate) : HS_SEISMIC_MIN_POINTS);
		}
		if (!bLong)
		{
			continue;
		}
		// 加えるチャンネル。表は元(3成分は Z に相当するもの)と同じ-----------------------------
		const Channel	from	= scan.aCh[job.anSrc[0]];
		CalcOutput		out;
		out.eKind	= peKind[i];
		out.nSrc	= job.anSrc[0];
		std::copy(job.anSrc, job.anSrc + 3, out.anSrc);
		out.nCh		= scan.aCh.GetSize();
		static constexpr const char*	SUFFIX[]	= { "_ACC", "_DSP", "_VACC", "_INT" };
		static constexpr const char*	UNIT[]		= { "gal", "cm", "gal", "" };
		Channel	ch;
		ch.strId		= (job.anSrc[1] < 0 ? from.strId : from.strId.Left(from.strId.GetLength() - 1))
			+ SUFFIX[out.eKind];
		ch.strStation	= from.strStation;
		ch.strUnit		= UNIT[out.eKind];
		ch.nDigit		= out.eKind == CALC_INTENSITY ? 2 : -1;
		ch.nGroup		= from.nGroup;
		ch.nType		= HS_TMD_TYPE_R32;
		ch.nKind		= KIND_FLOAT;
		ch.nTimeUs		= from.nTimeUs;
		ch.dRate		= from.dRate;
		ch.nCalc		= m_aOut.GetSize();
		job.anOut[i]	= ch.nCalc;
		if (scan.aCh.Add(ch) < 0 || m_aOut.Add(out) < 0)
		{
			return false;
		}
		bAny = true;
	}
	return !bAny || m_aJob.Add(job) >= 0;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsMseedCalc::Plan
// [機能]	加えるチャンネルを決める
// [引数]	set		: 計算の指定
//			src		: 元の点を読むのに使うもの
//			scan	: 換算の決まったチャンネル。後ろに、観測点ごとにまとめて足す
// [戻値]	true:成功、false:メモリ不足
// [備考]	対象は、換算した単位が速度か加速度のチャンネル。観測点(network.station)はファイルに現れた順で、
//			その中は、チャンネルごとの加速度と変位、3成分の組ごとの合成加速度と震度の順
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsMseedCalc::Plan(const MetaSettings& set, const SourceData& src, Scan& scan)
{
	m_set	= set;
	m_aRuns.RemoveAll();
	m_aJob.RemoveAll();
	m_aOut.RemoveAll();
	const int64_t	nSources	= scan.aCh.GetSize();
	if (!m_aRuns.SetSize(nSources))
	{
		return false;
	}
	// 対象のチャンネルと、観測点===================================================================
	CHsByteArray	abUse;			// 1:速度、2:加速度、0:対象でない
	CHsStringArray	astrStation;
	CHsInt64Array	anStation;		// チャンネルごとの観測点の番号
	if (!abUse.SetSize(nSources) || !anStation.SetSize(nSources))
	{
		return false;
	}
	for (int64_t c = 0; c < nSources; ++c)
	{
		const Channel&	ch		= scan.aCh[c];
		double			dScale	= 1.0;
		bool			bAcc	= false;
		anStation[c] = -1;
		if (ch.nCount == 0 || !UnitScale(ch.strUnit, dScale, bAcc))
		{
			continue;
		}
		abUse[c] = bAcc ? 2 : 1;
		const CHsString	strKey	= ch.strId.Left(ch.strId.Find('.', ch.strId.Find('.') + 1));
		int64_t			s		= 0;
		while (s < astrStation.GetSize() && astrStation[s] != strKey)
		{
			++s;
		}
		anStation[c] = s;
		if (s == astrStation.GetSize() && astrStation.Add(strKey) < 0)
		{
			return false;
		}
		if (!BuildRuns(src, ch, m_aRuns[c]))
		{
			return false;
		}
	}
	// 観測点ごとに登録する=========================================================================
	for (int64_t s = 0; s < astrStation.GetSize(); ++s)
	{
		CHsInt64Array	anCh;
		for (int64_t c = 0; c < nSources; ++c)
		{
			if (anStation[c] == s && anCh.Add(c) < 0)
			{
				return false;
			}
		}
		// チャンネルごとの加速度と変位-------------------------------------------------------------
		for (int64_t i = 0; i < anCh.GetSize(); ++i)
		{
			Job	job;
			job.anSrc[0] = anCh[i];
			const ECalcKind	aeKind[2]	= { CALC_ACC, CALC_DISP };
			const bool		abWant[2]	= { set.bAcc && abUse[anCh[i]] == 1, set.bDisp };
			if (!AddJob(src, scan, job, aeKind, abWant))
			{
				return false;
			}
		}
		// 3成分の合成加速度と震度-------------------------------------------------------------------
		CHsStringArray	astrDone;		// 調べた組(チャンネル名の最後の文字を除いた名前)
		for (int64_t i = 0; (set.bVectorAcc || set.bIntensity) && i < anCh.GetSize(); ++i)
		{
			const CHsString	strId	= scan.aCh[anCh[i]].strId;
			const CHsString	strSet	= strId.Left(strId.GetLength() - 1);
			// チャンネル名は3文字
			if (strId.GetLength() < 4 || strId[strId.GetLength() - 4] != '.')
			{
				continue;
			}
			bool	bDone	= false;
			for (int64_t k = 0; k < astrDone.GetSize(); ++k)
			{
				bDone = bDone || astrDone[k] == strSet;
			}
			if (bDone)
			{
				continue;
			}
			if (astrDone.Add(strSet) < 0)
			{
				return false;
			}
			// 成分の組。先頭が Z に相当するもの
			for (const char* pszComp : { "ZNE", "Z12", "123", "ZXY" })
			{
				Job	job;
				for (int c = 0; c < 3; ++c)
				{
					for (int64_t k = 0; k < anCh.GetSize() && job.anSrc[c] < 0; ++k)
					{
						if (scan.aCh[anCh[k]].strId == strSet + pszComp[c])
						{
							job.anSrc[c] = anCh[k];
						}
					}
				}
				if (job.anSrc[0] < 0 || job.anSrc[1] < 0 || job.anSrc[2] < 0)
				{
					continue;
				}
				if (scan.aCh[job.anSrc[0]].dRate == scan.aCh[job.anSrc[1]].dRate
					&& scan.aCh[job.anSrc[0]].dRate == scan.aCh[job.anSrc[2]].dRate)
				{
					const ECalcKind	aeKind[2]	= { CALC_VECTOR, CALC_INTENSITY };
					const bool		abWant[2]	= { set.bVectorAcc, set.bIntensity };
					const int64_t	nBefore	= m_aJob.GetSize();
					if (!AddJob(src, scan, job, aeKind, abWant)
						|| (m_aJob.GetSize() > nBefore && !Merge(src.axis.dRate)))
					{
						return false;
					}
				}
				break;
			}
		}
	}
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsMseedCalc::MarkRows
// [機能]	加えたチャンネルが値を書く行の塊を求める
// [引数]	nCalc	: 出力の番号
//			table	: 書く表(塊に分ける前のもの)
//			src		: 元の点を読むのに使うもの
//			abBits	: 塊ごとの bit。書く塊を立てる。大きさは足りていること
// [戻値]	なし
// [備考]	作業域の確保に失敗したら、全部の塊を立てる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsMseedCalc::MarkRows(int64_t nCalc, const Table& table, const SourceData& src, CHsByteArray& abBits) const
{
	for (int64_t j = 0; j < m_aJob.GetSize(); ++j)
	{
		Job		job		= m_aJob[j];
		bool	bFound	= job.anOut[0] == nCalc || job.anOut[1] == nCalc;
		// まとめた1成分の出力は、その成分だけの区間
		for (int c = 0; c < 3 && !bFound; ++c)
		{
			if (job.aanOwn[c][0] == nCalc || job.aanOwn[c][1] == nCalc)
			{
				job.anSrc[0]	= job.anSrc[c];
				job.anSrc[1]	= -1;
				bFound			= true;
			}
		}
		if (!bFound)
		{
			continue;
		}
		const Runs*	apRuns[3]	= {};
		for (int c = 0; c < 3 && job.anSrc[c] >= 0; ++c)
		{
			apRuns[c] = &m_aRuns[job.anSrc[c]];
		}
		CHsArray<Span>	aSpan;
		if (!MakeSpans(job, apRuns, src.axis.dRate, aSpan))
		{
			std::memset(abBits.GetData(), 0xFF, static_cast<size_t>(abBits.GetSize()));
			return;
		}
		for (int64_t s = 0; s < aSpan.GetSize(); ++s)
		{
			const Run&		run		= apRuns[0]->aRun[aSpan[s].anRun[0]];
			const int64_t	nMin	= m_aOut[nCalc].eKind == CALC_INTENSITY ? IntensityCount(run.dRate)
				: HS_SEISMIC_MIN_POINTS;
			if (aSpan[s].nLen < nMin)
			{
				continue;
			}
			MarkChunks(src, *apRuns[0], run, aSpan[s].anTop[0], aSpan[s].nLen, table, abBits);
		}
		return;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsMseedCalc::Execute
// [機能]	全部の計算をして表に書く
// [引数]	src			: 元の点を読むのに使うもの
//			pTable		: 表
//			aCh			: チャンネル
//			nThreads	: スレッド数
//			pProgress	: 進捗の通知先。nullptr 可
//			nDoneBase	: 進捗の、計算の前までの量
//			nSpan		: 進捗の、計算の分の量
//			nTotal		: 進捗の全体
// [戻値]	Ok:成功、Canceled:中止、NoMemory:メモリ不足
// [備考]	結果はスレッド数によらない。進捗の通知と中止の確認は、呼び出し元のスレッドが 0.1秒ごとに行う
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsImportResult CHsMseedCalc::Execute(const SourceData& src, const Table* pTable, const CHsArray<Channel>& aCh,
	int nThreads, IHsProgress* pProgress, int64_t nDoneBase, int64_t nSpan, int64_t nTotal)
{
	const int64_t	nJobs	= m_aJob.GetSize();
	// 復号できないレコードがあれば、並びを作り直す-------------------------------------------------
	if (src.pBroken)
	{
		for (int64_t c = 0; c < m_aRuns.GetSize(); ++c)
		{
			if (!m_aRuns[c].aRun.IsEmpty() && !BuildRuns(src, aCh[c], m_aRuns[c]))
			{
				return EHsImportResult::NoMemory;
			}
		}
	}
	int64_t	nPoints	= 0;		// 進捗の全体の点数
	for (int64_t j = 0; j < nJobs; ++j)
	{
		for (int c = 0; c < 3 && m_aJob[j].anSrc[c] >= 0; ++c)
		{
			for (int64_t r = 0; r < m_aRuns[m_aJob[j].anSrc[c]].aRun.GetSize(); ++r)
			{
				nPoints += m_aRuns[m_aJob[j].anSrc[c]].aRun[r].nLen;
			}
		}
	}
	std::atomic<int64_t>	nDone{ 0 };
	std::atomic<bool>		bCancel{ false };
	std::atomic<bool>		bNoMemory{ false };
	MemoryGate				gate;
	CalcOutput* const		pOut	= m_aOut.GetData();

	// 計算の数がスレッドより少ないときは、1回の計算の中も分ける
	const int	nUse	= HsPickThreads(nThreads, nPoints, 1 << 16);
	const int	nInner	= static_cast<int>(std::clamp<int64_t>(
		(nThreads > 0 ? nThreads : HsGetThreadCount()) / std::max<int64_t>(1, nJobs), 1, 3));

	// 途切れのない区間の計算。ppValue は成分ごとの値(書き換える)。job の出力を書く================
	struct Work1
	{
		CHsArray<double>	aaDisp[3];		// 変位(スレッドごと)。先頭は合成の計算の作業域にも使う
		std::mutex			lock;			// 表への書込み
	};
	const auto	Segment	= [&](const Job& job, double* const* ppValue, const bool* pbAcc, const Runs* const* ppRuns,
		const Span& span, int64_t nTop, int64_t n, Work1& work) -> bool
	{
		const bool		bSet		= job.anSrc[1] >= 0;
		const int		nComp		= bSet ? 3 : 1;
		const double	dRate		= ppRuns[0]->aRun[span.anRun[0]].dRate;
		const bool		bIntensity	= bSet && job.anOut[1] >= 0 && n >= IntensityCount(dRate);
		// 成分ごとの出力の番号。1成分の計算は anOut、まとめた3成分の計算は aanOwn
		const auto		Own			= [&](int c, int k) { return bSet ? job.aanOwn[c][k] : job.anOut[k]; };
		const auto		Each		= [&](auto&& func)		// 成分ごとに行う。func(成分, スレッドの番号)
		{
			return HsParallelInvoke(nComp, nInner, [&](int64_t c, int nThread)
			{
				return !bCancel.load() && func(static_cast<int>(c), nThread);
			});
		};
		// 書く列。表の行は1行が長いので、少しの点ずつ全部の列を書いて、同じ行をキャッシュに残す
		struct Column
		{
			const Runs*		pRuns;
			const Run*		pRun;
			int64_t			nAt;
			const double*	pValue;
			int64_t			nOut;
		};
		const auto		WriteColumns	= [&](const Column* pColumn, int nColumns)
		{
			const std::lock_guard<std::mutex>	guard(work.lock);
			for (int64_t nPos = 0; nPos < n; nPos += WRITE_STEP)
			{
				for (int i = 0; i < nColumns; ++i)
				{
					const Column&	column	= pColumn[i];
					CalcOutput&		out		= pOut[column.nOut];
					const Channel&	ch		= aCh[out.nCh];
					Write(src, *column.pRuns, *column.pRun, column.nAt + nPos, column.pValue + nPos,
						std::min(WRITE_STEP, n - nPos), pTable[ch.nGroup], ch.nOffset, out);
				}
			}
		};
		// 変位 [cm] と、加速度 [gal]。速度は微分し、ppValue を加速度に置き換える---------------------
		const bool	bDone	= Each([&](int c, int nThread)
		{
			double* const	p	= ppValue[c] + nTop;
			if (Own(c, 1) >= 0)
			{
				if (!work.aaDisp[nThread].SetSize(n))
				{
					return false;
				}
				double* const	pDisp	= work.aaDisp[nThread].GetData();
				if (!HsIntegrate(p, n, dRate, m_set.dLowCutSec, pbAcc[c] ? 2 : 1, pDisp))
				{
					return false;
				}
				for (int64_t i = 0; i < n; ++i)
				{
					pDisp[i] *= 100.0;
				}
				const Column	column	= { ppRuns[c], &ppRuns[c]->aRun[span.anRun[c]], span.anTop[c] + nTop, pDisp, Own(c, 1) };
				WriteColumns(&column, 1);
			}
			const bool	bDiff	= !pbAcc[c] && (bSet || Own(c, 0) >= 0);
			if (bDiff && !HsDifferentiate(p, n, dRate, p))
			{
				return false;
			}
			double	dMean	= 0.0;		// 加速度計は平均を引く(合成する場合だけ)
			for (int64_t i = 0; bSet && pbAcc[c] && i < n; ++i)
			{
				dMean += p[i];
			}
			dMean /= static_cast<double>(n);
			if (bDiff || bSet)
			{
				for (int64_t i = 0; i < n; ++i)
				{
					p[i] = (p[i] - dMean) * 100.0;
				}
			}
			return true;
		});
		if (!bDone)
		{
			return bCancel.load();
		}
		Column	aColumn[3]	= {};		// 各成分の加速度
		int		nColumns	= 0;
		for (int c = 0; c < nComp; ++c)
		{
			if (Own(c, 0) >= 0)
			{
				aColumn[nColumns++] = { ppRuns[c], &ppRuns[c]->aRun[span.anRun[c]], span.anTop[c] + nTop, ppValue[c] + nTop,
					Own(c, 0) };
			}
		}
		WriteColumns(aColumn, nColumns);
		if (!bSet || bCancel.load())
		{
			return true;
		}
		// 合成加速度と震度。行は Z に相当する成分の点で決める---------------------------------------
		if (!work.aaDisp[0].SetSize(n))
		{
			return false;
		}
		double* const	pSum	= work.aaDisp[0].GetData();
		const Run&		run		= ppRuns[0]->aRun[span.anRun[0]];
		const int64_t	nAt		= span.anTop[0] + nTop;
		if (job.anOut[0] >= 0)
		{
			HsVectorSum(ppValue[0] + nTop, ppValue[1] + nTop, ppValue[2] + nTop, n, pSum);
			const Column	column	= { ppRuns[0], &run, nAt, pSum, job.anOut[0] };
			WriteColumns(&column, 1);
		}
		if (bIntensity && !bCancel.load())
		{
			if (!Each([&](int c, int) { return HsIntensityFilter(ppValue[c] + nTop, n, dRate, ppValue[c] + nTop); }))
			{
				return bCancel.load();
			}
			HsVectorSum(ppValue[0] + nTop, ppValue[1] + nTop, ppValue[2] + nTop, n, pSum);
			double	dMax	= 0.0;
			if (!HsIntensitySeries(pSum, n, dRate, m_set.dWindowSec, pSum, dMax))
			{
				return false;
			}
			pOut[job.anOut[1]].dJma = std::max(pOut[job.anOut[1]].dJma, dMax);
			const Column	column	= { ppRuns[0], &run, nAt, pSum, job.anOut[1] };
			WriteColumns(&column, 1);
		}
		return true;
	};

	// 1回の計算====================================================================================
	const auto	Calc	= [&](const Job& job) -> bool
	{
		const bool	bSet		= job.anSrc[1] >= 0;
		const int	nComp		= bSet ? 3 : 1;
		const Runs*	apRuns[3]	= {};
		for (int c = 0; c < nComp; ++c)
		{
			apRuns[c] = &m_aRuns[job.anSrc[c]];
		}
		CHsArray<Span>		aSpan;
		CHsArray<double>	aaRecord[3];
		if (!MakeSpans(job, apRuns, src.axis.dRate, aSpan))
		{
			return false;
		}
		bool	bOwn	= false;		// 各成分の出力も受け持つ
		for (int c = 0; c < 3; ++c)
		{
			bOwn = bOwn || job.aanOwn[c][0] >= 0 || job.aanOwn[c][1] >= 0;
		}
		double	adScale[3]	= {};
		bool	abAcc[3]	= {};
		for (int c = 0; c < nComp; ++c)
		{
			UnitScale(aCh[job.anSrc[c]].strUnit, adScale[c], abAcc[c]);
			if (!aaRecord[c].SetSize(SAMPLES_MAX))
			{
				return false;
			}
		}
		CHsArray<double>	aaValue[3];
		CHsArray<double>	aCopy;			// 成分ごとに区切りが違うときの写し
		Work1				work;
		// 成分 c の点を読む
		const auto	Read	= [&](int c, const Run& run, int64_t nTop, int64_t nLen)
		{
			const Channel&	ch	= aCh[job.anSrc[c]];
			if (!aaValue[c].SetSize(nLen))
			{
				return false;
			}
			Load(src, ch, *apRuns[c], run, nTop, nLen, ch.fSlope, ch.fOffset, adScale[c], aaRecord[c].GetData(),
				aaValue[c].GetData());
			return true;
		};
		// 成分 c だけの出力
		const auto	Single	= [&](int c)
		{
			Job	one;
			one.anSrc[0]	= job.anSrc[c];
			one.anOut[0]	= job.aanOwn[c][0];
			one.anOut[1]	= job.aanOwn[c][1];
			return one;
		};
		// 区間ごとに、点のそろう所を区切って計算する。job が3成分なら ppRuns と pbAcc は3個
		const auto	Segments	= [&](const Job& j, double* const* ppValue, const bool* pbAcc, const Runs* const* ppRuns,
			const Span& span) -> bool
		{
			return ForEachValid(ppValue, j.anSrc[1] >= 0 ? 3 : 1, span.nLen, HS_SEISMIC_MIN_POINTS,
				[&](int64_t nTop, int64_t n) -> bool
			{
				return bCancel.load() || Segment(j, ppValue, pbAcc, ppRuns, span, nTop, n, work);
			});
		};
		// 復号できないレコードのために区間が変わったら、各成分の出力は成分ごとに計算する
		Job	main	= job;
		if (bOwn && !IsWhole(job, apRuns, aSpan))
		{
			for (int c = 0; c < 3; ++c)
			{
				const Runs&	runs	= *apRuns[c];
				for (int64_t r = 0; r < runs.aRun.GetSize() && !bCancel.load(); ++r)
				{
					Span	span;
					span.anRun[0]	= r;
					span.nLen		= runs.aRun[r].nLen;
					if (!Read(c, runs.aRun[r], 0, span.nLen))
					{
						return false;
					}
					double*	pValue	= aaValue[c].GetData();
					if (!Segments(Single(c), &pValue, &abAcc[c], &apRuns[c], span))
					{
						return false;
					}
				}
				main.aanOwn[c][0]	= -1;
				main.aanOwn[c][1]	= -1;
			}
			bOwn = false;
		}
		for (int64_t s = 0; s < aSpan.GetSize() && !bCancel.load(); ++s)
		{
			const Span&		span	= aSpan[s];
			if (span.nLen >= HS_SEISMIC_MIN_POINTS)
			{
				if (!HsParallelInvoke(nComp, nInner, [&](int64_t c, int)
				{
					return Read(static_cast<int>(c), apRuns[c]->aRun[span.anRun[c]], span.anTop[c], span.nLen);
				}))
				{
					return false;
				}
				double*	apValue[3]	= {};
				for (int c = 0; c < nComp; ++c)
				{
					apValue[c] = aaValue[c].GetData();
				}
				// 欠測の点が成分で違うと、成分ごとの区切りと合成の区切りが違う
				bool	bSame	= true;
				for (int64_t i = 0; bOwn && bSame && i < span.nLen; ++i)
				{
					const bool	b	= std::isfinite(apValue[0][i]);
					bSame = std::isfinite(apValue[1][i]) == b && std::isfinite(apValue[2][i]) == b;
				}
				Job	now	= main;
				for (int c = 0; !bSame && c < 3; ++c)
				{
					if (!aCopy.SetSize(span.nLen))
					{
						return false;
					}
					std::memcpy(aCopy.GetData(), apValue[c], static_cast<size_t>(span.nLen) * sizeof(double));
					double*	pValue	= aCopy.GetData();
					Span	one;
					one.anRun[0]	= span.anRun[c];
					one.nLen		= span.nLen;
					if (!Segments(Single(c), &pValue, &abAcc[c], &apRuns[c], one))
					{
						return false;
					}
					now.aanOwn[c][0]	= -1;
					now.aanOwn[c][1]	= -1;
				}
				if (!Segments(now, apValue, abAcc, apRuns, span))
				{
					return false;
				}
			}
			nDone.fetch_add(span.nLen * nComp, std::memory_order_relaxed);
		}
		return true;
	};
	// 作業域の見積りと、仕事の量(点数)。大きいものから始める
	CHsArray<int64_t>	aBytes;
	CHsArray<int64_t>	aLoad;
	CHsArray<int64_t>	aOrder;
	if (!aBytes.SetSize(nJobs) || !aLoad.SetSize(nJobs) || !aOrder.SetSize(nJobs))
	{
		return EHsImportResult::NoMemory;
	}
	for (int64_t j = 0; j < nJobs; ++j)
	{
		const Job&	job		= m_aJob[j];
		int64_t		nLen	= 0;		// 一番長い並び
		double		dRate	= 0.0;
		const int	nComp	= job.anSrc[1] >= 0 ? 3 : 1;
		for (int c = 0; c < nComp; ++c)
		{
			const Runs&	runs	= m_aRuns[job.anSrc[c]];
			for (int64_t r = 0; r < runs.aRun.GetSize(); ++r)
			{
				nLen		= std::max(nLen, runs.aRun[r].nLen);
				dRate		= std::max(dRate, runs.aRun[r].dRate);
				aLoad[j]	+= runs.aRun[r].nLen;
			}
		}
		// 読んだ値が成分ごと、変位(合成の作業域)と FFT の作業域(0 を足した点数)が同時に動くスレッドごと
		const double	dPad	= std::min(8.0e6, std::max(4.0 * m_set.dLowCutSec, 30.0) * dRate);
		const int64_t	nFft	= std::max(nLen + static_cast<int64_t>(dPad), nLen + nLen / 10);
		const int	nAtOnce	= std::min(nInner, nComp);
		aBytes[j]	= (nLen * (nComp + nAtOnce) + nFft * nAtOnce) * 8;
		aOrder[j]	= j;
		gate.nLimit	= std::clamp(aBytes[j] * CALC_AT_ONCE, gate.nLimit, CALC_MEMORY_MAX);
	}
	std::stable_sort(aOrder.GetData(), aOrder.GetData() + nJobs,
		[&aLoad](int64_t a, int64_t b) { return aLoad[a] > aLoad[b]; });
	const auto	Work	= [&](int64_t i, int) -> bool
	{
		if (bCancel.load())
		{
			return false;
		}
		const int64_t	j	= aOrder[i];
		gate.Acquire(aBytes[j]);
		const bool	bOk	= Calc(m_aJob[j]);
		gate.Release(aBytes[j]);
		if (!bOk)
		{
			bNoMemory	= true;
			bCancel		= true;
		}
		return bOk;
	};

	// スレッドに分ける。呼び出し元は、進捗を通知しながら待つ=====================================
	if (!pProgress)
	{
		HsParallelInvoke(nJobs, nUse, Work);
	}
	else
	{
		std::mutex				lock;
		std::condition_variable	cv;
		bool					bFinished	= false;
		const auto	Notify	= [&]
		{
			const double	dRatio	= static_cast<double>(nDone.load()) / static_cast<double>(std::max<int64_t>(1, nPoints));
			if (!bCancel.load() && !pProgress->OnProgress(
				nDoneBase + static_cast<int64_t>(static_cast<double>(nSpan) * std::min(1.0, dRatio)), nTotal))
			{
				bCancel = true;
			}
		};
		Notify();
		std::thread	thread;
		try
		{
			thread = std::thread([&]
			{
				HsParallelInvoke(nJobs, nUse, Work);
				const std::lock_guard<std::mutex>	guard(lock);
				bFinished = true;
				cv.notify_all();
			});
		}
		catch (const std::system_error&)		// 資源の不足。このスレッドで計算する
		{
			HsParallelInvoke(nJobs, nUse, Work);
			bFinished = true;
		}
		std::unique_lock<std::mutex>	guard(lock);
		while (!cv.wait_for(guard, std::chrono::milliseconds(100), [&] { return bFinished; }))
		{
			guard.unlock();
			Notify();
			guard.lock();
		}
		guard.unlock();
		if (thread.joinable())
		{
			thread.join();
		}
	}
	return bNoMemory ? EHsImportResult::NoMemory : bCancel ? EHsImportResult::Canceled : EHsImportResult::Ok;
}
}
