//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	test_mseed.cpp
//	目的		:	miniSEED の取込みを、試験の中で作ったファイルで確かめる。グループのイメージは、引き伸ばした値と
//					グループの行の両方を調べる。引数に数を指定すると、壊したファイルの試験の書換えの回数になる
//	作成		:	2026/12/28	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "import/HsImportCommon.h"
#include "lib/HsMeas/HsDataEdit.h"
#include "lib/HsMeas/HsDataMF.h"
#include "lib/HsMeas/HsSaveTmd.h"
#include "lib/base/HsCrc32.h"
#include "HsTest.h"
#include "HsTestMseed.h"

namespace
{
	namespace fs = std::filesystem;

	constexpr int64_t	BASE_US		= 1709164799000000LL;	// 2024/02/28 23:59:59 UTC(うるう日の前)
	constexpr double	MISS_INT	= -2147483648.0;		// 整数の欠測の値
	constexpr double	MISS_REAL	= -static_cast<double>(FLT_MAX);	// 実数の欠測の値

	fs::path	g_dir;			// 作業用のフォルダー
	std::string	g_strCfg;		// cfg を置くフォルダー(データとは別)
	bool		g_bSparse	= true;		// false:欠測の塊を省かずに読む(比べる相手)

	// この行数を超える疎なデータは、試験の中で引き伸ばさない(壊したファイルは、時間軸が何年にもなる)
	constexpr int64_t	FLAT_ROWS_MAX	= 20'000'000;

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ToUtf8
	// [機能]	パスを UTF-8 の文字列にする
	// [引数]	path	: パス
	// [戻値]	UTF-8 の文字列
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string ToUtf8(const fs::path& path)
	{
		const std::u8string	str	= path.u8string();
		return std::string(str.begin(), str.end());
	}

	// ファイルを書く
	template <class BYTES>
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Write
	// [機能]	ファイルを書く
	// [引数]	path	: パス
	//			data	: 内容
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Write(const fs::path& path, const BYTES& data)
	{
		std::ofstream(path, std::ios::binary | std::ios::trunc)
			.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SetCfg
	// [機能]	cfg のフォルダーの MSEED.cfg を書く
	// [引数]	str	: 内容。空ならファイルを消す
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void SetCfg(const std::string& str)
	{
		const fs::path	path	= g_dir / "cfg" / "MSEED.cfg";
		if (str.empty())
		{
			fs::remove(path);
		}
		else
		{
			Write(path, str);
		}
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	読み込んだ結果
	//-----------------------------------------------------------------------------------------------------------------
	struct Loaded
	{
		EHsImportResult						eResult	= EHsImportResult::Ok;
		HSS_TMD_HEADER						header	= {};
		std::vector<HSS_TMD_DATAINFO>		aCh;
		std::vector<std::vector<double>>	aCol;			// チャンネルごとの記録値
		std::vector<uint8_t>				abImage;		// イメージ全体
		int									nGroups	= 0;	// グループの数。1つの表なら 0

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	Loaded::Col
		// [機能]	データ名の一致するチャンネルの記録値を返す
		// [引数]	pszName	: データ名
		// [戻値]	記録値。なければ空
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		std::vector<double> Col(const char* pszName) const
		{
			for (size_t i = 0; i < aCh.size(); ++i)
			{
				if (std::strcmp(aCh[i].szDataName, pszName) == 0)
				{
					return aCol[i];
				}
			}
			return {};
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	Loaded::Comment
		// [機能]	ヘッダーのコメントを返す
		// [引数]	i	: 行(0～3)
		// [戻値]	コメント(UTF-8)
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		std::string Comment(int i) const
		{
			return CHsTmdImage::GetField(header.szzComment[i], sizeof(header.szzComment[i])).GetData();
		}
	};

	// 進捗の通知先。指定の回で中止する
	struct Progress : IHsProgress
	{
		int		nCount	= 0;
		int		nStop	= 0;

		bool OnProgress(int64_t, int64_t) override
		{
			return ++nCount != nStop;
		}
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Load
	// [機能]	内容をファイルにして読み、イメージを分解する
	// [引数]	file		: ファイルの内容
	//			nThreads	: 復号のスレッド数
	//			pProgress	: 進捗の通知先
	//			pszZone		: 開始日時を直す時間帯。nullptr は UTC のまま
	// [戻値]	読み込んだ結果
	// [備考]	グループのイメージは、本体と同じ読込みの後に引き伸ばして、値を取り出す
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	Loaded Load(const HsMseedBytes& file, int nThreads = 0, IHsProgress* pProgress = nullptr,
		const char* pszZone = nullptr)
	{
		const fs::path	path	= g_dir / u8"波形.mseed";
		Write(path, file);
		CHsTmdImage	image;
		Loaded		out;
		out.eResult = HsReadMSEEDThreads(ToUtf8(path).c_str(), image, pProgress, g_strCfg.c_str(), nThreads, pszZone,
			g_bSparse);
		if (out.eResult != EHsImportResult::Ok)
		{
			return out;
		}
		out.abImage.assign(image.GetData(), image.GetData() + image.GetSize());
		out.header = image.GetHeader();
		for (int64_t i = 0; i < image.GetChannels(); ++i)
		{
			out.aCh.push_back(image.GetChannel(i));
		}
		out.aCol.resize(out.aCh.size());
		const uint8_t*	p		= image.GetData() + sizeof(HSS_TMD_HEADER) + out.aCh.size() * sizeof(HSS_TMD_DATAINFO);
		const uint8_t*	pEnd	= image.GetData() + image.GetSize();
		CHsDataMF		grouped, flat;
		if (out.header.nType == HS_TMD_COMPRESS_GROUPS)
		{
			HS_CHECK(grouped.LoadImage(image.GetData(), image.GetSize(), "a") == EHsLoadResult::Ok);
			HS_CHECK(grouped.IsGrouped() && grouped.GetCompressType() == HS_TMD_COMPRESS_NONE);
			if (grouped.IsSparse() && grouped.GetAbsSteps() > FLAT_ROWS_MAX)
			{
				out.nGroups	= grouped.GetGroupCount();
				return out;
			}
			HS_CHECK(flat.AssignExpanded(grouped) == EHsLoadResult::Ok);
			if (flat.GetRawData() == nullptr)
			{
				return out;
			}
			out.nGroups	= grouped.GetGroupCount();
			p			= flat.GetRawData();
			pEnd		= p + flat.GetRawSize();
		}
		for (uint32_t s = 0; s < out.header.dwStepNum; ++s)
		{
			for (size_t c = 0; c < out.aCh.size(); ++c)
			{
				double	d	= 0.0;
				if (out.aCh[c].cDataType == HS_TMD_TYPE_S32)
				{
					int32_t	n	= 0;
					std::memcpy(&n, p, sizeof(n));
					d	= n;
					p	+= 4;
				}
				else if (out.aCh[c].cDataType == HS_TMD_TYPE_R32)
				{
					float	f	= 0.0f;
					std::memcpy(&f, p, sizeof(f));
					d	= f;
					p	+= 4;
				}
				else
				{
					std::memcpy(&d, p, sizeof(d));
					p	+= 8;
				}
				out.aCol[c].push_back(d);
			}
		}
		HS_CHECK(p == pEnd);
		return out;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Wave
	// [機能]	差分の幅が、Steim の全部の詰め方になる値の列を作る
	// [引数]	nCount	: 点数
	// [戻値]	値の列
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::vector<double> Wave(int nCount)
	{
		// 差分の大きさの限界(4, 5, 6, 8, 10, 15, 16, 30bit)を、まとまりごとに変える
		static constexpr int32_t	AMP[]	= { 7, 15, 31, 127, 511, 16383, 32767, 500000000 };
		std::vector<double>	adValue;
		uint32_t			nSeed	= 1;
		int64_t				n		= 0;
		for (int i = 0; i < nCount; ++i)
		{
			const int32_t	nAmp	= AMP[(i / 23) % 8];
			nSeed	= nSeed * 1103515245u + 12345u;
			// 値が 16bit 幅の差分で行き来するようにして、int32 に収める
			const int64_t	nDiff	= i % 3 == 0 ? nAmp : i % 3 == 1 ? -nAmp - 1 : static_cast<int64_t>(nSeed >> 8) % (nAmp + 1);
			n = std::max<int64_t>(-1000000000, std::min<int64_t>(1000000000, n + nDiff));
			adValue.push_back(static_cast<double>(n));
		}
		return adValue;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Ramp
	// [機能]	連番の値の列を作る
	// [引数]	nStart	: 最初の値
	//			nCount	: 点数
	// [戻値]	値の列
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::vector<double> Ramp(int nStart, int nCount)
	{
		std::vector<double>	adValue;
		for (int i = 0; i < nCount; ++i)
		{
			adValue.push_back(nStart + i);
		}
		return adValue;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestEncodings
	// [機能]	符号化、バイト順、レコード長の組合せで、値がそのまま読めることを確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestEncodings()
	{
		// Steim の詰め方を全部使うこと-------------------------------------------------------------
		const std::vector<double>	adWave	= Wave(3000);
		std::vector<int32_t>		anWave(adWave.begin(), adWave.end());
		for (const bool bSteim2 : { false, true })
		{
			HsMseedBytes	ab(64 * 400, 0);
			int				anUsed[8]	= {};
			HS_CHECK(HsMseedSteim(anWave.data(), 3000, ab.data(), 400, bSteim2, true, anUsed) == 3000);
			if (bSteim2)
			{
				HS_CHECK(anUsed[1] && anUsed[2] && anUsed[3] && anUsed[4] && anUsed[5] && anUsed[6] && anUsed[7]);
			}
			else
			{
				HS_CHECK(anUsed[1] && anUsed[2] && anUsed[4]);
			}
		}
		std::vector<double>	adShort, adFloat, adDouble;
		for (int i = 0; i < 3000; ++i)
		{
			adShort.push_back((i * 977) % 65536 - 32768);
			adFloat.push_back(static_cast<float>(std::sin(i * 0.1) * 1234.5));
			adDouble.push_back(std::cos(i * 0.07) * 1.0e100);
		}
		// チャンネルごとに、符号化と、ヘッダーとデータのバイト順と、レコード長を変える-------------
		struct Case { int nEnc; const std::vector<double>* pValue; int nType; };
		const Case	CASES[]	= { { 1, &adShort, HS_TMD_TYPE_S32 }, { 3, &adWave, HS_TMD_TYPE_S32 },
			{ 4, &adFloat, HS_TMD_TYPE_R32 }, { 5, &adDouble, HS_TMD_TYPE_R64 }, { 10, &adWave, HS_TMD_TYPE_S32 },
			{ 11, &adWave, HS_TMD_TYPE_S32 } };
		for (const int nOrder : { 0, 1, 2, 3 })
		{
			HsMseedBytes	file;
			int				nExp	= 7;
			for (const Case& item : CASES)
			{
				HsMseedSpec	spec;
				spec.nTimeUs	= BASE_US;
				spec.strCha		= "C" + std::to_string(item.nEnc);
				spec.nEncoding	= item.nEnc;
				spec.bBigHeader	= (nOrder & 1) == 0;
				spec.bBigData	= (nOrder & 2) == 0;
				// レコード長は 128～8192 が混在する
				for (size_t nPos = 0; nPos < item.pValue->size(); )
				{
					spec.nExp		= nExp;
					nExp			= nExp >= 13 ? 7 : nExp + 1;
					spec.nTimeUs	= BASE_US + static_cast<int64_t>(nPos) * 10000;
					int					nUsed	= 0;
					const HsMseedBytes	ab		= HsMseedRecord(spec, *item.pValue, nPos, nUsed);
					HS_CHECK(nUsed > 0);
					if (nUsed <= 0)
					{
						return;
					}
					file.insert(file.end(), ab.begin(), ab.end());
					nPos += static_cast<size_t>(nUsed);
				}
			}
			const Loaded	data	= Load(file);
			HS_CHECK(data.eResult == EHsImportResult::Ok && data.aCh.size() == 6 && data.header.dwStepNum == 3000);
			HS_CHECK(data.header.fSmpRate == 100.0f && data.header.cSmpRateType == HS_TMD_TIME_SEC);
			for (size_t i = 0; i < data.aCh.size(); ++i)
			{
				HS_CHECK(data.aCh[i].cDataType == CASES[i].nType && data.aCol[i] == *CASES[i].pValue);
				HS_CHECK(std::strcmp(data.aCh[i].szUnit, "count") == 0 && data.aCh[i].fSlope == 1.0f
					&& data.aCh[i].fOffset == 0.0f);
			}
		}
		// 整数と実数が混じるチャンネルは double----------------------------------------------------
		HsMseedBytes	file;
		HsMseedSpec		spec;
		spec.nTimeUs	= BASE_US;
		spec.nEncoding	= 3;
		HsMseedStream(file, spec, Ramp(0, 10));
		spec.nTimeUs	+= 100000;
		spec.nEncoding	= 4;
		HsMseedStream(file, spec, Ramp(10, 10));
		const Loaded	mixed	= Load(file);
		HS_CHECK(mixed.eResult == EHsImportResult::Ok && mixed.aCh.size() == 1
			&& mixed.aCh[0].cDataType == HS_TMD_TYPE_R64 && mixed.aCol[0] == Ramp(0, 20));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestNames
	// [機能]	チャンネルの名前、並び、表示範囲、ヘッダーを確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	うるう日と年またぎを含む
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestNames()
	{
		HsMseedBytes	file;
		HsMseedSpec		spec;
		spec.strNet		= "CI";
		spec.strSta		= "PASC";
		spec.strLoc		= "";
		spec.strCha		= "HHZ";
		spec.nTimeUs	= BASE_US + 123456;
		HsMseedStream(file, spec, Ramp(-5, 200));		// 2月28日 23:59:59 から29日にまたぐ
		spec.strNet		= "II";
		spec.strSta		= "AAK";
		spec.strLoc		= "00";
		spec.strCha		= "BH1";
		HsMseedStream(file, spec, Ramp(7, 200));
		const Loaded	data	= Load(file);
		// 開始はちょうどの秒に切り下げる。0.123456 秒の分の12点は欠測
		HS_CHECK(data.eResult == EHsImportResult::Ok && data.aCh.size() == 2 && data.header.dwStepNum == 212);
		if (data.aCh.size() != 2)
		{
			return;
		}
		HS_CHECK(std::strcmp(data.aCh[0].szDataName, "CI.PASC..HHZ") == 0);
		HS_CHECK(std::strcmp(data.aCh[0].szTagName, "CI_PASC__HHZ") == 0);
		HS_CHECK(std::strcmp(data.aCh[0].szDeviceName, "PASC") == 0);
		HS_CHECK(std::strcmp(data.aCh[1].szDataName, "II.AAK.00.BH1") == 0);
		HS_CHECK(data.aCh[0].fZero == -5.0f && data.aCh[0].fFull == 194.0f && data.aCh[0].fMin == -5.0f
			&& data.aCh[0].fMax == 194.0f);
		HS_CHECK(std::strcmp(data.header.szTime, "2024/02/28-23:59:59") == 0);
		HS_CHECK(data.Comment(0) == "開始 2024/02/28-23:59:59.123456 (UTC)");
		HS_CHECK(data.Comment(1).empty());

		// 時間帯を指定すると、開始日時を直す。コメントの開始は UTC のままで、時間帯を添える----------
		const Loaded	jst	= Load(file, 0, nullptr, "+09:00");
		HS_CHECK(jst.eResult == EHsImportResult::Ok && jst.header.dwStepNum == 212);
		HS_CHECK(std::strcmp(jst.header.szTime, "2024/02/29-08:59:59") == 0);
		HS_CHECK(jst.Comment(0) == "開始 2024/02/28-23:59:59.123456 (UTC) 時刻は+09:00");
		HS_CHECK(std::strcmp(Load(file, 0, nullptr, "-03:30").header.szTime, "2024/02/28-20:29:59") == 0);

		// 年またぎ。2024年の通日366から2025年へ。同じ値だけなら範囲を広げる------------------------
		constexpr int64_t	NEW_YEAR	= 1735689600000000LL;	// 2025/01/01
		file.clear();
		spec.nTimeUs	= NEW_YEAR - 500000;
		spec.nExp		= 8;
		HS_CHECK(HsMseedStream(file, spec, std::vector<double>(2000, 3.0)) > 1);
		const Loaded	year	= Load(file);
		HS_CHECK(year.eResult == EHsImportResult::Ok && year.header.dwStepNum == 2050);		// 先頭の0.5秒は欠測
		HS_CHECK(std::strcmp(year.header.szTime, "2024/12/31-23:59:59") == 0);
		std::vector<double>	adYear(50, MISS_INT);
		adYear.insert(adYear.end(), 2000, 3.0);
		HS_CHECK(year.aCol.size() == 1 && year.aCol[0] == adYear);
		HS_CHECK(year.aCh.size() == 1 && year.aCh[0].fZero == 2.0f && year.aCh[0].fFull == 4.0f);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestAxis
	// [機能]	途切れ、重なり、順不同、混在する周波数と開始時刻を確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestAxis()
	{
		HsMseedSpec	spec;
		spec.nTimeUs	= BASE_US;
		// 途切れと重なり。0～9、20～29、25～34(後のレコードが勝つ)---------------------------------
		HsMseedBytes	a, b, c;
		HsMseedStream(a, spec, Ramp(0, 10));
		spec.nTimeUs	= BASE_US + 200000;
		HsMseedStream(b, spec, Ramp(100, 10));
		spec.nTimeUs	= BASE_US + 250000;
		HsMseedStream(c, spec, Ramp(200, 10));
		HsMseedBytes	file	= a;
		file.insert(file.end(), b.begin(), b.end());
		file.insert(file.end(), c.begin(), c.end());
		std::vector<double>	adExpect	= Ramp(0, 10);
		adExpect.insert(adExpect.end(), 10, MISS_INT);
		const std::vector<double>	adB	= Ramp(100, 5), adC = Ramp(200, 10);
		adExpect.insert(adExpect.end(), adB.begin(), adB.end());
		adExpect.insert(adExpect.end(), adC.begin(), adC.end());
		const Loaded	data	= Load(file);
		HS_CHECK(data.eResult == EHsImportResult::Ok && data.aCol.size() == 1 && data.aCol[0] == adExpect);
		// 欠測は有効範囲の外
		CHsDataMF	mf;
		HS_CHECK(mf.LoadImage(data.abImage.data(), static_cast<int64_t>(data.abImage.size()), "a") == EHsLoadResult::Ok);
		double	d	= 0.0;
		HS_CHECK(mf.GetData(0, 9, d, false) && d == 9.0);
		HS_CHECK(!mf.GetData(0, 10, d, false));
		HS_CHECK(!mf.GetData(0, 19, d, false));
		HS_CHECK(mf.GetData(0, 20, d, false) && d == 100.0);

		// 順不同(重なりのないもの)-----------------------------------------------------------------
		HsMseedBytes	order	= b;
		order.insert(order.end(), a.begin(), a.end());
		std::vector<double>	adOrder	= Ramp(0, 10);
		adOrder.insert(adOrder.end(), 10, MISS_INT);
		const std::vector<double>	adB10	= Ramp(100, 10);
		adOrder.insert(adOrder.end(), adB10.begin(), adB10.end());
		const Loaded	reorder	= Load(order);
		HS_CHECK(reorder.eResult == EHsImportResult::Ok && reorder.aCol.size() == 1 && reorder.aCol[0] == adOrder);

		// 100Hz、40Hz、20Hz。低い周波数は次の点まで同じ値で、終わりはその1周期まで-----------------
		file.clear();
		spec			= HsMseedSpec();
		spec.nTimeUs	= BASE_US;
		spec.strCha		= "HHZ";
		HsMseedStream(file, spec, Ramp(0, 20));
		spec.strCha		= "BHZ";
		spec.nFactor	= 40;
		spec.nEncoding	= 4;
		HsMseedStream(file, spec, Ramp(1, 4));			// 0, 25, 50, 75ms。格子で 0, 3, 5, 8 番
		spec.strCha		= "LHZ";
		spec.nFactor	= 20;
		spec.nEncoding	= 5;
		spec.nTimeUs	= BASE_US + 34000;				// 3.4点 → 3番
		HsMseedStream(file, spec, Ramp(1, 2));
		const Loaded	rates	= Load(file);
		HS_CHECK(rates.eResult == EHsImportResult::Ok && rates.header.dwStepNum == 20 && rates.header.fSmpRate == 100.0f);
		const double	M	= MISS_REAL;
		HS_CHECK(rates.Col("XX.STA.00.HHZ") == Ramp(0, 20));
		HS_CHECK(rates.Col("XX.STA.00.BHZ") == (std::vector<double>{ 1, 1, 1, 2, 2, 3, 3, 3, 4, 4, M, M, M, M, M, M, M, M, M, M }));
		HS_CHECK(rates.Col("XX.STA.00.LHZ") == (std::vector<double>{ M, M, M, 1, 1, 1, 1, 1, 2, 2, 2, 2, 2, M, M, M, M, M, M, M }));

		// 半点未満の開始のずれと、レコードの時刻の揺れがあっても、同じ周波数の点は1つずつ並ぶ------
		file.clear();
		spec			= HsMseedSpec();
		spec.nTimeUs	= BASE_US;
		spec.strCha		= "HHZ";
		HsMseedStream(file, spec, Ramp(0, 40));
		spec.strCha		= "HHN";
		// 格子から半点ずれた所(5ms)で、レコードの時刻が前後に揺れる
		const int64_t	JITTER[]	= { 0, -100, 100, -100 };
		for (int i = 0; i < 4; ++i)
		{
			spec.nTimeUs = BASE_US + 5000 + i * 100000 + JITTER[i];
			HsMseedStream(file, spec, Ramp(i * 10, 10));
		}
		spec.strCha		= "HHE";
		spec.nTimeUs	= BASE_US + 4900;				// 半点未満は同じ点
		HsMseedStream(file, spec, Ramp(0, 40));
		const Loaded	jitter	= Load(file);
		std::vector<double>	adShift	= { MISS_INT };
		const std::vector<double>	ad40	= Ramp(0, 40);
		adShift.insert(adShift.end(), ad40.begin(), ad40.end());
		std::vector<double>	adFlat	= ad40;
		adFlat.push_back(MISS_INT);
		HS_CHECK(jitter.eResult == EHsImportResult::Ok && jitter.header.dwStepNum == 41);
		HS_CHECK(jitter.Col("XX.STA.00.HHN") == adShift);
		HS_CHECK(jitter.Col("XX.STA.00.HHE") == adFlat);
		HS_CHECK(jitter.Col("XX.STA.00.HHZ") == adFlat);

		// 周波数の係数と乗数の4通り。どれも 0.5Hz か 200Hz-----------------------------------------
		const int	RATES[][3]	= { { 100, 2, 200 }, { 400, -2, 200 }, { -2, 400, 200 }, { 200, 1, 200 } };
		for (const auto& r : RATES)
		{
			file.clear();
			spec				= HsMseedSpec();
			spec.nTimeUs		= BASE_US;
			spec.nFactor		= r[0];
			spec.nMultiplier	= r[1];
			int					nUsed	= 0;
			const HsMseedBytes	ab		= HsMseedRecord(spec, Ramp(0, 10), 0, nUsed);
			const Loaded		one		= Load(ab);
			HS_CHECK(one.eResult == EHsImportResult::Ok && one.header.fSmpRate == static_cast<float>(r[2])
				&& one.header.dwStepNum == 10);
		}
		spec.nFactor		= -2;						// 周期2秒 × 乗数の逆数
		spec.nMultiplier	= -1;
		int			nUsed	= 0;
		const Loaded	slow	= Load(HsMseedRecord(spec, Ramp(0, 10), 0, nUsed));
		HS_CHECK(slow.eResult == EHsImportResult::Ok && slow.header.fSmpRate == 0.5f && slow.header.dwStepNum == 10);

		// ブロケット100 の周波数を使う-------------------------------------------------------------
		spec			= HsMseedSpec();
		spec.nTimeUs	= BASE_US;
		spec.fRate100	= 50.0f;
		const Loaded	actual	= Load(HsMseedRecord(spec, Ramp(0, 10), 0, nUsed));
		HS_CHECK(actual.eResult == EHsImportResult::Ok && actual.header.fSmpRate == 50.0f);

		// 時刻の補正は、適用済みでないときだけ加える。1001 のマイクロ秒も加える--------------------
		file.clear();
		spec			= HsMseedSpec();
		spec.nTimeUs	= BASE_US;
		spec.strCha		= "A";
		HsMseedStream(file, spec, Ramp(0, 10));
		spec.strCha			= "B";
		spec.nCorrection	= 300;						// +30ms
		HsMseedStream(file, spec, Ramp(0, 10));
		spec.strCha		= "C";
		spec.bApplied	= true;
		HsMseedStream(file, spec, Ramp(0, 10));
		for (const bool bBig : { true, false })
		{
			spec.strCha			= bBig ? "D" : "E";
			spec.bBigHeader		= bBig;
			spec.nCorrection	= -100;						// 開始が全体より前になる(-10ms)
			spec.bApplied		= false;
			spec.nTimeUs		= BASE_US + 60099;			// 1001 の99μs を含めて 60.099 - 10 = 50.099ms
			HsMseedStream(file, spec, Ramp(0, 10));
		}
		const Loaded	corr	= Load(file);
		HS_CHECK(corr.eResult == EHsImportResult::Ok && corr.header.dwStepNum == 15);
		const auto	First	= [&corr](const char* pszName)
		{
			const std::vector<double>	ad	= corr.Col(pszName);
			size_t						i	= 0;
			while (i < ad.size() && ad[i] == MISS_INT)
			{
				++i;
			}
			return i;
		};
		HS_CHECK(First("XX.STA.00.A") == 0 && First("XX.STA.00.B") == 3 && First("XX.STA.00.C") == 0);
		HS_CHECK(First("XX.STA.00.D") == 5 && First("XX.STA.00.E") == 5);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestBroken
	// [機能]	壊れたレコード、途中で終わるファイル、対象でないファイルの扱いを確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestBroken()
	{
		HsMseedSpec	spec;
		spec.nTimeUs	= BASE_US;
		spec.nExp		= 9;
		int			nUsed	= 0;
		// 3レコード。2つ目の逆積分定数を壊す-------------------------------------------------------
		HsMseedBytes	aRec[3];
		for (int i = 0; i < 3; ++i)
		{
			spec.nTimeUs	= BASE_US + i * 100000;
			aRec[i]			= HsMseedRecord(spec, Ramp(i * 10, 10), 0, nUsed);
		}
		const auto	Join	= [](std::initializer_list<const HsMseedBytes*> list)
		{
			HsMseedBytes	file;
			for (const HsMseedBytes* p : list)
			{
				file.insert(file.end(), p->begin(), p->end());
			}
			return file;
		};
		std::vector<double>	adHole	= Ramp(0, 30);
		std::fill(adHole.begin() + 10, adHole.begin() + 20, MISS_INT);

		HsMseedBytes	bad	= aRec[1];
		bad[128 + 11]	^= 1;		// Xn
		Loaded	data	= Load(Join({ &aRec[0], &bad, &aRec[2] }));
		HS_CHECK(data.eResult == EHsImportResult::Ok && data.aCol.size() == 1 && data.aCol[0] == adHole);
		HS_CHECK(data.Comment(1) == "壊れたレコード 1個");
		// 全部壊れていれば Corrupt
		HS_CHECK(Load(bad).eResult == EHsImportResult::Corrupt);

		// フレームが足りない(点数が多すぎる)-------------------------------------------------------
		bad			= aRec[1];
		HsMseedPut16(bad.data() + 30, 60000, true);
		data		= Load(Join({ &aRec[0], &bad, &aRec[2] }));
		HS_CHECK(data.eResult == EHsImportResult::Ok && data.aCol[0] == adHole && data.Comment(1) == "壊れたレコード 1個");
		bad			= aRec[1];
		HsMseedPut16(bad.data() + 30, 200, true);			// 領域には入るが、データがない
		data		= Load(Join({ &aRec[0], &bad, &aRec[2] }));
		HS_CHECK(data.eResult == EHsImportResult::Ok && data.Comment(1) == "壊れたレコード 1個");

		// ヘッダーが壊れたレコードは、次のレコードを探して続ける-----------------------------------
		bad			= aRec[1];
		std::fill(bad.begin() + 20, bad.begin() + 30, static_cast<uint8_t>(0xFF));
		data		= Load(Join({ &aRec[0], &bad, &aRec[2] }));
		HS_CHECK(data.eResult == EHsImportResult::Ok && data.aCol[0] == adHole && data.Comment(1) == "壊れたレコード 1個");

		// 途中で終わるファイル---------------------------------------------------------------------
		HsMseedBytes	file	= Join({ &aRec[0], &aRec[1] });
		file.resize(512 + 300);
		data = Load(file);
		HS_CHECK(data.eResult == EHsImportResult::Ok && data.aCol[0] == Ramp(0, 10)
			&& data.Comment(1) == "壊れたレコード 1個");
		file.resize(512 + 20);
		data = Load(file);
		HS_CHECK(data.eResult == EHsImportResult::Ok && data.aCol[0] == Ramp(0, 10));
		file.resize(300);
		HS_CHECK(Load(file).eResult == EHsImportResult::Corrupt);

		// 空きの領域、制御レコード、ログのレコードは数えない---------------------------------------
		const HsMseedBytes	zero(1024, 0);
		HsMseedBytes		control(512, ' ');
		std::memcpy(control.data(), "000002V 0100032.4", 17);
		HsMseedSpec			log;
		log.strCha		= "LOG";
		log.nFactor		= 0;
		log.nEncoding	= 3;
		log.nTimeUs		= BASE_US - 1000000;
		const HsMseedBytes	text	= HsMseedRecord(log, Ramp(0, 5), 0, nUsed);
		data = Load(Join({ &aRec[0], &zero, &control, &text, &aRec[1], &aRec[2], &zero }));
		HS_CHECK(data.eResult == EHsImportResult::Ok && data.aCh.size() == 1 && data.aCol[0] == Ramp(0, 30)
			&& data.Comment(1).empty());

		// 非対応の符号化---------------------------------------------------------------------------
		bad			= aRec[1];
		bad[52]		= 2;		// 24bit
		data		= Load(Join({ &aRec[0], &bad, &aRec[2] }));
		HS_CHECK(data.eResult == EHsImportResult::Ok && data.aCol[0] == adHole
			&& data.Comment(1) == "非対応の符号化のレコード 1個");

		// 対象でないファイル-----------------------------------------------------------------------
		HS_CHECK(Load(Join({ &control, &aRec[0] })).eResult == EHsImportResult::Unsupported);
		HsMseedBytes	v3	= aRec[0];
		std::memcpy(v3.data(), "MS\x03", 3);
		HS_CHECK(Load(v3).eResult == EHsImportResult::Unsupported);
		HS_CHECK(Load(zero).eResult == EHsImportResult::Unsupported);
		HS_CHECK(Load(HsMseedBytes()).eResult == EHsImportResult::Unsupported);
		HS_CHECK(Load(HsMseedBytes(5000, 'a')).eResult == EHsImportResult::Unsupported);
		for (const int nPos : { 0, 6, 7, 24, 25, 26, 48, 54 })
		{
			bad			= aRec[0];
			bad[static_cast<size_t>(nPos)]	= 0xEE;
			HS_CHECK(Load(bad).eResult == EHsImportResult::Unsupported);
		}
		CHsTmdImage	image;
		HS_CHECK(HsReadMSEED(ToUtf8(g_dir / "none.mseed").c_str(), image, nullptr, nullptr)
			== EHsImportResult::OpenError);

		// 時刻が離れすぎて大きくなるもの-----------------------------------------------------------
		bad			= aRec[1];
		HsMseedPut16(bad.data() + 20, 2090, true);
		HS_CHECK(Load(Join({ &aRec[0], &bad })).eResult == EHsImportResult::Corrupt);
		// 同じ時刻を大量に重ねた低い周波数は、書き込みが多すぎるので扱わない
		HsMseedSpec			slow;
		slow.strCha		= "UHZ";
		slow.nFactor	= -10000;
		slow.nTimeUs	= BASE_US;
		const HsMseedBytes	one		= HsMseedRecord(slow, Ramp(0, 1), 0, nUsed);
		file = aRec[0];
		for (int i = 0; i < 50; ++i)
		{
			file.insert(file.end(), one.begin(), one.end());
		}
		HS_CHECK(Load(file).eResult == EHsImportResult::Corrupt);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestCfg
	// [機能]	MSEED.cfg の各項目とワイルドカードを確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestCfg()
	{
		HsMseedBytes	file;
		HsMseedSpec		spec;
		spec.nTimeUs	= BASE_US;
		const char*	NAMES[]	= { "II.AAK.00.BH1", "II.AAK.10.BH2", "IU.MAJO.00.BHZ", "CI.PASC..HHZ" };
		const int	RATES[]	= { 20, 40, 20, 100 };
		for (int i = 0; i < 4; ++i)
		{
			const CHsString	str	= NAMES[i];
			spec.strNet		= str.GetField('.', 0).GetData();
			spec.strSta		= str.GetField('.', 1).GetData();
			spec.strLoc		= str.GetField('.', 2).GetData();
			spec.strCha		= str.GetField('.', 3).GetData();
			spec.nFactor	= RATES[i];
			HsMseedStream(file, spec, Ramp(i * 100, RATES[i]));		// 1秒分
		}
		const auto	Names	= [](const Loaded& data)
		{
			std::string	str;
			for (const HSS_TMD_DATAINFO& info : data.aCh)
			{
				str += std::string(str.empty() ? "" : ",") + info.szDataName;
			}
			return str;
		};
		const auto	With	= [&](const std::string& strCfg)
		{
			SetCfg("[SETTING]\n" + strCfg);
			return Load(file);
		};
		HS_CHECK(Names(With("")) == "II.AAK.00.BH1,II.AAK.10.BH2,IU.MAJO.00.BHZ,CI.PASC..HHZ");
		// ワイルドカード。',' と行の繰返し、大文字小文字は区別しない
		HS_CHECK(Names(With("Include=II.*.00.BH?\n")) == "II.AAK.00.BH1");
		HS_CHECK(Names(With("Include=ii.aak.??.bh?, CI.PASC..HHZ ;コメント\n")) == "II.AAK.00.BH1,II.AAK.10.BH2,CI.PASC..HHZ");
		HS_CHECK(Names(With("Include=IU.*\r\nInclude=*HHZ\r\n")) == "IU.MAJO.00.BHZ,CI.PASC..HHZ");
		HS_CHECK(Names(With("Exclude=*BH?,*.x.*\n")) == "CI.PASC..HHZ");
		HS_CHECK(Names(With("Include=II.*\nExclude=*.10.*")) == "II.AAK.00.BH1");
		HS_CHECK(Names(With("Include=*A*K*1\n")) == "II.AAK.00.BH1");
		HS_CHECK(With("Include=NONE.*\n").eResult == EHsImportResult::Unsupported);
		// 除いたチャンネルは、時間軸にも入らない
		Loaded	data	= With("Include=*BH1,*BHZ\n");
		HS_CHECK(data.header.fSmpRate == 20.0f && data.header.dwStepNum == 20);
		// 周波数
		data = With("Freq=20\n");
		HS_CHECK(Names(data) == "II.AAK.00.BH1,IU.MAJO.00.BHZ" && data.header.fSmpRate == 20.0f
			&& data.header.dwStepNum == 20 && data.aCol[0] == Ramp(0, 20) && data.aCol[1] == Ramp(200, 20));
		HS_CHECK(Names(With("Freq=40\n")) == "II.AAK.10.BH2");
		data = With("Freq=0\n");
		HS_CHECK(data.header.fSmpRate == 100.0f && data.header.dwStepNum == 100 && data.aCh.size() == 4);

		// 大きさの上限。実際に持つ大きさと比べる。欠測の塊を省かなければ、1万秒の間隔の 100Hz は 1MB に収まらない
		HsMseedBytes	wide;
		spec			= HsMseedSpec();
		spec.nTimeUs	= BASE_US;
		HsMseedStream(wide, spec, Ramp(0, 10));
		spec.nTimeUs	+= 10000LL * 1000000;
		HsMseedStream(wide, spec, Ramp(0, 10));
		SetCfg("[SETTING]\nMaxSizeMB=1\n");
		HS_CHECK(Load(wide).eResult == EHsImportResult::Ok);
		g_bSparse = false;
		HS_CHECK(Load(wide).eResult == EHsImportResult::Corrupt);
		SetCfg("[SETTING]\nMaxSizeMB=4\n");
		HS_CHECK(Load(wide).eResult == EHsImportResult::Ok);
		g_bSparse = true;

		// チャンネルの定義。先に一致したもの。傾きが負でも欠測は無効-------------------------------
		SetCfg("; 定義\n[CHANNEL]\nII.*.00.BH?\t単位A\t0.5\t10\t3\nII.*\tm/s\t-2\t0\t1\nCI.*\tx\t0\t0\t0\n");
		data = Load(file);
		HS_CHECK(data.eResult == EHsImportResult::Ok && data.aCh.size() == 4);
		if (data.aCh.size() != 4)
		{
			return;
		}
		HS_CHECK(CHsTmdImage::GetField(data.aCh[0].szUnit, sizeof(data.aCh[0].szUnit)) == "単位A");
		HS_CHECK(data.aCh[0].fSlope == 0.5f && data.aCh[0].fOffset == 10.0f && data.aCh[0].cDigit == 3);
		HS_CHECK(data.aCh[0].fZero == 10.0f && data.aCh[0].fFull == 19.5f);
		HS_CHECK(data.aCh[1].fSlope == -2.0f && std::strcmp(data.aCh[1].szUnit, "m/s") == 0);
		HS_CHECK(data.aCh[1].fZero == -278.0f && data.aCh[1].fFull == -200.0f);
		HS_CHECK(std::strcmp(data.aCh[3].szUnit, "count") == 0 && data.aCh[3].fSlope == 1.0f);	// 傾き0は無視
		CHsDataMF	mf;
		HS_CHECK(mf.LoadImage(data.abImage.data(), static_cast<int64_t>(data.abImage.size()), "a") == EHsLoadResult::Ok);
		double	d	= 0.0;
		HS_CHECK(mf.GetData(0, 0, d, false) && d == 10.0);
		HS_CHECK(mf.GetData(1, 0, d, false) && d == -200.0);
		// 40Hz、20Hz のチャンネルは最後まで値がある。欠測は別に作って確かめる
		HsMseedBytes	gap	= file;
		spec				= HsMseedSpec();
		spec.strNet			= "II";
		spec.strSta			= "AAK";
		for (const char* pszLoc : { "00", "10" })
		{
			for (const int nEnc : { 3, 4, 5 })
			{
				spec.strLoc		= pszLoc;
				spec.strCha		= "G" + std::to_string(nEnc);
				spec.nEncoding	= nEnc;
				spec.nTimeUs	= BASE_US + 500000;
				HsMseedStream(gap, spec, Ramp(1, 2));
			}
		}
		SetCfg("[CHANNEL]\nII.*.00.*\tu\t0.001\t5\t-1\nII.*.10.*\tu\t-1000\t-7\t-1\n");
		data = Load(gap);
		HS_CHECK(data.eResult == EHsImportResult::Ok && data.aCh.size() == 10);
		HS_CHECK(mf.LoadImage(data.abImage.data(), static_cast<int64_t>(data.abImage.size()), "a") == EHsLoadResult::Ok);
		for (int c = 4; c < static_cast<int>(mf.GetChannels()); ++c)
		{
			HS_CHECK(!mf.GetData(c, 0, d, false));
			HS_CHECK(mf.GetData(c, 50, d, false));
		}
		SetCfg("");
		// データと同じフォルダーの cfg を先に使う
		Write(g_dir / "MSEED.cfg", std::string("\xEF\xBB\xBF[SETTING]\r\nInclude=CI.*\r\n"));
		HS_CHECK(Names(Load(file)) == "CI.PASC..HHZ");
		fs::remove(g_dir / "MSEED.cfg");
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Add
	// [機能]	1本のチャンネルを、続くレコードにして足す
	// [引数]	file		: 足し先
	//			strName		: チャンネル名(3文字まで)。4文字以上は観測点の名前にする
	//			nRate		: 周波数 [Hz]
	//			nStartUs	: 最初の点の、BASE_US からの時刻
	//			adValue		: 値
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Add(HsMseedBytes& file, const std::string& strName, int nRate, int64_t nStartUs, const std::vector<double>& adValue)
	{
		HsMseedSpec	spec;
		(strName.size() > 3 ? spec.strSta : spec.strCha)	= strName;
		spec.nFactor	= nRate;
		spec.nTimeUs	= BASE_US + nStartUs;
		spec.nEncoding	= 3;
		HsMseedStream(file, spec, adValue);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Stretch
	// [機能]	値の列を、共通の時間軸の点ごとの位置に置いた列を作る(次の点の位置まで同じ値)
	// [引数]	col		: 出力先。位置の数は決めておく
	//			dStart	: 最初の点の位置 [ステップ]
	//			dPeriod	: 1点の周期 [ステップ]
	//			adValue	: 値
	// [戻値]	col
	// [備考]	取込みとは別に、期待する値を作るためのもの
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::vector<double> Stretch(std::vector<double> col, double dStart, double dPeriod, const std::vector<double>& adValue)
	{
		const auto	Pos	= [&](size_t i)
		{
			return static_cast<size_t>(std::floor(dStart + static_cast<double>(i) * dPeriod + 0.5 + 1.0e-6));
		};
		for (size_t i = 0; i < adValue.size(); ++i)
		{
			for (size_t p = Pos(i); p < Pos(i + 1) && p < col.size(); ++p)
			{
				col[p] = adValue[i];
			}
		}
		return col;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ToData
	// [機能]	読み込んだイメージを、本体と同じように読む
	// [引数]	data	: 読み込んだ結果
	// [戻値]	計測データ
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	CHsDataMF ToData(const Loaded& data)
	{
		CHsDataMF	mf;
		HS_CHECK(mf.LoadImage(data.abImage.data(), static_cast<int64_t>(data.abImage.size()), "a") == EHsLoadResult::Ok);
		return mf;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	GroupRows
	// [機能]	グループのデータの、チャンネルの全部の行の値を返す(整数のチャンネル)
	// [引数]	mf	: グループのデータ
	//			nCh	: チャンネル
	// [戻値]	行の順の値
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::vector<double> GroupRows(const CHsDataMF& mf, int nCh)
	{
		const CHsDataGroup&		group	= mf.GetGroup(mf.GetChannelGroup(nCh));
		std::vector<double>		ad;
		for (int64_t i = 0; i < group.m_nRows; ++i)
		{
			int32_t	n	= 0;
			std::memcpy(&n, group.m_abData.GetData() + i * group.m_dwStepSize + mf.GetChannel(nCh).GetOffsetInStep(), sizeof(n));
			ad.push_back(n);
		}
		return ad;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestGroups
	// [機能]	周波数の混在、位相の違い、途切れ、重なりを、グループの分け方と値で確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestGroups()
	{
		const std::vector<double>	adTop	= Ramp(0, 200);		// 100Hz、2秒
		const std::vector<double>	adMiss(200, MISS_INT);
		// 整数比と、整数でない比-------------------------------------------------------------------
		HsMseedBytes	file;
		Add(file, "HHZ", 100, 0, adTop);
		Add(file, "BHZ", 40, 0, Ramp(1000, 80));
		Add(file, "LHZ", 1, 0, Ramp(2000, 2));
		Add(file, "MHZ", 20, 0, Ramp(3000, 40));
		Loaded	data	= Load(file);
		HS_CHECK(data.eResult == EHsImportResult::Ok && data.nGroups == 4 && data.header.dwStepNum == 200);
		HS_CHECK(data.header.nType == HS_TMD_COMPRESS_GROUPS && data.header.dwStepSize == 16);
		HS_CHECK(data.Col("XX.STA.00.HHZ") == adTop);
		HS_CHECK(data.Col("XX.STA.00.BHZ") == Stretch(adMiss, 0.0, 2.5, Ramp(1000, 80)));
		HS_CHECK(data.Col("XX.STA.00.LHZ") == Stretch(adMiss, 0.0, 100.0, Ramp(2000, 2)));
		HS_CHECK(data.Col("XX.STA.00.MHZ") == Stretch(adMiss, 0.0, 5.0, Ramp(3000, 40)));
		if (data.eResult == EHsImportResult::Ok && data.nGroups == 4)
		{
			const CHsDataMF	mf	= ToData(data);
			HS_CHECK(mf.GetChannelGroup(0) == 0 && mf.GetGroup(0).m_nRows == 200);
			HS_CHECK(mf.GetGroup(mf.GetChannelGroup(1)).m_nRows == 80 && GroupRows(mf, 1) == Ramp(1000, 80));
			HS_CHECK(mf.GetGroup(mf.GetChannelGroup(2)).m_nRows == 2 && GroupRows(mf, 2) == Ramp(2000, 2));
			HS_CHECK(mf.GetGroup(mf.GetChannelGroup(3)).m_nRows == 40 && GroupRows(mf, 3) == Ramp(3000, 40));
		}
		// 位相の違い。20ms(2ステップ)は別のグループ、1ms(0.1ステップ)は同じグループ---------------
		file.clear();
		Add(file, "HHZ", 100, 0, adTop);
		Add(file, "A", 20, 0, Ramp(100, 30));
		Add(file, "B", 20, 20000, Ramp(200, 30));
		Add(file, "C", 20, 1000, Ramp(300, 30));
		data = Load(file);
		HS_CHECK(data.eResult == EHsImportResult::Ok && data.nGroups == 3);
		HS_CHECK(data.Col("XX.STA.00.A") == Stretch(adMiss, 0.0, 5.0, Ramp(100, 30)));
		HS_CHECK(data.Col("XX.STA.00.B") == Stretch(adMiss, 2.0, 5.0, Ramp(200, 30)));
		HS_CHECK(data.Col("XX.STA.00.C") == Stretch(adMiss, 0.1, 5.0, Ramp(300, 30)));
		if (data.nGroups == 3)
		{
			const CHsDataMF	mf	= ToData(data);
			HS_CHECK(mf.GetChannelGroup(1) == mf.GetChannelGroup(3) && mf.GetChannelGroup(1) != mf.GetChannelGroup(2));
		}
		// 周期の端。49.9ms(4.99ステップ)と 0.1ms(0.01ステップ)は、循環して同じグループ--------------
		file.clear();
		Add(file, "HHZ", 100, 0, adTop);
		Add(file, "A", 20, 49900, Ramp(100, 30));
		Add(file, "B", 20, 100, Ramp(200, 30));
		data = Load(file);
		HS_CHECK(data.eResult == EHsImportResult::Ok && data.nGroups == 2);
		HS_CHECK(data.Col("XX.STA.00.A") == Stretch(adMiss, 4.99, 5.0, Ramp(100, 30)));
		HS_CHECK(data.Col("XX.STA.00.B") == Stretch(adMiss, 0.01, 5.0, Ramp(200, 30)));
		// 途切れの後に格子からずれたレコードは、一番近い行。1.02秒 → 102ステップは行20(位置100)------
		file.clear();
		Add(file, "HHZ", 100, 0, adTop);
		Add(file, "A", 20, 0, Ramp(100, 10));
		Add(file, "A", 20, 1020000, Ramp(200, 10));
		data = Load(file);
		HS_CHECK(data.eResult == EHsImportResult::Ok && data.nGroups == 2);
		HS_CHECK(data.Col("XX.STA.00.A") == Stretch(Stretch(adMiss, 0.0, 5.0, Ramp(100, 10)), 100.0, 5.0, Ramp(200, 10)));
		// 順不同と重なり(後のレコードが勝つ)、開始と終了の違い-------------------------------------
		file.clear();
		Add(file, "HHZ", 100, 0, adTop);
		Add(file, "A", 20, 500000, Ramp(200, 10));
		Add(file, "A", 20, 0, Ramp(100, 10));
		Add(file, "A", 20, 750000, Ramp(300, 10));
		Add(file, "B", 20, 300000, Ramp(400, 4));
		data = Load(file);
		HS_CHECK(data.eResult == EHsImportResult::Ok && data.nGroups == 2);
		HS_CHECK(data.Col("XX.STA.00.A") == Stretch(Stretch(Stretch(adMiss, 50.0, 5.0, Ramp(200, 10)), 0.0, 5.0,
			Ramp(100, 10)), 75.0, 5.0, Ramp(300, 10)));
		HS_CHECK(data.Col("XX.STA.00.B") == Stretch(adMiss, 30.0, 5.0, Ramp(400, 4)));
		// 同じ周波数で位相だけが違うものは、1つの表------------------------------------------------
		file.clear();
		Add(file, "A", 20, 0, Ramp(100, 30));
		Add(file, "B", 20, 20000, Ramp(200, 30));
		data = Load(file);
		HS_CHECK(data.eResult == EHsImportResult::Ok && data.nGroups == 0 && data.header.nType == HS_TMD_COMPRESS_NONE);
		// 絞り込みで周波数が1つになれば、ほかの周波数がないファイルと同じイメージ---------------------
		file.clear();
		Add(file, "HHZ", 100, 0, adTop);
		HsMseedBytes	mixed	= file;
		Add(mixed, "BHZ", 40, 0, Ramp(1000, 80));
		SetCfg("[SETTING]\nFreq=100\n");
		HS_CHECK(Load(mixed).abImage == Load(file).abImage);
		SetCfg("[SETTING]\nExclude=*BHZ\n");
		HS_CHECK(Load(mixed).abImage == Load(file).abImage);
		SetCfg("");
		// 大きさの上限は、実際に持つ大きさ。引き伸ばすと 8MB、グループなら 1MB に収まる----------------
		file.clear();
		Add(file, "HHZ", 100, 0, Ramp(0, 10));
		for (int i = 0; i < 20; ++i)
		{
			Add(file, "L" + std::to_string(i), 1, 0, Ramp(i * 1000, 1000));
		}
		SetCfg("[SETTING]\nMaxSizeMB=1\n");
		HS_CHECK(Load(file).eResult == EHsImportResult::Ok);
		SetCfg("");
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestManyGroups
	// [機能]	グループの数が 256 を超えるときの扱いを確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestManyGroups()
	{
		// 1000Hz と、位相が 1ms(1ステップ)ずつ違う 1Hz が300本。周波数ごとに1つにする
		HsMseedBytes	file;
		Add(file, "TOP", 1000, 0, Ramp(0, 2000));
		for (int i = 0; i < 300; ++i)
		{
			Add(file, "S" + std::to_string(1000 + i), 1, i * 1000, Ramp(i * 10, 2));
		}
		const Loaded	data	= Load(file);
		HS_CHECK(data.eResult == EHsImportResult::Ok && data.nGroups == 2 && data.header.dwStepNum == 2299);
		if (data.nGroups == 2)
		{
			const CHsDataMF	mf	= ToData(data);
			for (int i = 0; i < 300; ++i)
			{
				// 行の時刻と点の時刻の差は、最大 0.299 周期
				HS_CHECK(GroupRows(mf, i + 1) == (std::vector<double>{ i * 10.0, i * 10.0 + 1, MISS_INT }));
			}
		}
		// 周波数が256種類を超えるものは、1つの表--------------------------------------------------
		file.clear();
		for (int i = 1; i <= 300; ++i)
		{
			Add(file, "S" + std::to_string(1000 + i), i, 0, Ramp(0, 3));
		}
		const Loaded	rates	= Load(file);
		HS_CHECK(rates.eResult == EHsImportResult::Ok && rates.nGroups == 0 && rates.aCh.size() == 300);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestRandomGroups
	// [機能]	周波数、位相、途切れを乱数で作り、元の点が全部、半点以内の時刻の行にあることを確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	乱数の種は固定。値は点ごとに違うので、行を値で探せる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestRandomGroups()
	{
		uint32_t	nSeed	= 777;
		const auto	Random	= [&nSeed](int n)
		{
			nSeed = nSeed * 1103515245u + 12345u;
			return static_cast<int>((nSeed >> 8) % static_cast<uint32_t>(n));
		};
		static constexpr int	RATES[]	= { 100, 99, 80, 40, 33, 20, 1 };
		for (int nTry = 0; nTry < 40; ++nTry)
		{
			HsMseedBytes	file;
			std::vector<std::vector<std::pair<double, double>>>	aPoint;	// チャンネルごとの(位置、値)
			std::vector<int>	anRate;
			const int		nChannels	= 2 + Random(12);
			const bool		bNear		= nTry % 2 == 0;	// 位相を近くに集める
			for (int c = 0; c < nChannels; ++c)
			{
				const int	nRate	= c == 0 ? 100 : RATES[Random(7)];
				int64_t		nTimeUs	= c == 0 ? 0 : (bNear ? Random(3) * 1000000 + Random(5000) : Random(3000000));
				anRate.push_back(nRate);
				aPoint.emplace_back();
				const int	nSegments	= 1 + Random(4);
				for (int s = 0; s < nSegments; ++s)
				{
					const int	nCount	= 1 + Random(nRate == 1 ? 3 : 60);
					Add(file, "C" + std::to_string(c), nRate, nTimeUs, Ramp(c * 100000 + s * 1000, nCount));
					for (int i = 0; i < nCount; ++i)
					{
						aPoint.back().push_back({ (nTimeUs + i * 1000000.0 / nRate) / 10000.0, c * 100000.0 + s * 1000 + i });
					}
					// 次のまとまりは、1周期より後。格子に載らない
					nTimeUs += static_cast<int64_t>(nCount + 2) * 1000000 / nRate + Random(2000000 / nRate);
				}
			}
			const Loaded	data	= Load(file);
			HS_CHECK(data.eResult == EHsImportResult::Ok && static_cast<int>(data.aCh.size()) == nChannels);
			if (data.eResult != EHsImportResult::Ok || static_cast<int>(data.aCh.size()) != nChannels)
			{
				continue;
			}
			for (int c = 0; c < nChannels; ++c)
			{
				const double	dPeriod	= 100.0 / anRate[c];		// 共通のステップ
				size_t			nLost	= 0;
				double			dWorst	= 0.0;
				for (const auto& [dPos, dVal] : aPoint[c])
				{
					const auto	it	= std::find(data.aCol[c].begin(), data.aCol[c].end(), dVal);
					if (it == data.aCol[c].end())
					{
						++nLost;
						continue;
					}
					dWorst = std::max(dWorst, std::fabs(static_cast<double>(it - data.aCol[c].begin()) - dPos));
				}
				// 位置は整数なので、半点に丸めの半ステップを足す
				HS_CHECK(nLost == 0 && dWorst <= dPeriod / 2 + 0.5 + 1.0e-3);
				if (nLost != 0 || dWorst > dPeriod / 2 + 0.5 + 1.0e-3)
				{
					std::printf("try=%d ch=%d rate=%d lost=%zu worst=%f\n", nTry, c, anRate[c], nLost, dWorst);
				}
			}
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SameValues
	// [機能]	全部の位置の値が同じかを調べる
	// [引数]	a, b	: 比べるデータ
	// [戻値]	true:チャンネル数、ステップ数、全部の値が同じ
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool SameValues(const CHsDataMF& a, const CHsDataMF& b)
	{
		if (a.GetChannels() != b.GetChannels() || a.GetAbsSteps() != b.GetAbsSteps())
		{
			return false;
		}
		for (int c = 0; c < a.GetChannels(); ++c)
		{
			for (int64_t i = 0; i < a.GetAbsSteps(); ++i)
			{
				if (a.GetData(c, i, false) != b.GetData(c, i, false))
				{
					return false;
				}
			}
		}
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestGroupUse
	// [機能]	取り込んだグループのデータを、保存して読み直し、編集、連結、マージする
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestGroupUse()
	{
		HsMseedBytes	file;
		Add(file, "HHZ", 100, 0, Wave(400));
		Add(file, "BHZ", 40, 5462, Wave(150));
		Add(file, "LHZ", 20, 38697, Wave(70));
		const Loaded	loaded	= Load(file);
		HS_CHECK(loaded.eResult == EHsImportResult::Ok && loaded.nGroups == 3);
		if (loaded.nGroups != 3)
		{
			return;
		}
		CHsDataMF	data	= ToData(loaded);
		CHsDataMF	flat;
		HS_CHECK(flat.AssignExpanded(data) == EHsLoadResult::Ok);
		// 保存して読み直す。BLOSC2 はグループのまま、非圧縮は引き伸ばす------------------------------
		for (const int32_t nCompress : { HS_TMD_COMPRESS_BLOSC2, HS_TMD_COMPRESS_NONE })
		{
			for (const EHsTmdMagic eMagic : { EHsTmdMagic::Mk1, EHsTmdMagic::Mk2 })
			{
				HsTmdSaveOption	option;
				option.nCompress	= nCompress;
				option.eMagic		= eMagic;
				const std::string	strPath	= ToUtf8(g_dir / "save.tmd");
				HS_CHECK(HsSaveTmd(data, strPath.c_str(), option) == EHsSaveResult::Ok);
				CHsDataMF	again;
				HS_CHECK(again.Load(strPath.c_str()) == EHsLoadResult::Ok);
				HS_CHECK(again.IsGrouped() == (nCompress == HS_TMD_COMPRESS_BLOSC2) && SameValues(again, data));
				HS_CHECK(!again.IsGrouped() || again.GetGroupCount() == data.GetGroupCount());
			}
		}
		// 範囲を切り出した保存(グループのずれが負のものを含む)----------------------------------
		for (const int64_t nStart : { 1, 7, 123 })
		{
			HsTmdSaveOption	option;
			option.nCompress	= HS_TMD_COMPRESS_BLOSC2;
			option.nStart		= nStart;
			option.nEnd			= 301;
			const std::string	strPath	= ToUtf8(g_dir / "part.tmd");
			HS_CHECK(HsSaveTmd(data, strPath.c_str(), option) == EHsSaveResult::Ok);
			CHsDataMF	part;
			HS_CHECK(part.Load(strPath.c_str()) == EHsLoadResult::Ok && part.GetAbsSteps() == option.nEnd - nStart);
			bool	bSame	= part.GetChannels() == data.GetChannels();
			for (int c = 0; c < part.GetChannels() && bSame; ++c)
			{
				for (int64_t i = 0; i < part.GetAbsSteps() && bSame; ++i)
				{
					bSame = part.GetData(c, i, false) == data.GetData(c, nStart + i, false);
				}
			}
			HS_CHECK(bSame);
		}
		// 連結はグループのまま行う。空きが低い周波数の間隔の倍数なら、境目の1点の間隔を除いて、引き伸ばした結果と同じ
		CHsDataMF	a	= data;
		CHsDataMF	b	= flat;
		HS_CHECK(CHsDataEdit::CheckAppend(a, data).nDiff == 0);
		HS_CHECK(CHsDataEdit::Append(a, data, 100) == EHsEditResult::Ok && CHsDataEdit::Append(b, flat, 100) == EHsEditResult::Ok);
		HS_CHECK(a.IsGrouped() && a.GetAbsSteps() == b.GetAbsSteps() && a.GetAbsSteps() == data.GetAbsSteps() * 2 + 100);
		bool	bSame	= true;
		for (int c = 0; c < a.GetChannels(); ++c)
		{
			for (int64_t i = 0; i < a.GetAbsSteps(); ++i)
			{
				const bool	bEdge	= (i >= data.GetAbsSteps() && i < data.GetAbsSteps() + 5)
					|| (i >= data.GetAbsSteps() + 95 && i < data.GetAbsSteps() + 105);
				bSame = bSame && ((bEdge && !a.IsCommonAxisChannel(c)) || a.GetData(c, i, false) == b.GetData(c, i, false));
			}
		}
		HS_CHECK(bSame);
		// 周波数の変換は、引き伸ばした結果と同じ---------------------------------------------------
		a = data;
		b = flat;
		HS_CHECK(CHsDataEdit::ChangeFreq(a, 50.0f) == EHsEditResult::Ok && CHsDataEdit::ChangeFreq(b, 50.0f) == EHsEditResult::Ok);
		HS_CHECK(SameValues(a, b));
		// 別のファイルのチャンネルをマージ---------------------------------------------------------
		file.clear();
		Add(file, "X", 100, 0, Ramp(0, 100));
		Add(file, "Y", 20, 0, Ramp(500, 20));
		const CHsDataMF	add	= ToData(Load(file));
		HS_CHECK(add.IsGrouped());
		a = data;
		b = flat;
		CHsDataMF	addFlat;
		HS_CHECK(addFlat.AssignExpanded(add) == EHsLoadResult::Ok);
		HS_CHECK(CHsDataEdit::Marge(a, add, 10, 0).eResult == EHsEditResult::Ok);
		HS_CHECK(CHsDataEdit::Marge(b, addFlat, 10, 0).eResult == EHsEditResult::Ok);
		HS_CHECK(a.GetChannels() == 5 && SameValues(a, b));
		// 1つの表のデータに、グループのデータを加える
		a = addFlat;
		HS_CHECK(CHsDataEdit::Marge(a, data, 0, 0).eResult == EHsEditResult::Ok && a.GetChannels() == 5);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestGroupImage
	// [機能]	グループのイメージの欄を書き換えたり切り詰めたりして、断ることと、異常終了しないことを確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	範囲外の参照は ASan で調べる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestGroupImage()
	{
		HsMseedBytes	file;
		Add(file, "HHZ", 100, 0, Ramp(0, 100));
		Add(file, "BHZ", 40, 0, Ramp(0, 40));
		Add(file, "LHZ", 20, 0, Ramp(0, 20));
		const std::vector<uint8_t>	org		= Load(file).abImage;
		const size_t				nTop	= sizeof(HSS_TMD_HEADER) + 3 * sizeof(HSS_TMD_DATAINFO);
		const size_t				nLead	= 64 + 3 * 64 + 3 * 8;
		HS_CHECK(org.size() == nTop + nLead + (100 + 40 + 20) * 4);
		if (org.size() < nTop + nLead)
		{
			return;
		}
		const auto	Crc	= [&](std::vector<uint8_t>& ab)
		{
			std::memset(ab.data() + nTop + 20, 0, 4);
			const uint32_t	n	= HsCrc32(ab.data() + nTop, nLead);
			std::memcpy(ab.data() + nTop + 20, &n, sizeof(n));
		};
		const auto	Read	= [](const std::vector<uint8_t>& ab)
		{
			CHsDataMF			mf;
			const EHsLoadResult	eResult	= mf.LoadImage(ab.data(), static_cast<int64_t>(ab.size()), "a");
			if (eResult == EHsLoadResult::Ok)
			{
				// 全部の位置を読む
				for (int c = 0; c < mf.GetChannels(); ++c)
				{
					for (int64_t i = 0; i < mf.GetAbsSteps(); ++i)
					{
						mf.GetData(c, i, false);
					}
				}
				CHsDataMF	flat;
				flat.AssignExpanded(mf);
			}
			return eResult;
		};
		HS_CHECK(Read(org) == EHsLoadResult::Ok);
		// 欄ごとの改ざん。CRC は作り直す-----------------------------------------------------------
		const auto	Bad	= [&](size_t nPos, auto value, EHsLoadResult eExpect = EHsLoadResult::Corrupt)
		{
			std::vector<uint8_t>	ab	= org;
			std::memcpy(ab.data() + nPos, &value, sizeof(value));
			if (nPos != nTop + 20)
			{
				Crc(ab);
			}
			const EHsLoadResult	eResult	= Read(ab);
			HS_CHECK(eResult == eExpect);
			if (eResult != eExpect)
			{
				std::printf("pos=%zu result=%d\n", nPos, static_cast<int>(eResult));
			}
		};
		const size_t	nGroup	= nTop + 64;			// グループ表
		const size_t	nColumn	= nTop + 64 + 3 * 64;	// 列の表
		Bad(nTop, 'X');										// 識別の文字
		Bad(nTop + 4, uint16_t{ 0 });						// 版
		Bad(nTop + 4, uint16_t{ 2 });						// 版2はファイル(MK3)だけ
		Bad(nTop + 4, uint16_t{ 3 }, EHsLoadResult::Unsupported);
		Bad(nTop + 6, uint16_t{ 63 });						// 構造体の大きさ
		for (const uint32_t n : { 0u, 1u, 2u, 4u, 65535u, 0xFFFFFFFFu })
		{
			Bad(nTop + 8, n);								// グループの数
			Bad(nTop + 12, n);								// 列の数
		}
		Bad(nTop + 16, uint32_t{ 1 });						// 索引の数
		Bad(nTop + 20, uint32_t{ 0 });						// CRC
		Bad(nTop + 24, uint32_t{ 1 });						// 予約
		for (const uint64_t n : { uint64_t{ 0 }, uint64_t{ 99 }, uint64_t{ 101 }, uint64_t{ 1 } << 40, ~uint64_t{ 0 } })
		{
			Bad(nGroup, n);									// 行数
		}
		Bad(nGroup + 8, int64_t{ 1000000000 });				// ずれ(行0が位置0より後)
		Bad(nGroup + 8, INT64_MIN);
		for (const double d : { 0.0, -1.0, 1000.0, std::nan(""), HUGE_VAL, 1.0e-300 })
		{
			Bad(nGroup + 64 + 16, d);						// 周波数
		}
		Bad(nGroup + 24, int8_t{ -1 });						// 単位
		Bad(nGroup + 24, int8_t{ 8 });
		Bad(nGroup + 25, uint8_t{ 1 });						// 予約
		Bad(nGroup + 28, uint32_t{ 0 });					// 列の数
		Bad(nGroup + 28, uint32_t{ 2 });
		Bad(nGroup + 32, uint32_t{ 0 });					// 1行の大きさ
		Bad(nGroup + 32, uint32_t{ 8 });
		Bad(nGroup + 36, uint32_t{ 0 });					// 行ブロックの行数
		Bad(nGroup + 40, uint32_t{ 1 });					// 予約
		for (const uint8_t n : { 0, 1, 2, 3, 8, 255 })
		{
			Bad(nColumn, n);								// 幅
		}
		Bad(nColumn + 1, uint8_t{ 33 });					// 有効ビット数
		Bad(nColumn + 2, uint16_t{ 1 });					// グループの番号
		Bad(nColumn + 4, uint32_t{ 1 });					// 同じチャンネルが2回
		Bad(nColumn + 4, uint32_t{ 3 });					// 範囲外
		Bad(offsetof(HSS_TMD_HEADER, dwStepNum), uint32_t{ 101 });
		Bad(offsetof(HSS_TMD_HEADER, dwStepNum), uint32_t{ 0 });
		Bad(offsetof(HSS_TMD_HEADER, dwStepSize), uint32_t{ 16 });
		Bad(offsetof(HSS_TMD_HEADER, fSmpRate), 50.0f);
		Bad(offsetof(HSS_TMD_HEADER, cSmpRateType), int8_t{ 2 });
		Bad(offsetof(HSS_TMD_HEADER, nType), int32_t{ 4 });
		// 切り詰めと余分
		for (size_t nKeep = 0; nKeep < org.size(); nKeep += nKeep < nTop + nLead ? 1 : 7)
		{
			HS_CHECK(Read(std::vector<uint8_t>(org.begin(), org.begin() + static_cast<std::ptrdiff_t>(nKeep)))
				!= EHsLoadResult::Ok);
		}
		std::vector<uint8_t>	longer	= org;
		longer.push_back(0);
		HS_CHECK(Read(longer) == EHsLoadResult::Corrupt);
		// 1byte の書換え(CRC を作り直すものと、そのままのもの)
		for (size_t nPos = 0; nPos < nTop + nLead; ++nPos)
		{
			for (const uint8_t nFlip : { 0x01, 0x80, 0xFF })
			{
				std::vector<uint8_t>	ab	= org;
				ab[nPos] ^= nFlip;
				Read(ab);
				Crc(ab);
				Read(ab);
			}
		}
		// ファイルに書いたものは、未知の形式として断る
		Write(g_dir / "image.tmd", org);
		CHsDataMF	mf;
		HS_CHECK(mf.Load(ToUtf8(g_dir / "image.tmd").c_str()) == EHsLoadResult::Corrupt);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MakeMany
	// [機能]	多くのチャンネル、周波数、途切れのあるファイルを作る
	// [引数]	なし
	// [戻値]	ファイルの内容
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	HsMseedBytes MakeMany()
	{
		HsMseedBytes	file;
		for (int i = 0; i < 600; ++i)
		{
			HsMseedSpec	spec;
			spec.strSta		= "S" + std::to_string(i % 300);
			spec.strCha		= i < 300 ? "BHZ" : "BHN";
			spec.nFactor	= i % 3 == 0 ? 100 : i % 3 == 1 ? 40 : 20;
			spec.nEncoding	= i % 7 == 0 ? 4 : i % 11 == 0 ? 5 : 10 + i % 2;
			spec.nTimeUs	= BASE_US + (i % 13) * 70000;
			HsMseedStream(file, spec, Wave(200 + i % 50));
			spec.nTimeUs	+= 20000000;
			HsMseedStream(file, spec, Wave(100));
		}
		return file;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestThreads
	// [機能]	スレッド数によらず同じ結果になることと、進捗での中止を確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestThreads()
	{
		const HsMseedBytes	file	= MakeMany();
		const Loaded		one		= Load(file, 1);
		HS_CHECK(one.eResult == EHsImportResult::Ok && one.aCh.size() == 600);
		for (const int nThreads : { 2, 8, 0 })
		{
			const Loaded	data	= Load(file, nThreads);
			HS_CHECK(data.eResult == EHsImportResult::Ok && data.abImage == one.abImage);
		}
		for (const int nThreads : { 1, 8 })
		{
			Progress	count;
			HS_CHECK(Load(file, nThreads, &count).eResult == EHsImportResult::Ok && count.nCount > 1);
			for (const int nStop : { 1, count.nCount / 4 + 1, count.nCount / 2 + 1 })
			{
				Progress	stop;
				stop.nStop = nStop;
				HS_CHECK(Load(file, nThreads, &stop).eResult == EHsImportResult::Canceled);
			}
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SameData
	// [機能]	2つのデータの全チャンネル・全位置の値が同じかを調べる
	// [引数]	a, b	: データ
	// [戻値]	true:同じ
	// [備考]	遅れの補正のあり、なしを含む
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool SameData(const CHsDataMF& a, const CHsDataMF& b)
	{
		if (a.GetChannels() != b.GetChannels() || a.GetAbsSteps() != b.GetAbsSteps() || a.GetSteps() != b.GetSteps()
			|| a.GetRate() != b.GetRate() || a.GetRateType() != b.GetRateType())
		{
			return false;
		}
		constexpr int64_t	BLOCK	= 1 << 16;
		std::vector<double>	va(BLOCK);
		std::vector<double>	vb(BLOCK);
		for (int ch = 0; ch < a.GetChannels(); ++ch)
		{
			for (const bool bCorrect : { false, true })
			{
				for (int64_t nTop = 0; nTop < a.GetAbsSteps(); nTop += BLOCK)
				{
					const int64_t	nCount	= std::min(BLOCK, a.GetAbsSteps() - nTop);
					a.ReadValues(ch, nTop, nCount, va.data(), bCorrect);
					b.ReadValues(ch, nTop, nCount, vb.data(), bCorrect);
					if (std::memcmp(va.data(), vb.data(), static_cast<size_t>(nCount) * sizeof(double)) != 0)
					{
						return false;
					}
				}
			}
		}
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CheckSparse
	// [機能]	欠測の塊を省いて読んだ結果が、省かずに読んだ結果と同じになることを調べる
	// [引数]	file	: ファイルの内容
	//			bSparse	: true:塊を省くはず、false:今と同じイメージになるはず
	//			nGroups	: 省くときのグループの数。0 は調べない
	// [戻値]	なし
	// [備考]	スレッド数を変えても同じイメージになることも調べる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void CheckSparse(const HsMseedBytes& file, bool bSparse, int nGroups = 0)
	{
		g_bSparse = false;
		const Loaded	dense	= Load(file, 1);
		g_bSparse = true;
		const Loaded	one		= Load(file, 1);
		HS_CHECK(dense.eResult == EHsImportResult::Ok && one.eResult == EHsImportResult::Ok);
		if (dense.eResult != EHsImportResult::Ok || one.eResult != EHsImportResult::Ok)
		{
			return;
		}
		for (const int nThreads : { 2, 8 })
		{
			HS_CHECK(Load(file, nThreads).abImage == one.abImage);
		}
		const CHsDataMF	a	= ToData(dense);
		const CHsDataMF	b	= ToData(one);
		HS_CHECK(!a.IsSparse() && b.IsSparse() == bSparse);
		if (!bSparse)
		{
			HS_CHECK(one.abImage == dense.abImage);
			return;
		}
		HS_CHECK(b.GetRawSize() < a.GetRawSize() && b.GetDenseSize() >= a.GetRawSize());
		HS_CHECK(nGroups == 0 || b.GetGroupCount() == nGroups);
		// チャンネル情報とヘッダーは同じ。違うのはデータ部の形式だけ
		HS_CHECK(one.aCh.size() == dense.aCh.size()
			&& std::memcmp(one.aCh.data(), dense.aCh.data(), one.aCh.size() * sizeof(HSS_TMD_DATAINFO)) == 0);
		HSS_TMD_HEADER	header	= dense.header;
		header.nType	= one.header.nType;
		HS_CHECK(std::memcmp(&header, &one.header, sizeof(header)) == 0);
		HS_CHECK(SameData(a, b));
		CHsDataMF	c	= b;
		HS_CHECK(c.MakeDense() == EHsLoadResult::Ok && !c.IsSparse() && SameData(a, c));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestSparse
	// [機能]	長い欠測のあるファイルと、欠測の塊を省く条件を調べる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	時刻は BASE_US からのマイクロ秒。100Hz の1塊(4096行)は 40.96秒
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestSparse()
	{
		constexpr int64_t	HOUR	= 3600LL * 1000000;
		constexpr int64_t	CHUNK	= 40'960'000;		// 100Hz の1塊の時間 [us]
		// 周波数が1つ。全部のチャンネルが同じ欠測と、違う欠測
		{
			HsMseedBytes	same;
			HsMseedBytes	each;
			for (int c = 0; c < 3; ++c)
			{
				const std::string	name	= "C" + std::to_string(c);
				Add(same, name, 100, 0, Ramp(c, 1000));
				Add(same, name, 100, 2 * HOUR + 1'230'000, Ramp(c + 7, 5000));
				Add(each, name, 100, 0, Ramp(c, 1000));
				Add(each, name, 100, (c + 1) * HOUR, Ramp(c + 7, 5000));
				Add(each, name, 100, 4 * HOUR, Ramp(c, 10));
			}
			CheckSparse(same, true, 1);
			CheckSparse(each, true, 3);
		}
		// 塊の途中で始まり終わるレコードと、重なり(後のレコードの値になる)
		{
			HsMseedBytes	file;
			Add(file, "A", 100, CHUNK - 500'000, Ramp(0, 100));
			Add(file, "A", 100, 3 * CHUNK - 10'000, Ramp(1000, 4098));
			Add(file, "A", 100, 100 * CHUNK - 3'000'000, Ramp(5000, 700));
			Add(file, "A", 100, 100 * CHUNK - 2'000'000, Ramp(9000, 700));		// 重なり
			Add(file, "A", 100, 3 * CHUNK + 500'000, Ramp(2000, 50));			// 前に書いた所へ戻る
			Add(file, "B", 100, 0, Ramp(0, 10));
			Add(file, "B", 100, 100 * CHUNK + 50'000'000, Ramp(3, 10));
			CheckSparse(file, true, 2);
		}
		// 周波数が複数。位相の違いと、低い周波数だけの欠測
		{
			HsMseedBytes	file;
			Add(file, "HHZ", 100, 0, Ramp(0, 3000));
			Add(file, "HHZ", 100, 3 * HOUR, Ramp(0, 3000));
			Add(file, "BHZ", 40, 3'000, Ramp(0, 800));
			Add(file, "BHZ", 40, HOUR + 3'000, Ramp(5, 800));
			Add(file, "BHN", 40, 3'000, Ramp(9, 800));
			Add(file, "BHN", 40, HOUR + 3'000, Ramp(2, 800));
			Add(file, "LHZ", 1, 500'000, Ramp(0, 20));
			Add(file, "LHZ", 1, 3 * HOUR, Ramp(0, 20));
			Add(file, "FUL", 100, 0, Ramp(0, 10));
			for (int i = 0; i < 1100; ++i)
			{
				Add(file, "FUL", 100, i * 10'000'000LL, Ramp(i, 1000));		// 欠測なし
			}
			CheckSparse(file, true);
		}
		// 減る大きさが 1MB ちょうどと、1塊足りないもの
		for (const int nChunks : { 66, 65 })
		{
			HsMseedBytes	file;
			Add(file, "A", 100, 0, Ramp(0, 10));
			Add(file, "A", 100, nChunks * CHUNK, Ramp(0, 10));
			CheckSparse(file, nChunks == 66);
		}
		// 減る大きさが 10% ちょうどと、1塊足りないもの。1000塊の中の 101塊か 100塊の欠測
		for (const int nGap : { 101, 100 })
		{
			HsMseedBytes	file;
			Add(file, "A", 100, 0, Ramp(0, 500 * 4096));
			Add(file, "A", 100, (500 + nGap) * CHUNK, Ramp(7, (500 - nGap) * 4096));
			CheckSparse(file, nGap == 101);
		}
		// 復号できないレコードがあっても同じ
		{
			HsMseedBytes	file;
			HsMseedSpec		spec;
			spec.nTimeUs	= BASE_US;
			spec.strCha		= "BAD";
			spec.nEncoding	= 11;
			HsMseedStream(file, spec, Ramp(0, 3000));
			const size_t	nBad	= 512 + 128 + 64;		// 2つ目のレコードのフレーム
			file[nBad] ^= 0xff;
			spec.nTimeUs	= BASE_US + 2 * HOUR;
			HsMseedStream(file, spec, Ramp(0, 3000));
			CheckSparse(file, true, 1);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestDamage
	// [機能]	1byte の書換えと切り詰めをしたファイルを読んで、異常終了しないことを確かめる
	// [引数]	nRandom	: 書換えの回数
	// [戻値]	なし
	// [備考]	乱数の種は固定。範囲外の参照は ASan で調べる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestDamage(int nRandom)
	{
		HsMseedBytes	org;
		for (const int nEnc : { 1, 3, 4, 5, 10, 11 })
		{
			HsMseedSpec	spec;
			spec.nTimeUs	= BASE_US;
			spec.strCha		= "C" + std::to_string(nEnc);
			spec.nEncoding	= nEnc;
			spec.bBigData	= nEnc != 10;
			spec.bBigHeader	= nEnc != 4;
			spec.fRate100	= nEnc == 3 ? 100.0f : 0.0f;
			spec.nExp		= 8;
			HsMseedStream(org, spec, nEnc == 1 ? Ramp(0, 150) : Wave(150));
		}
		uint32_t	nSeed	= 12345;
		const auto	Random	= [&nSeed](size_t n)
		{
			nSeed = nSeed * 1103515245u + 12345u;
			return static_cast<size_t>(nSeed >> 8) % n;
		};
		int	nOk	= 0;
		int	nNg	= 0;
		const auto	Try	= [&](const HsMseedBytes& file)
		{
			const Loaded	data	= Load(file, 2);
			++(data.eResult == EHsImportResult::Ok ? nOk : nNg);
			if (data.eResult == EHsImportResult::Ok)
			{
				CHsDataMF	mf;
				HS_CHECK(mf.LoadImage(data.abImage.data(), static_cast<int64_t>(data.abImage.size()), "a") == EHsLoadResult::Ok);
			}
		};
		SetCfg("[SETTING]\nMaxSizeMB=16\n");
		for (int i = 0; i < nRandom; ++i)
		{
			HsMseedBytes	file	= org;
			// 4回に3回は、どれかのレコードのヘッダーとブロケットを書き換える
			const size_t	nPos	= i % 4 != 3 ? std::min(Random(org.size() / 256) * 256 + Random(80), org.size() - 1)
												: Random(org.size());
			static constexpr uint8_t	FILL[]	= { 0, 1, 2, 0x7F, 0x80, 0xFF, ' ', '9' };
			file[nPos] = i % 2 == 0 ? FILL[Random(sizeof(FILL))] : static_cast<uint8_t>(file[nPos] ^ (1u << Random(8)));
			if (i % 10 == 9)
			{
				file.resize(Random(file.size()));
			}
			Try(file);
		}
		for (size_t nKeep = 0; nKeep < org.size(); nKeep += 97)
		{
			Try(HsMseedBytes(org.begin(), org.begin() + static_cast<std::ptrdiff_t>(nKeep)));
		}
		SetCfg("");
		std::printf("damage: ok=%d rejected=%d\n", nOk, nNg);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	main
// [機能]	miniSEED の取込みの試験を実行する
// [引数]	argc, argv	: 壊したファイルの書換えの回数(省略は 600)
// [戻値]	0:全部成功、1:失敗がある
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int main(int argc, char** argv)
{
	g_dir		= fs::temp_directory_path() / HsTestTempName(u8"hs_mseed_test_");
	g_strCfg	= ToUtf8(g_dir / "cfg");
	std::error_code	ec;
	fs::remove_all(g_dir, ec);
	fs::create_directories(g_dir / "cfg");
	TestEncodings();
	TestNames();
	TestAxis();
	TestBroken();
	TestCfg();
	TestGroups();
	TestManyGroups();
	TestRandomGroups();
	TestGroupUse();
	TestGroupImage();
	TestThreads();
	TestSparse();
	TestDamage(argc > 1 ? std::atoi(argv[1]) : 600);
	fs::remove_all(g_dir, ec);
	std::printf("%d checks, %d failed\n", g_nHsTestCount, g_nHsTestFail);
	return g_nHsTestFail == 0 ? 0 : 1;
}
