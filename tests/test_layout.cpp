//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	test_layout.cpp
//	目的		:	距離順の配置の試験。計算(HsLayoutByDistance)と、読込での自動の配置(CMuFTDRDoc)
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

#include "core/HsDistanceLayout.h"
#include "doc/MuFTDRDoc.h"
#include "lib/HsMeas/HsSaveTmd.h"
#include "HsTest.h"
#include "HsTestStation.h"

namespace
{
	namespace fs = std::filesystem;

	const double	NONE	= std::nan("");		// 値なし

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Shown
	// [機能]	表示する線のチャンネルの TAG を、線の順に空白で区切って返す
	// [引数]	data	: データ
	//			cfg		: 表示設定
	// [戻値]	TAG の並び
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string Shown(const CHsDataMF& data, const CHsLineChartCfgArray& cfg)
	{
		std::string	str;
		for (int i = 1; i <= HS_CHART_SERIES; ++i)
		{
			if (cfg[i].m_bDisp && cfg[i].m_nChannel >= 0 && cfg[i].m_nChannel < data.GetChannels())
			{
				str += (str.empty() ? "" : " ") + std::string(data.GetChannel(cfg[i].m_nChannel).GetTagName().GetData());
			}
		}
		return str;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SamePlace
	// [機能]	全部の線の表示の有無、チャンネル、位置、高さ、軸の範囲が同じかを調べる
	// [引数]	a, b	: 表示設定
	// [戻値]	true:同じ
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool SamePlace(const CHsLineChartCfgArray& a, const CHsLineChartCfgArray& b)
	{
		for (int i = 1; i <= HS_CHART_SERIES; ++i)
		{
			if (a[i].m_bDisp != b[i].m_bDisp || a[i].m_nChannel != b[i].m_nChannel || a[i].m_nDispST != b[i].m_nDispST
				|| a[i].m_nDispRNG != b[i].m_nDispRNG || a[i].m_dFrom != b[i].m_dFrom || a[i].m_dTo != b[i].m_dTo
				|| a[i].m_strTag != b[i].m_strTag)
			{
				return false;
			}
		}
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestOrder
	// [機能]	並びの順、観測点ごとの選び方、位置と高さ、変えない項目を確かめる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestOrder(const fs::path& dir)
	{
		CHsDataMF	data;
		HS_CHECK(HsTestStationData(data, dir, {
			{ "JP.FAR.00.BHZ",	300.0 },
			{ "JP.FAR.00.BHN",	300.0 },
			{ "JP.NEAR.10.BHZ",	20.0 },
			{ "JP.NEAR.00.BHZ",	20.0 },
			{ "JP.MID.--.BHZ",	100.0 },
			{ "JP.MID.00.HHZ",	100.0 },
			{ "JP.TIEB.00.BHZ",	200.0 },
			{ "JP.TIEA.00.BHZ",	200.0 },
			{ "JP.NONE.00.BHZ",	NONE },
		}));
		CHsLineChartCfgArray	cfg;
		cfg[HS_CHART_X].m_dTo	= 12.5;
		cfg[1].m_dwColor		= 0x123456;
		cfg[2].m_nLineWidth		= 7;
		HS_CHECK(HsLayoutByDistance(data, cfg, nullptr, EHsLayoutTarget::CompZ, 20) == 5);
		// 位置コードは空と -- が一番若い。同じ距離は TAG の順
		HS_CHECK(Shown(data, cfg) == "JP.NEAR.00.BHZ JP.MID.--.BHZ JP.TIEA.00.BHZ JP.TIEB.00.BHZ JP.FAR.00.BHZ");
		// 位置は上端から数えるので、近いものほど小さい
		HS_CHECK(cfg[1].m_nDispST == 0 && cfg[1].m_nDispRNG == 20 && cfg[5].m_nDispST == 80 && cfg[5].m_nDispRNG == 20);
		HS_CHECK(cfg[1].m_strTag == "JP.NEAR.00.BHZ" && !cfg[6].m_bDisp && !cfg[60].m_bDisp);
		HS_CHECK(cfg[HS_CHART_X].m_dTo == 12.5 && cfg[1].m_dwColor == 0x123456 && cfg[2].m_nLineWidth == 7);
		CHsLineChartCfg	want;
		want.SetChannelRange(data.GetChannel(3));
		HS_CHECK(cfg[1].m_dFrom == want.m_dFrom && cfg[1].m_dTo == want.m_dTo && cfg[1].m_dTick == want.m_dTick);
		// 本数の上限。下限より小さい指定は 1本
		HS_CHECK(HsLayoutByDistance(data, cfg, nullptr, EHsLayoutTarget::CompZ, 3) == 3);
		HS_CHECK(cfg[1].m_nDispST == 0 && cfg[1].m_nDispRNG == 33 && cfg[2].m_nDispST == 33 && cfg[2].m_nDispRNG == 33
			&& cfg[3].m_nDispST == 66 && cfg[3].m_nDispRNG == 34 && !cfg[4].m_bDisp);
		HS_CHECK(HsLayoutByDistance(data, cfg, nullptr, EHsLayoutTarget::CompZ, 0) == 1);
		HS_CHECK(cfg[1].m_nDispST == 0 && cfg[1].m_nDispRNG == 100);
		// 対象がなければ変えない
		const CHsLineChartCfgArray	before	= cfg;
		HS_CHECK(HsLayoutByDistance(data, cfg, nullptr, EHsLayoutTarget::CompE, 20) == 0 && SamePlace(before, cfg));
		HS_CHECK(HsLayoutByDistance(data, cfg, nullptr, EHsLayoutTarget::CompN, 20) == 1
			&& Shown(data, cfg) == "JP.FAR.00.BHN");
		// 緯度、経度がないので、震源を指定すると並べられない
		const HsEpicenter	epicenter	= { 36.0, 140.0 };
		HS_CHECK(HsLayoutByDistance(data, cfg, &epicenter, EHsLayoutTarget::CompZ, 20) == 0);
		HS_CHECK(HsHasStationPosition(data));
		// 読込の後の TAG は、区切りが _ になる。位置コードが空のものと、計算したチャンネルもある
		CHsDataMF	real;
		HS_CHECK(HsTestStationData(real, dir, {
			{ "IU_MAJO_10_BHZ",		90.0,	36.1 },
			{ "IU_MAJO_00_BHZ",		90.0,	36.2 },
			{ "IU_MAJO_00_BH_INT",	90.0,	36.2 },
			{ "IU_MAJO_10_BH_INT",	90.0,	36.1 },
			{ "JP_JTM__BHZ",		30.0,	37.0 },
		}));
		HS_CHECK(HsLayoutByDistance(real, cfg, nullptr, EHsLayoutTarget::CompZ, 20) == 2);
		HS_CHECK(Shown(real, cfg) == "JP_JTM__BHZ IU_MAJO_00_BHZ");
		HS_CHECK(HsLayoutByDistance(real, cfg, nullptr, EHsLayoutTarget::Intensity, 20) == 1);
		HS_CHECK(Shown(real, cfg) == "IU_MAJO_00_BH_INT");
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestMany
	// [機能]	本数が多いとき、位置と高さがすき間も重なりもなく全体を分けることを確かめる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestMany(const fs::path& dir)
	{
		std::vector<std::string>	astrTag;
		for (int i = 0; i < 70; ++i)
		{
			astrTag.push_back("JP.S" + std::to_string(100 + i) + ".00.BHZ");
		}
		std::vector<HsTestStation>	aStation;
		for (int i = 0; i < 70; ++i)
		{
			aStation.push_back({ astrTag[static_cast<size_t>(i)].c_str(), 1000.0 - i });
		}
		CHsDataMF	data;
		HS_CHECK(HsTestStationData(data, dir, aStation));
		bool	bOk	= true;
		for (int n = 1; n <= HS_LAYOUT_LINES_MAX; ++n)
		{
			CHsLineChartCfgArray	cfg;
			bOk = bOk && HsLayoutByDistance(data, cfg, nullptr, EHsLayoutTarget::CompZ, n) == n;
			int	nTop	= 0;		// 次の線の位置
			for (int i = 1; i <= n; ++i)
			{
				bOk = bOk && cfg[i].m_nDispRNG >= 1 && cfg[i].m_nDispST == nTop && cfg[i].m_nChannel == 70 - i;
				nTop += cfg[i].m_nDispRNG;
			}
			bOk = bOk && nTop == 100;
		}
		HS_CHECK(bOk);
		CHsLineChartCfgArray	cfg;
		HS_CHECK(HsLayoutByDistance(data, cfg, nullptr, EHsLayoutTarget::CompZ, 999) == HS_LAYOUT_LINES_MAX);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestTarget
	// [機能]	対象の種類と、震源を指定した距離、TAG が NSLC でないときの観測点の区別を確かめる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestTarget(const fs::path& dir)
	{
		CHsDataMF	data;
		HS_CHECK(HsTestStationData(data, dir, {
			{ "JP.A.00.BHZ",		10.0,	36.1 },
			{ "JP.A.00.BHZ_ACC",	10.0,	36.1 },
			{ "JP.A.00.BHZ_DSP",	10.0,	36.1 },
			{ "JP.A.00.BHN_ACC",	10.0,	36.1 },
			{ "JP.A.00.BH_VACC",	10.0,	36.1 },
			{ "JP.A.00.BH_INT",		10.0,	36.1 },
			{ "JP.B.00.HNZ",		50.0,	39.0 },
			{ "JP.B.00.HN_VACC",	50.0,	39.0 },
			{ "JP.B.00.HN_INT",		50.0,	39.0 },
			{ "P1Z",				NONE,	37.0 },
			{ "P2Z",				NONE,	37.0 },
		}));
		CHsLineChartCfgArray	cfg;
		const auto	Lay	= [&data, &cfg](EHsLayoutTarget eTarget, const HsEpicenter* p = nullptr)
		{
			return HsLayoutByDistance(data, cfg, p, eTarget, 20) > 0 ? Shown(data, cfg) : std::string();
		};
		// 単位が m/s2 でない HNZ は、加速度には入れない
		HS_CHECK(Lay(EHsLayoutTarget::Acc) == "JP.A.00.BHZ_ACC");
		HS_CHECK(Lay(EHsLayoutTarget::Disp) == "JP.A.00.BHZ_DSP");
		HS_CHECK(Lay(EHsLayoutTarget::VectorAcc) == "JP.A.00.BH_VACC JP.B.00.HN_VACC");
		HS_CHECK(Lay(EHsLayoutTarget::Intensity) == "JP.A.00.BH_INT JP.B.00.HN_INT");
		HS_CHECK(data.SetChannelText(6, EHsChannelText::Unit, "m/s2"));
		HS_CHECK(Lay(EHsLayoutTarget::Acc) == "JP.A.00.BHZ_ACC JP.B.00.HNZ");
		// 震源を指定すると lat、lon から求める。NSLC でない TAG は、同じ緯度と経度で1つの観測点
		const HsEpicenter	north	= { 40.0, 140.0 };
		HS_CHECK(Lay(EHsLayoutTarget::CompZ) == "JP.A.00.BHZ JP.B.00.HNZ");
		HS_CHECK(Lay(EHsLayoutTarget::CompZ, &north) == "JP.B.00.HNZ P1Z JP.A.00.BHZ");
		const HsEpicenter	bad	= { 91.0, 140.0 };
		HS_CHECK(Lay(EHsLayoutTarget::CompZ, &bad).empty());
		// 情報のないデータ
		CHsDataMF	plain;
		HS_CHECK(HsTestStationData(plain, dir, { { "A", NONE }, { "B", NONE } }));
		HS_CHECK(!HsHasStationPosition(plain) && Lay(EHsLayoutTarget::CompZ).size() > 0);
		HS_CHECK(HsLayoutByDistance(plain, cfg, nullptr, EHsLayoutTarget::CompZ, 20) == 0);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestRate
	// [機能]	同じ観測点では、周波数の高いチャンネルを使うことを確かめる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestRate(const fs::path& dir)
	{
		CHsDataMF	base;
		HS_CHECK(HsTestStationData(base, dir, { { "A", NONE } }));
		const char* const			apszTag[2]	= { "JP.A.00.BHZ", "JP.A.10.HHZ" };
		CHsScaleDataArray			aCh;
		CHsIntArray					anGroup;
		CHsArray<HsDataGroupInput>	aGroup;
		HS_CHECK(aGroup.SetSize(2));
		for (int g = 0; g < 2; ++g)
		{
			CHsScaleData	channel(HsTestInfo(apszTag[g]), false);
			channel.GetExt().SetReal("dist_km", 5.0);
			aCh.Add(channel);
			anGroup.Add(g);
			aGroup[g].dSmpRate	= g == 0 ? 20.0 : 100.0;
			aGroup[g].nRows		= g == 0 ? 20 : 100;
			HS_CHECK(aGroup[g].abData.SetSize(aGroup[g].nRows * 2));
			std::memset(aGroup[g].abData.GetData(), 0, static_cast<size_t>(aGroup[g].abData.GetSize()));
		}
		CHsDataMF	data;
		HS_CHECK(data.AssignGroups(base.GetFileHeader(), aCh, anGroup, aGroup, 100) == EHsLoadResult::Ok);
		CHsLineChartCfgArray	cfg;
		HS_CHECK(HsLayoutByDistance(data, cfg, nullptr, EHsLayoutTarget::CompZ, 20) == 1);
		HS_CHECK(Shown(data, cfg) == "JP.A.10.HHZ");
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Save
	// [機能]	合成データを、拡張情報を保てる TMD(MK3)にする
	// [引数]	dir			: 作業用のフォルダー
	//			pszName		: ファイル名
	//			aStation	: チャンネルの指定
	// [戻値]	ファイル名(UTF-8)。失敗は空
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string Save(const fs::path& dir, const char* pszName, const std::vector<HsTestStation>& aStation)
	{
		CHsDataMF	data;
		if (!HsTestStationData(data, dir, aStation))
		{
			return std::string();
		}
		const std::u8string	str	= (dir / pszName).u8string();
		const std::string	strPath(str.begin(), str.end());
		HsTmdSaveOption		option;
		option.eMagic		= EHsTmdMagic::Mk3;
		option.nCompress	= HS_TMD_COMPRESS_BLOSC2;
		return HsSaveTmd(data, strPath.c_str(), option) == EHsSaveResult::Ok ? strPath : std::string();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestDoc
	// [機能]	読込での自動の配置と、配置を保つ条件を確かめる
	// [引数]	dir	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestDoc(const fs::path& dir)
	{
		const std::string	strEq		= Save(dir, "eq.tmd",
			{ { "JP.C.00.BHZ", 300.0 }, { "JP.A.00.BHZ", 100.0 }, { "JP.B.00.BHZ", 200.0 } });
		const std::string	strEq2		= Save(dir, "eq2.tmd",
			{ { "JP.A.00.BHZ", 500.0 }, { "JP.D.00.BHZ", 50.0 } });
		const std::string	strOne		= Save(dir, "one.tmd", { { "JP.A.00.BHZ", 100.0 }, { "JP.A.00.BHN", 100.0 } });
		const std::string	strPlain	= Save(dir, "plain.tmd", { { "P", NONE }, { "Q", NONE } });
		HS_CHECK(!strEq.empty() && !strEq2.empty() && !strOne.empty() && !strPlain.empty());
		const auto	Load	= [](CMuFTDRDoc& doc, const std::string& strPath)
		{
			return doc.Load(strPath.c_str(), nullptr, "") == EHsImportResult::Ok;
		};

		// 自動で並べない文書は、比較の基準=========================================================
		CMuFTDRDoc			off;
		HsDistanceOption	option;
		option.bAuto = false;
		off.SetDistanceOption(option);
		HS_CHECK(Load(off, strPlain));
		const CHsLineChartCfgArray	plain	= off.GetCfg();
		HS_CHECK(Load(off, strEq) && Shown(off.GetData(), off.GetCfg()) == "JP.C.00.BHZ JP.A.00.BHZ JP.B.00.BHZ");

		// 自動の配置は、全部の面に。開き直しても同じ===============================================
		CMuFTDRDoc	doc;
		HS_CHECK(Load(doc, strEq));
		for (int g = 0; g < GRAPH_COL1; ++g)		// 横分割の列は、自動で並べない
		{
			HS_CHECK(Shown(doc.GetData(), doc.GetCfg(g)) == "JP.A.00.BHZ JP.B.00.BHZ JP.C.00.BHZ");
			HS_CHECK(doc.GetCfg(g)[1].m_nDispST == 0 && doc.GetCfg(g)[3].m_nDispST == 66 && !doc.GetCfg(g).m_bLockScale);
		}
		const CHsLineChartCfgArray	arranged	= doc.GetCfg();
		HS_CHECK(Load(doc, strEq) && SamePlace(doc.GetCfg(), arranged));
		// 同じ観測点を含む別の地震は、並べ直す
		HS_CHECK(Load(doc, strEq2) && Shown(doc.GetData(), doc.GetCfg()) == "JP.D.00.BHZ JP.A.00.BHZ");
		// 距離の情報のないデータは、何も開いていないときと同じ
		doc.Clear();
		HS_CHECK(Load(doc, strPlain) && SamePlace(doc.GetCfg(), plain));
		// 観測点が1つなら並べない
		HS_CHECK(Load(doc, strOne) && Shown(doc.GetData(), doc.GetCfg()) == "JP.A.00.BHZ JP.A.00.BHN");

		// 利用者が変えた配置は保つ=================================================================
		HS_CHECK(Load(doc, strEq));
		CHsLineChartCfgArray	user	= doc.GetCfg();
		user[1].m_nDispST	= 0;
		user[1].m_nDispRNG	= 100;
		user[2].m_bDisp		= false;
		doc.ApplyCfg(user);
		HS_CHECK(Load(doc, strEq) && SamePlace(doc.GetCfg(), user));
		// 軸の固定をやめても、TAG が一致するので保つ(軸の範囲はチャンネルに合わせる)
		doc.SetLockScale(false);
		HS_CHECK(Load(doc, strEq) && doc.GetCfg()[1].m_nDispRNG == 100 && !doc.GetCfg()[2].m_bDisp);
		// 操作していない面は、並べたまま
		HS_CHECK(Shown(doc.GetData(), doc.GetCfg(GRAPH_UPPER)) == "JP.A.00.BHZ JP.B.00.BHZ JP.C.00.BHZ");
		// TAG が1つも一致しないファイルは、並べ直す
		const std::string	strNew	= Save(dir, "new.tmd", { { "JP.F.00.BHZ", 9.0 }, { "JP.E.00.BHZ", 1.0 } });
		HS_CHECK(Load(doc, strNew) && Shown(doc.GetData(), doc.GetCfg()) == "JP.E.00.BHZ JP.F.00.BHZ");

		// 軸の固定があれば並べない=================================================================
		CMuFTDRDoc	lock;
		lock.SetLockScale(true);
		HS_CHECK(Load(lock, strEq) && Shown(lock.GetData(), lock.GetCfg()) == "JP.C.00.BHZ JP.A.00.BHZ JP.B.00.BHZ");
		// 自動で並べた後に固定すれば、その配置を保つ
		CMuFTDRDoc	hold;
		HS_CHECK(Load(hold, strEq));
		hold.SetLockScale(true);
		HS_CHECK(Load(hold, strEq) && SamePlace(hold.GetCfg(), arranged));
		hold.SetLockScale(false);
		HS_CHECK(Load(hold, strPlain) && hold.GetCfg()[1].m_nDispRNG == 33);

		// 対象と本数=================================================================================
		CMuFTDRDoc	two;
		option.bAuto		= true;
		option.nMaxLines	= 2;
		two.SetDistanceOption(option);
		HS_CHECK(Load(two, strEq) && Shown(two.GetData(), two.GetCfg()) == "JP.A.00.BHZ JP.B.00.BHZ");
		option.nMaxLines = 1;		// 1本でも、観測点が2つ以上あれば並べる
		two.SetDistanceOption(option);
		HS_CHECK(Load(two, strEq) && Shown(two.GetData(), two.GetCfg()) == "JP.A.00.BHZ");
		option.eTarget = EHsLayoutTarget::Intensity;		// 対象がなければ並べない
		two.SetDistanceOption(option);
		HS_CHECK(Load(two, strEq) && Shown(two.GetData(), two.GetCfg()) == "JP.C.00.BHZ JP.A.00.BHZ JP.B.00.BHZ");

		// チャンネルを挿入しても、並べる前の設定の番号がずれる=====================================
		CMuFTDRDoc	insert;
		HS_CHECK(Load(insert, strEq));
		HS_CHECK(insert.InsertChannels(-1, HS_TMD_TYPE_U16, 1, nullptr) == EHsEditResult::Ok);
		HS_CHECK(Shown(insert.GetData(), insert.GetCfg()) == "JP.A.00.BHZ JP.B.00.BHZ JP.C.00.BHZ");
		HS_CHECK(Load(insert, strPlain) && insert.GetCfg()[1].m_nChannel == 1);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	main
// [機能]	距離順の配置の試験を実行する
// [引数]	なし
// [戻値]	0:全部成功、1:失敗がある
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int main()
{
	const fs::path	dir	= fs::temp_directory_path() / HsTestTempName(u8"hs_layout_test_");
	fs::create_directories(dir);
	TestOrder(dir);
	TestMany(dir);
	TestTarget(dir);
	TestRate(dir);
	TestDoc(dir);
	std::error_code	ec;
	fs::remove_all(dir, ec);
	std::printf("%d checks, %d failed\n", g_nHsTestCount, g_nHsTestFail);
	return g_nHsTestFail == 0 ? 0 : 1;
}
