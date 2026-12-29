#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsDataMF.h
//	目的		:	計測データ(TMD)の読込みと参照
//	作成		:	2026/12/22	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include "lib/HsMeas/HsDataGroup.h"
#include "lib/HsMeas/HsScaleData.h"
#include "lib/HsMeas/HsTmdFormat.h"
#include "lib/HsMisc/HsProgress.h"
#include "lib/base/HsArray.h"
#include "lib/base/HsFile.h"
#include "lib/base/HsString.h"

//---------------------------------------------------------------------------------------------------------------------
//	目的:	計測データの読込みの結果
//---------------------------------------------------------------------------------------------------------------------
enum class EHsLoadResult
{
	Ok,			// 成功
	OpenError,	// ファイルが開けない
	NotTmd,		// TMD ではない
	Corrupt,	// 内容が壊れている
	NoMemory,	// メモリーの確保に失敗
	Canceled,	// 利用者による中止
	ReadError,	// 読出しの失敗
	Unsupported,	// 新しい形式で、この版では開けない
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	TMD の版(文字列の文字コードが違う)
//---------------------------------------------------------------------------------------------------------------------
enum class EHsTmdMagic
{
	Mk1,		// 文字列は Shift_JIS
	Mk2,		// 文字列は UTF-8
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	時間の単位。0以上は HS_TMD_TIME_xxx
//---------------------------------------------------------------------------------------------------------------------
inline constexpr int	HS_TIME_MODE_PERCENT	= -3;		// 全体に対する割合 [%]
inline constexpr int	HS_TIME_MODE_DATANUM	= -2;		// データ番号
inline constexpr int	HS_TIME_MODE_DEFAULT	= -1;		// サンプリングの単位

class CHsDataSource;		// ファイルかメモリからの読出し

//---------------------------------------------------------------------------------------------------------------------
//	目的:	文字列で指定するチャンネルの項目
//---------------------------------------------------------------------------------------------------------------------
enum class EHsChannelText
{
	DeviceName,	// 装置名
	DataName,	// 名称
	TagName,	// タグ
	Unit,		// 単位
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	数値で指定するチャンネルの項目
//---------------------------------------------------------------------------------------------------------------------
enum class EHsChannelValue
{
	Min,	// 最小
	Max,	// 最大
	Zero,	// ゼロ
	Full,	// フル
	Slope,	// 傾き
	Offset,	// 切片
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsDataMFクラスの宣言、計測データ(TMD)の読込みと参照
// [備考]	データは、普通は GetAbsSteps() 行の1つの表。周期や開始の位相が違うチャンネルがあるときは、
//			2つ以上のグループに分けて持つ(IsGrouped)。位置はどちらも共通の時間軸(一番高い周波数)の番号
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsDataMF
{
public:
	// 失敗や中止のときは、読む前の内容を保つ
	EHsLoadResult		Load(const char* pszUtf8Path, IHsProgress* pProgress = nullptr);

	// メモリ上のTMDイメージを読む。非圧縮と、グループのイメージ(HS_TMD_COMPRESS_GROUPS)。pszUtf8Path は元のファイル名として持つ。失敗のときは前の内容を保つ
	EHsLoadResult		LoadImage(const uint8_t* pImage, int64_t nSize, const char* pszUtf8Path);

	//	src に aAdd のチャンネルを加えた内容にする。加えた分の値は 0。aAdd が空なら複写。
	//	グループがあれば、加える分は共通の時間軸とぴったり同じグループに入れる(なければ作る)。
	//	失敗や中止(NoMemory, Canceled)のときは、前の内容を保つ
	//	nGroup が 0 以上なら、加える分はそのグループに入れる(グループがなければ使わない)
	EHsLoadResult		AssignAppended(const CHsDataMF& src, const CHsScaleDataArray& aAdd, IHsProgress* pProgress = nullptr,
							int nGroup = -1);
	//	値を書く。位置の扱いは GetData と同じ。nCh が範囲外なら何もしない
	void				SetData(int nCh, int64_t nPos, double dVal, bool bCorrect = true);

	//	src のヘッダー(ステップ数は src と同じ)と aCh のチャンネルを持つ、値が 0 のデータにする。
	//	aCh が空や接点の本数の不足は Corrupt。失敗や中止のときは、前の内容を保つ
	EHsLoadResult		AssignBlank(const CHsDataMF& src, const CHsScaleDataArray& aCh);
	//	1ステップの先頭。nStep が範囲外か、グループがあれば nullptr
	uint8_t*			GetStepData(int64_t nStep)
	{
		return (m_aGroup.IsEmpty() && nStep >= 0 && nStep < m_nAbsSteps) ? TableTop() + nStep * m_dwStepSize : nullptr;
	}

	// グループ=====================================================================================
	//	グループごとの表にしたときの、チャンネルの行の中の位置を決める(並びはチャンネルの順)。
	//	anGroup はチャンネルごとのグループの番号。adwStepSize にグループごとの1行の大きさを返す。
	//	型や接点の本数の誤り、接点の組が複数のグループにまたがる、番号が範囲外は false
	static bool			MakeGroupOffsets(CHsScaleDataArray& aCh, const CHsIntArray& anGroup, int nGroups,
							CHsDWordArray& adwStepSize);
	//	グループを組み立てる。header は文字列と版を使う。aCh の順番は保つ。aGroup の表は MakeGroupOffsets の
	//	位置で作り、内容は移される。nSteps は共通の時間軸のステップ数で、全グループの行がこれを覆うこと。
	//	グループが1つなら普通の表にする。指定が使えなければ Corrupt。失敗のときは前の内容を保つ
	EHsLoadResult		AssignGroups(const HSS_TMD_HEADER& header, const CHsScaleDataArray& aCh, const CHsIntArray& anGroup,
							CHsArray<HsDataGroupInput>& aGroup, int64_t nSteps);
	//	src を共通の時間軸の1つの表に引き伸ばした内容にする。失敗や中止(NoMemory, Canceled)のときは前の内容を保つ
	EHsLoadResult		AssignExpanded(const CHsDataMF& src, IHsProgress* pProgress = nullptr);
	EHsLoadResult		ExpandGroups(IHsProgress* pProgress = nullptr)		// グループがなければ何もしない
	{
		return IsGrouped() ? AssignExpanded(*this, pProgress) : EHsLoadResult::Ok;
	}
	int64_t				GetExpandedSize() const;		// 引き伸ばしたデータの大きさ [byte]。あふれるときは INT64_MAX
	//	計算の途中で引き伸ばす。pProgress の OnExpand が false なら Canceled
	EHsLoadResult		AskExpandGroups(IHsProgress* pProgress)
	{
		if (IsGrouped() && pProgress && !pProgress->OnExpand(GetRawSize(), GetExpandedSize()))
		{
			return EHsLoadResult::Canceled;
		}
		return ExpandGroups(pProgress);
	}

	bool				IsGrouped() const				{ return !m_aGroup.IsEmpty();						}
	int					GetGroupCount() const			{ return static_cast<int>(m_aGroup.GetSize());		}	// グループがなければ 0
	const CHsDataGroup&	GetGroup(int nGroup) const		{ return m_aGroup[nGroup];							}
	double				GetGroupTopRate() const			{ return m_dTopRate;								}	// 共通の時間軸の値
	int					GetChannelGroup(int nCh) const	{ return IsGrouped() ? m_anGroup[nCh] : 0;			}	// nCh は範囲内のこと
	//	値を書いても、ほかの位置の値が変わらないか(グループがない、または共通の時間軸のグループ)
	bool				IsCommonAxisChannel(int nCh) const
	{
		return !IsGrouped() || (nCh >= 0 && nCh < GetChannels() && m_aGroup[m_anGroup[nCh]].IsCommon(m_nAbsSteps));
	}

	//	グループ nGroup の行だけを、1つの周波数の普通のデータとして見る。チャンネルはそのグループの分(順番は同じ)で、
	//	周波数はそのグループのもの、遅れのステップ数はその周波数で数え直す。行の表は写さず src のものを指すので、
	//	src を変えたり破棄したりした後は使わない。SetData は src の表に書く(src が const でないときだけ書くこと)
	bool				AssignGroupView(const CHsDataMF& src, int nGroup);
	//	src のチャンネルに aAdd を加え、位置 0 の値だけを持つ1ステップの普通の表にする。
	//	式の調べのように、値がほとんど要らないときに、データ全体を写さないためのもの
	bool				AssignProbe(const CHsDataMF& src, const CHsScaleDataArray& aAdd);
	//	グループのあるデータの、チャンネル nCh が同じグループの中で何番目か(AssignGroupView の中の番号)
	int					GetGroupColumn(int nCh) const;
	//	nCh のグループの行のうち、始まる位置が nPos 以上の最初の行(CHsDataGroup::RowFrom)。グループがなければ nPos
	int64_t				RowFrom(int nCh, int64_t nPos) const	{ return IsGrouped() ? m_aGroup[m_anGroup[nCh]].RowFrom(nPos) : nPos;	}
	//	nCh のグループの行 nRow の換算した値。範囲は呼び出し側で調べる(グループがなければステップ nRow)
	double				GetRowValue(int nCh, int64_t nRow) const
	{
		const CHsDataGroup*	pGroup	= IsGrouped() ? &m_aGroup[m_anGroup[nCh]] : nullptr;
		return m_aScale[nCh].GetValue(pGroup ? pGroup->m_abData.GetData() + nRow * pGroup->m_dwStepSize
			: TableTop() + nRow * m_dwStepSize);
	}

	//	読み込んだヘッダー。保存で、画面にない項目や文字列の欄の残りを保つのに使う
	const HSS_TMD_HEADER&	GetFileHeader() const	{ return m_header;		}
	int32_t				GetCompressType() const		{ return m_nCompress;	}		// HS_TMD_COMPRESS_xxx
	void				SetCompressType(int32_t n)	{ m_nCompress = n;		}
	void				SetMagicType(EHsTmdMagic e)	{ m_eMagic = e;			}
	void				SetFileName(const char* psz)	{ m_strFileName = psz;	}
	int64_t				GetMaxFrontOffset() const	{ return m_aScale.GetMaxFrontOffset();	}
	int64_t				GetMaxBackOffset() const	{ return m_aScale.GetMaxBackOffset();	}

	//	ヘッダーの編集。欄の上限を超える分は、文字の途中で切らずに捨てる。
	//	上限(byte)は、現在の文字コードで日時19、装置名64、コメント128
	void				SetStartTimeText(const char* psz);
	void				SetMeasDeviceName(const char* psz);
	void				SetComment(int nIndex, const char* psz);
	//	nType は HS_TMD_TIME_NSEC～DAY、fRate は正。遅れのステップ数も計算し直す
	bool				ChangeSamplingRate(int nType, float fRate);

	//	チャンネルの編集。文字列は上限(装置名とTAG 31、名称 63、単位 15 byte)を超えると旧版と同じく無視して false
	bool				SetChannelText(int nCh, EHsChannelText eItem, const char* psz);
	bool				SetChannelValue(int nCh, EHsChannelValue eItem, double dValue);		// float に丸めて設定する
	bool				SetChannelDigit(int nCh, int nDigit);
	bool				SetChannelDelay(int nCh, double dDelay);
	bool				SetChannelSave(int nCh, bool bSave);
	bool				SetChannelAffix(int nCh, const char* pszPre, const char* pszPost);	// nullptr は変えない

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CHsDataMF::SetDeviceName
	// [機能]	チャンネルの装置名を設定する
	// [引数]	nCh	: チャンネル番号。範囲外なら何もしない
	//			psz	: 装置名
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void				SetDeviceName(int nCh, const char* psz)
	{
		if (nCh >= 0 && nCh < GetChannels())
		{
			m_aScale[nCh].SetDeviceName(psz);
		}
	}

	bool				IsTruncated() const			{ return m_bTruncated;				}
	int64_t				GetDeclaredSteps() const	{ return m_nDeclaredSteps;			}
	EHsTmdMagic			GetMagicType() const		{ return m_eMagic;					}

	int					GetChannels() const			{ return static_cast<int>(m_aScale.GetSize());	}
	int64_t				GetAbsSteps() const			{ return m_nAbsSteps;				}
	int64_t				GetSteps() const;			// 遅れの補正で使える範囲
	uint32_t			GetStepSize() const			{ return m_dwStepSize;				}
	float				GetRate() const				{ return m_fSmpRate;				}
	int					GetRateType() const			{ return m_nSmpRateType;			}
	float				GetSmpRateHz() const		{ return CHsScaleDataArray::CalcSamplingRate(m_fSmpRate, m_nSmpRateType);	}
	const CHsString&	GetDeviceName() const		{ return m_strDeviceName;			}
	const CHsString&	GetComment(int nIndex) const;	// コメント。nIndex は 0～3
	const CHsString&	GetStartTimeText() const	{ return m_strStartTime;			}
	const CHsString&	GetFileName() const			{ return m_strFileName;				}
	const CHsScaleData&	GetChannel(int nCh) const;	// 範囲外は既定値のチャンネル
	int32_t				GetDelaySteps(int nCh) const	{ return m_aScale.GetOffset(nCh);	}	// 遅れのステップ数。範囲外は 0

	//	タグの一致する最初のチャンネル。大文字と小文字は区別しない。指定の前後の空白は除く。なければ -1
	int					Tag2Index(const char* pszTag) const;

	//	展開後のデータ。GetAbsSteps() × GetStepSize() byte。グループがあれば nullptr
	const uint8_t*		GetRawData() const			{ return IsGrouped() ? nullptr : TableTop();			}
	int64_t				GetRawSize() const;			// 実際に持っているデータの大きさ [byte]

	//	nCh が範囲外なら最後のチャンネル。bCorrect は遅れの補正。データがなければ 0
	double				GetData(int nCh, int64_t nPos, bool bCorrect = true) const;
	//	戻値は有効範囲内かどうか
	bool				GetData(int nCh, int64_t nPos, double& dVal, bool bCorrect = true) const;

	//	連続する位置をまとめて読む。pOut[i] は GetData(nCh, nPos + i, bCorrect) と同じ
	void				ReadValues(int nCh, int64_t nPos, int64_t nCount, double* pOut, bool bCorrect = true) const;

	//	時間とデータ番号の変換。nMode は HS_TIME_MODE_xxx か HS_TMD_TIME_xxx。結果は旧版と同じ
	double				GetTime(int nMode, int64_t nPos) const;
	int64_t				GetPos(int nMode, double dPos) const;		// 0 ～ GetSteps() に丸める
	CHsString			GetTimeUnit(int nMode) const;

	//	計測開始日時。日付か時刻が不正なら false で、引数は一部が変わることがある
	bool				GetStartTime(int& nYear, int& nMonth, int& nDay, int& nHour, int& nMin, double& dSec) const;
	//	計測開始日時の、1970/01/01 からの秒(地方時は日本とする。秒未満は捨てる)。旧版で無効な日時は false
	bool				GetStartTimeSec(int64_t& nSec) const;

private:
	friend class CHsDataEdit;

	// 読込みの本体。LoadFrom は成功時だけ内容を入れ替え、ReadRaw は非圧縮、ReadNifsq8 と ReadBlosc2 は圧縮、
	// ReadGroupImage はメモリ上のグループのイメージのデータを読む
	EHsLoadResult		LoadFrom(CHsDataSource& source, const char* pszUtf8Path, IHsProgress* pProgress);
	EHsLoadResult		Read(CHsDataSource& source, IHsProgress* pProgress);
	EHsLoadResult		ReadRaw(CHsDataSource& source, int64_t nRest, IHsProgress* pProgress);
	EHsLoadResult		ReadNifsq8(CHsFile& file, int64_t nRest, IHsProgress* pProgress);
	EHsLoadResult		ReadBlosc2(CHsFile& file, int64_t nRest, IHsProgress* pProgress);
	EHsLoadResult		ReadGroupImage(CHsDataSource& source, int64_t nRest, IHsProgress* pProgress);
	void				ApplyHeader(const HSS_TMD_HEADER& header);				// ヘッダーの内容をメンバーにする
	void				CopyAttributes(const CHsDataMF& src);					// データとチャンネル以外を写す
	EHsLoadResult		ApplyBlosc2Groups(struct HsBlosc2Data& data);			// 読んだグループを取り込む
	int					ClampChannel(int nCh) const;							// 範囲外のチャンネル番号は最後のチャンネル
	const uint8_t*		GetStepTop(int nCh, int64_t nPos, bool bCorrect) const;	// 読むステップの先頭
	//	普通の表の先頭。AssignGroupView の結果は、元のデータのグループの表
	const uint8_t*		TableTop() const		{ return m_pView ? m_pView : m_abData.GetData();	}
	uint8_t*			TableTop()				{ return m_pView ? m_pView : m_abData.GetData();	}

	EHsTmdMagic			m_eMagic			= EHsTmdMagic::Mk1;		// TMD の版
	int32_t				m_nCompress			= HS_TMD_COMPRESS_NONE;	// 圧縮の種類 HS_TMD_COMPRESS_xxx
	float				m_fSmpRate			= 0.0f;					// サンプリングの値(単位は m_nSmpRateType)
	int					m_nSmpRateType		= HS_TMD_TIME_SEC;		// サンプリングの単位 HS_TMD_TIME_xxx
	uint32_t			m_dwStepSize		= 0;					// 1ステップの大きさ [byte]。グループがあれば全部の幅の合計
	int64_t				m_nDeclaredSteps	= 0;					// ヘッダーに書かれたステップ数
	int64_t				m_nAbsSteps			= 0;					// 読み込んだステップ数
	bool				m_bTruncated		= false;				// true:データが途中で切れている
	CHsString			m_strStartTime;								// 計測開始日時の文字列
	CHsString			m_strDeviceName;							// 装置名
	CHsString			m_astrComment[4];							// コメント
	CHsString			m_strFileName;								// ファイル名(UTF-8)
	CHsScaleDataArray	m_aScale;									// チャンネルの設定
	CHsByteArray		m_abData;									// 展開後のデータ。グループがあれば空
	uint8_t*			m_pView				= nullptr;				// AssignGroupView で指す、ほかのデータの表
	CHsArray<CHsDataGroup>	m_aGroup;								// グループ。普通の表なら空
	CHsIntArray			m_anGroup;									// チャンネルごとのグループの番号
	double				m_dTopRate			= 0.0;					// 共通の時間軸の値(グループがあるときだけ)
	HSS_TMD_HEADER		m_header			= {};					// 読み込んだヘッダー
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsGroupViewsクラスの宣言。共通の時間軸でないグループを、それぞれ1つの周波数のデータとして持つ
// [備考]	グループのないデータと、共通の時間軸のチャンネルには使わない(Find が nullptr)。
//			行の表は元のデータを指すので、元のデータを変えたり破棄したりした後は使わない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsGroupViews
{
public:
	bool				Init(const CHsDataMF& data);		// 確保の失敗は false
	//	チャンネル nCh(元のデータの番号)を行の単位で計算するときの、グループのデータ。元のデータのまま扱うなら nullptr
	const CHsDataMF*	Find(int nCh) const
	{
		return (nCh < m_anView.GetSize() && m_anView[nCh] >= 0) ? &m_aView[m_anView[nCh]] : nullptr;
	}
	int					Column(int nCh) const	{ return m_anColumn[nCh];	}	// Find のデータの中のチャンネル番号

private:
	CHsArray<CHsDataMF>	m_aView;		// グループごとのデータ(共通の時間軸のグループは空のまま)
	CHsIntArray			m_anView;		// チャンネルごとの m_aView の番号。元のデータのまま扱うなら -1
	CHsIntArray			m_anColumn;		// チャンネルごとの、グループの中の番号
};
