//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（OS依存処理）
//	ファイル名	:	HsPlatformGraphLinux.cpp
//	目的		:	HsPlatformGraph.h の Linux 版。図としてのコピーは SVG と PNG
//	作成		:	2026/12/27	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <algorithm>
#include <cmath>

#include <wx/clipbrd.h>
#include <wx/dataobj.h>
#include <wx/dcmemory.h>
#include <wx/dcsvg.h>
#include <wx/file.h>
#include <wx/filename.h>
#include <wx/font.h>
#include <wx/fontenum.h>
#include <wx/math.h>
#include <wx/settings.h>

#include "platform/HsPlatformGraph.h"

namespace
{
	constexpr double	ASCENT_RATIO	= 0.859375;		// MS UI Gothic の、文字の高さに対する基準線の位置(220/256)

	// 図の座標の解像度 nDpi で、0.01mm の長さを画素にする
	int HmToPixel(int nHm, int nDpi)	{ return static_cast<int>(std::lround(nHm * static_cast<double>(nDpi) / 2540.0));	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	PixelToPoint
	// [機能]	文字の高さの画素数を、フォントに指定するポイント数にする
	// [引数]	nPixel	: 文字の高さ(画素)
	// [戻値]	ポイント数
	// [備考]	画像とプリンターも、画面の解像度で換算される。画素数で指定すると、行の高さの指定になる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	double PixelToPoint(int nPixel)
	{
		return nPixel * 72.0 / std::max(wxGetDisplayPPI().y, 1);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPlatformFontFace
// [機能]	指定の書体が使えなければ、代わりの書体を選ぶ
// [引数]	strFace	: 書体の名前
// [戻値]	使う書体の名前
// [備考]	旧版の書体(MS UI Gothic など)は Linux にない。代わりを指定しないと、日本語が中国語の字形になることがある
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxString HsPlatformFontFace(const wxString& strFace)
{
	static const wxString	s_strDefault	= []
	{
		for (const char* psz : { "Noto Sans CJK JP", "IPAexGothic", "IPAPGothic", "TakaoPGothic", "VL PGothic" })
		{
			if (wxFontEnumerator::IsValidFacename(psz))
			{
				return wxString(psz);
			}
		}
		return wxString("Sans");
	}();
	return !strFace.empty() && wxFontEnumerator::IsValidFacename(strFace) ? strFace : s_strDefault;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPlatformSetPixelFont
// [機能]	文字の高さを画素数で指定して、フォントを設定する
// [引数]	dc		: 描画先
//			font	: フォント
//			nPixel	: 文字の高さ [pixel]。1以上
// [戻値]	なし
// [備考]	GTK の「実際の高さ」は行の高さで、文字の高さではない。ポイント数に換算して指定する
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void HsPlatformSetPixelFont(wxDC& dc, wxFont font, int nPixel)
{
	font.SetFractionalPointSize(PixelToPoint(nPixel));
	dc.SetFont(font);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPlatformMaxCharWidth
// [機能]	dc に選んでいるフォントの、文字の最大幅を返す
// [引数]	dc	: 対象の dc
// [戻値]	最大幅(画素)
// [備考]	フォントの最大幅は記号などの特別な文字の幅になるので、全角の文字の幅を使う
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int HsPlatformMaxCharWidth(wxDC& dc)
{
	return std::max(dc.GetTextExtent(wxString::FromUTF8("漢")).x, dc.GetTextExtent("W").x);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPlatformDrawPushButton
// [機能]	標準のボタンの形を描く
// [引数]	dc		: 描く先
//			rect	: ボタンの範囲
//			bPushed	: true:押された見た目
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void HsPlatformDrawPushButton(wxDC& dc, const wxRect& rect, bool bPushed)
{
	// 面を塗る-------------------------------------------------------------------------------------
	const wxColour	light	= wxSystemSettings::GetColour(wxSYS_COLOUR_3DHIGHLIGHT);
	const wxColour	shadow	= wxSystemSettings::GetColour(wxSYS_COLOUR_3DSHADOW);
	dc.SetPen(*wxTRANSPARENT_PEN);
	dc.SetBrush(wxBrush(wxSystemSettings::GetColour(wxSYS_COLOUR_3DFACE)));
	dc.DrawRectangle(rect);
	// 左上と右下の線の明るさで、出っ張りとへこみを表す---------------------------------------------
	const int	x2	= rect.x + rect.width - 1;
	const int	y2	= rect.y + rect.height - 1;
	dc.SetPen(wxPen(bPushed ? shadow : light));
	dc.DrawLine(rect.x, rect.y, x2, rect.y);
	dc.DrawLine(rect.x, rect.y, rect.x, y2);
	dc.SetPen(wxPen(bPushed ? light : shadow));
	dc.DrawLine(rect.x, y2, x2, y2);
	dc.DrawLine(x2, rect.y, x2, y2 + 1);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsPlatformGraphPen::CHsPlatformGraphPen
// [機能]	線の形に応じたペンを作る
// [引数]	eStyle	: ペンの形
//			nWidth	: 線の幅
//			colour	: 線の色
// [戻値]	なし
// [備考]	Series は線の端を四角、それ以外は平らにする
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsPlatformGraphPen::CHsPlatformGraphPen(EHsExtPen eStyle, int nWidth, const wxColour& colour)
{
	wxPen*	pPen	= new wxPen(colour, std::max(nWidth, 1));
	pPen->SetCap(eStyle == EHsExtPen::Series ? wxCAP_PROJECTING : wxCAP_BUTT);
	pPen->SetJoin(wxJOIN_MITER);
	m_hPen = pPen;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsPlatformGraphPen::~CHsPlatformGraphPen
// [機能]	デストラクター。ペンを削除する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsPlatformGraphPen::~CHsPlatformGraphPen()
{
	delete static_cast<wxPen*>(m_hPen);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsPlatformGraphPen::Line
// [機能]	このペンで直線を引く
// [引数]	dc	: 描く先
//			x1	: 始点の X
//			y1	: 始点の Y
//			x2	: 終点の X
//			y2	: 終点の Y
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsPlatformGraphPen::Line(wxDC& dc, int x1, int y1, int x2, int y2) const
{
	const CHsPlatformSharpLines	sharp(dc);
	dc.SetPen(*static_cast<const wxPen*>(m_hPen));
	dc.DrawLine(x1, y1, x2, y2);
}

//---------------------------------------------------------------------------------------------------------------------
//	目的:	文字を測り、描くための情報。CHsPlatformGraphFont の m_hFont が指す
//			高さと基準線は旧版の書体に合わせる。代わりの書体は行の高さが大きく、そのまま使うと配置が変わるため
//---------------------------------------------------------------------------------------------------------------------
struct SHsGraphFontData
{
	wxFont	font;				// 書体
	int		nHeight	= 1;		// 文字の高さ(画素)
	double	dAngle	= 0.0;		// 回転角 [度]。反時計回り
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsPlatformGraphFont::CHsPlatformGraphFont
// [機能]	旧版の LOGFONT と同じ項目でフォントを作る
// [引数]	font		: フォントの指定
//			nCellHeight	: 高さ(画素)。正はセルの高さ、負は文字の高さ
//			nEscapement	: 回転角 [0.1度]
// [戻値]	なし
// [備考]	旧版の書体では、セルの高さと文字の高さが同じなので、区別しない。文字の幅の指定は使わない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsPlatformGraphFont::CHsPlatformGraphFont(const CHsGraphFont& font, int nCellHeight, int nEscapement)
{
	SHsGraphFontData*	pData	= new SHsGraphFontData;
	pData->nHeight	= std::max(std::abs(nCellHeight), 1);
	pData->dAngle	= nEscapement / 10.0;
	wxFontInfo	info(PixelToPoint(pData->nHeight));
	info.FaceName(HsPlatformFontFace(wxString::FromUTF8(font.strFace.GetData())));
	info.Weight(font.nWeight > 0 ? std::min(font.nWeight, 1000) : 400);
	info.Italic(font.byItalic != 0).Underlined(font.byUnderline != 0).Strikethrough(font.byStrikeOut != 0);
	pData->font = wxFont(info);
	m_hFont = pData;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsPlatformGraphFont::~CHsPlatformGraphFont
// [機能]	デストラクター。フォントを削除する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsPlatformGraphFont::~CHsPlatformGraphFont()
{
	delete static_cast<SHsGraphFontData*>(m_hFont);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsPlatformGraphFont::GetMetrics
// [機能]	このフォントの文字の高さと最大幅を調べる
// [引数]	dc			: 測る先
//			nHeight		: 高さを返す
//			nMaxWidth	: 最大幅を返す
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsPlatformGraphFont::GetMetrics(wxDC& dc, int& nHeight, int& nMaxWidth) const
{
	nHeight		= static_cast<const SHsGraphFontData*>(m_hFont)->nHeight;
	nMaxWidth	= std::max(GetExtent(dc, wxString::FromUTF8("漢")).x, GetExtent(dc, "W").x);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsPlatformGraphFont::GetExtent
// [機能]	このフォントで描いたときの文字列の大きさを調べる
// [引数]	dc	: 測る先
//			str	: 文字列
// [戻値]	幅と高さ
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxSize CHsPlatformGraphFont::GetExtent(wxDC& dc, const wxString& str) const
{
	const SHsGraphFontData&	data	= *static_cast<const SHsGraphFontData*>(m_hFont);
	int	nWidth	= 0;
	int	nHeight	= 0;
	dc.GetTextExtent(str, &nWidth, &nHeight, nullptr, nullptr, &data.font);
	return wxSize(nWidth, data.nHeight);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsPlatformGraphFont::Draw
// [機能]	このフォントで文字列を描く。背景は塗らない
// [引数]	dc		: 描く先
//			x		: 基準点の X
//			y		: 基準点の Y
//			str		: 文字列
//			eAlign	: 基準点に対する横の位置合わせ
//			bBottom	: true:基準点が下端、false:上端
//			colour	: 文字の色
//			rcClip	: 描く範囲。外は描かない
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsPlatformGraphFont::Draw(wxDC& dc, int x, int y, const wxString& str, EHsExtAlignX eAlign, bool bBottom,
	const wxColour& colour, const wxRect& rcClip) const
{
	const SHsGraphFontData&	data	= *static_cast<const SHsGraphFontData*>(m_hFont);
	if (str.empty() || rcClip.IsEmpty())
	{
		return;
	}
	// 回転する前の、基準点から文字列の左上までの距離-----------------------------------------------
	int	nWidth		= 0;
	int	nHeight		= 0;
	int	nDescent	= 0;
	dc.GetTextExtent(str, &nWidth, &nHeight, &nDescent, nullptr, &data.font);
	const double	dLeft	= eAlign == EHsExtAlignX::Left ? 0.0 : eAlign == EHsExtAlignX::Center ? -nWidth / 2.0 : -nWidth;
	const double	dTop	= data.nHeight * ASCENT_RATIO - (nHeight - nDescent) - (bBottom ? data.nHeight : 0);
	// 基準点を中心に回して描く---------------------------------------------------------------------
	const double	dRad	= wxDegToRad(data.dAngle);
	const double	dX		= x + dLeft * std::cos(dRad) + dTop * std::sin(dRad);
	const double	dY		= y - dLeft * std::sin(dRad) + dTop * std::cos(dRad);
	const wxDCClipper	clip(dc, rcClip);
	dc.SetFont(data.font);
	dc.SetTextForeground(colour);
	dc.SetBackgroundMode(wxBRUSHSTYLE_TRANSPARENT);
	dc.DrawRotatedText(str, static_cast<int>(std::lround(dX)), static_cast<int>(std::lround(dY)), data.dAngle);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPlatformCreatePicture
// [機能]	図を SVG とビットマップに描いて、その内容を取り出す
// [引数]	sizeFrame	: 図の大きさ [0.01mm]
//			nDpi		: 描く座標の解像度
//			painter		: 図を描く側
//			picture		: 作った内容を返す
// [戻値]	true:成功、false:失敗(picture は空)
// [備考]	wxSVGFileDC はファイルにしか書けないので、一時ファイルを使う。ビットマップの背景は白
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsPlatformCreatePicture(const wxSize& sizeFrame, int nDpi, IHsPicturePainter& painter, CHsGraphPicture& picture)
{
	// 条件チェック---------------------------------------------------------------------------------
	picture = CHsGraphPicture();
	if (sizeFrame.x <= 0 || sizeFrame.y <= 0 || nDpi <= 0)
	{
		return false;
	}
	const wxSize	size(std::max(HmToPixel(sizeFrame.x, nDpi), 1), std::max(HmToPixel(sizeFrame.y, nDpi), 1));
	// SVG------------------------------------------------------------------------------------------
	const wxString	strTemp	= wxFileName::CreateTempFileName("hsgraph");
	if (strTemp.empty())
	{
		return false;
	}
	bool	bResult	= false;
	{
		wxSVGFileDC	dc(strTemp, size.x, size.y, nDpi, "MuFTDR2");		// 題名を省くと、一時ファイルの名前が入る
		bResult = dc.IsOk();
		if (bResult)
		{
			painter.Paint(dc);
		}
	}
	if (bResult)
	{
		wxFile				file(strTemp);
		const wxFileOffset	nLength	= file.IsOpened() ? file.Length() : 0;
		bResult = nLength > 0 && picture.abSvg.SetSize(nLength)
			&& file.Read(picture.abSvg.GetData(), static_cast<size_t>(nLength)) == nLength;
	}
	wxRemoveFile(strTemp);
	// ビットマップ---------------------------------------------------------------------------------
	if (bResult && picture.bitmap.Create(size.x, size.y, 24))
	{
		wxMemoryDC	dc(picture.bitmap);
		dc.SetBackground(*wxWHITE_BRUSH);
		dc.Clear();
		painter.Paint(dc);
		return true;
	}
	picture = CHsGraphPicture();
	return false;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPlatformCreatePictureHandle
// [機能]	EMF をクリップボードへ入れられるハンドルにする
// [引数]	なし(EMF を使わない)
// [戻値]	いつも nullptr
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void* HsPlatformCreatePictureHandle(const CHsGraphPicture&)
{
	return nullptr;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPlatformDeletePictureHandle
// [機能]	クリップボードに渡さなかったハンドルを破棄する
// [引数]	なし(EMF を使わない)
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void HsPlatformDeletePictureHandle(void*)
{
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPlatformSetClipboardPicture
// [機能]	クリップボードの内容を図の SVG と PNG にする
// [引数]	picture	: 図の内容
// [戻値]	true:成功、false:失敗
// [備考]	貼り付け先が、対応する形式を選ぶ。SVG を先に並べる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsPlatformSetClipboardPicture(wxWindow&, const CHsGraphPicture& picture)
{
	if (picture.abSvg.IsEmpty() || !picture.bitmap.IsOk() || !wxTheClipboard->Open())
	{
		return false;
	}
	wxCustomDataObject*	pSvg	= new wxCustomDataObject(wxDataFormat("image/svg+xml"));
	pSvg->SetData(static_cast<size_t>(picture.abSvg.GetSize()), picture.abSvg.GetData());
	wxDataObjectComposite*	pData	= new wxDataObjectComposite;		// 破棄はwxが行う
	pData->Add(pSvg, true);
	pData->Add(new wxBitmapDataObject(picture.bitmap));
	const bool	bResult	= wxTheClipboard->SetData(pData);
	wxTheClipboard->Close();
	return bResult;
}
