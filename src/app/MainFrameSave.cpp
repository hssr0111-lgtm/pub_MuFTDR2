//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	MainFrameSave.cpp
//	目的		:	メインウィンドウの保存、変更の確認、情報ページの編集の操作
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "MainFrame.h"

#include <algorithm>

#include <wx/filename.h>
#include <wx/textentry.h>

#include "DataFileText.h"
#include "Dialogs.h"
#include "Progress.h"
#include "UiHost.h"
#include "WxText.h"
#include "lib/HsMeas/HsSaveText.h"
#include "lib/HsMeas/HsTmdText.h"

namespace
{
	constexpr char	TMD_FILTER[]	= "非圧縮ファイル(*.tmd)|*.tmd|圧縮ファイル(*.tmd)|*.tmd|"	// 保存の形式の選択のフィルター。TMD_FORMATS の順
									  "非圧縮ファイル UTF-8(*.tmd)|*.tmd|圧縮ファイル UTF-8(*.tmd)|*.tmd|"
									  "高速圧縮ファイル BLOSC2、旧版では開けません(*.tmd)|*.tmd|"
									  "高速圧縮ファイル BLOSC2 UTF-8、旧版では開けません(*.tmd)|*.tmd";
	constexpr char	TEXT_FILTER[]	= "Text Files(*.txt)|*.txt|All Files(*.*)|*.*";	// テキスト保存の選択のフィルター
	constexpr int	LIST_MAX		= 10;		// 確認の画面に並べる項目の数

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	TMD_FILTER の形式。番号は設定ファイルに残るので、順を変えずに後ろに足す
	//-----------------------------------------------------------------------------------------------------------------
	struct TmdFormat
	{
		EHsTmdMagic	eMagic;		// 文字列の文字コード
		int32_t		nCompress;	// 圧縮の方式(HS_TMD_COMPRESS_*)
	};
	constexpr TmdFormat	TMD_FORMATS[]	=
	{
		{ EHsTmdMagic::Mk1,	HS_TMD_COMPRESS_NONE },
		{ EHsTmdMagic::Mk1,	HS_TMD_COMPRESS_NIFSQ8 },
		{ EHsTmdMagic::Mk2,	HS_TMD_COMPRESS_NONE },
		{ EHsTmdMagic::Mk2,	HS_TMD_COMPRESS_NIFSQ8 },
		{ EHsTmdMagic::Mk1,	HS_TMD_COMPRESS_BLOSC2 },
		{ EHsTmdMagic::Mk2,	HS_TMD_COMPRESS_BLOSC2 },
	};
	constexpr int		TMD_FILTERS		= static_cast<int>(std::size(TMD_FORMATS));		// TMD_FILTER の形式の数

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FindTmdFormat
	// [機能]	文字コードと圧縮の方式から、TMD_FILTER の形式の番号を求める
	// [引数]	eMagic		: 文字列の文字コード
	//			nCompress	: 圧縮の方式(HS_TMD_COMPRESS_*)
	// [戻値]	形式の番号(0から)。なければ 0
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int FindTmdFormat(EHsTmdMagic eMagic, int32_t nCompress)
	{
		for (int i = 0; i < TMD_FILTERS; ++i)
		{
			if (TMD_FORMATS[i].eMagic == eMagic && TMD_FORMATS[i].nCompress == nCompress)
			{
				return i;
			}
		}
		return 0;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CompressName
	// [機能]	保存中の画面に出す、圧縮の方式の名前を返す
	// [引数]	nCompress	: 圧縮の方式(HS_TMD_COMPRESS_*)
	// [戻値]	名前(UTF-8)
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	const char* CompressName(int32_t nCompress)
	{
		switch (nCompress)
		{
		case HS_TMD_COMPRESS_NONE:		return "非圧縮";
		case HS_TMD_COMPRESS_BLOSC2:	return "BLOSC2圧縮";
		default:						return "NIFSQ8圧縮";
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	IsSameFile
	// [機能]	2つのパスが同じファイルか調べる
	// [引数]	strPath		: パス
	//			strOther	: 比べるパス
	// [戻値]	true:同じ、false:違うか、どちらかが空
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool IsSameFile(const wxString& strPath, const wxString& strOther)
	{
		if (strPath.empty() || strOther.empty())
		{
			return false;
		}
		return wxFileName(strPath).SameAs(wxFileName(strOther));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ChannelName
	// [機能]	「CH番号 データ名称」の文字列を作る
	// [引数]	data	: データ
	//			nCh		: チャンネル番号(0から)
	// [戻値]	表示する文字列
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString ChannelName(const CHsDataMF& data, int nCh)
	{
		return wxString::Format("CH%d ", nCh + 1) + ToWx(data.GetChannel(nCh).GetDataName());
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TextIssueName
	// [機能]	文字が失われる項目の名前を作る
	// [引数]	data	: データ
	//			issue	: 対象の項目
	// [戻値]	項目の名前
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString TextIssueName(const CHsDataMF& data, const HsTmdTextIssue& issue)
	{
		switch (issue.eItem)
		{
		case EHsTmdTextItem::StartTime:			return U("計測開始日時");
		case EHsTmdTextItem::MeasDeviceName:	return U("計測装置名");
		case EHsTmdTextItem::Comment:			return U("コメント") + wxString::Format("%d", issue.nIndex + 1);
		case EHsTmdTextItem::DeviceName:		return ChannelName(data, issue.nIndex) + U(" の計測装置");
		case EHsTmdTextItem::TagName:			return ChannelName(data, issue.nIndex) + U(" のデータタグ");
		case EHsTmdTextItem::DataName:			return ChannelName(data, issue.nIndex) + U(" のデータ名称");
		case EHsTmdTextItem::Unit:				return ChannelName(data, issue.nIndex) + U(" の単位");
		default:								return ChannelName(data, issue.nIndex) + U(" の計測単位");
		}
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::CommitEdits
// [機能]	入力中のセルと欄を確定する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::CommitEdits()
{
	m_pInfo->CommitPending();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::ConfirmSaveChanges
// [機能]	変更があれば、保存するかを聞く
// [引数]	なし
// [戻値]	true:続ける(変更なし、保存した、保存しない)、false:元の操作をやめる
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CMainFrame::ConfirmSaveChanges()
{
	CommitEdits();
	if (!m_doc.IsModified())
	{
		return true;
	}
	CBusyFlag		busy(m_bBusy);		// 確認の間に別の操作を始めない
	const wxString	strPath	= ToWx(m_doc.GetPath());
	const int		nAnswer	= HsUi().AskSave(this, (strPath.empty() ? U("無題") : strPath)
		+ U(" への変更内容を保存しますか?"));
	return nAnswer == wxNO || (nAnswer == wxYES && Save());
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::Save
// [機能]	上書き保存する。パスがないか拡張子が tmd でなければ、名前を付けて保存にする
// [引数]	なし
// [戻値]	true:成功、false:取消か失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CMainFrame::Save()
{
	if (!m_doc.HasData() || HsIsCopying())
	{
		return false;
	}
	CommitEdits();
	const wxString	strPath	= ToWx(m_doc.GetPath());
	if (strPath.empty() || !wxFileName(strPath).GetExt().IsSameAs("tmd", false))
	{
		m_settings.m_nSaveFilter = 2;		// 旧版は、圧縮を選んだ状態にする
		return SaveAs();
	}
	const CHsDataMF&	data	= m_doc.GetData();
	return SaveTmd(strPath, data.GetMagicType(), data.GetCompressType());
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::AskTmdPath
// [機能]	TMDの保存先と形式を聞く
// [引数]	pszTitle	: 選択の画面の表題
//			nFilter		: 選んだ形式(0から)の格納先
// [戻値]	パス。取消は空
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxString CMainFrame::AskTmdPath(const char* pszTitle, int& nFilter)
{
	// 初期値と選択の画面---------------------------------------------------------------------------
	wxFileName	name(ToWx(m_doc.GetPath()));
	name.SetExt("tmd");
	const wxString	strDir	= m_settings.m_strLastSave.empty() ? DataDir() : m_settings.m_strLastSave;
	nFilter = std::clamp(m_settings.m_nSaveFilter - 1, 0, TMD_FILTERS - 1);
	wxString	strPath	= HsUi().AskSaveFile(this, U(pszTitle), U(TMD_FILTER), strDir, name.GetFullName(), nFilter);
	nFilter = std::clamp(nFilter, 0, TMD_FILTERS - 1);
	// 拡張子の補完---------------------------------------------------------------------------------
	if (!strPath.empty() && !wxFileName(strPath).HasExt())
	{
		strPath += ".tmd";
		// 選択の画面の上書き確認は、拡張子を足す前の名前に対するもの
		if (wxFileName::FileExists(strPath)
			&& !HsUi().ConfirmNo(this, strPath + "\n" + U("は既にあります。上書きしますか。")))
		{
			return wxString();
		}
	}
	return strPath;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::SaveAs
// [機能]	名前を付けて保存する
// [引数]	なし
// [戻値]	true:成功、false:取消か失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CMainFrame::SaveAs()
{
	if (!m_doc.HasData() || HsIsCopying())
	{
		return false;
	}
	CommitEdits();
	CBusyFlag		busy(m_bBusy);
	int				nFilter	= 0;
	const wxString	strPath	= AskTmdPath("バイナリファイルで保存", nFilter);
	if (strPath.empty())
	{
		return false;
	}
	return SaveTmd(strPath, TMD_FORMATS[nFilter].eMagic, TMD_FORMATS[nFilter].nCompress);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::ConfirmLoss
// [機能]	元のファイルを置き換えて情報が失われる場合に、続けるか聞く
// [引数]	strPath	: 保存先
//			option	: 保存の条件
// [戻値]	true:保存する、false:やめる
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CMainFrame::ConfirmLoss(const wxString& strPath, const HsTmdSaveOption& option)
{
	const CHsDataMF&	data	= m_doc.GetData();
	if (!IsSameFile(strPath, ToWx(m_doc.GetPath())) || !HsSaveLosesData(data, option))
	{
		return true;
	}
	// 失われる内容の文面(読めなかった部分、範囲外、間引き)-----------------------------------------
	wxString	str	= U("元のファイルを置き換えると、次のデータが失われます。") + "\n";
	const long long	nSteps	= data.GetAbsSteps();
	const long long	nStart	= std::max<int64_t>(option.nStart, 0);
	const long long	nEnd	= option.nEnd <= 0 || option.nEnd > nSteps ? nSteps : option.nEnd;
	if (data.IsTruncated())
	{
		str += "\n" + U("・途中で切れているファイルの、読めなかった部分");
	}
	if (nStart > 0 || nEnd < nSteps)
	{
		str += "\n" + wxString::Format(U("・範囲外のデータ (保存するのはデータ№ %lld ～ %lld、全 %lld ステップ)"),
			nStart, nEnd - 1, nSteps);
	}
	if (option.nStep > 1)
	{
		str += "\n" + wxString::Format(U("・間引かれるデータ (%lld ステップごとに保存)"),
			static_cast<long long>(option.nStep));
	}
	// 保存しないチャンネル-------------------------------------------------------------------------
	wxString	strChannels;
	int			nLost	= 0;
	for (int i = 0; i < data.GetChannels(); ++i)
	{
		if (!data.GetChannel(i).IsSave() && ++nLost <= LIST_MAX)
		{
			strChannels += "\n    " + ChannelName(data, i);
		}
	}
	if (nLost > 0)
	{
		str += "\n" + wxString::Format(U("・保存しないチャンネル (%d 個)"), nLost) + strChannels;
		if (nLost > LIST_MAX)
		{
			str += "\n    ...";
		}
	}
	return HsUi().ConfirmNo(this, str + "\n\n" + strPath + "\n" + U("このまま保存しますか。"));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::ConfirmTmdText
// [機能]	欄に入らない文字があれば、続けるか聞く
// [引数]	eMagic	: 保存の形式
// [戻値]	true:保存する、false:やめる
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CMainFrame::ConfirmTmdText(EHsTmdMagic eMagic)
{
	// 文字のチェック-------------------------------------------------------------------------------
	const CHsDataMF&			data	= m_doc.GetData();
	CHsArray<HsTmdTextIssue>	aIssue;
	if (!HsCheckTmdText(data, eMagic, aIssue))
	{
		return true;		// 失敗の理由は保存で知らせる
	}
	if (aIssue.GetSize() == 0)
	{
		return true;
	}
	// 失われる項目の一覧と確認---------------------------------------------------------------------
	wxString	str	= U("次の項目は、一部の文字が失われます。") + "\n";
	for (int64_t i = 0; i < aIssue.GetSize() && i < LIST_MAX; ++i)
	{
		const HsTmdTextIssue&	issue	= aIssue[i];
		str += "\n" + TextIssueName(data, issue) + ":";
		if (issue.nFlags & HS_FIELD_UNREPRESENTABLE)
		{
			str += U(" Shift_JISで表せない文字 ('?' になります)");
		}
		if (issue.nFlags & HS_FIELD_TOO_LONG)
		{
			str += U(" 長すぎる文字列 (後ろを捨てます)");
		}
	}
	if (aIssue.GetSize() > LIST_MAX)
	{
		str += "\n" + wxString::Format(U("ほか %lld 件"), static_cast<long long>(aIssue.GetSize() - LIST_MAX));
	}
	return HsUi().ConfirmNo(this, str + "\n\n" + U("このまま保存しますか。"));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::ReportSaveError
// [機能]	保存の失敗か中止を知らせる
// [引数]	eResult	: 保存の結果
//			strPath	: 保存先
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::ReportSaveError(EHsSaveResult eResult, const wxString& strPath)
{
	if (eResult == EHsSaveResult::Canceled)
	{
		HsUi().Message(this, U("保存を中止しました。"), wxICON_INFORMATION);
		return;
	}
	HsUi().Message(this, HsSaveErrorText(eResult) + "\n" + strPath, wxICON_EXCLAMATION);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::WriteTmd
// [機能]	待ちカーソルと進捗の画面を出して、TMD形式で書き込む
// [引数]	strFull	: 保存先の絶対パス
//			option	: 保存の条件
// [戻値]	true:成功、false:失敗か中止(理由は表示する)
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CMainFrame::WriteTmd(const wxString& strFull, const HsTmdSaveOption& option)
{
	EHsSaveResult	eResult;
	{
		wxBusyCursor	cursor;
		CProgressBox	progress(this, U("バイナリファイル(") + U(CompressName(option.nCompress)) + U(")で保存"),
			strFull + U(" へ保存中"), &CUiHost::OnSaveProgress);
		eResult = m_doc.SaveTmd(strFull.utf8_str(), option, &progress);
	}
	if (eResult != EHsSaveResult::Ok)
	{
		ReportSaveError(eResult, strFull);
		return false;
	}
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::ConfirmSaveExpand
// [機能]	保存で周波数ごとの表を引き伸ばすときに、続けるか聞く
// [引数]	option	: 保存の条件
// [戻値]	true:保存する、false:やめる
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CMainFrame::ConfirmSaveExpand(const HsTmdSaveOption& option)
{
	const CHsDataMF&	data	= m_doc.GetData();
	return !HsSaveWillExpand(data, option) || HsConfirmExpand(this, data.GetRawSize(), data.GetExpandedSize(), true);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::ConfirmEditExpand
// [機能]	周波数ごとの表を引き伸ばす編集の前に、続けるか聞く
// [引数]	pAdd	: 加えるデータ。なければ nullptr
// [戻値]	true:続ける(引き伸ばすものがないときも)、false:やめる
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CMainFrame::ConfirmEditExpand(const CHsDataMF* pAdd)
{
	const CHsDataMF&	data	= m_doc.GetData();
	if (!data.IsGrouped() && !(pAdd && pAdd->IsGrouped()))
	{
		return true;
	}
	const int64_t	nNow		= data.GetRawSize() + (pAdd ? pAdd->GetRawSize() : 0);
	const int64_t	nExpanded	= data.GetExpandedSize() + (pAdd ? pAdd->GetExpandedSize() : 0);
	return HsConfirmExpand(this, nNow, nExpanded, false);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::SaveTmd
// [機能]	TMD形式で保存し、パス、タイトル、履歴を更新する
// [引数]	strPath		: 保存先
//			eMagic		: 保存の形式
//			nCompress	: 圧縮の方式(HS_TMD_COMPRESS_*)
// [戻値]	true:成功、false:取消か失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CMainFrame::SaveTmd(const wxString& strPath, EHsTmdMagic eMagic, int32_t nCompress)
{
	CBusyFlag		busy(m_bBusy);
	wxFileName	name(strPath);
	name.MakeAbsolute();
	const wxString	strFull	= name.GetFullPath();

	// 保存の条件と確認-----------------------------------------------------------------------------
	HsTmdSaveOption	option;
	option.eMagic		= eMagic;
	option.nCompress	= nCompress;
	m_doc.SaveRange().GetPositions(m_doc.GetData(), option.nStart, option.nEnd, false);
	option.nStep		= m_doc.SaveRange().GetStep();
	if (!ConfirmLoss(strFull, option) || !ConfirmTmdText(eMagic) || !ConfirmSaveExpand(option))
	{
		return false;
	}

	// 保存-----------------------------------------------------------------------------------------
	if (!WriteTmd(strFull, option))
	{
		return false;
	}
	// 文書、画面、設定の更新-----------------------------------------------------------------------
	m_doc.OnSaved(strFull.utf8_str(), nCompress, eMagic);
	SetTitle(name.GetFullName() + " - MuFTDR2");
	SetStatusText(strFull, STATUS_MESSAGE);
	m_settings.m_strLastSave	= name.GetPath();
	m_settings.m_nSaveFilter	= FindTmdFormat(eMagic, nCompress) + 1;
	AddHistory(HISTORY_DATA, strFull);		// 設定も書き込む
	m_pInfo->Renew();
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::SaveDisplayRange
// [機能]	表示範囲を別のファイルに保存する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::SaveDisplayRange()
{
	if (!m_doc.HasData() || HsIsCopying())
	{
		return;
	}
	// 保存先---------------------------------------------------------------------------------------
	CommitEdits();
	CBusyFlag		busy(m_bBusy);
	int				nFilter	= 0;
	const wxString	strPath	= AskTmdPath("表示範囲を保存", nFilter);
	if (strPath.empty())
	{
		return;
	}
	wxFileName	name(strPath);
	name.MakeAbsolute();
	const wxString	strFull	= name.GetFullPath();

	// 保存の条件と確認-----------------------------------------------------------------------------
	HsTmdSaveOption	option;
	option.eMagic		= TMD_FORMATS[nFilter].eMagic;
	option.nCompress	= TMD_FORMATS[nFilter].nCompress;
	HsDisplaySaveRange(m_doc.GetData(), m_doc.GetStart(), m_doc.GetEnd(), option.nStart, option.nEnd);
	if (!ConfirmLoss(strFull, option) || !ConfirmTmdText(option.eMagic) || !ConfirmSaveExpand(option))
	{
		return;
	}
	// 旧版は、この保存の圧縮の有無を文書に残す(次の「保存」に使う)
	m_doc.SetCompressType(option.nCompress);

	// 保存-----------------------------------------------------------------------------------------
	if (!WriteTmd(strFull, option))
	{
		return;
	}
	// パス、タイトル、変更フラグは変えない
	m_settings.m_strLastSave	= name.GetPath();
	m_settings.m_nSaveFilter	= nFilter + 1;
	m_settings.Save();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::SaveText
// [機能]	テキストファイルで保存する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::SaveText()
{
	if (!m_doc.HasData() || HsIsCopying())
	{
		return;
	}
	// 保存先---------------------------------------------------------------------------------------
	CommitEdits();
	CBusyFlag			busy(m_bBusy);
	const CHsDataMF&	data	= m_doc.GetData();
	const wxFileName	name(ToWx(m_doc.GetTextPath()));
	const wxString		strDir	= name.GetPath().empty() ? DataDir() : name.GetPath();
	int					nFilter	= 0;
	wxString	strPath	= HsUi().AskSaveFile(this, U("テキストファイルで保存"), U(TEXT_FILTER), strDir, name.GetFullName(),
		nFilter);
	if (strPath.empty())
	{
		return;
	}
	if (nFilter == 0 && !wxFileName(strPath).HasExt())
	{
		strPath += ".csv";
		if (wxFileName::FileExists(strPath)
			&& !HsUi().ConfirmNo(this, strPath + "\n" + U("は既にあります。上書きしますか。")))
		{
			return;
		}
	}
	m_doc.SetTextPath(strPath.utf8_str());
	m_pInfo->Reread();

	// 文字のチェック-------------------------------------------------------------------------------
	const int	nLost	= HsCheckSaveText(data);
	if (nLost >= 0 && !HsUi().ConfirmNo(this, ChannelName(data, nLost) + "\n"
		+ U("などに、Shift_JISで表せない文字があります('?' になります)。このまま保存しますか。")))
	{
		return;
	}
	// 保存の条件-----------------------------------------------------------------------------------
	HsTextSaveOption	option;
	m_doc.SaveRange().GetPositions(data, option.nStart, option.nEnd, true);
	option.nStep		= m_doc.SaveRange().GetStep();
	option.bFromZero	= m_doc.IsSaveFromZero();
	option.eDelimiter	= static_cast<EHsDelimiter>(m_doc.GetDelimiter());

	// 保存-----------------------------------------------------------------------------------------
	EHsSaveResult	eResult;
	{
		wxBusyCursor	cursor;
		CProgressBox	progress(this, U("テキスト保存中"), strPath + U(" へ保存中"), &CUiHost::OnSaveProgress);
		eResult = HsSaveText(data, strPath.utf8_str(), option, &progress);
	}
	if (eResult != EHsSaveResult::Ok)
	{
		ReportSaveError(eResult, strPath);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::SetSaveRange
// [機能]	現在の表示範囲を、保存する範囲に設定する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::SetSaveRange()
{
	if (!m_doc.HasData())
	{
		return;
	}
	CommitEdits();
	const CHsDataMF&	data	= m_doc.GetData();
	int64_t				nStart	= 0;
	int64_t				nEnd	= 0;
	HsDisplaySaveRange(data, m_doc.GetStart(), m_doc.GetEnd(), nStart, nEnd);
	m_doc.SaveRange().SetDataRange(data, nStart, nEnd);
	// テキスト保存は遅れの補正後の番号なので、広げる前の画面の範囲を使う
	m_doc.SaveRange().SetViewRange(m_doc.GetStart(), m_doc.GetEnd());
	m_pInfo->Renew();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::Paste
// [機能]	クリップボードの内容を、入力欄か情報の表に貼り付ける
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::Paste()
{
	// キー操作はメニューが先に受けるので、入力欄には渡し直す
	if (wxTextEntry* pText = dynamic_cast<wxTextEntry*>(wxWindow::FindFocus()))
	{
		pText->Paste();
		return;
	}
	wxString	str;
	if (GetView() == VIEW_INFO && m_doc.HasData() && m_pInfo->HasGrid() && HsUi().GetClipboard(str))
	{
		m_pInfo->GetActiveGrid().Paste(str);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::SetupMeasFreq
// [機能]	計測周波数の設定画面を開き、サンプリングを変える
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::SetupMeasFreq()
{
	CommitEdits();
	CBusyFlag			busy(m_bBusy);
	const CHsDataMF&	data	= m_doc.GetData();
	CMeasFreqDlg		dlg(this, data.GetRateType(), data.GetRate());
	if (HsUi().ShowModal(dlg) == wxID_OK)
	{
		m_doc.ChangeSamplingRate(dlg.GetType(), dlg.GetRate());
	}
}
