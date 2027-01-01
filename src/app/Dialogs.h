#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	Dialogs.h
//	目的		:	オートスケール、読み取り線、表示制限、数値表示データの設定画面
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <algorithm>
#include <climits>
#include <cstdint>
#include <initializer_list>

#include <wx/button.h>
#include <wx/dialog.h>
#include <wx/textctrl.h>

#include "AppSettings.h"
#include "core/HsDispLimit.h"
#include "lib/HsMeas/HsDataMF.h"
#include "lib/HsMeas/HsLineChartCfg.h"
#include "lib/base/HsStringArray.h"

class wxButton;
class wxCheckListBox;
class wxChoice;
class wxSizer;
class wxListBox;
class wxPopupTransientWindow;
class wxStaticText;

// ファイル選択の画面を出す。取消は空
wxString	HsAskFile(wxWindow* pParent, const char* pszTitle, const char* pszFilter, const wxString& strDir, bool bSave,
				const char* pszExt, const wxString& strName = wxString());
//	旧版のダイアログの文字(ＭＳ Ｐゴシック 9ポイント)にする。子の部品を作る前に呼ぶ
void		HsInitDialog(wxDialog& dlg);
// 標準の大きさのボタンを作る
wxButton*	HsNewButton(wxWindow* pParent, int nId, const char* pszLabel);
//	旧版の .rc の寸法(ダイアログ単位)を、pWnd の文字の大きさに合わせた長さにする。-1 はそのまま
wxSize		HsDlu(const wxWindow* pWnd, int nWidth, int nHeight = -1);
//	見出しの部品の幅。nWidth(ピクセル)に文字と余白 nMargin が入らないとき(訳したときなど)だけ広げる
int			HsFitWidth(const wxWindow* pWnd, const char* pszLabel, int nWidth, int nMargin);
//	旧版の大きさのボタン(幅はダイアログ単位)
wxButton*	HsNewDluButton(wxWindow* pParent, int nId, const char* pszLabel, int nWidth = 50);
//	旧版の右詰めの項目名(RTEXT)。幅はダイアログ単位。-1 は文字の幅
wxStaticText*	HsNewLabel(wxWindow* pParent, const char* pszLabel, int nWidth = -1);
//	数字だけを打てるようにする(旧版の ES_NUMBER)
void		HsDigitsOnly(wxTextCtrl* pEdit);
//	ボタンを、左端から右端まで等間隔に並べる(旧版の下段。先頭が左端、最後が右端)
wxSizer*	HsSpreadButtons(std::initializer_list<wxWindow*> apButton);
//	ボタンと余白を付けて大きさを決め、親の中央に置く。標準の取消ボタンは旧版の表記にする
void		HsFinishDialog(wxDialog& dlg, wxSizer* pBody, wxSizer* pButtons);

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsColorButtonクラスの宣言、旧版の色のボタン(「C」)
// [備考]	押すと40色の一覧が出る
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsColorButton : public wxButton
{
public:
	// colour は、最初の色
	CHsColorButton(wxWindow* pParent, wxWindowID nId, const wxColour& colour);

	wxColour	GetColour() const							{ return m_colour;	}
	void		SetColour(const wxColour& colour);

private:
	// 40色の一覧を出す
	void		ShowPopup();

	wxColour					m_colour;					// 選んでいる色
	wxPopupTransientWindow*		m_pPopup	= nullptr;		// このボタンの子。wxが破棄する
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsNumberTextクラスの宣言、数値の入力欄
// [備考]	旧版の CHsNumericEdit と同じく右詰めで、入力中に上限を超えると上限にして知らせる。
//			確定(GetNumber)では知らせずに範囲に入れる。下限 >= 上限のときは範囲の検査をしない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsNumberText : public wxTextCtrl
{
public:
	//	nDecimal は 0(整数) か -1(実数)
	CHsNumberText(wxWindow* pParent, wxWindowID nId, int nDecimal, const wxSize& size = wxDefaultSize,
		long nStyle = 0);

	void	SetDecimal(int nDecimal)				{ m_nDecimal = nDecimal;			}
	//	実数の表示の有効桁数(%g)。次の SetNumber から
	void	SetPrecision(int nPrecision)			{ m_nPrecision = nPrecision;		}
	void	SetRange(double dMin, double dMax)		{ m_dMin = dMin; m_dMax = dMax;		}
	//	範囲に入れて表示する。入力中の検査は起きない
	void	SetNumber(double dValue);
	//	数値でない文字列は 0(旧版の strtod)
	double	GetNumber() const;
	//	欄が dShown を表示したままなら、桁を丸めた表示ではなく dShown を範囲に入れて返す
	double	GetNumber(double dShown) const;
	// GetNumber を int の範囲に収めて整数にする
	int		GetInt() const;

private:
	// 範囲の検査をするか
	bool		HasRange() const					{ return m_dMin < m_dMax;			}
	// 値が範囲内か
	bool		IsInRange(double d) const			{ return !HasRange() || (d >= m_dMin && d <= m_dMax);	}
	// 欄の文字列を数値にする
	double		Parse() const;
	// 値を表示の文字列にする
	wxString	Format(double d) const;
	// 範囲外の入力を知らせる
	void		ShowRangeError();
	// キー入力と文字の変化のイベント
	void		OnChar(wxKeyEvent& event);
	void		OnKeyDown(wxKeyEvent& event);
	void		OnText(wxCommandEvent& event);

	int		m_nDecimal;				// 0:整数、-1:実数
	int		m_nPrecision	= 6;	// 実数の表示の有効桁数
	double	m_dMin	= 0.0;			// 範囲の下限
	double	m_dMax	= -1.0;			// 範囲の上限
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CMeasFreqDlgクラスの宣言、旧版の「計測周波数の設定」の画面
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CMeasFreqDlg : public wxDialog
{
public:
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	計測周波数の設定の画面の部品のID
	//-----------------------------------------------------------------------------------------------------------------
	enum
	{
		ID_UNIT	= wxID_HIGHEST + 520,
		ID_FREQ,
	};

	//	nType は HS_TMD_TIME_NSEC～DAY
	CMeasFreqDlg(wxWindow* pParent, int nType, float fRate);

	// 選んでいる計測単位
	int		GetType() const;
	//	OK で閉じた後の周波数
	float	GetRate() const		{ return m_fRate;	}

private:
	//	数値でないか、範囲外なら知らせて false
	bool	ReadRate();

	wxChoice*	m_pUnit	= nullptr;		// 子ウィンドウはwxが破棄する
	wxTextCtrl*	m_pFreq	= nullptr;
	float		m_fRate	= 0.0f;	// 周波数
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CAutoScaleDlgクラスの宣言、スケールの自動設定の対象を選ぶ画面
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CAutoScaleDlg : public wxDialog
{
public:
	//	abSelect は HS_CHART_SERIES 個
	CAutoScaleDlg(wxWindow* pParent, const CHsDataMF& data, const CHsLineChartCfgArray& cfg, const bool* abSelect);

	// チェックの状態を返す
	void	GetSelect(bool* abSelect) const;

private:
	wxCheckListBox*		m_pList	= nullptr;		// 子ウィンドウはwxが破棄する
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CJumpDlgクラスの宣言、読み取り線の移動の設定画面
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CJumpDlg : public wxDialog
{
public:
	// nType は移動のタイプ(0:画面中央、1:画面先頭、2:画面後方、3:自由オフセット)
	CJumpDlg(wxWindow* pParent, int nType, int64_t nOffset);

	int			GetType() const;
	int64_t		GetOffset() const;

private:
	wxChoice*	m_pType		= nullptr;		// 移動のタイプ
	CHsNumberText*	m_pOffset	= nullptr;	// 自由オフセットの値
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsClampInt
// [機能]	64ビットの整数を、int の範囲に丸める
// [引数]	n	: 値
// [戻値]	丸めた値
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
inline int HsClampInt(int64_t n)
{
	return static_cast<int>(std::clamp<int64_t>(n, INT_MIN, INT_MAX));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CNumberDlgクラスの宣言、整数をいくつか入力する画面
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CNumberDlg : public wxDialog
{
public:
	static constexpr int	MAX_FIELDS	= 3;	// 入力欄の数の上限

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	入力欄1つの定義
	//-----------------------------------------------------------------------------------------------------------------
	struct SField
	{
		const char*		pszLabel;	// 項目名(UTF-8)
		int				nValue;		// 初期値
		int				nMin;		// 下限
		int				nMax;		// 上限
	};

	CNumberDlg(wxWindow* pParent, const char* pszTitle, const SField* pField, int nFields,
		const char* pszOk = "実行", const char* pszCancel = "中止",
		bool bAbove = false);		// bAbove は項目名を欄の上に置く

	// i 番目の欄の値
	int		GetValue(int i) const;
	// i 番目の欄に値を設定する
	void	SetValue(int i, int nValue);

private:
	CHsNumberText*	m_apEdit[MAX_FIELDS]	= {};	// 入力欄
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CDispLimitDlgクラスの宣言、グラフの表示制限の条件の設定画面
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CDispLimitDlg : public wxDialog
{
public:
	// limit を写して画面を作る
	CDispLimitDlg(wxWindow* pParent, const CHsDataMF& data, const CHsDispLimit& limit, CAppSettings& settings);

	const CHsDispLimit&		GetLimit() const	{ return m_limit;	}
	//	画面の内容を m_limit に取り込む。閾値が数値でなければ false
	bool					ReadControls();
	// m_limit の内容を画面に表示する
	void					ShowControls();
	// 表示制限の設定ファイル(.gdl)を読んで表示する
	bool					LoadFile(const wxString& strPath);
	// 表示制限の設定ファイル(.gdl)に書く
	bool					SaveFile(const wxString& strPath);

private:
	const CHsDataMF&	m_data;						// 対象のデータ
	CHsDispLimit		m_limit;					// 編集中の条件
	CAppSettings&		m_settings;					// アプリの設定と履歴
	wxChoice*			m_pItem			= nullptr;	// 条件データ
	wxChoice*			m_pCond			= nullptr;	// 条件
	wxTextCtrl*			m_pThreshold	= nullptr;	// 閾値
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CDispChDlgクラスの宣言、数値表示データの設定画面(旧版の IDD_SETUP_DISPCH)
// [備考]	左の全チャンネルから右の表示チャンネルへ移す。同じチャンネルを重ねて入れられる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CDispChDlg : public wxDialog
{
public:
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	数値表示データの設定の画面の部品のID
	//-----------------------------------------------------------------------------------------------------------------
	enum
	{
		ID_SRC	= wxID_HIGHEST + 500,
		ID_DST,
		ID_SEL,
		ID_RESEL,
		ID_UP,
		ID_DOWN,
	};

	// aTags は、今の表示チャンネルのタグ
	CDispChDlg(wxWindow* pParent, const CHsDataMF& data, const CHsStringArray& aTags, CAppSettings& settings);

	const CHsStringArray&	GetTags() const		{ return m_astrTag;	}
	//	「ver1」の設定ファイルでなければ何もしない
	bool					LoadFile(const wxString& strPath);
	// 設定ファイル(.dvc)に書く
	bool					SaveFile(const wxString& strPath);
	wxListBox&				GetSrc()			{ return *m_pSrc;	}
	wxListBox&				GetDst()			{ return *m_pDst;	}

private:
	// 左で選んでいるチャンネルを右に加える
	void					OnSel();
	// 右で選んでいる項目を外す
	void					OnResel();
	// 右で選んでいる項目を上か下へ動かす
	void					OnUp();
	void					OnDown();
	// 上か下へ動かせるか
	bool					CanUp() const;
	bool					CanDown() const;
	// 上下のボタンの有効と無効を切り替える
	void					UpdateMoveButtons();
	//	右の一覧を作り直す。番号は並びの順(旧版と同じ)
	void					ShowDst();
	// 「データ名 (タグ)」の文字列
	wxString				ChannelName(int nCh) const;
	// IDのボタンの有効と無効を切り替える
	void					EnableButton(int nId, bool bEnable);

	const CHsDataMF&	m_data;					// 対象のデータ
	CHsStringArray		m_astrTag;				// 右の一覧のタグ
	CAppSettings&		m_settings;				// アプリの設定と履歴
	wxListBox*			m_pSrc		= nullptr;	// 左の一覧(全チャンネル)
	wxListBox*			m_pDst		= nullptr;	// 右の一覧(表示チャンネル)
};
