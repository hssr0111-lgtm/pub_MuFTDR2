#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（データ取込み）
//	ファイル名	:	HsTmdImage.h
//	目的		:	メモリ上のTMDイメージ([ヘッダー][チャンネル情報×ch][データ])の組立て。非圧縮(1つの表かグループ)、
//					文字列はShift_JIS
//	作成		:	2026/12/23	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include "lib/HsMeas/HsExtInfo.h"
#include "lib/HsMeas/HsTmdFormat.h"
#include "lib/base/HsArray.h"
#include "lib/base/HsString.h"

//---------------------------------------------------------------------------------------------------------------------
//	目的:	グループのイメージの、1つのグループ(CHsTmdImage::AddGroups)
//---------------------------------------------------------------------------------------------------------------------
struct HsTmdImageGroup
{
	double		dSmpRate		= 0.0;				// サンプリングの値(単位は nRateType)
	int			nRateType		= HS_TMD_TIME_SEC;	// 時間の単位 HS_TMD_TIME_xxx
	int64_t		nStartOffset	= 0;				// 開始日時からのずれ [ns]
	int64_t		nRows			= 0;				// 行数(疎なグループでは欠測も含む)
	uint32_t	dwColumns		= 0;				// 列の数
	uint32_t	dwStepSize		= 0;				// 列の幅の合計 [byte]
	CHsByteArray	abHeld;							// 疎なグループ: 塊(4096行)ごとに持つなら 1。密なら空
	CHsByteArray	abBlank;						// 疎なグループ: 欠測の1行
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsTmdImageクラスの宣言、取込んだデータをメモリ上のTMDイメージとして組み立てて保持する
// [備考]	欄の文字列は Shift_JIS。UTF-8との変換は PutField、GetField で行う
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsTmdImage
{
public:
	// ヘッダーと、0で埋めたチャンネル情報を置く。データは空になる。dwChNum は nChannels にする
	bool				Create(const HSS_TMD_HEADER& header, int64_t nChannels);
	void				Clear();	// ヘッダー、チャンネル情報、データをすべて捨てる

	HSS_TMD_HEADER		GetHeader() const;				// Create の前は全部0
	void				SetHeader(const HSS_TMD_HEADER& header);	// dwChNum は変えない
	int64_t				GetChannels() const				{ return m_nChannels;		}
	HSS_TMD_DATAINFO	GetChannel(int64_t nCh) const;	// 範囲外は全部0
	bool				SetChannel(int64_t nCh, const HSS_TMD_DATAINFO& info);

	// チャンネルの拡張情報を置き換える。範囲外と確保の失敗は false
	bool				SetExt(int64_t nCh, const CHsExtInfo& ext);
	//	チャンネルの順に拡張情報の領域を隙間なく並べる(HsImportImage::pExt の形)。どのチャンネルにもなければ空。
	//	確保の失敗は false
	bool				MakeExtBlock(CHsByteArray& abExt) const;

	// 末尾に0で埋めた領域を足して先頭を返す。失敗は nullptr。返した位置は次の追加で無効になる
	uint8_t*			AddData(int64_t nBytes);

	//	グループのイメージのデータ部(表と、0で埋めた行の領域)を足し、行の領域の先頭を返す。失敗は nullptr。
	//	ヘッダーの nType は呼び出し側で HS_TMD_COMPRESS_GROUPS にする。abWidth と adwChannel は、全グループの
	//	列をグループの順に並べた、列の幅と、列の最初のチャンネルの番号。行はグループの順に隙間なく並ぶ。
	//	疎なグループは持っている塊の行だけを並べる(疎なグループがあればデータ部は版2で、グループは1つでもよい)
	uint8_t*			AddGroups(const CHsArray<HsTmdImageGroup>& aGroup, const CHsByteArray& abWidth,
							const CHsDWordArray& adwChannel);

	const uint8_t*		GetData() const					{ return m_abImage.GetData();	}	// イメージ全体の先頭
	int64_t				GetSize() const					{ return m_abImage.GetSize();	}	// イメージ全体の大きさ [byte]

	//	UTF-8の文字列を固定長の欄へ Shift_JIS で入れる。文字の途中では切らず、終端の '\0' を残す
	static void			PutField(char* pField, int nSize, const char* pszUtf8);
	//	固定長の欄(Shift_JIS)を '\0' までか欄の全長で切り出して UTF-8 にする
	static CHsString	GetField(const char* pField, int nSize);

private:
	CHsByteArray		m_abImage;			// イメージ全体
	int64_t				m_nChannels	= 0;	// Create で確保したチャンネル数
	CHsArray<CHsByteArray>	m_aExt;			// チャンネルごとの拡張情報の領域。空はなし。SetExt をしなければ配列も空
};
