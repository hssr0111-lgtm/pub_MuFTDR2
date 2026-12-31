//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	test_extinfo.cpp
//	目的		:	チャンネルの拡張情報の符号化、TMD とイメージの読み書き、データの加工での引き継ぎを確かめる
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "core/HsBatch.h"
#include "import/HsTmdImage.h"
#include "lib/HsMeas/HsDataEdit.h"
#include "lib/HsMeas/HsFilter.h"
#include "lib/HsMeas/HsSaveTmd.h"
#include "lib/base/HsCrc32.h"
#include "plugin/HsPluginCommon.h"
#include "HsTest.h"
#include "HsTestTmd.h"

namespace
{
	namespace fs = std::filesystem;

	// 0.3.8 が TestFile の拡張情報のないデータから作る、ヘッダーとチャンネル(4,864byte)の CRC-32
	constexpr uint32_t	CRC_038	= 0xDB65AB1E;

	// パスを UTF-8 の文字列にする
	std::string ToUtf8(const fs::path& path)
	{
		const std::u8string	str	= path.u8string();
		return std::string(str.begin(), str.end());
	}

	// ファイルの内容を読む
	std::string Bytes(const fs::path& path)
	{
		std::ifstream	file(path, std::ios::binary);
		return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MakeExt
	// [機能]	全部の型を持つ拡張情報を作る
	// [引数]	pszSite	: site の値
	// [戻値]	拡張情報
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	CHsExtInfo MakeExt(const char* pszSite)
	{
		CHsExtInfo	ext;
		HS_CHECK(ext.SetReal("lat", 35.681236) && ext.SetReal("lon", 139.767125) && ext.SetInt("count", -1234567890123LL)
			&& ext.SetText("site", pszSite) && ext.SetText("empty", ""));
		return ext;
	}

	// チャンネルの site の値。なければ空
	std::string Site(const CHsDataMF& data, int nCh)
	{
		CHsString	str;
		data.GetChannel(nCh).GetExt().GetText("site", str);
		return str.GetData();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestInfo
	// [機能]	名前の決まり、設定と取得、置換えと削除
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestInfo()
	{
		CHsExtInfo	ext	= MakeExt("東京");
		HS_CHECK(ext.GetCount() == 5 && !ext.IsEmpty());
		// 名前の決まり-----------------------------------------------------------------------------
		for (const char* psz : { "", "a-b", "a b", "温度", "abcdefghijklmnopqrstuvwxyz012345" })
		{
			HS_CHECK(!ext.SetReal(psz, 1.0) && !ext.SetInt(psz, 1) && !ext.SetText(psz, "x"));
		}
		HS_CHECK(!ext.SetReal(nullptr, 1.0) && ext.GetCount() == 5);
		HS_CHECK(CHsExtInfo::IsValidName("abcdefghijklmnopqrstuvwxyz01234") && CHsExtInfo::IsValidName("_9"));
		// 型と大文字小文字-------------------------------------------------------------------------
		double		d	= 0.0;
		int64_t		n	= 0;
		CHsString	str;
		HS_CHECK(ext.GetReal("LAT", d) && d == 35.681236 && ext.GetReal("count", d) && d == -1234567890123.0);
		HS_CHECK(ext.GetInt("Count", n) && n == -1234567890123LL && !ext.GetInt("lat", n));
		HS_CHECK(ext.GetText("site", str) && str == "東京" && !ext.GetReal("site", d) && !ext.GetText("lat", str));
		HS_CHECK(ext.GetType(0) == HS_EXT_TYPE_REAL && ext.GetType(2) == HS_EXT_TYPE_INT && ext.GetType(3) == HS_EXT_TYPE_TEXT);
		HS_CHECK(ext.GetType(-1) == -1 && ext.GetType(5) == -1 && ext.GetName(5).IsEmpty());
		// 置換えは位置を保つ。削除-----------------------------------------------------------------
		HS_CHECK(ext.SetInt("Lat", 3) && ext.GetCount() == 5 && ext.GetName(0) == "Lat" && ext.GetType(0) == HS_EXT_TYPE_INT);
		HS_CHECK(ext.Remove("LAT") && !ext.Remove("lat") && ext.GetCount() == 4 && ext.Find("lon") == 0);
		HS_CHECK(ext.SetText("long", std::string(HS_EXT_TEXT_MAX, 'a').c_str()));
		HS_CHECK(!ext.SetText("long2", std::string(HS_EXT_TEXT_MAX + 1, 'a').c_str()) && ext.Find("long2") < 0);
		ext.RemoveAll();
		HS_CHECK(ext.IsEmpty() && ext == CHsExtInfo());
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestEncode
	// [機能]	符号化の往復、知らない型の保持、上限
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestEncode()
	{
		const CHsExtInfo	ext	= MakeExt("site A");
		CHsByteArray		ab;
		CHsExtInfo			back;
		HS_CHECK(ext.Encode(ab) && back.Decode(ab.GetData(), ab.GetSize()) && back == ext);
		// 後ろに余りがあってもよい
		ab.SetSize(ab.GetSize() + 100);
		HS_CHECK(back.Decode(ab.GetData(), ab.GetSize()) && back == ext);
		// 空の領域は大きさ 4
		HS_CHECK(CHsExtInfo().Encode(ab) && ab.GetSize() == 4 && ab[0] == 4 && back.Decode(ab.GetData(), 4) && back.IsEmpty());
		// バイト列の形-----------------------------------------------------------------------------
		CHsExtInfo	one;
		HS_CHECK(one.SetText("ab", "xyz") && one.Encode(ab));
		const uint8_t	abWant[]	= { 13, 0, 0, 0, 3, 2, 3, 0, 'a', 'b', 'x', 'y', 'z' };
		HS_CHECK(ab.GetSize() == 13 && std::memcmp(ab.GetData(), abWant, 13) == 0);
		// 知らない型は、そのまま書き戻す。写しても同じ---------------------------------------------
		const uint8_t	abUnknown[]	= { 20, 0, 0, 0, 200, 1, 3, 0, 'u', 9, 0, 7, 1, 1, 2, 0, 't', 'o', 'k', 0 };
		HS_CHECK(!back.Decode(abUnknown, 19));		// 大きさの欄より短い
		HS_CHECK(back.GetCount() == 1);
		const uint8_t	abTwo[]	= { 19, 0, 0, 0, 200, 1, 3, 0, 'u', 9, 0, 7, 3, 1, 2, 0, 't', 'o', 'k' };
		HS_CHECK(back.Decode(abTwo, sizeof(abTwo)) && back.GetCount() == 2 && back.GetType(0) == 200);
		HS_CHECK(back.Encode(ab) && ab.GetSize() == sizeof(abTwo) && std::memcmp(ab.GetData(), abTwo, sizeof(abTwo)) == 0);
		CHsExtInfo	copy;
		HS_CHECK(copy.CopyItem(back, 0) && !copy.CopyItem(back, 2) && !copy.CopyItem(back, -1));
		HS_CHECK(copy.GetCount() == 1 && copy.GetType(0) == 200 && copy.GetName(0) == "u");
		double	d	= 0.0;
		HS_CHECK(!copy.GetReal("u", d));
		// 上限に入らない項目から後ろは捨てる
		HS_CHECK(ext.Encode(ab, 4 + 15) && back.Decode(ab.GetData(), ab.GetSize()) && back.GetCount() == 1);
		HS_CHECK(!ext.Encode(ab, 3));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestBroken
	// [機能]	壊れた領域。読めた所までを使い、指定の大きさより後ろは読まない
	// [引数]	なし
	// [戻値]	なし
	// [備考]	読み過ぎは、ちょうどの大きさで確保した領域で確かめる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestBroken()
	{
		const CHsExtInfo	ext	= MakeExt("abc");
		CHsByteArray		ab;
		HS_CHECK(ext.Encode(ab));
		const int64_t	nSize	= ab.GetSize();
		CHsExtInfo		back;
		// 切れた長さ-------------------------------------------------------------------------------
		for (int64_t n = 0; n < nSize; ++n)
		{
			const std::vector<uint8_t>	cut(ab.GetData(), ab.GetData() + n);
			HS_CHECK(!back.Decode(cut.data(), n) && back.GetCount() < ext.GetCount());
			for (int i = 0; i < back.GetCount(); ++i)
			{
				HS_CHECK(back.GetName(i) == ext.GetName(i));
			}
		}
		HS_CHECK(!back.Decode(nullptr, 100));
		// はみ出す大きさと長さ---------------------------------------------------------------------
		const auto	Broken	= [&](int64_t nAt, uint8_t ucValue)
		{
			std::vector<uint8_t>	bad(ab.GetData(), ab.GetData() + nSize);
			bad[static_cast<size_t>(nAt)] = ucValue;
			return !back.Decode(bad.data(), nSize);
		};
		HS_CHECK(Broken(3, 0xFF) && back == ext);		// 領域の大きさが過大。項目は全部読める
		HS_CHECK(Broken(0, 2) && back.IsEmpty());		// 領域の大きさが 4 未満
		HS_CHECK(Broken(5, 0) && back.IsEmpty());		// 名前の長さ 0
		HS_CHECK(Broken(5, 32) && back.IsEmpty());		// 名前が長すぎる
		HS_CHECK(Broken(6, 7) && back.IsEmpty());		// 実数の値の長さが 8 でない
		HS_CHECK(Broken(7, 0xFF) && back.IsEmpty());	// 値の長さがはみ出す
		HS_CHECK(Broken(8, '-') && back.IsEmpty());		// 名前の文字の誤り
		HS_CHECK(Broken(8, 0) && back.IsEmpty());
		// でたらめなバイト列-----------------------------------------------------------------------
		std::mt19937	rng(1);
		for (int i = 0; i < 20000; ++i)
		{
			const size_t			n	= rng() % 80;
			std::vector<uint8_t>	bad(n);
			for (uint8_t& uc : bad)
			{
				uc = static_cast<uint8_t>(i % 2 ? rng() : rng() % 5);
			}
			if (i % 2 == 0 && n >= 4)
			{
				bad[0] = static_cast<uint8_t>(n);
				bad[1] = bad[2] = bad[3] = 0;
			}
			back.Decode(bad.data(), static_cast<int64_t>(n));
			CHsByteArray	again;
			HS_CHECK(back.Encode(again) && again.GetSize() <= std::max<int64_t>(4, static_cast<int64_t>(n)));
		}
		// 正しい領域の1byteを変える
		for (int i = 0; i < 5000; ++i)
		{
			std::vector<uint8_t>	bad(ab.GetData(), ab.GetData() + nSize);
			bad[rng() % bad.size()] = static_cast<uint8_t>(rng());
			back.Decode(bad.data(), nSize);
			HS_CHECK(back.GetCount() <= ext.GetCount() + 1);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MakeData
	// [機能]	3チャンネル、100点の U16 のデータを作る。拡張情報はない
	// [引数]	data	: 出力先
		//			dir		: 作業のフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void MakeData(CHsDataMF& data, const fs::path& dir)
	{
		std::vector<uint16_t>	an(300);
		for (size_t i = 0; i < an.size(); ++i)
		{
			an[i] = static_cast<uint16_t>(i % 97 + 1);
		}
		HS_CHECK(HsTestLoadU16(data, dir, { HsTestInfo("A"), HsTestInfo("B"), HsTestInfo("C") }, an));
	}

	// BLOSC2 の TMD にして保存する
	bool Save(CHsDataMF& data, const fs::path& path)
	{
		HsTmdSaveOption	option;
		option.eMagic		= EHsTmdMagic::Mk3;
		option.nCompress	= HS_TMD_COMPRESS_BLOSC2;
		return HsSaveTmd(data, ToUtf8(path).c_str(), option) == EHsSaveResult::Ok;
	}

	// TMD_MK3 の wChannelSize
	int ChannelSize(const std::string& str)
	{
		HSS_TMD3_HEADER	header	= {};
		std::memcpy(&header, str.data(), std::min(sizeof(header), str.size()));
		return header.wChannelSize;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestFile
	// [機能]	TMD_MK3 の保存と読込、拡張情報がないときのバイト列、壊れた欄、上限
	// [引数]	dir	: 作業のフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestFile(const fs::path& dir)
	{
		CHsDataMF	data;
		MakeData(data, dir);
		// 拡張情報なし。ヘッダーとチャンネルは、0.3.8 が同じデータから作るものと同じ--------------
		const fs::path	plain	= dir / "plain.tmd";
		HS_CHECK(Save(data, plain));
		const std::string	strPlain	= Bytes(plain);
		const size_t		nLead		= sizeof(HSS_TMD3_HEADER) + 3 * sizeof(HSS_TMD3_CHANNEL);
		HS_CHECK(ChannelSize(strPlain) == 768 && strPlain.size() > nLead);
		const uint32_t	dwLead	= HsCrc32(strPlain.data(), static_cast<int64_t>(nLead));
		if (dwLead != CRC_038)
		{
			std::printf("lead CRC %08X\n", dwLead);
		}
		HS_CHECK(dwLead == CRC_038);
		// 拡張情報あり。1チャンネルは空のまま------------------------------------------------------
		HS_CHECK(data.SetChannelExt(0, MakeExt("A の場所")) && data.SetChannelExt(2, MakeExt("C")));
		HS_CHECK(!data.SetChannelExt(3, CHsExtInfo()) && !data.SetChannelExt(-1, CHsExtInfo()));
		const fs::path	path	= dir / "ext.tmd";
		HS_CHECK(Save(data, path));
		const std::string	str	= Bytes(path);
		CHsByteArray		abRegion;
		HS_CHECK(data.GetChannel(0).GetExt().Encode(abRegion));
		HS_CHECK(ChannelSize(str) == 768 + (abRegion.GetSize() + 15) / 16 * 16);
		CHsDataMF	back;
		HS_CHECK(back.Load(ToUtf8(path).c_str()) == EHsLoadResult::Ok);
		HS_CHECK(back.GetChannels() == 3 && back.GetData(2, 99) == data.GetData(2, 99));
		for (int i = 0; i < 3 && i < back.GetChannels(); ++i)
		{
			HS_CHECK(back.GetChannel(i).GetExt() == data.GetChannel(i).GetExt());
		}
		// 保存し直しても同じ。拡張情報を消せば、元のバイト列に戻る
		const fs::path	again	= dir / "again.tmd";
		HS_CHECK(Save(back, again) && Bytes(again) == str);
		for (int i = 0; i < 3; ++i)
		{
			back.SetChannelExt(i, CHsExtInfo());
		}
		HS_CHECK(Save(back, again) && Bytes(again) == strPlain);
		// 壊れた欄は、ファイルの誤りにしない-------------------------------------------------------
		std::string		bad		= str;
		const size_t	nChannel	= static_cast<size_t>(ChannelSize(str));
		bad[sizeof(HSS_TMD3_HEADER) + sizeof(HSS_TMD3_CHANNEL) + 3]			= '\x7F';		// 領域の大きさが過大
		bad[sizeof(HSS_TMD3_HEADER) + 2 * nChannel + sizeof(HSS_TMD3_CHANNEL) + 5]	= '\0';			// 名前の長さ 0
		std::memset(bad.data() + offsetof(HSS_TMD3_HEADER, dwCrc32), 0, 4);
		const uint32_t	dwCrc	= HsCrc32(bad.data(), static_cast<int64_t>(sizeof(HSS_TMD3_HEADER) + 3 * nChannel));
		std::memcpy(bad.data() + offsetof(HSS_TMD3_HEADER, dwCrc32), &dwCrc, 4);
		const fs::path	broken	= dir / "broken.tmd";
		std::ofstream(broken, std::ios::binary) << bad;
		HS_CHECK(back.Load(ToUtf8(broken).c_str()) == EHsLoadResult::Ok && back.GetData(2, 99) == data.GetData(2, 99));
		HS_CHECK(back.GetChannel(0).GetExt() == data.GetChannel(0).GetExt() && back.GetChannel(2).GetExt().IsEmpty());
		// ほかの形式には保存しない。メモリの内容は変えない-----------------------------------------
		HsTmdSaveOption	mk1;
		const fs::path	old	= dir / "old.tmd";
		HS_CHECK(HsSaveTmd(data, ToUtf8(old).c_str(), mk1) == EHsSaveResult::Ok && Site(data, 2) == "C");
		HS_CHECK(back.Load(ToUtf8(old).c_str()) == EHsLoadResult::Ok && back.GetChannel(0).GetExt().IsEmpty());
		// 欄に入らないチャンネルは、後ろの項目から捨てる-------------------------------------------
		CHsExtInfo		big;
		const std::string	strLong(HS_EXT_TEXT_MAX, 'x');
		for (int i = 0; i < 20; ++i)
		{
			HS_CHECK(big.SetText(("t" + std::to_string(i)).c_str(), strLong.c_str()));
		}
		HS_CHECK(data.SetChannelExt(1, big) && Save(data, path) && ChannelSize(Bytes(path)) == 768 + 61536);
		HS_CHECK(back.Load(ToUtf8(path).c_str()) == EHsLoadResult::Ok);
		HS_CHECK(back.GetChannel(1).GetExt().GetCount() == 15 && back.GetChannel(1).GetExt().GetName(14) == "t14");
		HS_CHECK(Site(back, 2) == "C");
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestCarry
	// [機能]	抽出、結合、追加、フィルターなどで拡張情報が付いていくこと
	// [引数]	dir	: 作業のフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestCarry(const fs::path& dir)
	{
		CHsDataMF	data;
		MakeData(data, dir);
		HS_CHECK(data.SetChannelExt(0, MakeExt("A")) && data.SetChannelExt(1, MakeExt("B")));
		// 抽出。設定の拡張情報ではなく、抽出元のもの-----------------------------------------------
		CHsScaleDataArray	aCh;
		for (const int i : { 1, 2, 0 })
		{
			CHsScaleData	scale	= data.GetChannel(i);
			scale.SetExt(MakeExt("古い"));
			aCh.Add(scale);
		}
		aCh[2].SetTagName("none");
		CHsDataMF		dst;
		CHsStringArray	aMissing;
		HS_CHECK(HsPickupData(data, aCh, dst, aMissing) == EHsPickupResult::Ok && dst.GetChannels() == 3);
		HS_CHECK(Site(dst, 0) == "B" && dst.GetChannel(1).GetExt().IsEmpty() && dst.GetChannel(2).GetExt().IsEmpty());
		// 追加(時間方向)、空き、削除、周波数の変更-------------------------------------------------
		const auto	Kept	= [](const CHsDataMF& d) { return Site(d, 0) == "A" && Site(d, 1) == "B";	};
		CHsDataMF	work	= data;
		HS_CHECK(CHsDataEdit::Append(work, data, 0) == EHsEditResult::Ok && Kept(work));
		HS_CHECK(CHsDataEdit::AppendBlank(work, 5) == EHsEditResult::Ok && Kept(work));
		HS_CHECK(CHsDataEdit::DeleteRange(work, 10, 20) == EHsEditResult::Ok && Kept(work));
		HS_CHECK(CHsDataEdit::RemoveNoData(work, 0, 50.0) == EHsEditResult::Ok && Kept(work));
		HS_CHECK(CHsDataEdit::ChangeFreq(work, 20.0f) == EHsEditResult::Ok && Kept(work));
		// チャンネルの挿入。新しいチャンネルは拡張情報なし
		HS_CHECK(CHsDataEdit::InsertChannels(work, -1, HS_TMD_TYPE_R32, 1) == EHsEditResult::Ok);
		HS_CHECK(work.GetChannel(0).GetExt().IsEmpty() && Site(work, 1) == "A" && Site(work, 2) == "B");
		// ファイルのマージ(チャンネルの追加)-------------------------------------------------------
		CHsDataMF	add	= data;
		add.SetChannelText(0, EHsChannelText::TagName, "D");
		add.SetChannelExt(0, MakeExt("D"));
		work = data;
		HS_CHECK(CHsDataEdit::Marge(work, add, 0, 0).eResult == EHsEditResult::Ok && work.GetChannels() == 4);
		HS_CHECK(Kept(work) && Site(work, 3) == "D");
		// フィルター(新しいチャンネル)-------------------------------------------------------------
		HsFilterParam	param;
		param.nChannel = 1;
		HS_CHECK(HsApplyFilter(work, param, "B_FLT") == EHsAnalResult::Ok && work.GetChannels() == 5);
		HS_CHECK(work.GetChannels() == 5 && Site(work, 4) == "B" && Kept(work));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MakeGroupImage
	// [機能]	周波数の違う2チャンネル(100Hz と 50Hz)のグループのイメージを作る
	// [引数]	image	: 出力先
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void MakeGroupImage(CHsTmdImage& image)
	{
		HSS_TMD_HEADER	header	= {};
		std::memcpy(header.szMagic, HS_TMD_MAGIC_MK1, sizeof(HS_TMD_MAGIC_MK1));
		header.nType		= HS_TMD_COMPRESS_GROUPS;
		header.fSmpRate		= 100.0f;
		header.cSmpRateType	= HS_TMD_TIME_SEC;
		header.dwStepSize	= 4;
		header.dwStepNum	= 100;
		HS_CHECK(image.Create(header, 2) && image.SetChannel(0, HsTestInfo("F")) && image.SetChannel(1, HsTestInfo("S")));
		CHsArray<HsTmdImageGroup>	aGroup;
		CHsByteArray				abWidth;
		CHsDWordArray				adwChannel;
		aGroup.SetSize(2);
		for (int g = 0; g < 2; ++g)
		{
			aGroup[g].dSmpRate		= g == 0 ? 100.0 : 50.0;
			aGroup[g].nRows			= g == 0 ? 100 : 50;
			aGroup[g].dwColumns		= 1;
			aGroup[g].dwStepSize	= 2;
			abWidth.Add(2);
			adwChannel.Add(static_cast<uint32_t>(g));
		}
		HS_CHECK(image.AddGroups(aGroup, abWidth, adwChannel) != nullptr);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ReadWithExt
	// [機能]	HsPluginRead の試験の読込み関数。拡張情報を持つグループのイメージを作る
	// [引数]	pszPath	: s で始まるなら、拡張情報を付けない
	// [戻値]	Ok
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	EHsImportResult ReadWithExt(const char* pszPath, CHsTmdImage& image, IHsProgress*, const char*)
	{
		MakeGroupImage(image);
		if (pszPath[0] != 's')
		{
			HS_CHECK(image.SetExt(1, MakeExt("slow")));
		}
		return EHsImportResult::Ok;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestImage
	// [機能]	イメージの拡張情報、プラグインの境界、グループのデータ
	// [引数]	dir	: 作業のフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestImage(const fs::path& dir)
	{
		CHsTmdImage		image;
		MakeGroupImage(image);
		CHsByteArray	abExt;
		HS_CHECK(!image.SetExt(2, CHsExtInfo()) && !image.SetExt(-1, CHsExtInfo()));
		HS_CHECK(image.MakeExtBlock(abExt) && abExt.IsEmpty());
		HS_CHECK(image.SetExt(0, CHsExtInfo()) && image.MakeExtBlock(abExt) && abExt.IsEmpty());
		// 後ろのチャンネルだけ。前は大きさ 4 の領域
		HS_CHECK(image.SetExt(1, MakeExt("slow")) && image.MakeExtBlock(abExt) && abExt.GetSize() > 8 && abExt[0] == 4);
		CHsDataMF	mf;
		HS_CHECK(mf.LoadImage(image.GetData(), image.GetSize(), "a", abExt.GetData(), abExt.GetSize()) == EHsLoadResult::Ok);
		HS_CHECK(mf.IsGrouped() && mf.GetChannel(0).GetExt().IsEmpty() && mf.GetChannel(1).GetExt() == MakeExt("slow"));
		// 拡張情報を渡さない
		CHsDataMF	none;
		HS_CHECK(none.LoadImage(image.GetData(), image.GetSize(), "a") == EHsLoadResult::Ok);
		HS_CHECK(none.GetChannel(1).GetExt().IsEmpty());
		// 切れた並びは、読めた所まで
		for (int64_t n = 0; n <= abExt.GetSize(); ++n)
		{
			const std::vector<uint8_t>	cut(abExt.GetData(), abExt.GetData() + n);
			HS_CHECK(mf.LoadImage(image.GetData(), image.GetSize(), "a", cut.data(), n) == EHsLoadResult::Ok);
		}
		HS_CHECK(mf.GetChannel(1).GetExt() == MakeExt("slow"));
		// グループのまま保存して読み直す。密にしても付いていく-------------------------------------
		const fs::path	path	= dir / "group.tmd";
		CHsDataMF		back;
		HS_CHECK(Save(mf, path) && back.Load(ToUtf8(path).c_str()) == EHsLoadResult::Ok && back.IsGrouped());
		HS_CHECK(Site(back, 1) == "slow");
		CHsDataMF	dense;
		HS_CHECK(dense.AssignExpanded(back, nullptr) == EHsLoadResult::Ok && Site(dense, 1) == "slow");
		// 周波数ごとの表のままの抽出
		CHsScaleDataArray	aCh;
		aCh.Add(mf.GetChannel(1));
		aCh.Add(mf.GetChannel(0));
		CHsDataMF		dst;
		CHsStringArray	aMissing;
		HS_CHECK(HsPickupData(mf, aCh, dst, aMissing) == EHsPickupResult::Ok && dst.IsGrouped() && Site(dst, 0) == "slow");
		// プラグインの境界-------------------------------------------------------------------------
		const HsImportHost	host	= {};
		for (const char* psz : { "ext", "s" })
		{
			HsImportImage	plugin	= {};
			HS_CHECK(HsPluginRead(ReadWithExt, psz, &host, &plugin) == HS_IMPORT_PLUGIN_OK);
			const bool	bExt	= psz[0] != 's';
			HS_CHECK(bExt ? plugin.pExt && plugin.nExt == abExt.GetSize()
				&& std::memcmp(plugin.pExt, abExt.GetData(), static_cast<size_t>(plugin.nExt)) == 0
				: !plugin.pExt && plugin.nExt == 0);
			HsPluginFree(&plugin);
			HS_CHECK(!plugin.pData && !plugin.pExt);
		}
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	main
// [機能]	拡張情報の試験を実行する
// [引数]	なし
// [戻値]	0:全部成功、1:失敗がある
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int main()
{
	const fs::path	dir	= fs::temp_directory_path() / HsTestTempName(u8"hs_extinfo_");
	std::error_code	ec;
	fs::remove_all(dir, ec);
	fs::create_directories(dir);
	TestInfo();
	TestEncode();
	TestBroken();
	TestFile(dir);
	TestCarry(dir);
	TestImage(dir);
	fs::remove_all(dir, ec);
	std::printf("%d checks, %d failures\n", g_nHsTestCount, g_nHsTestFail);
	return g_nHsTestFail ? 1 : 0;
}
