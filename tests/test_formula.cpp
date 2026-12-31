//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	test_formula.cpp
//	目的		:	計算式の解析と実行を旧コードの結果(golden_calc/)と照合する。壊れた入力も与える
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "lib/HsMeas/HsFormulaAnal.h"
#include "lib/base/HsConv.h"
#include "HsTest.h"
#include "HsTestTmd.h"

namespace
{
	namespace fs = std::filesystem;

	constexpr int	SKIP_CODE	= 77;	// 正解データがないときの終了コード(CTest で飛ばした扱い)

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

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FromUtf8
	// [機能]	UTF-8 の文字列をパスにする
	// [引数]	str	: UTF-8 のパス
	// [戻値]	パス
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	fs::path FromUtf8(const std::string& str)
	{
		return fs::path(std::u8string(str.begin(), str.end()));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ReadAll
	// [機能]	ファイルの内容をすべてバイナリで読む
	// [引数]	path	: 読むファイル
	// [戻値]	ファイルの内容、開けないときは空
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string ReadAll(const fs::path& path)
	{
		std::ifstream	in(path, std::ios::binary);
		return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	WriteAll
	// [機能]	ファイルをバイナリで作り直して書く
	// [引数]	path	: 書くファイル
	//			str		: 書く内容
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void WriteAll(const fs::path& path, const std::string& str)
	{
		std::ofstream(path, std::ios::binary | std::ios::trunc).write(str.data(), static_cast<std::streamsize>(str.size()));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Split
	// [機能]	文字列を区切り文字で分ける
	// [引数]	str		: 分ける文字列
	//			cDelim	: 区切り文字
	// [戻値]	分けた列(区切りがなくても1つ、空の項目も残る)
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::vector<std::string> Split(const std::string& str, char cDelim)
	{
		std::vector<std::string>	a(1);
		for (const char c : str)
		{
			if (c == cDelim)
				a.emplace_back();
			else
				a.back() += c;
		}
		return a;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Lines
	// [機能]	文字列を行に分け、行末の CR を取る
	// [引数]	str	: 分ける文字列
	// [戻値]	行の列(末尾が改行なら、最後は空の行)
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::vector<std::string> Lines(const std::string& str)
	{
		std::vector<std::string>	a	= Split(str, '\n');
		for (std::string& s : a)
		{
			while (!s.empty() && s.back() == '\r')
				s.pop_back();
		}
		return a;
	}

	// 式の単体の照合===============================================================================
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	式の単体の試験1件分の条件
	//-----------------------------------------------------------------------------------------------------------------
	struct Case
	{
		std::string								strId;				// 試験の番号
		int										nStep	= 0;		// ステップ数
		std::vector<std::string>				aName;				// 変数名
		std::vector<std::vector<double>>		aValue;				// 変数ごとの、ステップごとの値
		CHsStringArray							straPre;			// 先に1回だけ実行する式
		CHsStringArray							straF;				// ステップごとに実行する式
		std::string								strResult	= "R";	// 結果を受ける変数名
	};

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	式の単体の実行結果
	//-----------------------------------------------------------------------------------------------------------------
	struct Out
	{
		int						nPreRc	= 0;	// 先に実行する式の戻り値(0:成功)
		std::vector<int>		anRc;			// ステップごとの式の戻り値(0:成功)
		std::vector<bool>		abHas;			// ステップごとの、結果の変数の有無
		std::vector<double>		adVal;			// ステップごとの結果の値

		// ステップ数 n の大きさで作る
		explicit Out(int n) : anRc(n), abHas(n), adVal(n) {}
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	LoadCases
	// [機能]	式の試験の条件のファイルを読む
	//			Shift-JIS のタブ区切りで、@case の行から次の @case までが1件
	// [引数]	path	: 条件のファイル
	// [戻値]	試験の条件の列
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::vector<Case> LoadCases(const fs::path& path)
	{
		std::vector<Case>	aCase;
		// 1行ずつ UTF-8 にして項目に分ける---------------------------------------------------------
		for (const std::string& strSjis : Lines(ReadAll(path)))
		{
			const std::string				str	= CHsConv::SjisToUtf8(strSjis.data(), static_cast<int>(strSjis.size())).GetData();
			const std::vector<std::string>	f	= Split(str, '\t');
			if (f[0] == "@case")
			{
				aCase.emplace_back();
				aCase.back().strId	= f[1];
				aCase.back().nStep	= std::atoi(f[3].c_str());
				continue;
			}
			if (aCase.empty())
				continue;
			Case&	c	= aCase.back();
			// 変数の値(指定がステップ数より少ない分は、最後の値を繰り返す)-------------------------
			if (f[0] == "@var")
			{
				c.aName.push_back(f[1]);
				c.aValue.emplace_back();
				const int	n	= static_cast<int>(f.size());
				for (int y = 0; y < c.nStep; ++y)
					c.aValue.back().push_back(std::atof(f[2 + (y < n - 2 ? y : n - 3)].c_str()));
			}
			// 式と結果の変数名---------------------------------------------------------------------
			else if (f[0] == "@pre")
				c.straPre.Add(f[1].c_str());
			else if (f[0] == "@f")
				c.straF.Add(f[1].c_str());
			else if (f[0] == "@result")
				c.strResult = f[1];
		}
		return aCase;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SetVar
	// [機能]	解析器の変数に値を入れる。変数がなければ先に作る
	// [引数]	FP		: 解析器
	//			strName	: 変数名
	//			dVal	: 入れる値
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void SetVar(CHsFuncParser& FP, const std::string& strName, double dVal)
	{
		HsFP_Symbol*	p	= FP.GetSymbol(strName.c_str());
		if (!p)
		{
			double	d	= 0.0;
			FP.Calculate((strName + "=0").c_str(), &d);
			p = FP.GetSymbol(strName.c_str());
		}
		if (p)
			p->dValue = dVal;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	RunDirect
	// [機能]	式を解析しながら実行し(通常の実行)、ステップごとの結果を集める
	// [引数]	c	: 試験の条件
	// [戻値]	実行結果
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	Out RunDirect(const Case& c)
	{
		// コメントを除き、先に実行する式を1回だけ実行----------------------------------------------
		Out				out(c.nStep);
		CHsFuncParser	FP;
		CHsStringArray	straPre, straF;
		CHsFormulaAnal::RemoveComment(c.straPre, straPre);
		CHsFormulaAnal::RemoveComment(c.straF, straF);
		double	d	= 0.0;
		for (int i = 0; i < straPre.GetSize(); ++i)
		{
			const int	rc	= FP.Calculate(straPre[i], &d);
			if (rc)
				out.nPreRc = rc;
		}
		// ステップごとに、変数を入れて式を実行-----------------------------------------------------
		for (int y = 0; y < c.nStep; ++y)
		{
			for (size_t i = 0; i < c.aName.size(); ++i)
				SetVar(FP, c.aName[i], c.aValue[i][y]);
			for (int j = 0; j < straF.GetSize(); ++j)
			{
				const int	rc	= FP.Calculate(straF[j], &d);
				if (rc)
					out.anRc[y] = rc;
			}
			// 結果の変数を読む---------------------------------------------------------------------
			const HsFP_Symbol*	p	= FP.GetSymbol(c.strResult.c_str());
			if (p)
			{
				out.abHas[y]	= true;
				out.adVal[y]	= p->dValue;
			}
		}
		return out;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MakeData
	// [機能]	R64のチャンネルに変数の値を入れたデータ(1Hz)を作る
	// [引数]	DT	: 作る先のデータ
	//			c	: 試験の条件
	// [戻値]	true:成功、false:読み込みに失敗
	// [備考]	変数がない条件では、ダミーのチャンネルを1つ作る
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool MakeData(CHsDataMF& DT, const Case& c)
	{
		// ヘッダーを作る---------------------------------------------------------------------------
		const int		nCh		= c.aName.empty() ? 1 : static_cast<int>(c.aName.size());
		HSS_TMD_HEADER	header	= {};
		std::memcpy(header.szMagic, HS_TMD_MAGIC_MK2, HS_TMD_MAGIC_LEN);
		header.fSmpRate		= 1.0f;
		header.cSmpRateType	= HS_TMD_TIME_SEC;
		header.dwStepSize	= static_cast<uint32_t>(nCh * sizeof(double));
		header.dwStepNum	= static_cast<uint32_t>(c.nStep);
		header.dwChNum		= static_cast<uint32_t>(nCh);
		// チャンネル情報を並べたイメージを読み込む-------------------------------------------------
		std::vector<uint8_t>	image(sizeof(header) + nCh * sizeof(HSS_TMD_DATAINFO) + static_cast<size_t>(c.nStep) * header.dwStepSize);
		std::memcpy(image.data(), &header, sizeof(header));
		for (int i = 0; i < nCh; ++i)
		{
			HSS_TMD_DATAINFO	info	= HsTestInfo(c.aName.empty() ? "dummy_" : c.aName[i].c_str(), 0.0f, 100.0f);
			info.cDataType	= HS_TMD_TYPE_R64;
			std::memcpy(image.data() + sizeof(header) + i * sizeof(info), &info, sizeof(info));
		}
		if (DT.LoadImage(image.data(), static_cast<int64_t>(image.size()), "expr") != EHsLoadResult::Ok)
			return false;
		// 変数の値を書き込む-----------------------------------------------------------------------
		for (size_t i = 0; i < c.aName.size(); ++i)
		{
			for (int y = 0; y < c.nStep; ++y)
				DT.SetData(static_cast<int>(i), y, c.aValue[i][y], false);
		}
		return true;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	RunFast
	// [機能]	式を高速実行で処理し、ステップごとの結果を集める
	// [引数]	c	: 試験の条件
	// [戻値]	実行結果
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	Out RunFast(const Case& c)
	{
		Out				out(c.nStep);
		CHsFuncParserEx	FP;
		CHsDataMF		DT;
		HS_CHECK(MakeData(DT, c));
		double	d	= 0.0;
		FP.InitFastCalc();
		FP.m_nMode = 0;
		// 先に実行する式(誤りがあれば打ち切り)-----------------------------------------------------
		CHsStringArray	straPre, straF;
		CHsFormulaAnal::RemoveComment(c.straPre, straPre);
		for (int i = 0; i < straPre.GetSize(); ++i)
		{
			const int	rc	= FP.Calculate(straPre[i], &d);
			if (rc)
			{
				out.nPreRc = rc;
				return out;
			}
		}
		// 入出力のデータを登録して、式を準備-------------------------------------------------------
		FP.AddInputData(&DT);
		FP.AddOutputData(&DT);
		CHsFormulaAnal::RemoveComment(c.straF, straF);
		const bool	bInit	= FP.InitFastCalc(straF);
		// ステップごとに実行(準備に失敗したら戻り値は 1)-------------------------------------------
		for (int y = 0; y < c.nStep; ++y)
		{
			out.anRc[y] = bInit ? 0 : 1;
			if (!bInit)
				continue;
			FP.CalcFast(y);
			const HsFP_Symbol*	p	= FP.GetSymbol(c.strResult.c_str());
			if (p)
			{
				out.abHas[y]	= true;
				out.adVal[y]	= p->dValue;
			}
		}
		return out;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Hex
	// [機能]	値を正解の表と同じ形の16進の文字列にする
	// [引数]	bHas	: 値の有無
	//			d		: 値
	// [戻値]	double のビット列の16桁、値がなければ "-"
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string Hex(bool bHas, double d)
	{
		if (!bHas)
			return "-";
		uint64_t	n	= 0;
		std::memcpy(&n, &d, sizeof(n));
		char	sz[20];
		std::snprintf(sz, sizeof(sz), "%016llX", static_cast<unsigned long long>(n));
		return sz;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SameHex
	// [機能]	値が正解と同じかを調べる。ビット単位で同じならよく、非数は種類を問わない
	// [引数]	strGolden	: 正解の16進の文字列("-" は値なし)
	//			bHas		: 値の有無
	//			d			: 値
	// [戻値]	true:一致、false:不一致
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool SameHex(const std::string& strGolden, bool bHas, double d)
	{
		if (strGolden == "-" || !bHas)
			return strGolden == "-" && !bHas;
		const unsigned long long	n	= std::strtoull(strGolden.c_str(), nullptr, 16);
		double						g	= 0.0;
		std::memcpy(&g, &n, sizeof(g));
		return (std::isnan(g) && std::isnan(d)) || Hex(true, d) == strGolden;
	}

	// round は旧版の結果が誤りなので、手で求めた値と比べる
	const std::map<std::string, double>	ROUND_EXPECT	=
	{
		{ "e0318", 3.14 }, { "e0319", 3.0 }, { "e0320", 3.1 }, { "e0321", 0.0 }, { "e0322", 2.5 }, { "e0323", 3.0 },
		{ "e0324", -3.142 }, { "e0325", 0.0 }, { "e0326", 0.0 }, { "e0327", 1234.5678 }, { "e0363", 3.3 },
	};

	// 旧版の高速な実行は、比較の前後の TAG を見落として失敗する。通常の実行の結果を正解にする
	const std::set<std::string>	COMPARE_FIXED	=
	{
		"e0026", "e0027", "e0028", "e0029", "e0062", "e0063", "e0064", "e0065", "e0080", "e0494",
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestExpressions
	// [機能]	式の単体の実行結果(通常と高速)が、旧版の結果と一致することを確かめる
	// [引数]	dir	: 正解データのフォルダー(expr_cases.txt、expr.tsv)
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestExpressions(const fs::path& dir)
	{
		// 条件と正解の表を読み、試験の番号ごとにまとめる-------------------------------------------
		const std::vector<Case>					aCase	= LoadCases(dir / "expr_cases.txt");
		const std::vector<std::string>			aLine	= Lines(ReadAll(dir / "expr.tsv"));
		std::map<std::string, std::vector<std::vector<std::string>>>	mapRow;
		int		nRows	= 0;
		for (size_t i = 1; i < aLine.size(); ++i)
		{
			std::vector<std::string>	f	= Split(aLine[i], '\t');
			if (f.size() < 15)
				continue;
			mapRow[f[0]].push_back(f);
			++nRows;
		}
		// round の式は、正解の値を手で求めた値に差し替える-----------------------------------------
		int	nReplaced	= 0;
		for (const auto& [strId, dValue] : ROUND_EXPECT)
		{
			for (std::vector<std::string>& f : mapRow[strId])
			{
				HS_CHECK(f[4].find("round(") != std::string::npos);
				f[9] = f[13] = Hex(true, dValue);
				++nReplaced;
			}
		}
		HS_CHECK(nReplaced == 11);
		for (const std::string& strId : COMPARE_FIXED)
		{
			for (std::vector<std::string>& f : mapRow[strId])
			{
				HS_CHECK(f[12] == "1" && f[13] == "-" && f[8] == "0" && f[9] != "-");
				f[12] = f[8];
				f[13] = f[9];
			}
		}
		// 1件ずつ、通常と高速で実行----------------------------------------------------------------
		int		nDone	= 0;
		int		nBad	= 0;
		for (const Case& c : aCase)
		{
			const auto&	rows	= mapRow[c.strId];
			HS_CHECK(static_cast<int>(rows.size()) == c.nStep);
			if (static_cast<int>(rows.size()) != c.nStep)
				continue;
			const Out	D	= RunDirect(c);
			const Out	F	= RunFast(c);
			// ステップごとに、戻り値と値を照合-----------------------------------------------------
			for (int y = 0; y < c.nStep; ++y)
			{
				const std::vector<std::string>&	f	= rows[y];
				const bool	bDirect	= std::atoi(f[7].c_str()) == D.nPreRc && std::atoi(f[8].c_str()) == D.anRc[y]
					&& SameHex(f[9], D.abHas[y], D.adVal[y]);
				const bool	bFast	= std::atoi(f[11].c_str()) == F.nPreRc && std::atoi(f[12].c_str()) == F.anRc[y]
					&& SameHex(f[13], F.abHas[y], F.adVal[y]);
				++nDone;
				if (bDirect && bFast)
					continue;
				++nBad;
				std::printf("NG %s step %d [%s]\n  direct %d,%d,%s / golden %s,%s,%s\n  fast %d,%d,%s / golden %s,%s,%s\n",
					c.strId.c_str(), y, f[4].substr(0, 100).c_str(),
					D.nPreRc, D.anRc[y], Hex(D.abHas[y], D.adVal[y]).c_str(), f[7].c_str(), f[8].c_str(), f[9].c_str(),
					F.nPreRc, F.anRc[y], Hex(F.abHas[y], F.adVal[y]).c_str(), f[11].c_str(), f[12].c_str(), f[13].c_str());
			}
		}
		// 全部の行を照合して、不一致がないこと-----------------------------------------------------
		std::printf("expr: %d cases, %d/%d rows, %d mismatches\n", static_cast<int>(aCase.size()), nDone, nRows, nBad);
		HS_CHECK(nDone == nRows && nRows > 0);
		HS_CHECK(nBad == 0);
	}

	// 定義ファイルを適用した結果の照合=============================================================
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Copy
	// [機能]	文字列を Shift-JIS にして固定長の欄に写す
	// [引数]	pDst	: 書き込み先(0 で初期化済みであること)
	//			nSize	: 欄の byte 数。超える分は切り捨てる
	//			str		: UTF-8 の文字列
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Copy(char* pDst, size_t nSize, const CHsString& str)
	{
		const CHsString	strSjis	= CHsConv::Utf8ToSjis(str);
		std::memcpy(pDst, strSjis.GetData(), std::min(nSize, static_cast<size_t>(strSjis.GetLength())));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ToInfo
	// [機能]	換算の情報から、ファイルのチャンネル情報を作る(正解との比較用)
	// [引数]	SC	: チャンネルの換算の情報
	// [戻値]	チャンネル情報
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	HSS_TMD_DATAINFO ToInfo(const CHsScaleData& SC)
	{
		HSS_TMD_DATAINFO	info	= {};
		Copy(info.szDeviceName, sizeof(info.szDeviceName), SC.GetDeviceName());
		Copy(info.szTagName, sizeof(info.szTagName), SC.GetTagName());
		Copy(info.szDataName, sizeof(info.szDataName), SC.GetDataName());
		Copy(info.szUnit, sizeof(info.szUnit), SC.GetUnit());
		Copy(info.szMeasUnit, sizeof(info.szMeasUnit), SC.GetMeasUnit());
		info.cDataType	= static_cast<int8_t>(SC.GetDataType());
		info.fSlope		= SC.GetSlope();
		info.fOffset	= SC.GetOffset();
		info.fMin		= SC.GetMin();
		info.fMax		= SC.GetMax();
		info.fZero		= SC.GetZero();
		info.fFull		= SC.GetFull();
		info.cDigit		= static_cast<int8_t>(SC.GetDigit());
		info.fDelay		= SC.GetDelay();
		info.fFilter	= SC.GetFilter();
		info.fMinLimit	= SC.GetMinLimit();
		info.fMaxLimit	= SC.GetMaxLimit();
		return info;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestFormulaFiles
	// [機能]	計算式の定義ファイル(fcf)を適用した結果が、旧版の結果と一致することを確かめる
	// [引数]	golden	: 正解データのフォルダー(定義ごとの下位フォルダー)
	//			data	: サンプルのフォルダー(M1015.tmd と fcf)
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestFormulaFiles(const fs::path& golden, const fs::path& data)
	{
		const struct { const char* pszDir; const char8_t* pszFcf; }	aDef[]	=
		{
			{ "M1015", u8"M1015.fcf" }, { "vehicle", u8"車両試験.fcf" }, { "vehicle2", u8"車両試験2.fcf" }, { "test", u8"test.fcf" },
		};
		// 元のデータを読む-------------------------------------------------------------------------
		CHsDataMF	original;
		HS_CHECK(original.Load(ToUtf8(data / "M1015.tmd").c_str()) == EHsLoadResult::Ok);
		int	nOutputs	= 0;
		// 定義ごとに計算して、時間を表示-----------------------------------------------------------
		for (const auto& def : aDef)
		{
			const fs::path	dir	= golden / def.pszDir;
			// 旧版と同じ値が読める写しで計算する
			CHsDataMF		DT	= HsTestClampTail(original);
			CHsFormulaAnal	FA;
			HS_CHECK(FA.Load(ToUtf8(data / def.pszFcf).c_str()));
			const int64_t	nCalcEnd	= DT.GetSteps();
			const auto		start		= std::chrono::steady_clock::now();
			const EHsCalcResult	eResult	= FA.CalcSingleData(DT, 0, DT.GetSteps());
			const double	dMs			= std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
			std::printf("formula %s: %.1f ms %s\n", def.pszDir, dMs, FA.GetErrorText().GetData());

			// 全体の情報(成否、区間、チャンネル数、ステップ数)の照合-------------------------------
			const std::vector<std::string>	aLine	= Lines(ReadAll(dir / "index.tsv"));
			const std::vector<std::string>	head	= Split(aLine[0], '\t');
			HS_CHECK((eResult == EHsCalcResult::Ok) == (head[1] == "1"));
			HS_CHECK(static_cast<int>(FA.GetStep()) == std::atoi(head[3].c_str()));
			HS_CHECK(DT.GetChannels() == std::atoi(head[7].c_str()));
			HS_CHECK(DT.GetAbsSteps() == std::atoll(head[9].c_str()));
			HS_CHECK(nCalcEnd == std::atoll(head[11].c_str()));

			// 出力のチャンネルごとの照合-----------------------------------------------------------
			for (size_t i = 2; i < aLine.size(); ++i)
			{
				const std::vector<std::string>	f	= Split(aLine[i], '\t');
				if (f.size() < 3 || f[0] == "-")
					continue;
				const int	nCh	= std::atoi(f[1].c_str());
				++nOutputs;
				HS_CHECK(nCh < DT.GetChannels());
				if (nCh >= DT.GetChannels())
					continue;
				// 正解の値と情報を読む-------------------------------------------------------------
				const CHsScaleData&	SC	= DT.GetChannel(nCh);
				const std::string	bin		= ReadAll(dir / (f[0] + ".bin"));
				const std::string	infoG	= ReadAll(dir / (f[0] + ".info"));
				HS_CHECK(SC.GetDataSize() == 4);
				HS_CHECK(bin.size() == static_cast<size_t>(DT.GetAbsSteps()) * 4);
				// 値をステップごとに照合(float のビット列、非数どうしは一致)-----------------------
				int64_t	nDiff	= 0;
				int64_t	nFirst	= -1;
				for (int64_t y = 0; y < DT.GetAbsSteps() && bin.size() >= static_cast<size_t>(y + 1) * 4; ++y)
				{
					const uint8_t*	p	= DT.GetRawData() + y * DT.GetStepSize() + SC.GetOffsetInStep();
					float	a	= 0.0f;
					float	b	= 0.0f;
					std::memcpy(&a, p, 4);
					std::memcpy(&b, bin.data() + y * 4, 4);
					if (std::memcmp(&a, &b, 4) != 0 && !(std::isnan(a) && std::isnan(b)))
					{
						if (nDiff++ == 0)
						{
							nFirst = y;
							std::printf("  step %lld: %.9g golden %.9g\n", static_cast<long long>(y), a, b);
						}
					}
				}
				if (nDiff)
					std::printf("NG %s %s(%s): %lld values differ from step %lld\n", def.pszDir, f[0].c_str(), f[2].c_str(),
						static_cast<long long>(nDiff), static_cast<long long>(nFirst));
				HS_CHECK(nDiff == 0);
				// チャンネル情報の照合。違う byte を表示-------------------------------------------
				const HSS_TMD_DATAINFO	info	= ToInfo(SC);
				const bool	bInfo	= infoG.size() == sizeof(info) && std::memcmp(&info, infoG.data(), sizeof(info)) == 0;
				if (!bInfo && infoG.size() == sizeof(info))
				{
					const uint8_t*	p	= reinterpret_cast<const uint8_t*>(&info);
					for (size_t k = 0; k < sizeof(info); ++k)
					{
						if (p[k] != static_cast<uint8_t>(infoG[k]))
							std::printf("  info byte %zu: %02X golden %02X\n", k, p[k], static_cast<uint8_t>(infoG[k]));
					}
				}
				HS_CHECK(bInfo);
			}
		}
		std::printf("formula: %d outputs compared\n", nOutputs);
		HS_CHECK(nOutputs == 30);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SameDefinition
	// [機能]	2つの計算式の定義が同じかを調べる
	// [引数]	a	: 比べる定義
	//			b	: 比べる定義
	// [戻値]	true:同じ、false:違う
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool SameDefinition(const CHsFormulaAnal& a, const CHsFormulaAnal& b)
	{
		if (a.GetStep() != b.GetStep() || a.GetOutputCount() != b.GetOutputCount()
			|| a.GetPreFomulaCount() != b.GetPreFomulaCount())
			return false;
		// 出力のチャンネル情報---------------------------------------------------------------------
		for (int i = 0; i < a.GetOutputCount(); ++i)
		{
			const HSS_TMD_DATAINFO	x	= ToInfo(a.GetOutput(i));
			const HSS_TMD_DATAINFO	y	= ToInfo(b.GetOutput(i));
			if (std::memcmp(&x, &y, sizeof(x)) != 0)
				return false;
		}
		// 先に実行する式---------------------------------------------------------------------------
		for (int i = 0; i < a.GetPreFomulaCount(); ++i)
		{
			if (std::strcmp(a.GetPreFormula(i), b.GetPreFormula(i)) != 0)
				return false;
		}
		// 保存すると区間の後に空行が増えるので、式の末尾の空行は数えない
		CHsString	strA, strB;
		a.GetFormaula(strA);
		b.GetFormaula(strB);
		strA.TrimRight("\r\n");
		strB.TrimRight("\r\n");
		return strA == strB;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestRoundTrip
	// [機能]	定義ファイルを保存して読み直しても、内容が変わらないことを確かめる
	// [引数]	data	: サンプルのフォルダー
	//			temp	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestRoundTrip(const fs::path& data, const fs::path& temp)
	{
		int	nFiles	= 0;
		for (const char8_t* pszFcf : { u8"M1015.fcf", u8"車両試験.fcf", u8"車両試験2.fcf", u8"test.fcf" })
		{
			CHsFormulaAnal	a, b, c;
			if (!fs::exists(data / pszFcf))
				continue;
			++nFiles;
			HS_CHECK(a.Load(ToUtf8(data / pszFcf).c_str()));
			// 保存と読み直しを2回くり返して比べる--------------------------------------------------
			const std::string	strB	= ToUtf8(temp / u8"往復.fcf");
			const std::string	strC	= ToUtf8(temp / "2.fcf");
			HS_CHECK(a.Save(strB.c_str()));
			HS_CHECK(b.Load(strB.c_str()));
			HS_CHECK(SameDefinition(a, b));
			HS_CHECK(b.Save(strC.c_str()));
			HS_CHECK(c.Load(strC.c_str()));
			HS_CHECK(SameDefinition(b, c));
		}
		std::printf("fcf round trip: %d files\n", nFiles);
	}

	// 正解データがなくても行う試験=================================================================
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Calc
	// [機能]	UTF-8 の文字列の式を1つ実行する
	// [引数]	FP	: 解析器
	//			str	: 式
	//			d	: 結果の値(出力)
	// [戻値]	解析器の戻り値
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int Calc(CHsFuncParser& FP, const std::string& str, double& d)
	{
		return FP.Calculate(str.c_str(), &d);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Repeat
	// [機能]	文字列を繰り返してつなぐ
	// [引数]	psz	: 繰り返す文字列
	//			n	: 回数
	// [戻値]	つないだ文字列
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string Repeat(const char* psz, int n)
	{
		std::string	str;
		for (int i = 0; i < n; ++i)
			str += psz;
		return str;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestLimits
	// [機能]	長すぎる式、深すぎる括弧、極端な引数、変数の表のあふれで、落ちずに決まった結果になることを確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestLimits()
	{
		CHsFuncParser	FP;
		double			d	= 0.0;
		// 式の長さ、括弧の深さ、引数の数の上限-----------------------------------------------------
		HS_CHECK(Calc(FP, "R=1" + Repeat("+1", 20000), d) == CHsFuncParser::STATEMENT_OK && d == 20001.0);
		HS_CHECK(Calc(FP, "R=1" + Repeat("+1", 40000), d) == CHsFuncParser::SYNTAX_ERROR);
		FP.ClearAll();
		HS_CHECK(Calc(FP, "R=" + Repeat("(", 2000) + "1" + Repeat(")", 2000), d) == CHsFuncParser::STATEMENT_OK && d == 1.0);
		HS_CHECK(Calc(FP, "R=" + Repeat("(", 20000) + "1" + Repeat(")", 20000), d) == CHsFuncParser::SYNTAX_ERROR);
		FP.ClearAll();
		HS_CHECK(Calc(FP, "R=sum(1" + Repeat(",1", 400) + ")", d) == CHsFuncParser::STATEMENT_OK && d == 256.0);
		HS_CHECK(Calc(FP, "R=nothing(1)", d) == CHsFuncParser::FUNCTION_NOT_FOUND);
		HS_CHECK(Calc(FP, "R=round(1,1.0e300)", d) == CHsFuncParser::STATEMENT_OK && d == 1.0);
		// round の丸めと桁数の指定-----------------------------------------------------------------
		const struct { const char* pszFormula; double dWant; }	aRound[]	=
		{
			{ "R=round(2.5,0)", 3.0 }, { "R=round(-2.5,0)", -3.0 }, { "R=round(2.345,1.9)", 2.3 },
			{ "R=round(3.7,0.5)", 4.0 }, { "R=round(3.7,-0.5)", 0.0 }, { "R=round(3.7)", 0.0 },
			{ "R=round(0.1,100000)", 0.1 }, { "R=round(123456789.125,2)", 123456789.13 },
		};
		for (const auto& r : aRound)
		{
			HS_CHECK(Calc(FP, r.pszFormula, d) == CHsFuncParser::STATEMENT_OK && d == r.dWant);
		}
		// 極端に大きい添字や長い変数名-------------------------------------------------------------
		HS_CHECK(Calc(FP, "R=LinerTable(1.0e18,1,2,3,4,5,6)", d) == CHsFuncParser::STATEMENT_OK && d == 0.0);
		HS_CHECK(Calc(FP, "R=StoreData(1.0e300,1,1)", d) == CHsFuncParser::STATEMENT_OK);
		HS_CHECK(Calc(FP, Repeat("a", 30000) + "=1", d) == CHsFuncParser::STATEMENT_OK);
		HS_CHECK(!CHsFuncParser::GetErrorText(CHsFuncParser::SYNTAX_ERROR).IsEmpty());

		// 構文エラーの後は、同じ解析器の次の計算も失敗する(旧版と同じ)
		FP.ClearAll();
		HS_CHECK(Calc(FP, "R=1+*2", d) == CHsFuncParser::SYNTAX_ERROR);
		HS_CHECK(Calc(FP, "R=1", d) == CHsFuncParser::SYNTAX_ERROR);
		FP.ClearAll();
		HS_CHECK(Calc(FP, "R=1", d) == CHsFuncParser::STATEMENT_OK);

		// 変数の表があふれる
		int	nResult	= 0;
		for (int i = 0; i <= HsFP_MAX_SYMBOL && nResult == 0; ++i)
			nResult = Calc(FP, "v" + std::to_string(i) + "=1", d);
		HS_CHECK(nResult == CHsFuncParser::VARIABLE_BUFFER_FULL);

		// 高速実行でも同じ
		CHsFuncParserEx	Ex;
		CHsStringArray	straF;
		straF.Add(("R=" + Repeat("(", 20000) + "1" + Repeat(")", 20000)).c_str());
		Ex.InitFastCalc();
		HS_CHECK(!Ex.InitFastCalc(straF));
		HS_CHECK(!Ex.CalcFast(0));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestIndependent
	// [機能]	2つの解析器を交互に、また別々のスレッドで使っても、互いに影響しないことを確かめる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestIndependent()
	{
		CHsFuncParser	a, b;
		double			d	= 0.0;
		// StoreData の内容と変数は解析器ごと-------------------------------------------------------
		Calc(a, "InitStoreFuc()", d);
		Calc(a, "R=StoreData(0,1,1)", d);
		Calc(a, "x=10", d);
		Calc(b, "x=20", d);
		Calc(b, "R=StoreData(0,5,1)", d);
		HS_CHECK(Calc(a, "R=StoreData(0,2,1)", d) == 0 && d == 2.0);
		HS_CHECK(Calc(a, "R=x", d) == 0 && d == 10.0);
		a.ClearAll();		// StoreData の内容は残る
		HS_CHECK(Calc(a, "R=CountRegressStoreData(0,1,0)", d) == 0 && d == 0.0);
		HS_CHECK(Calc(a, "R=StoreData(0,3,1)", d) == 0 && d == 3.0);

		// 2つのスレッドで同時に実行----------------------------------------------------------------
		bool		abOk[2]	= { true, true };
		const auto	Run		= [&abOk](int n)
		{
			CHsFuncParser	FP;
			for (int i = 0; i < 500; ++i)
			{
				double	v	= 0.0;
				Calc(FP, "k=" + std::to_string(i + n * 1000), v);
				abOk[n] = abOk[n] && Calc(FP, "R=StoreData(0,k,1)+sum(k,0)", v) == 0 && v == (i == 0 ? 0 : i + n * 1000) + i + n * 1000;
			}
		};
		std::thread	t0(Run, 0);
		std::thread	t1(Run, 1);
		t0.join();
		t1.join();
		HS_CHECK(abOk[0] && abOk[1]);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	指定した回数の後に中止を返す、進捗の受け取り
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CancelAt : public IHsProgress
	{
	public:
		explicit CancelAt(int n) : m_nCount(n) {}	// n 回目までは続行する
		bool	OnProgress(int64_t, int64_t) override	{ return m_nCount-- > 0;	}
		int		m_nCount;	// 続行を返す残りの回数
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestAnal
	// [機能]	計算式の適用(区間の演算、上書き、中止、式の誤り、条件の誤り)を確かめる
	// [引数]	temp	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestAnal(const fs::path& temp)
	{
		// 2チャンネル、5ステップのデータと定義を作る-----------------------------------------------
		CHsDataMF	DT;
		HS_CHECK(HsTestLoadU16(DT, temp, { HsTestInfo("A"), HsTestInfo("B") }, { 1, 10, 2, 20, 3, 30, 4, 40, 5, 50 }));

		CHsFormulaAnal	FA;
		FA.AddOutput("C", "sum", "", 0, 100, -1);
		FA.AddOutput("D", "avg", "", 0, 100, -1);
		FA.SetPreFormaula("n=0");
		FA.SetFormaula("/* comment */\nC=A+B\nD=A.MAX // step");
		FA.SetStep(2);
		// 区間 2 ステップで計算--------------------------------------------------------------------
		CHsDataMF	work	= DT;
		HS_CHECK(FA.CalcSingleData(work, 0, work.GetSteps()) == EHsCalcResult::Ok);
		HS_CHECK(work.GetChannels() == 4 && work.GetStepSize() == 12);
		// C は区間の平均の和、D は区間の最大。結果は区間の全ステップに入る
		HS_CHECK(work.GetData(2, 0) == 16.5 && work.GetData(2, 1) == 16.5 && work.GetData(2, 4) == 55.0);
		HS_CHECK(work.GetData(3, 2) == 4.0 && work.GetData(0, 4) == 5.0 && work.GetData(1, 4) == 50.0);
		// 同じTAGは上書き
		HS_CHECK(FA.CalcSingleData(work, 0, work.GetSteps()) == EHsCalcResult::Ok);
		HS_CHECK(work.GetChannels() == 4);

		// 出力と同じTAGが整数のチャンネルなら、実数にして書く。計算しない範囲とほかのチャンネルの値は変わらない
		{
			HSS_TMD_DATAINFO	scaled	= HsTestInfo("A");
			scaled.fSlope	= 0.25f;
			scaled.fOffset	= -3.0f;
			CHsDataMF			into;
			HS_CHECK(HsTestLoadU16(into, temp, { scaled, HsTestInfo("B"), HsTestInfo("E") }, { 1, 10, 7, 2, 20, 8, 3, 30, 9, 4, 40, 6 }));
			const CHsDataMF		org		= into;
			CHsFormulaAnal		real;
			real.AddOutput("a", "", "", 0, 100, -1);
			real.AddOutput("E", "", "", 0, 100, -1);
			real.SetFormaula("A=B/3\nE=B/7");
			HS_CHECK(real.CalcSingleData(into, 1, 3) == EHsCalcResult::Ok && into.GetChannels() == 3 && into.GetStepSize() == 10);
			HS_CHECK(into.GetChannel(0).GetDataType() == HS_TMD_TYPE_R32 && into.GetChannel(2).GetDataType() == HS_TMD_TYPE_R32);
			HS_CHECK(into.GetChannel(1).GetDataType() == HS_TMD_TYPE_U16 && into.GetChannel(0).GetTagName() == "A");
			for (int i = 0; i < 4; ++i)
			{
				const bool	bCalc	= i == 1 || i == 2;
				HS_CHECK(into.GetData(1, i) == org.GetData(1, i));
				HS_CHECK(into.GetData(0, i) == (bCalc ? static_cast<double>(static_cast<float>((i + 1) * 10 / 3.0)) : org.GetData(0, i)));
				HS_CHECK(into.GetData(2, i) == (bCalc ? static_cast<double>(static_cast<float>((i + 1) * 10 / 7.0)) : org.GetData(2, i)));
			}
		}

		// 中止では変わらない-----------------------------------------------------------------------
		CHsDataMF	keep	= DT;
		CancelAt	cancel(0);
		HS_CHECK(FA.CalcSingleData(keep, 0, keep.GetSteps(), &cancel) == EHsCalcResult::Canceled);
		HS_CHECK(keep.GetChannels() == 2 && keep.GetRawSize() == DT.GetRawSize());

		// 比較の後ろにだけ出てくる TAG(旧版は見落として失敗する)-----------------------------------
		for (const auto& [pszFormula, dWant] : { std::pair<const char*, double>{ "C=(1==A)*100", 100.0 }, { "C=(1<=A)*100", 100.0 }, { "C=A!=2", 1.0 },
			{ "C=(2>=A)+(1!=A)", 1.0 }, { "C = 5 == A", 0.0 }, { "x=3\nC=x*(1==A)", 3.0 }, { "C=(B==10)*(A>=1)*A", 1.0 } })
		{
			CHsFormulaAnal	cmp;
			CHsDataMF		one	= DT;
			cmp.AddOutput("C", "", "", 0, 100, -1);
			cmp.SetFormaula(pszFormula);
			HS_CHECK(DT.GetData(0, 0) == 1.0 && DT.GetData(1, 0) == 10.0);
			HS_CHECK(cmp.CalcSingleData(one, 0, one.GetSteps()) == EHsCalcResult::Ok && one.GetData(2, 0) == dWant);
		}

		// 式の誤りでは、チャンネルは追加されたまま-------------------------------------------------
		FA.SetFormaula("C=A+");
		HS_CHECK(FA.CalcSingleData(keep, 0, keep.GetSteps()) == EHsCalcResult::FormulaError);
		HS_CHECK(keep.GetChannels() == 4 && FA.GetError() == CHsFuncParser::SYNTAX_ERROR && !FA.GetErrorText().IsEmpty());
		FA.SetPreFormaula("n=");
		HS_CHECK(FA.CalcSingleData(keep, 0, keep.GetSteps()) == EHsCalcResult::PreFormulaError);

		// 区間が 0、データがない-------------------------------------------------------------------
		FA.SetStep(0);
		HS_CHECK(FA.CalcSingleData(keep, 0, keep.GetSteps()) == EHsCalcResult::BadStep);
		CHsDataMF	none;
		HS_CHECK(FA.CalcSingleData(none, 0, 10) == EHsCalcResult::NoData);

		// 遅れの補正で使えるステップが 0 のデータ--------------------------------------------------
		HSS_TMD_DATAINFO	late	= HsTestInfo("A");
		late.fDelay = 100.0f;
		HS_CHECK(HsTestLoadU16(DT, temp, { late, HsTestInfo("B") }, { 1, 10, 2, 20 }));
		HS_CHECK(DT.GetSteps() == 0);
		for (const uint32_t dwStep : { 1u, 3u, 0xFFFFFFFFu })
		{
			FA.SetStep(dwStep);
			FA.SetPreFormaula("C=1");
			FA.SetFormaula("C=A+B");
			CHsDataMF	empty	= DT;
			HS_CHECK(FA.CalcSingleData(empty, 0, empty.GetSteps()) == EHsCalcResult::Ok);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestBrokenFile
	// [機能]	壊れた定義ファイルを与えても落ちないことと、保存の失敗を確かめる
	// [引数]	temp	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SameRaw
	// [機能]	展開後のデータが全部の bit で同じかを調べる
	// [引数]	a	: データ
	//			b	: データ
	// [戻値]	true:同じ
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool SameRaw(const CHsDataMF& a, const CHsDataMF& b)
	{
		return a.GetRawSize() == b.GetRawSize()
			&& std::memcmp(a.GetRawData(), b.GetRawData(), static_cast<size_t>(a.GetRawSize())) == 0;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CheckParallel
	// [機能]	式を 1 と 2, 3, 8, 16 スレッドで適用して、判定と、結果の全部の bit が同じことを確かめる
	// [引数]	data		: 対象のデータ
	//			pszFormula	: 毎ステップ式
	//			dwStep		: Step
	//			bParallel	: true:分けて計算できる式
	//			nStart		: 開始のステップ
	// [戻値]	なし
	// [備考]	C=出力の2本は、TAG が O1, O2 の R32
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void CheckParallel(const CHsDataMF& data, const char* pszFormula, uint32_t dwStep, bool bParallel, int64_t nStart = 0)
	{
		CHsFormulaAnal	FA;
		FA.AddOutput("O1", "o1", "", 0, 0, -1);
		FA.AddOutput("O2", "o2", "", 0, 0, -1);
		FA.SetPreFormaula("s=1\nn=0");
		FA.SetFormaula(pszFormula);
		FA.SetStep(dwStep);
		FA.SetThreads(1);
		CHsDataMF			one		= data;
		const EHsCalcResult	eOne	= FA.CalcSingleData(one, nStart, one.GetSteps());
		HS_CHECK(eOne == EHsCalcResult::Ok && FA.GetUsedThreads() == 1);
		const int64_t	nCount	= (std::max<int64_t>(0, data.GetSteps() - nStart) + dwStep - 1) / dwStep;
		for (const int nThreads : { 2, 3, 8, 16 })
		{
			// 同じ設定で2回。前の計算の状態が残っていても同じ結果
			for (int r = 0; r < 2; ++r)
			{
				FA.SetThreads(nThreads);
				CHsDataMF	work	= data;
				HS_CHECK(FA.CalcSingleData(work, nStart, work.GetSteps()) == eOne);
				HS_CHECK(SameRaw(work, one));
				const bool	bUsed	= bParallel && nCount > 2;
				HS_CHECK((FA.GetUsedThreads() == nThreads) == bUsed);
				if ((FA.GetUsedThreads() == nThreads) != bUsed || !SameRaw(work, one))
					std::printf("  formula: %s (step %u, threads %d, used %d)\n", pszFormula, dwStep, nThreads, FA.GetUsedThreads());
			}
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestParallel
	// [機能]	式を複数のスレッドで適用する判定と結果を確かめる
	// [引数]	temp	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestParallel(const fs::path& temp)
	{
		// ステップの順番に依存しない式
		const char* const	aPure[]	=
		{
			"O1=C0+C1",
			"O1=C0*2\nO2=O1+1",
			"x=C6\nO1=x+C7\nO2=sqrt(abs(O1))+avg(sin(C0),exp(C1/1000),pow(abs(C2),0.3),min(C0,C1),max(C3,C4))",
			"O1=stdev(C0,C1,C2)+round(C7,2)+mod(C3,7)+sum(C4,C5,-C6)+log(C7)+log10(C6)\nO2=C10+C20*2+C40*4+C8/C9",
			"O1=LinerTable(2,0,0,10,5,-100,100,C0)+CalcVIS(40,C4,100,5,C0)+CalcAbsHumidity(C4,C5,101)\nO2=CalcSatPressure(C5)+CalcEGR(C0,C1,C2)",
			"O1=C0>C1\nO2=(C0<C1)+(C2>C3)*2+(C4<C5)*4+C6^2-C7%3",
			"a=C0\na=a+1\nO1=a",
			"O1=C0\nO1=O1*3\nO2=O1-C0",
		};
		// 前のステップの値を使う式、純粋でない関数の式、書く前の自分の出力を読む式、接点に書く式
		const char* const	aSerial[]	=
		{
			"n=n+1\nO1=n",
			"O1=s\ns=C0",
			"O1=O1+C0",
			"O1=O2\nO2=C0",
			"O1=C0\nO2=s+O1\ns=O2",
			"O1=StoreData(1,C0,1)",
			"O1=C0\nx=InitStoreFuc()",
			"x=UseRad()\nO1=sin(C0)",
			"O1=C0+CountRegressStoreData(1,2,2)",
			"C10=C0>0",
			"C20=C1>0\nO1=C21",
		};
		CHsDataMF	data;
		for (const int64_t nSteps : { 1, 2, 3, 4, 7, 37, 20000 })
		{
			HS_CHECK(HsTestMixed(data, temp, nSteps, false));
			for (const char* psz : aPure)
			{
				CheckParallel(data, psz, 1, true);
				if (nSteps >= 37)
					CheckParallel(data, psz, 7, true);
			}
			for (const char* psz : aSerial)
				CheckParallel(data, psz, 1, false);
			CheckParallel(data, "O1=C0.AVG+C1.MAX\nO2=C2.MIN+C3.SUM+C4", 5, true);
		}
		// 単純な式の値は、1点ずつ読んで確かめる---------------------------------------------------
		CHsFormulaAnal	FA;
		FA.AddOutput("O1", "o1", "", 0, 0, -1);
		FA.SetFormaula("O1=C0+C1");
		FA.SetThreads(8);
		CHsDataMF	work	= data;
		HS_CHECK(FA.CalcSingleData(work, 3, work.GetSteps()) == EHsCalcResult::Ok && FA.GetUsedThreads() == 8);
		const int	nOut	= work.Tag2Index("O1");
		int			nBad	= 0;
		for (int64_t y = 0; y < data.GetSteps(); ++y)
		{
			double			a	= 0.0;
			double			b	= 0.0;
			const bool		bA	= data.GetData(0, y, a);
			const bool		bB	= data.GetData(1, y, b);
			const float		f	= y < 3 ? 0.0f : static_cast<float>(a + b);
			const double	d	= work.GetData(nOut, y);
			// 欠測を読んだ行は非数
			nBad += (y >= 3 && !(bA && bB)) ? !std::isnan(d) : d != static_cast<double>(f);
		}
		HS_CHECK(nBad == 0);
		// 途中の中止では変わらない
		CancelAt	cancel(2);
		work = data;
		HS_CHECK(FA.CalcSingleData(work, 0, work.GetSteps(), &cancel) == EHsCalcResult::Canceled);
		HS_CHECK(SameRaw(work, data) && work.GetChannels() == data.GetChannels());

		// 遅れ: 正の遅れへの書き込みは分ける。負の遅れは、開始が遅れより後なら分ける
		HS_CHECK(HsTestMixed(data, temp, 5000, true));
		for (const uint32_t dwStep : { 1u, 7u })
		{
			CheckParallel(data, "O1=C0+C1+C2\nO2=C4", dwStep, true);
			CheckParallel(data, "C1=C0*2\nO1=C2", dwStep, true);		// +0.5秒
			CheckParallel(data, "C2=C0*2", dwStep, false);				// -0.3秒
			CheckParallel(data, "C2=C0*2", dwStep, true, 3);
			CheckParallel(data, "C1=C1+1", dwStep, false);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestBrokenFile(const fs::path& temp)
	{
		const fs::path		path	= temp / "broken.fcf";
		const std::string	strPath	= ToUtf8(path);
		CHsFormulaAnal		FA;
		HS_CHECK(!FA.Load(ToUtf8(temp / "none.fcf").c_str()));

		// 空、バイナリ、欠けた項目、長すぎる行-----------------------------------------------------
		std::string	strBinary;
		for (int i = 0; i < 100000; ++i)
			strBinary += static_cast<char>((i * 7919) >> 3);
		for (const std::string& str : { std::string(), strBinary, std::string("[Output Data]\n\t\t\t\t\n[Formula]"),
			std::string("[Calc Config]\nStep=0\n[Output Data]\nx\ty\n[Formula]\nA=1\n"),
			"[Output Data]\n" + Repeat("x", 100000) + "\ty\tz\t1e999\t-1e999\t999\n[Pre Formula]\n\x82\n[Formula]\n\x82\xa0=1\n" })
		{
			WriteAll(path, str);
			FA.Load(strPath.c_str());
			CHsDataMF	DT;
			HS_CHECK(HsTestLoadU16(DT, temp, { HsTestInfo("A") }, { 1, 2 }));
			FA.CalcSingleData(DT, 0, DT.GetSteps());
		}

		// 改行のない最後の行は読まない(旧版と同じ)。保存した見出しは読み直せる---------------------
		WriteAll(path, "[Pre Formula]\r\na=1\r\n\r\n[Formula]\r\nb=a\r\nc=b");
		HS_CHECK(FA.Load(strPath.c_str()));
		HS_CHECK(FA.GetPreFomulaCount() == 1 && FA.GeteFomulaCount() == 1);
		HS_CHECK(FA.Save(strPath.c_str(), 2));
		HS_CHECK(!FA.Load(strPath.c_str()));
		HS_CHECK(!FA.Load(ToUtf8(temp / "none.fcf").c_str(), 2));
		HS_CHECK(!FA.Save(ToUtf8(temp / "no_dir" / "a.fcf").c_str()));
	}
}

namespace
{
	// 欠測=========================================================================================
	constexpr double	HS_NAN	= std::numeric_limits<double>::quiet_NaN();

	// 非数どうしも等しいとみなす
	bool SameValue(double d, double dWant)
	{
		return std::isnan(dWant) ? std::isnan(d) : d == dWant;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CalcMissing
	// [機能]	出力を加えて式を適用する
	// [引数]	data		: 対象のデータ
	//			aOut		: 出力の TAG
	//			pszFormula	: 毎ステップ式
	//			nThreads	: スレッド数
	//			pUsed		: 使ったスレッド数の格納先。nullptr 可
	// [戻値]	true:成功
	// [備考]	事前式は s=0
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool CalcMissing(CHsDataMF& data, const std::vector<const char*>& aOut, const char* pszFormula, int nThreads = 0,
		int* pUsed = nullptr)
	{
		CHsFormulaAnal	FA;
		for (const char* pszTag : aOut)
		{
			FA.AddOutput(pszTag, pszTag, "", 0, 100, -1);
		}
		FA.SetPreFormaula("s=0");
		FA.SetFormaula(pszFormula);
		FA.SetThreads(nThreads);
		const bool	bOk	= FA.CalcSingleData(data, 0, data.GetSteps()) == EHsCalcResult::Ok;
		if (pUsed)
		{
			*pUsed = FA.GetUsedThreads();
		}
		return bOk;
	}

	// TAG のチャンネルの値が、aWant と同じか
	bool CheckChannel(const CHsDataMF& data, const char* pszTag, const std::vector<double>& aWant)
	{
		const int	nCh	= data.Tag2Index(pszTag);
		bool		bOk	= nCh >= 0;
		for (size_t i = 0; bOk && i < aWant.size(); ++i)
		{
			const double	d	= data.GetData(nCh, static_cast<int64_t>(i));
			if (!SameValue(d, aWant[i]))
			{
				std::printf("NG %s[%d] = %.17g, want %.17g\n", pszTag, static_cast<int>(i), d, aWant[i]);
				bOk = false;
			}
		}
		return bOk;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestMissingGroups
	// [機能]	周波数の違うグループと、欠測の塊を省いた表で、欠測を読む
	// [引数]	temp	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	A は 10Hz、B は 5Hz。A は 1000 点目から先が欠測(省いた表でも同じ結果になる)
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestMissingGroups(const fs::path& temp)
	{
		constexpr int64_t	STEPS	= 200000;
		HSS_TMD_DATAINFO	a		= HsTestInfo("A");
		a.fMinLimit	= 0.0f;
		a.fMaxLimit	= 60000.0f;
		HSS_TMD_DATAINFO	b		= a;
		std::strcpy(b.szTagName, "B");
		CHsDataMF	base;
		HS_CHECK(HsTestLoadU16(base, temp, { a, b }, { 1, 2 }));
		CHsScaleDataArray	aCh;
		aCh.Add(base.GetChannel(0));
		aCh.Add(base.GetChannel(1));
		CHsIntArray	anGroup;
		anGroup.Add(0);
		anGroup.Add(1);
		CHsScaleDataArray	aOffset	= aCh;
		CHsDWordArray		adwStep;
		HS_CHECK(CHsDataMF::MakeGroupOffsets(aOffset, anGroup, 2, adwStep));
		// A は1000点目まで値があり、3の倍数の点は欠測。B は5の倍数の点が欠測
		const auto	ValueA	= [](int64_t i) { return (i < 1000 && i % 3 != 0) ? static_cast<int>(i % 100) + 1 : 0; };
		const auto	ValueB	= [](int64_t i) { return i % 5 != 0 ? static_cast<int>(i % 50) + 1 : 0; };
		CHsArray<HsDataGroupInput>	aInput;
		HS_CHECK(aInput.SetSize(2));
		for (int g = 0; g < 2; ++g)
		{
			HsDataGroupInput&	input	= aInput[g];
			input.dSmpRate	= g == 0 ? 10.0 : 5.0;
			input.nRateType	= HS_TMD_TIME_SEC;
			input.nRows		= g == 0 ? STEPS : STEPS / 2;
			HS_CHECK(input.abData.SetSize(input.nRows * adwStep[g]));
			for (int64_t r = 0; r < input.nRows; ++r)
			{
				aOffset[g].SetValue(input.abData.GetData() + r * adwStep[g], g == 0 ? ValueA(r) : ValueB(r));
			}
		}
		HSS_TMD_HEADER	header	= base.GetFileHeader();
		header.cSmpRateType		= HS_TMD_TIME_SEC;
		CHsDataMF	dense;
		HS_CHECK(dense.AssignGroups(header, aCh, anGroup, aInput, STEPS) == EHsLoadResult::Ok);
		CHsDataMF	sparse	= dense;
		const uint16_t	blank	= 0;
		HS_CHECK(sparse.MakeSparse(0, reinterpret_cast<const uint8_t*>(&blank)) && sparse.IsSparse());

		for (const CHsDataMF* pSrc : { &dense, &sparse })
		{
			CHsDataMF	work	= *pSrc;
			HS_CHECK(CalcMissing(work, { "C", "D" }, "C=A+valid(B,0)\nD=valid(A,-1)"));
			bool	bOk	= true;
			const int	nC	= work.Tag2Index("C");
			const int	nD	= work.Tag2Index("D");
			for (int64_t i = 0; bOk && i < 3000; ++i)
			{
				const int	nA	= ValueA(i);
				const int	nB	= ValueB(i / 2);
				bOk = SameValue(work.GetData(nC, i), nA == 0 ? HS_NAN : nA + nB)
					&& work.GetData(nD, i) == (nA == 0 ? -1 : nA);
			}
			HS_CHECK(bOk);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestMissingThreads
	// [機能]	欠測のあるデータで、複数のスレッドの結果が1スレッドと同じことを確かめる
	// [引数]	temp	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestMissingThreads(const fs::path& temp)
	{
		constexpr int		STEPS	= 500000;
		HSS_TMD_DATAINFO	a		= HsTestInfo("A");
		a.fMinLimit	= 0.0f;
		a.fMaxLimit	= 60000.0f;
		std::vector<uint16_t>	raw(STEPS);
		for (int i = 0; i < STEPS; ++i)
		{
			raw[static_cast<size_t>(i)] = static_cast<uint16_t>(i % 7);
		}
		CHsDataMF	DT;
		HS_CHECK(HsTestLoadU16(DT, temp, { a }, raw));
		const char*	pszFormula	= "C=A*2+1\nD=valid(C,-1)\nE=(A==3)+(A>3)";
		CHsDataMF	one		= DT;
		CHsDataMF	many	= DT;
		int			nUsed	= 0;
		HS_CHECK(CalcMissing(one, { "C", "D", "E" }, pszFormula, 1));
		HS_CHECK(CalcMissing(many, { "C", "D", "E" }, pszFormula, 8, &nUsed) && nUsed > 1);
		HS_CHECK(one.GetRawSize() == many.GetRawSize()
			&& std::memcmp(one.GetRawData(), many.GetRawData(), static_cast<size_t>(one.GetRawSize())) == 0);
		HS_CHECK(std::isnan(one.GetData(1, 7)) && one.GetData(2, 7) == -1 && one.GetData(2, 8) == 3);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestMissing
	// [機能]	欠測の値を読む式、valid() 関数、グループのあるデータ、複数のスレッドを確かめる
	// [引数]	temp	: 作業用のフォルダー
	// [戻値]	なし
	// [備考]	記録値 0 が欠測になる整数のチャンネルを使う
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestMissing(const fs::path& temp)
	{
		HSS_TMD_DATAINFO	a	= HsTestInfo("A");
		a.fMinLimit	= 0.0f;
		a.fMaxLimit	= 60000.0f;
		HSS_TMD_DATAINFO	b	= a;
		std::strcpy(b.szTagName, "B");
		CHsDataMF	DT;
		HS_CHECK(HsTestLoadU16(DT, temp, { a, b }, { 1, 10, 0, 20, 3, 0, 60000, 40, 5, 50 }));
		const double	N	= HS_NAN;

		// 欠測の値は非数になる。出力に書いた値を、同じステップで読める-----------------------------
		CHsDataMF	work	= DT;
		HS_CHECK(CalcMissing(work, { "C", "D", "E", "V", "G" },
			"C=A+B\nD=A>2\ns=s+valid(A,0)\nE=s\nV=valid(A,-1)\nG=valid(C,-2)"));
		HS_CHECK(CheckChannel(work, "C", { 11, N, N, N, 55 }));
		HS_CHECK(CheckChannel(work, "D", { 0, 0, 1, 0, 1 }));		// 非数との > は 0
		HS_CHECK(CheckChannel(work, "E", { 1, 1, 4, 4, 9 }));
		HS_CHECK(CheckChannel(work, "V", { 1, -1, 3, -1, 5 }));
		HS_CHECK(CheckChannel(work, "G", { 11, -2, -2, -2, 55 }));
		// 非数を記録したチャンネルを読み直しても同じ
		HS_CHECK(CalcMissing(work, { "H" }, "H=valid(C,-3)"));
		HS_CHECK(CheckChannel(work, "H", { 11, -3, -3, -3, 55 }));

		// valid という名前の変数と TAG は、今までどおり使える---------------------------------------
		work = DT;
		HS_CHECK(CalcMissing(work, { "F", "G" }, "valid=5\nF=valid+valid(B,valid)\nG = valid + 1"));
		HS_CHECK(CheckChannel(work, "F", { 15, 25, 10, 45, 55 }));
		HS_CHECK(CheckChannel(work, "G", { 6, 6, 6, 6, 6 }));
		HSS_TMD_DATAINFO	v	= a;
		std::strcpy(v.szTagName, "valid");
		CHsDataMF	named;
		HS_CHECK(HsTestLoadU16(named, temp, { v }, { 7, 0, 9 }));
		HS_CHECK(CalcMissing(named, { "F" }, "F=valid(valid,-1)+valid"));
		HS_CHECK(CheckChannel(named, "F", { 14, N, 18 }));
		// 引数が足りなければ 0。無限大も置き換える
		work = DT;
		HS_CHECK(CalcMissing(work, { "F", "G" }, "F=valid(A)\nG=valid(B/(B-B),-4)"));
		HS_CHECK(CheckChannel(work, "F", { 0, 0, 0, 0, 0 }));
		HS_CHECK(CheckChannel(work, "G", { -4, -4, -4, -4, -4 }));

		// Step が 2 以上は、有効な点だけの平均(今までと同じ)---------------------------------------
		work = DT;
		CHsFormulaAnal	step;
		step.AddOutput("C", "", "", 0, 100, -1);
		step.SetFormaula("C=A");
		step.SetStep(2);
		HS_CHECK(step.CalcSingleData(work, 0, work.GetSteps()) == EHsCalcResult::Ok);
		HS_CHECK(CheckChannel(work, "C", { 1, 1, 3, 3, 5 }));

		TestMissingGroups(temp);
		TestMissingThreads(temp);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	main
// [機能]	計算式の試験を実行する。正解データやサンプルがない分は飛ばす
// [引数]	なし
// [戻値]	0:成功、1:失敗、77:式の正解データがなく照合を飛ばした
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int main()
{
	const fs::path	temp	= fs::temp_directory_path() / HsTestTempName(u8"hs_formula_test_");
	fs::create_directories(temp);

	// 正解データがなくても行う試験-----------------------------------------------------------------
	TestLimits();
	TestIndependent();
	TestAnal(temp);
	TestMissing(temp);
	TestBrokenFile(temp);
	TestParallel(temp);

	// 正解データとの照合---------------------------------------------------------------------------
	const fs::path	golden	= FromUtf8(HS_GOLDEN_DIR);
	const fs::path	data	= FromUtf8(HS_SAMPLE_DIR) / "DATA";
	bool			bSkip	= true;
	if (fs::exists(golden / "expr" / "expr.tsv"))
	{
		bSkip = false;
		TestExpressions(golden / "expr");
	}
	if (fs::exists(data / "M1015.tmd"))
	{
		TestRoundTrip(data, temp);
		if (fs::exists(golden / "formula"))
			TestFormulaFiles(golden / "formula", data);
	}

	// 後始末と結果の表示---------------------------------------------------------------------------
	std::error_code	ec;
	fs::remove_all(temp, ec);

	std::printf("%d checks, %d failed\n", g_nHsTestCount, g_nHsTestFail);
	if (g_nHsTestFail)
		return 1;
	return bSkip ? SKIP_CODE : 0;
}
