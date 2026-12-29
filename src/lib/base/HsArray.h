#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsArray.h
//	目的		:	可変長配列。大きさと位置は int64_t
//	作成		:	2026/12/22	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <new>
#include <stdexcept>
#include <type_traits>
#include <vector>

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsArrayクラスの宣言。std::vector を中に持つ可変長配列。大きさと位置は int64_t
// [備考]	bool の配列は作れない。CHsBoolArray(uint8_t)を使う。
//			メモリの確保に失敗しても例外は出さず、戻値で知らせる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
template <class TYPE>
class CHsArray
{
	static_assert(!std::is_same_v<TYPE, bool>, "bool は CHsBoolArray (uint8_t) を使う");

public:
	int64_t			GetSize() const							{ return static_cast<int64_t>(m_data.size());	}
	bool			IsEmpty() const							{ return m_data.empty();						}
	int64_t			GetUpperBound() const					{ return GetSize() - 1;							}	// 最後の要素の位置。空なら -1

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CHsArray::SetSize
	// [機能]	要素数を変える。増えた要素は値初期化する
	// [引数]	nNewSize	: 新しい要素数。負は不可
	// [戻値]	true:成功、false:引数が不正、または確保に失敗(内容は変えない)
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool			SetSize(int64_t nNewSize)
	{
		assert(nNewSize >= 0);
		if (nNewSize < 0)
		{
			return false;
		}
		return Guard([&] { m_data.resize(static_cast<size_t>(nNewSize)); });
	}
	// 要素数は変えずに、nSize 個までの場所を先に確保する。失敗したら false
	bool			Reserve(int64_t nSize)
	{
		assert(nSize >= 0);
		return nSize >= 0 && Guard([&] { m_data.reserve(static_cast<size_t>(nSize)); });
	}
	void			RemoveAll()								{ std::vector<TYPE>().swap(m_data);				}		// 全部の要素を消して、確保した場所も解放する
	bool			FreeExtra()								{ return Guard([&] { m_data.shrink_to_fit(); });	}	// 使っていない場所を解放する。失敗したら false

	TYPE			GetAt(int64_t nIndex) const				{ return (*this)[nIndex];						}	// 要素の値を返す
	void			SetAt(int64_t nIndex, const TYPE& element)	{ ElementAt(nIndex) = element;				}	// 要素の値を書き換える
	// 要素の参照。範囲外の指定は assert で止めるだけで、戻値では知らせない
	TYPE&			ElementAt(int64_t nIndex)
	{
		assert(nIndex >= 0 && nIndex < GetSize());
		return m_data[static_cast<size_t>(nIndex)];
	}
	// 要素の読み取り専用の参照。範囲の扱いは ElementAt と同じ
	const TYPE&		operator[](int64_t nIndex) const
	{
		assert(nIndex >= 0 && nIndex < GetSize());
		return m_data[static_cast<size_t>(nIndex)];
	}
	TYPE&			operator[](int64_t nIndex)				{ return ElementAt(nIndex);						}

	// 末尾に追加する。戻値は追加した位置。失敗は -1。配列内の要素を渡してもよい
	int64_t			Add(const TYPE& element)
	{
		return Guard([&] { m_data.push_back(element); }) ? GetUpperBound() : -1;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CHsArray::InsertAt
	// [機能]	指定の位置に同じ値を続けて挿入する
	// [引数]	nIndex	: 挿入する位置。0～要素数(要素数なら末尾に追加)
	//			element	: 挿入する値。配列内の要素を渡してもよい
	//			nCount	: 挿入する個数
	// [戻値]	true:成功、false:引数が不正、または確保に失敗
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool			InsertAt(int64_t nIndex, const TYPE& element, int64_t nCount = 1)
	{
		// 引数の確認-------------------------------------------------------------------------------
		assert(nIndex >= 0 && nIndex <= GetSize() && nCount >= 0);
		if (nIndex < 0 || nIndex > GetSize() || nCount < 0)
		{
			return false;
		}
		// 挿入-------------------------------------------------------------------------------------
		return Guard([&]
		{
			const TYPE	copy(element);		// 配列内の要素が渡されると、移動で中身が変わる
			m_data.insert(m_data.begin() + nIndex, static_cast<size_t>(nCount), copy);
		});
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CHsArray::RemoveAt
	// [機能]	指定の位置から要素を削除する
	// [引数]	nIndex	: 削除を始める位置
	//			nCount	: 削除する個数
	// [戻値]	なし
	// [備考]	範囲が配列からはみ出す指定では、何も削除しない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void			RemoveAt(int64_t nIndex, int64_t nCount = 1)
	{
		assert(nIndex >= 0 && nCount >= 0 && nIndex <= GetSize() - nCount);
		if (nIndex < 0 || nCount < 0 || nIndex > GetSize() - nCount)
		{
			return;
		}
		m_data.erase(m_data.begin() + nIndex, m_data.begin() + nIndex + nCount);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CHsArray::Append
	// [機能]	別の配列の内容を末尾に追加する
	// [引数]	src	: 追加する配列。自分自身も指定できる
	// [戻値]	追加を始めた位置。失敗は -1(内容は変えない)
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int64_t			Append(const CHsArray& src)
	{
		// 追加-------------------------------------------------------------------------------------
		const int64_t	nOldSize	= GetSize();
		const size_t	nCount		= src.m_data.size();
		const bool		bResult		= Guard([&]
		{
			m_data.reserve(m_data.size() + nCount);		// 以降は再確保されない
			for (size_t i = 0; i < nCount; ++i)
			{
				m_data.push_back(src.m_data[i]);
			}
		});
		// 失敗したら追加した分を取り除く-----------------------------------------------------------
		if (!bResult)
		{
			m_data.erase(m_data.begin() + nOldSize, m_data.end());
			return -1;
		}
		return nOldSize;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CHsArray::SetAtGrow
	// [機能]	指定の位置に値を書く。位置が末尾より後ろなら、要素数を増やしてから書く
	// [引数]	nIndex	: 書く位置。負は不可
	//			element	: 書く値。配列内の要素を渡してもよい
	// [戻値]	true:成功、false:引数が不正、または確保に失敗
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool			SetAtGrow(int64_t nIndex, const TYPE& element)
	{
		// 引数の確認-------------------------------------------------------------------------------
		assert(nIndex >= 0);
		if (nIndex < 0)
		{
			return false;
		}
		// 今の範囲内は上書き-----------------------------------------------------------------------
		if (nIndex < GetSize())
		{
			ElementAt(nIndex) = element;
			return true;
		}
		// 範囲外は広げてから書く-------------------------------------------------------------------
		bool		bResult	= false;
		const bool	bCopied	= Guard([&]
		{
			const TYPE	copy(element);		// 再確保で参照先が無効になる
			bResult = SetSize(nIndex + 1);
			if (bResult)
			{
				ElementAt(nIndex) = copy;
			}
		});
		return bCopied && bResult;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CHsArray::ZeroInit
	// [機能]	全部の要素を値初期化した値(数値は 0)にする。要素数は変えない
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void			ZeroInit()
	{
		for (TYPE& element : m_data)
		{
			element = TYPE();
		}
	}

	TYPE*			GetData()								{ return m_data.data();							}	// 先頭の要素のポインター
	const TYPE*		GetData() const							{ return m_data.data();							}

	void			QuickSort()								{ std::sort(m_data.begin(), m_data.end());		}	// 昇順に並べ替える

private:
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CHsArray::Guard
	// [機能]	処理を実行して、メモリ確保の失敗の例外を戻値に変える
	// [引数]	func	: 実行する処理
	// [戻値]	true:成功、false:bad_alloc か length_error が出た
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	template <class FUNC>
	static bool Guard(FUNC func)
	{
		try
		{
			func();
		}
		catch (const std::bad_alloc&)
		{
			return false;
		}
		catch (const std::length_error&)
		{
			return false;
		}
		return true;
	}

	std::vector<TYPE>	m_data;	// 要素の本体
};

// 型ごとの別名
using CHsByteArray		= CHsArray<uint8_t>;
using CHsWordArray		= CHsArray<uint16_t>;
using CHsDWordArray		= CHsArray<uint32_t>;
using CHsShortArray		= CHsArray<int16_t>;
using CHsLongArray		= CHsArray<int32_t>;
using CHsIntArray		= CHsArray<int>;
using CHsInt64Array		= CHsArray<int64_t>;
using CHsFloatArray		= CHsArray<float>;
using CHsDoubleArray	= CHsArray<double>;
using CHsBoolArray		= CHsArray<uint8_t>;	// bool の配列の代わり。値は uint8_t で持つ
