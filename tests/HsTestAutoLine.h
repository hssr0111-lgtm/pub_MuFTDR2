#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	HsTestAutoLine.h
//	目的		:	自動の読み取り線の確認。閾値の検索は、継続条件が2以上のときは旧版と動作が違うので、旧版の正解は
//					旧版の手順で、今の結果は素朴な手順で確かめる。欠測の前後の検索も、素朴な手順で確かめる
//	作成		:	2026/12/30	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <algorithm>
#include <cstdint>
#include <utility>
#include <vector>

#include "core/HsAutoLine.h"

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsTestCrossOne
// [機能]	1つの条件で、閾値をまたぐ点を検索して加える
// [引数]	data		: 対象のデータ。周波数の混じるデータは使わない
//			cond		: 検索の条件
//			nFrom		: 検索を始めるステップ番号
//			bCorrect	: true:遅れの補正をする
//			bOld		: true:旧版の手順(継続条件に足りずに戻ると、探す向きが反転する)、false:今の仕様
//			anLine		: 線の位置
// [戻値]	なし
// [備考]	今の仕様は、「向こう側の点が継続条件の数だけ続いたら、その最初の点」を1か所ずつ調べる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
inline void HsTestCrossOne(const CHsDataMF& data, const HsAutoLineCond& cond, int64_t nFrom, bool bCorrect, bool bOld,
	std::vector<int64_t>& anLine)
{
	if (cond.nItem < 0 || cond.nItem >= data.GetChannels())
	{
		return;
	}
	if (!cond.bAdd)
	{
		anLine.clear();
	}
	// 有効な点の一覧と、最初の向き-----------------------------------------------------------------
	std::vector<std::pair<int64_t, double>>	aPoint;
	for (int64_t i = nFrom; i < data.GetSteps(); ++i)
	{
		const double	d	= data.GetData(cond.nItem, i, bCorrect);
		if (data.GetChannel(cond.nItem).IsValidValue(d))
		{
			aPoint.emplace_back(i, d);
		}
	}
	const double	dTh		= cond.dThreshold;
	const double	dFirst	= data.GetData(cond.nItem, nFrom, bCorrect);
	const size_t	nMax	= cond.nSearchNum == 0 ? SIZE_MAX : anLine.size() + static_cast<size_t>(std::max(0, cond.nSearchNum));
	bool			bUp		= cond.nCond == HS_AUTOLINE_ABOVE || (cond.nCond == HS_AUTOLINE_CROSS && dFirst < dTh);
	bool			bEnable	= cond.nCond == HS_AUTOLINE_ABOVE ? !(dFirst > dTh) : cond.nCond == HS_AUTOLINE_BELOW ? !(dFirst < dTh) : true;
	const auto		IsFar	= [&](size_t k)	{ return bUp ? aPoint[k].second >= dTh : aPoint[k].second <= dTh; };
	const auto		Add		= [&](int64_t nPos)
	{
		const bool	bNew	= std::find(anLine.begin(), anLine.end(), nPos) == anLine.end();
		if (bNew)
		{
			anLine.push_back(nPos);
		}
		return bNew;
	};
	// 旧版の手順===================================================================================
	if (bOld)
	{
		bool		bSearch	= false;
		uint32_t	nCnt	= 0;
		int64_t		nPos	= 0;
		for (size_t k = 0; k < aPoint.size() && anLine.size() < nMax; ++k)
		{
			if (!IsFar(k))
			{
				bEnable = true;
				if (bSearch)
				{
					nPos	= aPoint[k].first;
					bUp		= !bUp;
					nCnt	= 0;
				}
			}
			else if (bEnable && bSearch)
			{
				++nCnt;
			}
			else if (bEnable)
			{
				nPos	= aPoint[k].first;
				nCnt	= 1;
				bSearch	= true;
			}
			if (nCnt >= cond.nContinue)
			{
				if (cond.nCond != (bUp ? HS_AUTOLINE_BELOW : HS_AUTOLINE_ABOVE) && Add(nPos))
				{
					bEnable = false;
				}
				nCnt	= 0;
				bSearch	= false;
				bUp		= cond.nCond == HS_AUTOLINE_CROSS ? !bUp : bUp;
			}
		}
		return;
	}
	// 今の仕様=====================================================================================
	for (size_t k = 0; k < aPoint.size() && anLine.size() < nMax; )
	{
		const bool	bFar	= IsFar(k);
		if (!bFar || !bEnable)
		{
			bEnable = bEnable || !bFar;
			++k;
			continue;
		}
		size_t	nEnd	= k;
		while (nEnd < aPoint.size() && nEnd - k < cond.nContinue && IsFar(nEnd))
		{
			++nEnd;
		}
		if (nEnd - k >= cond.nContinue)
		{
			bEnable	= !Add(aPoint[k].first);
			bUp		= cond.nCond == HS_AUTOLINE_CROSS ? !bUp : bUp;
		}
		k = nEnd;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsTestCross
// [機能]	検索の結果が今の仕様どおりかを確かめて、線を旧版の結果に置き換える(続けて旧版の正解と比べるため)
// [引数]	data		: 対象のデータ
//			aCond		: 検索の条件。2つ目からは追加
//			nFrom		: 検索を始めるステップ番号。負は 0
//			bCorrect	: true:遅れの補正をする
//			before		: 検索の前の線
//			lines		: 検索の後の線
// [戻値]	true:今の仕様どおり
// [備考]	継続条件が1以下だけなら、旧版と同じ動作なので何もしない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
inline bool HsTestCross(const CHsDataMF& data, const CHsAutoLineCondArray& aCond, int64_t nFrom, bool bCorrect,
	const CHsReadLine& before, CHsReadLine& lines)
{
	bool					bChanged	= false;
	std::vector<int64_t>	anNew, anOld;
	for (int64_t i = 0; i < before.GetSize(); ++i)
	{
		anNew.push_back(before.GetAt(i));
	}
	anOld = anNew;
	for (int64_t i = 0; i < aCond.GetSize(); ++i)
	{
		HsAutoLineCond	cond	= aCond[i];
		cond.bAdd	= cond.bAdd || i > 0;
		bChanged	= bChanged || cond.nContinue > 1;
		// 継続条件が 0 のときは、旧版の手順のまま
		HsTestCrossOne(data, cond, std::max<int64_t>(0, nFrom), bCorrect, cond.nContinue == 0, anNew);
		HsTestCrossOne(data, cond, std::max<int64_t>(0, nFrom), bCorrect, true, anOld);
	}
	std::sort(anNew.begin(), anNew.end());
	bool	bSame	= static_cast<int64_t>(anNew.size()) == lines.GetSize();
	for (size_t i = 0; bSame && i < anNew.size(); ++i)
	{
		bSame = anNew[i] == lines.GetAt(static_cast<int64_t>(i));
	}
	if (bChanged)
	{
		lines.RemoveAll();
		for (const int64_t nPos : anOld)
		{
			lines.Add(nPos);
		}
	}
	return bSame;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsTestMissing
// [機能]	欠測の前後の検索を、素朴な手順で行う
// [引数]	data		: 対象のデータ
//			cond		: 検索の条件
//			nFrom		: 検索を始めるステップ番号。0 以上
//			bCorrect	: true:遅れの補正をする
//			anLine		: 線の位置。検索の前の線を渡す
// [戻値]	なし。anLine は昇順
// [備考]	点を全部並べてから、欠測の区間を決めて、点ごとに開始と終わりを調べる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
inline void HsTestMissing(const CHsDataMF& data, const HsAutoLineCond& cond, int64_t nFrom, bool bCorrect,
	std::vector<int64_t>& anLine)
{
	if (!cond.bAdd)
	{
		anLine.clear();
	}
	const size_t	nMax	= cond.nSearchNum == 0 ? SIZE_MAX : anLine.size() + static_cast<size_t>(cond.nSearchNum);
	// 点の一覧。周波数の違うグループのチャンネルは、元の点ごと--------------------------------------
	const int			nCh		= cond.nItem;
	std::vector<int64_t>	anPos;
	std::vector<char>		abValid;
	const auto			Put		= [&](int64_t nPos, double d)
	{
		anPos.push_back(nPos);
		abValid.push_back(data.GetChannel(nCh).IsValidValue(d));
	};
	if (data.IsCommonAxisChannel(nCh))
	{
		for (int64_t i = nFrom; i < data.GetSteps(); ++i)
		{
			Put(i, data.GetData(nCh, i, bCorrect));
		}
	}
	else
	{
		const CHsDataGroup&	group	= data.GetGroup(data.GetChannelGroup(nCh));
		const int64_t		nDelay	= bCorrect ? data.GetDelaySteps(nCh) : 0;
		for (int64_t r = group.RowFrom(nFrom + nDelay); r < group.m_nRows; ++r)
		{
			const int64_t	nStart	= group.RowStart(r);
			const int64_t	nPos	= std::max<int64_t>(nStart - nDelay, 0);
			if (nPos >= data.GetSteps())
			{
				break;
			}
			Put(nPos, nStart < 0 || nPos + nDelay != nStart ? data.GetData(nCh, nPos, bCorrect) : data.GetRowValue(nCh, r));
		}
	}
	// 欠測の区間の中の点に印を付ける---------------------------------------------------------------
	const size_t		n		= anPos.size();
	std::vector<char>	abGap(n, 0);
	bool				bFound	= false;
	for (size_t a = 0, b = 0; a < n; a = b)
	{
		for (b = a + 1; b < n && abValid[b] == abValid[a]; ++b)
		{
		}
		if (!abValid[a] && (a == 0 || b - a >= static_cast<size_t>(cond.nMissing)))
		{
			std::fill(abGap.begin() + static_cast<ptrdiff_t>(a), abGap.begin() + static_cast<ptrdiff_t>(b), char(1));
			bFound = true;
		}
	}
	if (!bFound)
	{
		std::sort(anLine.begin(), anLine.end());
		return;
	}
	// 有効な点ごとに、開始と終わりかを調べる-------------------------------------------------------
	const auto	Add		= [&](int64_t nPos)
	{
		if (anLine.size() < nMax && std::find(anLine.begin(), anLine.end(), nPos) == anLine.end())
		{
			anLine.push_back(nPos);
		}
	};
	bool	bBefore	= false;	// これより前に有効な点がある
	for (size_t k = 0; k < n; ++k)
	{
		if (!abValid[k])
		{
			continue;
		}
		// 直前の有効な点との間に欠測があるか。最初の有効な点は、欠測の後か、データの先頭
		bool	bStart	= !bBefore && k == 0 && nFrom == 0;
		for (size_t i = k; i > 0 && !abValid[i - 1]; --i)
		{
			bStart = bStart || abGap[i - 1];
		}
		size_t	nNext	= k + 1;
		bool	bEnd	= false;
		for (; nNext < n && !abValid[nNext]; ++nNext)
		{
			bEnd = bEnd || abGap[nNext];
		}
		bEnd	= bEnd || nNext == n;
		bBefore	= true;
		if (bStart && cond.nCond != HS_AUTOLINE_BELOW)
		{
			Add(anPos[k]);
		}
		if (bEnd && cond.nCond != HS_AUTOLINE_ABOVE)
		{
			Add(anPos[k]);
		}
	}
	std::sort(anLine.begin(), anLine.end());
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsTestSameMissing
// [機能]	欠測の前後の検索の結果が、素朴な手順と同じかを確かめる
// [引数]	data		: 対象のデータ
//			cond		: 検索の条件
//			nFrom		: 検索を始めるステップ番号。0 以上
//			bCorrect	: true:遅れの補正をする
//			anOld		: 検索の前の線
// [戻値]	true:同じ
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
inline bool HsTestSameMissing(const CHsDataMF& data, const HsAutoLineCond& cond, int64_t nFrom, bool bCorrect,
	const std::vector<int64_t>& anOld = {})
{
	CHsReadLine	lines;
	for (const int64_t nPos : anOld)
	{
		lines.Add(nPos);
	}
	std::vector<int64_t>	want	= anOld;
	HsTestMissing(data, cond, nFrom, bCorrect, want);
	bool	bSame	= HsAutoLineSearchValue(data, cond, nFrom, bCorrect, lines) == EHsAutoLineResult::Ok
		&& lines.GetSize() == static_cast<int64_t>(want.size());
	for (size_t i = 0; bSame && i < want.size(); ++i)
	{
		bSame = lines.GetAt(static_cast<int64_t>(i)) == want[i];
	}
	return bSame;
}
