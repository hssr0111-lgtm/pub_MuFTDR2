#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	AppSettings.h
//	目的		:	アプリの設定(INI)とファイルの履歴。キー名は旧版と同じ
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <wx/arrstr.h>
#include <wx/gdicmn.h>
#include <wx/string.h>

#include "core/HsDistanceLayout.h"
#include "core/HsSeismicLayout.h"
#include "core/HsSeismicWave.h"
#include "lib/HsGraph/HsExtGraph.h"
#include "lib/HsMeas/HsDateTime.h"
#include "lib/base/HsStringArray.h"

//---------------------------------------------------------------------------------------------------------------------
//	目的:	ファイルの履歴の種類
//---------------------------------------------------------------------------------------------------------------------
enum EHsHistory
{
	HISTORY_DATA,		// データ
	HISTORY_CFG,		// グラフ設定(.cfg)
	HISTORY_DVC,		// 数値表示データ設定(.dvc)
	HISTORY_GDL,		// グラフ表示制限(.gdl)
	HISTORY_FCF,		// 演算処理設定(.fcf)
	HISTORY_ARC,		// 自動追加の条件(.arc)
	HISTORY_ARM,		// 自動追加(連続)の条件(.arc)
	HISTORY_ARN,		// 自動追加(指定値)の条件(.arn)
	HISTORY_GRP,		// 詳細グラフの設定(.grp)
	HISTORY_FLC,		// フィルター設定(.flc)
	HISTORY_COUNT,		// 種類の数
};

constexpr int	HISTORY_MAX	= 16;	// 1種類の履歴の最大件数

constexpr double	SPECTRUM_LINE_MIN	= 0.25;		// スペクトルの図の線の幅の範囲 [pt]
constexpr double	SPECTRUM_LINE_MAX	= 10.0;

//---------------------------------------------------------------------------------------------------------------------
//	目的:	スペクトルの図のコピーと SVG の書式。書体名が空なら画面の標準の書体、大きさは 1/10ポイント
//---------------------------------------------------------------------------------------------------------------------
struct SSpectrumPictureStyle
{
	SSpectrumPictureStyle()
	{
		fontValue.nHeight = fontLabel.nHeight = fontLegend.nHeight = fontCaption.nHeight = 90;
	}

	CHsGraphFont	fontValue;				// 軸の数値
	CHsGraphFont	fontLabel;				// 軸の項目名
	CHsGraphFont	fontLegend;				// 凡例
	CHsGraphFont	fontCaption;			// 条件の文字
	double			dLineWidth	= 0.75;		// スペクトルの線の幅 [pt]
	double			dFrameWidth	= 0.75;		// 枠の幅 [pt]
	double			dGridWidth	= 0.75;		// 目盛りの線の幅(主と補助) [pt]
};

//	プラグインを試す順の、INI の文字列と識別名の並びの変換
CHsStringArray	SplitPluginOrder(const wxString& str);
wxString		JoinPluginOrder(const CHsStringArray& astrId);

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CAppSettingsクラスの宣言、アプリの設定(INI)とファイルの履歴を読み書きする
// [備考]	キー名は旧版と同じ
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CAppSettings
{
public:
	//	strIniPath が空なら読み書きしない
	explicit CAppSettings(const wxString& strIniPath);

	//	書けない場所なら false。何も変えない
	bool					Save() const;

	const wxArrayString&	GetHistory(EHsHistory eKind) const		{ return m_astrHistory[eKind];	}
	//	先頭に加えて、すぐ保存する
	void					AddHistory(EHsHistory eKind, const wxString& strPath);
	// 指定した番号の履歴を消して、すぐ保存する
	void					RemoveHistory(EHsHistory eKind, size_t nIndex);

	//	ファイル選択の最初のフォルダー。データのフォルダー、最後に読んだフォルダー、EXEのフォルダーの順
	wxString				DefaultDir(const wxString& strDataPath) const;

	//	フィルターの条件を残すファイル。INIと同じ場所の「INIの名前_filter.flc」。INIを使わなければ空
	wxString				GetFilterListPath() const;

	// 保存してあるウィンドウの位置と大きさを取り出す。読めなければ false
	bool					GetWindowPos(wxRect& rect, bool& bMaximized) const;
	// ウィンドウの位置と大きさを覚える。保存は Save でする
	void					SetWindowPos(const wxRect& rect, bool bMaximized);

	wxString				m_strLastLoad;					// 最後に読んだフォルダー
	wxString				m_strLastSave;					// 最後に保存したフォルダー
	wxString				m_strPickupSave;				// 一括の抽出と部分抽出の保存先
	int						m_nSaveFilter	= 0;			// 保存のフィルター番号(1から)。0 は未設定
	bool					m_bHorizontal	= true;			// 読み取り表の横表示
	bool					m_bSaveWindow	= true;			// true:ウィンドウの位置と大きさを保存する設定
	int						m_nLoadFilter	= 0;			// 開くときのフィルター番号(1から)。0 は未設定
	bool					m_bSingle		= true;			// 単一起動
	wxString				m_strLanguage	= "auto";		// 表示の言語(Language.h)。次の起動から使う
	bool					m_bForceReload	= false;		// 2つ目の起動から同じファイルが来たら読み直す
	bool					m_bDebug		= false;		// 開始と終了を記録する(読むだけ)
	int						m_nPreviewPages	= 1;			// 印刷プレビューに並べるページ数(1か2)
	int						m_nFontSize		= 90;			// 画面の文字の大きさ(1/10ポイント)
	int						m_nPrintFontSize	= 110;		// 印刷の文字の大きさ
	int						m_nClipFontSize		= 200;		// 図のコピーの文字の大きさ
	wxString				m_strFilterFile;				// フィルター設定で最後に読み書きしたファイル
	bool					m_bFilterAuto	= false;		// フィルター設定の画面のOKで実行
	bool					m_bFilterLoad	= false;		// 読み込み時に、フィルター設定を自動で実行
	int						m_nSelectTagMode	= 1;		// データ選択の項目名表示
	int						m_nSelectTagColumns	= 5;		// データ選択の列数
	wxString				m_strTimeZone		= "+09:00";	// UTC で記録されたデータを直す時間帯
	wxString				m_strPluginOrder;				// プラグインを試す順(識別名を , で区切る)。空は初めの順
	CHsDateTimeStyle		m_dateStyle;					// 日時の表示の形式
	HsDistanceOption		m_distance;						// 距離順の配置の指定
	HsSeismicLayoutOption	m_seismicLayout;				// 地震用の横分割の指定(ページと外した地点は残さない)
	SSpectrumPictureStyle	m_spectrumPic;					// スペクトルの図の書式
	HsWaveSetting			m_seismic;						// 地震波形の画面の条件
	EHsWaveAxis				m_eWaveAxis	= EHsWaveAxis::Elapsed;	// 同じく、図の横軸の種類

private:
	void					Load();	// INIから設定と履歴を読む

	wxString				m_strIni;						// INIのパス。空なら読み書きしない
	wxString				m_strWindowPos;					// ウィンドウの位置と大きさの文字列(旧版の書式)
	wxArrayString			m_astrHistory[HISTORY_COUNT];	// 種類ごとの履歴。先頭が新しい
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	IAppSettingsOwnerクラス、アプリの設定を持つウィンドウ。子の画面は、親をたどってこれを探す
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class IAppSettingsOwner
{
public:
	virtual CAppSettings&	GetSettings() = 0;		// アプリの設定

protected:
	~IAppSettingsOwner() = default;
};
