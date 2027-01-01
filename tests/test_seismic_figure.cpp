//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	test_seismic_figure.cpp
//	目的		:	地震波形の図(core/HsSeismicFigure)の試験。描画の命令を記録して調べる
//	作成		:	2026/12/31	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <algorithm>
#include <cmath>
#include <limits>
#include <string>
#include <vector>

#include <wx/app.h>
#include <wx/init.h>

#include "ExtGraphSvg.h"
#include "HsTest.h"
#include "core/HsSeismicFigure.h"

namespace
{
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	記録した線と文字
	//-----------------------------------------------------------------------------------------------------------------
	struct SLine
	{
		int			x1, y1, x2, y2;
		uint32_t	dwColor;
		std::string	strSeries;		// 描いている曲線の名前。なければ空
	};
	struct SText
	{
		std::string	str;
		uint32_t	dwColor;
		int			nLeft, nTop, nRight, nBottom;
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	描画の命令を記録する描画先。文字の幅は、半角が高さの 0.55 倍、ほかは高さと同じにする
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CRecorder : public IHsExtGraphCanvas
	{
	public:
		void SetPen(EHsExtPen, int nWidth, uint32_t dwColor) override
		{
			HS_CHECK(nWidth >= 1);
			m_dwColor = dwColor;
		}
		void Line(int x1, int y1, int x2, int y2) override
		{
			aLine.push_back({ x1, y1, x2, y2, m_dwColor, strSeries });
		}
		void SetClip(const SHsExtRect&) override	{ ++nClip;	}
		void ResetClip() override					{ --nClip;	}
		void SetFont(const CHsGraphFont&, int nCellHeight, int, int& nHeight, int& nMaxWidth) override
		{
			m_nCell = nHeight = nMaxWidth = nCellHeight;
		}
		void GetTextSize(const char* psz, int& nWidth, int& nHeight) override
		{
			double	d	= 0.0;
			for (; *psz; ++psz)
			{
				const unsigned char	c	= static_cast<unsigned char>(*psz);
				if ((c & 0xC0) != 0x80)
				{
					d += c < 0x80 ? 0.55 : 1.0;
				}
			}
			nWidth	= static_cast<int>(std::ceil(d * m_nCell));
			nHeight	= m_nCell;
		}
		void Text(int x, int y, const char* psz, EHsExtAlignX eAlign, bool bBottom, uint32_t dwColor,
			const SHsExtRect&) override
		{
			int	nW = 0, nH = 0;
			GetTextSize(psz, nW, nH);
			const int	nLeft	= eAlign == EHsExtAlignX::Left ? x : eAlign == EHsExtAlignX::Center ? x - nW / 2 : x - nW;
			const int	nTop	= bBottom ? y - nH : y;
			aText.push_back({ psz, dwColor, nLeft, nTop, nLeft + nW, nTop + nH });
		}
		void BeginSeries(const char* pszName) override	{ strSeries = pszName; ++nSeries;	}
		void EndSeries() override						{ strSeries.clear(); --nSeries;		}

		const SText* Find(const std::string& str) const
		{
			for (const SText& t : aText)
			{
				if (t.str.find(str) != std::string::npos)
				{
					return &t;
				}
			}
			return nullptr;
		}
		int Count(const std::string& str) const
		{
			return static_cast<int>(std::count_if(aText.begin(), aText.end(), [&](const SText& t) { return t.str == str; }));
		}

		std::vector<SLine>	aLine;
		std::vector<SText>	aText;
		std::string			strSeries;
		int					nClip	= 0;
		int					nSeries	= 0;

	private:
		uint32_t			m_dwColor	= 0;
		int					m_nCell		= 1;
	};

	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	試験する図の内容
	//-----------------------------------------------------------------------------------------------------------------
	struct SFigure
	{
		HsWaveStation		station;
		HsWaveResult		result;
		HsSeismicCaption	caption;

		void Draw(CRecorder& canvas, int nWidth = 29700, int nHeight = 21000) const
		{
			HsDrawSeismicFigure(canvas, nWidth, nHeight, station, result, caption, "MS UI Gothic");
		}
	};

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MakeFigure
	// [機能]	人工の結果を作る
	// [引数]	nCount	: 波形の点数
	//			dRate	: 周波数 [Hz]
	// [戻値]	図の内容
	// [備考]	P は 10 秒、S は 20 秒後
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	SFigure MakeFigure(int64_t nCount = 6000, double dRate = 100.0)
	{
		SFigure	f;
		f.station.strCode	= "XX.TEST.00.HN";
		f.station.strSite	= "試験の観測点";
		f.station.dRate		= dRate;
		f.station.bEvent	= true;
		f.station.dDistKm	= 80.4;
		f.station.dDepthKm	= 12;
		f.station.dMag		= 6.4;
		f.station.strEvent	= "試験の震源";
		f.station.dEventPos	= 0.0;
		f.station.dPSec		= 10.0;
		f.station.dSSec		= 20.0;
		HsWaveResult&	r	= f.result;
		r.dRate				= dRate;
		r.bRotated			= true;
		for (int c = 0; c < HS_WAVE_COMP; ++c)
		{
			r.adAcc[c].SetSize(nCount);
			r.adVel[c].SetSize(nCount);
			r.adDisp[c].SetSize(nCount);
			for (int64_t i = 0; i < nCount; ++i)
			{
				const double	d	= std::sin(i * 0.05 + c);
				r.adAcc[c][i]	= 3.0 * d;
				r.adVel[c][i]	= 0.4 * d;
				r.adDisp[c][i]	= 0.03 * d;
			}
			r.adMaxAcc[c]	= 3.0;
			r.adMaxVel[c]	= 0.4;
			r.adMaxDisp[c]	= 0.03;
			for (int k = 1; k <= 500; ++k)
			{
				r.adFourier[c].Add(10.0 / (1 + std::pow(k / 40.0 - 1.0, 2)) + 0.01 * c);
			}
			for (int k = 0; k < 40; ++k)
			{
				r.adResponse[c].Add(1.0 + c + k * 0.1);
			}
		}
		for (int k = 1; k <= 500; ++k)
		{
			r.adFreq.Add(k * 0.1);
		}
		for (int k = 0; k < 40; ++k)
		{
			r.adPeriod.Add(0.05 * std::pow(10.0, k / 16.0));
			r.adHorizontal.Add(4.0 + k * 0.1);
		}
		r.adIntensity.SetSize(nCount);
		for (int64_t i = 0; i < nCount; ++i)
		{
			r.adIntensity[i] = i < nCount / 3 ? -1.5 : 3.0;
		}
		r.dMaxVector			= 5.2;
		r.dIntensity			= 3.34;
		f.caption.strStart		= "2019/01/03 18:10:20";
		f.caption.dStartOfMinute	= 20.0;
		f.caption.nStartMinute	= 18 * 60 + 10;
		return f;
	}

	// 文字が重なっていないこと(1画素の接触は許す)
	void CheckOverlap(const CRecorder& canvas, const char* pszCase)
	{
		for (size_t i = 0; i < canvas.aText.size(); ++i)
		{
			for (size_t j = i + 1; j < canvas.aText.size(); ++j)
			{
				const SText&	a	= canvas.aText[i];
				const SText&	b	= canvas.aText[j];
				if (a.nLeft < b.nRight - 1 && b.nLeft < a.nRight - 1 && a.nTop < b.nBottom - 1 && b.nTop < a.nBottom - 1)
				{
					std::printf("overlap (%s): \"%s\" \"%s\"\n", pszCase, a.str.c_str(), b.str.c_str());
					HS_CHECK(false);
				}
			}
		}
	}

	// 文字が用紙の中にあること
	void CheckInside(const CRecorder& canvas, int nWidth, int nHeight, const char* pszCase)
	{
		for (const SText& t : canvas.aText)
		{
			if (t.nLeft < 0 || t.nTop < 0 || t.nRight > nWidth || t.nBottom > nHeight)
			{
				std::printf("outside (%s): \"%s\" %d %d %d %d\n", pszCase, t.str.c_str(), t.nLeft, t.nTop, t.nRight,
					t.nBottom);
				HS_CHECK(false);
			}
		}
	}

	// 文字、凡例、色、件数などの基本
	void TestContent()
	{
		SFigure		f	= MakeFigure();
		f.station.nClip	= 12;
		f.result.bPartial	= true;
		CRecorder	canvas;
		f.Draw(canvas);
		HS_CHECK(canvas.nClip == 0 && canvas.nSeries == 0);
		for (const char* psz : { "2019/01/03 18:10:20-", "XX.TEST.00.HN　試験の観測点", "加速度NS", "速度NS", "変位NS",
			"gal", "cm/s", "震度（参考値）: 3.3", "フーリエスペクトル", "相対速度応答スペクトル", "平滑化の幅 0.4 Hz", "h=5%",
			"震源: 試験の震源", "M6.4", "震央距離 80.4 km", "合成加速度の最大 5.2 gal", "水平合成", "周期（秒）" })
		{
			if (!canvas.Find(psz))
			{
				std::printf("missing: %s\n", psz);
				HS_CHECK(false);
			}
		}
		const SText*	pClip	= canvas.Find("振り切れ 12 点");
		HS_CHECK(pClip && pClip->dwColor == 0xE00000 && pClip->str.find("欠測のため一部だけを計算") != std::string::npos);
		// 縦の範囲は切りのよい値
		HS_CHECK(canvas.Count("3.5") == 3 && canvas.Count("-3.5") == 3);		// 加速度
		HS_CHECK(canvas.Count("0.5") == 3);									// 速度
		HS_CHECK(canvas.Count("0.035") == 3);								// 変位
		// 曲線は3色と黒の水平合成
		bool	abColor[4]	= {};
		for (const SLine& l : canvas.aLine)
		{
			abColor[0] = abColor[0] || (l.strSeries == "NS" && l.dwColor == 0xE00000);
			abColor[1] = abColor[1] || (l.strSeries == "EW" && l.dwColor == 0x009A20);
			abColor[2] = abColor[2] || (l.strSeries == "UD" && l.dwColor == 0x0068E0);
			abColor[3] = abColor[3] || (l.strSeries == "水平合成" && l.dwColor == 0);
		}
		HS_CHECK(abColor[0] && abColor[1] && abColor[2] && abColor[3]);
		// 向きを直していないときの名前
		f.result.bRotated = false;
		CRecorder	raw;
		f.Draw(raw);
		HS_CHECK(raw.Find("加速度水平1") && raw.Find("水平2") && !raw.Find("NS") && !raw.Find("EW"));
		// 震源がなければ P、S を描かない
		f.station.bEvent = false;
		CRecorder	none;
		f.Draw(none);
		HS_CHECK(none.Count("P") == 0 && none.Count("S") == 0 && none.Find("震源: 不明"));
	}

	// P、S は範囲の中だけ。位置も確かめる
	void TestMarks()
	{
		SFigure		f	= MakeFigure(6000);		// 0 ～ 59.99 秒
		CRecorder	in;
		f.Draw(in);
		HS_CHECK(in.Count("P") == 2 && in.Count("S") == 2);		// 上と下の軸
		// 10 秒の位置は、左端 2100 から右端 15700 の 10/59.99
		const int	nExpect	= static_cast<int>(std::lround(2100 + 10.0 / 59.99 * (15700 - 2100)));
		int			nMark	= 0;
		for (const SLine& l : in.aLine)
		{
			nMark += l.dwColor == 0x1070D0 && l.x1 == nExpect && l.x2 == nExpect;
		}
		HS_CHECK(nMark == 2);
		f.station.dPSec = -5.0;		// 求められない
		f.station.dSSec = 100.0;	// 範囲の後
		CRecorder	out;
		f.Draw(out);
		HS_CHECK(out.Count("P") == 0 && out.Count("S") == 0);
		f.station.dPSec		= 10.0;
		f.result.dStartSec	= 15.0;	// P は範囲の前
		f.station.dSSec		= 20.0;
		CRecorder	before;
		f.Draw(before);
		HS_CHECK(before.Count("P") == 0 && before.Count("S") == 2);
	}

	// 時間軸の目盛
	void TestTimeAxis()
	{
		SFigure		f	= MakeFigure(6001);		// 60 秒。20 秒から
		CRecorder	canvas;
		f.station.bEvent = false;
		f.Draw(canvas);
		std::vector<std::string>	aLabel;
		for (const SText& t : canvas.aText)
		{
			if (t.nTop == 1010 && t.str != "秒")
			{
				aLabel.push_back(t.str);
			}
		}
		HS_CHECK((aLabel == std::vector<std::string>{ "20", "30", "40", "50", "00", "10", "20" }));
		// どの長さでも、大目盛は 5 ～ 15 本
		for (const double dSpan : { 0.02, 0.5, 3.0, 17.0, 60.0, 130.0, 400.0, 1000.0, 3600.0, 9000.0, 86400.0, 200000.0,
			2000000.0 })
		{
			SFigure		g	= MakeFigure(2001, 2000.0 / dSpan);
			g.station.bEvent = false;
			CRecorder	c;
			g.Draw(c);
			int	nTick	= 0;
			for (const SText& t : c.aText)
			{
				nTick += t.nTop == 1010 && t.str != "秒" && t.str != "時:分" && t.str != "経過";
			}
			if (nTick < 4 || nTick > 15)
			{
				std::printf("span %g: %d ticks\n", dSpan, nTick);
				HS_CHECK(false);
			}
			CheckOverlap(c, "time axis");
		}
		// 分の刻みは時:分
		SFigure		m	= MakeFigure(2001, 2000.0 / 1800.0);		// 30 分
		CRecorder	c;
		m.Draw(c);
		HS_CHECK(c.Find("18:15") && c.Find("18:40") && c.Find("時:分"));
	}

	// 1点だけのスパイクは、どの大きさの用紙でも段の端まで描く
	void TestSpike()
	{
		SFigure	f	= MakeFigure(1000000);
		for (int c = 0; c < HS_WAVE_COMP; ++c)
		{
			for (int64_t i = 0; i < f.result.adAcc[c].GetSize(); ++i)
			{
				f.result.adAcc[c][i] = 0.0;
			}
		}
		f.result.adAcc[0][123457]	= 35.0;
		f.result.adAcc[0][777777]	= -35.0;
		f.result.adMaxAcc[0]		= 35.0;
		f.result.adMaxAcc[1] = f.result.adMaxAcc[2] = 0.0;
		for (const int nWidth : { 29700, 1188, 600 })
		{
			const int	nHeight	= nWidth * 210 / 297;
			CRecorder	canvas;
			f.Draw(canvas, nWidth, nHeight);
			// 1段目の上端と下端
			const int	nTop	= static_cast<int>(std::lround(2480.0 * nHeight / 21000));
			const int	nBottom	= static_cast<int>(std::lround(3440.0 * nHeight / 21000));
			int			nMin	= 1 << 30;
			int			nMax	= 0;
			size_t		nCount	= 0;
			for (const SLine& l : canvas.aLine)
			{
				if (l.strSeries == "加速度NS")
				{
					nMin = std::min({ nMin, l.y1, l.y2 });
					nMax = std::max({ nMax, l.y1, l.y2 });
					++nCount;
				}
			}
			HS_CHECK(nMin <= nTop && nMax >= nBottom);
			HS_CHECK(nCount < 40000);		// 列で間引く
		}
	}

	// 全部 0、非数、空でも止まらない
	void TestOdd()
	{
		SFigure	f	= MakeFigure(3000);
		for (int c = 0; c < HS_WAVE_COMP; ++c)
		{
			for (CHsDoubleArray* pa : { &f.result.adAcc[c], &f.result.adVel[c], &f.result.adDisp[c],
				&f.result.adFourier[c], &f.result.adResponse[c] })
			{
				for (int64_t i = 0; i < pa->GetSize(); ++i)
				{
					(*pa)[i] = 0.0;
				}
			}
			f.result.adMaxAcc[c] = f.result.adMaxVel[c] = f.result.adMaxDisp[c] = 0.0;
		}
		for (int64_t i = 0; i < f.result.adHorizontal.GetSize(); ++i)
		{
			f.result.adHorizontal[i] = 0.0;
		}
		const auto	Check	= [](const SFigure& g, const char* pszCase)
		{
			for (const int nWidth : { 29700, 890, 10, 1 })
			{
				CRecorder	canvas;
				g.Draw(canvas, nWidth, std::max(nWidth * 210 / 297, 1));
				for (const SLine& l : canvas.aLine)
				{
					HS_CHECK(std::abs(l.x1) < 100000 && std::abs(l.y1) < 100000 && std::abs(l.x2) < 100000
						&& std::abs(l.y2) < 100000);
				}
				HS_CHECK(canvas.nClip == 0);
				if (nWidth >= 890)
				{
					CheckOverlap(canvas, pszCase);
				}
			}
		};
		Check(f, "zero");
		const double	dNaN	= std::numeric_limits<double>::quiet_NaN();
		const double	dInf	= std::numeric_limits<double>::infinity();
		for (int c = 0; c < HS_WAVE_COMP; ++c)
		{
			f.result.adAcc[c][10]		= dNaN;
			f.result.adVel[c][20]		= dInf;
			f.result.adFourier[c][3]	= dNaN;
			f.result.adFourier[c][4]	= 1e-300;
			f.result.adFourier[c][5]	= 1e+200;
			f.result.adMaxAcc[c]		= dNaN;
			f.result.adMaxVel[c]		= dInf;
		}
		f.result.adIntensity[5]	= dNaN;
		f.result.dIntensity		= dNaN;
		f.result.dMaxVector		= dInf;
		Check(f, "nan");
		SFigure	empty;
		Check(empty, "empty");
	}

	// 文字の重なりと、はみ出し
	void TestLayout()
	{
		struct SCase
		{
			const char*	pszName;
			SFigure		f;
		};
		std::vector<SCase>	aCase;
		aCase.push_back({ "base", MakeFigure() });
		aCase.push_back({ "long name", MakeFigure() });
		aCase.back().f.station.strSite	= "とても長い地点の名前とても長い地点の名前とても長い地点の名前とても長い地点の名前";
		aCase.back().f.station.strEvent	= "とても長い震源の場所の名前とても長い震源の場所の名前とても長い震源の場所の名前";
		aCase.back().f.station.nClip		= 123456789;
		aCase.back().f.result.bPartial	= true;
		aCase.push_back({ "near PS", MakeFigure() });
		aCase.back().f.station.dSSec		= 10.2;
		aCase.push_back({ "edge PS", MakeFigure() });
		aCase.back().f.station.dPSec		= 0.0;
		aCase.back().f.station.dSSec		= 59.99;
		aCase.push_back({ "large value", MakeFigure() });
		for (int c = 0; c < HS_WAVE_COMP; ++c)
		{
			aCase.back().f.result.adMaxAcc[c]	= 2345.6;
			aCase.back().f.result.adMaxVel[c]	= 0.0000123;
			aCase.back().f.result.adMaxDisp[c]	= 123.4;
		}
		aCase.push_back({ "not rotated", MakeFigure() });
		aCase.back().f.result.bRotated = false;
		for (const SCase& item : aCase)
		{
			for (const int nWidth : { 29700, 1188, 890, 7016 })
			{
				const int	nHeight	= nWidth * 210 / 297;
				CRecorder	canvas;
				item.f.Draw(canvas, nWidth, nHeight);
				CheckOverlap(canvas, item.pszName);
				CheckInside(canvas, nWidth, nHeight, item.pszName);
			}
		}
	}

	// 図を1ページの図にする
	class CContent : public IHsPageContent
	{
	public:
		explicit CContent(const SFigure& f) : m_f(f) {}
		void Draw(IHsExtGraphCanvas& canvas, int nPageWidth, int nPageHeight) const override
		{
			HsDrawSeismicFigure(canvas, nPageWidth, nPageHeight, m_f.station, m_f.result, m_f.caption, "MS UI Gothic");
		}

	private:
		const SFigure&	m_f;
	};

	// タグが正しく入れ子になっているか
	bool IsWellFormed(const std::string& str)
	{
		std::vector<std::string>	aOpen;
		size_t						n		= 0;
		bool						bRoot	= false;
		while ((n = str.find('<', n)) != std::string::npos)
		{
			const size_t	nEnd	= str.find('>', n);
			if (nEnd == std::string::npos)
			{
				return false;
			}
			const std::string	tag	= str.substr(n + 1, nEnd - n - 1);
			n = nEnd + 1;
			if (tag.empty() || tag[0] == '?' || tag.back() == '/')
			{
				continue;
			}
			if (tag[0] == '/')
			{
				if (aOpen.empty() || aOpen.back() != tag.substr(1))
				{
					return false;
				}
				aOpen.pop_back();
				continue;
			}
			if (aOpen.empty() && bRoot)
			{
				return false;
			}
			bRoot = true;
			aOpen.push_back(tag.substr(0, tag.find_first_of(" \n")));
		}
		return bRoot && aOpen.empty();
	}

	void TestSvg()
	{
		SFigure	f	= MakeFigure();
		f.station.strSite	= "a<b>&\"c\"";
		CHsByteArray	ab;
		HS_CHECK(CreatePageSvg(CContent(f), HS_SEISMIC_PAGE_WIDTH, HS_SEISMIC_PAGE_HEIGHT, ab));
		const std::string	str(reinterpret_cast<const char*>(ab.GetData()), static_cast<size_t>(ab.GetSize()));
		HS_CHECK(IsWellFormed(str));
		HS_CHECK(str.find("width=\"297.00mm\" height=\"210.00mm\"") != std::string::npos);
		HS_CHECK(str.find("a&lt;b&gt;&amp;") != std::string::npos);
		HS_CHECK(str.find("<title>加速度NS</title>") != std::string::npos);
		HS_CHECK(str.find("相対速度応答スペクトル") != std::string::npos);
		HS_CHECK(str.find("clipPath") != std::string::npos);
		HS_CHECK(!CreatePageSvg(CContent(f), 0, 0, ab) && ab.IsEmpty());
	}
}

wxIMPLEMENT_APP_NO_MAIN(wxApp);

int main(int argc, char** argv)
{
	wxInitializer	wx(argc, argv);
	HS_CHECK(wx.IsOk());
	TestContent();
	TestMarks();
	TestTimeAxis();
	TestSpike();
	TestOdd();
	TestLayout();
	TestSvg();
	std::printf("%d checks, %d failed\n", g_nHsTestCount, g_nHsTestFail);
	return g_nHsTestFail == 0 ? 0 : 1;
}
