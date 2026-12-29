#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsFuncParser.h
//	目的		:	数式の解析と実行(旧 CHsFuncParser)。式はUTF-8。計算結果は旧版と同じ
//					画面は出さない。結果はエラー番号で返す
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include "lib/base/HsArray.h"
#include "lib/base/HsString.h"
#include "lib/base/HsStringArray.h"

inline constexpr int	HsFP_SYMBOL_LENGTH	= 64;			// シンボル長+1 (変数名、関数名)
inline constexpr int	HsFP_MAX_ARGUMENT	= 256;			// 関数の引数の最大個数
inline constexpr int	HsFP_MAX_SYMBOL		= 8192;			// 変数の最大数
inline constexpr int	HsFP_MAX_STORE		= 100;			// StoreData の格納先の数

class CHsFuncParser;

//---------------------------------------------------------------------------------------------------------------------
//	目的:	組込み関数に渡す引数
//---------------------------------------------------------------------------------------------------------------------
struct HsFP_Argument
{
	int		nCount;						// 引数の個数
	double	dValue[HsFP_MAX_ARGUMENT];	// 引数の値
};

// 組込み関数の型
using HsFPCustFunc = double (*)(CHsFuncParser*, HsFP_Argument*);

//---------------------------------------------------------------------------------------------------------------------
//	目的:	組込み関数の表の1行
//---------------------------------------------------------------------------------------------------------------------
struct HsFP_FuncTable
{
	const char*		pszName;	// 式の中で使う関数名
	HsFPCustFunc	fptr;		// 関数の実体
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	変数(字句解析と構文解析の値にも使う)
//---------------------------------------------------------------------------------------------------------------------
struct HsFP_Symbol
{
	char	szName[HsFP_SYMBOL_LENGTH];	// 名前。空文字列は未使用
	double	dValue;						// 値
};

// 組込み関数の表。最後は fptr が nullptr
const HsFP_FuncTable*	HsFPStandardFunctions();
//	同じ引数なら必ず同じ値を返し、状態を持たず、何も書き換えない組込み関数か。
//	UseDeg、UseRad で決まる角度の単位は読むだけなので含む
bool	HsFPIsPureFunction(HsFPCustFunc pFunc);

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsFuncParserクラスの宣言、数式の解析と実行
// [備考]	構文解析は yacc、字句解析は lex の生成物と同じ手順で動く
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsFuncParser
{
public:
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	式のチェックの結果(エラー番号)
	//-----------------------------------------------------------------------------------------------------------------
	enum
	{	// 式のチェック結果
		STATEMENT_OK			= 0,	// 正常
		SYNTAX_ERROR			= 1,	// 構文エラー
		VARIABLE_NOT_FOUND		= 2,	// 未定義の変数
		VARIABLE_BUFFER_FULL	= 3,	// 変数の表が満杯
		DEVIDE_BY_ZERO			= 4,	// 0 で割った
		FUNCTION_NOT_FOUND		= 5		// 未定義の関数
	};

	// 生成と破棄
	CHsFuncParser();
	virtual ~CHsFuncParser();
	CHsFuncParser(const CHsFuncParser&) = delete;		// 命令列が自分の変数表を指すので複写しない
	CHsFuncParser& operator=(const CHsFuncParser&) = delete;

	// 変数、関数の表、角度の単位を初期状態にする。StoreData の内容は残る(旧版の大域変数と同じ)
	void			ClearAll();
	void			Initialize();
	// 戻値はエラー番号。*v は最後に代入した値(または式の値)
	virtual int		Calculate(const char* exp, double* v);
	// 変数の全消去
	void			ClearVariable();
	// 直前の式が正常か
	bool			IsValid() const						{ return m_nCheck == STATEMENT_OK;					}
	// 組込み関数の追加と参照
	void			AddFunction(const HsFP_FuncTable* pFunc, int nNum);
	int				GetFunctionCount() const			{ return static_cast<int>(m_tblFunc.GetSize());		}
	const char*		GetFunction(int n) const			{ return m_tblFunc[n].pszName;						}
	HsFP_Symbol*	GetSymbol(const char* pszName);		// なければ nullptr
	CHsDoubleArray&	GetStore(int nIndex)				{ return m_aStore[nIndex];							}	// 0 ～ HsFP_MAX_STORE-1

	// エラー番号の説明(UTF-8)
	static CHsString	GetErrorText(int nError);

	// 式の中で変数名が使われているかを調べる(旧版と同じ簡易な判定)
	static bool		CheckUseVariable(const char* pszFunc, const char* pszVar);
	// ucaFlag は変数ごとに 1:そのもの 2:.MIN 4:.MAX 8:.AVG 16:.SUM
	static void		CheckUseVariable(const CHsStringArray& straFunc, const CHsStringArray& straVar, CHsByteArray& ucaFlag);

	bool			m_bDeg	= true;			// 三角関数の引数に度を使う

protected:
	// 変数の追加、関数の引数の作成と呼び出し
	HsFP_Symbol*	NewSymbol(const char* pszName);		// 満杯なら nullptr
	void			ClearArgument();
	void			AddArgument(double dValue);
	double			CalcFunction(const char* pszName);
	HsFPCustFunc	FindFunc(const char* pszName) const;
	// 還元した規則 yyn の処理
	virtual void	Operate(int yyn, HsFP_Symbol* yyvsp);

	// 構文解析のスタックの確保、拡張、解放
	virtual int		CreateStack(int size);
	virtual int		Grow();
	void			DeleteStack();

	// 解析の過程の通知(高速実行の命令列に記録する)
	virtual void	StackPos(int /*nPos*/)		{}
	virtual void	StackMove(int /*nPos*/)		{}
	virtual void	StackPop(int /*nPos*/)		{}
	virtual void	StackPush()					{}

	CHsArray<HsFP_Symbol>		m_SymbolTable;				// 変数の表
	HsFP_Argument				m_Args		= {};			// 呼び出し中の関数の引数
	double						m_dValue	= 0.0;			// 最後に代入した値(または式の値)
	int							m_nCheck	= STATEMENT_OK;	// エラー番号
	HsFP_Symbol					m_symVal	= {};			// 還元中の値
	HsFP_Symbol					m_symLVal	= {};			// 字句解析が返すトークンの値
	int							m_nStackSize	= 0;		// 構文解析のスタックの大きさ

private:
	// 構文解析
	int				Parse();
	// 構文エラーの記録
	void			DispError();
	//	字句解析(lex の生成物と同じ動作。構文エラーの後に入力が残ることも含む)
	int				Lex();
	void			ReStart();
	void			LoadBufferState();
	void			CreateBuffer();
	void			FlushBuffer();
	int				GetNextBuffer();
	int				Input(char* buf, int max_size);
	void			Wrap();
	int				GetPreviousState();
	int				TryNullTrans(int current_state);

	CHsArray<int16_t>			m_psSS;		// 状態のスタック
	CHsArray<HsFP_Symbol>		m_psymVS;	// 値のスタック
	CHsArray<HsFP_FuncTable>	m_tblFunc;	// 組込み関数の表
	CHsArray<CHsDoubleArray>	m_aStore;	// StoreData の格納先

	CHsArray<char>	m_szInputBuffer;				// 解析する式
	int				m_nInputPtr		= 0;			// 次に読む位置
	int				m_nInputLimit	= 0;			// 式の長さ [byte]
	int				m_nChar			= 0;			// 先読みのトークン(-1 は未読、0 は入力の終わり)

	CHsArray<char>	m_abScan;						// 字句解析のバッファ
	int				m_nBufferSize	= 0;				// バッファの大きさ(末尾の2文字を除く)
	int				m_nBufferStatus	= 0;				// バッファの状態(YY_BUFFER_～)
	int				m_nReadNumBuf	= 0;				// バッファの中の文字数
	char*			m_pszText		= nullptr;			// 直前に切り出した語
	char*			m_pszCBuf		= nullptr;			// 次に調べる文字
	char			m_cHoldChar		= 0;				// 語の末尾を '\0' にする前の文字
	int				m_nInitFlag		= 1;				// 1 なら次の Lex で初期化する
	int				m_nStartState	= 0;				// 字句解析の開始状態
	int				m_nLastAcceptingState	= 0;		// 最後に通った受理状態
	char*			m_pszLastAcceptingCpos	= nullptr;	// 最後に通った受理状態の位置
};
