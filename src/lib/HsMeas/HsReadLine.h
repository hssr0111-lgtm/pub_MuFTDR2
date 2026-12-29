#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsReadLine.h
//	目的		:	読み取り線の位置(データ番号)の一覧と .rlp の読み書き。
//					並び順は旧版と同じで、操作によっては昇順にならない
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include "lib/base/HsArray.h"

//---------------------------------------------------------------------------------------------------------------------
//	目的:	線へ移動するときに、線を表示範囲のどこに置くか。値は旧版の設定と同じ
//---------------------------------------------------------------------------------------------------------------------
enum class EHsJumpType
{
	Center	= 0,	// 中央
	Left	= 1,	// 左端
	Right	= 2,	// 右端
	Offset	= 3,	// 左端を「線の位置 + ずれ」にする
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsReadLineクラスの宣言、読み取り線の位置の一覧と .rlp の読み書き
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsReadLine
{
public:
	int64_t			GetSize() const							{ return m_anPos.GetSize();		}
	int64_t			GetAt(int64_t nIndex) const				{ return m_anPos.GetAt(nIndex);	}
	// nIndex 番目の線を消す
	void			RemoveAt(int64_t nIndex);
	void			RemoveAll()								{ m_anPos.RemoveAll();			}
	//	nFirst から nLast までの点を除いたときの位置にする。範囲内の線は消し、後ろの線は前へずらす
	void			RemoveRange(int64_t nFirst, int64_t nLast);
	//	一覧をそのまま置き換える。並びと重複は呼出し側で決める
	void			Assign(CHsInt64Array&& anPos)			{ m_anPos = static_cast<CHsInt64Array&&>(anPos);	}
	//	nSize 本より後ろを消す
	void			Truncate(int64_t nSize)					{ if (nSize >= 0 && nSize < GetSize()) { m_anPos.SetSize(nSize); }	}

	//	同じ位置があれば追加せず false。追加したら並べ直す
	bool			Add(int64_t nPos);
	//	表示範囲 nStart ～ nEnd の中央に追加する
	bool			AddCenter(int64_t nStart, int64_t nEnd)	{ return Add(nStart + (nEnd - nStart) / 2);	}
	//	等間隔の追加の指定が、データの範囲内かどうか。nBase は最初の線の位置
	static bool		CheckRange(int64_t nBase, int64_t nOffset, int64_t nRange, int64_t nSteps);
	//	最初の線を基準に等間隔で末尾に追加する。並べ直しも重複の確認もしない。線がないか、間隔が1未満なら false
	bool			AddMulti(int64_t nOffset, int64_t nRange, int64_t nStep, int64_t nSteps);
	//	位置を変える(ドラッグ)。並べ直すには Sort を呼ぶ
	bool			SetPosition(int64_t nIndex, int64_t nPos);
	//	キー操作の移動。0 ～ nSteps-1 に収め、並べ直さない。戻値は変更の有無
	bool			Move(int64_t nIndex, int64_t nDelta, int64_t nSteps);
	void			Sort()									{ m_anPos.QuickSort();			}

	//	次の線、前の線の番号。なければ -1。基準の位置は移動の設定で決まる
	int64_t			FindNext(int64_t nStart, int64_t nEnd, EHsJumpType eType, int64_t nOffset = 0) const;
	int64_t			FindPrev(int64_t nStart, int64_t nEnd, EHsJumpType eType, int64_t nOffset = 0) const;
	//	線の位置 nLine を表示するときの、表示範囲の左端
	static int64_t	CalcDispStart(int64_t nLine, int64_t nStart, int64_t nEnd, int64_t nSteps, EHsJumpType eType,
						int64_t nOffset = 0);

	//	内容は読み込んだものに置き換わる。nSteps より後の行は飛ばす
	bool			Load(const char* pszUtf8Path, int64_t nSteps);
	bool			Save(const char* pszUtf8Path) const;

private:
	CHsInt64Array	m_anPos;	// 線の位置(データ番号)の一覧
};
