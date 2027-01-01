//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	AppSettings.cpp
//	目的		:	アプリの設定(INI)とファイルの履歴
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "AppSettings.h"

#include <cstdio>

#include <wx/filename.h>
#include <wx/stdpaths.h>
#include <wx/tokenzr.h>
#include <wx/uilocale.h>

#include "lib/HsMisc/HsProfile.h"
#include "lib/base/HsConv.h"

namespace
{
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	INIのセクション名とキー名(旧版と同じ)。セクション名の表は EHsHistory の順
	//-----------------------------------------------------------------------------------------------------------------
	const char* const	HISTORY_SECTION[HISTORY_COUNT]	=
	{
		"Recent File List",
		"Recent Graph Condition File List",
		"Recent Trend Condition File List",
		"Recent DispGraph Limit Condition File List",
		"Recent Formula Condition File List",
		"Recent Auto Read Line Condition File List",
		"Recent Multi Auto Read Line Condition File List",
		"Recent Auto Read Line Value Condition File List",
		"Recent Extended Graph Condition File List",
		"Recent Filter Condition File List",
	};
	constexpr char	SEC_SETTINGS[]		= "Settings";
	constexpr char	KEY_SAVE_WINDOW[]	= "Save Window Size";
	constexpr char	KEY_WINDOW_POS[]	= "Window Position";
	constexpr char	KEY_SINGLE[]		= "Single";
	constexpr char	KEY_LANGUAGE[]		= "Language";		// auto、ja、言語ファイルの名前(en など)
	constexpr char	KEY_FORCE_RELOAD[]	= "Force Reload";
	constexpr char	KEY_DEBUG[]			= "Debug";
	constexpr char	KEY_LOAD_FILTER[]	= "Last Load Filter Index";
	constexpr char	KEY_PREVIEW_PAGES[]	= "PreviewPages";
	constexpr char	SEC_PATH[]			= "Path";
	constexpr char	KEY_LAST_LOAD[]		= "Last Load";
	constexpr char	KEY_LAST_SAVE[]		= "Last Save";
	constexpr char	KEY_SAVE_FILTER[]	= "Last Save Format";	// 旧版の "Last Save Filter Index" とは番号の意味が違う
	constexpr char	KEY_PICKUP_SAVE[]	= "Pickup Data Save";
	constexpr char	SEC_RESULT[]		= "Result View";
	constexpr char	SEC_FILTER[]		= "Filter List";
	constexpr char	KEY_FILTER_FILE[]	= "File";
	constexpr char	KEY_FILTER_AUTO[]	= "Run On OK";
	constexpr char	KEY_FILTER_LOAD[]	= "Run On Load";
	constexpr char	KEY_HORIZONTAL[]	= "Show Horizontally";
	constexpr char	SEC_FONT[]			= "Graph Font Size";
	constexpr char	KEY_DISPLAY[]		= "Display";
	constexpr char	KEY_PRINT[]			= "Print";
	constexpr char	KEY_CLIPBOARD[]		= "Clipboard";
	constexpr char	SEC_SELECT_TAG[]	= "Select Tag";
	constexpr char	KEY_ITEM_MODE[]		= "Item Mode";
	constexpr char	KEY_COLUMNS[]		= "Column Count";
	// 距離順の配置(旧版にはない)
	constexpr char	SEC_DISTANCE[]		= "Distance Layout";
	constexpr char	KEY_RUN_ON_LOAD[]	= "Run On Load";
	constexpr char	KEY_TARGET[]		= "Target";
	constexpr char	KEY_MAX_LINES[]		= "Max Lines";
	// 地震用の横分割の指定(旧版にはない)。Items と Heights は、項目の順に1文字ずつ
	constexpr char	SEC_LAYOUT[]		= "Seismic Layout";
	constexpr char	KEY_ITEMS[]			= "Items";
	constexpr char	KEY_HEIGHTS[]		= "Heights";
	constexpr char	KEY_COLORS[]		= "Line Colors";		// 項目ごとの RRGGBB。自動は -
	constexpr char	KEY_ARRANGE[]		= "Arrange";
	constexpr char	KEY_ORDER_BY[]		= "Order";
	constexpr char	KEY_SCALE[]			= "Scale";
	constexpr char	KEY_TIME_AXIS[]		= "Time Axis";
	constexpr char	KEY_LAYOUT_COLUMNS[]	= "Columns";
	constexpr char	KEY_ROWS[]			= "Rows";
	constexpr char	KEY_PROPORTIONAL[]	= "Proportional";
	constexpr char	KEY_WAVE_HEIGHT[]	= "Wave Height";
	constexpr char	KEY_TRAVEL[]		= "Travel Time";
	// スペクトルの図の書式(旧版にはない)。フォントのキーは、前に Value、Label、Legend、Caption を付ける
	constexpr char	SEC_SPECTRUM[]		= "Spectrum Picture";
	constexpr char	KEY_LINE_WIDTH[]	= "LineWidth";
	constexpr char	KEY_FRAME_WIDTH[]	= "FrameWidth";
	constexpr char	KEY_GRID_WIDTH[]	= "GridWidth";
	// 地震波形の画面の条件(旧版にはない)
	constexpr char	SEC_SEISMIC[]		= "Seismic View";
	constexpr char	KEY_WAVE_RANGE[]	= "Range";
	// 速度と変位の求め方。0:自動、-1:気象庁の図に合わせる、正:これより長い周期を除く秒数
	// (旧いキー LowCutSec は、自動の導入の前の値なので読まない)
	constexpr char	KEY_WAVE_INTEG[]	= "IntegralSec";
	constexpr char	KEY_WAVE_SMOOTH[]	= "SmoothHz";
	constexpr char	KEY_WAVE_ROTATE[]	= "Rotate";
	constexpr char	KEY_WAVE_PRE[]		= "PreSec";			// 範囲が「P波の前後」のときの長さ [s]
	constexpr char	KEY_WAVE_POST[]		= "PostSec";
	constexpr char	KEY_WAVE_AXIS[]		= "TimeAxis";		// 0:P波からの秒、1:時刻
	// 日時の表示(旧版にはない)。利用者が INI を書き換えて使うので、ないキーだけを既定値で書く
	constexpr char	SEC_PLUGIN[]		= "Plugin";
	constexpr char	KEY_PLUGIN_ORDER[]	= "Order";
	constexpr char	SEC_DATETIME[]		= "DateTime";
	constexpr char	KEY_TIME_ZONE[]		= "TimeZone";
	constexpr char	KEY_FORMAT[]		= "Format";
	constexpr char	KEY_SUB_SECOND[]	= "SubSecond";
	constexpr char	KEY_TABLE[]			= "Table";
	constexpr char	DEF_TIME_ZONE[]		= "+09:00";
	constexpr char	DEF_FORMAT[]		= "YYYY/MM/DD HH:MM:SS";

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Read
	// [機能]	INIの値を読んで wxString にする
	// [引数]	profile	: 読み込んだINI
	//			pszSec	: セクション名
	//			pszKey	: キー名
	// [戻値]	読んだ値。キーがなければ空
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString Read(const CHsProfile& profile, const char* pszSec, const char* pszKey)
	{
		return wxString::FromUTF8(profile.GetString(pszSec, pszKey).GetData());
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	PictureKey
	// [機能]	スペクトルの図のフォントのキー名を作る
	// [引数]	pszHead	: 先頭(Value、Label、Legend、Caption)
	//			pszName	: 項目
	// [戻値]	キー名
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	CHsString PictureKey(const char* pszHead, const char* pszName)
	{
		CHsString	str	= pszHead;
		str += pszName;
		return str;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ReadPictureFont
	// [機能]	スペクトルの図のフォントを1つ読む
	// [引数]	profile	: 読み込んだINI
	//			pszHead	: キー名の先頭
	//			font	: 出力先
	// [戻値]	なし
	// [備考]	使えない値は変えない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void ReadPictureFont(const CHsProfile& profile, const char* pszHead, CHsGraphFont& font)
	{
		font.strFace = profile.GetString(SEC_SPECTRUM, PictureKey(pszHead, "Face").GetData());
		const int	nSize	= profile.GetInt(SEC_SPECTRUM, PictureKey(pszHead, "Size").GetData(), font.nHeight);
		if (nSize >= 10 && nSize <= 1000)
		{
			font.nHeight = nSize;
		}
		const int	nWeight	= profile.GetInt(SEC_SPECTRUM, PictureKey(pszHead, "Weight").GetData(), font.nWeight);
		if (nWeight >= 1 && nWeight <= 1000)
		{
			font.nWeight = nWeight;
		}
		bool	bItalic	= false;
		profile.GetB(SEC_SPECTRUM, PictureKey(pszHead, "Italic").GetData(), bItalic);
		font.byItalic = bItalic ? 255 : 0;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	EntryKey
	// [機能]	履歴のキー名を作る
	// [引数]	i	: 履歴の番号(0から)
	// [戻値]	「File1」からのキー名
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString EntryKey(int i)
	{
		return wxString::Format("File%d", i + 1);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SetLocaleFormat
	// [機能]	日時の形式を、PCの地域の設定の形式(短い日付と時刻)にする
	// [引数]	style	: 出力先
	// [戻値]	なし
	// [備考]	地域の設定がない(C)か、扱えない指定(月の名前など)があるときは、既定の形式のまま
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void SetLocaleFormat(CHsDateTimeStyle& style)
	{
		const wxLocaleIdent	id	= wxUILocale::GetSystemLocaleId();
		const wxString		str	= id.GetLanguage();
		if (str.empty() || str == "C" || str == "POSIX")
		{
			return;
		}
		const wxUILocale	locale(id);
		const wxString		strFormat	= locale.GetInfo(wxLOCALE_SHORT_DATE_FMT) + " " + locale.GetInfo(wxLOCALE_TIME_FMT);
		style.SetStrftime(strFormat.utf8_str());
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CAppSettings::CAppSettings
// [機能]	INIのパスを覚えて、設定と履歴を読む
// [引数]	strIniPath	: INIのパス。空なら読み書きしない
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CAppSettings::CAppSettings(const wxString& strIniPath)
	: m_strIni(strIniPath)
{
	Load();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CAppSettings::Load
// [機能]	INIから設定と履歴を読む
// [引数]	なし
// [戻値]	なし
// [備考]	ファイルがないか読めなければ、初期値のまま
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CAppSettings::Load()
{
	// INIの読み込み================================================================================
	if (m_strIni.empty() || !wxFileName::FileExists(m_strIni))
	{
		return;
	}
	CHsProfile	profile;
	if (!profile.Load(m_strIni.utf8_str()))
	{
		return;
	}
	// 一般の設定とフォルダー=======================================================================
	profile.GetB(SEC_SETTINGS, KEY_SAVE_WINDOW, m_bSaveWindow);
	profile.GetB(SEC_SETTINGS, KEY_SINGLE, m_bSingle);
	if (const wxString strLanguage = Read(profile, SEC_SETTINGS, KEY_LANGUAGE); !strLanguage.empty())
	{
		m_strLanguage = strLanguage;
	}
	profile.GetB(SEC_SETTINGS, KEY_FORCE_RELOAD, m_bForceReload);
	profile.GetB(SEC_SETTINGS, KEY_DEBUG, m_bDebug);
	m_nLoadFilter	= profile.GetInt(SEC_PATH, KEY_LOAD_FILTER, m_nLoadFilter);
	m_strWindowPos	= Read(profile, SEC_SETTINGS, KEY_WINDOW_POS);
	m_nPreviewPages	= profile.GetInt(SEC_SETTINGS, KEY_PREVIEW_PAGES, 1) == 2 ? 2 : 1;
	m_strLastLoad	= Read(profile, SEC_PATH, KEY_LAST_LOAD);
	m_strPluginOrder	= Read(profile, SEC_PLUGIN, KEY_PLUGIN_ORDER);
	m_strLastSave	= Read(profile, SEC_PATH, KEY_LAST_SAVE);
	m_nSaveFilter	= profile.GetInt(SEC_PATH, KEY_SAVE_FILTER, m_nSaveFilter);
	m_strPickupSave	= Read(profile, SEC_PATH, KEY_PICKUP_SAVE);
	profile.GetB(SEC_RESULT, KEY_HORIZONTAL, m_bHorizontal);
	m_strFilterFile	= Read(profile, SEC_FILTER, KEY_FILTER_FILE);
	profile.GetB(SEC_FILTER, KEY_FILTER_AUTO, m_bFilterAuto);
	profile.GetB(SEC_FILTER, KEY_FILTER_LOAD, m_bFilterLoad);
	// 文字の大きさ=================================================================================
	// 文字の大きさを1つ読む
	const auto	ReadSize	= [&profile](const char* pszKey, int& nValue)
	{
		const int	nSize	= profile.GetInt(SEC_FONT, pszKey, nValue);
		if (nSize >= 10 && nSize <= 1000)		// 描けない大きさは使わない
		{
			nValue = nSize;
		}
	};
	ReadSize(KEY_DISPLAY, m_nFontSize);
	ReadSize(KEY_PRINT, m_nPrintFontSize);
	ReadSize(KEY_CLIPBOARD, m_nClipFontSize);
	// データ選択の画面の設定=======================================================================
	m_nSelectTagMode	= profile.GetInt(SEC_SELECT_TAG, KEY_ITEM_MODE, m_nSelectTagMode);
	m_nSelectTagColumns	= profile.GetInt(SEC_SELECT_TAG, KEY_COLUMNS, m_nSelectTagColumns);
	// 距離順の配置。使えない値は既定のまま=========================================================
	profile.GetB(SEC_DISTANCE, KEY_RUN_ON_LOAD, m_distance.bAuto);
	const int	nTarget	= profile.GetInt(SEC_DISTANCE, KEY_TARGET, static_cast<int>(m_distance.eTarget));
	if (nTarget >= 0 && nTarget < static_cast<int>(EHsLayoutTarget::Count))
	{
		m_distance.eTarget = static_cast<EHsLayoutTarget>(nTarget);
	}
	const int	nLines	= profile.GetInt(SEC_DISTANCE, KEY_MAX_LINES, m_distance.nMaxLines);
	if (nLines >= 1 && nLines <= HS_LAYOUT_LINES_MAX)
	{
		m_distance.nMaxLines = nLines;
	}
	// 地震用の横分割。使えない値は既定のまま=======================================================
	const CHsString	strItems	= profile.GetString(SEC_LAYOUT, KEY_ITEMS);
	const CHsString	strHeights	= profile.GetString(SEC_LAYOUT, KEY_HEIGHTS);
	for (int n = 0; n < HS_LAYOUT_ITEMS; ++n)
	{
		const char	cItem	= n < strItems.GetLength() ? strItems[n] : '\0';
		if (cItem == '0' || cItem == '1')
		{
			m_seismicLayout.abItem[n] = cItem == '1';
		}
		const int	nHeight	= n < strHeights.GetLength() ? strHeights[n] - '0' : 0;
		if (nHeight >= 1 && nHeight <= HS_LAYOUT_WEIGHT_MAX)
		{
			m_seismicLayout.anHeight[n] = nHeight;
		}
	}
	const wxArrayString	astrColors	= wxSplit(Read(profile, SEC_LAYOUT, KEY_COLORS), ',', '\0');
	for (int n = 0; n < HS_LAYOUT_ITEMS && n < static_cast<int>(astrColors.size()); ++n)
	{
		unsigned long	dwColor	= 0;
		if (astrColors[n].length() == 6 && astrColors[n].ToULong(&dwColor, 16) && dwColor <= 0xFFFFFF)
		{
			m_seismicLayout.abColor[n]	= true;
			m_seismicLayout.adwColor[n]	= static_cast<uint32_t>(dwColor);
		}
	}
	// 範囲の中の整数を1つ読む
	const auto	ReadChoice	= [&profile](const char* pszKey, int nMin, int nMax, int nDefault)
	{
		const int	n	= profile.GetInt(SEC_LAYOUT, pszKey, nDefault);
		return n >= nMin && n <= nMax ? n : nDefault;
	};
	HsSeismicLayoutOption&	layout	= m_seismicLayout;
	layout.eArrange		= static_cast<EHsLayoutArrange>(ReadChoice(KEY_ARRANGE, 0,
		static_cast<int>(EHsLayoutArrange::Block), static_cast<int>(layout.eArrange)));
	layout.eOrder		= static_cast<EHsLayoutOrder>(ReadChoice(KEY_ORDER_BY, 0,
		static_cast<int>(EHsLayoutOrder::MaxAcc), static_cast<int>(layout.eOrder)));
	layout.eScale		= static_cast<EHsLayoutScale>(ReadChoice(KEY_SCALE, 0,
		static_cast<int>(EHsLayoutScale::Each), static_cast<int>(layout.eScale)));
	layout.eTime		= static_cast<EHsLayoutTime>(ReadChoice(KEY_TIME_AXIS, 0,
		static_cast<int>(EHsLayoutTime::PWave), static_cast<int>(layout.eTime)));
	layout.nColumns		= ReadChoice(KEY_LAYOUT_COLUMNS, 1, HS_LAYOUT_COLUMNS, layout.nColumns);
	layout.nRows		= ReadChoice(KEY_ROWS, 1, HS_LAYOUT_ROWS_MAX, layout.nRows);
	layout.nWaveHeight	= ReadChoice(KEY_WAVE_HEIGHT, HS_LAYOUT_WAVE_MIN, HS_LAYOUT_WAVE_MAX, layout.nWaveHeight);
	profile.GetB(SEC_LAYOUT, KEY_PROPORTIONAL, layout.bProportional);
	profile.GetB(SEC_LAYOUT, KEY_TRAVEL, layout.bTravel);
	// スペクトルの図の書式。使えない値は既定のまま=================================================
	ReadPictureFont(profile, "Value", m_spectrumPic.fontValue);
	ReadPictureFont(profile, "Label", m_spectrumPic.fontLabel);
	ReadPictureFont(profile, "Legend", m_spectrumPic.fontLegend);
	ReadPictureFont(profile, "Caption", m_spectrumPic.fontCaption);
	// 線の幅を1つ読む
	const auto	ReadWidth	= [&profile](const char* pszKey, double& dValue)
	{
		double	dWidth	= dValue;
		profile.Get(SEC_SPECTRUM, pszKey, dWidth);
		if (dWidth >= SPECTRUM_LINE_MIN && dWidth <= SPECTRUM_LINE_MAX)
		{
			dValue = dWidth;
		}
	};
	ReadWidth(KEY_LINE_WIDTH, m_spectrumPic.dLineWidth);
	ReadWidth(KEY_FRAME_WIDTH, m_spectrumPic.dFrameWidth);
	ReadWidth(KEY_GRID_WIDTH, m_spectrumPic.dGridWidth);
	// 地震波形の画面の条件。使えない値は既定のまま=================================================
	const int	nRange	= profile.GetInt(SEC_SEISMIC, KEY_WAVE_RANGE, static_cast<int>(m_seismic.eRange));
	if (nRange >= 0 && nRange <= static_cast<int>(EHsWaveRange::PWave))
	{
		m_seismic.eRange = static_cast<EHsWaveRange>(nRange);
	}
	double	dValue	= 0.0;
	profile.Get(SEC_SEISMIC, KEY_WAVE_INTEG, dValue);
	if (dValue == -1.0)
	{
		m_seismic.eInteg = EHsWaveInteg::Jma;
	}
	else if (dValue >= 1.0 && dValue <= 1000.0)
	{
		m_seismic.eInteg		= EHsWaveInteg::LowCut;
		m_seismic.dLowCutSec	= dValue;
	}
	dValue	= m_seismic.dSmoothHz;
	profile.Get(SEC_SEISMIC, KEY_WAVE_SMOOTH, dValue);
	if (dValue >= 0.0 && dValue <= 10.0)
	{
		m_seismic.dSmoothHz = dValue;
	}
	profile.GetB(SEC_SEISMIC, KEY_WAVE_ROTATE, m_seismic.bRotate);
	dValue	= m_seismic.dPreSec;
	profile.Get(SEC_SEISMIC, KEY_WAVE_PRE, dValue);
	if (dValue >= 0.0 && dValue <= HS_WAVE_PRE_MAX)
	{
		m_seismic.dPreSec = dValue;
	}
	dValue	= m_seismic.dPostSec;
	profile.Get(SEC_SEISMIC, KEY_WAVE_POST, dValue);
	if (dValue >= 0.1 && dValue <= HS_WAVE_POST_MAX)
	{
		m_seismic.dPostSec = dValue;
	}
	const int	nAxis	= profile.GetInt(SEC_SEISMIC, KEY_WAVE_AXIS, static_cast<int>(m_eWaveAxis));
	if (nAxis >= 0 && nAxis <= static_cast<int>(EHsWaveAxis::Clock))
	{
		m_eWaveAxis = static_cast<EHsWaveAxis>(nAxis);
	}
	// 日時の表示。使えない値は既定のまま===========================================================
	wxString	strZone	= Read(profile, SEC_DATETIME, KEY_TIME_ZONE);
	strZone.Trim().Trim(false);
	HsTimeZone	zone;
	if (HsParseTimeZone(strZone.utf8_str(), zone))
	{
		m_strTimeZone = strZone;
	}
	wxString	strFormat	= Read(profile, SEC_DATETIME, KEY_FORMAT);
	strFormat.Trim().Trim(false);
	if (strFormat.CmpNoCase("locale") == 0)
	{
		SetLocaleFormat(m_dateStyle);
	}
	else
	{
		m_dateStyle.SetPattern(strFormat.utf8_str());
	}
	wxString	strSub	= Read(profile, SEC_DATETIME, KEY_SUB_SECOND);
	strSub.Trim().Trim(false);
	long		nSub	= 0;
	if (strSub.CmpNoCase("auto") == 0)
	{
		m_dateStyle.m_nSubSecond = CHsDateTimeStyle::SUBSEC_AUTO;
	}
	else if (strSub.ToLong(&nSub) && nSub >= 0 && nSub <= CHsDateTimeStyle::SUBSEC_MAX)
	{
		m_dateStyle.m_nSubSecond = static_cast<int>(nSub);
	}
	// 0 か 1。ほかは既定のまま(旧版の ON/OFF は使わない)
	wxString	strTable	= Read(profile, SEC_DATETIME, KEY_TABLE);
	strTable.Trim().Trim(false);
	if (strTable == "0" || strTable == "1")
	{
		m_dateStyle.m_bTable = strTable == "1";
	}
	// ファイルの履歴。空の項目は詰める=============================================================
	for (int n = 0; n < HISTORY_COUNT; ++n)
	{
		for (int i = 0; i < HISTORY_MAX; ++i)
		{
			const wxString	str	= Read(profile, HISTORY_SECTION[n], EntryKey(i).utf8_str());
			if (!str.empty())
			{
				m_astrHistory[n].Add(str);
			}
		}
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CAppSettings::Save
// [機能]	設定と履歴をINIに書く
// [引数]	なし
// [戻値]	true:保存した、false:INIのパスが空、読めない、または書けない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CAppSettings::Save() const
{
	// INIを開く。なければ Shift-JIS で作る=========================================================
	if (m_strIni.empty())
	{
		return false;
	}
	CHsProfile	profile;
	if (!wxFileName::FileExists(m_strIni))
	{
		profile.Create(m_strIni.utf8_str(), EHsTextEncoding::Sjis);
	}
	else if (!profile.Load(m_strIni.utf8_str()))
	{
		return false;
	}
	profile.SetB(SEC_SETTINGS, KEY_SAVE_WINDOW, m_bSaveWindow);
	// 文字列の項目を書く関数=======================================================================
	const auto	Write	= [&profile](const char* pszSec, const char* pszKey, const wxString& str)
	{
		// INIが Shift-JIS のときは、変換で失われる文字がないか調べる
		const wxScopedCharBuffer	utf8	= str.utf8_str();
		bool						bLossy	= false;
		if (profile.GetEncoding() == EHsTextEncoding::Sjis)
		{
			CHsConv::Utf8ToSjis(utf8, &bLossy);
		}
		if (!bLossy)
		{
			profile.WriteString(pszSec, pszKey, utf8);
		}
		else if (profile.HasKey(pszSec, pszKey))		// 表せない項目は書かない。古い値も残さない
		{
			profile.WriteString(pszSec, pszKey, "");
		}
	};
	// 一般の設定とフォルダー=======================================================================
	profile.SetB(SEC_SETTINGS, KEY_SINGLE, m_bSingle);
	Write(SEC_SETTINGS, KEY_LANGUAGE, m_strLanguage);
	profile.SetB(SEC_SETTINGS, KEY_FORCE_RELOAD, m_bForceReload);
	if (!m_strPluginOrder.empty() || profile.HasKey(SEC_PLUGIN, KEY_PLUGIN_ORDER))
	{
		Write(SEC_PLUGIN, KEY_PLUGIN_ORDER, m_strPluginOrder);
	}
	if (m_nLoadFilter > 0)
	{
		profile.Set(SEC_PATH, KEY_LOAD_FILTER, m_nLoadFilter);
	}
	Write(SEC_SETTINGS, KEY_WINDOW_POS, m_strWindowPos);
	profile.Set(SEC_SETTINGS, KEY_PREVIEW_PAGES, m_nPreviewPages);
	Write(SEC_PATH, KEY_LAST_LOAD, m_strLastLoad);
	Write(SEC_PATH, KEY_LAST_SAVE, m_strLastSave);
	Write(SEC_PATH, KEY_PICKUP_SAVE, m_strPickupSave);
	profile.Set(SEC_PATH, KEY_SAVE_FILTER, m_nSaveFilter);
	// 表示の向き、文字の大きさ、データ選択---------------------------------------------------------
	profile.SetB(SEC_RESULT, KEY_HORIZONTAL, m_bHorizontal);
	Write(SEC_FILTER, KEY_FILTER_FILE, m_strFilterFile);
	profile.SetB(SEC_FILTER, KEY_FILTER_AUTO, m_bFilterAuto);
	profile.SetB(SEC_FILTER, KEY_FILTER_LOAD, m_bFilterLoad);
	profile.Set(SEC_FONT, KEY_DISPLAY, m_nFontSize);
	profile.Set(SEC_FONT, KEY_PRINT, m_nPrintFontSize);
	profile.Set(SEC_FONT, KEY_CLIPBOARD, m_nClipFontSize);
	profile.Set(SEC_SELECT_TAG, KEY_ITEM_MODE, m_nSelectTagMode);
	profile.Set(SEC_SELECT_TAG, KEY_COLUMNS, m_nSelectTagColumns);
	profile.SetB(SEC_DISTANCE, KEY_RUN_ON_LOAD, m_distance.bAuto);
	profile.Set(SEC_DISTANCE, KEY_TARGET, static_cast<int>(m_distance.eTarget));
	profile.Set(SEC_DISTANCE, KEY_MAX_LINES, m_distance.nMaxLines);
	// 地震用の横分割の指定-------------------------------------------------------------------------
	CHsString	strItems;
	CHsString	strHeights;
	wxString	strColors;
	for (int n = 0; n < HS_LAYOUT_ITEMS; ++n)
	{
		strColors	+= n > 0 ? "," : "";
		strColors	+= m_seismicLayout.abColor[n] ? wxString::Format("%06X", m_seismicLayout.adwColor[n]) : wxString("-");
		strItems	+= m_seismicLayout.abItem[n] ? '1' : '0';
		strHeights	+= static_cast<char>('0' + m_seismicLayout.anHeight[n]);
	}
	profile.WriteString(SEC_LAYOUT, KEY_ITEMS, strItems);
	profile.WriteString(SEC_LAYOUT, KEY_HEIGHTS, strHeights);
	Write(SEC_LAYOUT, KEY_COLORS, strColors);
	profile.Set(SEC_LAYOUT, KEY_ARRANGE, static_cast<int>(m_seismicLayout.eArrange));
	profile.Set(SEC_LAYOUT, KEY_ORDER_BY, static_cast<int>(m_seismicLayout.eOrder));
	profile.Set(SEC_LAYOUT, KEY_SCALE, static_cast<int>(m_seismicLayout.eScale));
	profile.Set(SEC_LAYOUT, KEY_TIME_AXIS, static_cast<int>(m_seismicLayout.eTime));
	profile.Set(SEC_LAYOUT, KEY_LAYOUT_COLUMNS, m_seismicLayout.nColumns);
	profile.Set(SEC_LAYOUT, KEY_ROWS, m_seismicLayout.nRows);
	profile.SetB(SEC_LAYOUT, KEY_PROPORTIONAL, m_seismicLayout.bProportional);
	profile.Set(SEC_LAYOUT, KEY_WAVE_HEIGHT, m_seismicLayout.nWaveHeight);
	profile.SetB(SEC_LAYOUT, KEY_TRAVEL, m_seismicLayout.bTravel);
	// スペクトルの図の書式-------------------------------------------------------------------------
	const auto	WriteFont	= [&profile, &Write](const char* pszHead, const CHsGraphFont& font)
	{
		Write(SEC_SPECTRUM, PictureKey(pszHead, "Face").GetData(), wxString::FromUTF8(font.strFace.GetData()));
		profile.Set(SEC_SPECTRUM, PictureKey(pszHead, "Size").GetData(), font.nHeight);
		profile.Set(SEC_SPECTRUM, PictureKey(pszHead, "Weight").GetData(), font.nWeight);
		profile.SetB(SEC_SPECTRUM, PictureKey(pszHead, "Italic").GetData(), font.byItalic != 0);
	};
	WriteFont("Value", m_spectrumPic.fontValue);
	WriteFont("Label", m_spectrumPic.fontLabel);
	WriteFont("Legend", m_spectrumPic.fontLegend);
	WriteFont("Caption", m_spectrumPic.fontCaption);
	profile.Set(SEC_SPECTRUM, KEY_LINE_WIDTH, m_spectrumPic.dLineWidth);
	profile.Set(SEC_SPECTRUM, KEY_FRAME_WIDTH, m_spectrumPic.dFrameWidth);
	profile.Set(SEC_SPECTRUM, KEY_GRID_WIDTH, m_spectrumPic.dGridWidth);
	// 地震波形の画面の条件
	profile.Set(SEC_SEISMIC, KEY_WAVE_RANGE, static_cast<int>(m_seismic.eRange));
	profile.Set(SEC_SEISMIC, KEY_WAVE_INTEG, m_seismic.eInteg == EHsWaveInteg::LowCut ? m_seismic.dLowCutSec
		: m_seismic.eInteg == EHsWaveInteg::Jma ? -1.0 : 0.0);
	profile.Set(SEC_SEISMIC, KEY_WAVE_SMOOTH, m_seismic.dSmoothHz);
	profile.SetB(SEC_SEISMIC, KEY_WAVE_ROTATE, m_seismic.bRotate);
	profile.Set(SEC_SEISMIC, KEY_WAVE_PRE, m_seismic.dPreSec);
	profile.Set(SEC_SEISMIC, KEY_WAVE_POST, m_seismic.dPostSec);
	profile.Set(SEC_SEISMIC, KEY_WAVE_AXIS, static_cast<int>(m_eWaveAxis));
	// 日時の表示。利用者の書いた値は変えない-------------------------------------------------------
	// ないキーだけを書く
	const auto	WriteDefault	= [&profile](const char* pszKey, const char* pszValue)
	{
		if (!profile.HasKey(SEC_DATETIME, pszKey))
		{
			profile.WriteString(SEC_DATETIME, pszKey, pszValue);
		}
	};
	WriteDefault(KEY_TIME_ZONE, DEF_TIME_ZONE);
	WriteDefault(KEY_FORMAT, DEF_FORMAT);
	WriteDefault(KEY_SUB_SECOND, "0");
	WriteDefault(KEY_TABLE, "1");
	// ファイルの履歴===============================================================================
	for (int n = 0; n < HISTORY_COUNT; ++n)
	{
		for (int i = 0; i < HISTORY_MAX; ++i)
		{
			const wxString	strKey	= EntryKey(i);
			if (static_cast<size_t>(i) < m_astrHistory[n].size())
			{
				Write(HISTORY_SECTION[n], strKey.utf8_str(), m_astrHistory[n][static_cast<size_t>(i)]);
			}
			// 今の件数より後ろに残っている古い項目は、空にする
			else if (profile.HasKey(HISTORY_SECTION[n], strKey.utf8_str()))
			{
				Write(HISTORY_SECTION[n], strKey.utf8_str(), wxString());
			}
		}
	}
	return profile.Save();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CAppSettings::AddHistory
// [機能]	パスを履歴の先頭に加えて、すぐ保存する
// [引数]	eKind	: 履歴の種類
//			strPath	: 加えるパス
// [戻値]	なし
// [備考]	大文字と小文字を区別せずに同じパスは、消してから加える。HISTORY_MAX を超えた分は捨てる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CAppSettings::AddHistory(EHsHistory eKind, const wxString& strPath)
{
	wxArrayString&	list	= m_astrHistory[eKind];
	for (size_t i = list.size(); i > 0; --i)
	{
		if (list[i - 1].CmpNoCase(strPath) == 0)
		{
			list.RemoveAt(i - 1);
		}
	}
	list.Insert(strPath, 0);
	while (list.size() > static_cast<size_t>(HISTORY_MAX))
	{
		list.RemoveAt(list.size() - 1);
	}
	Save();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CAppSettings::RemoveHistory
// [機能]	指定した番号の履歴を消して、すぐ保存する
// [引数]	eKind	: 履歴の種類
//			nIndex	: 履歴の番号(0から)。範囲外なら何もしない
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CAppSettings::RemoveHistory(EHsHistory eKind, size_t nIndex)
{
	if (nIndex < m_astrHistory[eKind].size())
	{
		m_astrHistory[eKind].RemoveAt(nIndex);
		Save();
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CAppSettings::DefaultDir
// [機能]	ファイル選択の最初のフォルダーを返す
// [引数]	strDataPath	: 開いているデータのパス。空ならデータなし
// [戻値]	データのフォルダー、最後に読んだフォルダー、EXEのフォルダーの順で、最初にあるもの
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxString CAppSettings::DefaultDir(const wxString& strDataPath) const
{
	if (!strDataPath.empty())
	{
		return wxFileName(strDataPath).GetPath();
	}
	if (!m_strLastLoad.empty())
	{
		return m_strLastLoad;
	}
	return wxFileName(wxStandardPaths::Get().GetExecutablePath()).GetPath();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CAppSettings::GetWindowPos
// [機能]	保存してある文字列から、ウィンドウの位置と大きさを取り出す
// [引数]	rect		: 位置と大きさを返す
//			bMaximized	: true:最大化していた、を返す
// [戻値]	true:取り出せた、false:書式が違うか、幅か高さが0以下
// [備考]	false のときは、rect と bMaximized を変えない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CAppSettings::GetWindowPos(wxRect& rect, bool& bMaximized) const
{
	int	nFlag = 0, x = 0, y = 0, w = 0, h = 0;
	if (std::sscanf(m_strWindowPos.utf8_str(), "%i-(%i:%i)-%ix%i", &nFlag, &x, &y, &w, &h) != 5 || w <= 0 || h <= 0)
	{
		return false;
	}
	rect		= wxRect(x, y, w, h);
	bMaximized	= nFlag == 1;
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CAppSettings::GetFilterListPath
// [機能]	フィルターの条件を残すファイルのパスを返す
// [引数]	なし
// [戻値]	INIと同じ場所の「INIの名前_filter.flc」。INIを使わなければ空
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxString CAppSettings::GetFilterListPath() const
{
	if (m_strIni.empty())
	{
		return wxString();
	}
	wxFileName	name(m_strIni);
	name.SetFullName(name.GetName() + "_filter.flc");
	return name.GetFullPath();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CAppSettings::SetWindowPos
// [機能]	ウィンドウの位置と大きさを文字列にして覚える
// [引数]	rect		: 位置と大きさ
//			bMaximized	: true:最大化している
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CAppSettings::SetWindowPos(const wxRect& rect, bool bMaximized)
{
	m_strWindowPos = wxString::Format("%d-(%d:%d)-%dx%d", bMaximized ? 1 : 0, rect.x, rect.y, rect.width, rect.height);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	SplitPluginOrder
// [機能]	INI の文字列を、識別名の並びにする
// [引数]	str	: 識別名を , で区切った文字列
// [戻値]	識別名の並び。空の項目は除く
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsStringArray SplitPluginOrder(const wxString& str)
{
	CHsStringArray	astrId;
	wxStringTokenizer	token(str, ",");
	while (token.HasMoreTokens())
	{
		wxString	strId	= token.GetNextToken();
		strId.Trim().Trim(false);
		if (!strId.empty())
		{
			astrId.Add(strId.utf8_str().data());
		}
	}
	return astrId;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	JoinPluginOrder
// [機能]	識別名の並びを、INI の文字列にする
// [引数]	astrId	: 識別名の並び
// [戻値]	, で区切った文字列
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxString JoinPluginOrder(const CHsStringArray& astrId)
{
	wxString	str;
	for (int64_t i = 0; i < astrId.GetSize(); ++i)
	{
		str += (i > 0 ? "," : "") + wxString::FromUTF8(astrId[i].GetData());
	}
	return str;
}
