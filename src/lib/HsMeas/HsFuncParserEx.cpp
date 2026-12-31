//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsFuncParserEx.cpp
//	目的		:	数式の高速実行。命令の記録と再生は旧版と同じ
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "lib/HsMath/HsMathVC6.h"
#include "lib/HsMeas/HsFuncParserEx.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <new>

namespace
{
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	命令の番号
	//			1～23 は構文の規則の番号と同じ
	//-----------------------------------------------------------------------------------------------------------------
	constexpr int	FP_JOB_ANS			= 1;
	constexpr int	FP_JOB_CMP0			= 2;
	constexpr int	FP_JOB_CMP1			= 3;
	constexpr int	FP_JOB_CMP2			= 4;
	constexpr int	FP_JOB_CMP3			= 5;
	constexpr int	FP_JOB_CMP4			= 6;
	constexpr int	FP_JOB_CMP5			= 7;
	constexpr int	FP_JOB_ADD			= 8;
	constexpr int	FP_JOB_SUB			= 9;
	constexpr int	FP_JOB_MOD			= 10;
	constexpr int	FP_JOB_MUL			= 11;
	constexpr int	FP_JOB_DIV			= 12;
	constexpr int	FP_JOB_POW			= 13;
	constexpr int	FP_JOB_MINUS		= 14;
	constexpr int	FP_JOB_VAL			= 15;
	constexpr int	FP_JOB_CUR			= 16;
	constexpr int	FP_JOB_SYM			= 17;
	constexpr int	FP_JOB_CUR2			= 18;
	constexpr int	FP_JOB_SET			= 19;
	constexpr int	FP_JOB_CAL			= 20;
	constexpr int	FP_JOB_CAL0			= 21;
	constexpr int	FP_JOB_ARG0			= 22;
	constexpr int	FP_JOB_ARG			= 23;
	constexpr int	FP_JOB_STACK_POS	= 40;
	constexpr int	FP_JOB_STACK_MOV	= 41;
	constexpr int	FP_JOB_STACK_PSH	= 42;
	constexpr int	FP_JOB_STACK_POP	= 43;
	constexpr int	FP_JOB_GET_DT		= 50;
	constexpr int	FP_JOB_SET_DT		= 51;
	constexpr int	FP_JOB_GET_DT2		= 52;
	constexpr int	FP_JOB_SET_DT2		= 53;

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SkipAssign
	// [機能]	式の、最初の代入の '=' より後ろを返す
	// [引数]	strFormula	: 式
	// [戻値]	後ろの部分。代入がなければ式の全部
	// [備考]	"==" "!=" "<=" ">=" の '=' は代入とみなさない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	CHsString SkipAssign(const CHsString& strFormula)
	{
		const char*	p	= strFormula.GetData();
		for (int i = 0; p[i] != '\0'; ++i)
		{
			if (p[i] == '=' && p[i + 1] == '=')
			{
				++i;
			}
			else if (p[i] == '=' && (i == 0 || !std::strchr("!<>", p[i - 1])))
			{
				return CHsString(p + i + 1);
			}
		}
		return strFormula;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	GetVariableType
	// [機能]	代入先の名前を、TAGと集計の種類に分ける
	// [引数]	strVal	: 代入先の名前("TAG" か "TAG.AVG" など)
	//			strTag1	: TAG の格納先
	//			strTag2	: 変数名の格納先。"." の後が MIN、MAX、AVG、SUM のどれでもなければ空のまま(旧版と同じ)
	//			nType	: 種類の格納先。0:そのもの 1:MIN 2:MAX 3:AVG 4:SUM
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void GetVariableType(const CHsString& strVal, CHsString& strTag1, CHsString& strTag2, int& nType)
	{
		if (strVal.GetFieldCount(".") > 1)
		{
			strTag1	= strVal.GetField(".", 0);
			const CHsString	str	= strVal.GetField(".", 1);
			static const char* const	SUFFIX[4]	= { "MIN", "MAX", "AVG", "SUM" };
			for (int i = 0; i < 4; ++i)
			{
				if (str.CompareNoCase(SUFFIX[i]) == 0)
				{
					strTag2	= strTag1 + "." + SUFFIX[i];
					nType	= i + 1;
				}
			}
			// どれでもない場合、strTag2 は空のまま(旧版と同じ)
		}
		else
		{
			strTag1	= strVal;
			strTag2	= strVal;
			nType	= 0;
		}
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFuncParserSeq::Free
// [機能]	命令列、データの参照、読み書きの差し替えをすべて解放する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsFuncParserSeq::Free()
{
	m_aSEQ.RemoveAll();
	std::memset(&m_Args, 0, sizeof(m_Args));
	m_pGetData		= nullptr;
	m_pGetDataParam	= nullptr;
	m_pSetData		= nullptr;
	m_pSetDataParam	= nullptr;
	m_paReadDT.RemoveAll();
	m_paWriteDT.RemoveAll();
	m_daStack.RemoveAll();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFuncParserSeq::GetWriteChannels
// [機能]	命令列がデータに書くチャンネルの番号を集める
// [引数]	anCh	: チャンネル番号の追加先
// [戻値]	false:確保の失敗
// [備考]	同じ番号が重なることがある
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsFuncParserSeq::GetWriteChannels(CHsIntArray& anCh) const
{
	for (int64_t i = 0; i < m_aSEQ.GetSize(); ++i)
	{
		const HsFP_Sequence&	SEQ	= m_aSEQ[i];
		if ((SEQ.nJOB == FP_JOB_SET_DT || SEQ.nJOB == FP_JOB_SET_DT2) && anCh.Add(SEQ.nIdx) < 0)
		{
			return false;
		}
	}
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFuncParserSeq::GetReadChannels
// [機能]	命令列がデータから読むチャンネルの番号を集める
// [引数]	anCh	: チャンネル番号の追加先
// [戻値]	false:確保の失敗
// [備考]	同じ番号が重なることがある
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsFuncParserSeq::GetReadChannels(CHsIntArray& anCh) const
{
	for (int64_t i = 0; i < m_aSEQ.GetSize(); ++i)
	{
		const HsFP_Sequence&	SEQ	= m_aSEQ[i];
		if ((SEQ.nJOB == FP_JOB_GET_DT || SEQ.nJOB == FP_JOB_GET_DT2) && anCh.Add(SEQ.nIdx) < 0)
		{
			return false;
		}
	}
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFuncParserSeq::IsStepIndependent
// [機能]	命令列が、ステップの順番に依存しないと言えるかを調べる
// [引数]	nMaxCh	: Step>1 の読み出しが読めるチャンネル数
//			anWrite	: 書き込むチャンネル番号の追加先
// [戻値]	true:前のステップから持ち越す値を使わない
// [備考]	命令列に分岐はないので、順に1回たどって、値が前のステップのものかどうかを追う。
//			分からないものは false にする。データは読み書きが同じ1つの場合だけ
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsFuncParserSeq::IsStepIndependent(int nMaxCh, CHsIntArray& anWrite) const
{
	const int64_t	nSize	= m_aSEQ.GetSize();
	const int64_t	nStack	= m_daStack.GetSize();
	if (m_paReadDT.GetSize() != 1 || m_paWriteDT.GetSize() != 1 || m_paReadDT[0] != m_paWriteDT[0] || nStack <= 0)
	{
		return false;
	}
	// 書き込むチャンネルと変数=====================================================================
	CHsArray<const HsFP_Symbol*>	apWritten;		// このステップの中で書かれる変数
	CHsArray<const HsFP_Symbol*>	apDefined;		// その時点で、このステップの値になった変数
	CHsArray<const HsFP_Symbol*>	apStale;		// 書き込むチャンネルを読んだだけで、まだ書き直していない変数
	for (int64_t i = 0; i < nSize; ++i)
	{
		const HsFP_Sequence&	SEQ	= m_aSEQ[i];
		switch (SEQ.nJOB)
		{
		case FP_JOB_SET_DT:
		case FP_JOB_SET_DT2:
			if (anWrite.Add(SEQ.nIdx) < 0)
			{
				return false;
			}
			break;
		case FP_JOB_GET_DT2:
			if (SEQ.nIdx < 0 || SEQ.nIdx >= nMaxCh)		// 読めないので、変数は書かれない
			{
				break;
			}
			[[fallthrough]];
		case FP_JOB_SET:
		case FP_JOB_GET_DT:
			if (apWritten.Add(SEQ.pSym) < 0)
			{
				return false;
			}
			break;
		}
	}
	// 変数の表の中を探す
	const auto	Has	= [](const CHsArray<const HsFP_Symbol*>& a, const HsFP_Symbol* p)
	{
		return std::find(a.GetData(), a.GetData() + a.GetSize(), p) != a.GetData() + a.GetSize();
	};
	// このステップで書かれる変数は、書かれた後だけ読める。書かれない変数は、いつも読める
	const auto	CanRead	= [&](const HsFP_Symbol* p)
	{
		return !Has(apStale, p) && (!Has(apWritten, p) || Has(apDefined, p));
	};

	// 値の流れをたどる=============================================================================
	// true は、前のステップの値かもしれないもの
	CHsByteArray	abStack;
	if (!abStack.SetSize(nStack))
	{
		return false;
	}
	std::fill(abStack.GetData(), abStack.GetData() + nStack, static_cast<uint8_t>(1));
	bool	bCur	= true;		// m_dCur
	bool	bArgs	= true;		// m_Args
	int64_t	sp		= 0;
	for (int64_t i = 0; i < nSize; ++i)
	{
		const HsFP_Sequence&	SEQ	= m_aSEQ[i];
		// この命令が読むスタックの位置が範囲内か-----------------------------------------------
		int64_t	nLow	= 0;		// sp との差の最小と最大
		int64_t	nHigh	= 0;
		switch (SEQ.nJOB)
		{
		case FP_JOB_ANS:
		case FP_JOB_VAL:		nLow = nHigh = -1;					break;
		case FP_JOB_CMP0:	case FP_JOB_CMP1:	case FP_JOB_CMP2:	case FP_JOB_CMP3:
		case FP_JOB_CMP4:	case FP_JOB_CMP5:	case FP_JOB_ADD:	case FP_JOB_SUB:
		case FP_JOB_MOD:	case FP_JOB_MUL:	case FP_JOB_DIV:	case FP_JOB_POW:
								nLow = -2;							break;
		case FP_JOB_STACK_POS:	nLow = nHigh = SEQ.nIdx - sp;		break;
		case FP_JOB_STACK_MOV:
		case FP_JOB_STACK_POP:	nLow = nHigh = SEQ.nIdx;			break;
		case FP_JOB_STACK_PSH:	nLow = nHigh = 1;					break;
		}
		if (sp + nLow < 0 || sp + nHigh >= nStack)
		{
			return false;
		}
		switch (SEQ.nJOB)
		{
		case FP_JOB_ANS:
		case FP_JOB_VAL:		bCur = abStack[sp - 1] != 0;							break;
		case FP_JOB_CMP0:	case FP_JOB_CMP1:	case FP_JOB_CMP2:	case FP_JOB_CMP3:
		case FP_JOB_CMP4:	case FP_JOB_CMP5:	case FP_JOB_ADD:	case FP_JOB_SUB:
		case FP_JOB_MOD:	case FP_JOB_MUL:	case FP_JOB_DIV:	case FP_JOB_POW:
								bCur = abStack[sp - 2] != 0 || abStack[sp] != 0;		break;
		case FP_JOB_MINUS:
		case FP_JOB_CUR2:		bCur = abStack[sp] != 0;								break;
		case FP_JOB_CUR:		bCur = false;											break;
		case FP_JOB_SYM:
			if (!CanRead(SEQ.pSym))
			{
				return false;
			}
			bCur = false;
			break;
		case FP_JOB_SET:
			if (abStack[sp] != 0 || apDefined.Add(SEQ.pSym) < 0)
			{
				return false;
			}
			while (Has(apStale, SEQ.pSym))
			{
				apStale.RemoveAt(std::find(apStale.GetData(), apStale.GetData() + apStale.GetSize(), SEQ.pSym)
					- apStale.GetData());
			}
			bCur = false;
			break;
		// 関数---------------------------------------------------------------------------------
		case FP_JOB_CAL:
			if (bArgs || !HsFPIsPureFunction(SEQ.pFunc))
			{
				return false;
			}
			bCur = false;
			break;
		case FP_JOB_CAL0:		// 引数 0 で呼んだ後、ARG0 と同じ処理をする
			if (!HsFPIsPureFunction(SEQ.pFunc))
			{
				return false;
			}
			bCur	= false;
			bArgs	= abStack[sp] != 0;
			break;
		case FP_JOB_ARG0:		bArgs = abStack[sp] != 0;								break;
		case FP_JOB_ARG:		bArgs = bArgs || abStack[sp] != 0;						break;
		// スタック-----------------------------------------------------------------------------
		case FP_JOB_STACK_POS:	sp = SEQ.nIdx;											break;
		case FP_JOB_STACK_MOV:	sp += SEQ.nIdx;											break;
		case FP_JOB_STACK_PSH:	abStack[++sp] = bCur ? 1 : 0;							break;
		case FP_JOB_STACK_POP:	bCur = abStack[sp + SEQ.nIdx] != 0;						break;
		// データ-------------------------------------------------------------------------------
		case FP_JOB_GET_DT2:
			if (SEQ.nIdx < 0 || SEQ.nIdx >= nMaxCh)
			{
				break;
			}
			[[fallthrough]];
		case FP_JOB_GET_DT:
			if (SEQ.nDtIdx != 0)
			{
				return false;
			}
			// 書き込むチャンネルの値は、このステップで書く前のもの。使う前に書き直すことを求める
			if (std::find(anWrite.GetData(), anWrite.GetData() + anWrite.GetSize(), SEQ.nIdx)
				!= anWrite.GetData() + anWrite.GetSize())
			{
				if (apStale.Add(SEQ.pSym) < 0)
				{
					return false;
				}
			}
			else if (apDefined.Add(SEQ.pSym) < 0)
			{
				return false;
			}
			break;
		case FP_JOB_SET_DT:
		case FP_JOB_SET_DT2:
			if (!CanRead(SEQ.pSym))
			{
				return false;
			}
			break;
		default:				// 知らない命令
			return false;
		}
	}
	// 次のステップに持ち越す m_dCur が、始めの値によらないこと
	return !bCur;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFuncParserSeq::CopyForThread
// [機能]	別のスレッドで使う写しを作る。命令列、引数、スタック、変数を写しごとに持つ
// [引数]	dst		: 写し先
//			aSymbol	: 変数の置き場
// [戻値]	true:成功、false:確保の失敗
// [備考]	データと Step>1 の読み書きは共有する
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsFuncParserSeq::CopyForThread(CHsFuncParserSeq& dst, CHsArray<HsFP_Symbol>& aSymbol) const
{
	dst = *this;
	// 使っている変数の一覧-------------------------------------------------------------------------
	CHsArray<const HsFP_Symbol*>	apSrc;
	CHsInt64Array					anIndex;		// 命令ごとの変数の番号。変数がなければ -1
	if (!anIndex.SetSize(m_aSEQ.GetSize()))
	{
		return false;
	}
	aSymbol.RemoveAll();
	for (int64_t i = 0; i < m_aSEQ.GetSize(); ++i)
	{
		const HsFP_Symbol*	p	= m_aSEQ[i].pSym;
		anIndex[i] = -1;
		if (!p)
		{
			continue;
		}
		int64_t	k	= std::find(apSrc.GetData(), apSrc.GetData() + apSrc.GetSize(), p) - apSrc.GetData();
		if (k >= apSrc.GetSize() && (apSrc.Add(p) < 0 || aSymbol.Add(*p) < 0))
		{
			return false;
		}
		anIndex[i] = k;
	}
	// 命令が写した変数を指すようにする-------------------------------------------------------------
	for (int64_t i = 0; i < m_aSEQ.GetSize(); ++i)
	{
		if (anIndex[i] >= 0)
		{
			dst.m_aSEQ[i].pSym = &aSymbol[anIndex[i]];
		}
	}
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFuncParserSeq::ClearArgument
// [機能]	関数の引数を空にする
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsFuncParserSeq::ClearArgument()
{
	std::memset(&m_Args, 0, sizeof(m_Args));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFuncParserSeq::AddArgument
// [機能]	関数の引数を1つ加える。HsFP_MAX_ARGUMENT を超える分は捨てる
// [引数]	dValue	: 引数の値
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsFuncParserSeq::AddArgument(double dValue)
{
	if (m_Args.nCount < HsFP_MAX_ARGUMENT)
	{
		m_Args.dValue[m_Args.nCount++] = dValue;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFuncParserSeq::CalcFast
// [機能]	命令列を1ステップ分実行する
// [引数]	nPos	: ステップ
//			pFP		: 組込み関数に渡すパーサー
// [戻値]	true:成功、false:データかスタックが未設定
// [備考]	メモリは確保しない(StoreData の蓄積を除く)。直接読んだ値が欠測なら、変数は非数にする
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsFuncParserSeq::CalcFast(int64_t nPos, CHsFuncParser* pFP)
{
	if (m_paReadDT.IsEmpty() || m_daStack.IsEmpty())
	{
		return false;
	}
	// 実行の準備===================================================================================
	double*					pBase	= m_daStack.GetData();
	double*					p		= pBase;
	CHsDataMF* const*		ppRead	= m_paReadDT.GetData();
	CHsDataMF* const*		ppWrite	= m_paWriteDT.GetData();
	const HsFP_Sequence*	pSEQ	= m_aSEQ.GetData();
	const HsFP_Sequence*	pEnd	= pSEQ + m_aSEQ.GetSize();
	double					dCur	= m_dCur;
	// 命令の実行===================================================================================
	for (; pSEQ != pEnd; ++pSEQ)
	{
		const HsFP_Sequence&	SEQ	= *pSEQ;
		switch (SEQ.nJOB)
		{
		// 規則の計算-------------------------------------------------------------------------------
		case FP_JOB_ANS:		dCur = p[-1];							break;
		case FP_JOB_CMP0:		dCur = (HsVcLt(p[-2], p[0]) ? 1 : 0);		break;
		case FP_JOB_CMP1:		dCur = ((p[-2] > p[0]) ? 1 : 0);		break;
		case FP_JOB_CMP2:		dCur = ((p[-2] >= p[0]) ? 1 : 0);		break;
		case FP_JOB_CMP3:		dCur = (HsVcLe(p[-2], p[0]) ? 1 : 0);		break;
		case FP_JOB_CMP4:		dCur = (HsVcEq(p[-2], p[0]) ? 1 : 0);		break;
		case FP_JOB_CMP5:		dCur = (HsVcNe(p[-2], p[0]) ? 1 : 0);		break;
		case FP_JOB_ADD:		dCur = p[-2] + p[0];					break;
		case FP_JOB_SUB:		dCur = p[-2] - p[0];					break;
		case FP_JOB_MOD:		dCur = HsFmod(p[-2], p[0]);			break;
		case FP_JOB_MUL:		dCur = p[-2] * p[0];					break;
		case FP_JOB_DIV:		dCur = p[-2] / p[0];					break;
		case FP_JOB_POW:		dCur = HsPow(p[-2], p[0]);			break;
		case FP_JOB_MINUS:		dCur = -p[0];							break;
		case FP_JOB_VAL:		dCur = p[-1];							break;
		case FP_JOB_CUR:		dCur = SEQ.dVal;						break;
		case FP_JOB_SYM:		dCur = SEQ.pSym->dValue;				break;
		case FP_JOB_CUR2:		dCur = p[0];							break;
		case FP_JOB_SET:		dCur = SEQ.pSym->dValue = p[0];			break;
		case FP_JOB_CAL:		dCur = SEQ.pFunc(pFP, &m_Args);			break;
		// 関数の引数-------------------------------------------------------------------------------
		case FP_JOB_CAL0:
			ClearArgument();
			AddArgument(0.0);
			dCur = SEQ.pFunc(pFP, &m_Args);
			[[fallthrough]];		// 旧版のまま
		case FP_JOB_ARG0:
			ClearArgument();
			AddArgument(p[0]);
			break;
		case FP_JOB_ARG:		AddArgument(p[0]);						break;
		// 値のスタックの操作-----------------------------------------------------------------------
		case FP_JOB_STACK_POS:	p = pBase + SEQ.nIdx;					break;
		case FP_JOB_STACK_MOV:	p += SEQ.nIdx;							break;
		case FP_JOB_STACK_PSH:	*++p = dCur;							break;
		case FP_JOB_STACK_POP:	dCur = p[SEQ.nIdx];						break;
		// データの読み書き-------------------------------------------------------------------------
		case FP_JOB_GET_DT:
			if (!ppRead[SEQ.nDtIdx]->GetData(SEQ.nIdx, nPos, SEQ.pSym->dValue))
			{
				SEQ.pSym->dValue = std::numeric_limits<double>::quiet_NaN();
			}
			break;
		case FP_JOB_SET_DT:
			ppWrite[SEQ.nDtIdx]->SetData(SEQ.nIdx, nPos, SEQ.pSym->dValue);
			break;
		case FP_JOB_GET_DT2:
			m_pGetData(SEQ.nDtIdx, SEQ.nIdx, SEQ.nType, nPos, &SEQ.pSym->dValue, m_pGetDataParam);
			break;
		case FP_JOB_SET_DT2:
			m_pSetData(0, SEQ.nIdx, nPos, SEQ.pSym->dValue, m_pSetDataParam);
			break;
		}
	}
	m_dCur = dCur;
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFuncParserEx::Calculate
// [機能]	式を解析して計算する。m_nMode が 1 なら、式を1行にして保存する
// [引数]	exp	: 式(UTF-8)
//			v	: 値の格納先
// [戻値]	エラー番号
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CHsFuncParserEx::Calculate(const char* exp, double* v)
{
	if (m_nMode == 1)
	{
		CHsString	strExp	= exp;
		strExp.Replace("\n", " ");
		strExp.TrimRight();
		m_straFormula.Add(strExp);
	}
	return CHsFuncParser::Calculate(exp, v);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFuncParserEx::CreateStack
// [機能]	構文解析のスタックと、実行用の値のスタックを確保する
// [引数]	size	: 段数
// [戻値]	確保した段数。失敗は 0
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CHsFuncParserEx::CreateStack(int size)
{
	if (CHsFuncParser::CreateStack(size) == 0 || !m_SEQ.m_daStack.SetSize(m_nStackSize))
	{
		return 0;
	}
	return m_nStackSize;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFuncParserEx::Grow
// [機能]	構文解析のスタックを広げ、実行用の値のスタックもそろえる
// [引数]	なし
// [戻値]	0:成功、1:上限に達している
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CHsFuncParserEx::Grow()
{
	if (CHsFuncParser::Grow() != 0)
	{
		return 1;
	}
	if (!m_SEQ.m_daStack.SetSize(m_nStackSize))
	{
		throw std::bad_alloc();
	}
	return 0;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFuncParserEx::InitFastCalc
// [機能]	変数と命令列を初期化する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsFuncParserEx::InitFastCalc()
{
	ClearAll();
	m_SEQ.Free();
	m_straFormula.RemoveAll();
	m_strErrorFormula.Empty();
	m_bReady = false;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFuncParserEx::InitFastCalc
// [機能]	式を解析して命令列を作る。毎ステップの式はここで1回実行される
// [引数]	straFormula	: 毎ステップの式
// [戻値]	true:成功、false:失敗(誤りのあった式は GetErrorFormula で得る)
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsFuncParserEx::InitFastCalc(const CHsStringArray& straFormula)
{
	m_straFormula	= straFormula;
	m_bReady		= SetupFastCalc();
	return m_bReady;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFuncParserEx::CalcFast
// [機能]	命令列を1ステップ分実行する
// [引数]	nPos	: ステップ
// [戻値]	true:成功、false:準備できていない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsFuncParserEx::CalcFast(int64_t nPos)
{
	return m_bReady && m_SEQ.CalcFast(nPos, this);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFuncParserEx::AddInputData
// [機能]	読み出すデータを追加する
// [引数]	pData	: 読み出すデータ
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsFuncParserEx::AddInputData(CHsDataMF* pData)
{
	m_SEQ.m_paReadDT.Add(pData);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFuncParserEx::AddOutputData
// [機能]	書き込むデータを追加する
// [引数]	pData	: 書き込むデータ
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsFuncParserEx::AddOutputData(CHsDataMF* pData)
{
	m_SEQ.m_paWriteDT.Add(pData);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFuncParserEx::DefineSymbol
// [機能]	"名前=0" を実行して変数を作る
// [引数]	strName	: 変数名
//			pSym	: 作った変数の格納先
// [戻値]	true:成功、false:失敗(m_strErrorFormula に式が入る)
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsFuncParserEx::DefineSymbol(const CHsString& strName, HsFP_Symbol*& pSym)
{
	const CHsString	strExp	= strName + "=0";
	double			dV		= 0.0;
	if (Calculate(strExp, &dV) != STATEMENT_OK)
	{
		m_strErrorFormula = strExp;
		return false;
	}
	pSym = GetSymbol(strName);
	if (!pSym)		// 63byteを超える名前など。旧版は異常終了
	{
		m_nCheck			= SYNTAX_ERROR;
		m_strErrorFormula	= strExp;
		return false;
	}
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFuncParserEx::SetupFastCalc
// [機能]	命令列を作る。使うチャンネルを読み出す命令を先に作り、続けて毎ステップの式を記録する
// [引数]	なし
// [戻値]	true:成功、false:式の誤り
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsFuncParserEx::SetupFastCalc()
{
	// 入力チャンネルの変数名の一覧。データが2つ以上なら "Dnnn_" を付ける===========================
	CHsStringArray	straInDataTag;
	CHsIntArray		anDtIdx, anIdx;
	const int		nCntDt	= static_cast<int>(m_SEQ.m_paReadDT.GetSize());
	for (int i = 0; i < nCntDt; ++i)
	{
		const CHsDataMF&	DT	= *m_SEQ.m_paReadDT[i];
		for (int j = 0; j < DT.GetChannels(); ++j)
		{
			CHsString	str;
			if (nCntDt < 2)
			{
				str = DT.GetChannel(j).GetTagName();
			}
			else
			{
				str.Format("D%03d_%s", i, DT.GetChannel(j).GetTagName().GetData());
			}
			straInDataTag.Add(str);
			anDtIdx.Add(i);
			anIdx.Add(j);
		}
	}
	// 使っている変数を調べる=======================================================================
	// 最初の代入の '=' より後ろで調べる。旧版は次の '=' の手前までなので、"==" ">=" などの後ろの TAG を見落とす
	CHsStringArray	straRight;
	for (int64_t i = 0; i < m_straFormula.GetSize(); ++i)
	{
		straRight.Add(SkipAssign(m_straFormula[i]));
	}
	CHsByteArray	ucaFlag;
	CheckUseVariable(straRight, straInDataTag, ucaFlag);

	// 読み出しの命令を作る=========================================================================
	m_nMode = 0;
	HsFP_Sequence	SEQ;
	SEQ.nJOB = m_SEQ.m_pGetData ? FP_JOB_GET_DT2 : FP_JOB_GET_DT;
	static const char* const	SUFFIX[5]	= { "", ".MIN", ".MAX", ".AVG", ".SUM" };
	for (int64_t i = 0; i < straInDataTag.GetSize(); ++i)
	{
		if (ucaFlag[i] == 0)
		{
			continue;
		}
		SEQ.nDtIdx	= anDtIdx[i];
		SEQ.nIdx	= anIdx[i];
		// チャンネルの変数-------------------------------------------------------------------------
		HsFP_Symbol*	pSelf	= nullptr;
		if (!DefineSymbol(straInDataTag[i], pSelf))
		{
			return false;
		}
		// 集計の変数-------------------------------------------------------------------------------
		for (int k = 1; k < 5; ++k)
		{
			if (ucaFlag[i] & (1 << k))
			{
				if (!DefineSymbol(straInDataTag[i] + SUFFIX[k], SEQ.pSym))
				{
					return false;
				}
				SEQ.nType = k;
				m_SEQ.m_aSEQ.Add(SEQ);
			}
		}
		// そのものの値-----------------------------------------------------------------------------
		if (ucaFlag[i] & 1)
		{
			SEQ.pSym	= pSelf;
			SEQ.nType	= 0;
			m_SEQ.m_aSEQ.Add(SEQ);
		}
	}

	// 毎ステップの式の記録=========================================================================
	m_nMode = 2;
	for (int64_t i = 0; i < m_straFormula.GetSize(); ++i)
	{
		double	dV	= 0.0;
		if (Calculate(m_straFormula[i], &dV) != STATEMENT_OK)
		{
			m_strErrorFormula	= m_straFormula[i];
			m_nMode				= 0;
			return false;
		}
	}
	m_nMode = 0;
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFuncParserEx::AddJob
// [機能]	記録中なら、スタックの操作の命令を追加する
// [引数]	nJOB	: 命令の番号
//			nIdx	: スタックの位置か移動量
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsFuncParserEx::AddJob(int nJOB, int nIdx)
{
	if (m_nMode != 1 && m_nMode != 2)
	{
		return;
	}
	HsFP_Sequence	SEQ;
	SEQ.nJOB	= nJOB;
	SEQ.nIdx	= nIdx;
	if (m_SEQ.m_aSEQ.Add(SEQ) < 0)
	{
		throw std::bad_alloc();
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFuncParserEx::StackPos
// [機能]	スタックの位置の設定を記録する
// [引数]	nPos	: 位置
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsFuncParserEx::StackPos(int nPos)	{ AddJob(FP_JOB_STACK_POS, nPos);	}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFuncParserEx::StackMove
// [機能]	スタックの移動を記録する
// [引数]	nPos	: 移動量
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsFuncParserEx::StackMove(int nPos)	{ AddJob(FP_JOB_STACK_MOV, nPos);	}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFuncParserEx::StackPop
// [機能]	スタックからの値の取り出しを記録する
// [引数]	nPos	: 今の位置からの差
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsFuncParserEx::StackPop(int nPos)	{ AddJob(FP_JOB_STACK_POP, nPos);	}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFuncParserEx::StackPush
// [機能]	スタックへの積み込みを記録する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsFuncParserEx::StackPush()			{ AddJob(FP_JOB_STACK_PSH, 0);		}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFuncParserEx::Operate
// [機能]	m_nMode に応じて、直接計算するか、計算して命令を記録する
// [引数]	yyn		: 規則の番号
//			yyvsp	: 値のスタックの先頭
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsFuncParserEx::Operate(int yyn, HsFP_Symbol* yyvsp)
{
	switch (m_nMode)
	{
	case 0:
		CHsFuncParser::Operate(yyn, yyvsp);
		break;
	case 1:
	case 2:
		Operate1(yyn, yyvsp);
		break;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFuncParserEx::Operate1
// [機能]	値を計算しながら、命令を記録する
// [引数]	yyn		: 規則の番号
//			yyvsp	: 値のスタックの先頭
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsFuncParserEx::Operate1(int yyn, HsFP_Symbol* yyvsp)
{
	HsFP_Sequence	SEQ;
	switch (yyn)
	{
	// 変数の参照===================================================================================
	case 17:
		{
			HsFP_Symbol*	sym	= GetSymbol(yyvsp[0].szName);
			if (sym)
			{
				m_symVal.dValue	= sym->dValue;
				SEQ.nJOB		= FP_JOB_SYM;
				SEQ.pSym		= sym;
			}
			else
			{
				m_nCheck = VARIABLE_NOT_FOUND;
			}
		}
		break;
	// 代入。出力チャンネルへの書き込みの命令も作る=================================================
	case 19:
		{
			CHsString	strTag1, strTag2;
			int			nType	= 0;
			GetVariableType(yyvsp[-2].szName, strTag1, strTag2, nType);
			HsFP_Symbol*	sym	= GetSymbol(strTag2);
			if (!sym)
			{
				sym = NewSymbol(strTag2);
			}
			if (!sym)
			{
				m_nCheck = VARIABLE_BUFFER_FULL;
				break;
			}
			// 変数の値と代入の命令-----------------------------------------------------------------
			sym->dValue		= yyvsp[0].dValue;
			m_symVal.dValue	= m_dValue = yyvsp[0].dValue;
			SEQ.nJOB		= FP_JOB_SET;
			SEQ.pSym		= sym;
			m_SEQ.m_aSEQ.Add(SEQ);
			SEQ.nJOB		= -1;
			// 同じ TAG を持つ出力データを探す------------------------------------------------------
			for (int i = 0; i < m_SEQ.m_paWriteDT.GetSize(); ++i)
			{
				const int	nDataIdx	= m_SEQ.m_paWriteDT[i]->Tag2Index(strTag1);
				if (nDataIdx >= 0)
				{
					SEQ.pSym	= GetSymbol(strTag2);
					if (SEQ.pSym)		// "TAG.他の語" への代入。旧版は異常終了
					{
						SEQ.nJOB	= m_SEQ.m_pSetData ? FP_JOB_SET_DT2 : FP_JOB_SET_DT;
						SEQ.nIdx	= nDataIdx;
						SEQ.nDtIdx	= i;
						SEQ.nType	= nType;
					}
					break;
				}
			}
		}
		break;
	default:
		// その他の規則=============================================================================
		// 残りの規則は、直接の計算と同じ値を求めてから命令を記録する
		if (yyn == 16 || yyn == 18)
		{
			SEQ.dVal = yyvsp[0].dValue;
		}
		if (yyn == 20)
		{
			SEQ.pFunc = FindFunc(yyvsp[-3].szName);
		}
		if (yyn == 21)
		{
			SEQ.pFunc = FindFunc(yyvsp[0].szName);
		}
		CHsFuncParser::Operate(yyn, yyvsp);
		if (yyn >= FP_JOB_ANS && yyn <= FP_JOB_ARG)
		{
			SEQ.nJOB = yyn;
		}
		break;
	}
	// 命令の追加===================================================================================
	if (SEQ.nJOB >= 0 && m_SEQ.m_aSEQ.Add(SEQ) < 0)
	{
		throw std::bad_alloc();
	}
}
