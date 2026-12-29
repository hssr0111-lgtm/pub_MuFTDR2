//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsParallel.cpp
//	目的		:	複数のスレッドで行う for の繰り返し
//	作成		:	2026/12/28	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "lib/base/HsParallel.h"

#include <algorithm>
#include <atomic>
#include <thread>
#include <vector>		// std::thread の保持に限って使う

namespace
{
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	全部のスレッドで共有する、繰り返しの状態
	//-----------------------------------------------------------------------------------------------------------------
	struct Job
	{
		int64_t					nCount	= 0;		// 番号の数
		bool					(*pFunc)(void*, int64_t, int)	= nullptr;	// 1つの番号の処理
		void*					pArg	= nullptr;	// pFunc に渡す値
		std::atomic<int64_t>	nNext{ 0 };			// 次に処理する番号
		std::atomic<bool>		bFailed{ false };	// true:失敗があったので、残りをやめる
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Work
	// [機能]	番号を1つずつ取って、なくなるか失敗があるまで処理する
	// [引数]	job		: 共有する状態
	//			nThread	: このスレッドの番号
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Work(Job& job, int nThread)
	{
		while (!job.bFailed.load(std::memory_order_relaxed))
		{
			const int64_t	nIndex	= job.nNext.fetch_add(1, std::memory_order_relaxed);
			if (nIndex >= job.nCount)
			{
				break;
			}
			if (!job.pFunc(job.pArg, nIndex, nThread))
			{
				job.bFailed.store(true, std::memory_order_relaxed);
			}
		}
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsGetThreadCount
// [機能]	論理コア数を返す
// [引数]	なし
// [戻値]	論理コア数。取得できないときは 1
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int HsGetThreadCount()
{
	return std::max(1, static_cast<int>(std::thread::hardware_concurrency()));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPickThreads
// [機能]	仕事の量に応じたスレッド数を返す
// [引数]	nThreads		: 指定のスレッド数。0 以下は自動
//			nWork			: 仕事の量
//			nWorkPerThread	: 1スレッドに最低限持たせる仕事の量
// [戻値]	1 以上のスレッド数
// [備考]	スレッドを作る時間のほうが長くなる小さい仕事は、1スレッドで行うため
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int HsPickThreads(int nThreads, int64_t nWork, int64_t nWorkPerThread)
{
	if (nThreads > 0)
	{
		return nThreads;
	}
	const int64_t	nMax	= std::max<int64_t>(1, nWork / std::max<int64_t>(1, nWorkPerThread));
	return static_cast<int>(std::min<int64_t>(HsGetThreadCount(), nMax));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsParallelFor
// [機能]	番号 0～nCount-1 の処理を、複数のスレッドに割り振って行う
// [引数]	nCount		: 番号の数。0 以下は何もしない
//			nThreads	: スレッド数(呼び出し元を含む)。0 以下は論理コア数
//			pFunc		: 1つの番号の処理。false で全体をやめる。例外を出さないこと
//			pArg		: pFunc に渡す値
// [戻値]	true:全部の処理が成功、false:失敗があった
// [備考]	スレッドを作れなければ、作れた分だけで続ける
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsParallelFor(int64_t nCount, int nThreads, bool (*pFunc)(void* pArg, int64_t nIndex, int nThread), void* pArg)
{
	Job	job;
	job.nCount	= nCount;
	job.pFunc	= pFunc;
	job.pArg	= pArg;
	const int64_t	nUse	= std::min<int64_t>(nThreads > 0 ? nThreads : HsGetThreadCount(), nCount);

	// 呼び出し元のほかのスレッドを作る-------------------------------------------------------------
	std::vector<std::thread>	aThread;
	try
	{
		for (int i = 1; i < nUse; ++i)
		{
			aThread.emplace_back(Work, std::ref(job), i);
		}
	}
	catch (...)		// 資源の不足。作れた分で続ける
	{
	}
	Work(job, 0);
	for (std::thread& thread : aThread)
	{
		thread.join();
	}
	return !job.bFailed.load();
}
