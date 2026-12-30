//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ・計算）
//	ファイル名	:	HsIntegAnal.cpp
//	目的		:	積算の演算
//	作成		:	2026/12/25	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "core/HsIntegAnal.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "lib/HsFuncParser/HsFuncParser.h"
#include "lib/HsMath/HsMathVC6.h"
#include "lib/base/HsNumText.h"

namespace
{
	constexpr int64_t	BLOCK_STEPS		= 512;		// 積算で、一度に読むステップ数
	constexpr int		MAX_POSITIONS	= 100000;	// 読み取り線の数の上限

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CalcLineStat
	// [機能]	1本の読み取り線の統計を、区分を先に、全体を後に計算する
	// [引数]	data		: 対象のデータ
	//			info		: 積算の定義(位置はデータ番号)
	//			stat		: 結果の格納先
	//			nLine		: 読み取り線の番号
	//			nLines		: 読み取り線の数
	//			nStart		: 遅れを加えた開始位置
	//			nLength		: 積算する長さ
	//			bDelay		: 遅れの補正をするか
	//			pProgress	: 進捗の通知先。nullptr 可
	//			nThreads	: 統計のスレッド数。0 は自動
	//			views		: 行の単位で計算するグループのデータ
	// [戻値]	Ok、または統計の失敗の内容
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	EHsAnalResult CalcLineStat(const CHsDataMF& data, const CHsIntegralDataArray& info, CHsStatResult& stat, int nLine,
		int nLines, int64_t nStart, int64_t nLength, bool bDelay, IHsProgress* pProgress, int nThreads,
		const CHsGroupViews& views)
	{
		const int	nMulti	= info.m_rngInfo.GetMultiCount();
		int64_t		nDone	= 0;
		for (int i = 0; i <= nMulti; ++i)
		{
			const int	k	= i < nMulti ? i + 1 : 0;
			const HsStatSegment	segment{ nStart + info.m_rngInfo.m_naDelay[k], info.m_rngInfo.m_naRange[k] };
			const int64_t		nRow	= static_cast<int64_t>(nLine) * (nMulti + 1) + i;
			const EHsAnalResult	eResult	= stat.Calc(data, nRow, segment, bDelay, pProgress, nDone,
				std::max<int64_t>(1, nLength), HsProgressStage{ nLine, nLines, HS_PHASE_AVERAGE }, nThreads, &views);
			if (eResult != EHsAnalResult::Ok)
			{
				return eResult;
			}
		}
		return EHsAnalResult::Ok;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	AccumulateLine
	// [機能]	1本の読み取り線の値を、ステップごとに総計と区分へ足し込む
	// [引数]	data		: 対象のデータ
	//			info		: 積算の定義(位置はデータ番号)
	//			anCh		: 項目ごとのチャンネル番号。負なら足さない
	//			nLine		: 読み取り線の番号
	//			nLines		: 読み取り線の数
	//			nStart		: 遅れを加えた開始位置
	//			nLength		: 積算する長さ
	//			bDelay		: 遅れの補正をするか
	//			pSum		: この読み取り線の積算値。区分、項目の順に並び、区分 0 は総計
	//			pProgress	: 進捗の通知先。nullptr 可
	//			views		: 行の単位で計算するグループのデータ
	// [戻値]	false:中止か確保の失敗
	// [備考]	共通の時間軸でないグループのチャンネルは、元の点を、始まる位置の区間と区分に数える。
	//			1点は「共通の時間軸の周波数 / グループの周波数」ステップの時間なので、合計にこの比を掛ける。
	//			乗数や Sys_SmpRateHz は、ほかの項目と同じ共通の時間軸のまま使える
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool AccumulateLine(const CHsDataMF& data, const CHsIntegralDataArray& info, const CHsIntArray& anCh, int nLine,
		int nLines, int64_t nStart, int64_t nLength, bool bDelay, double* pSum, IHsProgress* pProgress,
		const CHsGroupViews& views)
	{
		const int	nItems		= static_cast<int>(info.GetSize());
		// 区分の番号 nType は開始位置を過ぎるたびに切り替える
		int64_t		nPosIndex	= 0;
		int64_t		nPosChange	= 0;
		int			nType		= 0;
		if (info.IsStepCalc() && nPosIndex < info.m_naPos.GetSize())
		{
			nPosChange	= info.m_naPos[nPosIndex];
			nType		= info.m_naType[nPosIndex] + 1;
		}
		// 行の単位で数える項目の、次の行と終わりの行。合計は時間の比を掛ける前を別に持つ
		CHsInt64Array	anRow, anRowEnd;
		CHsDoubleArray	adRowSum;
		if (!anRow.SetSize(nItems) || !anRowEnd.SetSize(nItems)
			|| !adRowSum.SetSize(static_cast<int64_t>(info.StepCount()) * nItems))
		{
			return false;
		}
		for (int j = 0; j < nItems; ++j)
		{
			if (anCh[j] >= 0 && views.Find(anCh[j]))
			{
				anRow[j]	= data.RowFrom(anCh[j], nStart);
				anRowEnd[j]	= data.RowFrom(anCh[j], nStart + nLength);
			}
		}
		// 値を足す。区分があれば、区分の合計にも足す-----------------------------------------------
		const bool	bStep	= info.IsStepCalc();
		const auto	Add		= [&](int j, const double* pValue, int64_t nCount, double* pTo)
		{
			const CHsIntegralData&	item	= info[j];
			double&					total	= pTo[j];
			double&					part	= pTo[static_cast<int64_t>(nType) * nItems + j];
			// 途中の合計はローカル変数に置く。区分 0 は総計と同じ場所なので、2回足す
			double					dTotal	= total;
			double					dPart	= part;
			const bool				bSame	= bStep && nType == 0;
			for (int64_t i = 0; i < nCount; ++i)
			{
				// 有効範囲外の値も足す。VC6の比較では非数は下限より小さい
				double	dVal	= pValue[i];
				if (item.m_bUseLowLimit && HsVcLt(dVal, item.m_fLowLimit))
				{
					dVal = item.m_fLowLimit;
				}
				else if (item.m_bUseHighLimit && dVal > item.m_fHighLimit)
				{
					dVal = item.m_fHighLimit;
				}
				// 非数の符号は後の式の文字列に出る。足し算の書き方で変わるので、
				// これまでの版と同じに決めておく。総計は先の非数、区分の合計は後の非数が残る
				if (std::isnan(dVal))
				{
					dTotal	= std::isnan(dTotal) ? dTotal : dVal;
					dPart	= dVal;
					continue;
				}
				dTotal	+= dVal;
				dTotal	= bSame ? dTotal + dVal : dTotal;
				dPart	+= dVal;
			}
			if (bStep && !bSame)
			{
				part = dPart;
			}
			total = dTotal;
		};
		// 区分が同じステップをまとめて足し込む-----------------------------------------------------
		double	adValue[BLOCK_STEPS];
		int64_t	nNotify	= 0;		// 次に進捗を知らせるステップ
		int64_t	nEnd	= 0;
		for (int64_t y = 0; y < nLength; y = nEnd)
		{
			if (pProgress && y == nNotify)
			{
				pProgress->OnStage(HsProgressStage{ nLine, nLines, HS_PHASE_INTEGRAL, y, nLength });
				if (!pProgress->OnProgress(y, nLength))
				{
					return false;
				}
			}
			nNotify	= y / 4096 * 4096 + 4096;
			nEnd	= std::min({ nLength, y + BLOCK_STEPS, nNotify });
			if (bStep)
			{
				// 切り替えは1ステップに1回。過ぎた位置が残っていれば、次のステップでまた切り替える
				if (y >= nPosChange)
				{
					nType = info.m_naType[nPosIndex] + 1;
					if (nPosIndex < info.m_naPos.GetUpperBound())
					{
						nPosChange	= info.m_naPos[++nPosIndex];
						nEnd		= nPosChange <= y ? y + 1 : nEnd;
					}
				}
				nEnd = nPosChange > y ? std::min(nEnd, nPosChange) : nEnd;
			}
			// 項目ごとの加算-----------------------------------------------------------------------
			for (int j = 0; j < nItems; ++j)
			{
				if (anCh[j] < 0)
				{
					continue;
				}
				const CHsDataMF*	pView	= views.Find(anCh[j]);
				if (!pView)
				{
					data.ReadValues(anCh[j], nStart + y, nEnd - y, adValue, bDelay);
					Add(j, adValue, nEnd - y, pSum);
					continue;
				}
				// このまとまりの終わりまでに始まる行
				const int64_t	nRowEnd	= std::min(anRowEnd[j], data.RowFrom(anCh[j], nStart + nEnd));
				while (anRow[j] < nRowEnd)
				{
					const int64_t	nCount	= std::min(BLOCK_STEPS, nRowEnd - anRow[j]);
					pView->ReadValues(views.Column(anCh[j]), anRow[j], nCount, adValue, bDelay);
					Add(j, adValue, nCount, adRowSum.GetData());
					anRow[j] += nCount;
				}
			}
		}
		// 行の単位の合計を、1点の時間の比を掛けて足す
		for (int j = 0; j < nItems; ++j)
		{
			if (anCh[j] < 0 || !views.Find(anCh[j]))
			{
				continue;
			}
			const CHsDataGroup&	group	= data.GetGroup(data.GetChannelGroup(anCh[j]));
			const double		dRatio	= group.GetRatioNum() / group.GetRatioDen();
			for (int k = 0; k < info.StepCount(); ++k)
			{
				pSum[static_cast<int64_t>(k) * nItems + j] += adRowSum[static_cast<int64_t>(k) * nItems + j] * dRatio;
			}
		}
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SetFormulaVars
	// [機能]	式で使う固定の変数と、チャンネルの平均値の変数を設定する
	// [引数]	parser		: 式の計算器
	//			data		: 対象のデータ
	//			stat		: 計算済みの統計
	//			nRow		: この読み取り線の全体の統計の行
	//			nLength		: 積算する長さ
	//			strError	: 失敗の内容の出力先
	// [戻値]	false:式の計算の失敗
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool SetFormulaVars(CHsFuncParser& parser, const CHsDataMF& data, const CHsStatResult& stat, int64_t nRow,
		int64_t nLength, CHsString& strError)
	{
		double		dVal	= 0.0;
		CHsString	str;
		str.Format("Sys_Steps=%d", static_cast<int>(nLength));
		if (parser.Calculate(str, &dVal) != CHsFuncParser::STATEMENT_OK)
		{
			strError = "固定データの入力データセット中にエラー\n" + str;
			return false;
		}
		str = CHsString("Sys_SmpRateHz=") + HsFormatG(data.GetSmpRateHz());
		if (parser.Calculate(str, &dVal) != CHsFuncParser::STATEMENT_OK)
		{
			strError = "固定データの入力データセット中にエラー\n" + str;
			return false;
		}
		// チャンネルの平均値の変数-----------------------------------------------------------------
		for (int x = 0; x < data.GetChannels(); ++x)
		{
			// 旧版は %g (有効6桁)の文字列で渡す
			str = CHsString("Avg_") + data.GetChannel(x).GetTagName() + "="
				+ HsFormatG(stat.GetValue(HS_STAT_AVG, nRow, x));
			if (parser.Calculate(str, &dVal) != CHsFuncParser::STATEMENT_OK)
			{
				strError = "平均値の入力中にエラーが発生しました\n" + str;
				return false;
			}
		}
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CalcItemValues
	// [機能]	項目と区分ごとに、後処理の後の値を求める
	// [引数]	parser		: 変数を設定した式の計算器
	//			info		: 積算の定義
	//			pSum		: この読み取り線の積算値
	//			pValue		: 値の格納先。並びは pSum と同じ
	//			strError	: 失敗の内容の出力先
	// [戻値]	false:式の計算の失敗
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool CalcItemValues(CHsFuncParser& parser, const CHsIntegralDataArray& info, const double* pSum, double* pValue,
		CHsString& strError)
	{
		const int	nItems	= static_cast<int>(info.GetSize());
		const int	nSteps	= info.StepCount();
		double		dVal	= 0.0;
		CHsString	str;
		for (int i = 0; i < nItems; ++i)
		{
			const CHsIntegralData&	item	= info[i];
			for (int j = 0; j < nSteps; ++j)
			{
				const int64_t	k	= static_cast<int64_t>(j) * nItems + i;
				if (item.m_strFunc.IsEmpty())
				{
					pValue[k] = pSum[k] * item.m_fMulVal + item.m_fAddVal;
					continue;
				}
				// 旧版は %g に丸めた積算値を式に渡す(直すときはここ)
				str = CHsString("VAL=") + HsFormatG(pSum[k]);
				if (parser.Calculate(str, &dVal) != CHsFuncParser::STATEMENT_OK
					|| parser.Calculate(item.m_strFunc, &dVal) != CHsFuncParser::STATEMENT_OK)
				{
					strError = "積分計算中にエラーが発生しました\n" + str;
					return false;
				}
				pValue[k] = dVal;
			}
		}
		return true;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsCalcIntegrate
// [機能]	読み取り線ごとに、統計と積算をして、後処理の式を計算する
// [引数]	data		: 対象のデータ
//			idc			: 積算の定義
//			aPos		: 読み取り線の位置(データ番号)
//			bDelay		: 遅れの補正をするか
//			result		: 結果。Ok 以外では変えない
//			pProgress	: 進捗の通知先。nullptr なら通知しない
//			pError		: 失敗の内容(UTF-8)の格納先。nullptr なら返さない
//			nThreads	: 統計のスレッド数。0 は自動
// [戻値]	Ok、NoData、BadArgument、NoMemory、OutOfRange、FormulaError、Canceled
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsAnalResult HsCalcIntegrate(const CHsDataMF& data, const CHsIntegralDataArray& idc, const CHsInt64Array& aPos, bool bDelay,
	CHsIntegResult& result, IHsProgress* pProgress, CHsString* pError, int nThreads)
{
	// 失敗の内容を入れて、eResult を返す
	const auto	Fail	= [pError](EHsAnalResult eResult, const CHsString& strMessage)
	{
		if (pError)
		{
			*pError = strMessage;
		}
		return eResult;
	};
	// 条件チェック=================================================================================
	if (data.GetChannels() <= 0 || data.GetAbsSteps() <= 0 || !idc.IsValid() || aPos.IsEmpty())
	{
		return Fail(EHsAnalResult::NoData, "");
	}
	if (aPos.GetSize() > MAX_POSITIONS)
	{
		return Fail(EHsAnalResult::BadArgument, "");
	}
	// 定義の位置の換算と、大きさ===================================================================
	CHsIntegralDataArray	info	= idc;
	info.SetPos(data.GetSmpRateHz());

	const int	nNumPos			= static_cast<int>(aPos.GetSize());
	const int	nMulti			= info.m_rngInfo.GetMultiCount();
	const int	nPerPos			= nMulti + 1;
	const int	nItems			= static_cast<int>(info.GetSize());
	const int	nSteps			= info.StepCount();
	const int64_t	nDataSteps	= data.GetSteps();
	const int	nRange0			= info.m_rngInfo.m_naRange[0];
	const int	nDelay0			= info.m_rngInfo.m_naDelay[0];

	// 結果の領域の確保=============================================================================
	CHsIntegResult	work;
	work.m_aItem	= info;
	work.m_straStep	= info.m_straStep;
	const int64_t	nCells	= static_cast<int64_t>(nNumPos) * nSteps * nItems;
	if (nCells > 16 * 1024 * 1024 || !work.m_adValue.SetSize(nCells) || !work.m_adSum.SetSize(nCells)
		|| !work.m_stat.Init(data, static_cast<int64_t>(nNumPos) * nPerPos))
	{
		return Fail(EHsAnalResult::NoMemory, "");
	}
	work.m_nPositions = nNumPos;
	for (int64_t i = 0; i < info.m_naPos.GetSize(); ++i)
	{
		work.m_anStepPos.Add(info.m_naPos[i]);
		work.m_anStepType.Add(info.m_naType[i]);
	}

	// 項目ごとのチャンネル番号(TAGがなければ負)====================================================
	CHsIntArray	anCh;
	if (!anCh.SetSize(nItems))
	{
		return Fail(EHsAnalResult::NoMemory, "");
	}
	for (int i = 0; i < nItems; ++i)
	{
		anCh[i] = data.Tag2Index(info[i].m_strTag);
	}

	CHsGroupViews	views;
	if (!views.Init(data))
	{
		return Fail(EHsAnalResult::NoMemory, "");
	}

	// 読み取り線ごとの計算=========================================================================
	for (int nCnt = 0; nCnt < nNumPos; ++nCnt)
	{
		// 検索範囲の確認---------------------------------------------------------------------------
		const int64_t	nLinePos	= std::clamp<int64_t>(aPos[nCnt], 0, UINT32_MAX);
		// 旧版は遅れ補正の指定にかかわらず GetSteps() で調べる
		const int64_t	nStart		= nLinePos + nDelay0;
		if (nStart + nRange0 >= nDataSteps || nStart < 0)
		{
			return Fail(EHsAnalResult::OutOfRange, "検索範囲がデータ範囲を超えています");
		}
		// 積算する長さ-----------------------------------------------------------------------------
		// ClipData: 長さ 0 は全体。終わりは GetSteps() まで
		const int64_t	nClip	= nRange0 == 0 ? nDataSteps : nRange0;
		const int64_t	nEnd	= std::min(nStart + nClip, nDataSteps);
		const int64_t	nLength	= nEnd - nStart;
		if (nLength < 0)
		{
			return Fail(EHsAnalResult::OutOfRange, "検索範囲がデータ範囲を超えています");
		}

		if (work.m_anStart.Add(nStart) < 0)
		{
			return Fail(EHsAnalResult::NoMemory, "");
		}
		// 統計と積算-------------------------------------------------------------------------------
		const EHsAnalResult	eStat	= CalcLineStat(data, info, work.m_stat, nCnt, nNumPos, nStart, nLength, bDelay,
			pProgress, nThreads, views);
		if (eStat != EHsAnalResult::Ok)
		{
			return Fail(eStat, "");
		}
		double*	pSum	= work.m_adSum.GetData() + static_cast<int64_t>(nCnt) * nSteps * nItems;
		if (!AccumulateLine(data, info, anCh, nCnt, nNumPos, nStart, nLength, bDelay, pSum, pProgress, views))
		{
			return Fail(EHsAnalResult::Canceled, "");
		}

		// 後処理。計算器は読み取り線ごとに作るので、式で代入した変数は次の項目に残る---------------
		CHsFuncParser	parser;
		CHsString		strError;
		double*			pValue	= work.m_adValue.GetData() + static_cast<int64_t>(nCnt) * nSteps * nItems;
		if (!SetFormulaVars(parser, data, work.m_stat, static_cast<int64_t>(nCnt) * nPerPos + nMulti, nLength, strError)
			|| !CalcItemValues(parser, info, pSum, pValue, strError))
		{
			return Fail(EHsAnalResult::FormulaError, strError);
		}
	}
	// 結果の受け渡し===============================================================================
	result = std::move(work);
	return EHsAnalResult::Ok;
}
