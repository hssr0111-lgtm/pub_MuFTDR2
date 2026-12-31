//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	test_text_cfg.cpp
//	目的		:	区切りテキストの読込設定の作成(推定、区分の作成、cfg への差し込み)を確かめる。
//					作った設定で MF_TXT を読み、元の値と比べる
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include "import/HsImportCommon.h"
#include "import/HsTextCfg.h"
#include "lib/HsMeas/HsDataMF.h"
#include "lib/base/HsConv.h"
#include "HsTest.h"

namespace
{
	namespace fs = std::filesystem;

	fs::path	s_dir;

	std::string ToUtf8(const fs::path& path)
	{
		const std::u8string	str	= path.u8string();
		return std::string(str.begin(), str.end());
	}

	std::string U8(const char8_t* psz)	{ return reinterpret_cast<const char*>(psz);	}

	std::string Sjis(const std::string& str)
	{
		const CHsString	s	= CHsConv::Utf8ToSjis(str.c_str());
		return std::string(s.GetData(), static_cast<size_t>(s.GetLength()));
	}

	void WriteText(const fs::path& path, const std::string& str)
	{
		std::ofstream(path, std::ios::binary | std::ios::trunc) << str;
	}

	std::string ReadAll(const fs::path& path)
	{
		std::ifstream	file(path, std::ios::binary);
		return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
	}

	// 空のフォルダーを作る
	fs::path NewDir()
	{
		static int		n	= 0;
		const fs::path	dir	= s_dir / (u8"d" + HsTestTempName(u8"") + u8"_" + fs::path(std::to_string(++n)).u8string());
		fs::create_directories(dir);
		return dir;
	}

	// 読んだ結果
	struct Result
	{
		EHsImportResult	eResult	= EHsImportResult::Unsupported;
		CHsDataMF		data;

		bool		Ok() const					{ return eResult == EHsImportResult::Ok;	}
		std::string	Start() const				{ return data.GetStartTimeText().GetData();	}
		std::string	Tag(int c) const			{ return data.GetChannel(c).GetTagName().GetData();	}
		std::string	Name(int c) const			{ return data.GetChannel(c).GetDataName().GetData();	}
		std::string	Unit(int c) const			{ return data.GetChannel(c).GetUnit().GetData();	}
		double		At(int c, int r) const		{ return data.GetData(c, r);	}
		bool		Missing(int c, int r) const
		{
			const double	d	= data.GetData(c, r);
			return std::isnan(d) || !data.GetChannel(c).IsValidValue(d);
		}
	};

	void Read(const fs::path& path, Result& r)
	{
		CHsTmdImage	image;
		r.eResult = HsReadMF_TXT(ToUtf8(path).c_str(), image, nullptr, nullptr);
		if (r.Ok() && r.data.LoadImage(image.GetData(), image.GetSize(), ToUtf8(path).c_str()) != EHsLoadResult::Ok)
		{
			r.eResult = EHsImportResult::Corrupt;
		}
	}

	// 推定する
	bool Guess(const fs::path& path, HsTextCfg& cfg, CHsTextSample& sample, const HsTextHint& hint = HsTextHint())
	{
		if (sample.Load(ToUtf8(path).c_str()) != EHsTextLoad::Ok)
		{
			return false;
		}
		cfg.strName = HsTextMakeName(ToUtf8(path).c_str());
		HsTextGuess(sample, hint, cfg);
		return true;
	}

	// cfg のファイルに区分を加える
	EHsTextEdit AddSection(const fs::path& path, const CHsString& strSection, bool bReplace = false)
	{
		const bool			bExists	= fs::exists(path);
		const std::string	strOld	= bExists ? ReadAll(path) : std::string();
		CHsByteArray		abOld, abNew;
		abOld.SetSize(static_cast<int64_t>(strOld.size()));
		if (!strOld.empty())
		{
			std::memcpy(abOld.GetData(), strOld.data(), strOld.size());
		}
		const EHsTextEdit	e	= HsTextEditCfg(abOld, bExists, strSection, bReplace, abNew);
		if (e == EHsTextEdit::Ok)
		{
			WriteText(path, std::string(reinterpret_cast<const char*>(abNew.GetData()),
				static_cast<size_t>(abNew.GetSize())));
		}
		return e;
	}

	// 文字列のファイルを作り、推定した設定で読む
	bool Run(const std::string& strData, Result& r, HsTextCfg& cfg, const char* pszName = "a.csv")
	{
		const fs::path	dir	= NewDir();
		WriteText(dir / pszName, strData);
		CHsTextSample	sample;
		if (!Guess(dir / pszName, cfg, sample))
		{
			return false;
		}
		HS_CHECK(AddSection(dir / "MF_TXT.cfg", HsTextMakeSection(sample, cfg)) == EHsTextEdit::Ok);
		Read(dir / pszName, r);
		if (!r.Ok())
		{
			std::printf("--- cfg ---\n%s--- data ---\n%s\n", ReadAll(dir / "MF_TXT.cfg").c_str(), strData.c_str());
		}
		return r.Ok();
	}

	// n 行のデータを作る
	template <class F>
	std::string Lines(const std::string& strHead, int n, F line)
	{
		std::string	str	= strHead;
		for (int i = 0; i < n; ++i)
		{
			str += line(i) + "\n";
		}
		return str;
	}

	std::string Fmt(const char* pszFormat, int a, int b = 0, int c = 0)
	{
		char	sz[256];
		std::snprintf(sz, sizeof(sz), pszFormat, a, b, c);
		return sz;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestBasic
	// [機能]	区切りと日時の形ごとの推定と読込み
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestBasic()
	{
		// カンマ、日時が1列、1秒
		{
			Result		r;
			HsTextCfg	cfg;
			const std::string	str	= Lines("DateTime,TEMP(C),Flow[L/min],RUN\n", 20,
				[](int i) { return Fmt("2026/04/01 09:00:%02d,%d.5,%d,1", i, 20 + i, i); });
			HS_CHECK(Run(str, r, cfg));
			HS_CHECK(cfg.strDelim == CHsString(",") && cfg.nTagLine == 1 && cfg.nDataLine == 2);
			HS_CHECK(cfg.eTime == EHsTextTime::One && !cfg.bNeedFixed && !cfg.bIso);
			HS_CHECK(r.data.GetAbsSteps() == 20 && r.data.GetChannels() == 4);
			HS_CHECK(r.Start() == "2026/04/01-09:00:00" && std::fabs(r.data.GetSmpRateHz() - 1.0f) < 1e-6);
			HS_CHECK(r.Tag(0) == "TIME" && r.Tag(1) == "TEMP" && r.Name(1) == "TEMP" && r.Unit(1) == "C");
			HS_CHECK(r.Tag(2) == "Flow" && r.Unit(2) == "L/min");
			HS_CHECK(r.At(1, 3) == 23.5 && r.At(2, 19) == 19.0 && r.At(3, 0) == 1.0);
		}
		// タブ、セミコロン、空白
		for (const char* pszDelim : { "\t", ";", " " })
		{
			const std::string	d	= pszDelim;
			Result		r;
			HsTextCfg	cfg;
			const std::string	str	= Lines("Date" + d + "Time" + d + "A" + d + "B\n", 10,
				[&d](int i) { return Fmt("2026/04/01", 0) + d + Fmt("09:%02d:00", i) + d + Fmt("%d", i) + d + Fmt("%d", -i); });
			HS_CHECK(Run(str, r, cfg));
			HS_CHECK(cfg.strDelim == CHsString(pszDelim) && cfg.eTime == EHsTextTime::Two);
			HS_CHECK(r.data.GetAbsSteps() == 10 && r.data.GetChannels() == 3);
			HS_CHECK(r.Start() == "2026/04/01-09:00:00" && std::fabs(r.data.GetSmpRateHz() * 60.0f - 1.0f) < 1e-4);
			HS_CHECK(r.Tag(1) == "A" && r.At(1, 9) == 9.0 && r.At(2, 9) == -9.0);
		}
		// ISO 8601、ミリ秒、100Hz。Z は日本時間に直す
		{
			Result		r;
			HsTextCfg	cfg;
			const std::string	str	= Lines("time,ch1,ch2\n", 300,
				[](int i) { return Fmt("2026-01-01T00:00:%02d.%03dZ,%d,0", i / 100, (i % 100) * 10, i); });
			HS_CHECK(Run(str, r, cfg));
			HS_CHECK(cfg.bIso && cfg.bNeedFixed && std::fabs(cfg.dAutoFreqHz - 100.0) < 1e-9);
			HS_CHECK(r.data.GetAbsSteps() == 300 && std::fabs(r.data.GetSmpRateHz() - 100.0f) < 1e-4);
			HS_CHECK(r.Start() == "2026/01/01-09:00:00" && r.At(1, 299) == 299.0);
		}
		// 時差つき、1秒
		{
			Result		r;
			HsTextCfg	cfg;
			const std::string	str	= Lines("time,v,w\n", 10,
				[](int i) { return Fmt("2026-01-02T03:04:%02d+00:00,%d,1", i, i); });
			HS_CHECK(Run(str, r, cfg));
			HS_CHECK(r.Start() == "2026/01/02-12:04:00" && !cfg.bNeedFixed);
		}
		// 日付と時刻が別の列、10Hz
		{
			Result		r;
			HsTextCfg	cfg;
			const std::string	str	= Lines("date,time,v\n", 50,
				[](int i) { return Fmt("2026-03-04,10:20:%02d.%d,%d", i / 10, i % 10, i); });
			HS_CHECK(Run(str, r, cfg));
			HS_CHECK(cfg.eTime == EHsTextTime::Two && cfg.strDayDelim == CHsString("-"));
			HS_CHECK(r.data.GetChannels() == 2 && std::fabs(r.data.GetSmpRateHz() - 10.0f) < 1e-5);
			HS_CHECK(r.Start() == "2026/03/04-10:20:00" && r.At(1, 49) == 49.0);
		}
		// 秒で切り捨てた 4Hz
		{
			Result		r;
			HsTextCfg	cfg;
			const std::string	str	= Lines("t,a,b\n", 400,
				[](int i) { return Fmt("2026/03/04 10:%02d:%02d,%d,0", i / 240, (i / 4) % 60, i); });
			HS_CHECK(Run(str, r, cfg));
			HS_CHECK(std::fabs(r.data.GetSmpRateHz() - 4.0f) < 0.1 && r.data.GetAbsSteps() == 400);
		}
		// 日時なし。全部の列がデータ
		{
			Result		r;
			HsTextCfg	cfg;
			const std::string	str	= Lines("x,y,z\n", 10, [](int i) { return Fmt("%d,%d,%d", i + 100, i, -i); });
			HS_CHECK(Run(str, r, cfg));
			HS_CHECK(cfg.eTime == EHsTextTime::None && r.data.GetChannels() == 3 && r.data.GetAbsSteps() == 10);
			HS_CHECK(r.Tag(0) == "x" && r.At(0, 9) == 109.0 && r.At(2, 9) == -9.0);
			HS_CHECK(std::fabs(r.data.GetSmpRateHz() - 1.0f) < 1e-6);
		}
		// 日時と値の2列だけ
		{
			Result		r;
			HsTextCfg	cfg;
			const std::string	str	= Lines("date,value\n", 10,
				[](int i) { return Fmt("2026/05/01 00:%02d:00,%d", i * 1, i); });
			HS_CHECK(Run(str, r, cfg));
			HS_CHECK(cfg.bNeedFixed && r.data.GetAbsSteps() == 10 && r.Start() == "2026/05/01-00:00:00");
			HS_CHECK(std::fabs(r.data.GetSmpRateHz() * 60.0f - 1.0f) < 1e-4 && r.At(1, 9) == 9.0);
		}
		// 日付だけ(日ごと)
		{
			Result		r;
			HsTextCfg	cfg;
			const std::string	str	= Lines("date,a,b\n", 20,
				[](int i) { return Fmt("2026/06/%02d,%d,2", i + 1, i); });
			HS_CHECK(Run(str, r, cfg));
			HS_CHECK(cfg.bIso && r.data.GetAbsSteps() == 20 && r.Start() == "2026/06/01-00:00:00");
			HS_CHECK(std::fabs(r.data.GetSmpRateHz() * 86400.0f - 1.0f) < 1e-4);
		}
		// UNIX 時刻と Excel の日時
		{
			Result		r;
			HsTextCfg	cfg;
			const std::string	str	= Lines("timestamp,a,b\n", 10,
				[](int i) { return Fmt("%d.000,%d,2", 1767225600 + i, i); });
			HS_CHECK(Run(str, r, cfg));
			HS_CHECK(cfg.eTime == EHsTextTime::Unix && r.Start() == "2026/01/01-09:00:00" && r.At(1, 9) == 9.0);
		}
		{
			Result		r;
			HsTextCfg	cfg;
			const std::string	str	= Lines("日時,a,b\n", 10,
				[](int i) { char sz[64]; std::snprintf(sz, sizeof(sz), "%.8f,%d,2", 46023.375 + i / 24.0, i); return std::string(sz); });
			HS_CHECK(Run(str, r, cfg));
			HS_CHECK(cfg.eTime == EHsTextTime::Excel && r.data.GetAbsSteps() == 10);
			HS_CHECK(r.Start().substr(0, 13) == "2026/01/01-09" || r.Start().substr(0, 13) == "2026/01/01-08");
			HS_CHECK(std::fabs(r.data.GetSmpRateHz() * 3600.0f - 1.0f) < 1e-3);
		}
		// 1列だけ
		{
			Result		r;
			HsTextCfg	cfg;
			HS_CHECK(Run(Lines("value\n", 5, [](int i) { return Fmt("%d", i * 3); }), r, cfg));
			HS_CHECK(r.data.GetChannels() == 1 && r.data.GetAbsSteps() == 5 && r.At(0, 4) == 12.0);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestOdd
	// [機能]	説明の行、見出しなし、引用符、空欄、文字の列、文字コード
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestOdd()
	{
		// 見出しの前に説明の行
		{
			Result		r;
			HsTextCfg	cfg;
			const std::string	str	= "Logger X100\nSerial,123\n\nTime,A,B\n"
				+ Lines("", 10, [](int i) { return Fmt("2026/04/01 09:00:%02d,%d,%d", i, i, i); });
			HS_CHECK(Run(str, r, cfg));
			HS_CHECK(cfg.nTagLine == 4 && cfg.nDataLine == 5 && r.data.GetAbsSteps() == 10 && r.Tag(1) == "A");
		}
		// 見出しなし
		{
			Result		r;
			HsTextCfg	cfg;
			const fs::path	dir	= NewDir();
			WriteText(dir / "a.csv", Lines("", 10, [](int i) { return Fmt("2026/04/01 09:00:%02d,%d,%d", i, i, 5); }));
			CHsTextSample	sample;
			HS_CHECK(Guess(dir / "a.csv", cfg, sample));
			HS_CHECK(cfg.nTagLine == 0 && cfg.nDataLine == 1);
			HS_CHECK(AddSection(dir / "MF_TXT.cfg", HsTextMakeSection(sample, cfg)) == EHsTextEdit::Ok);
			Read(dir / "a.csv", r);
			HS_CHECK(r.Ok() && r.data.GetAbsSteps() == 10 && r.data.GetChannels() == 3 && r.Tag(1) == "CH1"
				&& r.At(1, 9) == 9.0);
			// 見出しのあるファイルと、列の数の違うファイルは読まない
			WriteText(dir / "b.csv", "a,b,c\n2026/04/01 09:00:00,1,2\n");
			Result	r2, r3;
			Read(dir / "b.csv", r2);
			HS_CHECK(r2.eResult == EHsImportResult::Unsupported);
			WriteText(dir / "c.csv", "2026/04/01 09:00:00,1\n2026/04/01 09:00:01,1\n");
			Read(dir / "c.csv", r3);
			HS_CHECK(r3.eResult == EHsImportResult::Unsupported);
		}
		// 引用符と空欄、文字の列
		{
			Result		r;
			HsTextCfg	cfg;
			const std::string	str	= "\"time\",\"a\",\"b\",\"state\"\n\"2026/04/01 09:00:00\",\"1.5\",2,OK\n"
				"\"2026/04/01 09:00:01\",\"\",,NG\n\"2026/04/01 09:00:02\",3,4,OK\n";
			HS_CHECK(Run(str, r, cfg));
			HS_CHECK(r.data.GetAbsSteps() == 3 && r.At(1, 0) == 1.5 && r.Missing(1, 1) && r.Missing(2, 1)
				&& r.At(2, 2) == 4.0);
			HS_CHECK(cfg.aCol.GetSize() == 4 && (cfg.aCol[3].dwNote & HS_TEXT_NOTE_TEXT));
			HS_CHECK(r.Tag(1) == "a");
		}
		// 7桁を超える値は double
		{
			Result		r;
			HsTextCfg	cfg;
			HS_CHECK(Run("time,a,b\n2026/04/01 09:00:00,123456.789,1\n2026/04/01 09:00:01,1,2\n", r, cfg));
			HS_CHECK(cfg.aCol[1].nType == 7 && cfg.aCol[2].nType == 6 && r.At(1, 0) == 123456.789);
		}
		// 日本語の見出し。UTF-8、BOM、Shift_JIS
		const std::string	strJp	= U8(u8"日時,気温(℃),湿度,運転\n2026/04/01 09:00:00,20.5,50,1\n2026/04/01 09:00:01,21,51,0\n");
		for (int i = 0; i < 3; ++i)
		{
			Result		r;
			HsTextCfg	cfg;
			const std::string	str	= i == 0 ? strJp : i == 1 ? "\xEF\xBB\xBF" + strJp : Sjis(strJp);
			HS_CHECK(Run(str, r, cfg));
			HS_CHECK(r.data.GetAbsSteps() == 2 && r.data.GetChannels() == 4);
			HS_CHECK(r.Name(1) == U8(u8"気温") && r.Unit(1) == U8(u8"℃") && r.Tag(1) == "CH1" && r.Tag(3) == "CH3");
			HS_CHECK(r.At(1, 1) == 21.0);
		}
		// 同じ見出し、設定に書けない見出し、区分のキーに似た名前、TIME という列
		{
			Result		r;
			HsTextCfg	cfg;
			HS_CHECK(Run("time,v,v,Device temp,a=b,TIME\n2026/04/01 09:00:00,1,2,3,4,5\n2026/04/01 09:00:01,1,2,3,4,5\n",
				r, cfg));
			HS_CHECK(r.data.GetChannels() == 6 && r.At(3, 0) == 3.0 && r.At(4, 0) == 4.0 && r.At(5, 1) == 5.0);
			HS_CHECK(r.Name(3) == "Device temp" || r.Name(3) == "_Device temp");
			HS_CHECK(r.Tag(5) != "TIME");
		}
		// 名称がキーに似ていても、区分を壊さない
		{
			Result		r;
			HsTextCfg	cfg;
			HS_CHECK(Run("time,DayCol,[x]a,NoTime\n2026/04/01 09:00:00,1,2,3\n2026/04/01 09:00:01,4,5,6\n", r, cfg));
			HS_CHECK(r.data.GetChannels() == 4 && r.At(1, 1) == 4.0 && r.At(2, 1) == 5.0 && r.At(3, 1) == 6.0);
		}
		// 空のファイル、バイナリ、ないファイル
		{
			const fs::path	dir	= NewDir();
			WriteText(dir / "e.csv", "");
			WriteText(dir / "b.dat", std::string("\x01\x02\x00\x03", 4));
			CHsTextSample	sample;
			HS_CHECK(sample.Load(ToUtf8(dir / "e.csv").c_str()) == EHsTextLoad::Empty);
			HS_CHECK(sample.Load(ToUtf8(dir / "b.dat").c_str()) == EHsTextLoad::Binary);
			HS_CHECK(sample.Load(ToUtf8(dir / "none").c_str()) == EHsTextLoad::OpenError);
		}
		// 見出しだけの行。落ちないこと
		{
			const fs::path	dir	= NewDir();
			WriteText(dir / "h.csv", "a,b,c\n");
			CHsTextSample	sample;
			HsTextCfg		cfg;
			HS_CHECK(Guess(dir / "h.csv", cfg, sample));
			HsTextMakeSection(sample, cfg);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestMatch
	// [機能]	見出しの違うファイルを取り違えない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestMatch()
	{
		for (const char* pszDelim : { ",", ";" })
		{
			const std::string	d		= pszDelim;
			const std::string	strRow	= "2026/04/01 09:00:00" + d + "1" + d + "2\n2026/04/01 09:00:01" + d + "1" + d + "2\n";
			const fs::path		dir		= NewDir();
			WriteText(dir / "a.csv", "time" + d + "Temp" + d + "Humi\n" + strRow);
			CHsTextSample	sample;
			HsTextCfg		cfg;
			HS_CHECK(Guess(dir / "a.csv", cfg, sample));
			HS_CHECK(AddSection(dir / "MF_TXT.cfg", HsTextMakeSection(sample, cfg)) == EHsTextEdit::Ok);
			Result	r;
			Read(dir / "a.csv", r);
			HS_CHECK(r.Ok());
			const std::string	astrOther[]	=
			{
				"time" + d + "Temp" + d + "Humidity\n" + strRow,
				"time" + d + "Temp" + d + "Humi" + d + "X\n" + strRow,
				"time" + d + "Humi" + d + "Temp\n" + strRow,
				"x\n",
				"",
			};
			for (const std::string& str : astrOther)
			{
				WriteText(dir / "o.csv", str);
				Result	o;
				Read(dir / "o.csv", o);
				HS_CHECK(!o.Ok());
			}
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestEdit
	// [機能]	cfg への差し込みと置換え。ほかの byte を変えず、ほかの区分の読み方も変えない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestEdit()
	{
		const std::string	strNew	= "time,New1,New2\n2026/04/01 09:00:00,1,2\n2026/04/01 09:00:01,3,4\n";
		// 古い設定。区分の前の設定の行、チャンネルのない区分(引き継ぎ)、区切りのない最後の区分
		const std::string	strBody	= U8(u8"; 説明\r\nEmptyMissing=1\r\n[base]\r\nDevice=DEV\r\nDelimita=,\r\nDayDelimita=/\r\nData Line=2\r\n"
			u8"Tag Line=1\r\n\r\n[old]\r\nCheck Line=1\r\nCheck String=date,Old\r\nInclude=Old\r\n"
			u8"日時\tTIME\t\t13\t0\t1\t0\t1\t1\t0\t0\t0\tdate\r\n\r\n; 次の区分の説明\r\n[last]\r\nData Line=2\r\n"
			u8"Tag Line=1\r\nDelimita=,\r\nInclude=Last\r\n温度\tT\t\t6\t0\t10\t0\t10\t1\t0\t0\t0\tLast\r\n");
		const std::string	strOldData	= "date,Old,B\n2026/04/01 09:00:00,,2\n2026/04/01 09:00:01,3,4\n";
		const std::string	strLastData	= "date,Last,B\n2026/04/01 09:00:00,,2\n2026/04/01 09:00:01,3,4\n";
		const std::string	astrCfg[]	=
		{
			strBody,								// UTF-8
			"\xEF\xBB\xBF" + strBody,				// BOM
			Sjis(strBody),							// Shift_JIS
		};
		for (const std::string& strOld : astrCfg)
		{
			const fs::path	dir	= NewDir();
			WriteText(dir / "MF_TXT.cfg", strOld);
			WriteText(dir / "new.csv", strNew);
			WriteText(dir / "old.csv", strOldData);
			WriteText(dir / "last.csv", strLastData);
			Result	old1, last1;
			Read(dir / "old.csv", old1);
			Read(dir / "last.csv", last1);
			HS_CHECK(old1.Ok() && last1.Ok());

			CHsTextSample	sample;
			HsTextCfg		cfg;
			HS_CHECK(Guess(dir / "new.csv", cfg, sample));
			cfg.strName = U8(u8"新しい").c_str();
			const CHsString	strSection	= HsTextMakeSection(sample, cfg);
			HS_CHECK(AddSection(dir / "MF_TXT.cfg", strSection) == EHsTextEdit::Ok);
			const std::string	strAfter	= ReadAll(dir / "MF_TXT.cfg");
			const size_t		nBom		= strOld.compare(0, 3, "\xEF\xBB\xBF") == 0 ? 3 : 0;
			const std::string	strTail		= strOld.substr(nBom);
			HS_CHECK(strAfter.compare(0, nBom, strOld, 0, nBom) == 0);
			HS_CHECK(strAfter.size() > strTail.size()
				&& strAfter.compare(strAfter.size() - strTail.size(), strTail.size(), strTail) == 0);
			HS_CHECK(strAfter.find("\n[") == std::string::npos || strAfter.find("\r\n[]\r\n") != std::string::npos);
			Result	neu, old2, last2;
			Read(dir / "new.csv", neu);
			Read(dir / "old.csv", old2);
			Read(dir / "last.csv", last2);
			HS_CHECK(neu.Ok() && neu.Tag(1) == "New1" && neu.At(2, 1) == 4.0);
			HS_CHECK(old2.Ok() && old2.data.GetChannels() == old1.data.GetChannels() && old2.Missing(1, 0) == old1.Missing(1, 0)
				&& old2.Name(0) == old1.Name(0) && old2.At(2, 1) == old1.At(2, 1));
			HS_CHECK(last2.Ok() && last2.Name(1) == last1.Name(1) && last2.Missing(1, 0) == last1.Missing(1, 0)
				&& last2.At(2, 1) == last1.At(2, 1));

			// 同じ名前は確かめてから置き換える。置き換えるのは自分の区分だけ
			HS_CHECK(AddSection(dir / "MF_TXT.cfg", strSection) == EHsTextEdit::Exists);
			HS_CHECK(ReadAll(dir / "MF_TXT.cfg") == strAfter);
			HS_CHECK(AddSection(dir / "MF_TXT.cfg", strSection, true) == EHsTextEdit::Ok);
			HS_CHECK(ReadAll(dir / "MF_TXT.cfg") == strAfter);
		}
		// 途中の区分の置換え、引き継ぎのある区分は置き換えない
		{
			const fs::path		dir		= NewDir();
			const std::string	strOld	= "[a]\r\nDelimita=,\r\nx\ty\t\t6\t0\t1\t0\t1\t1\t0\t0\t0\th\r\n"
				"; b の説明\r\n[b]\r\nDelimita=,\r\nx\ty\t\t6\t0\t1\t0\t1\t1\t0\t0\t0\th\r\n\r\n; c の説明\r\n[c]\r\nDelimita=,\r\n"
				"x\ty\t\t6\t0\t1\t0\t1\t1\t0\t0\t0\th\r\n";
			WriteText(dir / "MF_TXT.cfg", strOld);
			const CHsString	strSection	= "[b]\nDelimita=;\n";
			HS_CHECK(AddSection(dir / "MF_TXT.cfg", strSection, true) == EHsTextEdit::Ok);
			std::string			strExpect	= strOld;
			const size_t		nTop		= strExpect.find("[b]\r\n");
			const size_t		nEnd		= strExpect.find("\r\n; c ");
			strExpect.erase(nTop, nEnd - nTop);
			strExpect = "[b]\r\nDelimita=;\r\n\r\n" + strExpect;
			HS_CHECK(ReadAll(dir / "MF_TXT.cfg") == strExpect);
			WriteText(dir / "MF_TXT.cfg", "[base]\nDelimita=,\n[b]\nx\ty\t\t6\t0\t1\t0\t1\t1\t0\t0\t0\th\n");
			HS_CHECK(AddSection(dir / "MF_TXT.cfg", strSection, true) == EHsTextEdit::CannotReplace);
		}
		// Shift_JIS の cfg に書けない文字
		{
			const fs::path	dir	= NewDir();
			WriteText(dir / "MF_TXT.cfg", Sjis(U8(u8"; 説明\n")));
			HS_CHECK(AddSection(dir / "MF_TXT.cfg", CHsString(U8(u8"[\U0001F600]\n").c_str())) == EHsTextEdit::Unwritable);
			HS_CHECK(ReadAll(dir / "MF_TXT.cfg") == Sjis(U8(u8"; 説明\n")));
		}
		// 新しいファイルは UTF-8、CRLF。LF のファイルは LF のまま
		{
			const fs::path	dir	= NewDir();
			HS_CHECK(AddSection(dir / "MF_TXT.cfg", CHsString("[a]\nb=1\n")) == EHsTextEdit::Ok);
			HS_CHECK(ReadAll(dir / "MF_TXT.cfg") == "[a]\r\nb=1\r\n");
			WriteText(dir / "MF_TXT.cfg", "[z]\n");
			HS_CHECK(AddSection(dir / "MF_TXT.cfg", CHsString("[a]\nb=1\n")) == EHsTextEdit::Ok);
			HS_CHECK(ReadAll(dir / "MF_TXT.cfg") == "[a]\nb=1\n\n[z]\n");
			WriteText(dir / "MF_TXT.cfg", std::string("\x00\x01", 2));
			HS_CHECK(AddSection(dir / "MF_TXT.cfg", CHsString("[a]\n")) == EHsTextEdit::BadFile);
		}
		// 配る cfg の先頭に加えても、今ある区分の読み方は変わらない
		{
			const fs::path	dir	= NewDir();
			fs::copy_file(fs::path(std::u8string(reinterpret_cast<const char8_t*>(HS_CFG_DIR))) / "MF_TXT.cfg",
				dir / "MF_TXT.cfg");
			const std::string	strJepx	= U8(u8"受渡日,時刻コード,システムプライス(円/kWh)\n2026/04/01,1,10\n2026/04/01,2,11\n");
			WriteText(dir / "j.csv", strJepx);
			Result	before;
			Read(dir / "j.csv", before);
			WriteText(dir / "new.csv", strNew);
			CHsTextSample	sample;
			HsTextCfg		cfg;
			HS_CHECK(Guess(dir / "new.csv", cfg, sample));
			HS_CHECK(AddSection(dir / "MF_TXT.cfg", HsTextMakeSection(sample, cfg)) == EHsTextEdit::Ok);
			Result	after, neu;
			Read(dir / "j.csv", after);
			Read(dir / "new.csv", neu);
			HS_CHECK(before.Ok() && after.Ok() && neu.Ok() && before.Start() == after.Start()
				&& before.data.GetChannels() == after.data.GetChannels() && before.At(2, 1) == after.At(2, 1));
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestReal
	// [機能]	見本と JEPX の実データ(読取りだけ。なければ省略)で、推定と読込みを確かめる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestReal()
	{
		const auto	Try	= [](const fs::path& src, int64_t nSteps, const char* pszStart)
		{
			if (!fs::exists(src))
			{
				std::printf("skip %s\n", ToUtf8(src).c_str());
				return;
			}
			const fs::path	dir	= NewDir();
			fs::copy_file(src, dir / "a.csv");
			CHsTextSample	sample;
			HsTextCfg		cfg;
			HS_CHECK(Guess(dir / "a.csv", cfg, sample));
			HS_CHECK(AddSection(dir / "MF_TXT.cfg", HsTextMakeSection(sample, cfg)) == EHsTextEdit::Ok);
			Result	r;
			Read(dir / "a.csv", r);
			HS_CHECK(r.Ok());
			if (r.Ok())
			{
				std::printf("%s: %lld steps, %g Hz, %s, %d ch, time=%d\n", ToUtf8(src.filename()).c_str(),
					static_cast<long long>(r.data.GetAbsSteps()), r.data.GetSmpRateHz(), r.Start().c_str(),
					r.data.GetChannels(), static_cast<int>(cfg.eTime));
				HS_CHECK(nSteps == 0 || r.data.GetAbsSteps() == nSteps);
				// JEPX は30分ごと(日付だけの列と、時刻の番号)
				HS_CHECK(nSteps != 0 || cfg.eTime != EHsTextTime::One || r.data.GetChannels() < 19
					|| std::fabs(r.data.GetSmpRateHz() * 1800.0f - 1.0f) < 1e-4);
				HS_CHECK(!pszStart || r.Start() == pszStart);
			}
		};
		Try(fs::path(std::u8string(reinterpret_cast<const char8_t*>(HS_DOC_SAMPLE_DIR))) / "sample.csv", 0,
			"2026/04/01-09:00:00");
		const fs::path	repo	= std::u8string(reinterpret_cast<const char8_t*>(HS_REPO_DIR));
		for (const char* psz : { "spot_summary_2005.csv", "spot_summary_2025.csv" })
		{
			Try(repo / "data" / "jepx" / psz, 0, nullptr);
		}
	}
}

int main()
{
	std::setvbuf(stdout, nullptr, _IONBF, 0);
	s_dir = fs::temp_directory_path() / (HsTestTempName(u8"hs_textcfg_日本語_"));
	fs::create_directories(s_dir);
	TestBasic();
	TestOdd();
	TestMatch();
	TestEdit();
	TestReal();
	std::error_code	ec;
	fs::remove_all(s_dir, ec);
	std::printf("%d checks, %d failed\n", g_nHsTestCount, g_nHsTestFail);
	return g_nHsTestFail == 0 ? 0 : 1;
}
