#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	SingleInstance.h
//	目的		:	単一起動。2つ目の起動は、先の起動に開くファイルを渡す
//	作成		:	2026/12/24	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <memory>

#include <wx/string.h>

class CMainFrame;
class wxServerBase;
class wxSingleInstanceChecker;

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsSingleInstanceクラスの宣言、単一起動の管理
//			2つ目の起動かどうかを調べ、先の起動に開くファイルを渡す
// [備考]	コピーは不可
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsSingleInstance
{
public:
	//	strKey が同じ起動どうしを、同じアプリとする
	explicit CHsSingleInstance(const wxString& strKey);
	// 破棄は、持っているオブジェクトの型が分かる実装側で定義する
	~CHsSingleInstance();
	CHsSingleInstance(const CHsSingleInstance&)				= delete;
	CHsSingleInstance& operator=(const CHsSingleInstance&)	= delete;

	//	先の起動があれば、前面に出させて strFile(空でもよい)を渡す。渡せたら true
	bool	SendToRunning(const wxString& strFile);
	//	後の起動からの受け付けを始める
	void	Listen(CMainFrame& frame);

private:
	wxString									m_strService;	// 識別名。通信のサービス名にも使う
	// wxのウィンドウではないので、ここで持つ
	std::unique_ptr<wxSingleInstanceChecker>	m_pChecker;	// 先の起動があるかを調べる
	std::unique_ptr<wxServerBase>				m_pServer;	// 後の起動を受け付けるサーバー。受け付けていなければ空
};
