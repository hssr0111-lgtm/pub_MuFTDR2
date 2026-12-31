//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	test_edit.cpp
//	目的		:	結合、編集、読み取り線の自動追加の試験。旧コードの出力(golden_save/)があれば照合する
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <iterator>
#include <map>
#include <system_error>
#include <vector>

#include "core/HsAnalTable.h"
#include "core/HsAutoLine.h"
#include "core/HsStatAnal.h"
#include "lib/HsMeas/HsDataEdit.h"
#include "lib/HsMeas/HsSaveTmd.h"
#include "lib/base/HsConv.h"
#include "HsTest.h"
#include "HsTestAutoLine.h"
#include "HsTestGolden.h"
#include "HsTestTmd.h"

namespace
{
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Load
	// [機能]	TMDを読み込む
	// [引数]	data	: 読み込み先
	//			path	: ファイル
	// [戻値]	true:成功、false:失敗
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool Load(CHsDataMF& data, const fs::path& path)
	{
		return data.Load(U8(path).c_str()) == EHsLoadResult::Ok;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Snapshot
	// [機能]	データが変わっていないかを比べるための文字列を作る
	// [引数]	data	: 対象のデータ
	// [戻値]	生の値、チャンネル数、ステップ数、1ステップの大きさ、サンプリング、タグ名を連ねた文字列
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string Snapshot(const CHsDataMF& data)
	{
		std::string	str(reinterpret_cast<const char*>(data.GetRawData()), static_cast<size_t>(data.GetRawSize()));
		str += "|" + std::to_string(data.GetChannels()) + "," + std::to_string(data.GetAbsSteps()) + ","
			+ std::to_string(data.GetStepSize()) + "," + std::to_string(data.GetRate());
		for (int i = 0; i < data.GetChannels(); ++i)
		{
			str += data.GetChannel(i).GetTagName().GetData();
		}
		return str;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Positions
	// [機能]	読み取り線の位置をコンマで区切った文字列にする
	// [引数]	lines	: 読み取り線
	// [戻値]	位置の一覧。順は保つ
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string Positions(const CHsReadLine& lines)
	{
		std::string	str;
		for (int64_t i = 0; i < lines.GetSize(); ++i)
		{
			str += (i ? "," : "") + std::to_string(lines.GetAt(i));
		}
		return str;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MakeData
	// [機能]	U16 の試験データを作って読み込む
	// [引数]	data	: 読み込み先
	//			dir		: 一時ファイルを作るフォルダー
	//			tags	: チャンネルのタグ名
	//			nSteps	: ステップ数
	//			func	: 値を作る関数。引数は先頭からの通し番号(ステップ順、その中はチャンネル順)
	// [戻値]	true:成功、false:失敗
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool MakeData(CHsDataMF& data, const fs::path& dir, const std::vector<std::string>& tags, int nSteps,
		uint16_t (*func)(int))
	{
		std::vector<HSS_TMD_DATAINFO>	info;
		for (const std::string& tag : tags)
		{
			info.push_back(HsTestInfo(tag.c_str(), 0.0f, 65535.0f));
		}
		std::vector<uint16_t>	values;
		for (int i = 0; i < nSteps * static_cast<int>(tags.size()); ++i)
		{
			values.push_back(func(i));
		}
		return HsTestLoadU16(data, dir, info, values);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Ramp
	// [機能]	通し番号をそのまま値にする
	// [引数]	i	: 通し番号
	// [戻値]	値
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	uint16_t Ramp(int i)	{ return static_cast<uint16_t>(i);					}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Toggle
	// [機能]	0 と 100 を交互にする
	// [引数]	i	: 通し番号
	// [戻値]	奇数番は 100、偶数番は 0
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	uint16_t Toggle(int i)	{ return static_cast<uint16_t>(i % 2 ? 100 : 0);	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CheckSaved
	// [機能]	保存して読み直し、内容が一致することを確かめる
	// [引数]	data	: 対象のデータ
	//			dir		: 一時ファイルを作るフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void CheckSaved(CHsDataMF& data, const fs::path& dir)
	{
		const fs::path	path	= dir / "saved.tmd";
		HsTmdSaveOption	option;
		option.eMagic = data.GetMagicType();
		HS_CHECK(HsSaveTmd(data, U8(path).c_str(), option) == EHsSaveResult::Ok);
		CHsDataMF	read;
		HS_CHECK(Load(read, path));
		const std::string	diff	= Diff(data, read);
		HS_CHECK(diff.empty());
		if (!diff.empty())
		{
			std::printf("  saved: %s\n", diff.c_str());
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestEditFailures
	// [機能]	結合と編集の、中止、不正な指定、続けた操作を確かめる
	// [引数]	dir	: 一時ファイルを作るフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestEditFailures(const fs::path& dir)
	{
		// データの作成-----------------------------------------------------------------------------
		CHsDataMF	data, other, rate;
		HS_CHECK(MakeData(data, dir, { "A", "B" }, 150, Ramp));
		HS_CHECK(MakeData(other, dir, { "C", "A" }, 100, Ramp));
		rate = other;
		HS_CHECK(rate.ChangeSamplingRate(HS_TMD_TIME_SEC, 20.0f));
		const std::string	keep	= Snapshot(data);

		// 中止では変えない。何回目の通知で中止しても同じ-------------------------------------------
		for (int nAfter : { 0, 1, 3, 100 })
		{
			const auto	Try	= [&](auto func)
			{
				CHsDataMF	work	= data;
				Cancel		cancel(nAfter);
				const EHsEditResult	e	= func(work, cancel);
				HS_CHECK(e == EHsEditResult::Ok || (e == EHsEditResult::Canceled && Snapshot(work) == keep));
				HS_CHECK(nAfter > 1 || e == EHsEditResult::Canceled || Snapshot(work) != keep);
			};
			Try([&](CHsDataMF& d, Cancel& c) { return CHsDataEdit::ChangeFreq(d, 20.0f, &c); });
			Try([&](CHsDataMF& d, Cancel& c) { return CHsDataEdit::Marge(d, other, 0, 0, &c).eResult; });
			Try([&](CHsDataMF& d, Cancel& c) { return CHsDataEdit::Marge(d, rate, 0, 0, &c).eResult; });
			Try([&](CHsDataMF& d, Cancel& c) { return CHsDataEdit::Append(d, data, 3, &c); });
			Try([&](CHsDataMF& d, Cancel& c) { return CHsDataEdit::InsertChannels(d, 0, HS_TMD_TYPE_U16, 2, &c); });
			Try([&](CHsDataMF& d, Cancel& c) { return CHsDataEdit::AppendBlank(d, 20000000, &c); });	// 数回に分かれる量
			Try([&](CHsDataMF& d, Cancel& c) { return CHsDataEdit::DeleteRange(d, 10, 20, &c); });
			Try([&](CHsDataMF& d, Cancel& c) { return CHsDataEdit::RemoveNoData(d, 0, 50.0, nullptr, &c); });
		}
		{
			CHsDataMF	work	= data;
			Cancel		cancel(0);
			HS_CHECK(CHsDataEdit::AppendBlank(work, 5, &cancel) == EHsEditResult::Canceled && Snapshot(work) == keep);
		}

		// 過大な指定は確保の前にエラー-------------------------------------------------------------
		CHsDataMF	work	= data;
		HS_CHECK(CHsDataEdit::AppendBlank(work, HS_EDIT_MAX_STEPS) == EHsEditResult::TooLarge);
		HS_CHECK(CHsDataEdit::AppendBlank(work, INT64_MAX) == EHsEditResult::TooLarge);
		HS_CHECK(CHsDataEdit::AppendBlank(work, -1) == EHsEditResult::BadArgument);
		HS_CHECK(CHsDataEdit::AppendBlank(work, 0) == EHsEditResult::NothingToDo);
		HS_CHECK(CHsDataEdit::Append(work, data, INT64_MAX) == EHsEditResult::TooLarge);
		HS_CHECK(CHsDataEdit::Append(work, data, HS_EDIT_MAX_STEPS - 100) == EHsEditResult::TooLarge);
		HS_CHECK(CHsDataEdit::Append(work, data, -1) == EHsEditResult::BadArgument);
		HS_CHECK(CHsDataEdit::ChangeFreq(work, 1.0e30f) == EHsEditResult::TooLarge);
		HS_CHECK(CHsDataEdit::ChangeFreq(work, 0.0f) == EHsEditResult::BadArgument);
		HS_CHECK(CHsDataEdit::ChangeFreq(work, 1.0e-6f) == EHsEditResult::BadArgument);	// 0点になる
		HS_CHECK(CHsDataEdit::InsertChannels(work, 0, HS_TMD_TYPE_U16, 1000) == EHsEditResult::BadArgument);
		HS_CHECK(CHsDataEdit::InsertChannels(work, 0, HS_TMD_TYPE_B8, 8) == EHsEditResult::BadArgument);
		HS_CHECK(CHsDataEdit::DeleteRange(work, 10, 150) == EHsEditResult::OutOfRange);
		HS_CHECK(CHsDataEdit::RemoveNoData(work, 2, 0.0) == EHsEditResult::BadArgument);
		int64_t	nRemoved	= -1;
		HS_CHECK(CHsDataEdit::RemoveNoData(work, 0, 1.0e9, &nRemoved) == EHsEditResult::AllRemoved && nRemoved == 0);
		HS_CHECK(CHsDataEdit::Marge(work, other, 150, 0).eResult == EHsEditResult::OutOfRange);
		HS_CHECK(CHsDataEdit::Marge(work, other, 0, -1).eResult == EHsEditResult::OutOfRange);
		HS_CHECK(CHsDataEdit::Marge(work, data, 0, 0).eResult == EHsEditResult::NothingToDo);
		HS_CHECK(CHsDataEdit::Append(work, other, 0) == EHsEditResult::Incompatible);
		HS_CHECK(Snapshot(work) == keep);

		// 欠測除去の読み取り線。除いた行(0～49)の線は消し、残りは前へ。並びは保つ------------------
		{
			const auto	Make	= [](std::initializer_list<int64_t> list)
			{
				CHsInt64Array	an;
				for (const int64_t n : list)
				{
					an.Add(n);
				}
				return an;
			};
			const auto	Text	= [](const CHsInt64Array& an)
			{
				std::string	str;
				for (int64_t i = 0; i < an.GetSize(); ++i)
				{
					str += (i ? "," : "") + std::to_string(an[i]);
				}
				return str;
			};
			const std::string	strOrg	= "149,0,50,49,51,150,50,10";
			const auto			Remove	= [&](double dThreshold, EHsEditResult eWant, const std::string& strWant, Cancel* pCancel)
			{
				CHsDataMF		copy	= work;
				CHsInt64Array	an		= Make({ 149, 0, 50, 49, 51, 150, 50, 10 });
				HS_CHECK(CHsDataEdit::RemoveNoData(copy, 0, dThreshold, nullptr, pCancel, &an) == eWant);
				HS_CHECK(Text(an) == strWant);
			};
			Remove(99.0, EHsEditResult::Ok, "99,0,1,100,0", nullptr);
			Remove(-1.0, EHsEditResult::Ok, strOrg, nullptr);
			Remove(1.0e9, EHsEditResult::AllRemoved, strOrg, nullptr);
			Cancel	cancel(1);
			Remove(99.0, EHsEditResult::Canceled, strOrg, &cancel);
		}

		// 200点未満の欠測除去。各操作の結果は、保存して読み直しても同じ----------------------------
		HS_CHECK(CHsDataEdit::RemoveNoData(work, 0, 99.0, &nRemoved) == EHsEditResult::Ok && nRemoved == 50
			&& work.GetAbsSteps() == 100 && work.GetData(0, 0) == 100.0);
		CheckSaved(work, dir);
		HsMargeResult	marge	= CHsDataEdit::Marge(work, rate, 0, 0);
		HS_CHECK(marge.eResult == EHsEditResult::Ok && marge.nAdded == 1 && marge.nSameTag == 1 && marge.bRateConverted);
		CheckSaved(work, dir);
		HS_CHECK(CHsDataEdit::AppendBlank(work, 7) == EHsEditResult::Ok && work.GetAbsSteps() == 107);
		CheckSaved(work, dir);
		HS_CHECK(CHsDataEdit::Append(work, work, 2) == EHsEditResult::Ok && work.GetAbsSteps() == 216);
		CheckSaved(work, dir);
		HS_CHECK(CHsDataEdit::InsertChannels(work, 0, HS_TMD_TYPE_R64, 1) == EHsEditResult::Ok && work.GetChannels() == 4);
		CheckSaved(work, dir);
		HS_CHECK(CHsDataEdit::DeleteRange(work, 1, 100) == EHsEditResult::Ok && work.GetAbsSteps() == 116);
		CheckSaved(work, dir);
		HS_CHECK(CHsDataEdit::ChangeFreq(work, 25.0f) == EHsEditResult::Ok && work.GetAbsSteps() == 289);
		CheckSaved(work, dir);

		// 接点の組の途中には挿入できない-----------------------------------------------------------
		HSS_TMD_DATAINFO	bit	= HsTestInfo("X");
		bit.cDataType = HS_TMD_TYPE_B8;
		CHsScaleDataArray	add;
		for (int i = 0; i < 8; ++i)
		{
			add.Add(CHsScaleData(bit, false));
		}
		CHsDataMF	bits;
		HS_CHECK(bits.AssignAppended(data, add) == EHsLoadResult::Ok);
		const std::string	bitKeep	= Snapshot(bits);
		for (int nAfter = 2; nAfter < 9; ++nAfter)
		{
			HS_CHECK(CHsDataEdit::InsertChannels(bits, nAfter, HS_TMD_TYPE_U16, 1) == EHsEditResult::SplitBitGroup);
		}
		HS_CHECK(Snapshot(bits) == bitKeep);
		HS_CHECK(CHsDataEdit::InsertChannels(bits, 1, HS_TMD_TYPE_U16, 1) == EHsEditResult::Ok);
		HS_CHECK(CHsDataEdit::InsertChannels(bits, 100, HS_TMD_TYPE_U16, 1) == EHsEditResult::Ok && bits.GetChannels() == 12);
		CheckSaved(bits, dir);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CheckDelayDelete
	// [機能]	遅れのあるデータの範囲の削除を確かめる。画面で読める値の列から、選んだ区間を抜いたものになる
	// [引数]	org		: 元のデータ
	//			nStart	: 削除する最初の位置
	//			nEnd	: 削除する最後の位置(含む)
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void CheckDelayDelete(const CHsDataMF& org, int64_t nStart, int64_t nEnd)
	{
		// 削除を実行して大きさを確かめる-----------------------------------------------------------
		const int64_t	n		= nEnd - nStart + 1;
		CHsDataMF		work	= org;
		HS_CHECK(CHsDataEdit::DeleteRange(work, nStart, nEnd) == EHsEditResult::Ok);
		HS_CHECK(work.GetAbsSteps() == org.GetAbsSteps() - n && work.GetSteps() == org.GetSteps() - n);
		int	nBad		= 0;
		int	nCompared	= 0;
		// 全チャンネルの値を照合する---------------------------------------------------------------
		for (int ch = 0; ch < org.GetChannels(); ++ch)
		{
			const int64_t	nOff	= org.GetDelaySteps(ch);
			for (int64_t p = 0; p < work.GetSteps(); ++p)
			{
				// 読む行 p + 遅れ が 0 より前の点は、最後の行を読むので比べない
				if (p + nOff >= 0)
				{
					nBad += work.GetData(ch, p) != org.GetData(ch, p < nStart ? p : p + n);
					++nCompared;
				}
			}
			// 比べない点も含めて、行は式のとおり
			for (int64_t r = 0; r < work.GetAbsSteps(); ++r)
			{
				nBad += work.GetData(ch, r, false) != org.GetData(ch, r < nStart + nOff ? r : r + n, false);
			}
		}
		HS_CHECK(nBad == 0 && nCompared > 0);
		if (nBad)
		{
			std::printf("  delete %lld-%lld: %d differ\n", static_cast<long long>(nStart), static_cast<long long>(nEnd), nBad);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestDelayDelete
	// [機能]	遅れのあるデータ(数値と接点)の範囲の削除を確かめる
	// [引数]	dir	: 一時ファイルを作るフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestDelayDelete(const fs::path& dir)
	{
		// 数値と接点のデータ-----------------------------------------------------------------------
		CHsDataMF	data;
		HS_CHECK(MakeData(data, dir, { "A", "B", "C", "D" }, 100, Ramp));
		// 接点16本が1語を使う。残りの語はどのチャンネルにも属さない
		std::vector<HSS_TMD_DATAINFO>	info;
		std::vector<uint16_t>			values;
		for (int i = 0; i < 16; ++i)
		{
			info.push_back(HsTestInfo(("b" + std::to_string(i)).c_str()));
			info.back().cDataType = HS_TMD_TYPE_B16;
		}
		for (uint32_t i = 0; i < 100 * 16; ++i)
		{
			values.push_back(static_cast<uint16_t>((i * 2654435761u) >> 13));
		}
		CHsDataMF	bits;
		HS_CHECK(HsTestLoadU16(bits, dir, info, values) && bits.GetChannels() == 16 && bits.GetStepSize() == 32);

		// 遅れの秒数(10Hz): 正だけ、負だけ、混在
		const double	DELAY[][4]	= { { 0.5, 0.0, 0.2, 0.0 }, { -0.3, 0.0, -0.7, 0.0 }, { 0.5, -0.3, 0.0, 0.2 } };
		// 遅れの組と2種類のデータについて、区間を変えて照合する------------------------------------
		for (const auto& adDelay : DELAY)
		{
			for (CHsDataMF work : { data, bits })
			{
				for (int ch = 0; ch < 4; ++ch)
				{
					HS_CHECK(work.SetChannelDelay(ch, adDelay[ch]));
				}
				const int64_t	nSteps	= work.GetSteps();
				CheckDelayDelete(work, 0, 10);						// 左端
				CheckDelayDelete(work, 1, 4);						// 開始 + 負の遅れ が負
				CheckDelayDelete(work, 40, 60);						// 中央
				CheckDelayDelete(work, nSteps - 11, nSteps - 1);	// 右端
				CheckDelayDelete(work, 5, 90);						// 遅れより長い区間

				// 補正しないときは行ごと
				CHsDataMF	off		= work;
				CHsDataMF	rows	= work;
				for (int ch = 0; ch < 4; ++ch)
				{
					HS_CHECK(rows.SetChannelDelay(ch, 0.0));
				}
				HS_CHECK(CHsDataEdit::DeleteRange(off, 40, 60, nullptr, false) == EHsEditResult::Ok
					&& CHsDataEdit::DeleteRange(rows, 40, 60) == EHsEditResult::Ok && Snapshot(off) == Snapshot(rows));
				// 全チャンネルの遅れが0なら、補正の有無で同じ
				CHsDataMF	on		= rows;
				CHsDataMF	plain	= rows;
				HS_CHECK(CHsDataEdit::DeleteRange(on, 3, 9) == EHsEditResult::Ok
					&& CHsDataEdit::DeleteRange(plain, 3, 9, nullptr, false) == EHsEditResult::Ok && Snapshot(on) == Snapshot(plain));
				// 補正のときも、どのチャンネルにも属さないbyteは行ごと
				CHsDataMF	moved	= work;
				HS_CHECK(CHsDataEdit::DeleteRange(moved, 40, 60) == EHsEditResult::Ok);
				for (int64_t r = 0; work.GetStepSize() == 32 && r < moved.GetAbsSteps(); ++r)
				{
					HS_CHECK(std::memcmp(moved.GetRawData() + r * 32 + 2, off.GetRawData() + r * 32 + 2, 30) == 0);
				}

				// 中止ではデータを変えない---------------------------------------------------------
				for (int nAfter = 0; nAfter < 120; nAfter += 7)
				{
					CHsDataMF	copy	= work;
					Cancel		cancel(nAfter);
					const EHsEditResult	e	= CHsDataEdit::DeleteRange(copy, 40, 60, &cancel);
					HS_CHECK(e == EHsEditResult::Ok || (e == EHsEditResult::Canceled && Snapshot(copy) == Snapshot(work)));
				}
			}
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestDeleteRange
	// [機能]	範囲の削除の結果、不正な範囲、読み取り線の調整を確かめる。範囲は両端を含む
	// [引数]	dir	: 一時ファイルを作るフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestDeleteRange(const fs::path& dir)
	{
		// データと確認の手順-----------------------------------------------------------------------
		CHsDataMF	data;
		HS_CHECK(MakeData(data, dir, { "A", "B" }, 100, Ramp));		// 行 i の A は 2i
		const std::string	keep	= Snapshot(data);
		const auto	Result	= [&](CHsDataMF& work, int64_t nStart, int64_t nEnd, EHsEditResult eExpect)
		{
			HS_CHECK(CHsDataEdit::CheckDeleteRange(work, nStart, nEnd) == eExpect);
			const std::string	before	= Snapshot(work);
			HS_CHECK(CHsDataEdit::DeleteRange(work, nStart, nEnd) == eExpect);
			HS_CHECK(eExpect == EHsEditResult::Ok || Snapshot(work) == before);
		};
		// 範囲の位置ごとの結果---------------------------------------------------------------------
		CHsDataMF	work	= data;
		Result(work, 10, 20, EHsEditResult::Ok);
		HS_CHECK(work.GetAbsSteps() == 89 && work.GetData(0, 9) == 18.0 && work.GetData(0, 10) == 42.0);
		work = data;
		Result(work, 90, 99, EHsEditResult::Ok);		// 末尾まで
		HS_CHECK(work.GetAbsSteps() == 90 && work.GetData(0, 89) == 178.0);
		work = data;
		Result(work, 0, 98, EHsEditResult::Ok);
		HS_CHECK(work.GetAbsSteps() == 1 && work.GetData(0, 0) == 198.0);
		work = data;
		Result(work, 0, 99, EHsEditResult::AllRemoved);
		Result(work, 0, 100, EHsEditResult::OutOfRange);
		Result(work, 5, 5, EHsEditResult::OutOfRange);
		Result(work, 7, 3, EHsEditResult::OutOfRange);
		Result(work, -1, 3, EHsEditResult::OutOfRange);
		HS_CHECK(Snapshot(work) == keep);

		// 遅れ +5点と -3点。表示の点は 92----------------------------------------------------------
		HS_CHECK(work.SetChannelDelay(1, 0.5) && work.SetChannelDelay(0, -0.3) && work.GetSteps() == 92);
		Result(work, 0, 91, EHsEditResult::AllRemoved);
		Result(work, 0, 92, EHsEditResult::AllRemoved);
		CHsDataMF	delay	= work;
		Result(delay, 0, 90, EHsEditResult::Ok);
		HS_CHECK(delay.GetAbsSteps() == 9 && delay.GetSteps() == 1);
		delay = work;
		Result(delay, 10, 20, EHsEditResult::Ok);
		HS_CHECK(delay.GetAbsSteps() == 89 && delay.GetSteps() == 81);

		// 読み取り線。範囲内は消し、後ろは前へずらす。並びは保つ-----------------------------------
		CHsReadLine	lines;
		CHsInt64Array	aPos;
		for (const int64_t nPos : { 50, 9, 10, 15, 20, 21, 5 })
		{
			aPos.Add(nPos);
		}
		lines.Assign(std::move(aPos));
		lines.RemoveRange(10, 20);
		HS_CHECK(Positions(lines) == "39,9,10,5");
		lines.RemoveRange(0, 100);
		HS_CHECK(lines.GetSize() == 0);
		lines.RemoveRange(0, 1);
		HS_CHECK(lines.GetSize() == 0);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestShiftChannel
	// [機能]	チャンネルを挿入した後の、チャンネル番号の付け替えを確かめる
	// [引数]	dir	: 一時ファイルを作るフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestShiftChannel(const fs::path& dir)
	{
		// 番号の計算
		HS_CHECK(CHsDataEdit::InsertPos(-1, 3) == 0 && CHsDataEdit::InsertPos(-5, 3) == 0);
		HS_CHECK(CHsDataEdit::InsertPos(0, 3) == 1 && CHsDataEdit::InsertPos(2, 3) == 3 && CHsDataEdit::InsertPos(9, 3) == 3);
		HS_CHECK(HsShiftChannel(-1, 0, 2, 3) == -1 && HsShiftChannel(0, 0, 2, 3) == 2);
		HS_CHECK(HsShiftChannel(0, 1, 2, 3) == 0 && HsShiftChannel(1, 1, 2, 3) == 3 && HsShiftChannel(2, 1, 2, 3) == 4);
		HS_CHECK(HsShiftChannel(3, 1, 2, 3) == 5 && HsShiftChannel(59, 0, 2, 3) == 61);	// 対応するチャンネルがない番号
		HS_CHECK(HsShiftChannel(2, 3, 2, 3) == 2 && HsShiftChannel(3, 3, 2, 3) == 3);

		// 統計の結果の列は、挿入の後も同じチャンネル-----------------------------------------------
		CHsDataMF	data;
		HS_CHECK(MakeData(data, dir, { "A", "B", "C" }, 10, Ramp));
		CHsStatResult		stat;
		CHsStatSegmentArray	segments;
		segments.Add({ 0, 5 });
		HS_CHECK(HsCalcStat(data, segments, true, stat) == EHsAnalResult::Ok);
		HS_CHECK(stat.FindColumn(2) == 2 && stat.FindColumn(3) == -1 && stat.FindColumn(-1) == -1);
		stat.ShiftChannels(1, 2);
		HS_CHECK(stat.FindColumn(0) == 0 && stat.FindColumn(1) == -1 && stat.FindColumn(2) == -1);
		HS_CHECK(stat.FindColumn(3) == 1 && stat.FindColumn(4) == 2);
		CHsIntArray	select;
		select.Add(4);
		const std::string	str	= HsStatAllCopyText(stat, 1, 1, true, select).GetData();
		HS_CHECK(str.find("C\t") != std::string::npos && str.find("B\t") == std::string::npos);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestCondFiles
	// [機能]	読み取り線の自動追加の条件ファイルの読み書きを確かめる
	// [引数]	dir	: 一時ファイルを作るフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestCondFiles(const fs::path& dir)
	{
		// データと条件-----------------------------------------------------------------------------
		CHsDataMF	data;
		HS_CHECK(MakeData(data, dir, { "A", "B" }, 10, Ramp));
		const fs::path		path	= dir / "a.arc";
		const std::string	str		= U8(path);
		HsAutoLineCond		cond;
		cond.nItem = 1;
		CHsAutoLineCondArray	list;
		list.Add(cond);

		// ないファイルと壊れた内容は、条件を変えない-----------------------------------------------
		HS_CHECK(!HsLoadAutoLineCond(U8(dir / "none.arc").c_str(), data, false, cond) && cond.nItem == 1);
		HS_CHECK(!HsLoadAutoLineCondList(U8(dir / "none.arc").c_str(), data, list) && list.GetSize() == 1);
		for (const char* psz : { "", "[Main]\r\nAdd=ON\r\n", "garbage\r\n[Item1\r\n=\r\n", "[Item1]\r\nTag=zzz\r\nItem=-5\r\n" })
		{
			WriteAll(path, psz);
			HS_CHECK(!HsLoadAutoLineCondList(str.c_str(), data, list) && list.GetSize() == 1 && list[0].nItem == 1);
		}
		// 範囲外の項目番号を読んでも、検索は何もしない---------------------------------------------
		WriteAll(path, "[Item1]\r\nItem=50\r\n");
		HS_CHECK(HsLoadAutoLineCondList(str.c_str(), data, list) && list[0].nItem == 50);
		CHsReadLine	lines;
		lines.Add(3);
		HS_CHECK(HsAutoLineSearchMulti(data, list, 0, true, lines) == EHsAutoLineResult::Ok && Positions(lines) == "3");

		// 未選択の行は書かない---------------------------------------------------------------------
		HsAutoLineCond	none;
		list.RemoveAll();
		list.Add(none);
		WriteAll(path, "keep");
		HS_CHECK(!HsSaveAutoLineCondList(str.c_str(), data, list) && ReadAll(path) == "keep");
		HS_CHECK(!HsSaveAutoLineCondList(str.c_str(), data, CHsAutoLineCondArray()) && ReadAll(path) == "keep");
		list.Add(cond);
		list.Add(none);
		cond.nItem = 0;
		list.Add(cond);
		HS_CHECK(HsSaveAutoLineCondList(str.c_str(), data, list));
		CHsAutoLineCondArray	read;
		HS_CHECK(HsLoadAutoLineCondList(str.c_str(), data, read) && read.GetSize() == 2 && read[0].nItem == 1 && read[1].nItem == 0);
		// 未選択の1条件の保存----------------------------------------------------------------------
		HS_CHECK(HsSaveAutoLineCond(str.c_str(), data, false, none));
		HS_CHECK(HsLoadAutoLineCond(str.c_str(), data, false, cond) && cond.nItem == -1);
		// 欠測の指定。オフのときのファイルは、キーを持たない---------------------------------------
		HsAutoLineCond	gap;
		gap.nItem		= 0;
		gap.nMissing	= 7;
		HS_CHECK(HsSaveAutoLineCond(str.c_str(), data, true, gap) && ReadAll(path).find("Missing") == std::string::npos);
		// キーのないファイルは、前の値を保たずに、オフと 1
		HsAutoLineCond	read1;
		read1.bMissing	= true;
		read1.nMissing	= 30;
		HS_CHECK(HsLoadAutoLineCond(str.c_str(), data, true, read1) && !read1.bMissing && read1.nMissing == 1);
		gap.bMissing	= true;
		HS_CHECK(HsSaveAutoLineCond(str.c_str(), data, true, gap) && ReadAll(path).find("Missing") != std::string::npos);
		read1 = HsAutoLineCond();
		HS_CHECK(HsLoadAutoLineCond(str.c_str(), data, true, read1) && read1.bMissing && read1.nMissing == 7);
		for (const char* psz : { "0", "-3" })
		{
			WriteAll(path, (std::string("[Item1]\r\nMissing=1\r\nMissing Num=") + psz + "\r\n").c_str());
			read1.nMissing = 30;
			HS_CHECK(HsLoadAutoLineCond(str.c_str(), data, true, read1) && read1.bMissing && read1.nMissing == 1);
		}
		// .arc は欠測の指定を書かず、読んでも変えない
		HS_CHECK(HsSaveAutoLineCond(str.c_str(), data, false, gap) && ReadAll(path).find("Missing") == std::string::npos);
		read1.bMissing	= true;
		read1.nMissing	= 30;
		HS_CHECK(HsLoadAutoLineCond(str.c_str(), data, false, read1) && read1.bMissing && read1.nMissing == 30);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestAutoLineContinue
	// [機能]	継続条件が2以上の検索で、続かずに戻った山があっても、後の線が抜けないことを確かめる
	// [引数]	dir	: 一時ファイルを作るフォルダー
	// [戻値]	なし
	// [備考]	乱数のデータでは、素朴な手順の結果と比べる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestAutoLineContinue(const fs::path& dir)
	{
		// 1点だけの山(2)の後に、3点続く山(5～7)と谷がある-------------------------------------------
		const uint16_t	anValue[]	= { 0, 0, 9, 0, 0, 9, 9, 9, 0, 0, 0, 9, 0, 9, 9, 0 };
		CHsDataMF	data;
		HS_CHECK(HsTestLoadU16(data, dir, { HsTestInfo("A") }, std::vector<uint16_t>(std::begin(anValue), std::end(anValue))));
		for (const auto& [nCond, pszWant] : { std::pair<int, const char*>{ HS_AUTOLINE_ABOVE, "5,13" },
			{ HS_AUTOLINE_BELOW, "3,8" }, { HS_AUTOLINE_CROSS, "5,8,13" } })
		{
			HsAutoLineCond	cond;
			cond.nItem		= 0;
			cond.nCond		= nCond;
			cond.dThreshold	= 5.0;
			cond.nContinue	= 2;
			CHsReadLine		lines;
			HS_CHECK(HsAutoLineSearch(data, cond, 0, true, lines) == EHsAutoLineResult::Ok && Positions(lines) == pszWant);
		}
		// 乱数のデータ-----------------------------------------------------------------------------
		uint32_t	x	= 2463534242u;
		const auto	Random	= [&x](uint32_t n)
		{
			x ^= x << 13;
			x ^= x >> 17;
			x ^= x << 5;
			return static_cast<int>(x % n);
		};
		for (int r = 0; r < 300; ++r)
		{
			CHsDataMF	noise;
			std::vector<uint16_t>	values(60);
			for (uint16_t& v : values)
			{
				v = static_cast<uint16_t>(Random(4));
			}
			HS_CHECK(HsTestLoadU16(noise, dir, { HsTestInfo("A") }, values));
			CHsAutoLineCondArray	aCond;
			for (int i = 0; i <= r % 2; ++i)
			{
				HsAutoLineCond	cond;
				cond.nItem		= 0;
				cond.nCond		= Random(3);
				cond.dThreshold	= 1.0 + 0.5 * Random(3);
				cond.nContinue	= static_cast<uint32_t>(1 + Random(4));
				cond.nSearchNum	= Random(3) == 0 ? 3 : 0;
				aCond.Add(cond);
			}
			CHsReadLine	before, lines;
			const int	nFrom	= Random(5);
			HS_CHECK(HsAutoLineSearchMulti(noise, aCond, nFrom, true, lines) == EHsAutoLineResult::Ok);
			HS_CHECK(HsTestCross(noise, aCond, nFrom, true, before, lines));
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestAutoLineMissing
	// [機能]	欠測の前後の検索を、手で求めた結果と、素朴な手順の結果と比べる
	// [引数]	dir	: 一時ファイルを作るフォルダー
	// [戻値]	なし
	// [備考]	値 0 を、有効範囲の下限より小さい欠測にする
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestAutoLineMissing(const fs::path& dir)
	{
		const auto	Info	= [](const char* pszTag, float fDelay)
		{
			HSS_TMD_DATAINFO	info	= HsTestInfo(pszTag);
			info.fMinLimit	= 0.5f;
			info.fMaxLimit	= 100000.0f;
			info.fDelay		= fDelay;
			return info;
		};
		HsAutoLineCond	cond;
		cond.nItem		= 0;
		cond.bMissing	= true;
		// 手で求めた結果。位置は 0 から-------------------------------------------------------------
		struct SHand
		{
			const char*	pszData;	// '1' は有効、'0' は欠測
			int			nMissing;
			int			nFrom;
			const char*	apszWant[3];	// 前後、後ろ、前
		};
		const SHand	aHand[]	= {
			{ "1111",		1, 0, { "", "", "" } },						// 欠測なし
			{ "0000",		1, 0, { "", "", "" } },						// 全部欠測
			{ "11011",		1, 0, { "0,1,3,4", "0,3", "1,4" } },
			{ "11011",		2, 0, { "", "", "" } },						// 短い欠測は無視する
			{ "110011",		2, 0, { "0,1,4,5", "0,4", "1,5" } },
			{ "01101100",	2, 0, { "1,5", "1", "5" } },				// 先頭は長さによらない。末尾は欠測
			{ "1100110",	2, 0, { "0,1,4,5", "0,4", "1,5" } },		// 末尾の短い欠測の前も終わり
			{ "11110",		2, 0, { "", "", "" } },
			{ "1011001",	2, 0, { "0,3,6", "0,6", "3,6" } },			// 1点だけの区間
			{ "11100111",	1, 1, { "2,5,7", "5", "2,7" } },			// 現在位置が有効なら、開始としない
			{ "10111",		3, 1, { "2,4", "2", "4" } },				// 現在位置が欠測なら、長さによらない
			{ "11111",		1, 2, { "", "", "" } },
		};
		for (const SHand& hand : aHand)
		{
			std::vector<uint16_t>	values;
			for (const char* p = hand.pszData; *p; ++p)
			{
				values.push_back(static_cast<uint16_t>(*p == '1' ? 5 : 0));
			}
			CHsDataMF	data;
			HS_CHECK(HsTestLoadU16(data, dir, { Info("A", 0.0f) }, values));
			for (int nCond = 0; nCond < 3; ++nCond)
			{
				cond.nCond		= nCond;
				cond.nMissing	= hand.nMissing;
				CHsReadLine	lines;
				HS_CHECK(HsAutoLineSearchValue(data, cond, hand.nFrom, true, lines) == EHsAutoLineResult::Ok);
				if (Positions(lines) != hand.apszWant[nCond])
				{
					std::printf("  %s n=%d from=%d cond=%d: [%s]\n", hand.pszData, hand.nMissing, hand.nFrom, nCond,
						Positions(lines).c_str());
				}
				HS_CHECK(Positions(lines) == hand.apszWant[nCond]);
			}
		}
		// 有効と欠測の、長さ9までの全部の並び-------------------------------------------------------
		int	nBad	= 0;
		for (int nLen = 1; nLen <= 9; ++nLen)
		{
			for (int nBits = 0; nBits < (1 << nLen); ++nBits)
			{
				std::vector<uint16_t>	values;
				for (int i = 0; i < nLen; ++i)
				{
					values.push_back(static_cast<uint16_t>((nBits >> i) & 1 ? 5 : 0));
				}
				CHsDataMF	data;
				HS_CHECK(HsTestLoadU16(data, dir, { Info("A", 0.0f) }, values));
				for (int k = 0; k < 9 * nLen; ++k)
				{
					cond.nCond		= k % 3;
					cond.nMissing	= 1 + k / 3 % 3;
					nBad += HsTestSameMissing(data, cond, k / 9, true) ? 0 : 1;
				}
			}
		}
		HS_CHECK(nBad == 0);
		// 乱数のデータ。検索数、既存の線、遅れ-----------------------------------------------------
		uint32_t	x		= 2463534242u;
		const auto	Random	= [&x](uint32_t n)
		{
			x ^= x << 13;
			x ^= x >> 17;
			x ^= x << 5;
			return static_cast<int>(x % n);
		};
		for (int r = 0; r < 400; ++r)
		{
			// 続く長さを乱数にして、長さ 1000 を超える区間も作る(読み出しのまとまりをまたぐ)
			const int				nLen	= r % 40 == 0 ? 3000 : 1 + Random(80);
			const uint32_t			nRun	= r % 40 == 0 ? 600u : 6u;
			std::vector<uint16_t>	values;
			for (bool bA = Random(2) == 0, bB = true; static_cast<int>(values.size()) < 2 * nLen; bA = !bA)
			{
				bB = !bB;
				for (int k = 1 + Random(nRun); k > 0 && static_cast<int>(values.size()) < 2 * nLen; --k)
				{
					values.push_back(static_cast<uint16_t>(bA ? 5 : 0));
					values.push_back(static_cast<uint16_t>(bB ? 5 : 0));
				}
			}
			CHsDataMF	data;
			HS_CHECK(HsTestLoadU16(data, dir, { Info("A", r % 3 == 0 ? 0.3f : 0.0f), Info("B", r % 3 == 1 ? -0.2f : 0.0f) },
				values));
			cond.nItem		= Random(2);
			cond.nCond		= Random(3);
			cond.nMissing	= 1 + Random(r % 40 == 0 ? 700 : 5);
			cond.nSearchNum	= Random(3) == 0 ? 1 + Random(5) : 0;
			cond.bAdd		= Random(2) == 0;
			std::vector<int64_t>	anOld;
			for (int i = Random(4); i > 0; --i)
			{
				anOld.push_back(Random(static_cast<uint32_t>(nLen)));
			}
			std::sort(anOld.begin(), anOld.end());
			anOld.erase(std::unique(anOld.begin(), anOld.end()), anOld.end());		// 読み取り線は同じ位置を持たない
			const int	nFrom	= Random(2) == 0 ? 0 : Random(static_cast<uint32_t>(nLen));
			HS_CHECK(HsTestSameMissing(data, cond, nFrom, r % 2 == 0, anOld));
		}
		// 中止では線を変えない
		CHsDataMF	data;
		HS_CHECK(HsTestLoadU16(data, dir, { Info("A", 0.0f) }, { 5, 0, 5 }));
		cond		= HsAutoLineCond();
		cond.nItem	= 0;
		cond.bMissing	= true;
		CHsReadLine	lines;
		lines.Add(1);
		Cancel	cancel(0);
		HS_CHECK(HsAutoLineSearchValue(data, cond, 0, true, lines, &cancel) == EHsAutoLineResult::Canceled);
		HS_CHECK(Positions(lines) == "1");
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestAutoLineSpeed
	// [機能]	多数の読み取り線の自動追加が5秒未満で終わることと、中止を確かめる
	// [引数]	dir	: 一時ファイルを作るフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestAutoLineSpeed(const fs::path& dir)
	{
		// 1点おきに条件が変わるデータ--------------------------------------------------------------
		constexpr int	N	= 92012;
		CHsDataMF		data;
		HS_CHECK(MakeData(data, dir, { "A" }, N, Toggle));
		HsAutoLineCond	cond;
		cond.nItem		= 0;
		cond.dThreshold	= 50.0;
		// 時間を測って検索する---------------------------------------------------------------------
		const auto	Time	= [](const char* pszName, auto func)
		{
			const auto	start	= std::chrono::steady_clock::now();
			func();
			const double	ms	= std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
			std::printf("auto line %s: %.0f ms\n", pszName, ms);
			HS_CHECK(ms < 5000.0);
		};
		CHsReadLine	lines;
		Time("Alt+A", [&] { HS_CHECK(HsAutoLineSearch(data, cond, 0, true, lines) == EHsAutoLineResult::Ok); });
		// 線を加えた後は条件を外れるまで次を数えないので、全点には付かない(3点に1本)
		HS_CHECK(lines.GetSize() == (N + 2) / 3);
		// 全点に線がある状態に重ねる---------------------------------------------------------------
		CHsInt64Array	anAll;
		for (int i = 0; i < N; ++i)
		{
			anAll.Add(i);
		}
		lines.Assign(std::move(anAll));
		cond.bAdd = true;
		CHsAutoLineCondArray	list;
		list.Add(cond);
		list.Add(cond);
		Time("Alt+M", [&] { HS_CHECK(HsAutoLineSearchMulti(data, list, 0, true, lines) == EHsAutoLineResult::Ok); });
		HsAutoLineCond	band	= cond;
		band.bAdd		= false;
		band.dThreshold	= 100.0;
		Time("Alt+V", [&] { HS_CHECK(HsAutoLineSearchValue(data, band, 0, true, lines) == EHsAutoLineResult::Ok); });
		HS_CHECK(lines.GetSize() == N / 2);

		const std::string	keep	= Positions(lines);
		// 中止では線を変えない---------------------------------------------------------------------
		for (int nAfter : { 0, 1, 100 })
		{
			Cancel	cancel(nAfter);
			HS_CHECK(HsAutoLineSearch(data, band, 0, true, lines, &cancel) == EHsAutoLineResult::Canceled);
			HS_CHECK(Positions(lines) == keep);
		}
		// 指定した位置より後の線の削除
		HS_CHECK(HsDeleteReadLinesAfter(lines, 10) && lines.GetSize() == 5);
		HS_CHECK(!HsDeleteReadLinesAfter(lines, 1000000) && lines.GetSize() == 5);
	}

	// 旧コードの出力との照合=======================================================================
	using Row = std::vector<std::string>;	// TSV の1行をタブで分けた項目

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Bits
	// [機能]	実数のビット列を16桁の16進数にする
	// [引数]	d	: 値
	// [戻値]	文字列
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string Bits(double d)
	{
		uint64_t	n;
		std::memcpy(&n, &d, sizeof(n));
		char	sz[17];
		std::snprintf(sz, sizeof(sz), "%016llX", static_cast<unsigned long long>(n));
		return sz;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Num
	// [機能]	文字列を実数にする
	// [引数]	str	: 文字列
	// [戻値]	値
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double Num(const std::string& str)
	{
		return CHsString(str.c_str()).Double();
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	旧コードの出力との照合の状態と、照合の手順
	//-----------------------------------------------------------------------------------------------------------------
	struct Golden
	{
		fs::path					root;				// 正解のフォルダー
		fs::path					dir;				// 出力を書く一時フォルダー
		std::map<std::string, Row>	files;				// files.tsv の行。キーはファイル名
		int							nCompared	= 0;	// 比べた値の数
		int							nSkipped	= 0;	// 比べなかった項目の数
		int							nDeleted	= 0;	// 範囲の削除の期待値を、旧版の結果から求め直した数
		int		nDelayDelete	= 0;					// 遅れのあるデータの範囲の削除を確かめた数

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	Golden::Path
		// [機能]	正解の中のファイル名を実際のパスにする
		// [引数]	name	: ファイル名。in/bundle/ はサンプル、out/ は一時フォルダー、ほかは正解のフォルダー
		// [戻値]	パス
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		fs::path Path(const std::string& name) const
		{
			const std::string	bundle	= "in/bundle/";
			if (name.rfind(bundle, 0) == 0)		return P(HS_SAMPLE_DIR) / P(name.substr(bundle.size()));
			if (name.rfind("out/", 0) == 0)		return dir / P(name);
			return root / P(name);
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	Golden::Check
		// [機能]	2つの文字列が同じことを確かめ、違えば表示する
		// [引数]	strCase		: ケース名
		//			actual		: 今の値
		//			expected	: 期待値
		//			pszWhat		: 項目名
		// [戻値]	なし
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void Check(const std::string& strCase, const std::string& actual, const std::string& expected, const char* pszWhat)
		{
			HS_CHECK(actual == expected);
			if (actual != expected)
			{
				std::printf("  %s: %s [%s] / [%s]\n", strCase.c_str(), pszWhat, actual.c_str(), expected.c_str());
			}
			++nCompared;
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	Golden::CompareRowRemoved
		// [機能]	範囲の削除の結果を、旧版の結果から右端の行を除いたものと比べる
		// [引数]	strCase	: ケース名
		//			out		: 正解の出力のファイル名
		//			data	: 今の結果
		//			state	: 旧版の状態の行
		//			nRow	: 除く行(旧版の結果で右端だった行)
		// [戻値]	なし
		// [備考]	旧版の「範囲の削除」は右端の行を残すので、新版の結果は旧版の結果からその行を除いたものになる
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void CompareRowRemoved(const std::string& strCase, const std::string& out, const CHsDataMF& data, const Row& state,
			int64_t nRow)
		{
			// 旧版の出力を読み込み、nRow の行を除く------------------------------------------------
			const auto	it	= files.find(out.substr(4));
			HS_CHECK(it != files.end() && it->second[3] == "1");
			if (it == files.end() || it->second[3] != "1")
			{
				return;
			}
			std::string	image	= ReadAll(root / P(out.substr(4)));
			std::memset(&image[8], 0, 4);
			CHsDataMF	old;
			HS_CHECK(old.LoadImage(reinterpret_cast<const uint8_t*>(image.data()), static_cast<int64_t>(image.size()), "x")
				== EHsLoadResult::Ok);
			std::string	raw(reinterpret_cast<const char*>(old.GetRawData()), static_cast<size_t>(old.GetRawSize()));
			raw.erase(static_cast<size_t>(nRow) * old.GetStepSize(), old.GetStepSize());
			// 値と大きさの照合---------------------------------------------------------------------
			const std::string	actual(reinterpret_cast<const char*>(data.GetRawData()), static_cast<size_t>(data.GetRawSize()));
			Check(strCase, actual == raw ? "1" : "0", "1", "data");
			Check(strCase, std::to_string(data.GetChannels()), state[3], "channels");
			Check(strCase, std::to_string(data.GetAbsSteps()), std::to_string(std::stoll(state[4]) - 1), "steps");
			Check(strCase, std::to_string(data.GetStepSize()), state[5], "step size");
			Check(strCase, std::to_string(data.GetSteps()), std::to_string(std::stoll(state[7]) - 1), "Steps()");
			Check(strCase, std::to_string(data.GetMaxFrontOffset()), state[8], "front");
			Check(strCase, std::to_string(data.GetMaxBackOffset()), state[9], "back");
			++nDeleted;
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	Golden::CompareDump
		// [機能]	データの状態と内容を旧版の結果と比べる
		// [引数]	strCase	: ケース名
		//			out		: 正解の出力のファイル名
		//			data	: 今の結果
		//			state	: 旧版の状態の行
		// [戻値]	なし
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void CompareDump(const std::string& strCase, const std::string& out, CHsDataMF& data, const Row& state)
		{
			// 大きさと遅れの状態-------------------------------------------------------------------
			const bool	bNoData	= strCase.rfind("nodata/", 0) == 0;
			std::string	flags;
			for (int i = 0; i < data.GetChannels(); ++i)
			{
				flags += data.GetChannel(i).IsSave() ? '1' : '0';
			}
			const Row	actual	=
			{
				std::to_string(data.GetChannels()), std::to_string(data.GetAbsSteps()), std::to_string(data.GetStepSize()),
				// 旧版の欠測除去は dwDataSize を直さない
				bNoData ? state[6] : std::to_string(data.GetRawSize()),
				std::to_string(data.GetAbsSteps() - data.GetMaxFrontOffset() - data.GetMaxBackOffset()),
				std::to_string(data.GetMaxFrontOffset()), std::to_string(data.GetMaxBackOffset()), flags,
			};
			const char*	NAMES[]	= { "channels", "steps", "step size", "data size", "Steps()", "front", "back", "flags" };
			for (size_t i = 0; i < actual.size(); ++i)
			{
				Check(strCase, actual[i], state[i + 3], NAMES[i]);
			}

			// サンプリングと開始時刻---------------------------------------------------------------
			const auto	it	= files.find(out.substr(4));
			HS_CHECK(it != files.end());
			if (it == files.end())
			{
				return;
			}
			const Row&	info	= it->second;
			const float	fRate	= data.GetRate();
			uint32_t	nRate;
			std::memcpy(&nRate, &fRate, 4);
			char	sz[9];
			std::snprintf(sz, sizeof(sz), "%08X", nRate);
			Check(strCase, sz, info[5], "rate");
			const std::string	time	= data.GetStartTimeText().GetData();
			// 日時の欄が壊れている同梱ファイルは、文字の変換の違いがあるので比べない
			if (std::all_of(time.begin(), time.end(), [](char c) { return static_cast<unsigned char>(c) < 0x80; }))
			{
				Check(strCase, time, info[10], "time");
			}
			// 内容。小さい出力は読み込んで比べ、大きい出力はハッシュで比べる-----------------------
			const std::string	raw(reinterpret_cast<const char*>(data.GetRawData()), static_cast<size_t>(data.GetRawSize()));
			Check(strCase, Sha256(raw), info[14], "data");
			if (info[3] == "1")
			{
				std::string	image	= ReadAll(root / P(out.substr(4)));
				std::memset(&image[8], 0, 4);		// 圧縮の指定は元のまま
				CHsDataMF	old;
				HS_CHECK(old.LoadImage(reinterpret_cast<const uint8_t*>(image.data()), static_cast<int64_t>(image.size()), "x")
					== EHsLoadResult::Ok);
				Check(strCase, Diff(old, data), "", "content");
			}
			else
			{
				// 大きい出力はハッシュだけなので、保存した形でチャンネル情報を比べる
				const fs::path	path	= dir / "info.tmd";
				HsTmdSaveOption	option;
				HS_CHECK(HsSaveTmd(data, U8(path).c_str(), option) == EHsSaveResult::Ok);
				const std::string	saved	= ReadAll(path);
				Check(strCase, Sha256(saved.substr(sizeof(HSS_TMD_HEADER), sizeof(HSS_TMD_DATAINFO) * data.GetChannels())),
					info[12], "channel info");
			}
		}
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CondText
	// [機能]	自動追加の条件を比較用の文字列にする
	// [引数]	c	: 条件
	// [戻値]	タブで区切った文字列。実数はビット列
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string CondText(const HsAutoLineCond& c)
	{
		return std::string(c.strTag.GetData()) + "\t" + std::to_string(c.nItem) + "\t" + std::to_string(c.nCond) + "\t"
			+ Bits(c.dThreshold) + "\t" + Bits(c.dBand) + "\t" + std::to_string(c.nContinue) + "\t"
			+ (c.bFromCursor ? "1" : "0") + "\t" + std::to_string(c.nSearchNum) + "\t" + (c.bAdd ? "1" : "0");
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Join
	// [機能]	行の項目をタブでつなぐ
	// [引数]	row		: 行
	//			nTop	: 最初の項目の番号
	// [戻値]	文字列
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string Join(const Row& row, size_t nTop)
	{
		std::string	str;
		for (size_t i = nTop; i < row.size(); ++i)
		{
			str += (i > nTop ? "\t" : "") + row[i];
		}
		return str;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	RunCase
	// [機能]	正解の1ケースの命令を順に実行して、結果を照合する
	// [引数]	g			: 照合の状態
	//			name		: ケース名
	//			commands	: 実行する命令の行
	//			results		: 旧版の結果の行
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void RunCase(Golden& g, const std::string& name, const std::vector<Row>& commands, const std::vector<Row>& results)
	{
		// ケースの状態-----------------------------------------------------------------------------
		CHsDataMF				data;
		CHsReadLine				lines;
		float					fRatio	= 0.0f;		// 周波数の変換の比
		bool					bDelay	= true;
		HsAutoLineCond			cond;
		CHsAutoLineCondArray	aCond, aMulti;
		size_t					nResult	= 0;
		int64_t					nGap	= 0;
		int64_t					nRemovedRow	= -1;	// 範囲の削除で、旧版より1行多く除いた位置
		bool					bKept		= false;	// 新版は全点の削除をしない
		CHsDataMF				rows;					// 遅れのあるデータの、行ごとに削除した結果
		bool					bRows		= false;
		// 指定した項目の次の結果の行を探す---------------------------------------------------------
		const auto	Result	= [&](const char* key) -> const Row*
		{
			while (nResult < results.size())
			{
				const Row&	r	= results[nResult++];
				if (r.size() > 1 && r[1] == key)
				{
					return &r;
				}
			}
			HS_CHECK(false);
			std::printf("  %s: no result %s\n", name.c_str(), key);
			return nullptr;
		};
		// 成否と、失敗のときに変わらないこと-------------------------------------------------------
		const auto	Edit	= [&](const char* key, auto func)
		{
			const std::string	before	= Snapshot(data);
			const EHsEditResult	e		= func();
			if (const Row* r = Result(key))
			{
				g.Check(name, e == EHsEditResult::Ok ? "1" : "0", (*r)[2], key);
			}
			HS_CHECK(e == EHsEditResult::Ok || Snapshot(data) == before);
		};
		const auto	CheckLines	= [&]
		{
			if (const Row* r = Result("lines"))
			{
				g.Check(name, Positions(lines), r->size() > 2 ? (*r)[2] : "", "lines");
			}
		};
		// 命令を順に実行する-----------------------------------------------------------------------
		for (const Row& c : commands)
		{
			const std::string&	cmd	= c[0];
			if (cmd == "load")
			{
				// load: データの読み込み-----------------------------------------------------------
				if (!Load(data, g.Path(c[1])))
				{
					HS_CHECK(false);
					std::printf("  %s: cannot load %s\n", name.c_str(), c[1].c_str());
					return;
				}
				Result("load");
			}
			else if (cmd == "dump")
			{
				// dump: 状態と内容の照合-----------------------------------------------------------
				if (const Row* r = Result("state"))
				{
					if (bKept)
					{
						++g.nSkipped;
						continue;
					}
					if (nRemovedRow >= 0)
					{
						g.CompareRowRemoved(name, c[1], bRows ? rows : data, *r, nRemovedRow);
						continue;
					}
					// 旧版は全点を除くと 0 点になる。新版はエラーで変えない
					if ((*r)[4] == "0")
					{
						++g.nSkipped;
						continue;
					}
					if (fRatio != 0.0f)
					{
						// 旧版は U8 を 0 として補間する(新版は直した)。比べる前に旧版の値に揃える
						CHsDataMF	old	= data;
						for (int64_t i = 0; i < old.GetAbsSteps(); ++i)
						{
							const double	dPos	= static_cast<double>(fRatio) * static_cast<double>(i);
							for (int j = 0; dPos != std::floor(dPos) && j < old.GetChannels(); ++j)
							{
								if (old.GetChannel(j).GetDataType() == HS_TMD_TYPE_U8)
								{
									old.SetData(j, i, 0.0, false);
								}
							}
						}
						g.CompareDump(name, c[1], old, *r);
						continue;
					}
					g.CompareDump(name, c[1], data, *r);
				}
			}
			else if (cmd == "marge")
			{
				// marge: 結合----------------------------------------------------------------------
				CHsDataMF	add;
				HS_CHECK(Load(data, g.Path(c[1])) && Load(add, g.Path(c[3])));
				Edit("marge", [&] { return CHsDataEdit::Marge(data, add, std::stoll(c[2]), std::stoll(c[4])).eResult; });
			}
			else if (cmd == "changefreq")
			{
				// changefreq: サンプリング周波数の変換---------------------------------------------
				HS_CHECK(Load(data, g.Path(c[1])));
				const float	fFreq	= static_cast<float>(Num(c[2]));
				fRatio = data.GetSmpRateHz() / fFreq;
				// 旧版が 0 点を作る条件は、新版はエラー
				if (results.size() > 1 && results[1].size() > 4 && results[1][4] == "0")
				{
					HS_CHECK(CHsDataEdit::ChangeFreq(data, fFreq) == EHsEditResult::BadArgument);
					++g.nSkipped;
					return;
				}
				Edit("changefreq", [&] { return CHsDataEdit::ChangeFreq(data, fFreq); });
			}
			else if (cmd == "append")
			{
				// append: データの追加-------------------------------------------------------------
				CHsDataMF	add;
				HS_CHECK(Load(add, g.Path(c[1])));
				const int			nAsk	= std::stoi(c[2]);
				const HsAppendCheck	check	= CHsDataEdit::CheckAppend(data, add);
				nGap = nAsk == 2 ? 0 : CHsDataEdit::CalcAppendGap(data, add);
				const Row*	r	= Result("append");
				HS_CHECK(r != nullptr);
				if (!r)
				{
					continue;
				}
				// 旧版の画面の文言から、追加の可否と、空ける数を照合する
				if (nAsk == 0)
				{
					// この append が出した文言
					std::string	msg;
					for (size_t i = 0; i + 1 < nResult; ++i)
					{
						if (results[i][1] == "msg")
						{
							msg += results[i][2];
						}
					}
					const bool	bOldOk	= msg.find("を追加します") != std::string::npos;
					g.Check(name, check.nDiff == 0 ? "1" : "0", bOldOk ? "1" : "0", "compatible");
					if (bOldOk)
					{
						const size_t	n		= msg.find("ステップのブランク");
						const std::string	gap	= n == std::string::npos ? "0"
							: msg.substr(msg.find("\\n") + 2, n - msg.find("\\n") - 2);
						g.Check(name, std::to_string(nGap), gap, "gap");
					}
					else if (const size_t n = msg.find("CH="); n != std::string::npos)
					{
						g.Check(name, std::to_string(check.nChannel + 1), std::to_string(std::atoi(msg.c_str() + n + 3)), "CH");
					}
					if (c[3] == "0")
					{
						nGap = 0;
					}
					if (c[4] == "0")
					{
						g.Check(name, "0", (*r)[2], "append");		// 画面が取りやめる
						continue;
					}
				}
				const std::string	before	= Snapshot(data);
				const EHsEditResult	e		= CHsDataEdit::Append(data, add, nGap);
				g.Check(name, e == EHsEditResult::Ok ? "1" : "0", (*r)[2], "append");
				HS_CHECK(e == EHsEditResult::Ok || Snapshot(data) == before);
			}
			else if (cmd == "blank")
			{
				// blank: ブランクの追加------------------------------------------------------------
				Edit("blank", [&] { return CHsDataEdit::AppendBlank(data, std::stoll(c[1])); });
			}
			else if (cmd == "insert")
			{
				// insert: チャンネルの挿入---------------------------------------------------------
				Edit("insert", [&] { return CHsDataEdit::InsertChannels(data, std::stoi(c[1]), std::stoi(c[2]), std::stoi(c[3])); });
			}
			else if (cmd == "delrange")
			{
				// delrange: 範囲の削除-------------------------------------------------------------
				const int64_t		nStart	= std::stoll(c[1]);
				const int64_t		nEnd	= std::stoll(c[2]);
				const std::string	before	= Snapshot(data);
				const CHsDataMF		org		= data;
				const EHsEditResult	e		= CHsDataEdit::DeleteRange(data, nStart, nEnd, nullptr, bDelay);
				// 遅れの補正があると旧版(行ごと)と違う。旧版とは行ごとの削除を比べ、新版の値は式で確かめる
				if (e == EHsEditResult::Ok && bDelay && org.GetSteps() < org.GetAbsSteps())
				{
					rows = org;
					HS_CHECK(CHsDataEdit::DeleteRange(rows, nStart, nEnd, nullptr, false) == EHsEditResult::Ok);
					bRows = true;
					const int64_t	n		= nEnd - nStart + 1;
					int				nBad	= data.GetAbsSteps() != org.GetAbsSteps() - n;
					for (int ch = 0; nBad == 0 && ch < org.GetChannels(); ++ch)
					{
						const int64_t	nOff	= org.GetDelaySteps(ch);
						for (int64_t i = 0; i < data.GetAbsSteps(); ++i)
						{
							const double	a	= data.GetData(ch, i, false);
							const double	b	= org.GetData(ch, i < nStart + nOff ? i : i + n, false);
							nBad += std::memcmp(&a, &b, sizeof(a)) != 0;
						}
					}
					HS_CHECK(nBad == 0);
					++g.nDelayDelete;
				}
				if (const Row* r = Result("delrange"))
				{
					// 旧版が削除した指定のうち、右端を含めると全点になるものは、変えない
					bKept = e == EHsEditResult::AllRemoved;
					g.Check(name, e == EHsEditResult::Ok || bKept ? "1" : "0", (*r)[2], "delrange");
				}
				nRemovedRow = e == EHsEditResult::Ok ? nStart : -1;
				HS_CHECK(e == EHsEditResult::Ok || Snapshot(data) == before);
			}
			else if (cmd == "nodata")
			{
				// nodata: 欠測の除去---------------------------------------------------------------
				const EHsEditResult	e	= CHsDataEdit::RemoveNoData(data, std::stoi(c[1]), Num(c[2]));
				HS_CHECK(e == EHsEditResult::Ok || e == EHsEditResult::AllRemoved);
			}
			else if (cmd == "savetmd")
			{
				// 編集後の保存は、読み直して一致することを確かめる
				CheckSaved(data, g.dir);
				++g.nSkipped;
			}
			else if (cmd == "enable_delay")
			{
				// enable_delay: 遅れの補正の有無---------------------------------------------------
				bDelay = c[1] == "1";
			}
			else if (cmd == "preset")
			{
				// preset: 読み取り線の初期の位置---------------------------------------------------
				lines.RemoveAll();
				if (c.size() > 1 && !c[1].empty())
				{
					for (const std::string& str : Split(c[1], ','))
					{
						lines.Add(std::stoll(str));
					}
				}
			}
			else if (cmd == "auto" || cmd == "auto4")
			{
				// auto: 条件を指定した自動追加-----------------------------------------------------
				HsAutoLineCond	x;
				x.nItem			= std::stoi(c[1]);
				x.nCond			= std::stoi(c[2]);
				x.dThreshold	= Num(c[3]);
				if (cmd == "auto")	x.nContinue	= static_cast<uint32_t>(std::stoul(c[4]));
				else				x.dBand		= Num(c[4]);
				x.nSearchNum	= std::stoi(c[6]);
				x.bAdd			= c[7] == "1";
				const int64_t		nFrom	= std::stoll(c[5]);
				const CHsReadLine	before	= lines;
				HS_CHECK((cmd == "auto" ? HsAutoLineSearch(data, x, nFrom, bDelay, lines)
					: HsAutoLineSearchValue(data, x, nFrom, bDelay, lines)) == EHsAutoLineResult::Ok);
				if (cmd == "auto")
				{
					CHsAutoLineCondArray	one;
					one.Add(x);
					HS_CHECK(HsTestCross(data, one, nFrom, bDelay, before, lines));
				}
				if (const Row* r = Result("ret"))
				{
					const bool	bValid	= x.nItem >= 0 && x.nItem < data.GetChannels();
					g.Check(name, std::to_string(bValid ? lines.GetSize() : 0), (*r)[2], "ret");
				}
				CheckLines();
			}
			else if (cmd == "multi_add")
			{
				// multi_add: 複数条件の追加--------------------------------------------------------
				HsAutoLineCond	x;
				x.nItem			= std::stoi(c[1]);
				x.nCond			= std::stoi(c[2]);
				x.dThreshold	= Num(c[3]);
				x.nContinue		= static_cast<uint32_t>(std::stoul(c[4]));
				x.nSearchNum	= std::stoi(c[5]);
				x.bAdd			= c[6] == "1";
				aMulti.Add(x);
			}
			else if (cmd == "multi_run")
			{
				// multi_run: 複数条件の実行--------------------------------------------------------
				const CHsReadLine	before	= lines;
				HS_CHECK(HsAutoLineSearchMulti(data, aMulti, std::stoll(c[1]), bDelay, lines) == EHsAutoLineResult::Ok);
				HS_CHECK(HsTestCross(data, aMulti, std::stoll(c[1]), bDelay, before, lines));
				aMulti.RemoveAll();
				CheckLines();
			}
			else if (cmd == "delafter")
			{
				// delafter: 指定した位置より後の線の削除-------------------------------------------
				HsDeleteReadLinesAfter(lines, std::stoll(c[1]));
				CheckLines();
			}
			else if (cmd == "arcload")
			{
				// arcload: 条件ファイルの読み込み--------------------------------------------------
				const std::string	path	= U8(g.Path(c[2]));
				if (c[1] == "M")
				{
					aCond.RemoveAll();
					HsLoadAutoLineCondList(path.c_str(), data, aCond);
					if (const Row* r = Result("arccount"))
					{
						g.Check(name, std::to_string(aCond.GetSize()), (*r)[2], "arccount");
					}
					for (int64_t i = 0; i < aCond.GetSize(); ++i)
					{
						if (const Row* r = Result("arc"))
						{
							g.Check(name, CondText(aCond[i]), Join(*r, 2), "arc");
						}
					}
				}
				else
				{
					cond = HsAutoLineCond();
					HS_CHECK(HsLoadAutoLineCond(path.c_str(), data, c[1] == "V", cond));
					if (const Row* r = Result("arc"))
					{
						g.Check(name, CondText(cond), Join(*r, 2), "arc");
					}
				}
			}
			else if (cmd == "arcsave")
			{
				// arcsave: 条件ファイルの保存------------------------------------------------------
				const fs::path		out		= g.Path(c[2]);
				const std::string	path	= U8(out);
				fs::create_directories(out.parent_path());
				HS_CHECK(c[1] == "M" ? HsSaveAutoLineCondList(path.c_str(), data, aCond)
					: HsSaveAutoLineCond(path.c_str(), data, c[1] == "V", cond));
				g.Check(name, ReadAll(out), ReadAll(g.root / P(c[2].substr(4))), "file");
			}
			else if (cmd == "arcset")
			{
				// arcset: 条件の値の設定-----------------------------------------------------------
				cond.strTag			= CHsConv::SjisToUtf8(c[1].c_str(), static_cast<int>(c[1].size()));
				cond.nItem			= std::stoi(c[2]);
				cond.nCond			= std::stoi(c[3]);
				cond.dThreshold		= Num(c[4]);
				cond.dBand			= Num(c[5]);
				cond.nContinue		= static_cast<uint32_t>(std::stoul(c[6]));
				cond.bFromCursor	= c[7] == "1";
				cond.nSearchNum		= std::stoi(c[8]);
				cond.bAdd			= c[9] == "1";
			}
			else if (cmd != "affix" && cmd != "flag")
			{
				// affix と flag は何もしない。それ以外は失敗
				HS_CHECK(false);
				std::printf("  %s: unknown command %s\n", name.c_str(), cmd.c_str());
			}
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestRowValues
	// [機能]	番号で指定した行の読み書きが、1行ずつの GetValue と SetValue に全ビット同じかを、全部の型で調べる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	係数が無限大の設定と、変換できない値(非数、範囲外)を含む
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestRowValues()
	{
		constexpr int64_t	STRIDE	= 16;
		constexpr int64_t	ROWS	= 200;
		const int64_t		anRow[]	= { 0, 3, 4, 4, 10, 77, 199 };
		const int64_t		nCount	= static_cast<int64_t>(std::size(anRow));
		// 元の表。どの bit の並びも読む
		std::vector<uint8_t>	table(STRIDE * ROWS);
		for (size_t i = 0; i < table.size(); ++i)
		{
			table[i] = static_cast<uint8_t>((i * 2654435761u) >> 13);
		}
		const double	adWrite[]	= { 0.0, 1.0, -2.75, 60000.5, 1.0e30, std::nan(""), -1.0e6 };
		for (int nType = HS_TMD_TYPE_U16; nType <= HS_TMD_TYPE_TIME2; ++nType)
		{
			for (const float fSlope : { 0.25f, 0.0f })		// 0 では、書くときに 0 で割る
			{
				HSS_TMD_DATAINFO	info	= HsTestInfo("A");
				info.cDataType	= static_cast<int8_t>(nType);
				info.fSlope		= fSlope;
				CHsScaleData	scale(info, false);
				if (scale.GetDataSize() == 0)
				{
					continue;
				}
				scale.SetOffsetInStep(5);
				scale.SetOffsetInData(3);
				double	adOne[std::size(anRow)];
				double	adMany[std::size(anRow)];
				std::vector<uint8_t>	one		= table;
				std::vector<uint8_t>	many	= table;
				for (int64_t k = 0; k < nCount; ++k)
				{
					adOne[k] = scale.GetValue(table.data() + anRow[k] * STRIDE);
					scale.SetValue(one.data() + anRow[k] * STRIDE, adWrite[k]);
				}
				scale.GetValuesAt(table.data(), STRIDE, anRow, nCount, adMany);
				scale.SetValuesAt(many.data(), STRIDE, anRow, nCount, adWrite);
				HS_CHECK(std::memcmp(adOne, adMany, sizeof(adOne)) == 0);
				HS_CHECK(one == many);
			}
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestGolden
	// [機能]	旧コードの出力(golden_save)があれば、結合、編集、自動追加を照合する
	// [引数]	dir	: 一時ファイルを作るフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestGolden(const fs::path& dir)
	{
		// 正解がなければ飛ばす---------------------------------------------------------------------
		Golden	g;
		g.root	= P(HS_GOLDEN_DIR);
		g.dir	= dir;
		std::error_code	ec;
		if (!fs::exists(g.root / "script.tsv", ec))
		{
			std::printf("skip: no golden_save\n");
			return;
		}
		// ファイルの一覧と結果の読み込み-----------------------------------------------------------
		for (const std::string& line : Lines(g.root / "files.tsv"))
		{
			const Row	row	= Split(line);
			g.files[row[0]]	= row;
		}
		const std::vector<std::string>	GROUPS	= { "marge", "changefreq", "append", "blank", "insert", "delrange",
													"nodata", "auto", "arc" };
		std::map<std::string, std::map<std::string, std::vector<Row>>>	results;
		for (const std::string& group : GROUPS)
		{
			for (const std::string& line : Lines(g.root / P(group + ".tsv")))
			{
				const Row	row	= Split(line);
				if (row.size() > 1)
				{
					results[group][row[0]].push_back(row);
				}
			}
		}
		// 対象のケースの命令を集める---------------------------------------------------------------
		std::vector<std::pair<std::string, std::vector<Row>>>	cases;
		bool	bUse	= false;
		for (const std::string& line : Lines(g.root / "script.tsv"))
		{
			const Row	row	= Split(line);
			if (row[0] == "case")
			{
				const std::string	group	= row[1].substr(0, row[1].find('/'));
				bUse = std::find(GROUPS.begin(), GROUPS.end(), group) != GROUPS.end();
				if (bUse)
				{
					cases.push_back({ row[1], {} });
				}
			}
			else if (bUse && !row[0].empty())
			{
				cases.back().second.push_back(row);
			}
		}
		// ケースを実行して、数を表示する-----------------------------------------------------------
		std::map<std::string, std::pair<int, int>>	counts;
		for (const auto& [name, commands] : cases)
		{
			const std::string	group		= name.substr(0, name.find('/'));
			const int			nBefore		= g.nSkipped;
			fs::create_directories(dir / "out");
			RunCase(g, name, commands, results[group][name]);
			++counts[group].first;
			counts[group].second += g.nSkipped - nBefore;
		}
		for (const auto& [group, count] : counts)
		{
			std::printf("golden %s: %d cases, %d items excluded\n", group.c_str(), count.first, count.second);
		}
		std::printf("golden edit: %zu cases, %d values compared, %d excluded\n", cases.size(), g.nCompared, g.nSkipped);
		std::printf("golden delrange adjusted: %d, with delay: %d\n", g.nDeleted, g.nDelayDelete);
		HS_CHECK(g.nDelayDelete == 2);
		HS_CHECK(!cases.empty());
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	main
// [機能]	結合、編集、読み取り線の自動追加の試験を実行する
// [引数]	なし
// [戻値]	0:成功、1:失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int main()
{
	const fs::path	dir	= fs::temp_directory_path() / HsTestTempName(u8"hs_edit_test_");
	fs::create_directories(dir);
	TestRowValues();
	TestEditFailures(dir);
	TestDeleteRange(dir);
	TestDelayDelete(dir);
	TestShiftChannel(dir);
	TestCondFiles(dir);
	TestAutoLineContinue(dir);
	TestAutoLineMissing(dir);
	TestAutoLineSpeed(dir);
	TestGolden(dir);
	std::error_code	ec;
	fs::remove_all(dir, ec);
	std::printf("%d checks, %d failed\n", g_nHsTestCount, g_nHsTestFail);
	return g_nHsTestFail == 0 ? 0 : 1;
}
