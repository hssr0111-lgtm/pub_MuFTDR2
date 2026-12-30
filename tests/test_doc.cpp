//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	test_doc.cpp
//	目的		:	文書クラス CMuFTDRDoc の試験。リファクタリングの前の動作(状態と知らせの回数、中身)を固定する。
//					合成したデータだけを使う。wx は使わない
//	作成		:	2026/12/25	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdio>
#include <filesystem>
#include <initializer_list>
#include <string>
#include <system_error>
#include <vector>

#include "doc/MuFTDRDoc.h"
#include "HsTest.h"
#include "HsTestTmd.h"

namespace
{
	namespace fs = std::filesystem;

	constexpr unsigned	LOADED	= DOC_DATA | DOC_GRAPH | DOC_LINES | DOC_TABLE;	// 読込と消去の知らせ

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	CRecorderクラスの宣言、受け取った知らせを順に記録する
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CRecorder : public IDocListener
	{
	public:
		void	OnDocChanged(unsigned nWhat) override	{ m_log.push_back(nWhat);	}	// 知らせを記録する
		void	Clear()									{ m_log.clear();			}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CRecorder::Take
		// [機能]	記録が期待の回数、順、中身と一致するかを調べて、記録を消す
		// [引数]	expect	: 期待する知らせ
		// [戻値]	true:一致、false:不一致(記録を表示する)
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		bool	Take(std::initializer_list<unsigned> expect)
		{
			const bool	bSame	= m_log == std::vector<unsigned>(expect);
			if (!bSame)
			{
				std::printf("  notified:");
				for (const unsigned n : m_log)
				{
					std::printf(" %u", n);
				}
				std::printf("\n");
			}
			m_log.clear();
			return bSame;
		}

	private:
		std::vector<unsigned>	m_log;	// 受け取った知らせ
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	CStopクラスの宣言、最初の進捗通知で中止する
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CStop : public IHsProgress
	{
	public:
		bool	OnProgress(int64_t, int64_t) override	{ return false;	}	// 常に中止する
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Utf8
	// [機能]	パスを UTF-8 の文字列にする
	// [引数]	path	: パス
	// [戻値]	UTF-8 の文字列
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string Utf8(const fs::path& path)
	{
		const std::u8string	str	= path.u8string();
		return std::string(str.begin(), str.end());
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MakeFile
	// [機能]	U16 の試験データのTMDを作る。値はチャンネル番号×1000+ステップ番号、10Hz
	// [引数]	data	: 作った内容の読込み先
	//			dir		: 作るフォルダー
	//			pszName	: ファイル名
	//			tags	: チャンネルのタグ名
	//			nSteps	: ステップ数
	// [戻値]	作ったファイルのパス(UTF-8)
	// [備考]	失敗は確認の失敗にする
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string MakeFile(CHsDataMF& data, const fs::path& dir, const char* pszName,
		const std::vector<std::string>& tags, int nSteps)
	{
		std::vector<HSS_TMD_DATAINFO>	info;
		for (const std::string& tag : tags)
		{
			info.push_back(HsTestInfo(tag.c_str(), 0.0f, 65535.0f));
		}
		std::vector<uint16_t>	values;
		for (int i = 0; i < nSteps; ++i)
		{
			for (int ch = 0; ch < static_cast<int>(tags.size()); ++ch)
			{
				values.push_back(static_cast<uint16_t>(ch * 1000 + i));
			}
		}
		HS_CHECK(HsTestLoadU16(data, dir, info, values));
		std::error_code	ec;
		fs::rename(dir / "t.tmd", dir / pszName, ec);
		HS_CHECK(!ec);
		return Utf8(dir / pszName);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	CFixtureクラスの宣言、4チャンネル(A～D)100ステップのファイルを読んだ文書と、その知らせの記録
	// [備考]	読込の知らせは消してある
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	struct CFixture
	{
		CMuFTDRDoc	doc;		// 対象の文書
		CRecorder	rec;		// 知らせの記録
		CHsDataMF	source;		// ファイルと同じ内容
		std::string	strPath;	// 読み込んだファイル

		// ファイルを作って読み込む
		explicit CFixture(const fs::path& dir)
		{
			strPath = MakeFile(source, dir, "base.tmd", { "A", "B", "C", "D" }, 100);
			HS_CHECK(doc.Load(strPath.c_str(), nullptr, "") == EHsImportResult::Ok);
			doc.SetListener(&rec);
		}
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Lines
	// [機能]	読み取り線の位置をコンマで区切った文字列にする
	// [引数]	doc	: 文書
	// [戻値]	位置の一覧
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string Lines(const CMuFTDRDoc& doc)
	{
		CHsInt64Array	aPos;
		doc.GetLinePositions(aPos);
		std::string		str;
		for (int64_t i = 0; i < aPos.GetSize(); ++i)
		{
			str += (i ? "," : "") + std::to_string(aPos[i]);
		}
		return str;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	IsRange
	// [機能]	面の表示範囲を調べる
	// [引数]	doc		: 文書
	//			nGraph	: 面
	//			nStart	: 期待する最初の番号
	//			nEnd	: 期待する最後の番号
	// [戻値]	true:一致
	// [備考]	不一致なら実際の範囲を表示する
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool IsRange(const CMuFTDRDoc& doc, int nGraph, int64_t nStart, int64_t nEnd)
	{
		const bool	bSame	= doc.GetStart(nGraph) == nStart && doc.GetEnd(nGraph) == nEnd;
		if (!bSame)
		{
			std::printf("  range: %lld..%lld\n", static_cast<long long>(doc.GetStart(nGraph)),
				static_cast<long long>(doc.GetEnd(nGraph)));
		}
		return bSame;
	}

	// 部分トレンドの範囲が一致するか
	bool IsClip(const CMuFTDRDoc& doc, int64_t nStart, int64_t nEnd, int64_t nStep)
	{
		return doc.GetClipStart() == nStart && doc.GetClipEnd() == nEnd && doc.GetClipStep() == nStep;
	}

	// 保存の範囲が一致するか
	bool IsSavePos(const CMuFTDRDoc& doc, int64_t nStart, int64_t nEnd)
	{
		int64_t	nFrom	= -1;
		int64_t	nTo		= -1;
		doc.SaveRange().GetPositions(doc.GetData(), nFrom, nTo);
		return nFrom == nStart && nTo == nEnd;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SetAxisX
	// [機能]	操作中の面のX軸を指定して ApplyCfg で反映する
	// [引数]	doc		: 文書
	//			nMode	: 時間の単位
	//			dFrom	: 下限
	//			dTo		: 上限
	// [戻値]	なし
	// [備考]	全部の面の軸は固定になる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void SetAxisX(CMuFTDRDoc& doc, int nMode, double dFrom, double dTo)
	{
		CHsLineChartCfgArray	cfg	= doc.GetCfg();
		cfg[HS_CHART_X].m_nChannel	= nMode;
		cfg[HS_CHART_X].m_dFrom		= dFrom;
		cfg[HS_CHART_X].m_dTo		= dTo;
		doc.ApplyCfg(cfg);
	}

	// 3面の曲線の番号
	struct SRevisions
	{
		uint64_t	an[GRAPH_COUNT];	// 面ごとの番号

		explicit SRevisions(const CMuFTDRDoc& doc)
			: an{ doc.GetRevision(GRAPH_SINGLE), doc.GetRevision(GRAPH_UPPER), doc.GetRevision(GRAPH_LOWER) }
		{
		}
		//	今の番号との差が、面ごとに指定の値か
		bool	Added(const CMuFTDRDoc& doc, uint64_t n0, uint64_t n1, uint64_t n2) const
		{
			return doc.GetRevision(GRAPH_SINGLE) == an[0] + n0 && doc.GetRevision(GRAPH_UPPER) == an[1] + n1
				&& doc.GetRevision(GRAPH_LOWER) == an[2] + n2;
		}
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestLoadClear
	// [機能]	Load と Clear の直後の状態、失敗の扱い、引き継ぐ内容を確かめる
	// [引数]	dir	: 一時ファイルを作るフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestLoadClear(const fs::path& dir)
	{
		// 読込の直後-------------------------------------------------------------------------------
		CHsDataMF			source;
		const std::string	strPath	= MakeFile(source, dir, "first.tmd", { "A", "B", "C", "D" }, 100);
		CMuFTDRDoc			doc;
		CRecorder			rec;
		doc.SetListener(&rec);
		HS_CHECK(!doc.HasData());
		HS_CHECK(doc.GetLast() == 0);
		HS_CHECK(doc.GetDataSerial() == 0);

		const SRevisions	rev0(doc);
		HS_CHECK(doc.Load(strPath.c_str(), nullptr, "") == EHsImportResult::Ok);
		HS_CHECK(rec.Take({ LOADED }));
		HS_CHECK(doc.HasData());
		HS_CHECK(doc.GetData().GetSteps() == 100);
		HS_CHECK(doc.GetLast() == 99);
		for (int g = 0; g < GRAPH_COUNT; ++g)
		{
			HS_CHECK(IsRange(doc, g, 0, 99));
			HS_CHECK(doc.GetCfg(g)[HS_CHART_X].m_dFrom == 0.0 && doc.GetCfg(g)[HS_CHART_X].m_dTo == 100.0);
		}
		HS_CHECK(rev0.Added(doc, 1, 1, 1));
		HS_CHECK(doc.GetDataSerial() == 1);
		HS_CHECK(!doc.CanRestore());
		HS_CHECK(Lines(doc) == "");
		HS_CHECK(IsClip(doc, 0, 0, 1));
		HS_CHECK(!doc.IsClipStat());
		HS_CHECK(doc.SaveRange().GetRangeMode() == EHsRangeMode::All);
		HS_CHECK(IsSavePos(doc, 0, 100));
		HS_CHECK(!doc.IsModified());
		HS_CHECK(doc.GetPath() == strPath.c_str());
		HS_CHECK(doc.GetTextPath() == Utf8(dir / "first.csv").c_str());
		HS_CHECK(doc.GetFormatName().IsEmpty());

		// 失敗した読込は前の内容を残す-------------------------------------------------------------
		doc.GetLines().Add(10);
		doc.SetRange(10, 20);
		doc.SetModified(true);
		rec.Clear();
		const SRevisions	rev1(doc);
		HS_CHECK(doc.Load(Utf8(dir / "none.tmd").c_str(), nullptr, "") == EHsImportResult::OpenError);
		HS_CHECK(rec.Take({}));
		HS_CHECK(doc.GetData().GetSteps() == 100);
		HS_CHECK(doc.GetPath() == strPath.c_str());
		HS_CHECK(IsRange(doc, GRAPH_SINGLE, 10, 20));
		HS_CHECK(Lines(doc) == "10");
		HS_CHECK(doc.IsModified());
		HS_CHECK(doc.GetDataSerial() == 1);
		HS_CHECK(rev1.Added(doc, 0, 0, 0));

		// 引き継ぐ設定と、初期化される状態---------------------------------------------------------
		CHsDispLimit	limit;
		limit.m_bEnable	= true;
		limit.m_strTag	= "B";
		doc.SetDispLimit(limit);
		CHsStringArray	aTags;
		aTags.Add("C");
		doc.SetDispTags(aTags);
		doc.SetDelimiter(2);
		doc.SetSaveFromZero(true);
		doc.SetDelayEnabled(false);
		doc.SetClipStep(7);
		doc.ClipData(5, 10, 7);
		doc.SaveRange().SetDataRange(doc.GetData(), 10, 50);
		doc.SetTextPath("other.csv");
		doc.SetActiveGraph(GRAPH_UPPER);
		doc.Anal().filter.nChannel		= 2;
		doc.Anal().histX.nChannel		= 0;
		doc.Anal().histX.dFrom			= 0.0;
		doc.Anal().histX.nBins			= 2;
		doc.Anal().histX.dTick			= 50.0;
		doc.Anal().histY				= doc.Anal().histX;
		doc.Anal().histY.nChannel		= 1;
		doc.Anal().histY.dFrom			= 1000.0;
		doc.Anal().histY.dTo			= 1100.0;
		HS_CHECK(doc.RunHist(0, 100, nullptr) == EHsAnalResult::Ok);
		CHsStatSegmentArray	aSegment;
		aSegment.Add(HsStatSegment{ 0, 10 });
		HS_CHECK(doc.RunStat(aSegment, nullptr) == EHsAnalResult::Ok);
		doc.Anal().bIntegCalculated	= true;
		CHsLineChartCfgArray	cfg	= doc.GetCfg(GRAPH_UPPER);
		cfg[1].m_dwColor	= 0x123456;
		cfg[1].m_nChannel	= 3;
		doc.ApplyCfg(cfg);
		doc.SetLockScale(false);
		rec.Clear();

		CHsDataMF			source2;
		const std::string	strPath2	= MakeFile(source2, dir, "second.tmd", { "A", "B", "C", "D" }, 50);
		HS_CHECK(doc.Load(strPath2.c_str(), nullptr, "") == EHsImportResult::Ok);
		HS_CHECK(rec.Take({ LOADED | DOC_MODIFIED }));
		HS_CHECK(doc.GetDataSerial() == 2);
		// 初期化されるもの
		for (int g = 0; g < GRAPH_COUNT; ++g)
		{
			HS_CHECK(IsRange(doc, g, 0, 49));
		}
		HS_CHECK(Lines(doc) == "");
		HS_CHECK(!doc.CanRestore());
		HS_CHECK(IsClip(doc, 0, 0, 7));		// 間隔は引き継ぐ
		HS_CHECK(!doc.IsClipStat());
		HS_CHECK(doc.Anal().stat.IsEmpty());
		HS_CHECK(doc.SaveRange().GetRangeMode() == EHsRangeMode::All);
		HS_CHECK(doc.GetTextPath() == Utf8(dir / "second.csv").c_str());
		HS_CHECK(!doc.IsModified());
		// 引き継ぐもの
		HS_CHECK(doc.GetActiveGraph() == GRAPH_UPPER);
		HS_CHECK(doc.GetCfg(GRAPH_UPPER)[1].m_dwColor == 0x123456);
		HS_CHECK(doc.GetCfg(GRAPH_UPPER)[1].m_nChannel == 3);
		HS_CHECK(doc.GetDispLimit().m_bEnable && doc.GetDispLimit().m_strTag == "B");
		HS_CHECK(doc.GetDispTags().GetSize() == 1);
		HS_CHECK(doc.GetDelimiter() == 2);
		HS_CHECK(doc.IsSaveFromZero());
		HS_CHECK(!doc.IsDelayEnabled());
		HS_CHECK(doc.Anal().filter.nChannel == 2);
		// 統計のほかの結果は、前のデータのものが残る
		HS_CHECK(doc.Anal().bIntegCalculated);
		HS_CHECK(!doc.Anal().hist.IsEmpty());

		// 軸を固定していると、X軸の値から表示範囲を決める------------------------------------------
		doc.SetRange(25, 49);
		doc.SetLockScale(true);
		rec.Clear();
		HS_CHECK(doc.Load(strPath2.c_str(), nullptr, "") == EHsImportResult::Ok);
		HS_CHECK(rec.Take({ LOADED }));
		// ％と番号の換算の分母が違うので、左端が1つ前にずれる
		HS_CHECK(IsRange(doc, GRAPH_UPPER, 24, 49));
		HS_CHECK(!doc.CanRestore());

		// 別のファイルを読む指定と、自分のパスを渡す読込-------------------------------------------
		const std::string	strVirtual	= Utf8(dir / "virtual.name" / "v");
		HS_CHECK(doc.Load(strVirtual.c_str(), nullptr, "", strPath.c_str()) == EHsImportResult::Ok);
		HS_CHECK(doc.GetPath() == strVirtual.c_str());
		HS_CHECK(doc.GetData().GetFileName() == strVirtual.c_str());
		HS_CHECK(doc.GetData().GetSteps() == 100);
		// 区切りより前の「.」は拡張子にしない
		HS_CHECK(doc.GetTextPath() == (strVirtual + ".csv").c_str());
		HS_CHECK(doc.Load(strPath.c_str(), nullptr, "") == EHsImportResult::Ok);
		HS_CHECK(doc.Load(doc.GetPath().GetData(), nullptr, "") == EHsImportResult::Ok);
		HS_CHECK(doc.GetPath() == strPath.c_str());

		// 消去-------------------------------------------------------------------------------------
		doc.GetLines().Add(10);
		doc.SetRange(10, 20);
		doc.ClipData(5, 10, 3);
		doc.SetModified(true);
		rec.Clear();
		const SRevisions	rev2(doc);
		const uint64_t		nSerial	= doc.GetDataSerial();
		doc.Clear();
		HS_CHECK(rec.Take({ LOADED | DOC_MODIFIED }));
		HS_CHECK(!doc.HasData());
		for (int g = 0; g < GRAPH_COUNT; ++g)
		{
			HS_CHECK(IsRange(doc, g, 0, 0));
		}
		HS_CHECK(rev2.Added(doc, 1, 1, 1));
		HS_CHECK(doc.GetDataSerial() == nSerial + 1);
		HS_CHECK(Lines(doc) == "");
		HS_CHECK(IsClip(doc, 0, 0, 3));
		HS_CHECK(!doc.CanRestore());
		HS_CHECK(!doc.IsModified());
		HS_CHECK(doc.GetPath().IsEmpty() && doc.GetTextPath().IsEmpty() && doc.GetFormatName().IsEmpty());
		HS_CHECK(doc.SaveRange().GetRangeMode() == EHsRangeMode::All);
		// 消去の後も残る設定
		HS_CHECK(doc.GetActiveGraph() == GRAPH_UPPER);
		HS_CHECK(doc.GetCfg(GRAPH_UPPER)[1].m_dwColor == 0x123456);
		HS_CHECK(doc.GetCfg(GRAPH_UPPER).m_bLockScale);
		HS_CHECK(doc.GetDispLimit().m_bEnable && doc.GetDispLimit().m_strTag == "B");
		HS_CHECK(doc.GetDispTags().GetSize() == 1);
		HS_CHECK(doc.GetDelimiter() == 2);
		HS_CHECK(doc.IsSaveFromZero());
		HS_CHECK(!doc.IsDelayEnabled());
		HS_CHECK(doc.Anal().bIntegCalculated);
		HS_CHECK(!doc.Anal().hist.IsEmpty());
		// データがなくても、もう一度の消去は知らせる
		rec.Clear();
		doc.Clear();
		HS_CHECK(rec.Take({ LOADED }));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestRange
	// [機能]	表示範囲の操作と、面ごとの独立を確かめる
	// [引数]	dir	: 一時ファイルを作るフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestRange(const fs::path& dir)
	{
		// データがないと何もしない-----------------------------------------------------------------
		CMuFTDRDoc	empty;
		CRecorder	recEmpty;
		empty.SetListener(&recEmpty);
		empty.SetRange(1, 5);
		empty.ScrollTo(3);
		empty.ShowAll();
		empty.RestorePrevious();
		HS_CHECK(recEmpty.Take({}));
		HS_CHECK(IsRange(empty, GRAPH_SINGLE, 0, 0));

		// SetRange---------------------------------------------------------------------------------
		CFixture			f(dir);
		const SRevisions	rev(f.doc);
		f.doc.SetRange(-10, 500);		// 全体に収まるので変わらない
		HS_CHECK(f.rec.Take({}));
		f.doc.SetRange(10, 20);
		HS_CHECK(f.rec.Take({ DOC_GRAPH }));
		HS_CHECK(IsRange(f.doc, GRAPH_SINGLE, 10, 20));
		HS_CHECK(rev.Added(f.doc, 1, 0, 0));
		HS_CHECK(f.doc.GetCfg()[HS_CHART_X].m_dFrom == f.source.GetTime(HS_TIME_MODE_PERCENT, 10));
		HS_CHECK(f.doc.GetCfg()[HS_CHART_X].m_dTo == f.source.GetTime(HS_TIME_MODE_PERCENT, 20));
		f.doc.SetRange(10, 20);
		HS_CHECK(f.rec.Take({}));
		HS_CHECK(rev.Added(f.doc, 1, 0, 0));
		f.doc.SetRange(30, 20);			// 逆順は幅1
		HS_CHECK(IsRange(f.doc, GRAPH_SINGLE, 30, 31));
		f.doc.SetRange(50, 50);			// 同じ値も幅1
		HS_CHECK(IsRange(f.doc, GRAPH_SINGLE, 50, 51));
		f.doc.SetRange(98, 105);		// 幅を保って末尾に寄せる
		HS_CHECK(IsRange(f.doc, GRAPH_SINGLE, 92, 99));
		f.doc.SetRange(-5, 5);			// 幅を保って先頭に寄せる
		HS_CHECK(IsRange(f.doc, GRAPH_SINGLE, 0, 10));
		f.doc.SetRange(95, 200);		// 幅が全体を超える
		HS_CHECK(IsRange(f.doc, GRAPH_SINGLE, 0, 99));
		f.rec.Clear();

		// ScrollTo---------------------------------------------------------------------------------
		f.doc.SetRange(10, 20);
		f.rec.Clear();
		f.doc.ScrollTo(40);
		HS_CHECK(f.rec.Take({ DOC_GRAPH }));
		HS_CHECK(IsRange(f.doc, GRAPH_SINGLE, 40, 50));
		f.doc.ScrollTo(1000);
		HS_CHECK(IsRange(f.doc, GRAPH_SINGLE, 89, 99));
		f.doc.ScrollTo(-100);
		HS_CHECK(IsRange(f.doc, GRAPH_SINGLE, 0, 10));
		f.rec.Clear();
		f.doc.ScrollTo(-1);
		HS_CHECK(f.rec.Take({}));

		// 前の表示---------------------------------------------------------------------------------
		f.doc.ShowAll();
		f.doc.SetRange(10, 20);
		f.rec.Clear();
		HS_CHECK(f.doc.CanRestore());
		f.doc.RestorePrevious();
		HS_CHECK(f.rec.Take({ DOC_GRAPH }));
		HS_CHECK(IsRange(f.doc, GRAPH_SINGLE, 0, 99));
		f.doc.RestorePrevious();		// もう一度で元に戻る
		HS_CHECK(IsRange(f.doc, GRAPH_SINGLE, 10, 20));
		f.doc.SetRange(30, 40, false);	// 覚えないので、前の表示は 0..99 のまま
		f.doc.RestorePrevious();
		HS_CHECK(IsRange(f.doc, GRAPH_SINGLE, 0, 99));
		f.rec.Clear();

		// 面ごとの独立-----------------------------------------------------------------------------
		f.doc.SetActiveGraph(GRAPH_SINGLE);
		f.doc.SetActiveGraph(-1);
		f.doc.SetActiveGraph(GRAPH_COUNT);
		HS_CHECK(f.rec.Take({}));
		f.doc.SetRange(10, 20);
		f.rec.Clear();
		f.doc.SetActiveGraph(GRAPH_UPPER);
		HS_CHECK(f.rec.Take({ DOC_ACTIVE }));
		HS_CHECK(f.doc.GetActiveGraph() == GRAPH_UPPER);
		HS_CHECK(f.doc.GetStart() == 0 && f.doc.GetEnd() == 99);
		HS_CHECK(!f.doc.CanRestore());
		const SRevisions	rev2(f.doc);
		f.doc.SetRange(60, 70);
		HS_CHECK(rev2.Added(f.doc, 0, 1, 0));
		HS_CHECK(f.doc.GetRevision() == f.doc.GetRevision(GRAPH_UPPER));
		HS_CHECK(IsRange(f.doc, GRAPH_SINGLE, 10, 20));
		HS_CHECK(IsRange(f.doc, GRAPH_UPPER, 60, 70));
		HS_CHECK(IsRange(f.doc, GRAPH_LOWER, 0, 99));
		f.doc.SetActiveGraph(GRAPH_SINGLE);
		HS_CHECK(f.doc.GetStart() == 10 && f.doc.GetEnd() == 20);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestFileInfo
	// [機能]	EditFileInfo を確かめる
	// [引数]	dir	: 一時ファイルを作るフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestFileInfo(const fs::path& dir)
	{
		CMuFTDRDoc	empty;
		CRecorder	recEmpty;
		empty.SetListener(&recEmpty);
		empty.EditFileInfo(EHsFileItem::DeviceName, "x");
		HS_CHECK(recEmpty.Take({}));
		HS_CHECK(!empty.IsModified());

		CFixture			f(dir);
		const SRevisions	rev(f.doc);
		f.doc.EditFileInfo(EHsFileItem::Rate, "x");
		f.doc.EditFileInfo(static_cast<EHsFileItem>(13), "x");
		HS_CHECK(f.rec.Take({}));
		HS_CHECK(!f.doc.IsModified());
		// 同じ文字列でも、DOC_EDIT は知らせる。変更フラグは立てない
		f.doc.EditFileInfo(EHsFileItem::DeviceName, f.doc.GetData().GetDeviceName().GetData());
		HS_CHECK(f.rec.Take({ DOC_EDIT }));
		HS_CHECK(!f.doc.IsModified());

		f.doc.EditFileInfo(EHsFileItem::StartTime, "2026/12/25");
		// 開始日時は結果の表とグラフの日時にも使うので、それらも知らせる
		HS_CHECK(f.rec.Take({ DOC_MODIFIED, DOC_EDIT | DOC_TABLE | DOC_INTEG | DOC_GRAPH }));
		HS_CHECK(f.doc.IsModified());
		HS_CHECK(f.doc.GetData().GetStartTimeText() == "2026/12/25");
		f.doc.EditFileInfo(EHsFileItem::DeviceName, "device");
		HS_CHECK(f.rec.Take({ DOC_EDIT }));
		HS_CHECK(f.doc.GetData().GetDeviceName() == "device");
		for (int i = 0; i < 4; ++i)
		{
			const std::string	str	= "comment" + std::to_string(i);
			f.doc.EditFileInfo(static_cast<EHsFileItem>(9 + i), str.c_str());
			HS_CHECK(f.rec.Take({ DOC_EDIT }));
			HS_CHECK(f.doc.GetData().GetComment(i) == str.c_str());
		}
		HS_CHECK(rev.Added(f.doc, 0, 0, 0));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestChannelInfo
	// [機能]	EditChannelInfo の列ごとの動作と、SetChannelSave、SetChannelAffix を確かめる
	// [引数]	dir	: 一時ファイルを作るフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestChannelInfo(const fs::path& dir)
	{
		// 対象外の指定-----------------------------------------------------------------------------
		{
			CFixture	f(dir);
			f.doc.EditChannelInfo(-1, EHsChannelItem::DeviceName, "x");
			f.doc.EditChannelInfo(4, EHsChannelItem::DeviceName, "x");
			f.doc.EditChannelInfo(0, EHsChannelItem::Number, "1");
			f.doc.EditChannelInfo(0, EHsChannelItem::DataType, "1");
			f.doc.EditChannelInfo(0, static_cast<EHsChannelItem>(14), "1");
			HS_CHECK(f.rec.Take({}));
			HS_CHECK(!f.doc.IsModified());
		}
		// 名称と単位(列1～4)-----------------------------------------------------------------------
		for (int nCol = 1; nCol <= 4; ++nCol)
		{
			CFixture			f(dir);
			const SRevisions	rev(f.doc);
			f.doc.EditChannelInfo(1, static_cast<EHsChannelItem>(nCol), "Z");
			HS_CHECK(f.rec.Take({ DOC_MODIFIED, DOC_GRAPH, DOC_EDIT }));	// まとめるときは、ここを直す
			HS_CHECK(f.doc.IsModified());
			const CHsScaleData&	ch	= f.doc.GetData().GetChannel(1);
			const CHsString&	str	= nCol == 1 ? ch.GetDeviceName() : nCol == 2 ? ch.GetDataName()
				: nCol == 3 ? ch.GetTagName() : ch.GetUnit();
			HS_CHECK(str == "Z");
			HS_CHECK(rev.Added(f.doc, 1, 1, 1));
			// 同じ値は DOC_EDIT だけ
			f.doc.EditChannelInfo(1, static_cast<EHsChannelItem>(nCol), "Z");
			HS_CHECK(f.rec.Take({ DOC_EDIT }));
			HS_CHECK(rev.Added(f.doc, 1, 1, 1));
		}
		// 欄より長い文字列は無視する
		{
			CFixture	f(dir);
			f.doc.EditChannelInfo(1, EHsChannelItem::TagName, std::string(40, 'x').c_str());
			HS_CHECK(f.rec.Take({ DOC_EDIT }));
			HS_CHECK(!f.doc.IsModified());
			HS_CHECK(f.doc.GetData().GetChannel(1).GetTagName() == "B");
		}
		// 数値(列6～11)----------------------------------------------------------------------------
		for (int nCol = 6; nCol <= 11; ++nCol)
		{
			CFixture			f(dir);
			const SRevisions	rev(f.doc);
			const auto			Value	= [&f, nCol]
			{
				const CHsScaleData&	ch	= f.doc.GetData().GetChannel(1);
				return nCol == 6 ? ch.GetMin() : nCol == 7 ? ch.GetMax() : nCol == 8 ? ch.GetZero()
					: nCol == 9 ? ch.GetFull() : nCol == 10 ? ch.GetSlope() : ch.GetOffset();
			};
			// ゼロとフルは系列の軸も戻すので、DOC_GRAPH が2回
			const bool			bAxis	= nCol == 8 || nCol == 9;
			f.doc.EditChannelInfo(1, static_cast<EHsChannelItem>(nCol), "40000");
			if (bAxis)
			{
				HS_CHECK(f.rec.Take({ DOC_MODIFIED, DOC_GRAPH, DOC_GRAPH, DOC_EDIT }));	// まとめるときは、ここを直す
				HS_CHECK(rev.Added(f.doc, 2, 2, 2));
			}
			else
			{
				HS_CHECK(f.rec.Take({ DOC_MODIFIED, DOC_GRAPH, DOC_EDIT }));			// まとめるときは、ここを直す
				HS_CHECK(rev.Added(f.doc, 1, 1, 1));
			}
			HS_CHECK(Value() == 40000.0f);
			HS_CHECK(f.doc.IsModified());
			if (nCol == 8)
			{
				HS_CHECK(f.doc.GetCfg(GRAPH_LOWER)[2].m_dFrom == 40000.0);
			}
			if (nCol == 9)
			{
				HS_CHECK(f.doc.GetCfg(GRAPH_LOWER)[2].m_dTo == 40000.0);
			}
			// 数値でない入力は、無視せず 0 にする
			f.doc.EditChannelInfo(1, static_cast<EHsChannelItem>(nCol), "abc");
			HS_CHECK(Value() == 0.0f);
			f.rec.Clear();
			f.doc.EditChannelInfo(1, static_cast<EHsChannelItem>(nCol), "0");
			HS_CHECK(f.rec.Take({ DOC_EDIT }));
		}
		// 桁(列12)---------------------------------------------------------------------------------
		{
			CFixture	f(dir);
			f.doc.EditChannelInfo(1, EHsChannelItem::Digit, "3");
			HS_CHECK(f.rec.Take({ DOC_MODIFIED, DOC_GRAPH, DOC_GRAPH, DOC_EDIT }));	// まとめるときは、ここを直す
			HS_CHECK(f.doc.GetData().GetChannel(1).GetDigit() == 3);
			HS_CHECK(f.doc.GetCfg(GRAPH_SINGLE)[2].m_nDigit == 3);
			f.doc.EditChannelInfo(1, EHsChannelItem::Digit, "abc");
			HS_CHECK(f.doc.GetData().GetChannel(1).GetDigit() == 0);
		}
		// 軸を固定した面は、範囲を戻さない---------------------------------------------------------
		{
			CFixture	f(dir);
			f.doc.SetLockScale(true);
			f.doc.EditChannelInfo(1, EHsChannelItem::Zero, "5");
			HS_CHECK(f.rec.Take({ DOC_MODIFIED, DOC_GRAPH, DOC_EDIT }));				// まとめるときは、ここを直す
			HS_CHECK(f.doc.GetCfg()[2].m_dFrom == 0.0);
		}
		// 値が同じでも、系列の軸は戻す-------------------------------------------------------------
		{
			CFixture				f(dir);
			CHsLineChartCfgArray	cfg	= f.doc.GetCfg();
			cfg[2].m_dFrom = -1.0;
			f.doc.ApplyCfg(cfg);
			f.doc.SetLockScale(false);
			f.rec.Clear();
			f.doc.EditChannelInfo(1, EHsChannelItem::Zero, "0");
			HS_CHECK(f.rec.Take({ DOC_GRAPH, DOC_EDIT }));
			HS_CHECK(f.doc.GetCfg()[2].m_dFrom == 0.0);
			HS_CHECK(!f.doc.IsModified());
		}
		// 遅れ時間(列13)---------------------------------------------------------------------------
		{
			CFixture	f(dir);
			f.doc.ClipData(0, 0, 1);
			f.rec.Clear();
			const SRevisions	rev(f.doc);
			f.doc.EditChannelInfo(1, EHsChannelItem::Delay, "0.5");		// 10Hz で 5 ステップ
			HS_CHECK(f.rec.Take({ DOC_MODIFIED, DOC_GRAPH, DOC_EDIT | DOC_STEPS }));	// まとめるときは、ここを直す
			HS_CHECK(f.doc.GetData().GetSteps() == 95);
			HS_CHECK(rev.Added(f.doc, 1, 1, 1));
			HS_CHECK(IsRange(f.doc, GRAPH_SINGLE, 0, 94));
			HS_CHECK(IsRange(f.doc, GRAPH_LOWER, 0, 94));
			HS_CHECK(IsClip(f.doc, 0, 95, 1));
			// 文字は 0 になり、点数が戻る。狭まった範囲は広がらない
			f.doc.EditChannelInfo(1, EHsChannelItem::Delay, "abc");
			HS_CHECK(f.rec.Take({ DOC_GRAPH, DOC_EDIT | DOC_STEPS }));
			HS_CHECK(f.doc.GetData().GetSteps() == 100);
			HS_CHECK(IsRange(f.doc, GRAPH_SINGLE, 0, 94));
		}
		// サンプリングの変更-----------------------------------------------------------------------
		{
			CFixture	f(dir);
			HS_CHECK(!f.doc.ChangeSamplingRate(HS_TMD_TIME_SEC, 0.0f));
			HS_CHECK(f.rec.Take({}));
			HS_CHECK(f.doc.ChangeSamplingRate(HS_TMD_TIME_SEC, 10.0f));
			HS_CHECK(f.rec.Take({ DOC_EDIT }));
			HS_CHECK(!f.doc.IsModified());
			const SRevisions	rev(f.doc);
			HS_CHECK(f.doc.ChangeSamplingRate(HS_TMD_TIME_SEC, 20.0f));
			HS_CHECK(f.rec.Take({ DOC_MODIFIED, DOC_EDIT }));						// まとめるときは、ここを直す
			HS_CHECK(rev.Added(f.doc, 0, 0, 0));
		}
		// 保存の指定と前後の文字は、変更にしない---------------------------------------------------
		{
			CFixture	f(dir);
			f.doc.SetChannelSave(1, false);
			HS_CHECK(f.rec.Take({ DOC_TABLE }));
			HS_CHECK(!f.doc.GetData().GetChannel(1).IsSave());
			f.doc.SetChannelSave(1, false);
			HS_CHECK(f.rec.Take({ DOC_TABLE }));
			f.doc.SetChannelAffix(1, "pre", "post");
			HS_CHECK(f.rec.Take({ DOC_EDIT }));
			HS_CHECK(f.doc.GetData().GetChannel(1).GetPreString() == "pre");
			HS_CHECK(f.doc.GetData().GetChannel(1).GetPostString() == "post");
			f.doc.SetChannelSave(4, false);
			f.doc.SetChannelAffix(-1, "a", "b");
			HS_CHECK(f.rec.Take({}));
			HS_CHECK(!f.doc.IsModified());
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestDelete
	// [機能]	DeleteRange を確かめる
	// [引数]	dir	: 一時ファイルを作るフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestDelete(const fs::path& dir)
	{
		CFixture	f(dir);
		for (const int nPos : { 5, 10, 15, 19, 20, 50 })
		{
			f.doc.GetLines().Add(nPos);
		}
		f.doc.SetRange(80, 99);
		f.doc.SetActiveGraph(GRAPH_UPPER);
		f.doc.ClipData(50, 0, 1);
		f.rec.Clear();

		// 全点の削除、範囲外、中止は何も変えない---------------------------------------------------
		CStop				stop;
		const SRevisions	rev(f.doc);
		HS_CHECK(f.doc.DeleteRange(0, 99, nullptr) == EHsEditResult::AllRemoved);
		HS_CHECK(f.doc.DeleteRange(0, 100, nullptr) == EHsEditResult::OutOfRange);
		HS_CHECK(f.doc.DeleteRange(10, 10, nullptr) == EHsEditResult::OutOfRange);
		HS_CHECK(f.doc.DeleteRange(10, 19, &stop) == EHsEditResult::Canceled);
		HS_CHECK(f.rec.Take({}));
		HS_CHECK(f.doc.GetData().GetSteps() == 100);
		HS_CHECK(!f.doc.IsModified());
		HS_CHECK(Lines(f.doc) == "5,10,15,19,20,50");
		HS_CHECK(rev.Added(f.doc, 0, 0, 0));

		// 削除-------------------------------------------------------------------------------------
		HS_CHECK(f.doc.DeleteRange(10, 19, nullptr) == EHsEditResult::Ok);
		HS_CHECK(f.rec.Take({ DOC_MODIFIED, DOC_VALUES, DOC_LINES }));		// まとめるときは、ここを直す
		HS_CHECK(f.doc.GetData().GetSteps() == 90);
		HS_CHECK(f.doc.IsModified());
		HS_CHECK(Lines(f.doc) == "5,10,40");
		HS_CHECK(rev.Added(f.doc, 1, 1, 1));
		// ％のX軸は、値(80/99)から範囲を求め直すので 70 ではなく 71 になる
		HS_CHECK(IsRange(f.doc, GRAPH_SINGLE, 71, 89));
		HS_CHECK(IsRange(f.doc, GRAPH_UPPER, 0, 89));
		HS_CHECK(IsClip(f.doc, 50, 90, 1));
		HS_CHECK(IsSavePos(f.doc, 0, 90));
		HS_CHECK(f.doc.DeleteRange(0, 59, nullptr) == EHsEditResult::Ok);
		HS_CHECK(f.rec.Take({ DOC_VALUES, DOC_LINES }));					// まとめるときは、ここを直す
		HS_CHECK(Lines(f.doc) == "");
		HS_CHECK(IsClip(f.doc, 30, 30, 1));

		// データ番号のX軸は、番号を保って末尾に寄せる---------------------------------------------
		CFixture	g(dir);
		SetAxisX(g.doc, HS_TIME_MODE_DATANUM, 80.0, 99.0);
		g.rec.Clear();
		HS_CHECK(g.doc.DeleteRange(10, 19, nullptr) == EHsEditResult::Ok);
		HS_CHECK(IsRange(g.doc, GRAPH_SINGLE, 70, 89));
		HS_CHECK(g.doc.GetCfg()[HS_CHART_X].m_dFrom == 70.0 && g.doc.GetCfg()[HS_CHART_X].m_dTo == 89.0);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestInsertChannels
	// [機能]	番号で覚えている設定が、挿入の後も同じチャンネルを指すことを確かめる
	// [引数]	dir	: 一時ファイルを作るフォルダー
	// [戻値]	なし
	// [備考]	欠測データ除去と自動追加のチャンネルは画面が持つので、ここでは調べない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestInsertChannels(const fs::path& dir)
	{
		CFixture		f(dir);
		CHsDispLimit	limit;
		limit.m_bEnable	= true;
		limit.m_strTag	= "C";
		f.doc.SetDispLimit(limit);
		f.doc.Anal().filter.nChannel	= 2;
		f.doc.Anal().histX.nChannel		= 0;
		f.doc.Anal().histY.nChannel		= 3;
		f.doc.Anal().formula.SetStep(3);
		CHsStatSegmentArray	aSegment;
		aSegment.Add(HsStatSegment{ 0, 10 });
		HS_CHECK(f.doc.RunStat(aSegment, nullptr) == EHsAnalResult::Ok);
		f.doc.GetLines().Add(30);
		f.rec.Clear();

		// 失敗と中止は何も変えない-----------------------------------------------------------------
		CStop	stop;
		HS_CHECK(f.doc.InsertChannels(0, HS_TMD_TYPE_U16, 0, nullptr) == EHsEditResult::BadArgument);
		HS_CHECK(f.doc.InsertChannels(0, HS_TMD_TYPE_U16, 2, &stop) == EHsEditResult::Canceled);
		HS_CHECK(f.rec.Take({}));
		HS_CHECK(!f.doc.IsModified());
		HS_CHECK(f.doc.GetData().GetChannels() == 4);
		HS_CHECK(f.doc.GetCfg()[2].m_nChannel == 1);

		// 0番の後に2本挿入する---------------------------------------------------------------------
		const SRevisions	rev(f.doc);
		HS_CHECK(f.doc.InsertChannels(0, HS_TMD_TYPE_U16, 2, nullptr) == EHsEditResult::Ok);
		HS_CHECK(f.rec.Take({ DOC_MODIFIED, DOC_VALUES }));		// まとめるときは、ここを直す
		HS_CHECK(rev.Added(f.doc, 1, 1, 1));
		HS_CHECK(f.doc.GetData().GetChannels() == 6);
		HS_CHECK(f.doc.GetData().GetChannel(1).GetTagName() == "Add1");
		for (int g = 0; g < GRAPH_COUNT; ++g)
		{
			const CHsLineChartCfgArray&	cfg	= f.doc.GetCfg(g);
			HS_CHECK(cfg[HS_CHART_X].m_nChannel == HS_TIME_MODE_PERCENT);
			HS_CHECK(cfg[1].m_nChannel == 0);
			for (int i = 2; i <= HS_CHART_SERIES; ++i)		// 対応するチャンネルのない系列もずれる
			{
				HS_CHECK(cfg[i].m_nChannel == i - 1 + 2);
			}
		}
		HS_CHECK(f.doc.Anal().filter.nChannel == 4);
		HS_CHECK(f.doc.Anal().histX.nChannel == 0);
		HS_CHECK(f.doc.Anal().histY.nChannel == 5);
		HS_CHECK(f.doc.Anal().stat.FindColumn(0) == 0);
		HS_CHECK(f.doc.Anal().stat.FindColumn(1) == -1);
		HS_CHECK(f.doc.Anal().stat.FindColumn(3) == 1);
		HS_CHECK(f.doc.Anal().stat.FindColumn(5) == 3);
		HS_CHECK(f.doc.GetDispLimit().FindChannel(f.doc.GetData()) == 4);
		HS_CHECK(Lines(f.doc) == "30");

		// 末尾への追加は、番号を変えない-----------------------------------------------------------
		HS_CHECK(f.doc.InsertChannels(100, HS_TMD_TYPE_U16, 1, nullptr) == EHsEditResult::Ok);
		HS_CHECK(f.rec.Take({ DOC_VALUES }));
		HS_CHECK(f.doc.GetCfg()[7].m_nChannel == 8);
		HS_CHECK(f.doc.Anal().histY.nChannel == 5);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestAppend
	// [機能]	AppendBlank、Append、Marge、RemoveNoData を確かめる
	// [引数]	dir	: 一時ファイルを作るフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestAppend(const fs::path& dir)
	{
		CStop	stop;
		// 空のデータの追加-------------------------------------------------------------------------
		{
			CFixture	f(dir);
			f.doc.GetLines().Add(30);
			f.doc.SetRange(10, 20);
			f.doc.ClipData(5, 10, 1);
			f.rec.Clear();
			HS_CHECK(f.doc.AppendBlank(0, nullptr) == EHsEditResult::NothingToDo);
			HS_CHECK(f.doc.AppendBlank(-1, nullptr) == EHsEditResult::BadArgument);
			HS_CHECK(f.doc.AppendBlank(10, &stop) == EHsEditResult::Canceled);
			HS_CHECK(f.rec.Take({}));
			HS_CHECK(f.doc.GetData().GetSteps() == 100);
			HS_CHECK(!f.doc.IsModified());

			HS_CHECK(f.doc.AppendBlank(10, nullptr) == EHsEditResult::Ok);
			HS_CHECK(f.rec.Take({ DOC_MODIFIED, DOC_VALUES }));		// まとめるときは、ここを直す
			HS_CHECK(f.doc.GetData().GetSteps() == 110);
			HS_CHECK(Lines(f.doc) == "30");
			// ％のX軸は値を保つので、番号が変わる
			HS_CHECK(IsRange(f.doc, GRAPH_SINGLE, 11, 22));
			HS_CHECK(IsRange(f.doc, GRAPH_UPPER, 0, 109));
			HS_CHECK(IsClip(f.doc, 5, 15, 1));
			HS_CHECK(IsSavePos(f.doc, 0, 110));
		}
		// データの追加-----------------------------------------------------------------------------
		{
			CFixture	f(dir);
			CHsDataMF	other;
			MakeFile(other, dir, "other.tmd", { "A" }, 10);
			f.doc.SaveRange().SetDataRange(f.doc.GetData(), 10, 50);
			HS_CHECK(f.doc.Append(other, 0, nullptr) == EHsEditResult::Incompatible);
			HS_CHECK(f.doc.Append(f.source, -1, nullptr) == EHsEditResult::BadArgument);
			HS_CHECK(f.doc.Append(f.source, 0, &stop) == EHsEditResult::Canceled);
			HS_CHECK(f.rec.Take({}));
			HS_CHECK(f.doc.GetData().GetSteps() == 100);
			HS_CHECK(!f.doc.IsModified());

			HS_CHECK(f.doc.Append(f.source, 5, nullptr) == EHsEditResult::Ok);
			HS_CHECK(f.rec.Take({ DOC_MODIFIED, DOC_VALUES }));		// まとめるときは、ここを直す
			HS_CHECK(f.doc.GetData().GetSteps() == 205);
			HS_CHECK(IsRange(f.doc, GRAPH_SINGLE, 0, 204));
			HS_CHECK(IsSavePos(f.doc, 10, 50));		// 指定した保存範囲は保つ
		}
		// 知らせをまとめる追加---------------------------------------------------------------------
		{
			CFixture			f(dir);
			const SRevisions	rev(f.doc);
			HS_CHECK(f.doc.Append(f.source, 0, nullptr, false) == EHsEditResult::Ok);
			HS_CHECK(f.doc.Append(f.source, 0, nullptr, false) == EHsEditResult::Ok);
			HS_CHECK(f.rec.Take({}));
			HS_CHECK(!f.doc.IsModified());
			HS_CHECK(IsRange(f.doc, GRAPH_SINGLE, 0, 99));
			HS_CHECK(rev.Added(f.doc, 0, 0, 0));
			HS_CHECK(IsSavePos(f.doc, 0, 300));
			f.doc.NotifyEdited();
			HS_CHECK(f.rec.Take({ DOC_MODIFIED, DOC_VALUES }));		// まとめるときは、ここを直す
			HS_CHECK(IsRange(f.doc, GRAPH_SINGLE, 0, 299));
			HS_CHECK(rev.Added(f.doc, 1, 1, 1));
		}
		// マージ-----------------------------------------------------------------------------------
		{
			CFixture	f(dir);
			CHsDataMF	add;
			MakeFile(add, dir, "add.tmd", { "A", "E" }, 20);
			f.doc.GetLines().Add(30);
			f.doc.SetRange(10, 20);
			f.rec.Clear();
			const HsMargeResult	none	= f.doc.Marge(f.source, 0, 0, nullptr);
			HS_CHECK(none.eResult == EHsEditResult::NothingToDo && none.nAdded == 0);
			HS_CHECK(f.doc.Marge(add, 100, 0, nullptr).eResult == EHsEditResult::OutOfRange);
			HS_CHECK(f.doc.Marge(add, 0, 0, &stop).eResult == EHsEditResult::Canceled);
			HS_CHECK(f.rec.Take({}));
			HS_CHECK(f.doc.GetData().GetChannels() == 4);
			HS_CHECK(!f.doc.IsModified());

			const HsMargeResult	result	= f.doc.Marge(add, 0, 0, nullptr);
			HS_CHECK(result.eResult == EHsEditResult::Ok && result.nAdded == 1 && result.nSameTag == 1);
			HS_CHECK(f.rec.Take({ DOC_MODIFIED, DOC_VALUES }));		// まとめるときは、ここを直す
			HS_CHECK(f.doc.GetData().GetChannels() == 5);
			HS_CHECK(f.doc.GetData().GetSteps() == 100);
			HS_CHECK(IsRange(f.doc, GRAPH_SINGLE, 10, 20));
			HS_CHECK(Lines(f.doc) == "30");
		}
		// 欠測データ除去---------------------------------------------------------------------------
		{
			CFixture	f(dir);
			for (const int nPos : { 5, 20, 50 })
			{
				f.doc.GetLines().Add(nPos);
			}
			HS_CHECK(f.doc.RemoveNoData(0, -1.0, nullptr) == EHsEditResult::Ok);	// 除く行がない
			HS_CHECK(f.doc.RemoveNoData(0, 1000.0, nullptr) == EHsEditResult::AllRemoved);
			HS_CHECK(f.doc.RemoveNoData(4, 0.0, nullptr) == EHsEditResult::BadArgument);
			HS_CHECK(f.doc.RemoveNoData(0, 9.5, &stop) == EHsEditResult::Canceled);
			HS_CHECK(f.rec.Take({}));
			HS_CHECK(f.doc.GetData().GetSteps() == 100);
			HS_CHECK(!f.doc.IsModified());
			HS_CHECK(Lines(f.doc) == "5,20,50");

			HS_CHECK(f.doc.RemoveNoData(0, 9.5, nullptr) == EHsEditResult::Ok);
			HS_CHECK(f.rec.Take({ DOC_MODIFIED, DOC_VALUES, DOC_LINES }));		// まとめるときは、ここを直す
			HS_CHECK(f.doc.GetData().GetSteps() == 90);
			HS_CHECK(Lines(f.doc) == "10,40");
			HS_CHECK(IsRange(f.doc, GRAPH_SINGLE, 0, 89));
			HS_CHECK(IsSavePos(f.doc, 0, 90));
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestAnalysis
	// [機能]	解析の操作の状態の変化と知らせを確かめる。計算した値は別の試験で調べる
	// [引数]	dir	: 一時ファイルを作るフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestAnalysis(const fs::path& dir)
	{
		CStop				stop;
		CFixture			f(dir);
		CAnalysisState&		anal	= f.doc.Anal();
		const SRevisions	rev(f.doc);
		CHsStatSegmentArray	aSegment;
		aSegment.Add(HsStatSegment{ 0, 10 });
		aSegment.Add(HsStatSegment{ 20, 10 });

		// 統計-------------------------------------------------------------------------------------
		anal.bIntegCalculated = true;
		HS_CHECK(f.doc.RunStat(aSegment, nullptr) == EHsAnalResult::Ok);
		HS_CHECK(f.rec.Take({ DOC_STAT }));
		HS_CHECK(anal.stat.GetSegmentCount() == 2);
		HS_CHECK(f.doc.IsClipStat());
		HS_CHECK(!anal.bIntegCalculated);
		// 中止では前の結果が残る。知らせはないが、積算は無効になる
		anal.bIntegCalculated = true;
		HS_CHECK(f.doc.RunStat(aSegment, &stop) == EHsAnalResult::Canceled);
		HS_CHECK(f.rec.Take({}));
		HS_CHECK(anal.stat.GetSegmentCount() == 2);
		HS_CHECK(f.doc.IsClipStat());
		HS_CHECK(!anal.bIntegCalculated);
		// 区間なしは結果を消す。統計の区間を並べる指定は残る
		anal.bIntegCalculated = true;
		HS_CHECK(f.doc.RunStat(CHsStatSegmentArray(), nullptr) == EHsAnalResult::NoData);
		HS_CHECK(f.rec.Take({ DOC_STAT }));
		HS_CHECK(anal.stat.IsEmpty());
		HS_CHECK(f.doc.IsClipStat());
		HS_CHECK(!anal.bIntegCalculated);
		f.doc.ClipData(0, 0, 1);
		HS_CHECK(!f.doc.IsClipStat());
		f.rec.Clear();

		// 積算-------------------------------------------------------------------------------------
		CHsString	strError;
		HS_CHECK(f.doc.RunIntegrate(nullptr, strError) == EHsAnalResult::NoData);
		CHsIntegralData	item;
		item.m_strName	= "item";
		item.m_strTag	= "A";
		item.m_fMulVal	= 1.0f;
		anal.idc.Add(item);
		anal.idc.m_straStep.Add("total");
		anal.idc.m_naType.Add(0);
		anal.idc.m_rngInfo.m_daDelay[0]		= 2.0;
		anal.idc.m_rngInfo.m_daRange[0]		= 10.0;
		anal.idc.m_rngInfo.m_nDispTrendStep	= 5;
		HS_CHECK(f.doc.RunIntegrate(nullptr, strError) == EHsAnalResult::NoData);	// 読み取り線がない
		f.doc.GetLines().Add(10);
		f.doc.GetLines().Add(95);
		HS_CHECK(f.doc.RunIntegrate(nullptr, strError) == EHsAnalResult::OutOfRange);
		HS_CHECK(!strError.IsEmpty());
		f.doc.GetLines().RemoveAt(1);
		f.doc.GetLines().Add(30);
		HS_CHECK(f.doc.RunIntegrate(&stop, strError) == EHsAnalResult::Canceled);
		HS_CHECK(f.rec.Take({}));
		HS_CHECK(!anal.bIntegCalculated && anal.integ.IsEmpty() && anal.stat.IsEmpty());
		HS_CHECK(IsClip(f.doc, 0, 100, 1));

		HS_CHECK(f.doc.RunIntegrate(nullptr, strError) == EHsAnalResult::Ok);
		HS_CHECK(f.rec.Take({ DOC_TABLE, DOC_STAT | DOC_INTEG }));	// まとめるときは、ここを直す
		HS_CHECK(anal.bIntegCalculated);
		HS_CHECK(anal.integ.GetPositionCount() == 2);
		HS_CHECK(anal.stat.GetSegmentCount() == anal.integ.GetStat().GetSegmentCount());
		HS_CHECK(!anal.stat.IsEmpty());
		HS_CHECK(anal.nAvgOffset == 2 && anal.nAvgRange == 10 && anal.nAvgStep == 1);
		HS_CHECK(IsClip(f.doc, 32, 42, 5));
		HS_CHECK(!f.doc.IsClipStat());
		HS_CHECK(!f.doc.IsModified());

		// 2次元頻度--------------------------------------------------------------------------------
		HS_CHECK(f.doc.RunHist(0, 100, nullptr) == EHsAnalResult::BadArgument);	// 軸が未指定
		HS_CHECK(f.rec.Take({}));
		anal.histX.nChannel	= 0;
		anal.histX.nBins	= 2;
		anal.histY.nChannel	= 1;
		HS_CHECK(f.doc.RunHist(0, 100, &stop) == EHsAnalResult::Canceled);
		HS_CHECK(f.rec.Take({}));
		HS_CHECK(anal.hist.IsEmpty());
		HS_CHECK(f.doc.RunHist(0, 100, nullptr) == EHsAnalResult::Ok);
		HS_CHECK(f.rec.Take({ DOC_HIST }));
		HS_CHECK(anal.hist.GetColumns() == 2);
		HS_CHECK(rev.Added(f.doc, 0, 0, 0));

		// 式がない演算-----------------------------------------------------------------------------
		HS_CHECK(f.doc.RunFormula(0, 100, nullptr) == EHsCalcResult::Ok);
		HS_CHECK(f.rec.Take({}));
		HS_CHECK(f.doc.GetData().GetChannels() == 4);

		// フィルター-------------------------------------------------------------------------------
		HsFilterParam	param;
		param.nChannel = 4;
		HS_CHECK(f.doc.ApplyFilter(param, "A_FLT", nullptr) == EHsAnalResult::BadArgument);
		param.nChannel = 0;
		HS_CHECK(f.doc.ApplyFilter(param, "A_FLT", &stop) == EHsAnalResult::Canceled);
		HS_CHECK(f.rec.Take({}));
		HS_CHECK(f.doc.GetData().GetChannels() == 4);
		HS_CHECK(f.doc.ApplyFilter(param, "A_FLT", nullptr) == EHsAnalResult::Ok);
		HS_CHECK(f.rec.Take({ DOC_VALUES }));
		HS_CHECK(f.doc.GetData().GetChannels() == 5);
		HS_CHECK(rev.Added(f.doc, 1, 1, 1));
		// チャンネルが増えても、変更フラグは立たない
		HS_CHECK(!f.doc.IsModified());
		// 同じタグは上書きする
		HS_CHECK(f.doc.ApplyFilter(param, "A_FLT", nullptr) == EHsAnalResult::Ok);
		HS_CHECK(f.doc.GetData().GetChannels() == 5);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestSettings
	// [機能]	保存の後の状態と、各設定の操作の状態と知らせを確かめる
	// [引数]	dir	: 一時ファイルを作るフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestSettings(const fs::path& dir)
	{
		// 保存の後と、変更フラグ-------------------------------------------------------------------
		{
			CFixture	f(dir);
			f.doc.SetModified(false);
			HS_CHECK(f.rec.Take({}));
			f.doc.SetModified(true);
			HS_CHECK(f.rec.Take({ DOC_MODIFIED }));
			f.doc.SetModified(true);
			HS_CHECK(f.rec.Take({}));

			const CHsString		strTextPath	= f.doc.GetTextPath();
			const uint64_t		nSerial		= f.doc.GetDataSerial();
			const std::string	strSaved	= Utf8(dir / "saved.tmd");
			f.doc.OnSaved(strSaved.c_str(), HS_TMD_COMPRESS_NONE, EHsTmdMagic::Mk2);
			HS_CHECK(f.rec.Take({ DOC_MODIFIED, DOC_EDIT }));		// まとめるときは、ここを直す
			HS_CHECK(!f.doc.IsModified());
			HS_CHECK(f.doc.GetPath() == strSaved.c_str());
			HS_CHECK(f.doc.GetData().GetFileName() == strSaved.c_str());
			HS_CHECK(f.doc.GetData().GetMagicType() == EHsTmdMagic::Mk2);
			HS_CHECK(f.doc.GetData().GetCompressType() == HS_TMD_COMPRESS_NONE);
			HS_CHECK(f.doc.GetTextPath() == strTextPath);		// テキスト保存の出力先は変えない
			HS_CHECK(f.doc.GetDataSerial() == nSerial);
			f.doc.OnSaved(strSaved.c_str(), HS_TMD_COMPRESS_NONE, EHsTmdMagic::Mk2);
			HS_CHECK(f.rec.Take({ DOC_EDIT }));
		}
		// 知らせと面の番号-------------------------------------------------------------------------
		{
			CFixture			f(dir);
			const SRevisions	rev(f.doc);
			f.doc.SetDelayEnabled(true);		// 同じ値でも知らせる
			HS_CHECK(f.rec.Take({ DOC_GRAPH | DOC_LINES | DOC_TABLE }));
			HS_CHECK(rev.Added(f.doc, 1, 1, 1));
			f.doc.SetDelayEnabled(false);
			HS_CHECK(!f.doc.IsDelayEnabled());
			f.rec.Clear();

			const SRevisions	rev2(f.doc);
			f.doc.SetLockScale(true);
			HS_CHECK(f.rec.Take({}));
			HS_CHECK(rev2.Added(f.doc, 0, 0, 0));
			for (int g = 0; g < GRAPH_COUNT; ++g)
			{
				HS_CHECK(f.doc.GetCfg(g).m_bLockScale);
			}

			CHsStringArray	aTags;
			aTags.Add("B");
			f.doc.SetDispTags(aTags);
			HS_CHECK(f.rec.Take({ DOC_TABLE }));
			HS_CHECK(f.doc.GetDispTags().GetSize() == 1 && f.doc.GetDispTags()[0] == "B");
			HS_CHECK(rev2.Added(f.doc, 0, 0, 0));

			CHsDispLimit	limit;
			limit.m_bEnable		= true;
			limit.m_dThreshold	= 5.0;
			f.doc.SetDispLimit(limit);
			HS_CHECK(f.rec.Take({ DOC_GRAPH }));
			HS_CHECK(f.doc.GetDispLimit().m_dThreshold == 5.0);
			HS_CHECK(rev2.Added(f.doc, 1, 1, 1));

			f.doc.NotifyLines();
			HS_CHECK(f.rec.Take({ DOC_LINES }));
			// 知らせ先がなくても動く
			f.doc.SetListener(nullptr);
			f.doc.SetModified(true);
			HS_CHECK(f.rec.Take({}));
		}
		// ApplyCfg---------------------------------------------------------------------------------
		{
			CFixture				f(dir);
			const SRevisions		rev(f.doc);
			CHsLineChartCfgArray	cfg	= f.doc.GetCfg();
			cfg[1].m_dwColor = 0x123456;
			f.doc.ApplyCfg(cfg);		// X軸が同じなら範囲は変えない
			HS_CHECK(f.rec.Take({ DOC_GRAPH }));
			HS_CHECK(rev.Added(f.doc, 1, 0, 0));
			HS_CHECK(f.doc.GetCfg()[1].m_dwColor == 0x123456);
			HS_CHECK(f.doc.GetCfg(GRAPH_UPPER)[1].m_dwColor != 0x123456);
			for (int g = 0; g < GRAPH_COUNT; ++g)
			{
				HS_CHECK(f.doc.GetCfg(g).m_bLockScale);
			}
			SetAxisX(f.doc, HS_TIME_MODE_DATANUM, 10.0, 20.0);
			HS_CHECK(f.rec.Take({ DOC_GRAPH, DOC_GRAPH }));		// まとめるときは、ここを直す
			HS_CHECK(rev.Added(f.doc, 3, 0, 0));
			HS_CHECK(IsRange(f.doc, GRAPH_SINGLE, 10, 20));
			HS_CHECK(IsRange(f.doc, GRAPH_UPPER, 0, 99));
			HS_CHECK(f.doc.CanRestore());
			HS_CHECK(!f.doc.IsModified());

			CMuFTDRDoc	empty;
			CRecorder	rec;
			empty.SetListener(&rec);
			empty.ApplyCfg(cfg);
			HS_CHECK(rec.Take({ DOC_GRAPH }));
		}
		// AutoScale--------------------------------------------------------------------------------
		{
			bool	abSelect[HS_CHART_SERIES]	= {};
			CFixture			f(dir);
			const SRevisions	rev(f.doc);
			f.doc.AutoScale(abSelect);
			HS_CHECK(f.rec.Take({}));
			abSelect[0] = true;
			f.doc.AutoScale(abSelect);
			HS_CHECK(f.rec.Take({ DOC_GRAPH }));
			HS_CHECK(rev.Added(f.doc, 1, 0, 0));
			const double	dTo	= f.doc.GetCfg()[1].m_dTo;
			HS_CHECK(dTo >= 99.0 && dTo < 200.0);
			HS_CHECK(f.doc.GetCfg()[2].m_dTo == 70000.0);
			HS_CHECK(f.doc.GetCfg(GRAPH_UPPER)[1].m_dTo == 70000.0);
			HS_CHECK(!f.doc.GetCfg().m_bLockScale);
			f.doc.AutoScale(abSelect);		// 値が変わらなくても知らせる
			HS_CHECK(f.rec.Take({ DOC_GRAPH }));
			HS_CHECK(f.doc.GetCfg()[1].m_dTo == dTo);

			CMuFTDRDoc	empty;
			CRecorder	rec;
			empty.SetListener(&rec);
			empty.AutoScale(abSelect);
			HS_CHECK(rec.Take({}));
		}
		// 部分トレンド-----------------------------------------------------------------------------
		{
			CFixture			f(dir);
			const SRevisions	rev(f.doc);
			f.doc.ClipData(-5, 0, 0);
			HS_CHECK(f.rec.Take({ DOC_TABLE }));
			HS_CHECK(IsClip(f.doc, 0, 100, 1));
			f.doc.ClipData(90, 50, 3);
			HS_CHECK(IsClip(f.doc, 90, 100, 3));
			f.doc.ClipData(200, 5, 1);
			HS_CHECK(IsClip(f.doc, 100, 100, 1));
			f.rec.Clear();
			f.doc.SetClipStep(8);
			HS_CHECK(f.doc.GetClipStep() == 8);
			f.doc.SetClipStep(0);
			HS_CHECK(f.doc.GetClipStep() == 1);
			HS_CHECK(f.rec.Take({}));
			HS_CHECK(rev.Added(f.doc, 0, 0, 0));

			CMuFTDRDoc	empty;
			CRecorder	rec;
			empty.SetListener(&rec);
			empty.ClipData(0, 10, 5);
			HS_CHECK(rec.Take({}));
			HS_CHECK(IsClip(empty, 0, 0, 1));
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestSave
	// [機能]	SaveTmd と SetCompressType を確かめる
	// [引数]	dir	: 一時ファイルを作るフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestSave(const fs::path& dir)
	{
		// 保存して読み直すと、同じ内容。文書は変えない---------------------------------------------
		{
			CFixture			f(dir);
			const std::string	strSaved	= Utf8(dir / "saved.tmd");
			HsTmdSaveOption		option;
			HS_CHECK(f.doc.SaveTmd(strSaved.c_str(), option, nullptr) == EHsSaveResult::Ok);
			HS_CHECK(f.rec.Take({}));
			HS_CHECK(!f.doc.IsModified());
			HS_CHECK(f.doc.GetPath() == f.strPath.c_str());

			CMuFTDRDoc	saved;
			HS_CHECK(saved.Load(strSaved.c_str(), nullptr, "") == EHsImportResult::Ok);
			const CHsDataMF&	data	= saved.GetData();
			HS_CHECK(data.GetChannels() == 4 && data.GetSteps() == 100 && data.GetRate() == f.source.GetRate());
			bool	bSame	= data.GetChannels() == f.source.GetChannels() && data.GetSteps() == f.source.GetSteps();
			for (int ch = 0; bSame && ch < data.GetChannels(); ++ch)
			{
				bSame = data.GetChannel(ch).GetTagName() == f.source.GetChannel(ch).GetTagName();
				for (int64_t i = 0; bSame && i < data.GetSteps(); ++i)
				{
					bSame = data.GetData(ch, i, false) == f.source.GetData(ch, i, false);
				}
			}
			HS_CHECK(bSame);
		}
		// 開けないパスでは失敗し、文書は変わらない-------------------------------------------------
		{
			CFixture			f(dir);
			const SRevisions	rev(f.doc);
			const std::string	strBad	= Utf8(dir / "none" / "saved.tmd");
			HsTmdSaveOption		option;
			HS_CHECK(f.doc.SaveTmd(strBad.c_str(), option, nullptr) == EHsSaveResult::OpenError);
			HS_CHECK(f.rec.Take({}));
			HS_CHECK(!f.doc.IsModified());
			HS_CHECK(f.doc.GetPath() == f.strPath.c_str());
			HS_CHECK(f.doc.GetData().GetChannels() == 4 && f.doc.GetData().GetSteps() == 100);
			HS_CHECK(rev.Added(f.doc, 0, 0, 0));
			HS_CHECK(!fs::exists(dir / "none"));
		}
		// 圧縮の方式の記録は、知らせず、変更にしない-----------------------------------------------
		{
			CFixture	f(dir);
			HS_CHECK(f.doc.GetData().GetCompressType() == HS_TMD_COMPRESS_NONE);
			f.doc.SetCompressType(HS_TMD_COMPRESS_NIFSQ8);
			HS_CHECK(f.doc.GetData().GetCompressType() == HS_TMD_COMPRESS_NIFSQ8);
			HS_CHECK(f.rec.Take({}));
			HS_CHECK(!f.doc.IsModified());
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Run
	// [機能]	空の一時フォルダーを作って、試験を1つ実行する
	// [引数]	dir		: 親のフォルダー
	//			pszName	: 作るフォルダーの名前
	//			pfnTest	: 試験
	// [戻値]	なし
	// [備考]	試験の間でファイル名が衝突しないようにする
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Run(const fs::path& dir, const char* pszName, void (*pfnTest)(const fs::path&))
	{
		fs::create_directories(dir / pszName);
		pfnTest(dir / pszName);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	main
// [機能]	文書クラスの試験を実行する
// [引数]	なし
// [戻値]	0:全部成功、1:失敗がある
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int main()
{
	const fs::path	dir	= fs::temp_directory_path() / HsTestTempName(u8"hs_doc_test_");
	Run(dir, "load", TestLoadClear);
	Run(dir, "range", TestRange);
	Run(dir, "fileinfo", TestFileInfo);
	Run(dir, "chinfo", TestChannelInfo);
	Run(dir, "delete", TestDelete);
	Run(dir, "insert", TestInsertChannels);
	Run(dir, "append", TestAppend);
	Run(dir, "anal", TestAnalysis);
	Run(dir, "settings", TestSettings);
	Run(dir, "save", TestSave);
	std::error_code	ec;
	fs::remove_all(dir, ec);
	std::printf("%d checks, %d failed\n", g_nHsTestCount, g_nHsTestFail);
	return g_nHsTestFail == 0 ? 0 : 1;
}
