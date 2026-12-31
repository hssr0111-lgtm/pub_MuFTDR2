//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ取込み）
//	ファイル名	:	HsTmdImage.cpp
//	目的		:	TMDイメージの組立て
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "import/HsTmdImage.h"

#include <cstring>

#include "lib/HsMeas/HsDataGroup.h"
#include "lib/base/HsConv.h"
#include "lib/base/HsCrc32.h"

namespace
{
	// ヘッダー、チャンネル情報1本分の大きさ [byte]
	constexpr int64_t	HEADER_SIZE	= sizeof(HSS_TMD_HEADER);
	constexpr int64_t	INFO_SIZE	= sizeof(HSS_TMD_DATAINFO);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsTmdImage::Create
// [機能]	ヘッダーと、0で埋めたチャンネル情報を置く。前の内容は捨て、データは空にする
// [引数]	header		: ヘッダー。dwChNum は nChannels に置き換える
//			nChannels	: チャンネル数(0～INT32_MAX)
// [戻値]	true:成功、false:チャンネル数が範囲外か、確保の失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsTmdImage::Create(const HSS_TMD_HEADER& header, int64_t nChannels)
{
	Clear();
	if (nChannels < 0 || nChannels > INT32_MAX || !m_abImage.SetSize(HEADER_SIZE + nChannels * INFO_SIZE))
	{
		return false;
	}
	m_nChannels = nChannels;
	SetHeader(header);
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsTmdImage::Clear
// [機能]	イメージを空にする
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsTmdImage::Clear()
{
	m_abImage.RemoveAll();
	m_aExt.RemoveAll();
	m_nChannels = 0;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsTmdImage::GetHeader
// [機能]	ヘッダーの写しを返す
// [引数]	なし
// [戻値]	ヘッダー。Create の前は全部0
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
HSS_TMD_HEADER CHsTmdImage::GetHeader() const
{
	HSS_TMD_HEADER	header	= {};
	if (m_abImage.GetSize() >= HEADER_SIZE)
	{
		std::memcpy(&header, m_abImage.GetData(), sizeof(header));
	}
	return header;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsTmdImage::SetHeader
// [機能]	ヘッダーを書き換える。Create の前は何もしない
// [引数]	header	: ヘッダー。dwChNum は使わず、現在のチャンネル数にする
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsTmdImage::SetHeader(const HSS_TMD_HEADER& header)
{
	if (m_abImage.GetSize() < HEADER_SIZE)
	{
		return;
	}
	HSS_TMD_HEADER	copy	= header;
	copy.dwChNum = static_cast<uint32_t>(m_nChannels);
	std::memcpy(m_abImage.GetData(), &copy, sizeof(copy));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsTmdImage::GetChannel
// [機能]	チャンネル情報の写しを返す
// [引数]	nCh	: チャンネル番号(0から)
// [戻値]	チャンネル情報。範囲外は全部0
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
HSS_TMD_DATAINFO CHsTmdImage::GetChannel(int64_t nCh) const
{
	HSS_TMD_DATAINFO	info	= {};
	if (nCh >= 0 && nCh < m_nChannels)
	{
		std::memcpy(&info, m_abImage.GetData() + HEADER_SIZE + nCh * INFO_SIZE, sizeof(info));
	}
	return info;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsTmdImage::SetChannel
// [機能]	チャンネル情報を書き換える
// [引数]	nCh		: チャンネル番号(0から)
//			info	: チャンネル情報
// [戻値]	true:成功、false:チャンネル番号が範囲外
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsTmdImage::SetChannel(int64_t nCh, const HSS_TMD_DATAINFO& info)
{
	if (nCh < 0 || nCh >= m_nChannels)
	{
		return false;
	}
	std::memcpy(m_abImage.GetData() + HEADER_SIZE + nCh * INFO_SIZE, &info, sizeof(info));
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsTmdImage::SetExt
// [機能]	チャンネルの拡張情報を置き換える
// [引数]	nCh	: チャンネル番号(0から)
//			ext	: 拡張情報。空なら取り除く
// [戻値]	true:成功、false:チャンネル番号が範囲外か、確保の失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsTmdImage::SetExt(int64_t nCh, const CHsExtInfo& ext)
{
	if (nCh < 0 || nCh >= m_nChannels || (m_aExt.GetSize() != m_nChannels && !m_aExt.SetSize(m_nChannels)))
	{
		return false;
	}
	if (ext.IsEmpty())
	{
		m_aExt[nCh].RemoveAll();
		return true;
	}
	return ext.Encode(m_aExt[nCh]);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsTmdImage::MakeExtBlock
// [機能]	拡張情報の領域を、チャンネルの順に隙間なく並べる
// [引数]	abExt	: 出力先
// [戻値]	true:成功、false:確保の失敗
// [備考]	どのチャンネルにもなければ空。一部だけなら、ないチャンネルは大きさ 4 の領域
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsTmdImage::MakeExtBlock(CHsByteArray& abExt) const
{
	abExt.RemoveAll();
	bool	bAny	= false;
	for (int64_t i = 0; i < m_aExt.GetSize(); ++i)
	{
		bAny = bAny || !m_aExt[i].IsEmpty();
	}
	if (!bAny)
	{
		return true;
	}
	CHsByteArray	abNone;
	if (!CHsExtInfo().Encode(abNone))
	{
		return false;
	}
	for (int64_t i = 0; i < m_aExt.GetSize(); ++i)
	{
		if (abExt.Append(m_aExt[i].IsEmpty() ? abNone : m_aExt[i]) < 0)
		{
			return false;
		}
	}
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsTmdImage::AddData
// [機能]	末尾に0で埋めた領域を足す
// [引数]	nBytes	: 足す大きさ [byte]。1以上
// [戻値]	足した領域の先頭。Create の前、大きさが不正、確保の失敗は nullptr
// [備考]	返した位置は次の追加で無効になる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
uint8_t* CHsTmdImage::AddData(int64_t nBytes)
{
	const int64_t	nOld	= m_abImage.GetSize();
	if (nOld < HEADER_SIZE || nBytes <= 0 || nBytes > INT64_MAX - nOld || !m_abImage.SetSize(nOld + nBytes))
	{
		return nullptr;
	}
	return m_abImage.GetData() + nOld;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsTmdImage::AddGroups
// [機能]	グループのイメージのデータ部を足す
// [引数]	aGroup		: グループ。密なら2つ以上
//			abWidth		: 列の幅 [byte]。全グループの列をグループの順に並べる
//			adwChannel	: 列の最初のチャンネルの番号。abWidth と同じ並び
// [戻値]	行の領域の先頭。指定の数が合わない、大きすぎる、確保の失敗は nullptr
// [備考]	欄の決まりは BLOSC2 のグループと同じ(索引は 0 個)。行の内容は、返した先に呼び出し側で書く。
//			疎なグループがなければ版1、あれば版2(列の表の次に疎の表)
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
uint8_t* CHsTmdImage::AddGroups(const CHsArray<HsTmdImageGroup>& aGroup, const CHsByteArray& abWidth,
	const CHsDWordArray& adwChannel)
{
	const int64_t	nGroups		= aGroup.GetSize();
	const int64_t	nColumns	= abWidth.GetSize();
	const bool		bSingle		= nGroups == 1 && !aGroup[0].abHeld.IsEmpty();
	if ((nGroups < 2 && !bSingle) || nGroups > UINT16_MAX || nColumns < nGroups || nColumns > INT32_MAX || adwChannel.GetSize() != nColumns)
	{
		return nullptr;
	}
	const int64_t	nTables	= sizeof(HSS_TMD_BLOCK_HEADER) + nGroups * static_cast<int64_t>(sizeof(HSS_TMD_BLOCK_GROUP))
		+ nColumns * static_cast<int64_t>(sizeof(HSS_TMD_BLOCK_COLUMN));
	int64_t			nSparse		= 0;		// 疎の表の大きさ
	int64_t			nRowsSize	= 0;
	int64_t			nSum		= 0;
	for (int64_t g = 0; g < nGroups; ++g)
	{
		const HsTmdImageGroup&	group	= aGroup[g];
		if (group.nRows <= 0 || group.dwStepSize == 0 || group.nRows > (INT64_MAX / 2 - nRowsSize) / group.dwStepSize)
		{
			return nullptr;
		}
		int64_t	nStored	= group.nRows;
		if (!group.abHeld.IsEmpty())
		{
			const int64_t	nChunks	= CHsDataGroup::ChunkCount(group.nRows);
			if (group.abHeld.GetSize() != nChunks || group.abBlank.GetSize() != group.dwStepSize)
			{
				return nullptr;
			}
			nStored = 0;
			for (int64_t i = 0; i < nChunks; ++i)
			{
				nStored += group.abHeld[i] ? std::min(HS_SPARSE_ROWS, group.nRows - i * HS_SPARSE_ROWS) : 0;
			}
			if (nStored == 0)
			{
				return nullptr;
			}
			nSparse += (nChunks + 7) / 8 + group.dwStepSize;
		}
		nRowsSize	+= nStored * group.dwStepSize;
		nSum		+= group.dwColumns;
	}
	if (nSum != nColumns)
	{
		return nullptr;
	}
	// 1つのグループの列はチャンネルの順。データ部にチャンネルの番号は書かない
	for (int64_t i = 1; bSingle && i < nColumns; ++i)
	{
		if (adwChannel[i] <= adwChannel[i - 1])
		{
			return nullptr;
		}
	}
	const int64_t	nLead	= nTables + nSparse;
	uint8_t*		pTop	= AddData(nLead + nRowsSize);
	if (!pTop)
	{
		return nullptr;
	}
	// グループ表と列の表---------------------------------------------------------------------------
	uint8_t*	pGroup	= pTop + sizeof(HSS_TMD_BLOCK_HEADER);
	uint8_t*	pColumn	= pGroup + nGroups * static_cast<int64_t>(sizeof(HSS_TMD_BLOCK_GROUP));
	int64_t		nColumn	= 0;
	uint8_t*	pSparse	= pTop + nTables;
	for (int64_t g = 0; g < nGroups; ++g)
	{
		const HsTmdImageGroup&	from	= aGroup[g];
		HSS_TMD_BLOCK_GROUP		group	= {};
		group.qwSteps		= static_cast<uint64_t>(from.nRows);
		group.nStartOffset	= from.nStartOffset;
		group.dSmpRate		= from.dSmpRate;
		group.cSmpRateType	= static_cast<int8_t>(from.nRateType);
		group.dwColumns		= from.dwColumns;
		group.dwStepSize	= from.dwStepSize;
		group.dwBlockRows	= HS_TMD_BLOCK_ROWS;		// 圧縮していないので使わない。範囲内の値にする
		if (!from.abHeld.IsEmpty())
		{
			group.ucSparse = 1;
			for (int64_t i = 0; i < from.abHeld.GetSize(); ++i)
			{
				if (from.abHeld[i])
				{
					pSparse[i / 8] |= static_cast<uint8_t>(1u << (i % 8));
					++group.dwChunks;
				}
			}
			pSparse += (from.abHeld.GetSize() + 7) / 8;
			std::memcpy(pSparse, from.abBlank.GetData(), static_cast<size_t>(from.dwStepSize));
			pSparse += from.dwStepSize;
		}
		std::memcpy(pGroup + g * sizeof(group), &group, sizeof(group));
		for (uint32_t c = 0; c < from.dwColumns; ++c, ++nColumn)
		{
			HSS_TMD_BLOCK_COLUMN	column	= {};
			column.ucWidth		= abWidth[nColumn];
			column.wGroup		= static_cast<uint16_t>(g);
			column.dwReserved	= bSingle ? 0 : adwChannel[nColumn];
			std::memcpy(pColumn + nColumn * sizeof(column), &column, sizeof(column));
		}
	}
	// 先頭の構造体。CRC はこの欄を 0 として、列の表の終わりまで-------------------------------------
	HSS_TMD_BLOCK_HEADER	header	= {};
	std::memcpy(header.szMagic, HS_TMD_BLOCK_MAGIC, sizeof(header.szMagic));
	header.wVersion		= nSparse > 0 ? HS_TMD_BLOCK_VERSION2 : HS_TMD_BLOCK_VERSION1;
	header.wHeaderSize	= sizeof(header);
	if (nSparse > 0)
	{
		header.wGroupSize	= sizeof(HSS_TMD_BLOCK_GROUP);
		header.wColumnSize	= sizeof(HSS_TMD_BLOCK_COLUMN);
		header.wIndexSize	= sizeof(HSS_TMD_BLOCK_INDEX);
		header.dwSparseRows	= HS_TMD_SPARSE_ROWS;
		header.qwSparseSize	= static_cast<uint64_t>(nSparse);
	}
	header.dwGroups		= static_cast<uint32_t>(nGroups);
	header.dwColumns	= static_cast<uint32_t>(nColumns);
	std::memcpy(pTop, &header, sizeof(header));
	header.dwCrc32		= HsCrc32(pTop, nLead);
	std::memcpy(pTop, &header, sizeof(header));
	return pTop + nLead;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsTmdImage::PutField
// [機能]	UTF-8の文字列を固定長の欄へ Shift_JIS で入れる。残りは0で埋める
// [引数]	pField	: 欄の先頭。nullptr なら何もしない
//			nSize	: 欄の大きさ [byte]。0以下なら何もしない
//			pszUtf8	: 入れる文字列(UTF-8)
// [戻値]	なし
// [備考]	文字の途中では切らず、終端の '\0' を1byte残す
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsTmdImage::PutField(char* pField, int nSize, const char* pszUtf8)
{
	if (!pField || nSize <= 0)
	{
		return;
	}
	const CHsString	strSjis	= CHsConv::Utf8ToSjis(pszUtf8);
	const int		nLen	= strSjis.GetLength();
	int				nCopy	= 0;
	// 欄に入る文字数だけ、文字単位で数える---------------------------------------------------------
	while (nCopy < nLen)
	{
		const unsigned char	c		= static_cast<unsigned char>(strSjis[nCopy]);
		// Shift_JIS の先行バイトなら2byteの文字
		const int			nChar	= ((c >= 0x81 && c <= 0x9F) || (c >= 0xE0 && c <= 0xFC)) ? 2 : 1;
		if (c == 0 || nCopy + nChar > nLen || nCopy + nChar > nSize - 1)
		{
			break;
		}
		nCopy += nChar;
	}
	std::memset(pField, 0, static_cast<size_t>(nSize));
	// 欄へ写す-------------------------------------------------------------------------------------
	std::memcpy(pField, strSjis.GetData(), static_cast<size_t>(nCopy));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsTmdImage::GetField
// [機能]	固定長の欄(Shift_JIS)を '\0' までか欄の全長で切り出して UTF-8 にする
// [引数]	pField	: 欄の先頭
//			nSize	: 欄の大きさ [byte]
// [戻値]	UTF-8の文字列。pField が nullptr か nSize が0以下なら空
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString CHsTmdImage::GetField(const char* pField, int nSize)
{
	if (!pField || nSize <= 0)
	{
		return CHsString();
	}
	const void*	pEnd	= std::memchr(pField, '\0', static_cast<size_t>(nSize));
	const int	nLen	= pEnd ? static_cast<int>(static_cast<const char*>(pEnd) - pField) : nSize;
	return CHsConv::SjisToUtf8(pField, nLen);
}
