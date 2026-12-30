//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	test_readline.cpp
//	目的		:	読み取り線、表示制限、表の中身、各設定ファイルの試験
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <filesystem>
#include <string>
#include <vector>

#include "core/HsChartScale.h"
#include "core/HsDecimate.h"
#include "core/HsTableText.h"
#include "lib/HsMeas/HsReadLine.h"
#include "lib/HsMeas/HsValueText.h"
#include "HsTest.h"
#include "HsTestTmd.h"

namespace
{
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Utf8
	// [機能]	パスを UTF-8 の文字列にする
	// [引数]	path	: パス
	// [戻値]	UTF-8 の文字列
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string Utf8(const std::filesystem::path& path)
	{
		const std::u8string	str	= path.u8string();
		return std::string(str.begin(), str.end());
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Same
	// [機能]	読み取り線の位置の列が、期待する値と同じかを調べる
	// [引数]	lines	: 読み取り線
	//			want	: 期待する位置の列(順序も比べる)
	// [戻値]	true:同じ
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool Same(const CHsReadLine& lines, const std::vector<int64_t>& want)
	{
		if (lines.GetSize() != static_cast<int64_t>(want.size()))
		{
			return false;
		}
		for (size_t i = 0; i < want.size(); ++i)
		{
			if (lines.GetAt(static_cast<int64_t>(i)) != want[i])
			{
				return false;
			}
		}
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestLines
	// [機能]	読み取り線の追加、削除、移動、並べ替え、前後の検索、保存と読み込みを確かめる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestLines(const std::filesystem::path& dir)
	{
		// 追加(範囲と重複)-------------------------------------------------------------------------
		CHsReadLine	lines;
		HS_CHECK(lines.AddCenter(10, 21));
		HS_CHECK(!lines.Add(15));
		HS_CHECK(lines.Add(5) && Same(lines, { 5, 15 }));
		HS_CHECK(!CHsReadLine().AddMulti(0, 0, 1, 100));
		HS_CHECK(!lines.AddMulti(0, 0, 0, 100));
		HS_CHECK(CHsReadLine::CheckRange(5, -5, 100, 100) && !CHsReadLine::CheckRange(5, -6, 1, 100));
		HS_CHECK(lines.AddMulti(0, 30, 10, 100) && Same(lines, { 5, 15, 15, 25 }));		// 重複も追加する
		// 削除、移動、位置の指定、並べ替え---------------------------------------------------------
		lines.RemoveAt(2);
		lines.RemoveAt(99);
		HS_CHECK(Same(lines, { 5, 15, 25 }));
		HS_CHECK(lines.Move(0, -10, 100) && lines.GetAt(0) == 0);
		HS_CHECK(!lines.Move(0, -1, 100));
		HS_CHECK(lines.SetPosition(0, 50) && Same(lines, { 50, 15, 25 }));
		lines.Sort();
		HS_CHECK(Same(lines, { 15, 25, 50 }));

		// 前後の線の検索---------------------------------------------------------------------------
		// 中央 = 20
		HS_CHECK(lines.FindNext(10, 30, EHsJumpType::Center) == 1);
		HS_CHECK(lines.FindPrev(10, 30, EHsJumpType::Center) == 0);
		HS_CHECK(lines.FindNext(15, 30, EHsJumpType::Left) == 1);		// 基準+1 より後の線
		HS_CHECK(lines.FindNext(14, 30, EHsJumpType::Left) == 1);
		HS_CHECK(lines.FindPrev(0, 30, EHsJumpType::Left) == 2);		// 基準が0なら最後の線(旧版のまま)
		HS_CHECK(lines.FindNext(0, 60, EHsJumpType::Right) == -1);
		// 表示の開始位置の計算---------------------------------------------------------------------
		HS_CHECK(CHsReadLine::CalcDispStart(50, 0, 20, 100, EHsJumpType::Center) == 40);
		HS_CHECK(CHsReadLine::CalcDispStart(50, 0, 20, 100, EHsJumpType::Left) == 50);
		HS_CHECK(CHsReadLine::CalcDispStart(50, 0, 20, 100, EHsJumpType::Right) == 30);
		HS_CHECK(CHsReadLine::CalcDispStart(50, 0, 20, 100, EHsJumpType::Offset, -7) == 43);
		HS_CHECK(CHsReadLine::CalcDispStart(5, 0, 20, 100, EHsJumpType::Center) == 0);
		HS_CHECK(CHsReadLine::CalcDispStart(95, 0, 20, 100, EHsJumpType::Center) == 80);

		// 保存と読み込み---------------------------------------------------------------------------
		const std::string	strPath	= Utf8(dir / "a.rlp");
		HS_CHECK(lines.Save(strPath.c_str()));
		CHsReadLine	in;
		HS_CHECK(in.Load(strPath.c_str(), 100) && Same(in, { 15, 25, 50 }));
		HS_CHECK(in.Load(strPath.c_str(), 25) && Same(in, { 15, 25 }));		// 範囲外の行は飛ばす
		HS_CHECK(in.Load(strPath.c_str(), 0) && in.GetSize() == 0);
		lines.RemoveAll();
		HS_CHECK(lines.Save(strPath.c_str()) && in.Load(strPath.c_str(), 100) && in.GetSize() == 0);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestLimitAndTables
	// [機能]	表示制限と、各表(トレンド、読み取り、情報、値コピー)の中身を確かめる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestLimitAndTables(const std::filesystem::path& dir)
	{
		// 2チャンネル、10ステップのデータ----------------------------------------------------------
		CHsDataMF				mf;
		std::vector<uint16_t>	data;
		for (int i = 0; i < 10; ++i)
		{
			data.push_back(static_cast<uint16_t>(i));		// A
			data.push_back(static_cast<uint16_t>(i * 10));	// B
		}
		HS_CHECK(HsTestLoadU16(mf, dir, { HsTestInfo("A"), HsTestInfo("B") }, data));
		HS_CHECK(mf.Tag2Index("  b ") == 1 && mf.Tag2Index("") == -1 && mf.Tag2Index("C") == -1);

		// 表示制限の条件---------------------------------------------------------------------------
		CHsDispLimit	limit;
		limit.m_strTag		= "a";
		limit.m_nCond		= 4;
		limit.m_dThreshold	= 5.0;
		HS_CHECK(!limit.IsLimit(0.0) && limit.FindChannel(mf) == -1);
		limit.m_bEnable		= true;
		HS_CHECK(limit.IsLimit(4.0) && limit.IsLimit(5.0) && !limit.IsLimit(6.0) && limit.FindChannel(mf) == 0);
		limit.m_nCond = 3;
		HS_CHECK(limit.IsLimit(4.0) && !limit.IsLimit(5.0));
		limit.m_nCond = 1;
		HS_CHECK(limit.IsLimit(5.0) && limit.IsLimit(6.0) && !limit.IsLimit(4.0));

		// 間引きへの反映---------------------------------------------------------------------------
		HsPlotColumn	col	= {};
		HS_CHECK(HsDecimate(mf, 1, 0, 10, 1, &col, &limit) && col.nValid == 5 && col.dMax == 40.0 && col.dAvg == 20.0);
		limit.m_nCond = 4;
		HS_CHECK(HsDecimate(mf, 1, 0, 10, 1, &col, &limit) && col.nValid == 4 && col.dMin == 60.0);
		limit.m_nCond = 1;
		limit.m_bEnable = false;
		HS_CHECK(HsDecimate(mf, 1, 0, 10, 1, &col, &limit) && col.nValid == 10 && col.dMax == 90.0);

		// 表示制限の保存と読み込み-----------------------------------------------------------------
		const std::string	strGdl	= Utf8(dir / "a.gdl");
		limit.m_bEnable = true;
		HS_CHECK(limit.Save(strGdl.c_str(), mf) && limit.m_nItem == 0);
		CHsDispLimit	in;
		HS_CHECK(in.Load(strGdl.c_str(), mf));
		HS_CHECK(in.m_strTag == "a" && in.m_nItem == 0 && in.m_nCond == 1 && in.m_dThreshold == 5.0 && !in.m_bEnable);
		limit.m_strTag = "none";
		HS_CHECK(limit.Save(strGdl.c_str(), mf) && in.Load(strGdl.c_str(), mf) && in.m_nItem == -1);

		// トレンド表
		CHsIntArray	select;
		const CHsTrendTable	all(mf, select, true);
		HS_CHECK(all.GetRows() == 13 && all.GetCols() == 3);
		HS_CHECK(all.GetText(0, 0) == "TIME" && all.GetText(0, 2) == "B" && all.GetText(2, 0) == "sec.");
		HS_CHECK(all.GetText(4, 0) == "0.1" && all.GetText(4, 2) == "10");
		HS_CHECK(all.GetCopyText(3, 0, 4, 2) == "0\t0\t0\n0.1\t1\t10");
		HS_CHECK(all.GetText(13, 0).IsEmpty() && all.GetText(0, 3).IsEmpty());
		select.Add(1);
		const CHsTrendTable	part(mf, select, true, 2, 9, 3);
		HS_CHECK(part.GetRows() == 5 && part.GetCols() == 2);		// (9-2)/3 は切り捨て
		HS_CHECK(part.GetDataCopyText() == "20\n50");
		HS_CHECK(part.GetText(4, 0) == "0.3");						// 時刻は開始位置が0
		HS_CHECK(CHsTrendTable(mf, select, true, 8, 2, 1).GetRows() == 3);

		// 読み取り表
		CHsReadLine	lines;
		lines.Add(3);
		const CHsReadLineTable	hor(mf, lines, true);
		HS_CHECK(hor.GetRows() == 5 && hor.GetCols() == 4);
		HS_CHECK(hor.GetAllCopyText()
			== "タグ\t名称\t単位\t1\n\t位置(No.)\t\t3\n\t位置(時間)\tsec.\t0.3\nA\tA\t\t3\nB\tB\t\t30");
		const CHsReadLineTable	ver(mf, lines, true, false);
		HS_CHECK(ver.GetRows() == 4 && ver.GetCols() == 5 && ver.GetText(3, 4) == "30" && ver.GetText(3, 0) == "1");

		// 情報ページ
		const CHsFileInfoTable	file(mf);
		HS_CHECK(file.GetText(2, 1) == "2" && file.GetText(3, 1) == "10" && file.GetText(5, 1) == "0.0MByte");
		HS_CHECK(file.GetText(6, 1) == "10 / sec.");
		const CHsChannelInfoTable	info(mf);
		HS_CHECK(info.GetRows() == 3 && info.GetText(2, 0) == "2" && info.GetText(2, 5) == "U16");
		HS_CHECK(info.GetText(0, 13) == "遅れ時間\nsec." && info.GetText(1, 9) == "1");

		// 値コピー
		CHsLineChartCfgArray	cfg;
		const CHsGraphValueTable	copy(mf, cfg, 1, 3, true);
		HS_CHECK(copy.GetCols() == 5);
		HS_CHECK(copy.GetAllCopyText() == "0.1\t1\t10\t\t\n0.2\t2\t20\t\t\n");

		// データなし、1ステップ(0ステップのTMDは読込みで拒否される)--------------------------------
		const CHsDataMF	empty;
		HS_CHECK(CHsTrendTable(empty, select, true).GetRows() == 3);
		HS_CHECK(!CHsTrendTable(empty, select, true).GetAllCopyText().IsEmpty());
		HS_CHECK(!CHsReadLineTable(empty, lines, true).GetAllCopyText().IsEmpty());
		HS_CHECK(!CHsFileInfoTable(empty).GetAllCopyText().IsEmpty());
		HS_CHECK(!CHsChannelInfoTable(empty).GetAllCopyText().IsEmpty());
		HS_CHECK(CHsGraphValueTable(empty, cfg, 0, 10, true).GetAllCopyText().IsEmpty());
		HS_CHECK(HsFormatData(empty, 0, 0) == "0");		// 落ちないこと
		CHsDataMF	noStep;
		HS_CHECK(HsTestLoadU16(noStep, dir, { HsTestInfo("A") }, { 0 }));
		CHsIntArray	none;
		HS_CHECK(!CHsReadLineTable(noStep, lines, true).GetAllCopyText().IsEmpty());
		HS_CHECK(CHsTrendTable(noStep, none, true).GetRows() == 4);
		cfg.AssignChannels(noStep);
		HS_CHECK(!HsAutoScale(cfg, noStep, 0, 0));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SameCfg
	// [機能]	2つのグラフの表示の設定が同じかを調べる
	// [引数]	a	: 比べる設定
	//			b	: 比べる設定
	// [戻値]	true:同じ
	// [備考]	タグのない系列は比べない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool SameCfg(const CHsLineChartCfgArray& a, const CHsLineChartCfgArray& b)
	{
		// 全体の色と凡例---------------------------------------------------------------------------
		if (a.m_dwColorBG != b.m_dwColorBG || a.m_dwColorText != b.m_dwColorText || a.m_dwColorGrid != b.m_dwColorGrid
			|| a.m_dwColorReadLine != b.m_dwColorReadLine || a.m_nLegendMode != b.m_nLegendMode)
		{
			return false;
		}
		// 系列ごとの設定---------------------------------------------------------------------------
		for (int i = 0; i <= HS_CHART_SERIES; ++i)
		{
			const CHsLineChartCfg&	x	= a[i];
			const CHsLineChartCfg&	y	= b[i];
			if (i > 0 && x.m_strTag.IsEmpty())		// 旧版はタグのない行を読まない
			{
				continue;
			}
			if (x.m_dFrom != y.m_dFrom || x.m_dTo != y.m_dTo || x.m_dTick != y.m_dTick || x.m_bDisp != y.m_bDisp
				|| x.m_dwColor != y.m_dwColor || x.m_nDispST != y.m_nDispST || x.m_nDispRNG != y.m_nDispRNG
				|| x.m_nLineWidth != y.m_nLineWidth || x.m_strTag != y.m_strTag || (i == 0 && x.m_nChannel != y.m_nChannel))
			{
				return false;
			}
		}
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestConfig
	// [機能]	グラフの表示の設定(cfg)と表示チャンネルの設定(dvc)の読み書きを確かめる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestConfig(const std::filesystem::path& dir)
	{
		CHsDataMF	mf;
		HS_CHECK(HsTestLoadU16(mf, dir, { HsTestInfo("A"), HsTestInfo("SV_SPEED") }, std::vector<uint16_t>(4, 0)));

		// 旧形式。$番号$ と線の太さがない----------------------------------------------------------
		const std::string	strPath	= Utf8(dir / "a.cfg");
		CHsProfile			prf;
		prf.Create(strPath.c_str());
		prf.Set("Graph", "CH1", "#\tSV_SPEED\t0\t100\t10\t0\t20\t255:0:0\t1");
		prf.Set("Graph", "CH2", "#\t$1$A\t0\t5\t1\t0\t100\t0:128:0\t0\t3");
		prf.Set("Graph", "CH3", "#\tshort");
		prf.Set("Graph", "Other", "keep");
		HS_CHECK(prf.Save());

		// 読み込んだ内容---------------------------------------------------------------------------
		CHsLineChartCfgArray	cfg;
		HS_CHECK(cfg.LoadFile(strPath.c_str(), mf));
		HS_CHECK(cfg[1].m_nChannel == 1 && cfg[1].m_nData == 0 && cfg[1].m_strTag == "SV_SPEED");
		HS_CHECK(cfg[1].m_dTo == 100.0 && cfg[1].m_nDispRNG == 20 && cfg[1].m_dwColor == 0xFF0000 && cfg[1].m_bDisp);
		HS_CHECK(cfg[2].m_nChannel == -1 && cfg[2].m_nData == -1 && !cfg[2].m_bDisp && cfg[2].m_nLineWidth == 3);
		HS_CHECK(cfg[3].m_nChannel == 2);

		// 保存した形式と、読み直し-----------------------------------------------------------------
		HS_CHECK(cfg.SaveFile(strPath.c_str(), mf));
		CHsProfile	out;
		HS_CHECK(out.Load(strPath.c_str()));
		HS_CHECK(out.GetString("Graph", "Other") == "keep");
		HS_CHECK(out.GetString("Graph", "CH1") == "#\t$0$SV_SPEED\t0\t100\t10\t0\t20\t255:0:0\t1\t1");
		HS_CHECK(out.GetString("Graph", "CH2") == "#\t$-1$A\t0\t5\t1\t0\t100\t0:128:0\t0\t3");
		HS_CHECK(out.GetString("Graph", "X Axis") == "#\t-3\t0\t100\t100");
		HS_CHECK(out.HasKey("Graph", "BG Color"));
		CHsLineChartCfgArray	again;
		HS_CHECK(again.LoadFile(strPath.c_str(), mf) && SameCfg(cfg, again));

		// .dvc-------------------------------------------------------------------------------------
		const std::string	strDvc	= Utf8(dir / "a.dvc");
		CHsStringArray		tags, in;
		tags.Add("SV_SPEED");
		tags.Add("none");
		tags.Add("A");
		HS_CHECK(HsSaveDispConfig(strDvc.c_str(), tags) && HsLoadDispConfig(strDvc.c_str(), in));
		HS_CHECK(in.GetSize() == 3 && in[2] == "A");
		CHsIntArray	channels;
		HsTagsToChannels(mf, in, channels);
		HS_CHECK(channels.GetSize() == 2 && channels[0] == 1 && channels[1] == 0);
		HS_CHECK(!HsLoadDispConfig(strPath.c_str(), in) && in.GetSize() == 3);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestRealFiles
	// [機能]	旧版が作った実ファイルを、読む、書く、読むで値が変わらないことを確かめる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	実ファイルのフォルダー(HS_DATA_DIR)がなければ省略する
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestRealFiles(const std::filesystem::path& dir)
	{
		const std::filesystem::path	src	= HS_DATA_DIR;
		std::error_code				ec;
		if (!std::filesystem::is_directory(src, ec))
		{
			std::printf("skip: %s\n", HS_DATA_DIR);
			return;
		}
		CHsDataMF	mf;
		HS_CHECK(HsTestLoadU16(mf, dir, { HsTestInfo("SV_SPEED"), HsTestInfo("AI_TE_K01") }, std::vector<uint16_t>(4, 0)));
		int	nFiles	= 0;
		// 拡張子が cfg、rlp、gdl、dvc のファイルを、写しで確かめる---------------------------------
		for (const auto& entry : std::filesystem::directory_iterator(src))
		{
			std::wstring	strExt	= entry.path().extension().wstring();
			for (wchar_t& c : strExt)
			{
				c = static_cast<wchar_t>(::towlower(c));
			}
			if (strExt != L".cfg" && strExt != L".rlp" && strExt != L".gdl" && strExt != L".dvc")
			{
				continue;
			}
			++nFiles;
			const std::filesystem::path	copy	= dir / (L"real" + strExt);
			std::filesystem::copy_file(entry.path(), copy, std::filesystem::copy_options::overwrite_existing);
			const std::string	strPath	= Utf8(copy);
			if (strExt == L".cfg")
			{
				// 表示の設定
				CHsLineChartCfgArray	a, b;
				HS_CHECK(a.LoadFile(strPath.c_str(), mf) && a.SaveFile(strPath.c_str(), mf));
				HS_CHECK(b.LoadFile(strPath.c_str(), mf) && SameCfg(a, b));
			}
			else if (strExt == L".rlp")
			{
				// 読み取り線
				CHsReadLine	a, b;
				HS_CHECK(a.Load(strPath.c_str(), INT32_MAX) && a.GetSize() > 0 && a.Save(strPath.c_str()));
				HS_CHECK(b.Load(strPath.c_str(), INT32_MAX) && b.GetSize() == a.GetSize());
				for (int64_t i = 0; i < a.GetSize() && i < b.GetSize(); ++i)
				{
					HS_CHECK(a.GetAt(i) == b.GetAt(i));
				}
			}
			else if (strExt == L".gdl")
			{
				// 表示制限
				CHsDispLimit	a, b;
				HS_CHECK(a.Load(strPath.c_str(), mf) && a.Save(strPath.c_str(), mf) && b.Load(strPath.c_str(), mf));
				HS_CHECK(a.m_strTag == b.m_strTag && a.m_nCond == b.m_nCond && a.m_dThreshold == b.m_dThreshold);
			}
			else
			{
				// 表示チャンネル
				CHsStringArray	a, b;
				HS_CHECK(HsLoadDispConfig(strPath.c_str(), a) && a.GetSize() > 0 && HsSaveDispConfig(strPath.c_str(), a));
				HS_CHECK(HsLoadDispConfig(strPath.c_str(), b) && a.GetSize() == b.GetSize());
				for (int64_t i = 0; i < a.GetSize() && i < b.GetSize(); ++i)
				{
					HS_CHECK(a[i] == b[i]);
				}
			}
		}
		std::printf("real files: %d\n", nFiles);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	TestReadLine
// [機能]	読み取り線、表示制限、表、設定ファイルの試験を、一時フォルダーで実行する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void TestReadLine()
{
	const std::filesystem::path	dir	= std::filesystem::temp_directory_path() / HsTestTempName(u8"HS試験_line_");
	std::filesystem::create_directories(dir);
	TestLines(dir);
	TestLimitAndTables(dir);
	TestConfig(dir);
	TestRealFiles(dir);
	std::filesystem::remove_all(dir);
}
