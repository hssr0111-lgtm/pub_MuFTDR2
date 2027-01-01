//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	MainFrameBatch.cpp
//	目的		:	メインウィンドウの一括処理と、ファイルの追加
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "MainFrame.h"

#include <wx/filename.h>
#include <wx/hashmap.h>
#include <wx/stdpaths.h>
#include <wx/utils.h>

#include "BatchDlgs.h"
#include "DataFileText.h"
#include "Progress.h"
#include "UiHost.h"
#include "WxText.h"
#include "core/HsBatch.h"

namespace
{
	constexpr size_t	LIST_MAX	= 10;		// 確認と結果に並べる項目の数

	WX_DECLARE_STRING_HASH_MAP(int, CNameCount);

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FullPath
	// [機能]	絶対パスにする
	// [引数]	strPath	: パス
	// [戻値]	絶対パス
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString FullPath(const wxString& strPath)
	{
		wxFileName	name(strPath);
		name.MakeAbsolute();
		return name.GetFullPath();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	LoadOther
	// [機能]	TMDか取込みできる形式を読む。開いている文書は使わない
	// [引数]	strPath		: ファイルのパス
	//			data		: 読み込み先
	//			pProgress	: 進捗の通知先
	// [戻値]	読込の結果
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	EHsImportResult LoadOther(const wxString& strPath, CHsDataMF& data, IHsProgress* pProgress)
	{
		const wxString	strCfgDir	= wxFileName(wxStandardPaths::Get().GetExecutablePath()).GetPath();
		return HsImportFile(strPath.utf8_str(), data, pProgress, strCfgDir.utf8_str());
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	List
	// [機能]	先頭の数件を並べた文字列を作る
	// [引数]	astr	: 項目
	// [戻値]	1件1行の文字列。LIST_MAX 件を超える分は件数だけ
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString List(const wxArrayString& astr)
	{
		wxString	str;
		for (size_t i = 0; i < astr.size() && i < LIST_MAX; ++i)
		{
			str += "\n  " + astr[i];
		}
		if (astr.size() > LIST_MAX)
		{
			str += "\n  " + wxString::Format(U("ほか %d 件"), static_cast<int>(astr.size() - LIST_MAX));
		}
		return str;
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	一括処理の1ファイル
	//-----------------------------------------------------------------------------------------------------------------
	struct SBatchItem
	{
		wxString	strInput;	// 入力のパス
		wxString	strOutput;	// 出力のパス
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ConfirmOutputs
	// [機能]	置き換える出力と、同じ出力名になる入力があれば、始める前に1度だけ確認する
	// [引数]	pParent		: 確認の画面の親
	//			astrInput	: 入力のパス
	//			astrOutput	: 出力のパス(astrInput と同じ並び)
	// [戻値]	true:処理を始める、false:やめる
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool ConfirmOutputs(wxWindow* pParent, const wxArrayString& astrInput, const wxArrayString& astrOutput)
	{
		// 置き換えるファイルと、重なる出力名を集める-----------------------------------------------
		wxArrayString	astrExist, astrSame;
		CNameCount		count;
		for (size_t i = 0; i < astrOutput.size(); ++i)
		{
			const int	n	= ++count[astrOutput[i].Lower()];
			if (n == 2)
			{
				astrSame.Add(astrOutput[i]);
			}
			// 入力と同じ出力は書かない(そのファイルの失敗にする)
			else if (n == 1 && wxFileName::FileExists(astrOutput[i])
				&& !wxFileName(astrOutput[i]).SameAs(wxFileName(astrInput[i])))
			{
				astrExist.Add(astrOutput[i]);
			}
		}
		// 確認の文面-------------------------------------------------------------------------------
		wxString	str;
		if (!astrExist.empty())
		{
			str += wxString::Format(U("次の出力ファイルは既にあります。置き換えます (%d 件)"),
				static_cast<int>(astrExist.size())) + List(astrExist) + "\n\n";
		}
		if (!astrSame.empty())
		{
			str += wxString::Format(U("次の出力ファイル名は、複数の入力で同じです。後のファイルで置き換わります (%d 件)"),
				static_cast<int>(astrSame.size())) + List(astrSame) + "\n\n";
		}
		return str.empty() || HsUi().ConfirmNo(pParent, str + U("処理を始めますか。"));
	}
}

//---------------------------------------------------------------------------------------------------------------------
//	一括処理
//---------------------------------------------------------------------------------------------------------------------
namespace
{
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	一括処理の間に集めて、終わりに知らせる内容
	//-----------------------------------------------------------------------------------------------------------------
	struct SBatchNotes
	{
		wxArrayString	astrMissing;	// 無かったタグ
		wxArrayString	astrLossy;		// 出力で一部の文字が失われたファイル
		int				nExpand = 0;	// 引き伸ばしての保存 0:未確認 1:続ける 2:しない
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	AskExpand
	// [機能]	一括処理で、周波数ごとの表を引き伸ばして保存してよいか、最初の1回だけ聞く
	// [引数]	pParent	: 画面の親
	//			data	: 対象のデータ
	//			notes	: 答えを覚える先
	// [戻値]	true:続ける
	// [備考]	大きさは最初に引き伸ばすファイルのもの
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool AskExpand(wxWindow* pParent, const CHsDataMF& data, SBatchNotes& notes)
	{
		if (notes.nExpand == 0)
		{
			notes.nExpand = HsConfirmExpand(pParent, data.GetRawSize(), data.GetExpandedSize(), true) ? 1 : 2;
		}
		return notes.nExpand == 1;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	RunBatch
	// [機能]	入力を順に読み込み、fnSave で出力する。終わりに結果を知らせる
	// [引数]	pParent			: 画面の親
	//			pszTitle		: 進捗の画面の表題
	//			astrInput		: 入力のパス
	//			astrOutput		: 出力のパス(astrInput と同じ並び)
	//			fnSave			: 読み込んだデータを出力する関数。戻値は失敗の理由で、空は成功
	//			pszFileFormat	: 進捗に出すファイル名の書式。nullptr ならファイル名だけ
	// [戻値]	なし
	// [備考]	中止は progress で分かる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	template <class FN>
	void RunBatch(wxWindow* pParent, const char* pszTitle, const wxArrayString& astrInput, const wxArrayString& astrOutput,
		FN fnSave, const char* pszFileFormat = nullptr)
	{
		wxArrayString	astrFail, astrTruncated;
		SBatchNotes		notes;
		int				nDone		= 0;
		bool			bCanceled	= false;
		// ファイルを順に処理する-------------------------------------------------------------------
		{
			wxBusyCursor	cursor;
			CBatchProgress	progress(pParent, U(pszTitle), astrInput.size());
			for (size_t i = 0; i < astrInput.size(); ++i)
			{
				const wxString&	strInput	= astrInput[i];
				// 旧版は、一括変換だけ「を処理中」を付ける
				if (!progress.SetFile(i, pszFileFormat ? wxString::Format(U(pszFileFormat), strInput) : strInput))
				{
					break;
				}
				// 読み込み-------------------------------------------------------------------------
				if (wxFileName(astrOutput[i]).SameAs(wxFileName(strInput)))
				{
					astrFail.Add(strInput + " : " + U("入力と出力が同じファイルです。"));
					continue;
				}
				CHsDataMF				data;
				progress.SetStep(U("ファイル読み込み中"));
				const EHsImportResult	eLoad	= LoadOther(strInput, data, &progress);
				if (eLoad == EHsImportResult::Canceled || progress.IsCanceled())
				{
					break;
				}
				if (eLoad != EHsImportResult::Ok)
				{
					astrFail.Add(strInput + " : " + HsLoadErrorText(eLoad));
					continue;
				}
				// 出力と結果の記録-----------------------------------------------------------------
				const wxString	strError	= fnSave(data, strInput, astrOutput[i], progress, notes);
				if (progress.IsCanceled())
				{
					break;
				}
				if (!strError.empty())
				{
					astrFail.Add(strInput + " : " + strError);
					continue;
				}
				++nDone;
				if (data.IsTruncated())
				{
					astrTruncated.Add(strInput);
				}
			}
			bCanceled = progress.IsCanceled();
		}
		// 結果の通知-------------------------------------------------------------------------------
		wxString	str	= bCanceled ? U("処理を中止しました。") + "\n" : wxString();
		str += wxString::Format(U("%d 件中 %d 件を処理しました。"), static_cast<int>(astrInput.size()), nDone);
		if (!astrFail.empty())
		{
			str += "\n\n" + U("失敗したファイル:") + List(astrFail);
		}
		if (!notes.astrMissing.empty())
		{
			str += "\n\n" + U("無かったタグ (そのチャンネルは記録値が0のままです):") + List(notes.astrMissing);
		}
		if (!notes.astrLossy.empty())
		{
			str += "\n\n" + wxString::Format(U("一部の文字が失われたファイル (%d 件):"),
				static_cast<int>(notes.astrLossy.size())) + List(notes.astrLossy);
		}
		if (!astrTruncated.empty())
		{
			str += "\n\n" + U("途中で切れているファイル (読めた部分を処理しました):") + List(astrTruncated);
		}
		HsUi().Message(pParent, str, astrFail.empty() && !bCanceled ? wxICON_INFORMATION : wxICON_EXCLAMATION);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SaveOutput
	// [機能]	変換、部分抽出、抽出で共通の保存
	// [引数]	pParent		: 確認の画面の親
	//			data		: 保存するデータ
	//			strInput	: 入力のパス(記録用)
	//			strOutput	: 出力のパス
	//			option		: 保存の条件
	//			progress	: 進捗の画面
	//			notes		: 終わりに知らせる内容の追加先
	// [戻値]	失敗の理由。成功と中止は空
	// [備考]	文字が失われても途中で質問はせず、保存して notes に残す
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString SaveOutput(wxWindow* pParent, CHsDataMF& data, const wxString& strInput, const wxString& strOutput, const HsTmdSaveOption& option,
		CBatchProgress& progress, SBatchNotes& notes)
	{
		if (HsSaveWillExpand(data, option) && !AskExpand(pParent, data, notes))
		{
			return U("周波数ごとの表を引き伸ばさないため、保存していません。");
		}
		progress.SetStep(wxString::Format(U("%s へ保存中"), strOutput));
		const EHsSaveResult	e	= HsSaveTmd(data, strOutput.utf8_str(), option, &progress);
		if (e != EHsSaveResult::Ok)
		{
			return e == EHsSaveResult::Canceled ? wxString() : HsSaveErrorText(e);
		}
		CHsArray<HsTmdTextIssue>	aIssue;
		if (HsCheckTmdText(data, option.eMagic, aIssue) && aIssue.GetSize() > 0)
		{
			notes.astrLossy.Add(strInput);
		}
		return wxString();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SaveOption
	// [機能]	一括処理の保存の条件を作る
	// [引数]	nCompress	: 圧縮の方式(HS_TMD_COMPRESS_*)
	// [戻値]	保存の条件
	// [備考]	文字コードは、BLOSC2 が UTF-8、ほかは旧版で開ける Shift_JIS
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	HsTmdSaveOption SaveOption(int32_t nCompress)
	{
		HsTmdSaveOption	option;
		option.eMagic		= nCompress == HS_TMD_COMPRESS_BLOSC2 ? EHsTmdMagic::Mk3 : EHsTmdMagic::Mk1;
		option.nCompress	= nCompress;
		return option;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FullPaths
	// [機能]	全部のパスを絶対パスにする
	// [引数]	astr	: パス
	// [戻値]	絶対パス
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxArrayString FullPaths(const wxArrayString& astr)
	{
		wxArrayString	astrFull;
		for (const wxString& str : astr)
		{
			astrFull.Add(FullPath(str));
		}
		return astrFull;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OnBatchConvert
// [機能]	「一括変換」のイベント
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::OnBatchConvert()
{
	CommitEdits();
	CBusyFlag	busy(m_bBusy);
	// 条件の入力-----------------------------------------------------------------------------------
	CConvertDlg	dlg(this, m_settings.m_strLastLoad);
	if (HsUi().ShowModal(dlg) != wxID_OK)
	{
		return;
	}
	const wxArrayString	astrInput	= FullPaths(dlg.GetFilePanel().GetFiles());
	if (astrInput.empty())
	{
		return;
	}
	// 出力名と確認---------------------------------------------------------------------------------
	wxArrayString	astrOutput;
	for (const wxString& str : astrInput)
	{
		astrOutput.Add(ToWx(HsConvertOutputName(str.utf8_str())));
	}
	if (!ConfirmOutputs(this, astrInput, astrOutput))
	{
		return;
	}
	// 変換の実行-----------------------------------------------------------------------------------
	const int32_t	nCompress	= dlg.GetCompressType();
	RunBatch(this, "選択ファイルを変換中", astrInput, astrOutput,
		[this, nCompress](CHsDataMF& data, const wxString& strInput, const wxString& strOutput, CBatchProgress& progress,
			SBatchNotes& notes)
		{
			return SaveOutput(this, data, strInput, strOutput, SaveOption(nCompress), progress, notes);
		}, "%sを処理中");
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OnBatchCut
// [機能]	「一括データ部分抽出」のイベント。指定の範囲を切り出して保存する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::OnBatchCut()
{
	CommitEdits();
	CBusyFlag		busy(m_bBusy);
	// 条件の入力-----------------------------------------------------------------------------------
	const wxString	strSaveDir	= !m_settings.m_strPickupSave.empty() ? m_settings.m_strPickupSave
		: !m_settings.m_strLastSave.empty() ? m_settings.m_strLastSave
		: wxFileName(wxStandardPaths::Get().GetExecutablePath()).GetPath();		// 旧版の初期値
	CCutDlg			dlg(this, m_settings.m_strLastLoad, strSaveDir);
	if (HsUi().ShowModal(dlg) != wxID_OK)
	{
		return;
	}
	// 入力と保存先---------------------------------------------------------------------------------
	const wxString	strDir	= dlg.GetSaveDir();
	wxArrayString	astrInput;
	for (const wxString& str : FullPaths(dlg.GetFilePanel().GetFiles()))
	{
		if (wxFileName::FileExists(str))		// 旧版は、ないファイルを一覧から除く
		{
			astrInput.Add(str);
		}
	}
	if (strDir.empty())
	{
		HsUi().Message(this, U("保存先を指定してください。"), wxICON_EXCLAMATION);
		return;
	}
	m_settings.m_strPickupSave = strDir;
	m_settings.Save();
	if (astrInput.empty())
	{
		return;
	}
	// 出力名と確認---------------------------------------------------------------------------------
	const wxString	strFull	= FullPath(strDir);
	wxArrayString	astrOutput;
	for (const wxString& str : astrInput)
	{
		astrOutput.Add(ToWx(HsCutOutputName(strFull.utf8_str(), str.utf8_str())));
	}
	if (!ConfirmOutputs(this, astrInput, astrOutput))
	{
		return;
	}
	// 切り出しの実行-------------------------------------------------------------------------------
	const int32_t	nCompress	= dlg.GetCompressType();
	const int64_t	nFrom		= dlg.GetFrom();
	const int64_t	nTo			= dlg.GetTo();
	RunBatch(this, "一括データ抽出中", astrInput, astrOutput,
		[this, nCompress, nFrom, nTo](CHsDataMF& data, const wxString& strInput, const wxString& strOutput, CBatchProgress& progress,
			SBatchNotes& notes)
		{
			HsTmdSaveOption	option	= SaveOption(nCompress);
			if (!HsCutRange(data, nFrom, nTo, option.nStart, option.nEnd))
			{
				return U("保存範囲にデータがありません。");
			}
			return SaveOutput(this, data, strInput, strOutput, option, progress, notes);
		});
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OnBatchPickup
// [機能]	「一括データ抽出」のイベント。指定のチャンネルを抽出して保存する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::OnBatchPickup()
{
	CommitEdits();
	CBusyFlag		busy(m_bBusy);
	// 条件の入力-----------------------------------------------------------------------------------
	const wxString	strSaveDir	= !m_settings.m_strPickupSave.empty() ? m_settings.m_strPickupSave
		: !m_settings.m_strLastSave.empty() ? m_settings.m_strLastSave
		: wxFileName(wxStandardPaths::Get().GetExecutablePath()).GetPath();		// 旧版の初期値
	CPickupDlg		dlg(this, m_doc.GetData(), m_aPickupCh, m_settings.m_strLastLoad, strSaveDir);
	if (HsUi().ShowModal(dlg) != wxID_OK)
	{
		return;
	}
	m_aPickupCh = dlg.GetChannels();
	const wxString		strDir		= dlg.GetSaveDir();
	const wxArrayString	astrInput	= FullPaths(dlg.GetFilePanel().GetFiles());
	// 条件のチェック-------------------------------------------------------------------------------
	if (strDir.empty())
	{
		HsUi().Message(this, U("保存先を指定してください。"), wxICON_EXCLAMATION);
		return;
	}
	m_settings.m_strPickupSave = strDir;
	m_settings.Save();
	if (astrInput.empty())
	{
		return;
	}
	if (m_aPickupCh.GetSize() == 0)		// 旧版は、何も表示せずに全ファイルを飛ばす
	{
		HsUi().Message(this, U("抽出するチャンネルがありません。"), wxICON_EXCLAMATION);
		return;
	}
	// 出力名と確認---------------------------------------------------------------------------------
	const wxString	strFull	= FullPath(strDir);
	wxArrayString	astrOutput;
	for (const wxString& str : astrInput)
	{
		astrOutput.Add(ToWx(HsPickupOutputName(strFull.utf8_str(), str.utf8_str())));
	}
	if (!ConfirmOutputs(this, astrInput, astrOutput))
	{
		return;
	}
	// 抽出の実行-----------------------------------------------------------------------------------
	const int32_t				nCompress	= dlg.GetCompressType();
	const CHsScaleDataArray&	aCh			= m_aPickupCh;
	RunBatch(this, "一括データ抽出中", astrInput, astrOutput,
		[this, nCompress, &aCh](CHsDataMF& data, const wxString& strInput, const wxString& strOutput, CBatchProgress& progress,
			SBatchNotes& notes)
		{
			CHsDataMF		dst;
			CHsStringArray	aMissing;
			// 周波数ごとの表のまま抽出できない設定なら、引き伸ばす
			if (HsPickupWillExpand(data, aCh) && !AskExpand(this, data, notes))
			{
				return wxString(U("周波数ごとの表を引き伸ばさないため、抽出していません。"));
			}
			progress.SetStep(U("データ抽出中"));
			switch (HsPickupData(data, aCh, dst, aMissing, &progress))
			{
			case EHsPickupResult::Ok:			break;
			case EHsPickupResult::NoData:		return U("抽出するデータがありません。");
			case EHsPickupResult::BadConfig:	return U("抽出の設定が正しくありません(接点の本数など)。");
			case EHsPickupResult::NoMemory:		return U("メモリが足りません。");
			default:							return wxString();
			}
			// 保存に成功したら、無かったタグを記録する
			const wxString	strError	= SaveOutput(this, dst, strInput, strOutput, SaveOption(nCompress), progress, notes);
			if (strError.empty() && aMissing.GetSize() > 0)
			{
				wxString	strTags;
				for (int64_t i = 0; i < aMissing.GetSize(); ++i)
				{
					strTags += (i > 0 ? ", " : "") + ToWx(aMissing[i]);
				}
				notes.astrMissing.Add(strInput + " : " + strTags);
			}
			return strError;
		});
}

//---------------------------------------------------------------------------------------------------------------------
//	ファイルの追加
//---------------------------------------------------------------------------------------------------------------------
namespace
{
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MismatchText
	// [機能]	追加できない理由の文面を作る。旧版と同じ内容
	// [引数]	data	: 今のデータ
	//			add		: 追加するデータ
	//			check	: 比べた結果。nChannel が負なら全体の条件の違い
	// [戻値]	文面
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString MismatchText(const CHsDataMF& data, const CHsDataMF& add, const HsAppendCheck& check)
	{
		wxString	str	= U("ファイルの条件が異なるので追加できません") + "\n";
		// チャンネル数、サンプリングなどの違い-----------------------------------------------------
		if (check.nChannel < 0)
		{
			str += wxString::Format("Channels=%d %d\n", data.GetChannels(), add.GetChannels());
			str += wxString::Format("StepSize=%u %u\n", data.GetStepSize(), add.GetStepSize());
			str += wxString::Format("SmpRateType=%d %d\n", data.GetRateType(), add.GetRateType());
			str += wxString::Format("SmpRate=%g %g\n", data.GetRate(), add.GetRate());
			return str;
		}
		// チャンネルの条件の違い-------------------------------------------------------------------
		const CHsScaleData&	a	= data.GetChannel(check.nChannel);
		const CHsScaleData&	b	= add.GetChannel(check.nChannel);
		const auto			Pair	= [&str](const char* pszName, double x, double y)
		{
			str += wxString::Format("%s= %g %g\n", pszName, x, y);
		};
		str += wxString::Format("CH=%d\n", check.nChannel + 1);
		str += wxString::Format("GetDataType= %d %d\n", a.GetDataType(), b.GetDataType());
		str += "GetUnit= [" + ToWx(a.GetUnit()) + "] [" + ToWx(b.GetUnit()) + "]\n";
		str += "GetTagName= [" + ToWx(a.GetTagName()) + "] [" + ToWx(b.GetTagName()) + "]\n";
		Pair("GetSlope", a.GetSlope(), b.GetSlope());
		Pair("GetOffset", a.GetOffset(), b.GetOffset());
		Pair("GetMin", a.GetMin(), b.GetMin());
		Pair("GetMax", a.GetMax(), b.GetMax());
		Pair("GetZero", a.GetZero(), b.GetZero());
		Pair("GetFull", a.GetFull(), b.GetFull());
		Pair("A", check.adA[0], check.adA[1]);
		Pair("B", check.adB[0], check.adB[1]);
		str += wxString::Format(U("A比= %g\n"), check.adA[0] / check.adA[1]);
		str += wxString::Format(U("B比= %g\n"), check.adB[0] / check.adB[1]);
		return str;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OnAppendFile
// [機能]	「ファイルの追加」のイベント。選んだファイルのデータを末尾に足す
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::OnAppendFile()
{
	CommitEdits();
	CBusyFlag		busy(m_bBusy);
	// ファイルの選択と読込-------------------------------------------------------------------------
	const wxString	strChosen	= HsUi().AskFile(this, U("追加するデータを開く"), HsDataFileFilter(), m_settings.m_strLastLoad,
		wxString(), false);
	if (strChosen.empty())
	{
		return;
	}
	const wxString	strPath	= FullPath(strChosen);
	CHsDataMF		add;
	EHsImportResult	eLoad;
	{
		wxBusyCursor	cursor;
		CProgressBox	progress(this, U("ファイルの追加"), U("ファイル読み込み中"), &CUiHost::OnLoadProgress);
		eLoad = LoadOther(strPath, add, &progress);
	}
	if (eLoad != EHsImportResult::Ok)		// 旧版は、中止も読込の失敗として知らせる
	{
		HsUi().Message(this, HsLoadErrorText(eLoad) + "\n" + strPath, wxICON_EXCLAMATION);
		return;
	}
	// 条件のチェック-------------------------------------------------------------------------------
	const CHsDataMF&	data	= m_doc.GetData();
	const HsAppendCheck	check	= CHsDataEdit::CheckAppend(data, add);
	if (check.nDiff != 0)
	{
		HsUi().Message(this, MismatchText(data, add, check), wxICON_EXCLAMATION);
		return;
	}
	if (add.IsTruncated())
	{
		HsUi().Message(this, wxString::Format(U("途中で切れているため、読めた %lld ステップだけを追加します。"),
			static_cast<long long>(add.GetAbsSteps())), wxICON_INFORMATION);
	}
	// 間のブランクと、追加の確認-------------------------------------------------------------------
	int64_t	nGap	= CHsDataEdit::CalcAppendGap(data, add);
	if (nGap > 0 && !HsUi().ConfirmNo(this, wxString::Format(
		U("現在のファイルに\n%lldステップのブランクステップを追加します\nよろしいですか？"), static_cast<long long>(nGap))))
	{
		nGap = 0;
	}
	if (!HsUi().ConfirmNo(this, wxString::Format(U("現在のファイルに\n[%s]\nを追加します\nよろしいですか？"), strPath))
		|| !ConfirmAppendExpand(add))
	{
		return;
	}
	// 追加-----------------------------------------------------------------------------------------
	EHsEditResult	eResult;
	{
		wxBusyCursor	cursor;
		CProgressBox	progress(this, U("ファイルの追加"), U("データ追加中"), &CUiHost::OnEditProgress);
		progress.ApproveExpand();		// ConfirmAppendExpand で確認した
		eResult = m_doc.Append(add, nGap, &progress);
	}
	ReportEditError(eResult);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OnAppendFiles
// [機能]	「一括ファイルの追加」のイベント。複数のファイルを順に末尾に足す
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::OnAppendFiles()
{
	CommitEdits();
	CBusyFlag		busy(m_bBusy);
	// ファイルの選択-------------------------------------------------------------------------------
	CAppendFilesDlg	dlg(this, m_settings.m_strLastLoad);
	if (HsUi().ShowModal(dlg) != wxID_OK)
	{
		return;
	}
	const wxArrayString	astrInput	= FullPaths(dlg.GetFilePanel().GetFiles());
	if (astrInput.empty())
	{
		return;
	}
	const bool	bFill	= dlg.IsFillGap();
	wxString	strResult;
	int			nAdded	= 0;
	// 順に追加する---------------------------------------------------------------------------------
	{
		wxBusyCursor	cursor;
		CBatchProgress	progress(this, U("一括ファイルの追加"), astrInput.size());
		// 引き伸ばしの確認は1回だけ
		bool	bAsked	= false;
		// 旧版と同じく、失敗したらそこで止め、追加した分は残す
		for (size_t i = 0; i < astrInput.size(); ++i)
		{
			bool	bOk	= progress.SetFile(i, astrInput[i]);
			CHsDataMF	add;
			progress.SetStep(U("ファイル読み込み中"));
			bOk = bOk && LoadOther(astrInput[i], add, &progress) == EHsImportResult::Ok;
			if (bOk && !bAsked && CHsDataEdit::WillExpandAppend(m_doc.GetData(), add))
			{
				if (!ConfirmAppendExpand(add))
				{
					break;
				}
				bAsked = true;
			}
			if (bOk)
			{
				const int64_t	nGap	= bFill ? CHsDataEdit::CalcAppendGap(m_doc.GetData(), add) : 0;
				progress.SetStep(U("データ追加中"));
				bOk = m_doc.Append(add, nGap, &progress, false) == EHsEditResult::Ok;
			}
			strResult += astrInput[i] + (bOk ? " OK\n" : " Fail\n");
			if (!bOk)
			{
				break;
			}
			++nAdded;
		}
	}
	// 結果の通知-----------------------------------------------------------------------------------
	if (nAdded > 0)
	{
		m_doc.NotifyEdited();
	}
	HsUi().Message(this, strResult, wxICON_EXCLAMATION);
}

//---------------------------------------------------------------------------------------------------------------------
//	時刻を合わせた追加
//---------------------------------------------------------------------------------------------------------------------
namespace
{
	//	空きを含めた大きさがこれを超え、実際の値の何倍にもなるときは、始める前に聞く
	constexpr int64_t	MERGE_CONFIRM_BYTES	= int64_t(1) << 30;
	constexpr int64_t	MERGE_CONFIRM_RATIO	= 2;

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TagList
	// [機能]	TAG を「, 」で並べる
	// [引数]	aTag	: TAG
	// [戻値]	並べた文字列。LIST_MAX 件を超える分は件数だけ
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString TagList(const CHsStringArray& aTag)
	{
		wxArrayString	astr;
		for (int64_t i = 0; i < aTag.GetSize(); ++i)
		{
			astr.Add(ToWx(aTag[i]));
		}
		return List(astr);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OnAppendByTime
// [機能]	「時刻を合わせて一括追加」のイベント。選んだファイルを、開始日時を合わせて1つにまとめる
// [引数]	なし
// [戻値]	なし
// [備考]	中止、失敗、メモリ不足では、開いているデータを変えない。加えられないファイルは飛ばして知らせる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::OnAppendByTime()
{
	CommitEdits();
	CBusyFlag		busy(m_bBusy);
	// ファイルの選択-------------------------------------------------------------------------------
	CAppendFilesDlg	dlg(this, m_settings.m_strLastLoad, true);
	if (HsUi().ShowModal(dlg) != wxID_OK)
	{
		return;
	}
	const wxArrayString	astrInput	= FullPaths(dlg.GetFilePanel().GetFiles());
	if (astrInput.empty())
	{
		return;
	}
	const wxString	strTitle	= U("時刻を合わせて一括追加");
	const bool		bData		= m_doc.HasData();
	CHsArray<CHsDataMF>	aFile;		// 読んだデータ。まとめ終わるまで保つ
	CHsTimeMerge		merge;
	wxArrayString		astrFail, astrTruncated;
	int					nAdded		= 0;
	if (!aFile.SetSize(static_cast<int64_t>(astrInput.size())))
	{
		HsUi().Message(this, U("メモリが足りません。"), wxICON_EXCLAMATION);
		return;
	}
	if (bData)
	{
		CHsString			strTag;
		const EHsMergeCheck	eCheck	= merge.Add(m_doc.GetData(), &strTag);
		if (eCheck != EHsMergeCheck::Ok)
		{
			HsUi().Message(this, U("開いているデータには追加できません。") + "\n" + HsMergeCheckText(eCheck, strTag),
				wxICON_EXCLAMATION);
			return;
		}
	}
	// 読み込み-------------------------------------------------------------------------------------
	{
		wxBusyCursor	cursor;
		CBatchProgress	progress(this, strTitle, astrInput.size());
		for (size_t i = 0; i < astrInput.size(); ++i)
		{
			const wxString&	strInput	= astrInput[i];
			CHsDataMF&		add			= aFile[static_cast<int64_t>(i)];
			EHsImportResult	eLoad		= EHsImportResult::Canceled;
			if (progress.SetFile(i, strInput))
			{
				progress.SetStep(U("ファイル読み込み中"));
				eLoad = LoadOther(strInput, add, &progress);
			}
			if (eLoad == EHsImportResult::Canceled || progress.IsCanceled())
			{
				HsUi().Message(this, U("処理を中止しました。データは変えていません。"), wxICON_EXCLAMATION);
				return;
			}
			if (eLoad != EHsImportResult::Ok)
			{
				astrFail.Add(strInput + " : " + HsLoadErrorText(eLoad));
				continue;
			}
			CHsString			strTag;
			const EHsMergeCheck	eCheck	= merge.Add(add, &strTag);
			if (eCheck != EHsMergeCheck::Ok)
			{
				astrFail.Add(strInput + " : " + HsMergeCheckText(eCheck, strTag));
				add = CHsDataMF();
				continue;
			}
			++nAdded;
			if (add.IsTruncated())
			{
				astrTruncated.Add(strInput);
			}
		}
	}
	const wxString	strFail	= astrFail.empty() ? wxString() : "\n\n" + U("加えなかったファイル:") + List(astrFail);
	if (nAdded == 0)
	{
		HsUi().Message(this, U("加えられるファイルがありません。") + strFail, wxICON_EXCLAMATION);
		return;
	}
	// 大きさの確認---------------------------------------------------------------------------------
	HsTimeMergeSize		size;
	HsTimeMergeResult	result;
	CHsDataMF			work;
	EHsEditResult		eResult	= merge.Prepare(size);
	if (eResult == EHsEditResult::Ok && size.nDense > MERGE_CONFIRM_BYTES
		&& size.nDense / MERGE_CONFIRM_RATIO > size.nHeld)
	{
		constexpr double	MB	= 1024.0 * 1024.0;
		if (!HsUi().ConfirmNo(this, U("ファイルの間の空きが長いため、データが非常に大きくなります。") + "\n"
			+ wxString::Format(U("時間の長さ: %.1f 日"), size.dSec / 86400.0) + "\n"
			+ wxString::Format(U("データの大きさ: %.1f MB (空きを含めると %.1f MB)"), static_cast<double>(size.nHeld) / MB,
				static_cast<double>(size.nDense) / MB) + "\n" + U("続けますか？")))
		{
			return;
		}
	}
	// まとめる-------------------------------------------------------------------------------------
	if (eResult == EHsEditResult::Ok)
	{
		wxBusyCursor	cursor;
		CBatchProgress	progress(this, strTitle, 1);
		if (progress.SetFile(0, U("データをまとめています")))
		{
			progress.SetStep(U("データ追加中"));
			eResult = merge.Build(work, result, &progress);
		}
		else
		{
			eResult = EHsEditResult::Canceled;
		}
	}
	if (eResult == EHsEditResult::Canceled)
	{
		HsUi().Message(this, U("処理を中止しました。データは変えていません。"), wxICON_EXCLAMATION);
		return;
	}
	if (eResult != EHsEditResult::Ok)
	{
		ReportEditError(eResult);
		return;
	}
	// 取り込み-------------------------------------------------------------------------------------
	aFile.RemoveAll();		// 読んだデータは、もう要らない
	m_doc.AssignMerged(work, result);
	if (!bData)
	{
		m_pInfo->SelectPage(INFO_FILE);
		ShowDataSize();
		if (m_doc.Anal().bFilterLoad)
		{
			RunFilterList();
		}
		if (m_doc.Anal().bRecalcLoad)
		{
			RunFormula();
		}
		ReloadExtGraphs();
	}
	// 結果の通知-----------------------------------------------------------------------------------
	wxString	str	= wxString::Format(U("%d 件中 %d 件を追加しました。"), static_cast<int>(astrInput.size()), nAdded)
		+ strFail;
	if (result.nOverlap > 0)
	{
		str += "\n\n" + wxString::Format(U("同じ TAG で重なった点が %lld 点あります。先のデータの値を残しました。"),
			static_cast<long long>(result.nOverlap));
	}
	if (result.dMaxShift > 1.0e-7)
	{
		str += "\n\n" + wxString::Format(U("点の位置を合わせるため、最大 %g 秒ずらしました。"), result.dMaxShift);
	}
	if (!result.aRealTag.IsEmpty())
	{
		str += "\n\n" + U("欠測を表すため、整数から実数にしたチャンネル:") + TagList(result.aRealTag);
	}
	if (!result.aZeroTag.IsEmpty())
	{
		str += "\n\n" + U("欠測を表せないため、空きを 0 にしたチャンネル:") + TagList(result.aZeroTag);
	}
	if (!astrTruncated.empty())
	{
		str += "\n\n" + U("途中で切れているファイル (読めた部分を追加しました):") + List(astrTruncated);
	}
	HsUi().Message(this, str, astrFail.empty() ? wxICON_INFORMATION : wxICON_EXCLAMATION);
}
