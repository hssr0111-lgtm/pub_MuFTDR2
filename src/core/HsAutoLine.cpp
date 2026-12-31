//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ・計算）
//	ファイル名	:	HsAutoLine.cpp
//	目的		:	読み取り線の自動追加と条件ファイル
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "core/HsAutoLine.h"

#include <algorithm>
#include <utility>

#include "lib/HsMisc/HsProfile.h"

namespace
{
	constexpr int64_t	PROGRESS_COUNT	= 200;	// 1回の検索で進み具合を知らせる回数の目安

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	Appenderクラスの宣言、1回の検索で読み取り線を加える。同じ位置の線は加えない
	// [備考]	加える位置は減らないこと
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class Appender
	{
	public:
		// anLine は線を加える先の配列
		explicit Appender(CHsInt64Array& anLine) : m_anLine(anLine) {}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	Appender::Init
		// [機能]	検索前からある線の位置を控えて、昇順に並べる
		// [引数]	なし
		// [戻値]	true:成功、false:確保に失敗
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		bool	Init()
		{
			for (int64_t i = 0; i < m_anLine.GetSize(); ++i)
			{
				if (m_anOld.Add(m_anLine[i]) < 0)
				{
					return false;
				}
			}
			m_anOld.QuickSort();
			return true;
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	Appender::Add
		// [機能]	読み取り線を1本加える
		// [引数]	nPos	: 線の位置(ステップ番号)
		// [戻値]	true:加えた、false:同じ位置の線がある、または確保に失敗
		// [備考]	確保の失敗は IsFailed で区別する
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		bool	Add(int64_t nPos)
		{
			// 同じ位置の線は加えない---------------------------------------------------------------
			if (nPos == m_nLast || std::binary_search(m_anOld.GetData(), m_anOld.GetData() + m_anOld.GetSize(), nPos))
			{
				return false;
			}
			if (m_anLine.Add(nPos) < 0)
			{
				m_bFailed = true;
				return false;
			}
			m_nLast = nPos;
			return true;
		}
		bool	IsFailed() const	{ return m_bFailed;		}	// true:確保に失敗した

	private:
		CHsInt64Array&	m_anLine;				// 線を加える先
		CHsInt64Array	m_anOld;				// 検索前からある線の位置(昇順)
		int64_t			m_nLast		= -1;		// 最後に加えた位置
		bool			m_bFailed	= false;	// 確保に失敗したか
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Prepare
	// [機能]	検索の前の共通処理。追加でなければ線を消し、線の本数の上限を決める
	// [引数]	data	: 対象のデータ
	//			cond	: 検索の条件
	//			anLine	: 読み取り線の位置の配列
	//			nMax	: 検索後の線の本数の上限を返す
	// [戻値]	true:検索する、false:検索しない(項目が未選択、またはもう加えられない)
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool Prepare(const CHsDataMF& data, const HsAutoLineCond& cond, CHsInt64Array& anLine, int64_t& nMax)
	{
		if (cond.nItem < 0 || cond.nItem >= data.GetChannels())
		{
			return false;
		}
		if (!cond.bAdd)
		{
			anLine.RemoveAll();
		}
		nMax = cond.nSearchNum == 0 ? INT64_MAX : anLine.GetSize() + cond.nSearchNum;
		return nMax > anLine.GetSize();
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	検索で調べる位置と値の並び。普通は1つずつ。共通の時間軸でないグループのチャンネルは、元の点ごとに
	//			その点の値が始まる位置だけを調べる(保持した同じ点を重ねて数えない)。
	//			速くするため、値は BLOCK 点ずつまとめて読む
	//-----------------------------------------------------------------------------------------------------------------
	class Points
	{
	public:
		Points(const CHsDataMF& data, int nCh, int64_t nFrom, bool bCorrect)
			: m_data(data)
			, m_nCh(nCh)
			, m_bCorrect(bCorrect)
			, m_nDelay(bCorrect ? data.GetDelaySteps(nCh) : 0)
			, m_nTop(nFrom)
		{
			if (!data.IsCommonAxisChannel(nCh))
			{
				m_pGroup	= &data.GetGroup(data.GetChannelGroup(nCh));
				m_nRow		= m_pGroup->RowFrom(nFrom + m_nDelay);
			}
		}

		// 次の位置。値を dVal に返す。調べる点がなければ INT64_MAX
		int64_t	Next(double& dVal)
		{
			if (m_nIndex == m_nCount && !(m_pGroup ? ReadRows() : ReadSteps()))
			{
				return INT64_MAX;
			}
			dVal = m_adVal[m_nIndex];
			return m_pGroup ? m_anPos[m_nIndex++] : m_nTop + m_nIndex++;
		}

		//	読んである値がなく、次の点が疎な表の欠測の塊で、値が無効なら、読まずに飛ばす。
		//	戻り値は飛ばした点数(0 は飛ばしていない)。nFirst と nLast は飛ばした最初と最後の点の位置
		int64_t	SkipMissing(int64_t& nFirst, int64_t& nLast)
		{
			if (m_nIndex != m_nCount)
			{
				return 0;
			}
			return m_pGroup ? SkipRows(nFirst, nLast) : SkipSteps(nFirst, nLast);
		}

	private:
		static constexpr int64_t	BLOCK	= 256;		// 一度に読む点数

		// 続きの位置の値を読む。なければ false
		bool	ReadSteps()
		{
			m_nTop		+= m_nCount;
			m_nIndex	= 0;
			m_nCount	= std::clamp<int64_t>(m_data.GetSteps() - m_nTop, 0, BLOCK);
			m_data.ReadValues(m_nCh, m_nTop, m_nCount, m_adVal, m_bCorrect);
			return m_nCount > 0;
		}

		// 続きの行の値と、始まる位置を読む。なければ false
		bool	ReadRows()
		{
			const int64_t	nSteps	= m_data.GetSteps();
			m_nIndex	= 0;
			m_nCount	= std::min(BLOCK, m_pGroup->m_nRows - m_nRow);
			if (m_nCount <= 0)
			{
				m_nCount = 0;
				return false;
			}
			m_pGroup->ReadRows(m_data.GetChannel(m_nCh), m_nRow, m_nCount, m_adVal);
			for (int64_t i = 0; i < m_nCount; ++i)
			{
				const int64_t	nStart	= m_pGroup->RowStart(m_nRow + i);
				m_anPos[i] = std::max<int64_t>(nStart - m_nDelay, 0);
				// 範囲の端に丸めた位置では、その位置の値を読む
				if (nStart < 0 || m_anPos[i] + m_nDelay != nStart || m_anPos[i] >= nSteps)
				{
					m_adVal[i] = m_data.GetData(m_nCh, m_anPos[i], m_bCorrect);
				}
			}
			m_nRow += m_nCount;
			return true;
		}

		// SkipMissing の、位置で調べる場合
		int64_t	SkipSteps(int64_t& nFirst, int64_t& nLast)
		{
			const int64_t	nPos	= m_nTop + m_nCount;
			const int64_t	nBlank	= m_data.GetBlankRun(m_nCh, nPos, m_data.GetSteps() - nPos, m_bCorrect);
			if (nBlank <= 0 || m_data.GetChannel(m_nCh).IsValidValue(m_data.GetData(m_nCh, nPos, m_bCorrect)))
			{
				return 0;
			}
			m_nTop		= nPos + nBlank;
			m_nIndex	= 0;
			m_nCount	= 0;
			nFirst		= nPos;
			nLast		= m_nTop - 1;
			return nBlank;
		}

		// SkipMissing の、元の点で調べる場合。位置を範囲の端に丸める行は、値が違いうるので飛ばさない
		int64_t	SkipRows(int64_t& nFirst, int64_t& nLast)
		{
			if (m_nRow >= m_pGroup->m_nRows || !m_pGroup->IsBlank(m_nRow)
				|| m_pGroup->RowStart(m_nRow) < std::max<int64_t>(m_nDelay, 0)
				|| m_data.GetChannel(m_nCh).IsValidValue(m_data.GetChannel(m_nCh).GetValue(m_pGroup->GetBlankRow())))
			{
				return 0;
			}
			const int64_t	nEnd	= m_pGroup->RowFrom(m_data.GetSteps() + m_nDelay);
			const int64_t	nBlank	= std::min(m_pGroup->RunLength(m_nRow), nEnd - m_nRow);
			if (nBlank <= 0)
			{
				return 0;
			}
			nFirst	= m_pGroup->RowStart(m_nRow) - m_nDelay;
			m_nRow	+= nBlank;
			nLast	= m_pGroup->RowStart(m_nRow - 1) - m_nDelay;
			return nBlank;
		}

		const CHsDataMF&	m_data;					// 対象のデータ
		const CHsDataGroup*	m_pGroup	= nullptr;	// 元の点で調べるグループ。位置で調べるなら nullptr
		int					m_nCh;					// チャンネル番号
		bool				m_bCorrect;				// true:遅れの補正をする
		int64_t				m_nDelay;				// 遅れのステップ数
		int64_t				m_nTop;					// 読んだ値の最初の位置
		int64_t				m_nRow		= 0;		// 次に読む行
		int64_t				m_nIndex	= 0;		// 次に返す値
		int64_t				m_nCount	= 0;		// 読んである値の数
		int64_t				m_anPos[BLOCK];			// 行の始まる位置
		double				m_adVal[BLOCK];			// 読んだ値
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SearchCross
	// [機能]	閾値をまたぐ点を検索して線を加える(Alt+A, Alt+M)
	// [引数]	data		: 対象のデータ
	//			cond		: 検索の条件
	//			nFrom		: 検索を始めるステップ番号
	//			bCorrect	: true:遅れ時間有効
	//			anLine		: 読み取り線の位置の配列
	//			pProgress	: 進み具合の通知先、nullptr なら通知しない
	// [戻値]	Ok、Canceled、NoMemory
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	EHsAutoLineResult SearchCross(const CHsDataMF& data, const HsAutoLineCond& cond, int64_t nFrom, bool bCorrect,
		CHsInt64Array& anLine, IHsProgress* pProgress)
	{
		// 検索の準備===============================================================================
		int64_t	nMax	= 0;
		if (!Prepare(data, cond, anLine, nMax))
		{
			return EHsAutoLineResult::Ok;
		}
		Appender	app(anLine);
		if (!app.Init())
		{
			return EHsAutoLineResult::NoMemory;
		}
		// 検索の初期値-----------------------------------------------------------------------------
		const int		nCh			= cond.nItem;
		const double	dTh			= cond.dThreshold;
		const int64_t	nSteps		= data.GetSteps();
		const int64_t	nInterval	= std::max<int64_t>(1, (nSteps - nFrom) / PROGRESS_COUNT);
		const double	dFirst		= data.GetData(nCh, nFrom, bCorrect);
		bool			bUp			= false;
		bool			bEnable		= true;
		bool			bSearch		= false;
		// 条件ごとに、探す向き(bUp)と、最初の点がすでに条件を満たすかを決める----------------------
		if (cond.nCond == HS_AUTOLINE_ABOVE)
		{
			bUp		= true;
			bEnable	= !(dFirst > dTh);
		}
		if (cond.nCond == HS_AUTOLINE_BELOW)
		{
			bEnable	= !(dFirst < dTh);
		}
		if (cond.nCond == HS_AUTOLINE_CROSS)
		{
			bUp		= dFirst < dTh;
		}
		uint32_t	nCnt	= 0;
		int64_t		nPos	= 0;
		// 検索=====================================================================================
		const CHsScaleData&	channel	= data.GetChannel(nCh);
		Points				points(data, nCh, nFrom, bCorrect);
		double				dV		= 0.0;
		int64_t				nReport	= nFrom;		// 次に進み具合を知らせる位置
		for (int64_t i = points.Next(dV); i < nSteps && anLine.GetSize() < nMax; i = points.Next(dV))
		{
			if (pProgress && i >= nReport)
			{
				nReport	+= ((i - nReport) / nInterval + 1) * nInterval;
				if (!pProgress->OnProgress(i - nFrom, nSteps - nFrom))
				{
					return EHsAutoLineResult::Canceled;
				}
			}
			// 欠測などで値がない点は飛ばす---------------------------------------------------------
			if (!channel.IsValidValue(dV))
			{
				continue;
			}
			// 閾値の向こう側にある点は、最初の位置を控えて続いた数を数える-------------------------
			if (bUp ? dV >= dTh : dV <= dTh)
			{
				if (bEnable)
				{
					if (bSearch)
					{
						++nCnt;
					}
					else
					{
						nPos	= i;
						nCnt	= 1;
						bSearch	= true;
					}
				}
			}
			// 手前側に戻った点があれば、数え直す。探す向きは変えない-------------------------------
			else
			{
				bEnable	= true;
				bSearch	= false;
				nCnt	= 0;
			}
			// 継続条件を満たしたら線を加える-------------------------------------------------------
			if (nCnt >= cond.nContinue)
			{
				if (app.Add(nPos))
				{
					bEnable = false;
				}
				if (app.IsFailed())
				{
					return EHsAutoLineResult::NoMemory;
				}
				nCnt	= 0;
				bSearch	= false;
				if (cond.nCond == HS_AUTOLINE_CROSS)
				{
					bUp = !bUp;
				}
			}
		}
		return EHsAutoLineResult::Ok;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SearchBand
	// [機能]	指定値±誤差の範囲に入る点と出る点を検索して線を加える(Alt+V)
	// [引数]	data		: 対象のデータ
	//			cond		: 検索の条件
	//			nFrom		: 検索を始めるステップ番号
	//			bCorrect	: true:遅れ時間有効
	//			anLine		: 読み取り線の位置の配列
	//			pProgress	: 進み具合の通知先、nullptr なら通知しない
	// [戻値]	Ok、Canceled、NoMemory
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	EHsAutoLineResult SearchBand(const CHsDataMF& data, const HsAutoLineCond& cond, int64_t nFrom, bool bCorrect,
		CHsInt64Array& anLine, IHsProgress* pProgress)
	{
		// 検索の準備===============================================================================
		int64_t	nMax	= 0;
		if (!Prepare(data, cond, anLine, nMax))
		{
			return EHsAutoLineResult::Ok;
		}
		Appender	app(anLine);
		if (!app.Init())
		{
			return EHsAutoLineResult::NoMemory;
		}
		const int64_t	nSteps		= data.GetSteps();
		const int64_t	nInterval	= std::max<int64_t>(1, (nSteps - nFrom) / PROGRESS_COUNT);
		const double	dLow		= cond.dThreshold - cond.dBand;
		const double	dHigh		= cond.dThreshold + cond.dBand;
		bool			bInside		= false;
		int64_t			nPrev		= nFrom;		// 直前に調べた位置
		// 検索=====================================================================================
		Points	points(data, cond.nItem, nFrom, bCorrect);
		double	d		= 0.0;
		int64_t	nReport	= nFrom;		// 次に進み具合を知らせる位置
		for (int64_t i = points.Next(d); i < nSteps && anLine.GetSize() < nMax; nPrev = i, i = points.Next(d))
		{
			if (pProgress && i >= nReport)
			{
				nReport	+= ((i - nReport) / nInterval + 1) * nInterval;
				if (!pProgress->OnProgress(i - nFrom, nSteps - nFrom))
				{
					return EHsAutoLineResult::Canceled;
				}
			}
			// 範囲に入った先頭の点と、出る直前の点に線を加える-------------------------------------
			if (d >= dLow && d <= dHigh)
			{
				if (!bInside)
				{
					bInside = true;
					if (cond.nCond != HS_AUTOLINE_BELOW)
					{
						app.Add(i);
					}
				}
			}
			else if (bInside)
			{
				bInside = false;
				if (cond.nCond != HS_AUTOLINE_ABOVE)
				{
					app.Add(nPrev);
				}
			}
			if (app.IsFailed())
			{
				return EHsAutoLineResult::NoMemory;
			}
		}
		return EHsAutoLineResult::Ok;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	MissingLinesクラスの宣言、欠測の前後に読み取り線を置く
	// [備考]	欠測が1つもなければ線を置かないので、データの最初の開始は、欠測があると分かるまで保留する
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class MissingLines : public IHsMissingScan
	{
	public:
		// app で anLine へ nMax 本まで加える
		MissingLines(Appender& app, const CHsInt64Array& anLine, int64_t nMax, int nCond, int64_t nFrom)
			: m_app(app)
			, m_anLine(anLine)
			, m_nMax(nMax)
			, m_nFrom(nFrom)
			, m_bStart(nCond != HS_AUTOLINE_BELOW)		// 欠測の後ろに線を置く
			, m_bEnd(nCond != HS_AUTOLINE_ABOVE)		// 欠測の前に線を置く
		{
		}

		// 有効な点。欠測の後なら開始
		bool	OnValid(int64_t nPos, bool bAfterGap) override
		{
			if (bAfterGap && m_bStart)
			{
				Add(nPos);
			}
			else if (m_nValid < 0 && !m_bFound && m_nFrom == 0 && m_bStart)
			{
				m_nFirst = nPos;
			}
			m_nValid = nPos;
			return IsContinued();
		}

		// 欠測になったら、直前の有効な点が終わり
		bool	OnGap(int64_t nLast, int64_t) override
		{
			m_bFound = true;
			if (m_nFirst >= 0)
			{
				Add(m_nFirst);
				m_nFirst = -1;
			}
			if (m_bEnd && nLast >= 0)
			{
				Add(nLast);
			}
			return IsContinued();
		}

		// 最後の有効な点は終わり
		void	Finish()
		{
			if (m_bFound && m_bEnd && m_nValid >= 0)
			{
				Add(m_nValid);
			}
		}

		// true:まだ線を加えられる
		bool	IsContinued() const		{ return !m_app.IsFailed() && m_anLine.GetSize() < m_nMax;	}

	private:
		// 本数の上限までは線を加える
		void	Add(int64_t nPos)
		{
			if (m_anLine.GetSize() < m_nMax)
			{
				m_app.Add(nPos);
			}
		}

		Appender&				m_app;				// 線を加える相手
		const CHsInt64Array&	m_anLine;			// 線の配列
		int64_t					m_nMax;				// 本数の上限
		int64_t					m_nFrom;			// 検索を始めた位置
		bool					m_bStart;			// 欠測の後ろに線を置く
		bool					m_bEnd;				// 欠測の前に線を置く
		int64_t					m_nFirst	= -1;	// 保留している最初の開始
		int64_t					m_nValid	= -1;	// 最後の有効な点
		bool					m_bFound	= false;	// 欠測があった
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SearchMissing
	// [機能]	欠測の前後を検索して線を加える(Alt+V)
	// [引数]	data		: 対象のデータ
	//			cond		: 検索の条件。指定値と誤差は使わない
	//			nFrom		: 検索を始めるステップ番号
	//			bCorrect	: true:遅れ時間有効
	//			anLine		: 読み取り線の位置の配列
	//			pProgress	: 進み具合の通知先、nullptr なら通知しない
	// [戻値]	Ok、Canceled、NoMemory
	// [備考]	欠測の規則は HsScanMissing
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	EHsAutoLineResult SearchMissing(const CHsDataMF& data, const HsAutoLineCond& cond, int64_t nFrom, bool bCorrect,
		CHsInt64Array& anLine, IHsProgress* pProgress)
	{
		// 検索の準備===============================================================================
		int64_t	nMax	= 0;
		if (!Prepare(data, cond, anLine, nMax))
		{
			return EHsAutoLineResult::Ok;
		}
		Appender	app(anLine);
		if (!app.Init())
		{
			return EHsAutoLineResult::NoMemory;
		}
		// 検索=====================================================================================
		MissingLines			lines(app, anLine, nMax, cond.nCond, nFrom);
		int64_t					nEnd	= -1;
		const EHsAutoLineResult	eResult	= HsScanMissing(data, cond.nItem, nFrom, bCorrect, cond.nMissing, lines, nEnd,
			pProgress);
		if (app.IsFailed())
		{
			return EHsAutoLineResult::NoMemory;
		}
		if (eResult != EHsAutoLineResult::Ok)
		{
			return eResult;
		}
		lines.Finish();
		return app.IsFailed() ? EHsAutoLineResult::NoMemory : EHsAutoLineResult::Ok;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CopyLines
	// [機能]	読み取り線の位置を配列に写す
	// [引数]	lines	: 読み取り線
	//			anLine	: 写し先
	// [戻値]	true:成功、false:確保に失敗
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool CopyLines(const CHsReadLine& lines, CHsInt64Array& anLine)
	{
		for (int64_t i = 0; i < lines.GetSize(); ++i)
		{
			if (anLine.Add(lines.GetAt(i)) < 0)
			{
				return false;
			}
		}
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Run
	// [機能]	線の位置の写しに対して検索を実行する。成功したときだけ lines を置き換えて並べる
	// [引数]	lines		: 読み取り線
	//			pProgress	: 進み具合の通知先、nullptr なら通知しない
	//			func		: 配列に線を加える検索の処理
	// [戻値]	検索の結果。最後の通知で中止されたら Canceled
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	template <class FUNC>
	EHsAutoLineResult Run(CHsReadLine& lines, IHsProgress* pProgress, FUNC func)
	{
		CHsInt64Array	anLine;
		if (!CopyLines(lines, anLine))
		{
			return EHsAutoLineResult::NoMemory;
		}
		const EHsAutoLineResult	eResult	= func(anLine);
		if (eResult != EHsAutoLineResult::Ok)
		{
			return eResult;
		}
		if (pProgress && !pProgress->OnProgress(1, 1))
		{
			return EHsAutoLineResult::Canceled;
		}
		anLine.QuickSort();
		lines.Assign(std::move(anLine));
		return EHsAutoLineResult::Ok;
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	条件ファイルのセクション名とキー名
	//-----------------------------------------------------------------------------------------------------------------
	const char	SEC_MAIN[]	= "Main";
	const char	SEC_ITEM[]	= "Item";
	const char	KEY_FROM[]	= "From Cursor";
	const char	KEY_ADD[]	= "Add";
	const char	KEY_TAG[]	= "Tag";
	const char	KEY_ITEM[]	= "Item";
	const char	KEY_COND[]	= "Condition";
	const char	KEY_TH[]	= "Threshold";
	const char	KEY_CONT[]	= "Continuas Num";
	const char	KEY_BAND[]	= "Band";
	const char	KEY_NUM[]	= "Search Num";
	const char	KEY_MISS[]	= "Missing";
	const char	KEY_LENGTH[]	= "Missing Num";

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ReadDWord
	// [機能]	継続条件を読む
	// [引数]	prf		: 条件ファイル
	//			nNo		: 行の番号(1 始まり)
	//			nValue	: 値。キーがなければ変えない
	// [戻値]	なし
	// [備考]	旧版の DWORD の読込みは、-1 のとき値を変えない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void ReadDWord(const CHsProfile& prf, int nNo, uint32_t& nValue)
	{
		int	n	= static_cast<int>(nValue);
		prf.GetSN(SEC_ITEM, KEY_CONT, nNo, n);
		if (n != -1)
		{
			nValue = static_cast<uint32_t>(n);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ReadItem
	// [機能]	条件データの項目を読む。TAGを優先し、見つからなければ番号を読む
	// [引数]	prf		: 条件ファイル
	//			data	: 対象のデータ
	//			nNo		: 行の番号(1 始まり)
	//			cond	: 読込み先
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void ReadItem(const CHsProfile& prf, const CHsDataMF& data, int nNo, HsAutoLineCond& cond)
	{
		cond.nItem = -1;
		prf.GetSN(SEC_ITEM, KEY_TAG, nNo, cond.strTag);
		if (!cond.strTag.IsEmpty())
		{
			cond.nItem = data.Tag2Index(cond.strTag);
		}
		if (cond.nItem < 0)
		{
			prf.GetSN(SEC_ITEM, KEY_ITEM, nNo, cond.nItem);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ReadValues
	// [機能]	項目以外の条件の値を読む
	// [引数]	prf		: 条件ファイル
	//			nNo		: 行の番号(1 始まり)
	//			bValue	: true:.arn(Alt+V)、false:.arc(Alt+A)
	//			cond	: 読込み先。キーがない値は変えない。欠測の指定だけは、オフと 1 に戻る
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void ReadValues(const CHsProfile& prf, int nNo, bool bValue, HsAutoLineCond& cond)
	{
		prf.GetSN(SEC_ITEM, KEY_COND, nNo, cond.nCond);
		prf.GetSN(SEC_ITEM, KEY_TH, nNo, cond.dThreshold);
		if (bValue)
		{
			prf.GetSN(SEC_ITEM, KEY_BAND, nNo, cond.dBand);
			// 欠測のキーは、欠測を指定したときだけ書く。前の値を保つと、キーのないファイルを
			// 読んでも欠測のままになるので、なければオフと 1 にする
			int	nMissing	= 0;
			int	nLength		= 1;
			prf.GetSN(SEC_ITEM, KEY_MISS, nNo, nMissing);
			prf.GetSN(SEC_ITEM, KEY_LENGTH, nNo, nLength);
			cond.bMissing	= nMissing != 0;
			cond.nMissing	= std::max(1, nLength);
		}
		else
		{
			ReadDWord(prf, nNo, cond.nContinue);
		}
		prf.GetSN(SEC_ITEM, KEY_NUM, nNo, cond.nSearchNum);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	WriteMain
	// [機能]	ファイル全体の設定を書く
	// [引数]	prf		: 条件ファイル
	//			cond	: 書く条件
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void WriteMain(CHsProfile& prf, const HsAutoLineCond& cond)
	{
		prf.SetB(SEC_MAIN, KEY_FROM, cond.bFromCursor);
		prf.SetB(SEC_MAIN, KEY_ADD, cond.bAdd);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	WriteItem
	// [機能]	条件を1行分書く
	// [引数]	prf		: 条件ファイル
	//			nNo		: 行の番号(1 始まり)
	//			pszTag	: 条件データのTAG
	//			bValue	: true:.arn(Alt+V)、false:.arc(Alt+A)
	//			cond	: 書く条件
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void WriteItem(CHsProfile& prf, int nNo, const char* pszTag, bool bValue, const HsAutoLineCond& cond)
	{
		prf.SetSN(SEC_ITEM, KEY_TAG, nNo, CHsProfile::Quote(pszTag).GetData());
		prf.SetSN(SEC_ITEM, KEY_ITEM, nNo, cond.nItem);
		prf.SetSN(SEC_ITEM, KEY_COND, nNo, cond.nCond);
		prf.SetSN(SEC_ITEM, KEY_TH, nNo, cond.dThreshold);
		if (bValue)
		{
			prf.SetSN(SEC_ITEM, KEY_BAND, nNo, cond.dBand);
			if (cond.bMissing)
			{
				prf.SetSN(SEC_ITEM, KEY_MISS, nNo, 1);
				prf.SetSN(SEC_ITEM, KEY_LENGTH, nNo, cond.nMissing);
			}
		}
		else
		{
			prf.SetSN(SEC_ITEM, KEY_CONT, nNo, static_cast<int>(cond.nContinue));
		}
		prf.SetSN(SEC_ITEM, KEY_NUM, nNo, cond.nSearchNum);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	LoadFile
	// [機能]	条件ファイルを読み込む
	// [引数]	prf			: 読込み先
	//			pszUtf8Path	: ファイル名(UTF-8)
	// [戻値]	true:成功、false:ファイルがないか読めない
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool LoadFile(CHsProfile& prf, const char* pszUtf8Path)
	{
		CHsFile	file;		// ファイルがないときは失敗にする
		if (!file.OpenRead(pszUtf8Path))
		{
			return false;
		}
		file.Close();
		return prf.Load(pszUtf8Path);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsScanMissing
// [機能]	欠測で区切って、有効な点と欠測の始まりを順に知らせる
// [引数]	data		: 対象のデータ
//			nCh			: チャンネル番号(範囲内)
//			nFrom		: 調べ始めるステップ番号
//			bCorrect	: true:遅れ時間有効
//			nMissing	: 欠測の長さ [点]。これより短い欠測は有効の続きとみなす
//			scan		: 受け手
//			nEnd		: 最後の有効な点の後の最初の有効でない点を返す。なければ -1
//			pProgress	: 進み具合の通知先、nullptr なら通知しない
// [戻値]	Ok、Canceled
// [備考]	欠測は、有効でない値が nMissing 点以上続く区間。最初の有効な点より前は、長さによらない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsAutoLineResult HsScanMissing(const CHsDataMF& data, int nCh, int64_t nFrom, bool bCorrect, int nMissing,
	IHsMissingScan& scan, int64_t& nEnd, IHsProgress* pProgress)
{
	const int64_t	nSteps		= data.GetSteps();
	const int64_t	nInterval	= std::max<int64_t>(1, (nSteps - nFrom) / PROGRESS_COUNT);
	const int64_t	nLength		= std::max(1, nMissing);
	int64_t			nGap		= 0;		// 続いている無効な点の数
	int64_t			nValid		= -1;		// 最後の有効な点
	bool			bGap		= false;	// いま欠測の中
	nEnd = -1;
	// 検索=========================================================================================
	const CHsScaleData&	channel	= data.GetChannel(nCh);
	Points				points(data, nCh, nFrom, bCorrect);
	int64_t				nReport	= nFrom;		// 次に進み具合を知らせる位置
	for (;;)
	{
		// 次の点。欠測の塊は、まとめて受け取る-----------------------------------------------------
		double	d		= 0.0;
		int64_t	i		= 0;
		int64_t	nFirst	= 0;
		int64_t	nCount	= points.SkipMissing(nFirst, i);
		const bool	bSkipped	= nCount > 0;
		if (!bSkipped)
		{
			i = points.Next(d);
			if (i >= nSteps)
			{
				break;
			}
			nCount	= 1;
			nFirst	= i;
		}
		if (pProgress && i >= nReport)
		{
			nReport	+= ((i - nReport) / nInterval + 1) * nInterval;
			if (!pProgress->OnProgress(i - nFrom, nSteps - nFrom))
			{
				return EHsAutoLineResult::Canceled;
			}
		}
		// 無効な点。欠測の長さになったら知らせる---------------------------------------------------
		if (bSkipped || !channel.IsValidValue(d))
		{
			nGap += nCount;
			if (nEnd < 0)
			{
				nEnd = nFirst;
			}
			if (!bGap && (nValid < 0 || nGap >= nLength))
			{
				bGap = true;
				if (!scan.OnGap(nValid, nEnd))
				{
					break;
				}
			}
		}
		// 有効な点---------------------------------------------------------------------------------
		else
		{
			const bool	bAfterGap	= bGap;
			bGap	= false;
			nGap	= 0;
			nValid	= i;
			nEnd	= -1;
			if (!scan.OnValid(i, bAfterGap))
			{
				break;
			}
		}
	}
	return EHsAutoLineResult::Ok;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsResolveAutoLineTag
// [機能]	TAGが一致するチャンネルがあれば、項目の番号を合わせる
// [引数]	data	: 対象のデータ
//			cond	: 条件
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void HsResolveAutoLineTag(const CHsDataMF& data, HsAutoLineCond& cond)
{
	const int	nIdx	= data.Tag2Index(cond.strTag);
	if (nIdx >= 0)
	{
		cond.nItem = nIdx;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsAutoLineSearch
// [機能]	閾値の条件で検索して、読み取り線を加える(Alt+A)
// [引数]	data		: 対象のデータ
//			cond		: 検索の条件
//			nFrom		: 検索を始めるステップ番号。負は 0
//			bCorrect	: true:遅れ時間有効
//			lines		: 読み取り線
//			pProgress	: 進み具合の通知先、nullptr なら通知しない
// [戻値]	Ok、Canceled、NoMemory。Ok 以外は lines を変えない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsAutoLineResult HsAutoLineSearch(const CHsDataMF& data, const HsAutoLineCond& cond, int64_t nFrom, bool bCorrect,
	CHsReadLine& lines, IHsProgress* pProgress)
{
	nFrom = std::max<int64_t>(0, nFrom);
	return Run(lines, pProgress, [&](CHsInt64Array& anLine)
		{ return SearchCross(data, cond, nFrom, bCorrect, anLine, pProgress); });
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsAutoLineSearchMulti
// [機能]	複数の条件で順に検索して、読み取り線を加える(Alt+M)
// [引数]	data		: 対象のデータ
//			aCond		: 検索の条件の並び
//			nFrom		: 検索を始めるステップ番号。負は 0
//			bCorrect	: true:遅れ時間有効
//			lines		: 読み取り線
//			pProgress	: 進み具合の通知先、nullptr なら通知しない
// [戻値]	Ok、Canceled、NoMemory。Ok 以外は lines を変えない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsAutoLineResult HsAutoLineSearchMulti(const CHsDataMF& data, const CHsAutoLineCondArray& aCond, int64_t nFrom,
	bool bCorrect, CHsReadLine& lines, IHsProgress* pProgress)
{
	nFrom = std::max<int64_t>(0, nFrom);
	return Run(lines, pProgress, [&](CHsInt64Array& anLine)
		{
			for (int64_t i = 0; i < aCond.GetSize(); ++i)
			{
				// 2行目以降は、前の行の線を残して追加する------------------------------------------
				HsAutoLineCond	cond	= aCond[i];
				cond.bAdd = cond.bAdd || i > 0;
				const EHsAutoLineResult	e	= SearchCross(data, cond, nFrom, bCorrect, anLine, pProgress);
				if (e != EHsAutoLineResult::Ok)
				{
					return e;
				}
			}
			return EHsAutoLineResult::Ok;
		});
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsAutoLineSearchValue
// [機能]	指定値±誤差か、欠測の前後の条件で検索して、読み取り線を加える(Alt+V)
// [引数]	data		: 対象のデータ
//			cond		: 検索の条件
//			nFrom		: 検索を始めるステップ番号。負は 0
//			bCorrect	: true:遅れ時間有効
//			lines		: 読み取り線
//			pProgress	: 進み具合の通知先、nullptr なら通知しない
// [戻値]	Ok、Canceled、NoMemory。Ok 以外は lines を変えない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsAutoLineResult HsAutoLineSearchValue(const CHsDataMF& data, const HsAutoLineCond& cond, int64_t nFrom, bool bCorrect,
	CHsReadLine& lines, IHsProgress* pProgress)
{
	nFrom = std::max<int64_t>(0, nFrom);
	return Run(lines, pProgress, [&](CHsInt64Array& anLine)
		{
			return cond.bMissing ? SearchMissing(data, cond, nFrom, bCorrect, anLine, pProgress)
				: SearchBand(data, cond, nFrom, bCorrect, anLine, pProgress);
		});
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsDeleteReadLinesAfter
// [機能]	現在位置以降の読み取り線を削除する
// [引数]	lines	: 読み取り線
//			nFrom	: 現在位置(ステップ番号)
// [戻値]	true:削除した、false:削除する線がない
// [備考]	並びの中で最初に nFrom より後となる線から後ろを消して、並べ直す
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsDeleteReadLinesAfter(CHsReadLine& lines, int64_t nFrom)
{
	for (int64_t i = 0; i < lines.GetSize(); ++i)
	{
		if (lines.GetAt(i) > nFrom)
		{
			lines.Truncate(i);
			lines.Sort();
			return true;
		}
	}
	return false;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsLoadAutoLineCond
// [機能]	条件ファイルから1行分の条件を読む
// [引数]	pszUtf8Path	: ファイル名(UTF-8)
//			data		: 対象のデータ
//			bValue		: true:.arn(Alt+V)、false:.arc(Alt+A)
//			cond		: 読込み先。ファイルにないキーは値を保つ(項目と欠測の指定を除く)
// [戻値]	true:成功、false:読めない(cond は変えない)
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsLoadAutoLineCond(const char* pszUtf8Path, const CHsDataMF& data, bool bValue, HsAutoLineCond& cond)
{
	CHsProfile	prf;
	if (!LoadFile(prf, pszUtf8Path))
	{
		return false;
	}
	prf.GetB(SEC_MAIN, KEY_FROM, cond.bFromCursor);
	prf.GetB(SEC_MAIN, KEY_ADD, cond.bAdd);
	ReadItem(prf, data, 1, cond);
	ReadValues(prf, 1, bValue, cond);
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsSaveAutoLineCond
// [機能]	条件ファイルに1行分の条件を書く
// [引数]	pszUtf8Path	: ファイル名(UTF-8)
//			data		: 対象のデータ
//			bValue		: true:.arn(Alt+V)、false:.arc(Alt+A)
//			cond		: 書く条件
// [戻値]	true:成功、false:保存に失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsSaveAutoLineCond(const char* pszUtf8Path, const CHsDataMF& data, bool bValue, const HsAutoLineCond& cond)
{
	// 旧版の画面は、保存の前にTAGを項目番号から入れる
	const CHsString	strTag	= (cond.nItem >= 0 && cond.nItem < data.GetChannels())
		? data.GetChannel(cond.nItem).GetTagName() : cond.strTag;
	CHsProfile	prf;
	prf.Create(pszUtf8Path);
	WriteMain(prf, cond);
	WriteItem(prf, 1, strTag, bValue, cond);
	return prf.Save();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsLoadAutoLineCondList
// [機能]	複数行の条件ファイル(.arc)を読む(Alt+M)
// [引数]	pszUtf8Path	: ファイル名(UTF-8)
//			data		: 対象のデータ
//			aCond		: 読込み先
// [戻値]	true:成功、false:読めない、有効な行がない、確保に失敗(aCond は変えない)
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsLoadAutoLineCondList(const char* pszUtf8Path, const CHsDataMF& data, CHsAutoLineCondArray& aCond)
{
	CHsProfile	prf;
	if (!LoadFile(prf, pszUtf8Path))
	{
		return false;
	}
	HsAutoLineCond	cond;		// 行にないキーは前の行の値を引き継ぐ
	prf.GetB(SEC_MAIN, KEY_FROM, cond.bFromCursor);
	prf.GetB(SEC_MAIN, KEY_ADD, cond.bAdd);
	CHsAutoLineCondArray	aRead;
	// 項目が指定できない行が現れるまで読む---------------------------------------------------------
	for (int nNo = 1; nNo < INT32_MAX; ++nNo)
	{
		cond.strTag.Empty();
		ReadItem(prf, data, nNo, cond);
		if (cond.nItem < 0)
		{
			break;
		}
		ReadValues(prf, nNo, false, cond);
		if (aRead.Add(cond) < 0)
		{
			return false;
		}
	}
	if (aRead.IsEmpty())
	{
		return false;
	}
	aCond = std::move(aRead);
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsSaveAutoLineCondList
// [機能]	複数行の条件ファイル(.arc)を書く(Alt+M)
// [引数]	pszUtf8Path	: ファイル名(UTF-8)
//			data		: 対象のデータ
//			aCond		: 書く条件の並び
// [戻値]	true:成功、false:書く行がない(ファイルは変えない)、または保存に失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsSaveAutoLineCondList(const char* pszUtf8Path, const CHsDataMF& data, const CHsAutoLineCondArray& aCond)
{
	CHsProfile	prf;
	prf.Create(pszUtf8Path);
	int	nNo	= 0;
	// 未選択でTAGもない行は書かない----------------------------------------------------------------
	for (int64_t i = 0; i < aCond.GetSize(); ++i)
	{
		const HsAutoLineCond&	cond	= aCond[i];
		const bool				bItem	= cond.nItem >= 0 && cond.nItem < data.GetChannels();
		if (cond.strTag.IsEmpty() && !bItem)
		{
			continue;
		}
		// ファイル全体の設定は、先頭の条件のものを書く
		if (nNo == 0)
		{
			WriteMain(prf, aCond[0]);
		}
		const CHsString	strTag	= cond.strTag.IsEmpty() ? data.GetChannel(cond.nItem).GetTagName() : cond.strTag;
		WriteItem(prf, ++nNo, strTag, false, cond);
	}
	return nNo > 0 && prf.Save();
}
