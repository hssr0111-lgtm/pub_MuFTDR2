#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（共通ライブラリ）
//	ファイル名	:	HsGroupEdit.h
//	目的		:	周波数の違うチャンネルを持つデータの編集。周波数ごとの表のまま行う
//	作成		:	2026/12/29	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include "lib/HsMeas/HsDataEdit.h"

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CHsGroupEditクラスの宣言、グループのあるデータの編集(範囲の削除、連結、欠測の除去、チャンネルの挿入、マージ)
// [備考]	CHsDataEdit から呼ぶ。引数は CHsDataEdit で調べておく。Ok 以外ではデータを変えない。
//			一番高い周波数は指定どおりに処理する。低い周波数の表は、行の数を整数にするために、一番近い行にそろえる。
//			ずれは、その周波数の半点以内。データの終わりを覆うために必要なときだけ、1点未満になる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CHsGroupEdit
{
public:
	//	add を、周波数ごとの表のまま連結できるか(両方にグループがあり、どのチャンネルも周波数が同じ)
	static bool				CanAppend(const CHsDataMF& data, const CHsDataMF& add);
	//	add を、周波数ごとの表のままマージできるか(add にグループがあり、一番高い周波数が同じ)
	static bool				CanMarge(const CHsDataMF& data, const CHsDataMF& add);

	//	nStart から nEnd まで(両端を含む)を除く
	static EHsEditResult	DeleteRange(CHsDataMF& data, int64_t nStart, int64_t nEnd, IHsProgress* pProgress, bool bDelay);
	//	後ろに nGapSteps の空き(生値0)と、pAdd を連結する。pAdd が nullptr なら空きだけ
	static EHsEditResult	Append(CHsDataMF& data, const CHsDataMF* pAdd, int64_t nGapSteps, IHsProgress* pProgress);
	//	abKept が 0 でない nKept 個の位置だけを残した work を作る
	static EHsEditResult	KeepSteps(const CHsDataMF& data, CHsDataMF& work, const CHsByteArray& abKept, int64_t nKept,
								IHsProgress* pProgress);
	//	aScale は挿入した後の全チャンネル。nAt から nCount 本が新しいもので、共通の時間軸の表に入れる
	static EHsEditResult	InsertChannels(CHsDataMF& data, const CHsScaleDataArray& aScale, int nAt, int nCount,
								IHsProgress* pProgress);
	//	add のチャンネル anSrc を、位置を nOffset ずらして加える。低い周波数の点もずれない
	static EHsEditResult	Marge(CHsDataMF& data, const CHsDataMF& add, const CHsIntArray& anSrc, int64_t nOffset,
								IHsProgress* pProgress);

private:
	// 表のないグループを、work の時間軸に合わせて作る
	static bool				MakeAxis(const CHsDataMF& work, const CHsDataGroup& src, CHsDataGroup& dst);
	// data の属性、チャンネル、表のないグループを写す。ステップ数は nSteps にする
	static bool				CopyShape(const CHsDataMF& data, CHsDataMF& work, int64_t nSteps);
};
