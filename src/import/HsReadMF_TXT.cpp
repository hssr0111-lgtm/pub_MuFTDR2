//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ取込み）
//	ファイル名	:	HsReadMF_TXT.cpp
//	目的		:	区切りテキストの取込み。旧版の汎用テキストの取込みと同じ結果にする。
//					区切り、見出しの行、日時の形式、チャンネルの定義は「識別名.cfg」の区分ごとに決まり、
//					識別の文字列とタグ名の条件が合う区分で読む。データは Shift_JIS か UTF-8
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>

#include "import/HsImportCfg.h"
#include "import/HsImportCommon.h"
#include "import/HsImportOld.h"
#include "import/HsTextCfg.h"
#include "lib/base/HsStringArray.h"

namespace
{
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	cfg の [..] の1区分
	//-----------------------------------------------------------------------------------------------------------------
	struct Section
	{
		CHsString					strName;					// 区分の名前
		CHsString					strDevice;					// 装置名
		CHsString					strDelim;					// 列の区切り
		CHsString					strDayDelim;				// 日付の区切り
		CHsString					strCheck;					// "Check String"
		CHsStringArray				astrInclude;				// タグ名にあるはずの文字列
		CHsStringArray				astrExclude;				// タグ名にあってはならない文字列
		CHsArray<HSS_IMPORT_CFG_CH>	aCh;						// チャンネル定義
		int32_t						nTimeType		= 0;		// 0,3:日時の文字列 1:UNIX時刻 2:Excelの時刻
		int32_t						nColDay			= 1;		// 日付の列(1から)
		int32_t						nColTime		= 0;		// 時刻の列(1から)。0以下なら日付の列に含む
		int32_t						nDefTimeType	= -1;		// 0以上なら周波数は固定
		double						dDefTimeFreq	= 1;		// 固定の周波数
		bool						bStartDay		= false;	// true:固定の周波数で、先頭の行の日付の0時から数える
		int32_t						nEqualInt		= 1;		// 0以下なら時刻の空きを埋める
		int32_t						nCheckLine		= 0;		// 識別の文字列の行(1から)。0以下なら調べない
		int32_t						nTagLine		= 0;		// タグ名の行
		int32_t						nDataLine		= 0;		// データの先頭の行
		int32_t						nCommentLine	= 0;		// コメントの行。0以下ならなし
		bool						bDirectInt		= false;	// true:整数の型は文字列を整数として直接書く
		bool						bEmptyMissing	= false;	// true:空の欄と、列が足りない行の残りの列は欠測
		bool						bIsoTime		= false;	// true:日時は ISO 8601 の形(T、時差、日付だけ)も読む
		bool						bStartTime		= false;	// true:固定の周波数で、先頭の行の日時を開始時刻にする
		bool						bNoTime			= false;	// true:日時の列がない
		bool						bJoinTime		= false;	// true:2列目は日時の一部で、列にしない
		CHsString					strNoTag;					// 見出しがないときの、列ごとの条件(D、N、S)
		bool						bTagHash		= false;	// true:見出しの項目の値が一致するときだけ使う
		uint32_t					dwTagHash		= 0;		// 見出しの項目の値(HsTextTagHash)
	};

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	開始時刻とサンプリング周期。ヘッダーの作成と、時刻の空きを埋めるのに使う
	//-----------------------------------------------------------------------------------------------------------------
	struct Timing
	{
		int32_t	nStartTime	= 0;					// 開始時刻(秒)。周波数が固定なら、StartDay の指定がなければ 0
		double	dInterval	= -1.0;					// 先頭の行から求めた間隔 [sec]。周波数が固定なら負
		int32_t	nInterval	= 1;					// 時刻の空きを埋める間隔 [sec]。周波数が固定でなければ 1
		int32_t	nFreqType	= HS_TMD_TIME_MIN;		// 周波数の時間の単位
		double	dFreq		= 1.0;					// 固定の周波数
	};

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	タグ名の列から作るチャンネル。出力イメージの作成と、データの読込みに使う
	//-----------------------------------------------------------------------------------------------------------------
	struct Channels
	{
		CHsArray<HSS_TMD_DATAINFO>	aCh;			// チャンネル情報
		CHsIntArray					anRef;			// 列ごとのチャンネル。-1 は読まない
		CHsByteArray				abMissed;		// チャンネルごとの、欠測の値を書いたら 1
		int							nColumns	= 0;	// 列数
	};

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	1行の時刻。TimeType によって、どちらか一方を使う
	//-----------------------------------------------------------------------------------------------------------------
	struct RowTime
	{
		int32_t	tDat	= 0;						// 秒(TimeType が 0、1)
		double	dDat	= 0.0;						// Excelの時刻(TimeType が 2)
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ParseKey
	// [機能]	cfg の設定の行を区分に反映する。キーは行の先頭の一致で調べる
	// [引数]	strLine	: cfg の行
	//			section	: 反映先の区分
	// [戻値]	true:設定の行、false:それ以外
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool ParseKey(const CHsString& strLine, Section& section)
	{
		// キーの判定と、値の取出し。区切りの "\t" はタブにする
		const auto	Is		= [&strLine](const char* pszKey) { return strLine.Find(pszKey) == 0; };
		const auto	Value	= [&strLine]() { return HsImportTrim(HsImportGetField(strLine, '=', 1)); };
		const auto	Int		= [&Value]() { return HsImportInt(Value()); };
		const auto	Delim	= [&Value]()
		{
			const CHsString	str	= Value();
			// 空白と ';' は、行の前後の除去とコメントになるので、名前で書く
			return str == "\\t" ? CHsString("\t") : str == "\\space" ? CHsString(" ")
				: str == "\\semicolon" ? CHsString(";") : str;
		};
		// 後から加えたキー。チャンネルの名称と取り違えないように、'=' まで調べる
		const auto	IsAdded	= [&Is, &strLine](const char* pszKey)
		{
			return Is(pszKey)
				&& HsImportTrim(HsImportGetField(strLine, '=', 0)) == CHsString(pszKey) && strLine.Find('=') > 0;
		};
		if (Is("Device"))				{ section.strDevice		= Value();								}
		else if (Is("Delimita"))		{ section.strDelim		= Delim();								}
		else if (Is("TimeType"))		{ section.nTimeType		= Int();								}
		else if (Is("DayDelimita"))		{ section.strDayDelim	= Delim();								}
		else if (Is("DayCol"))			{ section.nColDay		= Int();								}
		else if (Is("TimeCol"))			{ section.nColTime		= Int();								}
		else if (Is("MeasFreqType"))	{ section.nDefTimeType	= Int();								}
		else if (Is("MeasFreq"))		{ section.dDefTimeFreq	= HsImportDouble(Value());				}
		else if (Is("StartDay"))		{ section.bStartDay		= Int() > 0;							}
		else if (Is("EqualTime"))		{ section.nEqualInt		= Int();								}
		else if (Is("Check Line"))		{ section.nCheckLine	= Int();								}
		else if (Is("Check String"))	{ section.strCheck		= HsImportGetField(strLine, '=', 1);				}
		else if (Is("Tag Line"))		{ section.nTagLine		= Int();								}
		else if (Is("Data Line"))		{ section.nDataLine		= Int();								}
		else if (Is("Comment Line"))	{ section.nCommentLine	= Int();								}
		else if (Is("Include="))		{ HsImportAddList(strLine, section.astrInclude);				}
		else if (Is("Exclude="))		{ HsImportAddList(strLine, section.astrExclude);				}
		else if (Is("DirectInt"))		{ section.bDirectInt	= Int() > 0;							}
		else if (Is("EmptyMissing"))	{ section.bEmptyMissing	= Int() > 0;							}
		else if (IsAdded("IsoTime"))	{ section.bIsoTime		= Int() > 0;							}
		else if (IsAdded("StartTime"))	{ section.bStartTime	= Int() > 0;							}
		else if (IsAdded("NoTime"))		{ section.bNoTime		= Int() > 0;							}
		else if (IsAdded("JoinTime"))	{ section.bJoinTime		= Int() > 0;							}
		else if (IsAdded("NoTag"))		{ section.strNoTag		= Value();								}
		else if (IsAdded("TagHash"))
		{
			section.bTagHash	= true;
			section.dwTagHash	= static_cast<uint32_t>(std::strtoul(Value(), nullptr, 16));
		}
		else							{ return false;													}
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	LoadSections
	// [機能]	cfg を読み、区分の一覧を作る
	// [引数]	pszDataPath	: データファイルのパス(UTF-8)
	//			pszCfgDir	: cfg を探すフォルダー
	//			pszId		: 識別名。cfg の名前は「識別名.cfg」
	//			aSection	: 区分を加える配列
	// [戻値]	読込みの結果
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	EHsImportResult LoadSections(const char* pszDataPath, const char* pszCfgDir, const char* pszId,
		CHsArray<Section>& aSection)
	{
		CHsString	strName	= pszId;
		strName += ".cfg";
		CHsByteArray			abCfg;
		const EHsImportResult	eCfg	= HsImportLoadCfg(pszDataPath, pszCfgDir, strName.GetData(), abCfg, true);
		if (eCfg != EHsImportResult::Ok)
		{
			return eCfg;
		}
		CHsImportLineReader	reader;
		reader.OpenMemory(abCfg.GetData(), abCfg.GetSize());
		Section				section;
		HSS_IMPORT_CFG_CH	ch	= {};
		CHsString			strLine;
		int64_t				nTotal	= 0;
		// 行ごとに、コメントと前後の空白を除く-----------------------------------------------------
		while (reader.ReadTextLine(strLine))
		{
			strLine = HsImportTrim(HsImportGetField(HsImportGetField(strLine, ";", 0), "//", 0));
			if (strLine.IsEmpty())
			{
				continue;
			}
			// 区分の始まり。前の区分を確定する
			if (strLine.Find("[") == 0)
			{
				// チャンネルのない区分の設定は、次の区分へ持ち越される
				if (!section.aCh.IsEmpty())
				{
					if (aSection.Add(section) < 0)
					{
						return EHsImportResult::NoMemory;
					}
					section = Section();
				}
				section.strName = HsImportGetField(HsImportGetField(strLine, '[', 1), ']', 0);
				continue;
			}
			// 設定の行でなければ、チャンネル定義の行とみなす---------------------------------------
			if (ParseKey(strLine, section) || !HsImportParseCfgChannel(strLine, ch))
			{
				continue;
			}
			// 8bitの型は16bitにする
			HsImportWidenType(ch.info);
			if (++nTotal > 100000)
			{
				return EHsImportResult::Corrupt;
			}
			if (section.aCh.Add(ch) < 0)
			{
				return EHsImportResult::NoMemory;
			}
		}
		// 最後の区分の確定-------------------------------------------------------------------------
		if (!section.aCh.IsEmpty())
		{
			// 区切りの既定値が入るのは最後の区分だけ(旧版と同じ)
			if (section.strDelim.IsEmpty())
			{
				section.strDelim = ",";
			}
			if (section.strDayDelim.IsEmpty())
			{
				section.strDayDelim = "/";
			}
			if (aSection.Add(section) < 0)
			{
				return EHsImportResult::NoMemory;
			}
		}
		return EHsImportResult::Ok;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	GetDateTime
	// [機能]	「日付 時刻」の文字列を秒にする
	// [引数]	psz			: 日時の文字列
	//			strDayDelim	: 日付の区切り。空でないこと
	// [戻値]	秒。形式が違えば 0、不正な日時は -1
	// [備考]	日付は年/月/日。3番目が34以上なら月/日/年
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int32_t GetDateTime(const char* psz, const CHsString& strDayDelim)
	{
		CHsString	str	= psz;
		for (int i = 0; i < 3; ++i)
		{
			HsImportReplace(str, "  ", " ");
		}
		const CHsString	strDate	= HsImportGetField(str, ' ', 0);
		const CHsString	strTime	= HsImportGetField(str, ' ', 1);
		// 形式の確認-------------------------------------------------------------------------------
		if (HsImportGetFieldCount(strDate, strDayDelim.GetData()) < 2 || HsImportGetFieldCount(strTime, ':') < 2)
		{
			return 0;
		}
		// 年。' 付きと2桁の年を4桁にする-----------------------------------------------------------
		CHsString	strYear	= HsImportGetField(strDate, strDayDelim.GetData(), 0);
		if (strYear.Find("'") == 0)
		{
			HsImportReplace(strYear, "'", "20");
		}
		int32_t	nYear	= HsImportInt(strYear);
		if (nYear < 70)
		{
			nYear = static_cast<int32_t>(static_cast<uint32_t>(nYear) + 2000u);
		}
		else if (nYear < 100)
		{
			nYear += 1900;
		}
		// 月と日-----------------------------------------------------------------------------------
		int32_t	nMonth	= HsImportInt(HsImportGetField(strDate, strDayDelim.GetData(), 1));
		int32_t	nDay	= HsImportInt(HsImportGetField(strDate, strDayDelim.GetData(), 2));
		if (nDay > 33)			// 月/日/年
		{
			const int32_t	nTmp	= nYear;
			nYear	= nDay;
			nDay	= nMonth;
			nMonth	= nTmp;
		}
		return HsImportMkTime(nYear, nMonth, nDay, HsImportInt(HsImportGetField(strTime, ':', 0)),
			HsImportInt(HsImportGetField(strTime, ':', 1)), HsImportInt(HsImportGetField(strTime, ':', 2)));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ParseDateTime
	// [機能]	区分の指定に合わせて、日時の文字列を秒にする
	// [引数]	psz		: 日時の文字列
	//			section	: 区分。日付の区切りが空でないこと
	// [戻値]	GetDateTime と同じ
	// [備考]	IsoTime の指定があれば、'T'、時差、日付だけの形も読む
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int32_t ParseDateTime(const char* psz, const Section& section)
	{
		if (!section.bIsoTime)
		{
			return GetDateTime(psz, section.strDayDelim);
		}
		CHsString	str		= psz;
		int32_t		nShift	= 0;
		HsTextNormalizeIso(str, nShift);
		const int32_t	nTime	= GetDateTime(str, section.strDayDelim);
		return nTime > 0 ? static_cast<int32_t>(static_cast<uint32_t>(nTime) + static_cast<uint32_t>(nShift)) : nTime;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Sub
	// [機能]	32bitで桁あふれを巻き戻す引き算
	// [引数]	a	: 引かれる値
	//			b	: 引く値
	// [戻値]	a - b
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int32_t Sub(int32_t a, int32_t b)
	{
		return static_cast<int32_t>(static_cast<uint32_t>(a) - static_cast<uint32_t>(b));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Add
	// [機能]	32bitで桁あふれを巻き戻す足し算
	// [引数]	a	: 値
	//			b	: 値
	// [戻値]	a + b
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int32_t Add(int32_t a, int32_t b)
	{
		return static_cast<int32_t>(static_cast<uint32_t>(a) + static_cast<uint32_t>(b));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ExcelToTime
	// [機能]	Excelの時刻(日本時間)を秒にする
	// [引数]	d	: Excelの時刻(1900年からの日数)
	// [戻値]	1970/01/01 からの秒
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int32_t ExcelToTime(double d)
	{
		return HsImportFtol((d - 25569) * 86400 - 32400);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SkipTo
	// [機能]	ファイルを開き直し、nLine 行目の手前まで進む
	// [引数]	reader		: 読込みに使う
	//			pszUtf8Path	: ファイルのパス(UTF-8)
	//			nLine		: 行の番号(1から)。1以下は先頭
	// [戻値]	false:開けないか、行が足りない
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool SkipTo(CHsImportLineReader& reader, const char* pszUtf8Path, int32_t nLine)
	{
		CHsString	str;
		if (!reader.Open(pszUtf8Path))
		{
			return false;
		}
		for (int32_t i = 1; i < nLine; ++i)
		{
			if (!reader.ReadTextLine(str))
			{
				return false;
			}
		}
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ReadLineAt
	// [機能]	ファイルを開き直し、先頭から nLine 行目を読む(1以下は1行目)
	// [引数]	reader		: 読込みに使う
	//			pszUtf8Path	: ファイルのパス(UTF-8)
	//			nLine		: 行の番号(1から)
	//			str			: 行の出力先
	// [戻値]	false:開けないか、行がない
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool ReadLineAt(CHsImportLineReader& reader, const char* pszUtf8Path, int32_t nLine, CHsString& str)
	{
		return SkipTo(reader, pszUtf8Path, nLine) && reader.ReadTextLine(str);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ReadTagNames
	// [機能]	区分のタグ名の行を読み、区切りで分ける
	// [引数]	reader		: 読込みに使う
	//			pszUtf8Path	: ファイルのパス(UTF-8)
	//			section		: 区分
	//			astrTag		: タグ名の出力先。行が読めて列数が範囲内なら入れ替える
	// [戻値]	Ok、列が多すぎれば Corrupt、NoMemory、行がなければ GetReject の結果
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	EHsImportResult ReadTagNames(CHsImportLineReader& reader, const char* pszUtf8Path, const Section& section,
		CHsStringArray& astrTag)
	{
		CHsString	strLine;
		// 見出しがなければ、列の番号を見出しにする
		if (!section.strNoTag.IsEmpty())
		{
			if (!SkipTo(reader, pszUtf8Path, section.nDataLine) || !reader.ReadRawLine(strLine)
				|| !HsTextMatchPattern(strLine, section.strDelim, section.strNoTag))
			{
				return reader.GetReject();
			}
			astrTag.RemoveAll();
			for (int j = 0; j < section.strNoTag.GetLength(); ++j)
			{
				char	sz[16];
				std::snprintf(sz, sizeof(sz), "CH%d", j + 1);
				astrTag.Add(sz);
			}
			return EHsImportResult::Ok;
		}
		if (!ReadLineAt(reader, pszUtf8Path, section.nTagLine, strLine))
		{
			return reader.GetReject();
		}
		HsImportReplace(strLine, "\"", "");
		const int	nCount	= HsImportGetFieldCount(strLine, section.strDelim.GetData());
		if (nCount > HS_IMPORT_CHANNEL_MAX)
		{
			return EHsImportResult::Corrupt;
		}
		astrTag.RemoveAll();
		CHsImportItems	items;
		if (!items.Set(strLine))
		{
			return EHsImportResult::NoMemory;
		}
		for (int j = 0; j < nCount; ++j)
		{
			CHsString	strTag;
			if (items.Read(section.strDelim.GetData()) >= 0)
			{
				strTag = HsImportTrim(items.Item());
			}
			astrTag.Add(strTag);
		}
		return EHsImportResult::Ok;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ContainsAny
	// [機能]	どれかのタグ名が、どれかの文字列を含むかを調べる
	// [引数]	astrTag	: タグ名の一覧
	//			astrKey	: 探す文字列の一覧
	// [戻値]	true:含む。astrKey が空なら false
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool ContainsAny(const CHsStringArray& astrTag, const CHsStringArray& astrKey)
	{
		for (int64_t j = 0; j < astrKey.GetSize(); ++j)
		{
			for (int64_t k = 0; k < astrTag.GetSize(); ++k)
			{
				if (astrTag[k].Find(astrKey[j].GetData()) >= 0)
				{
					return true;
				}
			}
		}
		return false;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SelectSection
	// [機能]	識別の文字列とタグ名の条件が合う区分を選ぶ
	// [引数]	reader		: 読込みに使う
	//			pszUtf8Path	: ファイルのパス(UTF-8)
	//			aSection	: 区分の一覧
	//			pSection	: 選んだ区分の出力先
	//			astrTag		: 最後に分けたタグ名の行の一覧の出力先
	//			bReadUnmatched	: どれも合わないとき、true なら調べた最後の区分で読み進み(旧版と同じ)、
	//							  false なら Unsupported
	// [戻値]	Ok、Unsupported、Corrupt、NoMemory、行がなければ GetReject の結果
	// [備考]	Exclude に当たったときは、bReadUnmatched によらず Unsupported
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	EHsImportResult SelectSection(CHsImportLineReader& reader, const char* pszUtf8Path,
		const CHsArray<Section>& aSection, const Section*& pSection, CHsStringArray& astrTag, bool bReadUnmatched)
	{
		pSection = nullptr;
		bool		bMatched	= false;
		CHsString	strLine;
		for (int64_t i = 0; i < aSection.GetSize(); ++i)
		{
			const Section&	section	= aSection[i];
			pSection = &section;
			// 識別の文字列の確認-------------------------------------------------------------------
			if (section.strDelim.IsEmpty())
			{
				continue;
			}
			// 後から加えた条件のある区分は、行がなければ次の区分を調べる
			const bool	bAdded	= section.bTagHash || !section.strNoTag.IsEmpty();
			if (section.nCheckLine > 0 && !section.strCheck.IsEmpty())
			{
				if (!ReadLineAt(reader, pszUtf8Path, section.nCheckLine, strLine))
				{
					if (bAdded && !reader.HasError())
					{
						continue;
					}
					return reader.GetReject();
				}
				if (strLine.Find(section.strCheck.GetData()) < 0)
				{
					continue;
				}
			}
			// タグ名の行を区切りで分ける-----------------------------------------------------------
			const EHsImportResult	eTags	= ReadTagNames(reader, pszUtf8Path, section, astrTag);
			if (bAdded && (eTags == EHsImportResult::Unsupported || eTags == EHsImportResult::Corrupt))
			{
				continue;
			}
			if (eTags != EHsImportResult::Ok)
			{
				return eTags;
			}
			if (section.bTagHash && HsTextTagHash(astrTag) != section.dwTagHash)
			{
				continue;
			}
			// 含むべき文字列と、除外する文字列の確認-----------------------------------------------
			if (!ContainsAny(astrTag, section.astrInclude))
			{
				continue;
			}
			if (ContainsAny(astrTag, section.astrExclude))
			{
				return EHsImportResult::Unsupported;		// 後の区分は調べない
			}
			bMatched = true;
			break;
		}
		// 合う区分がないファイルは、後の形式に譲る-------------------------------------------------
		if (!bMatched && !bReadUnmatched)
		{
			return EHsImportResult::Unsupported;
		}
		// 選んだ区分の確認-------------------------------------------------------------------------
		// 区分がない、区切りがない場合、旧版は停止しないか異常終了する
		if (!pSection || pSection->strDelim.IsEmpty())
		{
			return EHsImportResult::Corrupt;
		}
		if (astrTag.IsEmpty())
		{
			return EHsImportResult::Unsupported;		// どの区分もタグ名の行まで進まない。旧版は異常終了する
		}
		return EHsImportResult::Ok;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ReadComment
	// [機能]	区分のコメントの行を読む
	// [引数]	reader		: 読込みに使う
	//			pszUtf8Path	: ファイルのパス(UTF-8)
	//			section		: 区分。コメントの行が0以下なら空にする(行は1行目を読む)
	//			strComment	: コメントの出力先
	// [戻値]	false:行がない
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool ReadComment(CHsImportLineReader& reader, const char* pszUtf8Path, const Section& section,
		CHsString& strComment)
	{
		if (!ReadLineAt(reader, pszUtf8Path, section.nCommentLine, strComment))
		{
			return false;
		}
		if (section.nCommentLine > 0)
		{
			HsImportReplace(strComment, "\"", "");
		}
		else
		{
			strComment.Empty();
		}
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ReadSampleTime
	// [機能]	データの1行から日時の列を取り出して秒にする
	// [引数]	strLine	: データの行
	//			section	: 区分。TimeType が 0、3 なら日付の区切りが空でないこと
	// [戻値]	秒。TimeType が 0～3 以外は 0
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int32_t ReadSampleTime(const CHsString& strLine, const Section& section)
	{
		const char*	pszDelim	= section.strDelim.GetData();
		CHsString	str			= HsImportGetField(strLine, pszDelim, section.nColDay - 1);
		if (section.nColTime > 0)
		{
			str += " ";
			str += HsImportGetField(strLine, pszDelim, section.nColTime - 1);
		}
		HsImportReplace(str, "\"", "");
		switch (section.nTimeType)
		{
		case 0:
		case 3:
			return ParseDateTime(str, section);
		case 1:
			return HsImportInt(str);
		case 2:
			return ExcelToTime(HsImportDouble(str));
		}
		return 0;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	EstimateInterval
	// [機能]	先頭の100行までから、開始時刻と、時刻の差の平均の間隔を求める
	// [引数]	reader	: データの先頭まで読んだファイル
	//			section	: 区分
	//			timing	: nStartTime と dInterval の設定先
	// [戻値]	Ok、Corrupt、差が1つもないか開始時刻が不正なら GetReject の結果
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	EHsImportResult EstimateInterval(CHsImportLineReader& reader, const Section& section, Timing& timing)
	{
		int32_t		nTotal		= 0;
		int32_t		nPre		= 0;
		int			nCnt		= 0;
		bool		bIncorrect	= false;
		CHsString	strLine;
		for (int i = 0; i < 100; ++i)
		{
			if (!reader.ReadTextLine(strLine))
			{
				break;
			}
			if (HsImportGetFieldCount(strLine, section.strDelim.GetData()) < 3)
			{
				continue;
			}
			// 日付の区切りがないまま日時を解釈すると旧版は停止しない
			if ((section.nTimeType == 0 || section.nTimeType == 3) && section.strDayDelim.IsEmpty())
			{
				return EHsImportResult::Corrupt;
			}
			const int32_t	nTime	= ReadSampleTime(strLine, section);
			// 差の合計。時刻が戻っていれば異常の印を付ける-----------------------------------------
			if (i > 0)
			{
				const int32_t	nDelta	= Sub(nTime, nPre);
				bIncorrect	= bIncorrect || nDelta < 0;
				nTotal		= Add(nTotal, nDelta);
				++nCnt;
			}
			else
			{
				timing.nStartTime = nTime;
			}
			nPre = nTime;
		}
		if (nCnt < 1)
		{
			return reader.GetReject();
		}
		// 平均の間隔。異常なら1秒にする------------------------------------------------------------
		double&	dInterval	= timing.dInterval;
		dInterval = static_cast<double>(nTotal) / nCnt;
		if (nTotal % nCnt < 1)
		{
			dInterval = static_cast<double>(nTotal / nCnt);
		}
		if (dInterval > 58 && dInterval < 62)		// 1分周期の記録の誤差
		{
			dInterval = 60.0;
		}
		if (dInterval <= 0.0 || bIncorrect)
		{
			dInterval = 1.0;
		}
		if (timing.nStartTime < 1)
		{
			return reader.GetReject();
		}
		return EHsImportResult::Ok;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SetFixedInterval
	// [機能]	周波数が固定の場合の、周波数と、時刻の空きを埋める間隔 [sec]を求める
	// [引数]	section	: 区分
	//			timing	: 設定先
	// [戻値]	なし
	// [備考]	時間の単位が秒から週の範囲外なら、間隔は変えない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void SetFixedInterval(const Section& section, Timing& timing)
	{
		timing.nFreqType	= section.nDefTimeType;
		timing.dFreq		= section.dDefTimeFreq;
		static constexpr double	UNIT_SEC[]	= { 1.0, 60.0, 3600.0, 3600.0 * 24.0, 3600.0 * 24.0 * 7.0 };
		if (timing.nFreqType >= HS_TMD_TIME_SEC && timing.nFreqType <= HS_TMD_TIME_WEEK)
		{
			const double	d	= UNIT_SEC[timing.nFreqType - HS_TMD_TIME_SEC] / timing.dFreq;
			timing.nInterval = HsImportFtol(1.0 > d ? 1.0 : d);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ReadStartDay
	// [機能]	先頭のデータの行の日付の0時を、開始時刻にする
	// [引数]	reader	: データの先頭まで読んだファイル
	//			section	: 区分
	//			timing	: nStartTime の設定先
	// [戻値]	Ok、日付の区切りの指定がなければ Corrupt、行がないか日付でなければ GetReject の結果
	// [備考]	旧版にない設定(StartDay)。時刻の列が 1～48 のような番号で、時刻として読めないファイルに使う
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	EHsImportResult ReadStartDay(CHsImportLineReader& reader, const Section& section, Timing& timing)
	{
		CHsString	strLine;
		if (section.strDayDelim.IsEmpty())
		{
			return EHsImportResult::Corrupt;
		}
		if (!reader.ReadTextLine(strLine))
		{
			return reader.GetReject();
		}
		CHsString	strDay	= HsImportGetField(strLine, section.strDelim.GetData(), section.nColDay - 1);
		HsImportReplace(strDay, "\"", "");
		strDay += " 0:00:00";
		timing.nStartTime = GetDateTime(strDay, section.strDayDelim);
		return timing.nStartTime < 1 ? reader.GetReject() : EHsImportResult::Ok;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ReadStartTime
	// [機能]	日時の読める最初のデータの行の日時を、開始時刻にする
	// [引数]	reader	: データの先頭まで読んだファイル
	//			section	: 区分
	//			timing	: nStartTime の設定先
	// [戻値]	Ok、日付の区切りの指定がなければ Corrupt、100行までに日時がなければ GetReject の結果
	// [備考]	旧版にない設定(StartTime)。周波数が固定のときに使う
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	EHsImportResult ReadStartTime(CHsImportLineReader& reader, const Section& section, Timing& timing)
	{
		if ((section.nTimeType == 0 || section.nTimeType == 3) && section.strDayDelim.IsEmpty())
		{
			return EHsImportResult::Corrupt;
		}
		CHsString	strLine;
		for (int i = 0; i < 100 && reader.ReadRawLine(strLine) && !strLine.IsEmpty(); ++i)
		{
			const int32_t	nTime	= ReadSampleTime(strLine, section);
			if (nTime > 0)
			{
				timing.nStartTime = nTime;
				return EHsImportResult::Ok;
			}
		}
		return reader.GetReject();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ReadTiming
	// [機能]	開始時刻とサンプリング周期を求める
	// [引数]	reader		: 読込みに使う
	//			pszUtf8Path	: ファイルのパス(UTF-8)
	//			section		: 区分
	//			timing		: 設定先
	// [戻値]	Ok、Unsupported、Corrupt、データの先頭まで行がないなどは GetReject の結果
	// [備考]	周波数の指定がなければ、先頭の100行までの時刻の差の平均から求める
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	EHsImportResult ReadTiming(CHsImportLineReader& reader, const char* pszUtf8Path, const Section& section,
		Timing& timing)
	{
		if ((section.nEqualInt < 1 || section.bNoTime) && section.nDefTimeType < 0)
		{
			return EHsImportResult::Unsupported;
		}
		if (!SkipTo(reader, pszUtf8Path, section.nDataLine))
		{
			return reader.GetReject();
		}
		if (section.nDefTimeType < 0)
		{
			return EstimateInterval(reader, section, timing);
		}
		SetFixedInterval(section, timing);
		if (section.bNoTime)
		{
			return EHsImportResult::Ok;
		}
		if (section.bStartTime)
		{
			return ReadStartTime(reader, section, timing);
		}
		return section.bStartDay ? ReadStartDay(reader, section, timing) : EHsImportResult::Ok;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MakeHeader
	// [機能]	TMD のヘッダーを作る
	// [引数]	section		: 区分
	//			timing		: 開始時刻と周期
	//			strComment	: コメントの行
	//			pszId		: 識別名。装置名にする
	// [戻値]	ヘッダー。ステップの大きさと数は 0
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	HSS_TMD_HEADER MakeHeader(const Section& section, const Timing& timing, const CHsString& strComment,
		const char* pszId)
	{
		HSS_TMD_HEADER	header	= HsImportNewHeader();
		HsImportPutSjis(header.szTime, sizeof(header.szTime), HsImportTimeText(timing.nStartTime));
		header.cSmpRateType	= static_cast<int8_t>(timing.nFreqType);
		header.fSmpRate		= HsImportFloat(timing.dInterval > 0.0
			? 60.0 / timing.dInterval : (timing.dFreq >= 0.0 ? timing.dFreq : 1.0));
		CHsTmdImage::PutField(header.szDeviceName, sizeof(header.szDeviceName), pszId);
		HsImportPutSjis(header.szzComment[0], sizeof(header.szzComment[0]), section.strName);
		HsImportPutSjis(header.szzComment[1], sizeof(header.szzComment[1]), strComment);
		return header;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MakeDefaultInfo
	// [機能]	cfg に定義のない列の、float のチャンネル情報を作る
	// [引数]	strOrg	: タグ名。"名前(単位)" の形なら単位を分ける
	// [戻値]	チャンネル情報
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	HSS_TMD_DATAINFO MakeDefaultInfo(const CHsString& strOrg)
	{
		HSS_TMD_DATAINFO	info	= {};
		info.fSlope		= 1.0f;
		info.fMax		= 100.0f;
		info.fFull		= 100.0f;
		info.cDigit		= -1;
		info.cDataType	= HS_TMD_TYPE_R32;
		const CHsString	strTag	= HsImportGetField(strOrg, '(', 0);
		HsImportPutSjis(info.szTagName, sizeof(info.szTagName), strTag);
		HsImportPutSjis(info.szDataName, sizeof(info.szDataName), strTag);
		HsImportPutSjis(info.szUnit, sizeof(info.szUnit), HsImportGetField(HsImportGetField(strOrg, '(', 1), ')', 0));
		return info;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MakeChannels
	// [機能]	列ごとのチャンネル情報と、列からチャンネルへの対応を作る
	// [引数]	section		: 区分
	//			astrTag		: 列ごとのタグ名
	//			channels	: 追加先
	// [戻値]	false:メモリ不足
	// [備考]	cfg の数式の欄(元の列名)が列のタグ名と一致する定義を使う
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool MakeChannels(const Section& section, const CHsStringArray& astrTag, Channels& channels)
	{
		CHsStringArray	astrRef;
		for (int64_t i = 0; i < section.aCh.GetSize(); ++i)
		{
			const HSS_IMPORT_CFG_CH&	def	= section.aCh[i];
			const CHsString	strFormula	= HsImportRawField(def.info.szTagName, sizeof(def.info.szTagName))
				+ "=" + def.strFunc;
			astrRef.Add(HsImportTrim(HsImportGetField(strFormula, '=', 1)));
		}
		// 列ごとに、定義があれば使い、なければ float で作る----------------------------------------
		channels.nColumns = static_cast<int>(astrTag.GetSize());
		for (int i = 0; i < channels.nColumns; ++i)
		{
			const CHsString&	strOrg	= astrTag[i];
			if (strOrg.IsEmpty() || (section.bJoinTime && i == 1))
			{
				channels.anRef.Add(-1);
				continue;
			}
			const int64_t		nDef	= astrRef.Find(strOrg);
			HSS_TMD_DATAINFO	info	= nDef < 0 ? MakeDefaultInfo(strOrg) : section.aCh[nDef].info;
			HsImportPutSjis(info.szDeviceName, sizeof(info.szDeviceName), section.strDevice);
			const int64_t	nCh	= channels.aCh.Add(info);
			if (nCh < 0)
			{
				return false;
			}
			channels.anRef.Add(static_cast<int>(nCh));
		}
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	IsTimeTag
	// [機能]	時刻のチャンネル(タグ名が TIME)かを調べる
	// [引数]	info	: チャンネル情報
	// [戻値]	true:時刻のチャンネル
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool IsTimeTag(const HSS_TMD_DATAINFO& info)
	{
		return HsImportRawField(info.szTagName, sizeof(info.szTagName)) == "TIME";
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	AddTimeChannel
	// [機能]	cfg に TIME があって列にない場合は、時刻のチャンネルを先頭に加える
	// [引数]	section		: 区分
	//			channels	: 追加先
	// [戻値]	false:メモリ不足
	// [備考]	1列目はそのチャンネルになる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool AddTimeChannel(const Section& section, Channels& channels)
	{
		CHsArray<HSS_TMD_DATAINFO>&	aCh		= channels.aCh;
		CHsIntArray&				anRef	= channels.anRef;
		for (int64_t i = 0; i < section.aCh.GetSize(); ++i)
		{
			if (!IsTimeTag(section.aCh[i].info))
			{
				continue;
			}
			bool	bFound	= false;
			for (int64_t j = 0; !bFound && j < aCh.GetSize(); ++j)
			{
				bFound = IsTimeTag(aCh[j]);
			}
			if (!bFound)
			{
				HSS_TMD_DATAINFO	info	= section.aCh[i].info;
				HsImportPutSjis(info.szDeviceName, sizeof(info.szDeviceName), section.strDevice);
				if (!aCh.InsertAt(0, info))
				{
					return false;
				}
				for (int64_t j = 0; j < anRef.GetSize(); ++j)
				{
					if (anRef[j] >= 0)
					{
						++anRef[j];
					}
				}
				if (!anRef.IsEmpty())
				{
					anRef[0] = -1;
				}
			}
			break;
		}
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ReadTime
	// [機能]	行の先頭の項目を時刻にする
	// [引数]	items	: 先頭の項目を読んだ行
	//			section	: 区分。TimeType が 0 なら日付の区切りが空でないこと
	//			now		: 時刻の出力先。TimeType に対応する方だけを変える
	// [戻値]	false:時刻が不正な行。使わない
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool ReadTime(CHsImportItems& items, const Section& section, RowTime& now)
	{
		const char*	pszDelim	= section.strDelim.GetData();
		if (section.nTimeType == 0)
		{
			if (section.nColTime > 0)
			{
				CHsString	strAll	= items.Item();
				strAll += section.strDelim;
				strAll += items.Next();		// 項目が1つの行は、旧版は異常終了する
				CHsString	str		= HsImportGetField(strAll, pszDelim, section.nColDay - 1);
				const bool	bOk		= !str.IsEmpty();
				str += " ";
				str += HsImportGetField(strAll, pszDelim, section.nColTime - 1);
				now.tDat = ParseDateTime(str, section);
				return bOk;
			}
			now.tDat = ParseDateTime(items.Item(), section);
			return !(now.tDat < 1);
		}
		if (section.nTimeType == 1)
		{
			now.tDat = HsImportFtol(HsImportDouble(items.Item()));
			return !(now.tDat < 1);
		}
		if (section.nTimeType == 2)
		{
			now.dDat = HsImportDouble(items.Item());
			return !(now.dDat < 1);
		}
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	PutTime
	// [機能]	時刻の型に合わせて、先頭のチャンネルに時刻を書く
	// [引数]	step		: 作業領域
	//			nTimeType	: TimeType。0～2 以外は何も書かない
	//			time		: 時刻
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void PutTime(CHsImportStepData& step, int32_t nTimeType, const RowTime& time)
	{
		if (nTimeType == 0 || nTimeType == 1)
		{
			step.SetRaw(0, 0, &time.tDat, sizeof(time.tDat));
		}
		else if (nTimeType == 2)
		{
			step.SetRaw(0, 0, &time.dDat, sizeof(time.dDat));
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	PutItem
	// [機能]	1項目の値を型に合わせて作業領域に書く
	// [引数]	psz		: 項目の文字列
	//			section	: 区分
	//			info	: チャンネル情報
	//			nCh		: チャンネルの番号
	//			step	: 作業領域
	// [戻値]	false:日付の区切りがなく、日時を解釈できない
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool PutItem(const char* psz, const Section& section, const HSS_TMD_DATAINFO& info, int nCh,
		CHsImportStepData& step)
	{
		// 整数の型は、文字列を整数にしてそのまま書く
		if (section.bDirectInt)
		{
			const int	nType	= step.GetDataType(nCh);
			if (nType == HS_TMD_TYPE_U16 || nType == HS_TMD_TYPE_S16)
			{
				const uint16_t	n	= static_cast<uint16_t>(HsImportInt(psz));
				step.SetRaw(nCh, 0, &n, sizeof(n));
			}
			else if (nType == HS_TMD_TYPE_U32 || nType == HS_TMD_TYPE_S32)
			{
				const int32_t	n	= HsImportInt(psz);
				step.SetRaw(nCh, 0, &n, sizeof(n));
			}
			else
			{
				step.SetValue(nCh, 0, HsImportDouble(psz));
			}
		}
		else if (info.cDataType == HS_TMD_TYPE_TIME)
		{
			if (section.strDayDelim.IsEmpty())
			{
				return false;		// 旧版は停止しない
			}
			const int32_t	t	= ParseDateTime(psz, section);
			step.SetRaw(nCh, 0, &t, sizeof(t));
		}
		else
		{
			step.SetValue(nCh, 0, HsImportDouble(psz));
		}
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	PutMissing
	// [機能]	欠測の値を型に合わせて作業領域に書く
	// [引数]	nCh		: チャンネルの番号
	//			step	: 作業領域
	// [戻値]	false:欠測の値がない型(時刻と接点)。何も書かない
	// [備考]	実数は NaN、整数は型の端の値(換算をせずに書く)
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool PutMissing(int nCh, CHsImportStepData& step)
	{
		const auto	Put	= [nCh, &step](auto value) { step.SetRaw(nCh, 0, &value, sizeof(value)); };
		switch (step.GetDataType(nCh))
		{
		case HS_TMD_TYPE_R32:	Put(std::numeric_limits<float>::quiet_NaN());		return true;
		case HS_TMD_TYPE_R64:	Put(std::numeric_limits<double>::quiet_NaN());		return true;
		case HS_TMD_TYPE_U16:	Put(std::numeric_limits<uint16_t>::max());			return true;
		case HS_TMD_TYPE_S16:	Put(std::numeric_limits<int16_t>::min());			return true;
		case HS_TMD_TYPE_U32:	Put(std::numeric_limits<uint32_t>::max());			return true;
		case HS_TMD_TYPE_S32:	Put(std::numeric_limits<int32_t>::min());			return true;
		}
		return false;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ExcludeMissing
	// [機能]	整数の型の欠測の値が、有効範囲の外になるように限界を変える
	// [引数]	info	: 欠測の値を書いたチャンネルの情報
	// [戻値]	なし
	// [備考]	有効範囲は換算した後の値で、限界の値は含まない。換算の傾きが負なら反対側の限界を変える。
	//			32bit は、float の限界で区別できる幅を欠測にする。cfg の限界のほうが狭ければ変えない。
	//			実数の型(NaN)と、傾きが 0 や非数のチャンネルは変えない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void ExcludeMissing(HSS_TMD_DATAINFO& info)
	{
		double	dRaw	= 0.0;		// 欠測になる記録値の、実データの側の端
		switch (info.cDataType)
		{
		case HS_TMD_TYPE_U16:	dRaw = 65535.0;				break;
		case HS_TMD_TYPE_S16:	dRaw = -32768.0;			break;
		case HS_TMD_TYPE_U32:	dRaw = 4294967040.0;		break;
		case HS_TMD_TYPE_S32:	dRaw = -2147483520.0;		break;
		default:				return;
		}
		const CHsScaleData	scale(info, false);
		const double		dSlope	= scale.GetScaleA();
		const double		dLimit	= scale.Convert(dRaw);
		if (dSlope == 0.0 || !std::isfinite(dLimit))
		{
			return;
		}
		// float に丸めた限界が、欠測の値の内側(実データの側)か同じになるようにする
		float	fLimit	= HsImportFloat(dLimit);
		if ((dRaw > 0.0) == (dSlope > 0.0))
		{
			if (fLimit > dLimit)
			{
				fLimit = std::nextafter(fLimit, -std::numeric_limits<float>::infinity());
			}
			info.fMaxLimit = std::min(info.fMaxLimit, fLimit);
		}
		else
		{
			if (fLimit < dLimit)
			{
				fLimit = std::nextafter(fLimit, std::numeric_limits<float>::infinity());
			}
			info.fMinLimit = std::max(info.fMinLimit, fLimit);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	PutRow
	// [機能]	2列目以降の値を作業領域に書く
	// [引数]	items		: 先頭の項目を読んだ行
	//			section		: 区分
	//			channels	: チャンネル。欠測の値を書いたチャンネルを記録する
	//			step		: 作業領域
	// [戻値]	false:PutItem の失敗
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool PutRow(CHsImportItems& items, const Section& section, Channels& channels, CHsImportStepData& step)
	{
		// 日時の列がなければ、読んである先頭の項目もデータ
		for (int i = section.bNoTime ? 0 : 1; i < channels.nColumns; ++i)
		{
			// 項目が足りない行は、直前の項目を使う(旧版と同じ。EmptyMissing なら欠測)
			const int64_t	nLen	= i == 0 ? 0 : items.Read(section.strDelim.GetData());
			const int	nCh	= channels.anRef[i];
			if (nCh < 0)
			{
				continue;
			}
			items.SkipQuote();
			// 引用符と空白しかない欄は、空とする
			const char*	psz		= items.Item();
			const bool	bEmpty	= section.bEmptyMissing && (nLen < 0 || psz[std::strspn(psz, " \t\"")] == '\0');
			if (bEmpty && PutMissing(nCh, step))
			{
				channels.abMissed[nCh] = 1;
				continue;
			}
			if (!PutItem(items.Item(), section, channels.aCh[nCh], nCh, step))
			{
				return false;
			}
		}
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FillGap
	// [機能]	時刻の空きがあれば、埋める行の時刻を1間隔進める
	// [引数]	section		: 区分
	//			nInterval	: 埋める間隔 [sec]
	//			step		: 作業領域
	//			now			: 読んだ行の時刻
	//			pre			: 直前に書いた時刻。埋める間は進める
	//			bFill		: true:空きを埋めている
	// [戻値]	false:埋められない空き
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool FillGap(const Section& section, int32_t nInterval, const CHsImportStepData& step, const RowTime& now,
		RowTime& pre, bool& bFill)
	{
		if (step.GetStepNum() > 0 && section.nEqualInt < 1 && section.nTimeType != 2)
		{
			const int32_t	nDiff	= Sub(now.tDat, pre.tDat);
			if (nDiff > nInterval)
			{
				// 周期が0以下だと旧版は停止しない。大きすぎる飛びは、埋める前に打ち切る
				if (nInterval <= 0
					|| (!bFill && nDiff / nInterval > HS_IMPORT_DATA_MAX / step.GetStepSize()))
				{
					return false;
				}
				bFill		= true;
				pre.tDat	= Add(pre.tDat, nInterval);
			}
			else
			{
				bFill = false;
			}
		}
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CountRest
	// [機能]	空行で読むのをやめた後ろに、データらしい行(数字を含む行)がいくつあるかを数える
	// [引数]	reader		: 空行まで読んだファイル
	//			progress	: 進捗の通知
	//			nRest		: 行の数の出力先
	// [戻値]	false:利用者による中止
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool CountRest(CHsImportLineReader& reader, CHsImportProgress& progress, int64_t& nRest)
	{
		CHsString	strLine;
		nRest	= 0;
		while (reader.ReadRawLine(strLine))
		{
			nRest += std::strpbrk(strLine, "0123456789") != nullptr;
			if (!progress.Notify(reader.GetPos()))
			{
				return false;
			}
		}
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ReadData
	// [機能]	データの行を読み、時刻の空きを埋めながらイメージに足す。空行で打ち切る
	// [引数]	reader		: データの先頭まで読んだファイル
	//			section		: 区分
	//			channels	: チャンネル
	//			timing		: 開始時刻と、行の間隔
	//			step		: 作業領域
	//			image		: 出力するTMDイメージ
	//			progress	: 進捗の通知。空きを埋める間も通知する
	//			nRest		: 空行の後ろに残った、データらしい行の数の出力先
	// [戻値]	Ok、Canceled、NoMemory、Corrupt、追加の失敗。読込みの誤りは呼ぶ側で調べる
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	EHsImportResult ReadData(CHsImportLineReader& reader, const Section& section, Channels& channels,
		const Timing& timing, CHsImportStepData& step, CHsTmdImage& image, CHsImportProgress& progress,
		int64_t& nRest)
	{
		CHsString		strLine;
		CHsImportItems	items;
		RowTime			now, pre;
		int32_t			tNext	= timing.nStartTime;	// StartDay の指定があるときの、次の行の時刻
		bool			bFill	= false;		// 時刻の空きを埋めている間は、次の行を読まない
		for (;;)
		{
			if (!progress.Notify(reader.GetPos()))
			{
				return EHsImportResult::Canceled;
			}
			// 次の行を読み、先頭の項目を時刻にする-------------------------------------------------
			if (!bFill)
			{
				if (!reader.ReadRawLine(strLine))
				{
					break;
				}
				if (strLine.IsEmpty())		// 空行で打ち切る
				{
					if (!CountRest(reader, progress, nRest))
					{
						return EHsImportResult::Canceled;
					}
					break;
				}
				if (!items.Set(strLine))
				{
					return EHsImportResult::NoMemory;
				}
				items.Read(section.strDelim.GetData());
				items.SkipQuote();
				if (section.nTimeType == 0 && section.strDayDelim.IsEmpty() && !section.bNoTime)
				{
					return EHsImportResult::Corrupt;		// 旧版は停止しない
				}
				if (!section.bNoTime && !ReadTime(items, section, now))
				{
					continue;
				}
				if (section.bStartDay && section.nDefTimeType >= 0)
				{
					now.tDat	= tNext;
					tNext		= Add(tNext, timing.nInterval);
				}
			}
			if (!FillGap(section, timing.nInterval, step, now, pre, bFill))
			{
				return EHsImportResult::Corrupt;
			}
			// 1ステップ分の値を書く。埋める間は時刻だけを替える------------------------------------
			if (bFill)
			{
				PutTime(step, section.nTimeType, pre);
			}
			else
			{
				if (!section.bNoTime)
				{
					PutTime(step, section.nTimeType, now);
				}
				pre = now;
				if (!PutRow(items, section, channels, step))
				{
					return EHsImportResult::Corrupt;
				}
			}
			const EHsImportResult	eAdd	= step.Append(image, 0);
			if (eAdd != EHsImportResult::Ok)
			{
				return eAdd;
			}
		}
		return EHsImportResult::Ok;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsReadDelimText
// [機能]	区切りテキストを、「識別名.cfg」の区分に従って読み、TMDイメージにする
// [引数]	pszUtf8Path		: データファイルのパス(UTF-8)
//			image			: 出力先
//			pProgress		: 進捗の通知先
//			pszCfgDir		: cfg を探すフォルダー
//			pszId			: 識別名。cfg の名前と、ヘッダーの装置名に使う
//			bReadUnmatched	: どの区分にも合わないとき、true なら調べた最後の区分で読み、false なら Unsupported
// [戻値]	読込みの結果
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsImportResult HsReadDelimText(const char* pszUtf8Path, CHsTmdImage& image, IHsProgress* pProgress,
	const char* pszCfgDir, const char* pszId, bool bReadUnmatched)
{
	// ファイルを開く-------------------------------------------------------------------------------
	CHsImportLineReader	reader;
	if (!reader.Open(pszUtf8Path))
	{
		return EHsImportResult::OpenError;
	}
	// 文字コードは最初に1回だけ調べる。開き直しても変わらない
	reader.SetUtf8(HsImportDetectUtf8(pszUtf8Path));

	// cfg の読込みと区分の選択=====================================================================
	CHsArray<Section>		aSection;
	const EHsImportResult	eCfg	= LoadSections(pszUtf8Path, pszCfgDir, pszId, aSection);
	if (eCfg != EHsImportResult::Ok)
	{
		return eCfg;
	}
	const Section*			pSection	= nullptr;
	CHsStringArray			astrTag;
	const EHsImportResult	eSelect		= SelectSection(reader, pszUtf8Path, aSection, pSection, astrTag,
		bReadUnmatched);
	if (eSelect != EHsImportResult::Ok)
	{
		return eSelect;
	}
	const Section&	section	= *pSection;

	// コメントの行=================================================================================
	CHsString	strComment;
	if (!ReadComment(reader, pszUtf8Path, section, strComment))
	{
		return reader.GetReject();
	}

	// 開始時刻とサンプリング周期===================================================================
	Timing					timing;
	const EHsImportResult	eTiming	= ReadTiming(reader, pszUtf8Path, section, timing);
	if (eTiming != EHsImportResult::Ok)
	{
		return eTiming;
	}

	// ヘッダーとチャンネル情報=====================================================================
	HSS_TMD_HEADER	header	= MakeHeader(section, timing, strComment, pszId);
	Channels		channels;
	if (!MakeChannels(section, astrTag, channels) || !AddTimeChannel(section, channels)
		|| !channels.abMissed.SetSize(channels.aCh.GetSize()))
	{
		return EHsImportResult::NoMemory;
	}

	// データの読込み===============================================================================
	if (!SkipTo(reader, pszUtf8Path, section.nDataLine))
	{
		return reader.GetReject();
	}
	CHsImportStepData		step;
	const EHsImportResult	eMake	= step.Create(image, header, channels.aCh, 1);
	if (eMake != EHsImportResult::Ok)
	{
		return eMake;
	}
	CHsImportProgress		progress(pProgress, reader.GetSize());
	int64_t					nRest	= 0;
	const EHsImportResult	eRead	= ReadData(reader, section, channels, timing, step, image, progress, nRest);
	if (eRead != EHsImportResult::Ok)
	{
		return eRead;
	}
	// 欠測の値を書いた整数のチャンネルは、有効範囲を変える=========================================
	for (int64_t i = 0; i < channels.aCh.GetSize(); ++i)
	{
		if (channels.abMissed[i])
		{
			ExcludeMissing(channels.aCh[i]);
			image.SetChannel(i, channels.aCh[i]);
		}
	}
	// ステップ数の確定=============================================================================
	const EHsImportResult	eFinish	= HsImportFinish(reader, step, header, image, progress);
	// 空行の後ろにデータが残っていれば、その分もステップ数に数える。本体は、途中で切れたデータとして知らせる
	if (eFinish == EHsImportResult::Ok && nRest > 0)
	{
		header.dwStepNum = static_cast<uint32_t>(std::min<int64_t>(header.dwStepNum + nRest, UINT32_MAX));
		image.SetHeader(header);
	}
	return eFinish;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsReadMF_TXT
// [機能]	区切りテキストを MF_TXT.cfg の区分に従って読む
// [引数]	pszUtf8Path	: データファイルのパス(UTF-8)
//			image		: 出力先
//			pProgress	: 進捗の通知先
//			pszCfgDir	: MF_TXT.cfg を探すフォルダー
// [戻値]	読込みの結果。どの区分にも合わなければ Unsupported
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsImportResult HsReadMF_TXT(const char* pszUtf8Path, CHsTmdImage& image, IHsProgress* pProgress, const char* pszCfgDir)
{
	return HsReadDelimText(pszUtf8Path, image, pProgress, pszCfgDir, "MF_TXT", false);
}
