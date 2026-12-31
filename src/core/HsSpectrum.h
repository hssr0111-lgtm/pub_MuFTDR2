#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ・計算）
//	ファイル名	:	HsSpectrum.h
//	目的		:	Welch の方法のスペクトルの計算と、数値のコピーの表
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include "core/HsTableText.h"
#include "lib/HsMeas/HsAnalResult.h"
#include "lib/HsMeas/HsDataMF.h"
#include "lib/HsMisc/HsProgress.h"
#include "lib/base/HsArray.h"
#include "lib/base/HsString.h"

//---------------------------------------------------------------------------------------------------------------------
//	目的:	窓
//---------------------------------------------------------------------------------------------------------------------
enum class EHsSpecWindow
{
	Hann,
	Rect,		// 窓なし
	FlatTop,
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	縦軸の量
//---------------------------------------------------------------------------------------------------------------------
enum class EHsSpecQuantity
{
	Amplitude,	// 正弦波の片振幅
	Asd,		// パワースペクトル密度の平方根(単位/√Hz)
	Psd,		// パワースペクトル密度(単位²/Hz)
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	計算する範囲の指定
//---------------------------------------------------------------------------------------------------------------------
enum class EHsSpecRange
{
	View,		// 表示範囲
	All,		// 全体
	Lines,		// 最初と最後の読み取り線の間
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	FFT の点数と、線の数の範囲
//---------------------------------------------------------------------------------------------------------------------
inline constexpr int	HS_SPEC_FFT_AUTO	= 0;			// 自動
inline constexpr int	HS_SPEC_FFT_LEAST	= 8;			// これより短い区切りは計算しない
inline constexpr int	HS_SPEC_FFT_MIN		= 256;			// 画面で選べる下限。自動の下限
inline constexpr int	HS_SPEC_FFT_MAX		= 4194304;		// 上限
inline constexpr int	HS_SPEC_AUTO_MAX	= 65536;		// 自動の上限
inline constexpr int	HS_SPEC_AVERAGES	= 8;			// 自動で確保する平均の回数
inline constexpr int	HS_SPEC_LINES_MAX	= 40;			// 画面に出す線の数の上限

//---------------------------------------------------------------------------------------------------------------------
//	目的:	画面の条件。起動中は覚える
//---------------------------------------------------------------------------------------------------------------------
struct HsSpectrumSetting
{
	EHsSpecRange		eRange		= EHsSpecRange::View;
	int					nFft		= HS_SPEC_FFT_AUTO;
	EHsSpecWindow		eWindow		= EHsSpecWindow::Hann;
	EHsSpecQuantity		eQuantity	= EHsSpecQuantity::Amplitude;
	bool				bLogX		= true;		// 横軸を対数にする
	bool				bLogY		= true;		// 縦軸を対数にする
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsSpectrumLineクラスの宣言、1チャンネルのスペクトル
// [備考]	値は、区切りのパワー |X|^2 の平均から、縦軸の量ごとに換算する
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
struct CHsSpectrumLine
{
	int				nChannel	= 0;
	CHsString		strName;				// データ名
	CHsString		strUnit;				// 単位
	double			dRate		= 0.0;		// サンプリング周波数 [Hz]
	int64_t			nPoints		= 0;		// 範囲のこのチャンネルの点数
	int				nFft		= 0;		// FFT の点数。0 は点数が足りないか周波数が不正
	int64_t			nUsed		= 0;		// 平均した区切りの数
	int64_t			nSkipped	= 0;		// 欠測で使わなかった区切りの数
	double			dSum		= 0.0;		// 窓の和
	double			dSumSq		= 0.0;		// 窓の2乗の和
	CHsDoubleArray	adPower;				// |X[k]|^2 の平均。k = 0 ～ nFft/2

	bool			IsValid() const			{ return nUsed > 0;									}
	int64_t			GetBins() const			{ return IsValid() ? adPower.GetSize() : 0;			}
	double			GetFreq(int64_t k) const	{ return static_cast<double>(k) * dRate / nFft;	}
	//	k 番目の周波数の値。0 <= k < GetBins()
	double			GetValue(EHsSpecQuantity eQuantity, int64_t k) const;
	//	[dLo, dHi] の中で値が最大の k。0 Hz は除く。なければ -1
	int64_t			FindPeak(double dLo, double dHi) const;
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	スペクトルの結果
//---------------------------------------------------------------------------------------------------------------------
struct CHsSpectrumResult
{
	CHsArray<CHsSpectrumLine>	aLine;	// 指定したチャンネルの順
};

//	単位の表示(振幅は単位のまま、密度は /√Hz か ²/Hz を付ける)
CHsString		HsSpectrumUnit(const CHsString& strUnit, EHsSpecQuantity eQuantity);

//	自動の FFT の点数。nPoints が HS_SPEC_FFT_LEAST 未満なら 0
int				HsSpectrumAutoFft(int64_t nPoints);

//	位置 [nStart, nStart + nCount) の anChannel のスペクトルを求める。nFft は 2 のべき乗か HS_SPEC_FFT_AUTO。
//	Ok 以外では result を変えない。nThreads は 0 なら自動で、結果はスレッド数によらない
EHsAnalResult	HsCalcSpectrum(const CHsDataMF& data, const CHsIntArray& anChannel, int64_t nStart, int64_t nCount,
					int nFft, EHsSpecWindow eWindow, bool bDelay, CHsSpectrumResult& result,
					IHsProgress* pProgress = nullptr, int nThreads = 0);

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsSpectrumTableクラスの宣言、数値のコピーの表
// [備考]	周波数の並び(周波数と FFT の点数)が同じ線ごとに、周波数の列と値の列の組にする。
//			1行目は見出し。短い組の後ろの欄は空
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsSpectrumTable : public CHsTableText
{
public:
	//	anLine は result.aLine の番号。計算できていない線は除く。result の参照を持つ
	CHsSpectrumTable(const CHsSpectrumResult& result, const CHsIntArray& anLine, EHsSpecQuantity eQuantity);

	int64_t		GetRows() const override					{ return m_nRows;							}
	int			GetCols() const override					{ return static_cast<int>(m_aCol.GetSize());	}
	int			GetFixedRows() const override				{ return 1;									}
	CHsString	GetText(int64_t nRow, int nCol) const override;

private:
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	1つの列
	//-----------------------------------------------------------------------------------------------------------------
	struct SCol
	{
		int		nLine	= 0;		// result.aLine の番号
		bool	bFreq	= false;	// true:周波数の列
	};

	const CHsSpectrumResult&	m_result;
	CHsArray<SCol>				m_aCol;
	EHsSpecQuantity				m_eQuantity;
	int64_t						m_nRows	= 0;	// 見出しを含む行数
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsSpectrumListTableクラスの宣言、線の一覧の表(項目名、最大の周波数と周期、区切りの数)
// [備考]	1行目は見出し、その後は1線が1行。計算できない線は、周波数と周期が空
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsSpectrumListTable : public CHsTableText
{
public:
	//	anLine は result.aLine の番号。最大は dLo ～ dHi [Hz] の中。result の参照を持つ
	CHsSpectrumListTable(const CHsSpectrumResult& result, const CHsIntArray& anLine, double dLo, double dHi)
		: m_result(result), m_anLine(anLine), m_dLo(dLo), m_dHi(dHi)	{}

	int64_t		GetRows() const override					{ return m_anLine.GetSize() + 1;			}
	int			GetCols() const override					{ return 5;									}
	int			GetFixedRows() const override				{ return 1;									}
	CHsString	GetText(int64_t nRow, int nCol) const override;

private:
	const CHsSpectrumResult&	m_result;
	CHsIntArray					m_anLine;
	double						m_dLo;
	double						m_dHi;
};
