//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ取込み）
//	ファイル名	:	HsReadNETCDF.cpp
//	目的		:	NetCDF(classic、64bit offset、CDF5、NetCDF-4)の取込み。
//					時間の次元を持つ数値の変数を、格子点ごとに1チャンネルにする。時間軸は CF の規約に従う。
//					NetCDF の C API はスレッド安全でないので、呼び出しは呼び出し元のスレッドだけで行う
//	作成		:	2026/12/28	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <type_traits>

#include <netcdf.h>
#include <netcdf_filter.h>
#include <netcdf_mem.h>

#include "import/HsImportCfg.h"
#include "import/HsImportCommon.h"
#include "import/HsImportOld.h"
#include "lib/HsMeas/HsDateTime.h"
#include "lib/base/HsConv.h"
#include "lib/base/HsFile.h"
#include "lib/base/HsParallel.h"

namespace
{
	constexpr int64_t	STEPS_MAX		= INT32_MAX;			// ステップ数の上限
	constexpr int64_t	SAT_MAX			= INT64_MAX / 4;		// 掛け算の飽和の値
	constexpr int64_t	BLOCK_BYTES		= 8 << 20;				// 1回に読む大きさの目安 [byte]
	constexpr int64_t	BLOCK_MAX		= 128 << 20;			// 1回に読む大きさの上限 [byte]
	constexpr int64_t	CACHE_MIN		= 4 << 20;				// 変数のチャンクのキャッシュの下限 [byte]
	constexpr int64_t	CACHE_MAX		= 512 << 20;			// 変数のチャンクのキャッシュの上限 [byte]
	constexpr size_t	ATT_MAX			= 1 << 16;				// 読む属性の要素数の上限
	constexpr int		GROUPS_MAX		= 4096;					// たどるグループの数の上限
	constexpr int64_t	VARS_MAX		= 100000;				// 調べる変数の数の上限
	constexpr int		MISSING_FIRST	= 31;					// 1つに1ビットを割り当てる欠測の値の数。残りは最後のビットを共有する
	constexpr int		LABEL_MAX		= 256;					// 観測点名などの byte 数の上限
	constexpr int64_t	VALUES_PER_THREAD	= 1 << 18;			// スレッドを増やす目安の点数
	constexpr int64_t	DAY_SEC			= 86400;				// 1日の秒数
	constexpr double	START_LIMIT		= 4.0e11;				// 開始日時にできる基準からの秒数の上限
	constexpr double	GRID_TOLERANCE	= 0.01;					// 等間隔とみなすずれ(間隔に対する割合)
	constexpr int64_t	GRID_EXPAND_MAX	= 4;					// 抜けを格子に並べるときの、ステップ数の倍率の上限
	constexpr int64_t	GREGORIAN_JDN	= 2299161;				// グレゴリオ暦の最初の日(1582/10/15)のユリウス通日

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	暦の種類
	//-----------------------------------------------------------------------------------------------------------------
	enum class ECalendar
	{
		Standard,			// standard, gregorian(1582/10/15 より前はユリウス暦)
		Proleptic,			// proleptic_gregorian
		Julian,				// julian
		NoLeap,				// noleap, 365_day
		AllLeap,			// all_leap, 366_day
		Day360				// 360_day
	};

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	時間の変数の units と calendar を解釈した結果
	//-----------------------------------------------------------------------------------------------------------------
	struct TimeUnit
	{
		int64_t		nNum		= 1;					// 1単位の秒数は nNum / nDen
		int64_t		nDen		= 1;
		bool		bValid		= false;				// true:単位を解釈できた
		bool		bDate		= false;				// true:基準の日時がある
		bool		bZone		= false;				// true:タイムゾーンの表記がある
		bool		bExtra		= false;				// true:基準の日時の後ろに解釈できない文字がある
		bool		bZoneRead	= false;				// true:タイムゾーンの表記を、UTC との差に読めた
		bool		bZoneConv	= false;				// true:時間帯を直せる暦
		int			nZoneSec	= 0;					// 表記の UTC との差 [秒]。bZoneRead のとき
		int64_t		nRefSec		= 0;					// 基準の日時。暦の起点の日からの秒数
		double		dRefFrac	= 0.0;					// 基準の日時の秒未満
		ECalendar	eCalendar	= ECalendar::Standard;	// 暦
		CHsString	strZone;							// タイムゾーンの表記
	};

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	cfg の内容。文字列は UTF-8
	//-----------------------------------------------------------------------------------------------------------------
	struct Settings
	{
		CHsString		strTimeDim;						// 時間の次元の指定。空なら自動
		CHsString		strTimeVar;						// 時間の変数の指定。空なら自動
		CHsStringArray	astrInclude;					// 読む変数。空ならすべて
		CHsStringArray	astrExclude;					// 除く変数
		CHsStringArray	astrRange;						// Range の行の値
		int64_t			nMaxChannels	= 1024;			// チャンネル数の上限
		int64_t			nMaxSizeMB		= 4096;			// 展開後の大きさの上限 [MiB]
		CHsString		strDataTimeZone;				// 時間帯の表記がないときの時間帯。空なら UTC
	};

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	次元
	//-----------------------------------------------------------------------------------------------------------------
	struct Dim
	{
		int			nId			= -1;					// 次元の ID(ファイルの中で一意)
		int			nGroup		= 0;					// 定義のあるグループ
		CHsString	strName;							// 名前
		CHsString	strFull;							// "group/name"
		int64_t		nLen		= 0;					// 長さ
		bool		bUnlimited	= false;				// true:UNLIMITED
	};

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	変数
	//-----------------------------------------------------------------------------------------------------------------
	struct Var
	{
		int				nGroup	= 0;					// グループ
		int				nId		= 0;					// 変数の ID(グループの中)
		int				nType	= 0;					// NC_xxx
		CHsString		strName;						// 名前
		CHsString		strPrefix;						// グループの "a/b/"。一番上は空
		CHsIntArray		anDim;							// 次元の番号(File::aDim の添字)
	};

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	ファイルの構成
	//-----------------------------------------------------------------------------------------------------------------
	struct File
	{
		int				nId		= -1;					// ncid
		CHsArray<Dim>	aDim;
		CHsArray<Var>	aVar;
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	開いた NetCDF のファイルを、抜けるときに必ず閉じる
	// [備考]	コピー禁止
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CHsNcFile
	{
	public:
		CHsNcFile() = default;
		~CHsNcFile()
		{
			if (m_nId >= 0)
			{
				nc_close(m_nId);
			}
		}
		CHsNcFile(const CHsNcFile&) = delete;
		CHsNcFile& operator=(const CHsNcFile&) = delete;

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CHsNcFile::Open
		// [機能]	読込み用に開く
		// [引数]	pszUtf8Path	: ファイルのパス(UTF-8)
		// [戻値]	NetCDF の結果
		// [備考]	Windows の NetCDF はパスを ANSI のコードページとして扱い、NetCDF-4 と classic で変換も違うので、
		//			ASCII でないパスは Shift_JIS、UTF-8 の順に試し、それでも開けなければ全部を読んで開く
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		int Open(const char* pszUtf8Path)
		{
#ifdef _WIN32
			bool	bAscii	= true;
			for (const char* p = pszUtf8Path; *p != '\0'; ++p)
			{
				bAscii = bAscii && static_cast<uint8_t>(*p) < 0x80;
			}
			if (bAscii)
			{
				return TryOpen(pszUtf8Path);
			}
			bool			bLossy	= false;
			const CHsString	strSjis	= CHsConv::Utf8ToSjis(pszUtf8Path, &bLossy);
			if (!bLossy && TryOpen(strSjis) == NC_NOERR)
			{
				return NC_NOERR;
			}
			int	nStatus	= TryOpen(pszUtf8Path);		// ANSI のコードページが UTF-8 のとき
			if (nStatus == NC_NOERR)
			{
				return nStatus;
			}
			CHsFile	file;
			if (!file.OpenRead(pszUtf8Path))
			{
				return nStatus;
			}
			const int64_t	nSize	= file.GetSize();
			if (nSize <= 0 || !m_abFile.SetSize(nSize))
			{
				return nSize > 0 ? NC_ENOMEM : nStatus;
			}
			if (file.Read(m_abFile.GetData(), nSize) != nSize)
			{
				return nStatus;
			}
			int	nId	= -1;
			nStatus = nc_open_mem("memory.nc", NC_NOWRITE, static_cast<size_t>(nSize), m_abFile.GetData(), &nId);
			if (nStatus == NC_NOERR)
			{
				m_nId = nId;
			}
			return nStatus;
#else
			return TryOpen(pszUtf8Path);
#endif
		}
		int GetId() const	{ return m_nId;		}

	private:
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CHsNcFile::TryOpen
		// [機能]	nc_open で開く
		// [引数]	pszPath	: ライブラリに渡すパス
		// [戻値]	NetCDF の結果
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		int TryOpen(const char* pszPath)
		{
			int			nId		= -1;
			const int	nStatus	= nc_open(pszPath, NC_NOWRITE, &nId);
			if (nStatus == NC_NOERR)
			{
				m_nId = nId;
			}
			return nStatus;
		}

		int				m_nId	= -1;		// ncid。開いていなければ -1
		CHsByteArray	m_abFile;			// メモリから開くときの内容。閉じるまで保つ
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MulSat
	// [機能]	飽和する掛け算
	// [引数]	a, b	: 0 以上の値
	// [戻値]	積。SAT_MAX を超えるときは SAT_MAX
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int64_t MulSat(int64_t a, int64_t b)
	{
		return b != 0 && a > SAT_MAX / b ? SAT_MAX : a * b;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ResultOf
	// [機能]	NetCDF の失敗を取込みの結果にする
	// [引数]	nStatus	: NetCDF の結果
	// [戻値]	NoMemory か Corrupt
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	EHsImportResult ResultOf(int nStatus)
	{
		return nStatus == NC_ENOMEM ? EHsImportResult::NoMemory : EHsImportResult::Corrupt;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ToFloatSafe
	// [機能]	double を float にする
	// [引数]	d	: 値
	// [戻値]	float の値。範囲外は無限大
	// [備考]	範囲外の変換は未定義なので、調べてから変換する
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	float ToFloatSafe(double d)
	{
		if (d > FLT_MAX)
		{
			return std::numeric_limits<float>::infinity();
		}
		if (d < -FLT_MAX)
		{
			return -std::numeric_limits<float>::infinity();
		}
		return static_cast<float>(d);
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	classic の形式のヘッダーを順に読む(大きい端が先)。失敗したら bOk が false になる
	//-----------------------------------------------------------------------------------------------------------------
	struct ClassicHeader
	{
		CHsFile		file;
		int64_t		nSize	= 0;		// ファイルの大きさ
		int			nWidth	= 4;		// 個数の幅。CDF5 は 8
		bool		bOk		= true;

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	ClassicHeader::Read
		// [機能]	nBytes(4 か 8)の非負の整数を読む
		// [引数]	nBytes	: byte 数
		// [戻値]	読んだ値。SAT_MAX を超える値は SAT_MAX
		// [備考]	読めなければ bOk を false にする
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		int64_t Read(int nBytes)
		{
			uint8_t	ab[8]	= {};
			bOk = bOk && file.Read(ab, nBytes) == nBytes;
			uint64_t	n	= 0;
			for (int i = 0; i < nBytes; ++i)
			{
				n = n << 8 | ab[i];
			}
			return n > static_cast<uint64_t>(SAT_MAX) ? SAT_MAX : static_cast<int64_t>(n);
		}
		int64_t Count()		{ return Read(nWidth);	}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	ClassicHeader::Skip
		// [機能]	4byte 境界まで詰めた nBytes を飛ばす
		// [引数]	nBytes	: 詰める前の byte 数
		// [戻値]	なし
		// [備考]	ファイルより大きければ bOk を false にする
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void Skip(int64_t nBytes)
		{
			bOk = bOk && nBytes >= 0 && nBytes <= nSize && file.Seek((nBytes + 3) / 4 * 4, SEEK_CUR);
		}
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	ClassicHeader::List
		// [機能]	並びの印と個数を読む
		// [引数]	nTag	: 次元(0x0A)、変数(0x0B)、属性(0x0C)の印
		// [戻値]	個数。失敗は 0
		// [備考]	空の並びは印も 0。1個は 4byte 以上あるので、ファイルに入らない個数は失敗
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		int64_t List(int64_t nTag)
		{
			const int64_t	nRead	= Read(4);
			const int64_t	n		= Count();
			bOk = bOk && ((nRead == nTag && n <= nSize / 4) || (nRead == 0 && n == 0));
			return bOk ? n : 0;
		}
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	ClassicHeader::SkipName
		// [機能]	名前を飛ばす
		// [引数]	なし
		// [戻値]	なし
		// [備考]	長さがライブラリの上限を超えるものは失敗にする(超えるとライブラリが異常終了する)
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void SkipName()
		{
			const int64_t	n	= Count();
			bOk = bOk && n > 0 && n <= NC_MAX_NAME;
			Skip(n);
		}
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	ClassicHeader::TypeSize
		// [機能]	型の番号を読み、1要素の大きさを返す
		// [引数]	なし
		// [戻値]	大きさ。分からない型は 0
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		int64_t TypeSize()
		{
			static constexpr int	SIZES[]	= { 0, 1, 1, 2, 4, 4, 8, 1, 2, 4, 8, 8 };
			const int64_t	n	= Read(4);
			bOk = bOk && n > 0 && n < (nWidth == 8 ? static_cast<int64_t>(std::size(SIZES)) : 7);		// 7 以降は CDF5 だけ
			return bOk ? SIZES[n] : 0;
		}
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	ClassicHeader::SkipAttributes
		// [機能]	属性の並びを飛ばす
		// [引数]	なし
		// [戻値]	なし
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void SkipAttributes()
		{
			for (int64_t i = List(0x0C); i > 0 && bOk; --i)
			{
				SkipName();
				const int64_t	nType	= TypeSize();
				Skip(MulSat(Count(), nType));
			}
		}
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	IsClassicValid
	// [機能]	classic の形式のヘッダーが正しく、ヘッダーの示すデータが全部あるかを調べる
	// [引数]	pszUtf8Path	: ファイルのパス(UTF-8)
	// [戻値]	正しければ true
	// [備考]	ライブラリは壊れたヘッダーで異常終了することがあり、途中で切れたファイルの足りない分は 0 で返すので、
	//			ライブラリで開く前にここで調べる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool IsClassicValid(const char* pszUtf8Path)
	{
		ClassicHeader	head;
		if (!head.file.OpenRead(pszUtf8Path))
		{
			return false;
		}
		head.nSize = head.file.GetSize();
		const int64_t	nVersion	= head.Read(4) & 0xFF;
		head.nWidth = nVersion == 5 ? 8 : 4;
		const int64_t		nRecords	= head.Count();
		const bool			bStreaming	= nRecords == (head.nWidth == 4 ? static_cast<int64_t>(UINT32_MAX) : SAT_MAX);
		CHsArray<int64_t>	anLen;
		for (int64_t i = head.List(0x0A); i > 0 && head.bOk; --i)
		{
			head.SkipName();
			anLen.Add(head.Count());
		}
		head.SkipAttributes();
		int64_t	nEnd		= 0;		// 固定の長さの変数の終わり
		int64_t	nLastEnd	= 0;		// レコードの変数の、最初のレコードの終わり
		int64_t	nRecSize	= 0;
		int64_t	nRecVars	= 0;
		int64_t	nOneSize	= 0;		// レコードの変数が1つのときは詰めない
		for (int64_t i = head.List(0x0B); i > 0 && head.bOk; --i)
		{
			head.SkipName();
			int64_t			nValues	= 1;
			bool			bRecord	= false;
			const int64_t	nDims	= head.Count();
			head.bOk = head.bOk && nDims <= NC_MAX_VAR_DIMS;
			for (int64_t d = nDims; d > 0 && head.bOk; --d)
			{
				const int64_t	nDim	= head.Count();
				head.bOk = head.bOk && nDim < anLen.GetSize();
				if (head.bOk)
				{
					bRecord	= bRecord || anLen[nDim] == 0;
					nValues	= anLen[nDim] == 0 ? nValues : MulSat(nValues, anLen[nDim]);
				}
			}
			head.SkipAttributes();
			const int64_t	nBytes	= MulSat(nValues, head.TypeSize());
			head.Count();				// vsize は大きい変数で正しくないので使わない
			const int64_t	nBegin	= head.Read(nVersion == 1 ? 4 : 8);
			const int64_t	nVarEnd	= nBytes > SAT_MAX - nBegin ? SAT_MAX : nBegin + nBytes;
			if (bRecord)
			{
				++nRecVars;
				nOneSize	= nBytes;
				nRecSize	= std::min(SAT_MAX, nRecSize + std::min(SAT_MAX / 2, (nBytes + 3) / 4 * 4));
				nLastEnd	= std::max(nLastEnd, nVarEnd);
			}
			else
			{
				nEnd = std::max(nEnd, nVarEnd);
			}
		}
		if (nRecVars > 0 && !bStreaming && nRecords > 0)
		{
			const int64_t	nSkip	= MulSat(nRecords - 1, nRecVars == 1 ? nOneSize : nRecSize);
			nEnd = std::max(nEnd, nSkip > SAT_MAX - nLastEnd ? SAT_MAX : nSkip + nLastEnd);
		}
		return head.bOk && nEnd <= head.nSize;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Signature
	// [機能]	先頭の内容から NetCDF か HDF5 かを調べる
	// [引数]	pszUtf8Path	: ファイルのパス(UTF-8)
	//			bClassic	: classic の形式(CDF)かの出力先
	// [戻値]	Ok:NetCDF か HDF5、Unsupported:それ以外、OpenError など
	// [備考]	HDF5 の印は 0、512、1024、2048 … の位置にある(user block の分)
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	EHsImportResult Signature(const char* pszUtf8Path, bool& bClassic)
	{
		static constexpr uint8_t	HDF5_SIGN[8]	= { 0x89, 'H', 'D', 'F', '\r', '\n', 0x1A, '\n' };
		CHsFile	file;
		if (!file.OpenRead(pszUtf8Path))
		{
			return EHsImportResult::OpenError;
		}
		const int64_t	nSize	= file.GetSize();
		if (nSize < 0)
		{
			return EHsImportResult::ReadError;
		}
		uint8_t	ab[8]	= {};
		for (int64_t nPos = 0; nPos + 8 <= nSize; nPos = nPos == 0 ? 512 : nPos * 2)
		{
			if (!file.Seek(nPos) || file.Read(ab, 8) != 8)
			{
				return EHsImportResult::ReadError;
			}
			if (nPos == 0 && std::memcmp(ab, "CDF", 3) == 0 && (ab[3] == 1 || ab[3] == 2 || ab[3] == 5))
			{
				bClassic = true;
				return EHsImportResult::Ok;
			}
			if (std::memcmp(ab, HDF5_SIGN, 8) == 0)
			{
				bClassic = false;
				return EHsImportResult::Ok;
			}
		}
		return EHsImportResult::Unsupported;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SizeOfType
	// [機能]	型の1要素の大きさを返す
	// [引数]	nType	: NetCDF の型
	// [戻値]	大きさ。数値でなければ 0
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int SizeOfType(int nType)
	{
		switch (nType)
		{
		case NC_BYTE:
		case NC_UBYTE:		return 1;
		case NC_SHORT:
		case NC_USHORT:		return 2;
		case NC_INT:
		case NC_UINT:
		case NC_FLOAT:		return 4;
		case NC_DOUBLE:
		case NC_INT64:
		case NC_UINT64:		return 8;
		}
		return 0;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Dispatch
	// [機能]	型に応じた型の値を引数にして func を呼ぶ
	// [引数]	nType	: NetCDF の型
	//			func	: 型の値を受け取る関数
	// [戻値]	なし
	// [備考]	数値でない型は何もしない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	template <class FUNC>
	void Dispatch(int nType, FUNC&& func)
	{
		switch (nType)
		{
		case NC_BYTE:		func(int8_t{});		break;
		case NC_UBYTE:		func(uint8_t{});	break;
		case NC_SHORT:		func(int16_t{});	break;
		case NC_USHORT:		func(uint16_t{});	break;
		case NC_INT:		func(int32_t{});	break;
		case NC_UINT:		func(uint32_t{});	break;
		case NC_FLOAT:		func(float{});		break;
		case NC_DOUBLE:		func(double{});		break;
		case NC_INT64:		func(int64_t{});	break;
		case NC_UINT64:		func(uint64_t{});	break;
		}
	}

	//	属性===========================================================================================

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TextAtt
	// [機能]	文字列の属性を読む
	// [引数]	nGroup	: グループ
	//			nVar	: 変数。NC_GLOBAL はグループの属性
	//			pszName	: 属性の名前
	// [戻値]	内容。ないときと文字列でないときは空
	// [備考]	NC_STRING は最初の1個。末尾の NUL と空白は除く
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	CHsString TextAtt(int nGroup, int nVar, const char* pszName)
	{
		nc_type		nType	= 0;
		size_t		nLen	= 0;
		CHsString	str;
		if (nc_inq_att(nGroup, nVar, pszName, &nType, &nLen) != NC_NOERR || nLen == 0 || nLen > ATT_MAX)
		{
			return str;
		}
		if (nType == NC_CHAR)
		{
			CHsArray<char>	ac;
			if (ac.SetSize(static_cast<int64_t>(nLen) + 1) && nc_get_att_text(nGroup, nVar, pszName, ac.GetData()) == NC_NOERR)
			{
				str = ac.GetData();
			}
		}
		else if (nType == NC_STRING)
		{
			CHsArray<char*>	apsz;
			if (apsz.SetSize(static_cast<int64_t>(nLen)) && nc_get_att_string(nGroup, nVar, pszName, apsz.GetData()) == NC_NOERR)
			{
				str = apsz[0];
				nc_free_string(nLen, apsz.GetData());
			}
		}
		str.Trim();
		return str;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	NumberAtt
	// [機能]	数値の属性を TYPE の配列で読む
	// [引数]	nGroup	: グループ
	//			nVar	: 変数
	//			pszName	: 属性の名前
	//			nVarType: 変数の型(_Unsigned を反映する前)
	//			bUnsigned: true:変数を符号なしとして扱う
	//			aValue	: 出力先。TYPE で表せない値は入れない
	//			eRound	: 整数の型で整数でない値の扱い。-1:切り捨て、0:捨てる、1:切り上げ
	// [戻値]	true:属性がある
	// [備考]	変数と同じ型の属性は bit の並びのまま TYPE にする(_Unsigned のため)
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	template <class TYPE>
	bool NumberAtt(int nGroup, int nVar, const char* pszName, int nVarType, CHsArray<TYPE>& aValue, int eRound)
	{
		aValue.RemoveAll();
		nc_type	nType	= 0;
		size_t	nLen	= 0;
		if (nc_inq_att(nGroup, nVar, pszName, &nType, &nLen) != NC_NOERR || SizeOfType(nType) == 0 || nLen == 0
			|| nLen > ATT_MAX)
		{
			return false;
		}
		const int64_t	n	= static_cast<int64_t>(nLen);
		if (nType == nVarType && SizeOfType(nType) == static_cast<int>(sizeof(TYPE)))
		{
			if (!aValue.SetSize(n) || nc_get_att(nGroup, nVar, pszName, aValue.GetData()) != NC_NOERR)
			{
				aValue.RemoveAll();
			}
			return true;
		}
		if constexpr (std::is_integral_v<TYPE> && sizeof(TYPE) == 8)
		{
			// 64bit の整数は double を通すと値が変わる
			if (nType == NC_INT64 || nType == NC_UINT64)
			{
				CHsInt64Array	an;
				if (an.SetSize(n) && nc_get_att(nGroup, nVar, pszName, an.GetData()) == NC_NOERR)
				{
					for (int64_t i = 0; i < n; ++i)
					{
						aValue.Add(static_cast<TYPE>(an[i]));
					}
				}
				return true;
			}
		}
		CHsDoubleArray	ad;
		if (!ad.SetSize(n) || nc_get_att_double(nGroup, nVar, pszName, ad.GetData()) != NC_NOERR)
		{
			return true;
		}
		for (int64_t i = 0; i < n; ++i)
		{
			double	d	= ad[i];
			if constexpr (std::is_floating_point_v<TYPE>)
			{
				if constexpr (std::is_same_v<TYPE, float>)
				{
					aValue.Add(ToFloatSafe(d));
				}
				else
				{
					aValue.Add(d);
				}
			}
			else
			{
				if (eRound < 0)
				{
					d = std::floor(d);
				}
				else if (eRound > 0)
				{
					d = std::ceil(d);
				}
				// 符号付きの属性で与えた、符号なしの変数の値
				if (std::is_unsigned_v<TYPE> && d < 0 && d >= -std::ldexp(1.0, static_cast<int>(sizeof(TYPE)) * 8 - 1))
				{
					d += std::ldexp(1.0, static_cast<int>(sizeof(TYPE)) * 8);
				}
				const double	dTop	= std::ldexp(1.0, static_cast<int>(sizeof(TYPE)) * 8 - (std::is_signed_v<TYPE> ? 1 : 0));
				const double	dLow	= std::is_signed_v<TYPE> ? -dTop : 0.0;
				if (d >= dTop)
				{
					if (eRound < 0)
					{
						aValue.Add(std::numeric_limits<TYPE>::max());
					}
				}
				else if (d < dLow)
				{
					if (eRound > 0)
					{
						aValue.Add(std::numeric_limits<TYPE>::lowest());
					}
				}
				else if (d == std::floor(d))
				{
					aValue.Add(static_cast<TYPE>(d));
				}
			}
		}
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	DoubleAtt
	// [機能]	数値の属性の最初の値を返す
	// [引数]	nGroup	: グループ
	//			nVar	: 変数
	//			pszName	: 属性の名前
	//			dDefault	: 属性がないときの値
	// [戻値]	属性の値か dDefault
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double DoubleAtt(int nGroup, int nVar, const char* pszName, double dDefault)
	{
		CHsDoubleArray	ad;
		return NumberAtt<double>(nGroup, nVar, pszName, NC_NAT, ad, 0) && !ad.IsEmpty() ? ad[0] : dDefault;
	}

	//	欠測===========================================================================================

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ToBits
	// [機能]	値の bit の並びを 64bit の整数にする
	// [引数]	v	: 値
	// [戻値]	bit の並び
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	template <class TYPE>
	uint64_t ToBits(TYPE v)
	{
		uint64_t	n	= 0;
		std::memcpy(&n, &v, sizeof(v));
		return n;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FromBits
	// [機能]	ToBits の逆
	// [引数]	n	: bit の並び
	// [戻値]	値
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	template <class TYPE>
	TYPE FromBits(uint64_t n)
	{
		TYPE	v;
		std::memcpy(&v, &n, sizeof(v));
		return v;
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	欠測の条件。値は変数の型の bit の並び
	//-----------------------------------------------------------------------------------------------------------------
	struct Mask
	{
		CHsArray<uint64_t>	anMissing;				// _FillValue、missing_value、既定の fill。MISSING_FIRST 番目からは値の順
		uint64_t			nLow		= 0;		// 有効範囲の下限(含む)
		uint64_t			nHigh		= 0;		// 有効範囲の上限(含む)
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MakeMask
	// [機能]	変数の属性から、欠測の条件を作る
	// [引数]	var			: 変数
	//			mask		: 出力先
	// [戻値]	なし
	// [備考]	TYPE は _Unsigned を反映した型。_FillValue がなければ、8bit を除いて NetCDF の既定の fill を欠測にする。
	//			valid_range があれば、valid_min と valid_max は使わない。NaN は読むときに欠測にする
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	template <class TYPE>
	void MakeMask(const Var& var, Mask& mask)
	{
		TYPE			vLow	= std::numeric_limits<TYPE>::lowest();
		TYPE			vHigh	= std::numeric_limits<TYPE>::max();
		if constexpr (std::is_floating_point_v<TYPE>)
		{
			vLow	= -std::numeric_limits<TYPE>::infinity();
			vHigh	= std::numeric_limits<TYPE>::infinity();
		}
		CHsArray<TYPE>	a;
		if (NumberAtt(var.nGroup, var.nId, "valid_range", var.nType, a, 0) && a.GetSize() >= 2)
		{
			vLow	= a[0];
			vHigh	= a[1];
		}
		else
		{
			// 整数でない境界は内側へ丸める
			if (NumberAtt(var.nGroup, var.nId, "valid_min", var.nType, a, 1) && !a.IsEmpty())
			{
				vLow = a[0];
			}
			if (NumberAtt(var.nGroup, var.nId, "valid_max", var.nType, a, -1) && !a.IsEmpty())
			{
				vHigh = a[0];
			}
		}
		if constexpr (std::is_floating_point_v<TYPE>)
		{
			// NaN の境界は制限なし
			vLow	= vLow == vLow ? vLow : -std::numeric_limits<TYPE>::infinity();
			vHigh	= vHigh == vHigh ? vHigh : std::numeric_limits<TYPE>::infinity();
		}
		mask.nLow	= ToBits(vLow);
		mask.nHigh	= ToBits(vHigh);
		const auto	Add	= [&mask](const CHsArray<TYPE>& aValue)
		{
			for (int64_t i = 0; i < aValue.GetSize(); ++i)
			{
				if (aValue[i] == aValue[i])		// NaN はいつも欠測で、並べ替えもできない
				{
					mask.anMissing.Add(ToBits(aValue[i]));
				}
			}
		};
		if (NumberAtt(var.nGroup, var.nId, "_FillValue", var.nType, a, 0))
		{
			Add(a);
		}
		else if (sizeof(TYPE) > 1)
		{
			// 既定の fill は、ファイルの型のもの。_Unsigned は bit の並びのまま
			uint64_t	nBits	= 0;
			switch (var.nType)
			{
			case NC_SHORT:	nBits = ToBits(static_cast<int16_t>(NC_FILL_SHORT));		break;
			case NC_USHORT:	nBits = ToBits(static_cast<uint16_t>(NC_FILL_USHORT));		break;
			case NC_INT:	nBits = ToBits(static_cast<int32_t>(NC_FILL_INT));			break;
			case NC_UINT:	nBits = ToBits(static_cast<uint32_t>(NC_FILL_UINT));		break;
			case NC_FLOAT:	nBits = ToBits(static_cast<float>(NC_FILL_FLOAT));			break;
			case NC_DOUBLE:	nBits = ToBits(static_cast<double>(NC_FILL_DOUBLE));		break;
			case NC_INT64:	nBits = ToBits(static_cast<int64_t>(NC_FILL_INT64));		break;
			case NC_UINT64:	nBits = ToBits(static_cast<uint64_t>(NC_FILL_UINT64));		break;
			}
			mask.anMissing.Add(nBits);
		}
		if (NumberAtt(var.nGroup, var.nId, "missing_value", var.nType, a, 0))
		{
			Add(a);
		}
		if (mask.anMissing.GetSize() > MISSING_FIRST)
		{
			uint64_t* const	p	= mask.anMissing.GetData();
			std::sort(p + MISSING_FIRST, p + mask.anMissing.GetSize(),
				[](uint64_t a, uint64_t b) { return FromBits<TYPE>(a) < FromBits<TYPE>(b); });
		}
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	Mask を型の値にしたもの。元の Mask を指すので、それより長く使わない
	//-----------------------------------------------------------------------------------------------------------------
	template <class TYPE>
	struct TypedMask
	{
		TYPE			aValue[MISSING_FIRST]	= {};
		int				nCount					= 0;
		const uint64_t*	pRest					= nullptr;		// 残りの欠測の値。値の順
		const uint64_t*	pRestEnd				= nullptr;
		TYPE			vLow					= {};
		TYPE			vHigh					= {};

		explicit TypedMask(const Mask& mask)
			: vLow(FromBits<TYPE>(mask.nLow)), vHigh(FromBits<TYPE>(mask.nHigh))
		{
			const int64_t	nSize	= mask.anMissing.GetSize();
			while (nCount < std::min<int64_t>(nSize, MISSING_FIRST))
			{
				aValue[nCount] = FromBits<TYPE>(mask.anMissing[nCount]);
				++nCount;
			}
			if (nSize > MISSING_FIRST)
			{
				pRest		= mask.anMissing.GetData() + MISSING_FIRST;
				pRestEnd	= mask.anMissing.GetData() + nSize;
			}
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	TypedMask::IsMissing
		// [機能]	欠測かを調べる
		// [引数]	v	: 記録値
		//			nBit	: 一致した欠測の値のビットの出力先
		// [戻値]	欠測なら true
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		bool IsMissing(TYPE v, uint32_t& nBit) const
		{
			nBit = 0;
			for (int i = 0; i < nCount; ++i)
			{
				if (v == aValue[i])
				{
					nBit = 1u << i;
					return true;
				}
			}
			if (pRest)
			{
				const uint64_t*	p	= std::lower_bound(pRest, pRestEnd, v,
					[](uint64_t nBits, TYPE x) { return FromBits<TYPE>(nBits) < x; });
				if (p != pRestEnd && FromBits<TYPE>(*p) == v)
				{
					nBit = 1u << MISSING_FIRST;
					return true;
				}
			}
			if constexpr (std::is_floating_point_v<TYPE>)
			{
				if (v != v)
				{
					return true;
				}
			}
			return v < vLow || v > vHigh;
		}
	};

	//	cfg ===========================================================================================

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	LoadSettings
	// [機能]	NETCDF.cfg を読む。ファイルがなければ既定のまま
	// [引数]	pszUtf8Path	: データファイルのパス(UTF-8)
	//			pszCfgDir	: cfg を探すフォルダー。nullptr 可
	//			set			: 出力先
	// [戻値]	読込みの結果
	// [備考]	解釈できない行は無視する
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	EHsImportResult LoadSettings(const char* pszUtf8Path, const char* pszCfgDir, Settings& set)
	{
		CHsByteArray			abCfg;
		const EHsImportResult	eResult	= HsImportLoadCfg(pszUtf8Path, pszCfgDir, "NETCDF.cfg", abCfg);
		if (eResult != EHsImportResult::Ok)
		{
			return eResult;
		}
		CHsImportLineReader	reader;
		reader.OpenMemory(abCfg.GetData(), abCfg.GetSize());
		CHsString	strLine;
		bool		bSetting	= false;		// true:[SETTING] の中
		while (reader.ReadRawLine(strLine))
		{
			CHsString	str	= HsImportTrim(strLine);
			str = HsImportTrim(CHsConv::SjisToUtf8(str.GetData(), str.GetLength()));
			if (str.IsEmpty() || str[0] == ';')
			{
				continue;
			}
			if (str[0] == '[')
			{
				bSetting = HsImportEqualNoCase(str, "[SETTING]");
				continue;
			}
			// 値の後の ';' からはコメント----------------------------------------------------------
			const int		nComment	= str.Find(';');
			const CHsString	strItem		= nComment >= 0 ? str.Left(nComment) : str;
			const int		nEqual		= strItem.Find('=');
			if (!bSetting || nEqual < 0)
			{
				continue;
			}
			const CHsString	strKey		= HsImportTrim(strItem.Left(nEqual));
			const CHsString	strValue	= HsImportTrim(strItem.Mid(nEqual + 1));
			const auto		AddList		= [&strValue](CHsStringArray& astr)
			{
				for (int i = 0; i < strValue.GetFieldCount(','); ++i)
				{
					const CHsString	strName	= HsImportTrim(strValue.GetField(',', i));
					if (!strName.IsEmpty())
					{
						astr.Add(strName);
					}
				}
			};
			if (HsImportEqualNoCase(strKey, "TimeDim"))
			{
				set.strTimeDim = strValue;
			}
			else if (HsImportEqualNoCase(strKey, "TimeVar"))
			{
				set.strTimeVar = strValue;
			}
			else if (HsImportEqualNoCase(strKey, "DataTimeZone"))
			{
				set.strDataTimeZone = strValue;
			}
			else if (HsImportEqualNoCase(strKey, "Include"))
			{
				AddList(set.astrInclude);
			}
			else if (HsImportEqualNoCase(strKey, "Exclude"))
			{
				AddList(set.astrExclude);
			}
			else if (HsImportEqualNoCase(strKey, "Range") && !strValue.IsEmpty())
			{
				set.astrRange.Add(strValue);
			}
			else if (HsImportEqualNoCase(strKey, "MaxChannels") || HsImportEqualNoCase(strKey, "MaxSizeMB"))
			{
				const double	d	= HsImportDouble(strValue);
				if (d >= 1.0)
				{
					(HsImportEqualNoCase(strKey, "MaxSizeMB") ? set.nMaxSizeMB : set.nMaxChannels)
						= static_cast<int64_t>(std::min(d, 1048576.0));
				}
			}
		}
		return EHsImportResult::Ok;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MatchAny
	// [機能]	一覧のどれかのワイルドカードに一致するかを調べる
	// [引数]	astrPattern	: ワイルドカードの一覧
	//			str	: 調べる文字列
	// [戻値]	一致すれば true
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool MatchAny(const CHsStringArray& astrPattern, const CHsString& str)
	{
		for (int64_t i = 0; i < astrPattern.GetSize(); ++i)
		{
			if (HsImportMatch(astrPattern[i], str))
			{
				return true;
			}
		}
		return false;
	}

	//	構成===========================================================================================

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ScanFile
	// [機能]	全部のグループの次元と変数を集める
	// [引数]	file	: nId を設定して渡す
	// [戻値]	読込みの結果
	// [備考]	グループは上から順(幅優先)。変数の次元は、そのグループか上のグループのもの
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	EHsImportResult ScanFile(File& file)
	{
		CHsIntArray		anGroup;
		CHsStringArray	astrPrefix;
		anGroup.Add(file.nId);
		astrPrefix.Add("");
		char	szName[NC_MAX_NAME + 1]	= {};
		for (int64_t g = 0; g < anGroup.GetSize(); ++g)
		{
			const int		nGroup		= anGroup[g];
			const CHsString	strPrefix	= astrPrefix[g];
			// 子のグループ-------------------------------------------------------------------------
			int	nCount	= 0;
			if (nc_inq_grps(nGroup, &nCount, nullptr) == NC_NOERR && nCount > 0)
			{
				CHsIntArray	an;
				if (nCount > GROUPS_MAX - anGroup.GetSize() || !an.SetSize(nCount))
				{
					return EHsImportResult::Corrupt;
				}
				int	nStatus	= nc_inq_grps(nGroup, &nCount, an.GetData());
				for (int i = 0; i < nCount && nStatus == NC_NOERR; ++i)
				{
					nStatus = nc_inq_grpname(an[i], szName);
					anGroup.Add(an[i]);
					astrPrefix.Add(strPrefix + szName + "/");
				}
				if (nStatus != NC_NOERR)
				{
					return ResultOf(nStatus);
				}
			}
			// 次元---------------------------------------------------------------------------------
			int	nStatus	= nc_inq_dimids(nGroup, &nCount, nullptr, 0);
			if (nStatus != NC_NOERR || nCount < 0 || nCount > VARS_MAX)
			{
				return ResultOf(nStatus);
			}
			CHsIntArray	anId;
			if (!anId.SetSize(std::max(nCount, 1)))
			{
				return EHsImportResult::NoMemory;
			}
			nStatus = nc_inq_dimids(nGroup, &nCount, anId.GetData(), 0);
			int			nUnlimited	= 0;
			CHsIntArray	anUnlimited;
			if (nc_inq_unlimdims(nGroup, &nUnlimited, nullptr) == NC_NOERR && nUnlimited > 0 && anUnlimited.SetSize(nUnlimited))
			{
				nc_inq_unlimdims(nGroup, &nUnlimited, anUnlimited.GetData());
			}
			for (int i = 0; i < nCount && nStatus == NC_NOERR; ++i)
			{
				Dim		dim;
				size_t	nLen	= 0;
				nStatus = nc_inq_dim(nGroup, anId[i], szName, &nLen);
				dim.nId			= anId[i];
				dim.nGroup		= nGroup;
				dim.strName		= szName;
				dim.strFull		= strPrefix + szName;
				dim.nLen		= static_cast<int64_t>(std::min<uint64_t>(nLen, SAT_MAX));
				for (int64_t k = 0; k < anUnlimited.GetSize(); ++k)
				{
					dim.bUnlimited = dim.bUnlimited || anUnlimited[k] == anId[i];
				}
				if (file.aDim.Add(dim) < 0)
				{
					return EHsImportResult::NoMemory;
				}
			}
			if (nStatus != NC_NOERR)
			{
				return ResultOf(nStatus);
			}
			// 変数---------------------------------------------------------------------------------
			nStatus = nc_inq_varids(nGroup, &nCount, nullptr);
			if (nStatus != NC_NOERR || nCount < 0 || nCount > VARS_MAX - file.aVar.GetSize())
			{
				return ResultOf(nStatus);
			}
			if (!anId.SetSize(std::max(nCount, 1)))
			{
				return EHsImportResult::NoMemory;
			}
			nStatus = nc_inq_varids(nGroup, &nCount, anId.GetData());
			for (int i = 0; i < nCount && nStatus == NC_NOERR; ++i)
			{
				Var		var;
				nc_type	nType	= 0;
				int		nDims	= 0;
				var.nGroup		= nGroup;
				var.nId			= anId[i];
				var.strPrefix	= strPrefix;
				nStatus = nc_inq_var(nGroup, var.nId, szName, &nType, &nDims, nullptr, nullptr);
				if (nStatus != NC_NOERR || nDims < 0 || nDims > NC_MAX_VAR_DIMS)
				{
					break;
				}
				var.strName	= szName;
				var.nType	= nType;
				CHsIntArray	anDimId;
				if (!anDimId.SetSize(std::max(nDims, 1)))
				{
					return EHsImportResult::NoMemory;
				}
				nStatus = nc_inq_vardimid(nGroup, var.nId, anDimId.GetData());
				bool	bKnown	= nStatus == NC_NOERR;
				for (int d = 0; d < nDims && bKnown; ++d)
				{
					int64_t	k	= file.aDim.GetSize() - 1;
					while (k >= 0 && file.aDim[k].nId != anDimId[d])
					{
						--k;
					}
					bKnown = k >= 0;
					var.anDim.Add(static_cast<int>(k));
				}
				if (bKnown && file.aVar.Add(var) < 0)
				{
					return EHsImportResult::NoMemory;
				}
			}
			if (nStatus != NC_NOERR)
			{
				return ResultOf(nStatus);
			}
		}
		return EHsImportResult::Ok;
	}

	//	時間===========================================================================================

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	UnitSeconds
	// [機能]	時間の単位の名前を秒数(分数)にする
	// [引数]	str		: 単位の名前
	//			unit	: nNum と nDen の出力先
	// [戻値]	true:知っている単位
	// [備考]	月と年は扱わない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool UnitSeconds(const CHsString& str, TimeUnit& unit)
	{
		struct Name
		{
			const char*	psz;
			int64_t		nNum;
			int64_t		nDen;
		};
		static constexpr Name	NAMES[]	=
		{
			{ "weeks", 604800, 1 }, { "week", 604800, 1 },
			{ "days", 86400, 1 }, { "day", 86400, 1 }, { "d", 86400, 1 },
			{ "hours", 3600, 1 }, { "hour", 3600, 1 }, { "hrs", 3600, 1 }, { "hr", 3600, 1 }, { "h", 3600, 1 },
			{ "minutes", 60, 1 }, { "minute", 60, 1 }, { "mins", 60, 1 }, { "min", 60, 1 },
			{ "seconds", 1, 1 }, { "second", 1, 1 }, { "secs", 1, 1 }, { "sec", 1, 1 }, { "s", 1, 1 },
			{ "milliseconds", 1, 1000 }, { "millisecond", 1, 1000 }, { "msecs", 1, 1000 }, { "msec", 1, 1000 }, { "ms", 1, 1000 },
			{ "microseconds", 1, 1000000 }, { "microsecond", 1, 1000000 }, { "usecs", 1, 1000000 }, { "usec", 1, 1000000 },
			{ "us", 1, 1000000 }, { "\xC2\xB5s", 1, 1000000 },
			{ "nanoseconds", 1, 1000000000 }, { "nanosecond", 1, 1000000000 }, { "nsecs", 1, 1000000000 },
			{ "nsec", 1, 1000000000 }, { "ns", 1, 1000000000 },
		};
		for (const Name& name : NAMES)
		{
			if (str.CompareNoCase(name.psz) == 0)
			{
				unit.nNum = name.nNum;
				unit.nDen = name.nDen;
				return true;
			}
		}
		return false;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ToJdn
	// [機能]	グレゴリオ暦かユリウス暦の日付をユリウス通日にする
	// [引数]	nYear, nMonth, nDay	: 日付。年は 0 以上
	//			bGregorian	: グレゴリオ暦なら true
	// [戻値]	ユリウス通日
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int64_t ToJdn(int64_t nYear, int nMonth, int nDay, bool bGregorian)
	{
		const int64_t	a	= (14 - nMonth) / 12;
		const int64_t	y	= nYear + 4800 - a;
		const int64_t	m	= nMonth + 12 * a - 3;
		const int64_t	n	= nDay + (153 * m + 2) / 5 + 365 * y + y / 4;
		return bGregorian ? n - y / 100 + y / 400 - 32045 : n - 32083;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ToDayNumber
	// [機能]	年月日を、暦の起点からの日数にする
	// [引数]	eCalendar	: 暦
	//			nYear, nMonth, nDay	: 日付
	// [戻値]	日数
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int64_t ToDayNumber(ECalendar eCalendar, int nYear, int nMonth, int nDay)
	{
		static constexpr int	CUM[12]	= { 0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334 };
		switch (eCalendar)
		{
		case ECalendar::Standard:
			return ToJdn(nYear, nMonth, nDay, nYear * 10000 + nMonth * 100 + nDay >= 15821015);
		case ECalendar::Proleptic:	return ToJdn(nYear, nMonth, nDay, true);
		case ECalendar::Julian:		return ToJdn(nYear, nMonth, nDay, false);
		case ECalendar::NoLeap:		return int64_t{ 365 } * nYear + CUM[nMonth - 1] + nDay - 1;
		case ECalendar::AllLeap:	return int64_t{ 366 } * nYear + CUM[nMonth - 1] + (nMonth > 2 ? 1 : 0) + nDay - 1;
		case ECalendar::Day360:		return int64_t{ 360 } * nYear + (nMonth - 1) * 30 + nDay - 1;
		}
		return 0;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FromDayNumber
	// [機能]	日数を年月日にする(ToDayNumber の逆)
	// [引数]	eCalendar	: 暦
	//			nDays	: 日数。0 以上
	//			nYear, nMonth, nDay	: 日付の出力先
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void FromDayNumber(ECalendar eCalendar, int64_t nDays, int64_t& nYear, int& nMonth, int& nDay)
	{
		if (eCalendar == ECalendar::Day360)
		{
			nYear	= nDays / 360;
			nMonth	= static_cast<int>(nDays % 360 / 30) + 1;
			nDay	= static_cast<int>(nDays % 30) + 1;
			return;
		}
		if (eCalendar == ECalendar::NoLeap || eCalendar == ECalendar::AllLeap)
		{
			const bool	bAll	= eCalendar == ECalendar::AllLeap;
			const int	nLen	= bAll ? 366 : 365;
			nYear	= nDays / nLen;
			int	nRest	= static_cast<int>(nDays % nLen);
			const int	aLen[12]	= { 31, bAll ? 29 : 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
			for (nMonth = 0; nMonth < 11 && nRest >= aLen[nMonth]; ++nMonth)
			{
				nRest -= aLen[nMonth];
			}
			++nMonth;
			nDay = nRest + 1;
			return;
		}
		const bool	bGregorian	= eCalendar == ECalendar::Proleptic
									|| (eCalendar == ECalendar::Standard && nDays >= GREGORIAN_JDN);
		int64_t	b	= 0;
		int64_t	c	= nDays + 32082;
		if (bGregorian)
		{
			const int64_t	a	= nDays + 32044;
			b	= (4 * a + 3) / 146097;
			c	= a - 146097 * b / 4;
		}
		const int64_t	d	= (4 * c + 3) / 1461;
		const int64_t	e	= c - 1461 * d / 4;
		const int64_t	m	= (5 * e + 2) / 153;
		nDay	= static_cast<int>(e - (153 * m + 2) / 5) + 1;
		nMonth	= static_cast<int>(m + 3 - 12 * (m / 10));
		nYear	= 100 * b + d - 4800 + m / 10;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ReadDigits
	// [機能]	数字を nMax 桁まで読む
	// [引数]	p	: 読む位置。読んだ分だけ進む
	//			nMax	: 桁数の上限
	//			nValue	: 値の出力先
	// [戻値]	1桁もなければ false
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool ReadDigits(const char*& p, int nMax, int& nValue)
	{
		int	n	= 0;
		for (nValue = 0; n < nMax && *p >= '0' && *p <= '9'; ++n, ++p)
		{
			nValue = nValue * 10 + (*p - '0');
		}
		return n > 0;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ReadZoneOffset
	// [機能]	units の時間帯の表記を、UTC との差にする
	// [引数]	p		: 基準の日時の後ろの、空白を除いた残り全部
	//			nSec	: UTC との差 [秒] の出力先
	// [戻値]	true:読めた。空や、ほかの文字が残るときは false
	// [備考]	"Z"、"UTC"、"GMT" は 0。差は "+9"、"+09:00"、"-3:30"、"+0900"、"9:00" の形で、前に UTC か GMT を
	//			付けてもよい。符号のない形は ':' が要る。±18:00 まで
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool ReadZoneOffset(const char* p, int& nSec)
	{
		const auto	Space	= [&p] { while (*p == ' ' || *p == '\t') { ++p; } };
		const auto	Count	= [&p]
		{
			int	n	= 0;
			while (p[n] >= '0' && p[n] <= '9')
			{
				++n;
			}
			return n;
		};
		if (*p == 'Z')
		{
			++p;
			Space();
			nSec = 0;
			return *p == '\0';
		}
		if (std::strncmp(p, "UTC", 3) == 0 || std::strncmp(p, "GMT", 3) == 0)
		{
			p += 3;
			Space();
			if (*p == '\0')
			{
				nSec = 0;
				return true;
			}
		}
		const char	cSign	= *p;
		const bool	bSign	= cSign == '+' || cSign == '-';
		if (bSign)
		{
			++p;
		}
		const int	nDigits	= Count();
		int			nHour	= 0;
		int			nMin	= 0;
		if (nDigits == 0 || nDigits == 3 || !ReadDigits(p, 4, nHour))
		{
			return false;
		}
		if (nDigits == 4)
		{
			if (!bSign)
			{
				return false;
			}
			nMin	= nHour % 100;
			nHour	/= 100;
		}
		else if (*p == ':')
		{
			++p;
			if (Count() != 2 || !ReadDigits(p, 2, nMin))
			{
				return false;
			}
		}
		else if (!bSign)
		{
			return false;
		}
		Space();
		if (*p != '\0' || nMin > 59 || nHour * 60 + nMin > 18 * 60)
		{
			return false;
		}
		nSec = (cSign == '-' ? -1 : 1) * (nHour * 60 + nMin) * 60;
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ParseTimeUnit
	// [機能]	units と calendar の属性を解釈する
	// [引数]	strUnits	: "<単位> since <日時>" か "<単位>"
	//			strCalendar	: 暦の名前。空は standard
	// [戻値]	結果。単位が分からなければ bValid が false
	// [備考]	日時は ISO の形で、時分秒は省略できる。タイムゾーンは、表記と UTC との差を残す(換算は SetStart)。
	//			知らない暦は proleptic_gregorian として日付を表す
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	TimeUnit ParseTimeUnit(const CHsString& strUnits, const CHsString& strCalendar)
	{
		TimeUnit	unit;
		struct Calendar
		{
			const char*	psz;
			ECalendar	eCalendar;
		};
		static constexpr Calendar	CALENDARS[]	=
		{
			{ "standard", ECalendar::Standard }, { "gregorian", ECalendar::Standard },
			{ "proleptic_gregorian", ECalendar::Proleptic }, { "julian", ECalendar::Julian },
			{ "noleap", ECalendar::NoLeap }, { "365_day", ECalendar::NoLeap },
			{ "all_leap", ECalendar::AllLeap }, { "366_day", ECalendar::AllLeap }, { "360_day", ECalendar::Day360 },
		};
		unit.eCalendar = strCalendar.IsEmpty() ? ECalendar::Standard : ECalendar::Proleptic;
		bool	bKnown	= strCalendar.IsEmpty();		// true:知っている暦の名前
		for (const Calendar& item : CALENDARS)
		{
			if (strCalendar.CompareNoCase(item.psz) == 0)
			{
				unit.eCalendar	= item.eCalendar;
				bKnown			= true;
			}
		}
		unit.bZoneConv = bKnown && (unit.eCalendar == ECalendar::Standard || unit.eCalendar == ECalendar::Proleptic);
		// 単位と "since"---------------------------------------------------------------------------
		const char*	p		= strUnits.GetData();
		const auto	Space	= [&p] { while (*p == ' ' || *p == '\t') { ++p; } };
		const auto	Word	= [&p, &Space]
		{
			Space();
			const char*	pTop	= p;
			while (*p != '\0' && *p != ' ' && *p != '\t')
			{
				++p;
			}
			return CHsString(pTop, static_cast<int>(p - pTop));
		};
		unit.bValid = UnitSeconds(Word(), unit);
		if (!unit.bValid)
		{
			return unit;
		}
		const CHsString	strSince	= Word();
		if (strSince.CompareNoCase("since") != 0)
		{
			unit.bValid = strSince.IsEmpty();
			return unit;
		}
		// 日付と時刻-------------------------------------------------------------------------------
		Space();
		int	nYear	= 0;
		int	nMonth	= 0;
		int	nDay	= 0;
		int	nHour	= 0;
		int	nMin	= 0;
		int	nSec	= 0;
		if (!ReadDigits(p, 4, nYear) || *p++ != '-' || !ReadDigits(p, 2, nMonth) || *p++ != '-' || !ReadDigits(p, 2, nDay)
			|| nMonth < 1 || nMonth > 12 || nDay < 1 || nDay > 31)
		{
			unit.bValid = false;
			return unit;
		}
		if (*p == 'T' || *p == 't')
		{
			++p;
		}
		Space();
		const char*	pTime	= p;
		if (ReadDigits(p, 2, nHour) && (*p == ':' || *p == '\0' || *p == ' ' || *p == 'Z'))
		{
			if (*p == ':' && ++p && ReadDigits(p, 2, nMin) && *p == ':' && ++p && ReadDigits(p, 2, nSec) && *p == '.')
			{
				double	dScale	= 0.1;
				for (++p; *p >= '0' && *p <= '9'; ++p, dScale *= 0.1)
				{
					unit.dRefFrac += (*p - '0') * dScale;
				}
			}
		}
		else
		{
			p		= pTime;		// 時刻がなく、タイムゾーンだけ
			nHour	= 0;
		}
		if (nHour > 24 || nMin > 59 || nSec > 61)
		{
			unit.bValid = false;
			return unit;
		}
		// タイムゾーン-----------------------------------------------------------------------------
		Space();
		const char*	pZone	= p;
		if (*p == 'Z')
		{
			++p;
		}
		else if (std::strncmp(p, "UTC", 3) == 0 || std::strncmp(p, "GMT", 3) == 0)
		{
			p += 3;
		}
		if (*p == '+' || *p == '-' || (p == pZone && *p >= '0' && *p <= '9'))
		{
			if (*p == '+' || *p == '-')
			{
				++p;
			}
			int	n	= 0;
			if (ReadDigits(p, 4, n) && *p == ':')
			{
				++p;
				ReadDigits(p, 2, n);
			}
		}
		if (p != pZone)
		{
			unit.bZone		= true;
			unit.strZone	= CHsString(pZone, static_cast<int>(p - pZone));
		}
		Space();
		unit.bExtra		= *p != '\0';
		unit.bZoneRead	= ReadZoneOffset(pZone, unit.nZoneSec);
		unit.bDate		= true;
		unit.nRefSec	= ToDayNumber(unit.eCalendar, nYear, nMonth, nDay) * DAY_SEC + nHour * 3600 + nMin * 60 + nSec;
		return unit;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	IsSinceUnit
	// [機能]	変数の units が "since" を持つ時間の単位かを調べる
	// [引数]	var	: 変数
	// [戻値]	そうなら true
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool IsSinceUnit(const Var& var)
	{
		const TimeUnit	unit	= ParseTimeUnit(TextAtt(var.nGroup, var.nId, "units"), "");
		return unit.bValid && unit.bDate;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	IsTimeAxisVar
	// [機能]	変数が時間の軸の属性を持つかを調べる
	// [引数]	var	: 変数
	// [戻値]	axis="T" か standard_name="time" なら true
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool IsTimeAxisVar(const Var& var)
	{
		return TextAtt(var.nGroup, var.nId, "axis") == "T" || TextAtt(var.nGroup, var.nId, "standard_name") == "time";
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CoordinateVar
	// [機能]	次元の座標変数を探す
	// [引数]	file	: ファイルの構成
	//			nDim	: 次元
	// [戻値]	次元と同じ名前で、その次元だけを持つ、同じグループの数値の変数。なければ -1
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int64_t CoordinateVar(const File& file, int64_t nDim)
	{
		for (int64_t i = 0; i < file.aVar.GetSize(); ++i)
		{
			const Var&	var	= file.aVar[i];
			if (var.anDim.GetSize() == 1 && var.anDim[0] == nDim && var.nGroup == file.aDim[nDim].nGroup
				//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
				// [関数]	TypedMask::SizeOfType
				// [機能]	型の1要素の大きさを返す
				// [引数]	nType	: NetCDF の型
				// [戻値]	大きさ。数値でなければ 0
				// [備考]	なし
				//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
				&& SizeOfType(var.nType) > 0 && var.strName == file.aDim[nDim].strName)
			{
				return i;
			}
		}
		return -1;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FindTime
	// [機能]	時間の次元と時間の変数を探す
	// [引数]	file	: ファイルの構成
	//			set		: cfg の内容
	//			nDim	: 時間の次元の出力先。なければ -1
	//			nVar	: 時間の変数の出力先。なければ -1
	// [戻値]	なし
	// [備考]	順は、cfg の指定、units が since の座標変数、since の1次元の変数、axis か standard_name の変数、
	//			UNLIMITED の次元、名前が time などの次元。同じ順位では UNLIMITED、名前が time のものを先にする
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void FindTime(const File& file, const Settings& set, int64_t& nDim, int64_t& nVar)
	{
		nDim	= -1;
		nVar	= -1;
		// cfg の指定-------------------------------------------------------------------------------
		int64_t	nCfgVar	= -1;
		for (int64_t i = 0; i < file.aVar.GetSize() && !set.strTimeVar.IsEmpty() && nCfgVar < 0; ++i)
		{
			const Var&	var	= file.aVar[i];
			if ((var.strPrefix + var.strName == set.strTimeVar || var.strName == set.strTimeVar)
				&& var.anDim.GetSize() == 1 && SizeOfType(var.nType) > 0)
			{
				nCfgVar = i;
			}
		}
		for (int64_t i = 0; i < file.aDim.GetSize() && !set.strTimeDim.IsEmpty() && nDim < 0; ++i)
		{
			if (file.aDim[i].strFull == set.strTimeDim || file.aDim[i].strName == set.strTimeDim)
			{
				nDim = i;
			}
		}
		if (nDim < 0 && nCfgVar >= 0)
		{
			nDim = file.aVar[nCfgVar].anDim[0];
		}
		// 自動。cfg で次元が決まっていれば、その次元の時間の変数だけを探す-------------------------
		constexpr int	TIERS		= 6;
		const int64_t	nFixed		= nDim;
		int				nBest		= TIERS * 4;
		for (int64_t d = 0; d < file.aDim.GetSize(); ++d)
		{
			if (nFixed >= 0 && d != nFixed)
			{
				continue;
			}
			const Dim&		dim		= file.aDim[d];
			const bool		bName	= dim.strName == "time" || dim.strName == "Time" || dim.strName == "TIME"
										|| dim.strName == "t";
			const int64_t	nCoord	= CoordinateVar(file, d);
			// 順位は 0:since の座標変数、1:since の変数、2:axis などの変数、3:UNLIMITED、4:名前
			int				nTier	= dim.bUnlimited ? 3 : bName ? 4 : TIERS - 1;
			int64_t			nFound	= nCoord;
			for (int64_t i = 0; i < file.aVar.GetSize(); ++i)
			{
				const Var&	var	= file.aVar[i];
				if (var.anDim.GetSize() != 1 || var.anDim[0] != d || SizeOfType(var.nType) == 0)
				{
					continue;
				}
				const int	n	= IsSinceUnit(var) ? (i == nCoord ? 0 : 1) : IsTimeAxisVar(var) ? 2 : TIERS;
				if (n < nTier || (n == nTier && i == nCoord))
				{
					nTier	= n;
					nFound	= i;
				}
			}
			const int	nRank	= nTier * 4 + (dim.bUnlimited ? 0 : 2) + (bName ? 0 : 1);
			if ((nTier < TIERS - 1 || d == nFixed) && nRank < nBest)
			{
				nBest	= nRank;
				nDim	= d;
				nVar	= nFound;
			}
		}
		if (nCfgVar >= 0 && file.aVar[nCfgVar].anDim[0] == nDim)
		{
			nVar = nCfgVar;
		}
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	時間の変数の値。整数の型は anValue、実数の型は adValue
	//-----------------------------------------------------------------------------------------------------------------
	struct TimeValues
	{
		bool			bInteger	= false;
		CHsInt64Array	anValue;
		CHsDoubleArray	adValue;

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	TimeValues::Offset
		// [機能]	0番の時刻との差を返す
		// [引数]	i	: 番号
		// [戻値]	差(単位の数)
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		double Offset(int64_t i) const
		{
			return bInteger ? static_cast<double>(static_cast<int64_t>(static_cast<uint64_t>(anValue[i])
				- static_cast<uint64_t>(anValue[0]))) : adValue[i] - adValue[0];
		}
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ReadTimeValues
	// [機能]	時間の変数の値を全部読む
	// [引数]	var		: 時間の変数
	//			nCount	: 点数
	//			values	: 出力先
	//			bMissing: 欠測の点があれば true を返す
	// [戻値]	読込みの結果
	// [備考]	scale_factor と add_offset があれば実数にする
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	EHsImportResult ReadTimeValues(const Var& var, int64_t nCount, TimeValues& values, bool& bMissing)
	{
		const double	dSlope		= DoubleAtt(var.nGroup, var.nId, "scale_factor", 1.0);
		const double	dOffset		= DoubleAtt(var.nGroup, var.nId, "add_offset", 0.0);
		const bool		bScaled		= dSlope != 1.0 || dOffset != 0.0;
		values.bInteger	= var.nType != NC_FLOAT && var.nType != NC_DOUBLE && !bScaled;
		bMissing		= false;
		if (values.bInteger ? !values.anValue.SetSize(nCount) : !values.adValue.SetSize(nCount))
		{
			return EHsImportResult::NoMemory;
		}
		EHsImportResult	eResult	= EHsImportResult::Ok;
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	TimeValues::Dispatch
		// [機能]	型に応じた型の値を引数にして func を呼ぶ
		// [引数]	nType	: NetCDF の型
		//			func	: 型の値を受け取る関数
		// [戻値]	なし
		// [備考]	数値でない型は何もしない
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		Dispatch(var.nType, [&](auto type)
		{
			using TYPE = decltype(type);
			CHsArray<TYPE>	a;
			if (!a.SetSize(nCount))
			{
				eResult = EHsImportResult::NoMemory;
				return;
			}
			const size_t	nStart	= 0;
			const size_t	nLen	= static_cast<size_t>(nCount);
			const int		nStatus	= nc_get_vara(var.nGroup, var.nId, &nStart, &nLen, a.GetData());
			if (nStatus != NC_NOERR)
			{
				eResult = ResultOf(nStatus);
				return;
			}
			Mask	mask;
			MakeMask<TYPE>(var, mask);
			const TypedMask<TYPE>	typed(mask);
			for (int64_t i = 0; i < nCount; ++i)
			{
				uint32_t	nBit	= 0;
				bMissing = bMissing || typed.IsMissing(a[i], nBit);
				if (values.bInteger)
				{
					values.anValue[i] = static_cast<int64_t>(a[i]);
				}
				else
				{
					values.adValue[i] = static_cast<double>(a[i]) * dSlope + dOffset;
					bMissing = bMissing || !std::isfinite(values.adValue[i]);
				}
			}
		});
		return eResult;
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	時間軸
	//-----------------------------------------------------------------------------------------------------------------
	struct Axis
	{
		int64_t			nSource		= 0;		// ファイルの点数
		int64_t			nSteps		= 0;		// 出力のステップ数
		double			dPeriod		= 1.0;		// 周期 [s]
		CHsInt64Array	anStep;					// 抜けがあるときの、点の出力のステップ。空は同じ番号
		CHsDoubleArray	adElapsed;				// 不等間隔のときの経過時間 [s]。空は等間隔
		char			szStart[24]	= {};		// 開始日時。分からなければ空
		CHsString		strStart;				// 開始のコメント
		CHsString		strNote;				// 時間軸のコメント
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SetStart
	// [機能]	開始日時を作る
	// [引数]	unit		: 時間の単位
	//			values		: 時間の値
	//			strDataZone	: 表記がないときの時間帯(cfg)。空、local、読めない値は UTC
	//			pszTimeZone	: 開始日時を直す時間帯。nullptr か読めない指定は直さない
	//			axis		: 出力先
	// [戻値]	なし
	// [備考]	コメントの日時は、ファイルの暦とタイムゾーンのまま書く。開始日時だけを指定の時間帯にする(local は開始の
	//			日時の差)。直すのは standard と proleptic_gregorian の暦で、表記が読めるかないときだけ。直すと年が
	//			0～9999 を外れるときは直さない。実数の時刻の 1ms 未満の端数は秒に丸める
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void SetStart(const TimeUnit& unit, const TimeValues& values, const CHsString& strDataZone,
		const char* pszTimeZone, Axis& axis)
	{
		int64_t	nSec	= 0;
		double	dFrac	= 0.0;
		if (values.bInteger)
		{
			const int64_t	t	= values.anValue[0];
			if (std::fabs(static_cast<double>(t) * static_cast<double>(unit.nNum) / static_cast<double>(unit.nDen))
				> START_LIMIT)
			{
				return;
			}
			const int64_t	nRest	= t % unit.nDen * unit.nNum;
			nSec	= t / unit.nDen * unit.nNum + nRest / unit.nDen;
			dFrac	= static_cast<double>(nRest % unit.nDen) / static_cast<double>(unit.nDen);
		}
		else
		{
			const double	d	= values.adValue[0] * static_cast<double>(unit.nNum) / static_cast<double>(unit.nDen);
			if (!(std::fabs(d) <= START_LIMIT))
			{
				return;
			}
			nSec	= static_cast<int64_t>(std::floor(d));
			dFrac	= d - std::floor(d);
			if (dFrac < 0.001)
			{
				dFrac = 0.0;
			}
			else if (dFrac > 0.999)
			{
				dFrac = 0.0;
				++nSec;
			}
		}
		dFrac	+= unit.dRefFrac;
		nSec	+= unit.nRefSec + static_cast<int64_t>(std::floor(dFrac));
		dFrac	-= std::floor(dFrac);
		int64_t	nMicro	= std::llround(dFrac * 1.0e6);
		if (nMicro >= 1000000)
		{
			nMicro -= 1000000;
			++nSec;
		}
		if (nSec < 0)
		{
			return;
		}
		int64_t	nYear	= 0;
		int		nMonth	= 0;
		int		nDay	= 0;
		FromDayNumber(unit.eCalendar, nSec / DAY_SEC, nYear, nMonth, nDay);
		if (nYear < 0 || nYear > 9999)
		{
			return;
		}
		const auto	Format	= [&axis](int64_t nAt, int64_t nY, int nM, int nD)
		{
			const int	nTime	= static_cast<int>(nAt % DAY_SEC);
			std::snprintf(axis.szStart, sizeof(axis.szStart), "%04d/%02d/%02d-%02d:%02d:%02d", static_cast<int>(nY), nM,
				nD, nTime / 3600, nTime / 60 % 60, nTime % 60);
		};
		Format(nSec, nYear, nMonth, nDay);
		axis.strStart = CHsString("開始 ") + axis.szStart;
		if (nMicro != 0)
		{
			axis.strStart.AppendFormat(".%06d", static_cast<int>(nMicro));
		}
		if (unit.bZone)
		{
			axis.strStart += " (" + unit.strZone + ")";
		}
		// 開始日時を設定の時間帯にする-------------------------------------------------------------
		HsTimeZone	zone;
		const bool	bNoZone	= !unit.bZone && !unit.bExtra;		// true:時間帯の表記がない
		if (!pszTimeZone || !HsParseTimeZone(pszTimeZone, zone) || !unit.bZoneConv || (!unit.bZoneRead && !bNoZone))
		{
			return;
		}
		int	nSource	= unit.nZoneSec;		// ファイルの日時の、UTC との差 [秒]
		if (bNoZone)
		{
			HsTimeZone	data;
			nSource = HsParseTimeZone(strDataZone.GetData(), data) && !data.bLocal ? data.nOffsetMin * 60 : 0;
		}
		const int64_t	nUtc	= nSec - nSource;
		const int		nOffset	= HsZoneOffsetSec(zone, nUtc - ToDayNumber(unit.eCalendar, 1970, 1, 1) * DAY_SEC);
		const int64_t	nLocal	= nUtc + nOffset;
		if (nOffset == nSource || nLocal < 0)
		{
			return;
		}
		FromDayNumber(unit.eCalendar, nLocal / DAY_SEC, nYear, nMonth, nDay);
		if (nYear < 0 || nYear > 9999)
		{
			return;
		}
		Format(nLocal, nYear, nMonth, nDay);
		// +09:00 の形
		const auto	Zone	= [](int n)
		{
			CHsString	str;
			str.Format("%c%02d:%02d", n < 0 ? '-' : '+', std::abs(n) / 3600, std::abs(n) / 60 % 60);
			return str;
		};
		if (bNoZone)
		{
			axis.strStart += " (" + (nSource == 0 ? CHsString("UTC") : Zone(nSource)) + " とみなす)";
		}
		axis.strStart += " 時刻は" + Zone(nOffset) + (zone.bLocal ? " (local)" : "");
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Classify
	// [機能]	時刻の並びから、等間隔、抜けのある等間隔、不等間隔に分ける
	// [引数]	values		: 時間の値(2点以上)
	//			dUnitSec	: 1単位の秒数
	//			axis		: 出力先
	// [戻値]	読込みの結果
	// [備考]	どの点も格子との差が周期の1%未満なら等間隔。最小の間隔の整数倍に載り、ステップ数が
	//			元の4倍以下なら、抜けのある等間隔。それ以外は不等間隔
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	EHsImportResult Classify(const TimeValues& values, double dUnitSec, Axis& axis)
	{
		const int64_t	n		= axis.nSource;
		double			dMin	= DBL_MAX;
		bool			bRising	= true;
		for (int64_t i = 1; i < n && bRising; ++i)
		{
			const double	d	= values.Offset(i) - values.Offset(i - 1);
			bRising	= d > 0.0;
			dMin	= std::min(dMin, d);
		}
		if (bRising)
		{
			CHsInt64Array	anStep;
			if (!anStep.SetSize(n))
			{
				return EHsImportResult::NoMemory;
			}
			bool	bGrid	= true;
			for (int64_t i = 1; i < n && bGrid; ++i)
			{
				const double	k	= std::floor((values.Offset(i) - values.Offset(i - 1)) / dMin + 0.5);
				bGrid = k <= static_cast<double>(n * GRID_EXPAND_MAX);
				if (bGrid)
				{
					anStep[i] = anStep[i - 1] + std::max<int64_t>(1, static_cast<int64_t>(k));
					bGrid = anStep[i] < std::min(n * GRID_EXPAND_MAX, STEPS_MAX);
				}
			}
			const double	dPeriod	= bGrid ? values.Offset(n - 1) / static_cast<double>(anStep[n - 1]) : 0.0;
			for (int64_t i = 1; i < n && bGrid; ++i)
			{
				bGrid = std::fabs(values.Offset(i) - static_cast<double>(anStep[i]) * dPeriod) < GRID_TOLERANCE * dPeriod;
			}
			if (bGrid && std::isfinite(dPeriod * dUnitSec))
			{
				axis.dPeriod	= dPeriod * dUnitSec;
				axis.nSteps		= anStep[n - 1] + 1;
				if (axis.nSteps != n)
				{
					axis.strNote.Format("抜け %lldステップは欠測", static_cast<long long>(axis.nSteps - n));
					axis.anStep = std::move(anStep);
				}
				return EHsImportResult::Ok;
			}
		}
		// 不等間隔---------------------------------------------------------------------------------
		if (!axis.adElapsed.SetSize(n))
		{
			return EHsImportResult::NoMemory;
		}
		double	dLo	= 0.0;
		double	dHi	= 0.0;
		for (int64_t i = 0; i < n; ++i)
		{
			const double	d	= values.Offset(i) * dUnitSec;
			axis.adElapsed[i]	= d;
			dLo	= std::min(dLo, d);
			dHi	= std::max(dHi, d);
		}
		double	dPeriod	= std::fabs(axis.adElapsed[n - 1]) / static_cast<double>(n - 1);
		if (!(dPeriod > 0.0))
		{
			dPeriod = (dHi - dLo) / static_cast<double>(n - 1);
		}
		axis.dPeriod	= dPeriod > 0.0 && std::isfinite(dPeriod) ? dPeriod : 1.0;
		axis.strNote	= "不等間隔(経過時間を参照。周期は平均)";
		return EHsImportResult::Ok;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MakeAxis
	// [機能]	時間軸を作る
	// [引数]	file		: ファイルの構成
	//			nDim		: 時間の次元
	//			nVar		: 時間の変数。-1 はなし
	//			strDataZone	: 時間帯の表記がないときの時間帯(cfg)
	//			pszTimeZone	: 開始日時を直す時間帯。nullptr は直さない
	//			axis		: 出力先
	// [戻値]	読込みの結果
	// [備考]	時刻がない、解釈できない、欠測があるときは周期1秒
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	EHsImportResult MakeAxis(const File& file, int64_t nDim, int64_t nVar, const CHsString& strDataZone,
		const char* pszTimeZone, Axis& axis)
	{
		axis.nSource	= file.aDim[nDim].nLen;
		axis.nSteps		= axis.nSource;
		if (nVar < 0)
		{
			axis.strNote = "時刻の変数がないので周期1秒";
			return EHsImportResult::Ok;
		}
		const Var&		var			= file.aVar[nVar];
		const CHsString	strUnits	= TextAtt(var.nGroup, var.nId, "units");
		const CHsString	strCalendar	= TextAtt(var.nGroup, var.nId, "calendar");
		TimeUnit		unit		= ParseTimeUnit(strUnits, strCalendar);
		if (!unit.bValid && !strUnits.IsEmpty())
		{
			axis.strNote = "周期1秒(解釈できない時刻の単位: " + strUnits + ")";
			return EHsImportResult::Ok;
		}
		TimeValues		values;
		bool			bMissing	= false;
		EHsImportResult	eResult		= ReadTimeValues(var, axis.nSource, values, bMissing);
		if (eResult != EHsImportResult::Ok)
		{
			return eResult;
		}
		if (bMissing)
		{
			axis.strNote = "時刻に欠測があるので周期1秒";
			return EHsImportResult::Ok;
		}
		const double	dUnitSec	= static_cast<double>(unit.nNum) / static_cast<double>(unit.nDen);
		if (unit.bDate)
		{
			SetStart(unit, values, strDataZone, pszTimeZone, axis);
		}
		if (axis.nSource > 1)
		{
			eResult = Classify(values, dUnitSec, axis);
		}
		if (strUnits.IsEmpty())
		{
			axis.strNote = axis.strNote.IsEmpty() ? CHsString("時刻の単位がないので秒とする")
				: "時刻の単位がないので秒とする。" + axis.strNote;
		}
		if (unit.bDate && unit.eCalendar != ECalendar::Standard && unit.eCalendar != ECalendar::Proleptic)
		{
			axis.strStart += " 暦 " + strCalendar;
		}
		else if (unit.bDate && !strCalendar.IsEmpty() && unit.eCalendar == ECalendar::Proleptic
			&& strCalendar.CompareNoCase("proleptic_gregorian") != 0)
		{
			axis.strStart += " 暦 " + strCalendar;
		}
		if (unit.bExtra)
		{
			axis.strStart += " 単位 " + strUnits;
		}
		return eResult;
	}

	//	読む変数=======================================================================================

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	読む変数1つの配置
	//-----------------------------------------------------------------------------------------------------------------
	struct Plan
	{
		int64_t				nVar		= 0;		// File::aVar の添字
		int					nType		= 0;		// _Unsigned を反映した NC_xxx
		int					nTimePos	= 0;		// 次元の中の時間の位置
		CHsArray<size_t>	anStart;				// 読む範囲の始め(次元ごと)
		CHsArray<size_t>	anCount;				// 読む範囲の長さ(時間の次元は 1)
		CHsInt64Array		anSelect;				// 選んだ範囲の長さ(時間の次元は 1)
		int64_t				nPoints		= 0;		// 読む格子点の数(チャンネル数)
		int64_t				nAll		= 0;		// 選んだ範囲の格子点の数
		double				dSlope		= 1.0;		// scale_factor
		double				dOffset		= 0.0;		// add_offset
		bool				bNative		= false;	// true:ファイルの型のまま記録する
		int					nOutType	= 0;		// HS_TMD_TYPE_xxx
		int					nWidth		= 0;		// 1点の byte 数
		Mask				mask;					// 欠測の条件
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	EffectiveType
	// [機能]	_Unsigned の指定を反映した型を返す
	// [引数]	var	: 変数
	// [戻値]	NetCDF の型
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int EffectiveType(const Var& var)
	{
		const CHsString	str	= TextAtt(var.nGroup, var.nId, "_Unsigned");
		if (str.CompareNoCase("true") == 0)
		{
			switch (var.nType)
			{
			case NC_BYTE:	return NC_UBYTE;
			case NC_SHORT:	return NC_USHORT;
			case NC_INT:	return NC_UINT;
			case NC_INT64:	return NC_UINT64;
			}
		}
		else if (str.CompareNoCase("false") == 0)
		{
			switch (var.nType)
			{
			case NC_UBYTE:	return NC_BYTE;
			case NC_USHORT:	return NC_SHORT;
			case NC_UINT:	return NC_INT;
			case NC_UINT64:	return NC_INT64;
			}
		}
		return var.nType;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	WideType
	// [機能]	展開して記録するときの型を返す
	// [引数]	plan	: 読み方
	// [戻値]	TMD の型
	// [備考]	8bit と 16bit の整数と float は、換算がなければ R32 で正確に表せる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int WideType(const Plan& plan)
	{
		const bool	bExact	= plan.nType == NC_FLOAT || (plan.nType != NC_DOUBLE && SizeOfType(plan.nType) <= 2);
		return bExact && plan.dSlope == 1.0 && plan.dOffset == 0.0 ? HS_TMD_TYPE_R32 : HS_TMD_TYPE_R64;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SetOutType
	// [機能]	記録する型を決め、欠測の条件を作る
	// [引数]	var		: 変数
	//			plan	: nType を設定して渡す
	// [戻値]	なし
	// [備考]	8～32bit の整数は、換算を float にして分解能の1/100以上ずれなければ、そのままの型にする
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void SetOutType(const Var& var, Plan& plan)
	{
		plan.dSlope		= DoubleAtt(var.nGroup, var.nId, "scale_factor", 1.0);
		plan.dOffset	= DoubleAtt(var.nGroup, var.nId, "add_offset", 0.0);
		if (!std::isfinite(plan.dSlope) || plan.dSlope == 0.0)
		{
			plan.dSlope = 1.0;
		}
		if (!std::isfinite(plan.dOffset))
		{
			plan.dOffset = 0.0;
		}
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	Plan::Dispatch
		// [機能]	型に応じた型の値を引数にして func を呼ぶ
		// [引数]	nType	: NetCDF の型
		//			func	: 型の値を受け取る関数
		// [戻値]	なし
		// [備考]	数値でない型は何もしない
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		Dispatch(plan.nType, [&](auto type)
		{
			using TYPE = decltype(type);
			MakeMask<TYPE>(var, plan.mask);
			if constexpr (std::is_integral_v<TYPE> && sizeof(TYPE) <= 4)
			{
				const float		fSlope	= ToFloatSafe(plan.dSlope);
				const float		fOffset	= ToFloatSafe(plan.dOffset);
				const auto		Error	= [&](TYPE v)
				{
					return std::fabs((static_cast<double>(fSlope) - plan.dSlope) * v + (fOffset - plan.dOffset));
				};
				const double	dLimit	= 0.01 * std::fabs(plan.dSlope);
				plan.bNative = fSlope != 0.0f && std::isfinite(fSlope) && std::isfinite(fOffset)
								&& Error(std::numeric_limits<TYPE>::lowest()) < dLimit
								&& Error(std::numeric_limits<TYPE>::max()) < dLimit;
			}
		});
		constexpr int	NATIVE[]	= { 0, HS_TMD_TYPE_S8, 0, HS_TMD_TYPE_S16, HS_TMD_TYPE_S32, 0, 0, HS_TMD_TYPE_U8,
										HS_TMD_TYPE_U16, HS_TMD_TYPE_U32 };
		plan.nOutType	= plan.bNative ? NATIVE[plan.nType] : WideType(plan);
		plan.nWidth		= plan.bNative ? SizeOfType(plan.nType) : plan.nOutType == HS_TMD_TYPE_R32 ? 4 : 8;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SelectRange
	// [機能]	Range の指定を当てはめて、次元ごとの読む範囲を決める
	// [引数]	file	: ファイルの構成
	//			set		: cfg の内容
	//			plan	: nVar と nTimePos を設定して渡す
	// [戻値]	なし
	// [備考]	番号は 0 から、終わりを含む。長さを超える終わりは最後まで。始めが長さ以上なら 0点。
	//			時間の次元の指定は使わない。後の指定が前の指定を上書きする
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void SelectRange(const File& file, const Settings& set, Plan& plan)
	{
		const Var&		var		= file.aVar[plan.nVar];
		const CHsString	strName	= var.strPrefix + var.strName;
		plan.nAll = 1;
		for (int64_t d = 0; d < var.anDim.GetSize(); ++d)
		{
			const Dim&	dim		= file.aDim[var.anDim[d]];
			int64_t		nStart	= 0;
			int64_t		nCount	= dim.nLen;
			for (int64_t r = 0; r < set.astrRange.GetSize() && d != plan.nTimePos; ++r)
			{
				const CHsString&	str	= set.astrRange[r];
				if (!HsImportMatch(HsImportTrim(str.GetField(',', 0)), strName))
				{
					continue;
				}
				for (int i = 1; i < str.GetFieldCount(','); ++i)
				{
					const CHsString	strItem		= str.GetField(',', i);
					const CHsString	strValue	= HsImportTrim(strItem.GetField('=', 1));
					if (HsImportTrim(strItem.GetField('=', 0)) != dim.strName || strValue.IsEmpty())
					{
						continue;
					}
					const CHsString	strFirst	= HsImportTrim(strValue.GetField(':', 0));
					const CHsString	strLast		= strValue.Find(':') >= 0 ? HsImportTrim(strValue.GetField(':', 1)) : strFirst;
					const int64_t	nFirst		= std::max(0, HsImportInt(strFirst));
					const int64_t	nLast		= strLast.IsEmpty() ? dim.nLen - 1 : std::max(0, HsImportInt(strLast));
					nStart	= std::min(nFirst, dim.nLen);
					nCount	= std::max<int64_t>(0, std::min(nLast + 1, dim.nLen) - nStart);
				}
			}
			if (d == plan.nTimePos)
			{
				nStart	= 0;
				nCount	= 1;
			}
			plan.anStart.Add(static_cast<size_t>(nStart));
			plan.anCount.Add(static_cast<size_t>(nCount));
			plan.anSelect.Add(nCount);
			plan.nAll = MulSat(plan.nAll, nCount);
		}
		plan.nPoints = plan.nAll;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	LimitPoints
	// [機能]	格子点を先頭の nPoints 点にする
	// [引数]	plan	: 読み方。読む範囲を狭める
	//			nPoints	: 点数
	// [戻値]	なし
	// [備考]	読む範囲は、その点を含む最小の直方体
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void LimitPoints(Plan& plan, int64_t nPoints)
	{
		plan.nPoints = nPoints;
		int64_t	nInner	= 1;
		for (int64_t d = plan.anCount.GetSize() - 1; d >= 0; --d)
		{
			const int64_t	nLen	= plan.anSelect[d];
			const int64_t	nNeed	= nInner >= nPoints ? 1 : (nPoints + nInner - 1) / nInner;
			if (d != plan.nTimePos)
			{
				plan.anCount[d]	= static_cast<size_t>(std::min(nLen, nNeed));
				nInner			= MulSat(nInner, static_cast<int64_t>(plan.anCount[d]));
			}
		}
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	読む変数の選択の結果
	//-----------------------------------------------------------------------------------------------------------------
	struct Selection
	{
		CHsArray<Plan>	aPlan;					// 読む変数
		int64_t			nSkipped	= 0;		// 上限のために省いた変数の数
		int64_t			nNoFilter	= 0;		// 展開できない圧縮で省いた変数の数
		CHsString		strPartial;				// 格子の一部だけを読むときのコメント
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	HasFilters
	// [機能]	変数の圧縮のフィルターが全部使えるかを調べる
	// [引数]	var	: 変数
	// [戻値]	全部使えれば true
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool HasFilters(const Var& var)
	{
		size_t	n	= 0;
		if (nc_inq_var_filter_ids(var.nGroup, var.nId, &n, nullptr) != NC_NOERR || n == 0 || n > 64)
		{
			return true;
		}
		unsigned int	an[64]	= {};
		if (nc_inq_var_filter_ids(var.nGroup, var.nId, &n, an) != NC_NOERR)
		{
			return true;
		}
		for (size_t i = 0; i < n; ++i)
		{
			if (nc_inq_filter_avail(var.nGroup, an[i]) == NC_ENOFILTER)
			{
				return false;
			}
		}
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	IsSameTime
	// [機能]	別の次元が、時間の次元と同じ内容かを調べる
	// [引数]	file	: ファイルの構成
	//			nDim	: 調べる次元
	//			nTime	: 時間の次元
	//			nTimeVar: 時間の変数。-1 はなし
	// [戻値]	true:名前と長さが同じで、座標変数の値も同じ
	// [備考]	グループごとに同じ time の次元を持つファイルのため
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool IsSameTime(const File& file, int64_t nDim, int64_t nTime, int64_t nTimeVar)
	{
		if (nDim == nTime)
		{
			return true;
		}
		if (file.aDim[nDim].strName != file.aDim[nTime].strName || file.aDim[nDim].nLen != file.aDim[nTime].nLen)
		{
			return false;
		}
		const int64_t	nCoord	= CoordinateVar(file, nDim);
		if (nCoord < 0 || nTimeVar < 0)
		{
			return true;
		}
		TimeValues	a;
		TimeValues	b;
		bool		bMissing	= false;
		const int64_t	nLen	= file.aDim[nTime].nLen;
		if (ReadTimeValues(file.aVar[nCoord], nLen, a, bMissing) != EHsImportResult::Ok
			|| ReadTimeValues(file.aVar[nTimeVar], nLen, b, bMissing) != EHsImportResult::Ok || a.bInteger != b.bInteger)
		{
			return false;
		}
		for (int64_t i = 0; i < nLen; ++i)
		{
			if (a.bInteger ? a.anValue[i] != b.anValue[i] : a.adValue[i] != b.adValue[i])
			{
				return false;
			}
		}
		return TextAtt(file.aVar[nCoord].nGroup, file.aVar[nCoord].nId, "units")
			== TextAtt(file.aVar[nTimeVar].nGroup, file.aVar[nTimeVar].nId, "units");
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SelectVars
	// [機能]	読む変数と格子点を、上限の中で決める
	// [引数]	file	: ファイルの構成
	//			set		: cfg の内容
	//			nTime	: 時間の次元
	//			nTimeVar: 時間の変数。-1 はなし
	//			axis	: 時間軸
	//			sel		: 出力先
	// [戻値]	読込みの結果。読める変数がなければ Unsupported、1点も入らなければ Corrupt
	// [備考]	残りの枠に収まらない変数は飛ばす。何も入らないときは、最初の変数の先頭を入る分だけ読む
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	EHsImportResult SelectVars(const File& file, const Settings& set, int64_t nTime, int64_t nTimeVar, const Axis& axis,
		Selection& sel)
	{
		// 時間の座標と境界は読まない---------------------------------------------------------------
		CHsStringArray	astrAxis;
		for (int64_t i = 0; i < file.aVar.GetSize(); ++i)
		{
			const Var&	var	= file.aVar[i];
			const bool	bCoord	= var.anDim.GetSize() == 1 && var.strName == file.aDim[var.anDim[0]].strName
									&& file.aDim[var.anDim[0]].strName == file.aDim[nTime].strName;
			if (i == nTimeVar || bCoord)
			{
				astrAxis.Add(var.strPrefix + var.strName);
				for (const char* pszAtt : { "bounds", "climatology" })
				{
					const CHsString	str	= TextAtt(var.nGroup, var.nId, pszAtt);
					if (!str.IsEmpty())
					{
						astrAxis.Add(var.strPrefix + str);
					}
				}
			}
		}
		// 候補-------------------------------------------------------------------------------------
		CHsArray<Plan>	aCandidate;
		CHsIntArray		anSame;				// 次元ごと。0:未確認、1:時間と同じ、2:違う
		if (!anSame.SetSize(file.aDim.GetSize()))
		{
			return EHsImportResult::NoMemory;
		}
		for (int64_t i = 0; i < file.aVar.GetSize(); ++i)
		{
			const Var&		var		= file.aVar[i];
			const CHsString	strName	= var.strPrefix + var.strName;
			if (SizeOfType(var.nType) == 0 || astrAxis.Find(strName) >= 0
				|| (!set.astrInclude.IsEmpty() && !MatchAny(set.astrInclude, strName)) || MatchAny(set.astrExclude, strName))
			{
				continue;
			}
			int64_t	nPos	= -1;
			for (int64_t d = 0; d < var.anDim.GetSize() && nPos < 0; ++d)
			{
				const int	nDim	= var.anDim[d];
				if (anSame[nDim] == 0 && file.aDim[nDim].strName == file.aDim[nTime].strName)
				{
					anSame[nDim] = IsSameTime(file, nDim, nTime, nTimeVar) ? 1 : 2;
				}
				if (nDim == nTime || anSame[nDim] == 1)
				{
					nPos = d;
				}
				else if (anSame[nDim] == 2)
				{
					++sel.nSkipped;		// 別の時間軸の変数
					break;
				}
			}
			if (nPos < 0)
			{
				continue;
			}
			if (!HasFilters(var))
			{
				++sel.nNoFilter;
				continue;
			}
			Plan	plan;
			plan.nVar		= i;
			plan.nTimePos	= static_cast<int>(nPos);
			plan.nType		= EffectiveType(var);
			SelectRange(file, set, plan);
			SetOutType(var, plan);
			if (aCandidate.Add(plan) < 0)
			{
				return EHsImportResult::NoMemory;
			}
		}
		if (aCandidate.IsEmpty())
		{
			return EHsImportResult::Unsupported;
		}
		// 上限の中で選ぶ---------------------------------------------------------------------------
		const int64_t	nElapsed	= axis.adElapsed.IsEmpty() ? 0 : 1;
		int64_t			nChannels	= set.nMaxChannels - nElapsed;
		int64_t			nBytes		= set.nMaxSizeMB * 1024 * 1024
										- nElapsed * (axis.nSteps * 8 + static_cast<int64_t>(sizeof(HSS_TMD_DATAINFO)));
		const auto		PointBytes	= [&axis](const Plan& plan)
		{
			return axis.nSteps * plan.nWidth + static_cast<int64_t>(sizeof(HSS_TMD_DATAINFO));
		};
		for (int64_t i = 0; i < aCandidate.GetSize(); ++i)
		{
			const Plan&		plan	= aCandidate[i];
			const int64_t	nNeed	= MulSat(plan.nPoints, PointBytes(plan));
			if (plan.nPoints == 0 || plan.nPoints > nChannels || nNeed > nBytes)
			{
				++sel.nSkipped;
				continue;
			}
			nChannels	-= plan.nPoints;
			nBytes		-= nNeed;
			if (sel.aPlan.Add(plan) < 0)
			{
				return EHsImportResult::NoMemory;
			}
		}
		for (int64_t i = 0; i < aCandidate.GetSize() && sel.aPlan.IsEmpty(); ++i)
		{
			Plan			plan	= aCandidate[i];
			const int64_t	nPoints	= std::min({ plan.nAll, nChannels, nBytes / PointBytes(plan) });
			if (plan.nAll == 0)
			{
				continue;
			}
			if (nPoints <= 0)
			{
				return EHsImportResult::Corrupt;
			}
			LimitPoints(plan, nPoints);
			sel.strPartial.Format("格子点は先頭の %lld/%lld点", static_cast<long long>(nPoints),
				static_cast<long long>(plan.nAll));
			sel.aPlan.Add(plan);
			--sel.nSkipped;
		}
		return sel.aPlan.IsEmpty() ? EHsImportResult::Unsupported : EHsImportResult::Ok;
	}

	//	読込み=========================================================================================

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	1チャンネルの情報と、読んだ値の統計
	//-----------------------------------------------------------------------------------------------------------------
	struct Channel
	{
		int64_t		nPlan		= 0;			// 変数(Selection::aPlan の添字)
		int64_t		nPoint		= 0;			// 変数の中の格子点
		int64_t		nOffset		= 0;			// 1ステップの中の位置 [byte]
		int			nType		= 0;			// HS_TMD_TYPE_xxx
		int			nWidth		= 0;			// byte 数
		bool		bNative		= false;		// true:ファイルの型のまま
		bool		bExpand		= false;		// true:展開し直す
		double		dMin		= DBL_MAX;		// 有効な値の最小(bNative は記録値、ほかは工学値)
		double		dMax		= -DBL_MAX;		// 有効な値の最大
		uint32_t	nPresent	= 0;			// 現れた欠測の値(ビット)
		uint64_t	nFill		= 0;			// 抜けたステップに書く値(bNative の bit の並び)
		float		fMinLimit	= -FLT_MAX;		// 有効範囲
		float		fMaxLimit	= FLT_MAX;
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SetupCache
	// [機能]	1回に読むステップ数を決め、チャンクのキャッシュを合わせる
	// [引数]	var		: 変数
	//			plan	: 読む範囲
	//			nRow	: 1ステップ分の読む byte 数
	//			nSteps	: ファイルの点数
	//			bChunked: チャンクがあれば true を返す
	// [戻値]	1回に読むステップ数
	// [備考]	時間の方向のチャンクの大きさの倍数にする。チャンクより少なくするときは、時間の1区間に
	//			かかるチャンクがキャッシュに入るようにして、同じチャンクを何度も展開しない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int64_t SetupCache(const Var& var, const Plan& plan, int64_t nRow, int64_t nSteps, bool& bChunked)
	{
		int64_t				nBlock		= std::max<int64_t>(1, BLOCK_BYTES / nRow);
		int					nStorage	= 0;
		CHsArray<size_t>	anChunk;
		bChunked = false;
		if (!anChunk.SetSize(var.anDim.GetSize())
			|| nc_inq_var_chunking(var.nGroup, var.nId, &nStorage, anChunk.GetData()) != NC_NOERR || nStorage != NC_CHUNKED)
		{
			return std::min(nBlock, nSteps);
		}
		int64_t	nChunkBytes	= SizeOfType(var.nType);
		int64_t	nChunks		= 1;
		int64_t	nTimeChunk	= 1;
		for (int64_t d = 0; d < anChunk.GetSize(); ++d)
		{
			const int64_t	nLen	= std::max<int64_t>(1, static_cast<int64_t>(anChunk[d]));
			nChunkBytes = MulSat(nChunkBytes, nLen);
			if (d == plan.nTimePos)
			{
				nTimeChunk = nLen;
			}
			else
			{
				const int64_t	nStart	= static_cast<int64_t>(plan.anStart[d]);
				nChunks = MulSat(nChunks, (nStart + static_cast<int64_t>(plan.anCount[d]) - 1) / nLen - nStart / nLen + 1);
			}
		}
		if (MulSat(nTimeChunk, nRow) <= BLOCK_MAX)
		{
			nBlock = std::max<int64_t>(1, nBlock / nTimeChunk) * nTimeChunk;
		}
		else
		{
			nBlock = std::max<int64_t>(1, std::min(nTimeChunk, BLOCK_MAX / nRow));
		}
		const int64_t	nCache	= std::clamp(MulSat(MulSat(nChunks, nChunkBytes), 2), CACHE_MIN, CACHE_MAX);
		const int64_t	nSlots	= std::min<int64_t>(MulSat(nCache / std::max<int64_t>(1, nChunkBytes) + 1, 101), 100003);
		bChunked = nc_set_var_chunk_cache(var.nGroup, var.nId, static_cast<size_t>(nCache), static_cast<size_t>(nSlots),
			0.75f) == NC_NOERR;
		return std::min(nBlock, nSteps);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	PutBlock
	// [機能]	読んだ区間の、1つの格子点の値をイメージへ書く
	// [引数]	pSource	: この格子点の最初の値
	//			nStride	: 次のステップの値までの要素数
	//			nCount	: ステップ数
	//			nFirst	: 最初のステップの、ファイルの番号
	//			mask	: 欠測の条件
	//			plan	: 変数の配置
	//			axis	: 時間軸
	//			ch		: チャンネル。統計を足す
	//			pData	: データ部の先頭
	//			nStep	: 1ステップの大きさ [byte]
	// [戻値]	なし
	// [備考]	展開する型では、欠測と非有限の値は -FLT_MAX にする
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	template <class TYPE>
	void PutBlock(const TYPE* pSource, int64_t nStride, int64_t nCount, int64_t nFirst, const TypedMask<TYPE>& mask,
		const Plan& plan, const Axis& axis, Channel& ch, uint8_t* pData, int64_t nStep)
	{
		const int64_t*	pStep		= axis.anStep.IsEmpty() ? nullptr : axis.anStep.GetData();
		double			dMin		= ch.dMin;
		double			dMax		= ch.dMax;
		uint32_t		nPresent	= ch.nPresent;
		for (int64_t t = 0; t < nCount; ++t)
		{
			const TYPE		v			= pSource[t * nStride];
			const int64_t	s			= pStep ? pStep[nFirst + t] : nFirst + t;
			uint8_t*		p			= pData + s * nStep + ch.nOffset;
			uint32_t		nBit		= 0;
			bool			bMissing	= mask.IsMissing(v, nBit);
			if (ch.bNative)
			{
				std::memcpy(p, &v, sizeof(v));
				if (bMissing)
				{
					nPresent |= nBit;
				}
				else
				{
					dMin = std::min(dMin, static_cast<double>(v));
					dMax = std::max(dMax, static_cast<double>(v));
				}
				continue;
			}
			double	d	= bMissing ? 0.0 : static_cast<double>(v) * plan.dSlope + plan.dOffset;
			bMissing = bMissing || !(std::fabs(d) <= (ch.nType == HS_TMD_TYPE_R32 ? static_cast<double>(FLT_MAX) : DBL_MAX));
			if (bMissing)
			{
				d = -static_cast<double>(FLT_MAX);
			}
			else
			{
				dMin = std::min(dMin, d);
				dMax = std::max(dMax, d);
			}
			if (ch.nType == HS_TMD_TYPE_R32)
			{
				const float	f	= static_cast<float>(d);
				std::memcpy(p, &f, sizeof(f));
			}
			else
			{
				std::memcpy(p, &d, sizeof(d));
			}
		}
		ch.dMin		= dMin;
		ch.dMax		= dMax;
		ch.nPresent	= nPresent;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ReadVar
	// [機能]	1つの変数を時間の区間ごとに読んで、イメージへ書く
	// [引数]	file		: ファイルの構成
	//			plan		: 変数の配置
	//			axis		: 時間軸
	//			pCh			: この変数のチャンネル(plan.nPoints 個)
	//			pData		: データ部の先頭
	//			nStep		: 1ステップの大きさ [byte]
	//			nThreads	: 書き込みのスレッド数。0 以下は自動
	//			progress	: 進捗の通知先
	//			nDone		: 進捗の量。読んだ分を足す
	// [戻値]	読込みの結果
	// [備考]	NetCDF の呼び出しは呼び出し元のスレッドで行い、並べ替えだけを並列にする
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	EHsImportResult ReadVar(const File& file, const Plan& plan, const Axis& axis, Channel* pCh, uint8_t* pData,
		int64_t nStep, int nThreads, CHsImportProgress& progress, int64_t& nDone)
	{
		const Var&		var		= file.aVar[plan.nVar];
		int64_t			nOuter	= 1;		// 時間より前の次元の読む点数
		int64_t			nInner	= 1;		// 時間より後の次元の読む点数
		for (int64_t d = 0; d < plan.anCount.GetSize(); ++d)
		{
			(d < plan.nTimePos ? nOuter : nInner) *= d == plan.nTimePos ? 1 : static_cast<int64_t>(plan.anCount[d]);
		}
		const int64_t	nRow	= MulSat(MulSat(nOuter, nInner), SizeOfType(var.nType));
		if (nRow > BLOCK_MAX)
		{
			return EHsImportResult::Corrupt;
		}
		bool			bChunked	= false;
		const int64_t	nBlock		= SetupCache(var, plan, nRow, axis.nSource, bChunked);
		CHsByteArray	abBuf;
		CHsArray<size_t>	anStart;
		CHsArray<size_t>	anCount;
		if (!abBuf.SetSize(nBlock * nRow) || anStart.Append(plan.anStart) < 0 || anCount.Append(plan.anCount) < 0)
		{
			return EHsImportResult::NoMemory;
		}
		EHsImportResult	eResult	= EHsImportResult::Ok;
		for (int64_t t = 0; t < axis.nSource && eResult == EHsImportResult::Ok; t += nBlock)
		{
			const int64_t	nCount	= std::min(nBlock, axis.nSource - t);
			anStart[plan.nTimePos]	= static_cast<size_t>(t);
			anCount[plan.nTimePos]	= static_cast<size_t>(nCount);
			const int	nStatus	= nc_get_vara(var.nGroup, var.nId, anStart.GetData(), anCount.GetData(), abBuf.GetData());
			if (nStatus != NC_NOERR)
			{
				return ResultOf(nStatus);
			}
			//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
			// [関数]	Channel::Dispatch
			// [機能]	型に応じた型の値を引数にして func を呼ぶ
			// [引数]	nType	: NetCDF の型
			//			func	: 型の値を受け取る関数
			// [戻値]	なし
			// [備考]	数値でない型は何もしない
			//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
			Dispatch(plan.nType, [&](auto type)
			{
				using TYPE = decltype(type);
				const TypedMask<TYPE>	mask(plan.mask);
				const TYPE*				pValue	= reinterpret_cast<const TYPE*>(abBuf.GetData());
				const int				nUse	= HsPickThreads(nThreads, nCount * plan.nPoints, VALUES_PER_THREAD);
				// 隣り合うチャンネルをまとめて、1つの仕事にする
				const int64_t			nGroup	= std::max<int64_t>(1, plan.nPoints / (int64_t{ 4 } * std::max(1, nUse)));
				HsParallelInvoke((plan.nPoints + nGroup - 1) / nGroup, nUse, [&](int64_t g, int)
				{
					const int64_t	nEnd	= std::min(plan.nPoints, (g + 1) * nGroup);
					for (int64_t k = g * nGroup; k < nEnd; ++k)
					{
						const TYPE*	pSource	= pValue + (k / nInner) * nCount * nInner + k % nInner;
						PutBlock(pSource, nInner, nCount, t, mask, plan, axis, pCh[k], pData, nStep);
					}
					return true;
				});
			});
			nDone += nCount * plan.nPoints;
			if (!progress.Notify(nDone))
			{
				eResult = EHsImportResult::Canceled;
			}
		}
		// キャッシュは変数ごとに残るので、解放する
		if (bChunked)
		{
			nc_set_var_chunk_cache(var.nGroup, var.nId, 0, 1, 0.75f);
		}
		return eResult;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SetLimits
	// [機能]	ファイルの型のままのチャンネルの、有効範囲と抜けに書く値を決める
	// [引数]	plan	: 変数の配置
	//			bGap	: true:抜けたステップがある
	//			ch		: チャンネル
	// [戻値]	なし。有効範囲で欠測を外せなければ ch.bExpand を true にする
	// [備考]	有効な値の範囲の途中に欠測の値が現れるか、float の有効範囲で分けられなければ展開する
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	template <class TYPE>
	void SetLimits(const Plan& plan, bool bGap, Channel& ch)
	{
		const TypedMask<TYPE>	mask(plan.mask);
		const double			dSlope	= ToFloatSafe(plan.dSlope);
		const double			dOffset	= ToFloatSafe(plan.dOffset);
		const double			dBottom	= static_cast<double>(std::numeric_limits<TYPE>::lowest());
		const double			dTop	= static_cast<double>(std::numeric_limits<TYPE>::max());
		if (!(ch.dMin <= ch.dMax))
		{
			// 全部が欠測。どの値も通らない範囲にする
			ch.fMinLimit	= FLT_MAX / 2;
			ch.fMaxLimit	= FLT_MAX;
			ch.nFill		= ToBits(mask.nCount > 0 ? mask.aValue[0] : TYPE{});
			return;
		}
		// 有効な値の外側で、一番近い欠測の値-------------------------------------------------------
		double	dBelow	= -DBL_MAX;
		double	dAbove	= DBL_MAX;
		if (static_cast<double>(mask.vLow) > dBottom)
		{
			dBelow = static_cast<double>(mask.vLow) - 1;
		}
		if (static_cast<double>(mask.vHigh) < dTop)
		{
			dAbove = static_cast<double>(mask.vHigh) + 1;
		}
		// 最後のビットを共有する値は、どれが現れたか分からないので、どれも現れたとみなす
		for (int64_t i = 0; i < plan.mask.anMissing.GetSize(); ++i)
		{
			const double	m	= static_cast<double>(FromBits<TYPE>(plan.mask.anMissing[i]));
			if (m < ch.dMin)
			{
				dBelow = std::max(dBelow, m);
			}
			else if (m > ch.dMax)
			{
				dAbove = std::min(dAbove, m);
			}
			else if ((ch.nPresent & (1u << std::min<int64_t>(i, MISSING_FIRST))) != 0)
			{
				ch.bExpand = true;
			}
		}
		// 抜けに書く値。欠測の値がなければ、有効な値のすぐ外側を使う-------------------------------
		if (bGap)
		{
			if (dBelow == -DBL_MAX && dAbove == DBL_MAX)
			{
				if (ch.dMin > dBottom)
				{
					dBelow = ch.dMin - 1;
				}
				else if (ch.dMax < dTop)
				{
					dAbove = ch.dMax + 1;
				}
				else
				{
					ch.bExpand = true;
					return;
				}
			}
			ch.nFill = ToBits(static_cast<TYPE>(dBelow != -DBL_MAX ? dBelow : dAbove));
		}
		// 工学値の有効範囲。傾きが負なら上下が入れ替わる-------------------------------------------
		const auto	Between	= [&](double dOut, double dIn)
		{
			const double	a	= dOut * dSlope + dOffset;
			const double	b	= dIn * dSlope + dOffset;
			const float		f	= ToFloatSafe((a + b) / 2);
			if (!(f > std::min(a, b) && f < std::max(a, b)))
			{
				ch.bExpand = true;
			}
			else if (a < b)
			{
				ch.fMinLimit = f;
			}
			else
			{
				ch.fMaxLimit = f;
			}
		};
		if (dBelow != -DBL_MAX)
		{
			Between(dBelow, ch.dMin);
		}
		if (dAbove != DBL_MAX)
		{
			Between(dAbove, ch.dMax);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Expand
	// [機能]	有効範囲で欠測を外せないチャンネルを R32 か R64 にして、イメージを作り直す
	// [引数]	sel			: 選んだ変数。大きさの上限で落とした分は省いた数に足す
	//			axis		: 時間軸
	//			aCh			: チャンネル
	//			nElapsed	: 先頭の経過時間のチャンネル数(0 か 1)
	//			nMaxBytes	: 大きさの上限
	//			image		: 出力イメージ
	//			nStep		: 1ステップの大きさ。作り直した値を返す
	// [戻値]	読込みの結果
	// [備考]	抜けたステップは、後でまとめて埋める
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	EHsImportResult Expand(Selection& sel, const Axis& axis, CHsArray<Channel>& aCh, int64_t nElapsed, int64_t nMaxBytes,
		CHsTmdImage& image, int64_t& nStep)
	{
		CHsArray<Channel>	aNew;
		int64_t				nNewStep	= nElapsed * 8;
		int64_t				nUsed		= nElapsed * (axis.nSteps * 8 + static_cast<int64_t>(sizeof(HSS_TMD_DATAINFO)));
		for (int64_t c = 0; c < aCh.GetSize(); ++c)
		{
			Channel	ch	= aCh[c];
			if (ch.bExpand)
			{
				ch.nType	= WideType(sel.aPlan[ch.nPlan]);
				ch.nWidth	= ch.nType == HS_TMD_TYPE_R32 ? 4 : 8;
			}
			nUsed += axis.nSteps * ch.nWidth + static_cast<int64_t>(sizeof(HSS_TMD_DATAINFO));
			if (nUsed > nMaxBytes)
			{
				break;
			}
			ch.nOffset	= nNewStep;
			nNewStep	+= ch.nWidth;
			if (aNew.Add(ch) < 0)
			{
				return EHsImportResult::NoMemory;
			}
		}
		if (aNew.IsEmpty())
		{
			return EHsImportResult::Corrupt;
		}
		// 落とした分のコメント---------------------------------------------------------------------
		if (aNew.GetSize() < aCh.GetSize())
		{
			const int64_t	nLast	= aNew[aNew.GetSize() - 1].nPlan;
			sel.nSkipped += sel.aPlan.GetSize() - 1 - nLast;
			if (aCh[aNew.GetSize()].nPlan == nLast)
			{
				sel.strPartial.Format("格子点は先頭の %lld/%lld点", static_cast<long long>(aNew[aNew.GetSize() - 1].nPoint + 1),
					static_cast<long long>(sel.aPlan[nLast].nAll));
			}
		}
		// 写し-------------------------------------------------------------------------------------
		CHsTmdImage	out;
		if (!out.Create(image.GetHeader(), aNew.GetSize() + nElapsed))
		{
			return EHsImportResult::NoMemory;
		}
		uint8_t*	pOut	= out.AddData(axis.nSteps * nNewStep);
		if (!pOut)
		{
			return EHsImportResult::NoMemory;
		}
		const uint8_t*	pIn	= image.GetData() + image.GetSize() - axis.nSteps * nStep;
		for (int64_t s = 0; s < axis.nSteps && nElapsed > 0; ++s)
		{
			std::memcpy(pOut + s * nNewStep, pIn + s * nStep, 8);
		}
		for (int64_t c = 0; c < aNew.GetSize(); ++c)
		{
			Channel&		ch		= aNew[c];
			const Plan&		plan	= sel.aPlan[ch.nPlan];
			const int64_t	nFrom	= aCh[c].nOffset;
			//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
			// [関数]	Channel::Dispatch
			// [機能]	型に応じた型の値を引数にして func を呼ぶ
			// [引数]	nType	: NetCDF の型
			//			func	: 型の値を受け取る関数
			// [戻値]	なし
			// [備考]	数値でない型は何もしない
			//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
			Dispatch(plan.nType, [&](auto type)
			{
				using TYPE = decltype(type);
				const TypedMask<TYPE>	mask(plan.mask);
				for (int64_t s = 0; s < axis.nSteps; ++s)
				{
					const uint8_t*	p	= pIn + s * nStep + nFrom;
					uint8_t*		q	= pOut + s * nNewStep + ch.nOffset;
					if (!ch.bExpand)
					{
						std::memcpy(q, p, static_cast<size_t>(ch.nWidth));
						continue;
					}
					TYPE		v;
					uint32_t	nBit	= 0;
					std::memcpy(&v, p, sizeof(v));
					const double	d	= mask.IsMissing(v, nBit) ? -static_cast<double>(FLT_MAX)
											: static_cast<double>(v) * plan.dSlope + plan.dOffset;
					if (ch.nType == HS_TMD_TYPE_R32)
					{
						const float	f	= static_cast<float>(d);
						std::memcpy(q, &f, sizeof(f));
					}
					else
					{
						std::memcpy(q, &d, sizeof(d));
					}
				}
			});
			if (ch.bExpand)
			{
				ch.bNative		= false;
				ch.fMinLimit	= -FLT_MAX;
				ch.fMaxLimit	= FLT_MAX;
				if (ch.dMin <= ch.dMax)
				{
					const double	a	= ch.dMin * plan.dSlope + plan.dOffset;
					const double	b	= ch.dMax * plan.dSlope + plan.dOffset;
					ch.dMin	= std::min(a, b);
					ch.dMax	= std::max(a, b);
				}
			}
		}
		image	= std::move(out);
		aCh		= std::move(aNew);
		nStep	= nNewStep;
		return EHsImportResult::Ok;
	}

	//	チャンネル情報=================================================================================

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SjisLength
	// [機能]	Shift_JIS にしたときの byte 数を返す
	// [引数]	str	: 文字列(UTF-8)
	// [戻値]	byte 数
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int SjisLength(const CHsString& str)
	{
		return CHsConv::Utf8ToSjis(str).GetLength();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	RemoveLastChar
	// [機能]	末尾の UTF-8 の1文字を除く
	// [引数]	str	: 文字列
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void RemoveLastChar(CHsString& str)
	{
		int	n	= str.GetLength() - 1;
		while (n > 0 && (static_cast<uint8_t>(str[n]) & 0xC0) == 0x80)
		{
			--n;
		}
		str = str.Left(n);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FitName
	// [機能]	名前と添字を欄に入る長さにする
	// [引数]	strBase		: 名前
	//			strLabel	: 違いを示す部分。残すのを優先する
	//			nMax		: 欄に入る byte 数(Shift_JIS)
	// [戻値]	連結した名前
	// [備考]	添字だけで欄を超えるときは、添字の後ろの方を残す
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	CHsString FitName(CHsString strBase, CHsString strLabel, int nMax)
	{
		while (SjisLength(strLabel) > nMax)
		{
			int	n	= 2;		// "[" の次の1文字を除く
			while (n < strLabel.GetLength() && (static_cast<uint8_t>(strLabel[n]) & 0xC0) == 0x80)
			{
				++n;
			}
			strLabel = strLabel.Left(1) + strLabel.Mid(n);
		}
		const int	nRest	= nMax - SjisLength(strLabel);
		while (!strBase.IsEmpty() && SjisLength(strBase) > nRest)
		{
			RemoveLastChar(strBase);
		}
		return strBase + strLabel;
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	次元の添字の表し方。名前の変数か座標変数の値、なければ番号
	//-----------------------------------------------------------------------------------------------------------------
	struct LabelSource
	{
		int64_t		nVar	= -1;		// File::aVar の添字。-1 は番号
		bool		bText	= false;	// true:文字の変数
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FindLabel
	// [機能]	次元の添字に使う変数を探す
	// [引数]	file	: ファイルの構成
	//			nDim	: 次元
	//			nTime	: 時間の次元
	// [戻値]	使う変数。なければ番号を使う指定
	// [備考]	名前に "name" を含む文字の変数、次の文字の変数、座標変数の順
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	LabelSource FindLabel(const File& file, int64_t nDim, int64_t nTime)
	{
		LabelSource	source;
		int			nBest	= 0;
		for (int64_t i = 0; i < file.aVar.GetSize(); ++i)
		{
			const Var&		var		= file.aVar[i];
			const int64_t	nDims	= var.anDim.GetSize();
			const bool		bText	= (var.nType == NC_CHAR && nDims == 2 && var.anDim[1] != nTime)
										|| (var.nType == NC_STRING && nDims == 1);
			if (!bText || var.anDim[0] != nDim)
			{
				continue;
			}
			CHsString	strName	= var.strName;
			strName.MakeLower();
			const int	nRank	= strName.Find("name") >= 0 ? 3 : strName.Find("id") >= 0 ? 2 : 1;
			if (nRank > nBest)
			{
				nBest			= nRank;
				source.nVar		= i;
				source.bText	= true;
			}
		}
		if (source.nVar < 0)
		{
			source.nVar = CoordinateVar(file, nDim);
		}
		return source;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Label
	// [機能]	次元の1つの添字の表示を作る
	// [引数]	file	: ファイルの構成
	//			source	: 使う変数
	//			nIndex	: 添字
	// [戻値]	表示。名前がなければ番号
	// [備考]	座標の値は、scale_factor と add_offset を反映する
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	CHsString Label(const File& file, const LabelSource& source, int64_t nIndex)
	{
		CHsString	str;
		if (source.nVar >= 0)
		{
			const Var&		var			= file.aVar[source.nVar];
			const size_t	anStart[2]	= { static_cast<size_t>(nIndex), 0 };
			size_t			anCount[2]	= { 1, 1 };
			if (var.nType == NC_STRING)
			{
				char*	psz	= nullptr;
				if (nc_get_vara_string(var.nGroup, var.nId, anStart, anCount, &psz) == NC_NOERR && psz)
				{
					str = CHsString(psz, static_cast<int>(strnlen(psz, LABEL_MAX)));
					nc_free_string(1, &psz);
				}
			}
			else if (source.bText)
			{
				char	sz[LABEL_MAX + 1]	= {};
				anCount[1] = static_cast<size_t>(std::min<int64_t>(file.aDim[var.anDim[1]].nLen, LABEL_MAX));
				if (anCount[1] > 0 && nc_get_vara_text(var.nGroup, var.nId, anStart, anCount, sz) == NC_NOERR)
				{
					str = sz;
				}
			}
			else
			{
				double	d	= 0.0;
				if (nc_get_vara_double(var.nGroup, var.nId, anStart, anCount, &d) == NC_NOERR)
				{
					d = d * DoubleAtt(var.nGroup, var.nId, "scale_factor", 1.0) + DoubleAtt(var.nGroup, var.nId, "add_offset", 0.0);
					str.Format(var.nType == NC_FLOAT ? "%.7g" : "%.10g", d);
				}
			}
			str.Trim();
		}
		if (str.IsEmpty())
		{
			str.Format("%lld", static_cast<long long>(nIndex));
		}
		return str;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MakeInfo
	// [機能]	チャンネル情報を作る
	// [引数]	ch		: チャンネル
	//			plan	: 変数の配置
	// [戻値]	名前と単位のないチャンネル情報
	// [備考]	表示範囲は有効な値の最小と最大。同じなら広げる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	HSS_TMD_DATAINFO MakeInfo(const Channel& ch, const Plan& plan)
	{
		const float	fSlope	= ch.bNative ? ToFloatSafe(plan.dSlope) : 1.0f;
		const float	fOffset	= ch.bNative ? ToFloatSafe(plan.dOffset) : 0.0f;
		double		dLo		= 0.0;
		double		dHi		= 1.0;
		if (ch.dMin <= ch.dMax)
		{
			const double	a	= ch.dMin * fSlope + fOffset;
			const double	b	= ch.dMax * fSlope + fOffset;
			dLo	= std::min(a, b);
			dHi	= std::max(a, b);
		}
		float	fLo	= HsImportFloat(std::clamp(dLo, -static_cast<double>(FLT_MAX), static_cast<double>(FLT_MAX)));
		float	fHi	= HsImportFloat(std::clamp(dHi, -static_cast<double>(FLT_MAX), static_cast<double>(FLT_MAX)));
		if (!(fLo < fHi))
		{
			const float	fStep	= std::max(1.0f, std::fabs(fLo) * 1.0e-6f);
			fLo	= std::max(-FLT_MAX, fLo - fStep);
			fHi	= std::min(FLT_MAX, fHi + fStep);
		}
		HSS_TMD_DATAINFO	info	= {};
		HsImportSetCh(info, ch.nType, fSlope, fLo, fHi, -1);
		info.fOffset	= fOffset;
		info.fMinLimit	= ch.fMinLimit;
		info.fMaxLimit	= ch.fMaxLimit;
		return info;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SetChannels
	// [機能]	チャンネル情報を、名前と単位を付けてイメージに入れる
	// [引数]	file		: ファイルの構成
	//			sel			: 選んだ変数
	//			aCh			: チャンネル
	//			nTime		: 時間の次元
	//			nElapsed	: 先頭の経過時間のチャンネル数
	//			image		: 出力先
	// [戻値]	なし
	// [備考]	データ名は long_name(なければ変数名)に添字、タグは変数名と番号
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void SetChannels(const File& file, const Selection& sel, const CHsArray<Channel>& aCh, int64_t nTime,
		int64_t nElapsed, CHsTmdImage& image)
	{
		int64_t					nPlan	= -1;
		CHsString				strBase;
		CHsString				strVar;
		CHsString				strUnit;
		CHsArray<LabelSource>	aSource;
		CHsArray<CHsStringArray>	aastr;		// 次元ごとの、読んだ添字の表示(空は未読)
		for (int64_t c = 0; c < aCh.GetSize(); ++c)
		{
			const Channel&	ch		= aCh[c];
			const Plan&		plan	= sel.aPlan[ch.nPlan];
			const Var&		var		= file.aVar[plan.nVar];
			if (ch.nPlan != nPlan)
			{
				nPlan	= ch.nPlan;
				strVar	= var.strPrefix + var.strName;
				strBase	= TextAtt(var.nGroup, var.nId, "long_name");
				strBase	= strBase.IsEmpty() ? strVar : var.strPrefix + strBase;
				strUnit	= TextAtt(var.nGroup, var.nId, "units");
				aSource.RemoveAll();
				aastr.RemoveAll();
				aSource.SetSize(var.anDim.GetSize());
				aastr.SetSize(var.anDim.GetSize());
				for (int64_t d = 0; d < var.anDim.GetSize(); ++d)
				{
					if (d != plan.nTimePos)
					{
						aSource[d] = FindLabel(file, var.anDim[d], nTime);
						aastr[d].SetSize(static_cast<int64_t>(plan.anCount[d]));
					}
				}
			}
			// 格子点の添字。後ろの次元ほど速く変わる-----------------------------------------------
			CHsString	strLabel;
			int64_t		nRest	= ch.nPoint;
			for (int64_t d = var.anDim.GetSize() - 1; d >= 0; --d)
			{
				if (d == plan.nTimePos)
				{
					continue;
				}
				const int64_t	nLen	= static_cast<int64_t>(plan.anCount[d]);
				const int64_t	i		= nRest % nLen;
				nRest /= nLen;
				if (aastr[d][i].IsEmpty())
				{
					aastr[d][i] = Label(file, aSource[d], static_cast<int64_t>(plan.anStart[d]) + i);
				}
				strLabel = aastr[d][i] + (strLabel.IsEmpty() ? CHsString("]") : "," + strLabel);
			}
			if (!strLabel.IsEmpty())
			{
				strLabel = "[" + strLabel;
			}
			CHsString	strNumber;
			if (plan.nPoints > 1)
			{
				strNumber.Format("_%lld", static_cast<long long>(ch.nPoint));
			}
			HSS_TMD_DATAINFO	info	= MakeInfo(ch, plan);
			HsImportPut(info.szDeviceName, "NetCDF");
			HsImportPut(info.szDataName, FitName(strBase, strLabel, sizeof(info.szDataName) - 1));
			HsImportPut(info.szTagName, FitName(strVar, strNumber, sizeof(info.szTagName) - 1));
			HsImportPut(info.szUnit, strUnit);
			HsImportMakeupData(info);
			image.SetChannel(nElapsed + c, info);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MakeHeader
	// [機能]	TMD のヘッダーを作る
	// [引数]	file	: ファイルの構成
	//			axis	: 時間軸
	//			sel		: 選んだ変数
	// [戻値]	ヘッダー
	// [備考]	周期を float で正確に表せる最初の単位(秒、分、時、日)の周波数にする。どれも丸めになるなら秒
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	HSS_TMD_HEADER MakeHeader(const File& file, const Axis& axis, const Selection& sel)
	{
		HSS_TMD_HEADER	header	= HsImportNewHeader();
		struct Unit
		{
			int		nType;
			double	dSec;
		};
		static constexpr Unit	UNITS[]	= { { HS_TMD_TIME_SEC, 1.0 }, { HS_TMD_TIME_MIN, 60.0 },
											{ HS_TMD_TIME_HOUR, 3600.0 }, { HS_TMD_TIME_DAY, 86400.0 } };
		// 秒を基本にし、大きい単位は、それで初めて正確(丸め誤差の範囲)になるときだけ使う
		header.cSmpRateType	= HS_TMD_TIME_SEC;
		header.fSmpRate		= ToFloatSafe(1.0 / axis.dPeriod);
		for (const Unit& unit : UNITS)
		{
			const double	dRate	= unit.dSec / axis.dPeriod;
			const float		fRate	= ToFloatSafe(dRate);
			if (std::fabs(fRate - dRate) < 1.0e-9 * dRate)
			{
				header.cSmpRateType	= static_cast<int8_t>(unit.nType);
				header.fSmpRate		= fRate;
				break;
			}
		}
		if (!(header.fSmpRate > 0.0f) || !std::isfinite(header.fSmpRate))
		{
			header.cSmpRateType	= HS_TMD_TIME_SEC;
			header.fSmpRate		= 1.0f;
		}
		HsImportPut(header.szTime, axis.szStart);
		const CHsString	strTitle	= TextAtt(file.nId, NC_GLOBAL, "title");
		HsImportPut(header.szDeviceName, strTitle.IsEmpty() ? "NetCDF" : strTitle.GetData());
		// コメント---------------------------------------------------------------------------------
		CHsString	strSkip	= sel.strPartial;
		const auto	Count	= [&strSkip](const char* pszFormat, int64_t n)
		{
			if (n > 0)
			{
				strSkip += strSkip.IsEmpty() ? "" : "、";
				strSkip.AppendFormat(pszFormat, static_cast<long long>(n));
			}
		};
		Count("省いた変数 %lld個", sel.nSkipped);
		Count("展開できない圧縮の変数 %lld個", sel.nNoFilter);
		int	nLine	= 0;
		for (const CHsString* pstr : { &axis.strStart, &axis.strNote, static_cast<const CHsString*>(&strSkip), &strTitle })
		{
			// title は装置名に入らないときだけ
			if (!pstr->IsEmpty() && nLine < 4 && (pstr != &strTitle || SjisLength(strTitle) >= 65))
			{
				HsImportPut(header.szzComment[nLine++], *pstr);
			}
		}
		return header;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsReadNETCDFThreads
// [機能]	NetCDF を読み、TMDイメージにする
// [引数]	pszUtf8Path	: データファイルのパス(UTF-8)
//			image		: 出力先
//			pProgress	: 進捗の通知先
//			pszCfgDir	: NETCDF.cfg を探すフォルダー
//			nThreads	: 並べ替えに使うスレッド数。0 以下は自動
//			pszTimeZone	: 開始日時を直す時間帯("local" "UTC" "+09:00")。nullptr はファイルの日時のまま
// [戻値]	読込みの結果
// [備考]	NetCDF でないファイルと、時間の次元のないファイルは Unsupported。結果はスレッド数によらない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsImportResult HsReadNETCDFThreads(const char* pszUtf8Path, CHsTmdImage& image, IHsProgress* pProgress,
	const char* pszCfgDir, int nThreads, const char* pszTimeZone)
{
	// 形式の確認と cfg=============================================================================
	bool			bClassic	= false;
	EHsImportResult	eResult		= Signature(pszUtf8Path, bClassic);
	if (eResult != EHsImportResult::Ok)
	{
		return eResult;
	}
	Settings	settings;
	eResult = LoadSettings(pszUtf8Path, pszCfgDir, settings);
	if (eResult != EHsImportResult::Ok)
	{
		return eResult;
	}
	if (bClassic && !IsClassicValid(pszUtf8Path))
	{
		return EHsImportResult::Corrupt;
	}
	// 構成を調べる=================================================================================
	CHsNcFile	nc;
	const int	nStatus	= nc.Open(pszUtf8Path);
	if (nStatus != NC_NOERR)
	{
		return ResultOf(nStatus);
	}
	File	file;
	file.nId = nc.GetId();
	eResult = ScanFile(file);
	if (eResult != EHsImportResult::Ok)
	{
		return eResult;
	}
	int64_t	nTime		= -1;
	int64_t	nTimeVar	= -1;
	FindTime(file, settings, nTime, nTimeVar);
	if (nTime < 0 || file.aDim[nTime].nLen <= 0)
	{
		return EHsImportResult::Unsupported;
	}
	const int64_t	nMaxBytes	= settings.nMaxSizeMB * 1024 * 1024;
	if (file.aDim[nTime].nLen > std::min(STEPS_MAX, nMaxBytes / 8))
	{
		return EHsImportResult::Corrupt;
	}
	// 時間軸と読む変数=============================================================================
	Axis	axis;
	eResult = MakeAxis(file, nTime, nTimeVar, settings.strDataTimeZone, pszTimeZone, axis);
	if (eResult != EHsImportResult::Ok)
	{
		return eResult;
	}
	Selection	sel;
	eResult = SelectVars(file, settings, nTime, nTimeVar, axis, sel);
	if (eResult != EHsImportResult::Ok)
	{
		return eResult;
	}
	// チャンネルの配置-----------------------------------------------------------------------------
	const int64_t		nElapsed	= axis.adElapsed.IsEmpty() ? 0 : 1;
	CHsArray<Channel>	aCh;
	int64_t				nStep		= nElapsed * 8;
	int64_t				nTotal		= 0;
	for (int64_t p = 0; p < sel.aPlan.GetSize(); ++p)
	{
		const Plan&	plan	= sel.aPlan[p];
		for (int64_t k = 0; k < plan.nPoints; ++k)
		{
			Channel	ch;
			ch.nPlan	= p;
			ch.nPoint	= k;
			ch.nOffset	= nStep;
			ch.nType	= plan.nOutType;
			ch.nWidth	= plan.nWidth;
			ch.bNative	= plan.bNative;
			nStep		+= plan.nWidth;
			if (aCh.Add(ch) < 0)
			{
				return EHsImportResult::NoMemory;
			}
		}
		nTotal += plan.nPoints * axis.nSource;
	}
	if (axis.nSteps > nMaxBytes / nStep || nStep > static_cast<int64_t>(UINT32_MAX))
	{
		return EHsImportResult::Corrupt;
	}
	// 読込み=======================================================================================
	if (!image.Create(MakeHeader(file, axis, sel), aCh.GetSize() + nElapsed))
	{
		return EHsImportResult::NoMemory;
	}
	uint8_t*	pData	= image.AddData(axis.nSteps * nStep);
	if (!pData)
	{
		return EHsImportResult::NoMemory;
	}
	for (int64_t s = 0; s < axis.nSteps && nElapsed > 0; ++s)
	{
		const double	d	= axis.adElapsed[s];
		std::memcpy(pData + s * nStep, &d, sizeof(d));
	}
	CHsImportProgress	progress(pProgress, nTotal);
	int64_t				nDone	= 0;
	Channel*			pCh		= aCh.GetData();
	for (int64_t p = 0; p < sel.aPlan.GetSize(); ++p)
	{
		eResult = ReadVar(file, sel.aPlan[p], axis, pCh, pData, nStep, nThreads, progress, nDone);
		if (eResult != EHsImportResult::Ok)
		{
			return eResult;
		}
		pCh += sel.aPlan[p].nPoints;
	}
	// 有効範囲=====================================================================================
	const bool	bGap	= !axis.anStep.IsEmpty();
	bool		bExpand	= false;
	for (int64_t c = 0; c < aCh.GetSize(); ++c)
	{
		Channel&	ch	= aCh[c];
		if (ch.bNative)
		{
			const Plan&	plan	= sel.aPlan[ch.nPlan];
			//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
			// [関数]	LabelSource::Dispatch
			// [機能]	型に応じた型の値を引数にして func を呼ぶ
			// [引数]	nType	: NetCDF の型
			//			func	: 型の値を受け取る関数
			// [戻値]	なし
			// [備考]	数値でない型は何もしない
			//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
			Dispatch(plan.nType, [&](auto type)
			{
				using TYPE = decltype(type);
				if constexpr (std::is_integral_v<TYPE> && sizeof(TYPE) <= 4)
				{
					SetLimits<TYPE>(plan, bGap, ch);
				}
			});
			bExpand = bExpand || ch.bExpand;
		}
	}
	if (bExpand)
	{
		eResult = Expand(sel, axis, aCh, nElapsed, nMaxBytes, image, nStep);
		if (eResult != EHsImportResult::Ok)
		{
			return eResult;
		}
		pData = const_cast<uint8_t*>(image.GetData()) + image.GetSize() - axis.nSteps * nStep;
	}
	// 抜けたステップを埋める-----------------------------------------------------------------------
	if (bGap)
	{
		CHsByteArray	abBlank;
		if (!abBlank.SetSize(nStep))
		{
			return EHsImportResult::NoMemory;
		}
		for (int64_t c = 0; c < aCh.GetSize(); ++c)
		{
			const Channel&	ch		= aCh[c];
			const float		f		= -FLT_MAX;
			const double	d		= -static_cast<double>(FLT_MAX);
			const void*		pFill	= ch.bNative ? static_cast<const void*>(&ch.nFill)
										: ch.nType == HS_TMD_TYPE_R32 ? static_cast<const void*>(&f)
										: static_cast<const void*>(&d);
			std::memcpy(abBlank.GetData() + ch.nOffset, pFill, static_cast<size_t>(ch.nWidth));
		}
		int64_t	nNext	= 0;
		for (int64_t i = 0; i < axis.nSource; ++i)
		{
			for (; nNext < axis.anStep[i]; ++nNext)
			{
				std::memcpy(pData + nNext * nStep, abBlank.GetData(), static_cast<size_t>(nStep));
			}
			++nNext;
		}
	}
	// チャンネル情報とヘッダー=====================================================================
	if (nElapsed > 0)
	{
		double	dLo	= 0.0;
		double	dHi	= 0.0;
		for (int64_t i = 0; i < axis.nSource; ++i)
		{
			dLo	= std::min(dLo, axis.adElapsed[i]);
			dHi	= std::max(dHi, axis.adElapsed[i]);
		}
		HSS_TMD_DATAINFO	info	= {};
		HsImportSetCh(info, HS_TMD_TYPE_R64, 1.0f, ToFloatSafe(dLo), dHi > dLo ? ToFloatSafe(dHi) : ToFloatSafe(dLo) + 1.0f, -1);
		info.fMinLimit	= -FLT_MAX;
		info.fMaxLimit	= FLT_MAX;
		HsImportPut(info.szDeviceName, "NetCDF");
		HsImportPut(info.szDataName, "経過時間");
		HsImportPut(info.szTagName, "ElapsedTime");
		HsImportPut(info.szUnit, "s");
		image.SetChannel(0, info);
	}
	SetChannels(file, sel, aCh, nTime, nElapsed, image);
	HSS_TMD_HEADER	header	= MakeHeader(file, axis, sel);
	const int64_t	nSize	= axis.nSteps * nStep;
	header.dwStepSize	= static_cast<uint32_t>(nStep);
	header.dwStepNum	= static_cast<uint32_t>(axis.nSteps);
	header.dwDataSize	= nSize <= static_cast<int64_t>(UINT32_MAX) ? static_cast<uint32_t>(nSize) : 0;
	image.SetHeader(header);
	return EHsImportResult::Ok;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsReadNETCDF
// [機能]	NetCDF を読み、TMDイメージにする
// [引数]	pszUtf8Path	: データファイルのパス(UTF-8)
//			image		: 出力先
//			pProgress	: 進捗の通知先
//			pszCfgDir	: NETCDF.cfg を探すフォルダー
// [戻値]	読込みの結果
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsImportResult HsReadNETCDF(const char* pszUtf8Path, CHsTmdImage& image, IHsProgress* pProgress, const char* pszCfgDir)
{
	return HsReadNETCDFThreads(pszUtf8Path, image, pProgress, pszCfgDir, 0);
}
