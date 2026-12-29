#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsIntegralData.h
//	目的		:	区間解析の条件(.mcc)と、積算の定義(.idc)
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include "lib/base/HsArray.h"
#include "lib/base/HsString.h"
#include "lib/base/HsStringArray.h"

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsCalcRangeInfoクラスの宣言、区間解析の条件(.mcc と、.idc の [Range Setting] [Multi Part Setting])
// [備考]	[0] は全体、[1]～ は区分。ファイルの値(m_daXxx)を SetPos でデータ番号(m_naXxx)にする
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsCalcRangeInfo
{
public:
	CHsCalcRangeInfo()											{ Init();		}
	// 条件を初期状態にする
	void		Init();
	//	bMulti は .mcc (区分だけを使う。全体の長さは読まない)。false のときは全体の長さがないと失敗
	bool		Load(const char* pszUtf8Path, bool bMulti);
	// .mcc か .idc のファイルに保存する
	bool		Save(const char* pszUtf8Path) const;
	//	Save の中身。.idc の保存にも使う
	void		Write(class CHsProfile& profile) const;
	// ファイルの値をデータ番号にする。fSmpRate は周波数 [Hz]
	void		SetPos(float fSmpRate);
	bool		IsMulti() const									{ return m_naRange.GetSize() > 1;						}
	int			GetMultiCount() const							{ return static_cast<int>(m_naDelay.GetSize()) - 1;		}
	// 区分の数を変える
	bool		SetMultiCount(int nCount);

	int				m_nRangeType		= -1;		// HS_TMD_TIME_xxx。それ以外はデータ番号
	CHsIntArray		m_naDelay;						// 開始位置のずれ [データ数]
	CHsIntArray		m_naRange;						// 区間の長さ [データ数]
	CHsDoubleArray	m_daDelay;						// 開始位置のずれ(ファイルの値)
	CHsDoubleArray	m_daRange;						// 区間の長さ(ファイルの値)
	int				m_nIntegrateStep	= 0;		// 積算の間隔
	int				m_nDispTrendStep	= 0;		// 表示するトレンドの間隔
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	積算の1項目
//---------------------------------------------------------------------------------------------------------------------
struct CHsIntegralData
{
	CHsString	m_strName;					// 項目名
	CHsString	m_strTag;					// 対象のチャンネルのTAG
	CHsString	m_strUnit;					// 単位
	CHsString	m_strFunc;					// 積算後の式。空なら 値 * m_fMulVal + m_fAddVal
	float		m_fMulVal		= 0.0f;		// 積算値にかける値
	float		m_fAddVal		= 0.0f;		// 積算値に足す値
	int			m_nDecimals		= -1;		// 負は指定なし
	bool		m_bUseLowLimit	= false;	// 下限を使うか
	bool		m_bUseHighLimit	= false;	// 上限を使うか
	float		m_fLowLimit		= 0.0f;		// 下限。これより小さい値は下限値にして足す
	float		m_fHighLimit	= 1.0f;		// 上限。これより大きい値は上限値にして足す
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsIntegralDataArrayクラスの宣言、積算の定義(.idc)
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsIntegralDataArray : public CHsArray<CHsIntegralData>
{
public:
	// 定義を空にする
	void		Init();
	//	失敗したら空にする
	bool		Load(const char* pszUtf8Path);
	//	旧版に保存の機能はない。読み直すと同じ内容になる形で書く(コメント行は残らない)
	bool		Save(const char* pszUtf8Path) const;
	// 項目と区分の定義があるか、区分ごとの積算をするか、区分の数
	bool		IsValid() const			{ return GetSize() > 0 && m_straStep.GetSize() > 0 && m_naType.GetSize() > 0;	}
	bool		IsStepCalc() const		{ return m_straStep.GetSize() > 1;	}
	int			StepCount() const		{ return static_cast<int>(m_straStep.GetSize());	}	// [0] は総計
	//	区分の開始位置をデータ番号にする
	void		SetPos(float fSmpRate);

	CHsCalcRangeInfo	m_rngInfo;		// 積算の範囲の指定
	CHsStringArray		m_straStep;		// 区分の名前。[0] は総計
	CHsInt64Array		m_naPos;		// 区分の開始位置(データ番号)
	CHsIntArray			m_naType;		// 区分の番号(0 が m_straStep[1])
	CHsDoubleArray		m_daPos;		// ファイルの値
};
