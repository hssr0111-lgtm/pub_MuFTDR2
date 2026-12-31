//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ取込み）
//	ファイル名	:	HsImportCfg.cpp
//	目的		:	取込みの cfg の共通処理
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "import/HsImportCfg.h"

#include <algorithm>
#include <cfloat>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "import/HsImportCommon.h"
#include "import/HsImportOld.h"
#include "lib/HsMeas/HsScaleData.h"
#include "lib/base/HsConv.h"
#include "lib/base/HsFile.h"

namespace
{
	constexpr int64_t	CFG_SIZE_MAX	= 4 * 1024 * 1024;		// 配布する cfg の最大は約200KB
	constexpr int64_t	CFG_CHANNEL_MAX	= 20000;				// cfg のチャンネル定義の行数の上限

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CopyField
	// [機能]	チャンネル情報の指定の位置へ、文字列を終端まで写す
	// [引数]	info	: 写し先のチャンネル情報
	//			nOffset	: 写し始める欄の、構造体の先頭からの位置(byte)
	//			str		: 写す文字列
	// [戻値]	なし
	// [備考]	旧版の strcpy と同じく欄の先頭から写す。後ろの欄へはみ出すのも同じで、構造体の外へは書かない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void CopyField(HSS_TMD_DATAINFO& info, size_t nOffset, const CHsString& str)
	{
		const size_t	nLen	= std::min(std::strlen(str.GetData()) + 1, sizeof(info) - nOffset);
		std::memcpy(reinterpret_cast<char*>(&info) + nOffset, str.GetData(), nLen);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	DataType
	// [機能]	cfg の型の欄を、TMD のデータ型の番号にする
	// [引数]	str	: 型の名前("U16" など。大文字小文字は区別しない)か番号
	// [戻値]	データ型の番号。名前に一致しなければ数値として読んだ値
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int DataType(const CHsString& str)
	{
		const int	nType	= HsTmdTypeFromName(str);
		return nType >= 0 ? nType : HsImportInt(str);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TrimField
	// [機能]	文字列の欄の前後の空白とタブを除く
	// [引数]	pField	: 欄の先頭
	//			nSize	: 欄の大きさ(byte)
	//			nTail	: 欄の先頭から構造体の末尾までの大きさ(byte)
	// [戻値]	なし
	// [備考]	配列へ入れるときの整え(旧版の MakeupData)。整えた結果が欄に入らなければ変えない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TrimField(char* pField, int nSize, int nTail)
	{
		// 終端がなければ、後ろの欄まで1つの文字列になる(旧版と同じ)
		const void*	pEnd	= std::memchr(pField, '\0', static_cast<size_t>(nTail));
		const int	nLen	= pEnd ? static_cast<int>(static_cast<const char*>(pEnd) - pField) : nTail;
		const CHsString	str	= HsImportTrim(CHsString(pField, nLen));
		if (str.GetLength() < nSize - 1)
		{
			std::memcpy(pField, str.GetData(), static_cast<size_t>(str.GetLength()) + 1);
		}
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsImportCfgToSjis
// [機能]	cfg の内容が UTF-8 なら、Shift_JIS にする
// [引数]	abText	: cfg の内容。UTF-8 なら置き換える
//			bReplace	: true:Shift_JIS にない ² ³ µ を似た文字にする
// [戻値]	true:成功(変換が要らない場合を含む)、false:メモリ不足
// [備考]	TMD の文字列は Shift_JIS なので、取込みは Shift_JIS のまま扱う。Shift_JIS にない文字は '?' になる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsImportCfgToSjis(CHsByteArray& abText, bool bReplace)
{
	if (!HsImportIsUtf8(abText))
	{
		return true;
	}
	const char*		p		= reinterpret_cast<const char*>(abText.GetData());
	const int64_t	nBom	= abText.GetSize() >= 3 && std::memcmp(p, "\xEF\xBB\xBF", 3) == 0 ? 3 : 0;
	const CHsString	strUtf8	= CHsString(p + nBom, static_cast<int>(abText.GetSize() - nBom));
	const CHsString	str		= bReplace ? HsImportUtf8ToSjis(strUtf8) : CHsConv::Utf8ToSjis(strUtf8);
	if (!abText.SetSize(str.GetLength()))
	{
		return false;
	}
	if (str.GetLength() > 0)
	{
		std::memcpy(abText.GetData(), str.GetData(), static_cast<size_t>(str.GetLength()));
	}
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsImportFindCfgFile
// [機能]	データと同じフォルダー、pszCfgDir、pszCfgDir/plugins、pszCfgDir/plugin の順に cfg のファイルを探す
// [引数]	pszDataPath	: 読み込むデータのパス
//			pszCfgDir	: cfg のフォルダー。nullptr か空なら探さない
//			pszName		: cfg のファイル名
//			strPath		: 見つかったパスの出力先
// [戻値]	true:見つかった、false:どこにもない(strPath は変えない)
// [備考]	plugin は旧版のフォルダーの名前
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsImportFindCfgFile(const char* pszDataPath, const char* pszCfgDir, const char* pszName, CHsString& strPath)
{
	const char*	pName	= pszDataPath;
	// データのパスからフォルダーの部分を切り出す---------------------------------------------------
	for (const char* p = pszDataPath; *p != '\0'; ++p)
	{
		if (*p == '/' || *p == '\\')
		{
			pName = p + 1;
		}
	}
	// 探す候補を順に並べる-------------------------------------------------------------------------
	CHsArray<CHsString>	astrPath;
	astrPath.Add(CHsString(pszDataPath, static_cast<int>(pName - pszDataPath)) + pszName);
	if (pszCfgDir && *pszCfgDir != '\0')
	{
		astrPath.Add(CHsString(pszCfgDir) + "/" + pszName);
		astrPath.Add(CHsString(pszCfgDir) + "/plugins/" + pszName);
		astrPath.Add(CHsString(pszCfgDir) + "/plugin/" + pszName);
	}
	// 最初に開けたものを使う-----------------------------------------------------------------------
	for (int64_t i = 0; i < astrPath.GetSize(); ++i)
	{
		CHsFile	file;
		if (file.OpenRead(astrPath[i]))
		{
			strPath = astrPath[i];
			return true;
		}
	}
	return false;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsImportLoadCfg
// [機能]	cfg の内容を読み、Shift_JIS にする。ファイルは UTF-8 でも Shift_JIS でもよい
// [引数]	pszDataPath	: 読み込むデータのパス
//			pszCfgDir	: cfg のフォルダー。nullptr 可
//			pszName		: cfg のファイル名
//			abCfg		: 内容の出力先。ファイルがなければ空
//			bReplace	: HsImportCfgToSjis と同じ
// [戻値]	Ok:成功、ReadError:読込みの失敗、Corrupt:ファイルが大きすぎる、NoMemory:メモリ不足
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsImportResult HsImportLoadCfg(const char* pszDataPath, const char* pszCfgDir, const char* pszName, CHsByteArray& abCfg,
	bool bReplace)
{
	CHsString	strPath;
	// ファイルがあればその内容を読む---------------------------------------------------------------
	if (HsImportFindCfgFile(pszDataPath, pszCfgDir, pszName, strPath))
	{
		CHsFile	file;
		if (!file.OpenRead(strPath))
		{
			return EHsImportResult::ReadError;
		}
		const int64_t	nSize	= file.GetSize();
		if (nSize < 0)
		{
			return EHsImportResult::ReadError;
		}
		if (nSize > CFG_SIZE_MAX)
		{
			return EHsImportResult::Corrupt;
		}
		if (!abCfg.SetSize(nSize))
		{
			return EHsImportResult::NoMemory;
		}
		if (nSize > 0 && file.Read(abCfg.GetData(), nSize) != nSize)
		{
			return EHsImportResult::ReadError;
		}
		return HsImportCfgToSjis(abCfg, bReplace) ? EHsImportResult::Ok : EHsImportResult::NoMemory;
	}
	abCfg.RemoveAll();
	return EHsImportResult::Ok;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsImportParseCfgChannel
// [機能]	cfg のチャンネル定義の1行を解釈する(旧版の CHsScaleData::Set)
// [引数]	strLine	: タブ区切りの1行(Shift_JIS)
//			ch		: 解釈した結果の出力先。データ名と単位は前後の空白を除いたもの
// [戻値]	true:チャンネル定義の行、false:項目数が合わない(ch は変えない)
// [備考]	項目数は、4(数式の行)か 11 以上
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsImportParseCfgChannel(const CHsString& strLine, HSS_IMPORT_CFG_CH& ch)
{
	// 項目数の確認---------------------------------------------------------------------------------
	const CHsString	str		= HsImportTrim(strLine);
	const int		nFields	= HsImportGetFieldCount(str, '\t');
	if (nFields != 4 && nFields <= 10)
	{
		return false;
	}
	// 既定値---------------------------------------------------------------------------------------
	ch.info				= {};
	ch.strFunc.Empty();
	HSS_TMD_DATAINFO&	info	= ch.info;
	info.cDataType		= HS_TMD_TYPE_U16;
	info.fSlope			= 0.0002f;
	info.fOffset		= -1.0f;
	info.fMax			= 10.0f;
	info.fFull			= 10.0f;
	info.cDigit			= -1;
	info.fMinLimit		= -FLT_MAX;
	info.fMaxLimit		= FLT_MAX;

	// タブで項目に分ける===========================================================================
	CHsArray<CHsString>	f;
	const char*	p	= str.GetData();
	for (const char* pTab; f.GetSize() < 16 && (pTab = std::strchr(p, '\t')) != nullptr; p = pTab + 1)
	{
		f.Add(CHsString(p, static_cast<int>(pTab - p)));
	}
	f.Add(CHsString(p, static_cast<int>(std::strcspn(p, "\t"))));

	// データ名、タグ、単位-------------------------------------------------------------------------
	CopyField(info, offsetof(HSS_TMD_DATAINFO, szDataName), f[0]);
	CopyField(info, offsetof(HSS_TMD_DATAINFO, szTagName), f[1]);
	CopyField(info, offsetof(HSS_TMD_DATAINFO, szUnit), f[2]);
	// 数式の行、換算の定義の行=====================================================================
	if (nFields == 4)
	{
		ch.strFunc = f[3];
	}
	else
	{
		int	i	= 3;
		if (nFields == 12 || nFields == 13)
		{
			info.cDataType = static_cast<int8_t>(DataType(f[i++]));
		}
		const auto	Next	= [&f, &i]() { return HsImportFloat(HsImportDouble(f[i++])); };
		info.fMin		= Next();
		info.fMax		= Next();
		info.fZero		= Next();
		info.fFull		= Next();
		info.fSlope		= Next();
		info.fOffset	= Next();
		info.cDigit		= static_cast<int8_t>(HsImportInt(f[i++]));
		info.fDelay		= Next();
		if (nFields == 13)
		{
			ch.strFunc = f[12];
		}
		else if (nFields > 14)
		{
			ch.strFunc = f[14];
		}
		if (!(info.fMinLimit < info.fMaxLimit))
		{
			info.fMinLimit	= -FLT_MAX;
			info.fMaxLimit	= FLT_MAX;
		}
	}
	// データ名と単位の前後の空白を除く=============================================================
	char*	pBase	= reinterpret_cast<char*>(&info);
	const auto	Tail	= [](size_t nOffset) { return static_cast<int>(sizeof(HSS_TMD_DATAINFO) - nOffset); };
	TrimField(pBase + offsetof(HSS_TMD_DATAINFO, szDataName), static_cast<int>(sizeof(info.szDataName)),
		Tail(offsetof(HSS_TMD_DATAINFO, szDataName)));
	TrimField(pBase + offsetof(HSS_TMD_DATAINFO, szUnit), static_cast<int>(sizeof(info.szUnit)),
		Tail(offsetof(HSS_TMD_DATAINFO, szUnit)));
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsImportFindCfgTag
// [機能]	タグの一致するチャンネル定義を探す
// [引数]	aCh		: チャンネル定義の配列
//			strTag	: 探すタグ。前後の空白は除く
// [戻値]	一致する最初の位置。なければ -1
// [備考]	大文字小文字は区別しない。空のタグは一致させない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int64_t HsImportFindCfgTag(const CHsArray<HSS_IMPORT_CFG_CH>& aCh, const CHsString& strTag)
{
	const CHsString	str	= HsImportTrim(strTag);
	for (int64_t i = 0; !str.IsEmpty() && i < aCh.GetSize(); ++i)
	{
		const HSS_TMD_DATAINFO&	info	= aCh[i].info;
		const void*				pEnd	= std::memchr(info.szTagName, '\0', sizeof(info.szTagName));
		const int				nLen	= pEnd ? static_cast<int>(static_cast<const char*>(pEnd) - info.szTagName)
											: static_cast<int>(sizeof(info.szTagName));
		if (HsImportEqualNoCase(str, CHsString(info.szTagName, nLen)))
		{
			return i;
		}
	}
	return -1;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsImportLoadCfgChannels
// [機能]	cfg を読み、すべてのチャンネル定義の行を配列にする(区分のない cfg)
// [引数]	pszDataPath	: 読み込むデータのパス
//			pszCfgDir	: cfg のフォルダー。nullptr 可
//			pszName		: cfg のファイル名
//			aCh			: チャンネル定義の追加先
// [戻値]	Ok:成功、Corrupt:定義が多すぎる、NoMemory:メモリ不足、そのほかは HsImportLoadCfg の結果
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsImportResult HsImportLoadCfgChannels(const char* pszDataPath, const char* pszCfgDir, const char* pszName,
	CHsArray<HSS_IMPORT_CFG_CH>& aCh)
{
	// cfg の内容を読む-----------------------------------------------------------------------------
	CHsByteArray			abCfg;
	const EHsImportResult	eResult	= HsImportLoadCfg(pszDataPath, pszCfgDir, pszName, abCfg);
	if (eResult != EHsImportResult::Ok)
	{
		return eResult;
	}
	// チャンネル定義の行を集める-------------------------------------------------------------------
	CHsImportLineReader	reader;
	reader.OpenMemory(abCfg.GetData(), abCfg.GetSize());
	CHsString			strLine;
	HSS_IMPORT_CFG_CH	ch	= {};
	while (reader.ReadTextLine(strLine))
	{
		if (HsImportParseCfgChannel(strLine, ch))
		{
			if (aCh.GetSize() >= CFG_CHANNEL_MAX)
			{
				return EHsImportResult::Corrupt;
			}
			if (aCh.Add(ch) < 0)
			{
				return EHsImportResult::NoMemory;
			}
		}
	}
	return EHsImportResult::Ok;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsImportAddList
// [機能]	"キー=値,値,..." の値を一覧に足す(区分ごとの条件を持つ cfg)
// [引数]	strLine	: cfg の1行
//			astr	: 追加先。空の値は足さない
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void HsImportAddList(const CHsString& strLine, CHsStringArray& astr)
{
	const CHsString	strData	= HsImportGetField(strLine, '=', 1);
	const int		nCount	= HsImportGetFieldCount(strData, ',');
	for (int i = 0; i < nCount; ++i)
	{
		const CHsString	str	= HsImportTrim(HsImportGetField(strData, ',', i));
		if (!str.IsEmpty())
		{
			astr.Add(str);
		}
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsImportWidenType
// [機能]	8bit の型を 16bit にする(区分ごとの条件を持つ cfg)
// [引数]	info	: 変えるチャンネル情報
// [戻値]	なし
// [備考]	U8 は U16、S8 は S16 にする。ほかの型は変えない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void HsImportWidenType(HSS_TMD_DATAINFO& info)
{
	if (info.cDataType == HS_TMD_TYPE_U8)
	{
		info.cDataType = HS_TMD_TYPE_U16;
	}
	else if (info.cDataType == HS_TMD_TYPE_S8)
	{
		info.cDataType = HS_TMD_TYPE_S16;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsImportSetMinLimit
// [機能]	欠測とみなす下限を、型に合わせる
// [引数]	info	: 変えるチャンネル情報
// [戻値]	なし
// [備考]	S16 と R32 のほかの型は変えない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void HsImportSetMinLimit(HSS_TMD_DATAINFO& info)
{
	if (info.cDataType == HS_TMD_TYPE_S16)
	{
		info.fMinLimit = -INT16_MAX + 1;
	}
	else if (info.cDataType == HS_TMD_TYPE_R32)
	{
		info.fMinLimit = -FLT_MAX + 1;
	}
}
