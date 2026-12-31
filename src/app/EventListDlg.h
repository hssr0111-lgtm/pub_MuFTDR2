#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	EventListDlg.h
//	目的		:	イベント一覧の条件の設定画面
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <wx/dialog.h>

#include "core/HsEventList.h"

class CHsNumberText;
class wxChoice;

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CEventListDlgクラスの宣言、イベント一覧の条件の設定画面
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CEventListDlg : public wxDialog
{
public:
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	画面の部品のID
	//-----------------------------------------------------------------------------------------------------------------
	enum
	{
		ID_KIND	= wxID_HIGHEST + 900,
		ID_CHANNEL,
		ID_MISSING,
		ID_MIN_LENGTH,
	};

	// cond は、欄に最初に表示する内容
	CEventListDlg(wxWindow* pParent, const CHsDataMF& data, const HsEventCond& cond);

	// 画面の条件
	HsEventCond		GetCond() const;

private:
	// 区間の決め方で使わない欄は、入力できなくする
	void			UpdateEnable();

	// 子ウィンドウはwxが破棄する
	wxChoice*		m_pKind			= nullptr;	// 区間の決め方。並びは EHsEventKind の順
	wxChoice*		m_pChannel		= nullptr;	// 項目
	CHsNumberText*	m_pMissing		= nullptr;	// 欠測の長さ
	CHsNumberText*	m_pMinLength	= nullptr;	// 最小の長さ
};
