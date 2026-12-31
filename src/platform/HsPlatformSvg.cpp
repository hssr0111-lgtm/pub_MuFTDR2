//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（OS依存処理）
//	ファイル名	:	HsPlatformSvg.cpp
//	目的		:	図を SVG にする処理。OS に共通
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <wx/dcsvg.h>
#include <wx/file.h>
#include <wx/filename.h>

#include "platform/HsPlatformGraph.h"

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsPlatformCreateSvg
// [機能]	図を SVG に描いて、その内容を取り出す
// [引数]	size	: 図の大きさ(nDpi の座標)
//			nDpi	: 描く座標の解像度
//			painter	: 図を描く側
//			abSvg	: 作った内容を返す
// [戻値]	true:成功、false:失敗(abSvg は空)
// [備考]	wxSVGFileDC はファイルにしか書けないので、一時ファイルを使う
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool HsPlatformCreateSvg(const wxSize& size, int nDpi, IHsPicturePainter& painter, CHsByteArray& abSvg)
{
	abSvg.RemoveAll();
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
		bResult = nLength > 0 && abSvg.SetSize(nLength)
			&& file.Read(abSvg.GetData(), static_cast<size_t>(nLength)) == nLength;
	}
	wxRemoveFile(strTemp);
	if (!bResult)
	{
		abSvg.RemoveAll();
	}
	return bResult;
}
