//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsReadLine.cpp
//	目的		:	読み取り線の位置の一覧と .rlp の読み書き
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "lib/HsMeas/HsReadLine.h"

#include <algorithm>
#include <climits>

#include "lib/HsMisc/HsProfile.h"

namespace
{
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	.rlp のセクション名とキー名
	//-----------------------------------------------------------------------------------------------------------------
	const char	SECTION[]	= "ReadLine";
	const char	KEY[]		= "Line";

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	BasePos
	// [機能]	移動の基準になる位置を、移動の設定から求める(旧版の基準位置)
	// [引数]	nStart	: 表示範囲の左端
	//			nEnd	: 表示範囲の右端
	//			eType	: 線を表示範囲のどこに置くか
	//			nOffset	: eType が Offset のときの、左端と線の位置のずれ
	// [戻値]	基準の位置
	// [備考]	旧版と同じく符号なし32bitなので、負の値は大きな位置になる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	uint32_t BasePos(int64_t nStart, int64_t nEnd, EHsJumpType eType, int64_t nOffset)
	{
		switch (eType)
		{
		case EHsJumpType::Left:		return static_cast<uint32_t>(nStart);
		case EHsJumpType::Right:	return static_cast<uint32_t>(nEnd);
		case EHsJumpType::Offset:	return static_cast<uint32_t>(nStart - nOffset);
		default:					return static_cast<uint32_t>(nStart + (nEnd - nStart) / 2);
		}
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsReadLine::RemoveAt
// [機能]	指定した線を消す
// [引数]	nIndex	: 線の番号。範囲外なら何もしない
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsReadLine::RemoveAt(int64_t nIndex)
{
	if (nIndex >= 0 && nIndex < GetSize())
	{
		m_anPos.RemoveAt(nIndex);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsReadLine::RemoveRange
// [機能]	nFirst から nLast までの点を除いたときの位置にする。範囲内の線は消し、後ろの線は前へずらす
// [引数]	nFirst	: 除く範囲の最初の位置
//			nLast	: 除く範囲の最後の位置(この位置も除く)
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsReadLine::RemoveRange(int64_t nFirst, int64_t nLast)
{
	int64_t	nKept	= 0;
	// 残す線を前に詰める---------------------------------------------------------------------------
	for (int64_t i = 0; i < GetSize(); ++i)
	{
		const int64_t	nPos	= m_anPos[i];
		if (nPos < nFirst || nPos > nLast)
		{
			m_anPos[nKept++]	= nPos > nLast ? nPos - (nLast - nFirst + 1) : nPos;
		}
	}
	Truncate(nKept);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsReadLine::Add
// [機能]	線を追加して、位置の順に並べ直す
// [引数]	nPos	: 追加する位置
// [戻値]	true:追加した、false:同じ位置がある、または確保の失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsReadLine::Add(int64_t nPos)
{
	for (int64_t i = 0; i < GetSize(); ++i)
	{
		if (m_anPos[i] == nPos)
		{
			return false;
		}
	}
	if (m_anPos.Add(nPos) < 0)
	{
		return false;
	}
	Sort();
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsReadLine::CheckRange
// [機能]	等間隔の追加の指定が、データの範囲内かどうかを調べる
// [引数]	nBase	: 最初の線の位置
//			nOffset	: 最初の線から追加の開始位置までのずれ
//			nRange	: 追加する範囲の長さ
//			nSteps	: データの数
// [戻値]	true:開始と終了が 0 ～ nSteps にあり、開始が終了以下
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsReadLine::CheckRange(int64_t nBase, int64_t nOffset, int64_t nRange, int64_t nSteps)
{
	const int64_t	nStart	= nBase + nOffset;
	const int64_t	nEnd	= nStart + nRange;
	return nStart >= 0 && nStart <= nSteps && nEnd >= 0 && nEnd <= nSteps && nStart <= nEnd;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsReadLine::AddMulti
// [機能]	最初の線を基準に、等間隔の線を末尾に追加する
// [引数]	nOffset	: 最初の線から追加の開始位置までのずれ
//			nRange	: 追加する範囲の長さ。0 以下ならデータの終わりまで
//			nStep	: 線の間隔。1以上
//			nSteps	: データの数
// [戻値]	true:成功、false:線がない、間隔が1未満、または確保の失敗
// [備考]	並べ直しも重複の確認もしない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsReadLine::AddMulti(int64_t nOffset, int64_t nRange, int64_t nStep, int64_t nSteps)
{
	if (GetSize() < 1 || nStep < 1)
	{
		return false;
	}
	const int64_t	nStart	= std::max<int64_t>(m_anPos[0] + nOffset, 0);
	const int64_t	nEnd	= nRange > 0 ? std::min(nStart + nRange, nSteps) : nSteps;
	// 開始位置と終了位置には追加しない
	for (int64_t i = nStart + nStep; i < nEnd; i += nStep)
	{
		if (m_anPos.Add(i) < 0)
		{
			return false;
		}
	}
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsReadLine::SetPosition
// [機能]	線の位置を変える(ドラッグ)
// [引数]	nIndex	: 線の番号
//			nPos	: 新しい位置
// [戻値]	true:成功、false:番号が範囲外
// [備考]	並べ直すには Sort を呼ぶ
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsReadLine::SetPosition(int64_t nIndex, int64_t nPos)
{
	if (nIndex < 0 || nIndex >= GetSize())
	{
		return false;
	}
	m_anPos[nIndex] = nPos;
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsReadLine::Move
// [機能]	線を移動する(キー操作)
// [引数]	nIndex	: 線の番号
//			nDelta	: 移動量。負は前へ
//			nSteps	: データの数
// [戻値]	true:位置が変わった、false:変わらない
// [備考]	0 ～ nSteps-1 に収め、並べ直さない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsReadLine::Move(int64_t nIndex, int64_t nDelta, int64_t nSteps)
{
	if (nIndex < 0 || nIndex >= GetSize() || nSteps <= 0)
	{
		return false;
	}
	const int64_t	nPos	= std::clamp<int64_t>(m_anPos[nIndex] + nDelta, 0, nSteps - 1);
	if (nPos == m_anPos[nIndex])
	{
		return false;
	}
	m_anPos[nIndex] = nPos;
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsReadLine::FindNext
// [機能]	基準の位置より後にある線を探す
// [引数]	nStart	: 表示範囲の左端
//			nEnd	: 表示範囲の右端
//			eType	: 線を表示範囲のどこに置くか
//			nOffset	: eType が Offset のときのずれ
// [戻値]	線の番号。なければ -1
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int64_t CHsReadLine::FindNext(int64_t nStart, int64_t nEnd, EHsJumpType eType, int64_t nOffset) const
{
	// 基準の隣の位置は対象にしない
	const uint32_t	nNow	= BasePos(nStart, nEnd, eType, nOffset) + 1u;
	for (int64_t i = 0; i < GetSize(); ++i)
	{
		if (nNow < static_cast<uint32_t>(m_anPos[i]))
		{
			return i;
		}
	}
	return -1;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsReadLine::FindPrev
// [機能]	基準の位置より前にある線を探す
// [引数]	nStart	: 表示範囲の左端
//			nEnd	: 表示範囲の右端
//			eType	: 線を表示範囲のどこに置くか
//			nOffset	: eType が Offset のときのずれ
// [戻値]	線の番号。なければ -1
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int64_t CHsReadLine::FindPrev(int64_t nStart, int64_t nEnd, EHsJumpType eType, int64_t nOffset) const
{
	// 基準が0のときは最大値になり、最後の線が対象になる(旧版のまま)
	const uint32_t	nNow	= BasePos(nStart, nEnd, eType, nOffset) - 1u;
	for (int64_t i = GetSize() - 1; i >= 0; --i)
	{
		if (nNow > static_cast<uint32_t>(m_anPos[i]))
		{
			return i;
		}
	}
	return -1;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsReadLine::CalcDispStart
// [機能]	線の位置を表示するときの、表示範囲の左端を求める
// [引数]	nLine	: 線の位置
//			nStart	: 今の表示範囲の左端
//			nEnd	: 今の表示範囲の右端
//			nSteps	: データの数
//			eType	: 線を表示範囲のどこに置くか
//			nOffset	: eType が Offset のときの、線の位置から左端までのずれ
// [戻値]	表示範囲の左端
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int64_t CHsReadLine::CalcDispStart(int64_t nLine, int64_t nStart, int64_t nEnd, int64_t nSteps, EHsJumpType eType,
	int64_t nOffset)
{
	const int64_t	nLen	= nEnd - nStart;
	int64_t			nPos	= nLine - nLen / 2;
	switch (eType)
	{
	case EHsJumpType::Left:		nPos = nLine;				break;
	case EHsJumpType::Right:	nPos = nLine - nLen;		break;
	case EHsJumpType::Offset:	nPos = nLine + nOffset;		break;
	default:												break;
	}
	// データの範囲に収める-------------------------------------------------------------------------
	nPos = std::max<int64_t>(nPos, 0);
	if (nPos + nLen > nSteps)
	{
		nPos = nSteps - nLen;
	}
	return nPos;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsReadLine::Load
// [機能]	.rlp を読み込んで、一覧を置き換える
// [引数]	pszUtf8Path	: ファイル名(UTF-8)
//			nSteps		: データの数。これより後の行は飛ばす
// [戻値]	true:成功、false:読込失敗、または確保の失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsReadLine::Load(const char* pszUtf8Path, int64_t nSteps)
{
	RemoveAll();
	CHsProfile	prf;
	if (!prf.Load(pszUtf8Path))
	{
		return false;
	}
	// 番号順に、空の行が現れるまで読む-------------------------------------------------------------
	const uint32_t	nLimit	= static_cast<uint32_t>(std::clamp<int64_t>(nSteps, 0, UINT32_MAX));
	// 旧版は範囲外の行で番号が進まず、終わらなかった
	for (int nNo = 1; nNo < INT_MAX; ++nNo)
	{
		CHsString	str;
		prf.GetKN(SECTION, KEY, nNo, str);
		if (str.IsEmpty())
		{
			break;
		}
		const uint32_t	nPos	= static_cast<uint32_t>(str.Int());
		if (nPos <= nLimit && m_anPos.Add(nPos) < 0)
		{
			return false;
		}
	}
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsReadLine::Save
// [機能]	線の位置の一覧を .rlp に保存する
// [引数]	pszUtf8Path	: ファイル名(UTF-8)
// [戻値]	true:成功、false:失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsReadLine::Save(const char* pszUtf8Path) const
{
	CHsProfile	prf;
	prf.Create(pszUtf8Path);
	int	nNo	= 1;
	for (int64_t i = 0; i < GetSize() && nNo < INT_MAX; ++i, ++nNo)
	{
		prf.SetKN(SECTION, KEY, nNo, static_cast<int>(static_cast<uint32_t>(m_anPos[i])));
	}
	// 一覧の終わりは空の値で示す
	prf.SetKN(SECTION, KEY, nNo, "");
	return prf.Save();
}
