//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsFuncParser.cpp
//	目的		:	数式の解析と実行。構文解析と字句解析は旧版(yacc/lexの生成物)の動作をそのまま使う
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "lib/HsFuncParser/HsFuncParser.h"

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <new>

#include "lib/HsFuncParser/HsFuncParserTables.h"
#include "lib/HsMath/HsMathVC6.h"
#include "lib/base/HsTranslate.h"

namespace
{
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	構文解析と字句解析の定数
	//-----------------------------------------------------------------------------------------------------------------
	constexpr int	HsFP_INPUT_BUFFER	= 64 * 1024;		// 式の長さは HsFP_INPUT_BUFFER-2 byteまで
	constexpr int	YYSTACKSIZE			= 500;				// 構文解析のスタックの最初の大きさ
	constexpr int	YYMAXSTACKSIZE		= 10000;			// 構文解析のスタックの上限
	constexpr int	YYFINAL				= 5;				// 開始記号を受理した後の状態
	constexpr int	YYTABLESIZE			= 446;				// yytable の最後の添字
	constexpr int	YYERRCODE			= 256;				// エラー回復に使うトークン
	//	token
	constexpr int	GE		= 257;
	constexpr int	LE		= 258;
	constexpr int	EQ		= 259;
	constexpr int	NE		= 260;
	constexpr int	NAME	= 261;
	constexpr int	NUMBER	= 262;
	//	lex
	constexpr int	YY_BUF_SIZE				= 16384;	// 字句解析のバッファの大きさ
	constexpr int	YY_READ_BUF_SIZE		= 8192;		// 1回に読み込む文字数の上限
	constexpr int	YY_END_OF_BUFFER		= 11;		// 規則の番号:バッファの終わり
	constexpr int	EOB_ACT_CONTINUE_SCAN	= 0;
	constexpr int	EOB_ACT_END_OF_FILE		= 1;
	constexpr int	EOB_ACT_LAST_MATCH		= 2;
	constexpr int	YY_BUFFER_NEW			= 0;
	constexpr int	YY_BUFFER_NORMAL		= 1;
	constexpr int	YY_BUFFER_EOF_PENDING	= 2;

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CharClass
	// [機能]	文字の同値類を返す
	// [引数]	c	: 文字
	// [戻値]	同値類の番号
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	unsigned char CharClass(char c)
	{
		return static_cast<unsigned char>(gszFP_yy_ec[static_cast<unsigned char>(c)]);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	NextState
	// [機能]	字句解析の状態遷移。表を引いて次の状態を返す
	// [引数]	nState	: 今の状態
	//			yy_c	: 文字の同値類
	// [戻値]	次の状態
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int NextState(int nState, unsigned char yy_c)
	{
		while (gszFP_yy_chk[gszFP_yy_base[nState] + yy_c] != nState)
		{
			nState = gszFP_yy_def[nState];
			if (nState >= 26)
			{
				yy_c = static_cast<unsigned char>(gszFP_yy_meta[yy_c]);
			}
		}
		return gszFP_yy_nxt[gszFP_yy_base[nState] + yy_c];
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Require
	// [機能]	配列の大きさを変える。確保できなければ bad_alloc を投げる
	// [引数]	array	: 対象の配列
	//			nSize	: 要素数
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	template <class TYPE>
	void Require(TYPE& array, int64_t nSize)
	{
		if (!array.SetSize(nSize))
		{
			throw std::bad_alloc();
		}
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFuncParser::CHsFuncParser
// [機能]	表とバッファを確保して、初期状態にする
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsFuncParser::CHsFuncParser()
{
	Require(m_aStore, HsFP_MAX_STORE);
	Require(m_SymbolTable, HsFP_MAX_SYMBOL);
	Require(m_szInputBuffer, HsFP_INPUT_BUFFER);
	ClearAll();
}

CHsFuncParser::~CHsFuncParser() = default;

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFuncParser::Initialize
// [機能]	解析の状態と角度の単位を初期状態にする。変数の表も消す
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsFuncParser::Initialize()
{
	m_abScan.RemoveAll();
	DeleteStack();
	m_SymbolTable.ZeroInit();
	m_szInputBuffer.ZeroInit();

	m_nInputPtr		= 0;
	m_nInputLimit	= 0;
	m_dValue		= 0.0;
	m_nCheck		= STATEMENT_OK;
	m_nChar			= 0;
	m_nStackSize	= 0;
	m_pszText		= nullptr;
	m_pszCBuf		= nullptr;
	m_pszLastAcceptingCpos	= nullptr;
	m_cHoldChar		= 0;
	m_nReadNumBuf	= 0;
	m_nInitFlag		= 1;
	m_nStartState	= 0;
	m_nLastAcceptingState	= 0;
	m_bDeg			= true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFuncParser::ClearAll
// [機能]	変数、関数の表、角度の単位を初期状態にする
// [引数]	なし
// [戻値]	なし
// [備考]	StoreData の内容は残る
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsFuncParser::ClearAll()
{
	Initialize();
	m_tblFunc.RemoveAll();
	AddFunction(HsFPStandardFunctions(), 0);
	ClearVariable();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFuncParser::AddFunction
// [機能]	組込み関数を表に追加する
// [引数]	pFunc	: 関数の表
//			nNum	: 追加する個数。0 以下なら fptr が nullptr の行の手前まで
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsFuncParser::AddFunction(const HsFP_FuncTable* pFunc, int nNum)
{
	for (int i = 0; nNum > 0 ? i < nNum : pFunc[i].fptr != nullptr; ++i)
	{
		m_tblFunc.Add(pFunc[i]);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFuncParser::ClearVariable
// [機能]	変数をすべて消す
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsFuncParser::ClearVariable()
{
	m_SymbolTable.ZeroInit();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFuncParser::GetSymbol
// [機能]	名前で変数を探す
// [引数]	pszName	: 変数名
// [戻値]	変数。なければ nullptr
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
HsFP_Symbol* CHsFuncParser::GetSymbol(const char* pszName)
{
	HsFP_Symbol*	pTable	= m_SymbolTable.GetData();
	for (int i = 0; i < HsFP_MAX_SYMBOL && pTable[i].szName[0]; ++i)
	{
		if (std::strcmp(pTable[i].szName, pszName) == 0)
		{
			return &pTable[i];
		}
	}
	return nullptr;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFuncParser::NewSymbol
// [機能]	空いている場所に変数を作る。値は設定しない
// [引数]	pszName	: 変数名。HsFP_SYMBOL_LENGTH-1 文字まで(超える分は切る)
// [戻値]	作った変数。表が満杯なら nullptr
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
HsFP_Symbol* CHsFuncParser::NewSymbol(const char* pszName)
{
	HsFP_Symbol*	pTable	= m_SymbolTable.GetData();
	int				i		= 0;
	while (i < HsFP_MAX_SYMBOL && pTable[i].szName[0])
	{
		++i;
	}
	if (i >= HsFP_MAX_SYMBOL)
	{
		return nullptr;
	}
	std::strncpy(pTable[i].szName, pszName, HsFP_SYMBOL_LENGTH - 1);
	pTable[i].szName[HsFP_SYMBOL_LENGTH - 1] = '\0';
	return &pTable[i];
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFuncParser::ClearArgument
// [機能]	関数の引数を空にする
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsFuncParser::ClearArgument()
{
	std::memset(&m_Args, 0, sizeof(m_Args));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFuncParser::AddArgument
// [機能]	関数の引数を1つ加える。HsFP_MAX_ARGUMENT を超える分は捨てる
// [引数]	dValue	: 引数の値
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsFuncParser::AddArgument(double dValue)
{
	if (m_Args.nCount < HsFP_MAX_ARGUMENT)
	{
		m_Args.dValue[m_Args.nCount++] = dValue;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFuncParser::FindFunc
// [機能]	名前で組込み関数を探す
// [引数]	pszName	: 関数名
// [戻値]	関数。なければ nullptr
// [備考]	旧版は知らない関数名で表の外まで読んでいた
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
HsFPCustFunc CHsFuncParser::FindFunc(const char* pszName) const
{
	for (int64_t i = 0; i < m_tblFunc.GetSize(); ++i)
	{
		if (std::strcmp(m_tblFunc[i].pszName, pszName) == 0)
		{
			return m_tblFunc[i].fptr;
		}
	}
	return nullptr;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFuncParser::CalcFunction
// [機能]	今の引数で組込み関数を呼ぶ
// [引数]	pszName	: 関数名
// [戻値]	関数の値。関数がなければ FUNCTION_NOT_FOUND にして 0
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
double CHsFuncParser::CalcFunction(const char* pszName)
{
	const HsFPCustFunc	fptr	= FindFunc(pszName);
	if (!fptr)
	{
		m_nCheck = FUNCTION_NOT_FOUND;
		return 0.0;
	}
	return fptr(this, &m_Args);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFuncParser::DispError
// [機能]	構文エラーを記録して、字句解析を次の式のために初期化する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsFuncParser::DispError()
{
	m_nCheck = SYNTAX_ERROR;
	Wrap();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFuncParser::GetErrorText
// [機能]	エラー番号の説明を返す
// [引数]	nError	: エラー番号
// [戻値]	説明(UTF-8)
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString CHsFuncParser::GetErrorText(int nError)
{
	switch (nError)
	{
	case STATEMENT_OK:			return HsTr("正常");
	case SYNTAX_ERROR:			return HsTr("構文エラー");
	case VARIABLE_NOT_FOUND:	return HsTr("未定義の変数");
	case VARIABLE_BUFFER_FULL:	return HsTr("変数が多すぎます");
	case DEVIDE_BY_ZERO:		return HsTr("0で割りました");
	case FUNCTION_NOT_FOUND:	return HsTr("未定義の関数");
	}
	return HsTr("不明なエラー");
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFuncParser::Calculate
// [機能]	式を解析して計算する
// [引数]	exp	: 式(UTF-8)
//			v	: 最後に代入した値(または式の値)の格納先
// [戻値]	エラー番号
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CHsFuncParser::Calculate(const char* exp, double* v)
{
	m_nCheck = STATEMENT_OK;
	// 長さの確認===================================================================================
	const size_t	nLen	= std::strlen(exp);
	if (nLen > HsFP_INPUT_BUFFER - 2)		// 旧版はバッファの外に書いていた
	{
		m_nCheck = SYNTAX_ERROR;
		*v = m_dValue;
		return m_nCheck;
	}
	// 改行を付けて入力バッファへ写す===============================================================
	char*	pBuf	= m_szInputBuffer.GetData();
	std::memmove(pBuf, exp, nLen);
	pBuf[nLen]		= '\n';
	pBuf[nLen + 1]	= '\0';
	// 非数の表記の置き換え-------------------------------------------------------------------------
	char*	pStr	= std::strstr(pBuf, "-1.#IND");		// VC6の非数の表記(最初の1つだけ)
	if (pStr)
	{
		pStr[0]	= '0';
		for (int i = 1; i < 7; ++i)
		{
			pStr[i] = ' ';
		}
	}
	// 解析=========================================================================================
	m_nInputPtr		= 0;
	m_nInputLimit	= static_cast<int>(std::strlen(pBuf));
	Parse();
	*v = m_dValue;
	return m_nCheck;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFuncParser::CreateStack
// [機能]	構文解析のスタックを確保する
// [引数]	size	: 段数
// [戻値]	確保した段数
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CHsFuncParser::CreateStack(int size)
{
	Require(m_psSS, size);
	Require(m_psymVS, size);
	m_nStackSize = size;
	return m_nStackSize;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFuncParser::DeleteStack
// [機能]	構文解析のスタックを解放する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsFuncParser::DeleteStack()
{
	m_psSS.RemoveAll();
	m_psymVS.RemoveAll();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFuncParser::Grow
// [機能]	構文解析のスタックを約1.5倍にする。上限は YYMAXSTACKSIZE
// [引数]	なし
// [戻値]	0:成功、1:上限に達している
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CHsFuncParser::Grow()
{
	if (m_nStackSize == YYMAXSTACKSIZE)
	{
		return 1;
	}
	m_nStackSize += (m_nStackSize + 1) / 2;
	if (m_nStackSize > YYMAXSTACKSIZE)
	{
		m_nStackSize = YYMAXSTACKSIZE;
	}
	Require(m_psSS, m_nStackSize);
	Require(m_psymVS, m_nStackSize);
	return 0;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFuncParser::Parse
// [機能]	構文解析。yacc の生成物と同じ手順で、シフトと還元を繰り返す
// [引数]	なし
// [戻値]	0:受理、1:構文エラーかスタックのあふれ
// [備考]	状態と値のスタックは同じ添字(nTop)で扱う
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CHsFuncParser::Parse()
{
	int		yym, yyn, yystate;
	int		nErrorFlag	= 0;
	int		nTop		= 0;
	m_nChar = -1;

	// スタックの準備===============================================================================
	if (m_psSS.GetSize() < 1 && CreateStack(YYSTACKSIZE) == 0)
	{
		return 1;
	}
	StackPos(0);
	yystate		= 0;
	m_psSS[0]	= 0;
	goto yyloop;
yypush_lex:
	// シフトする値と状態---------------------------------------------------------------------------
	m_symVal = m_symLVal;
	yystate = gszFP_yytable[yyn];
yypush:
	// スタックに積む-------------------------------------------------------------------------------
	if (nTop >= m_nStackSize - 1)
	{
		if (Grow() != 0)
		{
			goto yyoverflow;
		}
		StackPos(nTop);
	}
	++nTop;
	m_psSS[nTop]	= static_cast<int16_t>(yystate);
	m_psymVS[nTop]	= m_symVal;
	StackPush();
yyloop:
	// 次の動作の決定===============================================================================
	// 既定の還元
	yyn = gszFP_yydefred[yystate];
	if (yyn != 0)
	{
		goto yyreduce;
	}
	// シフト。必要なら次のトークンを読む-----------------------------------------------------------
	yyn = gszFP_yysindex[yystate];
	if (m_nChar < 0)
	{
		if ((m_nChar = Lex()) < 0)
		{
			m_nChar = 0;
		}
	}
	if (yyn != 0
		&& ((yyn += m_nChar), (static_cast<unsigned>(yyn) <= static_cast<unsigned>(YYTABLESIZE)))
		&& gszFP_yycheck[yyn] == m_nChar)
	{
		if (nErrorFlag > 0)
		{
			--nErrorFlag;
		}
		m_nChar = -1;
		goto yypush_lex;
	}
	// 還元-----------------------------------------------------------------------------------------
	yyn = gszFP_yyrindex[yystate];
	if (yyn != 0
		&& ((yyn += m_nChar), (static_cast<unsigned>(yyn) <= static_cast<unsigned>(YYTABLESIZE)))
		&& gszFP_yycheck[yyn] == m_nChar)
	{
		yyn = gszFP_yytable[yyn];
		goto yyreduce;
	}
	// エラーの処理=================================================================================
	if (nErrorFlag)
	{
		goto yyinrecovery;
	}
	DispError();
yyinrecovery:
	// エラー回復の規則がある状態まで、スタックを戻す-----------------------------------------------
	if (nErrorFlag < 3)
	{
		nErrorFlag = 3;
		for (;;)
		{
			yyn = gszFP_yysindex[m_psSS[nTop]];
			if (yyn != 0
				&& ((yyn += YYERRCODE), (static_cast<unsigned>(yyn) <= static_cast<unsigned>(YYTABLESIZE)))
				&& gszFP_yycheck[yyn] == YYERRCODE)
			{
				goto yypush_lex;
			}
			if (nTop <= 0)
			{
				return 1;
			}
			--nTop;
			StackMove(-1);
		}
	}
	else
	{
		// 回復の直後はトークンを捨てる-------------------------------------------------------------
		if (m_nChar == 0)
		{
			return 1;
		}
		m_nChar = -1;
		goto yyloop;
	}
yyreduce:
	// 還元。規則の処理をして、右辺の分をスタックから除く===========================================
	yym			= gszFP_yylen[yyn];
	m_symVal	= m_psymVS[nTop + 1 - yym];
	StackPop(1 - yym);
	Operate(yyn, m_psymVS.GetData() + nTop);
	nTop -= yym;
	StackMove(-yym);
	yym		= gszFP_yylhs[yyn];
	yystate	= m_psSS[nTop];
	// 開始記号まで還元したときは、入力の終わりなら受理---------------------------------------------
	if (yystate == 0 && yym == 0)
	{
		yystate = YYFINAL;
		++nTop;
		m_psSS[nTop]	= YYFINAL;
		m_psymVS[nTop]	= m_symVal;
		StackPush();
		if (m_nChar < 0)
		{
			if ((m_nChar = Lex()) < 0)
			{
				m_nChar = 0;
			}
		}
		if (m_nChar == 0)
		{
			return 0;
		}
		goto yyloop;
	}
	// 左辺の非終端記号による遷移先-----------------------------------------------------------------
	yyn = gszFP_yygindex[yym];
	if (yyn != 0
		&& ((yyn += yystate), (static_cast<unsigned>(yyn) <= static_cast<unsigned>(YYTABLESIZE)))
		&& gszFP_yycheck[yyn] == yystate)
	{
		yystate = gszFP_yytable[yyn];
	}
	else
	{
		yystate = gszFP_yydgoto[yym];
	}
	goto yypush;
yyoverflow:
	// スタックのあふれ=============================================================================
	DispError();
	return 1;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFuncParser::Operate
// [機能]	還元する規則ごとの計算
// [引数]	yyn		: 規則の番号
//			yyvsp	: 値のスタックの先頭。右辺の最後が yyvsp[0]
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsFuncParser::Operate(int yyn, HsFP_Symbol* yyvsp)
{
	switch (yyn)
	{
	// 式の値
	case 1:		m_dValue = yyvsp[-1].dValue;										break;
	// 比較。結果は 1 か 0
	case 2:		m_symVal.dValue = (HsVcLt(yyvsp[-2].dValue, yyvsp[0].dValue) ? 1 : 0);	break;
	case 3:		m_symVal.dValue = ((yyvsp[-2].dValue > yyvsp[0].dValue) ? 1 : 0);	break;
	case 4:		m_symVal.dValue = ((yyvsp[-2].dValue >= yyvsp[0].dValue) ? 1 : 0);	break;
	case 5:		m_symVal.dValue = (HsVcLe(yyvsp[-2].dValue, yyvsp[0].dValue) ? 1 : 0);	break;
	case 6:		m_symVal.dValue = (HsVcEq(yyvsp[-2].dValue, yyvsp[0].dValue) ? 1 : 0);	break;
	case 7:		m_symVal.dValue = (HsVcNe(yyvsp[-2].dValue, yyvsp[0].dValue) ? 1 : 0);	break;
	// 四則、剰余、べき乗
	case 8:		m_symVal.dValue = yyvsp[-2].dValue + yyvsp[0].dValue;				break;
	case 9:		m_symVal.dValue = yyvsp[-2].dValue - yyvsp[0].dValue;				break;
	case 10:	m_symVal.dValue = HsFmod(yyvsp[-2].dValue, yyvsp[0].dValue);		break;
	case 11:	m_symVal.dValue = yyvsp[-2].dValue * yyvsp[0].dValue;				break;
	case 12:	m_symVal.dValue = yyvsp[-2].dValue / yyvsp[0].dValue;				break;
	case 13:	m_symVal.dValue = HsPow(yyvsp[-2].dValue, yyvsp[0].dValue);		break;
	// 符号の反転、かっこ
	case 14:	m_symVal.dValue = -yyvsp[0].dValue;									break;
	case 15:	m_symVal.dValue = yyvsp[-1].dValue;									break;
	case 16:	m_symVal.dValue = yyvsp[0].dValue;									break;
	// 変数の参照
	case 17:
		{
			const HsFP_Symbol*	sym	= GetSymbol(yyvsp[0].szName);
			if (sym)
			{
				m_symVal.dValue = sym->dValue;
			}
			else
			{
				m_nCheck = VARIABLE_NOT_FOUND;		// 値は直前の数値が残る(旧版と同じ)
			}
		}
		break;
	case 18:	m_symVal.dValue = yyvsp[0].dValue;									break;
	// 代入。変数がなければ作る
	case 19:
		{
			HsFP_Symbol*	sym	= GetSymbol(yyvsp[-2].szName);
			if (!sym)
			{
				sym = NewSymbol(yyvsp[-2].szName);
			}
			if (sym)
			{
				sym->dValue		= yyvsp[0].dValue;
				m_symVal.dValue	= m_dValue = yyvsp[0].dValue;
			}
			else
			{
				m_nCheck = VARIABLE_BUFFER_FULL;
			}
		}
		break;
	// 関数の呼び出し(引数あり、なし)
	case 20:	m_symVal.dValue = CalcFunction(yyvsp[-3].szName);					break;
	case 21:
		ClearArgument();
		AddArgument(0.0);
		m_symVal.dValue = CalcFunction(yyvsp[0].szName);
		break;
	// 関数の引数の1つ目
	case 22:
		ClearArgument();
		AddArgument(yyvsp[0].dValue);
		break;
	// 2つ目からの引数
	case 23:
		AddArgument(yyvsp[0].dValue);
		break;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFuncParser::Lex
// [機能]	字句解析。lex の生成物と同じ手順で、次のトークンを返す
// [引数]	なし
// [戻値]	トークン。1文字の記号は文字コード、0 は入力の終わり
// [備考]	名前と数値の内容は m_symLVal に入れる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CHsFuncParser::Lex()
{
	int		yy_current_state;
	char*	yy_cp;
	char*	yy_bp;
	int		yy_act;

	// 初期化=======================================================================================
	if (m_nInitFlag)
	{
		m_nInitFlag = 0;
		if (!m_nStartState)
		{
			m_nStartState = 1;
		}
		if (m_abScan.GetSize() < 1)
		{
			CreateBuffer();
		}
		LoadBufferState();
	}

	// 1語ずつの解析================================================================================
	for (;;)
	{
		yy_cp	= m_pszCBuf;
		*yy_cp	= m_cHoldChar;
		yy_bp	= yy_cp;
		yy_current_state = m_nStartState;
yy_match:
		// 状態を進める-----------------------------------------------------------------------------
		do
		{
			const unsigned char	yy_c	= CharClass(*yy_cp);
			if (gszFP_yy_accept[yy_current_state])
			{
				m_nLastAcceptingState	= yy_current_state;
				m_pszLastAcceptingCpos	= yy_cp;
			}
			yy_current_state = NextState(yy_current_state, yy_c);
			++yy_cp;
		} while (gszFP_yy_base[yy_current_state] != 30);
yy_find_action:
		// 一致した規則。受理しない状態なら、最後の受理状態まで戻る---------------------------------
		yy_act = gszFP_yy_accept[yy_current_state];
		if (yy_act == 0)
		{
			yy_cp				= m_pszLastAcceptingCpos;
			yy_current_state	= m_nLastAcceptingState;
			yy_act				= gszFP_yy_accept[yy_current_state];
		}
		m_pszText	= yy_bp;
		m_cHoldChar	= *yy_cp;
		*yy_cp		= '\0';
		m_pszCBuf	= yy_cp;
		// 規則ごとの処理---------------------------------------------------------------------------
		switch (yy_act)
		{
		case 1:					// 空白
		case 10:				// どの規則にも当たらない文字は捨てる(旧版は標準出力へ書いた)
			break;
		case 2:
		case 9:
			return m_pszText[0];		// ASCII以外は負になり、入力の終わりと扱われる
		case 3:		return GE;
		case 4:		return LE;
		case 5:		return EQ;
		case 6:		return NE;
		case 7:
			m_symLVal.dValue = std::atof(m_pszText);
			return NUMBER;
		case 8:
			std::strncpy(m_symLVal.szName, m_pszText, HsFP_SYMBOL_LENGTH - 1);
			m_symLVal.szName[HsFP_SYMBOL_LENGTH - 1] = '\0';
			return NAME;
		// バッファの終わりに達した
		case YY_END_OF_BUFFER:
			{
				const int	nMatched	= static_cast<int>(yy_cp - m_pszText) - 1;
				*yy_cp = m_cHoldChar;
				if (m_nBufferStatus == YY_BUFFER_NEW)
				{
					m_nReadNumBuf	= 0;
					m_nBufferStatus	= YY_BUFFER_NORMAL;
				}
				if (m_pszCBuf <= m_abScan.GetData() + m_nReadNumBuf)
				{
					//	データ中の NUL
					m_pszCBuf			= m_pszText + nMatched;
					yy_current_state	= GetPreviousState();
					const int	yy_next_state	= TryNullTrans(yy_current_state);
					yy_bp = m_pszText;
					if (yy_next_state)
					{
						yy_cp = ++m_pszCBuf;
						yy_current_state = yy_next_state;
						goto yy_match;
					}
					yy_cp = m_pszCBuf;
					goto yy_find_action;
				}
				// 続きを読み込む-------------------------------------------------------------------
				switch (GetNextBuffer())
				{
				case EOB_ACT_END_OF_FILE:
					Wrap();
					m_pszCBuf = m_pszText;
					return 0;
				case EOB_ACT_CONTINUE_SCAN:
					m_pszCBuf			= m_pszText + nMatched;
					yy_current_state	= GetPreviousState();
					yy_cp				= m_pszCBuf;
					yy_bp				= m_pszText;
					goto yy_match;
				case EOB_ACT_LAST_MATCH:
					m_pszCBuf			= m_abScan.GetData() + m_nReadNumBuf;
					yy_current_state	= GetPreviousState();
					yy_cp				= m_pszCBuf;
					yy_bp				= m_pszText;
					goto yy_find_action;
				}
			}
			break;
		default:				// 表の上では起こらない。無限ループにしない
			return 0;
		}
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFuncParser::GetNextBuffer
// [機能]	読みかけの語を先頭に移して、続きをバッファに読み込む
// [引数]	なし
// [戻値]	EOB_ACT_CONTINUE_SCAN、EOB_ACT_END_OF_FILE、EOB_ACT_LAST_MATCH のいずれか
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CHsFuncParser::GetNextBuffer()
{
	char*		dest	= m_abScan.GetData();
	const char*	source	= m_pszText;

	// 読みかけの語を先頭へ移す=====================================================================
	int	number_to_move	= static_cast<int>(m_pszCBuf - m_pszText) - 1;
	if (number_to_move < 0)
	{
		number_to_move = 0;
	}
	for (int i = 0; i < number_to_move; ++i)
	{
		*(dest++) = *(source++);
	}
	// 続きを読み込む===============================================================================
	if (m_nBufferStatus == YY_BUFFER_EOF_PENDING)
	{
		m_nReadNumBuf = 0;
	}
	else
	{
		int	num_to_read	= m_nBufferSize - number_to_move - 1;
		while (num_to_read <= 0)		// 長い語。旧版は拡張後に古い領域を指すことがあった
		{
			m_nBufferSize *= 2;
			Require(m_abScan, m_nBufferSize + 2);
			num_to_read = m_nBufferSize - number_to_move - 1;
		}
		if (num_to_read > YY_READ_BUF_SIZE)
		{
			num_to_read = YY_READ_BUF_SIZE;
		}
		m_nReadNumBuf = Input(m_abScan.GetData() + number_to_move, num_to_read);
	}
	// 結果の判定と終端=============================================================================
	int	ret_val	= EOB_ACT_CONTINUE_SCAN;
	if (m_nReadNumBuf == 0)
	{
		if (number_to_move == 0)
		{
			ret_val = EOB_ACT_END_OF_FILE;
			ReStart();
		}
		else
		{
			ret_val = EOB_ACT_LAST_MATCH;
			m_nBufferStatus = YY_BUFFER_EOF_PENDING;
		}
	}
	m_nReadNumBuf += number_to_move;
	m_abScan[m_nReadNumBuf]		= '\0';
	m_abScan[m_nReadNumBuf + 1]	= '\0';
	m_pszText = m_abScan.GetData();
	return ret_val;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFuncParser::GetPreviousState
// [機能]	読みかけの語を最初から調べ直して、今の状態を求める
// [引数]	なし
// [戻値]	状態
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CHsFuncParser::GetPreviousState()
{
	int	yy_current_state	= m_nStartState;
	for (char* yy_cp = m_pszText; yy_cp < m_pszCBuf; ++yy_cp)
	{
		const unsigned char	yy_c	= *yy_cp ? CharClass(*yy_cp) : 1;
		if (gszFP_yy_accept[yy_current_state])
		{
			m_nLastAcceptingState	= yy_current_state;
			m_pszLastAcceptingCpos	= yy_cp;
		}
		yy_current_state = NextState(yy_current_state, yy_c);
	}
	return yy_current_state;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFuncParser::TryNullTrans
// [機能]	データの中の NUL 文字による遷移を調べる
// [引数]	yy_current_state	: 今の状態
// [戻値]	次の状態。遷移できなければ 0
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CHsFuncParser::TryNullTrans(int yy_current_state)
{
	if (gszFP_yy_accept[yy_current_state])
	{
		m_nLastAcceptingState	= yy_current_state;
		m_pszLastAcceptingCpos	= m_pszCBuf;
	}
	yy_current_state = NextState(yy_current_state, 1);
	return yy_current_state == 25 ? 0 : yy_current_state;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFuncParser::ReStart
// [機能]	字句解析のバッファを先頭から読み直す
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsFuncParser::ReStart()
{
	if (m_abScan.GetSize() < 1)
	{
		CreateBuffer();
	}
	LoadBufferState();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFuncParser::LoadBufferState
// [機能]	バッファの先頭から読み直す位置を設定する
// [引数]	なし
// [戻値]	なし
// [備考]	内容は消さないので、構文エラーの後は前の式の残りから読む(旧版と同じ)
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsFuncParser::LoadBufferState()
{
	m_nReadNumBuf	= 0;
	m_pszText		= m_pszCBuf = m_abScan.GetData();
	m_cHoldChar		= *m_pszCBuf;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFuncParser::CreateBuffer
// [機能]	字句解析のバッファを確保して空にする
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsFuncParser::CreateBuffer()
{
	m_nBufferSize = YY_BUF_SIZE;
	Require(m_abScan, m_nBufferSize + 2);
	FlushBuffer();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFuncParser::FlushBuffer
// [機能]	字句解析のバッファを空にする
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsFuncParser::FlushBuffer()
{
	m_abScan[0]		= '\0';
	m_abScan[1]		= '\0';
	m_nBufferStatus	= YY_BUFFER_NEW;
	LoadBufferState();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFuncParser::Input
// [機能]	入力の式の続きを写す
// [引数]	buf			: 写し先
//			max_size	: 写す最大の文字数
// [戻値]	写した文字数
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CHsFuncParser::Input(char* buf, int max_size)
{
	int	n	= max_size;
	if (n > m_nInputLimit - m_nInputPtr)
	{
		n = m_nInputLimit - m_nInputPtr;
	}
	if (n > 0)
	{
		std::memcpy(buf, m_szInputBuffer.GetData() + m_nInputPtr, static_cast<size_t>(n));
		m_nInputPtr += n;
	}
	return n;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFuncParser::Wrap
// [機能]	入力の終わりの処理。次の Lex で初期化する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsFuncParser::Wrap()
{
	std::memset(&m_symLVal, 0, sizeof(m_symLVal));
	m_nInitFlag		= 1;
	m_nStartState	= 1;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFuncParser::CheckUseVariable
// [機能]	式の中で変数名が使われているかを調べる(簡易な判定)
// [引数]	pszFunc	: 式
//			pszVar	: 変数名
// [戻値]	true:使われている
// [備考]	名前の後ろが式の終わりか区切りの文字なら一致とする。名前の前は調べない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsFuncParser::CheckUseVariable(const char* pszFunc, const char* pszVar)
{
	const char*	pszSep	= " +-*/=><!^),%";		// '!' は "!=" のため。旧版にはない
	const size_t	nLenFunc	= std::strlen(pszFunc);
	const size_t	nLen		= std::strlen(pszVar);
	for (size_t nStart = 0; nStart <= nLenFunc; ++nStart)
	{
		const char*	p	= std::strstr(pszFunc + nStart, pszVar);
		if (!p)
		{
			break;
		}
		nStart = static_cast<size_t>(p - pszFunc);
		if (nLenFunc == nStart + nLen)
		{
			return true;
		}
		const char	sNext	= pszFunc[nStart + nLen];
		if (sNext != '\0' && std::strchr(pszSep, sNext))
		{
			return true;
		}
	}
	return false;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFuncParser::CheckUseVariable
// [機能]	変数ごとに、式の中での使われ方を調べる
// [引数]	straFunc	: 式の一覧
//			straVar		: 変数名の一覧
//			ucaFlag		: 結果。変数ごとに 1:そのもの 2:.MIN 4:.MAX 8:.AVG 16:.SUM
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsFuncParser::CheckUseVariable(const CHsStringArray& straFunc, const CHsStringArray& straVar, CHsByteArray& ucaFlag)
{
	static const char* const	SUFFIX[5]	= { "", ".MIN", ".MAX", ".AVG", ".SUM" };
	Require(ucaFlag, straVar.GetSize());
	ucaFlag.ZeroInit();
	for (int k = 0; k < 5; ++k)
	{
		for (int64_t i = 0; i < straVar.GetSize(); ++i)
		{
			const CHsString	strV	= straVar[i] + SUFFIX[k];
			for (int64_t j = 0; j < straFunc.GetSize(); ++j)
			{
				if (CheckUseVariable(straFunc[j], strV))
				{
					ucaFlag[i] = static_cast<uint8_t>(ucaFlag[i] | (1 << k));
					break;
				}
			}
		}
	}
}
