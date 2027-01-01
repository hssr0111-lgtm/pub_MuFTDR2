#pragma once
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（文書）
//	ファイル名	:	MuFTDRDoc.h
//	目的		:	表示中のデータ、設定、表示範囲、読み取り線を持つ文書クラス。wxには依存しない
//	作成		:	2026/12/22	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstdint>

#include "AnalysisState.h"
#include "core/HsDispLimit.h"
#include "core/HsDistanceLayout.h"
#include "core/HsSaveRange.h"
#include "core/HsSeismicLayout.h"
#include "core/HsTableText.h"
#include "import/HsImport.h"
#include "lib/HsMeas/HsDataEdit.h"
#include "lib/HsMeas/HsDataMF.h"
#include "lib/HsMeas/HsLineChartCfg.h"
#include "lib/HsMeas/HsReadLine.h"
#include "lib/HsMeas/HsSaveTmd.h"
#include "lib/HsMeas/HsTimeMerge.h"
#include "lib/base/HsString.h"
#include "lib/base/HsStringArray.h"

//---------------------------------------------------------------------------------------------------------------------
//	目的:	文書が変わった内容。OnDocChanged の nWhat にビットの組で渡す
//---------------------------------------------------------------------------------------------------------------------
enum
{
	DOC_GRAPH	= 1,		// グラフの曲線と範囲
	DOC_LINES	= 2,		// 読み取り線
	DOC_TABLE	= 4,		// 表の条件(表示チャンネル、クリップ)
	DOC_DATA	= 8,		// データの読込
	DOC_VALUES	= 16,		// 演算やフィルターでチャンネルや値が変わった
	DOC_STAT	= 32,		// 統計の結果と、部分トレンドの区間
	DOC_INTEG	= 64,		// 積算の結果
	DOC_HIST	= 128,		// 2次元頻度の結果
	DOC_EDIT	= 256,		// ヘッダーやチャンネル情報の編集(表の行数は変わらない)
	DOC_STEPS	= 512,		// 編集で、遅れ補正後のステップ数が変わった
	DOC_MODIFIED	= 1024,	// 変更フラグが変わった
	DOC_ACTIVE		= 2048,	// 操作中のグラフが変わった
	DOC_EVENT		= 4096,	// イベント一覧の結果
	DOC_COLUMNS		= 8192,	// 横分割のグラフを配置した
};

//---------------------------------------------------------------------------------------------------------------------
//	目的:	グラフの面。表示設定と表示範囲を面ごとに持つ
//---------------------------------------------------------------------------------------------------------------------
enum
{
	GRAPH_SINGLE,			// 1面のグラフ
	GRAPH_UPPER,			// 2面の上
	GRAPH_LOWER,			// 2面の下
	GRAPH_COL1,				// 地震用の横分割の左端。4列が続く。X軸の範囲、単位、刻みは4列で同じ
	GRAPH_COL2,
	GRAPH_COL3,
	GRAPH_COL4,
	GRAPH_COUNT,
};
static_assert(GRAPH_COUNT - GRAPH_COL1 == HS_LAYOUT_COLUMNS);

// 横分割の列の面か
inline bool	HsIsColumnGraph(int nGraph)	{ return nGraph >= GRAPH_COL1 && nGraph <= GRAPH_COL4;	}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	IDocListenerクラスの宣言、文書の変更の知らせを受ける側のインターフェース
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class IDocListener
{
public:
	virtual ~IDocListener() = default;
	virtual void	OnDocChanged(unsigned nWhat) = 0;	// 文書が変わったときに呼ばれる。nWhat は DOC_～ の組
};

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	CMuFTDRDocクラスの宣言、表示中のデータ、設定、表示範囲、読み取り線を持ち、変更を IDocListener へ知らせる
// [備考]	wx には依存しない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CMuFTDRDoc
{
public:
	void						SetListener(IDocListener* pListener)	{ m_pListener = pListener;	}	// 変更の知らせ先を設定する

	//	TMDか取込みできる形式を読む。pszCfgDir は取込みのcfgを探すフォルダー。失敗や中止のときは、前の内容を保つ
	//	pszReadPath があれば、その複写を読み、ファイル名は pszUtf8Path とする
	EHsImportResult				Load(const char* pszUtf8Path, IHsProgress* pProgress, const char* pszCfgDir,
												const char* pszReadPath = nullptr);

	//	旧版の OnNewDocument。データ、読み取り線、クリップの範囲を消す。グラフ設定、表示制限、表示チャンネルは残す
	void						Clear();

	bool						HasData() const			{ return m_data.GetSteps() > 0;		}
	const CHsDataMF&			GetData() const			{ return m_data;					}
	const CHsString&			GetPath() const			{ return m_strPath;					}
	//	取り込んだ形式の表示名。TMDは空
	const CHsString&			GetFormatName() const	{ return m_strFormat;				}

	// ---- グラフの面 ----
	//	番号のない GetCfg、GetStart、SetRange などは、操作中の面が対象
	int							GetActiveGraph() const	{ return m_nActive;					}
	void						SetActiveGraph(int nGraph);
	const CHsLineChartCfgArray&	GetCfg() const				{ return GetCfg(m_nActive);			}
	const CHsLineChartCfgArray&	GetCfg(int nGraph) const	{ return m_aGraph[nGraph].cfg;		}

	//	表示範囲は両端を含むデータ番号
	int64_t						GetStart() const			{ return GetStart(m_nActive);		}
	int64_t						GetStart(int nGraph) const	{ return m_aGraph[nGraph].nStart;	}
	int64_t						GetEnd() const				{ return GetEnd(m_nActive);			}
	int64_t						GetEnd(int nGraph) const	{ return m_aGraph[nGraph].nEnd;		}
	int64_t						GetLast() const			{ return HasData() ? m_data.GetSteps() - 1 : 0;	}
	//	その面の曲線が変わるたびに増える。描き直しの判定に使う
	uint64_t					GetRevision() const				{ return GetRevision(m_nActive);		}
	uint64_t					GetRevision(int nGraph) const	{ return m_aGraph[nGraph].nRevision;	}
	//	データを開き直すか消すたびに増える
	uint64_t					GetDataSerial() const	{ return m_nDataSerial;				}

	//	bRemember なら、変更前の範囲を「前の表示」にする
	void						SetRange(int64_t nStart, int64_t nEnd, bool bRemember = true);
	void						ScrollTo(int64_t nStart, bool bRemember = true);	// 幅は変えない
	void						ShowAll()				{ SetRange(0, GetLast());			}
	bool						CanRestore() const		{ return HasData() && Active().nOldEnd > Active().nOldStart;	}
	void						RestorePrevious();	// 「前の表示」の範囲に戻す

	//	距離順の配置の指定。bAuto なら、読込で設定の線の TAG が1つも一致しないときに、距離順に並べる
	const HsDistanceOption&		GetDistanceOption() const	{ return m_distance;			}
	void						SetDistanceOption(const HsDistanceOption& option)	{ m_distance = option;	}

	// ---- 地震用の横分割 ----
	const HsSeismicLayoutOption&	GetSeismicOption() const	{ return m_seismic;		}
	//	指定を変えるだけ。面に反映するには BuildSeismicColumns を呼ぶ
	void						SetSeismicOption(const HsSeismicLayoutOption& option)	{ m_seismic = option;	}
	//	地点の一覧と最大値を、まだ求めていないか、値が変わった後なら求める。Ok 以外では GetSeismicPoints は使えない
	EHsAnalResult				LoadSeismicPoints(IHsProgress* pProgress);
	//	地点の一覧だけを、まだなら作る(最大値は LoadSeismicPoints まで入らない)。false はデータがないか、メモリ不足
	bool						FindSeismicPoints();
	const CHsLayoutPointArray&	GetSeismicPoints() const	{ return m_aPoint;		}
	//	指定で配置して、列の面の線、重ねて描くもの、GetSeismicInfo を置き換え、DOC_GRAPH と DOC_COLUMNS を知らせる。
	//	指定の nPage は、実際のページにする。地点がなければ NoData。Ok 以外では何も変えない
	EHsAnalResult				BuildSeismicColumns(IHsProgress* pProgress);
	//	まだ配置していないか、配置が古ければ配置する
	EHsAnalResult				EnsureSeismicColumns(IHsProgress* pProgress)
	{
		return m_bColumns && !m_bStale ? EHsAnalResult::Ok : BuildSeismicColumns(pProgress);
	}
	//	true:配置の後に、点数、開始日時、周波数、チャンネルの構成が変わった
	bool						IsSeismicStale() const		{ return m_bColumns && m_bStale;	}
	bool						IsSeismicArranged() const	{ return m_bColumns;		}
	//	配置した列数、ページなど。配置していなければ既定値
	const HsSeismicLayoutInfo&	GetSeismicInfo() const		{ return m_seismicInfo;	}
	//	列の面に重ねて描くもの。なければ nullptr
	const HsSeismicOverlay*		GetSeismicOverlay(int nGraph) const;

	//	設定の画面からの反映。X軸が変わっていれば表示範囲も変える
	void						ApplyCfg(const CHsLineChartCfgArray& cfg);
	//	pSelect は系列ごとの HS_CHART_SERIES 個の選択
	void						AutoScale(const bool* pSelect);
	//	軸の固定は全部の面で共通
	void						SetLockScale(bool bLock);

	//	読み取り線。変えたら NotifyLines を呼ぶ
	CHsReadLine&				GetLines()				{ return m_lines;					}
	const CHsReadLine&			GetLines() const		{ return m_lines;					}
	void						NotifyLines()			{ Notify(DOC_LINES);				}

	const CHsDispLimit&			GetDispLimit() const	{ return m_limit;					}
	void						SetDispLimit(const CHsDispLimit& limit);	// 表示制限を設定する

	//	遅れ時間の補正。「遅れ時間を無視」で false
	bool						IsDelayEnabled() const	{ return m_bDelay;					}
	void						SetDelayEnabled(bool bDelay);	// 遅れ時間の補正の有無を設定する

	// ---- 編集と保存 ----
	bool						IsModified() const		{ return m_bModified;				}
	void						SetModified(bool bModified);	// 変更フラグを設定し、変われば知らせる

	//	情報ページ1の項目(計測開始日時、計測装置名、コメント)を編集する。他の項目は何もしない
	void						EditFileInfo(EHsFileItem eItem, const char* pszText);
	//	情報ページ2の項目を編集する。受け付けない入力は、旧版と同じく無視する
	void						EditChannelInfo(int nCh, EHsChannelItem eItem, const char* pszText);
	bool						ChangeSamplingRate(int nType, float fRate);
	//	情報ページ2の拡張情報を置き換える。内容が変われば変更ありにする
	void						SetChannelExt(int nCh, const CHsExtInfo& ext);
	//	情報ページ4。変更フラグは立てない
	void						SetChannelSave(int nCh, bool bSave);
	void						SetChannelAffix(int nCh, const char* pszPre, const char* pszPost);
	//	系列の軸の範囲と桁を、チャンネルの値に戻す(旧版の ChangeGraph)。nCh が負なら全チャンネル
	void						ResetSeriesScale(int nCh);

	//	点数やチャンネルを変える編集。失敗や中止ではデータを変えない。
	//	bNotify が false なら、続けて呼んだ後に NotifyEdited を呼ぶ
	EHsEditResult				Append(const CHsDataMF& add, int64_t nGap, IHsProgress* pProgress, bool bNotify = true);
	//	時刻を合わせてまとめた結果(CHsTimeMerge::Build)を取り込む。data の内容は移される。
	//	データがあれば、それを最初のデータとしてまとめた結果であること。表示の範囲と読み取り線は、同じ時刻に移す。
	//	データがなければ、新しく読み込んだときと同じにして、変更ありにする
	void						AssignMerged(CHsDataMF& data, const HsTimeMergeResult& result);
	EHsEditResult				AppendBlank(int64_t nSteps, IHsProgress* pProgress);	// nSteps ステップの空のデータを後ろに追加する
	//	番号で覚えている設定は、挿入の後も同じチャンネルを指すようにずらす
	EHsEditResult				InsertChannels(int nAfter, int nType, int nCount, IHsProgress* pProgress);
	//	nStart から nEnd まで(両端を含む)を除く。範囲内の読み取り線は消し、後ろの線は前へずらす
	EHsEditResult				DeleteRange(int64_t nStart, int64_t nEnd, IHsProgress* pProgress);
	EHsEditResult				RemoveNoData(int nCh, double dThreshold, IHsProgress* pProgress);	// チャンネル nCh としきい値で欠測の行を除く
	//	add のチャンネルを加える(CHsDataEdit::Marge)。add は周波数を合わせたもの
	HsMargeResult				Marge(const CHsDataMF& add, int64_t nPosOrg, int64_t nPosAdd, IHsProgress* pProgress);
	//	表示範囲と部分トレンドの範囲を新しい点数に合わせ、変更フラグを立てて知らせる。ここでは読み取り線は変えない
	void						NotifyEdited();

	//	情報ページ3の設定。範囲と間隔はデータを開くたびに初期値になる
	CHsSaveRange&				SaveRange()				{ return m_saveRange;				}
	const CHsSaveRange&			SaveRange() const		{ return m_saveRange;				}
	int							GetDelimiter() const	{ return m_nDelimiter;				}
	void						SetDelimiter(int n)		{ m_nDelimiter = n;					}
	bool						IsSaveFromZero() const	{ return m_bFromZero;				}
	void						SetSaveFromZero(bool b)	{ m_bFromZero = b;					}
	//	テキスト保存の出力先
	const CHsString&			GetTextPath() const		{ return m_strTextPath;				}
	void						SetTextPath(const char* psz)	{ m_strTextPath = psz;		}

	//	表示中のデータを TMD 形式で保存する(HsSaveTmd)
	EHsSaveResult				SaveTmd(const char* pszUtf8Path, const HsTmdSaveOption& option, IHsProgress* pProgress);
	//	データに圧縮の方式(HS_TMD_COMPRESS_*)を記録する。変更フラグは立てず、知らせない
	void						SetCompressType(int32_t nCompress)	{ m_data.SetCompressType(nCompress);	}
	//	TMDの保存に成功した後の状態にする
	void						OnSaved(const char* pszUtf8Path, int32_t nCompress, EHsTmdMagic eMagic);

	//	数値表示するチャンネルのタグ。空なら全チャンネル
	const CHsStringArray&		GetDispTags() const		{ return m_astrDispTag;				}
	void						SetDispTags(const CHsStringArray& aTags);	// 数値表示するチャンネルのタグを設定する

	//	部分トレンドの範囲。nEnd は含まない
	int64_t						GetClipStart() const	{ return m_nClipStart;				}
	int64_t						GetClipEnd() const		{ return m_nClipEnd;				}
	int64_t						GetClipStep() const		{ return m_nClipStep;				}
	void						ClipData(int64_t nStart, int64_t nRange, int64_t nStep);
	//	統計の後の部分トレンドは、統計の区間を並べて表示する
	bool						IsClipStat() const		{ return m_bClipStat;				}
	void						SetClipStep(int64_t nStep);	// 部分トレンドの間隔を設定する(1 以上)

	// ---- 解析 ----
	CAnalysisState&				Anal()					{ return m_anal;					}
	const CAnalysisState&		Anal() const			{ return m_anal;					}
	//	nStart 以上 nEnd 未満を演算する。式がなければ何もしない
	EHsCalcResult				RunFormula(int64_t nStart, int64_t nEnd, IHsProgress* pProgress);
	//	Ok 以外ではデータを変えない
	EHsAnalResult				ApplyFilter(const HsFilterParam& param, const char* pszNewTag, IHsProgress* pProgress);
	//	フィルター設定の条件を順にかける。かけられない条件は飛ばして、理由を strError に返す
	EHsAnalResult				RunFilterList(IHsProgress* pProgress, CHsString& strError);
	//	区間がなければ前の結果を消して NoData。中止などでは前の結果を保つ。どちらも積算の結果は無効になる
	EHsAnalResult				RunStat(const CHsStatSegmentArray& aSegment, IHsProgress* pProgress);
	EHsAnalResult				RunIntegrate(IHsProgress* pProgress, CHsString& strError);		// 読み取り線の範囲を積算する。失敗の内容は strError に返す
	EHsAnalResult				RunHist(int64_t nStart, int64_t nEnd, IHsProgress* pProgress);	// nStart～nEnd の2次元頻度を求める
	//	読み取り線の位置
	void						GetLinePositions(CHsInt64Array& aPos) const;

	// ---- イベント一覧 ----
	//	条件(Anal().eventCond)でイベントを探す。Ok 以外では前の結果を保つ
	EHsAnalResult				RunEventList(IHsProgress* pProgress);
	//	nEvent 番(0 から)の区間を、前後に余白を付けて操作中の面に表示する。番号がなければ false
	bool						ShowEvent(int64_t nEvent);
	//	操作中の面の表示範囲の中央より後(bNext)か前にある、一番近いイベントの番号。なければ -1
	int64_t						FindEvent(bool bNext) const;

private:
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	グラフ1面分の状態
	//-----------------------------------------------------------------------------------------------------------------
	struct SGraphState
	{
		CHsLineChartCfgArray	cfg;					// 表示設定
		int64_t					nStart		= 0;		// 表示範囲の最初のデータ番号
		int64_t					nEnd		= 0;		// 表示範囲の最後のデータ番号
		int64_t					nOldStart	= 0;		// 直前の範囲
		int64_t					nOldEnd		= 0;		// 直前の範囲の最後のデータ番号
		uint64_t				nRevision	= 0;		// 曲線が変わるたびに増える番号
		bool					bArranged	= false;	// true:線の配置は、読込で自動で並べたまま
		CHsLineChartCfgArray	cfgBefore;				// bArranged のとき、自動で並べる前の設定
	};

	SGraphState&				Active()				{ return m_aGraph[m_nActive];		}
	const SGraphState&			Active() const			{ return m_aGraph[m_nActive];		}
	//	読み込んだデータに面の表示設定を合わせる。条件が合えば、距離順に並べる
	void						AssignCfg(SGraphState& graph);
	//	m_data と m_strPath を入れ替えた後に、表示の範囲、読み取り線、解析の結果、保存の設定を初期にして知らせる
	void						InitLoaded();
	//	全部の面の曲線が変わったことにする
	void						ForgetPoints()			{ m_bFound = false; m_bPoints = false;	}	// データが変わった
	void						TouchGraphs();
	//	列の面を、配置していない状態にする(データを開き直すか消すとき)
	void						ResetColumns();
	//	表示範囲の両端を、データの中に収める
	void						ClampRange(int64_t& nStart, int64_t& nEnd) const;
	//	nEvent 番の区間を表示するときの範囲(前後に余白を付ける)
	void						GetEventRange(int64_t nEvent, int64_t& nStart, int64_t& nEnd) const;
	//	点数が変わっていれば、イベント一覧の結果を消して true
	bool						DropStaleEvents();
	//	範囲を変えたら true。知らせるのは呼び出し元
	bool						ChangeRange(SGraphState& graph, int64_t nStart, int64_t nEnd, bool bRemember);
	void						UpdateAxisX(SGraphState& graph);	// 表示範囲に合わせて、X軸の設定の値を更新する
	//	nAt 番の位置にチャンネルを nCount 本挿入した後の番号にする。nChannels は挿入前の本数
	void						ShiftChannels(int nAt, int nCount, int nChannels);
	//	編集に成功したら保存範囲を合わせる。bRange は旧版が保存範囲を再計算する操作
	EHsEditResult				Edited(EHsEditResult eResult, bool bRange, bool bNotify = true);
	//	ステップ数が減ったとき、部分トレンドと面の範囲をデータの中に収める
	void						ClampRanges();
	//	全部の面を描き直す変更
	void						NotifyGraphs()			{ TouchGraphs(); Notify(DOC_GRAPH);	}
	void						Notify(unsigned nWhat)	{ if (m_pListener) { m_pListener->OnDocChanged(nWhat); }	}

	CHsDataMF					m_data;						// 表示中のデータ
	CHsSaveRange				m_saveRange;				// 保存の範囲の設定
	CHsString					m_strTextPath;				// テキスト保存の出力先
	int							m_nDelimiter	= 1;		// EHsDelimiter。起動中は保つ
	bool						m_bFromZero		= false;	// 起動中は保つ
	bool						m_bModified		= false;
	SGraphState					m_aGraph[GRAPH_COUNT];			// 面ごとの状態
	int							m_nActive		= GRAPH_SINGLE;	// 操作中の面
	CHsString					m_strPath;						// 読み込んだファイルのパス(UTF-8)
	CHsString					m_strFormat;					// 取り込んだ形式の表示名。TMD は空
	CHsReadLine					m_lines;						// 読み取り線
	CHsDispLimit				m_limit;						// 表示制限
	CHsStringArray				m_astrDispTag;					// 数値表示するチャンネルのタグ
	HsDistanceOption			m_distance;						// 距離順の配置の指定
	HsSeismicLayoutOption		m_seismic;						// 横分割の配置の指定
	CHsLayoutPointArray			m_aPoint;						// 地点の一覧と最大値
	bool						m_bFound		= false;		// true:m_aPoint の地点が今のデータのもの
	bool						m_bPoints		= false;		// true:最大値も今のデータのもの
	bool						m_bColumns		= false;		// true:列の面を配置した
	bool						m_bStale		= false;		// true:配置し直しが要る
	HsSeismicLayoutInfo			m_seismicInfo;					// 配置の結果
	HsSeismicOverlay			m_aOverlay[HS_LAYOUT_COLUMNS];	// 列の面に重ねて描くもの
	bool						m_bDelay		= true;			// true:遅れ時間を補正する
	int64_t						m_nClipStart	= 0;			// 部分トレンドの最初の位置
	int64_t						m_nClipEnd		= 0;			// 部分トレンドの終わりの位置(含まない)
	int64_t						m_nClipStep		= 1;			// 部分トレンドの間隔
	bool						m_bClipStat		= false;		// true:統計の区間を並べて表示する
	CAnalysisState				m_anal;							// 解析の条件と結果
	uint64_t					m_nDataSerial	= 0;			// データを開き直すか消すたびに増える番号
	IDocListener*				m_pListener		= nullptr;		// 変更の知らせ先。nullptr はなし
};
