//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ・計算）
//	ファイル名	:	HsTableText.cpp
//	目的		:	結果表、情報ページ、グラフの値コピーの中身
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "core/HsTableText.h"

#include <algorithm>
#include <limits>

#include "core/HsFilterSetting.h"
#include "lib/HsMeas/HsTmdFormat.h"
#include "lib/HsMeas/HsValueText.h"
#include "lib/HsMisc/HsProfile.h"
#include "lib/base/HsTranslate.h"

namespace
{
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	欠測の表示と、.dvc の名前
	//-----------------------------------------------------------------------------------------------------------------
	const char	NO_DATA[]		= "欠測";				// 欠測のセルの文字列
	const char	DVC_SECTION[]	= "MuFTDR";				// セクション名
	const char	DVC_KEY[]		= "Disp Value Config";	// 版のキー名
	const char	DVC_VERSION[]	= "ver1";				// 版の値
	constexpr int	DVC_MAX_TAGS	= 100000;			// 読むタグの数の上限

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Number
	// [機能]	整数を文字列にする
	// [引数]	n	: 値
	// [戻値]	10進の文字列
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	CHsString Number(int64_t n)
	{
		CHsString	str;
		str.Format("%lld", static_cast<long long>(n));
		return str;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	InRange
	// [機能]	チャンネル番号がデータの範囲内かを調べる
	// [引数]	data	: 対象のデータ
	//			nCh		: チャンネル番号
	// [戻値]	true:範囲内
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool InRange(const CHsDataMF& data, int nCh)
	{
		return nCh >= 0 && nCh < data.GetChannels();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TimeOfPos
	// [機能]	位置の時刻(サンプリングの単位)を求める
	// [引数]	data	: 対象のデータ
	//			nPos	: データの位置
	// [戻値]	時刻
	// [備考]	周波数が0の場合は旧版と同じく無限大か非数
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double TimeOfPos(const CHsDataMF& data, int64_t nPos)
	{
		if (data.GetSmpRateHz() == 0.0f)
		{
			return nPos > 0 ? std::numeric_limits<double>::infinity() : -std::numeric_limits<double>::quiet_NaN();
		}
		return HsTimeValue(data, nPos);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TimeText
	// [機能]	位置の時刻の文字列を作る
	// [引数]	data	: 対象のデータ
	//			nPos	: データの位置
	// [戻値]	時刻の文字列。隣の行と区別できる桁数
	// [備考]	周波数が0の場合は TimeOfPos と同じ
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	CHsString TimeText(const CHsDataMF& data, int64_t nPos)
	{
		const double	dValue	= TimeOfPos(data, nPos);
		return HsFormatG(dValue, HsTimeDigits(dValue, HsTimeStep(data)));
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsSampleRateUnit
// [機能]	旧版の計測周波数の単位("nsec." "μsec." …)を返す
// [引数]	data	: 対象のデータ
// [戻値]	単位の文字列。データがなければ空
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString HsSampleRateUnit(const CHsDataMF& data)
{
	if (data.GetChannels() <= 0)
	{
		return CHsString();
	}
	static const char* const	UNIT[]	= { "nsec.", "μsec.", "msec.", "sec.", "min", "hour", "day" };
	const int					nType	= data.GetRateType();
	return (nType >= 0 && nType < 7) ? UNIT[nType] : "Unknown";
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsRateSummary
// [機能]	周波数ごとのチャンネル数を1行の文字列にする
// [引数]	data	: 対象のデータ
// [戻値]	周波数の高い順に「100Hz：3ch、40Hz：12ch」。周波数が1つだけなら空
// [備考]	開始位置だけが違うグループは、まとめて数える
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString HsRateSummary(const CHsDataMF& data)
{
	CHsStringArray	aRate;
	CHsDoubleArray	adRate;
	CHsIntArray		anCount;
	// 周波数の表示が同じチャンネルを、まとめて数える-----------------------------------------------
	for (int nCh = 0; data.IsGrouped() && nCh < data.GetChannels(); ++nCh)
	{
		const double	dRate	= HsChannelRateHz(data, nCh);
		const CHsString	str		= HsFormatG(dRate);
		int				n		= 0;
		while (n < aRate.GetSize() && !(aRate[n] == str))
		{
			++n;
		}
		if (n == aRate.GetSize() && (aRate.Add(str) < 0 || adRate.Add(dRate) < 0 || anCount.Add(0) < 0))
		{
			return CHsString();
		}
		++anCount[n];
	}
	// 周波数の高い順に並べる-----------------------------------------------------------------------
	CHsString	strResult;
	for (int64_t i = 0; aRate.GetSize() > 1 && i < aRate.GetSize(); ++i)
	{
		int64_t	nTop	= 0;
		for (int64_t n = 1; n < aRate.GetSize(); ++n)
		{
			nTop = adRate[n] > adRate[nTop] ? n : nTop;
		}
		strResult += i > 0 ? HsTr("、") : "";
		strResult += aRate[nTop] + HsTr("Hz：") + Number(anCount[nTop]) + "ch";
		adRate[nTop] = -1.0;		// 使った印
	}
	return strResult;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsTagsToChannels
// [機能]	タグの一覧をチャンネル番号の一覧にする
// [引数]	data		: 対象のデータ
//			aTags		: タグ名の一覧
//			aChannels	: チャンネル番号の出力先
// [戻値]	なし
// [備考]	データにないタグは除く
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void HsTagsToChannels(const CHsDataMF& data, const CHsStringArray& aTags, CHsIntArray& aChannels)
{
	aChannels.RemoveAll();
	for (int64_t i = 0; i < aTags.GetSize(); ++i)
	{
		const int	nCh	= data.Tag2Index(aTags.GetAt(i));
		if (nCh >= 0)
		{
			aChannels.Add(nCh);
		}
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsLoadDispConfig
// [機能]	数値表示の設定(.dvc)を読み込む
// [引数]	pszUtf8Path		: ファイル名(UTF-8)
//			aTags			: タグの一覧の出力先
//			bCheckVersion	: true:版が違うファイルを読まない
// [戻値]	true:成功、false:失敗
// [備考]	失敗したら aTags は変えない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsLoadDispConfig(const char* pszUtf8Path, CHsStringArray& aTags, bool bCheckVersion)
{
	CHsProfile	prf;
	if (!prf.Load(pszUtf8Path))
	{
		return false;
	}
	CHsString	strVersion;
	prf.Get(DVC_SECTION, DVC_KEY, strVersion);
	if (bCheckVersion && strVersion != DVC_VERSION)
	{
		return false;
	}
	// タグを番号順に、空の行が現れるまで読む-------------------------------------------------------
	aTags.RemoveAll();
	for (int i = 0; i < DVC_MAX_TAGS; ++i)
	{
		CHsString	str;
		prf.GetKN("TAG", "Data", i, str);
		if (str.IsEmpty())
		{
			break;
		}
		aTags.Add(str);
	}
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsSaveDispConfig
// [機能]	数値表示の設定(.dvc)を保存する
// [引数]	pszUtf8Path	: ファイル名(UTF-8)
//			aTags		: タグの一覧
// [戻値]	true:成功、false:失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsSaveDispConfig(const char* pszUtf8Path, const CHsStringArray& aTags)
{
	CHsProfile	prf;
	prf.Create(pszUtf8Path);
	prf.Set(DVC_SECTION, DVC_KEY, DVC_VERSION);
	for (int i = 0; i < aTags.GetSize(); ++i)
	{
		prf.SetKN("TAG", "Data", i, aTags.GetAt(i).GetData());
	}
	return prf.Save();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsTableText::GetCopyText
// [機能]	指定範囲(両端を含む)をコピー用の文字列にする
// [引数]	nRow0	: 最初の行
//			nCol0	: 最初の列
//			nRow1	: 最後の行
//			nCol1	: 最後の列
// [戻値]	列は TAB、行は LF で区切った文字列
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString CHsTableText::GetCopyText(int64_t nRow0, int nCol0, int64_t nRow1, int nCol1) const
{
	// 表の範囲に収める-----------------------------------------------------------------------------
	nRow0	= std::max<int64_t>(nRow0, 0);
	nCol0	= std::max(nCol0, 0);
	nRow1	= std::min(nRow1, GetRows() - 1);
	nCol1	= std::min(nCol1, GetCols() - 1);

	CHsString	str;
	if (nCol0 > nCol1)
	{
		return str;
	}
	// セルを区切り文字でつなぐ---------------------------------------------------------------------
	for (int64_t nRow = nRow0; nRow <= nRow1; ++nRow)
	{
		for (int nCol = nCol0; nCol <= nCol1; ++nCol)
		{
			if (nCol > nCol0)
			{
				str += '\t';
			}
			str += GetText(nRow, nCol);
		}
		if (nRow != nRow1 || HasLastNewline())
		{
			str += '\n';
		}
	}
	return str;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsTrendTable::CHsTrendTable
// [機能]	全域のトレンド表を作る
// [引数]	data	: 対象のデータ
//			aSelect	: 表示するチャンネル番号。空なら全チャンネル
//			bDelay	: true:遅れの補正をする
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsTrendTable::CHsTrendTable(const CHsDataMF& data, const CHsIntArray& aSelect, bool bDelay)
	: m_data(data), m_anSelect(aSelect), m_bDelay(bDelay), m_nStart(0), m_nEnd(data.GetSteps()), m_nStep(1)
{
	// チャンネルがなければ、データの行を作らない
	if (data.GetChannels() <= 0)
	{
		m_nStart	= 1;
		m_nEnd		= 1;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsTrendTable::CHsTrendTable
// [機能]	部分のトレンド表を作る
// [引数]	data	: 対象のデータ
//			aSelect	: 表示するチャンネル番号。空なら全チャンネル
//			bDelay	: true:遅れの補正をする
//			nStart	: 開始位置
//			nEnd	: 終了位置(含まない)
//			nStep	: 行の間隔。1未満は 1
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsTrendTable::CHsTrendTable(const CHsDataMF& data, const CHsIntArray& aSelect, bool bDelay, int64_t nStart, int64_t nEnd,
	int64_t nStep)
	: m_data(data), m_anSelect(aSelect), m_bDelay(bDelay), m_nStep(std::max<int64_t>(nStep, 1))
{
	m_nStart	= std::min(std::max<int64_t>(nStart, 0), data.GetSteps());
	m_nEnd		= std::max<int64_t>(std::min(nEnd, data.GetSteps()), 0);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsTrendTable::SetDateTime
// [機能]	日時の列を加える
// [引数]	style	: 日時の形式と、表に出すかの指定
// [戻値]	なし
// [備考]	表を画面に渡した後は呼ばない(列の数が変わる)
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsTrendTable::SetDateTime(const CHsDateTimeStyle& style)
{
	m_style	= style;
	m_nDate	= style.m_bTable && m_data.GetChannels() > 0 && HsHasDateTime(m_data) ? 1 : 0;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsTrendTable::GetRows
// [機能]	行数を返す
// [引数]	なし
// [戻値]	見出しの3行を含む行数
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int64_t CHsTrendTable::GetRows() const
{
	// 旧版の行数は切り捨て
	return std::max<int64_t>(m_nEnd - m_nStart, 0) / m_nStep + 3;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsTrendTable::GetCols
// [機能]	列数を返す
// [引数]	なし
// [戻値]	日時と時刻の列を含む列数
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CHsTrendTable::GetCols() const
{
	return 1 + m_nDate + (m_anSelect.GetSize() > 0 ? static_cast<int>(m_anSelect.GetSize()) : m_data.GetChannels());
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsTrendTable::Channel
// [機能]	列のチャンネル番号を返す
// [引数]	nCol	: 列。1以上
// [戻値]	チャンネル番号。範囲外なら -1
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CHsTrendTable::Channel(int nCol) const
{
	int	nCh	= nCol - 1;
	if (m_anSelect.GetSize() > 0)
	{
		nCh = m_anSelect.GetAt(nCh);
	}
	return InRange(m_data, nCh) ? nCh : -1;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsTrendTable::GetText
// [機能]	セルの文字列を返す
// [引数]	nRow	: 行
//			nCol	: 列
// [戻値]	セルの文字列。範囲外は空
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString CHsTrendTable::GetText(int64_t nRow, int nCol) const
{
	if (nRow < 0 || nRow >= GetRows() || nCol < 0 || nCol >= GetCols())
	{
		return CHsString();
	}
	// 日時の列=====================================================================================
	if (nCol < m_nDate)
	{
		if (nRow == 0)		return "DATE TIME";
		if (nRow == 1)		return HsTr("日時");
		if (nRow == 2)		return CHsString();
		return HsFormatDateTime(m_data, DataPos(nRow - 3), m_style);
	}
	nCol -= m_nDate;
	// 時刻の列。見出し3行と時刻====================================================================
	if (nCol == 0)
	{
		if (nRow == 0)		return "TIME";
		if (nRow == 1)		return HsTr("時間");
		if (nRow == 2)		return HsSampleRateUnit(m_data);
		if (m_data.GetChannels() <= 0)
		{
			return CHsString();
		}
		return TimeText(m_data, TimePos(nRow - 3));
	}
	// チャンネルの列。見出し3行と値================================================================
	const int	nCh	= Channel(nCol);
	if (nCh < 0)
	{
		return CHsString();
	}
	const CHsScaleData&	channel	= m_data.GetChannel(nCh);
	if (nRow == 0)		return channel.GetTagName();
	if (nRow == 1)		return channel.GetDataName();
	if (nRow == 2)		return channel.GetUnit();
	return HsFormatData(m_data, nCh, DataPos(nRow - 3), m_bDelay, HsTr(NO_DATA));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsTrendTable::GetAlign
// [機能]	セルの寄せ方を返す
// [引数]	nRow	: 行
// [戻値]	見出しは中央、値は右寄せ
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsAlign CHsTrendTable::GetAlign(int64_t nRow, int) const
{
	return nRow < 3 ? EHsAlign::Center : EHsAlign::Right;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsReadLineTable::GetRows
// [機能]	行数を返す
// [引数]	なし
// [戻値]	行数
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int64_t CHsReadLineTable::GetRows() const
{
	return m_bHorizontal ? 3 + m_nDate + m_data.GetChannels() : 3 + m_lines.GetSize();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsReadLineTable::GetCols
// [機能]	列数を返す
// [引数]	なし
// [戻値]	列数
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CHsReadLineTable::GetCols() const
{
	return m_bHorizontal ? 3 + static_cast<int>(m_lines.GetSize()) : 3 + m_nDate + m_data.GetChannels();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsReadLineTable::GetText
// [機能]	セルの文字列を返す
// [引数]	nRow	: 行
//			nCol	: 列
// [戻値]	セルの文字列。範囲外は空
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString CHsReadLineTable::GetText(int64_t nRow, int nCol) const
{
	if (nRow < 0 || nRow >= GetRows() || nCol < 0 || nCol >= GetCols())
	{
		return CHsString();
	}
	// 縦表示は行と列を入れ替える
	return m_bHorizontal ? Cell(nRow, nCol) : Cell(nCol, nRow);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsReadLineTable::SetDateTime
// [機能]	日時の行を加える
// [引数]	style	: 日時の形式と、表に出すかの指定
// [戻値]	なし
// [備考]	表を画面に渡した後は呼ばない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsReadLineTable::SetDateTime(const CHsDateTimeStyle& style)
{
	m_style	= style;
	m_nDate	= style.m_bTable && m_data.GetChannels() > 0 && HsHasDateTime(m_data) ? 1 : 0;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsReadLineTable::GetWidthSample
// [機能]	値の列の幅の見本を返す
// [引数]	なし
// [戻値]	横表示で日時の行があれば、最初の点の日時
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString CHsReadLineTable::GetWidthSample() const
{
	return m_bHorizontal && m_nDate > 0 ? HsFormatDateTime(m_data, 0, m_style) : CHsString();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsReadLineTable::Cell
// [機能]	横表示の行と列で、セルの文字列を作る
// [引数]	nRow	: 行
//			nCol	: 列
// [戻値]	セルの文字列
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString CHsReadLineTable::Cell(int64_t nRow, int64_t nCol) const
{
	const int64_t	nLine	= nCol - 3;
	// 見出し。番号=================================================================================
	if (nRow == 0)
	{
		if (nCol == 0)		return HsTr("タグ");
		if (nCol == 1)		return HsTr("名称");
		if (nCol == 2)		return HsTr("単位");
		return Number(nLine + 1);
	}
	// 線の位置の日時===============================================================================
	if (m_nDate > 0 && nRow == 2)
	{
		if (nCol == 1)		return HsTr("位置(日時)");
		return nLine < 0 ? CHsString() : HsFormatDateTime(m_data, m_lines.GetAt(nLine), m_style);
	}
	// 日時の行より後ろは、日時がないときの行にする
	nRow -= m_nDate > 0 && nRow > 2 ? 1 : 0;
	// 線の位置(番号と時間)=========================================================================
	if (nRow == 1 || nRow == 2)
	{
		if (nCol == 1)		return nRow == 1 ? HsTr("位置(No.)") : HsTr("位置(時間)");
		if (nCol == 2)		return nRow == 2 ? HsSampleRateUnit(m_data) : CHsString();
		if (nLine < 0)		return CHsString();
		const int64_t	nPos	= m_lines.GetAt(nLine);
		if (nRow == 1)
		{
			return Number(nPos);
		}
		const double	dTime	= static_cast<double>(nPos) / static_cast<double>(m_data.GetRate());
		return HsFormatG(dTime, HsTimeDigits(dTime, HsTimeStep(m_data)));
	}
	// チャンネルごとの値===========================================================================
	const int	nCh	= static_cast<int>(nRow - 3);
	if (!InRange(m_data, nCh))
	{
		return CHsString();
	}
	const CHsScaleData&	channel	= m_data.GetChannel(nCh);
	if (nCol == 0)		return channel.GetTagName();
	if (nCol == 1)		return channel.GetDataName();
	if (nCol == 2)		return channel.GetUnit();
	return HsFormatData(m_data, nCh, m_lines.GetAt(nLine), m_bDelay, HsTr(NO_DATA));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsReadLineTable::GetAlign
// [機能]	セルの寄せ方を返す
// [引数]	nRow	: 行
//			nCol	: 列
// [戻値]	見出しは中央、値は右寄せ
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsAlign CHsReadLineTable::GetAlign(int64_t nRow, int nCol) const
{
	return (nCol < 3 || (m_bHorizontal && nRow == 0)) ? EHsAlign::Center : EHsAlign::Right;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFileInfoTable::GetRows
// [機能]	行数を返す
// [引数]	なし
// [戻値]	見出しを含む行数
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int64_t CHsFileInfoTable::GetRows() const
{
	return static_cast<int>(EHsFileItem::Count);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFileInfoTable::GetText
// [機能]	セルの文字列を返す
// [引数]	nRow	: 行
//			nCol	: 0:項目名、1:値
// [戻値]	セルの文字列。範囲外は空
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString CHsFileInfoTable::GetText(int64_t nRow, int nCol) const
{
	static const char* const	ITEM[]	=
	{
		"項目", "ファイル名", "チャンネル数", "データ数", "補正データ数", "データサイズ", "計測周波数", "計測開始日時",
		"計測装置名", "コメント１", "コメント２", "コメント３", "コメント４",
	};
	if (nRow < 0 || nRow >= GetRows() || nCol < 0 || nCol >= GetCols())
	{
		return CHsString();
	}
	// 項目名と見出し===============================================================================
	if (nCol == 0)
	{
		return HsTr(ITEM[nRow]);
	}
	const EHsFileItem	eItem	= static_cast<EHsFileItem>(nRow);
	if (eItem == EHsFileItem::Header)
	{
		return HsTr("データ");
	}
	// 項目ごとの値=================================================================================
	if (m_data.GetChannels() <= 0)
	{
		return CHsString();
	}
	CHsString	str;
	switch (eItem)
	{
	case EHsFileItem::FileName:	return m_data.GetFileName();
	case EHsFileItem::Channels:	return Number(m_data.GetChannels());
	case EHsFileItem::AbsSteps:	return Number(m_data.GetAbsSteps());
	case EHsFileItem::Steps:	return Number(m_data.GetSteps());
	case EHsFileItem::DataSize:
		// サイズは、ヘッダーとデータから求める。グループがあれば、実際に持っている大きさ
		str = HsFormatF(static_cast<double>(sizeof(HSS_TMD_HEADER) + (m_data.IsGrouped()
			? static_cast<uint64_t>(m_data.GetRawSize())
			: static_cast<uint64_t>(m_data.GetStepSize()) * static_cast<uint64_t>(m_data.GetSteps()))) / 1024 / 1024, 1);
		str += "MByte";
		return str;
	case EHsFileItem::Rate:
		str = HsFormatG(m_data.GetRate());
		str += " / ";
		str += HsSampleRateUnit(m_data);
		// 周波数の違うチャンネルがあれば、内訳を付ける。前の値は共通の時間軸のもの
		if (const CHsString strSummary = HsRateSummary(m_data); !strSummary.IsEmpty())
		{
			CHsString	strNote;
			strNote.Format(HsTr("（%s）"), strSummary.GetData());
			str += strNote;
		}
		return str;
	case EHsFileItem::StartTime:	return m_data.GetStartTimeText();
	case EHsFileItem::DeviceName:	return m_data.GetDeviceName();
	default:	// コメント1～4
		return m_data.GetComment(static_cast<int>(eItem) - static_cast<int>(EHsFileItem::Comment1));
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFileInfoTable::GetAlign
// [機能]	セルの寄せ方を返す
// [引数]	nRow	: 行
// [戻値]	見出しは中央、他は左寄せ
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsAlign CHsFileInfoTable::GetAlign(int64_t nRow, int) const
{
	return static_cast<EHsFileItem>(nRow) == EHsFileItem::Header ? EHsAlign::Center : EHsAlign::Left;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsChannelInfoTable::GetText
// [機能]	セルの文字列を返す
// [引数]	nRow	: 行。0 は見出し、1以降はチャンネル
//			nCol	: 列
// [戻値]	セルの文字列。範囲外は空
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString CHsChannelInfoTable::GetText(int64_t nRow, int nCol) const
{
	// 旧版はゼロ点とフル点の見出しがどちらも「100%点」
	static const char* const	HEADER[]	=
	{
		"Ch", "計測装置", "データ名称", "データタグ", "単位", "型", "元データ\n0%点", "元データ\n100％点",
		"変換\nデータ\n100%点", "変換\nデータ\n100%点", "スロープ", "オフ\nセット", "小数点", "遅れ時間\n",
		"計測\n周波数\n/ ", "データ数",
	};
	if (nRow < 0 || nRow >= GetRows() || nCol < 0 || nCol >= GetCols())
	{
		return CHsString();
	}
	// 見出し=======================================================================================
	const EHsChannelItem	eItem	= static_cast<EHsChannelItem>(nCol);
	if (nRow == 0)
	{
		CHsString	str	= HsTr(HEADER[nCol]);
		if (eItem == EHsChannelItem::Delay || eItem == EHsChannelItem::Rate)
		{
			str += HsSampleRateUnit(m_data);
		}
		return str;
	}
	// チャンネルの情報=============================================================================
	const int			nCh		= static_cast<int>(nRow - 1);
	const CHsScaleData&	channel	= m_data.GetChannel(nCh);
	switch (eItem)
	{
	case EHsChannelItem::Number:		return Number(nCh + 1);
	case EHsChannelItem::DeviceName:	return channel.GetDeviceName();
	case EHsChannelItem::DataName:		return channel.GetDataName();
	case EHsChannelItem::TagName:		return channel.GetTagName();
	case EHsChannelItem::Unit:			return channel.GetUnit();
	case EHsChannelItem::DataType:		return HsTmdTypeName(channel.GetDataType());
	case EHsChannelItem::Min:			return HsFormatG(channel.GetMin());
	case EHsChannelItem::Max:			return HsFormatG(channel.GetMax());
	case EHsChannelItem::Zero:			return HsFormatByDigit(channel.GetDigit(), channel.GetZero());
	case EHsChannelItem::Full:			return HsFormatByDigit(channel.GetDigit(), channel.GetFull());
	case EHsChannelItem::Slope:			return HsFormatG(channel.GetSlope());
	case EHsChannelItem::Offset:		return HsFormatG(channel.GetOffset());
	case EHsChannelItem::Digit:			return Number(channel.GetDigit());
	case EHsChannelItem::Rate:
		// 見出しの単位(共通の時間軸の単位)にそろえる
		return HsFormatG(m_data.IsGrouped() ? static_cast<double>(m_data.GetRate()) * HsChannelRateHz(m_data, nCh)
			/ m_data.GetSmpRateHz() : static_cast<double>(m_data.GetRate()));
	case EHsChannelItem::Steps:
		return Number(m_data.IsGrouped() ? m_data.GetGroup(m_data.GetChannelGroup(nCh)).m_nRows : m_data.GetAbsSteps());
	default:							return HsFormatG(channel.GetDelay());	// 遅れ時間
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsChannelInfoTable::GetAlign
// [機能]	セルの寄せ方を返す
// [引数]	nRow	: 行
//			nCol	: 列
// [戻値]	見出しは中央、名前などの列は左寄せ、数値は右寄せ
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsAlign CHsChannelInfoTable::GetAlign(int64_t nRow, int nCol) const
{
	if (nRow == 0)
	{
		return EHsAlign::Center;
	}
	// 名称と単位の列は左寄せ
	const EHsChannelItem	eItem	= static_cast<EHsChannelItem>(nCol);
	return (eItem >= EHsChannelItem::DeviceName && eItem <= EHsChannelItem::Unit) ? EHsAlign::Left : EHsAlign::Right;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsGraphValueTable::CHsGraphValueTable
// [機能]	グラフの値コピー用の表を作る
// [引数]	data	: 対象のデータ
//			cfg		: グラフの表示設定
//			nStart	: 開始位置
//			nEnd	: 終了位置(含まない)
//			bDelay	: true:遅れの補正をする
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsGraphValueTable::CHsGraphValueTable(const CHsDataMF& data, const CHsLineChartCfgArray& cfg, int64_t nStart, int64_t nEnd,
	bool bDelay)
	: m_data(data), m_bDelay(bDelay)
{
	m_nStart	= std::max<int64_t>(nStart, 0);
	m_nEnd		= std::max(m_nStart, std::min(nEnd, data.GetSteps()));
	// 表示中の系列だけを集める
	for (int i = 1; i <= HS_CHART_SERIES && i < cfg.GetSize(); ++i)
	{
		if (cfg[i].m_bDisp)
		{
			m_anCh.Add(cfg[i].m_nChannel);
		}
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsGraphValueTable::GetText
// [機能]	セルの文字列を返す
// [引数]	nRow	: 行
//			nCol	: 列。0 は時刻
// [戻値]	セルの文字列。範囲外は空
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString CHsGraphValueTable::GetText(int64_t nRow, int nCol) const
{
	if (nRow < 0 || nRow >= GetRows() || nCol < 0 || nCol >= GetCols())
	{
		return CHsString();
	}
	const int64_t	nPos	= m_nStart + nRow;
	// 旧版は float に丸めてから %g。6桁で隣と区別できないときは、丸めずに桁を増やす
	if (nCol == 0)
	{
		const double	dTime	= static_cast<double>(nPos) / static_cast<double>(m_data.GetRate());
		const int		nDigits	= HsTimeDigits(dTime, HsTimeStep(m_data));
		return nDigits <= 6 ? HsFormatG(static_cast<float>(dTime)) : HsFormatG(dTime, nDigits);
	}
	const int	nCh	= m_anCh.GetAt(nCol - 1);
	if (!InRange(m_data, nCh))
	{
		return CHsString();
	}
	return HsFormatG(static_cast<float>(m_data.GetData(nCh, nPos, m_bDelay)));
}
