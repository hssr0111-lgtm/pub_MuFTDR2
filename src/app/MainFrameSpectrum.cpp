//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	MainFrameSpectrum.cpp
//	目的		:	スペクトルの画面を開く処理
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "MainFrame.h"

#include "Progress.h"
#include "SpectrumDlg.h"
#include "UiHost.h"
#include "WxText.h"

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMainFrame::OnSpectrum
// [機能]	「スペクトル」のイベント。計算して、スペクトルの画面を開く
// [引数]	なし
// [戻値]	なし
// [備考]	計算の中止と失敗では開かない。条件は起動中は覚える
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMainFrame::OnSpectrum()
{
	if (m_bBusy || !m_doc.HasData())
	{
		return;
	}
	if (CSpectrumDlg::CountLines(m_doc) == 0)
	{
		HsUi().Message(this, U("表示している線がありません。"), wxICON_EXCLAMATION);
		return;
	}
	CSpectrumDlg	dlg(this, m_doc, m_doc.Anal().spectrum, m_doc.Anal().nSpectrumList, m_settings);
	{
		CBusyFlag	busy(m_bBusy);
		if (!dlg.Calculate(this))
		{
			return;
		}
	}
	HsUi().ShowModal(dlg);
	m_doc.Anal().spectrum		= dlg.GetSetting();
	m_doc.Anal().nSpectrumList	= dlg.GetListWidth();
}
