//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	DataViews.cpp
//	目的		:	情報の画面と結果の画面
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "DataViews.h"

#include <wx/bookctrl.h>
#include <wx/grid.h>
#include <wx/sizer.h>

#include <algorithm>

#include "InfoPages.h"
#include "core/HsAnalTable.h"
#include "lib/HsControl/TabBook.h"
#include "lib/HsMeas/HsValueText.h"
#include "lib/base/HsNumText.h"

namespace
{
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	CStatTrendTableクラスの宣言、統計の後の部分トレンドの表。統計の区間を順に並べる(旧版と同じ)
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CStatTrendTable : public CHsTrendTable
	{
	public:
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CStatTrendTable::CStatTrendTable
		// [機能]	統計の区間ごとの開始位置と行数を数える
		// [引数]	data	: 対象のデータ
		//			aSelect	: 表示するチャンネルの番号。空なら全部
		//			bDelay	: true:遅れの補正をする
		//			stat	: 統計の結果
		//			nStep	: 行の間隔(データの点数)。1 より小さければ 1
		// [戻値]	なし
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		CStatTrendTable(const CHsDataMF& data, const CHsIntArray& aSelect, bool bDelay, const CHsStatResult& stat,
			int64_t nStep)
			: CHsTrendTable(data, aSelect, bDelay), m_nStep(std::max<int64_t>(nStep, 1))
		{
			// 区間の開始位置と、区間の終わりまでの行数を作る=======================================
			for (int64_t i = 0; i < stat.GetSegmentCount(); ++i)
			{
				const int64_t	nRange	= static_cast<int64_t>(stat.GetCond(i, 1));
				m_anStart.Add(static_cast<int64_t>(stat.GetCond(i, 0)));
				m_nRows += (nRange + m_nStep - 1) / m_nStep;
				m_anEnd.Add(m_nRows);
			}
		}

		// 見出しの3行を足した行数
		int64_t GetRows() const override	{ return m_nRows + 3;	}

	protected:
		// 行のある区間の中の位置
		int64_t DataPos(int64_t nLine) const override
		{
			// nLine を含む区間を二分探索する
			int64_t	nLow	= 0;
			int64_t	nHigh	= m_anEnd.GetSize() - 1;
			while (nLow < nHigh)
			{
				const int64_t	nMid	= (nLow + nHigh) / 2;
				if (nLine < m_anEnd[nMid])
				{
					nHigh = nMid;
				}
				else
				{
					nLow = nMid + 1;
				}
			}
			const int64_t	nTop	= nLow > 0 ? m_anEnd[nLow - 1] : 0;
			return m_anStart[nLow] + (nLine - nTop) * m_nStep;
		}

		// 旧版は、時刻の列だけ2点後ろの時刻を表示する(日時の列は行の位置のまま)
		int64_t TimePos(int64_t nLine) const override	{ return DataPos(nLine) + 2;	}

	private:
		int64_t				m_nStep;		// 行の間隔
		int64_t				m_nRows	= 0;	// 全区間の行数
		CHsInt64Array		m_anStart;		// 区間の開始位置
		CHsInt64Array		m_anEnd;		// 区間の終わりまでの行数
	};
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CTableView::CTableView
// [機能]	タブの部品を作り、ページを切り替えるキーを登録する
// [引数]	pParent	: 親のウィンドウ
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CTableView::CTableView(wxWindow* pParent)
	: wxPanel(pParent)
{
	m_pBook = new CHsTabBook(this);
	wxBoxSizer*	pTop	= new wxBoxSizer(wxVERTICAL);
	pTop->Add(m_pBook, 1, wxEXPAND);
	SetSizer(pTop);
	// ページを切り替えるキー=======================================================================
	// Ctrl+Tab、Ctrl+PageUp/PageDown でページを切り替える(MFCの標準)
	Bind(wxEVT_CHAR_HOOK, [this](wxKeyEvent& event)
	{
		const int	nKey	= event.GetKeyCode();
		if (!event.ControlDown() || event.AltDown()
			|| (nKey != WXK_TAB && nKey != WXK_PAGEUP && nKey != WXK_PAGEDOWN))
		{
			event.Skip();
			return;
		}
		if (HasGrid())
		{
			GetActiveGrid().CommitEdit();
		}
		// 入力中の内容を確定してから切り替え、表にフォーカスを移す---------------------------------
		m_pBook->Advance(nKey == WXK_PAGEUP || (nKey == WXK_TAB && event.ShiftDown()) ? -1 : 1);
		if (HasGrid())
		{
			GetActiveGrid().GetGrid().SetFocus();
		}
	});
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CTableView::AddPage
// [機能]	表のページを末尾に加える
// [引数]	pszTitle	: タブの題名(UTF-8)
//			nStyle		: 表の形式(CTableGrid のフラグの組み合わせ)
// [戻値]	なし
// [備考]	MAX_PAGES を超える分は加えない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CTableView::AddPage(const char* pszTitle, unsigned nStyle)
{
	if (m_nPages < MAX_PAGES)
	{
		CTableGrid*	pGrid	= new CTableGrid(m_pBook->GetPageParent());
		pGrid->SetStyle(nStyle);
		m_pBook->AddPage(pGrid, wxString::FromUTF8(pszTitle));
		m_apGrid[m_nPages++] = pGrid;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CTableView::GetPage
// [機能]	表示しているページの番号を返す
// [引数]	なし
// [戻値]	ページの番号。選択がなければ 0
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CTableView::GetPage() const
{
	const int	nPage	= m_pBook->GetSelection();
	return nPage < 0 ? 0 : nPage;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CTableView::AddPanel
// [機能]	表でないページを末尾に加える
// [引数]	pPage		: ページのウィンドウ。タブの子として作ったもの
//			pszTitle	: タブの題名(UTF-8)
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CTableView::AddPanel(wxWindow* pPage, const char* pszTitle)
{
	if (m_nPages < MAX_PAGES)
	{
		m_pBook->AddPage(pPage, wxString::FromUTF8(pszTitle));
		m_apGrid[m_nPages++] = nullptr;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CTableView::SelectPage
// [機能]	ページを切り替える。切替の通知は出さない
// [引数]	nPage	: ページの番号。範囲外なら何もしない
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CTableView::SelectPage(int nPage)
{
	if (nPage >= 0 && nPage < m_nPages)
	{
		m_pBook->ChangeSelection(static_cast<size_t>(nPage));
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CInfoView::CInfoView
// [機能]	情報の画面の4ページを作り、表を表示する
// [引数]	pParent		: 親のウィンドウ
//			doc			: 対象の文書
//			bAdvanced	: 拡張編集モードの状態
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CInfoView::CInfoView(wxWindow* pParent, CMuFTDRDoc& doc, const bool& bAdvanced)
	: CTableView(pParent)
	, m_doc(doc)
	, m_pFileEditor(HsNewFileInfoEditor(doc, bAdvanced))
	, m_pChannelEditor(HsNewChannelInfoEditor(doc, bAdvanced))
	, m_pSaveEditor(HsNewSaveChannelEditor(doc))
{
	// ページと、表の編集の設定=====================================================================
	AddPage("ファイル情報", CTableGrid::AUTO_HEADER_ROWS | CTableGrid::AUTO_DATA_ROWS);
	AddPage("チャンネル情報", 0);
	m_pSave = new CSaveInfoPage(GetBook().GetPageParent(), doc);
	AddPanel(m_pSave, "保存情報");
	AddPage("保存情報(チャンネル)", CTableGrid::EMPTY_DEFAULT_WIDTH);
	GetGrid(INFO_FILE).SetEditor(m_pFileEditor.get());
	GetGrid(INFO_CHANNEL).SetEditor(m_pChannelEditor.get());
	GetGrid(INFO_SAVE_CHANNEL).SetEditor(m_pSaveEditor.get());
	// ページの切替のイベント=======================================================================
	GetBook().Bind(wxEVT_BOOKCTRL_PAGE_CHANGED, [this](wxBookCtrlEvent& event)
	{
		if (event.GetSelection() == INFO_SAVE)
		{
			m_pSave->OnShown();
		}
		else if (event.GetSelection() == INFO_CHANNEL)
		{
			// 旧版は、チャンネル情報を表示し直すだけで、軸の範囲がチャンネルの値に戻る
			m_bChannelShown = true;
			m_doc.ResetSeriesScale(-1);
		}
		event.Skip();
	});
	// 表の表示=====================================================================================
	UpdateTables();
}

CInfoView::~CInfoView() = default;

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CInfoView::UpdateTables
// [機能]	情報の画面の表を作り直す
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CInfoView::UpdateTables()
{
	GetGrid(INFO_FILE).SetSource(new CHsFileInfoTable(m_doc.GetData()));
	GetGrid(INFO_CHANNEL).SetSource(new CHsChannelInfoTable(m_doc.GetData()));
	GetGrid(INFO_SAVE_CHANNEL).SetSource(HsNewSaveChannelTable(m_doc.GetData()));
	m_pSave->ShowValues();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CInfoView::Reread
// [機能]	編集の後に、選択を保ったまま表を読み直す
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CInfoView::Reread()
{
	GetGrid(INFO_FILE).Reread();
	GetGrid(INFO_CHANNEL).Reread();
	GetGrid(INFO_SAVE_CHANNEL).Reread();
	m_pSave->ShowValues();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CInfoView::Renew
// [機能]	保存などの後の更新をする(旧版の UpdateInfoView)
// [引数]	なし
// [戻値]	なし
// [備考]	チャンネル情報を表示したことがあれば、軸の範囲を戻す
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CInfoView::Renew()
{
	if (m_bChannelShown)
	{
		m_doc.ResetSeriesScale(-1);
	}
	m_pSave->OnShown();
	Reread();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CInfoView::SelectPage
// [機能]	ページを切り替えて、切替の通知も出す
// [引数]	nPage	: ページの番号。範囲外なら何もしない
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CInfoView::SelectPage(int nPage)
{
	if (nPage >= 0 && nPage < INFO_PAGES)
	{
		GetBook().SetSelection(static_cast<size_t>(nPage));
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CInfoView::CommitPending
// [機能]	全ページの入力中の内容を確定する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CInfoView::CommitPending()
{
	for (int i = 0; i < INFO_PAGES; ++i)
	{
		if (i != INFO_SAVE)
		{
			GetGrid(i).CommitEdit();
		}
	}
	m_pSave->CommitPending();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CResultView::CResultView
// [機能]	結果の画面の全ページを作り、表を表示する
// [引数]	pParent		: 親のウィンドウ
//			doc			: 対象の文書
//			bHorizontal	: 読み取り表の横表示の設定
//			style		: 日時の形式の設定
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CResultView::CResultView(wxWindow* pParent, const CMuFTDRDoc& doc, const bool& bHorizontal,
	const CHsDateTimeStyle& style)
	: CTableView(pParent)
	, m_doc(doc)
	, m_bHorizontal(bHorizontal)
	, m_style(style)
{
	// ページと表の形式=============================================================================
	const unsigned	nTrend	= CTableGrid::AUTO_HEADER_ROWS | CTableGrid::KEEP_WIDTHS;
	AddPage("全域トレンド", nTrend);
	AddPage("部分トレンド", nTrend);
	AddPage("全域トレンド(選択)", nTrend);
	AddPage("部分トレンド(選択)", nTrend);
	AddPage("積算", CTableGrid::AUTO_HEADER_ROWS | CTableGrid::AUTO_DATA_ROWS | CTableGrid::NO_SELECT);
	AddPage("平均", CTableGrid::KEEP_WIDTHS);
	AddPage("最小", CTableGrid::KEEP_WIDTHS);
	AddPage("最大", CTableGrid::KEEP_WIDTHS);
	AddPage("標準偏差", CTableGrid::KEEP_WIDTHS);
	AddPage("データ読み取り", CTableGrid::KEEP_WIDTHS);
	AddPage("2次元頻度", CTableGrid::NO_SELECT | CTableGrid::DEFAULT_DATA_WIDTH);
	AddPage("イベント一覧", CTableGrid::AUTO_HEADER_ROWS | CTableGrid::KEEP_WIDTHS);
	UpdateTables();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CResultView::UpdateTables
// [機能]	全ページの表を作り直す
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CResultView::UpdateTables()
{
	for (int i = 0; i < RESULT_PAGES; ++i)
	{
		UpdatePage(i);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CResultView::UpdatePage
// [機能]	1ページの表を作り直す
// [引数]	nPage	: ページの番号(RESULT_～)
// [戻値]	なし
// [備考]	横表示の統計と読み取りは、値の列を自動調整しない(旧版と同じ)
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CResultView::UpdatePage(int nPage)
{
	if (nPage >= RESULT_AVG && nPage <= RESULT_READ_LINE)
	{
		GetGrid(nPage).SetStyle(CTableGrid::KEEP_WIDTHS
			| (m_bHorizontal ? CTableGrid::DEFAULT_DATA_WIDTH : 0u));
	}
	GetGrid(nPage).SetSource(CreateTable(nPage));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CResultView::UpdateTrendPages
// [機能]	4つのトレンドのページを作り直す
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CResultView::UpdateTrendPages()
{
	for (int i = RESULT_ALL_TREND; i <= RESULT_CLIP_TREND_SEL; ++i)
	{
		UpdatePage(i);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CResultView::UpdateStatPages
// [機能]	平均、最小、最大、標準偏差のページを作り直す
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CResultView::UpdateStatPages()
{
	for (int i = RESULT_AVG; i <= RESULT_STDEV; ++i)
	{
		UpdatePage(i);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CResultView::CreateTable
// [機能]	ページの番号に合わせた表を作る
// [引数]	nPage	: ページの番号(RESULT_～)
// [戻値]	作った表。受け取った側が破棄する
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsTableText* CResultView::CreateTable(int nPage) const
{
	// データと解析の状態===========================================================================
	static const CHsIntegResult	s_noInteg;
	const CHsDataMF&		data	= m_doc.GetData();
	const CAnalysisState&	anal	= m_doc.Anal();
	const bool				bDelay	= m_doc.IsDelayEnabled();
	// 読み取り表===================================================================================
	if (nPage == RESULT_READ_LINE)
	{
		CHsReadLineTable*	pTable	= new CHsReadLineTable(data, m_doc.GetLines(), bDelay, m_bHorizontal);
		pTable->SetDateTime(m_style);
		return pTable;
	}
	// イベント一覧=================================================================================
	if (nPage == RESULT_EVENT)
	{
		CHsEventTable*	pTable	= new CHsEventTable(data, anal.event);
		pTable->SetDateTime(m_style);
		return pTable;
	}
	// 積算、2次元頻度、統計の表====================================================================
	// 旧版は、表示チャンネルを選ぶと4つのトレンドのページすべてに使う
	CHsIntArray	anChannel;
	HsTagsToChannels(data, m_doc.GetDispTags(), anChannel);
	switch (nPage)
	{
	// 積算の結果が有効でなければ、空の結果を使う
	case RESULT_INTEG:
	{
		CHsIntegTable*	pTable	= new CHsIntegTable(anal.bIntegCalculated && anal.idc.IsValid() ? anal.integ : s_noInteg);
		pTable->SetDateTime(data, m_style);
		return pTable;
	}
	case RESULT_HIST2D:
		return new CHsHist2DTable(anal.hist);
	case RESULT_AVG:
	case RESULT_MIN:
	case RESULT_MAX:
	case RESULT_STDEV:
	{
		CHsStatTable*	pTable	= new CHsStatTable(anal.stat, HS_STAT_AVG + (nPage - RESULT_AVG), m_bHorizontal,
			anal.bShowSelected ? anChannel : CHsIntArray());
		pTable->SetDateTime(data, m_style);
		return pTable;
	}
	default:
		break;
	}
	// 全域トレンドと部分トレンド。統計の後の部分トレンドは、統計の区間を並べる======================
	CHsTrendTable*	pTrend	= nullptr;
	if (nPage == RESULT_ALL_TREND || nPage == RESULT_ALL_TREND_SEL)
	{
		pTrend = new CHsTrendTable(data, anChannel, bDelay);
	}
	else if (m_doc.IsClipStat())
	{
		pTrend = new CStatTrendTable(data, anChannel, bDelay, anal.stat, m_doc.GetClipStep());
	}
	else
	{
		pTrend = new CHsTrendTable(data, anChannel, bDelay, m_doc.GetClipStart(), m_doc.GetClipEnd(), m_doc.GetClipStep());
	}
	pTrend->SetDateTime(m_style);
	return pTrend;
}
