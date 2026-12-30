//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsBlosc2.cpp
//	目的		:	TMD のデータ部の BLOSC2 による圧縮と展開(試作)
//	作成		:	2026/12/28	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "lib/HsMeas/HsBlosc2.h"

#include "lib/HsMeas/HsDataGroup.h"

#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <type_traits>

#include <blosc2.h>

#include "lib/HsMeas/HsTmdFormat.h"
#include "lib/base/HsCrc32.h"
#include "lib/base/HsParallel.h"

namespace
{
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	圧縮と展開の定数
	//-----------------------------------------------------------------------------------------------------------------
	constexpr int64_t	BATCH_SIZE		= 64 * 1024 * 1024;	// まとめて処理する展開後の大きさの目安 [byte]
	constexpr int64_t	SET_WIDTH		= 64;				// 1回の仕事で扱う、隣り合う列の幅の合計の上限 [byte]
	constexpr int64_t	BLOCK_SIZE_MAX	= 192 * 1024 * 1024;	// 保存する行ブロックの展開後の大きさの上限 [byte]
	constexpr int64_t	TILE_ROWS		= 1024;				// 列の振り分けを区切る行数。キャッシュに載せるため
	constexpr int		WIDTH_KINDS		= 4;				// 列の幅の種類(1, 2, 4, 8)
	constexpr int		CLEVEL			= 1;				// ZSTD の圧縮レベル
	// Auto の見積もりは、ESTIMATE_PERIOD 行ごとに先頭の ESTIMATE_ROWS 行だけを調べる(全部を調べると圧縮より遅い)
	constexpr int64_t	ESTIMATE_PERIOD	= 2048;
	constexpr int64_t	ESTIMATE_ROWS	= 128;

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	1回の仕事で扱う、隣り合う列の組
	//-----------------------------------------------------------------------------------------------------------------
	struct ColumnSet
	{
		int64_t	nFirst	= 0;	// 最初の列
		int64_t	nCount	= 0;	// 列の数
		int64_t	nWidth	= 0;	// 幅の合計 [byte]
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MakeColumnSets
	// [機能]	列を、幅の合計が SET_WIDTH 以下の隣り合う組に分ける
	// [引数]	pdwWidth	: 列ごとの幅
	//			nColumns	: 列の数
	//			aSet		: 組の出力先
	// [戻値]	true:成功、false:確保の失敗
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool MakeColumnSets(const uint32_t* pdwWidth, int64_t nColumns, CHsArray<ColumnSet>& aSet)
	{
		ColumnSet	set;
		for (int64_t i = 0; i < nColumns; ++i)
		{
			if (set.nCount > 0 && set.nWidth + pdwWidth[i] > SET_WIDTH)
			{
				if (aSet.Add(set) < 0)
				{
					return false;
				}
				set = { i, 0, 0 };
			}
			++set.nCount;
			set.nWidth += pdwWidth[i];
		}
		return aSet.Add(set) >= 0;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MaxSetWidth
	// [機能]	組の幅の合計の最大を返す
	// [引数]	aSet	: 列の組
	// [戻値]	幅の合計の最大 [byte]
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int64_t MaxSetWidth(const CHsArray<ColumnSet>& aSet)
	{
		int64_t	nMax	= 0;
		for (int64_t i = 0; i < aSet.GetSize(); ++i)
		{
			nMax = std::max(nMax, aSet[i].nWidth);
		}
		return nMax;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	WidthKind
	// [機能]	列の幅の種類の番号を返す
	// [引数]	dwWidth	: 列の幅(1, 2, 4, 8)
	// [戻値]	0～3
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int WidthKind(uint32_t dwWidth)
	{
		return dwWidth == 1 ? 0 : dwWidth == 2 ? 1 : dwWidth == 4 ? 2 : 3;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CopyStrided
	// [機能]	幅 W の値を、間隔を変えながら nRows 個写す
	// [引数]	pSrc		: 元の先頭
	//			nSrcStride	: 元の値の間隔 [byte]
	//			pDst		: 先の先頭
	//			nDstStride	: 先の値の間隔 [byte]
	//			nRows		: 個数
	// [戻値]	なし
	// [備考]	幅を定数にすると、1個の写しが1命令になる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	template <int W>
	void CopyStrided(const uint8_t* pSrc, int64_t nSrcStride, uint8_t* pDst, int64_t nDstStride, int64_t nRows)
	{
		for (int64_t i = 0; i < nRows; ++i)
		{
			std::memcpy(pDst + i * nDstStride, pSrc + i * nSrcStride, W);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CopyColumn
	// [機能]	列の幅に合った CopyStrided を呼ぶ
	// [引数]	dwWidth		: 列の幅
	//			ほかは CopyStrided と同じ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void CopyColumn(uint32_t dwWidth, const uint8_t* pSrc, int64_t nSrcStride, uint8_t* pDst, int64_t nDstStride, int64_t nRows)
	{
		switch (dwWidth)
		{
		case 1:		CopyStrided<1>(pSrc, nSrcStride, pDst, nDstStride, nRows);	break;
		case 2:		CopyStrided<2>(pSrc, nSrcStride, pDst, nDstStride, nRows);	break;
		case 4:		CopyStrided<4>(pSrc, nSrcStride, pDst, nDstStride, nRows);	break;
		default:	CopyStrided<8>(pSrc, nSrcStride, pDst, nDstStride, nRows);	break;
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ZigZag
	// [機能]	差分を、0 に近い値ほど小さい符号なしの値にする
	// [引数]	d	: 差分(2の補数)
	// [戻値]	(d << 1) ^ (d >> (n - 1))。右は算術シフト
	// [備考]	符号なしの演算だけで行う
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	template <class T>
	T ZigZag(T d)
	{
		const T	sign	= static_cast<T>(T(0) - static_cast<T>(d >> (sizeof(T) * 8 - 1)));	// 負なら全部のbitが 1
		return static_cast<T>(static_cast<T>(d << 1) ^ sign);
	}

	// ZigZag の逆
	template <class T>
	T UnZigZag(T z)
	{
		return static_cast<T>(static_cast<T>(z >> 1) ^ static_cast<T>(T(0) - static_cast<T>(z & 1)));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	EncodeT
	// [機能]	値の列を、差分をジグザグにした列にする
	// [引数]	nFilter	: HS_TMD_FILTER_DELTA1 か DELTA2
	//			pSrc	: 元の値の列
	//			pDst	: 出力先
	//			nRows	: 個数
	// [戻値]	なし
	// [備考]	幅と同じ大きさの符号なし整数として、2^n を法に引く。実数の型も同じ
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	template <class T>
	void EncodeT(int nFilter, const uint8_t* pSrc, uint8_t* pDst, int64_t nRows)
	{
		T	prev	= 0;
		T	prevDiff	= 0;
		for (int64_t i = 0; i < nRows; ++i)
		{
			T	value;
			std::memcpy(&value, pSrc + i * sizeof(T), sizeof(T));
			const T	diff	= static_cast<T>(value - prev);
			const T	out		= ZigZag<T>(nFilter == HS_TMD_FILTER_DELTA1 ? diff : static_cast<T>(diff - prevDiff));
			std::memcpy(pDst + i * sizeof(T), &out, sizeof(T));
			prev		= value;
			prevDiff	= diff;
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	DecodeT
	// [機能]	EncodeT の列を、その場で元の値に戻す
	// [引数]	nFilter	: HS_TMD_FILTER_DELTA1 か DELTA2
	//			p		: 列
	//			nRows	: 個数
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	template <class T>
	void DecodeT(int nFilter, uint8_t* p, int64_t nRows)
	{
		T	value	= 0;
		T	diff	= 0;
		for (int64_t i = 0; i < nRows; ++i)
		{
			T	z;
			std::memcpy(&z, p + i * sizeof(T), sizeof(T));
			diff	= nFilter == HS_TMD_FILTER_DELTA1 ? UnZigZag<T>(z) : static_cast<T>(diff + UnZigZag<T>(z));
			value	= static_cast<T>(value + diff);
			std::memcpy(p + i * sizeof(T), &value, sizeof(T));
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	EstimateT
	// [機能]	圧縮せずに、前処理を1つ選ぶ
	// [引数]	p		: 元の値の列
	//			nRows	: 個数
	// [戻値]	HS_TMD_FILTER_xxx
	// [備考]	ジグザグにした値の有効bit長の合計が最小のもの(同じなら番号の小さい方)。1回の走査で3つとも求める。
	//			調べるのは一定の間隔の区間だけで、区間の先頭の差分には直前の行の値を使う
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	template <class T>
	int EstimateT(const uint8_t* p, int64_t nRows)
	{
		int64_t		anBits[3]	= {};
		const auto	Get			= [p](int64_t i)
		{
			T	value;
			std::memcpy(&value, p + i * sizeof(T), sizeof(T));
			return value;
		};
		for (int64_t nTop = 0; nTop < nRows; nTop += ESTIMATE_PERIOD)
		{
			T	prev		= nTop > 0 ? Get(nTop - 1) : T(0);
			T	prevDiff	= nTop > 0 ? static_cast<T>(prev - Get(nTop - 2)) : T(0);
			for (int64_t i = nTop; i < std::min(nRows, nTop + ESTIMATE_ROWS); ++i)
			{
				const T	value	= Get(i);
				const T	diff	= static_cast<T>(value - prev);
				anBits[0]	+= std::bit_width(ZigZag<T>(value));
				anBits[1]	+= std::bit_width(ZigZag<T>(diff));
				anBits[2]	+= std::bit_width(ZigZag<T>(static_cast<T>(diff - prevDiff)));
				prev		= value;
				prevDiff	= diff;
			}
		}
		int	nBest	= 0;
		for (int i = 1; i < 3; ++i)
		{
			if (anBits[i] < anBits[nBest])
			{
				nBest = i;
			}
		}
		return nBest;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	WithWidth
	// [機能]	列の幅と同じ大きさの符号なし整数の型で、処理を呼ぶ
	// [引数]	dwWidth	: 列の幅(1, 2, 4, 8)
	//			func	: 型の値を受け取る処理
	// [戻値]	func の戻値
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	template <class FUNC>
	auto WithWidth(uint32_t dwWidth, FUNC func)
	{
		switch (dwWidth)
		{
		case 1:		return func(uint8_t());
		case 2:		return func(uint16_t());
		case 4:		return func(uint32_t());
		}
		return func(uint64_t());
	}

	// 列の幅に合った EncodeT を呼ぶ
	void Encode(uint32_t dwWidth, int nFilter, const uint8_t* pSrc, uint8_t* pDst, int64_t nRows)
	{
		WithWidth(dwWidth, [&](auto t) { EncodeT<decltype(t)>(nFilter, pSrc, pDst, nRows); });
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	InitBlosc2
	// [機能]	blosc2 を最初の1回だけ初期化する
	// [引数]	なし
	// [戻値]	なし
	// [備考]	関数内の静的変数の初期化はスレッド安全
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void InitBlosc2()
	{
		static const bool	bInit	= (blosc2_init(), true);
		static_cast<void>(bInit);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	CContextsクラスの宣言、スレッドと列の幅ごとの blosc2 のコンテキスト
	// [備考]	コンテキストは最初に使うときに作り、破棄でまとめて解放する。コピー禁止
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CContexts
	{
	public:
		CContexts() = default;
		CContexts(const CContexts&) = delete;
		CContexts& operator=(const CContexts&) = delete;
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CContexts::~CContexts
		// [機能]	作ったコンテキストを全部解放する
		// [引数]	なし
		// [戻値]	なし
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		~CContexts()
		{
			for (int64_t i = 0; i < m_apContext.GetSize(); ++i)
			{
				if (m_apContext[i])
				{
					blosc2_free_ctx(m_apContext[i]);
				}
			}
		}
		bool	SetThreads(int nThreads)	{ return m_apContext.SetSize(int64_t(nThreads) * WIDTH_KINDS);	}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CContexts::Compressor
		// [機能]	圧縮のコンテキストを返す
		// [引数]	nThread	: スレッドの番号
		//			dwWidth	: 列の幅(typesize)
		// [戻値]	コンテキスト。作れなければ nullptr
		// [備考]	ZSTD、フィルターは shuffle(byte 単位)だけ
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		blosc2_context* Compressor(int nThread, uint32_t dwWidth)
		{
			blosc2_context*&	p	= m_apContext[nThread * WIDTH_KINDS + WidthKind(dwWidth)];
			if (!p)
			{
				blosc2_cparams	params	= BLOSC2_CPARAMS_DEFAULTS;
				params.compcode		= BLOSC_ZSTD;
				params.clevel		= CLEVEL;
				params.typesize		= static_cast<int32_t>(dwWidth);
				params.nthreads		= 1;
				std::memset(params.filters, 0, sizeof(params.filters));
				params.filters[BLOSC2_MAX_FILTERS - 1] = BLOSC_SHUFFLE;
				p = blosc2_create_cctx(params);
			}
			return p;
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CContexts::Decompressor
		// [機能]	展開のコンテキストを返す
		// [引数]	nThread	: スレッドの番号
		// [戻値]	コンテキスト。作れなければ nullptr
		// [備考]	展開は列の幅によらないので、スレッドごとに1つ
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		blosc2_context* Decompressor(int nThread)
		{
			blosc2_context*&	p	= m_apContext[nThread * WIDTH_KINDS];
			if (!p)
			{
				blosc2_dparams	params	= BLOSC2_DPARAMS_DEFAULTS;
				params.nthreads = 1;
				p = blosc2_create_dctx(params);
			}
			return p;
		}

	private:
		CHsArray<blosc2_context*>	m_apContext;	// スレッド × 幅の種類
	};

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	圧縮と展開で共通の、ブロックと列の配置
	//-----------------------------------------------------------------------------------------------------------------
	struct Layout
	{
		int64_t			nRows		= 0;		// ステップ数
		int64_t			nStepSize	= 0;		// 出力の1ステップの大きさ [byte]
		int64_t			nBlockRows	= 0;		// 行ブロックの行数
		int64_t			nColumns	= 0;		// 列の数
		const uint32_t*	pdwWidth	= nullptr;	// 列ごとの幅
		CHsArray<ColumnSet>	aSet;					// 列の組
		CHsInt64Array	anColumnPos;			// 出力の1ステップ内の、列の位置

		// 行ブロックの数
		int64_t	BlockCount() const				{ return (nRows + nBlockRows - 1) / nBlockRows;				}
		// 行ブロックの行数(最後は端数)
		int64_t	RowsOf(int64_t nBlock) const	{ return std::min(nBlockRows, nRows - nBlock * nBlockRows);	}
		// まとめて処理する行ブロックの数
		int64_t	BatchBlocks() const				{ return std::max<int64_t>(1, BATCH_SIZE / (nBlockRows * nStepSize));	}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	Layout::Make
		// [機能]	列の組と、列の位置を作る
		// [引数]	なし
		// [戻値]	true:成功、false:確保の失敗
		// [備考]	nColumns と pdwWidth を設定してから呼ぶ
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		bool Make()
		{
			if (!anColumnPos.SetSize(nColumns) || !MakeColumnSets(pdwWidth, nColumns, aSet))
			{
				return false;
			}
			int64_t	nPos	= 0;
			for (int64_t i = 0; i < nColumns; ++i)
			{
				anColumnPos[i] = nPos;
				nPos += pdwWidth[i];
			}
			nStepSize = nPos;
			return true;
		}
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	UseThreads
	// [機能]	使うスレッド数を返す
	// [引数]	option	: 指定
	//			nTasks	: 仕事の数
	// [戻値]	スレッド数。仕事の数より多くしない
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int UseThreads(const HsBlosc2Option& option, int64_t nTasks)
	{
		const int	nThreads	= option.nThreads > 0 ? option.nThreads : HsGetThreadCount();
		return static_cast<int>(std::min<int64_t>(nThreads, std::max<int64_t>(1, nTasks)));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	RunTasks
	// [機能]	並列の処理を行って、かかった時間を足す
	// [引数]	option		: 指定。pdCodecSec があれば時間を足す
	//			ほかは HsParallelFor と同じ
	// [戻値]	HsParallelFor の戻値
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool RunTasks(const HsBlosc2Option& option, int64_t nTasks, int nThreads, bool (*pFunc)(void*, int64_t, int), void* pArg)
	{
		const auto	start	= std::chrono::steady_clock::now();
		const bool	bOk		= HsParallelFor(nTasks, nThreads, pFunc, pArg);
		if (option.pdCodecSec)
		{
			*option.pdCodecSec += std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
		}
		return bOk;
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	圧縮の仕事で共有する値
	//-----------------------------------------------------------------------------------------------------------------
	struct CompressJob
	{
		Layout					layout;					// ブロックと列の配置
		const HsBlosc2Source*	pSource		= nullptr;	// 元のデータ
		EHsBlosc2Delta			eDelta		= EHsBlosc2Delta::Auto;	// 差分の選び方
		int64_t					nFirstBlock	= 0;		// まとまりの最初の行ブロック
		CHsInt64Array			anSlotPos;				// 行ブロックの出力の中の、列の位置
		int64_t					nSlotSize	= 0;		// 1行ブロックの出力の大きさ [byte]
		CHsByteArray			abOut;					// まとまりの圧縮結果
		CHsByteArray			abWork;					// スレッドごとの作業領域
		int64_t					nGather		= 0;		// 作業領域のうち、集めた列の大きさ
		int64_t					nColumnSize	= 0;		// 作業領域のうち、差分の列の大きさ
		int64_t					nThreadSize	= 0;		// 1スレッドの作業領域の大きさ
		HSS_TMD_BLOCK_INDEX*	pIndex		= nullptr;	// このグループの索引。大きさと差分の有無を仕事が書く
		CContexts*				pContexts	= nullptr;	// 圧縮のコンテキスト
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CompressTask
	// [機能]	1つの行ブロックの、1つの列の組を圧縮する
	// [引数]	pArg	: CompressJob
	//			nTask	: まとまりの中の行ブロック × 組の数 + 組
	//			nThread	: スレッドの番号
	// [戻値]	true:成功、false:圧縮の失敗
	// [備考]	行を順に読んで各列に振り分けてから、列ごとに圧縮する
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool CompressTask(void* pArg, int64_t nTask, int nThread)
	{
		CompressJob&			job		= *static_cast<CompressJob*>(pArg);
		const Layout&			layout	= job.layout;
		const HsBlosc2Source&	source	= *job.pSource;
		const int64_t			nLocal	= nTask / layout.aSet.GetSize();
		const ColumnSet&			set	= layout.aSet[nTask % layout.aSet.GetSize()];
		const int64_t			nBlock	= job.nFirstBlock + nLocal;
		const int64_t			nRows	= layout.RowsOf(nBlock);
		uint8_t*				pGather	= job.abWork.GetData() + nThread * job.nThreadSize;
		uint8_t*				pDiff	= pGather + job.nGather;
		uint8_t*				pAlt	= pDiff + job.nColumnSize;
		const int64_t			nBase	= layout.anColumnPos[set.nFirst];

		// 列に振り分ける-------------------------------------------------------------------------------
		for (int64_t nTop = 0; nTop < nRows; nTop += TILE_ROWS)
		{
			const int64_t	nCount	= std::min(TILE_ROWS, nRows - nTop);
			const uint8_t*	pStep	= source.pTop + (nBlock * layout.nBlockRows + nTop) * source.nStride;
			for (int64_t c = set.nFirst; c < set.nFirst + set.nCount; ++c)
			{
				const uint32_t	dwWidth	= source.pdwWidth[c];
				CopyColumn(dwWidth, pStep + source.pdwOffset[c], source.nStride,
					pGather + (layout.anColumnPos[c] - nBase) * nRows + nTop * dwWidth, dwWidth, nCount);
			}
		}

		// 列ごとに圧縮する-----------------------------------------------------------------------------
		for (int64_t c = set.nFirst; c < set.nFirst + set.nCount; ++c)
		{
			const uint32_t	dwWidth		= source.pdwWidth[c];
			const int32_t	nRaw		= static_cast<int32_t>(nRows * dwWidth);
			const uint8_t*	pRaw		= pGather + (layout.anColumnPos[c] - nBase) * nRows;
			uint8_t*		pOut		= job.abOut.GetData() + nLocal * job.nSlotSize + job.anSlotPos[c];
			blosc2_context*	pContext	= job.pContexts->Compressor(nThread, dwWidth);
			if (!pContext)
			{
				return false;
			}
			// 指定の前処理をして pDst に圧縮する。失敗は 0 以下
			const auto	Compress	= [&](int nFilter, uint8_t* pDst)
			{
				const uint8_t*	pSrc	= pRaw;
				if (nFilter != HS_TMD_FILTER_NONE)
				{
					Encode(dwWidth, nFilter, pRaw, pDiff, nRows);
					pSrc = pDiff;
				}
				return blosc2_compress_ctx(pContext, pSrc, nRaw, pDst, nRaw + BLOSC2_MAX_OVERHEAD);
			};
			int	nFilter	= HS_TMD_FILTER_NONE;
			switch (job.eDelta)
			{
			case EHsBlosc2Delta::Auto:
				nFilter = WithWidth(dwWidth, [&](auto t) { return EstimateT<decltype(t)>(pRaw, nRows); });
				break;
			case EHsBlosc2Delta::First:		nFilter = HS_TMD_FILTER_DELTA1;		break;
			case EHsBlosc2Delta::Second:	nFilter = HS_TMD_FILTER_DELTA2;		break;
			case EHsBlosc2Delta::Best:
			case EHsBlosc2Delta::Off:		break;
			}
			int	nSize	= Compress(nFilter, pOut);
			if (nSize <= 0)
			{
				return false;
			}
			// 残りの2つも圧縮して、小さい方を残す
			if (job.eDelta == EHsBlosc2Delta::Best)
			{
				for (const int nTry : { HS_TMD_FILTER_DELTA1, HS_TMD_FILTER_DELTA2 })
				{
					const int	nTrySize	= Compress(nTry, pAlt);
					if (nTrySize <= 0)
					{
						return false;
					}
					if (nTrySize < nSize)
					{
						std::memcpy(pOut, pAlt, static_cast<size_t>(nTrySize));
						nSize	= nTrySize;
						nFilter	= nTry;
					}
				}
			}
			HSS_TMD_BLOCK_INDEX&	index	= job.pIndex[nBlock * layout.nColumns + c];
			index.dwSize	= static_cast<uint32_t>(nSize);
			index.dwCrc32	= HsCrc32(pOut, nSize);
			index.ucFilter	= static_cast<uint8_t>(nFilter);
		}
		return true;
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	展開の仕事で共有する値
	//-----------------------------------------------------------------------------------------------------------------
	struct DecompressJob
	{
		Layout						layout;					// ブロックと列の配置
		int64_t						nFirstBlock	= 0;		// まとまりの最初の行ブロック
		const HSS_TMD_BLOCK_INDEX*	pIndex		= nullptr;	// このグループの索引
		CHsByteArray				abIn;					// まとまりの圧縮データ
		uint64_t					qwInTop		= 0;		// abIn の先頭の、データ部の中の位置
		uint8_t*					pData		= nullptr;	// 展開先の全体
		CHsByteArray				abWork;					// スレッドごとの作業領域
		int64_t						nThreadSize	= 0;		// 1スレッドの作業領域の大きさ
		std::atomic<bool>			bNoMemory{ false };		// true:失敗の原因はメモリ不足
		CContexts*					pContexts	= nullptr;	// 展開のコンテキスト
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CheckChunk
	// [機能]	圧縮データの先頭が、このプログラムの書いた形であることを確かめる
	// [引数]	pChunk	: 圧縮データ
	//			dwSize	: 索引の大きさ。BLOSC_EXTENDED_HEADER_LENGTH 以上
	//			nRaw	: 展開後の大きさ
	//			dwWidth	: 列の幅
	// [戻値]	true:正しい
	// [備考]	壊れたファイルが、ほかのコーデックやフィルター(プラグインを含む)を動かさないようにする
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool CheckChunk(const uint8_t* pChunk, uint32_t dwSize, int32_t nRaw, uint32_t dwWidth)
	{
		// blosc2 の拡張ヘッダー: [2]フラグ、[3]typesize、[16..21]フィルター、[22]コーデック、[31]blosc2 のフラグ
		constexpr uint8_t	FLAG_EXTENDED	= 0x05;		// shuffle と bitshuffle の両方が立つと拡張ヘッダー
		constexpr uint8_t	FLAG_MEMCPYED	= 0x02;		// 圧縮せずに写したデータ
		constexpr int		ZSTD_FORMAT		= 4;		// フラグの上位3bit
		constexpr uint8_t	SPECIAL_ZERO	= 0x10;		// 全部 0 のデータ
		const uint8_t	ucFlags		= pChunk[2];
		const uint8_t	ucSpecial	= pChunk[31];
		if ((ucFlags & FLAG_EXTENDED) != FLAG_EXTENDED || pChunk[3] != dwWidth
			|| ((ucFlags & FLAG_MEMCPYED) == 0 && (ucFlags >> 5) != ZSTD_FORMAT)
			|| (ucSpecial != 0 && ucSpecial != SPECIAL_ZERO) || pChunk[22] != BLOSC_ZSTD)
		{
			return false;
		}
		for (int i = 16; i < 31; ++i)
		{
			if (i != 22 && pChunk[i] != (i == 21 ? BLOSC_SHUFFLE : 0))
			{
				return false;
			}
		}
		// 大きさ-----------------------------------------------------------------------------------
		int32_t	nBytes = 0, nCompressed = 0, nBlockSize = 0;
		return blosc2_cbuffer_sizes(pChunk, &nBytes, &nCompressed, &nBlockSize) >= 0 && nBytes == nRaw
			&& nCompressed == static_cast<int32_t>(dwSize) && nBlockSize > 0 && nBlockSize <= nRaw
			&& nBlockSize % static_cast<int32_t>(dwWidth) == 0;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	DecompressTask
	// [機能]	1つの行ブロックの、1つの列の組を展開して、展開先の行に振り分ける
	// [引数]	pArg	: DecompressJob
	//			nTask	: まとまりの中の行ブロック × 組の数 + 組
	//			nThread	: スレッドの番号
	// [戻値]	true:成功、false:壊れているか、メモリ不足
	// [備考]	索引の大きさと位置は、呼び出し元で確かめてある
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool DecompressTask(void* pArg, int64_t nTask, int nThread)
	{
		DecompressJob&	job		= *static_cast<DecompressJob*>(pArg);
		const Layout&	layout	= job.layout;
		const ColumnSet&	set	= layout.aSet[nTask % layout.aSet.GetSize()];
		const int64_t	nBlock	= job.nFirstBlock + nTask / layout.aSet.GetSize();
		const int64_t	nRows	= layout.RowsOf(nBlock);
		uint8_t*		pGather	= job.abWork.GetData() + nThread * job.nThreadSize;
		const int64_t	nBase	= layout.anColumnPos[set.nFirst];
		blosc2_context*	pContext	= job.pContexts->Decompressor(nThread);
		if (!pContext)
		{
			job.bNoMemory = true;
			return false;
		}

		// 列ごとに展開する-----------------------------------------------------------------------------
		for (int64_t c = set.nFirst; c < set.nFirst + set.nCount; ++c)
		{
			const HSS_TMD_BLOCK_INDEX&	index	= job.pIndex[nBlock * layout.nColumns + c];
			const uint32_t	dwWidth	= layout.pdwWidth[c];
			const int32_t	nRaw	= static_cast<int32_t>(nRows * dwWidth);
			const uint8_t*	pChunk	= job.abIn.GetData() + (index.qwOffset - job.qwInTop);
			uint8_t*		pColumn	= pGather + (layout.anColumnPos[c] - nBase) * nRows;
			if (HsCrc32(pChunk, index.dwSize) != index.dwCrc32 || !CheckChunk(pChunk, index.dwSize, nRaw, dwWidth))
			{
				return false;
			}
			const int	nResult	= blosc2_decompress_ctx(pContext, pChunk, static_cast<int32_t>(index.dwSize), pColumn, nRaw);
			if (nResult != nRaw)
			{
				if (nResult == BLOSC2_ERROR_MEMORY_ALLOC)
				{
					job.bNoMemory = true;
				}
				return false;
			}
			if (index.ucFilter != HS_TMD_FILTER_NONE)
			{
				WithWidth(dwWidth, [&](auto t) { DecodeT<decltype(t)>(index.ucFilter, pColumn, nRows); });
			}
		}

		// 行に振り分ける-------------------------------------------------------------------------------
		for (int64_t nTop = 0; nTop < nRows; nTop += TILE_ROWS)
		{
			const int64_t	nCount	= std::min(TILE_ROWS, nRows - nTop);
			uint8_t*		pStep	= job.pData + (nBlock * layout.nBlockRows + nTop) * layout.nStepSize;
			for (int64_t c = set.nFirst; c < set.nFirst + set.nCount; ++c)
			{
				const uint32_t	dwWidth	= layout.pdwWidth[c];
				CopyColumn(dwWidth, pGather + (layout.anColumnPos[c] - nBase) * nRows + nTop * dwWidth, dwWidth,
					pStep + layout.anColumnPos[c], layout.nStepSize, nCount);
			}
		}
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	WriteAll
	// [機能]	ファイルに書き、全部書けたかを返す
	// [引数]	file	: 出力先
	//			p		: 書くデータ
	//			nSize	: 大きさ [byte]
	// [戻値]	true:成功
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool WriteAll(CHsFile& file, const void* p, int64_t nSize)
	{
		return file.Write(p, nSize) == nSize;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ReadAll
	// [機能]	ファイルから読み、全部読めたかを返す
	// [引数]	file	: 読込み元
	//			p		: 読込み先
	//			nSize	: 大きさ [byte]
	// [戻値]	true:成功
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool ReadAll(CHsFile& file, void* p, int64_t nSize)
	{
		return file.Read(p, nSize) == nSize;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	IsZero
	// [機能]	予約の欄が全部 0 かを調べる
	// [引数]	p		: 欄
	//			nSize	: 大きさ [byte]
	// [戻値]	true:全部 0
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool IsZero(const void* p, size_t nSize)
	{
		const uint8_t*	pByte	= static_cast<const uint8_t*>(p);
		for (size_t i = 0; i < nSize; ++i)
		{
			if (pByte[i] != 0)
			{
				return false;
			}
		}
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	PackTable
	// [機能]	読み飛ばす余りのある表を、隙間のない表に詰め直す
	// [引数]	pDst	: 詰める先。pSrc より後ろでないこと
	//			pSrc	: 元の表
	//			nStride	: 元の1項目の大きさ [byte]
	//			nSize	: 残す大きさ [byte]。nStride 以下
	//			nCount	: 項目の数
	// [戻値]	なし
	// [備考]	版2の構造体は、後ろに欄が足されることがある
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void PackTable(uint8_t* pDst, const uint8_t* pSrc, int64_t nStride, int64_t nSize, int64_t nCount)
	{
		for (int64_t i = 0; i < nCount; ++i)
		{
			std::memmove(pDst + i * nSize, pSrc + i * nStride, static_cast<size_t>(nSize));
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CheckIndex
	// [機能]	索引の全部の項目を確かめて、全列がそろっている行ブロックの数を求める
	// [引数]	layout		: ブロックと列の配置
	//			pIndex		: 索引
	//			nEntries	: 索引の項目の数
	//			qwNext		: 最初の圧縮データがあるはずの位置。最後の圧縮データの次の位置を返す
	//			qwPartSize	: データ部の大きさ
	//			nBlocks		: 先頭から、ファイルに全部入っている行ブロックの数の出力先
	// [戻値]	true:正しい、false:壊れている
	// [備考]	圧縮データは索引の順に隙間なく並ぶ。ファイルの終わりを超えるのは、途中で切れたものとする
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool CheckIndex(const Layout& layout, const HSS_TMD_BLOCK_INDEX* pIndex, int64_t nEntries, uint64_t& qwNext,
		uint64_t qwPartSize, int64_t& nBlocks)
	{
		nBlocks = layout.BlockCount();
		for (int64_t i = 0; i < nEntries; ++i)
		{
			const HSS_TMD_BLOCK_INDEX&	index	= pIndex[i];
			const int64_t				nBlock	= i / layout.nColumns;
			const int64_t				nRaw	= layout.RowsOf(nBlock) * layout.pdwWidth[i % layout.nColumns];
			if (index.qwOffset != qwNext || index.dwSize < BLOSC_EXTENDED_HEADER_LENGTH
				|| index.dwSize > static_cast<uint64_t>(nRaw) + BLOSC2_MAX_OVERHEAD || index.ucFilter > HS_TMD_FILTER_DELTA2
				|| !IsZero(index.ucReserved, sizeof(index.ucReserved)))
			{
				return false;
			}
			qwNext += index.dwSize;
			if (qwNext > qwPartSize)
			{
				nBlocks = std::min(nBlocks, nBlock);
			}
		}
		return true;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsBlockCheckHeader
// [機能]	データ部の先頭の構造体を調べる
// [引数]	header	: 読んだ構造体
// [戻値]	Ok、Corrupt:識別の文字、大きさ、数が不正、Unsupported:版が新しい
// [備考]	索引の数と CRC は、呼び出し側で調べる(メモリ専用のグループのイメージは索引がない)。
//			ファイルの版との対応も呼び出し側で調べる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsBlosc2Result HsBlockCheckHeader(const HSS_TMD_BLOCK_HEADER& header)
{
	if (std::memcmp(header.szMagic, HS_TMD_BLOCK_MAGIC, sizeof(header.szMagic)) != 0 || header.wVersion == 0)
	{
		return EHsBlosc2Result::Corrupt;
	}
	// 新しい版は、以降の構造が分からない
	if (header.wVersion > HS_TMD_BLOCK_VERSION2)
	{
		return EHsBlosc2Result::Unsupported;
	}
	const bool	bSize	= header.wVersion == HS_TMD_BLOCK_VERSION1 ? header.wHeaderSize == sizeof(header)
		: header.wHeaderSize >= sizeof(header) && header.wGroupSize >= sizeof(HSS_TMD_BLOCK_GROUP)
			&& header.wColumnSize >= sizeof(HSS_TMD_BLOCK_COLUMN) && header.wIndexSize >= sizeof(HSS_TMD_BLOCK_INDEX)
			&& header.dwSparseRows == HS_TMD_SPARSE_ROWS;
	if (!bSize || header.dwGroups == 0 || header.dwColumns == 0)
	{
		return EHsBlosc2Result::Corrupt;
	}
	return EHsBlosc2Result::Ok;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsBlockReadTables
// [機能]	グループ表と列の表を調べて取り出す。BLOSC2 の読込みと、グループのイメージの読込みで使う
// [引数]	header		: HsBlockCheckHeader を通った構造体
//			pTables		: グループ表の先頭。続けて列の表があること
//			pSparse		: 疎の表の先頭。header.qwSparseSize byte あること
//			expect		: ファイルヘッダーの値。グループの値と照合する
//			aGroup		: グループ表の出力先
//			adwWidth	: 列の幅の出力先
//			aSparse		: グループごとの疎の表の出力先
//			data		: abWidth、abValidBits と、グループが2つ以上なら adwChannel を設定する
// [戻値]	Ok、Corrupt、NoMemory
// [備考]	周波数、ずれ、行が覆う範囲の確認は、呼び出し側で行う
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsBlosc2Result HsBlockReadTables(const HSS_TMD_BLOCK_HEADER& header, const uint8_t* pTables, const uint8_t* pSparse,
	const HsBlosc2FileHeader& expect, CHsArray<HSS_TMD_BLOCK_GROUP>& aGroup, CHsDWordArray& adwWidth,
	CHsArray<HsBlockSparse>& aSparse, HsBlosc2Data& data)
{
	const bool	bSingle	= header.dwGroups == 1;
	// 版1は、版2で足した欄も予約
	const bool	bReserved	= header.wVersion == HS_TMD_BLOCK_VERSION1
		? IsZero(&header.wGroupSize, sizeof(header) - offsetof(HSS_TMD_BLOCK_HEADER, wGroupSize))
		: header.wReserved == 0 && IsZero(header.dwReserved, sizeof(header.dwReserved));
	if (!bReserved || expect.nSteps <= 0
		|| header.dwGroups > header.dwColumns || header.dwGroups > UINT16_MAX
		|| (!bSingle && expect.nSteps > static_cast<int64_t>(UINT32_MAX)))
	{
		return EHsBlosc2Result::Corrupt;
	}
	if (!aGroup.SetSize(header.dwGroups) || !adwWidth.SetSize(header.dwColumns) || !data.abWidth.SetSize(header.dwColumns)
		|| !data.abValidBits.SetSize(header.dwColumns) || (!bSingle && !data.adwChannel.SetSize(header.dwColumns))
		|| !aSparse.SetSize(header.dwGroups))
	{
		return EHsBlosc2Result::NoMemory;
	}
	const uint8_t*	pColumns	= pTables + static_cast<int64_t>(header.dwGroups) * sizeof(HSS_TMD_BLOCK_GROUP);
	const double	dSmpRate	= expect.fSmpRate;
	uint64_t		qwColumns	= 0;
	uint64_t		qwStepSize	= 0;
	for (int64_t g = 0; g < aGroup.GetSize(); ++g)
	{
		HSS_TMD_BLOCK_GROUP&	group	= aGroup[g];
		std::memcpy(&group, pTables + g * sizeof(group), sizeof(group));
		// 版1に疎な表はない
		if (group.ucSparse > (header.wVersion == HS_TMD_BLOCK_VERSION1 ? 0 : 1) || (!group.ucSparse && group.dwChunks != 0)
			|| !IsZero(group.ucReserved, sizeof(group.ucReserved)) || !IsZero(group.dwReserved, sizeof(group.dwReserved))
			|| group.dwColumns == 0 || group.dwColumns > header.dwColumns - qwColumns || group.dwStepSize == 0
			|| group.dwBlockRows == 0 || group.dwBlockRows > HS_TMD_BLOCK_ROWS_MAX)
		{
			return EHsBlosc2Result::Corrupt;
		}
		if (bSingle)
		{
			if (group.qwSteps != static_cast<uint64_t>(expect.nSteps) || group.nStartOffset != 0
				|| std::memcmp(&group.dSmpRate, &dSmpRate, sizeof(dSmpRate)) != 0 || group.cSmpRateType != expect.cSmpRateType)
			{
				return EHsBlosc2Result::Corrupt;
			}
		}
		else if (group.qwSteps == 0 || group.qwSteps > static_cast<uint64_t>(expect.nSteps) + 2
			|| !(group.dSmpRate > 0.0) || !std::isfinite(group.dSmpRate)
			|| group.cSmpRateType < HS_TMD_TIME_NSEC || group.cSmpRateType > HS_TMD_TIME_WEEK)
		{
			return EHsBlosc2Result::Corrupt;
		}
		// このグループの列
		uint64_t	qwSum	= 0;
		for (uint64_t i = qwColumns; i < qwColumns + group.dwColumns; ++i)
		{
			HSS_TMD_BLOCK_COLUMN	column;
			std::memcpy(&column, pColumns + i * sizeof(column), sizeof(column));
			const uint8_t	ucWidth	= column.ucWidth;
			if ((ucWidth != 1 && ucWidth != 2 && ucWidth != 4 && ucWidth != 8)
				|| column.ucValidBits > ucWidth * 8 || column.wGroup != g || (bSingle && column.dwReserved != 0))
			{
				return EHsBlosc2Result::Corrupt;
			}
			adwWidth[i]			= ucWidth;
			data.abWidth[i]		= ucWidth;
			data.abValidBits[i]	= column.ucValidBits;
			if (!bSingle)
			{
				data.adwChannel[i] = column.dwReserved;
			}
			qwSum += ucWidth;
		}
		if (qwSum != group.dwStepSize)
		{
			return EHsBlosc2Result::Corrupt;
		}
		qwColumns	+= group.dwColumns;
		qwStepSize	+= qwSum;
	}
	if (qwColumns != header.dwColumns || qwStepSize != expect.dwStepSize)
	{
		return EHsBlosc2Result::Corrupt;
	}
	// 疎の表。疎なグループごとに、塊のビット列と欠測の1行------------------------------------------
	uint64_t	qwPos	= 0;
	for (int64_t g = 0; g < aGroup.GetSize(); ++g)
	{
		const HSS_TMD_BLOCK_GROUP&	group	= aGroup[g];
		HsBlockSparse&				sparse	= aSparse[g];
		if (group.qwSteps > static_cast<uint64_t>(INT64_MAX / 4))
		{
			return EHsBlosc2Result::Corrupt;
		}
		const int64_t	nRows	= static_cast<int64_t>(group.qwSteps);
		sparse.bSparse	= group.ucSparse != 0;
		sparse.nStored	= nRows;
		if (!sparse.bSparse)
		{
			continue;
		}
		// 大きさが表に収まることを確かめてから確保する
		const int64_t	nChunks	= CHsDataGroup::ChunkCount(nRows);
		const uint64_t	qwBits	= static_cast<uint64_t>((nChunks + 7) / 8);
		if (nChunks <= 0 || qwBits + group.dwStepSize > header.qwSparseSize - qwPos)
		{
			return EHsBlosc2Result::Corrupt;
		}
		if (!sparse.abHeld.SetSize(nChunks) || !sparse.abBlank.SetSize(group.dwStepSize))
		{
			return EHsBlosc2Result::NoMemory;
		}
		const uint8_t*	pBits	= pSparse + qwPos;
		int64_t			nHeld	= 0;
		sparse.nStored = 0;
		for (int64_t i = 0; i < nChunks; ++i)
		{
			const bool	bHeld	= (pBits[i / 8] >> (i % 8) & 1) != 0;
			sparse.abHeld[i]	= bHeld;
			nHeld				+= bHeld;
			sparse.nStored		+= bHeld ? std::min(HS_SPARSE_ROWS, nRows - i * HS_SPARSE_ROWS) : 0;
		}
		// 余ったビットは 0。持つ塊は1つ以上で、数はグループ表と同じ
		if ((nChunks % 8 != 0 && pBits[qwBits - 1] >> (nChunks % 8) != 0) || nHeld == 0 || nHeld != group.dwChunks)
		{
			return EHsBlosc2Result::Corrupt;
		}
		std::memcpy(sparse.abBlank.GetData(), pBits + qwBits, group.dwStepSize);
		qwPos += qwBits + group.dwStepSize;
	}
	return qwPos == header.qwSparseSize ? EHsBlosc2Result::Ok : EHsBlosc2Result::Corrupt;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsBlosc2Write
// [機能]	データ部を圧縮して書く
// [引数]	file		: 出力先。現在位置がデータ部の先頭になる
//			pSource		: グループごとの、圧縮する元のデータ。列の幅は 1, 2, 4, 8
//			nGroups		: グループの数
//			option		: 指定
//			pProgress	: 進捗の通知先。nullptr なら通知しない
// [戻値]	結果
// [備考]	先頭部(ヘッダーから索引まで)は先に 0 で場所を取り、最後に戻って書く。
//			圧縮データはグループ、行ブロック、列の順。ファイルの書込みと通知は呼び出し元のスレッドで行う
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsBlosc2Result HsBlosc2Write(CHsFile& file, const HsBlosc2Source* pSource, int nGroups, const HsBlosc2Option& option,
	IHsProgress* pProgress)
{
	if (option.pdCodecSec)
	{
		*option.pdCodecSec = 0.0;
	}
	InitBlosc2();
	// 配置=========================================================================================
	CHsArray<Layout>	aLayout;
	if (!aLayout.SetSize(nGroups))
	{
		return EHsBlosc2Result::NoMemory;
	}
	int64_t	nColumns	= 0;
	int64_t	nEntries	= 0;
	int64_t	nTotalRows	= 0;
	int64_t	nSparseSize	= 0;
	int		nThreads	= 1;
	for (int g = 0; g < nGroups; ++g)
	{
		Layout&	layout	= aLayout[g];
		layout.nRows	= pSource[g].nRows;
		layout.nColumns	= pSource[g].nColumns;
		layout.pdwWidth	= pSource[g].pdwWidth;
		if (!layout.Make())
		{
			return EHsBlosc2Result::NoMemory;
		}
		// 行ブロックが大きくなりすぎるステップでは、行数を半分ずつ減らす
		layout.nBlockRows = HS_TMD_BLOCK_ROWS;
		while (layout.nBlockRows > HS_TMD_BLOCK_ROWS_MIN && layout.nBlockRows * layout.nStepSize > BLOCK_SIZE_MAX)
		{
			layout.nBlockRows /= 2;
		}
		if (pSource[g].pucHeld)
		{
			nSparseSize += (CHsDataGroup::ChunkCount(pSource[g].nLogicalRows) + 7) / 8 + layout.nStepSize;
		}
		nColumns	+= layout.nColumns;
		nEntries	+= layout.BlockCount() * layout.nColumns;
		nTotalRows	+= layout.nRows;
		const int64_t	nBatch	= std::min(layout.BatchBlocks(), layout.BlockCount());
		nThreads	= std::max(nThreads, UseThreads(option, nBatch * layout.aSet.GetSize()));
	}
	const int64_t	nColumnTop	= sizeof(HSS_TMD_BLOCK_HEADER) + nGroups * static_cast<int64_t>(sizeof(HSS_TMD_BLOCK_GROUP));
	const int64_t	nSparseTop	= nColumnTop + nColumns * static_cast<int64_t>(sizeof(HSS_TMD_BLOCK_COLUMN));
	const int64_t	nIndexTop	= nSparseTop + nSparseSize;
	const int64_t	nLeadSize	= nIndexTop + nEntries * static_cast<int64_t>(sizeof(HSS_TMD_BLOCK_INDEX));
	CHsByteArray	abLead;
	if (nEntries > static_cast<int64_t>(UINT32_MAX) || !abLead.SetSize(nLeadSize))
	{
		return EHsBlosc2Result::NoMemory;
	}
	// 先頭部の場所を取る---------------------------------------------------------------------------
	const int64_t	nTop	= file.GetPos();
	if (nTop < 0 || !WriteAll(file, abLead.GetData(), nLeadSize))
	{
		return EHsBlosc2Result::IoError;
	}
	uint64_t	qwOffset	= static_cast<uint64_t>(nLeadSize);

	// グループごとに圧縮する=======================================================================
	HSS_TMD_BLOCK_INDEX*	pIndex	= reinterpret_cast<HSS_TMD_BLOCK_INDEX*>(abLead.GetData() + nIndexTop);	// 1byte詰めなので位置は自由
	int64_t					nRowsDone	= 0;
	for (int g = 0; g < nGroups; ++g)
	{
		// 作業領域の確保---------------------------------------------------------------------------
		// コンテキストはグループごとに作る。使い回すと前の塊で決まった内部の区切りが残り、
		// 出力がスレッド数で変わる
		CContexts	contexts;
		if (!contexts.SetThreads(nThreads))
		{
			return EHsBlosc2Result::NoMemory;
		}
		CompressJob	job;
		job.layout		= aLayout[g];
		Layout&			layout		= job.layout;
		const int64_t	nColumnRows	= std::min(layout.nBlockRows, layout.nRows);
		if (!job.anSlotPos.SetSize(layout.nColumns))
		{
			return EHsBlosc2Result::NoMemory;
		}
		for (int64_t i = 0; i < layout.nColumns; ++i)
		{
			job.anSlotPos[i]	= job.nSlotSize;
			job.nSlotSize		+= nColumnRows * pSource[g].pdwWidth[i] + BLOSC2_MAX_OVERHEAD;
		}
		const int64_t	nBatch	= std::min(layout.BatchBlocks(), layout.BlockCount());
		job.pSource		= &pSource[g];
		job.eDelta		= option.eDelta;
		job.pContexts	= &contexts;
		job.pIndex		= pIndex;
		job.nGather		= nColumnRows * MaxSetWidth(layout.aSet);
		job.nColumnSize	= nColumnRows * 8;
		job.nThreadSize	= job.nGather + job.nColumnSize * 2 + BLOSC2_MAX_OVERHEAD;
		if (!job.abOut.SetSize(nBatch * job.nSlotSize) || !job.abWork.SetSize(nThreads * job.nThreadSize))
		{
			return EHsBlosc2Result::NoMemory;
		}
		// まとまりごとに、並列に圧縮して順に書く---------------------------------------------------
		for (int64_t nFirst = 0; nFirst < layout.BlockCount(); nFirst += nBatch)
		{
			if (pProgress && !pProgress->OnProgress(nRowsDone + nFirst * layout.nBlockRows, nTotalRows))
			{
				return EHsBlosc2Result::Canceled;
			}
			const int64_t	nCount	= std::min(nBatch, layout.BlockCount() - nFirst);
			job.nFirstBlock = nFirst;
			if (!RunTasks(option, nCount * layout.aSet.GetSize(), nThreads, CompressTask, &job))
			{
				return EHsBlosc2Result::NoMemory;
			}
			for (int64_t i = 0; i < nCount * layout.nColumns; ++i)
			{
				HSS_TMD_BLOCK_INDEX&	index	= job.pIndex[nFirst * layout.nColumns + i];
				index.qwOffset = qwOffset;
				qwOffset += index.dwSize;
				if (!WriteAll(file, job.abOut.GetData() + i / layout.nColumns * job.nSlotSize + job.anSlotPos[i % layout.nColumns],
						index.dwSize))
				{
					return EHsBlosc2Result::IoError;
				}
			}
		}
		pIndex		+= layout.BlockCount() * layout.nColumns;
		nRowsDone	+= layout.nRows;
	}

	// 先頭部を作って書く===========================================================================
	HSS_TMD_BLOCK_HEADER	header	= {};
	std::memcpy(header.szMagic, HS_TMD_BLOCK_MAGIC, sizeof(header.szMagic));
	header.wVersion		= option.bVersion1 ? HS_TMD_BLOCK_VERSION1 : HS_TMD_BLOCK_VERSION2;
	header.wHeaderSize	= sizeof(header);
	if (!option.bVersion1)
	{
		header.wGroupSize	= sizeof(HSS_TMD_BLOCK_GROUP);
		header.wColumnSize	= sizeof(HSS_TMD_BLOCK_COLUMN);
		header.wIndexSize	= sizeof(HSS_TMD_BLOCK_INDEX);
		header.dwSparseRows	= HS_TMD_SPARSE_ROWS;
		header.qwSparseSize	= static_cast<uint64_t>(nSparseSize);
	}
	header.dwGroups		= static_cast<uint32_t>(nGroups);
	header.dwColumns	= static_cast<uint32_t>(nColumns);
	header.dwIndexCount	= static_cast<uint32_t>(nEntries);
	std::memcpy(abLead.GetData(), &header, sizeof(header));
	int64_t		nColumn	= 0;
	uint8_t*	pSparse	= abLead.GetData() + nSparseTop;
	for (int g = 0; g < nGroups; ++g)
	{
		const HsBlosc2Source&	source	= pSource[g];
		const Layout&			layout	= aLayout[g];
		HSS_TMD_BLOCK_GROUP		group	= {};
		group.qwSteps		= static_cast<uint64_t>(layout.nRows);
		group.nStartOffset	= source.nStartOffset;
		group.dSmpRate		= source.dSmpRate;
		group.cSmpRateType	= source.cSmpRateType;
		group.dwColumns		= static_cast<uint32_t>(layout.nColumns);
		group.dwStepSize	= static_cast<uint32_t>(layout.nStepSize);
		group.dwBlockRows	= static_cast<uint32_t>(layout.nBlockRows);
		// 疎なグループは、塊のビット列と欠測の1行を疎の表に書く
		if (source.pucHeld)
		{
			const int64_t	nChunks	= CHsDataGroup::ChunkCount(source.nLogicalRows);
			group.qwSteps	= static_cast<uint64_t>(source.nLogicalRows);
			group.ucSparse	= 1;
			for (int64_t i = 0; i < nChunks; ++i)
			{
				if (source.pucHeld[i])
				{
					pSparse[i / 8] |= static_cast<uint8_t>(1u << (i % 8));
					++group.dwChunks;
				}
			}
			pSparse += (nChunks + 7) / 8;
			for (int64_t i = 0; i < layout.nColumns; ++i)
			{
				std::memcpy(pSparse + layout.anColumnPos[i], source.pBlank + source.pdwOffset[i], source.pdwWidth[i]);
			}
			pSparse += layout.nStepSize;
		}
		std::memcpy(abLead.GetData() + sizeof(header) + g * sizeof(group), &group, sizeof(group));
		for (int64_t i = 0; i < layout.nColumns; ++i, ++nColumn)
		{
			HSS_TMD_BLOCK_COLUMN	column	= {};
			column.ucWidth		= static_cast<uint8_t>(source.pdwWidth[i]);
			column.ucValidBits	= source.pucValidBits ? source.pucValidBits[i] : 0;
			column.wGroup		= static_cast<uint16_t>(g);
			column.dwReserved	= source.pdwChannel ? source.pdwChannel[i] : 0;
			std::memcpy(abLead.GetData() + nColumnTop + nColumn * sizeof(column), &column, sizeof(column));
		}
	}
	header.dwCrc32 = HsCrc32(abLead.GetData(), nLeadSize);
	std::memcpy(abLead.GetData(), &header, sizeof(header));
	const int64_t	nEnd	= file.GetPos();
	if (nEnd < 0 || !file.Seek(nTop) || !WriteAll(file, abLead.GetData(), nLeadSize) || !file.Seek(nEnd))
	{
		return EHsBlosc2Result::IoError;
	}
	return (pProgress && !pProgress->OnProgress(nTotalRows, nTotalRows)) ? EHsBlosc2Result::Canceled : EHsBlosc2Result::Ok;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsBlosc2Read
// [機能]	データ部を読んで展開する
// [引数]	file		: 読込み元。現在位置がデータ部の先頭
//			nPartSize	: データ部の大きさ [byte]
//			expect		: ファイルヘッダーの値。グループの値と照合する
//			option		: 指定
//			data		: 展開の結果の出力先
//			pProgress	: 進捗の通知先。nullptr なら通知しない
// [戻値]	結果
// [備考]	途中で切れたファイルは、全列がそろっている先頭からの行ブロックまでを読む(どのグループも1つ以上要る)。
//			版が新しいものは Unsupported
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsBlosc2Result HsBlosc2Read(CHsFile& file, int64_t nPartSize, const HsBlosc2FileHeader& expect, const HsBlosc2Option& option,
	HsBlosc2Data& data, IHsProgress* pProgress)
{
	if (option.pdCodecSec)
	{
		*option.pdCodecSec = 0.0;
	}
	data.nSteps = 0;
	data.aGroup.RemoveAll();
	data.adwChannel.RemoveAll();
	InitBlosc2();
	// ヘッダーの確認===============================================================================
	const int64_t			nTop	= file.GetPos();
	HSS_TMD_BLOCK_HEADER	header	= {};
	if (nTop < 0 || nPartSize < static_cast<int64_t>(sizeof(header)) || !ReadAll(file, &header, sizeof(header)))
	{
		return EHsBlosc2Result::Corrupt;
	}
	const EHsBlosc2Result	eHeader	= HsBlockCheckHeader(header);
	if (eHeader != EHsBlosc2Result::Ok)
	{
		return eHeader;
	}
	if (header.wVersion != expect.wVersion || header.dwIndexCount == 0)
	{
		return EHsBlosc2Result::Corrupt;
	}

	// 先頭部を読んで CRC を確かめる================================================================
	// 数は 32bit、構造体の大きさは 16bit なので、64bit の計算はあふれない。ファイルに収まることを確かめてから確保する
	const bool		bVersion1	= header.wVersion == HS_TMD_BLOCK_VERSION1;
	const int64_t	nGroupSize	= bVersion1 ? sizeof(HSS_TMD_BLOCK_GROUP) : header.wGroupSize;
	const int64_t	nColumnSize	= bVersion1 ? sizeof(HSS_TMD_BLOCK_COLUMN) : header.wColumnSize;
	const int64_t	nIndexSize	= bVersion1 ? sizeof(HSS_TMD_BLOCK_INDEX) : header.wIndexSize;
	const int64_t	nColumnFrom	= header.wHeaderSize + static_cast<int64_t>(header.dwGroups) * nGroupSize;
	const int64_t	nSparseFrom	= nColumnFrom + static_cast<int64_t>(header.dwColumns) * nColumnSize;
	if (header.qwSparseSize > static_cast<uint64_t>(nPartSize))
	{
		return EHsBlosc2Result::Corrupt;
	}
	const int64_t	nSparseSize	= static_cast<int64_t>(header.qwSparseSize);
	const int64_t	nIndexFrom	= nSparseFrom + nSparseSize;
	const int64_t	nLeadSize	= nIndexFrom + static_cast<int64_t>(header.dwIndexCount) * nIndexSize;
	if (nLeadSize > nPartSize)
	{
		return EHsBlosc2Result::Corrupt;
	}
	CHsByteArray	abLead;
	if (!abLead.SetSize(nLeadSize))
	{
		return EHsBlosc2Result::NoMemory;
	}
	HSS_TMD_BLOCK_HEADER	noCrc	= header;
	noCrc.dwCrc32 = 0;
	std::memcpy(abLead.GetData(), &noCrc, sizeof(noCrc));
	if (!ReadAll(file, abLead.GetData() + sizeof(header), nLeadSize - static_cast<int64_t>(sizeof(header))))
	{
		return EHsBlosc2Result::IoError;
	}
	if (HsCrc32(abLead.GetData(), nLeadSize) != header.dwCrc32)
	{
		return EHsBlosc2Result::Corrupt;
	}
	// 読み飛ばす余りがあれば詰め直す。詰める先は、いつも元より前
	const int64_t	nColumnTop	= sizeof(header) + static_cast<int64_t>(header.dwGroups) * sizeof(HSS_TMD_BLOCK_GROUP);
	const int64_t	nSparseTop	= nColumnTop + static_cast<int64_t>(header.dwColumns) * sizeof(HSS_TMD_BLOCK_COLUMN);
	const int64_t	nIndexTop	= nSparseTop + nSparseSize;
	PackTable(abLead.GetData() + sizeof(header), abLead.GetData() + header.wHeaderSize, nGroupSize,
		sizeof(HSS_TMD_BLOCK_GROUP), header.dwGroups);
	PackTable(abLead.GetData() + nColumnTop, abLead.GetData() + nColumnFrom, nColumnSize,
		sizeof(HSS_TMD_BLOCK_COLUMN), header.dwColumns);
	std::memmove(abLead.GetData() + nSparseTop, abLead.GetData() + nSparseFrom, static_cast<size_t>(nSparseSize));
	PackTable(abLead.GetData() + nIndexTop, abLead.GetData() + nIndexFrom, nIndexSize,
		sizeof(HSS_TMD_BLOCK_INDEX), header.dwIndexCount);

	// グループと列の確認===========================================================================
	CHsArray<HSS_TMD_BLOCK_GROUP>	aGroup;
	CHsDWordArray					adwWidth;
	CHsArray<HsBlockSparse>			aSparse;
	const EHsBlosc2Result	eTables	= HsBlockReadTables(header, abLead.GetData() + sizeof(header),
		abLead.GetData() + nSparseTop, expect, aGroup, adwWidth, aSparse, data);
	if (eTables != EHsBlosc2Result::Ok)
	{
		return eTables;
	}
	// 密な1つのグループは、そのまま1つの表にする
	const bool	bSingle	= header.dwGroups == 1 && !aSparse[0].bSparse;

	// 索引の確認===================================================================================
	CHsArray<Layout>	aLayout;
	CHsInt64Array		anBlocks;
	if (!aLayout.SetSize(header.dwGroups) || !anBlocks.SetSize(header.dwGroups))
	{
		return EHsBlosc2Result::NoMemory;
	}
	const HSS_TMD_BLOCK_INDEX*	pIndex		= reinterpret_cast<const HSS_TMD_BLOCK_INDEX*>(abLead.GetData() + nIndexTop);
	uint64_t					qwEntries	= 0;
	uint64_t					qwNext		= static_cast<uint64_t>(nLeadSize);
	int64_t						nFirstColumn	= 0;
	for (int64_t g = 0; g < aGroup.GetSize(); ++g)
	{
		Layout&	layout		= aLayout[g];
		layout.nRows		= aSparse[g].nStored;
		layout.nBlockRows	= aGroup[g].dwBlockRows;
		layout.nColumns		= aGroup[g].dwColumns;
		layout.pdwWidth		= adwWidth.GetData() + nFirstColumn;
		nFirstColumn		+= layout.nColumns;
		// 掛け算があふれないように、割って比べる
		if (layout.nRows <= 0 || layout.BlockCount() > static_cast<int64_t>((header.dwIndexCount - qwEntries) / layout.nColumns))
		{
			return EHsBlosc2Result::Corrupt;
		}
		if (!layout.Make())
		{
			return EHsBlosc2Result::NoMemory;
		}
		const int64_t	nEntries	= layout.BlockCount() * layout.nColumns;
		if (!CheckIndex(layout, pIndex + qwEntries, nEntries, qwNext, static_cast<uint64_t>(nPartSize), anBlocks[g])
			|| anBlocks[g] <= 0)
		{
			return EHsBlosc2Result::Corrupt;
		}
		qwEntries += static_cast<uint64_t>(nEntries);
	}
	if (qwEntries != header.dwIndexCount)
	{
		return EHsBlosc2Result::Corrupt;
	}

	// 展開先の確保=================================================================================
	int64_t	nTotalRows	= 0;
	int		nThreads	= 1;
	if (!bSingle && !data.aGroup.SetSize(header.dwGroups))
	{
		return EHsBlosc2Result::NoMemory;
	}
	for (int64_t g = 0; g < aGroup.GetSize(); ++g)
	{
		const Layout&	layout	= aLayout[g];
		const int64_t	nRows	= std::min(layout.nRows, anBlocks[g] * layout.nBlockRows);
		CHsByteArray&	abData	= bSingle ? data.abData : data.aGroup[g].abData;
		// 疎な表は、後で欠測の行の塊を足すので、先に確保して写し直しを避ける
		if (nRows > INT64_MAX / layout.nStepSize - HS_SPARSE_ROWS
			|| (aSparse[g].bSparse && !abData.Reserve((nRows + HS_SPARSE_ROWS) * layout.nStepSize))
			|| !abData.SetSize(nRows * layout.nStepSize))
		{
			return EHsBlosc2Result::NoMemory;
		}
		if (!bSingle)
		{
			HsBlosc2Group&	out	= data.aGroup[g];
			out.dSmpRate		= aGroup[g].dSmpRate;
			out.nRateType		= aGroup[g].cSmpRateType;
			out.nStartOffset	= aGroup[g].nStartOffset;
			out.nRows			= static_cast<int64_t>(aGroup[g].qwSteps);
			out.nReadRows		= out.nRows;
			out.dwStepSize		= aGroup[g].dwStepSize;
			out.nColumns		= layout.nColumns;
			out.bSparse			= aSparse[g].bSparse;
			// 途中で切れていれば、読めた持っている行の次の行の手前まで
			if (nRows < layout.nRows && !out.bSparse)
			{
				out.nReadRows = nRows;
			}
			else if (nRows < layout.nRows)
			{
				int64_t	nDone	= 0;
				for (int64_t i = 0; i < aSparse[g].abHeld.GetSize(); ++i)
				{
					const int64_t	nLen	= std::min(HS_SPARSE_ROWS, out.nRows - i * HS_SPARSE_ROWS);
					if (aSparse[g].abHeld[i] && nDone + nLen > nRows)
					{
						out.nReadRows = i * HS_SPARSE_ROWS + (nRows - nDone);
						break;
					}
					nDone += aSparse[g].abHeld[i] ? nLen : 0;
				}
			}
			if (out.bSparse)
			{
				out.abHeld	= std::move(aSparse[g].abHeld);
				out.abBlank	= std::move(aSparse[g].abBlank);
				out.abHeld.SetSize(CHsDataGroup::ChunkCount(out.nReadRows));
			}
		}
		nTotalRows += nRows;
		const int64_t	nBatch	= std::min(layout.BatchBlocks(), anBlocks[g]);
		nThreads	= std::max(nThreads, UseThreads(option, nBatch * layout.aSet.GetSize()));
	}
	CContexts	contexts;
	if (!contexts.SetThreads(nThreads))
	{
		return EHsBlosc2Result::NoMemory;
	}

	// グループごと、まとまりごとに、一括で読んで並列に展開する=====================================
	int64_t	nRowsDone	= 0;
	for (int64_t g = 0; g < aGroup.GetSize(); ++g)
	{
		DecompressJob	job;
		job.layout				= aLayout[g];
		Layout&			layout	= job.layout;
		const int64_t	nRows	= std::min(layout.nRows, anBlocks[g] * layout.nBlockRows);
		const int64_t	nBatch	= std::min(layout.BatchBlocks(), anBlocks[g]);
		job.pIndex		= pIndex;
		job.pContexts	= &contexts;
		job.pData		= bSingle ? data.abData.GetData() : data.aGroup[g].abData.GetData();
		job.nThreadSize	= std::min(layout.nBlockRows, layout.nRows) * MaxSetWidth(layout.aSet);
		if (!job.abWork.SetSize(nThreads * job.nThreadSize))
		{
			return EHsBlosc2Result::NoMemory;
		}
		for (int64_t nFirst = 0; nFirst < anBlocks[g]; nFirst += nBatch)
		{
			if (pProgress && !pProgress->OnProgress(nRowsDone + nFirst * layout.nBlockRows, nTotalRows))
			{
				return EHsBlosc2Result::Canceled;
			}
			const int64_t				nCount	= std::min(nBatch, anBlocks[g] - nFirst);
			const HSS_TMD_BLOCK_INDEX&	first	= pIndex[nFirst * layout.nColumns];
			const HSS_TMD_BLOCK_INDEX&	last	= pIndex[(nFirst + nCount) * layout.nColumns - 1];
			const int64_t				nBytes	= static_cast<int64_t>(last.qwOffset + last.dwSize - first.qwOffset);
			if (!job.abIn.SetSize(nBytes))
			{
				return EHsBlosc2Result::NoMemory;
			}
			if (!file.Seek(nTop + static_cast<int64_t>(first.qwOffset)) || !ReadAll(file, job.abIn.GetData(), nBytes))
			{
				return EHsBlosc2Result::IoError;
			}
			job.nFirstBlock	= nFirst;
			job.qwInTop		= first.qwOffset;
			if (!RunTasks(option, nCount * layout.aSet.GetSize(), nThreads, DecompressTask, &job))
			{
				return job.bNoMemory ? EHsBlosc2Result::NoMemory : EHsBlosc2Result::Corrupt;
			}
		}
		pIndex		+= layout.BlockCount() * layout.nColumns;
		nRowsDone	+= nRows;
	}
	data.nSteps = bSingle ? nTotalRows : 0;
	return (pProgress && !pProgress->OnProgress(nTotalRows, nTotalRows)) ? EHsBlosc2Result::Canceled : EHsBlosc2Result::Ok;
}
