//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ取込み）
//	ファイル名	:	HsStationTable.cpp
//	目的		:	FDSN のテキスト形式の表を読む
//	作成		:	2026/12/31	渡辺　裕朗
//	アルゴリズム:	チャンネルの表は大きい(160MB、100万行)ので、ファイルを一定の大きさの塊に分けて、スレッドごとに
//					開いて読み、解析する。塊は、その範囲で始まる行を受け持つ。行は memchr で区切り、先頭の
//					network と station が調べるものに合う行だけを項目に分ける。
//					計測器名と観測点名は区切りの文字を含むことがあるので、その後ろの項目は行末から数える
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "import/HsStationTable.h"

#include <algorithm>
#include <atomic>
#include <charconv>
#include <cmath>
#include <cstring>
#include <mutex>
#include <string_view>

#include "lib/base/HsFile.h"
#include "lib/base/HsParallel.h"

namespace
{
	constexpr int64_t	BLOCK_SIZE		= 4 << 20;		// 1回に受け持つ byte 数
	constexpr int64_t	LINE_MAX_LEN	= 1 << 16;		// これより長い行は、壊れた行とする
	constexpr int		FIELD_MAX		= 64;			// これより項目の多い行は、壊れた行とする
	constexpr int		CHANNEL_HEAD	= 10;			// チャンネルの表の、計測器名より前の項目の数
	constexpr int		CHANNEL_TAIL	= 6;			// 同じく後ろ(感度、周波数、単位、サンプリング、開始、終了)
	constexpr int		STATION_HEAD	= 5;			// 観測点の表の、観測点名より前の項目の数
	constexpr int		STATION_TAIL	= 2;			// 同じく後ろ(開始、終了)
	constexpr int		EVENT_MIN		= 11;			// イベントの表の、マグニチュードまでの項目の数
	constexpr int		EVENT_NAME		= 12;			// 場所の名前の項目
	constexpr int64_t	DAY_US			= int64_t{ 86400 } * 1000000;

	// 項目の区切りなら true
	bool IsDelim(char c)
	{
		return c == '\t' || c == '|';
	}

	// 前後の空白と CR を除く
	std::string_view Trim(std::string_view s)
	{
		while (!s.empty() && (s.front() == ' ' || s.front() == '\r'))
		{
			s.remove_prefix(1);
		}
		while (!s.empty() && (s.back() == ' ' || s.back() == '\r'))
		{
			s.remove_suffix(1);
		}
		return s;
	}

	// CHsString を string_view にする
	std::string_view View(const CHsString& s)
	{
		return std::string_view(s.GetData(), static_cast<size_t>(s.GetLength()));
	}

	// 位置の "--" は空と同じ
	std::string_view Location(std::string_view s)
	{
		return s == "--" ? std::string_view() : s;
	}

	// string_view を CHsString にする
	CHsString ToString(std::string_view s)
	{
		return CHsString(s.data(), static_cast<int>(s.size()));
	}

	// 項目全体が有限の数ならその値、それ以外は HS_NO_VALUE
	double ToNumber(std::string_view s)
	{
		if (!s.empty() && s.front() == '+')
		{
			s.remove_prefix(1);
		}
		double		d		= 0.0;
		const auto	result	= std::from_chars(s.data(), s.data() + s.size(), d);
		return result.ec == std::errc() && result.ptr == s.data() + s.size() && std::isfinite(d) ? d : HS_NO_VALUE;
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	1行を区切りで分けた項目
	//-----------------------------------------------------------------------------------------------------------------
	struct Fields
	{
		std::string_view	line;
		int					nCount	= 0;
		int64_t				anTop[FIELD_MAX];		// 項目の先頭の位置
		int64_t				anEnd[FIELD_MAX];		// 同じく終わりの次

		// 分ける。項目が多すぎるか、NUL を含めば false
		bool Split(std::string_view s)
		{
			line	= s;
			nCount	= 0;
			const int64_t	nLen	= static_cast<int64_t>(s.size());
			int64_t			nTop	= 0;
			for (int64_t i = 0; i <= nLen; ++i)
			{
				if (i < nLen && s[static_cast<size_t>(i)] == '\0')
				{
					return false;
				}
				if (i == nLen || IsDelim(s[static_cast<size_t>(i)]))
				{
					if (nCount == FIELD_MAX)
					{
						return false;
					}
					anTop[nCount]	= nTop;
					anEnd[nCount]	= i;
					++nCount;
					nTop = i + 1;
				}
			}
			return true;
		}
		// 項目 i。前後の空白は除く
		std::string_view	Get(int i) const	{ return Range(i, i);	}
		// 項目 i～j を、間の区切りも含めて1つにする
		std::string_view	Range(int i, int j) const
		{
			return Trim(line.substr(static_cast<size_t>(anTop[i]), static_cast<size_t>(anEnd[j] - anTop[i])));
		}
	};

	// 開始と終了の項目を読む。終了は空でもよい。形が違えば false
	bool ParsePeriod(std::string_view start, std::string_view end, int64_t& nStartUs, int64_t& nEndUs)
	{
		nEndUs = HS_TIME_OPEN;
		return HsParseIsoTime(start.data(), static_cast<int64_t>(start.size()), nStartUs)
			&& (end.empty() || HsParseIsoTime(end.data(), static_cast<int64_t>(end.size()), nEndUs));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ScanBlock
	// [機能]	ファイルの1つの塊で始まる行を、順に func に渡す
	// [引数]	file		: 開いたファイル
	//			nSize		: ファイルの大きさ
	//			nBlock		: 塊の番号
	//			aBuffer		: 読込みの場所。BLOCK_SIZE + LINE_MAX_LEN + 1 byte
	//			func		: void(std::string_view line, int64_t nOffset)
	// [戻値]	true:成功、false:読込みの失敗
	// [備考]	見出し(# で始まる行)と空の行、長すぎる行は渡さない。改行は渡さない(CR は残る)
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	template <class FUNC>
	bool ScanBlock(CHsFile& file, int64_t nSize, int64_t nBlock, CHsArray<char>& aBuffer, FUNC&& func)
	{
		// 読込み。行の始まりを調べるために1つ前の byte から、最後の行が終わる所まで
		const int64_t	nTop	= nBlock * BLOCK_SIZE;
		const int64_t	nLimit	= std::min(nSize, nTop + BLOCK_SIZE);
		const int64_t	nBase	= std::max<int64_t>(0, nTop - 1);
		const int64_t	nRead	= std::min(nSize, nLimit + LINE_MAX_LEN) - nBase;
		char* const		p		= aBuffer.GetData();
		if (!file.Seek(nBase) || file.Read(p, nRead) != nRead)
		{
			return false;
		}
		// 最初の行の始まり-------------------------------------------------------------------------
		int64_t	nPos	= 0;
		if (nTop > 0)
		{
			const void*	pFound	= std::memchr(p, '\n', static_cast<size_t>(nRead));
			if (!pFound)
			{
				return true;
			}
			nPos = static_cast<const char*>(pFound) - p + 1;
		}
		else if (nRead >= 3 && std::memcmp(p, "\xEF\xBB\xBF", 3) == 0)
		{
			nPos = 3;			// BOM
		}
		// 行ごと-----------------------------------------------------------------------------------
		while (nBase + nPos < nLimit)
		{
			const void*		pFound	= std::memchr(p + nPos, '\n', static_cast<size_t>(nRead - nPos));
			const int64_t	nEnd	= pFound ? static_cast<const char*>(pFound) - p : nRead;
			// 改行がなく、ファイルの終わりでもなければ、長すぎる行
			if (nEnd - nPos <= LINE_MAX_LEN && (pFound || nBase + nRead == nSize) && nEnd > nPos && p[nPos] != '#')
			{
				func(std::string_view(p + nPos, static_cast<size_t>(nEnd - nPos)), nBase + nPos);
			}
			nPos = nEnd + 1;
		}
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ScanFile
	// [機能]	ファイルの全部の行を、スレッドに分けて func に渡す
	// [引数]	pszUtf8Path	: ファイル
	//			nThreads	: スレッド数。0 は自動
	//			func		: void(std::string_view line, int64_t nOffset)。複数のスレッドから呼ぶ。例外を出さないこと
	// [戻値]	true:成功、false:開けない、読めない、メモリ不足
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	template <class FUNC>
	bool ScanFile(const char* pszUtf8Path, int nThreads, FUNC&& func)
	{
		constexpr int	THREAD_MAX	= 8;		// これより増やしても速くならない
		CHsFile			file;
		if (!pszUtf8Path || !file.OpenRead(pszUtf8Path))
		{
			return false;
		}
		const int64_t	nSize	= file.GetSize();
		if (nSize < 0)
		{
			return false;
		}
		const int64_t	nBlocks	= (nSize + BLOCK_SIZE - 1) / BLOCK_SIZE;
		const int		nUse	= static_cast<int>(std::min<int64_t>(std::max<int64_t>(1, nBlocks),
			nThreads > 0 ? nThreads : std::min(HsGetThreadCount(), THREAD_MAX)));
		std::atomic<bool>	bFailed{ false };
		HsParallelInvoke(nUse, nUse, [&](int64_t nPart, int)
		{
			// 塊は、番号を nUse おきに受け持つ
			CHsFile			part;
			CHsArray<char>	aBuffer;
			const int64_t	nBuffer	= std::min(nSize, BLOCK_SIZE + LINE_MAX_LEN + 1);
			if (!part.OpenRead(pszUtf8Path) || !aBuffer.SetSize(nBuffer))
			{
				bFailed = true;
				return false;
			}
			try
			{
				for (int64_t b = nPart; b < nBlocks && !bFailed; b += nUse)
				{
					if (!ScanBlock(part, nSize, b, aBuffer, func))
					{
						bFailed = true;
					}
				}
			}
			catch (const std::exception&)
			{
				bFailed = true;		// 文字列の確保の失敗
			}
			return !bFailed;
		});
		return !bFailed;
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	network と station の順に並べた、調べるものの番号
	//-----------------------------------------------------------------------------------------------------------------
	template <class QUERY>
	class CQueryIndex
	{
	public:
		// 失敗したら false
		bool Create(const CHsArray<QUERY>& aQuery)
		{
			m_pQuery = &aQuery;
			if (!m_aIndex.SetSize(aQuery.GetSize()))
			{
				return false;
			}
			for (int64_t i = 0; i < aQuery.GetSize(); ++i)
			{
				m_aIndex[i] = i;
			}
			std::sort(m_aIndex.GetData(), m_aIndex.GetData() + m_aIndex.GetSize(), [&](int64_t a, int64_t b)
			{
				const int	n	= View(aQuery[a].strNetwork).compare(View(aQuery[b].strNetwork));
				return n != 0 ? n < 0 : View(aQuery[a].strStation) < View(aQuery[b].strStation);
			});
			return true;
		}

		// 行の先頭の2項目が合うものがあれば、その番号の範囲を [pFrom, pTo) にして true
		bool Find(std::string_view line, const int64_t*& pFrom, const int64_t*& pTo) const
		{
			// 先頭の2項目を取り出す。項目に分ける前のふるい
			const size_t	nLen	= line.size();
			size_t			i		= 0;
			while (i < nLen && !IsDelim(line[i]))
			{
				++i;
			}
			if (i == nLen)
			{
				return false;
			}
			size_t	j	= i + 1;
			while (j < nLen && !IsDelim(line[j]))
			{
				++j;
			}
			const std::string_view	net		= Trim(line.substr(0, i));
			const std::string_view	sta		= Trim(line.substr(i + 1, j - i - 1));
			const int64_t* const	pTop	= m_aIndex.GetData();
			const int64_t* const	pEnd	= pTop + m_aIndex.GetSize();
			const auto	Compare	= [&](int64_t q)		// 調べるもの q と行の大小
			{
				const int	n	= View((*m_pQuery)[q].strNetwork).compare(net);
				return n != 0 ? n : View((*m_pQuery)[q].strStation).compare(sta);
			};
			pFrom	= std::partition_point(pTop, pEnd, [&](int64_t q) { return Compare(q) < 0; });
			pTo		= pFrom;
			while (pTo < pEnd && Compare(*pTo) == 0)
			{
				++pTo;
			}
			return pTo > pFrom;
		}

	private:
		const CHsArray<QUERY>*	m_pQuery	= nullptr;
		CHsArray<int64_t>		m_aIndex;
	};

	// 選んだ行の順位。開始が新しい方、同じなら先の行
	struct Rank
	{
		int64_t	nStartUs	= 0;
		int64_t	nOffset		= -1;		// -1 は未選択

		bool IsBetter(int64_t nStart, int64_t nPos) const
		{
			return nOffset < 0 || nStart > nStartUs || (nStart == nStartUs && nPos < nOffset);
		}
	};
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsReadChannelTable
// [機能]	チャンネルの表から、調べるチャンネルの行を読む
// [引数]	pszUtf8Path	: 表のファイル
//			aQuery		: 調べるチャンネル
//			aMeta		: 結果。aQuery と同じ数
//			nThreads	: スレッド数。0 は自動
// [戻値]	true:成功、false:開けない、読めない、メモリ不足
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsReadChannelTable(const char* pszUtf8Path, const CHsArray<SHsChannelQuery>& aQuery,
	CHsArray<SHsChannelMeta>& aMeta, int nThreads)
{
	CQueryIndex<SHsChannelQuery>	index;
	CHsArray<Rank>					aRank;
	aMeta.RemoveAll();
	if (!aMeta.SetSize(aQuery.GetSize()) || !aRank.SetSize(aQuery.GetSize()) || !index.Create(aQuery))
	{
		return false;
	}
	std::mutex	lock;
	return ScanFile(pszUtf8Path, nThreads, [&](std::string_view line, int64_t nOffset)
	{
		const int64_t*	pFrom	= nullptr;
		const int64_t*	pTo		= nullptr;
		Fields			f;
		if (!index.Find(line, pFrom, pTo) || !f.Split(line) || f.nCount < CHANNEL_HEAD + 1 + CHANNEL_TAIL)
		{
			return;
		}
		const int	nTail	= f.nCount - CHANNEL_TAIL;		// 感度の項目
		int64_t		nStart	= 0;
		int64_t		nEnd	= 0;
		bool		bParsed	= false;
		for (; pFrom < pTo; ++pFrom)
		{
			const SHsChannelQuery&	query	= aQuery[*pFrom];
			if (View(query.strChannel) != f.Get(3) || Location(View(query.strLocation)) != Location(f.Get(2)))
			{
				continue;
			}
			if (!bParsed && !ParsePeriod(f.Get(nTail + 4), f.Get(nTail + 5), nStart, nEnd))
			{
				return;
			}
			bParsed = true;
			if (query.nTimeUs < nStart || query.nTimeUs >= nEnd)
			{
				continue;
			}
			const std::lock_guard<std::mutex>	guard(lock);
			Rank&								rank	= aRank[*pFrom];
			if (!rank.IsBetter(nStart, nOffset))
			{
				continue;
			}
			rank = { nStart, nOffset };
			SHsChannelMeta&	meta	= aMeta[*pFrom];
			meta.bFound		= true;
			meta.dLat		= ToNumber(f.Get(4));
			meta.dLon		= ToNumber(f.Get(5));
			meta.dElev		= ToNumber(f.Get(6));
			meta.dDepth		= ToNumber(f.Get(7));
			meta.dAzimuth	= ToNumber(f.Get(8));
			meta.dDip		= ToNumber(f.Get(9));
			meta.strSensor	= ToString(f.Range(CHANNEL_HEAD, nTail - 1));
			meta.strSensor.Replace('\t', ' ');
			meta.strSensor.Trim();
			meta.dSens		= ToNumber(f.Get(nTail));
			meta.dSensFreq	= ToNumber(f.Get(nTail + 1));
			meta.strUnit	= ToString(f.Get(nTail + 2));
			meta.nStartUs	= nStart;
			meta.nEndUs		= nEnd;
		}
	});
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsReadStationTable
// [機能]	観測点の表から、調べる観測点の行を読む
// [引数]	pszUtf8Path	: 表のファイル
//			aQuery		: 調べる観測点
//			aMeta		: 結果。aQuery と同じ数
//			nThreads	: スレッド数。0 は自動
// [戻値]	true:成功、false:開けない、読めない、メモリ不足
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsReadStationTable(const char* pszUtf8Path, const CHsArray<SHsStationQuery>& aQuery,
	CHsArray<SHsStationMeta>& aMeta, int nThreads)
{
	CQueryIndex<SHsStationQuery>	index;
	CHsArray<Rank>					aRank;
	aMeta.RemoveAll();
	if (!aMeta.SetSize(aQuery.GetSize()) || !aRank.SetSize(aQuery.GetSize()) || !index.Create(aQuery))
	{
		return false;
	}
	std::mutex	lock;
	return ScanFile(pszUtf8Path, nThreads, [&](std::string_view line, int64_t nOffset)
	{
		const int64_t*	pFrom	= nullptr;
		const int64_t*	pTo		= nullptr;
		Fields			f;
		if (!index.Find(line, pFrom, pTo) || !f.Split(line) || f.nCount < STATION_HEAD + 1 + STATION_TAIL)
		{
			return;
		}
		const int	nTail	= f.nCount - STATION_TAIL;
		int64_t		nStart	= 0;
		int64_t		nEnd	= 0;
		if (!ParsePeriod(f.Get(nTail), f.Get(nTail + 1), nStart, nEnd))
		{
			return;
		}
		for (; pFrom < pTo; ++pFrom)
		{
			const SHsStationQuery&	query	= aQuery[*pFrom];
			if (query.nTimeUs < nStart || query.nTimeUs >= nEnd)
			{
				continue;
			}
			const std::lock_guard<std::mutex>	guard(lock);
			Rank&								rank	= aRank[*pFrom];
			if (!rank.IsBetter(nStart, nOffset))
			{
				continue;
			}
			rank = { nStart, nOffset };
			SHsStationMeta&	meta	= aMeta[*pFrom];
			meta.bFound		= true;
			meta.dLat		= ToNumber(f.Get(2));
			meta.dLon		= ToNumber(f.Get(3));
			meta.dElev		= ToNumber(f.Get(4));
			meta.strName	= ToString(f.Range(STATION_HEAD, nTail - 1));
			meta.strName.Replace('\t', ' ');
			meta.strName.Trim();
			meta.nStartUs	= nStart;
			meta.nEndUs		= nEnd;
		}
	});
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsReadEventTable
// [機能]	イベントの表から、期間の中で一番大きい地震を読む
// [引数]	pszUtf8Path	: 表のファイル
//			nFromUs		: 発生の日時の下限(含む)
//			nToUs		: 同じく上限(含む)
//			event		: 結果。bFound が false なら初期値
//			bFound		: 期間の中の地震があれば true
//			nThreads	: スレッド数。0 は自動
// [戻値]	true:成功、false:開けない、読めない、メモリ不足
// [備考]	日時、緯度、経度、マグニチュードの読めない行は使わない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsReadEventTable(const char* pszUtf8Path, int64_t nFromUs, int64_t nToUs, SHsEvent& event, bool& bFound,
	int nThreads)
{
	event	= SHsEvent();
	bFound	= false;
	int64_t		nBest	= 0;		// 選んだ行の位置
	std::mutex	lock;
	return ScanFile(pszUtf8Path, nThreads, [&](std::string_view line, int64_t nOffset)
	{
		Fields	f;
		if (!f.Split(line) || f.nCount < EVENT_MIN)
		{
			return;
		}
		const std::string_view	time	= f.Get(1);
		SHsEvent				item;
		if (!HsParseIsoTime(time.data(), static_cast<int64_t>(time.size()), item.nTimeUs)
			|| item.nTimeUs < nFromUs || item.nTimeUs > nToUs)
		{
			return;
		}
		item.dLat	= ToNumber(f.Get(2));
		item.dLon	= ToNumber(f.Get(3));
		item.dDepth	= ToNumber(f.Get(4));
		item.dMag	= ToNumber(f.Get(10));
		if (std::isnan(item.dLat) || std::isnan(item.dLon) || std::isnan(item.dMag))
		{
			return;
		}
		const std::lock_guard<std::mutex>	guard(lock);
		if (bFound && (item.dMag < event.dMag || (item.dMag == event.dMag && nOffset > nBest)))
		{
			return;
		}
		item.strTime	= ToString(time);
		if (f.nCount > EVENT_NAME)
		{
			item.strName = ToString(f.Get(EVENT_NAME));
		}
		event	= item;
		nBest	= nOffset;
		bFound	= true;
	});
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsParseIsoTime
// [機能]	ISO 8601 の日時を読む
// [引数]	pText	: 文字列
//			nLength	: byte 数。負なら '\0' まで
//			nTimeUs	: 1601/01/01 からのマイクロ秒
// [戻値]	true:成功、false:形が違うか、値が範囲外
// [備考]	うるう秒の 60 も受け付けて、次の分の 0 秒と同じになる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsParseIsoTime(const char* pText, int64_t nLength, int64_t& nTimeUs)
{
	if (!pText)
	{
		return false;
	}
	std::string_view	s(pText, nLength < 0 ? std::strlen(pText) : static_cast<size_t>(nLength));
	s = Trim(s);
	if (!s.empty() && s.back() == 'Z')
	{
		s.remove_suffix(1);
	}
	// 秒まで=======================================================================================
	constexpr std::string_view	FORM	= "0000-00-00T00:00:00";		// 0 は数字
	if (s.size() < FORM.size())
	{
		return false;
	}
	int		an[6]	= {};
	int		nPart	= 0;
	for (size_t i = 0; i < FORM.size(); ++i)
	{
		if (FORM[i] != '0')
		{
			if (s[i] != FORM[i])
			{
				return false;
			}
			++nPart;
		}
		else if (s[i] >= '0' && s[i] <= '9')
		{
			an[nPart] = an[nPart] * 10 + (s[i] - '0');
		}
		else
		{
			return false;
		}
	}
	// 秒未満=======================================================================================
	int64_t	nMicro	= 0;
	if (s.size() > FORM.size())
	{
		if (s[FORM.size()] != '.')
		{
			return false;
		}
		int64_t	nUnit	= 100000;
		for (size_t i = FORM.size() + 1; i < s.size(); ++i)
		{
			if (s[i] < '0' || s[i] > '9')
			{
				return false;
			}
			nMicro	+= (s[i] - '0') * nUnit;
			nUnit	/= 10;
		}
	}
	// 値の範囲と、日数=============================================================================
	const int	nYear	= an[0];
	const int	nMonth	= an[1];
	const int	nDay	= an[2];
	const bool	bLeap	= nYear % 4 == 0 && (nYear % 100 != 0 || nYear % 400 == 0);
	constexpr int	MONTH_TOP[13]	= { 0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334, 365 };
	if (nYear < 1601 || nMonth < 1 || nMonth > 12 || an[3] > 23 || an[4] > 59 || an[5] > 60 || nDay < 1
		|| nDay > MONTH_TOP[nMonth] - MONTH_TOP[nMonth - 1] + (bLeap && nMonth == 2 ? 1 : 0))
	{
		return false;
	}
	const int64_t	y		= nYear - 1601;
	const int64_t	nDays	= y * 365 + y / 4 - y / 100 + y / 400 + MONTH_TOP[nMonth - 1]
		+ (bLeap && nMonth > 2 ? 1 : 0) + nDay - 1;
	nTimeUs = nDays * DAY_US + (int64_t{ an[3] } * 3600 + an[4] * 60 + an[5]) * 1000000 + nMicro;
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsNormalizeUnit
// [機能]	単位の表記をそろえる
// [引数]	pszUnit	: 単位。nullptr は空
// [戻値]	そろえた表記。表にないものはそのまま
// [備考]	大文字小文字で意味の変わるもの(pA と Pa、S と s、C)は、紛れない書き方だけを直す
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString HsNormalizeUnit(const char* pszUnit)
{
	// 比べる書き方(大文字小文字は区別しない)と、直した後
	static constexpr const char*	TABLE[][2]	=
	{
		{ "m/s", "m/s" }, { "m/sec", "m/s" },
		{ "m/s**2", "m/s2" }, { "m/s^2", "m/s2" }, { "m/s2", "m/s2" }, { "m/s/s", "m/s2" }, { "m/(s**2)", "m/s2" },
		{ "m/(s^2)", "m/s2" }, { "m/sec**2", "m/s2" },
		{ "m", "m" }, { "meter", "m" }, { "meters", "m" }, { "mm", "mm" },
		{ "nm/s", "nm/s" }, { "nm/sec", "nm/s" }, { "nm/s**2", "nm/s2" }, { "nm/s^2", "nm/s2" },
		{ "mm/s**2", "mm/s2" }, { "mm/s^2", "mm/s2" },
		{ "pa", "Pa" }, { "pascal", "Pa" }, { "pascals", "Pa" }, { "hpa", "hPa" }, { "hectopascal", "hPa" },
		{ "hectopascals", "hPa" }, { "kpa", "kPa" }, { "kilopascal", "kPa" }, { "kilopascals", "kPa" },
		{ "mbar", "mbar" }, { "millibar", "mbar" },
		{ "v", "V" }, { "volt", "V" }, { "volts", "V" }, { "millivolt", "mV" }, { "millivolts", "mV" },
		{ "a", "A" }, { "ampere", "A" }, { "amperes", "A" },
		{ "count", "count" }, { "counts", "count" },
		{ "celsius", "degC" }, { "degc", "degC" }, { "\xC2\xB0" "c", "degC" },
		{ "%", "%" }, { "percent", "%" }, { "deg", "deg" }, { "degree", "deg" }, { "degrees", "deg" },
		{ "sec", "s" }, { "second", "s" }, { "rad", "rad" }, { "radian", "rad" }, { "radians", "rad" },
		{ "rad/s", "rad/s" },
	};
	CHsString	str(pszUnit);
	str.Trim();
	if (str == "pA")		// ピコアンペア
	{
		return str;
	}
	for (const auto& pair : TABLE)
	{
		if (str.CompareNoCase(pair[0]) == 0)
		{
			return CHsString(pair[1]);
		}
	}
	return str;
}
