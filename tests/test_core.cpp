//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	test_core.cpp
//	目的		:	core の試験。TMDを組み立てて一時ファイルに書き、読み込んで確かめる
//	作成		:	2026/12/22	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cfloat>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <limits>
#include <string>
#include <vector>

#include "lib/HsMeas/HsDataMF.h"
#include "lib/HsMeas/HsValueText.h"
#include "lib/base/HsFile.h"
#include "HsTest.h"

namespace
{
	namespace fs = std::filesystem;
	using Bytes = std::vector<uint8_t>;

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ToUtf8
	// [機能]	パスを UTF-8 の std::string にする
	// [引数]	path	: パス
	// [戻値]	UTF-8 の文字列
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string ToUtf8(const fs::path& path)
	{
		const std::u8string	str	= path.u8string();
		return std::string(str.begin(), str.end());
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestDir
	// [機能]	試験の一時フォルダーのパスを返す
	// [引数]	なし
	// [戻値]	パス
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	fs::path TestDir()
	{
		return fs::temp_directory_path() / HsTestTempName(u8"HS試験_core_");
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	WriteTemp
	// [機能]	データを一時フォルダーのファイルに書き出す
	// [引数]	data	: 書き出すバイト列
	//			pszName	: ファイル名
	// [戻値]	書き出したファイルのパス(UTF-8)
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string WriteTemp(const Bytes& data, const char8_t* pszName = u8"t.tmd")
	{
		const std::string	strPath	= ToUtf8(TestDir() / pszName);
		CHsFile				file;
		HS_CHECK(file.OpenWrite(strPath.c_str()));
		file.Write(data.data(), static_cast<int64_t>(data.size()));
		HS_CHECK(file.Close());
		return strPath;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Put
	// [機能]	値をバイト列の末尾に、そのままのバイト並びで加える
	// [引数]	out		: 加える先
	//			value	: 値
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	template <class TYPE>
	void Put(Bytes& out, TYPE value)
	{
		const size_t	nPos	= out.size();
		out.resize(nPos + sizeof(value));
		std::memcpy(out.data() + nPos, &value, sizeof(value));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Info
	// [機能]	試験用のチャンネル情報を作る。記録値がそのまま工学値になる
	// [引数]	nType	: データ型(HS_TMD_TYPE_～)
	// [戻値]	チャンネル情報
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	HSS_TMD_DATAINFO Info(int nType)
	{
		HSS_TMD_DATAINFO	info	= {};
		info.cDataType	= static_cast<int8_t>(nType);
		info.fSlope		= 1.0f;
		info.fMax		= 1.0f;
		info.fFull		= 1.0f;
		info.cDigit		= -1;
		return info;
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	試験用のTMDの組み立て
	//			header、info、data を書き換えてから Build でバイト列にする
	//-----------------------------------------------------------------------------------------------------------------
	struct Tmd
	{
		HSS_TMD_HEADER					header	= {};	// ヘッダー
		std::vector<HSS_TMD_DATAINFO>	info;			// チャンネル情報
		Bytes							data;			// ヘッダーとチャンネル情報の後ろのデータ

		// 識別子とサンプリング(10Hz)だけを設定する
		Tmd()
		{
			std::memcpy(header.szMagic, HS_TMD_MAGIC_MK1, 8);
			header.fSmpRate		= 10.0f;
			header.cSmpRateType	= HS_TMD_TIME_SEC;
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	Tmd::Tmd
		// [機能]	チャンネルの型と、ステップの大きさ、数を指定して作る
		// [引数]	types		: チャンネルごとのデータ型
		//			dwStepSize	: 1ステップの大きさ [byte]
		//			dwSteps		: ヘッダーに書くステップ数
		// [戻値]	なし
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		Tmd(std::initializer_list<int> types, uint32_t dwStepSize, uint32_t dwSteps) : Tmd()
		{
			for (int nType : types)
			{
				info.push_back(Info(nType));
			}
			header.dwStepSize	= dwStepSize;
			header.dwStepNum	= dwSteps;
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	Tmd::Build
		// [機能]	ファイルの内容を組み立てる
		// [引数]	なし
		// [戻値]	ヘッダー、チャンネル情報、データの順のバイト列
		// [備考]	header.dwChNum が 0 なら、チャンネル情報の数を書く
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		Bytes Build() const
		{
			HSS_TMD_HEADER	h	= header;
			if (h.dwChNum == 0)
			{
				h.dwChNum = static_cast<uint32_t>(info.size());
			}
			Bytes	out;
			Put(out, h);
			for (const HSS_TMD_DATAINFO& i : info)
			{
				Put(out, i);
			}
			out.insert(out.end(), data.begin(), data.end());
			return out;
		}
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Load
	// [機能]	組み立てたTMDを一時ファイルに書いて読み込む
	// [引数]	mf	: 読み込み先
	//			tmd	: TMD
	// [戻値]	読み込みの結果
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	EHsLoadResult Load(CHsDataMF& mf, const Tmd& tmd)
	{
		return mf.Load(WriteTemp(tmd.Build()).c_str());
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	圧縮データの書き出し。上位ビットから詰めて、16bit語をリトルエンディアンで出力する
	//-----------------------------------------------------------------------------------------------------------------
	struct BitWriter
	{
		Bytes		out;				// 出力
		uint32_t	dwBuf	= 0;		// 詰めている途中の語
		int			nCnt	= 0;		// 詰めたビット数
		bool		bSwap	= false;	// true:語のバイトの順を入れ替える

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	BitWriter::Put
		// [機能]	値の下位 nBits ビットを、上位ビットから順に加える
		// [引数]	dwValue	: 値
		//			nBits	: ビット数
		// [戻値]	なし
		// [備考]	16ビットたまるごとに、2byteを出力する
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void Put(uint32_t dwValue, int nBits)
		{
			for (int i = nBits - 1; i >= 0; --i)
			{
				dwBuf = (dwBuf << 1) | ((dwValue >> i) & 1);
				if (++nCnt == 16)
				{
					const uint8_t	lo	= static_cast<uint8_t>(dwBuf);
					const uint8_t	hi	= static_cast<uint8_t>(dwBuf >> 8);
					out.push_back(bSwap ? hi : lo);
					out.push_back(bSwap ? lo : hi);
					dwBuf = 0;
					nCnt = 0;
				}
			}
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	BitWriter::Flush
		// [機能]	残りのビットを 0 で埋めて出力する
		// [引数]	なし
		// [戻値]	なし
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void Flush()
		{
			if (nCnt != 0)
			{
				Put(0, 16 - nCnt);
			}
		}
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Compress
	// [機能]	データを圧縮形式(NIFSQ8)のバイト列にする
	// [引数]	steps	: ステップごとの、チャンネル順の語
	//			bEnd	: true:終端符号を付ける
	//			bSwap	: true:語のバイトの順を入れ替える
	//			nWords	: ヘッダーに書く1ステップの語数。-1 なら steps の語数
	// [戻値]	圧縮したバイト列
	// [備考]	2ステップまでは差分がそのまま16bitで書かれる。
	//			2ステップで終える場合は、先頭語の差分を大きくして終端も同じ形にする
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	Bytes Compress(const std::vector<std::vector<uint16_t>>& steps, bool bEnd = true, bool bSwap = false, int nWords = -1)
	{
		// ヘッダー---------------------------------------------------------------------------------
		BitWriter	bw;
		bw.bSwap = bSwap;
		bw.Put(0xE0E1, 16);
		bw.Put(0x0A00, 16);
		bw.Put(8, 16);
		bw.Put(nWords < 0 ? static_cast<uint32_t>(steps[0].size()) : static_cast<uint32_t>(nWords), 16);
		// 前のステップとの差分---------------------------------------------------------------------
		std::vector<uint16_t>	prev(steps[0].size(), 0);
		for (const auto& step : steps)
		{
			for (size_t i = 0; i < step.size(); ++i)
			{
				const uint16_t	d	= static_cast<uint16_t>(step[i] - prev[i]);
				bw.Put(d, 16);
				// 0x8000 は終端と区別するために、後ろに 0 を1ビット付ける
				if (d == 0x8000)
				{
					bw.Put(0, 1);
				}
				prev[i] = step[i];
			}
		}
		// 終端符号---------------------------------------------------------------------------------
		if (bEnd)
		{
			bw.Put(0x8000, 16);
			bw.Put(1, 1);
		}
		bw.Flush();
		return bw.out;
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	指定した回数目の進捗の通知で中止を返す受け手
	//-----------------------------------------------------------------------------------------------------------------
	struct Canceler : IHsProgress
	{
		int	nCalls		= 0;	// 通知された回数
		int	nCancelAt	= -1;	// 中止を返す通知の番号(0から)。-1 なら中止しない
		bool OnProgress(int64_t, int64_t) override
		{
			return nCalls++ != nCancelAt;
		}
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CheckType
	// [機能]	指定した型で書いた値が、そのまま読めることを確かめる
	// [引数]	nType	: データ型
	//			values	: 書く値
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	template <class TYPE>
	void CheckType(int nType, std::initializer_list<TYPE> values)
	{
		Tmd	tmd({ nType }, sizeof(TYPE), static_cast<uint32_t>(values.size()));
		for (TYPE v : values)
		{
			Put(tmd.data, v);
		}
		CHsDataMF	mf;
		HS_CHECK(Load(mf, tmd) == EHsLoadResult::Ok);
		int	i	= 0;
		for (TYPE v : values)
		{
			HS_CHECK(mf.GetData(0, i++, false) == static_cast<double>(v));
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CheckLimits
	// [機能]	型の最小値、最大値、0、-1、1 が読めることを確かめる
	// [引数]	nType	: データ型
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	template <class TYPE>
	void CheckLimits(int nType)
	{
		using L = std::numeric_limits<TYPE>;
		CheckType<TYPE>(nType, { L::lowest(), L::max(), static_cast<TYPE>(0), static_cast<TYPE>(-1), static_cast<TYPE>(1) });
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestTypes
	// [機能]	数値の各データ型の読み出し、換算、範囲外のチャンネル、空のデータを確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestTypes()
	{
		// 型ごとの端の値---------------------------------------------------------------------------
		CheckLimits<uint16_t>(HS_TMD_TYPE_U16);
		CheckLimits<int16_t>(HS_TMD_TYPE_S16);
		CheckLimits<uint32_t>(HS_TMD_TYPE_U32);
		CheckLimits<int32_t>(HS_TMD_TYPE_S32);
		CheckLimits<uint8_t>(HS_TMD_TYPE_U8);
		CheckLimits<int8_t>(HS_TMD_TYPE_S8);
		CheckLimits<float>(HS_TMD_TYPE_R32);
		CheckLimits<double>(HS_TMD_TYPE_R64);
		CheckType<int16_t>(HS_TMD_TYPE_S16, { -32768, -2, 32767 });
		CheckType<int32_t>(HS_TMD_TYPE_S32, { INT32_MIN, -2 });

		// 換算。時刻型には適用しない---------------------------------------------------------------
		Tmd	tmd({ HS_TMD_TYPE_S16, HS_TMD_TYPE_TIME, HS_TMD_TYPE_TIME2 }, 14, 1);
		for (HSS_TMD_DATAINFO& info : tmd.info)
		{
			info.fSlope		= 2.0f;
			info.fOffset	= 3.0f;
			info.fMin		= 1.0f;
			info.fMax		= 5.0f;
			info.fFull		= 100.0f;
		}
		Put<int16_t>(tmd.data, -7);
		Put<uint32_t>(tmd.data, 0xF0000000u);
		Put<double>(tmd.data, 45000.25);
		CHsDataMF	mf;
		HS_CHECK(Load(mf, tmd) == EHsLoadResult::Ok);
		HS_CHECK(mf.GetData(0, 0) == 50.0 * -7 + 50.0);
		HS_CHECK(mf.GetData(1, 0) == 4026531840.0);
		HS_CHECK(mf.GetData(2, 0) == 45000.25);
		// 範囲外のチャンネルは最後のチャンネル
		HS_CHECK(mf.GetData(-1, 0) == 45000.25 && mf.GetData(100, 0) == 45000.25);
		HS_CHECK(mf.GetChannel(100).GetDataType() == HS_TMD_TYPE_U16);

		// 空のデータは 0
		const CHsDataMF	empty;
		double			dVal	= 1.0;
		HS_CHECK(empty.GetData(0, 0) == 0.0 && !empty.GetData(0, 0, dVal) && dVal == 0.0);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestContacts
	// [機能]	接点の型(8、16、32ビット)の読み出しと、本数が足りないときのエラーを確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestContacts()
	{
		for (int nBits : { 8, 16, 32 })
		{
			// ステップ番号のビットだけが立つ語と、U8 の値を並べる
			const int		nType	= nBits == 8 ? HS_TMD_TYPE_B8 : (nBits == 16 ? HS_TMD_TYPE_B16 : HS_TMD_TYPE_B32);
			Tmd				tmd;
			tmd.info.assign(static_cast<size_t>(nBits), Info(nType));
			tmd.info.push_back(Info(HS_TMD_TYPE_U8));
			tmd.header.dwStepSize	= static_cast<uint32_t>(nBits / 8 + 1);
			tmd.header.dwStepNum	= static_cast<uint32_t>(nBits);
			for (int nStep = 0; nStep < nBits; ++nStep)
			{
				const uint32_t	dwWord	= 1u << nStep;
				for (int i = 0; i < nBits / 8; ++i)
				{
					tmd.data.push_back(static_cast<uint8_t>(dwWord >> (8 * i)));
				}
				tmd.data.push_back(200);
			}
			// 読み込んで、全チャンネルと全ステップを照合する---------------------------------------
			CHsDataMF	mf;
			HS_CHECK(Load(mf, tmd) == EHsLoadResult::Ok);
			bool	bOk	= true;
			for (int nStep = 0; nStep < nBits; ++nStep)
			{
				for (int ch = 0; ch < nBits; ++ch)
				{
					bOk = bOk && mf.GetData(ch, nStep) == ((ch ^ (nBits - 8)) == nStep ? 1.0 : 0.0);
				}
				bOk = bOk && mf.GetData(nBits, nStep) == 200.0;
			}
			HS_CHECK(bOk);

			// 本数の不足---------------------------------------------------------------------------
			tmd.info.resize(static_cast<size_t>(nBits - 1));
			HS_CHECK(Load(mf, tmd) == EHsLoadResult::Corrupt);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestDelayAndPosition
	// [機能]	遅れの補正と、範囲外の位置の丸めを確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestDelayAndPosition()
	{
		// 正と負の遅れがあるデータ-----------------------------------------------------------------
		Tmd	tmd({ HS_TMD_TYPE_U8, HS_TMD_TYPE_U8, HS_TMD_TYPE_U8 }, 3, 6);
		tmd.info[1].fDelay = 0.2f;
		tmd.info[2].fDelay = -0.1f;
		for (uint8_t i = 0; i < 6; ++i)
		{
			tmd.data.insert(tmd.data.end(), { i, static_cast<uint8_t>(10 + i), static_cast<uint8_t>(20 + i) });
		}
		CHsDataMF	mf;
		HS_CHECK(Load(mf, tmd) == EHsLoadResult::Ok);
		// 読む行の確認-----------------------------------------------------------------------------
		HS_CHECK(mf.GetAbsSteps() == 6 && mf.GetSteps() == 3 && mf.GetSmpRateHz() == 10.0f);
		HS_CHECK(mf.GetData(1, 0) == 12 && mf.GetData(1, 1) == 13);		// 遅れの分は行がある限り読む
		HS_CHECK(mf.GetData(1, 2) == 14 && mf.GetData(1, 3) == 14);		// 位置 3 以上は 2 の位置
		HS_CHECK(mf.GetData(2, 0) == 25 && mf.GetData(2, 1) == 20);		// 補正後が負なら最後
		HS_CHECK(mf.GetData(0, -1) == 2 && mf.GetData(0, 100) == 2);
		HS_CHECK(mf.GetData(0, -1, false) == 5 && mf.GetData(0, 100, false) == 5 && mf.GetData(1, 1, false) == 11);
		HS_CHECK(mf.GetData(0, INT64_MAX) == 2 && mf.GetData(1, INT64_MIN) == 14);

		// 極端な遅れでも範囲外を読まない-----------------------------------------------------------
		tmd.info[1].fDelay = FLT_MAX;
		tmd.info[2].fDelay = -FLT_MAX;
		HS_CHECK(Load(mf, tmd) == EHsLoadResult::Ok);
		HS_CHECK(mf.GetSteps() == 0);
		mf.GetData(1, 0);
		mf.GetData(2, 5);
		tmd.info[1].fDelay = std::nanf("");
		tmd.header.fSmpRate = FLT_MAX;
		tmd.header.cSmpRateType = HS_TMD_TIME_NSEC;
		HS_CHECK(Load(mf, tmd) == EHsLoadResult::Ok);
		mf.GetData(1, 0);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SameBits
	// [機能]	2つの実数がビット単位で同じかを調べる
	// [引数]	a	: 比べる値
	//			b	: 比べる値
	// [戻値]	true:同じ
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool SameBits(double a, double b)
	{
		return std::memcmp(&a, &b, sizeof(a)) == 0;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	OnlyRow
	// [機能]	nRow 以外の行が変わっていないかを調べる
	// [引数]	a		: 変更前のデータ
	//			b		: 変更後のデータ
	//			nRow	: 除く行
	// [戻値]	true:ほかの行は同じ
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool OnlyRow(const CHsDataMF& a, const CHsDataMF& b, int64_t nRow)
	{
		const size_t	nSize	= a.GetStepSize();
		for (int64_t r = 0; r < a.GetAbsSteps(); ++r)
		{
			if (r != nRow && std::memcmp(a.GetRawData() + r * nSize, b.GetRawData() + r * nSize, nSize) != 0)
			{
				return false;
			}
		}
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestDelayTail
	// [機能]	遅れの補正で読み書きする行を確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	全部の型で、0 <= 位置 < GetSteps() かつ 位置+遅れ >= 0 なら行 位置+遅れ
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestDelayTail()
	{
		// 遅れと型の組-----------------------------------------------------------------------------
		const float		fNan		= std::nanf("");
		// 秒(10Hz)。正、負、混在、極端に大きい値、非数、GetSteps() が 0
		const float		DELAY[][3]	=
		{
			{ 0.0f, 0.5f, -0.3f }, { 0.7f, 0.2f, 0.0f }, { -0.5f, -0.2f, 0.0f }, { 0.5f, fNan, 0.3f },
			{ 0.0f, FLT_MAX, -0.1f }, { 0.5f, 0.0f, -FLT_MAX }, { 1.0f, 2.0f, -1.0f },
		};
		const int		TYPES[]		=
		{
			HS_TMD_TYPE_U16, HS_TMD_TYPE_S16, HS_TMD_TYPE_U32, HS_TMD_TYPE_S32, HS_TMD_TYPE_U8, HS_TMD_TYPE_S8,
			HS_TMD_TYPE_R32, HS_TMD_TYPE_R64, HS_TMD_TYPE_TIME, HS_TMD_TYPE_TIME2,
		};
		constexpr uint32_t	ROWS	= 24;
		// 遅れの組ごとに、各型を3チャンネルずつと接点を並べる
		for (const auto& adDelay : DELAY)
		{
			Tmd			tmd;
			uint32_t	nStepSize	= 0;
			for (const int nType : TYPES)
			{
				for (int i = 0; i < 3; ++i)
				{
					tmd.info.push_back(Info(nType));
					tmd.info.back().fDelay = adDelay[i];
				}
				const int	nSize	= (nType == HS_TMD_TYPE_U8 || nType == HS_TMD_TYPE_S8) ? 1
					: (nType == HS_TMD_TYPE_U16 || nType == HS_TMD_TYPE_S16) ? 2
					: (nType == HS_TMD_TYPE_R64 || nType == HS_TMD_TYPE_TIME2) ? 8 : 4;
				nStepSize += 3 * nSize;
			}
			for (const int nBits : { 8, 16, 32 })
			{
				for (int i = 0; i < nBits; ++i)
				{
					tmd.info.push_back(Info(nBits == 8 ? HS_TMD_TYPE_B8 : nBits == 16 ? HS_TMD_TYPE_B16 : HS_TMD_TYPE_B32));
					tmd.info.back().fDelay = adDelay[i % 3];
				}
				nStepSize += nBits / 8;
			}
			tmd.header.dwStepSize	= nStepSize;
			tmd.header.dwStepNum	= ROWS;
			// 乱数のデータ-------------------------------------------------------------------------
			uint32_t	seed	= 1;
			for (uint32_t i = 0; i < ROWS * nStepSize; ++i)
			{
				seed = seed * 1103515245u + 12345u;
				tmd.data.push_back(static_cast<uint8_t>((seed >> 16) & 0x3F));		// 実数が非数にならない範囲
			}
			CHsDataMF	mf;
			HS_CHECK(Load(mf, tmd) == EHsLoadResult::Ok);
			// 全チャンネルの読み書きする行を調べる-------------------------------------------------
			const int64_t	nSteps	= mf.GetSteps();
			int				nBad	= 0;
			int				nDone	= 0;
			for (int ch = 0; ch < mf.GetChannels(); ++ch)
			{
				const int64_t	nOff	= mf.GetDelaySteps(ch);
				// 位置 p に値を書いて、nRow の行だけが変わることを調べる
				const auto		Write	= [&](int64_t p, int64_t nRow)
				{
					CHsDataMF		work	= mf;
					const double	dVal	= work.GetData(ch, p) == 1.0 ? 0.0 : 1.0;
					work.SetData(ch, p, dVal);
					nBad += work.GetData(ch, p) != dVal || !OnlyRow(mf, work, nRow);
					if (nRow >= 0)
					{
						nBad += work.GetData(ch, nRow, false) != dVal;
					}
				};
				// 有効な位置の読み書き-------------------------------------------------------------
				for (int64_t p = 0; p < nSteps; ++p)
				{
					if (p + nOff < 0)
					{
						continue;
					}
					nBad += p + nOff >= mf.GetAbsSteps() || !SameBits(mf.GetData(ch, p), mf.GetData(ch, p + nOff, false));
					Write(p, p + nOff);
					++nDone;
				}
				// 範囲外の位置と、使える点がないデータでも、書くのは1行だけ
				for (const int64_t p : { INT64_MIN, int64_t(-1), int64_t(0), nSteps - 1, nSteps, int64_t(ROWS), INT64_MAX })
				{
					CHsDataMF	work	= mf;
					work.SetData(ch, p, work.GetData(ch, p) == 1.0 ? 0.0 : 1.0);
					int64_t		nRows	= 0;
					for (int64_t r = 0; r < mf.GetAbsSteps(); ++r)
					{
						nRows += std::memcmp(mf.GetRawData() + r * nStepSize, work.GetRawData() + r * nStepSize, nStepSize) != 0;
					}
					nBad += nRows != 1;
				}
			}
			HS_CHECK(nBad == 0 && (nDone > 0 || nSteps == 0));
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestLimits
	// [機能]	有効範囲の端の値、非数、下限が上限以上の場合を確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestLimits()
	{
		// データの作成-----------------------------------------------------------------------------
		Tmd	tmd({ HS_TMD_TYPE_R32, HS_TMD_TYPE_R32 }, 8, 5);
		tmd.info[0].fMinLimit = -1.0f;
		tmd.info[0].fMaxLimit = 5.0f;
		tmd.info[1].fMinLimit = 5.0f;		// min >= max は制限なし
		tmd.info[1].fMaxLimit = -1.0f;
		for (float v : { -1.0f, 0.0f, 5.0f, std::nanf(""), 1.0e30f })
		{
			Put(tmd.data, v);
			Put(tmd.data, v);
		}
		CHsDataMF	mf;
		HS_CHECK(Load(mf, tmd) == EHsLoadResult::Ok);
		// 有効と無効の確認-------------------------------------------------------------------------
		double	d	= 0.0;
		HS_CHECK(!mf.GetData(0, 0, d) && d == -1.0);
		HS_CHECK(mf.GetData(0, 1, d) && !mf.GetData(0, 2, d) && !mf.GetData(0, 3, d) && !mf.GetData(0, 4, d));
		HS_CHECK(mf.GetData(1, 0, d) && mf.GetData(1, 2, d) && !mf.GetData(1, 3, d) && mf.GetData(1, 4, d));
		HS_CHECK(mf.GetChannel(1).GetMinLimit() == -FLT_MAX && mf.GetChannel(1).GetMaxLimit() == FLT_MAX);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestStrings
	// [機能]	文字列の項目の読み込みと、MK1(Shift_JIS)と MK2(UTF-8)の違いを確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestStrings()
	{
		// MK1 の文字列。終端のない項目、不正なバイトを含む-----------------------------------------
		Tmd	tmd({ HS_TMD_TYPE_U8 }, 1, 1);
		tmd.data = { 1 };
		std::memcpy(tmd.header.szDeviceName, "\x93\xfa\x96\x7b\0\xff\xfe", 7);
		std::memcpy(tmd.header.szzComment[3], "c3", 3);
		std::memset(tmd.header.szTime, 'x', sizeof(tmd.header.szTime));
		std::memcpy(tmd.info[0].szDataName, " \x93\xfa \0\x82", 6);
		std::memcpy(tmd.info[0].szTagName, " a+b ", 6);
		std::memset(tmd.info[0].szUnit, 'u', sizeof(tmd.info[0].szUnit));

		// 日本語のパス-----------------------------------------------------------------------------
		const std::string	strPath	= WriteTemp(tmd.Build(), u8"データ_表ソ能.tmd");
		CHsDataMF			mf;
		HS_CHECK(mf.Load(strPath.c_str()) == EHsLoadResult::Ok);
		HS_CHECK(mf.GetMagicType() == EHsTmdMagic::Mk1 && mf.GetFileName() == strPath.c_str());
		HS_CHECK(mf.GetDeviceName() == "日本" && mf.GetComment(3) == "c3" && mf.GetComment(4) == "");
		HS_CHECK(mf.GetStartTimeText() == "xxxxxxxxxxxxxxxxxxxx");
		HS_CHECK(mf.GetChannel(0).GetDataName() == "日" && mf.GetChannel(0).GetTagName() == " a+b ");
		HS_CHECK(mf.GetChannel(0).GetUnit() == "uuuuuuuuuuuuuuuuu");

		// MK2 は UTF-8 のまま----------------------------------------------------------------------
		std::memcpy(tmd.header.szMagic, HS_TMD_MAGIC_MK2, 8);
		std::memset(tmd.header.szDeviceName, 0, sizeof(tmd.header.szDeviceName));
		std::memcpy(tmd.header.szDeviceName, "装置", std::strlen("装置"));
		std::memset(tmd.info[0].szDataName, 0, sizeof(tmd.info[0].szDataName));
		std::memcpy(tmd.info[0].szDataName, "圧力 ", std::strlen("圧力 "));
		HS_CHECK(Load(mf, tmd) == EHsLoadResult::Ok);
		HS_CHECK(mf.GetMagicType() == EHsTmdMagic::Mk2);
		HS_CHECK(mf.GetDeviceName() == "装置" && mf.GetChannel(0).GetDataName() == "圧力");
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestErrors
	// [機能]	不正なファイル、中止、途中切れの扱いを確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestErrors()
	{
		// 正しいデータ-----------------------------------------------------------------------------
		Tmd	good({ HS_TMD_TYPE_U16, HS_TMD_TYPE_U16 }, 4, 3);
		for (uint16_t i = 0; i < 6; ++i)
		{
			Put(good.data, i);
		}
		CHsDataMF	mf;
		HS_CHECK(Load(mf, good) == EHsLoadResult::Ok && !mf.IsTruncated() && mf.GetDeclaredSteps() == 3);

		// 失敗しても前の内容が残る-----------------------------------------------------------------
		const auto	Kept	= [&mf]
		{
			return mf.GetChannels() == 2 && mf.GetAbsSteps() == 3 && mf.GetData(1, 2) == 5.0 && mf.GetRawSize() == 12;
		};
		const auto	Fails	= [&mf, &Kept](const Tmd& tmd, EHsLoadResult eExpect)
		{
			return Load(mf, tmd) == eExpect && Kept();
		};

		// ファイルと識別子のエラー-----------------------------------------------------------------
		HS_CHECK(mf.Load(ToUtf8(TestDir() / u8"ない.tmd").c_str()) == EHsLoadResult::OpenError && Kept());
		HS_CHECK(mf.Load(WriteTemp(Bytes{ 'T', 'M' }).c_str()) == EHsLoadResult::NotTmd && Kept());
		HS_CHECK(mf.Load(WriteTemp(Bytes()).c_str()) == EHsLoadResult::NotTmd && Kept());
		Bytes	cut	= good.Build();
		cut.resize(100);
		HS_CHECK(mf.Load(WriteTemp(cut).c_str()) == EHsLoadResult::Corrupt && Kept());

		// ヘッダーとチャンネル情報の不正-----------------------------------------------------------
		Tmd	t	= good;
		t.header.szMagic[6] = '0';
		HS_CHECK(Fails(t, EHsLoadResult::NotTmd));
		t = good;
		t.info.clear();
		HS_CHECK(Fails(t, EHsLoadResult::Corrupt));			// チャンネル数 0
		t = good;
		t.header.dwChNum = 1000;
		HS_CHECK(Fails(t, EHsLoadResult::Corrupt));			// チャンネル情報が収まらない
		t.header.dwChNum = 0xFFFFFFFFu;
		HS_CHECK(Fails(t, EHsLoadResult::Corrupt));
		t = good;
		t.header.dwStepSize = 0;
		HS_CHECK(Fails(t, EHsLoadResult::Corrupt));
		t.header.dwStepSize = 3;
		HS_CHECK(Fails(t, EHsLoadResult::Corrupt));			// チャンネルの合計より小さい
		t = good;
		t.header.nType = 2;
		HS_CHECK(Fails(t, EHsLoadResult::Corrupt));
		t = good;
		t.info[1].cDataType = 9;
		HS_CHECK(Fails(t, EHsLoadResult::Corrupt));
		t = good;
		t.data.resize(3);
		HS_CHECK(Fails(t, EHsLoadResult::Corrupt));			// 0ステップ
		t.header.dwStepSize = 0xFFFFFFFFu;
		t.header.dwStepNum = 0xFFFFFFFFu;
		HS_CHECK(Fails(t, EHsLoadResult::Corrupt));

		// 中止-------------------------------------------------------------------------------------
		Canceler	cancel;
		for (int nAt = 0; nAt < 2; ++nAt)
		{
			cancel.nCalls		= 0;
			cancel.nCancelAt	= nAt;
			HS_CHECK(mf.Load(WriteTemp(good.Build()).c_str(), &cancel) == EHsLoadResult::Canceled && Kept());
		}

		// 非圧縮の途中切れ-------------------------------------------------------------------------
		CHsDataMF	mf2;
		t = good;
		t.header.dwStepNum = 0xFFFFFFFFu;
		HS_CHECK(Load(mf2, t) == EHsLoadResult::Ok && mf2.IsTruncated() && mf2.GetAbsSteps() == 3);
		t = good;
		t.data.resize(11);
		HS_CHECK(Load(mf2, t) == EHsLoadResult::Ok && mf2.IsTruncated() && mf2.GetAbsSteps() == 2);
		HS_CHECK(mf2.GetDeclaredSteps() == 3 && mf2.GetRawSize() == 8);
		t.header.dwStepNum = 0;
		HS_CHECK(Load(mf2, t) == EHsLoadResult::Ok && mf2.IsTruncated() && mf2.GetAbsSteps() == 2);
		t = good;
		t.header.dwStepNum = 0;
		t.header.dwDataSize = 1;
		HS_CHECK(Load(mf2, t) == EHsLoadResult::Ok && !mf2.IsTruncated() && mf2.GetAbsSteps() == 3);
		// 宣言どおり読めれば、後ろの余分なbyteは途中切れではない
		t = good;
		t.data.push_back(0);
		HS_CHECK(Load(mf2, t) == EHsLoadResult::Ok && !mf2.IsTruncated() && mf2.GetAbsSteps() == 3);
		// 計算値より大きい1ステップは許す
		t = good;
		t.header.dwStepSize = 6;
		HS_CHECK(Load(mf2, t) == EHsLoadResult::Ok && mf2.GetAbsSteps() == 2 && mf2.GetData(0, 1) == 3.0);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestCompressed
	// [機能]	圧縮データの読み込みと、終端、中止、不正な内容の扱いを確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestCompressed()
	{
		// データの作成-----------------------------------------------------------------------------
		const std::vector<std::vector<uint16_t>>	steps	= { { 100, 0x8000 }, { 100 + 0x7000, 0 } };
		Tmd	tmd({ HS_TMD_TYPE_U16, HS_TMD_TYPE_U16 }, 4, 2);
		tmd.header.nType = HS_TMD_COMPRESS_NIFSQ8;
		const auto	Check	= [](const CHsDataMF& mf)
		{
			return mf.GetAbsSteps() == 2 && mf.GetData(0, 0) == 100 && mf.GetData(1, 0) == 0x8000
				&& mf.GetData(0, 1) == 100 + 0x7000 && mf.GetData(1, 1) == 0;
		};

		// 正しいデータ。バイトの順の両方-----------------------------------------------------------
		CHsDataMF	mf;
		for (bool bSwap : { false, true })
		{
			tmd.data = Compress(steps, true, bSwap);
			HS_CHECK(Load(mf, tmd) == EHsLoadResult::Ok && !mf.IsTruncated() && Check(mf));
		}
		// 宣言より少なく正規に終わる
		tmd.header.dwStepNum = 0xFFFFFFFFu;
		HS_CHECK(Load(mf, tmd) == EHsLoadResult::Ok && !mf.IsTruncated() && Check(mf));
		// 終端符号がない
		tmd.data = Compress(steps, false);
		HS_CHECK(Load(mf, tmd) == EHsLoadResult::Ok && mf.IsTruncated() && Check(mf));
		// 宣言に達したら止める
		tmd.header.dwStepNum = 1;
		HS_CHECK(Load(mf, tmd) == EHsLoadResult::Ok && !mf.IsTruncated() && mf.GetAbsSteps() == 1);

		// 中止
		Canceler	cancel;
		cancel.nCancelAt = 0;
		tmd.header.dwStepNum = 2;
		HS_CHECK(mf.Load(WriteTemp(tmd.Build()).c_str(), &cancel) == EHsLoadResult::Canceled && mf.GetAbsSteps() == 1);

		// 不正な内容-------------------------------------------------------------------------------
		tmd.header.dwStepNum = 0;
		HS_CHECK(Load(mf, tmd) == EHsLoadResult::Corrupt);
		tmd.header.dwStepNum = 2;
		tmd.data = Compress(steps, true, false, 3);		// 語数の不一致
		HS_CHECK(Load(mf, tmd) == EHsLoadResult::Corrupt);
		tmd.data = Compress(steps);
		tmd.data[0] ^= 1;
		HS_CHECK(Load(mf, tmd) == EHsLoadResult::Corrupt);
		tmd.data.resize(5);
		HS_CHECK(Load(mf, tmd) == EHsLoadResult::Corrupt);
		tmd.data = Compress(steps);
		tmd.data.resize(10);							// 1ステップも揃わない
		HS_CHECK(Load(mf, tmd) == EHsLoadResult::Corrupt && mf.GetAbsSteps() == 1);

		// 奇数の1ステップは最後の1byteが0
		tmd.header.dwStepSize = 5;
		tmd.data = Compress(steps);
		HS_CHECK(Load(mf, tmd) == EHsLoadResult::Ok && Check(mf));
		HS_CHECK(mf.GetRawSize() == 10 && mf.GetRawData()[4] == 0 && mf.GetRawData()[9] == 0);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestStartTime
	// [機能]	開始時刻の文字列から日時への変換を確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestStartTime()
	{
		// 時刻の文字列を持つTMDを読み、日時を取り出す
		const auto	Get	= [](const char* pszTime, int (&an)[5], double& dSec)
		{
			Tmd	tmd({ HS_TMD_TYPE_U8 }, 1, 1);
			tmd.data = { 0 };
			std::memcpy(tmd.header.szTime, pszTime, std::strlen(pszTime));
			CHsDataMF	mf;
			HS_CHECK(Load(mf, tmd) == EHsLoadResult::Ok);
			return mf.GetStartTime(an[0], an[1], an[2], an[3], an[4], dSec);
		};
		// 正しい書式-------------------------------------------------------------------------------
		int		a[5]	= {};
		double	s		= 0.0;
		HS_CHECK(Get("2024/03/05-14:28:09", a, s));
		HS_CHECK(a[0] == 2024 && a[1] == 3 && a[2] == 5 && a[3] == 14 && a[4] == 28 && s == 9.0);
		HS_CHECK(Get("2000/1/1-14:28:00", a, s) && a[1] == 1 && a[2] == 1);
		HS_CHECK(Get("99/12/31-23:59:9.5", a, s) && a[0] == 1999 && s == 9.5);
		HS_CHECK(Get("24/02/29-0:0:0", a, s) && a[0] == 2024);
		// 不正な書式と範囲外の値-------------------------------------------------------------------
		for (const char* psz : { "", "2024/03/05", "2002/01/28-\x82\xff", "2024/12/01-24:00:00", "2023/02/29-0:0:0",
								 "1969/01/01-0:0:0", "2024/13/01-0:0:0", "2024/01/01-0:60:0", "2024/01/01-0:0:60" })
		{
			HS_CHECK(!Get(psz, a, s));
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestIntConv
	// [機能]	実数から整数への変換(HsFtolInt、HsValueToInt)を確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestIntConv()
	{
		// 2つの変換の結果が同じ値-------------------------------------------------------------------
		struct SCase
		{
			double	d;		// 変換する値
			int		n;		// 期待する値
		};
		constexpr double	INF	= std::numeric_limits<double>::infinity();
		const SCase			aCase[]	=
		{
			{ 0.0,				0				},
			{ 1.9,				1				},
			{ -1.9,				-1				},
			{ 2147483648.0,		INT32_MIN		},
			{ 4294967301.0,		5				},
			{ -4294967301.0,	-5				},
			{ 8.9e18,			-2063990784		},
			{ 9.3e18,			0				},
			{ INF,				0				},
			{ -INF,				0				},
			{ std::numeric_limits<double>::quiet_NaN(),	0	},
		};
		for (const SCase& c : aCase)
		{
			HS_CHECK(HsFtolInt(c.d) == c.n);
			HS_CHECK(HsValueToInt(c.d) == c.n);
		}
		// 絶対値が 9.0e18 から 9.2e18 の範囲は、結果が違う-------------------------------------------
		HS_CHECK(HsFtolInt(9.1e18) == 1074659328);
		HS_CHECK(HsValueToInt(9.1e18) == 0);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	TestCore
// [機能]	core の試験をすべて実行する
// [引数]	なし
// [戻値]	なし
// [備考]	一時フォルダーを作り、終わったら消す
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void TestCore()
{
	fs::create_directories(TestDir());
	TestTypes();
	TestContacts();
	TestDelayAndPosition();
	TestDelayTail();
	TestLimits();
	TestStrings();
	TestErrors();
	TestCompressed();
	TestStartTime();
	TestIntConv();
	std::error_code	ec;
	fs::remove_all(TestDir(), ec);
}
