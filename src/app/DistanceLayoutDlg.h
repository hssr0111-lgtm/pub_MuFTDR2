#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	DistanceLayoutDlg.h
//	目的		:	距離順の配置の指定
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <wx/dialog.h>
#include <wx/string.h>

#include "core/HsDistanceLayout.h"
#include "lib/HsMeas/HsDataMF.h"

class wxCheckBox;
class wxChoice;
class wxTextCtrl;
class CHsNumberText;

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CDistanceLayoutDlgクラスの宣言、震源の位置、対象、本数、自動で並べるかを聞く画面
// [備考]	震源の欄が初めの表示のままか、両方とも空なら、記録の震央距離(dist_km)を使う
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CDistanceLayoutDlg : public wxDialog
{
public:
	//---------------------------------------------------------------------------------------------------------------------
	//	目的:	画面の部品の ID
	//---------------------------------------------------------------------------------------------------------------------
	enum
	{
		ID_LAT	= wxID_HIGHEST + 990,	// 緯度
		ID_LON,							// 経度
		ID_TARGET,						// 対象
		ID_LINES,						// 最大の本数
		ID_AUTO,						// 読み込んだときに自動で並べる
	};

	CDistanceLayoutDlg(wxWindow* pParent, const CHsDataMF& data, const HsDistanceOption& option);

	// 「OK」で閉じた後の指定
	const HsDistanceOption&	GetOption() const		{ return m_option;										}
	// 震源の位置。nullptr は記録の震央距離を使う
	const HsEpicenter*		GetEpicenter() const	{ return m_bEpicenter ? &m_epicenter : nullptr;			}

private:
	bool		ReadControls();		// 欄を読み取る。誤りは知らせて false

	const CHsDataMF&		m_data;						// 対象のデータ
	HsDistanceOption		m_option;					// 指定
	HsEpicenter				m_epicenter;				// 入力した震源
	bool					m_bEpicenter	= false;	// true:m_epicenter から距離を求める
	wxString				m_strLat;					// 緯度の欄の初めの表示
	wxString				m_strLon;					// 経度の欄の初めの表示

	// 子ウィンドウはwxが破棄する
	wxTextCtrl*				m_pLat			= nullptr;	// 緯度
	wxTextCtrl*				m_pLon			= nullptr;	// 経度
	wxChoice*				m_pTarget		= nullptr;	// 対象
	CHsNumberText*			m_pLines		= nullptr;	// 最大の本数
	wxCheckBox*				m_pAuto			= nullptr;	// 読み込んだときに自動で並べる
};
