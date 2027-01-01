//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsSaveText.cpp
//	目的		:	テキストでの保存
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "lib/HsMeas/HsSaveText.h"

#include <cmath>
#include <limits>
#include <new>

#include "lib/HsMeas/HsValueText.h"
#include "lib/base/HsConv.h"
#include "lib/base/HsFile.h"
#include "lib/base/HsTranslate.h"

namespace
{
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	テキスト保存の定数
	//-----------------------------------------------------------------------------------------------------------------
	constexpr int64_t	PROGRESS_COUNT	= 200;			// 進捗を知らせる回数の目安
	constexpr int		FLUSH_SIZE		= 256 * 1024;	// この長さを超えたら書き出す [byte]

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	行をためて、まとめてファイルに書く
	//			行は '\n' で終える。書くときに CRLF と指定の文字コードにする
	//-----------------------------------------------------------------------------------------------------------------
	struct TextWriter
	{
		CHsFile&	file;	// 出力先
		bool		bUtf8;	// true:UTF-8、false:Shift_JIS
		CHsString	strBuf;	// まだ書いていない文字列(UTF-8)

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	TextWriter::Flush
		// [機能]	ためた文字列を、改行と文字コードを変換してファイルに書く
		// [引数]	なし
		// [戻値]	true:成功、false:書込み失敗
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		bool Flush()
		{
			strBuf.Replace("\n", "\r\n");
			const CHsString	str	= bUtf8 ? strBuf : CHsConv::Utf8ToSjis(strBuf);
			strBuf.Empty();
			return file.Write(str.GetData(), str.GetLength()) == str.GetLength();
		}
	};
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsSaveText
// [機能]	データをテキストで保存する
// [引数]	data		: 対象のデータ
//			pszUtf8Path	: ファイル名(UTF-8)
//			option		: 範囲、間隔、区切り文字、文字コードの指定
//			pProgress	: 進捗の通知先。nullptr なら通知しない
// [戻値]	保存の結果
// [備考]	失敗と中止ではファイルを変えない。欠測(有効範囲の外と非数)は、前後の文字列も書かずに空欄にする
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsSaveResult HsSaveText(const CHsDataMF& data, const char* pszUtf8Path, const HsTextSaveOption& option,
	IHsProgress* pProgress)
{
	// 条件チェック=================================================================================
	static const char* const	DELIMITER[]	= { "\t", ",", " ", ";" };
	const int	nDel		= static_cast<int>(option.eDelimiter);
	const int	nChannels	= data.GetChannels();
	if (!pszUtf8Path || *pszUtf8Path == '\0' || nDel < 0 || nDel > 3)
	{
		return EHsSaveResult::BadArgument;
	}
	// 範囲と間隔===================================================================================
	const int64_t	nSteps	= data.GetSteps();
	if (nSteps < 1 || nChannels < 1)
	{
		return EHsSaveResult::BadRange;
	}
	const int64_t	nStart	= std::clamp<int64_t>(option.nStart, 0, nSteps);
	const int64_t	nEnd	= (option.nEnd <= 0 || option.nEnd > nSteps) ? nSteps : option.nEnd;
	// 旧版は、開始が終了より後なら見出しだけを書く
	const int64_t	nStep	= nEnd > nStart ? std::max<int64_t>(1, std::min(option.nStep, nEnd - nStart)) : 1;
	const char*		pszDel	= DELIMITER[nDel];

	try
	{
		// 見出し3行の作成==========================================================================
		// 保存対象のチャンネルを集めながら、タグ名、データ名、単位を並べる
		CHsArray<int>	anSave;
		CHsString		strTag	= "TIME";
		CHsString		strName	= HsTr("時間");
		CHsString		strUnit	= "sec.";
		for (int i = 0; i < nChannels; ++i)
		{
			const CHsScaleData&	scale	= data.GetChannel(i);
			if (!scale.IsSave())
			{
				continue;
			}
			if (anSave.Add(i) < 0)
			{
				return EHsSaveResult::NoMemory;
			}
			strTag += pszDel;
			strTag += scale.GetTagName();
			strName += pszDel;
			strName += scale.GetDataName();
			strUnit += pszDel;
			strUnit += scale.GetUnit();
		}

		// 一時ファイルを開く=======================================================================
		CHsSafeFile	safe;
		if (!safe.Open(pszUtf8Path))
		{
			return EHsSaveResult::OpenError;
		}
		TextWriter	writer{ safe.File(), HsIsUtf8Tmd(option.eEncoding), strTag + "\n" + strName + "\n" + strUnit + "\n" };

		// 行の出力=================================================================================
		CHsDoubleArray	adAvg;
		if (!adAvg.SetSize(nChannels))
		{
			return EHsSaveResult::NoMemory;
		}
		const int64_t	nRows		= nEnd > nStart ? (nEnd - nStart + nStep - 1) / nStep : 0;
		const int64_t	nInterval	= std::max<int64_t>(1, nRows / PROGRESS_COUNT);
		const float		fRate		= data.GetRate();
		// 1行ずつ----------------------------------------------------------------------------------
		for (int64_t i = 0; i < nRows; ++i)
		{
			if (pProgress && i % nInterval == 0 && !pProgress->OnProgress(i, nRows))
			{
				return EHsSaveResult::Canceled;
			}
			const int64_t	y		= nStart + i * nStep;
			const int64_t	nPos	= (option.bFromZero ? y - nStart : y) + (nStep > 1 ? nStep / 2 : 0);
			// 2行以上の間隔は、全チャンネルの有効な値の平均を求める。1点もなければ非数------------
			if (nStep > 1)
			{
				// 末尾はデータの終わりまで(指定の終了を超えることがある)
				const int64_t	nCount	= std::min(nStep, nSteps - y);
				for (int x = 0; x < nChannels; ++x)
				{
					double	dSum	= 0;
					int64_t	nValid	= 0;
					for (int64_t l = 0; l < nCount; ++l)
					{
						double	dVal	= 0;
						if (data.GetData(x, y + l, dVal))
						{
							dSum += dVal;
							++nValid;
						}
					}
					adAvg[x] = nValid > 0 ? dSum / static_cast<double>(nValid) : std::numeric_limits<double>::quiet_NaN();
				}
			}
			// 時間の列と、保存対象の値-------------------------------------------------------------
			writer.strBuf += HsFormatG(static_cast<double>(nPos) / fRate);
			for (int64_t x = 0; x < anSave.GetSize(); ++x)
			{
				const int			nCh		= anSave[x];
				const CHsScaleData&	scale	= data.GetChannel(nCh);
				const double		dValue	= nStep > 1 ? adAvg[nCh]
					: data.GetData(nCh, y);
				writer.strBuf += pszDel;
				// 欠測は空欄
				if (nStep > 1 ? !std::isnan(dValue) : scale.IsValidValue(dValue))
				{
					writer.strBuf += scale.GetPreString();
					writer.strBuf += HsFormatByDigit(scale.GetDigit(), dValue);
					writer.strBuf += scale.GetPostString();
				}
			}
			writer.strBuf += "\n";
			// 大きくなったら途中で書き出す
			if (writer.strBuf.GetLength() >= FLUSH_SIZE && !writer.Flush())
			{
				return EHsSaveResult::WriteError;
			}
		}
		// 残りを書いて、ファイルを置き換える=======================================================
		if (!writer.Flush())
		{
			return EHsSaveResult::WriteError;
		}
		if (pProgress && !pProgress->OnProgress(nRows, nRows))
		{
			return EHsSaveResult::Canceled;
		}
		switch (safe.Commit())
		{
		case EHsCommitResult::Ok:			return EHsSaveResult::Ok;
		case EHsCommitResult::WriteError:	return EHsSaveResult::WriteError;
		case EHsCommitResult::ReplaceError:	break;
		}
		return EHsSaveResult::ReplaceError;
	}
	catch (const std::bad_alloc&)
	{
		return EHsSaveResult::NoMemory;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsCheckSaveText
// [機能]	Shift_JIS で表せない文字を含む、保存対象の最初のチャンネルを探す
// [引数]	data	: 対象のデータ
// [戻値]	チャンネル番号。なければ -1
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int HsCheckSaveText(const CHsDataMF& data)
{
	for (int i = 0; i < data.GetChannels(); ++i)
	{
		const CHsScaleData&	scale	= data.GetChannel(i);
		bool				bLossy	= false;
		if (scale.IsSave())
		{
			CHsConv::Utf8ToSjis(scale.GetTagName() + scale.GetDataName() + scale.GetUnit()
				+ scale.GetPreString() + scale.GetPostString(), &bLossy);
		}
		if (bLossy)
		{
			return i;
		}
	}
	return -1;
}
