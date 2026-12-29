#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	HsTestDecimate.h
//	目的		:	複数のチャンネルをまとめた間引きの確認。普通のデータと、周波数の混じるデータの試験で使う
//	作成		:	2026/12/29	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstring>
#include <vector>

#include "core/HsDecimateMulti.h"

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsTestDecimateChannels
// [機能]	HsDecimateChannels の結果が、1つずつ HsDecimate を呼んだ結果とバイト単位で一致するかを調べる
// [引数]	data	: 対象のデータ
// [戻値]	true:一致
// [備考]	範囲、列の数、遅れの補正、表示制限、スレッド数を変える。範囲外のチャンネルと同じチャンネルの重複も入れる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
inline bool HsTestDecimateChannels(const CHsDataMF& data)
{
	CHsDispLimit	limit;
	limit.m_bEnable		= true;
	limit.m_dThreshold	= 1.0;
	limit.m_strTag		= data.GetChannel(data.GetChannels() / 2).GetTagName();
	if (limit.FindChannel(data) < 0)		// 制限のある場合を試せない
	{
		return false;
	}
	// チャンネルの一覧-------------------------------------------------------------------------
	std::vector<int>	anCh	= { -1, data.GetChannels(), 0 };
	for (int nCh = 0; nCh < data.GetChannels(); ++nCh)
	{
		anCh.push_back(nCh);
	}
	// 条件の組合せごとに比べる-----------------------------------------------------------------
	const int64_t	nSteps	= data.GetSteps();
	const int64_t	anRange[][2]	= { { 0, nSteps }, { 3, nSteps - 2 }, { 5, 6 }, { 0, nSteps + 1 }, { -1, 5 }, { 7, 7 } };
	bool			bSame	= true;
	for (const auto& range : anRange)
	{
		for (const int nColumns : { 1, 2, 7, 100, 640 })
		{
			for (int nCase = 0; nCase < 8; ++nCase)
			{
				const CHsDispLimit*			pLimit		= (nCase & 1) != 0 ? &limit : nullptr;
				const bool					bCorrect	= (nCase & 2) != 0;
				const HsPlotColumn			init		= { 1.0, 2.0, 3.0, -1 };
				const size_t				nSize		= anCh.size() * static_cast<size_t>(nColumns);
				std::vector<HsPlotColumn>	aMulti(nSize, init);
				std::vector<HsPlotColumn>	aSingle(nSize, init);
				std::vector<HsDecimateJob>	aJob(anCh.size());
				for (size_t i = 0; i < aJob.size(); ++i)
				{
					aJob[i].nCh		= anCh[i];
					aJob[i].pOut	= &aMulti[i * static_cast<size_t>(nColumns)];
				}
				HsDecimateChannels(data, aJob.data(), static_cast<int>(aJob.size()), range[0], range[1], nColumns,
					pLimit, bCorrect, (nCase & 4) != 0 ? 5 : 2);
				for (size_t i = 0; i < aJob.size(); ++i)
				{
					bSame = bSame && aJob[i].bOk == HsDecimate(data, anCh[i], range[0], range[1], nColumns,
						&aSingle[i * static_cast<size_t>(nColumns)], pLimit, bCorrect);
				}
				bSame = bSame && std::memcmp(aMulti.data(), aSingle.data(), nSize * sizeof(HsPlotColumn)) == 0;
			}
		}
	}
	return bSame;
}
