#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsParallel.h
//	目的		:	複数のスレッドで行う for の繰り返し
//	作成		:	2026/12/28	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>
#include <type_traits>

// 論理コア数。取得できないときは 1
int		HsGetThreadCount();

//	番号 0～nCount-1 の処理を nThreads 本(0 は論理コア数)のスレッドで行う。呼び出し元も働く。
//	pFunc の nThread は 0～スレッド数-1。pFunc が1つでも false を返せば、残りをやめて false。
//	pFunc は例外を出さないこと
bool	HsParallelFor(int64_t nCount, int nThreads, bool (*pFunc)(void* pArg, int64_t nIndex, int nThread), void* pArg);

//	仕事の量に応じたスレッド数。nThreads が 1 以上ならそのまま返す(試験などの指定)。
//	0 以下は自動で、1スレッド当たり nWorkPerThread に満たない分のスレッドは使わない
int		HsPickThreads(int nThreads, int64_t nWork, int64_t nWorkPerThread);

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsParallelInvoke
// [機能]	HsParallelFor を、関数オブジェクト(ラムダ式)で呼ぶ
// [引数]	nCount		: 番号の数
//			nThreads	: スレッド数。0 以下は論理コア数
//			func		: bool(int64_t nIndex, int nThread)。例外を出さないこと
// [戻値]	HsParallelFor の戻値
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
template <class FUNC>
bool HsParallelInvoke(int64_t nCount, int nThreads, FUNC&& func)
{
	using TYPE = std::remove_reference_t<FUNC>;
	return HsParallelFor(nCount, nThreads,
		[](void* pArg, int64_t nIndex, int nThread) { return (*static_cast<TYPE*>(pArg))(nIndex, nThread); },
		const_cast<void*>(static_cast<const void*>(&func)));
}
