#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsFuncParserEx.h
//	目的		:	数式の高速実行(旧 CHsFuncParserEx)。
//					式を1回だけ解析して命令列に記録し、ステップごとに再生する
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include "lib/HsFuncParser/HsFuncParser.h"
#include "lib/HsMeas/HsDataMF.h"

//	Step>1 のときの読み書き
using FuncFPGetData = bool (*)(int nDtIdx, int nIdx, int nType, int64_t nPos, double* pdVal, void* pParam);
using FuncFPSetData = void (*)(int nDtIdx, int nIdx, int64_t nPos, double dVal, void* pParam);

//---------------------------------------------------------------------------------------------------------------------
//	目的:	命令列の1命令
//---------------------------------------------------------------------------------------------------------------------
struct HsFP_Sequence
{
	int				nJOB		= -1;		// 命令の番号(-1 は記録しない)
	int				nDtIdx		= 0;		// データの番号
	int				nIdx		= 0;		// チャンネル番号、またはスタック位置
	int				nType		= 0;		// 0:そのもの 1:MIN 2:MAX 3:AVG 4:SUM
	double			dVal		= 0.0;		// 定数の値
	HsFPCustFunc	pFunc		= nullptr;	// 呼び出す組込み関数
	HsFP_Symbol*	pSym		= nullptr;	// 読み書きする変数
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsFuncParserSeqクラスの宣言、命令列とその実行
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsFuncParserSeq
{
public:
	CHsFuncParserSeq() = default;

	// 組込み関数の引数
	void		ClearArgument();
	void		AddArgument(double dValue);
	// 1ステップ分の命令を実行する
	bool		CalcFast(int64_t nPos, CHsFuncParser* pFP);
	// 命令列と実行の準備を解放する
	void		Free();
	//	命令列が、ステップの順番に依存しないと言えるか。true なら、書き込むチャンネル番号を anWrite に足す。
	//	nMaxCh は、Step>1 の読み出しが読めるチャンネル数。行への対応と接点は呼び出し側で調べる
	bool		IsStepIndependent(int nMaxCh, CHsIntArray& anWrite) const;
	//	データに書くチャンネル番号を anCh に足す。確保の失敗は false
	bool		GetWriteChannels(CHsIntArray& anCh) const;
	//	データから読むチャンネル番号を anCh に足す。確保の失敗は false
	bool		GetReadChannels(CHsIntArray& anCh) const;
	//	別のスレッドで使う写しを作る。変数は aSymbol に写して、写しの命令はそれを指す。
	//	aSymbol は写しを使う間、大きさを変えないこと。確保の失敗は false
	bool		CopyForThread(CHsFuncParserSeq& dst, CHsArray<HsFP_Symbol>& aSymbol) const;

	CHsArray<HsFP_Sequence>		m_aSEQ;						// 命令列
	HsFP_Argument				m_Args			= {};		// 呼び出し中の関数の引数
	CHsArray<CHsDataMF*>		m_paReadDT;					// 読み出すデータ
	CHsArray<CHsDataMF*>		m_paWriteDT;				// 書き込むデータ
	CHsDoubleArray				m_daStack;					// 計算用の値のスタック
	FuncFPGetData				m_pGetData		= nullptr;	// Step>1 のときの読み出し(nullptr なら直接読む)
	void*						m_pGetDataParam	= nullptr;	// m_pGetData に渡す値
	FuncFPSetData				m_pSetData		= nullptr;	// Step>1 のときの書き込み(nullptr なら直接書く)
	void*						m_pSetDataParam	= nullptr;	// m_pSetData に渡す値

private:
	double		m_dCur	= 0.0;	// 直前の命令の結果
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsFuncParserExクラスの宣言、式の解析を命令列に記録して高速に実行する
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsFuncParserEx : public CHsFuncParser
{
public:
	CHsFuncParserEx() = default;

	// 式を解析する。m_nMode が 1 なら式も保存する
	int			Calculate(const char* exp, double* v) override;
	void		InitFastCalc();									// 変数と命令列を初期化する
	//	式を解析して命令列を作る。毎ステップの式はここで1回実行される。失敗は GetErrorFormula に式が入る
	bool		InitFastCalc(const CHsStringArray& straFormula);
	// 命令列を1ステップ分実行する。準備できていなければ false
	bool		CalcFast(int64_t nPos);
	// 読み書きするデータを追加する
	void		AddInputData(CHsDataMF* pData);
	void		AddOutputData(CHsDataMF* pData);

	// 式の誤りの番号と、誤りのあった式
	int			GetError() const						{ return m_nCheck;				}
	const CHsString&	GetErrorFormula() const			{ return m_strErrorFormula;		}

	int					m_nMode	= 1;		// 0:そのまま計算 1,2:命令列に記録する
	CHsFuncParserSeq	m_SEQ;				// 命令列
	CHsStringArray		m_straFormula;		// 毎ステップの式

protected:
	// 構文解析の処理の差し替え。命令の記録のため
	void		Operate(int yyn, HsFP_Symbol* yyvsp) override;
	int			CreateStack(int size) override;
	int			Grow() override;
	void		StackPos(int nPos) override;
	void		StackMove(int nPos) override;
	void		StackPop(int nPos) override;
	void		StackPush() override;

private:
	// 命令列の作成
	bool		SetupFastCalc();
	void		Operate1(int yyn, HsFP_Symbol* yyvsp);
	void		AddJob(int nJOB, int nIdx);
	bool		DefineSymbol(const CHsString& strName, HsFP_Symbol*& pSym);

	CHsString	m_strErrorFormula;		// 誤りのあった式
	bool		m_bReady	= false;	// 命令列の準備ができているか
};
