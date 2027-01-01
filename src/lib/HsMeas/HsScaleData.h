#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsScaleData.h
//	目的		:	チャンネル情報と、記録値から工学値への換算
//	作成		:	2026/12/22	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cfloat>
#include <cstdint>

#include "lib/HsMeas/HsExtInfo.h"
#include "lib/HsMeas/HsTmdFormat.h"
#include "lib/base/HsArray.h"
#include "lib/base/HsString.h"

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsFtol
// [機能]	実数を 64bit の整数にする。VC6の (int64) に合わせる
// [引数]	d	: 変換する値
// [戻値]	変換した値。非数と範囲外は 0
// [備考]	範囲外を 0 にするのは、VC6の変換結果の下位32bitが 0 になるのに合わせるため
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
inline int64_t HsFtol(double d)
{
	return (d > -9.2e18 && d < 9.2e18) ? static_cast<int64_t>(d) : 0;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	HsFtolInt
// [機能]	実数を整数にする。VC6の (int) と同じで、int の範囲を超えた分は下位32bit
// [引数]	d	: 変換する値
// [戻値]	変換した値。非数と範囲外は 0
// [備考]	範囲外は HsFtol と同じ
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
inline int HsFtolInt(double d)
{
	return static_cast<int>(static_cast<uint32_t>(HsFtol(d)));
}

//	データの型の名前("U16" "T32" など)と番号(HS_TMD_TYPE_～)の変換
int				HsTmdTypeFromName(const CHsString& str);	// 大文字小文字は区別しない。名前でなければ -1
const char*		HsTmdTypeName(int nType);					// 知らない番号は "UNKNOWN"

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsScaleDataクラスの宣言、1チャンネルの情報と、記録値から工学値への換算
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsScaleData
{
public:
	// 既定値のチャンネルを作る
	CHsScaleData();
	CHsScaleData(const HSS_TMD_DATAINFO& info, bool bUtf8);		// bUtf8 が false なら文字列は Shift_JIS
	explicit CHsScaleData(const HSS_TMD3_CHANNEL& channel);		// TMD_MK3。文字列は UTF-8

	const CHsString&	GetDeviceName() const		{ return m_strDeviceName;	}
	const CHsString&	GetTagName() const			{ return m_strTagName;		}
	const CHsString&	GetDataName() const			{ return m_strDataName;		}
	// グラフの凡例の名前の後ろに付ける印。拡張情報 clip_n が 1 以上なら " [振り切れ]"、ほかは空
	CHsString			GetClipMark() const;
	const CHsString&	GetUnit() const				{ return m_strUnit;			}
	const CHsString&	GetMeasUnit() const			{ return m_strMeasUnit;		}

	void		SetDeviceName(const char* psz)		{ m_strDeviceName = psz;	}
	void		SetTagName(const char* psz)			{ m_strTagName = psz;		}
	void		SetDataName(const char* psz)		{ m_strDataName = psz;		}
	void		SetUnit(const char* psz)			{ m_strUnit = psz;			}

	// 換算係数は設定のたびに計算し直す。遅れのステップ数は CHsScaleDataArray::CalcOffset が要る
	void		SetSlope(float f)					{ m_fSlope = f;		Calc();	}
	void		SetOffset(float f)					{ m_fOffset = f;	Calc();	}
	void		SetMin(float f)						{ m_fMin = f;		Calc();	}
	void		SetMax(float f)						{ m_fMax = f;		Calc();	}
	void		SetZero(float f)					{ m_fZero = f;		Calc();	}
	void		SetFull(float f)					{ m_fFull = f;		Calc();	}
	void		SetDigit(int n)						{ m_nDigit = static_cast<int8_t>(n);	}
	void		SetDelay(float f)					{ m_fDelay = f;				}
	// 有効範囲(両端は含まない)。下限が上限より小さくなければ制限なし
	void		SetLimit(float fMin, float fMax)	{ m_fMinLimit = fMin;	m_fMaxLimit = fMax;	Calc();	}

	// 有効ビット数。0～64(範囲外は端にする)、0 は不明。TMD では BLOSC2 の圧縮だけに記録される
	int			GetValidBits() const				{ return m_nValidBits;		}
	void		SetValidBits(int n)					{ m_nValidBits = std::clamp(n, 0, 64);	}

	// 保存の対象、テキスト保存の前置文字と後置文字。TMDには記録されない
	bool				IsSave() const						{ return m_bSave;		}
	void				SetSave(bool bSave)					{ m_bSave = bSave;		}
	const CHsString&	GetPreString() const				{ return m_strPre;		}
	const CHsString&	GetPostString() const				{ return m_strPost;		}
	void				SetPreString(const char* psz)		{ m_strPre = psz;		}
	void				SetPostString(const char* psz)		{ m_strPost = psz;		}

	// 拡張情報。TMD では BLOSC2(TMD_MK3)だけに記録される
	const CHsExtInfo&	GetExt() const						{ return m_ext;			}
	CHsExtInfo&			GetExt()							{ return m_ext;			}
	void				SetExt(const CHsExtInfo& ext)		{ m_ext = ext;			}

	// 読み込んだときの欄の内容。予約領域などを保って書くのに使う
	const HSS_TMD_DATAINFO&	GetSourceInfo() const		{ return m_info;		}
	bool					IsSourceUtf8() const		{ return m_bSourceUtf8;	}

	int			GetDataType() const					{ return m_nDataType;		}
	float		GetSlope() const					{ return m_fSlope;			}
	float		GetOffset() const					{ return m_fOffset;			}
	float		GetMin() const						{ return m_fMin;			}
	float		GetMax() const						{ return m_fMax;			}
	float		GetZero() const						{ return m_fZero;			}
	float		GetFull() const						{ return m_fFull;			}
	int			GetDigit() const					{ return m_nDigit;			}
	float		GetDelay() const					{ return m_fDelay;			}
	float		GetFilter() const					{ return m_fFilter;			}
	float		GetMinLimit() const					{ return m_fMinLimit;		}
	float		GetMaxLimit() const					{ return m_fMaxLimit;		}

	// true:接点の型
	bool		IsBitData() const;
	// true:整数の型(接点と時刻を除く)
	bool		IsInteger() const					{ return m_nDataType >= HS_TMD_TYPE_U16 && m_nDataType <= HS_TMD_TYPE_S8;	}
	//	整数の型を、工学値をそのまま記録する実数の型にする。16bitまでは R32、32bitは R64。整数でなければ何もしない
	void		ChangeToReal();
	int			GetDataSize() const;				// 1語のbyte数。未知の型は 0
	int			GetBitCount() const					{ return IsBitData() ? GetDataSize() * 8 : 0;	}

	//	1ステップ内の位置。接点は、語を共有するチャンネルの中の順番も持つ
	uint32_t	GetOffsetInStep() const				{ return m_dwOffsetInStep;	}
	int			GetOffsetInData() const				{ return m_nBitIndex;		}
	void		SetOffsetInStep(uint32_t dwOffset)	{ m_dwOffsetInStep = dwOffset;	}
	void		SetOffsetInData(int nIndex)			{ m_nBitIndex = nIndex;		}

	double		GetScaleA() const					{ return m_dScaleA;			}
	double		GetScaleB() const					{ return m_dScaleB;			}
	double		Convert(double dRaw) const			{ return m_dScaleA * dRaw + m_dScaleB;	}
	// pStep は1ステップの先頭。時刻型は換算しない
	double		GetValue(const uint8_t* pStep) const;
	//	nStride byte おきの nCount ステップ分を読む。pOut[i] は GetValue(pStep + i * nStride) と同じ
	void		GetValues(const uint8_t* pStep, int64_t nStride, int64_t nCount, double* pOut) const;
	//	pTop から nStride byte おきの行のうち、pRow の nCount 行を読み書きする。結果は1行ずつの GetValue、SetValue と同じ
	void		GetValuesAt(const uint8_t* pTop, int64_t nStride, const int64_t* pRow, int64_t nCount, double* pOut) const;
	void		SetValuesAt(uint8_t* pTop, int64_t nStride, const int64_t* pRow, int64_t nCount, const double* pValue) const;
	//	接点の型で、自分のbitを読み書きする(換算しない)。語の中の位置は GetValue と同じ
	bool		GetBit(const uint8_t* pStep) const;
	void		SetBit(uint8_t* pStep, bool bOn) const	{ SetValue(pStep, bOn ? 1.0 : 0.0);	}
	// 工学値を記録値にして書く。R32, R64, 時刻型は換算しない。接点は 0 より大きければ 1
	void		SetValue(uint8_t* pStep, double dValue) const;
	bool		IsValidValue(double dValue) const	{ return dValue > m_fMinLimit && dValue < m_fMaxLimit;	}

private:
	// i 番目の行の先頭を At(i) として、nCount 行を読む。GetValues と GetValuesAt の本体
	template <class AT>
	void		ReadRows(int64_t nCount, double* pOut, AT At) const;
	void		Calc();	// 換算の係数を計算し直す

	CHsString	m_strDeviceName;	// 装置名
	CHsString	m_strTagName;		// タグ名
	CHsString	m_strDataName;		// データ名
	CHsString	m_strUnit;			// 単位
	CHsString	m_strMeasUnit;		// 計測単位

	int			m_nDataType			= HS_TMD_TYPE_U16;	// データの型 (HS_TMD_TYPE_xxx)
	float		m_fSlope			= 0.0002f;			// 記録値に掛ける傾き
	float		m_fOffset			= -1.0f;			// 記録値の換算の切片
	float		m_fMin				= 0.0f;				// 計測の下限
	float		m_fMax				= 10.0f;			// 計測の上限
	float		m_fZero				= 0.0f;				// 工学値の下限
	float		m_fFull				= 10.0f;			// 工学値の上限
	int			m_nDigit			= -1;				// 小数点以下の桁数。負は指定なし
	int			m_nValidBits		= 0;				// 有効ビット数。0 は不明
	float		m_fDelay			= 0.0f;				// 遅れ時間
	float		m_fFilter			= 0.0f;				// フィルター
	float		m_fMinLimit			= -FLT_MAX;			// 有効範囲の下限(この値は含まない)
	float		m_fMaxLimit			= FLT_MAX;			// 有効範囲の上限(この値は含まない)

	double		m_dScaleA			= 1.0;	// 換算の傾き。工学値 = A * 記録値 + B
	double		m_dScaleB			= 0.0;	// 換算の切片
	uint32_t	m_dwOffsetInStep	= 0;	// 1ステップ内の位置 [byte]
	int			m_nBitIndex			= 0;	// 接点の、語を共有するチャンネルの中の順番

	bool				m_bSave			= true;		// true:保存の対象
	bool				m_bSourceUtf8	= false;	// true:読み込んだ文字列は UTF-8
	CHsString			m_strPre;					// テキスト保存の前置文字
	CHsString			m_strPost;					// テキスト保存の後置文字
	CHsExtInfo			m_ext;						// 拡張情報
	HSS_TMD_DATAINFO	m_info			= {};		// 読み込んだときの欄の内容
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsScaleDataArrayクラスの宣言、全チャンネルの配列と、1ステップ内の位置、遅れのステップ数
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsScaleDataArray : public CHsArray<CHsScaleData>
{
public:
	// 1ステップ内の位置を割り当て、1ステップのbyte数を nStepSize に返す。
	// 未知の型、接点の本数の不足や型の混在は false
	bool		MakeOffsetTable(int64_t& nStepSize);

	// サンプリング周波数(Hz)
	static float	CalcSamplingRate(float fFreq, int nFreqMode);
	// 遅れ時間をステップ数にする
	void		CalcOffset(float fFreq, int nFreqMode);
	int32_t		GetOffset(int64_t nCh) const;			// 範囲外は 0
	int64_t		GetMaxFrontOffset() const				{ return m_nMaxOffsetF;						}
	int64_t		GetMaxBackOffset() const				{ return m_nMaxOffsetB;						}
	int64_t		GetMaxOffset() const					{ return m_nMaxOffsetF + m_nMaxOffsetB;		}

private:
	CHsLongArray	m_anOffset;				// チャンネルごとの遅れのステップ数
	int64_t			m_nMaxOffsetF	= 0;	// 正の遅れの最大
	int64_t			m_nMaxOffsetB	= 0;	// 負の遅れの最大(絶対値)
};
