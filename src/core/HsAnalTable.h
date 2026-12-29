#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ・計算）
//	ファイル名	:	HsAnalTable.h
//	目的		:	解析結果の表の文字列(統計、積算、2次元頻度、統計データ全コピー)。文字列は旧版と同じ。
//					参照する結果は、使う間は変えないこと
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include "core/HsHist2D.h"
#include "core/HsIntegAnal.h"
#include "core/HsStatAnal.h"
#include "core/HsTableText.h"
#include "lib/base/HsArray.h"
#include "lib/base/HsString.h"

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsStatTableクラスの宣言、統計の結果を表の文字列にする
// [備考]	横表示は区間が列、そうでなければ区間が行。aSelect は表示するチャンネル(空なら全部)。
//			日時を加えると、条件の列の「平均開始位置(時間)」の前に「平均開始位置(日時)」が入る
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsStatTable : public CHsTableText
{
public:
	// result の参照を持つ。nKind は表示する項目(HS_STAT_AVG など)、bHorizontal は true:横表示
	CHsStatTable(const CHsStatResult& result, int nKind, bool bHorizontal, const CHsIntArray& aSelect = CHsIntArray())
		: m_result(result), m_nKind(nKind), m_bHorizontal(bHorizontal), m_anSelect(aSelect)	{}

	int64_t		GetRows() const override;														// 行数(見出しを含む)
	int			GetCols() const override;														// 列数(見出しを含む)
	int			GetFixedRows() const override				{ return m_bHorizontal ? 1 : 3;	}	// 固定の行数
	int			GetFixedCols() const override				{ return m_bHorizontal ? 3 : 1;	}	// 固定の列数
	CHsString	GetText(int64_t nRow, int nCol) const override;									// 欄の文字列。範囲外は空
	EHsAlign	GetAlign(int64_t nRow, int nCol) const override;								// 欄の文字寄せ
	CHsString	GetWidthSample() const override;												// 値の列の幅の見本
	// 区間の開始の日時を加える。data は結果を計算したデータで、使う間は変えないこと
	void		SetDateTime(const CHsDataMF& data, const CHsDateTimeStyle& style);

private:
	int64_t		LineCount() const;							// 横表示の行数(見出しを除く)

	const CHsStatResult&	m_result;		// 表示する結果
	int						m_nKind;		// 表示する項目
	bool					m_bHorizontal;	// true:横表示
	CHsIntArray				m_anSelect;		// 表示するチャンネル番号(空なら全部)
	const CHsDataMF*		m_pDateData	= nullptr;	// 日時を出すときのデータ。出さなければ nullptr
	CHsDateTimeStyle		m_style;		// 日時の形式
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsIntegTableクラスの宣言、積算の結果を表の文字列にする
// [備考]	位置が2つ以上なら、先頭に番号の列がある。日時を加えると、番号の列の次に区間の開始の日時の列が入る
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsIntegTable : public CHsTableText
{
public:
	explicit CHsIntegTable(const CHsIntegResult& result) : m_result(result)	{}	// result の参照を持つ

	int64_t		GetRows() const override;												// 行数(見出しを含む)
	int			GetCols() const override;												// 列数(見出しを含む)
	int			GetFixedRows() const override				{ return 1;		}			// 固定の行数
	int			GetFixedCols() const override				{ return 3 + Offset() + (m_pDateData ? 1 : 0);	}	// 固定の列数
	CHsString	GetText(int64_t nRow, int nCol) const override;							// 欄の文字列。範囲外は空
	EHsAlign	GetAlign(int64_t nRow, int nCol) const override;						// 欄の文字寄せ
	// 区間の開始の日時の列を加える。data は結果を計算したデータで、使う間は変えないこと
	void		SetDateTime(const CHsDataMF& data, const CHsDateTimeStyle& style);

private:
	int			Offset() const								{ return m_result.GetPositionCount() > 1 ? 1 : 0;	}	// 先頭の番号の列の数(0 か 1)

	const CHsIntegResult&	m_result;	// 表示する結果
	const CHsDataMF*		m_pDateData	= nullptr;	// 日時を出すときのデータ。出さなければ nullptr
	CHsDateTimeStyle		m_style;	// 日時の形式
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsHist2DTableクラスの宣言、2次元頻度の結果を表の文字列にする
// [備考]	行がY、列がX。見出しは区分の中央の値
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsHist2DTable : public CHsTableText
{
public:
	explicit CHsHist2DTable(const CHsHist2DResult& result) : m_result(result)	{}	// result の参照を持つ

	int64_t		GetRows() const override					{ return m_result.GetRows() + 1;		}	// 行数(見出しを含む)
	int			GetCols() const override					{ return m_result.GetColumns() + 1;		}	// 列数(見出しを含む)
	int			GetFixedRows() const override				{ return 1;		}							// 固定の行数
	int			GetFixedCols() const override				{ return 1;		}							// 固定の列数
	CHsString	GetText(int64_t nRow, int nCol) const override;											// 欄の文字列。範囲外と左上は空
	EHsAlign	GetAlign(int64_t, int) const override		{ return EHsAlign::Right;	}				// 欄の文字寄せ(すべて右寄せ)

private:
	const CHsHist2DResult&	m_result;	// 表示する結果
};

//	「統計データ全コピー」の文字列(行は LF)。nTypes は項目数(平均、最小、最大、標準偏差の順に 3～4)、
//	nSkip は項目の間隔(行)、bFixed はタグ、名称、単位の列を付ける指定。
//	pData と pStyle を指定すると、表と同じ条件で区間の開始の日時の行が入る
CHsString	HsStatAllCopyText(const CHsStatResult& result, int nTypes, int nSkip, bool bFixed,
				const CHsIntArray& aSelect = CHsIntArray(), const CHsDataMF* pData = nullptr,
				const CHsDateTimeStyle* pStyle = nullptr);
