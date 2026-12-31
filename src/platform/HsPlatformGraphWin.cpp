//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（OS依存処理）
//	ファイル名	:	HsPlatformGraphWin.cpp
//	目的		:	HsPlatformGraph.h の Windows 版
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <wx/font.h>
#include <wx/msw/wrapwin.h>

#include <wx/msw/dc.h>

#include "platform/HsPlatformGraph.h"

namespace
{
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	CSelectクラス。dc にペンかフォントを選んでいる間の管理
	// [備考]	破棄のときに元のオブジェクトに戻す。コピー禁止
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CSelect
	{
	public:
		// hObject を dc に選ぶ
		CSelect(wxDC& dc, void* hObject) : m_hDC(static_cast<HDC>(dc.GetHandle()))
		{
			m_hOld = ::SelectObject(m_hDC, static_cast<HGDIOBJ>(hObject));
		}
		~CSelect()						{ ::SelectObject(m_hDC, m_hOld);	}	// 元のオブジェクトに戻す
		CSelect(const CSelect&) = delete;
		CSelect& operator=(const CSelect&) = delete;
		HDC		Get() const				{ return m_hDC;						}	// 選んでいる dc のハンドル

	private:
		HDC		m_hDC;	// 対象の dc
		HGDIOBJ	m_hOld;	// 元に選んでいたオブジェクト
	};
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPlatformFontFace
// [機能]	使う書体の名前を返す
// [引数]	strFace	: 書体の名前
// [戻値]	strFace と同じ
// [備考]	書体がないときの代わりは OS が選ぶ
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxString HsPlatformFontFace(const wxString& strFace)
{
	return strFace;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPlatformSetPixelFont
// [機能]	文字の高さを画素数で指定して、フォントを設定する
// [引数]	dc		: 描画先
//			font	: フォント
//			nPixel	: 文字の高さ [pixel]。1以上
// [戻値]	なし
// [備考]	wxのメモリーDCとプリンターDCは大きさを換算し直すので、実際の高さを見て合わせる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void HsPlatformSetPixelFont(wxDC& dc, wxFont font, int nPixel)
{
	const auto	SetSize	= [&dc, &font](int nRequest)
	{
		font.SetPixelSize(wxSize(0, std::max(nRequest, 1)));
		dc.SetFont(font);
		return std::abs(dc.GetFont().GetPixelSize().y);
	};
	// そのまま設定して、実際の高さを調べる---------------------------------------------------------
	int	nActual	= SetSize(nPixel);
	if (nActual <= 0 || nActual == nPixel)
	{
		return;
	}
	// ずれた比率の分を戻して、設定し直す-----------------------------------------------------------
	int	nRequest	= (nPixel * nPixel + nActual / 2) / nActual;
	nActual = SetSize(nRequest);
	for (int i = 0; i < 4 && nActual != nPixel; ++i)		// 換算の丸めの分を合わせる
	{
		nRequest += nActual < nPixel ? 1 : -1;
		nActual = SetSize(nRequest);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPlatformMaxCharWidth
// [機能]	dc に選んでいるフォントの、文字の最大幅を返す
// [引数]	dc	: 対象の dc
// [戻値]	最大幅(画素)
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int HsPlatformMaxCharWidth(wxDC& dc)
{
	TEXTMETRICW	tm	= {};
	::GetTextMetricsW(static_cast<HDC>(dc.GetHandle()), &tm);
	return tm.tmMaxCharWidth;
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
	RECT	rc	= { rect.x, rect.y, rect.x + rect.width, rect.y + rect.height };
	::DrawFrameControl(static_cast<HDC>(dc.GetHandle()), &rc, DFC_BUTTON,
		DFCS_BUTTONPUSH | (bPushed ? DFCS_PUSHED : 0u));
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsPlatformGraphPen::CHsPlatformGraphPen
// [機能]	線の形に応じたペンを作る
// [引数]	eStyle	: ペンの形
//			nWidth	: 線の幅
//			colour	: 線の色
// [戻値]	なし
// [備考]	Axis は CreatePen。ほかは幾何ペンで、Series は線の端を四角、それ以外は平らにする
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsPlatformGraphPen::CHsPlatformGraphPen(EHsExtPen eStyle, int nWidth, const wxColour& colour)
{
	const COLORREF	col	= RGB(colour.Red(), colour.Green(), colour.Blue());
	// 軸の線---------------------------------------------------------------------------------------
	if (eStyle == EHsExtPen::Axis)
	{
		m_hPen = ::CreatePen(PS_SOLID, nWidth, col);
		return;
	}
	// それ以外の線---------------------------------------------------------------------------------
	const LOGBRUSH	brush	= { BS_SOLID, col, 0 };
	const DWORD		dwCap	= eStyle == EHsExtPen::Series ? PS_ENDCAP_SQUARE : PS_ENDCAP_FLAT;
	m_hPen = ::ExtCreatePen(PS_SOLID | PS_GEOMETRIC | dwCap | PS_JOIN_MITER,
		static_cast<DWORD>(nWidth > 0 ? nWidth : 0), &brush, 0, nullptr);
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
	if (m_hPen)
	{
		::DeleteObject(static_cast<HPEN>(m_hPen));
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsPlatformGraphPen::Line
// [機能]	このペンで直線を引く。終点の画素は描かない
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
	const CSelect	select(dc, m_hPen);
	::MoveToEx(select.Get(), x1, y1, nullptr);
	::LineTo(select.Get(), x2, y2);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsPlatformGraphFont::CHsPlatformGraphFont
// [機能]	旧版の LOGFONT と同じ項目でフォントを作る
// [引数]	font		: フォントの指定
//			nCellHeight	: 高さ(画素)。正はセルの高さ、負は文字の高さ
//			nEscapement	: 回転角 [0.1度]
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsPlatformGraphFont::CHsPlatformGraphFont(const CHsGraphFont& font, int nCellHeight, int nEscapement)
{
	// LOGFONT に項目を写す-------------------------------------------------------------------------
	LOGFONTW	lf		= {};
	lf.lfHeight			= nCellHeight;
	lf.lfWidth			= font.nWidth;
	lf.lfEscapement		= nEscapement;
	lf.lfOrientation	= nEscapement;
	lf.lfWeight			= font.nWeight;
	lf.lfItalic			= font.byItalic;
	lf.lfUnderline		= font.byUnderline;
	lf.lfStrikeOut		= font.byStrikeOut;
	lf.lfCharSet		= font.byCharSet;
	lf.lfOutPrecision	= font.byOutPrecision;
	lf.lfClipPrecision	= font.byClipPrecision;
	lf.lfQuality		= font.byQuality;
	lf.lfPitchAndFamily	= font.byPitchAndFamily;
	// 書体名は長さの上限で切り詰める---------------------------------------------------------------
	const wxString	strFace	= wxString::FromUTF8(font.strFace.GetData()).Left(LF_FACESIZE - 1);
	::lstrcpynW(lf.lfFaceName, strFace.wc_str(), LF_FACESIZE);
	m_hFont = ::CreateFontIndirectW(&lf);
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
	if (m_hFont)
	{
		::DeleteObject(static_cast<HFONT>(m_hFont));
	}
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
	const CSelect	select(dc, m_hFont);
	TEXTMETRICW		tm	= {};
	::GetTextMetricsW(select.Get(), &tm);
	nHeight		= tm.tmHeight;
	nMaxWidth	= tm.tmMaxCharWidth;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CHsPlatformGraphFont::GetBaseline
// [機能]	このフォントの文字の大きさと、基準線の位置を調べる
// [引数]	dc		: 測る先
//			nEm		: 文字の大きさ(高さから内側の余白を除く)を返す
//			nAscent	: 上端から基準線までの長さを返す
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CHsPlatformGraphFont::GetBaseline(wxDC& dc, int& nEm, int& nAscent) const
{
	const CSelect	select(dc, m_hFont);
	TEXTMETRICW		tm	= {};
	::GetTextMetricsW(select.Get(), &tm);
	nEm		= tm.tmHeight - tm.tmInternalLeading;
	nAscent	= tm.tmAscent;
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
	const CSelect	select(dc, m_hFont);
	SIZE			size	= {};
	::GetTextExtentPoint32W(select.Get(), str.wc_str(), static_cast<int>(str.length()), &size);
	return wxSize(size.cx, size.cy);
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
	// 描画の設定を変える---------------------------------------------------------------------------
	const CSelect	select(dc, m_hFont);
	const HDC		hDC		= select.Get();
	const UINT		uAlign	= (eAlign == EHsExtAlignX::Left ? TA_LEFT : eAlign == EHsExtAlignX::Center ? TA_CENTER : TA_RIGHT)
		| (bBottom ? TA_BOTTOM : TA_TOP);
	const UINT		uOld	= ::SetTextAlign(hDC, uAlign);
	const COLORREF	colOld	= ::SetTextColor(hDC, RGB(colour.Red(), colour.Green(), colour.Blue()));
	const int		nBkOld	= ::SetBkMode(hDC, TRANSPARENT);
	// 描いて、設定を戻す---------------------------------------------------------------------------
	const RECT		rc		= { rcClip.x, rcClip.y, rcClip.x + rcClip.width, rcClip.y + rcClip.height };
	::ExtTextOutW(hDC, x, y, ETO_CLIPPED, &rc, str.wc_str(), static_cast<UINT>(str.length()), nullptr);
	::SetBkMode(hDC, nBkOld);
	::SetTextColor(hDC, colOld);
	::SetTextAlign(hDC, uOld);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPlatformCreatePicture
// [機能]	図を拡張メタファイルに描いて、その内容を取り出す
// [引数]	sizeFrame	: 図の大きさ [0.01mm]
//			nDpi		: 描く座標の解像度
//			painter		: 図を描く側
//			picture		: 作った内容を返す
// [戻値]	true:成功、false:失敗(picture は空)
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsPlatformCreatePicture(const wxSize& sizeFrame, int nDpi, IHsPicturePainter& painter, CHsGraphPicture& picture)
{
	// 条件チェック---------------------------------------------------------------------------------
	picture.abEmf.RemoveAll();
	if (sizeFrame.x <= 0 || sizeFrame.y <= 0 || nDpi <= 0)
	{
		return false;
	}
	// メタファイルに描く---------------------------------------------------------------------------
	const RECT	rcFrame	= { 0, 0, sizeFrame.x, sizeFrame.y };
	const HDC	hDC		= ::CreateEnhMetaFileW(nullptr, nullptr, &rcFrame, nullptr);
	if (!hDC)
	{
		return false;
	}
	{
		wxDCTemp	dc(hDC, wxSize(::MulDiv(sizeFrame.x, nDpi, 2540), ::MulDiv(sizeFrame.y, nDpi, 2540)));
		painter.Paint(dc);
	}
	const HENHMETAFILE	hMeta	= ::CloseEnhMetaFile(hDC);
	if (!hMeta)
	{
		return false;
	}
	// 内容を取り出す-------------------------------------------------------------------------------
	const UINT	nSize	= ::GetEnhMetaFileBits(hMeta, 0, nullptr);
	const bool	bResult	= nSize >= sizeof(ENHMETAHEADER) && picture.abEmf.SetSize(nSize)
		&& ::GetEnhMetaFileBits(hMeta, nSize, picture.abEmf.GetData()) == nSize;
	::DeleteEnhMetaFile(hMeta);
	if (!bResult)
	{
		picture.abEmf.RemoveAll();
		return false;
	}
	// 記録した画面ではなく、図の寸法と解像度にする(貼り付け先で大きさがずれないように)-------------
	ENHMETAHEADER*	pHeader	= reinterpret_cast<ENHMETAHEADER*>(picture.abEmf.GetData());
	pHeader->szlMillimeters.cx	= pHeader->rclFrame.right / 100;
	pHeader->szlMillimeters.cy	= pHeader->rclFrame.bottom / 100;
	pHeader->szlDevice.cx		= static_cast<LONG>(pHeader->szlMillimeters.cx * nDpi / 25.4);
	pHeader->szlDevice.cy		= static_cast<LONG>(pHeader->szlMillimeters.cy * nDpi / 25.4);
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPlatformCreatePictureHandle
// [機能]	図の内容からクリップボードへ入れられるハンドルを作る
// [引数]	picture	: 図の内容
// [戻値]	HENHMETAFILE。EMF がないか失敗は nullptr
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void* HsPlatformCreatePictureHandle(const CHsGraphPicture& picture)
{
	if (picture.abEmf.IsEmpty())
	{
		return nullptr;
	}
	return ::SetEnhMetaFileBits(static_cast<UINT>(picture.abEmf.GetSize()), picture.abEmf.GetData());
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPlatformDeletePictureHandle
// [機能]	クリップボードに渡さなかったハンドルを破棄する
// [引数]	hPicture	: ハンドル。nullptr なら何もしない
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void HsPlatformDeletePictureHandle(void* hPicture)
{
	if (hPicture)
	{
		::DeleteEnhMetaFile(static_cast<HENHMETAFILE>(hPicture));
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPlatformSetClipboardPicture
// [機能]	クリップボードの内容を図の EMF にする
// [引数]	owner	: クリップボードの持ち主にする窓
//			picture	: 図の内容
// [戻値]	true:成功、false:失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsPlatformSetClipboardPicture(wxWindow& owner, const CHsGraphPicture& picture)
{
	// ハンドルを作れないときは、クリップボードの内容を消さない
	void*	hPicture	= HsPlatformCreatePictureHandle(picture);
	if (!hPicture)
	{
		return false;
	}
	bool	bResult	= false;
	// 開いて中身を入れ替える-----------------------------------------------------------------------
	if (::OpenClipboard(static_cast<HWND>(owner.GetHandle())))
	{
		bResult = ::EmptyClipboard() && ::SetClipboardData(CF_ENHMETAFILE, static_cast<HANDLE>(hPicture)) != nullptr;
		::CloseClipboard();
	}
	if (!bResult)		// 渡せたハンドルはクリップボードが破棄する
	{
		HsPlatformDeletePictureHandle(hPicture);
	}
	return bResult;
}
