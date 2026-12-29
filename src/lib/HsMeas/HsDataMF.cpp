//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsDataMF.cpp
//	目的		:	計測データ(TMD)の読込みと参照
//	作成		:	2026/12/22	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "lib/HsMeas/HsDataMF.h"

#include <cmath>
#include <cstring>
#include <new>
#include <utility>

#include "lib/HsMeas/HsBlosc2.h"
#include "lib/HsMeas/HsNifsq8.h"
#include "lib/HsMeas/HsTmdText.h"
#include "lib/base/HsConv.h"
#include "lib/base/HsCrc32.h"

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsDataSourceクラスの宣言、TMD の読込み元(ファイルかメモリ)
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsDataSource
{
public:
	// ファイルから読む
	explicit CHsDataSource(CHsFile& file) : m_pFile(&file), m_nSize(file.GetSize()) {}
	// メモリから読む
	CHsDataSource(const uint8_t* p, int64_t nSize) : m_p(p), m_nSize(nSize) {}

	CHsFile*	GetFile() const			{ return m_pFile;		}		// メモリなら nullptr
	int64_t		GetSize() const			{ return m_nSize;		}
	bool		HasError() const		{ return m_pFile && m_pFile->HasError();	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CHsDataSource::Read
	// [機能]	現在の位置から読み出して、位置を進める
	// [引数]	pBuf	: 読込み先
	//			nBytes	: 読み出す大きさ [byte]
	// [戻値]	読み出した大きさ [byte]
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int64_t		Read(void* pBuf, int64_t nBytes)
	{
		if (m_pFile)
		{
			return m_pFile->Read(pBuf, nBytes);
		}
		const int64_t	nRead	= std::clamp<int64_t>(nBytes, 0, m_nSize - m_nPos);
		if (nRead > 0)
		{
			std::memcpy(pBuf, m_p + m_nPos, static_cast<size_t>(nRead));
			m_nPos += nRead;
		}
		return nRead;
	}

private:
	CHsFile*		m_pFile	= nullptr;	// 読込み元のファイル。メモリなら nullptr
	const uint8_t*	m_p		= nullptr;	// 読込み元のメモリー
	int64_t			m_nSize	= 0;		// 全体の大きさ [byte]
	int64_t			m_nPos	= 0;		// メモリーの読出し位置
};

namespace
{
	constexpr int64_t	READ_CHUNK			= 4 * 1024 * 1024;	// 非圧縮のデータを一度に読む大きさの下限 [byte]
	constexpr int64_t	PROGRESS_COUNT		= 200;				// 進み具合を知らせる回数の目安
	constexpr int64_t	NIFSQ8_HEADER_SIZE	= 8;				// NIFSQ8 の圧縮データの先頭部分の大きさ [byte]

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FieldToString
	// [機能]	ヘッダーの固定長の文字列の欄を UTF-8 の文字列にする
	// [引数]	pField	: 欄の先頭
	//			nSize	: 欄の大きさ [byte]
	//			eMagic	: TMD の版。Mk1 は Shift_JIS から変換する
	// [戻値]	文字列(最初の 0 まで)
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	CHsString FieldToString(const char* pField, int nSize, EHsTmdMagic eMagic)
	{
		const void*	pEnd	= std::memchr(pField, '\0', static_cast<size_t>(nSize));
		const int	nLen	= pEnd ? static_cast<int>(static_cast<const char*>(pEnd) - pField) : nSize;
		return eMagic == EHsTmdMagic::Mk2 ? CHsString(pField, nLen) : CHsConv::SjisToUtf8(pField, nLen);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Notify
	// [機能]	進み具合を知らせる
	// [引数]	pProgress	: 通知先、nullptr なら何もしない
	//			nDone		: 済んだ数
	//			nTotal		: 全体の数
	// [戻値]	false:中止する
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool Notify(IHsProgress* pProgress, int64_t nDone, int64_t nTotal)
	{
		return !pProgress || pProgress->OnProgress(nDone, nTotal);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	DaysFromCivil
	// [機能]	1970/01/01 からの日数を求める(グレゴリオ暦)
	// [引数]	nYear	: 年
	//			nMonth	: 月
	//			nDay	: 日
	// [戻値]	日数
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int64_t DaysFromCivil(int64_t nYear, int64_t nMonth, int64_t nDay)
	{
		nYear -= nMonth <= 2;
		const int64_t	nEra	= (nYear >= 0 ? nYear : nYear - 399) / 400;
		const int64_t	nYoe	= nYear - nEra * 400;
		const int64_t	nDoy	= (153 * (nMonth > 2 ? nMonth - 3 : nMonth + 9) + 2) / 5 + nDay - 1;
		const int64_t	nDoe	= nYoe * 365 + nYoe / 4 - nYoe / 100 + nDoy;
		return nEra * 146097 + nDoe - 719468;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	DaysOfMonth
	// [機能]	月の日数を返す
	// [引数]	nYear	: 年
	//			nMonth	: 月。1～12 の外は 1 月とする
	// [戻値]	日数
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int DaysOfMonth(int nYear, int nMonth)
	{
		static constexpr int	DAYS[12]	= { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
		if (nMonth < 1 || nMonth > 12)
		{
			nMonth = 1;
		}
		const bool	bLeap	= (nYear % 4 == 0 && nYear % 100 != 0) || nYear % 400 == 0;
		return DAYS[nMonth - 1] + ((nMonth == 2 && bLeap) ? 1 : 0);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataMF::Load
// [機能]	ファイルから TMD を読み込む
// [引数]	pszUtf8Path	: ファイル名(UTF-8)
//			pProgress	: 進み具合の通知先、nullptr なら通知しない
// [戻値]	結果。失敗や中止のときは、読む前の内容を保つ
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsLoadResult CHsDataMF::Load(const char* pszUtf8Path, IHsProgress* pProgress)
{
	CHsFile	file;
	if (!file.OpenRead(pszUtf8Path))
	{
		return EHsLoadResult::OpenError;
	}
	CHsDataSource	source(file);
	return LoadFrom(source, pszUtf8Path, pProgress);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataMF::LoadImage
// [機能]	メモリー上の TMD イメージを読み込む
// [引数]	pImage		: イメージの先頭。nullptr は大きさ 0 とする
//			nSize		: イメージの大きさ [byte]
//			pszUtf8Path	: 元のファイル名として持つ文字列
// [戻値]	結果。失敗のときは前の内容を保つ
// [備考]	非圧縮と、グループのイメージだけ
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsLoadResult CHsDataMF::LoadImage(const uint8_t* pImage, int64_t nSize, const char* pszUtf8Path)
{
	CHsDataSource	source(pImage, pImage ? std::max<int64_t>(0, nSize) : 0);
	return LoadFrom(source, pszUtf8Path, nullptr);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataMF::LoadFrom
// [機能]	読込み元から読み、成功したときだけ内容を入れ替える
// [引数]	source		: 読込み元
//			pszUtf8Path	: ファイル名(UTF-8)
//			pProgress	: 進み具合の通知先、nullptr なら通知しない
// [戻値]	結果
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsLoadResult CHsDataMF::LoadFrom(CHsDataSource& source, const char* pszUtf8Path, IHsProgress* pProgress)
{
	try
	{
		// 作業用に組み立て、成功したときだけ入れ替える
		CHsDataMF			work;
		const EHsLoadResult	eResult	= work.Read(source, pProgress);
		if (source.HasError())
		{
			return EHsLoadResult::ReadError;
		}
		if (eResult == EHsLoadResult::Ok)
		{
			work.m_strFileName	= pszUtf8Path;
			*this				= std::move(work);
		}
		return eResult;
	}
	catch (const std::bad_alloc&)
	{
		return EHsLoadResult::NoMemory;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataMF::Read
// [機能]	ヘッダー、チャンネル情報、データを順に読む
// [引数]	source		: 読込み元
//			pProgress	: 進み具合の通知先、nullptr なら通知しない
// [戻値]	結果
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsLoadResult CHsDataMF::Read(CHsDataSource& source, IHsProgress* pProgress)
{
	// ヘッダーの読込みと版の判定===================================================================
	const int64_t	nFileSize	= source.GetSize();
	if (nFileSize < 0)
	{
		return EHsLoadResult::ReadError;
	}

	HSS_TMD_HEADER	header		= {};
	const int64_t	nHeaderRead	= source.Read(&header, sizeof(header));
	if (nHeaderRead < HS_TMD_MAGIC_LEN)
	{
		return EHsLoadResult::NotTmd;
	}
	if (std::memcmp(header.szMagic, HS_TMD_MAGIC_MK1, HS_TMD_MAGIC_LEN) == 0)
	{
		m_eMagic = EHsTmdMagic::Mk1;
	}
	else if (std::memcmp(header.szMagic, HS_TMD_MAGIC_MK2, HS_TMD_MAGIC_LEN) == 0)
	{
		m_eMagic = EHsTmdMagic::Mk2;
	}
	else
	{
		return EHsLoadResult::NotTmd;
	}
	if (nHeaderRead != static_cast<int64_t>(sizeof(header)))
	{
		return EHsLoadResult::Corrupt;
	}

	// チャンネル数がファイルの大きさに収まるかの確認-----------------------------------------------
	const int64_t	nChannels	= header.dwChNum;
	const int64_t	nInfoRest	= nFileSize - static_cast<int64_t>(sizeof(header));
	if (nChannels <= 0 || header.dwStepSize == 0
		|| nChannels > nInfoRest / static_cast<int64_t>(sizeof(HSS_TMD_DATAINFO))
		|| nChannels > INT32_MAX)
	{
		return EHsLoadResult::Corrupt;
	}
	ApplyHeader(header);

	// チャンネル情報の読込み=======================================================================
	if (!m_aScale.SetSize(nChannels))
	{
		return EHsLoadResult::NoMemory;
	}
	for (int64_t i = 0; i < nChannels; ++i)
	{
		HSS_TMD_DATAINFO	info	= {};
		if (source.Read(&info, sizeof(info)) != static_cast<int64_t>(sizeof(info)))
		{
			return EHsLoadResult::ReadError;
		}
		m_aScale[i] = CHsScaleData(info, m_eMagic == EHsTmdMagic::Mk2);
	}
	// ステップ内の位置と、遅れのステップ数の計算---------------------------------------------------
	int64_t	nCalcSize	= 0;
	if (!m_aScale.MakeOffsetTable(nCalcSize) || nCalcSize > static_cast<int64_t>(m_dwStepSize))
	{
		return EHsLoadResult::Corrupt;
	}
	m_aScale.CalcOffset(m_fSmpRate, m_nSmpRateType);

	// データの読込み===============================================================================
	const int64_t	nRest	= nInfoRest - nChannels * static_cast<int64_t>(sizeof(HSS_TMD_DATAINFO));
	switch (m_nCompress)
	{
	case HS_TMD_COMPRESS_NONE:		return ReadRaw(source, nRest, pProgress);
	case HS_TMD_COMPRESS_NIFSQ8:	// 復号器はファイルから読む
		return source.GetFile() ? ReadNifsq8(*source.GetFile(), nRest, pProgress) : EHsLoadResult::Corrupt;
	case HS_TMD_COMPRESS_BLOSC2:	// 索引の位置を移動して読むので、ファイルだけ
		return source.GetFile() ? ReadBlosc2(*source.GetFile(), nRest, pProgress) : EHsLoadResult::Corrupt;
	case HS_TMD_COMPRESS_GROUPS:	// メモリ専用。ファイルは未知の形式として扱う
		return source.GetFile() ? EHsLoadResult::Corrupt : ReadGroupImage(source, nRest, pProgress);
	}
	return EHsLoadResult::Corrupt;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataMF::ApplyHeader
// [機能]	ヘッダーの内容をメンバーにする
// [引数]	header	: ファイルヘッダー。文字列は m_eMagic の文字コード
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsDataMF::ApplyHeader(const HSS_TMD_HEADER& header)
{
	m_header			= header;
	m_nCompress			= header.nType;
	m_fSmpRate			= header.fSmpRate;
	m_nSmpRateType		= header.cSmpRateType;
	m_dwStepSize		= header.dwStepSize;
	m_nDeclaredSteps	= header.dwStepNum;
	m_strStartTime		= FieldToString(header.szTime, sizeof(header.szTime), m_eMagic);
	m_strDeviceName		= FieldToString(header.szDeviceName, sizeof(header.szDeviceName), m_eMagic);
	for (int i = 0; i < 4; ++i)
	{
		m_astrComment[i] = FieldToString(header.szzComment[i], sizeof(header.szzComment[i]), m_eMagic);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataMF::ReadRaw
// [機能]	非圧縮のデータを読み込む
// [引数]	source		: 読込み元
//			nRest		: データの部分の大きさ [byte]
//			pProgress	: 進み具合の通知先、nullptr なら通知しない
// [戻値]	結果
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsLoadResult CHsDataMF::ReadRaw(CHsDataSource& source, int64_t nRest, IHsProgress* pProgress)
{
	// ステップ数の決定=============================================================================
	const int64_t	nStepSize	= m_dwStepSize;
	const int64_t	nAvail		= nRest / nStepSize;
	m_nAbsSteps		= m_nDeclaredSteps == 0 ? nAvail : std::min(m_nDeclaredSteps, nAvail);
	// 宣言どおり読めていれば、後ろの余分なbyteは無視する
	m_bTruncated	= m_nDeclaredSteps == 0 ? nRest % nStepSize != 0 : nAvail < m_nDeclaredSteps;
	if (m_nAbsSteps <= 0)
	{
		return EHsLoadResult::Corrupt;
	}

	// 領域の確保===================================================================================
	const int64_t	nTotal	= m_nAbsSteps * nStepSize;
	if (!m_abData.SetSize(nTotal))
	{
		return EHsLoadResult::NoMemory;
	}
	// 分けて読み込む===============================================================================
	const int64_t	nChunk	= std::max(READ_CHUNK, (nTotal + PROGRESS_COUNT - 1) / PROGRESS_COUNT);
	for (int64_t nDone = 0; ; )
	{
		// 旧版と同じく、進みはステップ数で知らせる
		if (!Notify(pProgress, nStepSize > 0 ? nDone / nStepSize : 0, m_nAbsSteps))
		{
			return EHsLoadResult::Canceled;
		}
		if (nDone >= nTotal)
		{
			break;
		}
		const int64_t	nSize	= std::min(nChunk, nTotal - nDone);
		if (source.Read(m_abData.GetData() + nDone, nSize) != nSize)
		{
			return EHsLoadResult::ReadError;
		}
		nDone += nSize;
	}
	return EHsLoadResult::Ok;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataMF::ReadNifsq8
// [機能]	NIFSQ8 で圧縮されたデータを展開して読み込む
// [引数]	file		: 読込み元のファイル(圧縮データの先頭の位置にする)
//			nRest		: データの部分の大きさ [byte]
//			pProgress	: 進み具合の通知先、nullptr なら通知しない
// [戻値]	結果
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsLoadResult CHsDataMF::ReadNifsq8(CHsFile& file, int64_t nRest, IHsProgress* pProgress)
{
	// 復号器の準備=================================================================================
	if (m_nDeclaredSteps == 0)
	{
		return EHsLoadResult::Corrupt;
	}
	CHsNifsq8Decoder	decoder;
	if (decoder.Open(file) != EHsDecodeResult::Step
		|| decoder.GetWordCount() != static_cast<int64_t>(m_dwStepSize / 2))
	{
		return EHsLoadResult::Corrupt;
	}

	// 領域の確保===================================================================================
	// 1語は最低1bitなので、宣言値が大きくても確保はファイルの大きさで抑えられる
	const int64_t	nStepSize	= m_dwStepSize;
	const int64_t	nWords		= decoder.GetWordCount();
	const int64_t	nMaxSteps	= std::min(m_nDeclaredSteps, (nRest - NIFSQ8_HEADER_SIZE) * 8 / nWords);
	if (nMaxSteps <= 0)
	{
		return EHsLoadResult::Corrupt;
	}
	CHsWordArray	awStep;
	if (!awStep.SetSize(nWords) || !m_abData.SetSize(nMaxSteps * nStepSize))	// 奇数の端の1byteは0のまま
	{
		return EHsLoadResult::NoMemory;
	}

	// 1ステップずつ展開する========================================================================
	const int64_t	nInterval	= (m_nDeclaredSteps + PROGRESS_COUNT - 1) / PROGRESS_COUNT;
	int64_t			nStep		= 0;
	while (nStep < m_nDeclaredSteps)
	{
		if (nStep % nInterval == 0 && !Notify(pProgress, nStep, m_nDeclaredSteps))
		{
			return EHsLoadResult::Canceled;
		}
		const EHsDecodeResult	eResult	= decoder.DecodeStep(awStep.GetData());
		if (eResult == EHsDecodeResult::End)
		{
			break;
		}
		// データが途中で切れているときは、読めたところまでを使う
		if (eResult == EHsDecodeResult::Exhausted)
		{
			m_bTruncated = true;
			break;
		}
		if (eResult != EHsDecodeResult::Step || nStep >= nMaxSteps)
		{
			return EHsLoadResult::Corrupt;
		}
		std::memcpy(m_abData.GetData() + nStep * nStepSize, awStep.GetData(), static_cast<size_t>(nWords * 2));
		++nStep;
	}
	// 読めたステップ数に合わせる===================================================================
	if (nStep == 0)
	{
		return EHsLoadResult::Corrupt;
	}
	m_nAbsSteps = nStep;
	if (!m_abData.SetSize(nStep * nStepSize))
	{
		return EHsLoadResult::NoMemory;
	}
	return Notify(pProgress, nStep, m_nDeclaredSteps) ? EHsLoadResult::Ok : EHsLoadResult::Canceled;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataMF::ReadBlosc2
// [機能]	BLOSC2 で圧縮されたデータを展開して読み込む
// [引数]	file		: 読込み元のファイル(圧縮データの先頭の位置にする)
//			nRest		: データの部分の大きさ [byte]
//			pProgress	: 進み具合の通知先、nullptr なら通知しない
// [戻値]	結果
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsLoadResult CHsDataMF::ReadBlosc2(CHsFile& file, int64_t nRest, IHsProgress* pProgress)
{
	HsBlosc2FileHeader	expect;
	expect.dwStepSize	= m_dwStepSize;
	expect.nSteps		= m_nDeclaredSteps;
	expect.fSmpRate		= m_header.fSmpRate;
	expect.cSmpRateType	= m_header.cSmpRateType;
	HsBlosc2Data	data;
	switch (HsBlosc2Read(file, nRest, expect, HsBlosc2Option(), data, pProgress))
	{
	case EHsBlosc2Result::Ok:			break;
	case EHsBlosc2Result::Canceled:		return EHsLoadResult::Canceled;
	case EHsBlosc2Result::NoMemory:		return EHsLoadResult::NoMemory;
	case EHsBlosc2Result::IoError:		return EHsLoadResult::ReadError;
	case EHsBlosc2Result::Corrupt:		return EHsLoadResult::Corrupt;
	case EHsBlosc2Result::Unsupported:	return EHsLoadResult::Unsupported;
	}
	if (!data.aGroup.IsEmpty())
	{
		return ApplyBlosc2Groups(data);
	}
	// 列は、データを持つ単位(接点は組で1つ)と一致すること。有効ビット数をチャンネルに移す----------
	int64_t	nColumn	= 0;
	for (int64_t i = 0; i < m_aScale.GetSize(); ++nColumn)
	{
		const bool	bBit	= m_aScale[i].IsBitData();
		if (nColumn >= data.abWidth.GetSize() || data.abWidth[nColumn] != m_aScale[i].GetDataSize()
			|| (bBit && data.abValidBits[nColumn] != 0))
		{
			return EHsLoadResult::Corrupt;
		}
		if (!bBit)
		{
			m_aScale[i].SetValidBits(data.abValidBits[nColumn]);
		}
		i += bBit ? m_aScale[i].GetBitCount() : 1;
	}
	if (nColumn != data.abWidth.GetSize())
	{
		return EHsLoadResult::Corrupt;
	}
	m_abData		= std::move(data.abData);
	m_nAbsSteps		= data.nSteps;
	m_bTruncated	= data.nSteps < m_nDeclaredSteps;
	return EHsLoadResult::Ok;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataMF::ReadGroupImage
// [機能]	メモリ上のグループのイメージのデータ部を読む
// [引数]	source		: 読込み元
//			nRest		: データの部分の大きさ [byte]
//			pProgress	: 進み具合の通知先、nullptr なら通知しない
// [戻値]	結果
// [備考]	表の欄は BLOSC2 のグループの読込みと同じ確認をする。行は全部そろっていること(大きさはぴったり)。
//			読んだ後は、普通のイメージを読んだときと同じ、非圧縮のデータにする
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsLoadResult CHsDataMF::ReadGroupImage(CHsDataSource& source, int64_t nRest, IHsProgress* pProgress)
{
	// 先頭の構造体=================================================================================
	HSS_TMD_BLOCK_HEADER	header	= {};
	if (nRest < static_cast<int64_t>(sizeof(header))
		|| source.Read(&header, sizeof(header)) != static_cast<int64_t>(sizeof(header)))
	{
		return EHsLoadResult::Corrupt;
	}
	switch (HsBlockCheckHeader(header))
	{
	case EHsBlosc2Result::Ok:			break;
	case EHsBlosc2Result::Unsupported:	return EHsLoadResult::Unsupported;
	default:							return EHsLoadResult::Corrupt;
	}
	// グループが1つのデータは、普通のイメージにする
	if (header.dwGroups < 2 || header.dwIndexCount != 0)
	{
		return EHsLoadResult::Corrupt;
	}
	// 表と CRC=====================================================================================
	// 数は 32bit なので、64bit の計算はあふれない。収まることを確かめてから確保する
	const int64_t	nTables	= static_cast<int64_t>(header.dwGroups) * sizeof(HSS_TMD_BLOCK_GROUP)
		+ static_cast<int64_t>(header.dwColumns) * sizeof(HSS_TMD_BLOCK_COLUMN);
	int64_t			nData	= nRest - static_cast<int64_t>(sizeof(header));
	if (nTables > nData)
	{
		return EHsLoadResult::Corrupt;
	}
	CHsByteArray	abLead;
	if (!abLead.SetSize(static_cast<int64_t>(sizeof(header)) + nTables))
	{
		return EHsLoadResult::NoMemory;
	}
	HSS_TMD_BLOCK_HEADER	noCrc	= header;
	noCrc.dwCrc32 = 0;
	std::memcpy(abLead.GetData(), &noCrc, sizeof(noCrc));
	if (source.Read(abLead.GetData() + sizeof(header), nTables) != nTables)
	{
		return EHsLoadResult::ReadError;
	}
	if (HsCrc32(abLead.GetData(), abLead.GetSize()) != header.dwCrc32)
	{
		return EHsLoadResult::Corrupt;
	}
	nData -= nTables;
	// グループ表と列の表===========================================================================
	HsBlosc2FileHeader	expect;
	expect.dwStepSize	= m_dwStepSize;
	expect.nSteps		= m_nDeclaredSteps;
	expect.fSmpRate		= m_header.fSmpRate;
	expect.cSmpRateType	= m_header.cSmpRateType;
	CHsArray<HSS_TMD_BLOCK_GROUP>	aGroup;
	CHsDWordArray					adwWidth;
	HsBlosc2Data					data;
	switch (HsBlockReadTables(header, abLead.GetData() + sizeof(header), expect, aGroup, adwWidth, data))
	{
	case EHsBlosc2Result::Ok:			break;
	case EHsBlosc2Result::NoMemory:		return EHsLoadResult::NoMemory;
	default:							return EHsLoadResult::Corrupt;
	}
	// 行の表=======================================================================================
	if (!data.aGroup.SetSize(header.dwGroups))
	{
		return EHsLoadResult::NoMemory;
	}
	for (int64_t g = 0; g < aGroup.GetSize(); ++g)
	{
		const HSS_TMD_BLOCK_GROUP&	group	= aGroup[g];
		if (!Notify(pProgress, g, aGroup.GetSize()))
		{
			return EHsLoadResult::Canceled;
		}
		// 掛け算があふれないように、割って比べる
		if (group.qwSteps > static_cast<uint64_t>(nData) / group.dwStepSize)
		{
			return EHsLoadResult::Corrupt;
		}
		HsBlosc2Group&	out	= data.aGroup[g];
		out.dSmpRate		= group.dSmpRate;
		out.nRateType		= group.cSmpRateType;
		out.nStartOffset	= group.nStartOffset;
		out.nRows			= static_cast<int64_t>(group.qwSteps);
		out.nReadRows		= out.nRows;
		out.dwStepSize		= group.dwStepSize;
		out.nColumns		= group.dwColumns;
		const int64_t	nSize	= out.nRows * group.dwStepSize;
		if (!out.abData.SetSize(nSize))
		{
			return EHsLoadResult::NoMemory;
		}
		if (source.Read(out.abData.GetData(), nSize) != nSize)
		{
			return EHsLoadResult::ReadError;
		}
		nData -= nSize;
	}
	if (nData != 0)
	{
		return EHsLoadResult::Corrupt;
	}
	// 普通のイメージを読んだときと同じ扱いにする---------------------------------------------------
	m_nCompress		= HS_TMD_COMPRESS_NONE;
	m_header.nType	= HS_TMD_COMPRESS_NONE;
	return ApplyBlosc2Groups(data);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataMF::AssignAppended
// [機能]	src に aAdd のチャンネルを加えた内容にする
// [引数]	src			: 元のデータ
//			aAdd		: 加えるチャンネル。空なら複写
//			pProgress	: 進み具合の通知先、nullptr なら通知しない
//			nGroup		: 加える分を入れるグループ。負なら共通の時間軸のグループ
// [戻値]	結果。失敗や中止(NoMemory, Canceled)のときは、前の内容を保つ
// [備考]	加えた分の値は 0
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsLoadResult CHsDataMF::AssignAppended(const CHsDataMF& src, const CHsScaleDataArray& aAdd, IHsProgress* pProgress,
	int nGroup)
{
	try
	{
		// ヘッダーとチャンネルの写し===============================================================
		CHsDataMF	work;
		work.CopyAttributes(src);
		work.m_aScale			= src.m_aScale;
		if (aAdd.IsEmpty())
		{
			work.m_abData	= src.m_abData;
			work.m_aGroup	= src.m_aGroup;
			work.m_anGroup	= src.m_anGroup;
			*this = std::move(work);
			return EHsLoadResult::Ok;
		}
		// グループがあるときは、加える分だけを共通の時間軸のグループに入れる========================
		if (src.IsGrouped())
		{
			CHsScaleDataArray	aNew	= aAdd;
			int64_t				nAdd	= 0;
			if (!aNew.MakeOffsetTable(nAdd))
			{
				return EHsLoadResult::NoMemory;		// 普通の表のときと同じ結果にする
			}
			work.m_aGroup	= src.m_aGroup;
			work.m_anGroup	= src.m_anGroup;
			if (nGroup < 0 || nGroup >= work.GetGroupCount())
			{
				nGroup = 0;
				while (nGroup < work.GetGroupCount() && !work.m_aGroup[nGroup].IsCommon(work.m_nAbsSteps))
				{
					++nGroup;
				}
			}
			if (nGroup == work.GetGroupCount())
			{
				CHsDataGroup	group;
				group.m_dSmpRate	= work.m_dTopRate;
				group.m_nRateType	= work.m_nSmpRateType;
				group.m_nRows		= work.m_nAbsSteps;
				if (!group.SetAxis(work.m_dTopRate, work.m_nSmpRateType) || work.m_aGroup.Add(group) < 0)
				{
					return EHsLoadResult::NoMemory;
				}
			}
			CHsDataGroup&	group	= work.m_aGroup[nGroup];
			const int64_t	nOld	= group.m_dwStepSize;
			const int64_t	nNew	= nOld + nAdd;
			const int64_t	nTotal	= static_cast<int64_t>(work.m_dwStepSize) + nAdd;
			CHsByteArray	abRows;
			if (nTotal > static_cast<int64_t>(UINT32_MAX) || (nNew > 0 && group.m_nRows > INT64_MAX / nNew)
				|| !abRows.SetSize(group.m_nRows * nNew))
			{
				return EHsLoadResult::NoMemory;
			}
			// チャンネルの設定は、行の今の末尾からの位置にする
			for (int64_t i = 0; i < aNew.GetSize(); ++i)
			{
				aNew[i].SetOffsetInStep(static_cast<uint32_t>(nOld + aNew[i].GetOffsetInStep()));
				if (work.m_aScale.Add(aNew[i]) < 0 || work.m_anGroup.Add(nGroup) < 0)
				{
					return EHsLoadResult::NoMemory;
				}
			}
			work.m_aScale.CalcOffset(work.m_fSmpRate, work.m_nSmpRateType);
			const int64_t	nInterval	= std::max<int64_t>(1, group.m_nRows / PROGRESS_COUNT);
			for (int64_t i = 0; i < group.m_nRows && nOld > 0; ++i)
			{
				if (i % nInterval == 0 && !Notify(pProgress, i, group.m_nRows))
				{
					return EHsLoadResult::Canceled;
				}
				std::memcpy(abRows.GetData() + i * nNew, group.m_abData.GetData() + i * nOld, static_cast<size_t>(nOld));
			}
			group.m_abData		= std::move(abRows);
			group.m_dwStepSize	= static_cast<uint32_t>(nNew);
			work.m_dwStepSize	= static_cast<uint32_t>(nTotal);
			*this = std::move(work);
			return EHsLoadResult::Ok;
		}

		// チャンネルを加えて、1ステップの大きさを広げる============================================
		// 今のチャンネルが使っている大きさ。後ろの余りは引き継がない(旧版は引き継ぐ)
		int64_t	nUsed	= 0;
		int64_t	nNew	= 0;
		if (!work.m_aScale.MakeOffsetTable(nUsed) || work.m_aScale.Append(aAdd) < 0
			|| !work.m_aScale.MakeOffsetTable(nNew) || nNew > static_cast<int64_t>(UINT32_MAX))
		{
			return EHsLoadResult::NoMemory;
		}
		work.m_aScale.CalcOffset(work.m_fSmpRate, work.m_nSmpRateType);
		work.m_dwStepSize = static_cast<uint32_t>(nNew);
		if ((nNew > 0 && work.m_nAbsSteps > INT64_MAX / nNew) || !work.m_abData.SetSize(work.m_nAbsSteps * nNew))
		{
			return EHsLoadResult::NoMemory;
		}
		// 全ステップの写し=========================================================================
		// 旧版は、チャンネルを追加したときだけ更新する
		const int64_t	nOld		= src.m_dwStepSize;
		const int64_t	nCopy		= std::min(nOld, nUsed);
		const int64_t	nInterval	= std::max<int64_t>(1, work.m_nAbsSteps / PROGRESS_COUNT);
		for (int64_t i = 0; i < work.m_nAbsSteps; ++i)
		{
			if (i % nInterval == 0 && !Notify(pProgress, i, work.m_nAbsSteps))
			{
				return EHsLoadResult::Canceled;
			}
			std::memcpy(work.m_abData.GetData() + i * nNew, src.m_abData.GetData() + i * nOld, static_cast<size_t>(nCopy));
		}
		*this = std::move(work);
		return EHsLoadResult::Ok;
	}
	catch (const std::bad_alloc&)
	{
		return EHsLoadResult::NoMemory;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataMF::SetData
// [機能]	値を書く
// [引数]	nCh			: チャンネル番号。範囲外なら何もしない
//			nPos		: 位置。扱いは GetData と同じ
//			dVal		: 書く値(換算後)
//			bCorrect	: true:遅れの補正をする
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsDataMF::SetData(int nCh, int64_t nPos, double dVal, bool bCorrect)
{
	if (nCh < 0 || nCh >= GetChannels() || m_nAbsSteps <= 0)
	{
		return;
	}
	// 読む行と同じ行に書く。自分の持つ表なので、const を外してよい
	m_aScale[nCh].SetValue(const_cast<uint8_t*>(GetStepTop(nCh, nPos, bCorrect)), dVal);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataMF::GetSteps
// [機能]	遅れの補正で使えるステップ数を返す
// [引数]	なし
// [戻値]	ステップ数。0 以上
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int64_t CHsDataMF::GetSteps() const
{
	return std::max<int64_t>(0, m_nAbsSteps - m_aScale.GetMaxOffset());
}

namespace
{
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SecondsOfMode
	// [機能]	時間の単位1つ分の秒数を返す
	// [引数]	nMode	: 時間の単位
	// [戻値]	秒数。サンプリング単位や % などは 0
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double SecondsOfMode(int nMode)
	{
		switch (nMode)
		{
		case HS_TMD_TIME_NSEC:	return 1.0e-9;
		case HS_TMD_TIME_USEC:	return 1.0e-6;
		case HS_TMD_TIME_MSEC:	return 1.0e-3;
		case HS_TMD_TIME_SEC:	return 1.0;
		case HS_TMD_TIME_MIN:	return 60.0;
		case HS_TMD_TIME_HOUR:	return 3600.0;
		case HS_TMD_TIME_DAY:	return 86400.0;
		case HS_TMD_TIME_WEEK:	return 604800.0;
		}
		return 0.0;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataMF::GetTime
// [機能]	データ番号を時間などの値にする
// [引数]	nMode	: HS_TIME_MODE_xxx か HS_TMD_TIME_xxx
//			nPos	: データ番号
// [戻値]	値。0 以上
// [備考]	結果は旧版と同じ
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
double CHsDataMF::GetTime(int nMode, int64_t nPos) const
{
	const double	dPos	= static_cast<double>(nPos);
	const double	dSec	= SecondsOfMode(nMode);
	double			dRet	= 0.0;
	if (nMode == HS_TIME_MODE_PERCENT)
	{
		const int64_t	nSteps	= GetSteps();
		dRet = nSteps > 1 ? std::min(dPos / static_cast<double>(nSteps - 1) * 100.0, 100.0) : 0.0;
	}
	else if (nMode == HS_TIME_MODE_DATANUM)
	{
		return dPos;
	}
	else if (nMode == HS_TIME_MODE_DEFAULT)
	{
		dRet = m_fSmpRate != 0.0f ? dPos / m_fSmpRate : 0.0;
	}
	else if (dSec > 0.0)
	{
		const double	dRate	= GetSmpRateHz();
		if (dRate != 0.0)
		{
			// 旧版と丸め誤差まで合わせるため、1秒未満の単位は掛け算にする
			const double	dTimeSec	= dPos / dRate;
			dRet = dSec < 1.0 ? dTimeSec * (nMode == HS_TMD_TIME_NSEC ? 1.0e9 : nMode == HS_TMD_TIME_USEC ? 1.0e6 : 1.0e3) : dTimeSec / dSec;
		}
	}
	return dRet > 0.0 ? dRet : 0.0;		// NaN も 0
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataMF::GetPos
// [機能]	時間などの値をデータ番号にする
// [引数]	nMode	: HS_TIME_MODE_xxx か HS_TMD_TIME_xxx
//			dPos	: 値
// [戻値]	データ番号。0 ～ GetSteps() に丸める
// [備考]	結果は旧版と同じ
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int64_t CHsDataMF::GetPos(int nMode, double dPos) const
{
	const int64_t	nSteps	= GetSteps();
	const double	dSec	= SecondsOfMode(nMode);
	double			dRet	= 0.0;
	if (nMode == HS_TIME_MODE_PERCENT)
	{
		dRet = static_cast<double>(nSteps) * dPos / 100.0;
	}
	else if (nMode == HS_TIME_MODE_DATANUM)
	{
		dRet = dPos;
	}
	else if (nMode == HS_TIME_MODE_DEFAULT)
	{
		dRet = dPos * m_fSmpRate;
	}
	else if (dSec > 0.0)
	{
		const double	dPosSec	= dPos * GetSmpRateHz();
		dRet = dSec < 1.0 ? dPosSec / (nMode == HS_TMD_TIME_NSEC ? 1.0e9 : nMode == HS_TMD_TIME_USEC ? 1.0e6 : 1.0e3) : dPosSec * dSec;
	}
	if (!(dRet > 0.0))
	{
		return 0;
	}
	return dRet >= static_cast<double>(nSteps) ? nSteps : static_cast<int64_t>(dRet);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataMF::GetTimeUnit
// [機能]	時間の単位の表示文字列を返す
// [引数]	nMode	: HS_TIME_MODE_xxx か HS_TMD_TIME_xxx
// [戻値]	単位の文字列、該当がなければ "Unknown"
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsString CHsDataMF::GetTimeUnit(int nMode) const
{
	if (nMode == HS_TIME_MODE_DEFAULT)
	{
		nMode = m_nSmpRateType;
	}
	switch (nMode)
	{
	case HS_TIME_MODE_PERCENT:	return "%";
	case HS_TIME_MODE_DATANUM:	return "";
	case HS_TMD_TIME_NSEC:		return "nsec.";
	case HS_TMD_TIME_USEC:		return "μsec.";
	case HS_TMD_TIME_MSEC:		return "msec.";
	case HS_TMD_TIME_SEC:		return "sec.";
	case HS_TMD_TIME_MIN:		return "min";
	case HS_TMD_TIME_HOUR:		return "hour";
	case HS_TMD_TIME_DAY:		return "day";
	case HS_TMD_TIME_WEEK:		return "week";
	}
	return "Unknown";
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataMF::GetComment
// [機能]	コメントを返す
// [引数]	nIndex	: 番号。0～3
// [戻値]	コメント、範囲外は空
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
const CHsString& CHsDataMF::GetComment(int nIndex) const
{
	static const CHsString	strEmpty;
	return (nIndex >= 0 && nIndex < 4) ? m_astrComment[nIndex] : strEmpty;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataMF::GetChannel
// [機能]	チャンネルの設定を返す
// [引数]	nCh	: チャンネル番号
// [戻値]	設定、範囲外は既定値のチャンネル
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
const CHsScaleData& CHsDataMF::GetChannel(int nCh) const
{
	static const CHsScaleData	dataDefault;
	return (nCh >= 0 && nCh < GetChannels()) ? m_aScale[nCh] : dataDefault;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataMF::Tag2Index
// [機能]	タグの一致する最初のチャンネルを探す
// [引数]	pszTag	: タグ。前後の空白は除く
// [戻値]	チャンネル番号、なければ -1
// [備考]	大文字と小文字は区別しない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CHsDataMF::Tag2Index(const char* pszTag) const
{
	CHsString	strKey	= pszTag;
	strKey.Trim(" \t");
	if (strKey.IsEmpty())
	{
		return -1;
	}
	for (int i = 0; i < GetChannels(); ++i)
	{
		if (strKey.CompareNoCase(m_aScale[i].GetTagName()) == 0)
		{
			return i;
		}
	}
	return -1;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataMF::ClampChannel
// [機能]	チャンネル番号を範囲内にする
// [引数]	nCh	: チャンネル番号
// [戻値]	範囲外なら最後のチャンネル番号。チャンネルがなければ -1
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CHsDataMF::ClampChannel(int nCh) const
{
	return (nCh < 0 || nCh >= GetChannels()) ? GetChannels() - 1 : nCh;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataMF::GetStepTop
// [機能]	指定の位置で読むステップの先頭を返す
// [引数]	nCh			: チャンネル番号
//			nPos		: 位置
//			bCorrect	: true:遅れの補正をする
// [戻値]	ステップの先頭
// [備考]	位置の扱いは旧版の GetDataPos / GetPos と同じ。ただし、遅れが正のチャンネルは、補正後の行を右端の位置まで読む
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
const uint8_t* CHsDataMF::GetStepTop(int nCh, int64_t nPos, bool bCorrect) const
{
	// 旧版の位置は int。加算があふれない範囲に収める
	nPos = std::clamp<int64_t>(nPos, INT64_MIN / 2, INT64_MAX / 2);
	if (bCorrect)
	{
		const int64_t	nSteps	= m_nAbsSteps - m_aScale.GetMaxOffset();		// 負にもなる
		if (nPos < 0)
		{
			nPos = nSteps - 1;
		}
		const int64_t	nOffset	= m_aScale.GetOffset(nCh);
		const int64_t	nLast	= nSteps - 1 + std::max<int64_t>(nOffset, 0);
		nPos = std::min(nPos + nOffset, nLast);
	}
	// 補正後に負になった位置は、最後のステップになる
	if (nPos < 0 || nPos >= m_nAbsSteps)
	{
		nPos = m_nAbsSteps - 1;
	}
	if (!m_aGroup.IsEmpty())
	{
		const CHsDataGroup&	group	= m_aGroup[m_anGroup[nCh]];
		return group.m_abData.GetData() + group.RowAt(nPos) * static_cast<int64_t>(group.m_dwStepSize);
	}
	return TableTop() + nPos * static_cast<int64_t>(m_dwStepSize);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataMF::GetData
// [機能]	換算した値を返す
// [引数]	nCh			: チャンネル番号。範囲外なら最後のチャンネル
//			nPos		: 位置
//			bCorrect	: true:遅れの補正をする
// [戻値]	値。データがなければ 0
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
double CHsDataMF::GetData(int nCh, int64_t nPos, bool bCorrect) const
{
	nCh = ClampChannel(nCh);
	if (nCh < 0 || m_nAbsSteps <= 0)
	{
		return 0.0;
	}
	return m_aScale[nCh].GetValue(GetStepTop(nCh, nPos, bCorrect));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataMF::GetData
// [機能]	換算した値を取り出し、有効範囲内かを返す
// [引数]	nCh			: チャンネル番号。範囲外なら最後のチャンネル
//			nPos		: 位置
//			dVal		: 値を返す
//			bCorrect	: true:遅れの補正をする
// [戻値]	true:有効範囲内
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsDataMF::GetData(int nCh, int64_t nPos, double& dVal, bool bCorrect) const
{
	dVal	= GetData(nCh, nPos, bCorrect);
	nCh		= ClampChannel(nCh);
	return nCh >= 0 && m_nAbsSteps > 0 && m_aScale[nCh].IsValidValue(dVal);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataMF::ReadValues
// [機能]	連続する位置の換算した値をまとめて読む
// [引数]	nCh			: チャンネル番号。範囲外なら最後のチャンネル
//			nPos		: 最初の位置
//			nCount		: 点数
//			pOut		: 値の格納先(nCount 個)
//			bCorrect	: true:遅れの補正をする
// [戻値]	なし
// [備考]	pOut[i] は GetData(nCh, nPos + i, bCorrect) と同じ。位置がそのままの行になる区間だけを速く読み、端は GetData で読む
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsDataMF::ReadValues(int nCh, int64_t nPos, int64_t nCount, double* pOut, bool bCorrect) const
{
	// 位置がそのままの行(位置 + 遅れ)になる区間 [nLo, nHi)---------------------------------------
	const int		nUse	= ClampChannel(nCh);
	constexpr int64_t	LIMIT	= INT64_MAX / 4;		// これを超える位置は、足し算があふれないように GetData で読む
	int64_t			nBegin	= 0;						// pOut の中の、速く読む区間
	int64_t			nEnd	= 0;
	int64_t			nOffset	= 0;
	if (nUse >= 0 && m_nAbsSteps > 0 && nPos > -LIMIT && nPos < LIMIT && nCount < LIMIT)
	{
		nOffset = bCorrect ? m_aScale.GetOffset(nUse) : 0;
		const int64_t	nLo	= std::max<int64_t>(0, -nOffset);
		int64_t			nHi	= m_nAbsSteps - nOffset;
		if (bCorrect)
		{
			// 補正後の右端(GetStepTop の nLast)を超える位置は、同じ行になる
			const int64_t	nLast	= m_nAbsSteps - m_aScale.GetMaxOffset() - 1 + std::max<int64_t>(nOffset, 0);
			nHi = std::min(nHi, nLast - nOffset + 1);
		}
		nBegin	= std::clamp<int64_t>(nLo - nPos, 0, nCount);
		nEnd	= std::clamp<int64_t>(nHi - nPos, nBegin, nCount);
	}
	// 読み出し-------------------------------------------------------------------------------------
	for (int64_t i = 0; i < nBegin; ++i)
	{
		pOut[i] = GetData(nCh, nPos + i, bCorrect);
	}
	if (nEnd > nBegin && !m_aGroup.IsEmpty())
	{
		// 位置 p の行は、始まりが p 以下の最後の行。同じ行が続く区間と、1行ずつ進む区間をまとめて読む
		const CHsDataGroup&	group	= m_aGroup[m_anGroup[nUse]];
		const CHsScaleData&	scale	= m_aScale[nUse];
		const int64_t		nStride	= group.m_dwStepSize;
		const int64_t		nLast	= nPos + nEnd + nOffset;	// 読む位置の次
		int64_t				p		= nPos + nBegin + nOffset;
		int64_t				nRow	= group.RowAt(p);
		double*				pDst	= pOut + nBegin;
		while (p < nLast)
		{
			while (nRow + 1 < group.m_nRows && group.RowStart(nRow + 1) <= p)
			{
				++nRow;
			}
			const int64_t	nNext	= nRow + 1 < group.m_nRows ? std::min(group.RowStart(nRow + 1), nLast) : nLast;
			const uint8_t*	pRow	= group.m_abData.GetData() + nRow * nStride;
			int64_t			nCount	= nNext - p;
			if (nCount == 1)
			{
				while (p + nCount < nLast && nRow + nCount < group.m_nRows
					&& group.RowStart(nRow + nCount) == p + nCount
					&& (nRow + nCount + 1 >= group.m_nRows || group.RowStart(nRow + nCount + 1) == p + nCount + 1))
				{
					++nCount;
				}
				scale.GetValues(pRow, nStride, nCount, pDst);
				nRow += nCount - 1;
			}
			else
			{
				std::fill(pDst, pDst + nCount, scale.GetValue(pRow));
			}
			pDst	+= nCount;
			p		+= nCount;
		}
	}
	else if (nEnd > nBegin)
	{
		const int64_t	nStride	= m_dwStepSize;
		m_aScale[nUse].GetValues(TableTop() + (nPos + nBegin + nOffset) * nStride, nStride, nEnd - nBegin,
			pOut + nBegin);
	}
	for (int64_t i = nEnd; i < nCount; ++i)
	{
		pOut[i] = GetData(nCh, nPos + i, bCorrect);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataMF::GetStartTime
// [機能]	計測開始日時の文字列を数値に分ける
// [引数]	nYear	: 年を返す
//			nMonth	: 月を返す
//			nDay	: 日を返す
//			nHour	: 時を返す
//			nMin	: 分を返す
//			dSec	: 秒を返す
// [戻値]	false:日付か時刻が不正。引数は一部が変わることがある
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsDataMF::GetStartTime(int& nYear, int& nMonth, int& nDay, int& nHour, int& nMin, double& dSec) const
{
	// 日付と時刻の欄に分ける=======================================================================
	const CHsString	strDay	= m_strStartTime.GetField("-", 0);
	const CHsString	strTime	= m_strStartTime.GetField("-", 1);
	if (strDay.GetFieldCount('/') < 3 || strTime.GetFieldCount(':') < 3)
	{
		return false;
	}
	// 日付の確認===================================================================================
	CHsString	str	= strDay.GetField('/', 0);
	int			nY	= str.Int();
	if (str.GetLength() < 2 || nY < 0 || nY > 2100 || (nY > 100 && nY < 1970))
	{
		return false;
	}
	str = strDay.GetField('/', 1);
	const int	nM	= str.Int();
	if (str.IsEmpty() || nM < 0 || nM > 12)
	{
		return false;
	}
	str = strDay.GetField('/', 2);
	const int	nD	= str.Int();
	if (str.IsEmpty() || nD < 0 || nD > DaysOfMonth(nY, nM))
	{
		return false;
	}
	// 2桁の年は 70 を境にする
	if (nY < 70)
	{
		nY += 2000;
	}
	if (nY < 100)
	{
		nY += 1900;
	}
	nYear	= nY;
	nMonth	= nM;
	nDay	= nD;

	// 時刻の確認===================================================================================
	str = strTime.GetField(':', 0);
	const int	nH	= str.Int();
	if (str.IsEmpty() || nH < 0 || nH > 23)
	{
		return false;
	}
	str = strTime.GetField(':', 1);
	const int	nMI	= str.Int();
	if (str.IsEmpty() || nMI < 0 || nMI > 59)
	{
		return false;
	}
	str = strTime.GetField(':', 2);
	const int		nS	= str.Int();
	const double	dS	= str.Float();
	if (str.IsEmpty() || nS < 0 || nS > 59 || dS >= 60.0)
	{
		return false;
	}
	nHour	= nH;
	nMin	= nMI;
	dSec	= dS;
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataMF::GetStartTimeSec
// [機能]	計測開始日時の、1970/01/01 からの秒を求める
// [引数]	nSec	: 秒を返す
// [戻値]	false:日時が不正か、旧版で無効な日時
// [備考]	地方時は日本とする。秒未満は捨てる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsDataMF::GetStartTimeSec(int64_t& nSec) const
{
	// 旧版の time_t は、0以下と32bitの範囲外が無効
	constexpr int64_t	TIME_ZONE_SEC	= 9 * 3600;
	int		nYear, nMonth, nDay, nHour, nMin;
	double	dSec;
	if (!GetStartTime(nYear, nMonth, nDay, nHour, nMin, dSec))
	{
		return false;
	}
	if (nMonth < 1)
	{
		nMonth += 12;
		--nYear;
	}
	const int64_t	nTime	= DaysFromCivil(nYear, nMonth, 1) * 86400 + (nDay - 1) * int64_t(86400)
		+ nHour * 3600 + nMin * 60 + static_cast<int>(dSec) - TIME_ZONE_SEC;
	if (nTime <= 0 || nTime > INT32_MAX)
	{
		return false;
	}
	nSec = nTime;
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataMF::AssignBlank
// [機能]	src のヘッダーと aCh のチャンネルを持つ、値が 0 のデータにする
// [引数]	src	: ヘッダーとステップ数の写し元
//			aCh	: チャンネルの設定
// [戻値]	結果。aCh が空や接点の本数の不足は Corrupt。失敗のときは、前の内容を保つ
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsLoadResult CHsDataMF::AssignBlank(const CHsDataMF& src, const CHsScaleDataArray& aCh)
{
	try
	{
		CHsDataMF	work;
		// チャンネルの確認と領域の確保=============================================================
		work.m_aScale	= aCh;
		int64_t		nStepSize	= 0;
		if (aCh.IsEmpty() || src.m_nAbsSteps <= 0 || !work.m_aScale.MakeOffsetTable(nStepSize)
			|| nStepSize <= 0 || nStepSize > static_cast<int64_t>(UINT32_MAX))
		{
			return EHsLoadResult::Corrupt;
		}
		if (src.m_nAbsSteps > INT64_MAX / nStepSize || !work.m_abData.SetSize(src.m_nAbsSteps * nStepSize))
		{
			return EHsLoadResult::NoMemory;
		}
		// ヘッダーの写し===========================================================================
		work.m_eMagic			= src.m_eMagic;
		work.m_nCompress		= src.m_nCompress;
		work.m_fSmpRate			= src.m_fSmpRate;
		work.m_nSmpRateType		= src.m_nSmpRateType;
		work.m_dwStepSize		= static_cast<uint32_t>(nStepSize);
		work.m_nDeclaredSteps	= src.m_nAbsSteps;
		work.m_nAbsSteps		= src.m_nAbsSteps;
		work.m_strStartTime		= src.m_strStartTime;
		work.m_strDeviceName	= src.m_strDeviceName;
		for (int i = 0; i < 4; ++i)
		{
			work.m_astrComment[i] = src.m_astrComment[i];
		}
		work.m_header				= src.m_header;
		work.m_aScale.CalcOffset(work.m_fSmpRate, work.m_nSmpRateType);
		*this = std::move(work);
		return EHsLoadResult::Ok;
	}
	catch (const std::bad_alloc&)
	{
		return EHsLoadResult::NoMemory;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataMF::SetStartTimeText
// [機能]	計測開始日時の文字列を設定する
// [引数]	psz	: 文字列。欄の上限を超える分は捨てる
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsDataMF::SetStartTimeText(const char* psz)
{
	m_strStartTime = HsTruncateTmdText(psz, sizeof(m_header.szTime), m_eMagic == EHsTmdMagic::Mk2);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataMF::SetMeasDeviceName
// [機能]	計測の装置名を設定する
// [引数]	psz	: 文字列。欄の上限を超える分は捨てる
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsDataMF::SetMeasDeviceName(const char* psz)
{
	m_strDeviceName = HsTruncateTmdText(psz, sizeof(m_header.szDeviceName), m_eMagic == EHsTmdMagic::Mk2);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataMF::SetComment
// [機能]	コメントを設定する
// [引数]	nIndex	: 番号。0～3。範囲外なら何もしない
//			psz		: 文字列。欄の上限を超える分は捨てる
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsDataMF::SetComment(int nIndex, const char* psz)
{
	if (nIndex >= 0 && nIndex < 4)
	{
		m_astrComment[nIndex] = HsTruncateTmdText(psz, sizeof(m_header.szzComment[0]), m_eMagic == EHsTmdMagic::Mk2);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataMF::ChangeSamplingRate
// [機能]	サンプリングの値と単位を変え、遅れのステップ数を計算し直す
// [引数]	nType	: 単位。HS_TMD_TIME_NSEC～DAY
//			fRate	: サンプリングの値。正
// [戻値]	false:指定が不正
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsDataMF::ChangeSamplingRate(int nType, float fRate)
{
	if (nType < HS_TMD_TIME_NSEC || nType > HS_TMD_TIME_DAY || !(fRate > 0.0f))
	{
		return false;
	}
	// グループの周波数とずれを同じ比で変える。行の対応(位置の番号)は変えない
	if (!m_aGroup.IsEmpty())
	{
		const double	dOldHz	= HsSampleRateToHz(m_dTopRate, m_nSmpRateType);
		const double	dNewHz	= HsSampleRateToHz(fRate, nType);
		for (int64_t i = 0; i < m_aGroup.GetSize(); ++i)
		{
			CHsDataGroup&	group	= m_aGroup[i];
			const double	dNum	= group.GetRatioNum();
			const double	dDen	= group.GetRatioDen();
			group.m_dSmpRate		= dNum == dDen ? static_cast<double>(fRate) : static_cast<double>(fRate) * dDen / dNum;
			group.m_nRateType		= nType;
			const double	dOffset	= static_cast<double>(group.m_nStartOffset) * dOldHz / dNewHz;
			group.m_nStartOffset	= std::fabs(dOffset) < 9.0e18 ? std::llround(dOffset) : 0;
		}
		m_dTopRate = fRate;
	}
	m_nSmpRateType	= nType;
	m_fSmpRate		= fRate;
	m_aScale.CalcOffset(m_fSmpRate, m_nSmpRateType);
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataMF::SetChannelText
// [機能]	チャンネルの文字列の項目を設定する
// [引数]	nCh		: チャンネル番号
//			eItem	: 項目
//			psz		: 文字列
// [戻値]	false:範囲外、nullptr、または上限を超える(旧版と同じく無視する)
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsDataMF::SetChannelText(int nCh, EHsChannelText eItem, const char* psz)
{
	if (nCh < 0 || nCh >= GetChannels() || !psz)
	{
		return false;
	}
	// 項目の欄の大きさ-----------------------------------------------------------------------------
	int	nSize	= 0;
	switch (eItem)
	{
	case EHsChannelText::DeviceName:	nSize = sizeof(HSS_TMD_DATAINFO::szDeviceName);	break;
	case EHsChannelText::DataName:		nSize = sizeof(HSS_TMD_DATAINFO::szDataName);	break;
	case EHsChannelText::TagName:		nSize = sizeof(HSS_TMD_DATAINFO::szTagName);	break;
	case EHsChannelText::Unit:			nSize = sizeof(HSS_TMD_DATAINFO::szUnit);		break;
	}
	// 旧版は「欄の大きさ - 1」byte未満だけを受け付ける
	if (HsTmdTextLength(psz, m_eMagic == EHsTmdMagic::Mk2) >= nSize - 1)
	{
		return false;
	}
	// 値の設定-------------------------------------------------------------------------------------
	CHsScaleData&	scale	= m_aScale[nCh];
	switch (eItem)
	{
	case EHsChannelText::DeviceName:	scale.SetDeviceName(psz);	break;
	case EHsChannelText::DataName:		scale.SetDataName(psz);		break;
	case EHsChannelText::TagName:		scale.SetTagName(psz);		break;
	case EHsChannelText::Unit:			scale.SetUnit(psz);			break;
	}
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataMF::SetChannelValue
// [機能]	チャンネルの数値の項目を設定する
// [引数]	nCh		: チャンネル番号
//			eItem	: 項目
//			dValue	: 値。float に丸める
// [戻値]	false:範囲外
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsDataMF::SetChannelValue(int nCh, EHsChannelValue eItem, double dValue)
{
	if (nCh < 0 || nCh >= GetChannels())
	{
		return false;
	}
	const float		f		= static_cast<float>(dValue);
	CHsScaleData&	scale	= m_aScale[nCh];
	switch (eItem)
	{
	case EHsChannelValue::Min:		scale.SetMin(f);		break;
	case EHsChannelValue::Max:		scale.SetMax(f);		break;
	case EHsChannelValue::Zero:		scale.SetZero(f);		break;
	case EHsChannelValue::Full:		scale.SetFull(f);		break;
	case EHsChannelValue::Slope:	scale.SetSlope(f);		break;
	case EHsChannelValue::Offset:	scale.SetOffset(f);		break;
	}
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataMF::SetChannelDigit
// [機能]	小数点の桁を設定する
// [引数]	nCh		: チャンネル番号
//			nDigit	: 桁
// [戻値]	false:範囲外
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsDataMF::SetChannelDigit(int nCh, int nDigit)
{
	if (nCh < 0 || nCh >= GetChannels())
	{
		return false;
	}
	m_aScale[nCh].SetDigit(nDigit);
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataMF::SetChannelDelay
// [機能]	遅れ時間を設定し、遅れのステップ数を計算し直す
// [引数]	nCh		: チャンネル番号
//			dDelay	: 遅れ時間
// [戻値]	false:範囲外
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsDataMF::SetChannelDelay(int nCh, double dDelay)
{
	if (nCh < 0 || nCh >= GetChannels())
	{
		return false;
	}
	m_aScale[nCh].SetDelay(static_cast<float>(dDelay));
	m_aScale.CalcOffset(m_fSmpRate, m_nSmpRateType);
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataMF::SetChannelSave
// [機能]	保存の指定を設定する
// [引数]	nCh		: チャンネル番号
//			bSave	: true:保存する
// [戻値]	false:範囲外
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsDataMF::SetChannelSave(int nCh, bool bSave)
{
	if (nCh < 0 || nCh >= GetChannels())
	{
		return false;
	}
	m_aScale[nCh].SetSave(bSave);
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataMF::SetChannelAffix
// [機能]	前後の文字列を設定する
// [引数]	nCh		: チャンネル番号
//			pszPre	: 前の文字列。nullptr は変えない
//			pszPost	: 後の文字列。nullptr は変えない
// [戻値]	false:範囲外
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsDataMF::SetChannelAffix(int nCh, const char* pszPre, const char* pszPost)
{
	if (nCh < 0 || nCh >= GetChannels())
	{
		return false;
	}
	if (pszPre)
	{
		m_aScale[nCh].SetPreString(pszPre);
	}
	if (pszPost)
	{
		m_aScale[nCh].SetPostString(pszPost);
	}
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataMF::AssignProbe
// [機能]	src のチャンネルに aAdd を加え、位置 0 の値だけを持つ1ステップの普通の表にする
// [引数]	src		: 元のデータ
//			aAdd	: 加えるチャンネル。値は 0
// [戻値]	true:成功。false:メモリ不足(内容は不定)
// [備考]	式の調べのように、値がほとんど要らないときに、データ全体を写さないためのもの
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsDataMF::AssignProbe(const CHsDataMF& src, const CHsScaleDataArray& aAdd)
{
	CHsDataMF	work;
	work.CopyAttributes(src);
	work.m_aScale	= src.m_aScale;
	int64_t	nStep	= 0;
	if (work.m_aScale.Append(aAdd) < 0 || !work.m_aScale.MakeOffsetTable(nStep)
		|| nStep > static_cast<int64_t>(UINT32_MAX) || !work.m_abData.SetSize(nStep))
	{
		return false;
	}
	work.m_aScale.CalcOffset(work.m_fSmpRate, work.m_nSmpRateType);
	work.m_dwStepSize	= static_cast<uint32_t>(nStep);
	work.m_nAbsSteps	= 1;
	for (int i = 0; i < src.GetChannels(); ++i)
	{
		work.SetData(i, 0, src.GetData(i, 0, true), true);
	}
	*this = std::move(work);
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataMF::CopyAttributes
// [機能]	データ、グループ、チャンネル以外を写す
// [引数]	src	: 写し元
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsDataMF::CopyAttributes(const CHsDataMF& src)
{
	m_eMagic			= src.m_eMagic;
	m_nCompress			= src.m_nCompress;
	m_fSmpRate			= src.m_fSmpRate;
	m_nSmpRateType		= src.m_nSmpRateType;
	m_dwStepSize		= src.m_dwStepSize;
	m_nDeclaredSteps	= src.m_nDeclaredSteps;
	m_nAbsSteps			= src.m_nAbsSteps;
	m_bTruncated		= src.m_bTruncated;
	m_strStartTime		= src.m_strStartTime;
	m_strDeviceName		= src.m_strDeviceName;
	for (int i = 0; i < 4; ++i)
	{
		m_astrComment[i] = src.m_astrComment[i];
	}
	m_strFileName		= src.m_strFileName;
	m_header			= src.m_header;
	m_dTopRate			= src.m_dTopRate;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataMF::AssignGroupView
// [機能]	src の1つのグループの行だけを、1つの周波数の普通のデータとして見る内容にする
// [引数]	src		: 元のデータ。この結果を使う間は変えないこと
//			nGroup	: グループの番号
// [戻値]	true:成功、false:番号が範囲外か、確保の失敗(内容は使えない)
// [備考]	行の表は写さない。チャンネルの行の中の位置はグループの表のままで使える
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsDataMF::AssignGroupView(const CHsDataMF& src, int nGroup)
{
	if (nGroup < 0 || nGroup >= src.GetGroupCount())
	{
		return false;
	}
	const CHsDataGroup&	group	= src.m_aGroup[nGroup];
	try
	{
		CopyAttributes(src);
		m_aScale.RemoveAll();
		for (int64_t i = 0; i < src.m_aScale.GetSize(); ++i)
		{
			if (src.m_anGroup[i] == nGroup && m_aScale.Add(src.m_aScale[i]) < 0)
			{
				return false;
			}
		}
		m_fSmpRate			= static_cast<float>(group.m_dSmpRate);
		m_nSmpRateType		= group.m_nRateType;
		m_nAbsSteps			= group.m_nRows;
		m_nDeclaredSteps	= group.m_nRows;
		m_dwStepSize		= group.m_dwStepSize;
		m_aScale.CalcOffset(m_fSmpRate, m_nSmpRateType);
		m_abData.RemoveAll();
		m_aGroup.RemoveAll();
		m_anGroup.RemoveAll();
		// 書くかどうかは呼び出し側が決める
		m_pView				= const_cast<uint8_t*>(group.m_abData.GetData());
		return true;
	}
	catch (const std::bad_alloc&)
	{
		return false;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataMF::GetGroupColumn
// [機能]	チャンネルが、同じグループの中で何番目かを返す
// [引数]	nCh	: チャンネル番号(範囲内)
// [戻値]	0 から始まる番号。グループがなければ nCh
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CHsDataMF::GetGroupColumn(int nCh) const
{
	if (!IsGrouped())
	{
		return nCh;
	}
	int	nColumn	= 0;
	for (int i = 0; i < nCh; ++i)
	{
		nColumn += m_anGroup[i] == m_anGroup[nCh] ? 1 : 0;
	}
	return nColumn;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsGroupViews::Init
// [機能]	共通の時間軸でないグループのデータと、チャンネルの対応を作る
// [引数]	data	: 対象のデータ
// [戻値]	true:成功(グループがなければ何も持たない)、false:確保の失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsGroupViews::Init(const CHsDataMF& data)
{
	m_aView.RemoveAll();
	m_anView.RemoveAll();
	m_anColumn.RemoveAll();
	if (!data.IsGrouped())
	{
		return true;
	}
	CHsIntArray	anCount;
	if (!anCount.SetSize(data.GetGroupCount()) || !m_aView.SetSize(data.GetGroupCount())
		|| !m_anView.SetSize(data.GetChannels()) || !m_anColumn.SetSize(data.GetChannels()))
	{
		return false;
	}
	for (int i = 0; i < data.GetChannels(); ++i)
	{
		const int	g	= data.GetChannelGroup(i);
		m_anColumn[i]	= anCount[g]++;
		m_anView[i]		= data.IsCommonAxisChannel(i) ? -1 : g;
		if (m_anView[i] >= 0 && m_aView[g].GetChannels() == 0 && !m_aView[g].AssignGroupView(data, g))
		{
			return false;
		}
	}
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataMF::GetRawSize
// [機能]	実際に持っているデータの大きさを返す
// [引数]	なし
// [戻値]	大きさ [byte]
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int64_t CHsDataMF::GetRawSize() const
{
	int64_t	nSize	= m_abData.GetSize();
	for (int64_t i = 0; i < m_aGroup.GetSize(); ++i)
	{
		nSize += m_aGroup[i].m_abData.GetSize();
	}
	return nSize;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataMF::GetExpandedSize
// [機能]	共通の時間軸の1つの表にしたときのデータの大きさを返す
// [引数]	なし
// [戻値]	大きさ [byte]。64bit を超えるときは INT64_MAX
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int64_t CHsDataMF::GetExpandedSize() const
{
	if (m_dwStepSize > 0 && m_nAbsSteps > INT64_MAX / m_dwStepSize)
	{
		return INT64_MAX;
	}
	return m_nAbsSteps * static_cast<int64_t>(m_dwStepSize);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataMF::MakeGroupOffsets
// [機能]	グループごとの表にしたときの、チャンネルの行の中の位置を決める
// [引数]	aCh			: チャンネル。行の中の位置と、接点の順番を設定する
//			anGroup		: チャンネルごとのグループの番号
//			nGroups		: グループの数
//			adwStepSize	: グループごとの1行の大きさを返す
// [戻値]	false:型や接点の本数の誤り、接点の組が複数のグループにまたがる、番号が範囲外、大きすぎる、確保の失敗
// [備考]	同じグループの中の並びは、チャンネルの順
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsDataMF::MakeGroupOffsets(CHsScaleDataArray& aCh, const CHsIntArray& anGroup, int nGroups, CHsDWordArray& adwStepSize)
{
	int64_t	nTotal	= 0;
	adwStepSize.RemoveAll();
	if (nGroups <= 0 || anGroup.GetSize() != aCh.GetSize() || !aCh.MakeOffsetTable(nTotal)
		|| nTotal > static_cast<int64_t>(UINT32_MAX) || !adwStepSize.SetSize(nGroups))
	{
		return false;
	}
	for (int64_t i = 0; i < aCh.GetSize(); )
	{
		const int64_t	nCount	= std::max(1, aCh[i].GetBitCount());
		const int		nGroup	= anGroup[i];
		if (nGroup < 0 || nGroup >= nGroups)
		{
			return false;
		}
		for (int64_t j = 0; j < nCount; ++j)
		{
			if (anGroup[i + j] != nGroup)
			{
				return false;
			}
			aCh[i + j].SetOffsetInStep(adwStepSize[nGroup]);
		}
		adwStepSize[nGroup]	+= static_cast<uint32_t>(aCh[i].GetDataSize());
		i					+= nCount;
	}
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataMF::AssignGroups
// [機能]	グループを組み立てて、その内容にする
// [引数]	header	: ヘッダー。版(magic)、圧縮の種類、文字列を使う
//			aCh		: チャンネルの設定。順番は保つ
//			anGroup	: チャンネルごとのグループの番号(aGroup の番号)
//			aGroup	: グループの周波数、ずれ、行数、表。表の内容は移される
//			nSteps	: 共通の時間軸のステップ数
// [戻値]	結果。指定が使えなければ Corrupt。失敗のときは、前の内容を保つ
// [備考]	共通の時間軸は一番高い周波数。全グループの行が全部の位置を覆うこと(足りない所は、作る側が埋める)
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsLoadResult CHsDataMF::AssignGroups(const HSS_TMD_HEADER& header, const CHsScaleDataArray& aCh, const CHsIntArray& anGroup,
	CHsArray<HsDataGroupInput>& aGroup, int64_t nSteps)
{
	try
	{
		// チャンネルと、グループの大きさ===========================================================
		const int64_t	nGroups	= aGroup.GetSize();
		if (aCh.IsEmpty() || nGroups <= 0 || nGroups > aCh.GetSize() || nSteps <= 0 || nSteps > static_cast<int64_t>(UINT32_MAX))
		{
			return EHsLoadResult::Corrupt;
		}
		CHsDataMF		work;
		work.m_eMagic	= std::memcmp(header.szMagic, HS_TMD_MAGIC_MK2, HS_TMD_MAGIC_LEN) == 0 ? EHsTmdMagic::Mk2
			: EHsTmdMagic::Mk1;
		work.m_aScale	= aCh;
		work.m_anGroup	= anGroup;
		CHsDWordArray	adwStepSize;
		if (!MakeGroupOffsets(work.m_aScale, anGroup, static_cast<int>(nGroups), adwStepSize)
			|| !work.m_aGroup.SetSize(nGroups))
		{
			return EHsLoadResult::Corrupt;
		}
		int64_t	nTotal	= 0;
		for (int64_t g = 0; g < nGroups; ++g)
		{
			const HsDataGroupInput&	input	= aGroup[g];
			CHsDataGroup&			group	= work.m_aGroup[g];
			group.m_dSmpRate		= input.dSmpRate;
			group.m_nRateType		= input.nRateType;
			group.m_nStartOffset	= input.nStartOffset;
			group.m_nRows			= input.nRows;
			group.m_dwStepSize		= adwStepSize[g];
			nTotal					+= adwStepSize[g];
			if (input.nRows <= 0 || input.nRows > nSteps + 2 || group.m_dwStepSize == 0
				|| input.abData.GetSize() != input.nRows * group.m_dwStepSize)
			{
				return EHsLoadResult::Corrupt;
			}
		}
		// 時間軸===================================================================================
		double	dTopRate	= 0.0;
		int		nTopType	= HS_TMD_TIME_SEC;
		if (!HsSetGroupAxes(work.m_aGroup, header.cSmpRateType, dTopRate, nTopType) || !HsGroupsCover(work.m_aGroup, nSteps))
		{
			return EHsLoadResult::Corrupt;
		}
		HSS_TMD_HEADER	own	= header;
		own.fSmpRate		= static_cast<float>(dTopRate);
		own.cSmpRateType	= static_cast<int8_t>(nTopType);
		own.dwChNum			= static_cast<uint32_t>(aCh.GetSize());
		own.dwStepNum		= static_cast<uint32_t>(nSteps);
		own.dwStepSize		= static_cast<uint32_t>(nTotal);
		if (!(own.fSmpRate > 0.0f) || !std::isfinite(own.fSmpRate))
		{
			return EHsLoadResult::Corrupt;
		}
		work.ApplyHeader(own);
		work.m_nAbsSteps	= nSteps;
		work.m_dTopRate		= dTopRate;
		work.m_aScale.CalcOffset(work.m_fSmpRate, work.m_nSmpRateType);
		// 表を移す。グループが1つなら、普通の表にする==============================================
		for (int64_t g = 0; g < nGroups; ++g)
		{
			work.m_aGroup[g].m_abData = std::move(aGroup[g].abData);
		}
		if (nGroups == 1)
		{
			const EHsLoadResult	eResult	= work.ExpandGroups();
			if (eResult != EHsLoadResult::Ok)
			{
				return eResult;
			}
		}
		*this = std::move(work);
		return EHsLoadResult::Ok;
	}
	catch (const std::bad_alloc&)
	{
		return EHsLoadResult::NoMemory;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataMF::AssignExpanded
// [機能]	src を共通の時間軸の1つの表に引き伸ばした内容にする
// [引数]	src			: 元のデータ。自分でもよい
//			pProgress	: 進み具合の通知先、nullptr なら通知しない
// [戻値]	結果。失敗や中止(NoMemory, Canceled)のときは、前の内容を保つ
// [備考]	チャンネルの行の中の位置は、チャンネルの順になる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsLoadResult CHsDataMF::AssignExpanded(const CHsDataMF& src, IHsProgress* pProgress)
{
	//---------------------------------------------------------------------------------------------
	//	目的:	グループの行から、引き伸ばした行へ写す欄
	//---------------------------------------------------------------------------------------------
	struct Field
	{
		int		nGroup;		// グループ
		int64_t	nFrom;		// グループの行の中の位置
		int64_t	nTo;		// 引き伸ばした行の中の位置
		int64_t	nSize;		// 大きさ [byte]
	};
	constexpr int64_t	TILE_STEPS	= 4096;		// 一度に写す位置の数

	try
	{
		if (!src.IsGrouped())
		{
			CHsDataMF	copy	= src;
			*this = std::move(copy);
			return EHsLoadResult::Ok;
		}
		// 写し先の作成=============================================================================
		CHsDataMF	work;
		work.CopyAttributes(src);
		work.m_dTopRate	= 0.0;
		work.m_aScale	= src.m_aScale;
		int64_t		nStepSize	= 0;
		if (!work.m_aScale.MakeOffsetTable(nStepSize) || nStepSize > static_cast<int64_t>(UINT32_MAX))
		{
			return EHsLoadResult::NoMemory;
		}
		work.m_dwStepSize	= static_cast<uint32_t>(nStepSize);
		if (work.GetExpandedSize() == INT64_MAX || !work.m_abData.SetSize(work.GetExpandedSize()))
		{
			return EHsLoadResult::NoMemory;
		}
		// 写す欄。隣り合う欄はまとめる=============================================================
		CHsArray<Field>	aField;
		for (int g = 0; g < src.GetGroupCount(); ++g)
		{
			const int64_t	nFirst	= aField.GetSize();
			for (int i = 0; i < src.GetChannels(); )
			{
				const CHsScaleData&	scale	= src.m_aScale[i];
				if (src.m_anGroup[i] == g)
				{
					const Field	field	= { g, scale.GetOffsetInStep(), work.m_aScale[i].GetOffsetInStep(), scale.GetDataSize() };
					Field*		pLast	= aField.GetSize() > nFirst ? &aField[aField.GetUpperBound()] : nullptr;
					if (pLast && pLast->nFrom + pLast->nSize == field.nFrom && pLast->nTo + pLast->nSize == field.nTo)
					{
						pLast->nSize += field.nSize;
					}
					else if (aField.Add(field) < 0)
					{
						return EHsLoadResult::NoMemory;
					}
				}
				i += std::max(1, scale.GetBitCount());
			}
		}
		// まとまりごとに写す=======================================================================
		const int64_t	nSteps		= work.m_nAbsSteps;
		const int64_t	nInterval	= std::max<int64_t>(TILE_STEPS, nSteps / PROGRESS_COUNT);
		int64_t			nNotify		= 0;
		for (int64_t nTop = 0; nTop < nSteps; nTop += TILE_STEPS)
		{
			if (nTop >= nNotify)
			{
				if (!Notify(pProgress, nTop, nSteps))
				{
					return EHsLoadResult::Canceled;
				}
				nNotify += nInterval;
			}
			const int64_t	nEnd	= std::min(nSteps, nTop + TILE_STEPS);
			for (int64_t f = 0; f < aField.GetSize(); )
			{
				const CHsDataGroup&	group	= src.m_aGroup[aField[f].nGroup];
				int64_t				nNext	= f;
				while (nNext < aField.GetSize() && aField[nNext].nGroup == aField[f].nGroup)
				{
					++nNext;
				}
				int64_t	nRow	= group.RowAt(nTop);
				for (int64_t p = nTop; p < nEnd; ++p)
				{
					while (nRow + 1 < group.m_nRows && group.RowStart(nRow + 1) <= p)
					{
						++nRow;
					}
					const uint8_t*	pSrc	= group.m_abData.GetData() + nRow * group.m_dwStepSize;
					uint8_t*		pDst	= work.m_abData.GetData() + p * nStepSize;
					for (int64_t k = f; k < nNext; ++k)
					{
						std::memcpy(pDst + aField[k].nTo, pSrc + aField[k].nFrom, static_cast<size_t>(aField[k].nSize));
					}
				}
				f = nNext;
			}
		}
		if (!Notify(pProgress, nSteps, nSteps))
		{
			return EHsLoadResult::Canceled;
		}
		*this = std::move(work);
		return EHsLoadResult::Ok;
	}
	catch (const std::bad_alloc&)
	{
		return EHsLoadResult::NoMemory;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsDataMF::ApplyBlosc2Groups
// [機能]	BLOSC2 かグループのイメージから読んだ、2つ以上のグループを取り込む
// [引数]	data	: 読んだ結果。表の内容は移される
// [戻値]	Ok、Corrupt:列、周波数、ずれ、行数が合わない、NoMemory
// [備考]	ファイルが途中で切れていれば、全グループで読める位置までに、共通のステップ数を縮める
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsLoadResult CHsDataMF::ApplyBlosc2Groups(HsBlosc2Data& data)
{
	// 列とチャンネルの対応=========================================================================
	const int64_t	nChannels	= m_aScale.GetSize();
	const int64_t	nGroups		= data.aGroup.GetSize();
	CHsBoolArray	abUnit;				// 接点の組など、列になる単位の先頭のチャンネルが 1
	if (!abUnit.SetSize(nChannels) || !m_anGroup.SetSize(nChannels) || !m_aGroup.SetSize(nGroups))
	{
		return EHsLoadResult::NoMemory;
	}
	int64_t	nUnits	= 0;
	for (int64_t i = 0; i < nChannels; i += std::max(1, m_aScale[i].GetBitCount()))
	{
		abUnit[i] = 1;
		++nUnits;
	}
	if (nUnits != data.abWidth.GetSize())
	{
		return EHsLoadResult::Corrupt;
	}
	int64_t	nColumn	= 0;
	for (int64_t g = 0; g < nGroups; ++g)
	{
		const HsBlosc2Group&	read	= data.aGroup[g];
		uint32_t				dwOffset	= 0;
		for (int64_t c = 0; c < read.nColumns; ++c, ++nColumn)
		{
			// 1つの単位は1回だけ
			const int64_t	nCh	= data.adwChannel[nColumn];
			if (nCh >= nChannels || abUnit[nCh] != 1)
			{
				return EHsLoadResult::Corrupt;
			}
			abUnit[nCh] = 0;
			const bool	bBit	= m_aScale[nCh].IsBitData();
			if (data.abWidth[nColumn] != m_aScale[nCh].GetDataSize() || (bBit && data.abValidBits[nColumn] != 0))
			{
				return EHsLoadResult::Corrupt;
			}
			for (int64_t j = 0; j < std::max(1, m_aScale[nCh].GetBitCount()); ++j)
			{
				m_aScale[nCh + j].SetOffsetInStep(dwOffset);
				m_anGroup[nCh + j] = static_cast<int>(g);
			}
			if (!bBit)
			{
				m_aScale[nCh].SetValidBits(data.abValidBits[nColumn]);
			}
			dwOffset += data.abWidth[nColumn];
		}
	}
	// 時間軸と、行が覆う範囲の確認=================================================================
	for (int64_t g = 0; g < nGroups; ++g)
	{
		const HsBlosc2Group&	read	= data.aGroup[g];
		CHsDataGroup&			group	= m_aGroup[g];
		group.m_dSmpRate		= read.dSmpRate;
		group.m_nRateType		= read.nRateType;
		group.m_nStartOffset	= read.nStartOffset;
		group.m_nRows			= read.nRows;
		group.m_dwStepSize		= read.dwStepSize;
	}
	double	dTopRate	= 0.0;
	int		nTopType	= HS_TMD_TIME_SEC;
	if (!HsSetGroupAxes(m_aGroup, m_nSmpRateType, dTopRate, nTopType) || nTopType != m_nSmpRateType
		|| static_cast<float>(dTopRate) != m_header.fSmpRate || !HsGroupsCover(m_aGroup, m_nDeclaredSteps))
	{
		return EHsLoadResult::Corrupt;
	}
	// 読めた行で覆える範囲に縮める=================================================================
	int64_t	nSteps	= m_nDeclaredSteps;
	for (int64_t g = 0; g < nGroups; ++g)
	{
		nSteps = std::min(nSteps, m_aGroup[g].RowStart(data.aGroup[g].nReadRows));
	}
	if (nSteps <= 0)
	{
		return EHsLoadResult::Corrupt;
	}
	for (int64_t g = 0; g < nGroups; ++g)
	{
		CHsDataGroup&	group	= m_aGroup[g];
		group.m_nRows	= data.aGroup[g].nReadRows;
		group.m_nRows	= group.RowAt(nSteps - 1) + 1;
		group.m_abData	= std::move(data.aGroup[g].abData);
		if (!group.m_abData.SetSize(group.m_nRows * group.m_dwStepSize))
		{
			return EHsLoadResult::NoMemory;
		}
	}
	m_dTopRate		= dTopRate;
	m_nAbsSteps		= nSteps;
	m_bTruncated	= nSteps < m_nDeclaredSteps;
	return EHsLoadResult::Ok;
}
