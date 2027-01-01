//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（文書）
//	ファイル名	:	MuFTDRDoc.cpp
//	目的		:	文書クラス
//	作成		:	2026/12/22	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include "MuFTDRDoc.h"

#include <algorithm>
#include <cmath>

#include "core/HsChartScale.h"

namespace
{
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TextPathOf
	// [機能]	データのパスの拡張子を csv にする(旧版の「ファイル名」の初期値)
	// [引数]	strPath	: データのパス
	// [戻値]	テキスト保存の出力先のパス
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	CHsString TextPathOf(const CHsString& strPath)
	{
		const char*	psz		= strPath.GetData();
		int			nDot	= -1;
		// 最後の区切りより後ろにある「.」を探す----------------------------------------------------
		for (int i = 0; i < strPath.GetLength(); ++i)
		{
			if (psz[i] == '.')
			{
				nDot = i;
			}
			else if (psz[i] == '\\' || psz[i] == '/')
			{
				nDot = -1;
			}
		}
		CHsString	str	= nDot < 0 ? strPath : strPath.Left(nDot);
		str += ".csv";
		return str;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	HasShownTag
	// [機能]	表示する線の TAG が、データのチャンネルに1つでも一致するかを調べる
	// [引数]	cfg		: 表示設定
	//			data	: データ
	// [戻値]	true:一致する線がある
	// [備考]	表示しない線は見ない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool HasShownTag(const CHsLineChartCfgArray& cfg, const CHsDataMF& data)
	{
		for (int i = 1; i <= HS_CHART_SERIES && i < cfg.GetSize(); ++i)
		{
			if (cfg[i].m_bDisp && data.Tag2Index(cfg[i].m_strTag) >= 0)
			{
				return true;
			}
		}
		return false;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::Load
// [機能]	ファイルを読み込み、表示範囲、読み取り線、解析の結果などを初期化して知らせる
// [引数]	pszUtf8Path	: ファイル名(UTF-8)
//			pProgress	: 進み具合の表示と中止
//			pszCfgDir	: 取込みの cfg を探すフォルダー
//			pszReadPath	: nullptr でなければ、このファイルを読み、ファイル名は pszUtf8Path とする
// [戻値]	Ok 以外は失敗か中止で、前の内容を保つ
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsImportResult CMuFTDRDoc::Load(const char* pszUtf8Path, IHsProgress* pProgress, const char* pszCfgDir,
	const char* pszReadPath)
{
	const CHsString		strPath	= pszUtf8Path;		// 引数が m_strPath の中を指していてもよいように写す
	const HsImportPlugin*	pFormat	= nullptr;
	// ファイルの読込-------------------------------------------------------------------------------
	const EHsImportResult		eResult	= HsImportFile(pszReadPath ? pszReadPath : strPath.GetData(), m_data,
		pProgress, pszCfgDir, &pFormat);
	if (eResult != EHsImportResult::Ok)
	{
		return eResult;
	}
	if (pszReadPath)
	{
		m_data.SetFileName(strPath);
	}
	m_strPath	= strPath;
	m_strFormat	= pFormat ? pFormat->pszName : "";
	InitLoaded();
	return eResult;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::InitLoaded
// [機能]	読み込んだデータに合わせて、表示範囲、読み取り線、解析の結果などを初期化して知らせる
// [引数]	なし
// [戻値]	なし
// [備考]	m_data と m_strPath を設定してから呼ぶ
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMuFTDRDoc::InitLoaded()
{
	// 面ごとの表示設定と表示範囲-------------------------------------------------------------------
	for (int g = 0; g < GRAPH_COL1; ++g)
	{
		SGraphState&	graph	= m_aGraph[g];
		AssignCfg(graph);
		graph.nStart	= 0;
		graph.nEnd		= GetLast();
		// 軸の固定のときは、設定の X軸の範囲を表示する
		if (graph.cfg.m_bLockScale)
		{
			const CHsLineChartCfg&	cfgX	= graph.cfg[HS_CHART_X];
			ChangeRange(graph, m_data.GetPos(cfgX.m_nChannel, cfgX.m_dFrom),
				m_data.GetPos(cfgX.m_nChannel, cfgX.m_dTo), false);
		}
		graph.nOldStart	= 0;
		graph.nOldEnd	= 0;
	}
	ResetColumns();
	// 読み取り線、解析の結果、保存の設定の初期化---------------------------------------------------
	m_lines.RemoveAll();
	m_nClipStart	= 0;
	m_nClipEnd		= 0;
	m_bClipStat		= false;
	m_anal.stat		= CHsStatResult();
	m_anal.event	= CHsEventResult();
	m_saveRange.Reset(m_data);
	m_strTextPath	= TextPathOf(m_strPath);
	// 変更の知らせ---------------------------------------------------------------------------------
	const unsigned	nModified	= m_bModified ? DOC_MODIFIED : 0;
	m_bModified		= false;
	TouchGraphs();
	++m_nDataSerial;
	Notify(DOC_DATA | DOC_GRAPH | DOC_LINES | DOC_TABLE | nModified);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::AssignMerged
// [機能]	時刻を合わせてまとめたデータを取り込む
// [引数]	data	: まとめたデータ。内容は移される
//			result	: まとめた結果。今のデータの位置の移り方を使う
// [戻値]	なし
// [備考]	今のデータがあるときは編集。先頭が前に延びるか、周波数が上がると、位置で覚えている内容は移すか消す
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMuFTDRDoc::AssignMerged(CHsDataMF& data, const HsTimeMergeResult& result)
{
	if (!HasData())
	{
		m_data		= std::move(data);
		m_strPath.Empty();
		m_strFormat.Empty();
		InitLoaded();
		SetModified(true);
		return;
	}
	m_data	= std::move(data);
	const double	dFirst	= result.dFirstPos;
	const double	dRatio	= result.dFirstRatio;
	const bool		bMoved	= dFirst != 0.0 || dRatio != 1.0;
	if (bMoved)
	{
		const auto	Move	= [dFirst, dRatio](int64_t nPos)
		{
			return static_cast<int64_t>(std::llround(dFirst + static_cast<double>(nPos) * dRatio));
		};
		CHsInt64Array	anLine;
		if (anLine.SetSize(m_lines.GetSize()))
		{
			for (int64_t i = 0; i < m_lines.GetSize(); ++i)
			{
				anLine[i] = Move(m_lines.GetAt(i));
			}
			m_lines.Assign(std::move(anLine));
		}
		else
		{
			m_lines.RemoveAll();
		}
		for (SGraphState& graph : m_aGraph)
		{
			graph.nStart	= Move(graph.nStart);
			graph.nEnd		= Move(graph.nEnd);
			graph.nOldStart	= 0;
			graph.nOldEnd	= 0;
		}
		// 位置で持つ解析の結果は、消す
		m_nClipStart	= 0;
		m_nClipEnd		= 0;
		m_bClipStat		= false;
		m_anal.stat		= CHsStatResult();
		m_anal.event	= CHsEventResult();
	}
	Edited(EHsEditResult::Ok, true);
	if (bMoved)
	{
		Notify(DOC_LINES | DOC_STAT | DOC_EVENT);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::AssignCfg
// [機能]	読み込んだデータに面の表示設定を合わせる。条件が合えば、線を震央距離の順に並べる
// [引数]	graph	: 対象の面
// [戻値]	なし
// [備考]	自動で並べた配置は、利用者の設定とはみなさない。次の読込で、軸の固定がなければ並べる前の線に戻してから
//			判定する。これで、同じファイルは同じ配置になり、距離の情報のないデータは自動で並べる前と同じ表示になる。
//			自動で並べるのは、指定がオン、軸の固定がない、表示する線の TAG が1つも一致しない、対象で dist_km を持つ
//			観測点が2つ以上、のすべてを満たすとき
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMuFTDRDoc::AssignCfg(SGraphState& graph)
{
	const bool	bLock	= graph.cfg.m_bLockScale;
	// 前に自動で並べた線を戻す---------------------------------------------------------------------
	if (graph.bArranged && !bLock)
	{
		for (int i = 1; i <= HS_CHART_SERIES && i < graph.cfg.GetSize() && i < graph.cfgBefore.GetSize(); ++i)
		{
			graph.cfg[i] = graph.cfgBefore[i];
		}
	}
	graph.bArranged = false;
	const bool	bArrange	= m_distance.bAuto && !bLock && !HasShownTag(graph.cfg, m_data);
	const CHsLineChartCfgArray	before	= graph.cfg;
	graph.cfg.AssignChannels(m_data);
	// 距離順の配置---------------------------------------------------------------------------------
	if (bArrange)
	{
		// 観測点の数は、最大の本数が 1 でも分かるように、全部を並べて数える
		CHsLineChartCfgArray	all	= graph.cfg;
		if (HsLayoutByDistance(m_data, all, nullptr, m_distance.eTarget, HS_LAYOUT_LINES_MAX) >= 2)
		{
			CHsLineChartCfgArray	cfg	= graph.cfg;
			HsLayoutByDistance(m_data, cfg, nullptr, m_distance.eTarget, m_distance.nMaxLines);
			graph.cfg		= cfg;
			graph.cfgBefore	= before;
			graph.bArranged	= true;
		}
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::Clear
// [機能]	データ、読み取り線、クリップの範囲を消して知らせる(旧版の OnNewDocument)
// [引数]	なし
// [戻値]	なし
// [備考]	グラフ設定、表示制限、表示チャンネルは残す
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMuFTDRDoc::Clear()
{
	m_data = CHsDataMF();
	m_strPath.Empty();
	m_strFormat.Empty();
	m_lines.RemoveAll();
	for (SGraphState& graph : m_aGraph)
	{
		graph.nStart	= 0;
		graph.nEnd		= 0;
		graph.nOldStart	= 0;
		graph.nOldEnd	= 0;
	}
	ResetColumns();
	m_nClipStart	= 0;
	m_nClipEnd		= 0;
	m_bClipStat		= false;
	m_anal.stat		= CHsStatResult();
	m_anal.event	= CHsEventResult();
	m_saveRange		= CHsSaveRange();
	m_strTextPath.Empty();
	const unsigned	nModified	= m_bModified ? DOC_MODIFIED : 0;
	m_bModified		= false;
	TouchGraphs();
	++m_nDataSerial;
	Notify(DOC_DATA | DOC_GRAPH | DOC_LINES | DOC_TABLE | nModified);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::SetActiveGraph
// [機能]	操作中の面を替えて知らせる
// [引数]	nGraph	: 面の番号(GRAPH_～)。範囲外は何もしない
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMuFTDRDoc::SetActiveGraph(int nGraph)
{
	if (nGraph >= 0 && nGraph < GRAPH_COUNT && nGraph != m_nActive)
	{
		m_nActive = nGraph;
		Notify(DOC_ACTIVE);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::TouchGraphs
// [機能]	全部の面の曲線の番号を増やし、変わったことにする
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMuFTDRDoc::TouchGraphs()
{
	for (SGraphState& graph : m_aGraph)
	{
		++graph.nRevision;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::ResetColumns
// [機能]	列の面を、配置していない状態にする
// [引数]	なし
// [戻値]	なし
// [備考]	線は全部表示しない。全体の設定とX軸の単位は残し、範囲は全体にする。自動の配置はしない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMuFTDRDoc::ResetColumns()
{
	for (int g = GRAPH_COL1; g <= GRAPH_COL4; ++g)
	{
		SGraphState&	graph	= m_aGraph[g];
		graph.nStart	= 0;
		graph.nEnd		= GetLast();
		graph.nOldStart	= 0;
		graph.nOldEnd	= 0;
		if (HasData())
		{
			graph.cfg.AssignChannels(m_data);
			UpdateAxisX(graph);
		}
		for (int i = 1; i <= HS_CHART_SERIES && i < graph.cfg.GetSize(); ++i)
		{
			graph.cfg[i].m_bDisp	= false;
			graph.cfg[i].m_nShift	= 0;
		}
		m_aOverlay[g - GRAPH_COL1] = HsSeismicOverlay();
	}
	m_seismicInfo	= HsSeismicLayoutInfo();
	m_bColumns		= false;
	m_bStale		= false;
	ForgetPoints();
	m_aPoint.RemoveAll();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::LoadSeismicPoints
// [機能]	地点の一覧と最大値を求める。求めてあれば何もしない
// [引数]	pProgress	: 進み具合の表示と中止。nullptr は通知しない
// [戻値]	Ok、Canceled、NoMemory、データがなければ NoData
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsAnalResult CMuFTDRDoc::LoadSeismicPoints(IHsProgress* pProgress)
{
	if (!HasData())
	{
		return EHsAnalResult::NoData;
	}
	if (m_bPoints)
	{
		return EHsAnalResult::Ok;
	}
	if (!FindSeismicPoints())
	{
		return EHsAnalResult::NoMemory;
	}
	const EHsAnalResult	eResult	= HsCalcLayoutPeaks(m_data, m_aPoint, pProgress);
	m_bPoints = eResult == EHsAnalResult::Ok;
	return eResult;
}

// 地点の一覧だけを作る。作ってあれば何もしない
bool CMuFTDRDoc::FindSeismicPoints()
{
	m_bFound = m_bFound || (HasData() && HsFindLayoutPoints(m_data, m_aPoint));
	return m_bFound;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::BuildSeismicColumns
// [機能]	地震用の横分割の配置をして、列の面に入れる
// [引数]	pProgress	: 進み具合の表示と中止
// [戻値]	Ok 以外では何も変えない
// [備考]	線の色と太さは1面のグラフから。全体の設定とX軸は、配置済みなら左端の列から、まだなら1面のグラフから。
//			配置済みなら表示範囲を保ち、まだなら全体にする
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsAnalResult CMuFTDRDoc::BuildSeismicColumns(IHsProgress* pProgress)
{
	const EHsAnalResult	eResult	= LoadSeismicPoints(pProgress);
	if (eResult != EHsAnalResult::Ok)
	{
		return eResult;
	}
	if (m_aPoint.IsEmpty())
	{
		return EHsAnalResult::NoData;
	}
	// 設定の元-------------------------------------------------------------------------------------
	const CHsLineChartCfgArray&	single	= m_aGraph[GRAPH_SINGLE].cfg;
	CHsLineChartCfgArray		base	= single;
	if (m_bColumns)
	{
		const CHsLineChartCfgArray&	column	= m_aGraph[GRAPH_COL1].cfg;
		base[HS_CHART_X]		= column[HS_CHART_X];
		base.m_dwColorBG		= column.m_dwColorBG;
		base.m_dwColorText		= column.m_dwColorText;
		base.m_dwColorGrid		= column.m_dwColorGrid;
		base.m_dwColorReadLine	= column.m_dwColorReadLine;
		base.m_nLegendMode		= column.m_nLegendMode;
		base.m_bLockXScale		= column.m_bLockXScale;
	}
	HsSeismicLayoutResult	result;
	if (!HsBuildSeismicLayout(m_data, m_aPoint, m_seismic, base, result))
	{
		return EHsAnalResult::NoMemory;
	}
	// 反映-----------------------------------------------------------------------------------------
	const int64_t	nStart		= m_bColumns ? m_aGraph[GRAPH_COL1].nStart : 0;
	const int64_t	nEnd		= m_bColumns ? m_aGraph[GRAPH_COL1].nEnd : GetLast();
	const bool		bColumns	= m_bColumns;
	for (int g = GRAPH_COL1; g <= GRAPH_COL4; ++g)
	{
		SGraphState&	graph	= m_aGraph[g];
		graph.cfg				= result.acfg[g - GRAPH_COL1];
		graph.cfg.m_bLockScale	= single.m_bLockScale;
		graph.nStart			= nStart;
		graph.nEnd				= nEnd;
		if (!bColumns)
		{
			graph.nOldStart	= 0;
			graph.nOldEnd	= 0;
		}
		UpdateAxisX(graph);
		++graph.nRevision;
		m_aOverlay[g - GRAPH_COL1] = std::move(result.aOverlay[g - GRAPH_COL1]);
	}
	m_seismicInfo	= std::move(result.info);
	m_seismic.nPage	= m_seismicInfo.nPage;
	m_bColumns		= true;
	m_bStale		= false;
	Notify(DOC_GRAPH | DOC_COLUMNS);
	return EHsAnalResult::Ok;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::GetSeismicOverlay
// [機能]	面に重ねて描くものを返す
// [引数]	nGraph	: 面の番号(GRAPH_～)
// [戻値]	列の面で、描くものがあればそれ。なければ nullptr
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
const HsSeismicOverlay* CMuFTDRDoc::GetSeismicOverlay(int nGraph) const
{
	if (!HsIsColumnGraph(nGraph) || !m_bColumns)
	{
		return nullptr;
	}
	const HsSeismicOverlay&	overlay	= m_aOverlay[nGraph - GRAPH_COL1];
	return overlay.axis.bUse || !overlay.aMark.IsEmpty() || overlay.bAligned ? &overlay : nullptr;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::SetRange
// [機能]	操作中の面の表示範囲を変えて知らせる
// [引数]	nStart		: 最初のデータ番号
//			nEnd		: 最後のデータ番号(範囲に含む)
//			bRemember	: true:変更前の範囲を「前の表示」にする
// [戻値]	なし
// [備考]	横分割の列の面は、4列とも同じにする
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMuFTDRDoc::SetRange(int64_t nStart, int64_t nEnd, bool bRemember)
{
	bool	bChanged	= false;
	if (HsIsColumnGraph(m_nActive))
	{
		for (int g = GRAPH_COL1; g <= GRAPH_COL4; ++g)
		{
			bChanged = ChangeRange(m_aGraph[g], nStart, nEnd, bRemember) || bChanged;
		}
	}
	else
	{
		bChanged = ChangeRange(Active(), nStart, nEnd, bRemember);
	}
	if (bChanged)
	{
		Notify(DOC_GRAPH);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::ChangeRange
// [機能]	面の表示範囲を、データの中に収めて変える
// [引数]	graph		: 対象の面
//			nStart		: 最初のデータ番号
//			nEnd		: 最後のデータ番号
//			bRemember	: true:変更前の範囲を「前の表示」にする
// [戻値]	true:範囲が変わった、false:データがないか同じ範囲
// [備考]	知らせるのは呼び出し元
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CMuFTDRDoc::ChangeRange(SGraphState& graph, int64_t nStart, int64_t nEnd, bool bRemember)
{
	if (!HasData())
	{
		return false;
	}
	ClampRange(nStart, nEnd);
	if (nStart == graph.nStart && nEnd == graph.nEnd)
	{
		return false;
	}
	// 範囲の更新-----------------------------------------------------------------------------------
	if (bRemember)
	{
		graph.nOldStart	= graph.nStart;
		graph.nOldEnd	= graph.nEnd;
	}
	graph.nStart	= nStart;
	graph.nEnd		= nEnd;
	UpdateAxisX(graph);
	++graph.nRevision;
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::ClampRange
// [機能]	表示範囲の幅と左端を、データの中に収める
// [引数]	nStart	: 最初のデータ番号
//			nEnd	: 最後のデータ番号
// [戻値]	なし
// [備考]	幅は1点以上にする
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMuFTDRDoc::ClampRange(int64_t& nStart, int64_t& nEnd) const
{
	const int64_t	nLast	= GetLast();
	const int64_t	nWidth	= std::clamp<int64_t>(nEnd - nStart, std::min<int64_t>(1, nLast), nLast);
	nStart	= std::clamp<int64_t>(nStart, 0, nLast - nWidth);
	nEnd	= nStart + nWidth;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::ScrollTo
// [機能]	表示の幅を変えずに、左端を移す
// [引数]	nStart		: 左端のデータ番号。データの中に収める
//			bRemember	: true:変更前の範囲を「前の表示」にする
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMuFTDRDoc::ScrollTo(int64_t nStart, bool bRemember)
{
	const int64_t	nWidth	= GetEnd() - GetStart();
	nStart = std::clamp<int64_t>(nStart, 0, std::max<int64_t>(0, GetLast() - nWidth));
	SetRange(nStart, nStart + nWidth, bRemember);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::RestorePrevious
// [機能]	直前の表示範囲に戻す。戻せなければ何もしない
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMuFTDRDoc::RestorePrevious()
{
	if (CanRestore())
	{
		SetRange(Active().nOldStart, Active().nOldEnd);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::ApplyCfg
// [機能]	設定の画面の内容を操作中の面に反映する
// [引数]	cfg	: 表示設定
// [戻値]	なし
// [備考]	軸は全部の面で固定になる。背景、文字、グリッド、読み取り線の色は、1面のグラフと横分割の列で同じにする。
//			2面の色は面ごとのまま(旧版)
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMuFTDRDoc::ApplyCfg(const CHsLineChartCfgArray& cfg)
{
	SGraphState&			graph	= Active();
	const CHsLineChartCfg	cfgOld	= graph.cfg[HS_CHART_X];
	graph.cfg		= cfg;
	graph.bArranged	= false;		// 利用者の設定になった
	SetLockScale(true);
	const CHsLineChartCfg&	cfgX	= graph.cfg[HS_CHART_X];
	// 横分割の列は、線ごとの設定のほかを全部の列に写す。色は1面のグラフとも同じにする
	const bool	bColumn	= HsIsColumnGraph(m_nActive);
	for (int g = 0; g < GRAPH_COUNT && (bColumn || m_nActive == GRAPH_SINGLE); ++g)
	{
		if (g == m_nActive || (g != GRAPH_SINGLE && !HsIsColumnGraph(g)))
		{
			continue;
		}
		CHsLineChartCfgArray&	other	= m_aGraph[g].cfg;
		if (bColumn && HsIsColumnGraph(g))
		{
			other[HS_CHART_X]	= cfgX;
			other.m_nLegendMode	= cfg.m_nLegendMode;
			other.m_bClip		= cfg.m_bClip;
			other.m_bLockXScale	= cfg.m_bLockXScale;
		}
		other.m_dwColorBG		= cfg.m_dwColorBG;
		other.m_dwColorText		= cfg.m_dwColorText;
		other.m_dwColorGrid		= cfg.m_dwColorGrid;
		other.m_dwColorReadLine	= cfg.m_dwColorReadLine;
		++m_aGraph[g].nRevision;
	}
	// 時間と番号の往復は切り捨てでずれるので、変わっていなければ範囲は動かさない
	if (cfgX.m_nChannel != cfgOld.m_nChannel || cfgX.m_dFrom != cfgOld.m_dFrom || cfgX.m_dTo != cfgOld.m_dTo)
	{
		SetRange(m_data.GetPos(cfgX.m_nChannel, cfgX.m_dFrom), m_data.GetPos(cfgX.m_nChannel, cfgX.m_dTo));
	}
	++graph.nRevision;
	Notify(DOC_GRAPH);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::SetLockScale
// [機能]	全部の面の軸の固定を設定する
// [引数]	bLock	: true:固定する
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMuFTDRDoc::SetLockScale(bool bLock)
{
	for (SGraphState& graph : m_aGraph)
	{
		graph.cfg.m_bLockScale = bLock;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::AutoScale
// [機能]	操作中の面の表示範囲で、選んだ系列の軸の範囲を自動で決める
// [引数]	pSelect	: 系列ごとの HS_CHART_SERIES 個の選択
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMuFTDRDoc::AutoScale(const bool* pSelect)
{
	// 旧版と同じく、終わりの位置は含まない
	SGraphState&	graph	= Active();
	if (HasData() && HsAutoScale(graph.cfg, m_data, graph.nStart, graph.nEnd, pSelect, m_bDelay))
	{
		++graph.nRevision;
		Notify(DOC_GRAPH);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::SetDispLimit
// [機能]	表示制限を設定し、全部の面を描き直す
// [引数]	limit	: 表示制限
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMuFTDRDoc::SetDispLimit(const CHsDispLimit& limit)
{
	m_limit = limit;
	NotifyGraphs();
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::SetDelayEnabled
// [機能]	遅れ時間の補正の有無を設定し、グラフ、読み取り線、表を更新させる
// [引数]	bDelay	: true:補正する
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMuFTDRDoc::SetDelayEnabled(bool bDelay)
{
	m_bDelay = bDelay;
	TouchGraphs();
	Notify(DOC_GRAPH | DOC_LINES | DOC_TABLE);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::SetDispTags
// [機能]	数値表示するチャンネルのタグを設定する
// [引数]	aTags	: タグの一覧。空なら全チャンネル
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMuFTDRDoc::SetDispTags(const CHsStringArray& aTags)
{
	m_astrDispTag = aTags;
	Notify(DOC_TABLE);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::ClipData
// [機能]	部分トレンドの範囲と間隔を設定する
// [引数]	nStart	: 最初の位置
//			nRange	: 点数。0 以下なら最後まで
//			nStep	: 間隔(1 以上にする)
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMuFTDRDoc::ClipData(int64_t nStart, int64_t nRange, int64_t nStep)
{
	if (!HasData())
	{
		return;
	}
	const int64_t	nSteps	= m_data.GetSteps();
	m_nClipStart	= std::clamp<int64_t>(nStart, 0, nSteps);
	m_nClipStep		= std::max<int64_t>(nStep, 1);
	m_nClipEnd		= std::min(m_nClipStart + (nRange > 0 ? nRange : nSteps), nSteps);
	m_bClipStat		= false;
	Notify(DOC_TABLE);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::SetClipStep
// [機能]	部分トレンドの間隔を設定する。知らせない
// [引数]	nStep	: 間隔(1 以上にする)
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMuFTDRDoc::SetClipStep(int64_t nStep)
{
	m_nClipStep = std::max<int64_t>(nStep, 1);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::RunFormula
// [機能]	演算式を実行し、グラフと値を更新させる
// [引数]	nStart		: 最初の位置
//			nEnd		: 終わりの位置(含まない)
//			pProgress	: 進み具合の表示と中止
// [戻値]	演算の結果。式がなければ Ok
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsCalcResult CMuFTDRDoc::RunFormula(int64_t nStart, int64_t nEnd, IHsProgress* pProgress)
{
	if (!m_anal.formula.IsValid())
	{
		return EHsCalcResult::Ok;
	}
	const EHsCalcResult	eResult	= m_anal.formula.CalcSingleData(m_data, nStart, nEnd, pProgress);
	// 式の誤りでも、出力のチャンネルは追加されている
	if (eResult != EHsCalcResult::Canceled && eResult != EHsCalcResult::NoMemory && eResult != EHsCalcResult::NoData)
	{
		ForgetPoints();
		TouchGraphs();
		Notify(DOC_VALUES);
	}
	return eResult;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::ApplyFilter
// [機能]	フィルターをかけ、成功すればグラフと値を更新させる
// [引数]	param		: フィルターの条件
//			pszNewTag	: 出力のタグ名
//			pProgress	: 進み具合の表示と中止
// [戻値]	Ok 以外ではデータを変えない
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsAnalResult CMuFTDRDoc::ApplyFilter(const HsFilterParam& param, const char* pszNewTag, IHsProgress* pProgress)
{
	const EHsAnalResult	eResult	= HsApplyFilter(m_data, param, pszNewTag, pProgress);
	if (eResult == EHsAnalResult::Ok)
	{
		ForgetPoints();
		TouchGraphs();
		Notify(DOC_VALUES);
	}
	return eResult;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::RunFilterList
// [機能]	フィルター設定の条件を順にかけ、結果が1つでもあればグラフと値を更新させる
// [引数]	pProgress	: 進み具合の表示と中止
//			strError	: かけられなかった条件と理由を返す
// [戻値]	フィルターの結果
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsAnalResult CMuFTDRDoc::RunFilterList(IHsProgress* pProgress, CHsString& strError)
{
	int					nDone	= 0;
	const EHsAnalResult	eResult	= HsRunFilterList(m_data, m_anal.filterList, pProgress, nDone, strError);
	if (nDone > 0)
	{
		ForgetPoints();
		TouchGraphs();
		Notify(DOC_VALUES);
	}
	return eResult;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::RunStat
// [機能]	区間ごとの統計を求める
// [引数]	aSegment	: 区間の一覧
//			pProgress	: 進み具合の表示と中止
// [戻値]	区間がなければ NoData、他は計算の結果
// [備考]	区間がなければ前の結果を消し、中止などでは前の結果を保つ。どちらも積算の結果は無効になる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsAnalResult CMuFTDRDoc::RunStat(const CHsStatSegmentArray& aSegment, IHsProgress* pProgress)
{
	m_anal.bIntegCalculated = false;
	if (aSegment.IsEmpty())
	{
		m_anal.stat = CHsStatResult();
		Notify(DOC_STAT);
		return EHsAnalResult::NoData;
	}
	const EHsAnalResult	eResult	= HsCalcStat(m_data, aSegment, m_bDelay, m_anal.stat, pProgress);
	if (eResult == EHsAnalResult::Ok)
	{
		m_bClipStat = true;
		Notify(DOC_STAT);
	}
	return eResult;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::RunIntegrate
// [機能]	読み取り線の位置から積算し、結果を統計と部分トレンドにも反映する
// [引数]	pProgress	: 進み具合の表示と中止
//			strError	: 失敗の内容の出力先
// [戻値]	計算の結果
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsAnalResult CMuFTDRDoc::RunIntegrate(IHsProgress* pProgress, CHsString& strError)
{
	CHsInt64Array	aPos;
	GetLinePositions(aPos);
	const EHsAnalResult	eResult	= HsCalcIntegrate(m_data, m_anal.idc, aPos, m_bDelay, m_anal.integ, pProgress,
		&strError);
	if (eResult != EHsAnalResult::Ok)
	{
		return eResult;
	}
	// 結果の反映-----------------------------------------------------------------------------------
	m_anal.bIntegCalculated	= true;
	m_anal.stat				= m_anal.integ.GetStat();
	// 積算の範囲は、次の統計処理の初期値になり、最後の読み取り線の範囲を部分トレンドにする
	CHsIntegralDataArray	info	= m_anal.idc;
	info.SetPos(m_data.GetSmpRateHz());
	m_anal.nAvgOffset	= info.m_rngInfo.m_naDelay[0];
	m_anal.nAvgRange	= info.m_rngInfo.m_naRange[0];
	m_anal.nAvgStep		= 1;
	ClipData(aPos[aPos.GetSize() - 1] + m_anal.nAvgOffset, m_anal.nAvgRange, info.m_rngInfo.m_nDispTrendStep);
	Notify(DOC_STAT | DOC_INTEG);
	return eResult;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::RunHist
// [機能]	2次元頻度を求め、成功すれば知らせる
// [引数]	nStart		: 最初の位置
//			nEnd		: 終わりの位置
//			pProgress	: 進み具合の表示と中止
// [戻値]	計算の結果
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsAnalResult CMuFTDRDoc::RunHist(int64_t nStart, int64_t nEnd, IHsProgress* pProgress)
{
	const EHsAnalResult	eResult	= HsCalcHist2D(m_data, m_anal.histX, m_anal.histY, nStart, nEnd, m_anal.hist, pProgress);
	if (eResult == EHsAnalResult::Ok)
	{
		Notify(DOC_HIST);
	}
	return eResult;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::GetLinePositions
// [機能]	読み取り線の位置の一覧を作る
// [引数]	aPos	: 出力先。前の内容は消す
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMuFTDRDoc::GetLinePositions(CHsInt64Array& aPos) const
{
	aPos.RemoveAll();
	for (int64_t i = 0; i < m_lines.GetSize(); ++i)
	{
		aPos.Add(m_lines.GetAt(i));
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::SetModified
// [機能]	変更フラグを設定し、変われば知らせる
// [引数]	bModified	: true:変更あり
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMuFTDRDoc::SetModified(bool bModified)
{
	if (bModified != m_bModified)
	{
		m_bModified = bModified;
		Notify(DOC_MODIFIED);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::SaveTmd
// [機能]	表示中のデータを TMD 形式で保存する
// [引数]	pszUtf8Path	: 保存先(UTF-8)
//			option		: 保存の指定
//			pProgress	: 進み具合の表示と中止
// [戻値]	保存の結果
// [備考]	接点の組は、一部だけが保存対象でも、保存で全部が保存対象になる(HsSaveTmd が SetChannelSave を呼ぶ)。
//			パスと変更フラグは変えず、知らせない。上書きと名前を付けた保存では、成功した後に呼び出し元が
//			OnSaved を呼ぶ(表示範囲の保存では呼ばない)
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsSaveResult CMuFTDRDoc::SaveTmd(const char* pszUtf8Path, const HsTmdSaveOption& option, IHsProgress* pProgress)
{
	return HsSaveTmd(m_data, pszUtf8Path, option, pProgress);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::EditFileInfo
// [機能]	情報ページ1の計測開始日時、計測装置名、コメントを編集する
// [引数]	eItem	: 情報ページ1の項目。計測開始日時、計測装置名、コメント1～4。他は何もしない
//			pszText	: 入力した文字列
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMuFTDRDoc::EditFileInfo(EHsFileItem eItem, const char* pszText)
{
	if (m_data.GetChannels() <= 0 || eItem < EHsFileItem::StartTime || eItem > EHsFileItem::Comment4)
	{
		return;
	}
	const int	nComment	= static_cast<int>(eItem) - static_cast<int>(EHsFileItem::Comment1);	// コメントの番号
	// 項目に対応する今の値
	const auto	Get	= [this, eItem, nComment]() -> CHsString
	{
		return eItem == EHsFileItem::StartTime ? m_data.GetStartTimeText()
			: eItem == EHsFileItem::DeviceName ? m_data.GetDeviceName() : m_data.GetComment(nComment);
	};
	const CHsString	strOld	= Get();
	// 値の書き換え---------------------------------------------------------------------------------
	if (eItem == EHsFileItem::StartTime)
	{
		m_data.SetStartTimeText(pszText);
	}
	else if (eItem == EHsFileItem::DeviceName)
	{
		m_data.SetMeasDeviceName(pszText);
	}
	else
	{
		m_data.SetComment(nComment, pszText);
	}
	const bool	bChanged	= !(Get() == strOld);
	if (bChanged)
	{
		SetModified(true);
	}
	// 開始日時は、結果の表とグラフの日時にも使う
	if (bChanged && eItem == EHsFileItem::StartTime)
	{
		ForgetPoints();
		m_bStale	= true;
	}
	Notify(bChanged && eItem == EHsFileItem::StartTime ? DOC_EDIT | DOC_TABLE | DOC_INTEG | DOC_GRAPH : DOC_EDIT);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::EditChannelInfo
// [機能]	情報ページ2のチャンネル情報を編集し、軸の範囲や表示範囲も合わせる
// [引数]	nCh		: チャンネル番号。範囲外は何もしない
//			eItem	: 情報ページ2の項目。名称、単位、数値、遅れ時間。番号と型は何もしない
//			pszText	: 入力した文字列
// [戻値]	なし
// [備考]	受け付けない入力は、旧版と同じく無視する
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMuFTDRDoc::EditChannelInfo(int nCh, EHsChannelItem eItem, const char* pszText)
{
	if (nCh < 0 || nCh >= m_data.GetChannels())
	{
		return;
	}
	// 編集前の内容---------------------------------------------------------------------------------
	const int64_t		nSteps	= m_data.GetSteps();
	const CHsScaleData	old		= m_data.GetChannel(nCh);
	const CHsString		str		= pszText;
	const float			fValue	= static_cast<float>(str.Double());
	const bool			bScale	= eItem >= EHsChannelItem::Min;	// 軸の範囲を戻す。名称と単位では戻さない
	// 項目ごとの書き換え---------------------------------------------------------------------------
	switch (eItem)
	{
	case EHsChannelItem::DeviceName:	m_data.SetChannelText(nCh, EHsChannelText::DeviceName, str);	break;
	case EHsChannelItem::DataName:		m_data.SetChannelText(nCh, EHsChannelText::DataName, str);		break;
	case EHsChannelItem::TagName:		m_data.SetChannelText(nCh, EHsChannelText::TagName, str);		break;
	case EHsChannelItem::Unit:			m_data.SetChannelText(nCh, EHsChannelText::Unit, str);			break;
	case EHsChannelItem::Min:			m_data.SetChannelValue(nCh, EHsChannelValue::Min, fValue);		break;
	case EHsChannelItem::Max:			m_data.SetChannelValue(nCh, EHsChannelValue::Max, fValue);		break;
	case EHsChannelItem::Zero:			m_data.SetChannelValue(nCh, EHsChannelValue::Zero, fValue);		break;
	case EHsChannelItem::Full:			m_data.SetChannelValue(nCh, EHsChannelValue::Full, fValue);		break;
	case EHsChannelItem::Slope:			m_data.SetChannelValue(nCh, EHsChannelValue::Slope, fValue);	break;
	case EHsChannelItem::Offset:		m_data.SetChannelValue(nCh, EHsChannelValue::Offset, fValue);	break;
	case EHsChannelItem::Digit:			m_data.SetChannelDigit(nCh, str.Int());							break;
	case EHsChannelItem::Delay:			m_data.SetChannelDelay(nCh, fValue);							break;
	default:	return;
	}
	// 変更の有無-----------------------------------------------------------------------------------
	const CHsScaleData&	now	= m_data.GetChannel(nCh);
	const bool	bChanged	= !(now.GetDeviceName() == old.GetDeviceName() && now.GetDataName() == old.GetDataName()
		&& now.GetTagName() == old.GetTagName() && now.GetUnit() == old.GetUnit()
		&& now.GetMin() == old.GetMin() && now.GetMax() == old.GetMax() && now.GetZero() == old.GetZero()
		&& now.GetFull() == old.GetFull() && now.GetSlope() == old.GetSlope() && now.GetOffset() == old.GetOffset()
		&& now.GetDigit() == old.GetDigit() && now.GetDelay() == old.GetDelay());
	if (bChanged)
	{
		ForgetPoints();
		SetModified(true);
	}
	// 軸の範囲の更新と知らせ-----------------------------------------------------------------------
	const bool	bSteps	= m_data.GetSteps() != nSteps;
	if (bSteps)
	{
		ClampRanges();
	}
	// 点数かチャンネルの分類が変わると、横分割の配置は古くなる
	if (bSteps || (bChanged && (eItem == EHsChannelItem::TagName || eItem == EHsChannelItem::Unit)))
	{
		m_bStale = true;
	}
	if (bScale)
	{
		ResetSeriesScale(nCh);
	}
	if (bChanged)
	{
		NotifyGraphs();		// 凡例の名前と、遅れ時間
	}
	const unsigned	nEvent	= DropStaleEvents() ? DOC_EVENT : 0;
	Notify(DOC_EDIT | (bSteps ? DOC_STEPS : 0) | nEvent);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::ChangeSamplingRate
// [機能]	サンプリングの指定を変え、ステップ数が変われば表示範囲を収める
// [引数]	nType	: 指定の種類
//			fRate	: 指定の値
// [戻値]	true:変更できた、false:チャンネルがないか受け付けない値
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CMuFTDRDoc::ChangeSamplingRate(int nType, float fRate)
{
	const int		nOldType	= m_data.GetRateType();
	const float		fOldRate	= m_data.GetRate();
	const int64_t	nSteps		= m_data.GetSteps();
	if (m_data.GetChannels() <= 0 || !m_data.ChangeSamplingRate(nType, fRate))
	{
		return false;
	}
	if (nType != nOldType || fRate != fOldRate)
	{
		ForgetPoints();
		m_bStale	= true;
		SetModified(true);
	}
	const bool	bSteps	= m_data.GetSteps() != nSteps;
	if (bSteps)
	{
		ClampRanges();
	}
	// 旧版と同じく、グラフは描き直さない
	const unsigned	nEvent	= DropStaleEvents() ? DOC_EVENT : 0;
	Notify(DOC_EDIT | (bSteps ? DOC_STEPS : 0) | nEvent);
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::SetChannelExt
// [機能]	チャンネルの拡張情報を置き換える。内容が変われば変更フラグを立てる
// [引数]	nCh	: チャンネル番号。範囲外は何もしない
//			ext	: 拡張情報
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMuFTDRDoc::SetChannelExt(int nCh, const CHsExtInfo& ext)
{
	if (nCh >= 0 && nCh < m_data.GetChannels() && m_data.GetChannel(nCh).GetExt() != ext
		&& m_data.SetChannelExt(nCh, ext))
	{
		ForgetPoints();
		m_bStale	= true;
		SetModified(true);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::SetChannelSave
// [機能]	情報ページ4の保存するかどうかを設定する。変更フラグは立てない
// [引数]	nCh		: チャンネル番号
//			bSave	: true:保存する
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMuFTDRDoc::SetChannelSave(int nCh, bool bSave)
{
	if (m_data.SetChannelSave(nCh, bSave))
	{
		Notify(DOC_TABLE);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::SetChannelAffix
// [機能]	情報ページ4の名称の前後に付ける文字を設定する。変更フラグは立てない
// [引数]	nCh		: チャンネル番号
//			pszPre	: 前に付ける文字列
//			pszPost	: 後に付ける文字列
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMuFTDRDoc::SetChannelAffix(int nCh, const char* pszPre, const char* pszPost)
{
	if (m_data.SetChannelAffix(nCh, pszPre, pszPost))
	{
		Notify(DOC_EDIT);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::ResetSeriesScale
// [機能]	系列の軸の範囲と桁を、チャンネルの値に戻す(旧版の ChangeGraph)
// [引数]	nCh	: チャンネル番号。負なら全チャンネル
// [戻値]	なし
// [備考]	軸を固定した面は、桁だけを合わせる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMuFTDRDoc::ResetSeriesScale(int nCh)
{
	bool	bAny	= false;
	for (SGraphState& graph : m_aGraph)
	{
		bool	bChanged	= false;
		// 系列ごとの更新([0] は X軸)---------------------------------------------------------------
		for (int i = 1; i <= HS_CHART_SERIES && i < graph.cfg.GetSize(); ++i)
		{
			CHsLineChartCfg&	cfg	= graph.cfg[i];
			if (cfg.m_nChannel < 0 || cfg.m_nChannel >= m_data.GetChannels() || (nCh >= 0 && cfg.m_nChannel != nCh))
			{
				continue;
			}
			const CHsScaleData&	channel	= m_data.GetChannel(cfg.m_nChannel);
			// 軸の範囲は、固定していない面だけ戻す
			if (!graph.cfg.m_bLockScale)
			{
				const CHsLineChartCfg	old	= cfg;
				cfg.SetChannelRange(channel);
				bChanged = bChanged || cfg.m_dFrom != old.m_dFrom || cfg.m_dTo != old.m_dTo || cfg.m_dTick != old.m_dTick
					|| cfg.m_nDigit != old.m_nDigit;
			}
			// 表示の桁
			if (cfg.m_nDigit != channel.GetDigit())
			{
				cfg.m_nDigit	= channel.GetDigit();
				bChanged		= true;
			}
		}
		if (bChanged)
		{
			++graph.nRevision;
			bAny = true;
		}
	}
	if (bAny)
	{
		Notify(DOC_GRAPH);
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::OnSaved
// [機能]	TMD の保存に成功した後の状態にする
// [引数]	pszUtf8Path	: 保存したファイル名(UTF-8)
//			nCompress	: 保存した圧縮の種類
//			eMagic		: 保存した TMD の種類
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMuFTDRDoc::OnSaved(const char* pszUtf8Path, int32_t nCompress, EHsTmdMagic eMagic)
{
	const CHsString	strPath	= pszUtf8Path;
	m_data.SetCompressType(nCompress);
	m_data.SetMagicType(eMagic);
	m_data.SetFileName(strPath);
	m_strPath = strPath;
	m_strFormat.Empty();
	SetModified(false);
	Notify(DOC_EDIT);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::Append
// [機能]	データを後ろにつなぐ
// [引数]	add			: つなぐデータ
//			nGap		: 間に空けるステップ数
//			pProgress	: 進み具合の表示と中止
//			bNotify		: false:続けて呼んだ後に NotifyEdited を呼ぶ
// [戻値]	編集の結果
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsEditResult CMuFTDRDoc::Append(const CHsDataMF& add, int64_t nGap, IHsProgress* pProgress, bool bNotify)
{
	return Edited(CHsDataEdit::Append(m_data, add, nGap, pProgress), true, bNotify);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::Marge
// [機能]	add のチャンネルを、重ね合わせる点を合わせて加える
// [引数]	add			: 周波数を合わせた追加データ
//			nPosOrg		: 現在データの重ね合わせる点
//			nPosAdd		: 追加データの重ね合わせる点
//			pProgress	: 進み具合の表示と中止
// [戻値]	マージの結果
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
HsMargeResult CMuFTDRDoc::Marge(const CHsDataMF& add, int64_t nPosOrg, int64_t nPosAdd, IHsProgress* pProgress)
{
	const HsMargeResult	result	= CHsDataEdit::Marge(m_data, add, nPosOrg, nPosAdd, pProgress, false);
	Edited(result.eResult, false);		// 旧版は、保存範囲を再計算しない
	return result;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::AppendBlank
// [機能]	空のデータを後ろに追加する
// [引数]	nSteps		: 追加するステップ数
//			pProgress	: 進み具合の表示と中止
// [戻値]	編集の結果
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsEditResult CMuFTDRDoc::AppendBlank(int64_t nSteps, IHsProgress* pProgress)
{
	return Edited(CHsDataEdit::AppendBlank(m_data, nSteps, pProgress), true);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::InsertChannels
// [機能]	チャンネルを挿入し、番号で覚えている設定をずらす
// [引数]	nAfter		: 挿入する位置の指定(CHsDataEdit::InsertPos で位置にする)
//			nType		: 追加するチャンネルの型
//			nCount		: 追加する本数
//			pProgress	: 進み具合の表示と中止
// [戻値]	編集の結果
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsEditResult CMuFTDRDoc::InsertChannels(int nAfter, int nType, int nCount, IHsProgress* pProgress)
{
	const int			nChannels	= m_data.GetChannels();
	const int			nAt			= CHsDataEdit::InsertPos(nAfter, nChannels);
	const EHsEditResult	eResult		= CHsDataEdit::InsertChannels(m_data, nAfter, nType, nCount, pProgress);
	if (eResult == EHsEditResult::Ok)
	{
		ShiftChannels(nAt, nCount, nChannels);
	}
	return Edited(eResult, false);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::ShiftChannels
// [機能]	チャンネルの挿入に合わせ、設定と統計の結果のチャンネル番号をずらす
// [引数]	nAt			: 挿入した位置
//			nCount		: 挿入した本数
//			nChannels	: 挿入前の本数
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMuFTDRDoc::ShiftChannels(int nAt, int nCount, int nChannels)
{
	const auto	Shift	= [=](int& nCh) { nCh = HsShiftChannel(nCh, nAt, nCount, nChannels); };
	for (SGraphState& graph : m_aGraph)
	{
		for (int i = 1; i <= HS_CHART_SERIES && i < graph.cfg.GetSize(); ++i)		// [0] のX軸は時間の単位
		{
			Shift(graph.cfg[i].m_nChannel);
			if (graph.bArranged)
			{
				Shift(graph.cfgBefore[i].m_nChannel);
			}
		}
	}
	for (HsSeismicOverlay& overlay : m_aOverlay)
	{
		for (int64_t i = 0; i < overlay.aMark.GetSize(); ++i)
		{
			HsTravelMark&	mark	= overlay.aMark[i];
			for (int k = 0; k < mark.nCount; ++k)
			{
				Shift(mark.anChannel[k]);
			}
		}
	}
	Shift(m_anal.filter.nChannel);
	Shift(m_anal.histX.nChannel);
	Shift(m_anal.histY.nChannel);
	Shift(m_anal.eventCond.nChannel);
	m_anal.stat.ShiftChannels(nAt, nCount);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::DeleteRange
// [機能]	nStart から nEnd まで(両端を含む)を除く
// [引数]	nStart		: 最初の位置
//			nEnd		: 最後の位置
//			pProgress	: 進み具合の表示と中止
// [戻値]	編集の結果
// [備考]	範囲内の読み取り線は消し、後ろの線は前へずらす
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsEditResult CMuFTDRDoc::DeleteRange(int64_t nStart, int64_t nEnd, IHsProgress* pProgress)
{
	const EHsEditResult	eResult	= CHsDataEdit::DeleteRange(m_data, nStart, nEnd, pProgress,
		IsDelayEnabled());
	if (eResult != EHsEditResult::Ok)
	{
		return eResult;
	}
	m_lines.RemoveRange(nStart, nEnd);
	Edited(eResult, true);
	Notify(DOC_LINES);
	return eResult;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::RemoveNoData
// [機能]	欠測の行を除き、読み取り線の位置も合わせる
// [引数]	nCh			: 判定するチャンネル番号
//			dThreshold	: 判定のしきい値
//			pProgress	: 進み具合の表示と中止
// [戻値]	編集の結果
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsEditResult CMuFTDRDoc::RemoveNoData(int nCh, double dThreshold, IHsProgress* pProgress)
{
	// 線の位置は画面の番号だが、範囲の削除と同じく、除く行の番号とみなす
	CHsInt64Array	anLine;
	if (!anLine.SetSize(m_lines.GetSize()))
	{
		return EHsEditResult::NoMemory;
	}
	// 読み取り線の位置の控え-----------------------------------------------------------------------
	for (int64_t i = 0; i < m_lines.GetSize(); ++i)
	{
		anLine[i] = m_lines.GetAt(i);
	}
	// 行の削除-------------------------------------------------------------------------------------
	int64_t				nRemoved	= 0;
	const EHsEditResult	eResult		= CHsDataEdit::RemoveNoData(m_data, nCh, dThreshold, &nRemoved, pProgress, &anLine);
	// 除く行がなければ、変更にしない
	if (eResult != EHsEditResult::Ok || nRemoved == 0)
	{
		return eResult;
	}
	m_lines.Assign(std::move(anLine));
	Edited(eResult, false);
	Notify(DOC_LINES);
	return eResult;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::Edited
// [機能]	編集に成功したら、保存の範囲を合わせて知らせる
// [引数]	eResult	: 編集の結果。Ok 以外は何もしない
//			bRange	: true:旧版が保存の範囲を再計算する操作
//			bNotify	: true:NotifyEdited を呼ぶ
// [戻値]	eResult をそのまま返す
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsEditResult CMuFTDRDoc::Edited(EHsEditResult eResult, bool bRange, bool bNotify)
{
	if (eResult != EHsEditResult::Ok)
	{
		return eResult;
	}
	// 「全部」の範囲は、古い点数のままにしない
	if (bRange || m_saveRange.GetRangeMode() == EHsRangeMode::All)
	{
		m_saveRange.Refresh(m_data);
	}
	if (bNotify)
	{
		NotifyEdited();
	}
	return eResult;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::NotifyEdited
// [機能]	表示範囲と部分トレンドの範囲を新しい点数に合わせ、変更フラグを立てて知らせる
// [引数]	なし
// [戻値]	なし
// [備考]	読み取り線は変えない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMuFTDRDoc::NotifyEdited()
{
	// 旧版は、X軸の値から表示範囲を求め直す。％のときだけ番号が変わる
	for (SGraphState& graph : m_aGraph)
	{
		const CHsLineChartCfg&	cfgX	= graph.cfg[HS_CHART_X];
		if (cfgX.m_nChannel == HS_TIME_MODE_PERCENT)
		{
			graph.nStart	= m_data.GetPos(cfgX.m_nChannel, cfgX.m_dFrom);
			graph.nEnd		= m_data.GetPos(cfgX.m_nChannel, cfgX.m_dTo);
		}
	}
	// 範囲をデータの中に収め、X軸の値を合わせる----------------------------------------------------
	ClampRanges();
	for (SGraphState& graph : m_aGraph)
	{
		UpdateAxisX(graph);
	}
	ForgetPoints();
	m_bStale	= true;
	TouchGraphs();
	SetModified(true);
	DropStaleEvents();		// 表は DOC_VALUES で作り直す
	Notify(DOC_VALUES);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::ClampRanges
// [機能]	部分トレンドと面の表示範囲を、データの中に収める
// [引数]	なし
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMuFTDRDoc::ClampRanges()
{
	const int64_t	nSteps	= m_data.GetSteps();
	m_nClipStart	= std::min(m_nClipStart, nSteps);
	m_nClipEnd		= std::min(m_nClipEnd, nSteps);
	if (!HasData())
	{
		return;
	}
	const int64_t	nLast	= GetLast();
	for (SGraphState& graph : m_aGraph)
	{
		const int64_t	nWidth	= std::min(graph.nEnd - graph.nStart, nLast);
		// 幅がなければ全部を表示する
		if (nWidth <= 0)
		{
			graph.nStart	= 0;
			graph.nEnd		= nLast;
		}
		else
		{
			graph.nStart	= std::clamp<int64_t>(graph.nStart, 0, nLast - nWidth);
			graph.nEnd		= graph.nStart + nWidth;
		}
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::UpdateAxisX
// [機能]	表示範囲に合わせて、X軸の設定の値を更新する
// [引数]	graph	: 対象の面
// [戻値]	なし
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMuFTDRDoc::UpdateAxisX(SGraphState& graph)
{
	CHsLineChartCfg&	cfgX	= graph.cfg[HS_CHART_X];
	cfgX.m_dFrom	= m_data.GetTime(cfgX.m_nChannel, graph.nStart);
	cfgX.m_dTo		= m_data.GetTime(cfgX.m_nChannel, graph.nEnd);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::RunEventList
// [機能]	条件でイベントを探して、結果を置き換える
// [引数]	pProgress	: 進み具合の表示と中止。nullptr なら通知しない
// [戻値]	Ok 以外は失敗か中止で、前の結果を保つ
// [備考]	区間がなければ、空の結果で Ok
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
EHsAnalResult CMuFTDRDoc::RunEventList(IHsProgress* pProgress)
{
	CHsInt64Array	aPos;
	GetLinePositions(aPos);
	const EHsAnalResult	eResult	= HsFindEvents(m_data, m_anal.eventCond, aPos, m_bDelay, m_anal.event, pProgress);
	if (eResult == EHsAnalResult::Ok)
	{
		Notify(DOC_EVENT);
	}
	return eResult;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::DropStaleEvents
// [機能]	点数が、イベント一覧を作ったときから変わっていれば、結果を消す
// [引数]	なし
// [戻値]	true:消した
// [備考]	値だけの変更では、統計の結果と同じく残す
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CMuFTDRDoc::DropStaleEvents()
{
	const CHsEventResult&	event	= m_anal.event;
	if (!event.bDone || (event.nSteps == m_data.GetSteps() && event.nAbsSteps == m_data.GetAbsSteps()))
	{
		return false;
	}
	m_anal.event = CHsEventResult();
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::GetEventRange
// [機能]	区間を表示するときの範囲を求める
// [引数]	nEvent	: イベントの番号(範囲内)
//			nStart	: 最初のデータ番号を返す
//			nEnd	: 最後のデータ番号を返す
// [戻値]	なし
// [備考]	区間の前後に、長さの 5%(最低 1 点)の余白を付けて、データの中に収める
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
void CMuFTDRDoc::GetEventRange(int64_t nEvent, int64_t& nStart, int64_t& nEnd) const
{
	const HsEvent&	event	= m_anal.event.aEvent[nEvent];
	const int64_t	nMargin	= std::max<int64_t>(1, event.nLength / 20);
	nStart	= event.nStart - nMargin;
	nEnd	= event.nStart + event.nLength - 1 + nMargin;
	ClampRange(nStart, nEnd);
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::ShowEvent
// [機能]	区間を操作中の面に表示する
// [引数]	nEvent	: イベントの番号(0 から)
// [戻値]	true:表示した、false:番号がない
// [備考]	「前の表示に戻す」で戻れる
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
bool CMuFTDRDoc::ShowEvent(int64_t nEvent)
{
	if (!HasData() || nEvent < 0 || nEvent >= m_anal.event.aEvent.GetSize())
	{
		return false;
	}
	int64_t	nStart	= 0;
	int64_t	nEnd	= 0;
	GetEventRange(nEvent, nStart, nEnd);
	SetRange(nStart, nEnd);
	return true;
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	CMuFTDRDoc::FindEvent
// [機能]	表示範囲の中央を基準に、次か前のイベントを探す
// [引数]	bNext	: true:後、false:前
// [戻値]	イベントの番号。なければ -1
// [備考]	比べるのは、そのイベントを表示したときの中央。端で余白が切れても、同じイベントを選び直さない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int64_t CMuFTDRDoc::FindEvent(bool bNext) const
{
	if (!HasData())
	{
		return -1;
	}
	const int64_t	nCenter	= GetStart() + GetEnd();		// 中央の2倍
	const int64_t	nCount	= m_anal.event.aEvent.GetSize();
	for (int64_t k = 0; k < nCount; ++k)
	{
		const int64_t	i		= bNext ? k : nCount - 1 - k;
		int64_t			nStart	= 0;
		int64_t			nEnd	= 0;
		GetEventRange(i, nStart, nEnd);
		if (bNext ? nStart + nEnd > nCenter : nStart + nEnd < nCenter)
		{
			return i;
		}
	}
	return -1;
}
