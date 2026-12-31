#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（OS依存処理）
//	ファイル名	:	HsPlatformGraph.h
//	目的		:	グラフの描画のうち、OSに依存する処理の窓口。旧版と同じペンの線、LOGFONT 相当のフォントの文字、
//					図としてのコピーの画像
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include <wx/bitmap.h>
#include <wx/colour.h>
#include <wx/dc.h>
#include <wx/font.h>
#include <wx/gdicmn.h>
#include <wx/graphics.h>
#include <wx/string.h>
#include <wx/window.h>

#include "lib/HsGraph/HsExtGraph.h"
#include "lib/base/HsArray.h"

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsPlatformSharpLinesクラスの宣言、有効な間、線の縁をぼかさずに描く
//			Linux の描画は線の縁をぼかすので、曲線の色が薄くなる。Windows と同じ描き方にそろえる
// [備考]	文字もぼかさなくなるので、線を引く間だけ使う。コピーは不可
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsPlatformSharpLines
{
public:
	//	縮めて描くとき(印刷プレビュー)は、細い線が途切れるので何もしない
	explicit CHsPlatformSharpLines(wxDC& dc)
	{
		double	dX	= 1.0;
		double	dY	= 1.0;
		dc.GetUserScale(&dX, &dY);
		m_pContext = dX < 1.0 || dY < 1.0 ? nullptr : dc.GetGraphicsContext();
		Set(wxANTIALIAS_NONE);
	}
	~CHsPlatformSharpLines()	{ Set(wxANTIALIAS_DEFAULT);	}
	CHsPlatformSharpLines(const CHsPlatformSharpLines&) = delete;
	CHsPlatformSharpLines& operator=(const CHsPlatformSharpLines&) = delete;

private:
	// 縁のぼかし方を変える
	void Set(wxAntialiasMode eMode)
	{
		if (m_pContext)
		{
			m_pContext->SetAntialiasMode(eMode);
		}
	}

	wxGraphicsContext*	m_pContext	= nullptr;	// 描画先の内部のオブジェクト。Windows の画面、画像、プリンターでは空
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsPlatformGraphPenクラスの宣言。指定の形のペンで直線を引く
// [備考]	幅が0なら1画素。コピー禁止
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsPlatformGraphPen
{
public:
	CHsPlatformGraphPen(EHsExtPen eStyle, int nWidth, const wxColour& colour);	// ペンを作る
	~CHsPlatformGraphPen();														// ペンを削除する
	CHsPlatformGraphPen(const CHsPlatformGraphPen&) = delete;
	CHsPlatformGraphPen& operator=(const CHsPlatformGraphPen&) = delete;

	//	終点の画素は描かない
	void		Line(wxDC& dc, int x1, int y1, int x2, int y2) const;

private:
	void*		m_hPen		= nullptr;	// ペンのハンドル(Windows は HPEN、Linux は wxPen*)
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsPlatformGraphFontクラスの宣言。指定の LOGFONT で文字を測り、描く
// [備考]	座標は dc の論理座標。コピー禁止
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsPlatformGraphFont
{
public:
	//	nCellHeight は画素で、正はセルの高さ、負は文字の高さ。nEscapement は 0.1度単位の回転角
	CHsPlatformGraphFont(const CHsGraphFont& font, int nCellHeight, int nEscapement);
	~CHsPlatformGraphFont();	// フォントを削除する
	CHsPlatformGraphFont(const CHsPlatformGraphFont&) = delete;
	CHsPlatformGraphFont& operator=(const CHsPlatformGraphFont&) = delete;

	void		GetMetrics(wxDC& dc, int& nHeight, int& nMaxWidth) const;	// 文字の高さと最大幅を返す
	//	文字の大きさ(内側の余白を除く高さ)と、上端から基準線までの長さを返す
	void		GetBaseline(wxDC& dc, int& nEm, int& nAscent) const;
	wxSize		GetExtent(wxDC& dc, const wxString& str) const;				// 文字列の描画の大きさを返す
	//	(x, y) は eAlign と bBottom で決まる基準点。rcClip の外は描かない
	void		Draw(wxDC& dc, int x, int y, const wxString& str, EHsExtAlignX eAlign, bool bBottom,
					const wxColour& colour, const wxRect& rcClip) const;

private:
	void*		m_hFont		= nullptr;	// フォントのハンドル(Windows は HFONT、Linux は SHsGraphFontData*)
};

//	指定の書体が使えなければ、代わりの書体の名前を返す。Windows では OS に任せるので、そのまま返す
wxString	HsPlatformFontFace(const wxString& strFace);
//	dc に選んでいるフォントの文字の最大幅(画素)
int		HsPlatformMaxCharWidth(wxDC& dc);
// 文字の高さを nPixel 画素にして、フォントを設定する
void	HsPlatformSetPixelFont(wxDC& dc, wxFont font, int nPixel);
//	標準のボタンの形を描く。bPushed は押された見た目
void	HsPlatformDrawPushButton(wxDC& dc, const wxRect& rect, bool bPushed);

//---------------------------------------------------------------------------------------------------------------------
//	目的:	図としてのコピーの内容
//			Windows は拡張メタファイル、Linux は SVG とビットマップ
//---------------------------------------------------------------------------------------------------------------------
struct CHsGraphPicture
{
	CHsByteArray	abEmf;	// 拡張メタファイルの内容
	CHsByteArray	abSvg;	// SVG の内容
	wxBitmap		bitmap;	// ビットマップ
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	IHsPicturePainterクラスの宣言。図の内容を描く側のインターフェース
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class IHsPicturePainter
{
public:
	virtual ~IHsPicturePainter() = default;
	virtual void	Paint(wxDC& dc) = 0;	// dc に図を描く
};

//	sizeFrame (0.01mm) の図を、解像度 nDpi の座標で描いて作る。ヘッダーの寸法は旧版と同じに書き換える
bool	HsPlatformCreatePicture(const wxSize& sizeFrame, int nDpi, IHsPicturePainter& painter, CHsGraphPicture& picture);

//	大きさ size (nDpi の座標)の図を SVG にする。失敗は false で、abSvg は空
bool	HsPlatformCreateSvg(const wxSize& size, int nDpi, IHsPicturePainter& painter, CHsByteArray& abSvg);

//	EMF をクリップボードへ入れられるハンドル(HENHMETAFILE)にする。EMF がなければ nullptr。
//	クリップボードに渡さなかったハンドルは HsPlatformDeletePictureHandle で破棄する
void*	HsPlatformCreatePictureHandle(const CHsGraphPicture& picture);
void	HsPlatformDeletePictureHandle(void* hPicture);
//	クリップボードの内容を図の EMF (Linux は SVG と PNG)にする。owner はクリップボードの持ち主にする窓。失敗は false
bool	HsPlatformSetClipboardPicture(wxWindow& owner, const CHsGraphPicture& picture);
