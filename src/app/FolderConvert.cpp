//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	FolderConvert.cpp
//	目的		:	引数 -convert の一括変換
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "FolderConvert.h"

#include <wx/dir.h>
#include <wx/ffile.h>
#include <wx/filename.h>
#include <wx/log.h>

#include "DataFileText.h"
#include "Progress.h"
#include "WxText.h"
#include "platform/HsPlatform.h"

namespace
{
	constexpr char		CSV_FOLDER[]		= "csv";
	constexpr char		INFO_FILE_NAME[]	= "earthquake.txt";
	constexpr char		WORK_FILE_NAME[]	= "data.tmd";		// 作業フォルダーの中の、書いている途中の TMD
	constexpr int		WORK_MAX			= 1000;				// 作業フォルダーの番号の上限
	constexpr size_t	NAME_MAX_SHOWN		= 3;				// 理由に並べるファイル名の上限
	constexpr int64_t	CONFIRM_BYTES		= int64_t(1) << 30;	// 空きを含めた大きさの上限
	constexpr int64_t	CONFIRM_RATIO		= 2;				// 上限を超えても、実際の値の何倍までなら作るか
	constexpr size_t	LIST_MAX			= 15;				// 結果の画面に並べる行の上限

	// パスが、リンクでないフォルダーか
	bool IsRealFolder(const wxString& strPath)
	{
		return wxFileName::DirExists(strPath) && !HsPlatformIsLink(strPath.utf8_str());
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ListNames
	// [機能]	フォルダーの直下の名前を、順に並べて返す
	// [引数]	strDir	: フォルダー
	//			nFlags	: wxDIR_FILES か wxDIR_DIRS
	// [戻値]	名前の並び。開けなければ空
	// [備考]	隠し属性のものも含める。呼び出し後にフォルダーを開いたままにしない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxArrayString ListNames(const wxString& strDir, int nFlags)
	{
		wxArrayString	astr;
		wxDir			dir(strDir);
		if (dir.IsOpened())
		{
			wxString	strName;
			for (bool b = dir.GetFirst(&strName, wxString(), nFlags | wxDIR_HIDDEN); b; b = dir.GetNext(&strName))
			{
				astr.Add(strName);
			}
		}
		astr.Sort();
		return astr;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ReadInfo
	// [機能]	earthquake.txt の count と station を読む
	// [引数]	strPath		: ファイル
	//			nCount		: count の値。読めないか正の整数でなければ 0
	//			astrStation	: station の行のファイル名
	// [戻値]	なし
	// [備考]	station は "ファイル名[,震央距離]"。最後のコンマの後ろが数でなければ、全体を名前にする
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void ReadInfo(const wxString& strPath, long& nCount, wxArrayString& astrStation)
	{
		nCount = 0;
		wxFFile		file(strPath, "rb");
		wxString	strText;
		if (!file.IsOpened() || !file.ReadAll(&strText, wxConvUTF8))
		{
			return;
		}
		while (!strText.empty())
		{
			const wxString	strLine	= strText.BeforeFirst('\n');
			strText = strText.AfterFirst('\n');
			if (!strLine.Contains("="))
			{
				continue;
			}
			const wxString	strKey		= strLine.BeforeFirst('=').Trim().Trim(false);
			wxString		strValue	= strLine.AfterFirst('=').Trim().Trim(false);
			long			nValue		= 0;
			if (strKey == "count" && nCount == 0 && strValue.ToLong(&nValue) && nValue > 0)
			{
				nCount = nValue;
			}
			else if (strKey == "station")
			{
				const int	nComma	= strValue.Find(',', true);
				double		dDist	= 0.0;
				if (nComma != wxNOT_FOUND && strValue.Mid(nComma + 1).Trim(false).ToCDouble(&dDist))
				{
					strValue = strValue.Left(nComma).Trim();
				}
				astrStation.Add(strValue);
			}
		}
	}

	// ファイル名が同じか。大文字と小文字の扱いは OS のファイル名に合わせる
	bool IsSameName(const wxString& str1, const wxString& str2)
	{
		return wxFileName::IsCaseSensitive() ? str1 == str2 : str1.CmpNoCase(str2) == 0;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SelectCsv
	// [機能]	count と station に合う CSV を選ぶ
	// [引数]	astrAll		: フォルダーの直下の CSV の名前
	//			nCount		: count の値
	//			astrStation	: station の名前
	//			astrUse		: 変換する CSV の名前。astrAll の順
	// [戻値]	失敗の理由。成功は空
	// [備考]	station があれば、その名前の CSV だけを選ぶ。なければ CSV の数が count と同じときに全部を選ぶ。
	//			astrAll にある名前だけを返すので、フォルダーの外は指さない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString SelectCsv(const wxArrayString& astrAll, long nCount, const wxArrayString& astrStation,
		wxArrayString& astrUse)
	{
		if (astrStation.empty())
		{
			if (astrAll.size() != static_cast<size_t>(nCount))
			{
				return wxString::Format(astrAll.size() < static_cast<size_t>(nCount) ? U("CSV が足りません(%d / %ld)。")
					: U("CSV が count より多くあります(%d / %ld)。"), static_cast<int>(astrAll.size()), nCount);
			}
			astrUse = astrAll;
			return wxString();
		}
		if (astrStation.size() != static_cast<size_t>(nCount))
		{
			return wxString::Format(U("earthquake.txt の count(%ld)と station の数(%d)が違います。"), nCount,
				static_cast<int>(astrStation.size()));
		}
		for (size_t i = 0; i < astrStation.size(); ++i)
		{
			for (size_t j = 0; j < i; ++j)
			{
				if (IsSameName(astrStation[i], astrStation[j]))
				{
					return wxString::Format(U("earthquake.txt の station に同じ名前があります(%s)。"), astrStation[i]);
				}
			}
		}
		CHsBoolArray	abUse;
		if (!abUse.SetSize(static_cast<int64_t>(astrAll.size())))
		{
			return U("メモリが足りません。");
		}
		wxString	strMissing;
		size_t		nMissing	= 0;
		for (const wxString& strName : astrStation)
		{
			// 名前がそのまま同じものを先に探す
			int	nAt	= astrAll.Index(strName);
			for (size_t i = 0; nAt == wxNOT_FOUND && i < astrAll.size(); ++i)
			{
				if (IsSameName(astrAll[i], strName))
				{
					nAt = static_cast<int>(i);
				}
			}
			if (nAt != wxNOT_FOUND)
			{
				abUse[nAt] = true;
			}
			else if (++nMissing <= NAME_MAX_SHOWN)
			{
				strMissing = nMissing == 1 ? strName : wxString::Format("%s, %s", strMissing, strName);
			}
		}
		if (nMissing > NAME_MAX_SHOWN)
		{
			return wxString::Format(U("一覧の CSV がありません(%s ほか %d 件)。"), strMissing,
				static_cast<int>(nMissing - NAME_MAX_SHOWN));
		}
		if (nMissing > 0)
		{
			return wxString::Format(U("一覧の CSV がありません(%s)。"), strMissing);
		}
		for (size_t i = 0; i < astrAll.size(); ++i)
		{
			if (abUse[static_cast<int64_t>(i)])
			{
				astrUse.Add(astrAll[i]);
			}
		}
		return wxString();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MakeWorkFolder
	// [機能]	書いている途中のファイルを置くフォルダーを新しく作る
	// [引数]	strPath	: 目的のファイル
	// [戻値]	作ったフォルダー「strPath.番号.part」。作れなければ空
	// [備考]	同じ名前のファイルかフォルダーがあれば作れないので、次の番号にする。
	//			中のファイル(HsSaveTmd の一時ファイルを含む)は、ほかと重ならない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString MakeWorkFolder(const wxString& strPath)
	{
		const wxLogNull	noLog;
		for (int i = 0; i < WORK_MAX; ++i)
		{
			const wxString	strWork	= wxString::Format("%s.%d.part", strPath, i);
			if (wxMkdir(strWork))
			{
				return strWork;
			}
		}
		return wxString();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	WriteTmd
	// [機能]	別名で TMD を書き、開き直して確かめてから、目的の名前に置き換える
	// [引数]	data		: 書くデータ。メモリを空けるために、書いた後は中身を捨てる
	//			strPath		: 目的の名前
	//			progress	: 進捗と中止
	// [戻値]	失敗の理由。成功と中止は空
	// [備考]	失敗と中止では、目的の名前のファイルを変えない。消すのは、ここで作ったファイルとフォルダーだけ
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString WriteTmd(CHsDataMF& data, const wxString& strPath, CBatchProgress& progress)
	{
		const wxString	strWork	= MakeWorkFolder(strPath);
		if (strWork.empty())
		{
			return U("書きかけのファイルを作れません。");
		}
		const wxString	strPart	= strWork + wxFileName::GetPathSeparator() + WORK_FILE_NAME;
		HsTmdSaveOption	option;
		option.eMagic		= EHsTmdMagic::Mk3;
		option.nCompress	= HS_TMD_COMPRESS_BLOSC2;
		progress.SetStep(U("ファイル保存中"));
		const EHsSaveResult	eSave	= HsSaveTmd(data, strPart.utf8_str(), option, &progress);
		wxString			strError;
		if (eSave == EHsSaveResult::Ok)
		{
			// 開き直して、チャンネル数と点数を確かめる
			progress.SetStep(U("書いたファイルを確認中"));
			const int		nChannels	= data.GetChannels();
			const int64_t	nSteps		= data.GetAbsSteps();
			data = CHsDataMF();
			CHsDataMF		check;
			if (check.Load(strPart.utf8_str(), &progress) != EHsLoadResult::Ok || check.IsTruncated()
				|| check.GetChannels() != nChannels || check.GetAbsSteps() != nSteps)
			{
				strError = U("書いた TMD を確認できません。");
			}
			else if (!HsPlatformReplaceFile(strPart.utf8_str(), strPath.utf8_str()))
			{
				strError = HsSaveErrorText(EHsSaveResult::ReplaceError);
			}
		}
		else if (eSave != EHsSaveResult::Canceled)
		{
			strError = HsSaveErrorText(eSave);
		}
		if (wxFileExists(strPart))
		{
			HsPlatformDeleteFile(strPart.utf8_str());
		}
		const wxLogNull	noLog;
		wxFileName::Rmdir(strWork);
		return progress.IsCanceled() ? wxString() : strError;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ConvertFolder
	// [機能]	1つのフォルダーを変換する
	// [引数]	strDir		: CSV のあるフォルダー
	//			strName		: その名前
	//			strTmd		: 書く TMD
	//			strCfgDir	: プラグインが cfg を探すフォルダー
	//			progress	: 進捗と中止
	//			result		: 結果を加える
	// [戻値]	なし
	// [備考]	中止は progress.IsCanceled() で分かる。失敗と中止では何も消さない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void ConvertFolder(const wxString& strDir, const wxString& strName, const wxString& strTmd,
		const wxString& strCfgDir, CBatchProgress& progress, HsFolderConvertResult& result)
	{
		const wxString	strSep		= wxFileName::GetPathSeparator();
		const wxString	strInfo		= strDir + strSep + INFO_FILE_NAME;
		const auto		Fail		= [&result, &strName](const wxString& strReason)
		{
			result.astrFail.Add(strName + " : " + strReason);
		};
		long			nCount		= 0;
		wxArrayString	astrStation;
		ReadInfo(strInfo, nCount, astrStation);
		if (nCount <= 0)
		{
			Fail(U("earthquake.txt に count がありません。"));
			return;
		}
		wxArrayString	astrAll;
		for (const wxString& str : ListNames(strDir, wxDIR_FILES))
		{
			if (str.AfterLast('.').CmpNoCase(CSV_FOLDER) == 0 && str.Contains("."))
			{
				astrAll.Add(str);
			}
		}
		wxArrayString	astrCsv;
		const wxString	strSelect	= SelectCsv(astrAll, nCount, astrStation, astrCsv);
		if (!strSelect.empty())
		{
			Fail(strSelect);
			return;
		}
		const int		nOther		= static_cast<int>(astrAll.size() - astrCsv.size());	// 一覧にない CSV
		for (wxString& str : astrCsv)
		{
			str = strDir + strSep + str;
		}
		// 読み込み---------------------------------------------------------------------------------
		CHsArray<CHsDataMF>	aData;
		CHsTimeMerge		merge;
		if (!aData.SetSize(static_cast<int64_t>(astrCsv.size())))
		{
			Fail(U("メモリが足りません。"));
			return;
		}
		for (size_t i = 0; i < astrCsv.size(); ++i)
		{
			CHsDataMF&		data	= aData[static_cast<int64_t>(i)];
			const wxString	strFile	= astrCsv[i].AfterLast(wxFileName::GetPathSeparator());
			progress.SetStep(wxString::Format(U("ファイル読み込み中 (%d / %d) %s"), static_cast<int>(i) + 1,
				static_cast<int>(astrCsv.size()), strFile));
			if (!progress.OnProgress(static_cast<int64_t>(i), static_cast<int64_t>(astrCsv.size())))
			{
				return;
			}
			const EHsImportResult	eLoad	= HsImportFile(astrCsv[i].utf8_str(), data, nullptr, strCfgDir.utf8_str());
			if (eLoad != EHsImportResult::Ok)
			{
				Fail(strFile + " : " + HsLoadErrorText(eLoad));
				return;
			}
			if (data.IsTruncated())
			{
				Fail(strFile + " : " + U("ファイルが途中で切れています。"));
				return;
			}
			CHsString			strTag;
			const EHsMergeCheck	eCheck	= merge.Add(data, &strTag);
			if (eCheck != EHsMergeCheck::Ok)
			{
				Fail(strFile + " : " + HsMergeCheckText(eCheck, strTag));
				return;
			}
		}
		// まとめる---------------------------------------------------------------------------------
		HsTimeMergeSize		size;
		HsTimeMergeResult	merged;
		CHsDataMF			work;
		EHsEditResult		eResult	= merge.Prepare(size);
		if (eResult == EHsEditResult::Ok && size.nDense > CONFIRM_BYTES && size.nDense / CONFIRM_RATIO > size.nHeld)
		{
			eResult = EHsEditResult::TooLarge;
		}
		if (eResult == EHsEditResult::Ok)
		{
			progress.SetStep(U("データをまとめています"));
			eResult = merge.Build(work, merged, &progress);
		}
		if (eResult == EHsEditResult::Canceled)
		{
			return;
		}
		if (eResult != EHsEditResult::Ok)
		{
			Fail(eResult == EHsEditResult::TooLarge ? U("ファイルの間の空きが長く、データが大きくなりすぎます。")
				: eResult == EHsEditResult::NoMemory ? U("メモリが足りません。") : U("データをまとめられません。"));
			return;
		}
		// TMD の書き込み。読んだデータは、もう要らない---------------------------------------------
		aData.RemoveAll();
		const wxString	strError	= WriteTmd(work, strTmd, progress);
		if (progress.IsCanceled())
		{
			return;
		}
		if (!strError.empty())
		{
			Fail(strError);
			return;
		}
		++result.nDone;
		if (nOther > 0)
		{
			result.astrNote.Add(strName + " : " + wxString::Format(U("一覧にない CSV が %d 件あるので残しました。"), nOther));
		}
		// 読み込んだファイルを消す-----------------------------------------------------------------
		// 重なった点は TMD に入らないので、元の値を残すために消さない
		if (merged.nOverlap > 0)
		{
			result.astrNote.Add(strName + " : " + wxString::Format(
				U("同じ TAG で重なった点が %lld 点あるので、CSV を残しました。"), static_cast<long long>(merged.nOverlap)));
			return;
		}
		astrCsv.Add(strInfo);
		for (const wxString& str : astrCsv)
		{
			if (!HsPlatformDeleteFile(str.utf8_str()))
			{
				result.astrNote.Add(strName + " : " + U("消せないファイルがあります。"));
				return;
			}
		}
		// 知らないファイルがあれば、空でないので消えない
		const wxLogNull	noLog;
		wxFileName::Rmdir(strDir);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsConvertFolders
// [機能]	root/csv の下のフォルダーを順に変換する
// [引数]	strRoot		: root のフォルダー
//			strCfgDir	: プラグインが cfg を探すフォルダー
//			pParent		: 進捗の画面の親。nullptr 可
// [戻値]	結果
// [備考]	リンク(ジャンクションを含む)のフォルダーは、root の外を指すことがあるので扱わない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
HsFolderConvertResult HsConvertFolders(const wxString& strRoot, const wxString& strCfgDir, wxWindow* pParent)
{
	HsFolderConvertResult	result;
	const wxString			strSep	= wxFileName::GetPathSeparator();
	wxString				strTop	= strRoot;
	if (!strTop.EndsWith(strSep))
	{
		strTop += strSep;
	}
	if (!wxFileName::DirExists(strTop))
	{
		result.astrFail.Add(strRoot + " : " + U("フォルダーがありません。"));
		return result;
	}
	const wxString	strCsv	= strTop + CSV_FOLDER;
	if (!wxFileName::DirExists(strCsv))
	{
		return result;
	}
	if (!IsRealFolder(strCsv))
	{
		result.astrFail.Add(strCsv + " : " + U("リンクのフォルダーは扱いません。"));
		return result;
	}
	// 変換するフォルダー---------------------------------------------------------------------------
	wxArrayString	astrName;
	for (const wxString& strName : ListNames(strCsv, wxDIR_DIRS))
	{
		const wxString	strDir	= strCsv + strSep + strName;
		if (!IsRealFolder(strDir))
		{
			result.astrFail.Add(strName + " : " + U("リンクのフォルダーは扱いません。"));
		}
		else if (wxFileExists(strDir + strSep + INFO_FILE_NAME))
		{
			astrName.Add(strName);
		}
	}
	// 順に変換する---------------------------------------------------------------------------------
	CBatchProgress	progress(pParent, U("一括変換"), astrName.size());
	for (size_t i = 0; i < astrName.size() && !result.bCanceled; ++i)
	{
		const wxString&	strName	= astrName[i];
		if (progress.SetFile(i, strName))
		{
			ConvertFolder(strCsv + strSep + strName, strName, strTop + strName + ".tmd", strCfgDir, progress, result);
		}
		result.bCanceled = progress.IsCanceled();
	}
	return result;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsFolderConvertText
// [機能]	結果の画面の文を作る
// [引数]	result	: 結果
// [戻値]	文
// [備考]	並べるのは LIST_MAX 件まで
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxString HsFolderConvertText(const HsFolderConvertResult& result)
{
	wxString	str	= wxString::Format(U("%d 件を変換しました。"), result.nDone);
	if (result.bCanceled)
	{
		str += "\n" + U("途中で中止しました。残りは変えていません。");
	}
	const auto	Add	= [&str](const wxString& strHead, const wxArrayString& astr)
	{
		if (astr.empty())
		{
			return;
		}
		str += "\n\n" + strHead;
		for (size_t i = 0; i < astr.size() && i < LIST_MAX; ++i)
		{
			str += "\n" + astr[i];
		}
		if (astr.size() > LIST_MAX)
		{
			str += "\n" + wxString::Format(U("ほか %d 件"), static_cast<int>(astr.size() - LIST_MAX));
		}
	};
	Add(wxString::Format(U("変換できなかったもの: %d 件"), static_cast<int>(result.astrFail.size())), result.astrFail);
	Add(U("お知らせ:"), result.astrNote);
	return str;
}
