//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（取込みのプラグイン）
//	ファイル名	:	HsPluginCommon.cpp
//	目的		:	取込みの読込み関数を、プラグインの境界の形に包む共通の処理
//	作成		:	2026/12/28	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "HsPluginCommon.h"

#include <memory>
#include <new>

namespace
{
	// 境界の番号は、取込みの結果の番号をそのまま使う
	static_assert(static_cast<int>(EHsImportResult::Ok) == HS_IMPORT_PLUGIN_OK);
	static_assert(static_cast<int>(EHsImportResult::OpenError) == HS_IMPORT_PLUGIN_OPEN_ERROR);
	static_assert(static_cast<int>(EHsImportResult::Unsupported) == HS_IMPORT_PLUGIN_UNSUPPORTED);
	static_assert(static_cast<int>(EHsImportResult::Corrupt) == HS_IMPORT_PLUGIN_CORRUPT);
	static_assert(static_cast<int>(EHsImportResult::NoMemory) == HS_IMPORT_PLUGIN_NO_MEMORY);
	static_assert(static_cast<int>(EHsImportResult::Canceled) == HS_IMPORT_PLUGIN_CANCELED);
	static_assert(static_cast<int>(EHsImportResult::ReadError) == HS_IMPORT_PLUGIN_READ_ERROR);

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	本体の進捗の通知先を、取込みの読込み関数が使う IHsProgress にする
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CHsHostProgress : public IHsProgress
	{
	public:
		explicit CHsHostProgress(const HsImportHost& host) : m_host(host)	{}

		// false を返すと中止する
		bool OnProgress(int64_t nDone, int64_t nTotal) override
		{
			return !m_host.pfnProgress || m_host.pfnProgress(m_host.pUser, nDone, nTotal) != 0;
		}

	private:
		const HsImportHost&	m_host;		// 本体から渡されたもの
	};
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPluginRead
// [機能]	読込み関数で CHsTmdImage に読み、その中身を複写せずに境界の形で返す
// [引数]	pfnRead		: 読込み関数
//			pszUtf8Path	: 読み込むファイルのパス(UTF-8)
//			pHost		: 本体から渡されたもの
//			pImage		: 出力先。成功のときだけ設定する
//			pfnReadZone	: nullptr でなければ、pfnRead の代わりに時間帯も渡して呼ぶ
// [戻値]	HS_IMPORT_PLUGIN_xxx
// [備考]	CHsTmdImage は pOwner に持たせ、HsPluginFree で解放する
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int32_t HsPluginRead(FuncHsImportRead pfnRead, const char* pszUtf8Path, const HsImportHost* pHost, HsImportImage* pImage,
	FuncHsImportReadZone pfnReadZone)
{
	if (!pszUtf8Path || !pHost || !pImage)
	{
		return HS_IMPORT_PLUGIN_READ_ERROR;
	}
	try
	{
		auto					pTmd	= std::make_unique<CHsTmdImage>();
		CHsHostProgress			progress(*pHost);
		const EHsImportResult	eResult	= pfnReadZone
			? pfnReadZone(pszUtf8Path, *pTmd, &progress, pHost->pszCfgDir, pHost->pszTimeZone)
			: pfnRead(pszUtf8Path, *pTmd, &progress, pHost->pszCfgDir);
		if (eResult == EHsImportResult::Ok)
		{
			pImage->pData	= pTmd->GetData();
			pImage->nSize	= pTmd->GetSize();
			pImage->pOwner	= pTmd.release();
		}
		return static_cast<int32_t>(eResult);
	}
	catch (const std::bad_alloc&)
	{
		return HS_IMPORT_PLUGIN_NO_MEMORY;
	}
	catch (...)
	{
		return HS_IMPORT_PLUGIN_READ_ERROR;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPluginFree
// [機能]	HsPluginRead が返したイメージを解放する
// [引数]	pImage	: 解放するイメージ。nullptr 可
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void HsPluginFree(HsImportImage* pImage)
{
	if (pImage)
	{
		delete static_cast<CHsTmdImage*>(pImage->pOwner);
		*pImage = {};
	}
}
