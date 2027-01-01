//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	InfoPages.cpp
//	目的		:	情報の画面の編集と、「保存情報」「保存情報(チャンネル)」のページ
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "InfoPages.h"

#include <wx/choice.h>
#include <wx/gbsizer.h>
#include <wx/settings.h>
#include <wx/sizer.h>
#include <wx/spinbutt.h>
#include <wx/statbox.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>

#include "DataViews.h"
#include "Dialogs.h"
#include "WxText.h"

namespace
{
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	CFileInfoEditorクラスの宣言、情報の画面のページ1(ファイル情報)の編集
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CFileInfoEditor : public IHsTableEditor
	{
	public:
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CFileInfoEditor::CFileInfoEditor
		// [機能]	編集の対象を保持する
		// [引数]	doc			: 文書
		//			bAdvanced	: true:拡張編集モード。呼び出し元の変数を参照する
		// [戻値]	なし
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		CFileInfoEditor(CMuFTDRDoc& doc, const bool& bAdvanced) : m_doc(doc), m_bAdvanced(bAdvanced) {}

		// データがなければ、空の表にする
		bool IsBlank() const override	{ return m_doc.GetData().GetChannels() <= 0;	}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CFileInfoEditor::IsEditable
		// [機能]	セルが編集できるかを返す
		// [引数]	nRow	: 行
		//			nCol	: 列
		// [戻値]	true:編集できる
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		bool IsEditable(int64_t nRow, int nCol) const override
		{
			// 周波数の欄は旧版と同じく、拡張編集モードでは入力できるが、内容は捨てる(設定はダブルクリックの画面)
			const EHsFileItem	eItem	= static_cast<EHsFileItem>(nRow);
			return nCol == 1 && m_doc.GetData().GetChannels() > 0 && ((eItem == EHsFileItem::Rate && m_bAdvanced)
				|| (eItem >= EHsFileItem::StartTime && eItem <= EHsFileItem::Comment4));
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CFileInfoEditor::SetText
		// [機能]	編集した値を文書に設定する
		// [引数]	nRow	: 行
		//			nCol	: 列
		//			str		: 入力した文字
		// [戻値]	なし
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void SetText(int64_t nRow, int nCol, const wxString& str) override
		{
			if (IsEditable(nRow, nCol))
			{
				m_doc.EditFileInfo(static_cast<EHsFileItem>(nRow), str.utf8_str());
			}
		}

	private:
		CMuFTDRDoc&	m_doc;			// 文書
		const bool&	m_bAdvanced;	// true:拡張編集モード
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	CChannelInfoEditorクラスの宣言、情報の画面のページ2(チャンネル情報)の編集
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CChannelInfoEditor : public IHsTableEditor
	{
	public:
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CChannelInfoEditor::CChannelInfoEditor
		// [機能]	編集の対象を保持する
		// [引数]	doc			: 文書
		//			bAdvanced	: true:拡張編集モード。呼び出し元の変数を参照する
		// [戻値]	なし
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		CChannelInfoEditor(CMuFTDRDoc& doc, const bool& bAdvanced) : m_doc(doc), m_bAdvanced(bAdvanced) {}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CChannelInfoEditor::IsEditable
		// [機能]	セルが編集できるかを返す
		// [引数]	nRow	: 行。1行目からがチャンネル
		//			nCol	: 列
		// [戻値]	true:編集できる
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		bool IsEditable(int64_t nRow, int nCol) const override
		{
			// 型は常に不可。スロープとオフセットは拡張編集モードだけ
			const EHsChannelItem	eItem	= static_cast<EHsChannelItem>(nCol);
			return nRow >= 1 && nRow <= m_doc.GetData().GetChannels()
				&& eItem >= EHsChannelItem::DeviceName && eItem <= EHsChannelItem::Delay && eItem != EHsChannelItem::DataType
				&& (m_bAdvanced || (eItem != EHsChannelItem::Slope && eItem != EHsChannelItem::Offset));
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CChannelInfoEditor::SetText
		// [機能]	編集した値を文書に設定する
		// [引数]	nRow	: 行
		//			nCol	: 列
		//			str		: 入力した文字
		// [戻値]	なし
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void SetText(int64_t nRow, int nCol, const wxString& str) override
		{
			if (IsEditable(nRow, nCol))
			{
				m_doc.EditChannelInfo(static_cast<int>(nRow) - 1, static_cast<EHsChannelItem>(nCol), str.utf8_str());
			}
		}

	private:
		CMuFTDRDoc&	m_doc;			// 文書
		const bool&	m_bAdvanced;	// true:拡張編集モード
	};

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	ページ4の列
	//-----------------------------------------------------------------------------------------------------------------
	enum
	{
		COL_CH,		// チャンネル番号
		COL_NAME,	// 名称
		COL_TAG,	// タグ
		COL_UNIT,	// 単位
		COL_SAVE,	// 保存する指定
		COL_DIGIT,	// 小数点以下の桁数
		COL_PRE,	// 前置文字
		COL_POST,	// 後置文字
		COLS,		// 列の数
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	CSaveChannelTableクラスの宣言、ページ4「保存情報(チャンネル)」の表の内容
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CSaveChannelTable : public CHsTableText
	{
	public:
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CSaveChannelTable::CSaveChannelTable
		// [機能]	表示するデータを保持する
		// [引数]	data	: 対象のデータ
		// [戻値]	なし
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		explicit CSaveChannelTable(const CHsDataMF& data) : m_data(data) {}

		// 行と列の数。先頭の1行と1列は見出し
		int64_t		GetRows() const override		{ return m_data.GetChannels() + 1;	}
		int			GetCols() const override		{ return COLS;	}
		int			GetFixedRows() const override	{ return 1;		}
		int			GetFixedCols() const override	{ return 1;		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CSaveChannelTable::GetText
		// [機能]	セルの文字を返す
		// [引数]	nRow	: 行。0は見出し
		//			nCol	: 列
		// [戻値]	文字。範囲の外は空
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		CHsString GetText(int64_t nRow, int nCol) const override
		{
			static const char* const	HEADER[COLS]	=
			{
				"CH", "名称", "タグ", "単位", "保存", "小数点", "前置文字", "後置文字",
			};
			if (nRow < 0 || nRow >= GetRows() || nCol < 0 || nCol >= COLS)
			{
				return CHsString();
			}
			if (nRow == 0)
			{
				return HsTr(HEADER[nCol]);
			}
			const int			nCh		= static_cast<int>(nRow - 1);
			const CHsScaleData&	channel	= m_data.GetChannel(nCh);
			CHsString			str;
			switch (nCol)
			{
			case COL_CH:	str.Format("%d", nCh + 1);				break;
			case COL_NAME:	str = channel.GetDataName();			break;
			case COL_TAG:	str = channel.GetTagName();				break;
			case COL_UNIT:	str = channel.GetUnit();				break;
			case COL_DIGIT:	str.Format("%d", channel.GetDigit());	break;
			case COL_PRE:	str = channel.GetPreString();			break;
			case COL_POST:	str = channel.GetPostString();			break;
			case COL_SAVE:	str = channel.IsSave() ? "1" : "0";		break;		// 表示はチェックボックス
			default:		break;
			}
			return str;
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CSaveChannelTable::GetAlign
		// [機能]	セルの文字の寄せを返す
		// [引数]	nRow	: 行
		//			nCol	: 列
		// [戻値]	見出しは中央、番号と桁数は右、ほかは左
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		EHsAlign GetAlign(int64_t nRow, int nCol) const override
		{
			return nRow == 0 ? EHsAlign::Center
				: nCol == COL_CH || nCol == COL_DIGIT ? EHsAlign::Right : EHsAlign::Left;
		}

	private:
		const CHsDataMF&	m_data;	// 対象のデータ
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	CSaveChannelEditorクラスの宣言、ページ4「保存情報(チャンネル)」の表の編集
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CSaveChannelEditor : public IHsTableEditor
	{
	public:
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CSaveChannelEditor::CSaveChannelEditor
		// [機能]	編集の対象を保持する
		// [引数]	doc	: 文書
		// [戻値]	なし
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		explicit CSaveChannelEditor(CMuFTDRDoc& doc) : m_doc(doc) {}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CSaveChannelEditor::IsEditable
		// [機能]	セルが編集できるかを返す
		// [引数]	nRow	: 行。1行目からがチャンネル
		//			nCol	: 列
		// [戻値]	true:保存、前置文字、後置文字の列
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		bool IsEditable(int64_t nRow, int nCol) const override
		{
			return nRow >= 1 && nRow <= m_doc.GetData().GetChannels()
				&& (nCol == COL_SAVE || nCol == COL_PRE || nCol == COL_POST);
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CSaveChannelEditor::IsCheck
		// [機能]	セルがチェックボックスかを返す
		// [引数]	nRow	: 行
		//			nCol	: 列
		// [戻値]	true:チェックボックス
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		bool IsCheck(int64_t nRow, int nCol) const override
		{
			return nCol == COL_SAVE && IsEditable(nRow, nCol);
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CSaveChannelEditor::IsChecked
		// [機能]	チェックが付いているかを返す
		// [引数]	nRow	: 行
		//			nCol	: 列
		// [戻値]	true:そのチャンネルは保存する
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		bool IsChecked(int64_t nRow, int nCol) const override
		{
			return IsCheck(nRow, nCol) && m_doc.GetData().GetChannel(static_cast<int>(nRow) - 1).IsSave();
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CSaveChannelEditor::SetText
		// [機能]	編集した値を文書に設定する
		// [引数]	nRow	: 行
		//			nCol	: 列
		//			str		: 入力した文字。保存の列は、空なら保存しない
		// [戻値]	なし
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void SetText(int64_t nRow, int nCol, const wxString& str) override
		{
			if (!IsEditable(nRow, nCol))
			{
				return;
			}
			const int	nCh	= static_cast<int>(nRow) - 1;
			if (nCol == COL_SAVE)
			{
				m_doc.SetChannelSave(nCh, !str.empty());
			}
			else
			{
				// 前置文字か後置文字。変えない側は nullptr
				const wxScopedCharBuffer	utf8	= str.utf8_str();
				m_doc.SetChannelAffix(nCh, nCol == COL_PRE ? utf8.data() : nullptr,
					nCol == COL_POST ? utf8.data() : nullptr);
			}
		}

	private:
		CMuFTDRDoc&	m_doc;	// 文書
	};

	// 保存範囲と保存間隔の欄の見出し(％、データ№、時間の順)
	const char* const	RANGE_UNIT_LABELS[3]	= { "%", "データ№", "時間 sec" };

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	NewText
	// [機能]	文字の部品を作る
	// [引数]	pWnd	: 親ウィンドウ
	//			psz		: 文字(UTF-8)
	//			nStyle	: スタイル
	// [戻値]	作った部品。親が破棄する
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxStaticText* NewText(wxWindow* pWnd, const char* psz, long nStyle = 0)
	{
		return new wxStaticText(pWnd, wxID_ANY, U(psz), wxDefaultPosition, wxDefaultSize, nStyle);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	NewChoice
	// [機能]	先頭を選んだ状態の選択欄を作る
	// [引数]	pWnd	: 親ウィンドウ
	//			nId		: 部品の ID
	//			nWidth	: 幅(ダイアログ単位)
	//			items	: 項目(UTF-8)
	// [戻値]	作った選択欄。親が破棄する
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxChoice* NewChoice(wxWindow* pWnd, int nId, int nWidth, std::initializer_list<const char*> items)
	{
		wxArrayString	astr;
		for (const char* psz : items)
		{
			astr.Add(U(psz));
		}
		wxChoice*	pChoice	= new wxChoice(pWnd, nId, wxDefaultPosition, HsDlu(pWnd, nWidth), astr);
		pChoice->SetSelection(0);
		return pChoice;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsNewFileInfoEditor
// [機能]	ページ1の編集の内容を作る
// [引数]	doc			: 文書
//			bAdvanced	: true:拡張編集モード
// [戻値]	編集の内容。呼び出し元が破棄する
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
IHsTableEditor* HsNewFileInfoEditor(CMuFTDRDoc& doc, const bool& bAdvanced)
{
	return new CFileInfoEditor(doc, bAdvanced);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsNewChannelInfoEditor
// [機能]	ページ2の編集の内容を作る
// [引数]	doc			: 文書
//			bAdvanced	: true:拡張編集モード
// [戻値]	編集の内容。呼び出し元が破棄する
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
IHsTableEditor* HsNewChannelInfoEditor(CMuFTDRDoc& doc, const bool& bAdvanced)
{
	return new CChannelInfoEditor(doc, bAdvanced);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsNewSaveChannelEditor
// [機能]	ページ4の編集の内容を作る
// [引数]	doc	: 文書
// [戻値]	編集の内容。呼び出し元が破棄する
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
IHsTableEditor* HsNewSaveChannelEditor(CMuFTDRDoc& doc)
{
	return new CSaveChannelEditor(doc);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsNewSaveChannelTable
// [機能]	ページ4の表の内容を作る
// [引数]	data	: 対象のデータ
// [戻値]	表の内容。呼び出し元(CTableGrid)が破棄する
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CHsTableText* HsNewSaveChannelTable(const CHsDataMF& data)
{
	return new CSaveChannelTable(data);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSaveInfoPage::CSaveInfoPage
// [機能]	「保存情報」のページの部品を作り、配置する
// [引数]	pParent	: 親ウィンドウ
//			doc		: 文書
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
CSaveInfoPage::CSaveInfoPage(wxWindow* pParent, CMuFTDRDoc& doc)
	: wxPanel(pParent)
	, m_doc(doc)
{
	// 寸法は旧版のダイアログ単位(IDD_DataInfoPage3)
	// ファイル名の欄と、保存範囲、保存間隔、デリミタと保存時間=====================================
	wxSizer*	pPath	= CreatePathRow();
	wxSizer*	pRange	= CreateRangeBox();
	wxSizer*	pStep	= CreateStepBox();
	wxSizer*	pText	= CreateTextOptions();

	// 全体の配置-----------------------------------------------------------------------------------
	wxBoxSizer*	pLower	= new wxBoxSizer(wxHORIZONTAL);
	pLower->Add(pStep, 0, wxRIGHT, HsDlu(this, 2).x);
	pLower->Add(pText, 0, wxTOP, HsDlu(this, -1, 3).y);

	wxBoxSizer*	pBody	= new wxBoxSizer(wxVERTICAL);
	pBody->Add(pPath, 0, wxBOTTOM, HsDlu(this, -1, 4).y);
	pBody->Add(pRange, 0, wxLEFT | wxBOTTOM, HsDlu(this, 2).x);
	pBody->Add(pLower, 0, wxLEFT, HsDlu(this, 2).x);
	wxBoxSizer*	pTop	= new wxBoxSizer(wxVERTICAL);
	pTop->Add(pBody, 0, wxLEFT | wxTOP, HsDlu(this, 7).x);
	SetSizer(pTop);
	BindEvents();
	ShowValues();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSaveInfoPage::CreatePathRow
// [機能]	ファイル名の欄を作る
// [引数]	なし
// [戻値]	並べたサイザー
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxSizer* CSaveInfoPage::CreatePathRow()
{
	// 欄は行ごとに作る(Tab の順は、開始点の3欄の次が終了点)
	wxBoxSizer*	pPath	= new wxBoxSizer(wxHORIZONTAL);
	pPath->Add(NewText(this, "ファイル名", wxALIGN_RIGHT), 0, wxALIGN_CENTRE_VERTICAL | wxRIGHT, HsDlu(this, 2).x);
	m_pTextPath	= new wxTextCtrl(this, ID_TEXT_PATH, wxString(), wxDefaultPosition, wxSize(HsDlu(this, 221).x, -1));
	pPath->Add(m_pTextPath);
	return pPath;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSaveInfoPage::CreateRangeBox
// [機能]	保存範囲の枠と、指定方法、開始点、終了点の欄を作る
// [引数]	なし
// [戻値]	枠のサイザー
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxSizer* CSaveInfoPage::CreateRangeBox()
{
	wxStaticBoxSizer*	pRange		= new wxStaticBoxSizer(wxVERTICAL, this, U("保存範囲"));
	wxStaticBox*		pRangeBox	= pRange->GetStaticBox();
	wxGridBagSizer*		pGrid		= new wxGridBagSizer(HsDlu(this, -1, 2).y, HsDlu(this, 2).x);
	const int			anWidth[3]	= { 36, 54, 54 };
	pGrid->Add(NewText(pRangeBox, "指定方法"), wxGBPosition(1, 0), wxDefaultSpan, wxALIGN_CENTRE_VERTICAL);
	for (int i = 0; i < 3; ++i)
	{
		pGrid->Add(NewText(pRangeBox, RANGE_UNIT_LABELS[i]), wxGBPosition(0, 2 + i), wxDefaultSpan,
			wxALIGN_CENTRE_HORIZONTAL | wxALIGN_BOTTOM);
	}
	m_pRangeMode = NewChoice(pRangeBox, ID_RANGE_MODE, 46, { "全部", "％", "データ№", "時間 sec." });
	pGrid->Add(m_pRangeMode, wxGBPosition(2, 0), wxDefaultSpan, wxALIGN_CENTRE_VERTICAL);
	for (int nTo = 0; nTo < 2; ++nTo)
	{
		pGrid->Add(NewText(pRangeBox, nTo == 0 ? "開始点" : "終了点"), wxGBPosition(1 + nTo, 1), wxDefaultSpan,
			wxALIGN_CENTRE_VERTICAL | wxALIGN_RIGHT | wxLEFT, HsDlu(this, 10).x);
		for (int i = 0; i < 3; ++i)
		{
			const int	n	= nTo * 3 + i;
			pGrid->Add(NewField(pRangeBox, n, ID_FROM + n, i == 1 ? 0 : -1, HsDlu(this, anWidth[i]).x),
				wxGBPosition(1 + nTo, 2 + i));
		}
	}
	pRange->Add(pGrid, 0, wxLEFT | wxRIGHT | wxBOTTOM, HsDlu(this, 4).x);
	pRange->SetMinSize(HsDlu(this, 256).x, -1);
	return pRange;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSaveInfoPage::CreateStepBox
// [機能]	保存間隔の枠と、指定方法、ステップの欄を作る
// [引数]	なし
// [戻値]	枠のサイザー
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxSizer* CSaveInfoPage::CreateStepBox()
{
	wxStaticBoxSizer*	pStep		= new wxStaticBoxSizer(wxVERTICAL, this, U("保存間隔"));
	wxStaticBox*		pStepBox	= pStep->GetStaticBox();
	wxGridBagSizer*		pStepGrid	= new wxGridBagSizer(HsDlu(this, -1, 1).y, HsDlu(this, 2).x);
	pStepGrid->Add(NewText(pStepBox, "指定方法"), wxGBPosition(0, 0), wxDefaultSpan, wxALIGN_BOTTOM);
	for (int i = 0; i < 2; ++i)
	{
		pStepGrid->Add(NewText(pStepBox, RANGE_UNIT_LABELS[i + 1]), wxGBPosition(0, 2 + i), wxDefaultSpan,
			wxALIGN_CENTRE_HORIZONTAL | wxALIGN_BOTTOM);
	}
	m_pStepMode = NewChoice(pStepBox, ID_STEP_MODE, 46, { "データ№", "時間 sec." });
	pStepGrid->Add(m_pStepMode, wxGBPosition(1, 0), wxDefaultSpan, wxALIGN_CENTRE_VERTICAL);
	pStepGrid->Add(NewText(pStepBox, "ステップ"), wxGBPosition(1, 1), wxDefaultSpan,
		wxALIGN_CENTRE_VERTICAL | wxLEFT, HsDlu(this, 2).x);
	pStepGrid->Add(NewField(pStepBox, 6, ID_STEP, 0, HsDlu(this, 36).x), wxGBPosition(1, 2));
	pStepGrid->Add(NewField(pStepBox, 7, ID_STEP + 1, -1, HsDlu(this, 47).x), wxGBPosition(1, 3));
	pStep->Add(pStepGrid, 0, wxLEFT | wxRIGHT | wxBOTTOM, HsDlu(this, 4).x);
	pStep->SetMinSize(HsDlu(this, 168).x, -1);
	return pStep;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSaveInfoPage::CreateTextOptions
// [機能]	デリミタと保存時間の選択を作る
// [引数]	なし
// [戻値]	並べたサイザー
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxSizer* CSaveInfoPage::CreateTextOptions()
{
	// 保存間隔の枠の右に、枠の上端から並べる
	wxFlexGridSizer*	pText	= new wxFlexGridSizer(2, HsDlu(this, -1, 3).y, HsDlu(this, 2).x);
	m_pDelimiter	= NewChoice(this, ID_DELIMITER, 55, { "タブ", "カンマ", "スペース", "セミコロン" });
	m_pStartTime	= NewChoice(this, ID_START_TIME, 55, { "データ通り", "0から" });
	const int	nLabel	= HsFitWidth(this, "保存時間", HsFitWidth(this, "デリミタ", HsDlu(this, 30).x, FromDIP(4)), FromDIP(4));
	wxSize	sizeLabel(nLabel, -1);
	const auto	Centre	= [this, sizeLabel](const char* psz)
	{
		return new wxStaticText(this, wxID_ANY, U(psz), wxDefaultPosition, sizeLabel,
			wxALIGN_CENTRE_HORIZONTAL | wxST_NO_AUTORESIZE);
	};
	pText->Add(Centre("デリミタ"), 0, wxALIGN_CENTRE_VERTICAL);
	pText->Add(m_pDelimiter);
	pText->Add(Centre("保存時間"), 0, wxALIGN_CENTRE_VERTICAL);
	pText->Add(m_pStartTime);
	return pText;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSaveInfoPage::BindEvents
// [機能]	欄と選択の操作のイベントを登録する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSaveInfoPage::BindEvents()
{
	m_pTextPath->Bind(wxEVT_TEXT, [this](wxCommandEvent&) { m_doc.SetTextPath(m_pTextPath->GetValue().utf8_str()); });
	m_pRangeMode->Bind(wxEVT_CHOICE, [this](wxCommandEvent&)
	{
		if (HasData())
		{
			m_doc.SaveRange().SetRangeMode(m_doc.GetData(), static_cast<EHsRangeMode>(m_pRangeMode->GetSelection()));
		}
		ShowValues();
	});
	m_pStepMode->Bind(wxEVT_CHOICE, [this](wxCommandEvent&)
	{
		m_doc.SaveRange().SetStepMode(static_cast<EHsStepMode>(m_pStepMode->GetSelection()));
		ShowValues();
	});
	m_pDelimiter->Bind(wxEVT_CHOICE, [this](wxCommandEvent&) { m_doc.SetDelimiter(m_pDelimiter->GetSelection()); });
	m_pStartTime->Bind(wxEVT_CHOICE, [this](wxCommandEvent&) { m_doc.SetSaveFromZero(m_pStartTime->GetSelection() == 1); });
	for (int i = 0; i < FIELDS; ++i)
	{
		// 数値欄の検査より先に呼ばれるので Skip する
		m_apField[i]->Bind(wxEVT_TEXT, [this, i](wxCommandEvent& event) { event.Skip(); OnFieldText(i); });
		m_apField[i]->Bind(wxEVT_TEXT_ENTER, [this, i](wxCommandEvent&) { Commit(i); });
		m_apField[i]->Bind(wxEVT_KILL_FOCUS, [this, i](wxFocusEvent& event) { event.Skip(); Commit(i); });
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSaveInfoPage::NewField
// [機能]	数値の欄と上下ボタンを作る
// [引数]	pParent		: 親ウィンドウ
//			i			: 欄の番号(0～5:範囲、6と7:間隔)
//			nId			: 欄の部品の ID
//			nDecimal	: 0:整数、-1:実数
//			nWidth		: 欄と上下ボタンを合わせた幅 [pixel]
// [戻値]	欄とボタンの並び
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
wxSizer* CSaveInfoPage::NewField(wxWindow* pParent, int i, wxWindowID nId, int nDecimal, int nWidth)
{
	const int	nSpin	= wxSystemSettings::GetMetric(wxSYS_VSCROLL_X, this);
	m_apField[i] = new CHsNumberText(pParent, nId, nDecimal, wxSize(nWidth - nSpin, -1),
		wxTE_RIGHT | wxTE_PROCESS_ENTER);
	const int	nHeight	= m_apField[i]->GetBestSize().y;
	m_apSpin[i] = new wxSpinButton(pParent, ID_SPIN + i, wxDefaultPosition, wxSize(nSpin, nHeight), wxSP_VERTICAL);
	m_apSpin[i]->SetRange(-1000000, 1000000);		// 位置は使わない
	m_apSpin[i]->Bind(wxEVT_SPIN_UP, [this, i](wxSpinEvent&) { Spin(i, 1); });
	m_apSpin[i]->Bind(wxEVT_SPIN_DOWN, [this, i](wxSpinEvent&) { Spin(i, -1); });
	wxBoxSizer*	pSizer	= new wxBoxSizer(wxHORIZONTAL);
	pSizer->Add(m_apField[i]);
	pSizer->Add(m_apSpin[i]);
	return pSizer;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSaveInfoPage::Spin
// [機能]	上下ボタンで、欄の値を増減して確定する
// [引数]	i		: 欄の番号
//			nDelta	: 増減する値
// [戻値]	なし
// [備考]	欄の範囲は CHsNumberText が守る
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSaveInfoPage::Spin(int i, int nDelta)
{
	if (HasData() && m_apField[i]->IsEnabled())
	{
		m_apField[i]->SetNumber(m_apField[i]->GetNumber() + nDelta);
		Commit(i);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSaveInfoPage::OnShown
// [機能]	ページを表示するときに、保存範囲を再計算して表示する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSaveInfoPage::OnShown()
{
	if (HasData())
	{
		m_doc.SaveRange().Refresh(m_doc.GetData());
	}
	ShowValues();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSaveInfoPage::OnFieldText
// [機能]	範囲の欄の入力中に、他の単位の欄の表示を換算する
// [引数]	i	: 欄の番号
// [戻値]	なし
// [備考]	旧版と同じく、入力中も他の列の表示を換算する。文書の値は欄の確定で変える
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSaveInfoPage::OnFieldText(int i)
{
	if (!HasData() || i >= 6)
	{
		return;
	}
	// 文書の値は変えないように、写しで換算する-----------------------------------------------------
	CHsSaveRange				range	= m_doc.SaveRange();
	const CHsString				text	= m_apField[i]->GetValue().utf8_str().data();
	if (i < 3)
	{
		range.SetFrom(m_doc.GetData(), text);
	}
	else
	{
		range.SetTo(m_doc.GetData(), text);
	}
	ShowRange(range, i);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSaveInfoPage::Commit
// [機能]	欄の内容を文書に確定する
// [引数]	i	: 欄の番号
// [戻値]	なし
// [備考]	表示した内容から変わっていなければ何もしない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSaveInfoPage::Commit(int i)
{
	if (IsBeingDeleted() || !HasData() || m_apField[i]->GetValue() == m_astrShown[i])
	{
		return;
	}
	const CHsString				text	= m_apField[i]->GetValue().utf8_str().data();
	CHsSaveRange&				range	= m_doc.SaveRange();
	// 開始点、終了点、間隔のどれかに設定する-------------------------------------------------------
	if (i < 3)
	{
		range.SetFrom(m_doc.GetData(), text);
	}
	else if (i < 6)
	{
		range.SetTo(m_doc.GetData(), text);
	}
	else
	{
		range.SetStepText(m_doc.GetData(), text);
	}
	ShowValues();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSaveInfoPage::CommitPending
// [機能]	使える欄の、入力中の内容を全部確定する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSaveInfoPage::CommitPending()
{
	for (int i = 0; i < FIELDS; ++i)
	{
		if (m_apField[i]->IsEnabled())
		{
			Commit(i);
		}
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSaveInfoPage::ShowRange
// [機能]	保存範囲を、開始点と終了点の欄に表示する
// [引数]	range	: 表示する保存範囲
//			nSkip	: 書き換えない欄の番号。-1 は全部を書き換える
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSaveInfoPage::ShowRange(const CHsSaveRange& range, int nSkip)
{
	for (int i = 0; i < 6; ++i)
	{
		if (i == nSkip)
		{
			continue;
		}
		const EHsRangeUnit	eUnit	= static_cast<EHsRangeUnit>(i % 3);
		m_astrShown[i] = !HasData() ? wxString()
			: ToWx(i < 3 ? range.GetFromText(m_doc.GetData(), eUnit) : range.GetToText(m_doc.GetData(), eUnit));
		m_apField[i]->ChangeValue(m_astrShown[i]);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CSaveInfoPage::ShowValues
// [機能]	文書の内容を欄に表示し、欄の可否と範囲を設定する
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CSaveInfoPage::ShowValues()
{
	const CHsSaveRange&	range	= m_doc.SaveRange();
	const bool			bData	= HasData();
	const wxString		strPath	= ToWx(m_doc.GetTextPath());
	// ファイル名と選択の欄-------------------------------------------------------------------------
	if (m_pTextPath->GetValue() != strPath)
	{
		m_pTextPath->ChangeValue(strPath);
	}
	m_pRangeMode->SetSelection(static_cast<int>(range.GetRangeMode()));
	m_pStepMode->SetSelection(static_cast<int>(range.GetStepMode()));
	m_pDelimiter->SetSelection(m_doc.GetDelimiter());
	m_pStartTime->SetSelection(m_doc.IsSaveFromZero() ? 1 : 0);
	// 範囲と間隔の欄-------------------------------------------------------------------------------
	ShowRange(range, -1);
	for (int i = 0; i < 2; ++i)
	{
		m_astrShown[6 + i] = bData ? ToWx(range.GetStepText(static_cast<EHsStepMode>(i))) : wxString();
		m_apField[6 + i]->ChangeValue(m_astrShown[6 + i]);
		m_apField[6 + i]->Enable(bData && static_cast<int>(range.GetStepMode()) == i);
		m_apSpin[6 + i]->Enable(m_apField[6 + i]->IsEnabled());
	}
	// 欄の範囲。上限が効くのは開始と％の終了だけ(旧版と同じ)
	for (int i = 0; i < 3; ++i)
	{
		double	dFrom	= 0.0;
		double	dTo		= 0.0;
		m_astrShown[i].ToDouble(&dFrom);
		m_astrShown[3 + i].ToDouble(&dTo);
		m_apField[i]->SetRange(0.0, dTo);
		m_apField[3 + i]->SetRange(dFrom, i == 0 ? 100.0 : 0.0);
		const bool	bEnable	= bData && range.IsUnitEnabled(static_cast<EHsRangeUnit>(i));
		m_apField[i]->Enable(bEnable);
		m_apField[3 + i]->Enable(bEnable);
		m_apSpin[i]->Enable(bEnable);
		m_apSpin[3 + i]->Enable(bEnable);
	}
}
