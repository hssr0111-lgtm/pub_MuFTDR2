//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	ExtGraphRenderer.cpp
//	目的		:	詳細グラフの描画と、図としてのコピーの画像の作成
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "ExtGraphRenderer.h"

#include <memory>

#include <wx/brush.h>

namespace
{
#ifdef __WXMSW__
	constexpr int	EXT_COPY_DPI	= 600;		// 詳細グラフの図の解像度 [dpi]。EMF の座標の細かさ
#else
	constexpr int	EXT_COPY_DPI	= 150;		// Windows 以外はビットマップも作るので、大きくしない
#endif
	constexpr int	COPY_DPI		= 300;		// 通常グラフの図の解像度 [dpi]
	const wxSize	COPY_SIZE(25000, 17600);	// 通常グラフの図の大きさ(0.01mm)

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MulDiv32
	// [機能]	nValue * nNum / nDen を、途中を 64bit で計算して四捨五入する
	// [引数]	nValue	: 掛けられる値
	//			nNum	: 掛ける値
	//			nDen	: 割る値
	// [戻値]	計算した値
	// [備考]	正の値を対象とする
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int MulDiv32(int nValue, int nNum, int nDen)
	{
		return static_cast<int>((static_cast<int64_t>(nValue) * nNum + nDen / 2) / nDen);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	CDcCanvasクラスの宣言、詳細グラフの描画の指示を wxDC に描く
	//			座標は、用紙の左上(origin)からの位置
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CDcCanvas : public IHsExtGraphCanvas
	{
	public:
		// dc に、origin を原点として描く
		CDcCanvas(wxDC& dc, const wxPoint& origin) : m_dc(dc), m_origin(origin) {}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CDcCanvas::SetPen
		// [機能]	線のペンを指定する
		// [引数]	eStyle	: ペンの種類
		//			nWidth	: 太さ
		//			dwColor	: 色
		// [戻値]	なし
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void SetPen(EHsExtPen eStyle, int nWidth, uint32_t dwColor) override
		{
			// 作ってあるペンを探す-----------------------------------------------------------------
			// 目盛の太さが交互に変わるので、同じ指定のペンは作り直さない
			for (Pen& pen : m_aPen)
			{
				if (pen.p && pen.eStyle == eStyle && pen.nWidth == nWidth && pen.dwColor == dwColor)
				{
					m_pPen = pen.p.get();
					return;
				}
			}
			// なければ、古いものから順に作り直す---------------------------------------------------
			Pen&	pen	= m_aPen[m_nNext];
			m_nNext		= (m_nNext + 1) % PENS;
			pen			= { std::make_unique<CHsPlatformGraphPen>(eStyle, nWidth, HsToColour(dwColor)), eStyle, nWidth, dwColor };
			m_pPen		= pen.p.get();
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CDcCanvas::Line
		// [機能]	直線を引く。ペンの指定がなければ何もしない
		// [引数]	x1	: 始点の X
		//			y1	: 始点の Y
		//			x2	: 終点の X
		//			y2	: 終点の Y
		// [戻値]	なし
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void Line(int x1, int y1, int x2, int y2) override
		{
			if (m_pPen)
			{
				m_pPen->Line(m_dc, m_origin.x + x1, m_origin.y + y1, m_origin.x + x2, m_origin.y + y2);
			}
		}
		// 描画を rect の中に制限する
		void SetClip(const SHsExtRect& rect) override
		{
			m_dc.SetClippingRegion(ToRect(rect));
		}
		// 描画の制限を解く
		void ResetClip() override
		{
			m_dc.DestroyClippingRegion();
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CDcCanvas::SetFont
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
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CDcCanvas::GetTextSize
		// [機能]	指定中のフォントでの、文字列の大きさを返す
		// [引数]	pszUtf8	: 文字列(UTF-8)
		//			nWidth	: 幅の格納先
		//			nHeight	: 高さの格納先
		// [戻値]	なし
		// [備考]	フォントの指定がなければ 0
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void GetTextSize(const char* pszUtf8, int& nWidth, int& nHeight) override
		{
			const wxSize	size	= m_pFont ? m_pFont->GetExtent(m_dc, wxString::FromUTF8(pszUtf8)) : wxSize(0, 0);
			nWidth	= size.x;
			nHeight	= size.y;
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CDcCanvas::Text
		// [機能]	文字列を描く。フォントの指定がなければ何もしない
		// [引数]	x		: 基準の位置の X
		//			y		: 基準の位置の Y
		//			pszUtf8	: 文字列(UTF-8)
		//			eAlign	: 基準の位置に対する横の寄せ
		//			bBottom	: 縦の寄せ。true:基準の位置を下端にする
		//			dwColor	: 色
		//			rcClip	: 描画を制限する範囲
		// [戻値]	なし
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void Text(int x, int y, const char* pszUtf8, EHsExtAlignX eAlign, bool bBottom, uint32_t dwColor,
			const SHsExtRect& rcClip) override
		{
			if (m_pFont)
			{
				m_pFont->Draw(m_dc, m_origin.x + x, m_origin.y + y, wxString::FromUTF8(pszUtf8), eAlign, bBottom,
					HsToColour(dwColor), ToRect(rcClip));
			}
		}

	private:
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CDcCanvas::ToRect
		// [機能]	用紙の中の矩形を、描画先の座標の wxRect にする
		// [引数]	rc	: 用紙の中の矩形
		// [戻値]	描画先の矩形
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		wxRect ToRect(const SHsExtRect& rc) const
		{
			return wxRect(m_origin.x + rc.nLeft, m_origin.y + rc.nTop, rc.nRight - rc.nLeft, rc.nBottom - rc.nTop);
		}

		static constexpr int	PENS	= 4;	// 作っておくペンの数

		//-------------------------------------------------------------------------------------------------------------
		//	目的:	作成済みのペンとその指定
		//-------------------------------------------------------------------------------------------------------------
		struct Pen
		{
			std::unique_ptr<CHsPlatformGraphPen>	p;
			EHsExtPen								eStyle	= EHsExtPen::Axis;
			int										nWidth	= 0;
			uint32_t								dwColor	= 0;
		};

		wxDC&									m_dc;				// 描画先
		wxPoint									m_origin;			// 用紙の左上の位置
		Pen										m_aPen[PENS];		// 作成済みのペン
		int										m_nNext	= 0;		// 次に作り直すペンの番号
		CHsPlatformGraphPen*					m_pPen	= nullptr;	// 使用中のペン
		std::unique_ptr<CHsPlatformGraphFont>	m_pFont;			// 使用中のフォント
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Fill
	// [機能]	矩形を塗りつぶす。大きさがなければ何もしない
	// [引数]	dc		: 描画先
	//			rect	: 範囲
	//			colour	: 色
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Fill(wxDC& dc, const wxRect& rect, const wxColour& colour)
	{
		if (rect.width > 0 && rect.height > 0)
		{
			dc.SetPen(*wxTRANSPARENT_PEN);
			dc.SetBrush(wxBrush(colour));
			dc.DrawRectangle(rect);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	CPagePainterクラスの宣言、1ページの図を図の画像に描く
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CPagePainter : public IHsPicturePainter
	{
	public:
		// content を size の大きさ [pixel] に描く
		CPagePainter(const IHsPageContent& content, const wxSize& size) : m_content(content), m_size(size) {}

		// 図を描く。背景は塗らない
		void Paint(wxDC& dc) override
		{
			HsRenderPage(dc, wxPoint(0, 0), m_size.x, m_size.y, m_content);
		}

	private:
		const IHsPageContent&	m_content;	// 図の中身
		wxSize					m_size;		// 図の大きさ
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	CExtPainterクラスの宣言、詳細グラフを図の画像に描く
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CExtPainter : public IHsPicturePainter
	{
	public:
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CExtPainter::CExtPainter
		// [機能]	描く対象を保持する
		// [引数]	graph	: 詳細グラフの設定
		//			pData	: 対象のデータ。nullptr でもよい
		//			context	: 表示の状態
		//			size	: 図の大きさ [pixel]
		// [戻値]	なし
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		CExtPainter(const CHsExtGraph& graph, const CHsDataMF* pData, const CHsExtGraphContext& context,
			const wxSize& size)
			: m_graph(graph), m_pData(pData), m_context(context), m_size(size) {}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CExtPainter::Paint
		// [機能]	図を描く。背景は塗らない
		// [引数]	dc	: 描画先
		// [戻値]	なし
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void Paint(wxDC& dc) override
		{
			RenderExtGraph(dc, wxRect(m_size), m_graph, m_pData, m_context, EHsExtBackground::None);
		}

	private:
		const CHsExtGraph&			m_graph;	// 詳細グラフの設定
		const CHsDataMF*			m_pData;	// 対象のデータ
		const CHsExtGraphContext&	m_context;	// 表示の状態
		wxSize						m_size;		// 図の大きさ
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	CGraphPainterクラスの宣言、通常グラフを図の画像に描く
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CGraphPainter : public IHsPicturePainter
	{
	public:
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CGraphPainter::CGraphPainter
		// [機能]	描く対象を保持する。背景は描かない指定にする
		// [引数]	data	: 対象のデータ
		//			cfg		: グラフの設定
		//			nStart	: 表示範囲の開始位置
		//			nEnd	: 表示範囲の終了位置
		//			option	: 描画の指定
		//			size	: 図の大きさ [pixel]
		// [戻値]	なし
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		CGraphPainter(const CHsDataMF& data, const CHsLineChartCfgArray& cfg, int64_t nStart, int64_t nEnd,
			const SRenderOption& option, const wxSize& size)
			: m_data(data), m_cfg(cfg), m_nStart(nStart), m_nEnd(nEnd), m_option(option), m_size(size)
		{
			m_option.bBackground = false;
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CGraphPainter::Paint
		// [機能]	通常グラフを描く
		// [引数]	dc	: 描画先
		// [戻値]	なし
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void Paint(wxDC& dc) override
		{
			Render(dc, wxRect(m_size), COPY_DPI, m_data, m_cfg, m_nStart, m_nEnd, m_option);
		}

	private:
		const CHsDataMF&				m_data;		// 対象のデータ
		const CHsLineChartCfgArray&		m_cfg;		// グラフの設定
		int64_t							m_nStart;	// 表示範囲の開始位置
		int64_t							m_nEnd;		// 表示範囲の終了位置
		SRenderOption					m_option;	// 描画の指定
		wxSize							m_size;		// 図の大きさ
	};
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	RenderExtGraph
// [機能]	rect に縦横比を保って左上に寄せて、詳細グラフを描く
// [引数]	dc			: 描画先
//			rect		: 描く範囲
//			graph		: 詳細グラフの設定
//			pData		: 対象のデータ。nullptr でもよい
//			context		: 表示の状態
//			eBackground	: 背景の塗り方
// [戻値]	用紙の矩形
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxRect RenderExtGraph(wxDC& dc, const wxRect& rect, const CHsExtGraph& graph, const CHsDataMF* pData,
	const CHsExtGraphContext& context, EHsExtBackground eBackground)
{
	// 用紙の大きさを求める-------------------------------------------------------------------------
	int			nWidth	= 0;
	int			nHeight	= 0;
	const bool	bPage	= graph.CalcPageSize(rect.width, rect.height, nWidth, nHeight);
	const wxRect	rcPage(rect.x, rect.y, nWidth, nHeight);
	// 画面では、用紙の外の灰色と用紙の白を塗る-----------------------------------------------------
	if (eBackground == EHsExtBackground::Screen)
	{
		const wxColour	grey(128, 128, 128);
		Fill(dc, wxRect(rect.x + nWidth, rect.y, rect.width - nWidth, rect.height), grey);
		Fill(dc, wxRect(rect.x, rect.y + nHeight, rect.width, rect.height - nHeight), grey);
		Fill(dc, rcPage, *wxWHITE);
	}
	// 用紙の大きさが得られたときだけ描く-----------------------------------------------------------
	if (bPage)
	{
		CDcCanvas	canvas(dc, rect.GetPosition());
		graph.Draw(canvas, nWidth, nHeight, pData, context);
	}
	return rcPage;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsRenderPage
// [機能]	1ページの図を dc に描く
// [引数]	dc			: 描画先
//			origin		: 用紙の左上の位置
//			nPageWidth	: 用紙の画素数
//			nPageHeight	: 同じく高さ
//			content		: 図の中身
// [戻値]	なし
// [備考]	背景は塗らない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void HsRenderPage(wxDC& dc, const wxPoint& origin, int nPageWidth, int nPageHeight, const IHsPageContent& content)
{
	CDcCanvas	canvas(dc, origin);
	content.Draw(canvas, nPageWidth, nPageHeight);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CreatePagePicture
// [機能]	1ページの図を作る。座標は EXT_COPY_DPI
// [引数]	content	: 図の中身
//			sizeHm	: 図の大きさ(0.01mm)
//			picture	: 作った図の格納先
// [戻値]	true:成功、false:失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CreatePagePicture(const IHsPageContent& content, const wxSize& sizeHm, CHsGraphPicture& picture)
{
	const wxSize	size(MulDiv32(sizeHm.x, EXT_COPY_DPI, 2540), MulDiv32(sizeHm.y, EXT_COPY_DPI, 2540));
	CPagePainter	painter(content, size);
	return HsPlatformCreatePicture(sizeHm, EXT_COPY_DPI, painter, picture);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CreateExtGraphPicture
// [機能]	詳細グラフの図を作る。大きさは用紙、座標は EXT_COPY_DPI
// [引数]	graph	: 詳細グラフの設定
//			pData	: 対象のデータ。nullptr でもよい
//			context	: 表示の状態
//			picture	: 作った図の格納先
//			nDpi	: 座標の解像度。0 は EXT_COPY_DPI
// [戻値]	true:成功、false:失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CreateExtGraphPicture(const CHsExtGraph& graph, const CHsDataMF* pData, const CHsExtGraphContext& context,
	CHsGraphPicture& picture, int nDpi)
{
	if (nDpi <= 0)
	{
		nDpi = EXT_COPY_DPI;
	}
	int	nWidth	= 0;
	int	nHeight	= 0;
	graph.GetPageHm(nWidth, nHeight);
	// 用紙の大きさ(0.01mm)を、pixel にする。2540 は1インチの 0.01mm の数
	const wxSize	size(MulDiv32(nWidth, nDpi, 2540), MulDiv32(nHeight, nDpi, 2540));
	CExtPainter		painter(graph, pData, context, size);
	return HsPlatformCreatePicture(wxSize(nWidth, nHeight), nDpi, painter, picture);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CreateGraphPicture
// [機能]	通常グラフの図を作る。250×176mm、座標は 300dpi。背景と読み取り線はない
// [引数]	data	: 対象のデータ
//			cfg		: グラフの設定
//			nStart	: 表示範囲の開始位置
//			nEnd	: 表示範囲の終了位置
//			option	: 描画の指定。nFontSize にはコピー用の文字の大きさを指定する。bBackground は使わない
//			picture	: 作った図の格納先
// [戻値]	true:成功、false:失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CreateGraphPicture(const CHsDataMF& data, const CHsLineChartCfgArray& cfg, int64_t nStart, int64_t nEnd,
	const SRenderOption& option, CHsGraphPicture& picture)
{
	const wxSize	size(MulDiv32(COPY_SIZE.x, COPY_DPI, 2540), MulDiv32(COPY_SIZE.y, COPY_DPI, 2540));
	// 図の枠は、pixel に丸めた大きさに合わせる
	const wxSize	frame(MulDiv32(size.x, 2540, COPY_DPI), MulDiv32(size.y, 2540, COPY_DPI));
	CGraphPainter	painter(data, cfg, nStart, nEnd, option, size);
	return HsPlatformCreatePicture(frame, COPY_DPI, painter, picture);
}
