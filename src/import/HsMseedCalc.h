#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ取込み）
//	ファイル名	:	HsMseedCalc.h
//	目的		:	miniSEED の読込時の計算(加速度、変位、合成加速度、震度)と基線の補正。取込みの中だけで使う
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include "import/HsImportCommon.h"
#include "import/HsMseedInternal.h"
#include "import/HsMseedMeta.h"

namespace HsMseed
{
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	元の点を読むのに使うもの
	//-----------------------------------------------------------------------------------------------------------------
	struct SourceData
	{
		const uint8_t*			pFile		= nullptr;	// ファイルの内容
		const Scan*				pScan		= nullptr;	// レコードとチャンネル
		const CHsInt64Array*	panOrder	= nullptr;	// チャンネルごとのレコードの番号(ファイルの順)
		TimeAxis				axis;					// 時間軸
		const uint8_t*			pBroken		= nullptr;	// レコードごとの、復号できなければ 1。nullptr は全部よい
	};

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	途切れのない並びの中の、1レコードの一部
	//-----------------------------------------------------------------------------------------------------------------
	struct Piece
	{
		int64_t		nRec	= 0;		// レコードの番号
		int32_t		nFirst	= 0;		// レコードの中の最初の点
		int32_t		nCount	= 0;		// 点数
		int64_t		nTop	= 0;		// 並びの中の最初の点の番号
		double		dPos	= 0.0;		// 最初の点の、共通の時間軸の上の位置(丸めない)
	};

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	1チャンネルの、途切れのない元の点の並び
	//-----------------------------------------------------------------------------------------------------------------
	struct Run
	{
		int64_t		nPiece	= 0;		// 最初の Piece
		int64_t		nPieces	= 0;		// Piece の数
		double		dPos	= 0.0;		// 最初の点の位置
		double		dRate	= 0.0;		// 周波数 [Hz]
		int64_t		nLen	= 0;		// 点数
	};

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	1チャンネルの並びの全部
	//-----------------------------------------------------------------------------------------------------------------
	struct Runs
	{
		CHsArray<Piece>	aPiece;
		CHsArray<Run>	aRun;			// 位置の順
	};

	//	チャンネルのレコードを、途切れのない並びにする。重なりは、ファイルの後のレコードを使う。false はメモリ不足
	bool	BuildRuns(const SourceData& src, const Channel& ch, Runs& runs);

	//	基線の補正。チャンネルの fOffset を変える。false はメモリ不足
	bool	ApplyBaseline(const MetaSettings& set, const SourceData& src, CHsArray<Channel>& aCh, int nThreads);

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	計算して加える1チャンネル
	//-----------------------------------------------------------------------------------------------------------------
	enum ECalcKind
	{
		CALC_ACC,			// 加速度
		CALC_DISP,			// 変位
		CALC_VECTOR,		// 合成加速度
		CALC_INTENSITY		// 震度
	};

	struct CalcOutput
	{
		ECalcKind	eKind	= CALC_ACC;
		int64_t		nSrc	= 0;			// 元のチャンネル(3成分は Z に相当するもの)
		int64_t		anSrc[3]	= { -1, -1, -1 };	// 使う元のチャンネル。1成分は先頭だけ
		int64_t		nCh		= 0;			// 加えたチャンネルの番号
		double		dMin	= DBL_MAX;		// 書いた値の最小
		double		dMax	= -DBL_MAX;		// 書いた値の最大
		double		dJma	= -DBL_MAX;		// 震度の最大(丸める前)
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	読込時の計算。Plan で加えるチャンネルを決め、表を作った後に Execute で値を書く
	// [備考]	Plan の時点では、全部のレコードが復号できるものとする
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CHsMseedCalc
	{
	public:
		//	換算の決まったチャンネルから、加えるチャンネルを決めて scan.aCh の後ろに足す。false はメモリ不足
		bool		Plan(const MetaSettings& set, const SourceData& src, Scan& scan);
		//	加えたチャンネルが値を書く行の塊を、abBits に立てる
		void		MarkRows(int64_t nCalc, const Table& table, const SourceData& src, CHsByteArray& abBits) const;
		//	全部の値を計算して表に書く。表は欠測で埋めてあること。進捗は nDoneBase から nSpan だけ進む
		EHsImportResult	Execute(const SourceData& src, const Table* pTable, const CHsArray<Channel>& aCh, int nThreads,
						IHsProgress* pProgress, int64_t nDoneBase, int64_t nSpan, int64_t nTotal);

		int64_t				GetCount() const				{ return m_aOut.GetSize();	}
		const CalcOutput&	GetOutput(int64_t i) const		{ return m_aOut[i];			}

	private:
		//-------------------------------------------------------------------------------------------------------------
		//	目的:	1回の計算。1成分(加速度と変位)か、3成分(合成加速度と震度)。区間が同じなら、3成分の計算は
		//			各成分の加速度と変位も受け持ち、復号と微分の結果を使い回す
		//-------------------------------------------------------------------------------------------------------------
		struct Job
		{
			int64_t		anSrc[3]	= { -1, -1, -1 };	// 元のチャンネル。1成分は先頭だけ
			int64_t		anOut[2]	= { -1, -1 };		// 加速度と変位、または合成加速度と震度。なければ -1
			int64_t		aanOwn[3][2]	= { { -1, -1 }, { -1, -1 }, { -1, -1 } };	// 受け持つ各成分の加速度と変位
		};
		//-------------------------------------------------------------------------------------------------------------
		//	目的:	全部の元のチャンネルにある区間
		//-------------------------------------------------------------------------------------------------------------
		struct Span
		{
			int64_t		anRun[3]	= {};		// 元のチャンネルごとの並び
			int64_t		anTop[3]	= {};		// その並びの中の、区間の最初の点
			int64_t		nLen		= 0;		// 点数
		};

		static bool	MakeSpans(const Job& job, const Runs* const* ppRuns, double dGridRate, CHsArray<Span>& aSpan);
		//	3成分の区間が、各成分の並びの全体と同じなら true
		static bool	IsWhole(const Job& job, const Runs* const* ppRuns, const CHsArray<Span>& aSpan);
		//	最後に足した3成分の計算に、同じ区間の1成分の計算をまとめる
		bool		Merge(double dGridRate);
		bool		AddJob(const SourceData& src, Scan& scan, Job& job, const ECalcKind* peKind, const bool* pbWant);

		MetaSettings			m_set;
		CHsArray<Runs>			m_aRuns;		// 元のチャンネルごとの並び(計算に使うものだけ)
		CHsArray<Job>			m_aJob;
		CHsArray<CalcOutput>	m_aOut;
	};
}
