//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	test_extgraph.cpp
//	目的		:	詳細グラフの設定、描画、図としてのコピーの試験
//					引数なし       : .grp と壊れた指定の試験(サンプルがなくても動く)
//					golden         : 旧版の描画(golden_graph)との照合。なければ 77
//					--png <フォルダー> : 正解と同じ条件の画像を書き出す
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#ifdef _WIN32
#include <wx/msw/wrapwin.h>
#endif

#include <wx/app.h>
#include <wx/bitmap.h>
#include <wx/dcmemory.h>
#include <wx/image.h>
#include <wx/init.h>
#include <wx/stopwatch.h>

#include "ExtGraphRenderer.h"
#include "HsTest.h"
#include "HsTestTmd.h"
#include "lib/base/HsConv.h"

namespace fs = std::filesystem;

// GTK の初期化には、画面のあるアプリのクラスが要る
wxIMPLEMENT_APP_NO_MAIN(wxApp);

namespace
{
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Utf8
	// [機能]	パスを UTF-8 の std::string にする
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
	// [関数]	ReadAll
	// [機能]	ファイルの内容をそのまま全部読む
	// [引数]	path	: ファイル
	// [戻値]	ファイルの内容。開けなければ空
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string ReadAll(const fs::path& path)
	{
		std::ifstream	file(path, std::ios::binary);
		std::ostringstream	out;
		out << file.rdbuf();
		return out.str();
	}


	// 正解との照合=================================================================================
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	正解との照合の条件1件
	//-----------------------------------------------------------------------------------------------------------------
	struct Case
	{
		const char*	pszName;				// ケース名。正解ファイルの名前に使う
		int			nMode;					// 表示の種類(context.nViewMode)
		const char*	pszTmd;					// サンプルのTMDのファイル名
		const char*	pszGrp;					// .grp のパス
		int64_t		nStart;					// 表示の開始位置
		int			nWidth, nHeight;		// 画像の大きさ
		std::vector<int64_t>	anReadLine;	// 読み取り線の位置
	};

	// 照合する条件の一覧
	const std::vector<Case>	CASES	=
	{
		{ "M1015", 0, "M1015.tmd", "DATA/M1015.grp", 0, 1188, 840, {} },
		{ "M1015_from3000", 0, "M1015.tmd", "DATA/M1015.grp", 3000, 1188, 840, {} },
		{ "4WD", 0, "4WD.tmd", "DATA/4WD.grp", 0, 1188, 840, {} },
		{ "4WD_large", 0, "4WD.tmd", "DATA/4WD.grp", 0, 3508, 2480, {} },
		{ "4WD_wide", 0, "4WD.tmd", "DATA/4WD.grp", 0, 1600, 840, {} },
		{ "4WD_mode1", 1, "4WD.tmd", "4WD_mode1.grp", 0, 1188, 840, { 10000, 30000 } },
		{ "default_on_4WD", 0, "4WD.tmd", "bin/default.grp", 0, 1188, 840, {} },
		{ "test_old", 0, "M1015.tmd", "DATA/test.grp", 0, 1188, 840, {} },
	};

#ifdef _WIN32		// 旧版の描画の記録は EMF と比べる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Mode1Grp
	// [機能]	4WD.grp の CH1～CH3 に読み取り線番号を付ける
	// [引数]	src	: 元の .grp の内容
	// [戻値]	書き換えた内容
	// [備考]	make_graph_golden.py と同じ書き換えをする
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string Mode1Grp(const std::string& src)
	{
		std::string	out;
		size_t		nTop	= 0;
		// 1行ずつ処理する--------------------------------------------------------------------------
		while (nTop <= src.size())
		{
			size_t	nEnd	= src.find("\r\n", nTop);
			if (nEnd == std::string::npos)
			{
				nEnd = src.size();
			}
			std::string	line	= src.substr(nTop, nEnd - nTop);
			// 対象の行はタブで分けて、項目を作り直す-----------------------------------------------
			if (line.rfind("CH1=", 0) == 0 || line.rfind("CH2=", 0) == 0 || line.rfind("CH3=", 0) == 0)
			{
				std::vector<std::string>	f;
				std::stringstream			ss(line);
				for (std::string s; std::getline(ss, s, '\t'); )
				{
					f.push_back(s);
				}
				for (int i = 0; i < 4; ++i)
				{
					f.push_back("0");
				}
				f.resize(5);
				f.insert(f.end(), { "0", "1", "0", std::string(1, static_cast<char>('0' + line[2] - '1')) });
				line = f[0];
				for (size_t i = 1; i < f.size(); ++i)
				{
					line += "\t" + f[i];
				}
			}
			out += line;
			if (nEnd == src.size())
			{
				break;
			}
			out += "\r\n";
			nTop = nEnd + 2;
		}
		return out;
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	描画の記録。線分は端点とペン、文字は基準点と揃えとフォント
	//-----------------------------------------------------------------------------------------------------------------
	struct Record
	{
		std::vector<std::string>	aLine;	// 線分
		std::vector<std::string>	aText;	// 文字
	};

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	ペンの属性
	//-----------------------------------------------------------------------------------------------------------------
	struct Pen
	{
		long		nWidth	= 0;	// 幅
		unsigned	nColor	= 0;	// 色
		unsigned	nCap	= 0;	// 拡張ペンの端と角。それ以外は0
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	LineText
	// [機能]	線分1本を比較用の文字列にする
	// [引数]	x1	: 始点の X
	//			y1	: 始点の Y
	//			x2	: 終点の X
	//			y2	: 終点の Y
	//			pen	: ペン
	// [戻値]	文字列
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string LineText(long x1, long y1, long x2, long y2, const Pen& pen)
	{
		char	sz[160];
		std::snprintf(sz, sizeof(sz), "%ld %ld - %ld %ld w=%ld c=%06X cap=%04X", x1, y1, x2, y2, pen.nWidth, pen.nColor, pen.nCap);
		return sz;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TextText
	// [機能]	文字1件を比較用の文字列にする
	// [引数]	x		: 基準点の X
	//			y		: 基準点の Y
	//			nAlign	: 揃えの指定
	//			nHeight	: フォントの高さ
	//			nEsc	: フォントの角度(lfEscapement)
	//			str		: 文字列(UTF-8)
	// [戻値]	文字列
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string TextText(long x, long y, unsigned nAlign, long nHeight, long nEsc, const std::string& str)
	{
		char	sz[160];
		std::snprintf(sz, sizeof(sz), "%ld %ld align=%u h=%ld esc=%ld \"", x, y, nAlign, nHeight, nEsc);
		return sz + str + "\"";
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ReadGolden
	// [機能]	旧版の描画の記録(テキスト)を読む
	// [引数]	path	: 正解のファイル
	// [戻値]	線分と文字の記録
	// [備考]	文字列は Shift_JIS なので UTF-8 に変換する。空の文字列は記録しない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	Record ReadGolden(const fs::path& path)
	{
		Record	rec;
		std::ifstream	file(path, std::ios::binary);
		std::map<unsigned long, Pen>					pens;
		std::map<unsigned long, std::pair<long, long>>	fonts;
		Pen		pen;
		std::pair<long, long>	font;
		unsigned	nAlign	= 0;
		long		x = 0, y = 0;
		// 1行ずつ命令を解釈する--------------------------------------------------------------------
		for (std::string line; std::getline(file, line); )
		{
			while (!line.empty() && line.back() == '\r')
			{
				line.pop_back();
			}
			unsigned long	n		= 0;
			long			a = 0, b = 0;
			unsigned		style	= 0, color = 0;
			// 移動と線
			if (std::sscanf(line.c_str(), "M %ld %ld", &a, &b) == 2)
			{
				x = a;
				y = b;
			}
			else if (std::sscanf(line.c_str(), "L %ld %ld", &a, &b) == 2)
			{
				rec.aLine.push_back(LineText(x, y, a, b, pen));
				x = a;
				y = b;
			}
			// ペンとフォントの作成と選択-----------------------------------------------------------
			else if (std::sscanf(line.c_str(), "PEN #%lu style=%u width=%ld color=%X", &n, &style, &a, &color) == 4)
			{
				pens[n] = { a, color, 0 };
			}
			else if (std::sscanf(line.c_str(), "EXTPEN #%lu style=%X width=%ld color=%X", &n, &style, &a, &color) == 4)
			{
				pens[n] = { a, color, style & (PS_ENDCAP_MASK | PS_JOIN_MASK) };
			}
			else if (std::sscanf(line.c_str(), "FONT #%lu height=%ld esc=%ld", &n, &a, &b) == 3)
			{
				fonts[n] = { a, b };
			}
			else if (std::sscanf(line.c_str(), "SEL #%lu", &n) == 1)
			{
				if (pens.count(n))
				{
					pen = pens[n];
				}
				if (fonts.count(n))
				{
					font = fonts[n];
				}
				// 同じ番号はペンかフォントのどちらかで、後で作った方
			}
			// 文字の揃えと出力---------------------------------------------------------------------
			else if (std::sscanf(line.c_str(), "ALIGN %u", &style) == 1)
			{
				nAlign = style;
			}
			else if (std::sscanf(line.c_str(), "TEXT %ld %ld", &a, &b) == 2)
			{
				const size_t	nTop	= line.find('"');
				const size_t	nEnd	= line.rfind('"');
				const std::string	sjis	= line.substr(nTop + 1, nEnd - nTop - 1);
				const CHsString		str		= CHsConv::SjisToUtf8(sjis.data(), static_cast<int>(sjis.size()));
				if (!str.IsEmpty())
				{
					rec.aText.push_back(TextText(a, b, nAlign, font.first, font.second, str.GetData()));
				}
			}
			// 同じ番号で作り直されたら、前の種類を忘れる
			if (line.rfind("PEN #", 0) == 0 || line.rfind("EXTPEN #", 0) == 0)
			{
				fonts.erase(n);
			}
			else if (line.rfind("FONT #", 0) == 0)
			{
				pens.erase(n);
			}
		}
		return rec;
	}

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	EMF の列挙中の状態
	//-----------------------------------------------------------------------------------------------------------------
	struct EnumState
	{
		Record	rec;											// 記録
		std::map<unsigned long, Pen>					pens;	// 番号ごとのペン
		std::map<unsigned long, std::pair<long, long>>	fonts;	// 番号ごとのフォント(高さと角度)
		Pen						pen;							// 選択中のペン
		std::pair<long, long>	font;							// 選択中のフォント
		unsigned				nAlign	= 0;					// 文字の揃え
		long					x = 0, y = 0;					// 現在位置
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	EnumProc
	// [機能]	EMF のレコードを1件ずつ受けて、線分と文字を記録する
	// [引数]	r		: レコード
	//			param	: EnumState へのポインター
	// [戻値]	1(列挙を続ける)
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int CALLBACK EnumProc(HDC, HANDLETABLE*, const ENHMETARECORD* r, int, LPARAM param)
	{
		EnumState&	s	= *reinterpret_cast<EnumState*>(param);
		const long*	d	= reinterpret_cast<const long*>(r->dParm);
		// レコードの種類ごとの処理-----------------------------------------------------------------
		switch (r->iType)
		{
		case EMR_MOVETOEX:
			s.x = d[0];
			s.y = d[1];
			break;
		case EMR_LINETO:
			s.rec.aLine.push_back(LineText(s.x, s.y, d[0], d[1], s.pen));
			s.x = d[0];
			s.y = d[1];
			break;
		// ペンとフォントの作成
		case EMR_CREATEPEN:
		{
			const auto*	p	= reinterpret_cast<const EMRCREATEPEN*>(r);
			s.pens[p->ihPen] = { p->lopn.lopnWidth.x, p->lopn.lopnColor, 0 };
			s.fonts.erase(p->ihPen);
			break;
		}
		case EMR_EXTCREATEPEN:
		{
			const auto*	p	= reinterpret_cast<const EMREXTCREATEPEN*>(r);
			s.pens[p->ihPen] = { static_cast<long>(p->elp.elpWidth), p->elp.elpColor,
				p->elp.elpPenStyle & (PS_ENDCAP_MASK | PS_JOIN_MASK) };
			s.fonts.erase(p->ihPen);
			break;
		}
		case EMR_EXTCREATEFONTINDIRECTW:
		{
			const auto*	p	= reinterpret_cast<const EMREXTCREATEFONTINDIRECTW*>(r);
			s.fonts[p->ihFont] = { p->elfw.elfLogFont.lfHeight, p->elfw.elfLogFont.lfEscapement };
			s.pens.erase(p->ihFont);
			break;
		}
		// 選択と揃え
		case EMR_SELECTOBJECT:
			if (s.pens.count(r->dParm[0]))
			{
				s.pen = s.pens[r->dParm[0]];
			}
			if (s.fonts.count(r->dParm[0]))
			{
				s.font = s.fonts[r->dParm[0]];
			}
			break;
		case EMR_SETTEXTALIGN:
			s.nAlign = r->dParm[0];
			break;
		// 文字の出力
		case EMR_EXTTEXTOUTW:
		{
			const auto*	p	= reinterpret_cast<const EMREXTTEXTOUTW*>(r);
			if (p->emrtext.nChars > 0)
			{
				const wxString	str(reinterpret_cast<const wchar_t*>(reinterpret_cast<const char*>(r) + p->emrtext.offString),
					p->emrtext.nChars);
				const wxScopedCharBuffer	utf8	= str.utf8_str();
				s.rec.aText.push_back(TextText(p->emrtext.ptlReference.x, p->emrtext.ptlReference.y, s.nAlign,
					s.font.first, s.font.second, utf8.data()));
			}
			break;
		}
		default:
			break;
		}
		return 1;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ReadEmf
	// [機能]	EMF を列挙して、描画の記録を取り出す
	// [引数]	ab		: EMF のバイト列
	//			pHeader	: ヘッダーを受け取る先。nullptr なら受け取らない
	// [戻値]	線分と文字の記録。EMF を開けなければ空
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	Record ReadEmf(const CHsByteArray& ab, ENHMETAHEADER* pHeader = nullptr)
	{
		// EMF を開く-------------------------------------------------------------------------------
		EnumState	state;
		const HENHMETAFILE	h	= ::SetEnhMetaFileBits(static_cast<UINT>(ab.GetSize()), ab.GetData());
		HS_CHECK(h != nullptr);
		if (!h)
		{
			return state.rec;
		}
		if (pHeader)
		{
			::GetEnhMetaFileHeader(h, sizeof(*pHeader), pHeader);
		}
		// 列挙して後始末---------------------------------------------------------------------------
		const RECT	rc	= { 0, 0, 10000, 10000 };
		const HDC	hDC	= ::GetDC(nullptr);
		::EnumEnhMetaFile(nullptr, h, EnumProc, &state, &rc);
		::ReleaseDC(nullptr, hDC);
		::DeleteEnhMetaFile(h);
		return state.rec;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SaveEmfPng
	// [機能]	EMF を指定の大きさの画像にして書き出す
	// [引数]	ab		: EMF のバイト列
	//			nWidth	: 画像の幅 [pixel]
	//			nHeight	: 画像の高さ [pixel]
	//			path	: 出力する PNG ファイル
	// [戻値]	true:成功、false:失敗
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool SaveEmfPng(const CHsByteArray& ab, int nWidth, int nHeight, const fs::path& path)
	{
		const HENHMETAFILE	h	= ::SetEnhMetaFileBits(static_cast<UINT>(ab.GetSize()), ab.GetData());
		if (!h)
		{
			return false;
		}
		wxBitmap	bitmap(nWidth, nHeight, 24);
		{
			wxMemoryDC	dc(bitmap);
			dc.SetBackground(*wxWHITE_BRUSH);
			dc.Clear();
			const RECT	rc	= { 0, 0, nWidth, nHeight };
			::PlayEnhMetaFile(static_cast<HDC>(dc.GetHandle()), h, &rc);
		}
		::DeleteEnhMetaFile(h);
		return bitmap.ConvertToImage().SaveFile(wxString::FromUTF8(Utf8(path).c_str()), wxBITMAP_TYPE_PNG);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Compare
	// [機能]	描画の記録を正解と比べて、結果を表示する
	// [引数]	pszCase		: ケース名
	//			pszKind		: 比べる種類("line" か "text")
	//			expected	: 正解
	//			actual		: 今の描画
	// [戻値]	なし
	// [備考]	違いは最初の5件だけを表示する
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Compare(const char* pszCase, const char* pszKind, const std::vector<std::string>& expected,
		const std::vector<std::string>& actual)
	{
		size_t	nDiff	= 0;
		for (size_t i = 0; i < std::max(expected.size(), actual.size()); ++i)
		{
			const std::string	e	= i < expected.size() ? expected[i] : "(none)";
			const std::string	a	= i < actual.size() ? actual[i] : "(none)";
			if (e != a && ++nDiff <= 5)
			{
				std::printf("  %s %s[%zu]\n    old %s\n    new %s\n", pszCase, pszKind, i, e.c_str(), a.c_str());
			}
		}
		std::printf("%s: %s %zu/%zu, differences %zu\n", pszCase, pszKind, actual.size(), expected.size(), nDiff);
		HS_CHECK(nDiff == 0);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	CScreenPainterクラスの宣言、画面と同じ描画を EMF に記録する
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CScreenPainter : public IHsPicturePainter
	{
	public:
		// 描画の対象を指定する
		CScreenPainter(const CHsExtGraph& graph, const CHsDataMF& data, const CHsExtGraphContext& context, wxSize size)
			: m_graph(graph), m_data(data), m_context(context), m_size(size) {}
		// 画面の描画をする
		void Paint(wxDC& dc) override
		{
			RenderExtGraph(dc, wxRect(m_size), m_graph, &m_data, m_context, EHsExtBackground::Screen);
		}

	private:
		const CHsExtGraph&			m_graph;
		const CHsDataMF&			m_data;
		const CHsExtGraphContext&	m_context;
		wxSize						m_size;
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MessageFace
	// [機能]	メッセージフォントの名前を返す
	// [引数]	なし
	// [戻値]	フォント名(UTF-8)
	// [備考]	正解を作る道具と同じく、.grp にフォントがないときはこのフォントにする
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string MessageFace()
	{
		NONCLIENTMETRICSW	ncm	= {};
		ncm.cbSize = sizeof(ncm);
		::SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0);
		const wxString	face(ncm.lfMessageFont.lfFaceName);
		return std::string(face.utf8_str().data());
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Golden
	// [機能]	旧版の描画との照合か、正解と同じ条件の画像の書き出しをする
	// [引数]	dirOld		: サンプルデータのフォルダー
	//			dirGolden	: 正解のフォルダー
	//			dirTemp		: 一時ファイルを作るフォルダー
	//			dirPng		: 画像の出力先。空なら照合する
	// [戻値]	true:実行した、false:サンプルか正解がない
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool Golden(const fs::path& dirOld, const fs::path& dirGolden, const fs::path& dirTemp, const fs::path& dirPng)
	{
		// 必要なファイルの確認---------------------------------------------------------------------
		if (!fs::exists(dirOld / "DATA/M1015.tmd") || !fs::exists(dirOld / "DATA/4WD.tmd")
			|| (dirPng.empty() && !fs::exists(dirGolden / "4WD.txt")))
		{
			return false;
		}
		// 読み取り線番号を付けた .grp を作る-------------------------------------------------------
		{
			std::ofstream	out(dirTemp / "4WD_mode1.grp", std::ios::binary);
			out << Mode1Grp(ReadAll(dirOld / "DATA/4WD.grp"));
		}
		std::map<std::string, std::unique_ptr<CHsDataMF>>	data;
		// ケースごとの処理。TMDは1回だけ読む-------------------------------------------------------
		for (const Case& c : CASES)
		{
			std::unique_ptr<CHsDataMF>&	pData	= data[c.pszTmd];
			if (!pData)
			{
				pData = std::make_unique<CHsDataMF>();
				HS_CHECK(pData->Load(Utf8(dirOld / "DATA" / c.pszTmd).c_str()) == EHsLoadResult::Ok);
			}
			// .grp の読み込みと条件の設定----------------------------------------------------------
			const fs::path	grp	= std::strcmp(c.pszGrp, "4WD_mode1.grp") == 0 ? dirTemp / c.pszGrp : dirOld / c.pszGrp;
			CHsExtGraph		graph(MessageFace().c_str());
			CHsExtGraphContext	context;
			context.nViewMode = c.nMode;
			HS_CHECK(graph.LoadFile(Utf8(grp).c_str(), c.nMode, context.nTimeMode));
			CHsReadLine	line;
			for (const int64_t n : c.anReadLine)
			{
				line.Add(n);
			}
			context.nViewStart	= c.nStart;
			context.pReadLine	= &line;

			// 画像の書き出し-----------------------------------------------------------------------
			if (!dirPng.empty())
			{
				wxBitmap	bitmap(c.nWidth, c.nHeight, 24);
				{
					wxMemoryDC	dc(bitmap);
					RenderExtGraph(dc, wxRect(0, 0, c.nWidth, c.nHeight), graph, pData.get(), context, EHsExtBackground::Screen);
				}
				HS_CHECK(bitmap.ConvertToImage().SaveFile(wxString::FromUTF8(Utf8(dirPng / (std::string(c.pszName) + ".png")).c_str()),
					wxBITMAP_TYPE_PNG));
				// 図としてのコピー(詳細グラフと通常グラフ)-----------------------------------------
				CHsGraphPicture	picture;
				HS_CHECK(CreateExtGraphPicture(graph, pData.get(), context, picture));
				HS_CHECK(SaveEmfPng(picture.abEmf, 1754, 1240, dirPng / (std::string(c.pszName) + ".copy.png")));
				CHsLineChartCfgArray	cfg;
				cfg.AssignChannels(*pData);
				SRenderOption	option;
				option.nFontSize = 200;
				HS_CHECK(CreateGraphPicture(*pData, cfg, 0, pData->GetSteps() - 1, option, picture));
				HS_CHECK(SaveEmfPng(picture.abEmf, 2953, 2079, dirPng / (std::string(c.pszName) + ".graph.png")));
				continue;
			}

			// .grp の書き直し----------------------------------------------------------------------
			const fs::path	saved	= dirTemp / (std::string(c.pszName) + ".saved.grp");
			HS_CHECK(graph.SaveFile(Utf8(saved).c_str(), context.nTimeMode, true));
			const bool	bSame	= ReadAll(saved) == ReadAll(dirGolden / (std::string(c.pszName) + ".saved.grp"));
			std::printf("%s: saved.grp %s\n", c.pszName, bSame ? "same" : "DIFFERENT");
			HS_CHECK(bSame);

			// 画面の描画---------------------------------------------------------------------------
			CHsGraphPicture	picture;
			CScreenPainter	painter(graph, *pData, context, wxSize(c.nWidth, c.nHeight));
			const wxSize	frame((c.nWidth * 2540 + 48) / 96, (c.nHeight * 2540 + 48) / 96);
			HS_CHECK(HsPlatformCreatePicture(frame, 96, painter, picture));
			const Record	screen		= ReadEmf(picture.abEmf);
			const Record	screenOld	= ReadGolden(dirGolden / (std::string(c.pszName) + ".txt"));
			Compare(c.pszName, "line", screenOld.aLine, screen.aLine);
			Compare(c.pszName, "text", screenOld.aText, screen.aText);

			// 図としてのコピー。正解を作る道具は設定を複写してから記録するため、全体の起点が 0 になっている
			CHsExtGraphContext	contextCopy	= context;
			contextCopy.nViewStart = 0;
			HS_CHECK(CreateExtGraphPicture(graph, pData.get(), contextCopy, picture));
			ENHMETAHEADER	header	= {};
			const Record	copy	= ReadEmf(picture.abEmf, &header);
			const Record	copyOld	= ReadGolden(dirGolden / (std::string(c.pszName) + ".copy.txt"));
			const std::string	name	= std::string(c.pszName) + ".copy";
			Compare(name.c_str(), "line", copyOld.aLine, copy.aLine);
			Compare(name.c_str(), "text", copyOld.aText, copy.aText);
			HS_CHECK(header.rclFrame.right == 29700 && header.rclFrame.bottom == 20998);
			HS_CHECK(header.szlDevice.cx == 1753 && header.szlDevice.cy == 1234);
			HS_CHECK(header.szlMillimeters.cx == 297 && header.szlMillimeters.cy == 209);
		}
		return true;
	}
#endif


	// 設定=========================================================================================
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	CCountCanvasクラスの宣言、描画の命令を数える
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CCountCanvas : public IHsExtGraphCanvas
	{
	public:
		void SetPen(EHsExtPen, int, uint32_t) override {}
		void Line(int, int, int, int) override			{ ++nLines;	}
		void SetClip(const SHsExtRect&) override		{ ++nClips;	}
		void ResetClip() override						{ --nClips;	}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CCountCanvas::SetFont
		// [機能]	フォントの大きさを返す。実際のフォントは使わない
		// [引数]	nCellHeight	: セルの高さ
		//			nHeight		: 高さを受け取る
		//			nMaxWidth	: 最大の幅を受け取る
		// [戻値]	なし
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void SetFont(const CHsGraphFont&, int nCellHeight, int, int& nHeight, int& nMaxWidth) override
		{
			nHeight		= std::abs(nCellHeight);
			nMaxWidth	= nHeight;
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CCountCanvas::GetTextSize
		// [機能]	文字列の大きさを返す。1byteの幅を6、高さを12とする
		// [引数]	psz		: 文字列
		//			nWidth	: 幅を受け取る
		//			nHeight	: 高さを受け取る
		// [戻値]	なし
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void GetTextSize(const char* psz, int& nWidth, int& nHeight) override
		{
			nWidth	= static_cast<int>(std::strlen(psz)) * 6;
			nHeight	= 12;
		}
		void Text(int, int, const char*, EHsExtAlignX, bool, uint32_t, const SHsExtRect&) override	{ ++nTexts;	}

		int64_t	nLines	= 0;	// 線の数
		int64_t	nTexts	= 0;	// 文字の数
		int		nClips	= 0;	// クリップの設定と解除の差
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Count
	// [機能]	詳細グラフを描画して、命令の数を数える
	// [引数]	graph	: 詳細グラフの設定
	//			pData	: データ。nullptr はデータなし
	//			context	: 表示の条件
	// [戻値]	数えた結果
	// [備考]	5秒以内に終わることと、クリップの設定と解除が対になることも確かめる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	CCountCanvas Count(const CHsExtGraph& graph, const CHsDataMF* pData, const CHsExtGraphContext& context = {})
	{
		CCountCanvas	canvas;
		wxStopWatch		watch;
		graph.Draw(canvas, 1188, 840, pData, context);
		HS_CHECK(watch.Time() < 5000);
		HS_CHECK(canvas.nClips == 0);
		return canvas;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	OneLayer
	// [機能]	層1つ、系列1つの設定を作る
	// [引数]	なし
	// [戻値]	詳細グラフの設定
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	CHsExtGraph OneLayer()
	{
		CHsExtGraph	graph;
		graph.m_aLayer.SetSize(1);
		CHsExtGraphSeries	series;
		series.strTag	= "A";
		series.nLayer	= 0;
		graph.m_aSeries.Add(series);
		graph.m_aLayer[0].dTop		= 10;
		graph.m_aLayer[0].dHeight	= 60;
		graph.m_axisX.dTo			= 1000.0;
		graph.m_axisX.dInc			= 100.0;
		graph.m_aLayer[0].axisY.dTo	= 1000.0;
		graph.m_aLayer[0].axisY.dInc	= 100.0;
		return graph;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestSettings
	// [機能]	詳細グラフの初期値、読み込み、内蔵の設定、文字コードを確かめる
	// [引数]	dir	: 一時ファイルを作るフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestSettings(const fs::path& dir)
	{
		// 初期値-----------------------------------------------------------------------------------
		int			nTime	= HS_TIME_MODE_PERCENT;
		CHsExtGraph	graph;
		HS_CHECK(graph.m_nWidth == 3508 && graph.m_nHeight == 2480 && graph.m_aLayer.GetSize() == 3);
		HS_CHECK(graph.BottomLayer() == 0);

		// 層がない指定は何も変えない---------------------------------------------------------------
		for (const char* psz : { "", "[Graph]\r\nNumber of Layer=0\r\nWidth=10\r\n", "[Graph]\r\nNumber of Layer=-5\r\n" })
		{
			HS_CHECK(!graph.LoadMemory(psz, static_cast<int64_t>(std::strlen(psz)), 0, nTime));
			HS_CHECK(graph.m_aLayer.GetSize() == 3 && graph.m_nWidth == 3508);
		}
		// 極端な数は上限まで-----------------------------------------------------------------------
		const std::string	strHuge	= "[Graph]\r\nNumber of Layer=2000000000\r\n[Graph Data]\r\nChannel Num=2000000000\r\nCH1=A\t0\r\n";
		HS_CHECK(graph.LoadMemory(strHuge.data(), static_cast<int64_t>(strHuge.size()), 0, nTime));
		HS_CHECK(graph.m_aLayer.GetSize() == HS_EXT_MAX_LAYERS && graph.m_aSeries.GetSize() == 1);
		HS_CHECK(graph.m_aSeries[0].nLineWidth == 0 && graph.m_aSeries[0].dSlope == 1.0);

		// 内蔵の設定-------------------------------------------------------------------------------
		HS_CHECK(graph.LoadBuiltin(HS_EXT_VIEW_NORMAL, nTime));
		HS_CHECK(graph.m_aLayer.GetSize() == 4 && graph.m_aSeries.GetSize() == 5);
		HS_CHECK(graph.LoadBuiltin(HS_EXT_VIEW_READLINE, nTime));
		HS_CHECK(graph.m_aLayer.GetSize() == 6 && graph.m_aSeries.GetSize() == 6);
		CHsExtGraph	other;
		HS_CHECK(other.LoadDefault(Utf8(dir / "none.grp").c_str(), nullptr, HS_EXT_VIEW_NORMAL, nTime));
		HS_CHECK(other.m_aLayer.GetSize() == 4);

		// UTF-8 の読込みと、Shift_JIS での書込み---------------------------------------------------
		const std::string	strUtf8	= "\xEF\xBB\xBF[Graph]\r\nNumber of Layer=1\r\n[Layer1]\r\nLabel Text=\xE8\xBB\x8A\xE9\x80\x9F;x\r\n";
		HS_CHECK(graph.LoadMemory(strUtf8.data(), static_cast<int64_t>(strUtf8.size()), 0, nTime));
		HS_CHECK(graph.m_aLayer[0].axisY.strLabel == "\xE8\xBB\x8A\xE9\x80\x9F");
		const std::string	path	= Utf8(dir / "out.grp");
		HS_CHECK(graph.SaveFile(path.c_str(), 4, true));
		HS_CHECK(ReadAll(dir / "out.grp").find("Label Text=\x8E\xD4\x91\xAC\r\n") != std::string::npos);
		nTime = 0;
		HS_CHECK(other.LoadFile(path.c_str(), 0, nTime) && nTime == 4);
		HS_CHECK(other.m_aLayer[0].axisY.strLabel == graph.m_aLayer[0].axisY.strLabel);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestBroken
	// [機能]	壊れた指定や極端な値でも、停止も異常終了もしないことを確かめる
	// [引数]	dir	: 一時ファイルを作るフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestBroken(const fs::path& dir)
	{
		// データと基準の描画-----------------------------------------------------------------------
		constexpr int64_t		N	= 100000;
		std::vector<uint16_t>	raw(N);
		for (int64_t i = 0; i < N; ++i)
		{
			raw[static_cast<size_t>(i)] = static_cast<uint16_t>(i % 1000);
		}
		CHsDataMF	mf;
		HS_CHECK(HsTestLoadU16(mf, dir, { HsTestInfo("A") }, raw));
		CHsExtGraphContext	context;
		context.nTimeMode = HS_TIME_MODE_DATANUM;

		const CHsExtGraph	base	= OneLayer();
		const CCountCanvas	normal	= Count(base, &mf, context);
		HS_CHECK(normal.nLines > 100 && normal.nTexts > 10);

		// 極端な値の一覧---------------------------------------------------------------------------
		constexpr double	INF	= std::numeric_limits<double>::infinity();
		constexpr double	NaN	= std::numeric_limits<double>::quiet_NaN();
		const double		VALUES[]	= { 0.0, 1.0e-300, -1.0e-300, 1.0e-9, 5.0, -5.0, 1.0e20, 1.0e300, -1.0e300, INF, -INF, NaN };
		// 軸の指定の組合せ。どれも停止も異常終了もしない-------------------------------------------
		for (int nAxis = 0; nAxis < 2; ++nAxis)
		{
			for (const double dFrom : VALUES)
			{
				for (const double dTo : VALUES)
				{
					for (const double dInc : VALUES)
					{
						CHsExtGraph			graph	= base;
						CHsExtGraphAxis&	axis	= nAxis ? graph.m_aLayer[0].axisY : graph.m_axisX;
						axis.dFrom	= dFrom;
						axis.dTo	= dTo;
						axis.dInc	= dInc;
						CCountCanvas	canvas;
						graph.Draw(canvas, 300, 200, nullptr, context);
						HS_CHECK(canvas.nLines <= 400000);
					}
				}
			}
		}
		// 時間の表示方法と、目盛と系列の値---------------------------------------------------------
		for (const int nTimeMode : { HS_TIME_MODE_PERCENT, HS_TIME_MODE_DATANUM, HS_TIME_MODE_DEFAULT, int(HS_TMD_TIME_MIN), 99 })
		{
			for (const double d : VALUES)
			{
				CHsExtGraph	graph	= base;
				graph.m_axisX.dFrom				= d;
				graph.m_axisX.bUseFirstTick		= true;
				graph.m_axisX.dFirstTick		= d;
				graph.m_aLayer[0].axisY.dTo		= d;
				graph.m_aSeries[0].dSlope		= d;
				graph.m_aSeries[0].dOffset		= -d;
				CHsExtGraphContext	c	= context;
				c.nTimeMode = nTimeMode;
				Count(graph, &mf, c);
			}
		}
		// 補助目盛の数と小数の桁数-----------------------------------------------------------------
		for (const int nMinor : { -1000000000, -2, -1, 0, 1000000000, std::numeric_limits<int>::max() })
		{
			CHsExtGraph	graph	= base;
			graph.m_axisX.nMinorTicks			= nMinor;
			graph.m_aLayer[0].axisY.nMinorTicks	= nMinor;
			graph.m_aLayer[0].axisY.nDecPlace	= nMinor;
			Count(graph, &mf, context);
		}
		// From=To かつ刻み0は、目盛を描かない------------------------------------------------------
		{
			CHsExtGraph	graph	= base;
			graph.m_axisX.dTo = graph.m_axisX.dInc = 0.0;
			graph.m_aLayer[0].axisY.dTo = graph.m_aLayer[0].axisY.dInc = 0.0;
			const CCountCanvas	canvas	= Count(graph, nullptr, context);
			HS_CHECK(canvas.nLines == 2 && canvas.nTexts == 2);		// 軸線と軸ラベル
		}
		// 幅のない層は描かない。高さのない層、下端がすべて0以下の層--------------------------------
		for (const double d : { 0.0, -10.0, 1.0e300 })
		{
			CHsExtGraph	graph	= base;
			graph.m_aLayer[0].dWidth = d;
			const CCountCanvas	canvas	= Count(graph, &mf, context);
			HS_CHECK(d != 0.0 || canvas.nLines == 1);				// 凡例の線だけ
			graph = base;
			graph.m_aLayer[0].dHeight = d;
			Count(graph, &mf, context);
		}
		{
			// 上端が負の層と、層なし
			CHsExtGraph	graph	= base;
			graph.m_aLayer[0].dTop		= -50;
			graph.m_aLayer[0].dHeight	= 10;
			HS_CHECK(graph.BottomLayer() == 0);
			Count(graph, &mf, context);
			graph.m_aLayer.RemoveAll();
			HS_CHECK(graph.BottomLayer() == -1);
			HS_CHECK(Count(graph, &mf, context).nLines == 0);
		}
		// 範囲外の層、読み取り線、タグ-------------------------------------------------------------
		for (const int n : { -100, -1, 5, 1000000 })
		{
			CHsExtGraph	graph	= base;
			graph.m_aSeries[0].nLayer		= n;
			Count(graph, &mf, context);
			graph = base;
			graph.m_aSeries[0].nReadLine	= n;
			graph.m_aSeries[0].nStartAdd	= n;
			CHsReadLine			line;
			line.Add(10);
			CHsExtGraphContext	c	= context;
			c.nViewMode	= HS_EXT_VIEW_READLINE;
			c.pReadLine	= &line;
			HS_CHECK(graph.SeriesStart(mf, c, 0) == std::numeric_limits<int>::max());
			Count(graph, &mf, c);
			c.pReadLine = nullptr;
			Count(graph, &mf, c);
			c.nViewMode		= HS_EXT_VIEW_NORMAL;
			c.nViewStart	= n;
			Count(graph, &mf, c);
		}
		{
			// ないタグの系列は、系列なしと同じ線の数
			CHsExtGraph	graph	= base;
			graph.m_aSeries[0].strTag = "none";
			const CCountCanvas	canvas	= Count(graph, &mf, context);
			graph.m_aSeries.RemoveAll();
			HS_CHECK(canvas.nLines == Count(graph, &mf, context).nLines);
		}
		// データなし-------------------------------------------------------------------------------
		{
			const CHsDataMF	empty;
			const CCountCanvas	canvas	= Count(base, &empty, context);
			HS_CHECK(canvas.nLines < normal.nLines);
			CHsDataMF	none;
			HsTestLoadU16(none, dir, { HsTestInfo("A") }, std::vector<uint16_t>());
			Count(base, &none, context);
		}
		// wxDC への描画と図の作成------------------------------------------------------------------
		{
			CHsExtGraph	graph	= base;
			graph.m_aSeries[0].dSlope = 0.0;
			wxBitmap	bitmap(200, 100, 24);
			wxMemoryDC	dc(bitmap);
			RenderExtGraph(dc, wxRect(0, 0, 200, 100), graph, &mf, context, EHsExtBackground::Screen);
			RenderExtGraph(dc, wxRect(0, 0, 0, 0), graph, &mf, context, EHsExtBackground::Screen);
			RenderExtGraph(dc, wxRect(0, 0, 1, 1), graph, &mf, context, EHsExtBackground::None);
			graph.m_nResX = 0;
			RenderExtGraph(dc, wxRect(0, 0, 200, 100), graph, &mf, context, EHsExtBackground::Screen);
			CHsGraphPicture	picture;
			HS_CHECK(!CreateExtGraphPicture(graph, &mf, context, picture));
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TestGraphPicture
	// [機能]	通常グラフと詳細グラフの図の寸法を確かめる
	// [引数]	dir	: 一時ファイルを作るフォルダー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TestGraphPicture(const fs::path& dir)
	{
		// 通常グラフの図---------------------------------------------------------------------------
		CHsDataMF	mf;
		HS_CHECK(HsTestLoadU16(mf, dir, { HsTestInfo("A") }, std::vector<uint16_t>(1000, 500)));
		CHsLineChartCfgArray	cfg;
		cfg.AssignChannels(mf);
		SRenderOption	option;
		option.nFontSize = 200;
		CHsGraphPicture	picture;
		HS_CHECK(CreateGraphPicture(mf, cfg, 0, 999, option, picture));
#ifdef _WIN32
		ENHMETAHEADER	header	= {};
		const Record	rec		= ReadEmf(picture.abEmf, &header);
		HS_CHECK(header.rclFrame.right == 25002 && header.rclFrame.bottom == 17602);
		HS_CHECK(header.szlDevice.cx == 2952 && header.szlDevice.cy == 2078);
		HS_CHECK(header.szlMillimeters.cx == 250 && header.szlMillimeters.cy == 176);
		HS_CHECK(!rec.aText.empty());		// 下部の番号と時刻
#else
		HS_CHECK(!picture.abSvg.IsEmpty() && picture.bitmap.GetSize() == wxSize(2953, 2079));
#endif

		// 詳細グラフの図
		CHsExtGraph		graph	= OneLayer();
		HS_CHECK(CreateExtGraphPicture(graph, &mf, CHsExtGraphContext(), picture));
#ifdef _WIN32
		ReadEmf(picture.abEmf, &header);
		HS_CHECK(header.rclFrame.right == 29700 && header.rclFrame.bottom == 20998);
		HS_CHECK(header.szlDevice.cx == 1753 && header.szlDevice.cy == 1234);
		HS_CHECK(header.szlMillimeters.cx == 297 && header.szlMillimeters.cy == 209);
#else
		HS_CHECK(!picture.abSvg.IsEmpty() && picture.bitmap.GetSize() == wxSize(1754, 1240));
#endif
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	main
// [機能]	引数に応じて、設定の試験か、正解との照合を実行する
// [引数]	argc	: 引数の数
//			argv	: なし:設定と壊れた指定の試験、golden:照合、--png <フォルダー>:画像の書き出し
// [戻値]	0:成功、1:失敗か初期化の失敗、77:正解かサンプルがない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int main(int argc, char** argv)
{
	// 初期化---------------------------------------------------------------------------------------
	wxInitializer	wx(argc, argv);
	if (!wx.IsOk())
	{
		return 1;
	}
	wxImage::AddHandler(new wxPNGHandler);
	const fs::path	dir	= fs::temp_directory_path() / HsTestTempName(u8"hs_extgraph_");
	fs::create_directories(dir);

	// 引数ごとの実行-------------------------------------------------------------------------------
	int	nSkip	= 0;
	if (argc > 1)
	{
#ifdef _WIN32
		const bool		bPng	= argc > 2 && std::strcmp(argv[1], "--png") == 0;
		const fs::path	dirPng	= bPng ? fs::path(argv[2]) : fs::path();
		if (!Golden(HS_SAMPLE_DIR, fs::path(reinterpret_cast<const char8_t*>(HS_GOLDEN_GRAPH_DIR)), dir, dirPng))
		{
			std::printf("golden_graph or sample data not found\n");
			nSkip = 77;
		}
#else
		std::printf("golden is for Windows\n");
		nSkip = 77;
#endif
	}
	else
	{
		TestSettings(dir);
		TestBroken(dir);
		TestGraphPicture(dir);
	}
	// 後始末と結果の表示---------------------------------------------------------------------------
	std::error_code	ec;
	fs::remove_all(dir, ec);
	std::printf("%d/%d tests passed\n", g_nHsTestCount - g_nHsTestFail, g_nHsTestCount);
	return g_nHsTestFail ? 1 : nSkip;
}
