#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	Progress.h
//	目的		:	時間のかかる処理の進捗と中止。すぐ終わる処理では画面を出さない。
//					画面は旧版の CHsProgressWnd(1段)と CHsMultiProgressWnd(複数段)に合わせる
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <wx/scopedptr.h>
#include <wx/stopwatch.h>
#include <wx/string.h>

#include "UiHost.h"
#include "lib/HsMisc/HsProgress.h"

class wxButton;
class wxDialog;
class wxStaticText;
class wxWindow;
class wxWindowDisabler;
class CHsProgressBar;

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsProgressWndクラスの宣言、進捗の窓
// [備考]	経過時間、段ごとの状況の文と「n / 最大 (%)」と棒、中止ボタンを表示する
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsProgressWnd
{
public:
	static constexpr int	MAX_ROWS	= 3;	// 段の数の上限

	//	bPercent なら経過時間に1段目の%を付ける(旧版の1段の窓)。nTextLen は状況の文の幅(文字数)
	CHsProgressWnd(wxWindow* pParent, const wxString& strTitle, int nRows, bool bPercent, int nTextLen);
	//	親を操作できる状態に戻してから閉じる
	~CHsProgressWnd();
	CHsProgressWnd(const CHsProgressWnd&)				= delete;
	CHsProgressWnd& operator=(const CHsProgressWnd&)	= delete;

	//	描き直す時刻なら true。行の内容はこのときだけ設定すればよい
	bool	IsUpdateTime() const;
	// 段 nRow の文と進み具合を設定する
	void	SetRow(int nRow, const wxString& strText, int64_t nDone, int64_t nTotal);
	//	描き直して、中止ボタンなどの入力を受け付ける
	void	Refresh();
	bool	IsCanceled() const		{ return m_bCanceled;	}	// 中止が指示されたか

private:
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	1段分のコントロール
	//-----------------------------------------------------------------------------------------------------------------
	struct SRow
	{
		wxStaticText*	m_pText;	// 状況の文
		wxStaticText*	m_pStat;	// 「n / 最大 (%)」の文
		CHsProgressBar*	m_pBar;		// 進み具合の棒
	};

	wxDialog*						m_pDialog;						// 進捗の窓。デストラクターで破棄する
	wxScopedPtr<wxWindowDisabler>	m_pDisabler;					// 親などの他の窓を操作できないようにする
	wxStaticText*					m_pTime;						// 経過時間の文
	SRow							m_aRow[MAX_ROWS]	= {};		// 段ごとのコントロール
	int								m_nRows;						// 使う段の数
	bool							m_bPercent;						// true:経過時間に1段目の%を付ける
	bool							m_bCanceled			= false;	// true:中止が指示された
	int								m_nPercent			= 0;		// 1段目
	wxStopWatch						m_watch;			// 経過時間
	wxStopWatch						m_refresh;			// 前に描き直してから
};

//	周波数の違うデータを一番高い周波数の表に引き伸ばす前に、今と後の大きさ [byte] を示して、続けるか聞く。
//	bSave なら保存の場合の説明を加える
bool	HsConfirmExpand(wxWindow* pParent, int64_t nNow, int64_t nExpanded, bool bSave);

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CProgressBoxクラスの宣言、処理の進捗を必要になったときに窓で表示する
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CProgressBox : public IHsProgress
{
public:
	//	fnHook は CUiHost の進捗の関数。試験で中止するときに使う
	CProgressBox(wxWindow* pParent, const wxString& strTitle, const wxString& strText,
		bool (CUiHost::*fnHook)(int64_t, int64_t))
		: m_pParent(pParent), m_strTitle(strTitle), m_strText(strText), m_fnHook(fnHook) {}
	CProgressBox(const CProgressBox&)				= delete;
	CProgressBox& operator=(const CProgressBox&)	= delete;

	//	段に分ける処理(統計、積算)の内容。次の OnProgress で表示する
	void	OnStage(const HsProgressStage& stage) override	{ m_stage = stage; m_bStage = true;	}
	// 進捗を表示する。false は中止
	bool	OnProgress(int64_t nDone, int64_t nTotal) override;
	// 周波数ごとの表を引き伸ばしてよいか聞く
	bool	OnExpand(int64_t nNow, int64_t nExpanded) override
	{
		return m_bExpandOk || HsConfirmExpand(m_pParent, nNow, nExpanded, false);
	}
	//	窓を出すまでの時間 [ms] を変える
	void	SetDelay(long nDelay)	{ m_nDelay = nDelay;	}
	//	画面側で先に確認したときは、もう聞かない
	void	ApproveExpand()		{ m_bExpandOk = true;	}

private:
	wxWindow*							m_pParent;						// 窓の親
	wxString							m_strTitle;						// 窓の題名
	wxString							m_strText;						// 状況の文
	bool (CUiHost::*					m_fnHook)(int64_t, int64_t);	// 試験で差し替える進捗の関数
	wxStopWatch							m_watch;						// 開始からの時間
	HsProgressStage						m_stage;						// 段に分ける処理の内容
	bool								m_bStage	= false;			// true:段の内容がある
	bool								m_bExpandOk	= false;			// true:引き伸ばしは確認済み
	long								m_nDelay	= -1;				// 窓を出すまでの時間 [ms]。負は既定
	wxScopedPtr<CHsProgressWnd>			m_pWnd;		// このクラスの寿命で閉じる
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CBatchProgressクラスの宣言、複数のファイルを続けて処理するときの進捗
// [備考]	上の段は全体、下の段は処理中のファイル
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CBatchProgress : public IHsProgress
{
public:
	CBatchProgress(wxWindow* pParent, const wxString& strTitle, size_t nFiles)
		: m_pParent(pParent), m_strTitle(strTitle), m_nFiles(nFiles) {}
	CBatchProgress(const CBatchProgress&)				= delete;
	CBatchProgress& operator=(const CBatchProgress&)	= delete;

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CBatchProgress::SetFile
	// [機能]	次のファイルに進む
	// [引数]	nIndex	: ファイルの番号(0から)
	//			strText	: 上の段の文
	// [戻値]	true:続ける、false:中止されている
	// [備考]	strText は画面の上の段に表示する
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool SetFile(size_t nIndex, const wxString& strText)
	{
		m_nIndex	= nIndex;
		m_strFile	= strText;
		m_strStep.clear();
		m_bChanged	= true;
		return OnProgress(0, 1);
	}
	//	下の段の文
	void SetStep(const wxString& strText)
	{
		m_strStep	= strText;
		m_bChanged	= true;
	}

	// 下の段の進捗を表示する。false は中止
	bool	OnProgress(int64_t nDone, int64_t nTotal) override;

	bool	IsCanceled() const		{ return m_bCanceled;	}	// 中止が指示されたか

private:
	wxWindow*						m_pParent;					// 窓の親
	wxString						m_strTitle;					// 窓の題名
	wxString						m_strFile;					// 上の段の文
	wxString						m_strStep;					// 下の段の文
	size_t							m_nFiles;					// ファイルの数
	size_t							m_nIndex	= 0;			// 処理中のファイルの番号
	bool							m_bCanceled	= false;		// true:中止された
	bool							m_bChanged	= false;		// 文が変わったら間引かない
	wxStopWatch						m_watch;					// 開始からの時間
	wxScopedPtr<CHsProgressWnd>		m_pWnd;						// 進捗の窓。出すまでは nullptr
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CBusyFlagクラスの宣言、生きている間だけフラグを立てて、処理の途中の操作を止める
// [備考]	入れ子では、元の状態に戻す
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CBusyFlag
{
public:
	explicit CBusyFlag(bool& bBusy) : m_bBusy(bBusy), m_bOld(bBusy)	{ m_bBusy = true;	}
	~CBusyFlag()													{ m_bBusy = m_bOld;	}
	CBusyFlag(const CBusyFlag&)				= delete;
	CBusyFlag& operator=(const CBusyFlag&)	= delete;

private:
	bool&	m_bBusy;	// 対象のフラグ
	bool	m_bOld;		// 作る前の値
};
