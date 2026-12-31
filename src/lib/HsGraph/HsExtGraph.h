#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsExtGraph.h
//	目的		:	詳細グラフ(旧 ExtGraphView と HsGraph)の設定、.grp の読み書き、配置と描画命令の計算。
//					描画そのものは IHsExtGraphCanvas が行う。
//					長さは .grp と同じく 0.01mm、画素は用紙の左上を原点とする
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include "lib/HsMeas/HsDataMF.h"
#include "lib/HsMeas/HsReadLine.h"
#include "lib/HsMisc/HsProfile.h"
#include "lib/base/HsArray.h"
#include "lib/base/HsString.h"

inline constexpr int	HS_EXT_MAX_LAYERS	= 100;		// これを超える層は読まない
inline constexpr int	HS_EXT_MAX_SERIES	= 1000;		// これを超える系列は読まない
inline constexpr int	HS_EXT_PAPERS		= 4;		// 用紙の種類(A4 横、A4 縦、レター横、レター縦)
// 軸の数値の形式(.grp の Tick Format)
inline constexpr int	HS_EXT_TICK_STANDARD	= 0;	// 旧版と同じ
inline constexpr int	HS_EXT_TICK_FIXED		= 1;	// 軸の中で桁をそろえる
inline constexpr int	HS_EXT_TICK_EXPONENT	= 2;	// 指数。軸の中で指数もそろえる

//---------------------------------------------------------------------------------------------------------------------
//	目的:	表示の種類
//---------------------------------------------------------------------------------------------------------------------
inline constexpr int	HS_EXT_VIEW_NORMAL		= 0;	// 詳細グラフ。起点は通常グラフの表示開始位置
inline constexpr int	HS_EXT_VIEW_READLINE	= 1;	// 読取り線詳細グラフ。起点は系列ごとの読み取り線

//---------------------------------------------------------------------------------------------------------------------
//	目的:	書体の指定
//			Windows の LOGFONT の14欄。nHeight は 1/10 ポイントで、正はセルの高さ、負は文字の高さ
//---------------------------------------------------------------------------------------------------------------------
struct CHsGraphFont
{
	int			nHeight			= 0;		// 文字の高さ [1/10 ポイント]
	int			nWidth			= 0;		// 文字の幅
	int			nEscapement		= 0;		// 文字の並びの角度 [0.1度]
	int			nOrientation	= 0;		// 文字の角度 [0.1度]
	int			nWeight			= 400;		// 太さ(400 が標準)
	uint8_t		byItalic		= 0;		// 斜体
	uint8_t		byUnderline		= 0;		// 下線
	uint8_t		byStrikeOut		= 0;		// 取消し線
	uint8_t		byCharSet		= 1;		// DEFAULT_CHARSET
	uint8_t		byOutPrecision	= 0;		// 出力の精度
	uint8_t		byClipPrecision	= 0;		// 切抜きの精度
	uint8_t		byQuality		= 0;		// 品質
	uint8_t		byPitchAndFamily	= 0;	// ピッチと書体の系統
	CHsString	strFace;					// 書体名
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	軸1本の設定
//			線の太さ、目盛の長さ、色は全軸で共通なので CHsExtGraph が持つ
//---------------------------------------------------------------------------------------------------------------------
struct CHsExtGraphAxis
{
	double			dFrom			= 0.0;		// 軸の始点の値
	double			dTo				= 100.0;	// 軸の終点の値
	double			dInc			= 10.0;		// 大目盛の間隔
	double			dFirstTick		= 15.0;		// 最初の大目盛の値
	bool			bUseFirstTick	= false;	// true:dFirstTick から目盛を始める
	int				nMinorTicks		= 4;		// 大目盛の間の小目盛の数
	int				nDecPlace		= -1;		// 目盛数値の小数点桁。負は %g
	int				nTickFormat		= HS_EXT_TICK_STANDARD;	// 目盛数値の形式(HS_EXT_TICK_～)
	bool			bMajorInside	= false;	// 大目盛を内側に描く
	bool			bMajorOutside	= true;		// 大目盛を外側に描く
	bool			bMinorInside	= false;	// 小目盛を内側に描く
	bool			bMinorOutside	= true;		// 小目盛を外側に描く
	CHsGraphFont	fontTick;					// 高さが 10 以下なら数値も軸ラベルも描かない
	CHsGraphFont	fontLabel;					// 回転角は軸の向きで決まり、指定は使わない
	CHsString		strLabel;					// 軸ラベル
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	層(軸を持つグラフの1区画)の設定
//---------------------------------------------------------------------------------------------------------------------
struct CHsExtGraphLayer
{
	double			dLeft		= 15.0;		// 用紙に対する%
	double			dTop		= 3.0;		// 左端
	double			dWidth		= 80.0;		// 上端
	double			dHeight		= 82.0;		// 幅
	bool			bClip		= true;		// 曲線を層の矩形で切る。.grp には書くが読まない
	CHsExtGraphAxis	axisY;					// 左Y軸
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	系列(曲線1本)の設定
//---------------------------------------------------------------------------------------------------------------------
struct CHsExtGraphSeries
{
	CHsString		strTag;					// データのタグ
	int				nLayer		= -1;		// 0始まり。範囲外は描かない
	int				nLineWidth	= 40;		// 0.01mm
	uint32_t		dwColor		= 0;		// 0xRRGGBB
	CHsString		strComment;				// 凡例。空ならデータ名
	bool			bClip		= false;	// 読み書きするだけ
	double			dSlope		= 1.0;		// 目盛の値 = データ * dSlope + dOffset
	double			dOffset		= 0.0;
	int				nReadLine	= 0;		// 使う読み取り線(0始まり)。読取り線詳細グラフだけ
	int				nStartAdd	= 0;		// 起点に足すデータ数。読むが書かない
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	全軸で共通の線の太さ、長さ、色
//---------------------------------------------------------------------------------------------------------------------
struct CHsExtGraphStyle
{
	int			nAxisWidth		= 60;		// すべて 0.01mm
	int			nMajorWidth		= 60;		// 大目盛の太さ
	int			nMajorLength	= 300;		// 大目盛の長さ
	int			nMinorWidth		= 30;		// 小目盛の太さ
	int			nMinorLength	= 200;		// 小目盛の長さ
	uint32_t	dwColor			= 0;		// 軸、目盛、数値、軸ラベルの色。0xRRGGBB
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	描画時の状態
//			設定には含めない
//---------------------------------------------------------------------------------------------------------------------
struct CHsExtGraphContext
{
	int					nViewMode	= HS_EXT_VIEW_NORMAL;
	int					nTimeMode	= HS_TIME_MODE_PERCENT;	// X軸の単位。両方の表示で共有する
	int64_t				nViewStart	= 0;					// 通常グラフの表示開始位置(HS_EXT_VIEW_NORMAL)
	const CHsReadLine*	pReadLine	= nullptr;				// 読み取り線(HS_EXT_VIEW_READLINE)
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	画素の矩形
//---------------------------------------------------------------------------------------------------------------------
struct SHsExtRect
{
	int		nLeft	= 0;
	int		nTop	= 0;
	int		nRight	= 0;
	int		nBottom	= 0;
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	線の種類
//---------------------------------------------------------------------------------------------------------------------
enum class EHsExtPen
{
	Axis,		// 軸と目盛
	Series,		// 曲線。端は四角、角はマイター
	Legend,		// 凡例の線。端は平ら
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	文字の横の基準
//---------------------------------------------------------------------------------------------------------------------
enum class EHsExtAlignX
{
	Left,
	Center,
	Right,
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	IHsExtGraphCanvasクラスの宣言、描画先
// [備考]	座標は用紙の左上が原点の画素
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class IHsExtGraphCanvas
{
public:
	virtual ~IHsExtGraphCanvas() = default;

	// 線の種類、太さ(画素)、色の指定
	virtual void	SetPen(EHsExtPen eStyle, int nWidth, uint32_t dwColor) = 0;
	//	終点の画素は描かない
	virtual void	Line(int x1, int y1, int x2, int y2) = 0;
	// 切抜きの矩形の指定
	virtual void	SetClip(const SHsExtRect& rect) = 0;
	// 切抜きの解除
	virtual void	ResetClip() = 0;
	//	以降の文字の指定。nCellHeight は画素(正はセルの高さ)、nEscapement は 0.1度単位の回転角。
	//	戻す値は文字の高さと最大の文字幅
	virtual void	SetFont(const CHsGraphFont& font, int nCellHeight, int nEscapement, int& nHeight, int& nMaxWidth) = 0;
	// 文字列の大きさ(画素)を取得する
	virtual void	GetTextSize(const char* pszUtf8, int& nWidth, int& nHeight) = 0;
	//	(x, y) は eAlign と bBottom で決まる文字の基準点。rcClip の外は描かない
	virtual void	Text(int x, int y, const char* pszUtf8, EHsExtAlignX eAlign, bool bBottom, uint32_t dwColor,
						const SHsExtRect& rcClip) = 0;
	//	指数の付いた数値を、1つの文字列として描く。(x, y) は Text の上寄せと同じ。
	//	指数は 0.7 倍の文字で nRaise だけ上へずらす。
	//	false を返すと(既定)、呼び出し側が Text を2回使って描く
	virtual bool	TextExponent(int /*x*/, int /*y*/, const char* /*pszBase*/, const char* /*pszExp*/,
						EHsExtAlignX /*eAlign*/, int /*nRaise*/, uint32_t /*dwColor*/)	{ return false;	}
	//	曲線1本の描き始めと描き終わり。pszName は凡例の名前。線をまとめる描画先だけが使う
	virtual void	BeginSeries(const char* /*pszName*/)	{}
	virtual void	EndSeries()								{}
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsExtGraphクラスの宣言、詳細グラフの設定、.grp の読み書き、描画命令の計算
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsExtGraph
{
public:
	//	pszFace は、.grp がフォントを指定しないときの書体(旧版はメッセージフォント)
	explicit CHsExtGraph(const char* pszFace = "MS UI Gothic");

	//	.grp の読込み。"Number of Layer" が1未満なら false で、何も変えない。
	//	ファイルにない用紙の項目と nTimeMode は変えず、層、軸、系列は置き換える
	bool		Load(const CHsProfile& profile, int nViewMode, int& nTimeMode);					// 読込みの本体
	bool		LoadFile(const char* pszUtf8Path, int nViewMode, int& nTimeMode);				// ファイルから読み込む
	bool		LoadMemory(const void* pData, int64_t nSize, int nViewMode, int& nTimeMode);	// メモリーから読み込む
	//	EXEに内蔵した既定の設定
	bool		LoadBuiltin(int nViewMode, int& nTimeMode);
	//	pszPath1、pszPath2 の順に読み、どちらも読めなければ内蔵の設定にする。nullptr は飛ばす
	bool		LoadDefault(const char* pszPath1, const char* pszPath2, int nViewMode, int& nTimeMode);
	//	旧版の形式で書く。Shift_JIS で表せない文字があると SaveFile は false。
	//	bNew か、既存のファイルが UTF-8 なら新しいファイルにし、そうでなければ他の内容を残す
	void		Save(CHsProfile& profile, int nTimeMode) const;
	bool		SaveFile(const char* pszUtf8Path, int nTimeMode, bool bNew) const;

	//	X軸を表示する層(下端が最も下)。層がなければ -1
	int			BottomLayer() const;
	//	系列の起点のデータ番号。読み取り線がなければ、データより後の番号
	int64_t		SeriesStart(const CHsDataMF& data, const CHsExtGraphContext& context, int64_t nSeries) const;

	//	矩形に縦横比を保って左上に寄せたときの、用紙の画素数。描けなければ false
	bool		CalcPageSize(int nRectWidth, int nRectHeight, int& nPageWidth, int& nPageHeight) const;
	//	層の矩形(画素)
	SHsExtRect	LayerRect(int64_t nLayer, int nPageWidth, int nPageHeight) const;
	//	用紙の大きさ(0.01mm)。解像度などが不正なら 0
	void		GetPageHm(int& nWidth, int& nHeight) const;
	//	用紙の種類(0 ～ HS_EXT_PAPERS - 1)。どれでもなければ -1
	int			GetPaper() const;
	//	用紙の大きさと解像度を、種類に合わせる。範囲外は何もしない
	void		SetPaper(int nPaper);
	//	用紙の種類の正確な大きさ(0.01mm)。範囲外は何もしない
	static void	GetPaperHm(int nPaper, int& nWidth, int& nHeight);
	//	軸、目盛、曲線、凡例を描く。用紙の背景は含まない。pData は nullptr でもよい
	void		Draw(IHsExtGraphCanvas& canvas, int nPageWidth, int nPageHeight, const CHsDataMF* pData,
					const CHsExtGraphContext& context) const;

	int									m_nWidth;			// 用紙の大きさ(m_nResX、m_nResY の画素)
	int									m_nHeight;
	int									m_nResX;			// 画素/インチ
	int									m_nResY;
	CHsGraphFont						m_fontLegend;		// 凡例の書体
	bool								m_bAlignYTitles	= false;	// true:縦軸の項目名を数値の左にそろえる
	CHsExtGraphStyle					m_style;			// 軸の線の太さ、目盛の長さ、色
	CHsExtGraphAxis						m_axisX;			// 全層で共通
	CHsArray<CHsExtGraphLayer>			m_aLayer;			// 層
	CHsArray<CHsExtGraphSeries>			m_aSeries;			// 系列

private:
	CHsExtGraphLayer	LayerDefault() const;	// .grp を読むときの、層の初期値

	CHsString			m_strFace;	// 既定の書体名
};

//	EXEに内蔵した既定の .grp
bool	HsExtGraphGetBuiltin(const char* pszName, const uint8_t*& pData, int64_t& nSize);
