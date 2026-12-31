//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsFormulaAnal.cpp
//	目的		:	計算式の定義(.fcf)の読み書きと、計測データへの適用
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "lib/HsMeas/HsFormulaAnal.h"

#include <algorithm>
#include <atomic>
#include <cfloat>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <new>
#include <utility>

#include "lib/HsMath/HsMathVC6.h"
#include "lib/HsMeas/HsDataEdit.h"
#include "lib/HsMisc/HsProfile.h"
#include "lib/base/HsConv.h"
#include "lib/base/HsFile.h"
#include "lib/base/HsNumText.h"
#include "lib/base/HsParallel.h"
#include "platform/HsPlatform.h"

namespace
{
	constexpr int64_t	MAX_FILE_SIZE		= 16 * 1024 * 1024;	// 定義のファイルの大きさの上限 [byte]
	constexpr int64_t	PROGRESS_INTERVAL	= 4096;		// 中止を調べる間隔(計算するステップ数)
	constexpr int64_t	WORK_PER_THREAD		= 1 << 18;	// 1スレッドに持たせる命令の実行回数の下限
	constexpr int64_t	PARALLEL_BLOCK		= 1024;		// 複数のスレッドで分けるステップ数の上限
	constexpr int64_t	SERIAL_TAIL			= 2;		// 複数のスレッドで計算した後、順に計算する最後のステップ数

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	1スレッド分の命令列と変数
	//-----------------------------------------------------------------------------------------------------------------
	struct HsCalcWorker
	{
		CHsFuncParserSeq		seq;				// 命令列、引数、スタックの写し
		CHsArray<HsFP_Symbol>	aSymbol;			// 変数の写し
		char					acPad[64]	= {};	// 隣のスレッドと同じキャッシュの行を使わないための余白
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	OldTrimLeft
	// [機能]	旧版の TrimLeft と同じ。先頭の空白とタブだけを除く
	// [引数]	str	: 対象の文字列(書き換える)
	// [戻値]	なし
	// [備考]	全部が空白なら何もしない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void OldTrimLeft(CHsString& str)
	{
		CHsString	strWork	= str;
		strWork.TrimLeft(" \t");
		if (!strWork.IsEmpty())
		{
			str = strWork;
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	OldTrimRight
	// [機能]	旧版の TrimRight と同じ。末尾の空白とタブだけを除く
	// [引数]	str	: 対象の文字列(書き換える)
	// [戻値]	なし
	// [備考]	全部が空白なら何もしない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void OldTrimRight(CHsString& str)
	{
		CHsString	strWork	= str;
		strWork.TrimRight(" \t");
		if (!strWork.IsEmpty())
		{
			str = strWork;
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SectionName
	// [機能]	定義のファイルの区間の見出しを作る
	// [引数]	pszName	: 見出しの名前
	//			nNo		: 番号。負なら番号を付けない
	// [戻値]	"[名前]" か "[名前N]"
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	CHsString SectionName(const char* pszName, int nNo)
	{
		CHsString	str;
		if (nNo < 0)
		{
			str.Format("[%s]", pszName);
		}
		else
		{
			str.Format("[%s%d]", pszName, nNo);
		}
		return str;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ReadLines
	// [機能]	ファイルを行に分けて、UTF-8 に変換して読む。旧版のテキストモードの fgets と同じ行の分け方
	// [引数]	pszUtf8Path	: ファイル名
	//			straLine	: 読んだ行の追加先
	// [戻値]	true:成功、false:開けない、大きすぎる、読めない
	// [備考]	改行のない最後の行は読まない。'\x1a' より後ろは読まない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool ReadLines(const char* pszUtf8Path, CHsStringArray& straLine)
	{
		CHsFile	file;
		if (!file.OpenRead(pszUtf8Path))
		{
			return false;
		}
		const int64_t	nSize	= file.GetSize();
		if (nSize < 0 || nSize > MAX_FILE_SIZE)
		{
			return false;
		}
		CHsArray<char>	acText;
		// 全体の読み込み===========================================================================
		if (!acText.SetSize(nSize) || (nSize > 0 && file.Read(acText.GetData(), nSize) != nSize))
		{
			return false;
		}
		// 行に分ける===============================================================================
		CHsArray<char>	acLine;
		for (int64_t i = 0; i < nSize && acText[i] != '\x1a'; ++i)
		{
			const char	c	= acText[i];
			if (c == '\r' && i + 1 < nSize && acText[i + 1] == '\n')
			{
				continue;
			}
			if (c != '\n')
			{
				acLine.Add(c);
				continue;
			}
			acLine.Add('\0');
			straLine.Add(CHsConv::SjisToUtf8(acLine.GetData()));		// '\0' より後ろは捨てる
			acLine.RemoveAll();
		}
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SetField
	// [機能]	旧版の固定長の欄への設定。長すぎる文字列は設定しない
	// [引数]	pField	: 書き込み先の欄。0 で初期化してあること
	//			nSize	: 欄の大きさ [byte]
	//			pszUtf8	: 設定する文字列(Shift_JIS に変換して書く)
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void SetField(char* pField, int nSize, const char* pszUtf8)
	{
		const CHsString	str	= CHsConv::Utf8ToSjis(pszUtf8);
		if (str.GetLength() < nSize - 1)
		{
			std::memcpy(pField, str.GetData(), static_cast<size_t>(str.GetLength()));
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ToFloat
	// [機能]	double を float にする。float の範囲を超える値は無限大にする
	// [引数]	d	: 値
	// [戻値]	変換した値
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	float ToFloat(double d)
	{
		if (d > FLT_MAX)
		{
			return HUGE_VALF;
		}
		if (d < -FLT_MAX)
		{
			return -HUGE_VALF;
		}
		return static_cast<float>(d);
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	Step>1 のときと、グループのあるデータの読み書きに渡す情報。
	//			グループの行で計算するとき(pRows がある)は、位置の代わりに行の番号で呼ばれる
	//-----------------------------------------------------------------------------------------------------------------
	struct HsStepContext
	{
		CHsDataMF*			pData		= nullptr;	// 読み書きするデータ
		int					nMaxCh		= 0;		// 出力を加える前のチャンネル数
		int64_t				nStep		= 1;		// 計算のステップの間隔
		CHsDataMF*			pRows		= nullptr;	// 計算するグループの行のデータ。nullptr なら共通の時間軸
		const CHsDataGroup*	pGroup		= nullptr;	// pRows のグループ
		CHsArray<CHsDataMF>	aRows;					// 同じ時間軸のグループごとの行のデータ
		CHsIntArray			anView;					// チャンネルごとの aRows の番号。別の時間軸は -1
		CHsIntArray			anColumn;				// チャンネルごとの aRows の中の番号。別の時間軸は -1

		// 計算の点数
		int64_t	GetSteps() const	{ return pRows ? pRows->GetSteps() : pData->GetSteps();	}

		//	点 i の値。ほかのグループのチャンネルは、行の始まる位置の値。戻値は有効範囲内かどうか
		bool	Read(int nCh, int64_t i, double& dVal) const
		{
			if (!pRows)
			{
				return pData->GetData(nCh, i, dVal, true);
			}
			if (anView[nCh] >= 0)
			{
				return aRows[anView[nCh]].GetData(anColumn[nCh], i, dVal, true);
			}
			return pData->GetData(nCh, std::max<int64_t>(pGroup->RowStart(i), 0), dVal, true);
		}

		// 点 i に書く。行で計算するときの書き込み先は、計算するグループと同じ時間軸のチャンネルだけ
		void	Write(int nCh, int64_t i, double dVal)
		{
			if (!pRows)
			{
				pData->SetData(nCh, i, dVal, true);
			}
			else if (anView[nCh] >= 0)
			{
				aRows[anView[nCh]].SetData(anColumn[nCh], i, dVal, true);
			}
		}
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	GetStepData
	// [機能]	Stepの区間の平均、最小、最大、合計を読む
	// [引数]	nIdx	: チャンネル番号
	//			nType	: 1:最小、2:最大、4:合計、その他:平均
	//			nPos	: 区間の先頭のステップ
	//			pdVal	: 値の格納先
	//			pParam	: HsStepContext
	// [戻値]	true:成功、false:チャンネル番号が対象外
	// [備考]	加えたチャンネルは読まない(旧版と同じ)。先頭の引数は使わない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool GetStepData(int /*nDtIdx*/, int nIdx, int nType, int64_t nPos, double* pdVal, void* pParam)
	{
		const HsStepContext&	ctx	= *static_cast<const HsStepContext*>(pParam);
		if (nIdx < 0 || nIdx >= ctx.nMaxCh)
		{
			return false;
		}
		const int64_t	nSteps	= ctx.GetSteps();
		int				nCnt	= 0;
		double			dTotal	= 0.0;
		double			dMin	= DBL_MAX;
		// 区間の値を集める-------------------------------------------------------------------------
		double			dMax	= -DBL_MAX;
		for (int64_t i = nPos; i < nPos + ctx.nStep && i < nSteps; ++i)
		{
			double	dVal	= 0.0;
			if (ctx.Read(nIdx, i, dVal))
			{
				dMin	= HsVcLt(dMin, dVal) ? dMin : dVal;
				dMax	= dMax > dVal ? dMax : dVal;
				dTotal	+= dVal;
				++nCnt;
			}
		}
		switch (nType)
		{
		case 1:		*pdVal = dMin;				break;
		case 2:		*pdVal = dMax;				break;
		// 種類に応じた値---------------------------------------------------------------------------
		case 4:		*pdVal = dTotal;			break;
		default:	*pdVal = dTotal / nCnt;		break;
		}
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SetStepData
	// [機能]	Stepの区間の全部のステップに、同じ値を書く
	// [引数]	nIdx	: チャンネル番号
	//			nPos	: 区間の先頭のステップ
	//			dVal	: 書く値
	//			pParam	: HsStepContext
	// [戻値]	なし
	// [備考]	先頭の引数は使わない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void SetStepData(int /*nDtIdx*/, int nIdx, int64_t nPos, double dVal, void* pParam)
	{
		HsStepContext&			ctx		= *static_cast<HsStepContext*>(pParam);
		const int64_t			nSteps	= ctx.GetSteps();
		for (int64_t i = nPos; i < nPos + ctx.nStep && i < nSteps; ++i)
		{
			ctx.Write(nIdx, i, dVal);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	GetRowData
	// [機能]	Step が1でグループのあるデータの値を読む
	// [引数]	nIdx	: チャンネル番号
	//			nPos	: 計算の点
	//			pdVal	: 値の格納先
	//			pParam	: HsStepContext
	// [戻値]	true
	// [備考]	欠測は非数にする(直接の読み出しと同じ)。ほかの引数は使わない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool GetRowData(int /*nDtIdx*/, int nIdx, int /*nType*/, int64_t nPos, double* pdVal, void* pParam)
	{
		if (!static_cast<const HsStepContext*>(pParam)->Read(nIdx, nPos, *pdVal))
		{
			*pdVal = std::numeric_limits<double>::quiet_NaN();
		}
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SetRowData
	// [機能]	Step が1でグループのあるデータに値を書く
	// [引数]	nIdx	: チャンネル番号
	//			nPos	: 計算の点
	//			dVal	: 書く値
	//			pParam	: HsStepContext
	// [戻値]	なし
	// [備考]	先頭の引数は使わない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void SetRowData(int /*nDtIdx*/, int nIdx, int64_t nPos, double dVal, void* pParam)
	{
		static_cast<HsStepContext*>(pParam)->Write(nIdx, nPos, dVal);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFormulaAnal::SetFormaula
// [機能]	式の本文を行に分け、行の前後の空白とタブを除いて格納する
// [引数]	straFormula	: 格納先(中身は入れ替える)
//			pszFormula	: 式の本文。行は LF か CRLF で区切る
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsFormulaAnal::SetFormaula(CHsStringArray& straFormula, const char* pszFormula)
{
	CHsString	strData	= pszFormula;
	straFormula.RemoveAll();
	strData.Replace("\r", " ");
	const int	nCnt	= strData.GetFieldCount("\n");
	for (int i = 0; i < nCnt; ++i)
	{
		CHsString	str	= strData.GetField("\n", i);
		OldTrimLeft(str);
		OldTrimRight(str);
		straFormula.Add(str);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFormulaAnal::GetText
// [機能]	式の行を CRLF でつないで本文にする
// [引数]	straFormula	: 式の行
//			strTxt		: 本文の格納先
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsFormulaAnal::GetText(const CHsStringArray& straFormula, CHsString& strTxt)
{
	strTxt.Empty();
	for (int64_t i = 0; i < straFormula.GetSize(); ++i)
	{
		strTxt += straFormula[i];
		strTxt += "\r\n";
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFormulaAnal::RemoveComment
// [機能]	コメントと前後の空白を除いた、空でない行を作る
// [引数]	straSrc	: 元の行
//			straDst	: 結果の行(中身は入れ替える)
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsFormulaAnal::RemoveComment(const CHsStringArray& straSrc, CHsStringArray& straDst)
{
	straDst.RemoveAll();
	bool	bCom	= false;
	for (int64_t i = 0; i < straSrc.GetSize(); ++i)
	{
		// 旧版は Shift_JIS の byte数で切り出す
		const CHsString	str	= CHsConv::Utf8ToSjis(straSrc[i]);
		CHsString		strAdd;
		// "/*" の始まり----------------------------------------------------------------------------
		const int		nIdxComStart	= str.Find("/*");
		if (nIdxComStart >= 0)
		{
			strAdd	= str.Left(nIdxComStart);
			bCom	= true;
		}
		// "//" より後ろを除く----------------------------------------------------------------------
		if (!bCom)
		{
			const int	nIdxCom	= str.Find("//");
			strAdd = nIdxCom < 0 ? str : str.Left(nIdxCom);
		}
		// "*/" の終わり----------------------------------------------------------------------------
		const int	nIdxComEnd	= str.Find("*/");
		if (nIdxComEnd >= 0)
		{
			strAdd	= str.Left(str.GetLength() - nIdxComEnd - 2);		// 旧版のまま
			bCom	= false;
		}
		// 空でなければ追加-------------------------------------------------------------------------
		OldTrimLeft(strAdd);
		OldTrimRight(strAdd);
		if (!strAdd.IsEmpty())
		{
			straDst.Add(CHsConv::SjisToUtf8(strAdd));
		}
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFormulaAnal::AddOutput
// [機能]	出力チャンネルの定義を1つ加える
// [引数]	pszTag	: TAG
//			pszName	: 名称
//			pszUnit	: 単位
//			dZero	: 表示の下限(有効範囲の下限にも使う)
//			dFull	: 表示の上限(有効範囲の上限にも使う)
//			nDigit	: 小数の桁数(-1 は指定なし)
// [戻値]	true:成功、false:追加できない
// [備考]	長さの上限を超える文字列は空になる。型は R32、装置名は "CAL"
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsFormulaAnal::AddOutput(const char* pszTag, const char* pszName, const char* pszUnit, double dZero, double dFull,
	int nDigit)
{
	HSS_TMD_DATAINFO	info	= {};
	SetField(info.szDeviceName, sizeof(info.szDeviceName), "CAL");
	SetField(info.szTagName, sizeof(info.szTagName), pszTag);
	SetField(info.szDataName, sizeof(info.szDataName), pszName);
	SetField(info.szUnit, sizeof(info.szUnit), pszUnit);
	info.cDataType	= HS_TMD_TYPE_R32;
	info.fSlope		= 1.0f;
	info.fMin		= info.fZero	= ToFloat(dZero);
	info.fMax		= info.fFull	= ToFloat(dFull);
	info.cDigit		= static_cast<int8_t>(nDigit);
	CHsScaleData	scale(info, false);
	scale.SetSave(false);		// 計算の結果は、旧版と同じく既定では保存しない
	return m_aOutSC.Add(scale) >= 0;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFormulaAnal::Load
// [機能]	定義のファイル(.fcf)を読む
// [引数]	pszUtf8Path	: ファイル名
//			nNo			: 0 以上なら [Pre FormulaN] [FormulaN] を読む。負なら番号なし
// [戻値]	true:成功、false:読めないか、式が1行もない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsFormulaAnal::Load(const char* pszUtf8Path, int nNo)
{
	// 今の内容の消去===============================================================================
	const CHsString	strSecPreFormula	= SectionName("Pre Formula", nNo);
	const CHsString	strSecFormula		= SectionName("Formula", nNo);
	m_aOutSC.RemoveAll();
	m_straFormula.RemoveAll();
	m_straPreFormula.RemoveAll();
	m_dwStep = 1;
	// Step の読み込み==============================================================================
	CHsProfile	profile;
	if (profile.Load(pszUtf8Path))
	{
		const int	nStep	= profile.GetInt("Calc Config", "Step", -1);
		if (nStep != -1)
		{
			m_dwStep = static_cast<uint32_t>(nStep);
		}
	}

	// 行の読み込み=================================================================================
	CHsStringArray	straLine;
	if (!ReadLines(pszUtf8Path, straLine))
	{
		return false;
	}
	const int64_t	nLines	= straLine.GetSize();
	int64_t			n		= 0;
	CHsString		strRead;
	// 次の行を strRead に読む。行がなければ false
	const auto		Read	= [&]
	{
		if (n >= nLines)
		{
			return false;
		}
		strRead = straLine[n++];
		return true;
	};
	// 区間の終わりの行は、続けて次の区間の見出しかどうかを調べる(旧版と同じ)
	// 区間ごとの読み込み===========================================================================
	while (Read())
	{
		// 出力の定義。タブ区切りで TAG、名称、単位、下限、上限、桁数-------------------------------
		if (strRead.CompareNoCase("[Output Data]") == 0)
		{
			while (Read())
			{
				if (strRead.IsEmpty())
				{
					continue;
				}
				if (strRead[0] == '[')
				{
					break;
				}
				if (strRead.GetFieldCount('\t') < 5)
				{
					continue;
				}
				const CHsString	strTag		= strRead.GetField('\t', 0);
				const CHsString	strName		= strRead.GetField('\t', 1);
				const CHsString	strDigit	= strRead.GetField('\t', 5);
				if (strTag.IsEmpty() || strName.IsEmpty())
				{
					continue;
				}
				AddOutput(strTag, strName, strRead.GetField('\t', 2), strRead.GetField('\t', 3).Double(),
					strRead.GetField('\t', 4).Double(), strDigit.IsEmpty() ? -1 : strDigit.Int());
			}
		}
		// 事前式-----------------------------------------------------------------------------------
		if (strRead.CompareNoCase(strSecPreFormula) == 0)
		{
			while (Read())
			{
				if (strRead.IsEmpty())
				{
					continue;
				}
				if (strRead[0] == '[')
				{
					break;
				}
				m_straPreFormula.Add(strRead);
			}
		}
		// 毎ステップ式。空の行も残す---------------------------------------------------------------
		if (strRead.CompareNoCase(strSecFormula) == 0)
		{
			while (Read())
			{
				if (!strRead.IsEmpty() && strRead[0] == '[')
				{
					break;
				}
				m_straFormula.Add(strRead);
			}
		}
	}
	return !m_straPreFormula.IsEmpty() || !m_straFormula.IsEmpty();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFormulaAnal::Save
// [機能]	定義のファイル(.fcf)を書く。文字コードは Shift_JIS、改行は CRLF
// [引数]	pszUtf8Path	: ファイル名
//			nNo			: 0 以上なら [Pre FormulaN] [FormulaN]。負なら番号なし
// [戻値]	true:成功、false:失敗(元のファイルは変わらない)
// [備考]	旧版は事前式の見出しに名前だけを書き、読み直せなかった。ここでは正しい見出しを書く。
//			Shift_JIS に変換できない文字があるときは失敗にする
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsFormulaAnal::Save(const char* pszUtf8Path, int nNo) const
{
	// 本文の作成===================================================================================
	CHsString	strText;
	strText.Format("[Calc Config]\nStep=%d\n\n[Output Data]\n", static_cast<int>(m_dwStep));
	for (int64_t i = 0; i < m_aOutSC.GetSize(); ++i)
	{
		const CHsScaleData&	SC	= m_aOutSC[i];
		strText += SC.GetTagName() + "\t" + SC.GetDataName() + "\t" + SC.GetUnit() + "\t"
			+ HsFormatG(SC.GetZero()) + "\t" + HsFormatG(SC.GetFull()) + "\t";
		strText.AppendFormat("%d\n", SC.GetDigit());
	}
	strText += "\n" + SectionName("Pre Formula", nNo) + "\n";
	for (int64_t i = 0; i < m_straPreFormula.GetSize(); ++i)
	{
		strText += m_straPreFormula[i] + "\n";
	}
	strText += "\n" + SectionName("Formula", nNo) + "\n";
	for (int64_t i = 0; i < m_straFormula.GetSize(); ++i)
	{
		strText += m_straFormula[i] + "\n";
	}
	strText.Replace("\n", "\r\n");

	// Shift_JIS への変換===========================================================================
	bool			bLossy	= false;
	const CHsString	strSjis	= CHsConv::Utf8ToSjis(strText, &bLossy);
	if (bLossy)
	{
		return false;
	}
	// 一時ファイルに書いてから置き換える===========================================================
	const CHsString	strTemp	= CHsString(pszUtf8Path) + ".tmp";
	CHsFile			file;
	if (!file.OpenWrite(strTemp))
	{
		return false;
	}
	const bool	bWritten	= file.Write(strSjis.GetData(), strSjis.GetLength()) == strSjis.GetLength();
	if (!file.Close() || !bWritten || !HsPlatformReplaceFile(strTemp, pszUtf8Path))
	{
		HsPlatformDeleteFile(strTemp);
		return false;
	}
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFormulaAnal::SetError
// [機能]	式の誤りの番号と説明を記録する
// [引数]	eResult		: 返す結果
//			pszFormula	: 誤りのあった式
// [戻値]	eResult
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsCalcResult CHsFormulaAnal::SetError(EHsCalcResult eResult, const char* pszFormula)
{
	m_nError	= m_FP.GetError();
	m_strError	= CHsFuncParser::GetErrorText(m_nError) + ": " + pszFormula;
	return eResult;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFormulaAnal::CalcSingleData
// [機能]	nStart 以上 nEnd 未満のステップを計算し、結果を data のチャンネルにする
// [引数]	data		: 対象のデータ
//			nStart		: 開始のステップ
//			nEnd		: 終了のステップ(含まない)
//			pProgress	: 進捗の通知先。nullptr なら通知しない
// [戻値]	計算の結果。NoMemory と Canceled では data は変わらない
// [備考]	式の誤りのときは、出力のチャンネルは追加されたまま(旧版と同じ)
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsCalcResult CHsFormulaAnal::CalcSingleData(CHsDataMF& data, int64_t nStart, int64_t nEnd, IHsProgress* pProgress)
{
	// 条件チェック=================================================================================
	m_nUsedThreads = 1;
	m_nError = CHsFuncParser::STATEMENT_OK;
	m_strError.Empty();
	if (data.GetChannels() <= 0)
	{
		return EHsCalcResult::NoData;
	}
	if (m_dwStep == 0)		// 旧版は終わらない
	{
		return EHsCalcResult::BadStep;
	}
	try
	{
		// 範囲と、追加する出力チャンネル===========================================================
		nStart	= std::max<int64_t>(0, nStart);
		nEnd	= std::min(nEnd, data.GetSteps());

		CHsScaleDataArray	aAdd;
		bool				bEmptyTag	= false;
		for (int64_t i = 0; i < m_aOutSC.GetSize(); ++i)
		{
			if (data.Tag2Index(m_aOutSC[i].GetTagName()) < 0)
			{
				bEmptyTag = bEmptyTag || m_aOutSC[i].GetTagName().IsEmpty();
				if (aAdd.Add(m_aOutSC[i]) < 0)
				{
					return EHsCalcResult::NoMemory;
				}
			}
		}
		if (bEmptyTag)		// 旧版は1つも追加せずに計算を続ける
		{
			aAdd.RemoveAll();
		}
		// 作業用のデータの作成=====================================================================
		// 作業用のデータで計算し、中止やメモリ不足では元のデータを変えない
		CHsDataMF			work;
		// グループがあるときは、先に計算するグループを決め、追加する出力はそのグループに入れる
		int					nGroup	= -1;
		CHsIntArray			anWrite;		// 式で書くチャンネル
		if (data.IsGrouped())
		{
			CHsDataMF	probe;
			if (!probe.AssignProbe(data, aAdd))
			{
				return EHsCalcResult::NoMemory;
			}
			nGroup	= SelectGroup(data, probe, anWrite);
		}
		const EHsLoadResult	eAppend	= work.AssignAppended(data, aAdd, pProgress, nGroup);
		if (eAppend != EHsLoadResult::Ok)
		{
			return eAppend == EHsLoadResult::Canceled ? EHsCalcResult::Canceled : EHsCalcResult::NoMemory;
		}
		// 出力と同じ TAG の整数のチャンネルは、結果の小数が切り捨てられないように、実数にする
		CHsIntArray	anOut;
		for (int64_t i = 0; i < m_aOutSC.GetSize(); ++i)
		{
			const int	nCh	= data.Tag2Index(m_aOutSC[i].GetTagName());
			if (nCh >= 0 && anOut.Add(nCh) < 0)
			{
				return EHsCalcResult::NoMemory;
			}
		}
		// 書くチャンネルが疎な表にあれば、先にそのグループを密にする
		for (int64_t i = 0; i < anOut.GetSize(); ++i)
		{
			if (anWrite.Add(anOut[i]) < 0)
			{
				return EHsCalcResult::NoMemory;
			}
		}
		// 共通の時間軸で計算して別の周波数のチャンネルに書くときは、全部を引き伸ばすので、ここで行う
		bool	bExpand	= false;
		for (int64_t i = 0; work.IsSparse() && nGroup < 0 && i < anWrite.GetSize(); ++i)
		{
			bExpand = bExpand || (anWrite[i] >= 0 && anWrite[i] < work.GetChannels() && !work.IsCommonAxisChannel(anWrite[i]));
		}
		const EHsLoadResult	eDense	= bExpand ? work.AskExpandGroups(pProgress) : work.AskMakeDense(anWrite, pProgress);
		if (eDense != EHsLoadResult::Ok)
		{
			return eDense == EHsLoadResult::Canceled ? EHsCalcResult::Canceled : EHsCalcResult::NoMemory;
		}
		const EHsEditResult	eReal	= CHsDataEdit::ChangeToReal(work, anOut, pProgress);
		if (eReal != EHsEditResult::Ok)
		{
			return eReal == EHsEditResult::Canceled ? EHsCalcResult::Canceled : EHsCalcResult::NoMemory;
		}
		// パーサーの準備===========================================================================
		HsStepContext	ctx;
		ctx.pData	= &work;
		ctx.nMaxCh	= data.GetChannels();
		ctx.nStep	= m_dwStep;
		if (nGroup >= 0)
		{
			// 計算するグループと同じ時間軸のグループを、それぞれ行のデータにする
			const CHsDataGroup&	axis	= work.GetGroup(nGroup);
			CHsIntArray			anRows;			// グループごとの aRows の番号
			int					nRows	= 0;
			if (!anRows.SetSize(work.GetGroupCount()) || !ctx.anView.SetSize(work.GetChannels())
				|| !ctx.anColumn.SetSize(work.GetChannels()))
			{
				return EHsCalcResult::NoMemory;
			}
			for (int g = 0; g < work.GetGroupCount(); ++g)
			{
				anRows[g] = work.GetGroup(g).IsSameAxis(axis) ? nRows++ : -1;
			}
			if (!ctx.aRows.SetSize(nRows))
			{
				return EHsCalcResult::NoMemory;
			}
			for (int g = 0; g < work.GetGroupCount(); ++g)
			{
				if (anRows[g] >= 0 && !ctx.aRows[anRows[g]].AssignGroupView(work, g))
				{
					return EHsCalcResult::NoMemory;
				}
			}
			for (int i = 0; i < work.GetChannels(); ++i)
			{
				ctx.anView[i]	= anRows[work.GetChannelGroup(i)];
				ctx.anColumn[i]	= ctx.anView[i] >= 0 ? work.GetGroupColumn(i) : -1;
			}
			ctx.pRows	= &ctx.aRows[anRows[nGroup]];
			ctx.pGroup	= &axis;
		}

		m_FP.InitFastCalc();
		m_FP.AddInputData(&work);
		m_FP.AddOutputData(&work);
		// Step が 2 以上のときは区間の読み書きに、グループのあるデータは行への読み書きに差し替える
		if (m_dwStep > 1 || work.IsGrouped())
		{
			m_FP.m_SEQ.m_pGetData		= m_dwStep > 1 ? GetStepData : GetRowData;
			m_FP.m_SEQ.m_pGetDataParam	= &ctx;
			m_FP.m_SEQ.m_pSetData		= m_dwStep > 1 ? SetStepData : SetRowData;
			m_FP.m_SEQ.m_pSetDataParam	= &ctx;
		}
		// 計算と結果の反映=========================================================================
		const EHsCalcResult	eResult	= Calc(work, nStart, nEnd, nGroup, pProgress);
		// 作業用のデータへの参照を残さない
		m_FP.m_SEQ.m_paReadDT.RemoveAll();
		m_FP.m_SEQ.m_paWriteDT.RemoveAll();
		if (eResult != EHsCalcResult::Canceled && eResult != EHsCalcResult::NoMemory)
		{
			data = std::move(work);
		}
		return eResult;
	}
	// メモリー不足
	catch (const std::bad_alloc&)
	{
		m_FP.InitFastCalc();
		return EHsCalcResult::NoMemory;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFormulaAnal::SelectGroup
// [機能]	グループのあるデータで、式をどのグループの行で計算するかを決める
// [引数]	data	: グループのあるデータ
//			probe	: data に出力のチャンネルを加えた、式を調べるための1ステップの表(AssignProbe)
//			anWrite	: 式で書くチャンネルを返す。式に誤りがあれば一部
// [戻値]	グループの番号。共通の時間軸で計算するときは -1
// [備考]	式で読み書きする今あるチャンネル(出力先を含む)の中で、一番高い周波数のグループ。同じ周波数が
//			いくつかあれば、書き込むチャンネル、次に番号の小さいチャンネルのグループ。共通の時間軸の
//			チャンネルを使うか、ほかのグループのチャンネルに書くときは共通の時間軸にする。式に誤りがあるときも
//			-1(本番の計算で同じ誤りになる)。調べるための計算器は別に作るので、本番の蓄積データは変わらない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CHsFormulaAnal::SelectGroup(const CHsDataMF& data, CHsDataMF& table, CHsIntArray& anWrite) const
{
	const int		nOrigin	= data.GetChannels();
	CHsFuncParserEx	probe;
	double			dVal	= 0.0;
	probe.InitFastCalc();
	probe.AddInputData(&table);
	probe.AddOutputData(&table);
	probe.m_nMode = 0;
	const CHsString	strRate	= CHsString("Sys_SmpRateHz=")
		+ HsFormatG(static_cast<double>(table.GetSmpRateHz()) / static_cast<double>(m_dwStep));
	if (probe.Calculate(strRate, &dVal) != CHsFuncParser::STATEMENT_OK)
	{
		return -1;
	}
	CHsStringArray	straFormula;
	RemoveComment(m_straPreFormula, straFormula);
	for (int64_t i = 0; i < straFormula.GetSize(); ++i)
	{
		if (probe.Calculate(straFormula[i], &dVal) != CHsFuncParser::STATEMENT_OK)
		{
			return -1;
		}
	}
	RemoveComment(m_straFormula, straFormula);
	CHsIntArray	anRead;
	if (!probe.InitFastCalc(straFormula) || !probe.m_SEQ.GetWriteChannels(anWrite) || !probe.m_SEQ.GetReadChannels(anRead))
	{
		return -1;
	}
	for (int64_t i = 0; i < m_aOutSC.GetSize(); ++i)
	{
		const int	nIdx	= table.Tag2Index(m_aOutSC[i].GetTagName());
		if (nIdx >= 0 && anWrite.Add(nIdx) < 0)
		{
			return -1;
		}
	}
	// 一番高い周波数のチャンネル。書き込み先を先に、番号の順に調べる===============================
	int		nBest	= -1;
	double	dBest	= 0.0;
	bool	bCommon	= false;
	for (const CHsIntArray* pList : { static_cast<const CHsIntArray*>(&anWrite), static_cast<const CHsIntArray*>(&anRead) })
	{
		for (int nCh = 0; nCh < nOrigin; ++nCh)
		{
			bool	bUsed	= false;
			for (int64_t i = 0; i < pList->GetSize(); ++i)
			{
				bUsed = bUsed || (*pList)[i] == nCh;
			}
			if (!bUsed)
			{
				continue;
			}
			bCommon = bCommon || data.IsCommonAxisChannel(nCh);
			const CHsDataGroup&	group	= data.GetGroup(data.GetChannelGroup(nCh));
			const double		dRate	= group.GetRatioDen() / group.GetRatioNum();
			if (dRate > dBest)
			{
				dBest	= dRate;
				nBest	= nCh;
			}
		}
	}
	if (nBest < 0 || bCommon)
	{
		return -1;
	}
	const int	nGroup	= data.GetChannelGroup(nBest);
	for (int64_t i = 0; i < anWrite.GetSize(); ++i)
	{
		if (anWrite[i] >= 0 && anWrite[i] < nOrigin
			&& !data.GetGroup(data.GetChannelGroup(anWrite[i])).IsSameAxis(data.GetGroup(nGroup)))
		{
			return -1;
		}
	}
	return nGroup;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFormulaAnal::Calc
// [機能]	事前式を1回計算してから、毎ステップ式をステップごとに計算する
// [引数]	work		: 作業用のデータ(出力のチャンネルを加えてあること)
//			nStart		: 開始のステップ
//			nEnd		: 終了のステップ(含まない)
//			nGroup		: 行で計算するグループ。負なら共通の時間軸
//			pProgress	: 進捗の通知先。nullptr なら通知しない
// [戻値]	Ok、PreFormulaError、FormulaError、Canceled
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsCalcResult CHsFormulaAnal::Calc(CHsDataMF& work, int64_t nStart, int64_t nEnd, int nGroup, IHsProgress* pProgress)
{
	// グループの行で計算するときは、点を行にする---------------------------------------------------
	HsStepContext*			pContext	= static_cast<HsStepContext*>(m_FP.m_SEQ.m_pGetDataParam);
	CHsDataMF*				pRows		= nGroup >= 0 ? pContext->pRows : nullptr;
	CHsDataMF&				target		= pRows ? *pRows : work;
	if (pRows)
	{
		const CHsDataGroup&	group	= work.GetGroup(nGroup);
		nEnd	= nEnd >= work.GetSteps() ? pRows->GetSteps() : std::min(group.RowFrom(nEnd), pRows->GetSteps());
		nStart	= group.RowFrom(nStart);
	}
	// 事前計算
	m_FP.m_nMode	= 0;
	// サンプリング周波数の変数 Sys_SmpRateHz を設定------------------------------------------------
	double		dVal	= 0.0;
	const CHsString	strRate	= CHsString("Sys_SmpRateHz=")
		+ HsFormatG(static_cast<double>(target.GetSmpRateHz()) / static_cast<double>(m_dwStep));
	if (m_FP.Calculate(strRate, &dVal) != CHsFuncParser::STATEMENT_OK)
	{
		return SetError(EHsCalcResult::PreFormulaError, strRate);
	}
	// 事前式---------------------------------------------------------------------------------------
	CHsStringArray	straFormula;
	RemoveComment(m_straPreFormula, straFormula);
	for (int64_t i = 0; i < straFormula.GetSize(); ++i)
	{
		if (m_FP.Calculate(straFormula[i], &dVal) != CHsFuncParser::STATEMENT_OK)
		{
			return SetError(EHsCalcResult::PreFormulaError, straFormula[i]);
		}
	}
	// 共通の時間軸で計算して、別の周波数のグループのチャンネルに書くときは、引き伸ばしてから計算する
	for (int64_t i = 0; i < m_aOutSC.GetSize() && !pRows; ++i)
	{
		const int	nIdx	= work.Tag2Index(m_aOutSC[i].GetTagName());
		if (nIdx >= 0 && !work.IsCommonAxisChannel(nIdx))
		{
			const EHsLoadResult	eExpand	= work.AskExpandGroups(pProgress);
			if (eExpand != EHsLoadResult::Ok)
			{
				return eExpand == EHsLoadResult::Canceled ? EHsCalcResult::Canceled : EHsCalcResult::NoMemory;
			}
		}
	}
	// 出力の初期値=================================================================================
	// 事前式で値を作った出力は、先頭のステップに書く
	for (int64_t i = 0; i < m_aOutSC.GetSize(); ++i)
	{
		const int	nIdx	= work.Tag2Index(m_aOutSC[i].GetTagName());
		if (nIdx >= 0 && m_FP.Calculate(m_aOutSC[i].GetTagName(), &dVal) == CHsFuncParser::STATEMENT_OK)
		{
			if (pRows)
			{
				pContext->Write(nIdx, nStart, dVal);
			}
			else
			{
				target.SetData(nIdx, nStart, dVal, true);
			}
		}
	}
	// 毎ステップ式の準備===========================================================================
	RemoveComment(m_straFormula, straFormula);
	if (!m_FP.InitFastCalc(straFormula))
	{
		return SetError(EHsCalcResult::FormulaError, m_FP.GetErrorFormula());
	}
	// 式の中で代入するチャンネルも同じ
	if (work.IsGrouped() && !pRows)
	{
		CHsIntArray	anTarget;
		if (!m_FP.m_SEQ.GetWriteChannels(anTarget))
		{
			return EHsCalcResult::NoMemory;
		}
		for (int64_t i = 0; i < anTarget.GetSize(); ++i)
		{
			if (!work.IsCommonAxisChannel(anTarget[i]))
			{
				const EHsLoadResult	eExpand	= work.AskExpandGroups(pProgress);
				if (eExpand != EHsLoadResult::Ok)
				{
					return eExpand == EHsLoadResult::Canceled ? EHsCalcResult::Canceled : EHsCalcResult::NoMemory;
				}
			}
		}
	}
	// ステップごとの計算
	const int64_t	nStep	= m_dwStep;
	// 順番に依存しない式は、最後の手前までを複数のスレッドで計算する。残りを順に計算すると、
	// 変数、引数、スタック、直前の結果が、全部を順に計算したときと同じになる
	const int64_t	nSteps	= nEnd > nStart ? (nEnd - nStart + nStep - 1) / nStep : 0;
	int64_t			nCount	= 0;
	if (nSteps > SERIAL_TAIL)
	{
		// Step>1 の読み出しは、出力を加える前のチャンネルだけを読む
		const int	nMaxCh	= nStep > 1 ? pContext->nMaxCh : work.GetChannels();
		const CHsIntArray	anNone;
		const EHsCalcResult	eResult	= CalcParallel(target, pRows ? pContext->anColumn : anNone,
			pRows ? pContext->anView : anNone, pRows ? pContext->aRows.GetData() : nullptr, nMaxCh, nStart,
			nSteps - SERIAL_TAIL, nEnd - nStart, pProgress, nCount);
		if (eResult != EHsCalcResult::Ok)
		{
			return eResult;
		}
	}
	for (int64_t y = nStart + nCount * nStep; y < nEnd; y += nStep, ++nCount)
	{
		if (pProgress && nCount % PROGRESS_INTERVAL == 0 && !pProgress->OnProgress(y - nStart, nEnd - nStart))
		{
			return EHsCalcResult::Canceled;
		}
		m_FP.CalcFast(y);
	}
	return EHsCalcResult::Ok;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsFormulaAnal::CalcParallel
// [機能]	順番に依存しない式の、先頭の nCount ステップを複数のスレッドで計算する
// [引数]	target		: 書き込む先のデータ
//			anColumn	: チャンネルごとの aRows の中の番号。空なら target の番号(チャンネル番号)
//			anView		: チャンネルごとの aRows の番号
//			aRows		: グループの行のデータ
//			nMaxCh		: 命令列が読めるチャンネル数
//			nStart		: 開始のステップ
//			nCount		: 計算するステップ数(m_dwStep ごとに数える)
//			nTotal		: 進捗の全体の量
//			pProgress	: 進捗の通知先。nullptr なら通知しない
//			nDone		: 計算した数の格納先。依存する式や小さい仕事では 0
// [戻値]	Ok、NoMemory、Canceled
// [備考]	どの行も1回だけ書き、書き込むチャンネルは、そのステップの中で書く前の値を使わないことを確かめてから分ける
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsCalcResult CHsFormulaAnal::CalcParallel(const CHsDataMF& target, const CHsIntArray& anColumn,
	const CHsIntArray& anView, const CHsDataMF* aRows, int nMaxCh, int64_t nStart, int64_t nCount, int64_t nTotal,
	IHsProgress* pProgress, int64_t& nDone)
{
	// 条件チェック=================================================================================
	nDone = 0;
	const int64_t	nJobs	= std::max<int64_t>(1, m_FP.m_SEQ.m_aSEQ.GetSize());
	const int		nUse	= HsPickThreads(m_nThreads, std::min(nCount, INT64_MAX / nJobs) * nJobs, WORK_PER_THREAD);
	CHsIntArray		anWrite;
	if (nUse <= 1 || !m_FP.m_SEQ.IsStepIndependent(nMaxCh, anWrite))
	{
		return EHsCalcResult::Ok;
	}
	// 有効な範囲の外は、書き込みが同じ行に丸められる。今の出力は遅れが 0 で範囲は縮まないが、前提が変わっても安全にする
	if (nStart + nCount * m_dwStep > target.GetSteps())
	{
		return EHsCalcResult::Ok;
	}
	for (int64_t i = 0; i < anWrite.GetSize(); ++i)
	{
		// 接点は同じ語を読んで書く。遅れが負のチャンネルは、先頭の方の書き込みが同じ行になる
		const CHsDataMF*	pDst	= &target;
		int					nCh		= anWrite[i];
		if (!anColumn.IsEmpty() && nCh >= 0 && nCh < anColumn.GetSize())
		{
			pDst	= anView[nCh] >= 0 ? &aRows[anView[nCh]] : &target;
			nCh		= anColumn[nCh];
		}
		const int64_t	nDelay	= pDst->GetDelaySteps(nCh);
		if (nCh < 0 || nCh >= pDst->GetChannels() || pDst->GetChannel(nCh).IsBitData() || (nDelay < 0 && nStart < -nDelay))
		{
			return EHsCalcResult::Ok;
		}
	}
	// スレッドごとの写し===========================================================================
	CHsArray<HsCalcWorker>	aWorker;
	if (!aWorker.SetSize(nUse))
	{
		return EHsCalcResult::Ok;		// 順に計算する
	}
	for (int i = 0; i < nUse; ++i)
	{
		if (!m_FP.m_SEQ.CopyForThread(aWorker[i].seq, aWorker[i].aSymbol))
		{
			return EHsCalcResult::Ok;
		}
	}
	HsCalcWorker*	pWorker	= aWorker.GetData();
	// まとまりごとの計算===========================================================================
	const int64_t	nStep	= m_dwStep;
	const int64_t	nBlock	= std::clamp<int64_t>(nCount / (static_cast<int64_t>(nUse) * 4), 1, PARALLEL_BLOCK);
	const int64_t	nGroup	= nBlock * nUse * 4;		// 中止を調べる間に計算するステップ数
	std::atomic<bool>	bNoMemory{ false };
	for (int64_t nBase = 0; nBase < nCount; nBase += nGroup)
	{
		if (pProgress && !pProgress->OnProgress(nBase * nStep, nTotal))
		{
			return EHsCalcResult::Canceled;
		}
		const int64_t	nTop	= std::min(nCount, nBase + nGroup);
		HsParallelInvoke((nTop - nBase + nBlock - 1) / nBlock, nUse, [&](int64_t j, int nThread)
		{
			// 関数の中でのメモリの確保の失敗を、呼び出し元に伝える
			try
			{
				const int64_t	nLast	= std::min(nTop, nBase + (j + 1) * nBlock);
				for (int64_t k = nBase + j * nBlock; k < nLast; ++k)
				{
					pWorker[nThread].seq.CalcFast(nStart + k * nStep, &m_FP);
				}
			}
			catch (const std::bad_alloc&)
			{
				bNoMemory = true;
				return false;
			}
			return true;
		});
		if (bNoMemory)
		{
			return EHsCalcResult::NoMemory;
		}
	}
	nDone			= nCount;
	m_nUsedThreads	= nUse;
	return EHsCalcResult::Ok;
}
