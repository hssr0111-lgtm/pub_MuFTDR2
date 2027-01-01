//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	MainFrameCommand.cpp
//	目的		:	メインウィンドウのコマンドの表。処理、使える条件、選択の印を1行にまとめる
//	作成		:	2026/12/25	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "MainFrame.h"

#include <wx/accel.h>
#include <wx/textentry.h>
#include <wx/toolbar.h>

#include "StatusBar.h"
#include "UiHost.h"

namespace
{
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	コマンドが使える条件。足し合わせて、全部を満たすときだけ使える
	//-----------------------------------------------------------------------------------------------------------------
	constexpr unsigned	NEED_NONE		= 0;			// いつでも使える
	constexpr unsigned	NEED_DATA		= 1u << 0;		// データあり
	constexpr unsigned	NEED_GRAPH		= 1u << 1;		// データありで通常グラフ
	constexpr unsigned	NEED_RESULT		= 1u << 2;		// データありで結果の画面
	constexpr unsigned	NEED_EXT		= 1u << 3;		// データありで詳細グラフ
	constexpr unsigned	NEED_LINE		= 1u << 4;		// 読み取り線が1本以上
	constexpr unsigned	NEED_ONE_LINE	= 1u << 5;		// 読み取り線がちょうど1本
	constexpr unsigned	NEED_TWO_LINES	= 1u << 6;		// 読み取り線が2本以上
	constexpr unsigned	NEED_STAT		= 1u << 7;		// 統計の結果がある
	constexpr unsigned	NEED_FORMULA	= 1u << 8;		// 演算式が使える
	constexpr unsigned	NEED_MULTI		= 1u << 9;		// 複数区間解析の条件がある
	constexpr unsigned	NEED_IDC		= 1u << 10;		// 積算の条件がある
	constexpr unsigned	NEED_FILTER		= 1u << 11;		// フィルター設定の条件がある
	constexpr unsigned	NEED_EVENT		= 1u << 12;		// イベント一覧にイベントがある

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	履歴の項目が使える条件。種類ごとに、使える画面が違う。EHsHistory の順
	//-----------------------------------------------------------------------------------------------------------------
	constexpr unsigned	HISTORY_NEED[HISTORY_COUNT]	=
	{
		NEED_NONE,		// データ
		NEED_GRAPH,		// グラフ設定
		NEED_RESULT,	// 数値表示データ設定
		NEED_DATA,		// グラフ表示制限
		NEED_NONE,		// 演算処理設定
		NEED_GRAPH,		// 自動追加
		NEED_GRAPH,		// 自動追加(連続)
		NEED_GRAPH,		// 自動追加(指定値)
		NEED_EXT,		// 詳細グラフの設定
		NEED_NONE,		// フィルター設定
	};
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CMainFrame::SCommand構造体、1つのコマンドの処理と、使える条件、選択の印
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
struct CMainFrame::SCommand
{
	int			nId;								// コマンドのID
	unsigned	nNeed;								// 使える条件。NEED_* を足し合わせ、全部を満たすときだけ使える
	void		(*pfnRun)(CMainFrame& f);			// 処理
	bool		(*pfnCheck)(CMainFrame& f) = nullptr;	// 選択の印。nullptr なら変えない
	bool		(*pfnEnable)(CMainFrame& f) = nullptr;	// NEED_* で表せない条件。nullptr なら nNeed だけで決まる
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::GetCommands
// [機能]	コマンドの表を返す
// [引数]	nCount	: 行の数の格納先
// [戻値]	表の先頭
// [備考]	履歴の項目は、表に入れず HISTORY_NEED で決める。コマンドは、この表に1行で加える
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
const CMainFrame::SCommand* CMainFrame::GetCommands(size_t& nCount)
{
	static constexpr SCommand	COMMANDS[]	=
	{
		// ファイル---------------------------------------------------------------------------------
		{ wxID_OPEN,				NEED_NONE,							[](CMainFrame& f) { f.OnOpen(); } },
		{ ID_FILE_REOPEN,			NEED_NONE,							[](CMainFrame& f) { f.Reopen(); },
			nullptr,
			[](CMainFrame& f) { return !f.m_doc.GetPath().IsEmpty(); } },
		{ ID_TEXT_CFG,				NEED_NONE,							[](CMainFrame& f) { f.OnTextCfg(); } },
		{ ID_FORCE_COPY,			NEED_NONE,
			[](CMainFrame& f) { f.m_bForceCopy = !f.m_bForceCopy; },
			[](CMainFrame& f) { return f.m_bForceCopy; } },
		{ ID_SINGLE_RUNNING,		NEED_NONE,							[](CMainFrame& f) { f.ToggleSingle(); },
			[](CMainFrame& f) { return f.m_settings.m_bSingle; } },
		{ wxID_EXIT,				NEED_NONE,							[](CMainFrame& f) { f.Close(); } },
		// 保存-------------------------------------------------------------------------------------
		{ wxID_SAVE,				NEED_DATA,							[](CMainFrame& f) { f.Save(); } },
		{ wxID_SAVEAS,				NEED_DATA,							[](CMainFrame& f) { f.SaveAs(); } },
		{ ID_SAVE_TEXT,				NEED_DATA,							[](CMainFrame& f) { f.SaveText(); } },
		{ ID_EXT_SAVE_SVG,				NEED_DATA,							[](CMainFrame& f) { f.SaveSvg(); },
			nullptr,
			[](CMainFrame& f)
			{
				return IsExtView(f.GetView()) || (f.GetView() == VIEW_SEISMIC && f.m_pSeismic->HasFigure());
			} },
		{ ID_SAVE_DISPLAY,			NEED_GRAPH,							[](CMainFrame& f) { f.SaveDisplayRange(); } },
		{ ID_SET_SAVE_RANGE,		NEED_GRAPH,							[](CMainFrame& f) { f.SetSaveRange(); } },
		// 貼り付けと編集モード---------------------------------------------------------------------
		{ wxID_PASTE,				NEED_NONE,							[](CMainFrame& f) { f.Paste(); },
			nullptr,
			[](CMainFrame& f)
			{
				return dynamic_cast<wxTextEntry*>(wxWindow::FindFocus()) != nullptr
					|| (f.m_doc.HasData() && f.GetView() == VIEW_INFO && f.m_pInfo->HasGrid());
			} },
		{ ID_ADVANCED_EDIT,			NEED_NONE,							[](CMainFrame& f) { f.ToggleAdvancedEdit(); },
			[](CMainFrame& f) { return f.m_bAdvanced; } },
		// コピー-----------------------------------------------------------------------------------
		{ wxID_COPY,				NEED_NONE,							[](CMainFrame& f) { f.Copy(); },
			nullptr,
			[](CMainFrame& f) { return f.m_doc.HasData() || !IsGraphView(f.GetView()); } },
		{ ID_COPY_ALL,				NEED_NONE,							[](CMainFrame& f) { f.CopyAll(); },
			nullptr,
			[](CMainFrame& f)
			{
				return !IsGraphView(f.GetView()) && !IsExtView(f.GetView()) && f.GetView() != VIEW_SEISMIC;
			} },
		{ ID_INCLUDE_FIXED,			NEED_NONE,
			[](CMainFrame& f) { f.m_bIncludeFixed = !f.m_bIncludeFixed; },
			[](CMainFrame& f) { return f.m_bIncludeFixed; } },
		{ ID_COPY_STAT,				NEED_DATA | NEED_STAT,				[](CMainFrame& f) { f.OnCopyStat(); } },
		{ ID_COPY_PICTURE,			NEED_DATA,							[](CMainFrame& f) { f.CopyPicture(); },
			nullptr,
			[](CMainFrame& f)
			{
				return IsGraphView(f.GetView()) || IsExtView(f.GetView())
					|| (f.GetView() == VIEW_SEISMIC && f.m_pSeismic->HasFigure());
			} },
		// 印刷-------------------------------------------------------------------------------------
		// 情報の画面の「保存情報」は表ではないので、印刷しない
		{ ID_PRINT,					NEED_NONE,							[](CMainFrame& f) { f.Print(false); },
			nullptr,
			[](CMainFrame& f) { return f.CanPrint(); } },
		{ ID_PRINT_PREVIEW,			NEED_NONE,							[](CMainFrame& f) { f.Print(true); },
			nullptr,
			[](CMainFrame& f) { return f.CanPrint(); } },
		{ ID_PRINT_SETUP,			NEED_NONE,							[](CMainFrame& f) { f.SetupPrinter(); } },
		{ ID_PRINT_ALL,				NEED_GRAPH,							[](CMainFrame& f) { f.TogglePrintAll(); },
			[](CMainFrame& f) { return f.m_abPrintAll[f.m_doc.GetActiveGraph()]; } },
		// 読み取り線-------------------------------------------------------------------------------
		{ ID_LINE_ADD,				NEED_GRAPH,
			[](CMainFrame& f) { f.GetGraph().AddLineAtCenter(); } },
		{ ID_LINE_ADD_MULTI,		NEED_GRAPH | NEED_ONE_LINE,			[](CMainFrame& f) { f.OnAddMulti(); } },
		{ ID_LINE_JUMP_SETUP,		NEED_GRAPH,							[](CMainFrame& f) { f.OnJumpSetup(); } },
		{ ID_LINE_JUMP_LEFT,		NEED_GRAPH,
			[](CMainFrame& f) { f.m_eJumpType = EHsJumpType::Left; },
			[](CMainFrame& f) { return f.m_eJumpType == EHsJumpType::Left; } },
		{ ID_LINE_JUMP_CENTER,		NEED_GRAPH,
			[](CMainFrame& f) { f.m_eJumpType = EHsJumpType::Center; },
			[](CMainFrame& f) { return f.m_eJumpType == EHsJumpType::Center; } },
		{ ID_LINE_JUMP_RIGHT,		NEED_GRAPH,
			[](CMainFrame& f) { f.m_eJumpType = EHsJumpType::Right; },
			[](CMainFrame& f) { return f.m_eJumpType == EHsJumpType::Right; } },
		{ ID_LINE_PREV,				NEED_GRAPH | NEED_LINE,
			[](CMainFrame& f) { f.GetGraph().JumpLine(false, f.m_eJumpType, f.m_nJumpOffset); } },
		{ ID_LINE_NEXT,				NEED_GRAPH | NEED_LINE,
			[](CMainFrame& f) { f.GetGraph().JumpLine(true, f.m_eJumpType, f.m_nJumpOffset); } },
		{ ID_LINE_SAVE,				NEED_GRAPH | NEED_LINE,				[](CMainFrame& f) { f.OnSaveLines(); } },
		{ ID_LINE_OPEN,				NEED_GRAPH,							[](CMainFrame& f) { f.OnOpenLines(); } },
		// Alt+D はマウスの位置、メニューからは最後に右クリックした位置の線を消す
		{ ID_LINE_DELETE,			NEED_GRAPH | NEED_LINE,
			[](CMainFrame& f)
			{
				HsUi().IsAltDown() ? f.GetGraph().DeleteLinesAtCursor() : f.GetGraph().DeleteLinesAtContext();
			} },
		{ ID_LINE_DELETE_ALL,		NEED_GRAPH | NEED_LINE,
			[](CMainFrame& f) { f.GetGraph().DeleteAllLines(); } },
		{ ID_AUTOLINE,				NEED_GRAPH,							[](CMainFrame& f) { f.OnAutoLine(false); } },
		{ ID_AUTOLINE_MULTI,		NEED_GRAPH,							[](CMainFrame& f) { f.OnAutoLineMulti(); } },
		{ ID_AUTOLINE_VALUE,		NEED_GRAPH,							[](CMainFrame& f) { f.OnAutoLine(true); } },
		// 画面の切り替え---------------------------------------------------------------------------
		{ ID_VIEW_INFO,				NEED_NONE,							[](CMainFrame& f) { f.SwitchView(VIEW_INFO); },
			[](CMainFrame& f) { return f.GetView() == VIEW_INFO; } },
		{ ID_VIEW_RESULT,			NEED_DATA,
			[](CMainFrame& f) { f.SwitchView(VIEW_RESULT); },
			[](CMainFrame& f) { return f.GetView() == VIEW_RESULT; } },
		{ ID_VIEW_GRAPH,			NEED_DATA,							[](CMainFrame& f) { f.SwitchView(VIEW_GRAPH); },
			[](CMainFrame& f) { return f.GetView() == VIEW_GRAPH; } },
		{ ID_VIEW_GRAPH_DUAL,		NEED_DATA,
			[](CMainFrame& f) { f.SwitchView(VIEW_GRAPH_DUAL); },
			[](CMainFrame& f) { return f.GetView() == VIEW_GRAPH_DUAL; } },
		{ ID_VIEW_GRAPH_COLUMNS,	NEED_DATA,
			[](CMainFrame& f) { f.SwitchView(VIEW_GRAPH_COLUMNS); },
			[](CMainFrame& f) { return f.GetView() == VIEW_GRAPH_COLUMNS; },
			[](CMainFrame& f) { return HsHasStationPosition(f.m_doc.GetData()); } },
		{ ID_VIEW_GRAPH_EXT,		NEED_DATA,
			[](CMainFrame& f) { f.SwitchView(VIEW_GRAPH_EXT); },
			[](CMainFrame& f) { return f.GetView() == VIEW_GRAPH_EXT; } },
		{ ID_VIEW_GRAPH_LINE_EXT,	NEED_DATA,
			[](CMainFrame& f) { f.SwitchView(VIEW_GRAPH_LINE_EXT); },
			[](CMainFrame& f) { return f.GetView() == VIEW_GRAPH_LINE_EXT; } },
		{ ID_VIEW_SEISMIC,			NEED_DATA,
			[](CMainFrame& f) { f.SwitchView(VIEW_SEISMIC); },
			[](CMainFrame& f) { return f.GetView() == VIEW_SEISMIC; },
			[](CMainFrame& f) { return f.m_pSeismic->HasStations(); } },
		{ ID_NEXT_PANE,				NEED_NONE,							[](CMainFrame& f) { f.ShowNextPane(); },
			nullptr,
			[](CMainFrame& f) { return f.GetView() == VIEW_GRAPH_DUAL || f.GetView() == VIEW_GRAPH_COLUMNS; } },
		// 表示-------------------------------------------------------------------------------------
		{ ID_VIEW_SETUP,			NEED_DATA,							[](CMainFrame& f) { f.OnSetup(); },
			nullptr,
			[](CMainFrame& f) { return IsGraphView(f.GetView()) || IsExtView(f.GetView()); } },
		{ ID_LIMIT_ENABLE,			NEED_DATA,							[](CMainFrame& f) { f.ToggleDispLimit(); },
			[](CMainFrame& f) { return f.m_doc.GetDispLimit().m_bEnable; } },
		{ ID_LIMIT_SETUP,			NEED_DATA,							[](CMainFrame& f) { f.OnSetupLimit(); } },
		{ ID_VIEW_PREVIOUS,			NEED_GRAPH,
			[](CMainFrame& f) { f.m_doc.RestorePrevious(); },
			nullptr,
			[](CMainFrame& f) { return f.m_doc.CanRestore(); } },
		{ ID_VIEW_ALL,				NEED_GRAPH,							[](CMainFrame& f) { f.m_doc.ShowAll(); } },
		{ ID_VIEW_LOCK_SCALE,		NEED_GRAPH,
			[](CMainFrame& f) { f.m_doc.SetLockScale(!f.m_doc.GetCfg().m_bLockScale); },
			[](CMainFrame& f) { return f.m_doc.GetCfg().m_bLockScale; } },
		{ ID_VIEW_AUTOSCALE,		NEED_GRAPH,							[](CMainFrame& f) { f.OnAutoScale(); } },
		{ ID_CLIP_RANGE,			NEED_GRAPH,							[](CMainFrame& f) { f.OnClipRange(); } },
		{ ID_VIEW_HORIZONTAL,		NEED_NONE,							[](CMainFrame& f) { f.ToggleHorizontal(); },
			[](CMainFrame& f) { return f.m_settings.m_bHorizontal; } },
		{ ID_DISPCH_SETUP,			NEED_RESULT,						[](CMainFrame& f) { f.OnSetupDispCh(); } },
		{ ID_VIEW_IGNORE_DELAY,		NEED_DATA,
			[](CMainFrame& f) { f.m_doc.SetDelayEnabled(!f.m_doc.IsDelayEnabled()); },
			[](CMainFrame& f) { return !f.m_doc.IsDelayEnabled(); } },
		{ ID_VIEW_TOOLBAR,			NEED_NONE,							[](CMainFrame& f) { f.ToggleToolBar(); },
			[](CMainFrame& f) { return f.GetToolBar()->IsShown(); } },
		{ ID_VIEW_STATUSBAR,		NEED_NONE,							[](CMainFrame& f) { f.ToggleStatusBar(); },
			[](CMainFrame& f) { return f.m_pStatus->IsShown(); } },
		// 解析-------------------------------------------------------------------------------------
		{ ID_STAT,					NEED_GRAPH | NEED_LINE,				[](CMainFrame& f) { f.OnStat(); } },
		{ ID_STAT_BETWEEN,			NEED_GRAPH | NEED_TWO_LINES,		[](CMainFrame& f) { f.OnStatBetween(); } },
		{ ID_STAT_ALTERNATE,		NEED_GRAPH,
			[](CMainFrame& f) { f.m_doc.Anal().bAlternate = !f.m_doc.Anal().bAlternate; },
			[](CMainFrame& f) { return f.m_doc.Anal().bAlternate; } },
		{ ID_STAT_RANGE,			NEED_GRAPH,							[](CMainFrame& f) { f.OnStatRange(); } },
		{ ID_CLIP_DATA,				NEED_GRAPH | NEED_ONE_LINE,			[](CMainFrame& f) { f.OnClipData(); } },
		{ ID_FILTER,				NEED_GRAPH,							[](CMainFrame& f) { f.OnFilter(); } },
		{ ID_FILTER_OPEN,			NEED_NONE,							[](CMainFrame& f) { f.OnOpenFilterList(); },
			[](CMainFrame& f) { return !f.m_doc.Anal().filterList.IsEmpty(); } },
		{ ID_FILTER_SETUP,			NEED_NONE,							[](CMainFrame& f) { f.OnSetupFilterList(); } },
		{ ID_FILTER_RUN,			NEED_DATA | NEED_FILTER,			[](CMainFrame& f) { f.RunFilterList(); } },
		{ ID_FILTER_ON_LOAD,		NEED_NONE,
			[](CMainFrame& f) { f.ToggleFilterOnLoad(); },
			[](CMainFrame& f) { return f.m_doc.Anal().bFilterLoad; } },
		{ ID_HIST2D,				NEED_GRAPH,							[](CMainFrame& f) { f.OnHist2D(); } },
		{ ID_VIEW_SHOW_SELECTED,	NEED_NONE,							[](CMainFrame& f) { f.ToggleShowSelected(); },
			[](CMainFrame& f) { return f.m_doc.Anal().bShowSelected; } },
		{ ID_SPECTRUM,				NEED_DATA,							[](CMainFrame& f) { f.OnSpectrum(); } },
		// イベント一覧-----------------------------------------------------------------------------
		{ ID_EVENT_LIST,			NEED_DATA,							[](CMainFrame& f) { f.OnEventList(); } },
		{ ID_EVENT_PREV,			NEED_GRAPH | NEED_EVENT,			[](CMainFrame& f) { f.JumpEvent(false); } },
		{ ID_EVENT_NEXT,			NEED_GRAPH | NEED_EVENT,			[](CMainFrame& f) { f.JumpEvent(true); } },
		// 演算処理---------------------------------------------------------------------------------
		{ ID_FORMULA_OPEN,			NEED_NONE,							[](CMainFrame& f) { f.OnOpenFormula(); },
			[](CMainFrame& f) { return f.m_doc.Anal().formula.IsValid(); } },
		{ ID_FORMULA_SETUP,			NEED_NONE,							[](CMainFrame& f) { f.OnSetupFormula(); } },
		{ ID_FORMULA_RUN,			NEED_FORMULA,						[](CMainFrame& f) { f.RunFormula(); } },
		{ ID_FORMULA_RECALC,		NEED_NONE,
			[](CMainFrame& f) { f.m_doc.Anal().bRecalcLoad = !f.m_doc.Anal().bRecalcLoad; },
			[](CMainFrame& f) { return f.m_doc.Anal().bRecalcLoad; } },
		{ ID_FORMULA_IN_RANGE,		NEED_GRAPH,
			[](CMainFrame& f) { f.m_doc.Anal().bCalcInRange = !f.m_doc.Anal().bCalcInRange; },
			[](CMainFrame& f) { return f.m_doc.Anal().bCalcInRange; } },
		// 複数区間解析、積算-----------------------------------------------------------------------
		{ ID_MULTI_OPEN,			NEED_NONE,							[](CMainFrame& f) { f.OnOpenMulti(); },
			[](CMainFrame& f) { return f.m_doc.Anal().multi.IsMulti(); } },
		{ ID_MULTI_EDIT,			NEED_NONE,							[](CMainFrame& f) { f.OnEditMulti(); } },
		{ ID_MULTI_RUN,				NEED_GRAPH | NEED_MULTI | NEED_LINE,	[](CMainFrame& f) { f.OnRunMulti(); } },
		{ ID_INTEG_OPEN,			NEED_NONE,							[](CMainFrame& f) { f.OnOpenInteg(); },
			[](CMainFrame& f) { return f.m_doc.Anal().idc.IsValid(); } },
		{ ID_INTEG_CLOSE,			NEED_IDC,							[](CMainFrame& f) { f.OnCloseInteg(); } },
		{ ID_INTEG_RUN,				NEED_GRAPH | NEED_IDC | NEED_LINE,	[](CMainFrame& f) { f.OnRunInteg(); } },
		// 一括処理、ファイルの追加-----------------------------------------------------------------
		{ ID_BATCH_CONVERT,			NEED_NONE,							[](CMainFrame& f) { f.OnBatchConvert(); } },
		{ ID_BATCH_PICKUP,			NEED_NONE,							[](CMainFrame& f) { f.OnBatchPickup(); } },
		{ ID_BATCH_CUT,				NEED_NONE,							[](CMainFrame& f) { f.OnBatchCut(); } },
		{ ID_MARGE_FILE,			NEED_DATA,							[](CMainFrame& f) { f.OnMargeFile(); } },
		{ ID_APPEND_FILE,			NEED_DATA,							[](CMainFrame& f) { f.OnAppendFile(); } },
		{ ID_APPEND_FILES,			NEED_DATA,							[](CMainFrame& f) { f.OnAppendFiles(); } },
		{ ID_APPEND_BY_TIME,		NEED_NONE,							[](CMainFrame& f) { f.OnAppendByTime(); } },
		// データの編集-----------------------------------------------------------------------------
		{ ID_DELETE_RANGE,			NEED_GRAPH,							[](CMainFrame& f) { f.OnDeleteRange(); },
			nullptr,
			[](CMainFrame& f) { return f.CanDeleteRange(); } },
		{ ID_ADD_BLANK,				NEED_DATA,							[](CMainFrame& f) { f.OnAddBlank(); } },
		{ ID_ADD_CHANNEL,			NEED_DATA,							[](CMainFrame& f) { f.OnAddChannel(); } },
		{ ID_REMOVE_NODATA,			NEED_DATA,							[](CMainFrame& f) { f.OnRemoveNoData(); } },
		{ ID_CHANNEL_EXT,			NEED_DATA,							[](CMainFrame& f) { f.OnChannelExt(); },
			nullptr,
			[](CMainFrame& f) { return f.GetExtChannel() >= 0; } },
		// その他-----------------------------------------------------------------------------------
		{ wxID_ABOUT,				NEED_NONE,							[](CMainFrame& f) { f.OnAbout(); } },
		{ ID_PLUGIN_INFO,			NEED_NONE,							[](CMainFrame& f) { f.OnPluginInfo(); } },
		{ ID_HELP_MANUAL,			NEED_NONE,							[](CMainFrame& f) { f.OnHelp(); } },
	};
	nCount = sizeof(COMMANDS) / sizeof(COMMANDS[0]);
	return COMMANDS;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::FindCommand
// [機能]	コマンドの表から、IDの行を探す
// [引数]	nId	: メニューのID
// [戻値]	行。表になければ nullptr
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
const CMainFrame::SCommand* CMainFrame::FindCommand(int nId)
{
	size_t			nCount		= 0;
	const SCommand*	pCommands	= GetCommands(nCount);
	for (size_t i = 0; i < nCount; ++i)
	{
		if (pCommands[i].nId == nId)
		{
			return &pCommands[i];
		}
	}
	return nullptr;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::GetCommandState
// [機能]	今の状態を、満たしている使える条件で表す
// [引数]	なし
// [戻値]	NEED_* の組み合わせ
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
unsigned CMainFrame::GetCommandState()
{
	const EViewType	eView	= GetView();
	const bool		bData	= m_doc.HasData();
	const int64_t	nLines	= m_doc.GetLines().GetSize();
	const CAnalysisState&	anal	= m_doc.Anal();
	unsigned		nState	= NEED_NONE;
	const auto		Set		= [&nState](unsigned nNeed, bool bOn) { nState |= bOn ? nNeed : NEED_NONE; };
	Set(NEED_DATA, bData);
	Set(NEED_GRAPH, bData && IsGraphView(eView));
	Set(NEED_RESULT, bData && eView == VIEW_RESULT);
	Set(NEED_EXT, bData && IsExtView(eView));
	Set(NEED_LINE, nLines > 0);
	Set(NEED_ONE_LINE, nLines == 1);
	Set(NEED_TWO_LINES, nLines > 1);
	Set(NEED_STAT, !anal.stat.IsEmpty());
	Set(NEED_FORMULA, anal.formula.IsValid());
	Set(NEED_MULTI, anal.multi.IsMulti());
	Set(NEED_IDC, anal.idc.IsValid());
	Set(NEED_FILTER, !anal.filterList.IsEmpty());
	Set(NEED_EVENT, !anal.event.aEvent.IsEmpty());
	return nState;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::BindCommands
// [機能]	コマンドの表と履歴の項目に処理を割り当て、F6のキー、説明の欄、詳細グラフの通知も割り当てる
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::BindCommands()
{
	// コマンドの表---------------------------------------------------------------------------------
	size_t			nCount		= 0;
	const SCommand*	pCommands	= GetCommands(nCount);
	for (size_t i = 0; i < nCount; ++i)
	{
		const int	nId		= pCommands[i].nId;
		const auto	pfnRun	= pCommands[i].pfnRun;
		// メニューの表示が古くてもキー操作が来るので、実行する前にも確かめる
		Bind(wxEVT_MENU, [this, nId, pfnRun](wxCommandEvent&) { if (IsCommandEnabled(nId)) { pfnRun(*this); } }, nId);
		Bind(wxEVT_UPDATE_UI, &CMainFrame::OnUpdateUI, this, nId);
	}
	// 履歴の項目-----------------------------------------------------------------------------------
	for (int n = 0; n < HISTORY_COUNT; ++n)
	{
		for (int i = 0; i < HISTORY_MAX; ++i)
		{
			const EHsHistory	eKind	= static_cast<EHsHistory>(n);
			const int			nId		= HsHistoryId(eKind, i);
			Bind(wxEVT_MENU, [this, nId, eKind, i](wxCommandEvent&)
			{
				if (IsCommandEnabled(nId))
				{
					OpenHistory(eKind, static_cast<size_t>(i));
				}
			}, nId);
			Bind(wxEVT_UPDATE_UI, &CMainFrame::OnUpdateUI, this, nId);
		}
	}
	// F6 で2面の上下を移る-------------------------------------------------------------------------
	wxAcceleratorEntry	accel(wxACCEL_NORMAL, WXK_F6, ID_NEXT_PANE);
	SetAcceleratorTable(wxAcceleratorTable(1, &accel));
	// メニューと通知-------------------------------------------------------------------------------
	// メニューの項目を選んでいる間は、説明の欄を全幅にする
	Bind(wxEVT_MENU_HIGHLIGHT, [this](wxMenuEvent& event) { m_pStatus->SetWide(true); event.Skip(); });
	Bind(wxEVT_MENU_CLOSE, [this](wxMenuEvent& event) { m_pStatus->SetWide(false); event.Skip(); });
	// 地震波形の右クリックの通知
	Bind(wxEVT_MENU, [this](wxCommandEvent&) { ShowSeismicPopup(); }, ID_SEISMIC_POPUP);
	// 詳細グラフの右クリックの通知
	Bind(wxEVT_MENU, [this](wxCommandEvent& event)
	{
		if (CExtGraphView* pView = dynamic_cast<CExtGraphView*>(event.GetEventObject()))
		{
			ShowExtGraphPopup(*pView);
		}
	}, ID_EXTGRAPH_POPUP);
	// 無効のままの項目はキー操作も届かないので、メニューを開かなくても状態を合わせる
	Bind(wxEVT_IDLE, [this](wxIdleEvent& event) { DoMenuUpdates(); event.Skip(); });
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::IsCommandEnabled
// [機能]	コマンドが今使えるか調べる
// [引数]	nId	: メニューのID
// [戻値]	true:使える、false:使えない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CMainFrame::IsCommandEnabled(int nId)
{
	wxUpdateUIEvent	event(nId);
	OnUpdateCommand(event);
	return !event.GetSetEnabled() || event.GetEnabled();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OnUpdateUI
// [機能]	メニューとツールバーの項目の状態を更新する
// [引数]	event	: 状態の更新のイベント
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::OnUpdateUI(wxUpdateUIEvent& event)
{
	OnUpdateCommand(event);
	// ツールバーの選択中のボタンは、使えなくしても色が付いたまま描かれるので、選択も外して灰色にする。
	// 使えるようになれば、次の更新で選択中に戻る
	if (event.GetEventObject() == GetToolBar() && event.IsCheckable() && event.GetSetEnabled() && !event.GetEnabled())
	{
		event.Check(false);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OnUpdateCommand
// [機能]	コマンドの表に従って、使えるかどうかと、選択の印を決める
// [引数]	event	: 状態の更新のイベント。ID はメニューのID
// [戻値]	なし
// [備考]	処理の途中と印刷プレビュー中は、全部使えなくする。表と履歴にないIDは使える
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::OnUpdateCommand(wxUpdateUIEvent& event)
{
	if (IsLocked())		// 処理の途中の操作でデータが変わらないようにする
	{
		event.Enable(false);
		return;
	}
	const int		nId		= event.GetId();
	const SCommand*	pCmd	= FindCommand(nId);
	const int		eKind	= HsHistoryKind(nId);
	const unsigned	nNeed	= pCmd ? pCmd->nNeed : eKind >= 0 ? HISTORY_NEED[eKind] : NEED_NONE;
	// 処理の途中で使えなくしたコマンドを、必ず元に戻すため、条件がなくても Enable を呼ぶ
	event.Enable((GetCommandState() & nNeed) == nNeed && (!pCmd || !pCmd->pfnEnable || pCmd->pfnEnable(*this)));
	if (pCmd && pCmd->pfnCheck)
	{
		event.Check(pCmd->pfnCheck(*this));
	}
}
