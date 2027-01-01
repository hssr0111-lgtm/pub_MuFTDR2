#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	MainFrame.h
//	目的		:	メインウィンドウ。メニューの処理と、文書の変更を各画面へ配る
//	作成		:	2026/12/22	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <wx/frame.h>

#include "AppSettings.h"
#include "CommandIds.h"
#include "DataViews.h"
#include "ExtGraphView.h"
#include "GraphView.h"
#include "Printing.h"
#include "SeismicView.h"
#include "SetupExtGraphDlg.h"
#include "SetupGraphDlg.h"
#include "core/HsAutoLine.h"
#include "doc/MuFTDRDoc.h"
#include "lib/HsMeas/HsDataEdit.h"
#include "lib/HsMeas/HsSaveTmd.h"

class CHsPreviewPanel;
class CHsStatusBar;
class wxMenu;
class wxPanel;
class wxSimplebook;
class wxSplitterWindow;

//---------------------------------------------------------------------------------------------------------------------
//	目的:	画面の種類。ページの番号でもある
//---------------------------------------------------------------------------------------------------------------------
enum EViewType
{
	VIEW_INFO,				// 情報
	VIEW_RESULT,			// 結果
	VIEW_GRAPH,				// グラフ1面
	VIEW_GRAPH_DUAL,		// グラフ2面
	VIEW_GRAPH_EXT,			// 詳細グラフ
	VIEW_GRAPH_LINE_EXT,	// 読取り線詳細グラフ
	VIEW_SEISMIC,			// 地震波形
	VIEW_GRAPH_COLUMNS,		// 地震用の横分割
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CMainFrameクラス、メインウィンドウ。メニューの処理と、文書の変更を各画面へ配る
// [備考]	グラフ設定の画面、詳細グラフの設定の画面、文書からの通知の受け口と、設定の持ち主を兼ねる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CMainFrame : public wxFrame, public IAppSettingsOwner, private IGraphCfgTarget, private IExtGraphCfgTarget,
	private IDocListener
{
public:
	//	strIniPath が空なら、設定を読み書きしない
	explicit CMainFrame(const wxString& strIniPath);
	~CMainFrame() override;

	// MainFrame.cpp--------------------------------------------------------------------------------
	bool				IsAdvancedEdit() const	{ return m_bAdvanced;	}
	//	選べない画面は無視する
	void				SwitchView(EViewType eView);
	// 表示中の画面
	EViewType			GetView() const;
	//	通常グラフ(読み取り線や範囲のコマンドが使える画面)か
	static bool			IsGraphView(EViewType eView)
	{
		return eView == VIEW_GRAPH || eView == VIEW_GRAPH_DUAL || eView == VIEW_GRAPH_COLUMNS;
	}
	//	詳細グラフか
	static bool			IsExtView(EViewType eView)		{ return eView == VIEW_GRAPH_EXT || eView == VIEW_GRAPH_LINE_EXT;	}
	// 文書と各画面の参照
	CMuFTDRDoc&			GetDoc()			{ return m_doc;			}
	//	操作中の面。番号は文書の GRAPH_*
	CGraphView&			GetGraph()				{ return *m_apGraph[m_doc.GetActiveGraph()];	}
	CGraphView&			GetGraph(int nGraph)	{ return *m_apGraph[nGraph];					}
	wxSplitterWindow&	GetSplitter()			{ return *m_pSplitter;							}
	CResultView&		GetResult()			{ return *m_pResult;	}
	CInfoView&			GetInfo()			{ return *m_pInfo;		}
	CSeismicView&		GetSeismic()		{ return *m_pSeismic;	}
	CAppSettings&		GetSettings() override	{ return m_settings;	}
	//	メニューの処理のうち、値を選んだ後の部分。オートスケール、表示範囲のクリップ、表示チャンネル
	void				AutoScale(const bool* abSelect);
	void				ClipDispRange(int64_t nStep);
	void				SetDispTags(const CHsStringArray& aTags);
	//	現在の画面の「コピー」「全コピー」
	void				Copy();
	void				CopyAll();
	//	ウィンドウの位置と大きさを含めて保存する
	void				SaveSettings();

	// MainFrameFile.cpp----------------------------------------------------------------------------
	//	失敗したら理由を知らせ、前の表示を保つ
	bool				OpenFile(const wxString& strPath);
	//	順に全部開く(最後のものが残る)。開けた最後のファイルを返し、なければ空
	wxString			OpenFiles(const wxArrayString& astrPath);
	//	2つ目の起動から渡されたファイルを開く。strPath が空なら、前面に出るだけ
	void				OpenFromOtherInstance(const wxString& strPath);
	//	ドロップされたファイルを開く。設定の画面などを開いている間は開かない
	void				OpenDropped(const wxString& strPath);
	//	履歴と設定ファイルの読込。失敗したら false
	void				OpenHistory(EHsHistory eKind, size_t nIndex);
	bool				LoadDispLimit(const wxString& strPath);
	bool				LoadDispTags(const wxString& strPath);
	bool				ApplyCfgFile(const wxString& strPath);		// 履歴の .cfg をすぐに反映する

	// MainFrameTextCfg.cpp-------------------------------------------------------------------------
	//	画面から1つのファイルを開く。テキストが読めなければ、読込設定の作成を勧める
	bool				OpenFromUi(const wxString& strPath);
	//	「CSV の読込設定を作る」のイベント
	void				OnTextCfg();
	//	読込設定を作る画面を開き、保存したらファイルを開く。開けば true
	bool				RunTextCfg(const wxString& strPath);
	//	読込設定の作成を勧められるファイルか
	bool				CanMakeTextCfg(const wxString& strPath) const;

	// MainFrameSave.cpp----------------------------------------------------------------------------
	//	変更があれば、保存するかを聞く。false なら元の操作をやめる
	bool				ConfirmSaveChanges();
	//	保存。取消と失敗は false
	bool				Save();
	// 名前を付けて保存、テキストで保存、表示範囲を保存
	bool				SaveAs();
	void				SaveText();
	void				SaveDisplayRange();
	//	現在表示範囲を保存設定
	void				SetSaveRange();
	// 貼り付け
	void				Paste();
	//	計測周波数の設定画面を開く
	void				SetupMeasFreq();

	// MainFrameLine.cpp----------------------------------------------------------------------------
	// 読み取り線の読込と保存、等間隔の追加、移動の設定
	bool				LoadReadLines(const wxString& strPath);
	bool				SaveReadLines(const wxString& strPath);
	bool				AddMultiLines(int64_t nOffset, int64_t nRange, int64_t nStep);
	void				SetJump(EHsJumpType eType, int64_t nOffset);

	// MainFrameGraph.cpp---------------------------------------------------------------------------
	//	nViewMode は HS_EXT_VIEW_NORMAL か HS_EXT_VIEW_READLINE
	CExtGraphView&		GetExtGraph(int nViewMode)	{ return *m_apExtGraph[nViewMode == HS_EXT_VIEW_READLINE ? 1 : 0];	}
	//	詳細グラフの時間軸の開始位置の上書き。負なら、最後に操作した通常グラフの表示開始位置
	int64_t				GetExtStartOverride() const	{ return m_nExtStart;	}
	//	全域印刷。通常グラフの面ごと
	bool				IsPrintAll(int nGraph) const	{ return m_abPrintAll[nGraph];	}
	// 表示中の画面に印刷するものがあるか
	bool				CanPrint()
	{
		return GetView() == VIEW_INFO ? m_pInfo->HasGrid()
			: m_doc.HasData() && (GetView() != VIEW_SEISMIC || m_pSeismic->HasFigure());
	}
	//	表示中の画面の印刷の内容。印刷するものがない画面は nullptr。呼び出し元が破棄する
	CHsPrintout*		NewPrintout();
	//	印刷(bPreview なら印刷プレビュー)
	void				Print(bool bPreview);
	// プリンターの設定の画面を開く
	void				SetupPrinter();
	//	図としてコピー
	void				CopyPicture();
	void				SaveSvg();				// 表示中の詳細グラフか地震波形を SVG のファイルに保存する

	// MainFrameAnalysis.cpp------------------------------------------------------------------------
	// 演算式の読込。失敗したら false
	bool				LoadFormula(const wxString& strPath);
	//	演算処理。式がなければ何もしない
	void				RunFormula();
	//	フィルター設定(.flc)を読む。読めなければ知らせて false
	bool				LoadFilterList(const wxString& strPath);
	// フィルター設定の条件を順にかける。条件かデータがなければ何もしない
	void				RunFilterList();

private:
	// MainFrame.cpp--------------------------------------------------------------------------------
	// グラフの画面の通知と、ウィンドウの操作の割り当て
	void				BindWindowEvents();
	// 前回のウィンドウの位置と大きさに戻す
	void				RestoreWindow();
	// タイトルの変更の印(*)を付け直す
	void				UpdateTitle();
	// ステータスバーにチャンネル数とステップ数を表示する
	void				ShowDataSize();
	// 文書の変更の通知。nWhat は DOC_* の組み合わせ
	void				OnDocChanged(unsigned nWhat) override;
	void				UpdateViews(unsigned nWhat);		// 変更の内容を各画面に伝える
	//	データの変更に、横分割の配置を合わせる
	void				FollowColumns(unsigned nWhat);
	//	横分割を、まだか古ければ配置する。pParent は進捗の窓の親。できなければ理由を知らせて false
	bool				ArrangeColumns(wxWindow* pParent);
	void				UpdateColumnViews();				// 使う列だけを表示する
	CMuFTDRDoc*			GetSeismicDoc() override			{ return &m_doc;	}
	bool				ApplySeismic(const HsSeismicLayoutOption& option, wxWindow* pParent) override;
	//	地震波形の画面に変更を伝える。表示中で観測点がなくなったら、ほかの画面へ移る
	void				UpdateSeismic(unsigned nWhat);
	//	全部の面のスクロールバーを合わせて描き直す
	void				UpdateGraphs();
	//	全部の面を描き直す。曲線は、変わっていなければ前のものを使う
	void				RefreshGraphs();
	// グラフ設定の画面、詳細グラフの設定の画面からの呼び出し
	void				ApplyGraphCfg(const CHsLineChartCfgArray& cfg) override;
	wxString			AskGraphCfgPath(wxWindow* pParent, bool bSave) override;
	void				OnGraphCfgFile(const wxString& strPath) override;
	int					GetGraphFontSize() const override		{ return m_settings.m_nFontSize;	}
	void				SetGraphFontSize(int nSize) override;
	int					GetPrintFontSize() const override		{ return m_settings.m_nPrintFontSize;	}
	void				SetPrintFontSize(int nSize) override	{ m_settings.m_nPrintFontSize = nSize;	}
	int					GetClipFontSize() const override		{ return m_settings.m_nClipFontSize;	}
	void				SetClipFontSize(int nSize) override		{ m_settings.m_nClipFontSize = nSize;	}
	bool				IsGraphDelayCorrected() const override	{ return m_doc.IsDelayEnabled();	}
	HsDistanceOption	GetDistanceOption() const override		{ return m_settings.m_distance;		}
	void				SetDistanceOption(const HsDistanceOption& option) override
	{
		m_settings.m_distance = option;		// INI には、ほかの設定と同じく終了時に書く
		m_doc.SetDistanceOption(option);
	}
	//	処理の途中か、印刷プレビュー中。データを変えない
	bool				IsLocked() const		{ return m_bBusy || HasPreview();	}
	void				ToggleAdvancedEdit();
	void				ToggleSingle();
	void				ToggleToolBar();
	void				ToggleStatusBar();
	void				ShowNextPane();		// 2面の、もう一方の面へ。横分割は次の列へ
	void				ToggleDispLimit();
	void				ToggleHorizontal();
	void				ToggleShowSelected();
	// メニューのイベント
	void				OnSetup();
	void				OnAutoScale();
	void				OnClipRange();
	void				OnSetupLimit();
	void				OnSetupDispCh();
	void				OnAbout();
	void				OnPluginInfo();
	void				OnHelp();
	wxString			DataDir() const;		// ファイル選択の最初のフォルダー

	// MainFrameCommand.cpp-------------------------------------------------------------------------
	// コマンドと通知の割り当て
	void				BindCommands();
	// コマンドの表
	struct SCommand;
	static const SCommand*	GetCommands(size_t& nCount);
	static const SCommand*	FindCommand(int nId);		// 表になければ nullptr
	//	今の状態が満たしている、使える条件
	unsigned			GetCommandState();
	// メニューの項目の状態を更新するイベント
	void				OnUpdateUI(wxUpdateUIEvent& event);
	void				OnUpdateCommand(wxUpdateUIEvent& event);
	// コマンドが今使えるか
	bool				IsCommandEnabled(int nId);

	// MainFrameMenu.cpp----------------------------------------------------------------------------
	// メニューバーの作成
	void				CreateMenu();
	//	bBar ならメニューバー用で、履歴は m_apHistoryMenu を使う
	wxMenu*				CreateLanguageMenu();		// 表示の言語
	wxMenu*				CreateLineMenu(bool bBar);
	// 履歴の項目をメニューに追加する
	void				AppendHistory(wxMenu& menu, EHsHistory eKind);
	// 履歴を持つサブメニューを作る。呼び出し元が破棄する
	wxMenu*				CreateHistoryMenu(EHsHistory eKind);
	// メニューバーの履歴を作り直す
	void				RefreshHistoryMenus();
	// 保存の項目と「その他」のメニュー
	static void			AppendSaveItems(wxMenu& menu);
	static wxMenu*		CreateOtherMenu();
	// 「その他」の編集の項目を追加する
	static void			AppendEditItems(wxMenu& menu);
	// 右クリックの「ファイル」「表示」のサブメニューを作る
	wxMenu*				CreateFileMenu();
	wxMenu*				CreateViewMenu();
	//	アイコンと説明文を付けて、右クリックメニューを出す
	void				ShowPopup(wxWindow& window, wxMenu& menu);
	// 各画面の右クリックメニュー
	void				ShowGraphPopup();
	void				ShowResultPopup();
	void				ShowInfoPopup();
	void				ShowExtGraphPopup(CExtGraphView& view);
	void				ShowSeismicPopup();
	// 表示と印刷の項目を追加する
	static void			AppendViewItems(wxMenu& menu, const char* pszDual);
	static void			AppendPrintItems(wxMenu& menu);
	// 演算処理と複数区間解析の項目を追加する
	static void			AppendFormulaItems(wxMenu& menu, bool bCalcRange);
	static void			AppendFilterItems(wxMenu& menu);
	static void			AppendMultiItems(wxMenu& menu);
	//	bBar ならメニューバー用(旧版は「開く」の表記が違う)
	static void			AppendIntegItems(wxMenu& menu, bool bRun, bool bBar);
	// 解析、複数区間解析、特殊積算のサブメニューを作る
	wxMenu*				CreateStatMenu();
	wxMenu*				CreateMultiMenu();
	wxMenu*				CreateIntegMenu(bool bRun, bool bBar = false);

	// MainFrameFile.cpp----------------------------------------------------------------------------
	//	ウィンドウへのファイルのドロップを受け付ける
	void				AcceptDrop();
	//	開いているファイルか
	bool				IsOpenedFile(const wxString& strPath) const;
	// メニューのイベント
	void				Reopen();
	void				OnOpen();
	//	データを読み込む。変更の確認は呼び出し元で済ませる。bReload は再読込
	bool				LoadDataFile(const wxString& strPath, bool bReload = false);
	//	前のデータを消して読み込む。bExists はファイルがあるか。終わるまで処理中の印を立てる
	EHsImportResult		ReadDataFile(const wxString& strFull, bool bExists);
	//	履歴の自動追加の条件を読む。eKind は HISTORY_ARC、ARM、ARN
	bool				LoadAutoCond(EHsHistory eKind, const wxString& strPath);
	//	設定の履歴を変えて、メニューバーの履歴を作り直す
	void				AddHistory(EHsHistory eKind, const wxString& strPath);
	void				RemoveHistory(EHsHistory eKind, size_t nIndex);

	// MainFrameSave.cpp----------------------------------------------------------------------------
	//	入力中のセルと欄を確定する
	void				CommitEdits();
	// TMD形式で保存する
	bool				SaveTmd(const wxString& strPath, EHsTmdMagic eMagic, int32_t nCompress);
	//	進捗を表示して書き込む。strFull は絶対パス。失敗は知らせる
	bool				WriteTmd(const wxString& strFull, const HsTmdSaveOption& option);
	//	欄に入らない文字があれば、続けるか聞く
	bool				ConfirmTmdText(EHsTmdMagic eMagic);
	// 保存で情報が失われる場合に確かめ、保存の失敗の理由を表示する
	bool				ConfirmLoss(const wxString& strPath, const HsTmdSaveOption& option);
	//	周波数ごとの表を引き伸ばす保存と編集の前に、大きさを示して続けるか聞く。引き伸ばさなければ true
	bool				ConfirmSaveExpand(const HsTmdSaveOption& option);
	bool				ConfirmAppendExpand(const CHsDataMF& add);
	void				ReportSaveError(EHsSaveResult eResult, const wxString& strPath);
	//	保存先を聞く。取消は空。nFilter は0から
	wxString			AskTmdPath(const char* pszTitle, int& nFilter);

	// MainFrameLine.cpp----------------------------------------------------------------------------
	void				OnAddMulti();
	void				OnJumpSetup();
	void				OnOpenLines();
	void				OnSaveLines();
	// 読み取り線の自動追加のイベント。bValue が true なら指定値
	void				OnAutoLine(bool bValue);
	void				OnAutoLineMulti();
	//	検索や削除を始める位置。「現在位置」が必要でマウスがグラフの外なら false
	bool				GetAutoLineStart(bool bFromCursor, int64_t& nFrom);
	// 追加した読み取り線を画面に反映する
	void				ShowAutoLines();
	//	指定位置より後の読み取り線を消す
	void				DeleteAutoLines(int64_t nFrom);
	// 自動追加の検索の結果を反映するか、知らせる
	void				ShowAutoLineResult(EHsAutoLineResult eResult);

	// MainFrameEvent.cpp---------------------------------------------------------------------------
	// イベント一覧の条件を聞いて作る
	void				OnEventList();
	//	一覧の表の行 nRow の区間を、グラフの画面に表示する
	void				GoToEvent(int64_t nRow);
	//	表示範囲の次(bNext)か前のイベントへ移る
	void				JumpEvent(bool bNext);

	// MainFrameSpectrum.cpp------------------------------------------------------------------------
	// スペクトルの画面を開く
	void				OnSpectrum();

	// MainFrameEdit.cpp----------------------------------------------------------------------------
	// ファイルのマージのイベント
	void				OnMargeFile();
	bool				CanDeleteRange() const;		// 表示範囲の削除が選べるか
	// データの編集のイベント
	void				OnDeleteRange();
	void				OnAddBlank();
	void				OnAddChannel();
	void				OnRemoveNoData();
	//	拡張情報の対象のチャンネル。チャンネル情報の表で選んでいるものがなければ -1
	int					GetExtChannel();
	void				OnChannelExt();
	// データの編集の失敗の理由を表示する
	void				ReportEditError(EHsEditResult eResult);

	// MainFrameGraph.cpp---------------------------------------------------------------------------
	// 詳細グラフの画面の作成
	void				CreateExtGraphs(const wxString& strIniPath);
	//	詳細グラフを表示し直す。データの値や名前が変わったときは bData を true にする
	void				UpdateExtGraphs(bool bData = false);
	//	詳細グラフの開始位置の上書きをやめて、既定の .grp を読み直す
	void				ReloadExtGraphs();
	//	表示中の詳細グラフの設定を開く
	void				SetupExtGraph();
	// 詳細グラフの設定(.grp)を読み込む
	void				OpenExtHistory(const wxString& strPath);
	wxString			AskExtGraphPath(wxWindow* pParent, bool bSave) override;
	void				OnExtGraphFile(const wxString& strPath, bool bLoaded) override;
	//	開いている印刷プレビュー。なければ nullptr
	CHsPreviewPanel*	FindPreview() const;
	bool				HasPreview() const	{ return FindPreview() != nullptr;	}
	void				TogglePrintAll();

	// MainFrameAnalysis.cpp------------------------------------------------------------------------
	// 解析のイベント
	void				OnCopyStat();
	void				OnStat();
	void				OnStatBetween();
	void				OnStatRange();
	void				OnClipData();
	void				OnFilter();
	void				OnHist2D();
	void				OnOpenFormula();
	void				OnSetupFormula();
	void				OnOpenFilterList();
	// 前回のフィルターの条件を戻す。変えたときは保存する
	void				RestoreFilterList();
	void				SaveFilterList();
	void				ToggleFilterOnLoad();
	void				OnSetupFilterList();
	void				OnOpenMulti();
	void				OnEditMulti();
	void				OnRunMulti();
	void				OnOpenInteg();
	void				OnCloseInteg();
	void				OnRunInteg();
	//	区間の統計を取る
	EHsAnalResult		RunStat(const CHsStatSegmentArray& aSegment);

	// MainFrameBatch.cpp---------------------------------------------------------------------------
	//	一括処理(開いている文書は使わない。抽出のタグの選択だけは文書から)
	void				OnBatchConvert();
	void				OnBatchPickup();
	void				OnBatchCut();
	// ファイルの追加のイベント
	void				OnAppendFile();
	void				OnAppendFiles();
	//	開始日時を合わせて、選んだファイルを1つにまとめる。開いているデータがあれば、最初の1つにする
	void				OnAppendByTime();

	// 起動直後と読込の前の表示
	static constexpr char	UNTITLED[]	= "無題 - MuFTDR2";	// データがないときのタイトル
	static constexpr char	IDLE_TEXT[]	= "ﾚﾃﾞｨ";			// ステータスバーの待機中の表示

	CAppSettings		m_settings;	// アプリの設定
	CMuFTDRDoc			m_doc;		// 表示中の文書
	// 子ウィンドウはwxが破棄する
	wxSimplebook*		m_pBook		= nullptr;		// 画面を切り替える入れ物
	CInfoView*			m_pInfo		= nullptr;		// 情報の画面
	CResultView*		m_pResult	= nullptr;		// 結果の画面
	wxSplitterWindow*	m_pSplitter	= nullptr;		// 2面の上下
	CGraphView*			m_apGraph[GRAPH_COUNT]	= {};	// グラフの面
	wxPanel*			m_pColumns	= nullptr;		// 横分割の列を並べる窓
	CExtGraphView*		m_apExtGraph[2]	= {};			// 詳細、読取り線詳細
	CSeismicView*		m_pSeismic	= nullptr;		// 地震波形の画面
	// 詳細グラフの2つの表示で共有する
	int					m_nExtTimeMode	= HS_TIME_MODE_PERCENT;	// 詳細グラフの時間軸の表し方
	int64_t				m_nExtStart		= -1;					// 詳細グラフの開始位置の上書き。負はなし
	CHsPrintSettings	m_printSettings;				// 起動中だけ保つ
	bool				m_abPrintAll[GRAPH_COUNT]	= {};	// 全域印刷。INIに保存しない
	bool				m_bSplitHalf	= false;	// 2面を一度表示して、上下を半分にした
	wxMenu*				m_apHistoryMenu[HISTORY_COUNT]	= {};		// メニューバーのサブメニュー

	bool				m_abAutoScale[HS_CHART_SERIES]	= {};	// オートスケールの対象の選択
	bool				m_bIncludeFixed	= true;		// コピーに行列名を含む
	EHsJumpType			m_eJumpType		= EHsJumpType::Center;	// 読み取り線の移動先の画面内の位置
	int64_t				m_nJumpOffset	= 0;					// 読み取り線の移動のオフセット
	int					m_nAddOffset	= 0;		// 等間隔で追加の前回の値
	int					m_nAddRange		= 0;		// 等間隔で追加の前回の範囲。0は最後まで
	int					m_nAddStep		= 1;		// 等間隔で追加の前回の間隔
	bool				m_bBusy			= false;	// 読込や解析の途中
	bool				m_bOfferTextCfg	= false;	// 読めなければ、読込設定の作成を勧める
	wxString			m_strTextCfg;					// 読込設定を作るファイル。なければ空
	// 以下は起動中だけ保つ
	CHsScaleDataArray	m_aPickupCh;				// 一括データ抽出のチャンネル
	HsAutoLineCond		m_autoCond;					// 自動追加の条件(前回の値)
	HsAutoLineCond		m_autoValueCond;			// 自動追加(指定値)の条件
	CHsAutoLineCondArray	m_aAutoMulti;			// 自動追加(連続)の条件
	int					m_nNoDataCh		= -1;		// 欠測データ除去の前回のチャンネル。-1は未指定
	double				m_dNoData		= 0.0;		// 欠測データ除去の前回の欠測の値
	bool				m_bAdvanced		= false;	// 拡張編集モード。起動中だけ保つ
	bool				m_bForceCopy	= false;	// コピーしてから開く。起動中だけ保つ
	CHsStatusBar*		m_pStatus		= nullptr;	// 破棄はwxが行う
	wxRect				m_rcNormal;					// 最大化していないときの位置と大きさ
};
