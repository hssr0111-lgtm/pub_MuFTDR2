//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ・計算）
//	ファイル名	:	HsBatch.cpp
//	目的		:	一括処理と抽出設定。結果は旧版と同じ。ただし抽出の接点は、同じTAGの接点から1bitずつ写す
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "core/HsBatch.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <new>

#include "lib/HsMisc/HsProfile.h"
#include "lib/base/HsConv.h"
#include "lib/base/HsFile.h"
#include "lib/base/HsNumText.h"
#include "platform/HsPlatform.h"

namespace
{
	constexpr int64_t	PROGRESS_ROWS	= 65536;			// 周波数ごとの表の抽出で、進み具合を知らせる行の間隔
	constexpr int64_t	PROGRESS_COUNT	= 200;				// 抽出で進み具合を知らせる回数の目安
	constexpr int64_t	MAX_DPC_SIZE	= 4 * 1024 * 1024;	// 読み込む .dpc の大きさの上限 [byte]

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	BaseName
	// [機能]	パスを除き、拡張子を除いたファイル名を返す
	// [引数]	pszPath	: ファイル名
	// [戻値]	ファイル名
	// [備考]	拡張子は、後ろに空白のない最後の '.' から
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	CHsString BaseName(const char* pszPath)
	{
		const CHsString	strPath	= pszPath;
		const int		nName	= std::max(strPath.ReverseFind('\\'), strPath.ReverseFind('/')) + 1;
		CHsString		strName	= strPath.Mid(nName);
		const int		nDot	= strName.ReverseFind('.');
		if (nDot >= 0 && strName.Find(' ', nDot) < 0)
		{
			strName = strName.Left(nDot);
		}
		return strName;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	InDirectory
	// [機能]	保存先の下の出力ファイル名を作る
	// [引数]	pszDir		: 保存先。空なら区切りを付けない
	//			pszInput	: 入力ファイル名
	//			pszSuffix	: 付ける拡張子
	// [戻値]	保存先、区切り、名前、拡張子をつなげたもの
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	CHsString InDirectory(const char* pszDir, const char* pszInput, const char* pszSuffix)
	{
		CHsString	strDir	= pszDir;
		if (!strDir.IsEmpty() && strDir.GetAt(strDir.GetLength() - 1) != '\\' && strDir.GetAt(strDir.GetLength() - 1) != '/')
		{
			strDir += HsPlatformPathSeparator();
		}
		return strDir + BaseName(pszInput) + pszSuffix;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ReadText
	// [機能]	ファイル全体を、文字コードを変換せずに読み込む
	// [引数]	pszUtf8Path	: ファイル名(UTF-8)
	//			strText		: 読込み先
	// [戻値]	true:成功、false:読めないか、MAX_DPC_SIZE を超える
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool ReadText(const char* pszUtf8Path, CHsString& strText)
	{
		CHsFile	file;
		if (!file.OpenRead(pszUtf8Path))
		{
			return false;
		}
		const int64_t	nSize	= file.GetSize();
		CHsByteArray	abText;
		if (nSize < 0 || nSize > MAX_DPC_SIZE || !abText.SetSize(nSize) || file.Read(abText.GetData(), nSize) != nSize)
		{
			return false;
		}
		// Shift_JIS のまま扱う(欄の大きさは Shift_JIS の byte 数)
		strText = CHsString(reinterpret_cast<const char*>(abText.GetData()), static_cast<int>(nSize));
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TrimAscii
	// [機能]	前後の空白を除く
	// [引数]	str	: 文字列
	// [戻値]	除いた文字列
	// [備考]	旧版と同じ空白。全角空白は含めない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	CHsString TrimAscii(const CHsString& str)
	{
		CHsString	strResult	= str;
		strResult.Trim(" \t\r\n\v\f");
		return strResult;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SetSjisField
	// [機能]	文字列を固定長の欄に入れる。Shift_JIS の文字は途中で切らない
	// [引数]	pField	: 欄。0 で埋めてあること
	//			nSize	: 欄の大きさ [byte]。最後の1バイトは終端に残す
	//			str		: Shift_JIS の文字列
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void SetSjisField(char* pField, int nSize, const CHsString& str)
	{
		int	n	= 0;
		// 欄に入る文字の切れ目まで数える-----------------------------------------------------------
		while (n < str.GetLength())
		{
			const unsigned char	c		= static_cast<unsigned char>(str.GetAt(n));
			const int			nBytes	= (c >= 0x81 && c <= 0x9F) || (c >= 0xE0 && c <= 0xFC) ? 2 : 1;
			if (n + nBytes > nSize - 1 || n + nBytes > str.GetLength())
			{
				break;
			}
			n += nBytes;
		}
		std::memcpy(pField, str.GetData(), static_cast<size_t>(n));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	DataType
	// [機能]	型の欄の文字列を型の番号にする
	// [引数]	str	: "U16" などの型名(大文字小文字は区別しない)か、番号
	// [戻値]	型の番号(HS_TMD_TYPE_～)。型名でなければ数値として読んだ値
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int DataType(const CHsString& str)
	{
		const int	nType	= HsTmdTypeFromName(str);
		return nType >= 0 ? nType : str.Int();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Float
	// [機能]	文字列を単精度の実数にする
	// [引数]	str	: 文字列
	// [戻値]	値。数字か '.' で始まらなければ 0
	// [備考]	旧版の atof は16進、inf、nan を読まない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	float Float(const CHsString& str)
	{
		CHsString	strValue	= str;
		strValue.TrimLeft(" \t\r\n\v\f");
		int	n	= strValue.GetLength() > 0 && (strValue.GetAt(0) == '+' || strValue.GetAt(0) == '-') ? 1 : 0;
		const char	c		= n < strValue.GetLength() ? strValue.GetAt(n) : '\0';
		const char	cNext	= n + 1 < strValue.GetLength() ? strValue.GetAt(n + 1) : '\0';
		if ((c != '.' && (c < '0' || c > '9')) || (c == '0' && (cNext == 'x' || cNext == 'X')))
		{
			return 0.0f;
		}
		return strValue.Float();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ParseLine
	// [機能]	.dpc のデータ1行からチャンネルを1つ作り、aCh に加える
	// [引数]	strLine	: タブ区切りの行(Shift_JIS)
	//			aCh		: チャンネルの配列
	// [戻値]	false:確保に失敗。12項目に満たない行や型が不正な行は、飛ばして true
	// [備考]	旧版の CHsScaleData::Set
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool ParseLine(const CHsString& strLine, CHsScaleDataArray& aCh)
	{
		const int	nCount	= strLine.GetFieldCount('\t');
		if (nCount < 12)
		{
			return true;
		}
		// 文字列の欄===============================================================================
		HSS_TMD_DATAINFO	info	= {};
		info.cDataType	= HS_TMD_TYPE_U16;
		SetSjisField(info.szDataName, sizeof(info.szDataName), strLine.GetField('\t', 0));
		SetSjisField(info.szTagName, sizeof(info.szTagName), strLine.GetField('\t', 1));
		SetSjisField(info.szUnit, sizeof(info.szUnit), strLine.GetField('\t', 2));
		// 型と数値の欄=============================================================================
		// 14項目以上は型の欄がない形式
		int	n	= 3;
		if (nCount <= 13)
		{
			const int	nType	= DataType(strLine.GetField('\t', n++));
			info.cDataType	= static_cast<int8_t>(nType >= 0 && nType <= INT8_MAX ? nType : -1);
		}
		info.fMin		= Float(strLine.GetField('\t', n++));
		info.fMax		= Float(strLine.GetField('\t', n++));
		info.fZero		= Float(strLine.GetField('\t', n++));
		info.fFull		= Float(strLine.GetField('\t', n++));
		info.fSlope		= Float(strLine.GetField('\t', n++));
		info.fOffset	= Float(strLine.GetField('\t', n++));
		info.cDigit		= static_cast<int8_t>(strLine.GetField('\t', n++).Int());
		info.fDelay		= Float(strLine.GetField('\t', n++));

		// 前後の文字列と保存の指定(14項目以上の形式)===============================================
		CHsScaleData	scale(info, false);
		if (nCount >= 14)
		{
			scale.SetPreString(CHsConv::SjisToUtf8(strLine.GetField('\t', 11)));
			scale.SetPostString(CHsConv::SjisToUtf8(strLine.GetField('\t', 12)));
			scale.SetSave(strLine.GetField('\t', 13).Int() > 0);
		}
		return scale.GetDataSize() == 0 || aCh.Add(scale) >= 0;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SameScale
	// [機能]	2つのチャンネルの型と換算の設定が同じかを調べる
	// [引数]	a	: 比べるチャンネル
	//			b	: 比べるチャンネル
	// [戻値]	true:同じ
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool SameScale(const CHsScaleData& a, const CHsScaleData& b)
	{
		return a.GetDataType() == b.GetDataType() && a.GetSlope() == b.GetSlope() && a.GetOffset() == b.GetOffset()
			&& a.GetMin() == b.GetMin() && a.GetMax() == b.GetMax() && a.GetZero() == b.GetZero() && a.GetFull() == b.GetFull();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	WithSourceExt
	// [機能]	抽出の設定のチャンネルに、同じ TAG の抽出元の拡張情報を付ける
	// [引数]	src	: 抽出元のデータ
	//			aCh	: 抽出するチャンネルの設定
	// [戻値]	拡張情報を入れ替えた設定。src にない TAG は、拡張情報なし
	// [備考]	拡張情報は測った値に付くものなので、設定(開いている文書から作ることがある)の内容は使わない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	CHsScaleDataArray WithSourceExt(const CHsDataMF& src, const CHsScaleDataArray& aCh)
	{
		CHsScaleDataArray	aScale	= aCh;
		for (int64_t i = 0; i < aScale.GetSize(); ++i)
		{
			const int	nSrc	= src.Tag2Index(aScale[i].GetTagName());
			aScale[i].SetExt(nSrc >= 0 ? src.GetChannel(nSrc).GetExt() : CHsExtInfo());
		}
		return aScale;
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	周波数ごとの表のまま抽出するときの、表の作り方
	//-----------------------------------------------------------------------------------------------------------------
	struct SGroupPlan
	{
		CHsArray<int>	anSource;		// 抽出するチャンネルごとの、抽出元のチャンネル。なければ -1
		CHsIntArray		anGroup;		// 抽出するチャンネルごとの、作る表の番号
		CHsArray<int>	anFrom;			// 作る表ごとの、抽出元のグループ
		CHsInt64Array	anRows;			// 作る表ごとの行数
		int64_t			nSteps	= 0;	// 抽出した後の、共通の時間軸のステップ数
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SetPlanAxis
	// [機能]	作る表の行数と、共通の時間軸のステップ数を決める
	// [引数]	src		: 抽出元のデータ
	//			plan	: anFrom の決まった作り方。anRows と nSteps を入れる
	// [戻値]	true:成功、false:時間軸を作れない
	// [備考]	共通の時間軸は、抽出する中で一番高い周波数になる。長さは元のデータと同じ(半点以内)
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool SetPlanAxis(const CHsDataMF& src, SGroupPlan& plan)
	{
		// 作る表の時間軸---------------------------------------------------------------------------
		CHsArray<CHsDataGroup>	aAxis;
		double					dRatio	= 0.0;		// 新しい1ステップが、元の何ステップにあたるか
		for (int64_t g = 0; g < plan.anFrom.GetSize(); ++g)
		{
			const CHsDataGroup&	from	= src.GetGroup(plan.anFrom[g]);
			CHsDataGroup		axis;
			axis.m_dSmpRate		= from.m_dSmpRate;
			axis.m_nRateType	= from.m_nRateType;
			axis.m_nStartOffset	= from.m_nStartOffset;
			axis.m_nRows		= from.m_nRows;
			if (aAxis.Add(axis) < 0)
			{
				return false;
			}
			const double	d	= from.GetRatioNum() / from.GetRatioDen();
			dRatio = g == 0 ? d : std::min(dRatio, d);
		}
		double	dTopRate	= 0.0;
		int		nTopType	= src.GetRateType();
		if (!HsSetGroupAxes(aAxis, src.GetRateType(), dTopRate, nTopType))
		{
			return false;
		}
		// 全部の表の行が覆うステップ数。丸めで1つ余ることがあるので、足りなければ減らす------------
		plan.nSteps = static_cast<int64_t>(std::floor(static_cast<double>(src.GetAbsSteps() - 1) / dRatio + 1.0e-6)) + 1;
		for (int i = 0; i < 3 && plan.nSteps > 1 && !HsGroupsCover(aAxis, plan.nSteps); ++i)
		{
			--plan.nSteps;
		}
		if (!HsGroupsCover(aAxis, plan.nSteps) || !plan.anRows.SetSize(aAxis.GetSize()))
		{
			return false;
		}
		for (int64_t g = 0; g < aAxis.GetSize(); ++g)
		{
			plan.anRows[g] = aAxis[g].RowAt(plan.nSteps - 1) + 1;		// 終わりより後に始まる行は除く
		}
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MakePlan
	// [機能]	周波数ごとの表のまま抽出するときの、表の作り方を決める
	// [引数]	src		: 抽出元のデータ。グループがあること
	//			aCh		: 抽出するチャンネルの設定
	//			plan	: 決めた作り方
	// [戻値]	true:周波数ごとの表のまま抽出できる、false:できない
	// [備考]	接点の組は1つの語を共有するので、同じ表に入れる。抽出元にない TAG は、行の一番少ない表に入れる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool MakePlan(const CHsDataMF& src, const CHsScaleDataArray& aCh, SGroupPlan& plan)
	{
		const int64_t	nCh	= aCh.GetSize();
		if (!plan.anSource.SetSize(nCh) || !plan.anGroup.SetSize(nCh))
		{
			return false;
		}
		for (int64_t i = 0; i < nCh; )
		{
			// 接点の組の全部か、1つのチャンネル-----------------------------------------------------
			const int64_t	nEnd	= std::min(nCh, i + std::max(1, aCh[i].GetBitCount()));
			int				nFrom	= -1;		// 抽出元のグループ
			for (int64_t k = i; k < nEnd; ++k)
			{
				plan.anSource[k] = src.Tag2Index(aCh[k].GetTagName());
				if (plan.anSource[k] < 0)
				{
					continue;
				}
				const int	g	= src.GetChannelGroup(plan.anSource[k]);
				if (nFrom >= 0 && nFrom != g)
				{
					return false;
				}
				nFrom = g;
			}
			// 作る表の番号--------------------------------------------------------------------------
			int	nTo	= -1;
			if (nFrom >= 0)
			{
				nTo = 0;
				while (nTo < plan.anFrom.GetSize() && plan.anFrom[nTo] != nFrom)
				{
					++nTo;
				}
				if (nTo == plan.anFrom.GetSize() && plan.anFrom.Add(nFrom) < 0)
				{
					return false;
				}
			}
			for (; i < nEnd; ++i)
			{
				plan.anGroup[i] = nTo;
			}
		}
		if (plan.anFrom.IsEmpty() || !SetPlanAxis(src, plan))
		{
			return false;
		}
		// 抽出元にない TAG の入れ先----------------------------------------------------------------
		int	nSmall	= 0;
		for (int g = 1; g < plan.anRows.GetSize(); ++g)
		{
			nSmall = plan.anRows[g] < plan.anRows[nSmall] ? g : nSmall;
		}
		for (int64_t i = 0; i < nCh; ++i)
		{
			plan.anGroup[i] = plan.anGroup[i] < 0 ? nSmall : plan.anGroup[i];
		}
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	PickupGroups
	// [機能]	周波数ごとの表のまま抽出する
	// [引数]	src			: 抽出元のデータ
	//			aCh			: 抽出するチャンネルの設定
	//			plan		: MakePlan で決めた作り方
	//			dst			: 抽出結果
	//			aMissing	: src にない TAG を返す
	//			pProgress	: 進み具合の通知先、nullptr なら通知しない
	// [戻値]	Ok 以外は dst を変えない
	// [備考]	値は元の点のまま。周波数が1つだけになれば、普通の表になる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	EHsPickupResult PickupGroups(const CHsDataMF& src, const CHsScaleDataArray& aCh, const SGroupPlan& plan, CHsDataMF& dst,
		CHsStringArray& aMissing, IHsProgress* pProgress)
	{
		// 表の作成=================================================================================
		const int64_t				nGroups	= plan.anFrom.GetSize();
		CHsScaleDataArray			aScale	= aCh;
		CHsDWordArray				adwStepSize;
		CHsArray<HsDataGroupInput>	aInput;
		if (!CHsDataMF::MakeGroupOffsets(aScale, plan.anGroup, static_cast<int>(nGroups), adwStepSize))
		{
			return EHsPickupResult::BadConfig;
		}
		if (!aInput.SetSize(nGroups))
		{
			return EHsPickupResult::NoMemory;
		}
		int64_t	nTotal	= 0;		// 写す点の数
		for (int64_t g = 0; g < nGroups; ++g)
		{
			const CHsDataGroup&	from	= src.GetGroup(plan.anFrom[g]);
			HsDataGroupInput&	to		= aInput[g];
			to.dSmpRate		= from.m_dSmpRate;
			to.nRateType	= from.m_nRateType;
			to.nStartOffset	= from.m_nStartOffset;
			to.nRows		= plan.anRows[g];
			if (to.nRows > INT64_MAX / std::max<int64_t>(1, adwStepSize[g]) || !to.abData.SetSize(to.nRows * adwStepSize[g]))
			{
				return EHsPickupResult::NoMemory;
			}
		}
		for (int64_t i = 0; i < aCh.GetSize(); ++i)
		{
			nTotal += plan.anSource[i] >= 0 ? plan.anRows[plan.anGroup[i]] : 0;
		}
		// チャンネルごとの写し=====================================================================
		int64_t	nDone	= 0;
		for (int64_t i = 0; i < aCh.GetSize(); ++i)
		{
			const CHsScaleData&	scale	= aScale[i];
			if (plan.anSource[i] < 0)
			{
				if (aMissing.Add(scale.GetTagName()) < 0)
				{
					return EHsPickupResult::NoMemory;
				}
				continue;
			}
			const int			nGroup	= plan.anGroup[i];
			const CHsScaleData&	from	= src.GetChannel(plan.anSource[i]);
			const CHsDataGroup&	group	= src.GetGroup(plan.anFrom[nGroup]);
			const bool			bConv	= !SameScale(scale, from);
			const size_t		nSize	= static_cast<size_t>(scale.GetDataSize());
			const uint8_t*		pSrc	= group.m_abData.GetData();
			uint8_t*			pDst	= aInput[nGroup].abData.GetData();
			for (int64_t r = 0; r < plan.anRows[nGroup]; ++r, pSrc += group.m_dwStepSize, pDst += adwStepSize[nGroup])
			{
				if (pProgress && r % PROGRESS_ROWS == 0 && !pProgress->OnProgress(nDone + r, nTotal))
				{
					return EHsPickupResult::Canceled;
				}
				if (bConv)
				{
					scale.SetValue(pDst, from.GetValue(pSrc));
				}
				else if (scale.IsBitData())
				{
					scale.SetBit(pDst, from.GetBit(pSrc));
				}
				else
				{
					std::memcpy(pDst + scale.GetOffsetInStep(), pSrc + from.GetOffsetInStep(), nSize);
				}
			}
			nDone += plan.anRows[nGroup];
		}
		// データの組み立て=========================================================================
		CHsDataMF			work;
		const EHsLoadResult	eResult	= work.AssignGroups(src.GetFileHeader(), WithSourceExt(src, aCh), plan.anGroup, aInput, plan.nSteps);
		if (eResult != EHsLoadResult::Ok)
		{
			return eResult == EHsLoadResult::NoMemory ? EHsPickupResult::NoMemory : EHsPickupResult::BadConfig;
		}
		// 画面で変えた文字列は、ヘッダーに入っていない
		work.SetMagicType(src.GetMagicType());
		work.SetCompressType(src.GetCompressType());
		work.SetStartTimeText(src.GetStartTimeText());
		work.SetMeasDeviceName(src.GetDeviceName());
		for (int i = 0; i < 4; ++i)
		{
			work.SetComment(i, src.GetComment(i));
		}
		dst = std::move(work);
		return EHsPickupResult::Ok;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsConvertOutputName
// [機能]	変換の出力ファイル名を作る
// [引数]	pszInput	: 入力のフルネーム
// [戻値]	入力のフルネーム+".tmd"
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString HsConvertOutputName(const char* pszInput)
{
	return CHsString(pszInput) + ".tmd";
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPickupOutputName
// [機能]	抽出の出力ファイル名を作る
// [引数]	pszDir		: 保存先
//			pszInput	: 入力ファイル名
// [戻値]	保存先\名前.pu.tmd
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString HsPickupOutputName(const char* pszDir, const char* pszInput)
{
	return InDirectory(pszDir, pszInput, ".pu.tmd");
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsCutOutputName
// [機能]	部分抽出の出力ファイル名を作る
// [引数]	pszDir		: 保存先
//			pszInput	: 入力ファイル名
// [戻値]	保存先\名前.cut.tmd
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString HsCutOutputName(const char* pszDir, const char* pszInput)
{
	return InDirectory(pszDir, pszInput, ".cut.tmd");
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsCutRange
// [機能]	部分抽出の範囲を HsTmdSaveOption の nStart, nEnd にする
// [引数]	data	: 対象のデータ
//			nFrom	: 開始のステップ番号。負は 0
//			nTo		: 終了のステップ番号(この位置は含まない)。0 以下かデータ数の超過はデータ数
//			nStart	: 開始を返す
//			nEnd	: 終了を返す
// [戻値]	false:開始が終了以上
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsCutRange(const CHsDataMF& data, int64_t nFrom, int64_t nTo, int64_t& nStart, int64_t& nEnd)
{
	const int64_t	nSteps	= data.GetAbsSteps();
	nStart	= std::max<int64_t>(0, nFrom);
	nEnd	= (nTo <= 0 || nTo > nSteps) ? nSteps : nTo;
	return nStart < nEnd;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsLoadDpc
// [機能]	抽出設定(.dpc)を読み込む
// [引数]	pszUtf8Path	: ファイル名(UTF-8)
//			aCh			: チャンネルの配列の読込み先
// [戻値]	true:成功、false:読めないか Type が違う、または確保に失敗(aCh は変えない)
// [備考]	ファイルの文字列は Shift_JIS。長い文字列は欄の大きさで切り、型が不正な行は飛ばす
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsLoadDpc(const char* pszUtf8Path, CHsScaleDataArray& aCh)
{
	CHsProfile	profile;
	CHsString	strText;
	// Type の確認と全体の読込み--------------------------------------------------------------------
	if (!profile.Load(pszUtf8Path) || profile.GetString("Config", "Type") != "Pickup Data Config"
		|| !ReadText(pszUtf8Path, strText))
	{
		return false;
	}
	// [Data] より後の行を1行ずつ読む===============================================================
	CHsScaleDataArray	aRead;
	bool				bData	= false;
	for (int nPos = 0; nPos < strText.GetLength(); )
	{
		int	nEnd	= strText.Find('\n', nPos);
		if (nEnd < 0)
		{
			nEnd = strText.GetLength();
		}
		const CHsString	strLine	= strText.Mid(nPos, nEnd - nPos);
		nPos = nEnd + 1;
		if (!bData)
		{
			bData = strLine.Find("[Data]") == 0;
		}
		else if (!ParseLine(TrimAscii(strLine), aRead))
		{
			return false;
		}
	}
	// 結果を渡し、各チャンネルのステップ内の位置を決める===========================================
	aCh = std::move(aRead);
	int64_t	nStepSize	= 0;
	aCh.MakeOffsetTable(nStepSize);		// 接点の本数の不足は、抽出のときに調べる
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsSaveDpc
// [機能]	抽出設定(.dpc)を保存する
// [引数]	pszUtf8Path	: ファイル名(UTF-8)
//			aCh			: チャンネルの配列
//			pbLossy		: Shift_JIS で表せない文字があったかを返す('?' になる)。nullptr なら返さない
// [戻値]	true:成功、false:失敗(元のファイルは変わらない)
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsSaveDpc(const char* pszUtf8Path, const CHsScaleDataArray& aCh, bool* pbLossy)
{
	// 本文の作成。1チャンネルを1行にする===========================================================
	CHsString	strText	= "[Config]\nType=Pickup Data Config\n[Data]\n";
	for (int64_t i = 0; i < aCh.GetSize(); ++i)
	{
		const CHsScaleData&	scale	= aCh[i];
		strText += scale.GetDataName() + "\t" + scale.GetTagName() + "\t" + scale.GetUnit() + "\t";
		strText.AppendFormat("%d\t", scale.GetDataType());
		for (const float f : { scale.GetMin(), scale.GetMax(), scale.GetZero(), scale.GetFull(), scale.GetSlope(), scale.GetOffset() })
		{
			strText += HsFormatG(f) + "\t";
		}
		// 旧版は遅れ時間を %d で書き、値が壊れる
		strText.AppendFormat("%d\t", scale.GetDigit());
		strText += HsFormatG(scale.GetDelay()) + "\n";
	}
	// 改行を CRLF にして Shift_JIS に変換==========================================================
	strText.Replace("\n", "\r\n");
	bool			bLossy	= false;
	const CHsString	strSjis	= CHsConv::Utf8ToSjis(strText, &bLossy);
	if (pbLossy)
	{
		*pbLossy = bLossy;
	}
	// 安全な書込み=================================================================================
	CHsSafeFile	safe;
	return safe.Open(pszUtf8Path) && safe.File().Write(strSjis.GetData(), strSjis.GetLength()) == strSjis.GetLength()
		&& safe.Commit() == EHsCommitResult::Ok;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPickupData
// [機能]	設定のチャンネルを持つ dst を作り、TAGの同じチャンネルの値を src から写す
// [引数]	src			: 抽出元のデータ
//			aCh			: 抽出するチャンネルの設定
//			dst			: 抽出結果
//			aMissing	: src にない TAG を返す
//			pProgress	: 進み具合の通知先、nullptr なら通知しない
// [戻値]	Ok 以外は dst を変えない
// [備考]	src にない TAG の列は記録値が 0 のまま
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsPickupResult HsPickupData(const CHsDataMF& src, const CHsScaleDataArray& aCh, CHsDataMF& dst,
	CHsStringArray& aMissing, IHsProgress* pProgress)
{
	try
	{
		// 抽出先の作成=============================================================================
		aMissing.RemoveAll();
		if (src.GetSteps() < 1)
		{
			return EHsPickupResult::NoData;
		}
		// 疎な表は、聞いてから密にした写しから抽出する
		if (src.IsSparse())
		{
			CHsDataMF			dense	= src;
			const EHsLoadResult	eDense	= dense.AskMakeDense(pProgress);
			if (eDense != EHsLoadResult::Ok)
			{
				return eDense == EHsLoadResult::Canceled ? EHsPickupResult::Canceled : EHsPickupResult::NoMemory;
			}
			return HsPickupData(dense, aCh, dst, aMissing, pProgress);
		}
		// グループがあれば、周波数ごとの表のまま抽出する。できない設定なら、引き伸ばしてから抽出する
		if (src.IsGrouped())
		{
			SGroupPlan	plan;
			if (MakePlan(src, aCh, plan))
			{
				return PickupGroups(src, aCh, plan, dst, aMissing, pProgress);
			}
			CHsDataMF			flat;
			const EHsLoadResult	eExpand	= flat.AssignExpanded(src, pProgress);
			if (eExpand != EHsLoadResult::Ok)
			{
				return eExpand == EHsLoadResult::Canceled ? EHsPickupResult::Canceled : EHsPickupResult::NoMemory;
			}
			return HsPickupData(flat, aCh, dst, aMissing, pProgress);
		}
		CHsDataMF			work;
		const EHsLoadResult	eBlank	= work.AssignBlank(src, WithSourceExt(src, aCh));
		if (eBlank != EHsLoadResult::Ok)
		{
			return eBlank == EHsLoadResult::NoMemory ? EHsPickupResult::NoMemory : EHsPickupResult::BadConfig;
		}
		// TAG の対応と、換算の要否を調べる=========================================================
		const int		nChannels	= work.GetChannels();
		CHsArray<int>	anSrc;
		CHsBoolArray	abConv;
		if (!anSrc.SetSize(nChannels) || !abConv.SetSize(nChannels))
		{
			return EHsPickupResult::NoMemory;
		}
		for (int i = 0; i < nChannels; ++i)
		{
			const CHsScaleData&	scale	= work.GetChannel(i);
			anSrc[i] = src.Tag2Index(scale.GetTagName());
			if (anSrc[i] < 0)
			{
				if (aMissing.Add(scale.GetTagName()) < 0)
				{
					return EHsPickupResult::NoMemory;
				}
				continue;
			}
			// 型か換算の設定が違うチャンネルは、換算値を経由して写す
			abConv[i] = !SameScale(scale, src.GetChannel(anSrc[i]));
		}

		// 全ステップの値を写す=====================================================================
		const int64_t	nSteps		= work.GetAbsSteps();
		const int64_t	nInterval	= std::max<int64_t>(1, nSteps / PROGRESS_COUNT);
		for (int64_t nStep = 0; nStep < nSteps; ++nStep)
		{
			if (pProgress && nStep % nInterval == 0 && !pProgress->OnProgress(nStep, nSteps))
			{
				return EHsPickupResult::Canceled;
			}
			const uint8_t*	pSrc	= src.GetRawData() + nStep * src.GetStepSize();
			uint8_t*		pDst	= work.GetStepData(nStep);
			for (int i = 0; i < nChannels; ++i)
			{
				if (anSrc[i] < 0)
				{
					continue;
				}
				const CHsScaleData&	scale	= work.GetChannel(i);
				const CHsScaleData&	from	= src.GetChannel(anSrc[i]);
				if (abConv[i])
				{
					work.SetData(i, nStep, src.GetData(anSrc[i], nStep, false), false);
				}
				else if (scale.IsBitData())
				{
					// 組の中の位置が違ってもよいように、1bitずつ写す
					scale.SetBit(pDst, from.GetBit(pSrc));
				}
				else
				{
					std::memcpy(pDst + scale.GetOffsetInStep(), pSrc + from.GetOffsetInStep(),
						static_cast<size_t>(scale.GetDataSize()));
				}
			}
		}
		dst = std::move(work);
		return EHsPickupResult::Ok;
	}
	catch (const std::bad_alloc&)
	{
		return EHsPickupResult::NoMemory;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPickupWillExpand
// [機能]	抽出で引き伸ばす必要があるかを調べる
// [引数]	src	: 抽出元のデータ
//			aCh	: 抽出するチャンネルの設定
// [戻値]	true:引き伸ばすか密にする(疎な表がある)、false:周波数ごとの表のまま抽出できるか、グループがない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsPickupWillExpand(const CHsDataMF& src, const CHsScaleDataArray& aCh)
{
	SGroupPlan	plan;
	return src.IsSparse() || (src.IsGrouped() && !MakePlan(src, aCh, plan));
}
