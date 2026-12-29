#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	HsTestGolden.h
//	目的		:	正解データと照合する試験の共通部品
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <array>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "lib/HsMeas/HsDataMF.h"

namespace
{
	namespace fs = std::filesystem;

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	U8
	// [機能]	パスを UTF-8 の std::string にする
	// [引数]	path	: パス
	// [戻値]	UTF-8 の文字列
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string U8(const fs::path& path)
	{
		const std::u8string	str	= path.u8string();
		return std::string(str.begin(), str.end());
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	P
	// [機能]	UTF-8 の std::string からパスを作る
	// [引数]	str	: UTF-8 の文字列
	// [戻値]	パス
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	fs::path P(const std::string& str)
	{
		return fs::path(std::u8string(str.begin(), str.end()));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ReadAll
	// [機能]	ファイルの内容をそのまま全部読む
	// [引数]	path	: ファイル
	// [戻値]	ファイルの内容。開けなければ空
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string ReadAll(const fs::path& path)
	{
		std::ifstream	file(path, std::ios::binary);
		return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	WriteAll
	// [機能]	文字列をそのままファイルに書き出す
	// [引数]	path	: ファイル
	//			str		: 書き出す内容
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void WriteAll(const fs::path& path, const std::string& str)
	{
		std::ofstream(path, std::ios::binary) << str;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Split
	// [機能]	文字列を区切り文字で分ける
	// [引数]	str		: 対象の文字列
	//			cDelim	: 区切り文字
	// [戻値]	分けた項目。空の項目も残す
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::vector<std::string> Split(const std::string& str, char cDelim = '\t')
	{
		std::vector<std::string>	fields;
		size_t						nStart	= 0;
		for (size_t n; (n = str.find(cDelim, nStart)) != std::string::npos; nStart = n + 1)
		{
			fields.push_back(str.substr(nStart, n - nStart));
		}
		fields.push_back(str.substr(nStart));
		return fields;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Lines
	// [機能]	ファイルを行に分けて読む
	// [引数]	path	: ファイル
	// [戻値]	各行。行末の CR は除く
	// [備考]	末尾が改行なら、最後に空の行が入る
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::vector<std::string> Lines(const fs::path& path)
	{
		std::vector<std::string>	lines	= Split(ReadAll(path), '\n');
		for (std::string& str : lines)
		{
			if (!str.empty() && str.back() == '\r')
			{
				str.pop_back();
			}
		}
		return lines;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Sha256
	// [機能]	SHA-256 のハッシュ値を求める
	// [引数]	data	: 対象のバイト列
	// [戻値]	16進数の小文字64文字
	// [備考]	出力を正解データと照合するために使う
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string Sha256(const std::string& data)
	{
		// 各ラウンドの定数
		static constexpr uint32_t	K[64]	=
		{
			0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
			0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
			0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
			0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2,
		};
		// ハッシュの初期値
		uint32_t	h[8]	= { 0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19 };
		// 末尾の詰め物。0x80、0、元の長さ(ビット数、ビッグエンディアン)の順------------------------
		std::string	msg		= data;
		msg += static_cast<char>(0x80);
		while (msg.size() % 64 != 56)
		{
			msg += '\0';
		}
		for (int i = 7; i >= 0; --i)
		{
			msg += static_cast<char>((static_cast<uint64_t>(data.size()) * 8) >> (i * 8));
		}
		const auto	R	= [](uint32_t x, int n) { return (x >> n) | (x << (32 - n)); };
		// 64バイトのブロックごとの処理-------------------------------------------------------------
		for (size_t nTop = 0; nTop < msg.size(); nTop += 64)
		{
			uint32_t	w[64];
			// 先頭の16語はブロックをビッグエンディアンで読む
			for (int i = 0; i < 16; ++i)
			{
				w[i] = 0;
				for (int k = 0; k < 4; ++k)
				{
					w[i] = (w[i] << 8) | static_cast<uint8_t>(msg[nTop + i * 4 + k]);
				}
			}
			// 残りの48語を作る
			for (int i = 16; i < 64; ++i)
			{
				w[i] = w[i - 16] + (R(w[i - 15], 7) ^ R(w[i - 15], 18) ^ (w[i - 15] >> 3))
					+ w[i - 7] + (R(w[i - 2], 17) ^ R(w[i - 2], 19) ^ (w[i - 2] >> 10));
			}
			// 64ラウンドの圧縮---------------------------------------------------------------------
			uint32_t	v[8];
			std::memcpy(v, h, sizeof(v));
			for (int i = 0; i < 64; ++i)
			{
				const uint32_t	t1	= v[7] + (R(v[4], 6) ^ R(v[4], 11) ^ R(v[4], 25)) + ((v[4] & v[5]) ^ (~v[4] & v[6])) + K[i] + w[i];
				const uint32_t	t2	= (R(v[0], 2) ^ R(v[0], 13) ^ R(v[0], 22)) + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
				for (int k = 7; k > 0; --k)
				{
					v[k] = v[k - 1];
				}
				v[4] += t1;
				v[0] = t1 + t2;
			}
			// ブロックの結果をハッシュ値に加える---------------------------------------------------
			for (int i = 0; i < 8; ++i)
			{
				h[i] += v[i];
			}
		}
		// 16進数の文字列にする---------------------------------------------------------------------
		std::string	str;
		for (uint32_t x : h)
		{
			char	sz[9];
			std::snprintf(sz, sizeof(sz), "%08x", x);
			str += sz;
		}
		return str;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Diff
	// [機能]	読み込んだ2つのデータの内容が同じかを調べる
	// [引数]	a	: 比べるデータ
	//			b	: 比べるもう一方のデータ
	// [戻値]	違いがあればその項目名、同じなら空
	// [備考]	開始時刻の文字列は、a の開始時刻が日時として取れないときだけ比べる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string Diff(const CHsDataMF& a, const CHsDataMF& b)
	{
		// 全体の項目-------------------------------------------------------------------------------
		if (a.GetChannels() != b.GetChannels())			return "channels";
		if (a.GetAbsSteps() != b.GetAbsSteps())			return "steps";
		if (a.GetRate() != b.GetRate() || a.GetRateType() != b.GetRateType())	return "rate";
		if (a.GetDeviceName() != b.GetDeviceName())		return "device";
		for (int i = 0; i < 4; ++i)
		{
			if (a.GetComment(i) != b.GetComment(i))		return "comment";
		}
		int		nYear, nMonth, nDay, nHour, nMin;
		double	dSec;
		if (!a.GetStartTime(nYear, nMonth, nDay, nHour, nMin, dSec) && a.GetStartTimeText() != b.GetStartTimeText())	return "time";
		// チャンネルごとの名前、単位、換算などの値-------------------------------------------------
		for (int i = 0; i < a.GetChannels(); ++i)
		{
			const CHsScaleData&	x	= a.GetChannel(i);
			const CHsScaleData&	y	= b.GetChannel(i);
			if (x.GetDeviceName() != y.GetDeviceName() || x.GetTagName() != y.GetTagName() || x.GetDataName() != y.GetDataName()
				|| x.GetUnit() != y.GetUnit() || x.GetMeasUnit() != y.GetMeasUnit())	return "channel text";
			const float	fa[]	= { x.GetSlope(), x.GetOffset(), x.GetMin(), x.GetMax(), x.GetZero(), x.GetFull(), x.GetDelay(), x.GetFilter(), x.GetMinLimit(), x.GetMaxLimit() };
			const float	fb[]	= { y.GetSlope(), y.GetOffset(), y.GetMin(), y.GetMax(), y.GetZero(), y.GetFull(), y.GetDelay(), y.GetFilter(), y.GetMinLimit(), y.GetMaxLimit() };
			if (std::memcmp(fa, fb, sizeof(fa)) != 0 || x.GetDataType() != y.GetDataType() || x.GetDigit() != y.GetDigit())	return "channel value";
			// 全ステップの生の値-------------------------------------------------------------------
			const size_t	nSize	= static_cast<size_t>(x.GetDataSize());
			for (int64_t n = 0; n < a.GetAbsSteps(); ++n)
			{
				if (std::memcmp(a.GetRawData() + n * a.GetStepSize() + x.GetOffsetInStep(),
						b.GetRawData() + n * b.GetStepSize() + y.GetOffsetInStep(), nSize) != 0)	return "raw";
			}
		}
		return "";
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	Cancelクラスの宣言、指定した回数の後に中止を返す進捗の受け手
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	struct Cancel : IHsProgress
	{
		int		nAfter;	// 中止を返すまでに続行を返す回数
		// 続行を返す回数を指定する
		explicit Cancel(int n) : nAfter(n) {}
		// 進捗の通知。残りの回数がなくなれば false(中止)を返す
		bool	OnProgress(int64_t, int64_t) override	{ return nAfter-- > 0;	}
	};
}
