#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ・計算）
//	ファイル名	:	HsTableText.h
//	目的		:	結果表、情報ページ、グラフの値コピーの中身。セルの文字列は呼ばれるたびに作る。
//					表示とコピーで同じものを使う。参照するデータは、使う間は変えないこと
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include "lib/HsMeas/HsDataMF.h"
#include "lib/HsMeas/HsDateTime.h"
#include "lib/HsMeas/HsLineChartCfg.h"
#include "lib/HsMeas/HsReadLine.h"
#include "lib/base/HsArray.h"
#include "lib/base/HsString.h"
#include "lib/base/HsStringArray.h"

//---------------------------------------------------------------------------------------------------------------------
//	目的:	表のセルの文字の寄せ方
//---------------------------------------------------------------------------------------------------------------------
enum class EHsAlign
{
	Left,	// 左寄せ
	Center,	// 中央
	Right,	// 右寄せ
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	情報ページ1(ファイル情報)の項目。値は表の行番号なので、並びが行の順番
//---------------------------------------------------------------------------------------------------------------------
enum class EHsFileItem
{
	Header,			// 見出し
	FileName,		// ファイル名
	Channels,		// チャンネル数
	AbsSteps,		// データ数
	Steps,			// 補正データ数(遅れの補正をした後)
	DataSize,		// データサイズ
	Rate,			// 計測周波数
	StartTime,		// 計測開始日時
	DeviceName,		// 計測装置名
	Comment1,		// コメント１
	Comment2,		// コメント２
	Comment3,		// コメント３
	Comment4,		// コメント４
	Count,			// 行の数
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	情報ページ2(チャンネル情報)の項目。値は表の列番号なので、並びが列の順番
//---------------------------------------------------------------------------------------------------------------------
enum class EHsChannelItem
{
	Number,			// チャンネル番号
	DeviceName,		// 計測装置
	DataName,		// データ名称
	TagName,		// データタグ
	Unit,			// 単位
	DataType,		// 型
	Min,			// 元データの0%点
	Max,			// 元データの100%点
	Zero,			// 変換データの0%点
	Full,			// 変換データの100%点
	Slope,			// スロープ
	Offset,			// オフセット
	Digit,			// 小数点以下の桁数
	Delay,			// 遅れ時間
	Rate,			// 計測周波数(新版だけ)
	Steps,			// データ数(新版だけ)
	Count,			// 列の数
};

//	旧版の計測周波数の単位("nsec." "μsec." …)。データがなければ空
CHsString	HsSampleRateUnit(const CHsDataMF& data);
//	周波数ごとのチャンネル数「100Hz：3ch、40Hz：12ch」。周波数が1つだけなら空
CHsString	HsRateSummary(const CHsDataMF& data);
//	データにないタグは除く
void		HsTagsToChannels(const CHsDataMF& data, const CHsStringArray& aTags, CHsIntArray& aChannels);
//	数値表示の設定(.dvc)。形式が違うファイルは false で、aTags は変えない
bool		HsLoadDispConfig(const char* pszUtf8Path, CHsStringArray& aTags, bool bCheckVersion = true);
// 数値表示の設定(.dvc)を保存する
bool		HsSaveDispConfig(const char* pszUtf8Path, const CHsStringArray& aTags);

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsTableTextクラスの宣言、表の中身を返す基底クラス
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsTableText
{
public:
	// 派生クラスを基底のポインターで破棄できるようにする
	virtual ~CHsTableText() = default;

	// 行数、列数、固定する見出しの行数と列数
	virtual int64_t		GetRows() const = 0;
	virtual int			GetCols() const = 0;
	virtual int			GetFixedRows() const						{ return 0;					}
	virtual int			GetFixedCols() const						{ return 0;					}
	//	範囲外のセルは空
	virtual CHsString	GetText(int64_t nRow, int nCol) const = 0;
	virtual EHsAlign	GetAlign(int64_t, int) const				{ return EHsAlign::Left;	}
	//	列の幅を揃える表で、値の列に入る長い文字列の見本。なければ空
	virtual CHsString	GetWidthSample() const						{ return CHsString();		}

	//	指定範囲(両端を含む)をコピー用の文字列にする。列は TAB、行は LF で区切る
	CHsString			GetCopyText(int64_t nRow0, int nCol0, int64_t nRow1, int nCol1) const;
	// 全体、固定の行と列を除いた範囲のコピー用の文字列
	CHsString			GetAllCopyText() const		{ return GetCopyText(0, 0, GetRows() - 1, GetCols() - 1);	}
	CHsString			GetDataCopyText() const		{ return GetCopyText(GetFixedRows(), GetFixedCols(), GetRows() - 1, GetCols() - 1);	}

protected:
	// true:コピーの最後の行も改行で終える
	virtual bool		HasLastNewline() const						{ return false;				}
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsTrendTableクラスの宣言、トレンド表
// [備考]	データの位置 nStart から nStep ごとに nEnd の手前まで。時刻の列は旧版と同じく、nStart の位置を 0 とした値。
//			日時の列は時刻の列の左で、行の実際の位置の日時
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsTrendTable : public CHsTableText
{
public:
	//	全域。aSelect が空なら全チャンネル
	CHsTrendTable(const CHsDataMF& data, const CHsIntArray& aSelect, bool bDelay);
	//	部分
	CHsTrendTable(const CHsDataMF& data, const CHsIntArray& aSelect, bool bDelay, int64_t nStart, int64_t nEnd, int64_t nStep);

	int64_t		GetRows() const override;
	int			GetCols() const override;
	int			GetFixedRows() const override				{ return 3;		}
	int			GetFixedCols() const override				{ return 1 + m_nDate;	}
	CHsString	GetText(int64_t nRow, int nCol) const override;
	EHsAlign	GetAlign(int64_t nRow, int nCol) const override;
	// 日時の列を加える。設定が出さないか、開始日時が正しくなければ加えない。表を使う前に呼ぶ
	void		SetDateTime(const CHsDateTimeStyle& style);

protected:
	// 見出しを除く行のデータの位置と、時刻の列に表示する時刻の位置
	virtual int64_t	DataPos(int64_t nLine) const			{ return m_nStart + nLine * m_nStep;	}
	virtual int64_t	TimePos(int64_t nLine) const			{ return nLine * m_nStep;				}

private:
	// 列 nCol のチャンネル番号。無効なら -1
	int			Channel(int nCol) const;

	const CHsDataMF&	m_data;		// 対象のデータ
	CHsIntArray			m_anSelect;	// 表示するチャンネル番号。空なら全チャンネル
	bool				m_bDelay;	// true:遅れの補正をする
	int64_t				m_nStart;	// 開始位置
	int64_t				m_nEnd;		// 終了位置(含まない)
	int64_t				m_nStep;	// 行の間隔 [データ数]
	CHsDateTimeStyle	m_style;	// 日時の形式
	int					m_nDate	= 0;	// 日時の列の数(0 か 1)
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsReadLineTableクラスの宣言、読み取り表
// [備考]	横表示は線が列、そうでなければ線が行
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsReadLineTable : public CHsTableText
{
public:
	// データと読み取り線を参照する表を作る
	CHsReadLineTable(const CHsDataMF& data, const CHsReadLine& lines, bool bDelay, bool bHorizontal = true)
		: m_data(data), m_lines(lines), m_bDelay(bDelay), m_bHorizontal(bHorizontal)	{}

	int64_t		GetRows() const override;
	int			GetCols() const override;
	int			GetFixedRows() const override				{ return m_bHorizontal ? 1 : 3;	}
	int			GetFixedCols() const override				{ return m_bHorizontal ? 3 : 1;	}
	CHsString	GetText(int64_t nRow, int nCol) const override;
	EHsAlign	GetAlign(int64_t nRow, int nCol) const override;
	CHsString	GetWidthSample() const override;
	// 位置(時間)の行の前に、日時の行を加える。条件は CHsTrendTable::SetDateTime と同じ
	void		SetDateTime(const CHsDateTimeStyle& style);

private:
	CHsString	Cell(int64_t nRow, int64_t nCol) const;		// 横表示の行と列

	const CHsDataMF&	m_data;			// 対象のデータ
	const CHsReadLine&	m_lines;		// 読み取り線の一覧
	bool				m_bDelay;		// true:遅れの補正をする
	bool				m_bHorizontal;	// true:横表示
	CHsDateTimeStyle	m_style;		// 日時の形式
	int					m_nDate	= 0;	// 日時の行の数(0 か 1)
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsFileInfoTableクラスの宣言、情報ページ1(ファイル情報の項目と値)
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsFileInfoTable : public CHsTableText
{
public:
	// データを参照する表を作る
	explicit CHsFileInfoTable(const CHsDataMF& data) : m_data(data)	{}

	int64_t		GetRows() const override;
	int			GetCols() const override					{ return 2;		}
	int			GetFixedRows() const override				{ return 1;		}
	int			GetFixedCols() const override				{ return 1;		}
	CHsString	GetText(int64_t nRow, int nCol) const override;
	EHsAlign	GetAlign(int64_t nRow, int nCol) const override;

private:
	const CHsDataMF&	m_data;	// 対象のデータ
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsChannelInfoTableクラスの宣言、情報ページ2(チャンネル情報)
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsChannelInfoTable : public CHsTableText
{
public:
	// データを参照する表を作る
	explicit CHsChannelInfoTable(const CHsDataMF& data) : m_data(data)	{}

	int64_t		GetRows() const override					{ return m_data.GetChannels() + 1;	}
	int			GetCols() const override			{ return static_cast<int>(EHsChannelItem::Count);	}
	int			GetFixedRows() const override				{ return 1;		}
	int			GetFixedCols() const override				{ return 1;		}
	CHsString	GetText(int64_t nRow, int nCol) const override;
	EHsAlign	GetAlign(int64_t nRow, int nCol) const override;

private:
	const CHsDataMF&	m_data;	// 対象のデータ
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsGraphValueTableクラスの宣言、グラフの値コピー
// [備考]	時刻と表示中の系列。位置 nStart 以上 nEnd 未満で、見出しはなく、最後の行も改行で終わる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsGraphValueTable : public CHsTableText
{
public:
	CHsGraphValueTable(const CHsDataMF& data, const CHsLineChartCfgArray& cfg, int64_t nStart, int64_t nEnd, bool bDelay);

	int64_t		GetRows() const override					{ return m_nEnd - m_nStart;				}
	int			GetCols() const override					{ return static_cast<int>(m_anCh.GetSize()) + 1;	}
	CHsString	GetText(int64_t nRow, int nCol) const override;

protected:
	bool		HasLastNewline() const override				{ return true;	}

private:
	const CHsDataMF&	m_data;		// 対象のデータ
	CHsIntArray			m_anCh;		// 表示中の系列のチャンネル番号
	bool				m_bDelay;	// true:遅れの補正をする
	int64_t				m_nStart;	// 開始位置
	int64_t				m_nEnd;		// 終了位置(含まない)
};
