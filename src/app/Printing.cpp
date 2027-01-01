//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	Printing.cpp
//	目的		:	グラフの印刷とプレビュー、プリンタの設定、図としてのコピー
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "Printing.h"

#include <algorithm>
#include <new>

#include <wx/filename.h>
#include <wx/scopedptr.h>

#include "UiHost.h"
#include "WxText.h"
#include "platform/HsPlatformApp.h"

namespace
{
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Title
	// [機能]	印刷ジョブの名前を作る
	// [引数]	strPath	: データのパス
	// [戻値]	ファイル名。パスが空なら MuFTDR2
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString Title(const wxString& strPath)
	{
		return strPath.empty() ? wxString("MuFTDR2") : wxFileName(strPath).GetFullName();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Warn
	// [機能]	警告のメッセージを出す
	// [引数]	pParent	: 親ウィンドウ
	//			psz		: メッセージ(UTF-8)
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Warn(wxWindow* pParent, const char* psz)
	{
		HsUi().Message(pParent, U(psz), wxICON_EXCLAMATION);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CheckPrinter
	// [機能]	プリンターを使えるかを調べ、使えなければ知らせる
	// [引数]	pParent	: 親ウィンドウ
	//			data	: 印刷の設定
	// [戻値]	true:使える、false:使えない
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool CheckPrinter(wxWindow* pParent, const wxPrintData& data)
	{
		if (HsUi().IsPrinterReady(data))
		{
			return true;
		}
		Warn(pParent, "プリンターを使えません。プリンターの追加と設定を確認してください。");
		return false;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsGraphPrintPages
// [機能]	通常グラフの印刷のページ数を求める
// [引数]	nSteps	: データのステップ数
//			nStart	: 表示範囲の最初のデータ番号
//			nEnd	: 表示範囲の最後のデータ番号
//			bFull	: true:全域印刷
// [戻値]	ページ数(1以上)
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int64_t HsGraphPrintPages(int64_t nSteps, int64_t nStart, int64_t nEnd, bool bFull)
{
	// 幅かデータがなければ、分けられないので1ページ
	const int64_t	nWidth	= nEnd - nStart;
	if (!bFull || nWidth <= 0 || nSteps <= 1)
	{
		return 1;
	}
	// 表示中の幅ずつに分ける-----------------------------------------------------------------------
	return std::max<int64_t>((nSteps - 1) / nWidth + ((nSteps - 1) % nWidth != 0 ? 1 : 0), 1);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsGraphPrintRange
// [機能]	指定のページに描くデータの範囲を求める
// [引数]	nSteps	: データのステップ数
//			nStart	: 表示範囲の最初のデータ番号
//			nEnd	: 表示範囲の最後のデータ番号
//			bFull	: true:全域印刷
//			nPage	: ページ番号(1から)
//			nFrom	: 最初のデータ番号の出力先
//			nTo		: 最後のデータ番号の出力先。データより後のことがある
// [戻値]	true:成功、false:ページがない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsGraphPrintRange(int64_t nSteps, int64_t nStart, int64_t nEnd, bool bFull, int64_t nPage,
	int64_t& nFrom, int64_t& nTo)
{
	const int64_t	nPages	= HsGraphPrintPages(nSteps, nStart, nEnd, bFull);
	if (nPage < 1 || nPage > nPages)
	{
		return false;
	}
	if (nPages == 1)		// 旧版と同じく、1ページなら表示中の範囲
	{
		nFrom	= nStart;
		nTo		= nEnd;
	}
	else
	{
		const int64_t	nWidth	= nEnd - nStart;
		nFrom	= (nPage - 1) * nWidth;
		nTo		= nFrom + nWidth;
	}
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsGraphPrintRect
// [機能]	通常グラフを描く矩形を求める。上に 10mm を空ける
// [引数]	sizePage	: ページの大きさ(画素)
//			nPpiY		: 縦の解像度
// [戻値]	矩形
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxRect HsGraphPrintRect(const wxSize& sizePage, int nPpiY)
{
	const int	nTop	= std::clamp(static_cast<int>(nPpiY * 10.0 / 25.4), 0, std::max(sizePage.y, 0));
	return wxRect(0, nTop, sizePage.x, sizePage.y - nTop);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsPrintSettings::CHsPrintSettings
// [機能]	用紙を A4 の横にする
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsPrintSettings::CHsPrintSettings()
{
	m_data.SetPaperId(wxPAPER_A4);
	m_data.SetOrientation(wxLANDSCAPE);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsPrintSettings::MakePrintData
// [機能]	印刷に使う設定を作る。保持している設定は変えない
// [引数]	bLandscape	: true:横向きにする
//			bPortrait	: true:縦向きにする
// [戻値]	印刷の設定
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxPrintData CHsPrintSettings::MakePrintData(bool bLandscape, bool bPortrait) const
{
	wxPrintData	data	= m_data;
	if (bLandscape || bPortrait)
	{
		data.SetOrientation(bPortrait ? wxPORTRAIT : wxLANDSCAPE);
	}
	return data;
}

// ---------------------------------------------------------------------------

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsPrintout::OnPreparePrinting
// [機能]	ページの大きさと解像度を調べ、ページ数を求める
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsPrintout::OnPreparePrinting()
{
	wxDC*	pDC	= GetDC();
	wxSize	sizePage, sizePpi;
	GetPageSizePixels(&sizePage.x, &sizePage.y);
	GetPPIPrinter(&sizePpi.x, &sizePpi.y);
	// ページ数の計算。メモリ不足は覚えておく-------------------------------------------------------
	m_bOutOfMemory	= false;
	m_nPages		= 1;
	if (!pDC || IsEmpty())
	{
		return;
	}
	try
	{
		m_nPages = std::max<int64_t>(Prepare(*pDC, sizePage, sizePpi), 1);
	}
	catch (const std::bad_alloc&)
	{
		m_bOutOfMemory = true;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsPrintout::OnBeginDocument
// [機能]	印刷を始める。プレビューでなく、ページ数が多すぎるかメモリ不足なら中止する
// [引数]	nStartPage	: 最初のページ
//			nEndPage	: 最後のページ
// [戻値]	true:続ける
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsPrintout::OnBeginDocument(int nStartPage, int nEndPage)
{
	if (!IsPreview() && (IsTooLarge() || m_bOutOfMemory))
	{
		return false;
	}
	return wxPrintout::OnBeginDocument(nStartPage, nEndPage);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsPrintout::GetPageInfo
// [機能]	ページの範囲を返す。多すぎるときは1ページにする
// [引数]	pnMin	: 最初のページの出力先
//			pnMax	: 最後のページの出力先
//			pnFrom	: 印刷の最初のページの出力先
//			pnTo	: 印刷の最後のページの出力先
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsPrintout::GetPageInfo(int* pnMin, int* pnMax, int* pnFrom, int* pnTo)
{
	const int	nPages	= IsTooLarge() ? 1 : static_cast<int>(m_nPages);
	*pnMin	= 1;
	*pnMax	= nPages;
	*pnFrom	= 1;
	*pnTo	= nPages;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsPrintout::HasPage
// [機能]	ページがあるかを調べる
// [引数]	nPage	: ページ番号
// [戻値]	true:ある
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsPrintout::HasPage(int nPage)
{
	return nPage >= 1 && nPage <= (IsTooLarge() ? 1 : m_nPages);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsPrintout::OnPrintPage
// [機能]	1ページを描く。多すぎるときは、その旨を書く
// [引数]	nPage	: ページ番号(1から)
// [戻値]	true:続ける、false:中止
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsPrintout::OnPrintPage(int nPage)
{
	wxDC*	pDC	= GetDC();
	if (!pDC || !HasPage(nPage))
	{
		return false;
	}
	// 座標の設定-----------------------------------------------------------------------------------
	wxSize	sizePage, sizePpi;
	GetPageSizePixels(&sizePage.x, &sizePage.y);
	GetPPIPrinter(&sizePpi.x, &sizePpi.y);
	// DC の大きさがページと違う場合も、プリンターの画素の座標で描けるようにする
	MapScreenSizeToDevice();
	// 描けない場合---------------------------------------------------------------------------------
	if (IsEmpty())
	{
		return true;
	}
	if (IsTooLarge())
	{
		pDC->DrawText(wxString::Format(U("ページ数が多すぎます(%lld ページ)。"), static_cast<long long>(m_nPages)), 0, 0);
		return true;
	}
	// 描画-----------------------------------------------------------------------------------------
	try
	{
		DrawPage(*pDC, nPage, sizePage, sizePpi);
	}
	catch (const std::bad_alloc&)
	{
		m_bOutOfMemory = true;
		return false;
	}
	return true;
}

// ---------------------------------------------------------------------------

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsGraphPrintout::CHsGraphPrintout
// [機能]	通常グラフの印刷を作る
// [引数]	data	: 印刷するデータ
//			cfg		: 表示設定
//			nStart	: 表示範囲の最初のデータ番号
//			nEnd	: 表示範囲の最後のデータ番号
//			option	: pLimit、bDelay、nFontSize(印刷用の大きさ)、pDateStyle を使う
//			strPath	: データのパス
//			bFull	: true:全域印刷
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsGraphPrintout::CHsGraphPrintout(const CHsDataMF& data, const CHsLineChartCfgArray& cfg, int64_t nStart,
	int64_t nEnd, const SRenderOption& option, const wxString& strPath, bool bFull)
	: CHsPrintout(Title(strPath))
	, m_data(data), m_cfg(cfg), m_bLimit(option.pLimit != nullptr), m_nStart(nStart), m_nEnd(nEnd)
	, m_bDelay(option.bDelay), m_nFontSize(option.nFontSize), m_strPath(strPath), m_bFull(bFull)
	, m_bDate(option.pDateStyle != nullptr), m_bOverlay(option.pOverlay != nullptr)
{
	if (option.pDateStyle)
	{
		m_dateStyle = *option.pDateStyle;
	}
	if (option.pLimit)
	{
		m_limit = *option.pLimit;
	}
	if (option.pOverlay)
	{
		m_overlay = *option.pOverlay;
	}
	// 画面と同じく、データの範囲に収める
	const int64_t	nLast	= std::max<int64_t>(data.GetSteps() - 1, 0);
	m_nStart	= std::clamp<int64_t>(m_nStart, 0, nLast);
	m_nEnd		= std::clamp<int64_t>(m_nEnd, m_nStart, nLast);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsGraphPrintout::Clone
// [機能]	同じ内容の新しい印刷を作る
// [引数]	なし
// [戻値]	作った印刷。呼び出し元が破棄する
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsPrintout* CHsGraphPrintout::Clone() const
{
	SRenderOption	option;
	option.pLimit		= m_bLimit ? &m_limit : nullptr;
	option.bDelay		= m_bDelay;
	option.nFontSize	= m_nFontSize;
	option.pDateStyle	= m_bDate ? &m_dateStyle : nullptr;
	option.pOverlay		= m_bOverlay ? &m_overlay : nullptr;
	return new CHsGraphPrintout(m_data, m_cfg, m_nStart, m_nEnd, option, m_strPath, m_bFull);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsGraphPrintout::GetDialogMaxPage
// [機能]	印刷の設定画面で指定できる最後のページを求める
// [引数]	なし
// [戻値]	ページ数(HS_PRINT_MAX_PAGES 以下)
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int CHsGraphPrintout::GetDialogMaxPage() const
{
	return static_cast<int>(std::min(HsGraphPrintPages(m_data.GetSteps(), m_nStart, m_nEnd, m_bFull),
		HS_PRINT_MAX_PAGES));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsGraphPrintout::Prepare
// [機能]	ページ数を求める
// [引数]	なし
// [戻値]	ページ数
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int64_t CHsGraphPrintout::Prepare(wxDC&, const wxSize&, const wxSize&)
{
	return HsGraphPrintPages(m_data.GetSteps(), m_nStart, m_nEnd, m_bFull);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsGraphPrintout::DrawPage
// [機能]	指定のページの範囲のグラフを描く
// [引数]	dc			: 描画先
//			nPage		: ページ番号(1から)
//			sizePage	: ページの大きさ(画素)
//			sizePpi		: 解像度
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsGraphPrintout::DrawPage(wxDC& dc, int64_t nPage, const wxSize& sizePage, const wxSize& sizePpi)
{
	int64_t	nFrom	= 0;
	int64_t	nTo		= 0;
	if (!HsGraphPrintRange(m_data.GetSteps(), m_nStart, m_nEnd, m_bFull, nPage, nFrom, nTo))
	{
		return;
	}
	// 印刷用の描き方-------------------------------------------------------------------------------
	SRenderOption	option;
	option.pLimit		= m_bLimit ? &m_limit : nullptr;
	option.bDelay		= m_bDelay;
	option.nFontSize	= m_nFontSize;
	option.bBackground	= false;
	option.strBottom	= m_strPath;
	option.bKeepEnd		= true;
	option.pDateStyle	= m_bDate ? &m_dateStyle : nullptr;
	option.pOverlay		= m_bOverlay ? &m_overlay : nullptr;
	Render(dc, HsGraphPrintRect(sizePage, sizePpi.y), sizePpi.x, m_data, m_cfg, nFrom, nTo, option);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsExtGraphPrintout::CHsExtGraphPrintout
// [機能]	詳細グラフの印刷を作る
// [引数]	graph	: 詳細グラフの定義
//			pData	: データ。nullptr はなし
//			context	: 描くときの情報
//			strPath	: データのパス
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsExtGraphPrintout::CHsExtGraphPrintout(const CHsExtGraph& graph, const CHsDataMF* pData,
	const CHsExtGraphContext& context, const wxString& strPath)
	: CHsPrintout(Title(strPath))
	, m_graph(graph), m_pData(pData), m_context(context), m_strPath(strPath)
{
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsExtGraphPrintout::ForcesPortrait
// [機能]	図の用紙が縦長かを調べる
// [引数]	なし
// [戻値]	true:縦向きに印刷する
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsExtGraphPrintout::ForcesPortrait() const
{
	int	nWidth	= 0;
	int	nHeight	= 0;
	m_graph.GetPageHm(nWidth, nHeight);
	return nHeight > nWidth;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsExtGraphPrintout::Clone
// [機能]	同じ内容の新しい印刷を作る
// [引数]	なし
// [戻値]	作った印刷。呼び出し元が破棄する
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsPrintout* CHsExtGraphPrintout::Clone() const
{
	return new CHsExtGraphPrintout(m_graph, m_pData, m_context, m_strPath);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsExtGraphPrintout::DrawPage
// [機能]	詳細グラフをページ全体に描く
// [引数]	dc			: 描画先
//			sizePage	: ページの大きさ(画素)
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsExtGraphPrintout::DrawPage(wxDC& dc, int64_t, const wxSize& sizePage, const wxSize&)
{
	RenderExtGraph(dc, wxRect(sizePage), m_graph, m_pData, m_context, EHsExtBackground::None);
}

// ---------------------------------------------------------------------------

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsPrintPreview::CHsPrintPreview
// [機能]	印刷プレビューを作る
// [引数]	pView		: 画面に描く印刷。破棄を引き受ける
//			pForPrint	: 「印刷」に使う印刷。破棄を引き受ける
//			data		: 印刷の設定
//			settings	: 用紙の設定。プレビューより長く残ること
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsPrintPreview::CHsPrintPreview(CHsPrintout* pView, CHsPrintout* pForPrint, const wxPrintData& data,
	CHsPrintSettings& settings)
	: wxPrintPreview(pView, pForPrint, const_cast<wxPrintData*>(&data))
	, m_settings(settings), m_pSource(pForPrint)
{
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsPrintPreview::Print
// [機能]	HsPrint の手順で印刷する
// [引数]	なし
// [戻値]	true:印刷した
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CHsPrintPreview::Print(bool)
{
	return HsPrint(GetFrame(), *m_pSource, m_settings);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPrint
// [機能]	印刷の設定画面を出して印刷する。失敗はここで知らせる
// [引数]	pParent		: 親ウィンドウ
//			source		: 印刷の内容
//			settings	: 用紙の設定。選んだ内容を書き戻す
// [戻値]	true:印刷した。取消とデータがないときは何も知らせずに false
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsPrint(wxWindow* pParent, const CHsPrintout& source, CHsPrintSettings& settings)
{
	if (source.IsEmpty())
	{
		return false;
	}
	// 印刷の設定画面-------------------------------------------------------------------------------
	const bool	bLandscape	= source.ForcesLandscape();
	const bool	bPortrait	= source.ForcesPortrait();
	wxPrintData	before	= settings.MakePrintData(bLandscape, bPortrait);
	if (before.GetPrinterName().empty())
	{
		// 名前が空だと、Windowsの印刷の画面は用紙と向きの設定を使わない
		before.SetPrinterName(HsPlatformDefaultPrinter());
	}
	if (!CheckPrinter(pParent, before))
	{
		return false;
	}
	wxPrintDialogData	data(before);
	data.SetMinPage(1);
	data.SetMaxPage(std::max(source.GetDialogMaxPage(), 1));
	data.SetFromPage(1);
	data.SetToPage(std::max(source.GetDialogMaxPage(), 1));
	data.EnableSelection(false);
	if (!HsUi().ShowPrintDialog(pParent, data))
	{
		return false;
	}
	// 選んだ設定の保存-----------------------------------------------------------------------------
	// 選んだプリンターと用紙は次の印刷でも使う。強制した向きは設定に残さない
	const auto	Keep	= [&]
	{
		wxPrintData	chosen	= data.GetPrintData();
		if (bLandscape || bPortrait)
		{
			chosen.SetOrientation(settings.GetPrintData().GetOrientation());
		}
		settings.SetPrintData(chosen);
	};
	Keep();
	if (bLandscape || bPortrait)
	{
		data.GetPrintData().SetOrientation(bPortrait ? wxPORTRAIT : wxLANDSCAPE);
	}
	// 部数をプリンターが処理するときは、こちらでは繰り返さない
	if (data.GetPrintData().GetNoCopies() > 1)
	{
		data.SetNoCopies(1);
	}
	// 印刷の実行と結果の知らせ---------------------------------------------------------------------
	const wxScopedPtr<CHsPrintout>	pPrintout(source.Clone());
	const wxPrinterError			eError	= HsUi().RunPrinter(pParent, *pPrintout, data);
#ifdef __WXGTK__
	if (eError == wxPRINTER_NO_ERROR)
	{
		Keep();		// 設定の画面は、RunPrinter の中で出る
	}
#endif
	if (pPrintout->IsTooLarge())
	{
		HsUi().Message(pParent, wxString::Format(U("ページ数が多すぎるため印刷できません(%lld ページ)。"),
			static_cast<long long>(pPrintout->GetPageCount())), wxICON_EXCLAMATION);
		return false;
	}
	if (pPrintout->IsOutOfMemory())
	{
		Warn(pParent, "メモリが足りないため印刷できません。");
		return false;
	}
	if (eError == wxPRINTER_ERROR)
	{
		Warn(pParent, "印刷できませんでした。プリンターの状態を確認してください。");
	}
	return eError == wxPRINTER_NO_ERROR;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPrintPreview
// [機能]	印刷プレビューを開く。失敗はここで知らせる
// [引数]	pParent		: 親ウィンドウ
//			source		: 印刷の内容
//			settings	: 用紙の設定。窓より長く残ること
// [戻値]	true:開いた
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsPrintPreview(wxWindow* pParent, const CHsPrintout& source, CHsPrintSettings& settings)
{
	if (source.IsEmpty())
	{
		return false;
	}
	const wxPrintData	data	= settings.MakePrintData(source.ForcesLandscape(),
		source.ForcesPortrait());
	if (!CheckPrinter(pParent, data))
	{
		return false;
	}
	wxScopedPtr<wxPrintPreview>	pPreview(new CHsPrintPreview(source.Clone(), source.Clone(), data, settings));
	if (!pPreview->IsOk())
	{
		Warn(pParent, "プレビューを表示できません。プリンターの設定を確認してください。");
		return false;
	}
	HsUi().ShowPreview(pParent, pPreview.release(), wxString::Format(U("印刷プレビュー - %s"), source.GetTitle()));
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPrinterSetup
// [機能]	プリンタの設定の画面を出す
// [引数]	pParent		: 親ウィンドウ
//			settings	: 用紙の設定
// [戻値]	true:設定した
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsPrinterSetup(wxWindow* pParent, CHsPrintSettings& settings)
{
	if (!CheckPrinter(pParent, settings.GetPrintData()))
	{
		return false;
	}
	wxPageSetupDialogData	data(settings.GetPrintData());
	data.EnableMargins(false);		// 余白は印刷する内容ごとに決まっている
	if (!HsUi().ShowPageSetup(pParent, data))
	{
		return false;
	}
	settings.SetPrintData(data.GetPrintData());
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsCopyGraphPicture
// [機能]	通常グラフを図としてクリップボードにコピーする
// [引数]	pParent	: 親ウィンドウ
//			data	: データ
//			cfg		: 表示設定
//			nStart	: 表示範囲の最初のデータ番号
//			nEnd	: 表示範囲の最後のデータ番号
//			option	: 描き方。nFontSize はコピー用の大きさ
// [戻値]	true:成功
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsCopyGraphPicture(wxWindow* pParent, const CHsDataMF& data, const CHsLineChartCfgArray& cfg, int64_t nStart,
	int64_t nEnd, const SRenderOption& option)
{
	CHsGraphPicture	picture;
	if (CreateGraphPicture(data, cfg, nStart, nEnd, option, picture) && HsUi().SetClipboardPicture(pParent, picture))
	{
		return true;
	}
	Warn(pParent, "図をコピーできませんでした。");
	return false;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsCopyPagePicture
// [機能]	1ページの図を図としてクリップボードにコピーする
// [引数]	pParent	: 親ウィンドウ
//			content	: 図の中身
//			sizeHm	: 図の大きさ(0.01mm)
// [戻値]	true:成功
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsCopyPagePicture(wxWindow* pParent, const IHsPageContent& content, const wxSize& sizeHm)
{
	CHsGraphPicture	picture;
	if (CreatePagePicture(content, sizeHm, picture) && HsUi().SetClipboardPicture(pParent, picture))
	{
		return true;
	}
	Warn(pParent, "図をコピーできませんでした。");
	return false;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsCopyExtGraphPicture
// [機能]	詳細グラフを図としてクリップボードにコピーする
// [引数]	pParent	: 親ウィンドウ
//			graph	: 詳細グラフの定義
//			pData	: データ。nullptr はなし
//			context	: 描くときの情報
// [戻値]	true:成功
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsCopyExtGraphPicture(wxWindow* pParent, const CHsExtGraph& graph, const CHsDataMF* pData,
	const CHsExtGraphContext& context)
{
	CHsGraphPicture	picture;
	if (CreateExtGraphPicture(graph, pData, context, picture) && HsUi().SetClipboardPicture(pParent, picture))
	{
		return true;
	}
	Warn(pParent, "図をコピーできませんでした。");
	return false;
}
