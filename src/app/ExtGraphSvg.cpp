//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	ExtGraphSvg.cpp
//	目的		:	詳細グラフの SVG の作成。文字の大きさは、画面と同じフォントで測る
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "ExtGraphSvg.h"

#include <algorithm>
#include <cstring>
#include <memory>

#include <wx/bitmap.h>
#include <wx/dcmemory.h>

#include "platform/HsPlatformGraph.h"

namespace
{
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Escape
	// [機能]	XML に書けない文字を置き換える
	// [引数]	psz	: 文字列(UTF-8)
	// [戻値]	置き換えた文字列
	// [備考]	制御文字は除く
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	CHsString Escape(const char* psz)
	{
		CHsString	str;
		for (; *psz; ++psz)
		{
			switch (*psz)
			{
			case '&':	str += "&amp;";		break;
			case '<':	str += "&lt;";		break;
			case '>':	str += "&gt;";		break;
			case '"':	str += "&quot;";	break;
			case '\'':	str += "&apos;";	break;
			default:
				if (static_cast<unsigned char>(*psz) >= 0x20)
				{
					str += *psz;
				}
				break;
			}
		}
		return str;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	CSvgCanvasクラスの宣言、詳細グラフの描画の指示を SVG の本文にする
	//			座標の 1 は 0.01mm。同じペンで続けて引く線は1つの <path> にする
	// [備考]	最後に GetBody を呼ぶ
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CSvgCanvas : public IHsExtGraphCanvas
	{
	public:
		// dc は、文字の大きさを測るのに使う
		explicit CSvgCanvas(wxDC& dc) : m_dc(dc) {}

		// まとめた本文
		const CHsString& GetBody()
		{
			Flush();
			return m_strBody;
		}

		// 線の種類、太さ、色の指定。変わるときは、それまでの線を書く
		void SetPen(EHsExtPen eStyle, int nWidth, uint32_t dwColor) override
		{
			if (eStyle != m_ePen || nWidth != m_nWidth || dwColor != m_dwColor)
			{
				Flush();
				m_ePen		= eStyle;
				m_nWidth	= nWidth;
				m_dwColor	= dwColor;
			}
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CSvgCanvas::Line
		// [機能]	直線を加える。前の線の終点から始まるときは、続けて描く
		// [引数]	x1	: 始点の X
		//			y1	: 始点の Y
		//			x2	: 終点の X
		//			y2	: 終点の Y
		// [戻値]	なし
		// [備考]	点は、前の点からの差で書く
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void Line(int x1, int y1, int x2, int y2) override
		{
			if (m_strPath.IsEmpty() || x1 != m_x || y1 != m_y)
			{
				m_strPath.AppendFormat("M%d %dl%d %d", x1, y1, x2 - x1, y2 - y1);
			}
			else if (x2 != x1 || y2 != y1)
			{
				m_strPath.AppendFormat(" %d %d", x2 - x1, y2 - y1);
			}
			m_x	= x2;
			m_y	= y2;
		}

		// 枠で切り抜く。同じ枠の clipPath は1つだけ作る
		void SetClip(const SHsExtRect& rect) override
		{
			Flush();
			int64_t	n	= 0;
			while (n < m_aClip.GetSize() && !(m_aClip[n].nLeft == rect.nLeft && m_aClip[n].nTop == rect.nTop
				&& m_aClip[n].nRight == rect.nRight && m_aClip[n].nBottom == rect.nBottom))
			{
				++n;
			}
			if (n == m_aClip.GetSize())
			{
				m_aClip.Add(rect);
				m_strBody.AppendFormat("<clipPath id=\"clip%d\"><rect x=\"%d\" y=\"%d\" width=\"%d\" height=\"%d\"/></clipPath>\n",
					static_cast<int>(n + 1), rect.nLeft, rect.nTop, std::max(rect.nRight - rect.nLeft, 0),
					std::max(rect.nBottom - rect.nTop, 0));
			}
			m_strBody.AppendFormat("<g clip-path=\"url(#clip%d)\">\n", static_cast<int>(n + 1));
		}
		// 切抜きを終える
		void ResetClip() override
		{
			Flush();
			m_strBody += "</g>\n";
		}

		// 1本の線をまとめて、名前を付ける
		void BeginSeries(const char* pszName) override
		{
			Flush();
			m_strBody.AppendFormat("<g id=\"line%d\">\n<title>", ++m_nSeries);
			m_strBody += Escape(pszName);
			m_strBody += "</title>\n";
		}
		// 線のまとまりを終える
		void EndSeries() override
		{
			Flush();
			m_strBody += "</g>\n";
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CSvgCanvas::SetFont
		// [機能]	文字のフォントを指定し、文字の大きさを返す
		// [引数]	font		: フォントの指定
		//			nCellHeight	: 文字の高さ
		//			nEscapement	: 文字の向き
		//			nHeight		: 文字の高さの格納先
		//			nMaxWidth	: 文字の最大の幅の格納先
		// [戻値]	なし
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void SetFont(const CHsGraphFont& font, int nCellHeight, int nEscapement, int& nHeight, int& nMaxWidth) override
		{
			m_pFont = std::make_unique<CHsPlatformGraphFont>(font, nCellHeight, nEscapement);
			m_pFont->GetMetrics(m_dc, nHeight, nMaxWidth);
			m_pFont->GetBaseline(m_dc, m_nEm, m_nAscent);
			m_nHeight		= nHeight;
			m_nEscapement	= nEscapement;
			// 文字の属性を作る---------------------------------------------------------------------
			const CHsString	strFace	= HsPlatformFontFace(wxString::FromUTF8(font.strFace.GetData())).utf8_str().data();
			m_strFont = "font-family=\"";
			if (!strFace.IsEmpty())
			{
				m_strFont += "&apos;";
				m_strFont += Escape(strFace);
				m_strFont += "&apos;, ";
			}
			m_strFont.AppendFormat("sans-serif\" font-size=\"%d\"", m_nEm);
			if (font.nWeight > 0 && font.nWeight != 400)
			{
				m_strFont.AppendFormat(" font-weight=\"%d\"", std::min(font.nWeight, 1000));
			}
			if (font.byItalic)
			{
				m_strFont += " font-style=\"italic\"";
			}
			if (font.byUnderline || font.byStrikeOut)
			{
				m_strFont.AppendFormat(" text-decoration=\"%s%s\"", font.byUnderline ? "underline " : "",
					font.byStrikeOut ? "line-through" : "");
			}
		}

		// 指定中のフォントでの、文字列の大きさを返す
		void GetTextSize(const char* pszUtf8, int& nWidth, int& nHeight) override
		{
			const wxSize	size	= m_pFont ? m_pFont->GetExtent(m_dc, wxString::FromUTF8(pszUtf8)) : wxSize(0, 0);
			nWidth	= size.x;
			nHeight	= size.y;
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CSvgCanvas::Text
		// [機能]	文字列を <text> にする。フォントの指定がなければ何もしない
		// [引数]	x		: 基準の位置の X
		//			y		: 基準の位置の Y
		//			pszUtf8	: 文字列(UTF-8)
		//			eAlign	: 基準の位置に対する横の寄せ
		//			bBottom	: 縦の寄せ。true:基準の位置を下端にする
		//			dwColor	: 色
		// [戻値]	なし
		// [備考]	描画の範囲の指定は使わない(用紙の外は SVG の枠で切れる)
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void Text(int x, int y, const char* pszUtf8, EHsExtAlignX eAlign, bool bBottom, uint32_t dwColor,
			const SHsExtRect&) override
		{
			if (!m_pFont || !*pszUtf8)
			{
				return;
			}
			BeginText(x, y, bBottom ? m_nAscent - m_nHeight : m_nAscent, eAlign, dwColor);
			m_strBody += Escape(pszUtf8);
			m_strBody += "</text>\n";
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CSvgCanvas::TextExponent
		// [機能]	指数の付いた数値を、1つの <text> にする。指数は <tspan>
		// [引数]	x		: 基準の位置の X
		//			y		: 基準の位置の Y(上端)
		//			pszBase	: 本体
		//			pszExp	: 指数
		//			eAlign	: 横の寄せ
		//			nRaise	: 指数の上端を本体の上端より上げる量
		//			dwColor	: 色
		// [戻値]	true:描いた
		// [備考]	寄せは、SVG を開く側の文字の幅で行う
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		bool TextExponent(int x, int y, const char* pszBase, const char* pszExp, EHsExtAlignX eAlign, int nRaise,
			uint32_t dwColor) override
		{
			if (!m_pFont)
			{
				return true;
			}
			BeginText(x, y, m_nAscent, eAlign, dwColor);
			m_strBody += Escape(pszBase);
			// 指数の基準線は、本体の基準線から上へ (本体の ascent の 0.3 倍 + nRaise)
			m_strBody.AppendFormat("<tspan dy=\"%d\" font-size=\"%d\">", -(m_nAscent * 3 / 10 + nRaise), m_nEm * 7 / 10);
			m_strBody += Escape(pszExp);
			m_strBody += "</tspan></text>\n";
			return true;
		}

	private:
		// <text> の始まりを、内容の前まで書く
		void BeginText(int x, int y, int nDy, EHsExtAlignX eAlign, uint32_t dwColor)
		{
			Flush();
			// 基準の位置へ移して回し、基準線の位置に書く
			m_strBody.AppendFormat("<text transform=\"translate(%d %d)", x, y);
			if (m_nEscapement)
			{
				m_strBody.AppendFormat(" rotate(%g)", -m_nEscapement / 10.0);
			}
			m_strBody.AppendFormat("\" y=\"%d\"", nDy);
			if (eAlign != EHsExtAlignX::Left)
			{
				m_strBody += eAlign == EHsExtAlignX::Center ? " text-anchor=\"middle\"" : " text-anchor=\"end\"";
			}
			m_strBody.AppendFormat(" fill=\"#%06x\" ", dwColor & 0xFFFFFF);
			m_strBody += m_strFont;
			m_strBody += " xml:space=\"preserve\">";
		}

		// ためた線を <path> にして書く
		void Flush()
		{
			if (m_strPath.IsEmpty())
			{
				return;
			}
			// 曲線と軸は端を四角、凡例の線は平ら(画面と同じ)
			m_strBody.AppendFormat("<path fill=\"none\" stroke=\"#%06x\" stroke-width=\"%d\" stroke-linecap=\"%s\""
				" stroke-linejoin=\"round\" d=\"", m_dwColor & 0xFFFFFF, std::max(m_nWidth, 1),
				m_ePen == EHsExtPen::Legend ? "butt" : "square");
			m_strBody += m_strPath;
			m_strBody += "\"/>\n";
			m_strPath.Empty();
		}

		wxDC&									m_dc;					// 文字を測る先
		CHsString								m_strBody;				// SVG の本文
		CHsString								m_strPath;				// ためている線の d
		int										m_x	= 0, m_y = 0;		// 最後の点
		EHsExtPen								m_ePen		= EHsExtPen::Axis;
		int										m_nWidth	= 0;
		uint32_t								m_dwColor	= 0;
		int										m_nSeries	= 0;		// 線の番号
		CHsArray<SHsExtRect>					m_aClip;				// 作った clipPath の枠
		std::unique_ptr<CHsPlatformGraphFont>	m_pFont;				// 使用中のフォント
		CHsString								m_strFont;				// 文字の属性
		int										m_nHeight	= 0;		// 文字の高さ
		int										m_nEm		= 0;		// 文字の大きさ
		int										m_nAscent	= 0;		// 上端から基準線まで
		int										m_nEscapement	= 0;	// 文字の向き [0.1度]
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	CExtContentクラスの宣言、詳細グラフを1ページの図にする
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CExtContent : public IHsPageContent
	{
	public:
		CExtContent(const CHsExtGraph& graph, const CHsDataMF* pData, const CHsExtGraphContext& context)
			: m_graph(graph), m_pData(pData), m_context(context) {}

		// 詳細グラフを描く
		void Draw(IHsExtGraphCanvas& canvas, int nPageWidth, int nPageHeight) const override
		{
			m_graph.Draw(canvas, nPageWidth, nPageHeight, m_pData, m_context);
		}

	private:
		const CHsExtGraph&			m_graph;	// 詳細グラフの設定
		const CHsDataMF*			m_pData;	// 対象のデータ
		const CHsExtGraphContext&	m_context;	// 表示の状態
	};
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CreatePageSvg
// [機能]	1ページの図を SVG にする
// [引数]	content	: 図の中身
//			nWidth	: 用紙の幅(0.01mm)
//			nHeight	: 用紙の高さ(0.01mm)
//			abSvg	: 内容(UTF-8)の格納先
// [戻値]	true:成功
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CreatePageSvg(const IHsPageContent& content, int nWidth, int nHeight, CHsByteArray& abSvg)
{
	abSvg.RemoveAll();
	if (nWidth <= 0 || nHeight <= 0)
	{
		return false;
	}
	wxBitmap	bitmap(1, 1);
	wxMemoryDC	dc(bitmap);
	CSvgCanvas	canvas(dc);
	content.Draw(canvas, nWidth, nHeight);
	// 前後を付ける---------------------------------------------------------------------------------
	const CHsString&	strBody	= canvas.GetBody();
	CHsString			strHead;
	strHead.Format("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<svg xmlns=\"http://www.w3.org/2000/svg\""
		" version=\"1.1\" width=\"%d.%02dmm\" height=\"%d.%02dmm\" viewBox=\"0 0 %d %d\">\n",
		nWidth / 100, nWidth % 100, nHeight / 100, nHeight % 100, nWidth, nHeight);
	static const char	TAIL[]	= "</svg>\n";
	const int64_t		nTail	= static_cast<int64_t>(sizeof(TAIL)) - 1;
	if (!abSvg.SetSize(static_cast<int64_t>(strHead.GetLength()) + strBody.GetLength() + nTail))
	{
		return false;
	}
	uint8_t*	p	= abSvg.GetData();
	std::memcpy(p, strHead.GetData(), strHead.GetLength());
	std::memcpy(p + strHead.GetLength(), strBody.GetData(), strBody.GetLength());
	std::memcpy(p + strHead.GetLength() + strBody.GetLength(), TAIL, static_cast<size_t>(nTail));
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CreateExtGraphSvg
// [機能]	詳細グラフを SVG にする
// [引数]	graph	: 詳細グラフの設定
//			pData	: 対象のデータ。nullptr でもよい
//			context	: 表示の状態
//			abSvg	: 内容(UTF-8)の格納先
// [戻値]	true:成功
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CreateExtGraphSvg(const CHsExtGraph& graph, const CHsDataMF* pData, const CHsExtGraphContext& context,
	CHsByteArray& abSvg)
{
	abSvg.RemoveAll();
	// 用紙の画素数を 0.01mm の数にして描く---------------------------------------------------------
	int	nWidth	= 0;
	int	nHeight	= 0;
	graph.GetPageHm(nWidth, nHeight);
	if (nWidth <= 0)
	{
		return false;
	}
	CHsExtGraph::GetPaperHm(graph.GetPaper(), nWidth, nHeight);		// 用紙は端数のない大きさにする
	const CExtContent	content(graph, pData, context);
	return CreatePageSvg(content, nWidth, nHeight, abSvg);
}
