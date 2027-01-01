//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（画面）
//	ファイル名	:	CommandBar.cpp
//	目的		:	旧版のツールバーと、メニューのアイコン、説明文。画像は旧版の res の2つを埋め込んで使う
//	作成		:	2026/12/24	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "CommandBar.h"

#include <wx/bmpbndl.h>
#include <wx/frame.h>
#include <wx/image.h>
#include <wx/math.h>
#include <wx/menu.h>
#include <wx/toolbar.h>

#include "CommandIds.h"
#include "platform/HsPlatformApp.h"

namespace
{
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	アイコン1つの大きさ [ピクセル]
	//-----------------------------------------------------------------------------------------------------------------
	constexpr int	ICON_WIDTH	= 16;
	constexpr int	ICON_HEIGHT	= 15;

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	アイコンを取り出す画像
	//-----------------------------------------------------------------------------------------------------------------
	enum EImage
	{
		IMAGE_NONE,			// アイコンなし
		IMAGE_TOOLBAR,		// Toolbar.bmp
		IMAGE_MENU,			// mainfram.bmp。ツールバーにないメニューの項目
	};

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	コマンドごとのアイコンと説明文
	//-----------------------------------------------------------------------------------------------------------------
	struct SCommand
	{
		int			nId;		// コマンドのID
		EImage		eImage;		// 取り出す画像
		int			nIndex;		// 画像の中の番号(0から)
		const char*	pszHelp;	// ステータスバーの説明(UTF-8)。旧版の文字列テーブル
		const char*	pszTip;		// ツールバーの吹き出し
	};

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	コマンドの表。説明文は旧版の文字列テーブル
	//-----------------------------------------------------------------------------------------------------------------
	constexpr SCommand	COMMANDS[]	=
	{
		{ wxID_EXIT,				IMAGE_TOOLBAR, 0,	"ｱﾌﾟﾘｹｰｼｮﾝを終了し、ﾌｧｲﾙの保存を指示", "終了" },
		{ wxID_OPEN,				IMAGE_TOOLBAR, 1,	"既存のﾌｧｲﾙを開く", "開く" },
		{ ID_FILE_REOPEN,			IMAGE_TOOLBAR, 2,	"現在のファイルを再度開く.", "再読込" },
		{ wxID_SAVE,				IMAGE_TOOLBAR, 3,	"作業中のﾌｧｲﾙを保存", "保存" },
		{ wxID_SAVEAS,				IMAGE_TOOLBAR, 4,	"作業中のﾌｧｲﾙに名前を付けて保存", "名前をつけて保存" },
		{ ID_VIEW_INFO,				IMAGE_TOOLBAR, 5,	"情報表示ウインドウを表示する", "情報表示" },
		{ ID_VIEW_GRAPH,			IMAGE_TOOLBAR, 6,	"グラフ表示ウインドウを表示する", "グラフ表示" },
		{ ID_VIEW_RESULT,			IMAGE_TOOLBAR, 7,	"結果表示ウインドウを表示する", "結果表示" },
		{ ID_VIEW_GRAPH_EXT,		IMAGE_TOOLBAR, 8,	"詳細グラフ表示ウインドウを表示する", "詳細グラフ表示" },
		{ ID_VIEW_GRAPH_LINE_EXT,	IMAGE_TOOLBAR, 9,	"読み取り線を基点とした詳細グラフ表示ウインドウを表示する",
														"読み取り線基点詳細グラフ表示" },
		{ ID_VIEW_GRAPH_DUAL,		IMAGE_TOOLBAR, 10,	"グラフ２面表示ウインドウを表示する", "グラフ２面表示" },
		{ ID_VIEW_SETUP,			IMAGE_TOOLBAR, 11,	"グラフ表示条件の設定", "グラフ表示条件" },
		{ ID_VIEW_ALL,				IMAGE_TOOLBAR, 12,	"グラフ表示で全域を表示", "全域表示" },
		{ ID_LINE_ADD,				IMAGE_TOOLBAR, 13,	"読み取り線を追加", "読取り線追加" },
		{ ID_LINE_DELETE_ALL,		IMAGE_TOOLBAR, 14,	"読み取り線をすべて削除する", "読み取り線全削除" },
		{ ID_AUTOLINE,				IMAGE_TOOLBAR, 15,	"読み取り線を閾値条件にしたがって自動追加", "読み取り線を自動追加" },
		{ ID_AUTOLINE_MULTI,		IMAGE_TOOLBAR, 16,	"読み取り線を連続自動追加", "読み取り線を連続自動追加" },
		{ ID_AUTOLINE_VALUE,		IMAGE_TOOLBAR, 17,	"読み取り線を指定値の前後に自動追加", "読み取り線を指定値自動追加" },
		{ ID_LINE_JUMP_LEFT,		IMAGE_TOOLBAR, 18,	"読み取り線移動設定を画面先頭に", "読み取り線移動を画面先頭" },
		{ ID_LINE_JUMP_CENTER,		IMAGE_TOOLBAR, 19,	"読み取り線移動設定を画面中央に", "読み取り線移動を画面中央" },
		{ ID_LINE_JUMP_RIGHT,		IMAGE_TOOLBAR, 20,	"読み取り線移動設定を画面後端に", "読み取り線移動を画面後端" },
		{ ID_LINE_PREV,				IMAGE_TOOLBAR, 21,	"前の読みとり線を表示する", "前の読みとり線へ" },
		{ ID_LINE_NEXT,				IMAGE_TOOLBAR, 22,	"次の読みとり線を表示する", "次の読みとり線へ" },
		{ ID_FORMULA_RUN,			IMAGE_TOOLBAR, 23,	"演算処理", "演算処理" },
		{ ID_STAT_ALTERNATE,		IMAGE_TOOLBAR, 24,	"読み取り線間統計処理を交互に行う", "読み取り線間統計処理を交互に" },
		{ ID_STAT,					IMAGE_TOOLBAR, 25,	"指定範囲の平均値などを調べる", "統計処理" },
		{ ID_STAT_BETWEEN,			IMAGE_TOOLBAR, 26,	"読み取り線間の平均値などを調べる", "読み取り線間統計処理" },
		{ ID_MULTI_RUN,				IMAGE_TOOLBAR, 27,	"複数区間解析を実施する", "複数区間解析" },
		{ wxID_COPY,				IMAGE_TOOLBAR, 28,	"選択範囲をｺﾋﾟｰしてｸﾘｯﾌﾟﾎﾞｰﾄﾞに保存", "ｺﾋﾟ-" },
		{ ID_COPY_ALL,				IMAGE_TOOLBAR, 29,	"全ての表をｺﾋﾟｰしてｸﾘｯﾌﾟﾎﾞｰﾄﾞに保存", "全ｺﾋﾟ-" },
		{ ID_COPY_STAT,				IMAGE_TOOLBAR, 30,	"全ての統計データをｺﾋﾟｰしてｸﾘｯﾌﾟﾎﾞｰﾄﾞに保存", "統計データ全ｺﾋﾟ-" },
		{ ID_COPY_PICTURE,			IMAGE_TOOLBAR, 31,	"表示されているグラフを図としてクリップボードにコピー", "図としてコピー" },
		{ ID_PRINT_PREVIEW,			IMAGE_TOOLBAR, 32,	"ﾌﾙｽｸﾘｰﾝで表示", "印刷ﾌﾟﾚﾋﾞｭｰ" },
		{ ID_PRINT,					IMAGE_TOOLBAR, 33,	"作業中のﾌｧｲﾙを印刷", "印刷" },
		{ wxID_ABOUT,				IMAGE_TOOLBAR, 34,	"ﾌﾟﾛｸﾞﾗﾑの情報、ﾊﾞｰｼﾞｮﾝそして著作権を表示", "ﾊﾞｰｼﾞｮﾝ情報" },
		{ ID_EXT_SAVE_SVG,			IMAGE_TOOLBAR, 35,	"詳細グラフを SVG のファイルに保存する", "SVGとして保存" },
		{ ID_VIEW_SEISMIC,			IMAGE_TOOLBAR, 36,	"地震波形の図を表示する", "地震波形表示" },
		{ ID_VIEW_GRAPH_COLUMNS,	IMAGE_TOOLBAR, 37,	"地震の観測点を横に分けて表示する", "グラフ横分割" },
		{ ID_SAVE_TEXT,				IMAGE_MENU, 5,		"変換を実行しテキストファイルで保存する", "" },

		{ ID_FORCE_COPY,			IMAGE_NONE, 0,		"コピーしてから開く", "" },
		{ ID_TEXT_CFG,				IMAGE_NONE, 0,		"テキストのファイルを読むための設定を作る", "" },
		{ ID_SINGLE_RUNNING,		IMAGE_NONE, 0,		"MuFTDR2を複数起動しない", "" },
		{ ID_SAVE_DISPLAY,			IMAGE_NONE, 0,		"作業中のﾌｧｲﾙに名前を付けて保存", "" },
		{ ID_BATCH_CONVERT,			IMAGE_NONE, 0,		"複数ファイルを任意の形式で保存する", "" },
		{ ID_BATCH_PICKUP,			IMAGE_NONE, 0,		"一括データ抽出", "" },
		{ ID_BATCH_CUT,				IMAGE_NONE, 0,		"一括データ部分抽出", "" },
		{ ID_MARGE_FILE,			IMAGE_NONE, 0,		"ファイルをマージする", "" },
		{ ID_APPEND_FILE,			IMAGE_NONE, 0,		"ファイルを追加する", "" },
		{ ID_APPEND_FILES,			IMAGE_NONE, 0,		"一括してファイルを追加する", "" },
		{ ID_APPEND_BY_TIME,		IMAGE_NONE, 0,		"開始日時を合わせて、複数のファイルを1つにまとめる", "" },
		{ ID_PRINT_SETUP,			IMAGE_NONE, 0,		"ﾌﾟﾘﾝﾀ/印刷設定の変更", "" },
		{ ID_PRINT_ALL,				IMAGE_NONE, 0,		"現在表示されている幅で全データを印刷する", "" },
		{ ID_INCLUDE_FIXED,			IMAGE_NONE, 0,		"コピーするデータに行列名を含むかどうか変更する", "" },
		{ wxID_PASTE,				IMAGE_NONE, 0,		"ｸﾘｯﾌﾟﾎﾞｰﾄﾞの内容を貼り付け", "" },
		{ ID_ADVANCED_EDIT,			IMAGE_NONE, 0,		"強制編集機能", "" },
		{ ID_LINE_ADD_MULTI,		IMAGE_NONE, 0,		"読み取り線を等間隔で追加する", "" },
		{ ID_LINE_JUMP_SETUP,		IMAGE_NONE, 0,		"読み取り線移動設定", "" },
		{ ID_LINE_SAVE,				IMAGE_NONE, 0,		"読み取り線保存", "" },
		{ ID_LINE_OPEN,				IMAGE_NONE, 0,		"読み取り線を開く", "" },
		{ ID_LINE_DELETE,			IMAGE_NONE, 0,		"読み取り線を削除する", "" },
		{ ID_CLIP_DATA,				IMAGE_NONE, 0,		"指定された点からデータをクリップする", "" },
		{ ID_STAT_RANGE,			IMAGE_NONE, 0,		"表示範囲において等間隔で統計処理を行う", "" },
		{ ID_FILTER,				IMAGE_NONE, 0,		"フィルタリング", "" },
		{ ID_FILTER_OPEN,			IMAGE_NONE, 0,		"フィルター設定を開く", "" },
		{ ID_FILTER_SETUP,			IMAGE_NONE, 0,		"フィルター設定を編集", "" },
		{ ID_FILTER_RUN,			IMAGE_NONE, 0,		"フィルター設定の条件を順に実行", "" },
		{ ID_FILTER_ON_LOAD,		IMAGE_NONE, 0,		"データを読み込んだときに、フィルター設定を自動で実行", "" },
		{ ID_HIST2D,				IMAGE_NONE, 0,		"２次元頻度解析を行う", "" },
		{ ID_SPECTRUM,				IMAGE_NONE, 0,		"表示している線のスペクトルを表示する", "" },
		{ ID_EVENT_LIST,			IMAGE_NONE, 0,		"記録の中の区間を一覧にする", "" },
		{ ID_EVENT_PREV,			IMAGE_NONE, 0,		"グラフを前のイベントへ移す", "" },
		{ ID_EVENT_NEXT,			IMAGE_NONE, 0,		"グラフを次のイベントへ移す", "" },
		{ ID_FORMULA_OPEN,			IMAGE_NONE, 0,		"演算処理設定を開く", "" },
		{ ID_FORMULA_SETUP,			IMAGE_NONE, 0,		"演算処理設定", "" },
		{ ID_FORMULA_RECALC,		IMAGE_NONE, 0,		"読み込み時に再計算", "" },
		{ ID_FORMULA_IN_RANGE,		IMAGE_NONE, 0,		"表示範囲のみ演算", "" },
		{ ID_MULTI_OPEN,			IMAGE_NONE, 0,		"複数区間解析条件を開く", "" },
		{ ID_MULTI_EDIT,			IMAGE_NONE, 0,		"複数区間解析条件を編集する", "" },
		{ ID_INTEG_OPEN,			IMAGE_NONE, 0,		"積算条件を開く", "" },
		{ ID_INTEG_CLOSE,			IMAGE_NONE, 0,		"積算条件を閉じる", "" },
		{ ID_INTEG_RUN,				IMAGE_NONE, 0,		"積算計算を実行する", "" },
		{ ID_CLIP_RANGE,			IMAGE_NONE, 0,		"現在表示範囲をクリップする", "" },
		{ ID_SET_SAVE_RANGE,		IMAGE_NONE, 0,		"現在表示範囲を保存設定", "" },
		{ ID_DELETE_RANGE,			IMAGE_NONE, 0,		"現在表示範囲を削除", "" },
		{ ID_ADD_BLANK,				IMAGE_NONE, 0,		"指定個数のブランクデータを追加する", "" },
		{ ID_ADD_CHANNEL,			IMAGE_NONE, 0,		"データチャンネルを追加する", "" },
		{ ID_REMOVE_NODATA,			IMAGE_NONE, 0,		"欠測データ除去", "" },
		{ ID_CHANNEL_EXT,			IMAGE_NONE, 0,		"チャンネルの拡張情報を表示、編集する", "" },
		{ ID_VIEW_TOOLBAR,			IMAGE_NONE, 0,		"ﾂｰﾙ ﾊﾞｰの表示/非表示", "" },
		{ ID_VIEW_STATUSBAR,		IMAGE_NONE, 0,		"ｽﾃｰﾀｽ ﾊﾞｰの表示/非表示", "" },
		{ ID_LIMIT_SETUP,			IMAGE_NONE, 0,		"グラフ表示制限を設定する", "" },
		{ ID_VIEW_PREVIOUS,			IMAGE_NONE, 0,		"グラフ表示で前の表示範囲に戻す", "" },
		{ ID_VIEW_LOCK_SCALE,		IMAGE_NONE, 0,		"グラフのX、Y軸を変えない", "" },
		{ ID_VIEW_AUTOSCALE,		IMAGE_NONE, 0,		"オートスケール", "" },
		{ ID_VIEW_HORIZONTAL,		IMAGE_NONE, 0,		"データ横表示", "" },
		{ ID_VIEW_SHOW_SELECTED,	IMAGE_NONE, 0,		"統計データで表示データを選択する", "" },
		{ ID_DISPCH_SETUP,			IMAGE_NONE, 0,		"数値表示データ設定", "" },
		{ ID_VIEW_IGNORE_DELAY,		IMAGE_NONE, 0,		"遅れ時間を無視", "" },
		{ ID_HELP_MANUAL,			IMAGE_NONE, 0,		"ヘルプを表示する", "" },
		{ ID_PLUGIN_INFO,			IMAGE_NONE, 0,		"プラグイン情報を表示する", "" },
	};

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	履歴の種類ごとの説明(EHsHistory の順)
	//-----------------------------------------------------------------------------------------------------------------
	constexpr const char*	HISTORY_HELP[HISTORY_COUNT]	=
	{
		"指定のﾌｧｲﾙを開く",
		"過去に設定したグラフ設定に切り替える",
		"過去に設定した設定に切り替える",
		"過去に設定したグラフ表示制限設定に切り替える",
		"過去に設定した計算設定に切り替える",
		"過去に設定した読み取り線自動追加設定に切り替える",
		"過去に設定した読み取り線連続自動追加設定に切り替える",
		"過去に設定した読み取り線自動追加設定に切り替える",
		"過去に設定したグラフ設定に切り替える",
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FindCommand
	// [機能]	コマンドの表から、IDの項目を探す
	// [引数]	nId	: コマンドのID
	// [戻値]	見つけた項目。なければ nullptr
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	const SCommand* FindCommand(int nId)
	{
		for (const SCommand& cmd : COMMANDS)
		{
			if (cmd.nId == nId)
			{
				return &cmd;
			}
		}
		return nullptr;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	LoadIcon
	// [機能]	埋め込んだ画像の横に並ぶアイコンの1つを取り出して、透過を設定する
	// [引数]	eImage	: 取り出す画像
	//			nIndex	: 画像の中の番号(0から)
	// [戻値]	アイコン。灰色(192,192,192)は透過
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxImage LoadIcon(EImage eImage, int nIndex)
	{
		static const wxImage	s_toolbar	= HsPlatformResourceImage("hsToolbar");
		static const wxImage	s_menu		= HsPlatformResourceImage("hsMenuImage");
		const wxImage&			strip		= eImage == IMAGE_MENU ? s_menu : s_toolbar;
		wxImage	image	= strip.GetSubImage(wxRect(nIndex * ICON_WIDTH, 0, ICON_WIDTH, ICON_HEIGHT));
		// 読み込んだ時点でマスクがあれば、灰色は別の色に置き換わっている
		if (!image.HasMask())
		{
			image.SetMaskColour(192, 192, 192);
		}
		image.InitAlpha();
		return image;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Pressed
	// [機能]	選択中の項目のアイコンを作る
	// [引数]	icon	: 元のアイコン
	// [戻値]	明るい地と影の枠を付けたアイコン
	// [備考]	旧版の押し込んだ表示の代わり
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	[[maybe_unused]] wxImage Pressed(const wxImage& icon)		// 使うのは Windows だけ
	{
		wxImage	image	= icon.Copy();
		for (int y = 0; y < ICON_HEIGHT; ++y)
		{
			for (int x = 0; x < ICON_WIDTH; ++x)
			{
				// 上と左の端は影の色、透明な点は明るい地にする(下と右の端は白)
				const bool	bDark	= x == 0 || y == 0;
				const bool	bLight	= x == ICON_WIDTH - 1 || y == ICON_HEIGHT - 1;
				if (bDark || image.GetAlpha(x, y) == 0)
				{
					const unsigned char	n	= bDark ? 100 : bLight ? 255 : 220;
					image.SetRGB(x, y, n, n, n);
					image.SetAlpha(x, y, 255);
				}
			}
		}
		return image;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Disabled
	// [機能]	使えないボタンのアイコンを作る
	// [引数]	icon	: 元のアイコン
	// [戻値]	薄い灰色にしたアイコン
	// [備考]	Windowsの自動の変換は黒に近い灰色になり、使えるボタンと見分けにくいので、明るさの差を残した薄い灰色にする
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxImage Disabled(const wxImage& icon)
	{
		constexpr int	DARKEST = 150, LIGHTEST = 235;
		wxImage	image	= icon.Copy();
		for (int y = 0; y < image.GetHeight(); ++y)
		{
			for (int x = 0; x < image.GetWidth(); ++x)
			{
				// 輝度を求めて、DARKEST から LIGHTEST の灰色にする
				const int	nLuma	= (image.GetRed(x, y) * 299 + image.GetGreen(x, y) * 587 + image.GetBlue(x, y) * 114) / 1000;
				const unsigned char	n	= static_cast<unsigned char>(DARKEST + (LIGHTEST - DARKEST) * nLuma / 255);
				image.SetRGB(x, y, n, n, n);
			}
		}
		return image;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	CPixelBundleクラスの宣言、アイコンを表示倍率に合わせて、ぼかさずに拡大する
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CPixelBundle : public wxBitmapBundleImpl
	{
	public:
		// image は元の大きさのアイコン
		explicit CPixelBundle(const wxImage& image) : m_image(image) {}

		// 元の大きさ
		wxSize GetDefaultSize() const override
		{
			return wxSize(ICON_WIDTH, ICON_HEIGHT);
		}
		// 倍率に合わせた大きさ
		wxSize GetPreferredBitmapSizeAtScale(double dScale) const override
		{
			return wxSize(wxRound(ICON_WIDTH * dScale), wxRound(ICON_HEIGHT * dScale));
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CPixelBundle::GetBitmap
		// [機能]	指定の大きさのビットマップを返す
		// [引数]	size	: 大きさ [ピクセル]
		// [戻値]	ビットマップ。元の大きさと違えば、最近傍で拡大する
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		wxBitmap GetBitmap(const wxSize& size) override
		{
			return wxBitmap(size == GetDefaultSize() ? m_image
				: m_image.Scale(size.x, size.y, wxIMAGE_QUALITY_NEAREST));
		}

	private:
		wxImage	m_image;	// 元の大きさのアイコン
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Bundle
	// [機能]	画像を、拡大の方法を持つ wxBitmapBundle にする
	// [引数]	image	: 元の大きさのアイコン
	// [戻値]	作った wxBitmapBundle
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxBitmapBundle Bundle(const wxImage& image)
	{
		return wxBitmapBundle::FromImpl(new CPixelBundle(image));		// 参照の数で破棄される
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsCreateToolBar
// [機能]	ツールバーを作る
// [引数]	frame	: ツールバーを付けるウィンドウ
// [戻値]	なし
// [備考]	IDはメニューと同じで、有効/無効とチェックはメニューと同じ処理で決まる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void HsCreateToolBar(wxFrame& frame)
{
	// ボタンの並び=================================================================================
	// 旧版の IDR_MAINFRAME の並び。0 は区切り
	static const int	anId[]	=
	{
		wxID_EXIT, 0,
		wxID_OPEN, ID_FILE_REOPEN, 0,
		wxID_SAVE, wxID_SAVEAS, ID_EXT_SAVE_SVG, 0,
		ID_VIEW_INFO, ID_VIEW_GRAPH, ID_VIEW_RESULT, ID_VIEW_GRAPH_EXT, ID_VIEW_GRAPH_LINE_EXT, ID_VIEW_GRAPH_DUAL,
		ID_VIEW_GRAPH_COLUMNS, ID_VIEW_SEISMIC, ID_VIEW_SETUP, 0,
		ID_VIEW_ALL, 0,
		ID_LINE_ADD, ID_LINE_DELETE_ALL, ID_AUTOLINE, ID_AUTOLINE_MULTI, ID_AUTOLINE_VALUE,
		ID_LINE_JUMP_LEFT, ID_LINE_JUMP_CENTER, ID_LINE_JUMP_RIGHT, ID_LINE_PREV, ID_LINE_NEXT, 0,
		ID_FORMULA_RUN, ID_STAT_ALTERNATE, ID_STAT, ID_STAT_BETWEEN, ID_MULTI_RUN, 0,
		wxID_COPY, ID_COPY_ALL, ID_COPY_STAT, ID_COPY_PICTURE, 0,
		ID_PRINT_PREVIEW, ID_PRINT, wxID_ABOUT,
	};
	// ボタンと区切りを加える=======================================================================
	wxToolBar*	pBar	= frame.CreateToolBar(wxTB_HORIZONTAL | wxTB_FLAT);
	for (const int nId : anId)
	{
		if (nId == 0)
		{
			pBar->AddSeparator();
			continue;
		}
		const SCommand*	pCmd	= FindCommand(nId);
		wxASSERT(pCmd && pCmd->eImage == IMAGE_TOOLBAR);
		// 読み取り線の移動先、交互の統計、表示の切り替えは、チェックのボタンにする
		const bool	bCheck	= (nId >= ID_LINE_JUMP_LEFT && nId <= ID_LINE_JUMP_RIGHT) || nId == ID_STAT_ALTERNATE
			|| nId == ID_VIEW_INFO || nId == ID_VIEW_GRAPH || nId == ID_VIEW_RESULT || nId == ID_VIEW_GRAPH_EXT
			|| nId == ID_VIEW_GRAPH_LINE_EXT || nId == ID_VIEW_GRAPH_DUAL || nId == ID_VIEW_GRAPH_COLUMNS
			|| nId == ID_VIEW_SEISMIC;
		const wxImage	icon	= LoadIcon(pCmd->eImage, pCmd->nIndex);
		pBar->AddTool(nId, wxString(), Bundle(icon), Bundle(Disabled(icon)),
			bCheck ? wxITEM_CHECK : wxITEM_NORMAL, wxString::FromUTF8(pCmd->pszTip), wxString::FromUTF8(pCmd->pszHelp));
	}
	HsPlatformCompactToolBar(*pBar);
	pBar->Realize();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsDecorateMenu
// [機能]	メニューの項目に、アイコンと説明文を付ける
// [引数]	menu	: 対象のメニュー。サブメニューも含む
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void HsDecorateMenu(wxMenu& menu)
{
	for (size_t nPos = 0; nPos < menu.GetMenuItemCount(); ++nPos)
	{
		wxMenuItem*	pItem	= menu.FindItemByPosition(nPos);
		if (pItem->IsSubMenu())
		{
			HsDecorateMenu(*pItem->GetSubMenu());
			continue;
		}
		const int	nId	= pItem->GetId();
		// 履歴の項目は、IDの範囲から種類を求める
		if (const int eKind = HsHistoryKind(nId); eKind >= 0)
		{
			pItem->SetHelp(wxString::FromUTF8(HISTORY_HELP[eKind]));
			continue;
		}
		const SCommand*	pCmd	= pItem->IsSeparator() ? nullptr : FindCommand(nId);
		if (!pCmd)
		{
			continue;
		}
		// 説明文とアイコンを付ける=================================================================
		pItem->SetHelp(wxString::FromUTF8(pCmd->pszHelp));
		if (pCmd->eImage == IMAGE_NONE)
		{
			continue;
		}
		const wxImage	icon	= LoadIcon(pCmd->eImage, pCmd->nIndex);
		// チェックできる項目は、選択中と未選択のアイコンを分ける(Windowsのみ)
		if (!pItem->IsCheckable())
		{
#ifdef __WXGTK__
			// GTK では、メニューに加える前に付けたアイコンだけが出るので、入れ直す
			menu.Remove(pItem);
			pItem->SetBitmap(Bundle(icon));
			menu.Insert(nPos, pItem);
#else
			pItem->SetBitmap(Bundle(icon));
#endif
		}
#ifdef __WXMSW__
		else
		{
			pItem->SetBitmaps(Bundle(Pressed(icon)), Bundle(icon));
		}
#endif
	}
}
