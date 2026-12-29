//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsSaveTmd.cpp
//	目的		:	TMDの保存。出力の内容は旧版の SaveTMD と同じ。ただし間引いたときのステップ数は、実際に書く行数。
//					BLOSC2 の圧縮は旧版にない
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "lib/HsMeas/HsSaveTmd.h"

#include <cmath>
#include <cstring>
#include <new>

#include "lib/HsMeas/HsNifsq8.h"
#include "lib/HsMeas/HsTmdText.h"
#include "lib/base/HsFile.h"

namespace
{
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	保存の定数
	//-----------------------------------------------------------------------------------------------------------------
	constexpr int64_t	PROGRESS_COUNT	= 200;			// 進捗を知らせる回数の目安
	constexpr int64_t	WRITE_BUF_SIZE	= 1024 * 1024;	// 非圧縮の書込バッファーの大きさ [byte]
	// 開始日時の地方時(日本)
	constexpr int64_t	TIME_ZONE_SEC	= 9 * 3600;

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	保存するチャンネルと、そのうちデータを持つ単位(接点は組で1つ)
	//-----------------------------------------------------------------------------------------------------------------
	struct Selection
	{
		CHsArray<int>		anChannel;		// 保存するチャンネル番号
		CHsArray<uint32_t>	adwOffset;		// 元の1ステップ内の位置
		CHsArray<uint32_t>	adwSize;		// 単位ごとの大きさ [byte]
		CHsByteArray		abValidBits;	// 単位ごとの有効ビット数。接点の組は 0
		CHsArray<int>		anGroup;		// 単位ごとのグループの番号
		CHsArray<uint32_t>	adwUnit;		// 単位の最初のチャンネルの、anChannel の中の番号
		CHsArray<int>		anForced;		// 旧版が保存対象に書き換える接点
		int64_t				nStepSize	= 0;	// 保存する1ステップの大きさ [byte]
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Select
	// [機能]	保存するチャンネルを選ぶ
	// [引数]	data	: 対象のデータ
	//			sel		: 選んだ結果の出力先
	// [戻値]	true:成功、false:確保の失敗
	// [備考]	接点の組は、1つでも保存対象なら組の全部を選ぶ
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool Select(const CHsDataMF& data, Selection& sel)
	{
		const int	nChannels	= data.GetChannels();
		// 接点は組ごと、他は1チャンネルずつ--------------------------------------------------------
		for (int i = 0; i < nChannels; )
		{
			const CHsScaleData&	scale	= data.GetChannel(i);
			const int			nCount	= scale.IsBitData() ? std::min(scale.GetBitCount(), nChannels - i) : 1;
			bool				bAdd	= false;
			for (int j = 0; j < nCount; ++j)
			{
				bAdd = bAdd || data.GetChannel(i + j).IsSave();
			}
			// 保存するチャンネル番号と、データの位置を記録する-------------------------------------
			if (bAdd)
			{
				const int64_t	nFirst	= sel.anChannel.GetSize();
				for (int j = 0; j < nCount; ++j)
				{
					if (sel.anChannel.Add(i + j) < 0
						|| (scale.IsBitData() && !scale.IsSave() && sel.anForced.Add(i + j) < 0))
					{
						return false;
					}
				}
				// 幅より大きい有効ビット数は、不明にする
				const int	nValid	= scale.IsBitData() || scale.GetValidBits() > scale.GetDataSize() * 8
					? 0 : scale.GetValidBits();
				if (sel.anGroup.Add(data.GetChannelGroup(i)) < 0
					|| sel.adwUnit.Add(static_cast<uint32_t>(nFirst)) < 0
					|| sel.adwOffset.Add(scale.GetOffsetInStep()) < 0
					|| sel.adwSize.Add(static_cast<uint32_t>(scale.GetDataSize())) < 0
					|| sel.abValidBits.Add(static_cast<uint8_t>(nValid)) < 0)
				{
					return false;
				}
				sel.nStepSize += scale.GetDataSize();
			}
			i += nCount;
		}
		return true;
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	保存する範囲と間引き
	//-----------------------------------------------------------------------------------------------------------------
	struct Range
	{
		int64_t	nStart	= 0;	// 開始のステップ
		int64_t	nEnd	= 0;	// 終了のステップ(含まない)
		int64_t	nStep	= 1;	// 間引きの間隔
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MakeRange
	// [機能]	保存の指定を、データの範囲に収める
	// [引数]	data	: 対象のデータ
	//			option	: 保存の指定
	// [戻値]	保存する範囲と間隔
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	Range MakeRange(const CHsDataMF& data, const HsTmdSaveOption& option)
	{
		const int64_t	nSteps	= data.GetAbsSteps();
		Range			range;
		range.nStart	= std::max<int64_t>(0, option.nStart);
		range.nEnd		= (option.nEnd <= 0 || option.nEnd > nSteps) ? nSteps : option.nEnd;
		range.nStep		= std::max<int64_t>(1, std::min(option.nStep, range.nEnd - range.nStart));
		return range;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CountRows
	// [機能]	書く行数を求める
	// [引数]	range	: 保存する範囲と間隔
	// [戻値]	行数。間引きの端数も1行になる
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int64_t CountRows(const Range& range)
	{
		return (range.nEnd - range.nStart + range.nStep - 1) / range.nStep;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CivilFromDays
	// [機能]	1970/01/01 からの日数を年月日にする(グレゴリオ暦)
	// [引数]	nDays	: 日数
	//			nYear	: 年の出力先
	//			nMonth	: 月の出力先
	//			nDay	: 日の出力先
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void CivilFromDays(int64_t nDays, int& nYear, int& nMonth, int& nDay)
	{
		// 0000/03/01 からの日数にして、400年の周期ごとに計算する
		nDays += 719468;
		const int64_t	nEra	= (nDays >= 0 ? nDays : nDays - 146096) / 146097;
		const int64_t	nDoe	= nDays - nEra * 146097;
		const int64_t	nYoe	= (nDoe - nDoe / 1460 + nDoe / 36524 - nDoe / 146096) / 365;
		const int64_t	nDoy	= nDoe - (365 * nYoe + nYoe / 4 - nYoe / 100);
		const int64_t	nMp		= (5 * nDoy + 2) / 153;
		nDay	= static_cast<int>(nDoy - (153 * nMp + 2) / 5 + 1);
		nMonth	= static_cast<int>(nMp < 10 ? nMp + 3 : nMp - 9);
		nYear	= static_cast<int>(nYoe + nEra * 400 + (nMonth <= 2));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ShiftStartTime
	// [機能]	計測開始日時を、開始位置の分だけ進める
	// [引数]	data	: 対象のデータ
	//			nStart	: 開始のステップ
	//			strTime	: 日時の文字列の入出力。日時が不正なら変えない
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void ShiftStartTime(const CHsDataMF& data, int64_t nStart, CHsString& strTime)
	{
		int64_t	nUtc	= 0;
		if (!data.GetStartTimeSec(nUtc))
		{
			return;
		}
		const double	dTime	= static_cast<double>(nUtc + TIME_ZONE_SEC) + data.GetTime(HS_TMD_TIME_SEC, nStart);
		if (!(dTime >= 0.0 && dTime < 1.0e11))
		{
			return;
		}
		// 日数と、その日の秒に分ける
		const int64_t	nTime	= static_cast<int64_t>(dTime);
		const int		nSec	= static_cast<int>(nTime % 86400);
		int				nYear, nMonth, nDay;
		CivilFromDays(nTime / 86400, nYear, nMonth, nDay);
		strTime.Format("%04d/%02d/%02d-%02d:%02d:%02d", nYear, nMonth, nDay, nSec / 3600, nSec / 60 % 60, nSec % 60);
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	BLOSC2 で書く1つのグループ
	//-----------------------------------------------------------------------------------------------------------------
	struct GroupPlan
	{
		CHsDataGroup		axis;				// 保存するファイルでの周波数、ずれ、行数。表は持たない
		const uint8_t*		pTop		= nullptr;	// 最初に保存する行の先頭
		int64_t				nStride		= 0;		// 行の間隔 [byte]
		CHsArray<uint32_t>	adwOffset;			// 列ごとの、行の中の位置
		CHsArray<uint32_t>	adwSize;			// 列ごとの幅
		CHsByteArray		abValidBits;		// 列ごとの有効ビット数
		CHsArray<uint32_t>	adwChannel;			// 列ごとの、最初のチャンネルの番号。グループが1つなら空
	};

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	BLOSC2 で書く内容。普通の表も、グループ1つとして表す
	//-----------------------------------------------------------------------------------------------------------------
	struct SavePlan
	{
		int64_t				nSteps		= 0;		// 共通の時間軸のステップ数
		float				fSmpRate	= 0.0f;		// ヘッダーのサンプリングの値
		int					nRateType	= 0;		// ヘッダーの時間の単位
		CHsArray<GroupPlan>	aGroup;				// 書くグループ
	};

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	グループの保存の計画を作った結果
	//-----------------------------------------------------------------------------------------------------------------
	enum class EPlan
	{
		Ok,			// グループのまま保存できる
		Expand,		// 共通の時間軸に引き伸ばしてから保存する
		NoMemory,	// メモリ不足
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MakeGroupPlan
	// [機能]	グループのあるデータを、間引かずにグループのまま保存するときの内容を作る
	// [引数]	data	: 対象のデータ
	//			sel		: 保存するチャンネル
	//			range	: 保存する範囲。間隔は 1
	//			plan	: 内容の出力先
	// [戻値]	Ok、Expand:行の対応を書く値で正しく表せない、NoMemory
	// [備考]	範囲の始まりがグループの行の途中なら、その行を含めて、ずれを負にする。
	//			一番高い周波数のグループがなくなるときは、残りの中で一番高い周波数を共通の時間軸にする
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	EPlan MakeGroupPlan(const CHsDataMF& data, const Selection& sel, const Range& range, SavePlan& plan)
	{
		// 残るグループと、新しい共通の時間軸=======================================================
		CHsArray<int>	anUsed;
		int				nTop	= -1;		// 残りの中で一番高い周波数のグループ
		for (int g = 0; g < data.GetGroupCount(); ++g)
		{
			bool	bUsed	= false;
			for (int64_t u = 0; u < sel.anGroup.GetSize(); ++u)
			{
				bUsed = bUsed || sel.anGroup[u] == g;
			}
			if (!bUsed)
			{
				continue;
			}
			const CHsDataGroup&	group	= data.GetGroup(g);
			if (nTop < 0 || group.GetRatioDen() / group.GetRatioNum()
				> data.GetGroup(nTop).GetRatioDen() / data.GetGroup(nTop).GetRatioNum())
			{
				nTop = g;
			}
			if (anUsed.Add(g) < 0)
			{
				return EPlan::NoMemory;
			}
		}
		const CHsDataGroup&	top			= data.GetGroup(nTop);
		const bool			bSameAxis	= top.GetRatioNum() == top.GetRatioDen();
		const double		dNewRate	= bSameAxis ? data.GetGroupTopRate() : top.m_dSmpRate;
		const int			nNewType	= bSameAxis ? data.GetRateType() : top.m_nRateType;
		const double		dNewHz		= HsSampleRateToHz(dNewRate, nNewType);
		const int64_t		nOldSteps	= range.nEnd - range.nStart;
		// 新しい時間軸の位置 j は、今の位置 nStart + j / (新しい周波数の比) にあたる
		plan.nSteps		= bSameAxis ? nOldSteps : static_cast<int64_t>(std::ceil(
			static_cast<double>(nOldSteps) * top.GetRatioDen() / top.GetRatioNum() - 1.0e-6));
		plan.fSmpRate	= bSameAxis ? data.GetRate() : static_cast<float>(dNewRate);
		plan.nRateType	= nNewType;
		if (!plan.aGroup.SetSize(anUsed.GetSize()))
		{
			return EPlan::NoMemory;
		}
		// グループごとの行の範囲と、ずれ===========================================================
		CHsInt64Array	anFirst;
		if (!anFirst.SetSize(anUsed.GetSize()))
		{
			return EPlan::NoMemory;
		}
		for (int64_t k = 0; k < anUsed.GetSize(); ++k)
		{
			const CHsDataGroup&	group	= data.GetGroup(anUsed[k]);
			CHsDataGroup&		axis	= plan.aGroup[k].axis;
			const int64_t		i0		= group.RowAt(range.nStart);
			const double		dRow	= static_cast<double>(i0);
			// 行 i0 の始まる、丸める前の位置(範囲の先頭から)
			double	dOffset	= group.GetOffsetSteps() + (group.GetRatioNum() == group.GetRatioDen() ? dRow
				: dRow * group.GetRatioNum() / group.GetRatioDen()) - static_cast<double>(range.nStart);
			if (!bSameAxis)
			{
				dOffset = dOffset * top.GetRatioDen() / top.GetRatioNum();
			}
			const double	dNs	= dOffset * 1.0e9 / dNewHz;
			if (!(std::fabs(dNs) < 9.0e18))
			{
				return EPlan::Expand;
			}
			axis.m_dSmpRate			= group.m_dSmpRate;
			axis.m_nRateType		= group.m_nRateType;
			axis.m_nStartOffset		= std::llround(dNs);
			axis.m_nRows			= group.RowAt(range.nEnd - 1) - i0 + 1;
			axis.m_dwStepSize		= group.m_dwStepSize;
			anFirst[k]				= i0;
			if (!axis.SetAxis(dNewRate, nNewType) || axis.RowStart(0) > 0)
			{
				return EPlan::Expand;
			}
			if (!bSameAxis)
			{
				plan.nSteps = std::min(plan.nSteps, axis.RowStart(axis.m_nRows));
				continue;
			}
			// 時間軸が同じなら、読んだ側の行の対応が、今と全部同じであること
			for (int64_t j = 0; j <= axis.m_nRows; ++j)
			{
				if (std::clamp<int64_t>(axis.RowStart(j), 0, nOldSteps)
					!= std::clamp<int64_t>(group.RowStart(i0 + j) - range.nStart, 0, nOldSteps))
				{
					return EPlan::Expand;
				}
			}
		}
		if (plan.nSteps <= 0)
		{
			return EPlan::Expand;
		}
		// 行と列===================================================================================
		for (int64_t k = 0; k < anUsed.GetSize(); ++k)
		{
			const CHsDataGroup&	group	= data.GetGroup(anUsed[k]);
			GroupPlan&			out		= plan.aGroup[k];
			int64_t				i0		= anFirst[k];
			out.axis.m_nRows	= out.axis.RowAt(plan.nSteps - 1) + 1;
			// 1つになったら、ずれのない普通の表として書く。行が1つずつ進むこと
			if (anUsed.GetSize() == 1)
			{
				const int64_t	nSkip	= out.axis.RowAt(0);
				if (i0 + nSkip + plan.nSteps > group.m_nRows || out.axis.RowAt(plan.nSteps - 1) != nSkip + plan.nSteps - 1)
				{
					return EPlan::Expand;
				}
				i0					+= nSkip;
				out.axis.m_nRows		= plan.nSteps;
				out.axis.m_nStartOffset	= 0;
				out.axis.m_dSmpRate		= plan.fSmpRate;
				out.axis.m_nRateType	= plan.nRateType;
			}
			out.nStride	= group.m_dwStepSize;
			out.pTop	= group.m_abData.GetData() + i0 * out.nStride;
			for (int64_t u = 0; u < sel.anGroup.GetSize(); ++u)
			{
				if (sel.anGroup[u] == anUsed[k]
					&& (out.adwOffset.Add(sel.adwOffset[u]) < 0 || out.adwSize.Add(sel.adwSize[u]) < 0
						|| out.abValidBits.Add(sel.abValidBits[u]) < 0
						|| (anUsed.GetSize() > 1 && out.adwChannel.Add(sel.adwUnit[u]) < 0)))
				{
					return EPlan::NoMemory;
				}
			}
		}
		return EPlan::Ok;
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	ヘッダーの欄を埋め、失われる文字列を pIssue に集める
	//-----------------------------------------------------------------------------------------------------------------
	struct FieldWriter
	{
		bool						bUtf8		= false;	// true:UTF-8 で書く
		CHsArray<HsTmdTextIssue>*	pIssue		= nullptr;	// 失われる文字列の出力先。nullptr なら集めない
		bool						bNoMemory	= false;	// true:集める途中で確保に失敗した

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	FieldWriter::Set
		// [機能]	文字列を1つの欄に書き込む
		// [引数]	pField		: 欄の先頭
		//			nSize		: 欄の大きさ [byte]
		//			str			: 書き込む文字列
		//			bSourceUtf8	: true:読み込んだ元の文字コードが UTF-8
		//			eItem		: 項目の種類
		//			nIndex		: コメントの行か、チャンネル番号
		// [戻値]	なし
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void Set(char* pField, int nSize, const CHsString& str, bool bSourceUtf8, EHsTmdTextItem eItem, int nIndex)
		{
			const int	nFlags	= HsSetTmdField(pField, nSize, str, bUtf8, bSourceUtf8);
			if (nFlags != HS_FIELD_OK && pIssue && pIssue->Add({ eItem, nIndex, nFlags }) < 0)
			{
				bNoMemory = true;
			}
		}
	};

// 配列の欄の大きさを付けて Set を呼ぶ
#define HS_SET_FIELD(writer, field, str, src, item, index)	\
	(writer).Set(field, static_cast<int>(sizeof(field)), str, src, item, index)

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	BuildStrings
	// [機能]	ファイルヘッダーの文字列の欄を埋める
	// [引数]	data	: 対象のデータ
	//			strTime	: 書く計測開始日時
	//			header	: 出力先のヘッダー
	//			writer	: 欄の書込み先の設定
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void BuildStrings(const CHsDataMF& data, const CHsString& strTime, HSS_TMD_HEADER& header, FieldWriter& writer)
	{
		// 読み込んだヘッダーの文字コードは、magic で分かる。作ったデータは Shift_JIS
		const bool	bSource	= std::memcmp(data.GetFileHeader().szMagic, HS_TMD_MAGIC_MK2, HS_TMD_MAGIC_LEN) == 0;
		HS_SET_FIELD(writer, header.szTime, strTime, bSource, EHsTmdTextItem::StartTime, 0);
		HS_SET_FIELD(writer, header.szDeviceName, data.GetDeviceName(), bSource, EHsTmdTextItem::MeasDeviceName, 0);
		for (int i = 0; i < 4; ++i)
		{
			HS_SET_FIELD(writer, header.szzComment[i], data.GetComment(i), bSource, EHsTmdTextItem::Comment, i);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	BuildInfo
	// [機能]	1チャンネル分のデータ情報を作る
	// [引数]	scale	: チャンネルの換算情報
	//			nCh		: チャンネル番号
	//			writer	: 欄の書込み先の設定
	// [戻値]	データ情報
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	HSS_TMD_DATAINFO BuildInfo(const CHsScaleData& scale, int nCh, FieldWriter& writer)
	{
		HSS_TMD_DATAINFO	info	= scale.GetSourceInfo();
		const bool			bSource	= scale.IsSourceUtf8();
		// 文字列の欄-------------------------------------------------------------------------------
		HS_SET_FIELD(writer, info.szDeviceName, scale.GetDeviceName(), bSource, EHsTmdTextItem::DeviceName, nCh);
		HS_SET_FIELD(writer, info.szTagName, scale.GetTagName(), bSource, EHsTmdTextItem::TagName, nCh);
		HS_SET_FIELD(writer, info.szDataName, scale.GetDataName(), bSource, EHsTmdTextItem::DataName, nCh);
		HS_SET_FIELD(writer, info.szUnit, scale.GetUnit(), bSource, EHsTmdTextItem::Unit, nCh);
		HS_SET_FIELD(writer, info.szMeasUnit, scale.GetMeasUnit(), bSource, EHsTmdTextItem::MeasUnit, nCh);
		// 型、換算、範囲などの値-------------------------------------------------------------------
		info.cDataType	= static_cast<int8_t>(scale.GetDataType());
		info.fSlope		= scale.GetSlope();
		info.fOffset	= scale.GetOffset();
		info.fMin		= scale.GetMin();
		info.fMax		= scale.GetMax();
		info.fZero		= scale.GetZero();
		info.fFull		= scale.GetFull();
		info.cDigit		= static_cast<int8_t>(scale.GetDigit());
		info.fDelay		= scale.GetDelay();
		info.fFilter	= scale.GetFilter();
		info.fMinLimit	= scale.GetMinLimit();
		info.fMaxLimit	= scale.GetMaxLimit();
		return info;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CopyStep
	// [機能]	元の1ステップから、保存する単位のデータだけを詰めて写す
	// [引数]	pSrc	: 元の1ステップの先頭
	//			sel		: 保存するチャンネル
	//			pDst	: 出力先
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void CopyStep(const uint8_t* pSrc, const Selection& sel, uint8_t* pDst)
	{
		for (int64_t i = 0; i < sel.adwSize.GetSize(); ++i)
		{
			std::memcpy(pDst, pSrc + sel.adwOffset[i], sel.adwSize[i]);
			pDst += sel.adwSize[i];
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Write
	// [機能]	ファイルに書き、全部書けたかを返す
	// [引数]	file	: 出力先
	//			p		: 書くデータ
	//			nSize	: 大きさ [byte]
	// [戻値]	true:成功、false:失敗
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool Write(CHsFile& file, const void* p, int64_t nSize)
	{
		return file.Write(p, nSize) == nSize;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	WriteData
	// [機能]	データ部を書く
	// [引数]	data		: 対象のデータ
	//			sel			: 保存するチャンネル
	//			range		: 保存する範囲と間隔
	//			nCompress	: 圧縮の方式
	//			file		: 出力先
	//			pProgress	: 進捗の通知先。nullptr なら通知しない
	// [戻値]	保存の結果
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	EHsSaveResult WriteData(const CHsDataMF& data, const Selection& sel, const Range& range, int32_t nCompress,
		CHsFile& file, IHsProgress* pProgress)
	{
		const int64_t		nSize		= sel.nStepSize;
		const int64_t		nRows		= CountRows(range);
		const int64_t		nBufRows	= std::max<int64_t>(1, WRITE_BUF_SIZE / nSize);
		const bool			bPack		= nCompress == HS_TMD_COMPRESS_NIFSQ8;
		const int64_t		nInterval	= std::max<int64_t>(1, nRows / PROGRESS_COUNT);
		const uint8_t*		pTop		= data.GetRawData();
		const int64_t		nSrcSize	= data.GetStepSize();

		// バッファーと圧縮の準備===================================================================
		// 圧縮は1行ずつ、非圧縮はまとめて書く
		CHsByteArray	abBuf;
		CHsWordArray	awStep;
		if (!abBuf.SetSize(nSize * (bPack ? 1 : nBufRows)) || (bPack && !awStep.SetSize(nSize / 2)))
		{
			return EHsSaveResult::NoMemory;
		}
		CHsNifsq8Encoder	encoder;
		if (bPack && !encoder.Open(file, static_cast<int>(nSize / 2)))
		{
			return EHsSaveResult::WriteError;
		}

		// 行の出力=================================================================================
		int64_t	nBuffered	= 0;
		for (int64_t i = 0; i < nRows; ++i)
		{
			if (pProgress && i % nInterval == 0 && !pProgress->OnProgress(i, nRows))
			{
				return EHsSaveResult::Canceled;
			}
			const uint8_t*	pSrc	= pTop + (range.nStart + i * range.nStep) * nSrcSize;
			// 圧縮する場合-------------------------------------------------------------------------
			if (bPack)
			{
				CopyStep(pSrc, sel, abBuf.GetData());
				std::memcpy(awStep.GetData(), abBuf.GetData(), static_cast<size_t>(awStep.GetSize() * 2));
				if (!encoder.EncodeStep(awStep.GetData()))
				{
					return EHsSaveResult::WriteError;
				}
			}
			// 非圧縮は、バッファーがいっぱいか最後の行で書く---------------------------------------
			else
			{
				CopyStep(pSrc, sel, abBuf.GetData() + nBuffered * nSize);
				if (++nBuffered == nBufRows || i == nRows - 1)
				{
					if (!Write(file, abBuf.GetData(), nBuffered * nSize))
					{
						return EHsSaveResult::WriteError;
					}
					nBuffered = 0;
				}
			}
		}
		// 後処理===================================================================================
		if (bPack && !encoder.Close())
		{
			return EHsSaveResult::WriteError;
		}
		return (pProgress && !pProgress->OnProgress(nRows, nRows)) ? EHsSaveResult::Canceled : EHsSaveResult::Ok;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	WriteBlosc2
	// [機能]	データ部を BLOSC2 で圧縮して書く
	// [引数]	plan		: 書くグループ
	//			option		: 保存の指定
	//			file		: 出力先
	//			pProgress	: 進捗の通知先。nullptr なら通知しない
	// [戻値]	保存の結果
	// [備考]	元の行を直接読む
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	EHsSaveResult WriteBlosc2(const SavePlan& plan, const HsTmdSaveOption& option, CHsFile& file, IHsProgress* pProgress)
	{
		CHsArray<HsBlosc2Source>	aSource;
		if (!aSource.SetSize(plan.aGroup.GetSize()))
		{
			return EHsSaveResult::NoMemory;
		}
		for (int64_t g = 0; g < aSource.GetSize(); ++g)
		{
			const GroupPlan&	group	= plan.aGroup[g];
			HsBlosc2Source&		source	= aSource[g];
			source.pTop			= group.pTop;
			source.nStride		= group.nStride;
			source.nRows		= group.axis.m_nRows;
			source.pdwOffset	= group.adwOffset.GetData();
			source.pdwWidth		= group.adwSize.GetData();
			source.pucValidBits	= group.abValidBits.GetData();
			source.pdwChannel	= group.adwChannel.IsEmpty() ? nullptr : group.adwChannel.GetData();
			source.nColumns		= group.adwSize.GetSize();
			source.dSmpRate		= group.axis.m_dSmpRate;
			source.cSmpRateType	= static_cast<int8_t>(group.axis.m_nRateType);
			source.nStartOffset	= group.axis.m_nStartOffset;
		}
		HsBlosc2Option	blosc;
		blosc.nThreads		= option.nThreads;
		blosc.eDelta		= option.eDelta;
		blosc.pdCodecSec	= option.pdCodecSec;
		switch (HsBlosc2Write(file, aSource.GetData(), static_cast<int>(aSource.GetSize()), blosc, pProgress))
		{
		case EHsBlosc2Result::Ok:			return EHsSaveResult::Ok;
		case EHsBlosc2Result::Canceled:		return EHsSaveResult::Canceled;
		case EHsBlosc2Result::NoMemory:		return EHsSaveResult::NoMemory;
		case EHsBlosc2Result::IoError:
		case EHsBlosc2Result::Corrupt:
		case EHsBlosc2Result::Unsupported:	break;
		}
		return EHsSaveResult::WriteError;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SaveExpanded
	// [機能]	グループのあるデータを、共通の時間軸に引き伸ばしてから保存する
	// [引数]	HsSaveTmd と同じ
	// [戻値]	保存の結果
	// [備考]	接点の保存の指定の書換えは、data にも反映する
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	EHsSaveResult SaveExpanded(CHsDataMF& data, const char* pszUtf8Path, const HsTmdSaveOption& option,
		IHsProgress* pProgress)
	{
		CHsDataMF			flat;
		const EHsLoadResult	eExpand	= flat.AssignExpanded(data, pProgress);
		if (eExpand != EHsLoadResult::Ok)
		{
			return eExpand == EHsLoadResult::Canceled ? EHsSaveResult::Canceled : EHsSaveResult::NoMemory;
		}
		const EHsSaveResult	eResult	= HsSaveTmd(flat, pszUtf8Path, option, pProgress);
		for (int i = 0; i < data.GetChannels(); ++i)
		{
			data.SetChannelSave(i, flat.GetChannel(i).IsSave());
		}
		return eResult;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsSaveWillExpand
// [機能]	保存するときに、周波数ごとの表を共通の時間軸に引き伸ばすかを調べる
// [引数]	data	: 対象のデータ
//			option	: 保存の指定
// [戻値]	true:引き伸ばす
// [備考]	HsSaveTmd と同じ判定。保存できない指定は false
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsSaveWillExpand(const CHsDataMF& data, const HsTmdSaveOption& option)
{
	const Range	range	= MakeRange(data, option);
	if (!data.IsGrouped() || data.GetChannels() <= 0 || range.nStart >= range.nEnd)
	{
		return false;
	}
	if (option.nCompress != HS_TMD_COMPRESS_BLOSC2 || range.nStep != 1)
	{
		return true;
	}
	try
	{
		Selection	sel;
		SavePlan	plan;
		return Select(data, sel) && !sel.anChannel.IsEmpty() && MakeGroupPlan(data, sel, range, plan) == EPlan::Expand;
	}
	catch (const std::bad_alloc&)
	{
		return false;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsSaveTmd
// [機能]	TMD を保存する。一時ファイルに書き、成功したら置き換える
// [引数]	data		: 対象のデータ
//			pszUtf8Path	: ファイル名(UTF-8)
//			option		: 保存の指定
//			pProgress	: 進捗の通知先。nullptr なら通知しない
// [戻値]	保存の結果
// [備考]	失敗と中止ではファイルを変えない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsSaveResult HsSaveTmd(CHsDataMF& data, const char* pszUtf8Path, const HsTmdSaveOption& option, IHsProgress* pProgress)
{
	// 条件チェック=================================================================================
	if (!pszUtf8Path || *pszUtf8Path == '\0'
		|| (option.nCompress != HS_TMD_COMPRESS_NONE && option.nCompress != HS_TMD_COMPRESS_NIFSQ8
			&& option.nCompress != HS_TMD_COMPRESS_BLOSC2))
	{
		return EHsSaveResult::BadArgument;
	}
	const Range	range	= MakeRange(data, option);
	if (data.GetChannels() <= 0 || range.nStart >= range.nEnd)
	{
		return EHsSaveResult::BadRange;
	}
	try
	{
		// 保存するチャンネルと、圧縮できるかの確認=================================================
		Selection	sel;
		if (!Select(data, sel))
		{
			return EHsSaveResult::NoMemory;
		}
		if (sel.anChannel.IsEmpty())
		{
			return EHsSaveResult::NoChannel;
		}
		if (sel.nStepSize > static_cast<int64_t>(UINT32_MAX))
		{
			return EHsSaveResult::BadArgument;
		}
		if (option.nCompress == HS_TMD_COMPRESS_NIFSQ8)
		{
			if (sel.nStepSize % 2 != 0)
			{
				return EHsSaveResult::OddStepCompress;
			}
			if (sel.nStepSize / 2 > CHsNifsq8Encoder::MAX_WORDS)
			{
				return EHsSaveResult::CannotCompress;
			}
		}

		// グループのあるデータは、BLOSC2 で間引かなければグループのまま、ほかは引き伸ばして保存する=
		const bool	bBlosc	= option.nCompress == HS_TMD_COMPRESS_BLOSC2;
		SavePlan	plan;
		if (data.IsGrouped())
		{
			const EPlan	ePlan	= bBlosc && range.nStep == 1 ? MakeGroupPlan(data, sel, range, plan) : EPlan::Expand;
			if (ePlan == EPlan::NoMemory)
			{
				return EHsSaveResult::NoMemory;
			}
			if (ePlan == EPlan::Expand)
			{
				return SaveExpanded(data, pszUtf8Path, option, pProgress);
			}
		}

		// ファイルヘッダーの作成===================================================================
		HSS_TMD_HEADER	header	= data.GetFileHeader();
		const bool		bUtf8	= option.eMagic == EHsTmdMagic::Mk2;
		std::memcpy(header.szMagic, bUtf8 ? HS_TMD_MAGIC_MK2 : HS_TMD_MAGIC_MK1, sizeof(header.szMagic));
		header.nType		= option.nCompress;
		header.fSmpRate		= data.GetRate() / static_cast<float>(range.nStep);
		header.cSmpRateType	= static_cast<int8_t>(data.GetRateType());
		header.dwChNum		= static_cast<uint32_t>(sel.anChannel.GetSize());
		header.dwStepNum	= static_cast<uint32_t>(CountRows(range));
		header.dwStepSize	= static_cast<uint32_t>(sel.nStepSize);
		// 旧版は、保存する範囲ではなく、画面のデータ全体の大きさを書く
		header.dwDataSize	= static_cast<uint32_t>(data.GetAbsSteps() * data.GetStepSize());
		if (data.IsGrouped())
		{
			header.fSmpRate		= plan.fSmpRate;
			header.cSmpRateType	= static_cast<int8_t>(plan.nRateType);
			header.dwStepNum	= static_cast<uint32_t>(plan.nSteps);
		}
		else if (bBlosc)
		{
			// 普通の表は、範囲と間引きを反映した1つのグループ
			GroupPlan	group;
			group.axis.m_nRows		= CountRows(range);
			group.axis.m_dSmpRate	= header.fSmpRate;
			group.axis.m_nRateType	= header.cSmpRateType;
			group.pTop				= data.GetRawData() + range.nStart * data.GetStepSize();
			group.nStride			= range.nStep * data.GetStepSize();
			group.adwOffset			= sel.adwOffset;
			group.adwSize			= sel.adwSize;
			group.abValidBits		= sel.abValidBits;
			if (plan.aGroup.Add(group) < 0)
			{
				return EHsSaveResult::NoMemory;
			}
		}

		CHsString	strTime	= data.GetStartTimeText();
		ShiftStartTime(data, range.nStart, strTime);
		FieldWriter	writer;
		writer.bUtf8 = bUtf8;
		BuildStrings(data, strTime, header, writer);

		// 一時ファイルに書き出す===================================================================
		CHsSafeFile	safe;
		if (!safe.Open(pszUtf8Path))
		{
			return EHsSaveResult::OpenError;
		}
		// 接点の組は、全部を保存対象にする
		for (int64_t i = 0; i < sel.anForced.GetSize(); ++i)
		{
			data.SetChannelSave(sel.anForced[i], true);
		}
		// ファイルヘッダー-------------------------------------------------------------------------
		if (!Write(safe.File(), &header, sizeof(header)))
		{
			return EHsSaveResult::WriteError;
		}
		// データ情報-------------------------------------------------------------------------------
		for (int64_t i = 0; i < sel.anChannel.GetSize(); ++i)
		{
			const int				nCh		= sel.anChannel[i];
			const HSS_TMD_DATAINFO	info	= BuildInfo(data.GetChannel(nCh), nCh, writer);
			if (!Write(safe.File(), &info, sizeof(info)))
			{
				return EHsSaveResult::WriteError;
			}
		}
		// データ-----------------------------------------------------------------------------------
		const EHsSaveResult	eResult	= bBlosc
			? WriteBlosc2(plan, option, safe.File(), pProgress)
			: WriteData(data, sel, range, option.nCompress, safe.File(), pProgress);
		if (eResult != EHsSaveResult::Ok)
		{
			return eResult;
		}
		// ファイルを置き換える=====================================================================
		switch (safe.Commit())
		{
		case EHsCommitResult::Ok:			return EHsSaveResult::Ok;
		case EHsCommitResult::WriteError:	return EHsSaveResult::WriteError;
		case EHsCommitResult::ReplaceError:	break;
		}
		return EHsSaveResult::ReplaceError;
	}
	catch (const std::bad_alloc&)
	{
		return EHsSaveResult::NoMemory;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsSaveLosesData
// [機能]	保存すると一部のデータが失われるかを調べる
// [引数]	data	: 対象のデータ
//			option	: 保存の指定
// [戻値]	true:失われる(範囲、間引き、保存しないチャンネル、途中で切れたファイル)
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsSaveLosesData(const CHsDataMF& data, const HsTmdSaveOption& option)
{
	const Range	range	= MakeRange(data, option);
	if (data.IsTruncated() || range.nStart > 0 || range.nEnd < data.GetAbsSteps() || range.nStep > 1)
	{
		return true;
	}
	Selection	sel;
	return !Select(data, sel) || sel.anChannel.GetSize() < data.GetChannels();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsDisplaySaveRange
// [機能]	表示中の範囲を保存するときの開始と終了を求める
// [引数]	data	: 対象のデータ
//			nFirst	: 表示範囲の最初のデータ番号
//			nLast	: 表示範囲の最後のデータ番号(この位置も含む)
//			nStart	: 開始の出力先
//			nEnd	: 終了(含まない)の出力先
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void HsDisplaySaveRange(const CHsDataMF& data, int64_t nFirst, int64_t nLast, int64_t& nStart, int64_t& nEnd)
{
	nStart	= std::max<int64_t>(0, nFirst - data.GetMaxBackOffset());
	// 保存したファイルの表示できる点は「行数 - 正の遅れ - 負の遅れ」なので、右端には両方の分を足す
	nEnd	= std::min(nLast + 1 + data.GetMaxFrontOffset() + data.GetMaxBackOffset(), data.GetAbsSteps());
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsCheckTmdText
// [機能]	eMagic で保存すると失われる文字列を調べる
// [引数]	data	: 対象のデータ
//			eMagic	: 保存する形式
//			aIssue	: 失われる文字列の出力先
// [戻値]	true:成功、false:失敗
// [備考]	保存しないチャンネルは調べない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsCheckTmdText(const CHsDataMF& data, EHsTmdMagic eMagic, CHsArray<HsTmdTextIssue>& aIssue)
{
	aIssue.RemoveAll();
	FieldWriter		writer;
	writer.bUtf8	= eMagic == EHsTmdMagic::Mk2;
	writer.pIssue	= &aIssue;
	// ファイルヘッダーの文字列---------------------------------------------------------------------
	HSS_TMD_HEADER	header	= data.GetFileHeader();
	BuildStrings(data, data.GetStartTimeText(), header, writer);
	// チャンネルの文字列---------------------------------------------------------------------------
	Selection	sel;
	if (!Select(data, sel))
	{
		return false;
	}
	for (int64_t i = 0; i < sel.anChannel.GetSize(); ++i)
	{
		BuildInfo(data.GetChannel(sel.anChannel[i]), sel.anChannel[i], writer);
	}
	return !writer.bNoMemory;
}
