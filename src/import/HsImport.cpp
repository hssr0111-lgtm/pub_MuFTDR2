//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ取込み）
//	ファイル名	:	HsImport.cpp
//	目的		:	形式の登録表と判定。プラグインの登録と呼出し
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "import/HsImport.h"

#include <cstddef>
#include <cstring>
#include <new>

namespace
{
	constexpr int	FORMAT_MAX	= 100;	// 登録できる形式の数の上限
	constexpr char	TEXT_FIRST_ID[]	= "JMA";	// 初めの順で、テキストの先頭にする形式

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	取込みの形式の登録表。起動時にプラグインを登録する
	//-----------------------------------------------------------------------------------------------------------------
	const HsImportPlugin*	g_apDefault[FORMAT_MAX]	= {};	// 初めの順
	const HsImportPlugin*	g_apFormat[FORMAT_MAX]	= {};	// 並びが判定の順
	CHsStringArray			g_astrOrder;					// 指定された判定の順(識別名)。空は初めの順
	int						g_nFormats				= 0;	// 登録されている形式の数
	CHsString				g_strTimeZone;					// プラグインに渡す時間帯。空は UTC のまま

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	プラグインに渡す進捗の中継の状態
	//-----------------------------------------------------------------------------------------------------------------
	struct ProgressRelay
	{
		IHsProgress*		pProgress	= nullptr;				// 中継先。nullptr なら常に続行
		EHsImportResult		eError		= EHsImportResult::Ok;	// 通知先が例外を投げたときの結果
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	RelayProgress
	// [機能]	プラグインからの進捗の通知を IHsProgress に渡す
	// [引数]	pUser	: ProgressRelay
	//			nDone	: 進んだ量
	//			nTotal	: 全体の量
	// [戻値]	1:続行、0:中止
	// [備考]	例外はプラグインとの境界を越えさせず、結果を覚えて中止にする
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int32_t RelayProgress(void* pUser, int64_t nDone, int64_t nTotal)
	{
		ProgressRelay&	relay	= *static_cast<ProgressRelay*>(pUser);
		try
		{
			return !relay.pProgress || relay.pProgress->OnProgress(nDone, nTotal) ? 1 : 0;
		}
		catch (const std::bad_alloc&)
		{
			relay.eError = EHsImportResult::NoMemory;
		}
		catch (...)
		{
			relay.eError = EHsImportResult::ReadError;
		}
		return 0;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	プラグインが読んだイメージを持ち、破棄するときにプラグインに解放させる
	// [備考]	解放するのは、読込みが成功を返したときだけ
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CHsPluginImage
	{
	public:
		CHsPluginImage() = default;
		CHsPluginImage(const CHsPluginImage&)				= delete;
		CHsPluginImage& operator=(const CHsPluginImage&)	= delete;

		~CHsPluginImage()
		{
			if (m_pPlugin)
			{
				m_pPlugin->pfnFree(&m_image);
			}
		}

		// プラグインで読む。1つのオブジェクトで1回だけ呼ぶ
		EHsImportResult	Read(const HsImportPlugin& plugin, const char* pszUtf8Path, IHsProgress* pProgress,
							const char* pszCfgDir);
		const uint8_t*	GetData() const		{ return m_image.pData;	}
		int64_t			GetSize() const		{ return m_image.nSize;	}
		// 拡張情報。版4より前のプラグインでは、なし
		const uint8_t*	GetExtData() const	{ return m_bExt ? m_image.pExt : nullptr;	}
		int64_t			GetExtSize() const	{ return m_bExt && m_image.pExt ? m_image.nExt : 0;	}

	private:
		HsImportImage			m_image		= {};			// プラグインが設定したイメージ
		const HsImportPlugin*	m_pPlugin	= nullptr;		// 解放が要るときのプラグイン
		bool					m_bExt		= false;		// true:プラグインが拡張情報の欄を持つ版
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	IsGroupImage
	// [機能]	プラグインが返したイメージが、グループのイメージかを調べる
	// [引数]	image	: プラグインが設定したイメージ
	// [戻値]	true:ヘッダーの nType が HS_TMD_COMPRESS_GROUPS
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool IsGroupImage(const HsImportImage& image)
	{
		int32_t	nType	= 0;
		if (image.nSize < static_cast<int64_t>(sizeof(HSS_TMD_HEADER)))
		{
			return false;
		}
		std::memcpy(&nType, image.pData + offsetof(HSS_TMD_HEADER, nType), sizeof(nType));
		return nType == HS_TMD_COMPRESS_GROUPS;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	IsVersion2Image
	// [機能]	グループのイメージのデータ部が、版2(疎な表を持てる)かを調べる
	// [引数]	image	: IsGroupImage が true のイメージ
	// [戻値]	true:版2以上
	// [備考]	大きさが足りないものは false(読込みで壊れていると分かる)
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool IsVersion2Image(const HsImportImage& image)
	{
		uint32_t	dwChannels	= 0;
		std::memcpy(&dwChannels, image.pData + offsetof(HSS_TMD_HEADER, dwChNum), sizeof(dwChannels));
		const int64_t	nTop	= sizeof(HSS_TMD_HEADER) + dwChannels * static_cast<int64_t>(sizeof(HSS_TMD_DATAINFO));
		uint16_t		wVersion	= 0;
		if (image.nSize - nTop < static_cast<int64_t>(sizeof(HSS_TMD_BLOCK_HEADER)))
		{
			return false;
		}
		std::memcpy(&wVersion, image.pData + nTop + offsetof(HSS_TMD_BLOCK_HEADER, wVersion), sizeof(wVersion));
		return wVersion >= HS_TMD_BLOCK_VERSION2;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CHsPluginImage::Read
	// [機能]	プラグインの読込み関数を呼び、戻値を取込みの結果にする
	// [引数]	plugin		: プラグインの情報
	//			pszUtf8Path	: 読み込むファイルのパス(UTF-8)
	//			pProgress	: 進捗の通知先。nullptr 可
	//			pszCfgDir	: cfg を探すフォルダー。nullptr 可
	// [戻値]	取込みの結果。知らない戻値と、成功なのにイメージが空のときは Unsupported。
	//			版1のプラグインがグループのイメージを、版2以下のプラグインが版2のデータ部を返したら Corrupt
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	EHsImportResult CHsPluginImage::Read(const HsImportPlugin& plugin, const char* pszUtf8Path, IHsProgress* pProgress,
		const char* pszCfgDir)
	{
		ProgressRelay		relay	= { pProgress };
		const HsImportHost	host	= { &relay, RelayProgress, pszCfgDir,
			g_strTimeZone.IsEmpty() ? nullptr : g_strTimeZone.GetData() };
		m_bExt = plugin.nAbi >= HS_IMPORT_PLUGIN_ABI_EXT;
		const int32_t		nResult	= plugin.pfnRead(pszUtf8Path, &host, &m_image);
		if (nResult == HS_IMPORT_PLUGIN_OK)
		{
			m_pPlugin = &plugin;		// 中身が空でも解放は呼ぶ
		}
		if (relay.eError != EHsImportResult::Ok)
		{
			return relay.eError;
		}
		switch (nResult)
		{
		case HS_IMPORT_PLUGIN_OK:
			if (!m_image.pData || m_image.nSize <= 0)
			{
				return EHsImportResult::Unsupported;
			}
			if (IsGroupImage(m_image) && (plugin.nAbi < HS_IMPORT_PLUGIN_ABI_GROUPS
				|| (plugin.nAbi < HS_IMPORT_PLUGIN_ABI_SPARSE && IsVersion2Image(m_image))))
			{
				return EHsImportResult::Corrupt;
			}
			return EHsImportResult::Ok;
		case HS_IMPORT_PLUGIN_OPEN_ERROR:	return EHsImportResult::OpenError;
		case HS_IMPORT_PLUGIN_UNSUPPORTED:	return EHsImportResult::Unsupported;
		case HS_IMPORT_PLUGIN_CORRUPT:		return EHsImportResult::Corrupt;
		case HS_IMPORT_PLUGIN_NO_MEMORY:	return EHsImportResult::NoMemory;
		case HS_IMPORT_PLUGIN_CANCELED:		return EHsImportResult::Canceled;
		case HS_IMPORT_PLUGIN_READ_ERROR:	return EHsImportResult::ReadError;
		}
		return EHsImportResult::Unsupported;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	IsBefore
	// [機能]	判定の順で a が b より前かを調べる
	// [引数]	a, b	: 比べる形式
	// [戻値]	true:前、false:後か同じ
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool IsBefore(const HsImportPlugin& a, const HsImportPlugin& b)
	{
		if (a.nText != b.nText)
		{
			return a.nText < b.nText;
		}
		// JMA の CSV は、区切りテキストとしても読めるので、テキストの先頭にする
		const bool	bFirstA	= a.nText != 0 && std::strcmp(a.pszId, TEXT_FIRST_ID) == 0;
		const bool	bFirstB	= b.nText != 0 && std::strcmp(b.pszId, TEXT_FIRST_ID) == 0;
		return bFirstA != bFirstB ? bFirstA : std::strcmp(a.pszId, b.pszId) < 0;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ApplyOrder
	// [機能]	指定の順と初めの順から、判定の順を作る
	// [引数]	なし
	// [戻値]	なし
	// [備考]	指定にない形式は、初めの順で自分より後の形式のうち、並びで最初にあるものの前に入れる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void ApplyOrder()
	{
		int		nCount	= 0;
		bool	abUsed[FORMAT_MAX]	= {};
		for (int64_t i = 0; i < g_astrOrder.GetSize(); ++i)
		{
			for (int n = 0; n < g_nFormats; ++n)
			{
				if (!abUsed[n] && g_astrOrder[i] == g_apDefault[n]->pszId)
				{
					abUsed[n]			= true;
					g_apFormat[nCount++]	= g_apDefault[n];
					break;
				}
			}
		}
		for (int n = 0; n < g_nFormats; ++n)
		{
			if (abUsed[n])
			{
				continue;
			}
			int	nIndex	= 0;
			while (nIndex < nCount && !IsBefore(*g_apDefault[n], *g_apFormat[nIndex]))
			{
				++nIndex;
			}
			for (int j = nCount; j > nIndex; --j)
			{
				g_apFormat[j] = g_apFormat[j - 1];
			}
			g_apFormat[nIndex] = g_apDefault[n];
			++nCount;
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FromLoadResult
	// [機能]	TMD の読込みの結果を、取込みの結果に置き換える
	// [引数]	eResult	: TMD の読込みの結果
	// [戻値]	対応する取込みの結果。NotTmd は Unsupported
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	EHsImportResult FromLoadResult(EHsLoadResult eResult)
	{
		switch (eResult)
		{
		case EHsLoadResult::Ok:			return EHsImportResult::Ok;
		case EHsLoadResult::OpenError:	return EHsImportResult::OpenError;
		case EHsLoadResult::NotTmd:		return EHsImportResult::Unsupported;
		case EHsLoadResult::Corrupt:	return EHsImportResult::Corrupt;
		case EHsLoadResult::NoMemory:	return EHsImportResult::NoMemory;
		case EHsLoadResult::Canceled:	return EHsImportResult::Canceled;
		case EHsLoadResult::ReadError:	return EHsImportResult::ReadError;
		case EHsLoadResult::Unsupported:	return EHsImportResult::NewFormat;
		}
		return EHsImportResult::ReadError;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsGetImportFormatCount
// [機能]	登録されている形式の数を返す
// [引数]	なし
// [戻値]	形式の数
// [備考]	登録(HsImportAddPlugin)は起動時だけで、以後は登録表を読むだけという前提
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int HsGetImportFormatCount()
{
	return g_nFormats;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsGetImportFormat
// [機能]	登録順の番号で形式を返す
// [引数]	nIndex	: 形式の番号(0 ～ 個数-1)
// [戻値]	形式の情報。範囲外は nullptr
// [備考]	登録は起動時だけで、以後は読むだけという前提なので、排他はしない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
const HsImportPlugin* HsGetImportFormat(int nIndex)
{
	return nIndex >= 0 && nIndex < g_nFormats ? g_apFormat[nIndex] : nullptr;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsGetDefaultImportFormat
// [機能]	初めの順の番号で形式を返す
// [引数]	nIndex	: 形式の番号(0 ～ 個数-1)
// [戻値]	形式の情報。範囲外は nullptr
// [備考]	順の指定に左右されない。ファイルを選ぶ画面の絞り込みのように、番号を保存する所で使う
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
const HsImportPlugin* HsGetDefaultImportFormat(int nIndex)
{
	return nIndex >= 0 && nIndex < g_nFormats ? g_apDefault[nIndex] : nullptr;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsImportSetOrder
// [機能]	判定の順を指定する
// [引数]	astrId	: 識別名の並び。空なら初めの順
// [戻値]	なし
// [備考]	起動時と、「プラグイン情報」で変えたときに呼ぶ。読込みの途中では呼ばない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void HsImportSetOrder(const CHsStringArray& astrId)
{
	g_astrOrder = astrId;
	ApplyOrder();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsImportAddPlugin
// [機能]	プラグインの形式を登録表に加える
// [引数]	pPlugin	: プラグインの情報。プログラムの終了まで有効であること
// [戻値]	true:登録した、false:版か内容が合わないか、数の上限を超える
// [備考]	バイナリ、テキストの順で、それぞれ識別名の順に入れる(旧版の判定の順)。同じ識別名の形式は置き換える。
//			起動時だけに呼ぶ
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsImportAddPlugin(const HsImportPlugin* pPlugin)
{
	// 内容の確認。版が違うと後ろの項目の意味がわからないので、最初に版を見る-----------------------
	if (!pPlugin || pPlugin->nAbi < HS_IMPORT_PLUGIN_ABI_MIN || pPlugin->nAbi > HS_IMPORT_PLUGIN_ABI)
	{
		return false;
	}
	if ((pPlugin->nText != 0 && pPlugin->nText != 1) || !pPlugin->pszId || !pPlugin->pszName || !pPlugin->pszWild
		|| !pPlugin->pszVersion || !pPlugin->pfnRead || !pPlugin->pfnFree || pPlugin->pszId[0] == '\0')
	{
		return false;
	}
	// 同じ識別名の形式を外す-----------------------------------------------------------------------
	for (int i = 0; i < g_nFormats; ++i)
	{
		if (std::strcmp(g_apDefault[i]->pszId, pPlugin->pszId) == 0)
		{
			--g_nFormats;
			for (int j = i; j < g_nFormats; ++j)
			{
				g_apDefault[j] = g_apDefault[j + 1];
			}
			break;
		}
	}
	if (g_nFormats >= FORMAT_MAX)
	{
		return false;
	}
	// 並びの位置に入れる---------------------------------------------------------------------------
	int	nIndex	= g_nFormats;
	while (nIndex > 0 && IsBefore(*pPlugin, *g_apDefault[nIndex - 1]))
	{
		g_apDefault[nIndex] = g_apDefault[nIndex - 1];
		--nIndex;
	}
	g_apDefault[nIndex] = pPlugin;
	++g_nFormats;
	ApplyOrder();
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsImportSetTimeZone
// [機能]	UTC で記録された形式を読むときに直す時間帯を指定する
// [引数]	pszTimeZone	: "local" "UTC" "+09:00" の形。nullptr か空なら UTC のまま
// [戻値]	なし
// [備考]	起動時に呼ぶ。以後の全部の読込み(開く、再読込、追加、マージ、一括処理)に使う
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void HsImportSetTimeZone(const char* pszTimeZone)
{
	g_strTimeZone = pszTimeZone;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsImportFile
// [機能]	TMD として読み、TMD でなければ登録順に各形式を試して、最初に受理した形式で読み込む
// [引数]	pszUtf8Path	: 読み込むファイルのパス(UTF-8)
//			data		: 読込み先のデータ。失敗や中止では変えない
//			pProgress	: 進捗の通知先。nullptr 可
//			pszCfgDir	: データと同じフォルダーに cfg がないときに探すフォルダー。nullptr 可
//			ppFormat	: 採用した形式の出力先。TMD と失敗は nullptr。引数自体も nullptr 可
// [戻値]	取込みの結果。どの形式も受理しないときは Unsupported
// [備考]	形式の Unsupported と Corrupt は次の形式を試し、中止やメモリ不足などはそこで打ち切る
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsImportResult HsImportFile(const char* pszUtf8Path, CHsDataMF& data, IHsProgress* pProgress, const char* pszCfgDir,
	const HsImportPlugin** ppFormat)
{
	// 出力の初期化---------------------------------------------------------------------------------
	if (ppFormat)
	{
		*ppFormat = nullptr;
	}
	// TMD 形式の読込み=============================================================================
	const EHsLoadResult	eTmd	= data.Load(pszUtf8Path, pProgress);
	if (eTmd != EHsLoadResult::NotTmd)
	{
		return FromLoadResult(eTmd);
	}
	// 他の形式を登録順に試す=======================================================================
	try
	{
		for (int i = 0; i < HsGetImportFormatCount(); ++i)
		{
			const HsImportPlugin&	format	= *HsGetImportFormat(i);
			CHsPluginImage			image;
			const EHsImportResult	eRead	= image.Read(format, pszUtf8Path, pProgress, pszCfgDir);
			if (eRead == EHsImportResult::Unsupported || eRead == EHsImportResult::Corrupt)
			{
				continue;
			}
			if (eRead != EHsImportResult::Ok)
			{
				return eRead;		// 中止やメモリ不足では次の形式を試さない
			}
			// 読めたイメージをデータに展開する-----------------------------------------------------
			const EHsLoadResult	eLoad	= data.LoadImage(image.GetData(), image.GetSize(), pszUtf8Path,
				image.GetExtData(), image.GetExtSize());
			if (eLoad == EHsLoadResult::NoMemory)
			{
				return EHsImportResult::NoMemory;
			}
			if (eLoad == EHsLoadResult::Ok)
			{
				if (ppFormat)
				{
					*ppFormat = &format;
				}
				return EHsImportResult::Ok;
			}
		}
	}
	catch (const std::bad_alloc&)
	{
		return EHsImportResult::NoMemory;
	}
	return EHsImportResult::Unsupported;
}
