#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsFormulaAnal.h
//	目的		:	計算式の定義(.fcf)の読み書きと、計測データへの適用(旧 CHsFormulaAnal)
//					メソッド名のつづりは旧版のまま
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include "lib/HsMeas/HsDataMF.h"
#include "lib/HsMeas/HsFuncParserEx.h"
#include "lib/HsMeas/HsScaleData.h"
#include "lib/HsMisc/HsProgress.h"
#include "lib/base/HsString.h"
#include "lib/base/HsStringArray.h"

//---------------------------------------------------------------------------------------------------------------------
//	目的:	式の計算の結果
//---------------------------------------------------------------------------------------------------------------------
enum class EHsCalcResult
{
	Ok,					// 成功
	NoData,				// チャンネルがない
	BadStep,			// Step が 0
	PreFormulaError,	// 事前式の誤り。出力のチャンネルは追加されたまま(旧版と同じ)
	FormulaError,		// 毎ステップ式の誤り。同上
	NoMemory,			// データは変わらない
	Canceled,			// データは変わらない
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsFormulaAnalクラスの宣言、計算式の定義(.fcf)の読み書きと、計測データへの適用
// [備考]	メソッド名のつづりは旧版のまま
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsFormulaAnal
{
public:
	//	式の本文。1行が1つの式。文字列はUTF-8
	void		SetPreFormaula(const char* pszFormula)			{ SetFormaula(m_straPreFormula, pszFormula);	}
	void		SetFormaula(const char* pszFormula)				{ SetFormaula(m_straFormula, pszFormula);		}
	void		GetPreFormaula(CHsString& strTxt) const			{ GetText(m_straPreFormula, strTxt);			}
	void		GetFormaula(CHsString& strTxt) const			{ GetText(m_straFormula, strTxt);				}
	int			GetPreFomulaCount() const		{ return static_cast<int>(m_straPreFormula.GetSize());	}
	int			GeteFomulaCount() const			{ return static_cast<int>(m_straFormula.GetSize());		}
	const char*	GetPreFormula(int nIdx) const	{ return m_straPreFormula[nIdx];						}
	const char*	GetFormula(int nIdx) const		{ return m_straFormula[nIdx];							}
	//	コメントと前後の空白を除いた、空でない行
	static void	RemoveComment(const CHsStringArray& straSrc, CHsStringArray& straDst);

	//	出力チャンネル。旧版で長さの上限(Shift_JISで TAG 31, 名称 63, 単位 15 byte)を超える文字列は空になる
	void		ClearOutput()							{ m_aOutSC.RemoveAll();								}
	bool		AddOutput(const char* pszTag, const char* pszName, const char* pszUnit, double dZero, double dFull, int nDigit);
	int			GetOutputCount() const					{ return static_cast<int>(m_aOutSC.GetSize());		}
	const CHsScaleData&	GetOutput(int nIdx) const		{ return m_aOutSC[nIdx];							}

	uint32_t	GetStep() const							{ return m_dwStep;									}
	void		SetStep(uint32_t dwStep)				{ m_dwStep = dwStep;								}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CHsFormulaAnal::CopySettings
	// [機能]	式、出力、Step を写す。StoreData の内容は写さない(設定の画面の作業用)
	// [引数]	src	: 写す元
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void		CopySettings(const CHsFormulaAnal& src)
	{
		m_aOutSC		= src.m_aOutSC;
		m_straPreFormula = src.m_straPreFormula;
		m_straFormula	= src.m_straFormula;
		m_dwStep		= src.m_dwStep;
	}
	//	nNo が 0 以上なら [Pre FormulaN] [FormulaN]。式が1行もなければ false
	bool		Load(const char* pszUtf8Path, int nNo = -1);
	//	失敗したら元のファイルは変わらない
	bool		Save(const char* pszUtf8Path, int nNo = -1) const;
	bool		IsValid() const							{ return !m_straFormula.IsEmpty();					}

	//	計算のスレッド数。0 は自動。結果はスレッド数によらない
	void		SetThreads(int nThreads)					{ m_nThreads = nThreads;							}
	//	直前の計算で、ステップを分けたスレッド数。順に計算したら 1
	int			GetUsedThreads() const						{ return m_nUsedThreads;							}

	//	nStart 以上 nEnd 未満のステップを計算し、結果を data のチャンネルにする
	EHsCalcResult	CalcSingleData(CHsDataMF& data, int64_t nStart, int64_t nEnd, IHsProgress* pProgress = nullptr);
	//	式の誤りの番号(CHsFuncParser の値)と、その説明
	int			GetError() const						{ return m_nError;			}
	const CHsString&	GetErrorText() const			{ return m_strError;		}

private:
	// 本文を行に分けて、前後の空白を除いて格納する
	static void		SetFormaula(CHsStringArray& straFormula, const char* pszFormula);
	// 行をつないで本文にする
	static void		GetText(const CHsStringArray& straFormula, CHsString& strTxt);
	// 作業用のデータに対する事前計算とステップごとの計算。nGroup が 0 以上なら、そのグループの行で計算する
	EHsCalcResult	Calc(CHsDataMF& work, int64_t nStart, int64_t nEnd, int nGroup, IHsProgress* pProgress);
	//	グループのあるデータ data で、式を計算するグループを選ぶ。共通の時間軸で計算するときは -1。
	//	table は data に出力のチャンネルを加えた、式を調べるための表。anWrite に式で書くチャンネルを返す
	int				SelectGroup(const CHsDataMF& data, CHsDataMF& table, CHsIntArray& anWrite) const;
	//	順番に依存しない式なら、先頭から nCount ステップを複数のスレッドで計算して、nDone に数を入れる。
	//	依存するときは何もしない(nDone は 0)。nMaxCh は命令列が読めるチャンネル数。
	//	target は書き込む先のデータ。anColumn が空でなければ、書く先は aRows[anView[チャンネル]] の anColumn 番
	EHsCalcResult	CalcParallel(const CHsDataMF& target, const CHsIntArray& anColumn, const CHsIntArray& anView,
						const CHsDataMF* aRows, int nMaxCh, int64_t nStart, int64_t nCount, int64_t nTotal, IHsProgress* pProgress, int64_t& nDone);
	// 式の誤りの番号と説明を記録して、eResult を返す
	EHsCalcResult	SetError(EHsCalcResult eResult, const char* pszFormula);

	CHsScaleDataArray	m_aOutSC;			// 出力チャンネルの定義
	CHsStringArray		m_straPreFormula;	// 事前式の行
	CHsStringArray		m_straFormula;		// 毎ステップ式の行
	CHsFuncParserEx		m_FP;				// StoreData の内容は計算をまたいで残る
	uint32_t			m_dwStep	= 1;	// 何ステップごとに計算するか
	int					m_nError	= 0;	// 式の誤りの番号
	CHsString			m_strError;			// 式の誤りの説明と、その式
	int					m_nThreads		= 0;	// 計算のスレッド数。0 は自動
	int					m_nUsedThreads	= 1;	// 直前の計算でステップを分けたスレッド数
};
