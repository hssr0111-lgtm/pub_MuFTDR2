//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	test_ui_monkey.cpp
//	目的		:	画面操作の網羅試験。状態と画面ごとのすべてのコマンドと設定画面(sweep)、ランダムな操作の連続(monkey)で、
//					不具合(assert、例外、異常終了、固まり、状態の食い違い、描き残し)が出ないかを調べる。
//					専用のデスクトップで動かし、クリップボード、プリンター、ファイル選択は差し替える。
//					ファイルは一時フォルダーの中だけで読み書きする。
//					引数: --mode all|sweep|monkey|repro  --seed N  --steps N  --seconds N  --part i/n  --stride N
//					      --only 状態,画面,コマンドID,方針   --trace
//	作成		:	2026/12/25	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <algorithm>
#include <atomic>
#include <cmath>
#include <csignal>
#include <cstdarg>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <thread>
#include <typeinfo>
#include <vector>

#include <wx/app.h>
#include <wx/bitmap.h>
#include <wx/button.h>
#include <wx/checkbox.h>
#include <wx/checklst.h>
#include <wx/choice.h>
#include <wx/colordlg.h>
#include <wx/combobox.h>
#include <wx/dcmemory.h>
#include <wx/dirdlg.h>
#include <wx/evtloop.h>
#include <wx/filedlg.h>
#include <wx/grid.h>
#include <wx/image.h>
#include <wx/listbox.h>
#include <wx/log.h>
#include <wx/menu.h>
#include <wx/modalhook.h>
#include <wx/msgdlg.h>
#include <wx/notebook.h>
#include <wx/radiobox.h>
#include <wx/radiobut.h>
#include <wx/slider.h>
#include <wx/spinctrl.h>
#include <wx/splitter.h>
#include <wx/statbmp.h>
#include <wx/statbox.h>
#include <wx/statline.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>
#include <wx/tglbtn.h>
#include <wx/toolbar.h>
#include <wx/utils.h>
#ifdef _WIN32
#include <wx/msw/wrapwin.h>
#endif
#include <commctrl.h>
#include <crtdbg.h>
#include <dbghelp.h>

#include "HsTest.h"
#include "HsTestGui.h"
#include "HsTestTmd.h"
#include "AnalysisDlgs.h"
#include "MainFrame.h"
#include "PrintPreview.h"
#include "Printing.h"
#include "UiHost.h"
#include "core/HsDispLimit.h"
#include "lib/HsGraph/HsExtGraph.h"

namespace fs = std::filesystem;

// メモリ検査つきのビルド(-fsanitize=address)か。検査の側が例外を使うので、異常終了の処理は任せる
#if defined(__SANITIZE_ADDRESS__)
#define HS_TEST_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define HS_TEST_ASAN 1
#endif
#endif
#ifndef HS_TEST_ASAN
#define HS_TEST_ASAN 0
#endif

namespace
{
	//-----------------------------------------------------------------------------------------------------------------
	//	目的:	引数の値
	//-----------------------------------------------------------------------------------------------------------------
	struct SArgs
	{
		std::string	strMode		= "all";	// all、sweep、monkey、repro のどれか
		unsigned	nSeed		= 1;		// 乱数の種
		int			nSteps		= 1000000;	// monkey の操作の数の上限
		int			nSeconds	= 30;		// monkey の実行時間の上限 [秒]
		int			nPart		= 0;		// sweep を分けて行うときの、担当の番号
		int			nParts		= 1;		// sweep を分ける数
		int			nStride		= 1;		// sweep の組を stride 個に1つだけ行う
		int			nOnlyState	= -1, nOnlyView = -1, nOnlyId = -1, nOnlyPolicy = -1;	// --only の指定。-1 は指定なし
		bool		bTrace		= false;												// true:操作を1つずつ出力する
	};
	SArgs					s_args;			// 引数
	std::mt19937			s_rng;			// でたらめな操作の乱数
	fs::path				s_dir;			// 作業用の一時フォルダー
	fs::path				s_src;			// 元のデータ。試験で書き換えない
	CMainFrame*				s_pFrame	= nullptr;	// 試験の対象の画面

	// ---- 記録 ----
	std::deque<std::string>				s_history;					// 直近の操作の記録(30件まで)
	std::string							s_strContext	= "start";	// 失敗したときに出す、いまの場面の説明
	long long							s_nOp			= 0;		// 行った操作の番号
	std::map<std::string, int>			s_mapFail;					// 失敗の種類ごとの回数
	int									s_nFailTotal	= 0;		// 失敗の総数
	std::atomic<long long>				s_nBeat{ 0 };				// 進むたびに増やす値。固まりの監視に使う
	std::atomic<bool>					s_bDone{ false };			// true:試験が終わり、監視をやめる
	HANDLE								s_hMainThread	= nullptr;	// 主スレッドのハンドル

	// ---- 操作の状態 ----
	int						s_nPolicy		= 2;		// 設定画面の方針。0:取消 1:そのままOK 2:でたらめに操作してOK
	int						s_nModalDepth	= 0;
	int						s_nDialogs		= 0;		// 開いた設定画面の数
	int						s_nMenuLoops	= 0;
	int						s_nPopupPick	= -1;		// 0以上なら右クリックメニューでこのIDを選ぶ
	bool					s_bPopupCollect	= false;	// true:右クリックメニューは項目の収集だけする
	std::vector<int>		s_anPopupIds;				// 集めた右クリックメニューの項目
	bool					s_bAltDown		= false;	// Alt キーが押されていることにする
	wxPoint					s_ptMouse;					// 窓口が返すマウスの位置
	bool					s_bMouseIn		= true;		// false:マウスの位置が取れないことにする
	bool					s_bPaintCheck	= false;	// 画面の写しが取れる
	int						s_nPaintChecks	= 0;

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Rnd
	// [機能]	乱数を作る
	// [引数]	n	: 値の範囲
	// [戻値]	0 以上 n 未満の整数。n が 0 以下なら 0
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int Rnd(int n)				{ return n > 0 ? static_cast<int>(s_rng() % static_cast<unsigned>(n)) : 0;	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Chance
	// [機能]	指定の確率で true を返す
	// [引数]	nPercent	: true になる確率 [%]
	// [戻値]	true:当たり、false:はずれ
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool Chance(int nPercent)	{ return Rnd(100) < nPercent;	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	U8
	// [機能]	wxString を UTF-8 の std::string にする
	// [引数]	str	: 変換する文字列
	// [戻値]	UTF-8 の文字列
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string U8(const wxString& str)
	{
		return std::string(str.utf8_str());
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ToWx
	// [機能]	パスを wxString にする
	// [引数]	path	: 変換するパス
	// [戻値]	パスの文字列
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString ToWx(const fs::path& path)	{ return wxString(path.wstring());	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Format
	// [機能]	printf の書式で文字列を作る
	// [引数]	pszFormat	: 書式。続く引数は書式に対応する値
	// [戻値]	作った文字列
	// [備考]	1023 文字を超える分は切り捨てる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string Format(const char* pszFormat, ...)
	{
		char		sz[1024];
		va_list		args;
		va_start(args, pszFormat);
		std::vsnprintf(sz, sizeof(sz), pszFormat, args);
		va_end(args);
		return sz;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Log
	// [機能]	操作を番号を付けて記録に残し、監視に進んだことを知らせる
	// [引数]	str	: 操作の説明
	// [戻値]	なし
	// [備考]	記録は直近の30件を残す。--trace の指定があれば出力もする
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Log(const std::string& str)
	{
		s_history.push_back(Format("#%lld ", s_nOp) + str);
		while (s_history.size() > 30)
		{
			s_history.pop_front();
		}
		++s_nBeat;
		if (s_args.bTrace)
		{
			std::printf("    %s\n", s_history.back().c_str());
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	DumpHistory
	// [機能]	種、場面、方針と、直近の操作の記録を出力する
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void DumpHistory()
	{
		std::printf("  seed=%u op=%lld context=%s policy=%d depth=%d\n", s_args.nSeed, s_nOp, s_strContext.c_str(),
			s_nPolicy, s_nModalDepth);
		for (const std::string& str : s_history)
		{
			std::printf("    %s\n", str.c_str());
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	PrintStack
	// [機能]	指定の実行状態からの呼出し履歴を、関数名、ファイル、行で出力する
	// [引数]	context	: たどり始めるレジスターの値(写しを書き換えながら使う)
	//			hThread	: 対象のスレッド
	// [戻値]	なし
	// [備考]	48 段まで
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void PrintStack(CONTEXT context, HANDLE hThread)
	{
		HANDLE			hProcess	= ::GetCurrentProcess();
		STACKFRAME64	frame		= {};
		// たどり始める位置(x64 のレジスター)-------------------------------------------------------
		frame.AddrPC.Offset		= context.Rip;
		frame.AddrFrame.Offset	= context.Rbp;
		frame.AddrStack.Offset	= context.Rsp;
		frame.AddrPC.Mode = frame.AddrFrame.Mode = frame.AddrStack.Mode = AddrModeFlat;
		for (int i = 0; i < 48; ++i)
		{
			// 1段ずつさかのぼる--------------------------------------------------------------------
			if (!::StackWalk64(IMAGE_FILE_MACHINE_AMD64, hProcess, hThread, &frame, &context, nullptr,
				::SymFunctionTableAccess64, ::SymGetModuleBase64, nullptr) || frame.AddrPC.Offset == 0)
			{
				break;
			}
			// 関数名と行番号の取得-----------------------------------------------------------------
			alignas(SYMBOL_INFO) char	buf[sizeof(SYMBOL_INFO) + 512]	= {};
			SYMBOL_INFO*	pSym	= reinterpret_cast<SYMBOL_INFO*>(buf);
			pSym->SizeOfStruct	= sizeof(SYMBOL_INFO);
			pSym->MaxNameLen	= 500;
			DWORD64			nDisp	= 0;
			IMAGEHLP_LINE64	line	= {};
			line.SizeOfStruct	= sizeof(line);
			DWORD			nCol	= 0;
			const bool	bSym	= ::SymFromAddr(hProcess, frame.AddrPC.Offset, &nDisp, pSym) != FALSE;
			const bool	bLine	= ::SymGetLineFromAddr64(hProcess, frame.AddrPC.Offset, &nCol, &line) != FALSE;
			if (bLine)
			{
				std::printf("      %s  %s:%lu\n", bSym ? pSym->Name : "?", line.FileName, line.LineNumber);
			}
			else if (bSym)
			{
				std::printf("      %s\n", pSym->Name);
			}
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	PrintCurrentStack
	// [機能]	いまのスレッドの呼出し履歴を出力する
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void PrintCurrentStack()
	{
		CONTEXT	context	= {};
		::RtlCaptureContext(&context);
		PrintStack(context, ::GetCurrentThread());
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Fail
	// [機能]	失敗を数える。同じ種類の失敗は最初の3回だけ詳しく出す
	// [引数]	strKind		: 失敗の種類。この文字列ごとに回数を数える
	//			strDetail	: 詳しい内容
	//			bStack		: true:呼出し履歴も出す
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Fail(const std::string& strKind, const std::string& strDetail, bool bStack = false)
	{
		++s_nFailTotal;
		++g_nHsTestFail;
		const int	nCount	= ++s_mapFail[strKind];
		if (nCount <= 3)
		{
			std::printf("NG [%s] %s\n", strKind.c_str(), strDetail.c_str());
			DumpHistory();
			if (bStack)
			{
				PrintCurrentStack();
			}
		}
	}

	// 1つの操作の時間を測る。中で開いた設定画面での操作の時間は除く(数十回の合計になるため)
	constexpr ULONGLONG	SLOW_MS			= HS_TEST_ASAN ? 15000 : 5000;		// メモリ検査つきは数倍遅い
	ULONGLONG			s_nInnerTime	= 0;								// 測定中の操作の中で、すでに測った操作の時間の合計 [ms]
	ULONGLONG			s_nSlowest		= 0;								// 最も長くかかった操作の時間 [ms]
	std::string			s_strSlowest;										// その操作の説明

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Timed
	// [機能]	1つの操作の時間を測り、SLOW_MS を超えたら失敗にする
	//			中で開いた設定画面での操作の時間は除く(数十回の合計になるため)
	// [引数]	fn	: 時間を測る処理
	// [戻値]	なし
	// [備考]	入れ子で呼べる。内側の時間は s_nInnerTime で外側に伝える
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	template <class FN>
	void Timed(FN fn)
	{
		// 内側の時間を数え直して実行する-----------------------------------------------------------
		const ULONGLONG	nOuter	= s_nInnerTime;
		const ULONGLONG	nStart	= ::GetTickCount64();
		s_nInnerTime = 0;
		fn();
		// 内側を除いた、この操作だけの時間---------------------------------------------------------
		const ULONGLONG	nTotal	= ::GetTickCount64() - nStart;
		const ULONGLONG	nOwn	= nTotal - std::min(nTotal, s_nInnerTime);
		s_nInnerTime = nOuter + nTotal;
		// 最長の記録と、時間の超過-----------------------------------------------------------------
		if (nOwn > s_nSlowest)
		{
			s_nSlowest		= nOwn;
			s_strSlowest	= s_history.empty() ? std::string() : s_history.back();
		}
		if (nOwn > SLOW_MS)
		{
			Fail("slow operation", Format("%llu ms", nOwn));
		}
	}

	// 異常終了=====================================================================================

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Die
	// [機能]	原因、直近の操作、呼出し履歴を出力して、プロセスを終了する
	// [引数]	pszWhy		: 異常の内容
	//			pContext	: 例外が起きたときのレジスターの値。nullptr ならいまの位置の呼出し履歴を出す
	// [戻値]	戻らない
	// [備考]	終了コードは 4
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	[[noreturn]] void Die(const char* pszWhy, CONTEXT* pContext)
	{
		std::printf("FATAL %s\n", pszWhy);
		DumpHistory();
		if (pContext)
		{
			PrintStack(*pContext, ::GetCurrentThread());
		}
		else
		{
			PrintCurrentStack();
		}
		std::fflush(stdout);
		::TerminateProcess(::GetCurrentProcess(), 4);
		std::abort();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	OnUnhandled
	// [機能]	処理されなかった例外を受けて終了する
	// [引数]	p	: 例外の情報
	// [戻値]	戻らない
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	LONG WINAPI OnUnhandled(EXCEPTION_POINTERS* p)
	{
		Die(Format("unhandled exception 0x%08lx at %p", p->ExceptionRecord->ExceptionCode,
			p->ExceptionRecord->ExceptionAddress).c_str(), p->ContextRecord);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	OnVectored
	// [機能]	例外が起きた時点で受け、続けられない種類なら終了する
	//			ウィンドウプロシージャの中の例外は、OnUnhandled に届かないことがある
	// [引数]	p	: 例外の情報
	// [戻値]	EXCEPTION_CONTINUE_SEARCH(ほかの処理に任せる)
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	LONG WINAPI OnVectored(EXCEPTION_POINTERS* p)
	{
		const DWORD	nCode	= p->ExceptionRecord->ExceptionCode;
		// アクセス違反、0除算、スタックあふれ、不正な命令、ヒープの破壊など------------------------
		if (nCode == EXCEPTION_ACCESS_VIOLATION || nCode == EXCEPTION_INT_DIVIDE_BY_ZERO
			|| nCode == EXCEPTION_STACK_OVERFLOW || nCode == EXCEPTION_ILLEGAL_INSTRUCTION || nCode == 0xC0000374
			|| nCode == 0xC0000409)
		{
			// この EXE の中の例外と、スタックあふれ、ヒープの破壊だけを異常終了にする--------------
			HMODULE	hModule	= nullptr;
			::GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
				static_cast<LPCWSTR>(p->ExceptionRecord->ExceptionAddress), &hModule);
			if (hModule == ::GetModuleHandleW(nullptr) || nCode == EXCEPTION_STACK_OVERFLOW || nCode == 0xC0000374)
			{
				Die(Format("exception 0x%08lx at %p", nCode, p->ExceptionRecord->ExceptionAddress).c_str(), p->ContextRecord);
			}
		}
		return EXCEPTION_CONTINUE_SEARCH;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	OnAbort
	// [機能]	abort を受けて終了する
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void OnAbort(int)	{ Die("abort", nullptr);	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	OnPurecall
	// [機能]	純粋仮想関数の呼出しを受けて終了する
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void OnPurecall()	{ Die("pure virtual call", nullptr);	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	OnInvalidParameter
	// [機能]	C ランタイムの不正な引数を受けて終了する
	// [引数]	psz	: 不正になった式。nullptr もある
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void OnInvalidParameter(const wchar_t* psz, const wchar_t*, const wchar_t*, unsigned, uintptr_t)
	{
		Die(("invalid parameter " + U8(wxString(psz ? psz : L""))).c_str(), nullptr);
	}

#ifdef _DEBUG
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	OnCrtReport
	// [機能]	C ランタイムの警告でない報告を、呼出し履歴を付けて失敗にする
	// [引数]	nType		: 報告の種類(_CRT_WARN など)
	//			pszMessage	: 報告の文
	//			pnReturn	: 0 を入れて、デバッガーを呼ばないようにする
	// [戻値]	TRUE:ここで処理した
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	int OnCrtReport(int nType, char* pszMessage, int* pnReturn)
	{
		if (nType != _CRT_WARN)
		{
			Fail("crt", pszMessage ? pszMessage : "", true);
		}
		if (pnReturn)
		{
			*pnReturn = 0;
		}
		return TRUE;
	}
#endif

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SetupCrashHandlers
	// [機能]	異常が起きても画面を出して止まらず、原因を出力して終わるように設定する
	// [引数]	なし
	// [戻値]	なし
	// [備考]	メモリ検査つきのビルドでは、例外の処理は登録しない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void SetupCrashHandlers()
	{
		// エラーの画面を出さない。呼出し履歴を取る準備---------------------------------------------
		::SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
		::SymSetOptions(SYMOPT_LOAD_LINES | SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
		::SymInitialize(::GetCurrentProcess(), nullptr, TRUE);
		// スタックあふれのときの処理に使う領域を残す-----------------------------------------------
		ULONG	nGuarantee	= 64 * 1024;
		::SetThreadStackGuarantee(&nGuarantee);
		// 例外の処理-------------------------------------------------------------------------------
		if (!HS_TEST_ASAN)
		{
			::AddVectoredExceptionHandler(1, OnVectored);
			::SetUnhandledExceptionFilter(OnUnhandled);
		}
		// abort、純粋仮想関数、不正な引数----------------------------------------------------------
		_set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
		std::signal(SIGABRT, OnAbort);
		_set_purecall_handler(OnPurecall);
		_set_invalid_parameter_handler(OnInvalidParameter);
		_set_error_mode(_OUT_TO_STDERR);
#ifdef _DEBUG
		_CrtSetReportHook(OnCrtReport);
#endif
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Watch
	// [機能]	別のスレッドで進み具合を監視し、30秒進まなければ主スレッドの状況を出して終わる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	終了コードは 3。s_bDone で抜ける
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Watch()
	{
		long long	nLast	= -1;
		int			nStill	= 0;
		while (!s_bDone)
		{
			// 0.5秒ごとに、s_nBeat が変わらない回数を数える----------------------------------------
			::Sleep(500);
			const long long	nNow	= s_nBeat;
			nStill	= nNow == nLast ? nStill + 1 : 0;
			nLast	= nNow;
			// 固まりとみなし、主スレッドを止めて呼出し履歴を出す-----------------------------------
			if (nStill >= 60)
			{
				std::printf("FATAL hang (30s without progress)\n");
				DumpHistory();
				CONTEXT	context	= {};
				context.ContextFlags	= CONTEXT_FULL;
				::SuspendThread(s_hMainThread);
				if (::GetThreadContext(s_hMainThread, &context))
				{
					PrintStack(context, s_hMainThread);
				}
				std::fflush(stdout);
				::TerminateProcess(::GetCurrentProcess(), 3);
			}
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	OnMsgFilter
	// [機能]	思いがけないメニューのループ(キーで開くメニューなど)は閉じる
	// [引数]	nCode	: フックの種類(MSGF_MENU など)
	//			wParam	: フックの引数
	//			lParam	: フックの引数
	// [戻値]	次のフックの戻値
	// [備考]	閉じるのは 100ms に1回まで
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	LRESULT CALLBACK OnMsgFilter(int nCode, WPARAM wParam, LPARAM lParam)
	{
		if (nCode == MSGF_MENU)
		{
			static DWORD	s_nLast	= 0;
			if (::GetTickCount() - s_nLast > 100)
			{
				s_nLast = ::GetTickCount();
				++s_nMenuLoops;
				::EndMenu();
			}
		}
		return ::CallNextHookEx(nullptr, nCode, wParam, lParam);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	wxWidgets の記録を受けて、エラーを失敗にする
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CFailLog : public wxLog
	{
	protected:
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CFailLog::DoLogRecord
		// [機能]	エラー以上は失敗にする。警告は、同じ文の最初の1回だけ出力する
		// [引数]	level	: 記録の重さ
		//			msg		: 記録の文
		// [戻値]	なし
		// [備考]	SendMessage(SB_GETRECT) のエラーは数えない
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void DoLogRecord(wxLogLevel level, const wxString& msg, const wxLogRecordInfo&) override
		{
			if (level <= wxLOG_Error && !msg.Contains("SendMessage(SB_GETRECT)"))
			{
				Fail("wxLogError", U8(msg), true);
			}
			else if (level == wxLOG_Warning)
			{
				static std::map<std::string, int>	s_seen;
				if (++s_seen[U8(msg)] == 1)
				{
					std::printf("warning: %s (context %s)\n", U8(msg).c_str(), s_strContext.c_str());
				}
			}
		}
	};

	// 基本の操作===================================================================================

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Drain
	// [機能]	本物と同じイベントループで、たまったメッセージと空き時間の処理をすべて行う
	// [引数]	loop	: 回すイベントループ
	// [戻値]	なし
	// [備考]	処理中に増える分があるので3回繰り返す。1回の配送は 500 件まで
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Drain(wxEventLoopBase& loop)
	{
		for (int i = 0; i < 3; ++i)
		{
			for (int n = 0; n < 500 && loop.Pending(); ++n)
			{
				loop.Dispatch();
			}
			wxTheApp->ProcessPendingEvents();
			loop.ProcessIdle();
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Pump
	// [機能]	たまった処理をすべて行う
	//			設定画面の中では、そのループで回す。別のループにすると、画面を閉じる処理(EndModal)が働かない
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Pump()
	{
		if (wxEventLoopBase* pActive = wxEventLoopBase::GetActive())
		{
			Drain(*pActive);
			return;
		}
		wxGUIEventLoop				loop;
		const wxEventLoopActivator	activate(&loop);
		Drain(loop);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Hwnd
	// [機能]	窓のハンドルを取り出す
	// [引数]	window	: 対象の窓
	// [戻値]	ハンドル
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	HWND Hwnd(wxWindow& window)		{ return static_cast<HWND>(window.GetHandle());	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CommandEnabled
	// [機能]	コマンドが使えるかを、画面の更新のイベントで調べる
	// [引数]	nId	: コマンドID
	// [戻値]	true:使える、false:使えない
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool CommandEnabled(int nId)
	{
		wxUpdateUIEvent	event(nId);
		s_pFrame->GetEventHandler()->ProcessEvent(event);
		return !event.GetSetEnabled() || event.GetEnabled();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FocusIsText
	// [機能]	フォーカスが文字の入力欄にあるかを調べる
	// [引数]	なし
	// [戻値]	true:入力欄
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool FocusIsText()
	{
		return dynamic_cast<wxTextEntry*>(wxWindow::FindFocus()) != nullptr;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Forbidden
	// [機能]	試験で実行しないコマンドかを調べる(終了、説明書)
	//			利用者のクリップボードに触れないために、入力欄のコピーと貼り付けは起こさない
	// [引数]	nId	: コマンドID
	// [戻値]	true:実行しない
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool Forbidden(int nId)
	{
		return nId == wxID_EXIT || nId == ID_HELP_MANUAL || ((nId == wxID_COPY || nId == wxID_PASTE) && FocusIsText());
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Menu
	// [機能]	メニューのコマンドを画面に送る
	// [引数]	nId	: コマンドID
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Menu(int nId)
	{
		wxCommandEvent	event(wxEVT_MENU, nId);
		event.SetEventObject(s_pFrame);
		s_pFrame->GetEventHandler()->ProcessEvent(event);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Command
	// [機能]	禁止でないコマンドを送る
	//			2回で元に戻る設定は、元に戻しておく(コピーしてから開く、は EXE の隣に書くので)
	// [引数]	nId	: コマンドID
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Command(int nId)
	{
		if (Forbidden(nId))
		{
			return;
		}
		Menu(nId);
		if (nId == ID_FORCE_COPY)
		{
			Menu(nId);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FindPreview
	// [機能]	開いている印刷プレビューを探す
	// [引数]	なし
	// [戻値]	プレビューの画面。なければ nullptr
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	CHsPreviewPanel* FindPreview()
	{
		for (wxWindow* pChild : s_pFrame->GetChildren())
		{
			CHsPreviewPanel*	p	= dynamic_cast<CHsPreviewPanel*>(pChild);
			if (p && !p->IsClosed())
			{
				return p;
			}
		}
		return nullptr;
	}

	// ---- データとファイル ----
	std::vector<std::string>	s_astrGood;		// 開けるはずのデータ
	std::vector<std::string>	s_astrOdd;		// 壊れたものや点数の少ないもの

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	WriteBytes
	// [機能]	ファイルに指定のバイト列を書く
	// [引数]	path	: 出力先
	//			p		: データ
	//			n		: バイト数
	// [戻値]	true:成功、false:失敗
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool WriteBytes(const fs::path& path, const void* p, size_t n)
	{
		std::FILE*	fp	= nullptr;
		if (_wfopen_s(&fp, path.c_str(), L"wb") != 0 || !fp)
		{
			return false;
		}
		const bool	bOk	= std::fwrite(p, 1, n, fp) == n;
		std::fclose(fp);
		return bOk;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	WriteText
	// [機能]	ファイルに文字列を書く(終端の 0 は含まない)
	// [引数]	path	: 出力先
	//			psz		: 書く文字列
	// [戻値]	true:成功、false:失敗
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool WriteText(const fs::path& path, const char* psz)
	{
		return WriteBytes(path, psz, std::strlen(psz));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MakeU16
	// [機能]	16ビット符号なし整数のデータを s_src に作る
	// [引数]	pszName		: ファイル名
	//			nChannels	: チャンネル数(6まで)
	//			nSteps		: ステップ数
	// [戻値]	なし
	// [備考]	1番目のチャンネルは 1000 周期の値、2番目は 500 の一定値、ほかは 100 周期の値
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void MakeU16(const char* pszName, int nChannels, int nSteps)
	{
		// チャンネルの情報(名前は A～F、有効範囲は 0～65535)---------------------------------------
		std::vector<HSS_TMD_DATAINFO>	info;
		const char* const				apszTag[]	= { "A", "B", "C", "D", "E", "F" };
		for (int i = 0; i < nChannels; ++i)
		{
			info.push_back(HsTestInfo(apszTag[i], 0.0f, 1.0f));
			info.back().fMax	= 65535.0f;
			info.back().fFull	= 65535.0f;
		}
		// データ-----------------------------------------------------------------------------------
		std::vector<uint16_t>	data;
		for (int i = 0; i < nSteps; ++i)
		{
			for (int c = 0; c < nChannels; ++c)
			{
				data.push_back(static_cast<uint16_t>(c == 0 ? i % 1000 : c == 1 ? 500 : (i + c) % 100));
			}
		}
		// 書き出して、指定の名前に変える-----------------------------------------------------------
		CHsDataMF	mf;
		HsTestLoadU16(mf, s_src, info, data);		// 0点は読めなくてもよい
		fs::rename(s_src / "t.tmd", s_src / pszName);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MakeFloat
	// [機能]	NaN、無限大、大きな値を含む float のデータを作る
	// [引数]	pszName	: ファイル名
	// [戻値]	なし
	// [備考]	3チャンネル、500 ステップ、10Hz。2番目のチャンネルはすべて NaN
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void MakeFloat(const char* pszName)
	{
		constexpr int	CH = 3, STEPS = 500;
		// チャンネルの情報-------------------------------------------------------------------------
		std::vector<HSS_TMD_DATAINFO>	info;
		for (const char* pszTag : { "A", "B", "C" })
		{
			info.push_back(HsTestInfo(pszTag));
			info.back().cDataType	= static_cast<int8_t>(HS_TMD_TYPE_R32);
			info.back().fMax		= 100.0f;
			info.back().fFull		= 100.0f;
		}
		// データ-----------------------------------------------------------------------------------
		std::vector<float>	data;
		const float			fNan	= std::numeric_limits<float>::quiet_NaN();
		const float			fInf	= std::numeric_limits<float>::infinity();
		for (int i = 0; i < STEPS; ++i)
		{
			data.push_back(i % 50 == 0 ? fNan : static_cast<float>(i % 100));
			data.push_back(fNan);
			data.push_back(i % 70 == 0 ? fInf : i % 90 == 0 ? -fInf : i % 110 == 0 ? 3.0e38f : static_cast<float>(i));
		}
		// ファイルの見出し-------------------------------------------------------------------------
		HSS_TMD_HEADER	header	= {};
		std::memcpy(header.szMagic, HS_TMD_MAGIC_MK1, HS_TMD_MAGIC_LEN);
		header.fSmpRate		= 10.0f;
		header.cSmpRateType	= HS_TMD_TIME_SEC;
		header.dwStepSize	= CH * sizeof(float);
		header.dwStepNum	= STEPS;
		header.dwChNum		= CH;
		// 見出し、チャンネル情報、データの順に並べて書く-------------------------------------------
		std::vector<uint8_t>	bytes;
		const auto	Add	= [&bytes](const void* p, size_t n)
		{
			bytes.insert(bytes.end(), static_cast<const uint8_t*>(p), static_cast<const uint8_t*>(p) + n);
		};
		Add(&header, sizeof(header));
		Add(info.data(), info.size() * sizeof(HSS_TMD_DATAINFO));
		Add(data.data(), data.size() * sizeof(float));
		WriteBytes(s_src / pszName, bytes.data(), bytes.size());
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	RestoreFiles
	// [機能]	元のデータを、開くための場所へ写し直す
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void RestoreFiles()
	{
		std::error_code	ec;
		for (const auto& entry : fs::directory_iterator(s_src, ec))
		{
			fs::copy_file(entry.path(), s_dir / entry.path().filename(), fs::copy_options::overwrite_existing, ec);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MakeFiles
	// [機能]	試験に使うデータと設定のファイルを作る
	// [引数]	なし
	// [戻値]	なし
	// [備考]	作る場所は s_src。最後に s_dir へ写す
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void MakeFiles()
	{
		// 開けるはずのデータと、点の少ないデータ---------------------------------------------------
		MakeU16("d1.tmd", 4, 10000);
		fs::copy_file(s_src / "d1.tmd", s_src / "d2.tmd");
		MakeU16("one.tmd", 1, 1);
		MakeU16("two.tmd", 2, 2);
		MakeU16("zero.tmd", 2, 0);
		MakeFloat("nan.tmd");
		s_astrGood	= { "d1.tmd", "d2.tmd" };
		s_astrOdd	= { "one.tmd", "two.tmd", "zero.tmd", "nan.tmd", "broken.tmd", "trunc.tmd", "empty.tmd", "none.tmd" };
		// 壊れたデータ。trunc.tmd は途中で切れたもの-----------------------------------------------
		WriteText(s_src / "broken.tmd", "TMD_MK1 this is not a data file");
		WriteText(s_src / "empty.tmd", "");
		std::error_code	ec;
		fs::copy_file(s_src / "d1.tmd", s_src / "trunc.tmd", ec);
		fs::resize_file(s_src / "trunc.tmd", fs::file_size(s_src / "d1.tmd") * 2 / 3, ec);

		// 同梱のデータの小さいもの2つ
		std::vector<std::pair<uintmax_t, fs::path>>	sample;
		for (const auto& entry : fs::directory_iterator(fs::path(HS_SAMPLE_DIR), ec))
		{
			const std::wstring	strExt	= entry.path().extension().wstring();
			if (entry.is_regular_file() && (::_wcsicmp(strExt.c_str(), L".tmd") == 0) && entry.file_size() > 1000
				&& entry.file_size() < 3000000)
			{
				sample.emplace_back(entry.file_size(), entry.path());
			}
		}
		std::sort(sample.begin(), sample.end());
		for (size_t i = 0; i < sample.size() && i < 2; ++i)
		{
			const std::string	strName	= "s" + std::to_string(i) + ".tmd";
			fs::copy_file(sample[i].second, s_src / strName, ec);
			if (!ec)
			{
				s_astrGood.push_back(strName);
				std::printf("sample: %s %llu bytes\n", sample[i].second.filename().string().c_str(),
					static_cast<unsigned long long>(sample[i].first));
			}
		}

		// 解析の条件のファイル(演算、積分など)と、中身の合わないファイル
		WriteText(s_src / "a.fcf", "[Data]\nOutput=Y\tWY\tu\t0\t100\t1\n[Pre Formula]\n[Formula]\nY=A*2\n");
		WriteText(s_src / "a.idc",
			"[Range Setting]\nPosition Unit=-1\nDuration Data Count=100\nIntegrate Step=0\nDisplay Trend Step=7\n"
			"[Integrate Data]\nVersion=1\nInfoCH1=SumA\tA\tu\t2\t0\t0\t0\tVAL/10\nInfoCH2=SumB\tB\tu\t2\t0\t0\t0\tVAL\n"
			"[Step Integration]\nStep1=all\nStartPos0=0\t0\n");
		WriteText(s_src / "a.mcc", "[Multi]\n");
		WriteText(s_src / "bad.cfg", "x\n");
		WriteText(s_src / "a.dpc", "x\n");
		WriteText(s_src / "a.csv", "1,2,3\n");
		// 設定のファイル(履歴とファイル選択に使う)
		CHsDataMF	data;
		const std::u8string	strData	= (s_src / "d1.tmd").u8string();
		if (data.Load(reinterpret_cast<const char*>(strData.c_str())) == EHsLoadResult::Ok)
		{
			const auto	Path	= [](const char* psz) { return U8(ToWx(s_src / psz));	};
			CHsReadLine	lines;
			lines.Add(100);
			lines.Add(5000);
			lines.Save(Path("a.rlp").c_str());
			CHsDispLimit	limit;
			limit.Save(Path("a.gdl").c_str(), data);
			CHsLineChartCfgArray	cfg;
			cfg.SaveFile(Path("a.cfg").c_str(), data);
			CHsExtGraph	graph("Arial");
			graph.SaveFile(Path("a.grp").c_str(), 0, true);
		}
		RestoreFiles();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ListFiles
	// [機能]	一時フォルダーの中の、指定の拡張子のファイルを名前順に並べる
	// [引数]	astrExt	: 小文字の拡張子(".tmd" など)。空ならすべて
	// [戻値]	ファイルの一覧
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::vector<fs::path> ListFiles(const std::vector<std::wstring>& astrExt)
	{
		std::vector<fs::path>	list;
		std::error_code			ec;
		for (const auto& entry : fs::directory_iterator(s_dir, ec))
		{
			std::wstring	strExt	= entry.path().extension().wstring();
			std::transform(strExt.begin(), strExt.end(), strExt.begin(), ::towlower);
			if (entry.is_regular_file()
				&& (astrExt.empty() || std::find(astrExt.begin(), astrExt.end(), strExt) != astrExt.end()))
			{
				list.push_back(entry.path());
			}
		}
		std::sort(list.begin(), list.end());
		return list;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FilterExts
	// [機能]	フィルター("説明|*.tmd;*.smd|...")の拡張子を取り出す
	// [引数]	strFilter	: ファイル選択のフィルター
	// [戻値]	小文字の拡張子(".tmd" の形)の一覧
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::vector<std::wstring> FilterExts(const wxString& strFilter)
	{
		std::vector<std::wstring>	exts;
		const std::wstring			str	= strFilter.Lower().ToStdWstring();
		for (size_t n = str.find(L"*."); n != std::wstring::npos; n = str.find(L"*.", n + 1))
		{
			size_t	nEnd	= n + 2;
			while (nEnd < str.size() && ::iswalnum(str[nEnd]))
			{
				++nEnd;
			}
			if (nEnd > n + 2)
			{
				exts.push_back(str.substr(n + 1, nEnd - n - 1));
			}
		}
		return exts;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ChooseOpen
	// [機能]	開くファイルの選択をでたらめに決める
	// [引数]	strFilter	: ファイル選択のフィルター
	// [戻値]	選んだパス。空は取消
	// [備考]	15% は取消、10% はすべての種類から選ぶ
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString ChooseOpen(const wxString& strFilter)
	{
		const int	n	= Rnd(100);
		if (n < 15)
		{
			return wxString();
		}
		std::vector<fs::path>	list	= ListFiles(n < 25 ? std::vector<std::wstring>() : FilterExts(strFilter));
		return list.empty() ? wxString() : ToWx(list[static_cast<size_t>(Rnd(static_cast<int>(list.size())))]);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ChooseSave
	// [機能]	保存先の選択をでたらめに決める
	// [引数]	strFilter	: ファイル選択のフィルター
	// [戻値]	保存先のパス。空は取消
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString ChooseSave(const wxString& strFilter)
	{
		// 2割は取消--------------------------------------------------------------------------------
		const int	n	= Rnd(100);
		if (n < 20)
		{
			return wxString();
		}
		const std::vector<std::wstring>	exts	= FilterExts(strFilter);
		// あるファイルを選んで上書きする場合-------------------------------------------------------
		if (n < 35)
		{
			const std::vector<fs::path>	list	= ListFiles(exts);
			if (!list.empty())
			{
				return ToWx(list[static_cast<size_t>(Rnd(static_cast<int>(list.size())))]);
			}
		}
		// 新しい名前。拡張子はないこともある-------------------------------------------------------
		const std::wstring	strExt	= exts.empty() || n < 50 ? std::wstring()
			: exts[static_cast<size_t>(Rnd(static_cast<int>(exts.size())))];
		return ToWx(s_dir / (L"new" + std::to_wstring(Rnd(6)) + strExt));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	RandomClip
	// [機能]	クリップボードの中身をでたらめに決める
	// [引数]	なし
	// [戻値]	文字列(表の形、数値でないもの、大きな値、日本語など)
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString RandomClip()
	{
		static const char* const	apsz[]	= { "", "1", "abc", "1\t2\t3\n4\t5\t6\n", "-1e300", "nan", "A\tB\n",
			"\xE6\x97\xA5\xE6\x9C\xAC\t\xE8\xAA\x9E\n", "\t\t\n\n", "999999999999999999999999" };
		return wxString::FromUTF8(apsz[Rnd(static_cast<int>(std::size(apsz)))]);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CollectMenuIds
	// [機能]	メニューの項目を、下の階層も含めて集める
	// [引数]	menu	: 対象のメニュー
	//			anId	: 追加先。コマンドID
	//			pNames	: 追加先。項目の文字。nullptr なら集めない
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void CollectMenuIds(wxMenu& menu, std::vector<int>& anId, std::vector<std::string>* pNames = nullptr)
	{
		for (wxMenuItem* pItem : menu.GetMenuItems())
		{
			if (pItem->IsSubMenu())
			{
				CollectMenuIds(*pItem->GetSubMenu(), anId, pNames);
			}
			else if (!pItem->IsSeparator())
			{
				anId.push_back(pItem->GetId());
				if (pNames)
				{
					pNames->push_back(U8(pItem->GetItemLabelText()));
				}
			}
		}
	}

	std::map<int, std::string>	s_mapName;		// コマンドの文字

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Name
	// [機能]	コマンドを記録に出す形にする
	// [引数]	nId	: コマンドID
	// [戻値]	番号と項目の文字。文字が分からなければ "?"
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string Name(int nId)
	{
		const auto	it	= s_mapName.find(nId);
		return Format("%d ", nId) + (it == s_mapName.end() ? std::string("?") : it->second);
	}

	// 窓口の差し替え===============================================================================

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	DrawPage
	// [機能]	印刷の1ページを、メモリー上の画像に描く
	// [引数]	printout	: 印刷の内容
	//			nPage		: ページ番号(1から)
	// [戻値]	空の画像
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxImage DrawPage(CHsPrintout& printout, int nPage)
	{
		wxBitmap	bitmap(1200, 850, 24);
		{
			wxMemoryDC	dc(bitmap);
			dc.SetBackground(*wxWHITE_BRUSH);
			dc.Clear();
			printout.SetPPIScreen(96, 96);
			printout.SetPPIPrinter(100, 100);
			printout.SetPageSizePixels(1200, 850);
			printout.SetDC(&dc);
			printout.OnPreparePrinting();
			printout.OnPrintPage(nPage);
			printout.SetDC(nullptr);
		}
		return wxImage();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	利用者への確認、ファイル選択、クリップボード、プリンターを、でたらめな応答に差し替える
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CTestUi : public CUiHost
	{
	public:
		void Message(wxWindow*, const wxString& str, long) override	{ Log("message: " + U8(str.Left(80)));	}
		bool Confirm(wxWindow*, const wxString&) override			{ const bool b = Chance(75); Log(Format("confirm %d", b)); return b;	}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CTestUi::ConfirmNo
		// [機能]	半々で「はい」か「いいえ」を返す
		// [引数]	str	: 確認の文
		// [戻値]	true:はい、false:いいえ
		// [備考]	100 万を超えるステップのブランクの追加は、必ず断る
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		bool ConfirmNo(wxWindow*, const wxString& str) override
		{
			bool	b	= Chance(50);
			// 数億ステップのブランクの追加は、端末のメモリを使い切るので行わない
			long long	nSteps	= 0;
			if (str.Contains(wxString::FromUTF8("ブランク")) && str.ToLongLong(&nSteps) == false
				&& wxString(str.BeforeFirst(wxUniChar(0x30B9))).ToLongLong(&nSteps) && nSteps > 1000000)
			{
				b = false;
			}
			Log(Format("confirmNo %d", b));
			return b;
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CTestUi::AskSave
		// [機能]	変更の保存の確認に答える
		// [引数]	なし
		// [戻値]	wxNO(5回に3回)、wxYES、wxCANCEL のどれか
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		int AskSave(wxWindow*, const wxString&) override
		{
			const int	an[]	= { wxNO, wxNO, wxNO, wxYES, wxCANCEL };
			const int	n		= an[Rnd(5)];
			Log(Format("askSave %s", n == wxNO ? "no" : n == wxYES ? "yes" : "cancel"));
			return n;
		}
		bool GetClipboard(wxString& str) override						{ str = RandomClip(); return Chance(90);	}
		bool SetClipboard(const wxString&) override						{ return Chance(95);	}
		bool SetClipboardPicture(wxWindow*, const CHsGraphPicture&) override	{ return Chance(90);	}
		bool IsPrinterReady(const wxPrintData&) override				{ return Chance(90);	}
		bool ShowPrintDialog(wxWindow*, wxPrintDialogData&) override	{ return Chance(60);	}
		bool ShowPageSetup(wxWindow*, wxPageSetupDialogData&) override	{ return Chance(50);	}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CTestUi::RunPrinter
		// [機能]	印刷の代わりに、最初と最後のページを画像に描く
		// [引数]	printout	: 印刷の内容
		// [戻値]	1割は wxPRINTER_ERROR、ほかは wxPRINTER_NO_ERROR
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		wxPrinterError RunPrinter(wxWindow*, wxPrintout& printout, wxPrintDialogData&) override
		{
			Log("runPrinter");
			CHsPrintout&	hs	= static_cast<CHsPrintout&>(printout);
			DrawPage(hs, 1);
			const int64_t	nPages	= hs.GetPageCount();
			if (nPages > 1 && !hs.IsTooLarge())
			{
				DrawPage(hs, static_cast<int>(nPages));
			}
			return Chance(90) ? wxPRINTER_NO_ERROR : wxPRINTER_ERROR;
		}
		void WarpPointer(wxWindow&, const wxPoint&) override	{}
		bool IsAltDown() override								{ return s_bAltDown;	}
		bool IsShiftDown() override								{ return (::GetKeyState(VK_SHIFT) & 0x8000) != 0;	}
		bool GetMousePos(wxWindow&, wxPoint& pt) override		{ pt = s_ptMouse; return s_bMouseIn;	}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CTestUi::ShowPopup
		// [機能]	右クリックメニューを出す代わりに、項目を選んで実行する
		// [引数]	window	: メニューを出す窓
		//			menu	: 右クリックメニュー
		// [戻値]	なし
		// [備考]	s_bPopupCollect なら項目を集めるだけ。s_nPopupPick が 0 以上ならその項目を選ぶ
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		void ShowPopup(wxWindow& window, wxMenu& menu) override
		{
			// 項目の文字を覚える-------------------------------------------------------------------
			std::vector<int>			anId;
			std::vector<std::string>	astrName;
			CollectMenuIds(menu, anId, &astrName);
			for (size_t i = 0; i < anId.size(); ++i)
			{
				s_mapName[anId[i]] = astrName[i];
			}
			if (s_bPopupCollect)
			{
				s_anPopupIds = anId;
				return;
			}
			// 選ぶ項目。指定がなければ、75% の確率でどれかを選ぶ-----------------------------------
			int	nId	= s_nPopupPick;
			if (nId < 0 && !anId.empty() && Chance(75))
			{
				nId = anId[static_cast<size_t>(Rnd(static_cast<int>(anId.size())))];
			}
			s_nPopupPick = -1;
			if (nId < 0 || std::find(anId.begin(), anId.end(), nId) == anId.end() || Forbidden(nId)
				|| !CommandEnabled(nId))
			{
				return;
			}
			// 選んだコマンドの実行。コピーしてから開く、は2回で戻す--------------------------------
			Log("popup: " + Name(nId));
			for (int i = 0; i < (nId == ID_FORCE_COPY ? 2 : 1); ++i)
			{
				wxCommandEvent	event(wxEVT_MENU, nId);
				event.SetEventObject(&menu);
				window.GetEventHandler()->ProcessEvent(event);
			}
		}
		bool OnLoadProgress(int64_t, int64_t) override		{ return Progress();	}
		bool OnCopyProgress(int64_t, int64_t) override		{ return Progress();	}
		bool OnAnalProgress(int64_t, int64_t) override		{ return Progress();	}
		bool OnSaveProgress(int64_t, int64_t) override		{ return Progress();	}
		bool OnEditProgress(int64_t, int64_t) override		{ return Progress();	}
		bool OnBatchProgress(int64_t, int64_t) override		{ return Progress();	}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CTestUi::AskFiles
		// [機能]	複数のファイルの選択に、tmd を 0～3 個選んで答える
		// [引数]	astrPath	: 選んだパスの追加先
		// [戻値]	true:選んだ、false:取消
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		bool AskFiles(wxWindow*, const wxString&, const wxString&, const wxString&, wxArrayString& astrPath) override
		{
			const std::vector<fs::path>	list	= ListFiles({ L".tmd" });
			const int					nCount	= Rnd(4);
			for (int i = 0; i < nCount && !list.empty(); ++i)
			{
				astrPath.Add(ToWx(list[static_cast<size_t>(Rnd(static_cast<int>(list.size())))]));
			}
			Log(Format("askFiles %d", static_cast<int>(astrPath.size())));
			return !astrPath.empty();
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CTestUi::AskFolder
		// [機能]	フォルダーの選択に答える。一時フォルダーの中の3つのどれか
		// [引数]	なし
		// [戻値]	選んだフォルダー。空は取消
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		wxString AskFolder(wxWindow*, const wxString&, const wxString&) override
		{
			if (Chance(25))
			{
				return wxString();
			}
			const fs::path	dir	= s_dir / ("folder" + std::to_string(Rnd(3)));
			std::error_code	ec;
			fs::create_directories(dir, ec);
			return ToWx(dir);
		}
		wxString AskFile(wxWindow*, const wxString&, const wxString& strFilter, const wxString&, const wxString&,
			bool bSave) override
		{
			const wxString	str	= bSave ? ChooseSave(strFilter) : ChooseOpen(strFilter);
			Log("askFile " + U8(str.AfterLast('\\')));
			return str;
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CTestUi::AskSaveFile
		// [機能]	保存先とフィルターの選択に答える
		// [引数]	strFilter	: ファイル選択のフィルター
		//			nFilter		: 選んだフィルターの番号を返す(0から)
		// [戻値]	保存先のパス。空は取消
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		wxString AskSaveFile(wxWindow*, const wxString&, const wxString& strFilter, const wxString&, const wxString&,
			int& nFilter) override
		{
			const int	nCount	= static_cast<int>(strFilter.Freq('|') + 1) / 2;
			nFilter = Rnd(std::max(nCount, 1));
			const wxString	str	= ChooseSave(strFilter);
			Log(Format("askSaveFile %d ", nFilter) + U8(str.AfterLast('\\')));
			return str;
		}
		bool AskColour(wxWindow*, uint32_t& dwColor) override
		{
			dwColor = s_rng() & 0xFFFFFF;
			return Chance(60);
		}

		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CTestUi::AskFont
		// [機能]	文字の設定に答える。高さ(0 や負の値を含む)と斜体を変える
		// [引数]	font	: 変更先
		// [戻値]	true:決定、false:取消
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		bool AskFont(wxWindow*, CHsGraphFont& font, bool) override
		{
			const int	an[]	= { 0, 10, 60, 100, 240, 720, -100 };
			font.nHeight = an[Rnd(7)];
			font.byItalic = static_cast<uint8_t>(Rnd(2));
			return Chance(60);
		}

	private:
		// 読込などの進み具合の通知。3% の確率で中止する
		static bool Progress()
		{
			++s_nBeat;
			return !Chance(3);
		}
	};
	CTestUi		s_ui;

	// マウスとキー=================================================================================

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ClassOf
	// [機能]	窓のクラス名を取り出す
	// [引数]	hWnd	: 窓
	// [戻値]	クラス名
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string ClassOf(HWND hWnd)
	{
		wchar_t	sz[128]	= {};
		::GetClassNameW(hWnd, sz, 127);
		return U8(wxString(sz));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Describe
	// [機能]	窓を記録に出す形にする
	// [引数]	window	: 対象の窓
	// [戻値]	C++ の型の名前と ID
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::string Describe(wxWindow& window)
	{
		std::string	str	= typeid(window).name();
		if (str.rfind("class ", 0) == 0)
		{
			str = str.substr(6);
		}
		return str + Format("(%d)", window.GetId());
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SetModifiers
	// [機能]	Ctrl と Shift が押されている状態を設定する
	// [引数]	bCtrl	: true:Ctrl を押している
	//			bShift	: true:Shift を押している
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void SetModifiers(bool bCtrl, bool bShift)
	{
		BYTE	ab[256]	= {};
		ab[VK_CONTROL]	= bCtrl ? 0x80 : 0;
		ab[VK_SHIFT]	= bShift ? 0x80 : 0;
		::SetKeyboardState(ab);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	RandomMouse
	// [機能]	window へのマウスの操作(クリック、ドラッグ、ダブルクリック、右クリック、ホイール、移動)をでたらめに行う
	//			メッセージはためて送る(押した後の追跡のループに入っても、離すが届く)
	// [引数]	window	: 操作する窓
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void RandomMouse(wxWindow& window)
	{
		const HWND	hWnd	= Hwnd(window);
		RECT		rc		= {};
		::GetClientRect(hWnd, &rc);
		if (rc.right <= 0 || rc.bottom <= 0)
		{
			return;
		}
		// 窓の中の位置。端も含める-----------------------------------------------------------------
		const auto	RandomPoint	= [&rc]
		{
			// 端と少し外側も含める
			const int	x	= Chance(10) ? (Chance(50) ? 0 : rc.right - 1) : Rnd(rc.right);
			const int	y	= Chance(10) ? (Chance(50) ? 0 : rc.bottom - 1) : Rnd(rc.bottom);
			return wxPoint(x, y);
		};
		// 同時に押すキーと、最初の位置-------------------------------------------------------------
		const bool		bCtrl	= Chance(10);
		const bool		bShift	= Chance(10);
		const WPARAM	nMod	= (bCtrl ? MK_CONTROL : 0) | (bShift ? MK_SHIFT : 0);
		wxPoint			pt		= RandomPoint();
		s_ptMouse	= pt;
		s_bMouseIn	= Chance(90);
		const auto	Post	= [hWnd](UINT nMsg, WPARAM w, const wxPoint& p)
		{
			::PostMessageW(hWnd, nMsg, w, MAKELPARAM(p.x, p.y));
		};
		// 標準のメニューが出る部品では、右ボタンを使わない-----------------------------------------
		const std::string	strClass	= ClassOf(hWnd);
		const bool			bNativeMenu	= strClass == "Edit" || strClass == "ComboBox" || strClass.rfind("RICH", 0) == 0;
		const int			nKind		= Rnd(7);
		static const char* const	apsz[]	= { "click", "drag", "dblclick", "rclick", "wheel", "move", "press-rclick" };
		Log(Format("mouse %s %s (%d,%d) mod=%d ", apsz[nKind], Describe(window).c_str(), pt.x, pt.y, static_cast<int>(nMod)));
		SetModifiers(bCtrl, bShift);
		s_bAltDown = Chance(3);
		// 操作の種類ごとの送信---------------------------------------------------------------------
		switch (nKind)
		{
		// クリック
		case 0:
			Post(WM_MOUSEMOVE, nMod, pt);
			Post(WM_LBUTTONDOWN, MK_LBUTTON | nMod, pt);
			Post(WM_LBUTTONUP, nMod, pt);
			break;
		case 1:
		case 6:
		// ドラッグ。外へ出ることもある
		{
			Post(WM_LBUTTONDOWN, MK_LBUTTON | nMod, pt);
			Pump();
			const int	nMoves	= 1 + Rnd(4);
			for (int i = 0; i < nMoves; ++i)
			{
				pt = RandomPoint();
				if (Chance(10))
				{
					pt = wxPoint(Chance(50) ? -50 : rc.right + 50, Chance(50) ? -50 : rc.bottom + 50);
				}
				s_ptMouse = pt;
				Post(WM_MOUSEMOVE, MK_LBUTTON | nMod, pt);
				Pump();
			}
			if (nKind == 6 && !bNativeMenu)		// ドラッグの途中で右ボタンやキー
			{
				if (Chance(50))
				{
					Post(WM_RBUTTONDOWN, MK_LBUTTON | MK_RBUTTON, pt);
					Post(WM_RBUTTONUP, MK_LBUTTON, pt);
				}
				else
				{
					::PostMessageW(hWnd, WM_KEYDOWN, VK_ESCAPE, 1);
				}
				Pump();
			}
			Post(WM_LBUTTONUP, nMod, pt);
			break;
		}
		case 2:
			// ダブルクリック
			Post(WM_LBUTTONDOWN, MK_LBUTTON | nMod, pt);
			Post(WM_LBUTTONUP, nMod, pt);
			Post(WM_LBUTTONDBLCLK, MK_LBUTTON | nMod, pt);
			Post(WM_LBUTTONUP, nMod, pt);
			break;
		case 3:
			// 右クリック
			if (!bNativeMenu)
			{
				Post(WM_RBUTTONDOWN, MK_RBUTTON | nMod, pt);
				Post(WM_RBUTTONUP, nMod, pt);
			}
			break;
		case 4:
		{
			// ホイール。120 単位でない小さな量も送る
			const short	nDelta	= static_cast<short>((Chance(50) ? 1 : -1) * (Chance(20) ? 40 : 120 * (1 + Rnd(3))));
			POINT		ptScreen	= { pt.x, pt.y };
			::ClientToScreen(hWnd, &ptScreen);
			::PostMessageW(hWnd, WM_MOUSEWHEEL, MAKEWPARAM(nMod, nDelta), MAKELPARAM(ptScreen.x, ptScreen.y));
			break;
		}
		default:
			// ボタンを押さない移動と、窓から出る通知
			for (int i = 0; i < 3; ++i)
			{
				pt = RandomPoint();
				s_ptMouse = pt;
				Post(WM_MOUSEMOVE, nMod, pt);
				Pump();
			}
			if (Chance(50))
			{
				::PostMessageW(hWnd, WM_MOUSELEAVE, 0, 0);
			}
			break;
		}
		// キーの状態を戻す-------------------------------------------------------------------------
		Pump();
		SetModifiers(false, false);
		s_bAltDown = false;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FreezesKeys
	// [機能]	ダイアログの移動のキー(Tab、矢印)で固まる状態か調べる
	//			フォーカスのある窓が「コントロールの親」なのに、子のコントロールがないと、
	//			Windows の移動先探し(GetNextDlgTabItem)が終わらない
	// [引数]	hFocus	: フォーカスのある窓。nullptr も可
	// [戻値]	true:固まる状態
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool FreezesKeys(HWND hFocus)
	{
		return hFocus && (::GetWindowLongPtrW(hFocus, GWL_EXSTYLE) & WS_EX_CONTROLPARENT) != 0
			&& ::GetWindow(hFocus, GW_CHILD) == nullptr;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	RandomKey
	// [機能]	window にフォーカスを移して、キーを1つでたらめに送る
	//			クリップボードに触れる組合せ(Ctrl+C/X/V、Ctrl/Shift+Insert、Shift+Delete)は作らない
	// [引数]	window	: 対象の窓
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void RandomKey(wxWindow& window)
	{
		// 送るキーと、同時に押すキー---------------------------------------------------------------
		static const int	an[]	= { VK_LEFT, VK_RIGHT, VK_UP, VK_DOWN, VK_TAB, VK_RETURN, VK_DELETE, VK_F2, VK_SPACE,
			VK_PRIOR, VK_NEXT, VK_HOME, VK_END, VK_ESCAPE, VK_BACK };
		const int	nKey	= an[Rnd(static_cast<int>(std::size(an)))];
		const bool	bCtrl	= Chance(15);
		const bool	bShift	= nKey != VK_DELETE && Chance(15);
		// 利用者のキーは、フォーカスのある窓にだけ届く---------------------------------------------
		if (window.AcceptsFocus())
		{
			window.SetFocus();
		}
		const HWND	hWnd	= ::GetFocus();
		if (!hWnd)
		{
			return;
		}
		// 固まる状態の確認-------------------------------------------------------------------------
		wxWindow*	pFocus	= wxWindow::FindFocus();
		const bool	bNavKey	= nKey == VK_TAB || nKey == VK_LEFT || nKey == VK_RIGHT || nKey == VK_UP || nKey == VK_DOWN;
		if (bNavKey && FreezesKeys(hWnd))		// 送ると試験が固まって続かないので、失敗として数えて送らない
		{
			Fail("keyboard freeze", Format("key %d would hang in GetNextDlgTabItem: ", nKey)
				+ (pFocus ? Describe(*pFocus) : ClassOf(hWnd)));
			return;
		}
		// 押して離すを送る-------------------------------------------------------------------------
		Log(Format("key %d ctrl=%d shift=%d focus=", nKey, bCtrl, bShift) + (pFocus ? Describe(*pFocus) : ClassOf(hWnd)));
		SetModifiers(bCtrl, bShift);
		const LPARAM	lKey	= 1 | (static_cast<LPARAM>(::MapVirtualKeyW(static_cast<UINT>(nKey), MAPVK_VK_TO_VSC)) << 16);
		::PostMessageW(hWnd, WM_KEYDOWN, static_cast<WPARAM>(nKey), lKey);
		::PostMessageW(hWnd, WM_KEYUP, static_cast<WPARAM>(nKey), lKey | (1 << 30) | (1LL << 31));
		Pump();
		SetModifiers(false, false);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	TypeChar
	// [機能]	window にフォーカスを移して、数値に使う文字などを1文字入力する
	// [引数]	window	: 対象の窓
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void TypeChar(wxWindow& window)
	{
		static const wchar_t	ach[]	= L"0123456789-.eaz ,";
		const wchar_t			ch		= ach[Rnd(static_cast<int>(std::size(ach)) - 1)];
		if (window.AcceptsFocus())
		{
			window.SetFocus();
		}
		const HWND	hWnd	= ::GetFocus();
		if (!hWnd)
		{
			return;
		}
		Log(Format("char %c ", static_cast<char>(ch)) + ClassOf(hWnd));
		::PostMessageW(hWnd, WM_CHAR, ch, 1);
		Pump();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	RandomScroll
	// [機能]	window のスクロールバーをでたらめに操作する
	// [引数]	window	: 対象の窓
	// [戻値]	なし
	// [備考]	スクロールできない方向は何もしない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void RandomScroll(wxWindow& window)
	{
		// 操作の種類と向き-------------------------------------------------------------------------
		static const int	an[]	= { SB_LINEUP, SB_LINEDOWN, SB_PAGEUP, SB_PAGEDOWN, SB_TOP, SB_BOTTOM, SB_THUMBTRACK,
			SB_THUMBPOSITION, SB_ENDSCROLL };
		const int	nCode	= an[Rnd(static_cast<int>(std::size(an)))];
		const UINT	nMsg	= Chance(70) ? WM_HSCROLL : WM_VSCROLL;
		const HWND	hWnd	= Hwnd(window);
		const int	nBar	= nMsg == WM_HSCROLL ? SB_HORZ : SB_VERT;
		SCROLLINFO	si		= {};
		si.cbSize	= sizeof(si);
		si.fMask	= SIF_ALL;
		if (!::GetScrollInfo(hWnd, nBar, &si) || si.nMax <= si.nMin)
		{
			return;
		}
		// つまみの移動は、先に位置を変える---------------------------------------------------------
		int	nPos	= si.nPos;
		if (nCode == SB_THUMBTRACK || nCode == SB_THUMBPOSITION)
		{
			nPos = si.nMin + Rnd(si.nMax - si.nMin + 1);
			si.fMask = SIF_POS;
			si.nPos = nPos;
			::SetScrollInfo(hWnd, nBar, &si, FALSE);
		}
		// 通知を送る-------------------------------------------------------------------------------
		Log(Format("scroll %s code=%d pos=%d %s", nMsg == WM_HSCROLL ? "H" : "V", nCode, nPos, Describe(window).c_str()));
		::SendMessageW(hWnd, nMsg, MAKEWPARAM(nCode, nPos), 0);
		if (nCode != SB_ENDSCROLL && Chance(70))
		{
			::SendMessageW(hWnd, nMsg, MAKEWPARAM(SB_ENDSCROLL, 0), 0);
		}
		Pump();
	}

	// 設定画面の操作===============================================================================

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CollectControls
	// [機能]	表示中で使える部品を、下の階層も含めて集める
	// [引数]	parent	: 調べる窓
	//			list	: 追加先
	// [戻値]	なし
	// [備考]	文字、画像、線、枠そのものは含めない
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void CollectControls(wxWindow& parent, std::vector<wxWindow*>& list)
	{
		for (wxWindow* pChild : parent.GetChildren())
		{
			if (!pChild->IsShown() || !pChild->IsEnabled() || pChild->IsTopLevel())
			{
				continue;
			}
			if (dynamic_cast<wxStaticText*>(pChild) || dynamic_cast<wxStaticBitmap*>(pChild)
				|| dynamic_cast<wxStaticLine*>(pChild))
			{
				continue;
			}
			if (!dynamic_cast<wxStaticBox*>(pChild))
			{
				list.push_back(pChild);
			}
			if (!dynamic_cast<wxRadioBox*>(pChild) && !dynamic_cast<wxSpinCtrl*>(pChild)
				&& !dynamic_cast<wxSpinCtrlDouble*>(pChild))
			{
				CollectControls(*pChild, list);
			}
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	RandomText
	// [機能]	入力欄に入れる文字列をでたらめに決める
	// [引数]	なし
	// [戻値]	数値の端の値、数値でない文字、日本語、演算の式、300 文字の文字列など
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString RandomText()
	{
		static const char* const	apsz[]	= { "", "0", "1", "-1", "0.5", "100", "2", "99999999999", "1e300", "-1e-300",
			"nan", "abc", "\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E", "1,2,3", "inf", "2147483647", "-2147483648", " ", "1.5",
			"A", "B", "A*2", "Y=A+B" };
		const int	n	= Rnd(static_cast<int>(std::size(apsz)) + 1);
		return n == static_cast<int>(std::size(apsz)) ? wxString('X', 300) : wxString::FromUTF8(apsz[n]);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Fire
	// [機能]	部品のコマンドのイベントを起こす
	// [引数]	window	: 部品
	//			type	: イベントの種類
	//			nSel	: 選んだ項目の番号
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Fire(wxWindow& window, wxEventType type, int nSel = 0)
	{
		wxCommandEvent	event(type, window.GetId());
		event.SetEventObject(&window);
		event.SetInt(nSel);
		window.GetEventHandler()->ProcessEvent(event);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Notify
	// [機能]	部品の通知(WM_COMMAND)を親の窓に送る
	// [引数]	window	: 部品
	//			nCode	: 通知の番号(CBN_SELCHANGE など)
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Notify(wxWindow& window, int nCode)
	{
		::SendMessageW(::GetParent(Hwnd(window)), WM_COMMAND,
			MAKEWPARAM(::GetDlgCtrlID(Hwnd(window)), nCode), reinterpret_cast<LPARAM>(Hwnd(window)));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Operate
	// [機能]	部品の種類に合わせて、でたらめに1回操作する
	// [引数]	ctrl	: 操作する部品
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Operate(wxWindow& ctrl)
	{
		++s_nBeat;
		// ボタン、チェックボックス-----------------------------------------------------------------
		if (dynamic_cast<wxButton*>(&ctrl) || dynamic_cast<wxCheckBox*>(&ctrl) || dynamic_cast<wxRadioButton*>(&ctrl)
			|| dynamic_cast<wxToggleButton*>(&ctrl))
		{
			Log("click " + Describe(ctrl) + " " + U8(ctrl.GetLabel()));
			::SendMessageW(Hwnd(ctrl), BM_CLICK, 0, 0);
		}
		// ラジオボックス---------------------------------------------------------------------------
		else if (wxRadioBox* pRadio = dynamic_cast<wxRadioBox*>(&ctrl))
		{
			const int	n	= Rnd(static_cast<int>(pRadio->GetCount()));
			if (pRadio->IsItemEnabled(n) && pRadio->IsItemShown(n))
			{
				Log(Format("radiobox %s = %d", Describe(ctrl).c_str(), n));
				pRadio->SetSelection(n);
				Fire(ctrl, wxEVT_RADIOBOX, n);
			}
		}
		// コンボボックス、選択欄-------------------------------------------------------------------
		else if (wxChoice* pChoice = dynamic_cast<wxChoice*>(&ctrl))
		{
			const int	nCount	= static_cast<int>(pChoice->GetCount());
			wxComboBox*	pCombo	= dynamic_cast<wxComboBox*>(&ctrl);
			if (pCombo && !pCombo->HasFlag(wxCB_READONLY) && (nCount == 0 || Chance(30)))
			{
				const wxString	str	= RandomText();
				Log("combo " + Describe(ctrl) + " = " + U8(str.Left(40)));
				pCombo->SetValue(str);
			}
			else if (nCount > 0)
			{
				const int	n	= Rnd(nCount);
				Log(Format("choice %s = %d ", Describe(ctrl).c_str(), n) + U8(pChoice->GetString(static_cast<unsigned>(n))));
				::SendMessageW(Hwnd(ctrl), CB_SETCURSEL, static_cast<WPARAM>(n), 0);
				Notify(ctrl, CBN_SELCHANGE);
			}
		}
		// 一覧。チェックできる一覧はチェックの切替えもする-----------------------------------------
		else if (wxListBox* pList = dynamic_cast<wxListBox*>(&ctrl))
		{
			const int	nCount	= static_cast<int>(pList->GetCount());
			if (nCount > 0)
			{
				const int	n	= Rnd(nCount);
				wxCheckListBox*	pCheck	= dynamic_cast<wxCheckListBox*>(&ctrl);
				if (pCheck && Chance(50))
				{
					Log(Format("check %s %d", Describe(ctrl).c_str(), n));
					pCheck->Check(static_cast<unsigned>(n), !pCheck->IsChecked(static_cast<unsigned>(n)));
					Fire(ctrl, wxEVT_CHECKLISTBOX, n);
					return;
				}
				const bool	bDouble	= Chance(10);
				Log(Format("list %s %d dbl=%d", Describe(ctrl).c_str(), n, bDouble));
				if (pList->HasMultipleSelection())
				{
					::SendMessageW(Hwnd(ctrl), LB_SETSEL, Chance(75), n);
				}
				else
				{
					::SendMessageW(Hwnd(ctrl), LB_SETCURSEL, static_cast<WPARAM>(n), 0);
				}
				Notify(ctrl, bDouble ? LBN_DBLCLK : LBN_SELCHANGE);
			}
		}
		// 数値の上下ボタン。最小、最大、中央の値---------------------------------------------------
		else if (wxSpinCtrl* pSpin = dynamic_cast<wxSpinCtrl*>(&ctrl))
		{
			const int	an[]	= { pSpin->GetMin(), pSpin->GetMax(),
				static_cast<int>((static_cast<long long>(pSpin->GetMin()) + pSpin->GetMax()) / 2) };
			const int	n		= an[Rnd(3)];
			Log(Format("spin %s = %d", Describe(ctrl).c_str(), n));
			pSpin->SetValue(n);
			wxSpinEvent	event(wxEVT_SPINCTRL, ctrl.GetId());
			event.SetEventObject(&ctrl);
			event.SetPosition(n);
			ctrl.GetEventHandler()->ProcessEvent(event);
		}
		else if (wxSpinCtrlDouble* pSpinD = dynamic_cast<wxSpinCtrlDouble*>(&ctrl))
		{
			const double	ad[]	= { pSpinD->GetMin(), pSpinD->GetMax(), (pSpinD->GetMin() + pSpinD->GetMax()) / 2 };
			const double	d		= ad[Rnd(3)];
			Log(Format("spind %s = %g", Describe(ctrl).c_str(), d));
			pSpinD->SetValue(d);
		}
		// スライダー-------------------------------------------------------------------------------
		else if (wxSlider* pSlider = dynamic_cast<wxSlider*>(&ctrl))
		{
			const int	an[]	= { pSlider->GetMin(), pSlider->GetMax(), (pSlider->GetMin() + pSlider->GetMax()) / 2 };
			const int	n		= an[Rnd(3)];
			Log(Format("slider %s = %d", Describe(ctrl).c_str(), n));
			pSlider->SetValue(n);
			Fire(ctrl, wxEVT_SLIDER, n);
		}
		// 入力欄-----------------------------------------------------------------------------------
		else if (wxTextCtrl* pText = dynamic_cast<wxTextCtrl*>(&ctrl))
		{
			if (pText->IsEditable())
			{
				const wxString	str	= RandomText();
				Log("text " + Describe(ctrl) + " = " + U8(str.Left(40)));
				pText->SetFocus();
				if (Hwnd(ctrl) && ::IsWindow(Hwnd(ctrl)))
				{
					pText->SetValue(str);
				}
				if (Chance(20))
				{
					RandomKey(ctrl);
				}
			}
		}
		// タブ-------------------------------------------------------------------------------------
		else if (wxNotebook* pBook = dynamic_cast<wxNotebook*>(&ctrl))
		{
			if (pBook->GetPageCount() > 0)
			{
				const int	n	= Rnd(static_cast<int>(pBook->GetPageCount()));
				Log(Format("notebook %d", n));
				pBook->SetSelection(static_cast<size_t>(n));
			}
		}
		// そのほかの部品は、マウス、キー、文字、スクロール-----------------------------------------
		else
		{
			const int	n	= Rnd(10);
			if (n < 6)
			{
				RandomMouse(ctrl);
			}
			else if (n < 8)
			{
				RandomKey(ctrl);
			}
			else if (n < 9)
			{
				TypeChar(ctrl);
			}
			else
			{
				RandomScroll(ctrl);
			}
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	FindButton
	// [機能]	押せるボタンを探す
	// [引数]	dlg	: 設定画面
	//			nId	: ボタンの ID
	// [戻値]	表示中で使えるボタン。なければ nullptr
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxWindow* FindButton(wxDialog& dlg, int nId)
	{
		wxWindow*	p	= dlg.FindWindow(nId);
		return p && dynamic_cast<wxButton*>(p) && p->IsShown() && p->IsEnabled() ? p : nullptr;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	PressButton
	// [機能]	ボタンを押して、かかった時間を調べる
	// [引数]	button	: 押すボタン
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void PressButton(wxWindow& button)
	{
		Log("press " + U8(button.GetLabel()));
		Timed([&button] { ::SendMessageW(Hwnd(button), BM_CLICK, 0, 0); Pump(); });
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Drive
	// [機能]	開いた設定画面を、方針に従って操作して閉じる
	// [引数]	dlg	: 設定画面
	// [戻値]	なし
	// [備考]	4段目より深い画面は取消にする。閉じられなければ失敗にする
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Drive(wxDialog& dlg)
	{
		if (!dlg.IsShown())
		{
			return;
		}
		// 方針の決定-------------------------------------------------------------------------------
		const int	nPolicy	= s_nModalDepth >= 4 ? 0 : s_nPolicy;
		Log("dialog " + Describe(dlg) + " " + U8(dlg.GetTitle()) + Format(" policy=%d", nPolicy));
		Pump();
		// でたらめな操作。3～24 回-----------------------------------------------------------------
		if (nPolicy == 2)
		{
			const int	nOps	= 3 + Rnd(22);
			for (int i = 0; i < nOps && dlg.IsShown(); ++i)
			{
				std::vector<wxWindow*>	list;
				// 操作のたびに、部品を集め直す
				CollectControls(dlg, list);
				if (list.empty())
				{
					break;
				}
				wxWindow*	pCtrl	= list[static_cast<size_t>(Rnd(static_cast<int>(list.size())))];
				// 閉じるボタンは、早く閉じないように少なくする
				const int	nId		= pCtrl->GetId();
				if ((nId == wxID_OK || nId == wxID_CANCEL || nId == wxID_CLOSE) && Chance(85))
				{
					continue;
				}
				Timed([pCtrl] { Operate(*pCtrl); Pump(); });
			}
		}
		// OK か閉じるを押す------------------------------------------------------------------------
		if (dlg.IsShown() && nPolicy != 0)
		{
			wxWindow*	pOk	= FindButton(dlg, wxID_OK);
			if (!pOk)
			{
				pOk = FindButton(dlg, wxID_CLOSE);
			}
			if (pOk)
			{
				PressButton(*pOk);
			}
		}
		// 閉じなければ、取消、窓を閉じる、強制の終了の順に試す-------------------------------------
		if (dlg.IsShown())
		{
			if (wxWindow* pCancel = FindButton(dlg, wxID_CANCEL))
			{
				PressButton(*pCancel);
			}
		}
		if (dlg.IsShown())
		{
			Log("close");
			dlg.Close();
			Pump();
		}
		if (dlg.IsShown())
		{
			Fail("dialog not closable: " + Describe(dlg), U8(dlg.GetTitle()));
			dlg.EndModal(wxID_CANCEL);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [機能]	モーダルの画面が開くのを捕まえて、操作を予約する
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	class CDialogHook : public wxModalDialogHook
	{
	protected:
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		// [関数]	CDialogHook::Enter
		// [機能]	ファイルや色などの標準の画面は取消にする。ほかは開いた後に Drive を呼ぶ
		// [引数]	pDlg	: 開こうとする画面
		// [戻値]	wxID_CANCEL:開かない、wxID_NONE:そのまま開く
		// [備考]	なし
		//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
		int Enter(wxDialog* pDlg) override
		{
			++s_nDialogs;
			// ファイルや色の標準の画面は開かない
			if (dynamic_cast<wxFileDialog*>(pDlg) || dynamic_cast<wxDirDialog*>(pDlg)
				|| dynamic_cast<wxColourDialog*>(pDlg) || dynamic_cast<wxMessageDialog*>(pDlg))
			{
				Log("native dialog -> cancel " + Describe(*pDlg));
				return wxID_CANCEL;
			}
			++s_nModalDepth;
			pDlg->CallAfter([pDlg] { Drive(*pDlg); });
			return wxID_NONE;
		}
		void Exit(wxDialog*) override	{ --s_nModalDepth;	}
	};

	// 不変条件=====================================================================================

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Grab
	// [機能]	窓の中の、画面に出ている内容を写し取る
	// [引数]	window	: 対象の窓
	//			nWidth	: 幅 [画素] を返す
	//			nHeight	: 高さ [画素] を返す
	// [戻値]	1画素4バイト(B、G、R、予備)の上の行から順の並び。大きさ 0 などで取れなければ空
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::vector<uint8_t> Grab(wxWindow& window, int& nWidth, int& nHeight)
	{
		RECT	rc	= {};
		::GetClientRect(Hwnd(window), &rc);
		nWidth	= rc.right;
		nHeight	= rc.bottom;
		std::vector<uint8_t>	v;
		if (nWidth <= 0 || nHeight <= 0)
		{
			return v;
		}
		// 写し先の画像(上の行が先の 32 ビット)-----------------------------------------------------
		HDC			hdcWin	= ::GetDC(Hwnd(window));
		HDC			hdcMem	= ::CreateCompatibleDC(hdcWin);
		BITMAPINFO	bi		= {};
		bi.bmiHeader.biSize			= sizeof(bi.bmiHeader);
		bi.bmiHeader.biWidth		= nWidth;
		bi.bmiHeader.biHeight		= -nHeight;
		bi.bmiHeader.biPlanes		= 1;
		bi.bmiHeader.biBitCount		= 32;
		void*	pBits	= nullptr;
		HBITMAP	hBmp	= ::CreateDIBSection(hdcWin, &bi, DIB_RGB_COLORS, &pBits, nullptr, 0);
		// 画面から写す-----------------------------------------------------------------------------
		if (hBmp && pBits)
		{
			HGDIOBJ	hOld	= ::SelectObject(hdcMem, hBmp);
			if (::BitBlt(hdcMem, 0, 0, nWidth, nHeight, hdcWin, 0, 0, SRCCOPY))
			{
				::GdiFlush();
				v.assign(static_cast<const uint8_t*>(pBits), static_cast<const uint8_t*>(pBits) + static_cast<size_t>(nWidth) * nHeight * 4);
			}
			::SelectObject(hdcMem, hOld);
		}
		// 後片付け---------------------------------------------------------------------------------
		if (hBmp)
		{
			::DeleteObject(hBmp);
		}
		::DeleteDC(hdcMem);
		::ReleaseDC(Hwnd(window), hdcWin);
		return v;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	VisibleView
	// [機能]	いま表示している画面の窓を返す
	// [引数]	なし
	// [戻値]	画面の窓
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxWindow* VisibleView()
	{
		switch (s_pFrame->GetView())
		{
		case VIEW_INFO:				return &s_pFrame->GetInfo();
		case VIEW_RESULT:			return &s_pFrame->GetResult();
		case VIEW_GRAPH:			return &s_pFrame->GetGraph(GRAPH_SINGLE);
		case VIEW_GRAPH_DUAL:		return &s_pFrame->GetSplitter();
		case VIEW_GRAPH_EXT:		return &s_pFrame->GetExtGraph(HS_EXT_VIEW_NORMAL);
		default:					return &s_pFrame->GetExtGraph(HS_EXT_VIEW_READLINE);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CheckPaint
	// [機能]	いまの画面と、全部を描き直した画面が同じかを確かめる
	// [引数]	window	: 対象の窓
	// [戻値]	なし
	// [備考]	違えば、描き残しとして失敗にする
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void CheckPaint(wxWindow& window)
	{
		if (dynamic_cast<wxTextEntry*>(wxWindow::FindFocus()))		// カーソルは点滅する
		{
			return;
		}
		// いまの内容と、描き直した内容を写す-------------------------------------------------------
		Pump();
		::RedrawWindow(Hwnd(window), nullptr, nullptr, RDW_UPDATENOW | RDW_ALLCHILDREN);
		int	w = 0, h = 0, w2 = 0, h2 = 0;
		const std::vector<uint8_t>	a	= Grab(window, w, h);
		::RedrawWindow(Hwnd(window), nullptr, nullptr,
			RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN | RDW_UPDATENOW);
		const std::vector<uint8_t>	b	= Grab(window, w2, h2);
		++s_nPaintChecks;
		if (a.size() != b.size() || a.empty())
		{
			return;
		}
		// 違う画素の数と範囲-----------------------------------------------------------------------
		int	nDiff = 0, x0 = w, y0 = h, x1 = 0, y1 = 0;
		for (int y = 0; y < h; ++y)
		{
			for (int x = 0; x < w; ++x)
			{
				const size_t	i	= (static_cast<size_t>(y) * w + x) * 4;
				if (std::memcmp(&a[i], &b[i], 3) != 0)
				{
					++nDiff;
					x0 = std::min(x0, x);	x1 = std::max(x1, x);
					y0 = std::min(y0, y);	y1 = std::max(y1, y);
				}
			}
		}
		// 描き残しの失敗---------------------------------------------------------------------------
		if (nDiff > 0)
		{
			Fail("stale paint " + Describe(window),
				Format("%d pixels differ, rect (%d,%d)-(%d,%d) of %dx%d, view %d", nDiff, x0, y0, x1, y1, w, h,
					static_cast<int>(s_pFrame->GetView())));
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Check
	// [機能]	どの操作の後も成り立つはずの状態を確かめる
	// [引数]	bPaint	: true:描き残しも調べる
	// [戻値]	なし
	// [備考]	失敗のときは、続きの操作ができるように状態を戻す
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Check(bool bPaint)
	{
		Pump();
		const CMuFTDRDoc&	doc		= s_pFrame->GetDoc();
		const int64_t		nLast	= doc.GetLast();
		// 表示範囲がデータの中にある---------------------------------------------------------------
		if (doc.HasData())
		{
			for (int g = 0; g < GRAPH_COUNT; ++g)
			{
				if (!(0 <= doc.GetStart(g) && doc.GetStart(g) <= doc.GetEnd(g) && doc.GetEnd(g) <= nLast))
				{
					Fail("range", Format("graph %d: %lld-%lld last %lld", g, static_cast<long long>(doc.GetStart(g)),
						static_cast<long long>(doc.GetEnd(g)), static_cast<long long>(nLast)));
				}
			}
		}
		// 読み取り線がデータの中にある-------------------------------------------------------------
		for (int64_t i = 0; i < doc.GetLines().GetSize(); ++i)
		{
			const int64_t	nPos	= doc.GetLines().GetAt(i);
			if (!(0 <= nPos && nPos < doc.GetData().GetSteps()))
			{
				Fail("read line out of range", Format("line %lld = %lld steps %lld", static_cast<long long>(i),
					static_cast<long long>(nPos), static_cast<long long>(doc.GetData().GetSteps())));
				break;
			}
		}
		// 画面の無効、設定画面の深さ、砂時計、マウスの占有が残らない-------------------------------
		if (!s_pFrame->IsEnabled())
		{
			Fail("frame disabled", "");
			s_pFrame->Enable();
		}
		if (s_nModalDepth != 0)
		{
			Fail("modal depth", Format("%d", s_nModalDepth));
			s_nModalDepth = 0;
		}
		if (wxIsBusy())
		{
			Fail("busy cursor remains", "");
			while (wxIsBusy())
			{
				wxEndBusyCursor();
			}
		}
		if (HWND hCapture = ::GetCapture())
		{
			wxWindow*	pWnd	= wxGetActiveWindow();
			Fail("capture remains", ClassOf(hCapture) + (pWnd ? " " + Describe(*pWnd) : std::string()));
			::ReleaseCapture();
		}
		// 処理中の状態と、余分な窓が残らない-------------------------------------------------------
		CHsPreviewPanel*	pPreview	= FindPreview();
		if (!pPreview && !CommandEnabled(wxID_OPEN))
		{
			Fail("busy flag remains", "wxID_OPEN is disabled");
		}
		for (wxWindow* pTop : wxTopLevelWindows)
		{
			if (pTop != s_pFrame && pTop->IsShown())
			{
				Fail("extra top level window", Describe(*pTop) + " " + U8(pTop->GetLabel()));
				pTop->Destroy();
				break;
			}
		}
		// ツールバーの灰色と押下が、コマンドの状態と合う-------------------------------------------
		wxToolBar*	pBar	= s_pFrame->GetToolBar();
		if (!pPreview && pBar && pBar->IsShown())
		{
			pBar->UpdateWindowUI(wxUPDATE_UI_FROMIDLE);
			Pump();
			for (size_t i = 0; i < pBar->GetToolsCount(); ++i)
			{
				const wxToolBarToolBase*	pTool	= pBar->GetToolByPos(static_cast<int>(i));
				if (pTool->IsSeparator())
				{
					continue;
				}
				const WPARAM	nId			= static_cast<WPARAM>(pTool->GetId());
				const bool		bEnabled	= ::SendMessageW(Hwnd(*pBar), TB_ISBUTTONENABLED, nId, 0) != 0;
				const bool		bChecked	= ::SendMessageW(Hwnd(*pBar), TB_ISBUTTONCHECKED, nId, 0) != 0;
				if (bEnabled != CommandEnabled(pTool->GetId()))
				{
					Fail("toolbar enable mismatch", Name(pTool->GetId()) + Format(" tool=%d command=%d view=%d", bEnabled,
						!bEnabled, static_cast<int>(s_pFrame->GetView())));
					pBar->EnableTool(pTool->GetId(), !bEnabled);		// 続きの操作のために戻す
				}
				if (!bEnabled && bChecked)
				{
					Fail("disabled tool checked", Name(pTool->GetId()));
				}
			}
		}
		// メニューバーの項目も、使えるコマンドは灰色のままにならないこと(灰色の項目はキー操作も届かない)
		if (!pPreview && s_pFrame->GetMenuBar())
		{
			for (const int nId : { static_cast<int>(wxID_OPEN), static_cast<int>(wxID_EXIT), static_cast<int>(ID_BATCH_CONVERT) })
			{
				s_pFrame->DoMenuUpdates();
				if (CommandEnabled(nId) && !s_pFrame->GetMenuBar()->IsEnabled(nId))
				{
					Fail("menu enable mismatch", Name(nId) + " stays disabled in the menu bar");
					s_pFrame->GetMenuBar()->Enable(nId, true);
				}
			}
		}
		// 描き残し---------------------------------------------------------------------------------
		if (bPaint && s_bPaintCheck)
		{
			CheckPaint(pPreview ? static_cast<wxWindow&>(*pPreview) : *VisibleView());
			if (!pPreview && pBar && pBar->IsShown())
			{
				CheckPaint(*pBar);
			}
		}
	}

	// 1操作========================================================================================

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Run
	// [機能]	1つの操作を行い、時間と例外と状態を確かめる
	// [引数]	fn		: 行う操作
	//			bPaint	: true:描き残しも調べる
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	template <class FN>
	void Run(FN fn, bool bPaint)
	{
		++s_nOp;
		++s_nBeat;
		s_nInnerTime = 0;
		try
		{
			Timed([&fn] { fn(); Pump(); });
		}
		catch (const std::exception& e)
		{
			Fail("c++ exception", e.what());
		}
		catch (...)
		{
			Fail("c++ exception", "unknown");
		}
		Check(bPaint);
	}

	// 画面と状態===================================================================================

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	DataPath
	// [機能]	一時フォルダーの中のファイルのパスを作る
	// [引数]	strName	: ファイル名
	// [戻値]	パス
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxString DataPath(const std::string& strName)
	{
		return ToWx(s_dir / fs::path(strName));
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SetDirs
	// [機能]	利用者の設定と保存先を一時フォルダーにする
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void SetDirs()
	{
		CAppSettings&	settings	= s_pFrame->GetSettings();
		settings.m_strLastLoad		= ToWx(s_dir);
		settings.m_strLastSave		= ToWx(s_dir);
		settings.m_strPickupSave	= ToWx(s_dir);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CreateFrame
	// [機能]	メイン画面を作り、設定ファイルの履歴を登録して表示する
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void CreateFrame()
	{
		s_pFrame = new CMainFrame(DataPath("a.ini"));
		SetDirs();
		const std::pair<EHsHistory, const char*>	aHistory[]	=
		{
			{ HISTORY_CFG, "a.cfg" }, { HISTORY_GDL, "a.gdl" }, { HISTORY_FCF, "a.fcf" }, { HISTORY_GRP, "a.grp" },
			{ HISTORY_ARC, "bad.cfg" }, { HISTORY_DVC, "bad.cfg" }, { HISTORY_FLC, "bad.cfg" },
		};
		for (const auto& [eKind, pszName] : aHistory)
		{
			s_pFrame->GetSettings().AddHistory(eKind, DataPath(pszName));
		}
		s_pFrame->SetSize(0, 0, 1100, 760);
		s_pFrame->Show();
		s_pFrame->Raise();
		s_pFrame->SetFocus();
		Pump();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	DestroyFrame
	// [機能]	メイン画面を破棄する
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void DestroyFrame()
	{
		s_pFrame->Destroy();
		s_pFrame = nullptr;
		Pump();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ClosePreview
	// [機能]	印刷プレビューが開いていれば閉じる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void ClosePreview()
	{
		if (CHsPreviewPanel* pPreview = FindPreview())
		{
			pPreview->ClosePreview();
			Pump();
		}
	}

	// 状態: 0 データなし、1 データあり、2 読み取り線1本、3 線3本と拡大、4 解析の条件と結果
	constexpr int	STATES	= 5;

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	SetState
	// [機能]	データと画面を、指定の状態と画面に作り直す
	// [引数]	nState	: 状態の番号(0～4、STATES の説明を参照)
	//			nView	: 表示する画面(EViewType の値)
	// [戻値]	なし
	// [備考]	データは d1.tmd と d2.tmd を交互に開く
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void SetState(int nState, int nView)
	{
		static int	s_nToggle	= 0;
		// 前の操作の後始末-------------------------------------------------------------------------
		ClosePreview();
		s_nPolicy = 0;
		s_nPopupPick = -1;
		RestoreFiles();
		SetDirs();
		CMuFTDRDoc&	doc	= s_pFrame->GetDoc();
		doc.SetModified(false);
		// 画面の設定と大きさを元に戻す-------------------------------------------------------------
		if (s_pFrame->IsAdvancedEdit())
		{
			Menu(ID_ADVANCED_EDIT);
		}
		if (!s_pFrame->GetToolBar()->IsShown())
		{
			Menu(ID_VIEW_TOOLBAR);
		}
		if (s_pFrame->IsMaximized())
		{
			s_pFrame->Maximize(false);
		}
		s_pFrame->SetSize(0, 0, 1100, 760);
		// データなし(壊れたファイルを開く)---------------------------------------------------------
		if (nState == 0)
		{
			s_pFrame->OpenFile(DataPath("broken.tmd"));
			Pump();
			return;
		}
		// データを開く-----------------------------------------------------------------------------
		const wxString	strData	= DataPath(++s_nToggle % 2 ? "d1.tmd" : "d2.tmd");
		for (int i = 0; i < 20 && !s_pFrame->OpenFile(strData); ++i)	// 読込の中止が起きたら開き直す
		{
			doc.SetModified(false);
		}
		Pump();
		if (!doc.HasData())
		{
			Fail("state reset", "cannot open " + U8(strData));
			return;
		}
		// 読み取り線-------------------------------------------------------------------------------
		if (nState >= 2)
		{
			for (const int64_t nPos : { int64_t(3000), int64_t(1200), int64_t(7000) })
			{
				if (nPos < doc.GetData().GetSteps())
				{
					doc.GetLines().Add(nPos);
				}
				if (nState == 2)
				{
					break;
				}
			}
			doc.NotifyLines();
		}
		// 表示範囲の拡大---------------------------------------------------------------------------
		if (nState >= 3)
		{
			s_pFrame->SwitchView(VIEW_GRAPH);
			doc.SetRange(1000, 4000);
		}
		// 解析の条件を読み、統計、積分、演算を行う-------------------------------------------------
		if (nState == 4)
		{
			CAnalysisState&	anal	= doc.Anal();
			s_pFrame->LoadFormula(DataPath("a.fcf"));
			anal.idc.Load(U8(DataPath("a.idc")).c_str());
			anal.multi.Load(U8(DataPath("a.mcc")).c_str(), true);
			s_pFrame->SwitchView(VIEW_GRAPH);
			Menu(ID_STAT_BETWEEN);
			Menu(ID_INTEG_RUN);
			Menu(ID_FORMULA_RUN);
			Pump();
		}
		s_pFrame->SwitchView(static_cast<EViewType>(nView));
		Pump();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MenuIds
	// [機能]	メニューバーの項目を集め、項目の文字を覚える
	// [引数]	なし
	// [戻値]	重複、終了、説明書、空の履歴を除いたコマンドID
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	std::vector<int> MenuIds()
	{
		std::vector<int>			anId;
		std::vector<std::string>	astrName;
		wxMenuBar*					pBar	= s_pFrame->GetMenuBar();
		if (pBar)
		{
			for (size_t i = 0; i < pBar->GetMenuCount(); ++i)
			{
				CollectMenuIds(*pBar->GetMenu(i), anId, &astrName);
			}
		}
		for (size_t i = 0; i < anId.size(); ++i)
		{
			s_mapName[anId[i]] = astrName[i];
		}
		std::vector<int>	anOut;
		for (const int nId : anId)
		{
			if (nId != wxID_EXIT && nId != ID_HELP_MANUAL && nId != ID_HISTORY_EMPTY
				&& std::find(anOut.begin(), anOut.end(), nId) == anOut.end())
			{
				anOut.push_back(nId);
			}
		}
		return anOut;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	PopupTarget
	// [機能]	右クリックする窓を返す
	// [引数]	なし
	// [戻値]	いまの画面の窓
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	wxWindow* PopupTarget()
	{
		switch (s_pFrame->GetView())
		{
		case VIEW_INFO:				return &s_pFrame->GetInfo();
		case VIEW_RESULT:			return &s_pFrame->GetResult();
		case VIEW_GRAPH:
		case VIEW_GRAPH_DUAL:		return &s_pFrame->GetGraph();
		case VIEW_GRAPH_EXT:		return &s_pFrame->GetExtGraph(HS_EXT_VIEW_NORMAL);
		default:					return &s_pFrame->GetExtGraph(HS_EXT_VIEW_READLINE);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	RightClick
	// [機能]	利用者の右クリックと同じ順で、右クリックメニューを出す
	// [引数]	なし
	// [戻値]	なし
	// [備考]	情報と結果の画面はコンテキストメニューのイベント、グラフは右ボタンのメッセージで行う
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void RightClick()
	{
		wxWindow*	pWnd	= PopupTarget();
		if (s_pFrame->GetView() == VIEW_INFO || s_pFrame->GetView() == VIEW_RESULT)
		{
			wxContextMenuEvent	event(wxEVT_CONTEXT_MENU, pWnd->GetId(), wxDefaultPosition);
			event.SetEventObject(pWnd);
			pWnd->GetEventHandler()->ProcessEvent(event);
		}
		else
		{
			RECT	rc	= {};
			::GetClientRect(Hwnd(*pWnd), &rc);
			const LPARAM	lPos	= MAKELPARAM(rc.right / 2, rc.bottom / 2);
			s_ptMouse = wxPoint(rc.right / 2, rc.bottom / 2);
			::PostMessageW(Hwnd(*pWnd), WM_RBUTTONDOWN, MK_RBUTTON, lPos);
			::PostMessageW(Hwnd(*pWnd), WM_RBUTTONUP, 0, lPos);
		}
		Pump();
	}

	int		s_nCombos	= 0;		// 確かめた組の数
	int		s_nPopups	= 0;		// 右クリックメニューから実行した組の数

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	RunCombo
	// [機能]	状態、画面、コマンド、方針の1組を確かめる
	// [引数]	nState	: 状態の番号
	//			nView	: 画面の番号
	//			bPopup	: true:右クリックメニューから、false:メニューから実行する
	//			nId		: コマンドID
	//			nPolicy	: 設定画面の方針(0:取消、1:そのまま OK、2:でたらめに操作して OK)
	// [戻値]	なし
	// [備考]	乱数の種を組から決めるので、--only で同じ操作を再現できる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void RunCombo(int nState, int nView, bool bPopup, int nId, int nPolicy)
	{
		// 状態を作り、乱数の種を決める-------------------------------------------------------------
		SetState(nState, nView);
		const unsigned	nSeed	= s_args.nSeed * 1000003u + static_cast<unsigned>(nState * 1000000 + nView * 100000 + nId * 7 + nPolicy);
		s_rng.seed(nSeed);
		s_nPolicy		= nPolicy;
		s_strContext	= Format("sweep --only %d,%d,%d,%d (%s)", nState, nView, nId, nPolicy, bPopup ? "popup" : "menu");
		++s_nCombos;
		// コマンドの実行---------------------------------------------------------------------------
		Run([&]
		{
			Log(std::string(bPopup ? "popup " : "menu ") + Name(nId));
			if (bPopup)
			{
				++s_nPopups;
				s_nPopupPick = nId;
				RightClick();
				s_nPopupPick = -1;
			}
			else
			{
				Command(nId);
			}
		}, s_nCombos % 7 == 0);
		// プレビューが開いたら、部品を操作してから閉じる-------------------------------------------
		if (FindPreview())		// プレビューは、一度描いて確かめてから閉じる
		{
			Run([&]
			{
				for (int i = 0; i < 4; ++i)
				{
					if (CHsPreviewPanel* pPreview = FindPreview())
					{
						std::vector<wxWindow*>	list;
						CollectControls(*pPreview, list);
						if (!list.empty())
						{
							Operate(*list[static_cast<size_t>(Rnd(static_cast<int>(list.size())))]);
							Pump();
						}
					}
				}
			}, true);
			ClosePreview();
			Check(false);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Sweep
	// [機能]	すべての状態と画面で、すべてのコマンドを実行する(網羅試験)
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Sweep()
	{
		long long	nIndex	= 0;
		// 状態と画面の組ごとに、メイン画面を作り直す-----------------------------------------------
		for (int nState = 0; nState < STATES; ++nState)
		{
			if (s_args.nOnlyState >= 0 && nState != s_args.nOnlyState)
			{
				continue;
			}
			for (int nView = 0; nView <= VIEW_GRAPH_LINE_EXT; ++nView)
			{
				if ((nState == 0 && nView != VIEW_INFO) || (s_args.nOnlyView >= 0 && nView != s_args.nOnlyView))
				{
					continue;
				}
				if (s_pFrame)
				{
					DestroyFrame();
				}
				CreateFrame();
				s_strContext = Format("sweep setup state=%d view=%d", nState, nView);
				SetState(nState, nView);
				Check(false);
				// メニューと右クリックメニューのコマンドを集める-----------------------------------
				std::vector<std::pair<bool, int>>	list;
				for (const int nId : MenuIds())
				{
					list.emplace_back(false, nId);
				}
				s_bPopupCollect = true;
				s_anPopupIds.clear();
				RightClick();
				s_bPopupCollect = false;
				std::vector<int>	anSeen;
				for (const int nId : s_anPopupIds)
				{
					if (nId != wxID_EXIT && nId != ID_HELP_MANUAL && nId != ID_HISTORY_EMPTY
						&& std::find(anSeen.begin(), anSeen.end(), nId) == anSeen.end())
					{
						anSeen.push_back(nId);
						list.emplace_back(true, nId);
					}
				}
				// コマンドごとの実行---------------------------------------------------------------
				for (const auto& [bPopup, nId] : list)
				{
					const long long	n	= nIndex++;
					// --only の指定があれば、そのコマンドだけ
					if (s_args.nOnlyId >= 0)
					{
						if (nId == s_args.nOnlyId)
						{
							RunCombo(nState, nView, bPopup, nId, s_args.nOnlyPolicy < 0 ? 2 : s_args.nOnlyPolicy);
						}
						continue;
					}
					if (n % s_args.nParts != s_args.nPart || (n / s_args.nParts) % s_args.nStride != 0)
					{
						continue;
					}
					// まず取消。設定画面が開いたコマンドだけ、ほかの方針でも行う
					const int	nBefore	= s_nDialogs;
					RunCombo(nState, nView, bPopup, nId, 0);
					if (s_nDialogs != nBefore)
					{
						RunCombo(nState, nView, bPopup, nId, 1);
						RunCombo(nState, nView, bPopup, nId, 2);
					}
				}
				std::printf("  state %d view %d: %zu commands, total combos %d, dialogs %d, failures %d\n", nState, nView,
					list.size(), s_nCombos, s_nDialogs, s_nFailTotal);
			}
		}
	}

	// monkey=======================================================================================
	std::vector<wxAcceleratorEntry>	s_aAccel;	// ショートカットキーの一覧

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CollectAccel
	// [機能]	メニューのショートカットキーを、下の階層も含めて集める
	// [引数]	menu	: 対象のメニュー
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void CollectAccel(const wxMenu& menu)
	{
		for (wxMenuItem* pItem : menu.GetMenuItems())
		{
			if (pItem->IsSubMenu())
			{
				CollectAccel(*pItem->GetSubMenu());
			}
			else if (!pItem->IsSeparator())
			{
				if (const std::unique_ptr<wxAcceleratorEntry> pAcc{ pItem->GetAccel() })
				{
					s_aAccel.emplace_back(pAcc->GetFlags(), pAcc->GetKeyCode(), pItem->GetId());
				}
			}
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Shortcut
	// [機能]	ショートカットキーをでたらめに1つ押す
	// [引数]	なし
	// [戻値]	なし
	// [備考]	Ctrl も Alt もないキーは F6 だけを送る
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Shortcut()
	{
		if (s_aAccel.empty())
		{
			return;
		}
		// キーを選ぶ-------------------------------------------------------------------------------
		const wxAcceleratorEntry&	acc	= s_aAccel[static_cast<size_t>(Rnd(static_cast<int>(s_aAccel.size())))];
		if (Forbidden(acc.GetCommand()))
		{
			return;
		}
		// 仮想キーコードと修飾キーに直す-----------------------------------------------------------
		const int	nWx		= acc.GetKeyCode();
		const int	nVk		= nWx == WXK_LEFT ? VK_LEFT : nWx == WXK_RIGHT ? VK_RIGHT : nWx == WXK_F6 ? VK_F6
			: nWx >= WXK_F1 && nWx <= WXK_F12 ? VK_F1 + nWx - WXK_F1 : nWx < 128 ? nWx : 0;
		const bool	bCtrl	= (acc.GetFlags() & wxACCEL_CTRL) != 0;
		const bool	bAlt	= (acc.GetFlags() & wxACCEL_ALT) != 0;
		const bool	bShift	= (acc.GetFlags() & wxACCEL_SHIFT) != 0;
		if (nVk == 0 || (!bCtrl && !bAlt && nVk != VK_F6))
		{
			return;
		}
		// フォーカスのある窓に送る-----------------------------------------------------------------
		if (!::GetFocus())
		{
			s_pFrame->SetFocus();
		}
		const HWND	hWnd	= ::GetFocus();
		if (!hWnd)
		{
			return;
		}
		Log("shortcut " + Name(acc.GetCommand()));
		BYTE	ab[256]	= {};
		ab[VK_CONTROL]	= bCtrl ? 0x80 : 0;
		ab[VK_MENU]		= bAlt ? 0x80 : 0;
		ab[VK_SHIFT]	= bShift ? 0x80 : 0;
		::SetKeyboardState(ab);
		s_bAltDown = bAlt;
		const bool		bExt	= nVk == VK_LEFT || nVk == VK_RIGHT;
		const LPARAM	lKey	= 1 | (static_cast<LPARAM>(::MapVirtualKeyW(static_cast<UINT>(nVk), MAPVK_VK_TO_VSC)) << 16)
			| (bExt ? 1 << 24 : 0) | (bAlt ? 1 << 29 : 0);
		::PostMessageW(hWnd, bAlt ? WM_SYSKEYDOWN : WM_KEYDOWN, static_cast<WPARAM>(nVk), lKey);
		Pump();
		SetModifiers(false, false);
		s_bAltDown = false;
		if (acc.GetCommand() == ID_FORCE_COPY)
		{
			Menu(ID_FORCE_COPY);
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ToolClick
	// [機能]	ツールバーのボタンをでたらめに1つ、実際のマウスの操作で押す
	// [引数]	なし
	// [戻値]	なし
	// [備考]	15% の確率で 2～5 回続けて押す
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void ToolClick()
	{
		wxToolBar*	pBar	= s_pFrame->GetToolBar();
		if (!pBar || !pBar->IsShown() || pBar->GetToolsCount() == 0)
		{
			return;
		}
		const wxToolBarToolBase*	pTool	= pBar->GetToolByPos(Rnd(static_cast<int>(pBar->GetToolsCount())));
		if (pTool->IsSeparator() || Forbidden(pTool->GetId()))
		{
			return;
		}
		RECT	rc	= {};
		::SendMessageW(Hwnd(*pBar), TB_GETRECT, static_cast<WPARAM>(pTool->GetId()), reinterpret_cast<LPARAM>(&rc));
		if (rc.right <= rc.left)
		{
			return;
		}
		const LPARAM	lPos	= MAKELPARAM((rc.left + rc.right) / 2, (rc.top + rc.bottom) / 2);
		const int		nTimes	= Chance(15) ? 2 + Rnd(4) : 1;		// 続けて押す
		Log(Format("tool x%d ", nTimes) + Name(pTool->GetId()));
		for (int i = 0; i < nTimes && pBar->IsShown() && !FocusIsText(); ++i)
		{
			::SendMessageW(Hwnd(*pBar), i % 2 ? WM_LBUTTONDBLCLK : WM_LBUTTONDOWN, MK_LBUTTON, lPos);
			::SendMessageW(Hwnd(*pBar), WM_LBUTTONUP, 0, lPos);
			Pump();
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ViewInput
	// [機能]	表示中の画面かプレビューの部品を、でたらめに1回操作する
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void ViewInput()
	{
		std::vector<wxWindow*>	list;
		// 操作する候補-----------------------------------------------------------------------------
		if (CHsPreviewPanel* pPreview = FindPreview())
		{
			CollectControls(*pPreview, list);
		}
		else
		{
			wxWindow*	pView	= VisibleView();
			list.push_back(pView);
			CollectControls(*pView, list);
			// 画面そのものを多くする
			for (int i = 0; i < 2; ++i)
			{
				if (s_pFrame->GetView() == VIEW_GRAPH_DUAL)
				{
					list.push_back(&s_pFrame->GetGraph(GRAPH_UPPER));
					list.push_back(&s_pFrame->GetGraph(GRAPH_LOWER));
				}
				else
				{
					list.push_back(pView);
				}
			}
		}
		if (list.empty())
		{
			return;
		}
		wxWindow&	window	= *list[static_cast<size_t>(Rnd(static_cast<int>(list.size())))];
		if (!window.IsShownOnScreen() || !window.IsEnabled())
		{
			return;
		}
		Operate(window);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Resize
	// [機能]	メイン画面の大きさを変える(最大化、ごく小さい大きさを含む)
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Resize()
	{
		const int	n	= Rnd(10);
		if (n == 0)
		{
			Log("maximize/restore");
			s_pFrame->Maximize(!s_pFrame->IsMaximized());
			return;
		}
		const wxSize	size	= n == 1 ? wxSize(1, 1) : n == 2 ? wxSize(200, 150) : wxSize(250 + Rnd(1300), 180 + Rnd(800));
		Log(Format("resize %dx%d", size.x, size.y));
		if (s_pFrame->IsMaximized())
		{
			s_pFrame->Maximize(false);
		}
		s_pFrame->SetSize(0, 0, size.x, size.y);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	MoveSash
	// [機能]	2面表示の境目をドラッグする。窓の外へも動かす
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void MoveSash()
	{
		if (s_pFrame->GetView() != VIEW_GRAPH_DUAL || FindPreview())
		{
			return;
		}
		wxSplitterWindow&	splitter	= s_pFrame->GetSplitter();
		const int			nSash		= splitter.GetSashPosition();
		const int			x			= splitter.GetClientSize().x / 2;
		const int			nTo			= Rnd(splitter.GetClientSize().y + 100) - 50;
		const int			y			= nSash + splitter.GetSashSize() / 2;
		if (splitter.GetClientSize().x <= 0 || y >= splitter.GetClientSize().y)		// 見えない境目は、利用者もつかめない
		{
			return;
		}
		Log(Format("sash %d -> %d", nSash, nTo));
		::PostMessageW(Hwnd(splitter), WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, y));
		Pump();
		::PostMessageW(Hwnd(splitter), WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(x, nTo));
		::PostMessageW(Hwnd(splitter), WM_LBUTTONUP, 0, MAKELPARAM(x, nTo));
		Pump();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	OpenSome
	// [機能]	データをでたらめに選んで開く
	// [引数]	bOdd	: true:壊れたものや点の少ないデータから、false:開けるはずのデータから選ぶ
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void OpenSome(bool bOdd)
	{
		const std::vector<std::string>&	list	= bOdd ? s_astrOdd : s_astrGood;
		const std::string&				str		= list[static_cast<size_t>(Rnd(static_cast<int>(list.size())))];
		Log("open " + str);
		if (Chance(30))
		{
			RestoreFiles();
		}
		if (Chance(50))
		{
			s_pFrame->GetDoc().SetModified(false);
		}
		s_pFrame->OpenFile(DataPath(str));
		SetDirs();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	AddLines
	// [機能]	グラフの表示範囲をでたらめに変えて、読み取り線を追加する
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void AddLines()
	{
		CMuFTDRDoc&	doc	= s_pFrame->GetDoc();
		if (!doc.HasData() || FindPreview())
		{
			return;
		}
		const EViewType	eView	= s_pFrame->GetView();
		if (!CMainFrame::IsGraphView(eView))
		{
			Log("to graph");
			Menu(Chance(70) ? ID_VIEW_GRAPH : ID_VIEW_GRAPH_DUAL);
		}
		const int64_t	nLast	= doc.GetLast();
		const int64_t	nWidth	= std::max<int64_t>(1, nLast >> Rnd(8));
		const int64_t	nStart	= Rnd(static_cast<int>(std::max<int64_t>(1, nLast - nWidth + 1)));
		Log(Format("range %lld+%lld and add line", static_cast<long long>(nStart), static_cast<long long>(nWidth)));
		doc.SetRange(nStart, std::min(nStart + nWidth, nLast));
		Menu(ID_LINE_ADD);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Monkey
	// [機能]	使えるコマンド、ボタン、キー、マウスの操作をでたらめに続ける(ランダムな操作の試験)
	// [引数]	なし
	// [戻値]	なし
	// [備考]	--steps か --seconds の上限で終わる。GDI と USER の資源の増え過ぎも調べる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Monkey()
	{
		// 準備-------------------------------------------------------------------------------------
		s_rng.seed(s_args.nSeed);
		CreateFrame();
		OpenSome(false);
		Check(false);
		const ULONGLONG	nStart	= ::GetTickCount64();
		int				nStep	= 0;
		DWORD			nGdi0 = 0, nUser0 = 0;
		// 操作の繰返し-----------------------------------------------------------------------------
		for (; nStep < s_args.nSteps && ::GetTickCount64() - nStart < static_cast<ULONGLONG>(s_args.nSeconds) * 1000; ++nStep)
		{
			s_strContext	= Format("monkey step %d view %d", nStep, static_cast<int>(s_pFrame->GetView()));
			s_nPolicy		= Chance(60) ? 2 : Chance(60) ? 1 : 0;
			const bool	bPreview	= FindPreview() != nullptr;
			const int	n			= Rnd(100);
			// 乱数の値で操作の種類を決める
			Run([&]
			{
				if (bPreview && Chance(25))
				{
					Log("close preview");
					ClosePreview();
				}
				else if (!s_pFrame->GetDoc().HasData() && Chance(50))
				{
					OpenSome(false);
				}
				else if (n < 28)
				{
					// 使えるコマンドを多く選ぶ
					const std::vector<int>	anId	= MenuIds();
					for (int i = 0; i < 8 && !anId.empty(); ++i)
					{
						const int	nId	= anId[static_cast<size_t>(Rnd(static_cast<int>(anId.size())))];
						if (CommandEnabled(nId) || Chance(5))
						{
							Log("menu " + Name(nId));
							Command(nId);
							break;
						}
					}
				}
				else if (n < 40)
				{
					ToolClick();
				}
				else if (n < 50)
				{
					Shortcut();
				}
				else if (n < 72)
				{
					ViewInput();
				}
				else if (n < 76)
				{
					Resize();
				}
				else if (n < 79)
				{
					MoveSash();
				}
				else if (n < 82)
				{
					AddLines();
				}
				else if (n < 86)
				{
					Log("right click");
					if (!FindPreview())
					{
						RightClick();
					}
				}
				else if (n < 89)
				{
					const EViewType	eView	= static_cast<EViewType>(Rnd(VIEW_GRAPH_LINE_EXT + 1));
					const int		an[]	= { ID_VIEW_INFO, ID_VIEW_RESULT, ID_VIEW_GRAPH, ID_VIEW_GRAPH_DUAL,
						ID_VIEW_GRAPH_EXT, ID_VIEW_GRAPH_LINE_EXT };
					Log("view " + Name(an[eView]));
					Menu(an[eView]);
				}
				else if (n < 91)
				{
					OpenSome(Chance(70));		// 全体の1割くらいは、壊れたものや点の少ないデータ
				}
				else
				{
					ViewInput();
				}
			}, nStep % 15 == 14);
			// 資源の数の記録(100 回目を基準にする)-------------------------------------------------
			if (nStep == 100)
			{
				nGdi0	= ::GetGuiResources(::GetCurrentProcess(), GR_GDIOBJECTS);
				nUser0	= ::GetGuiResources(::GetCurrentProcess(), GR_USEROBJECTS);
			}
			if (nStep > 100 && nStep % 500 == 0)
			{
				std::printf("  step %d gdi %lu user %lu\n", nStep, ::GetGuiResources(::GetCurrentProcess(), GR_GDIOBJECTS),
					::GetGuiResources(::GetCurrentProcess(), GR_USEROBJECTS));
			}
		}
		// 結果の出力と、資源の増え過ぎの判定-------------------------------------------------------
		ClosePreview();
		const DWORD	nGdi	= ::GetGuiResources(::GetCurrentProcess(), GR_GDIOBJECTS);
		const DWORD	nUser	= ::GetGuiResources(::GetCurrentProcess(), GR_USEROBJECTS);
		std::printf("monkey: %d steps, %d dialogs, gdi %lu -> %lu, user %lu -> %lu\n", nStep, s_nDialogs, nGdi0, nGdi,
			nUser0, nUser);
		if (nGdi0 != 0 && (nGdi > nGdi0 + 300 || nUser > nUser0 + 300))
		{
			Fail("resource growth", Format("gdi %lu -> %lu, user %lu -> %lu", nGdi0, nGdi, nUser0, nUser));
		}
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ProbePaint
	// [機能]	専用のデスクトップで画面の内容を写せるかを調べ、ショートカットキーを集める
	// [引数]	なし
	// [戻値]	なし
	// [備考]	写した中の色が3色以上なら、描き残しの確認をする
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void ProbePaint()
	{
		// グラフを描く-----------------------------------------------------------------------------
		CreateFrame();
		s_pFrame->OpenFile(DataPath("d1.tmd"));
		s_pFrame->SwitchView(VIEW_GRAPH);
		Pump();
		::RedrawWindow(Hwnd(*s_pFrame), nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
		// 写して色の数を数える---------------------------------------------------------------------
		int							w = 0, h = 0;
		const std::vector<uint8_t>	v	= Grab(s_pFrame->GetGraph(), w, h);
		std::map<uint32_t, int>		colours;
		for (size_t i = 0; i + 3 < v.size() && colours.size() < 16; i += 4 * 7)
		{
			++colours[v[i] | (v[i + 1] << 8) | (v[i + 2] << 16)];
		}
		s_bPaintCheck = colours.size() >= 3;
		std::printf("paint check: %s (%dx%d, %zu colours)\n", s_bPaintCheck ? "enabled" : "disabled", w, h, colours.size());
		// ショートカットキー(F6 は別に足す)--------------------------------------------------------
		MenuIds();
		for (size_t i = 0; i < s_pFrame->GetMenuBar()->GetMenuCount(); ++i)
		{
			CollectAccel(*s_pFrame->GetMenuBar()->GetMenu(i));
		}
		s_aAccel.emplace_back(wxACCEL_NORMAL, WXK_F6, ID_NEXT_PANE);
		DestroyFrame();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CloseByExit
	// [機能]	最後に一度だけ、終了のコマンドで閉じる。窓が残れば失敗にする
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void CloseByExit()
	{
		if (!s_pFrame)
		{
			CreateFrame();
		}
		s_strContext = "exit";
		++s_nOp;
		ClosePreview();
		s_pFrame->GetDoc().SetModified(false);
		Log("menu wxID_EXIT");
		Menu(wxID_EXIT);
		Pump();
		Pump();
		for (wxWindow* pTop : wxTopLevelWindows)
		{
			if (pTop->IsShown())
			{
				Fail("window remains after exit", Describe(*pTop));
			}
		}
		s_pFrame = nullptr;
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	Repro
	// [機能]	見つかった不具合を、決まった手順で確かめる(--mode repro)。固まるキーは送らずに状態を調べる
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void Repro()
	{
		// 一括処理などの画面を閉じた後も、ショートカットキーが効く---------------------------------
		s_nPolicy = 0;
		for (const int nId : { ID_BATCH_CONVERT, ID_BATCH_PICKUP, ID_BATCH_CUT, ID_APPEND_FILES, ID_MARGE_FILE })
		{
			CreateFrame();
			s_pFrame->OpenFile(DataPath("d1.tmd"));
			Pump();
			s_strContext = "repro toolbar";
			Run([nId]
			{
				Log("menu " + Name(nId));
				Menu(nId);
				Pump();
				// 閉じた後に Ctrl+O が効くか(開く画面は、フックが取消にする)
				s_pFrame->SetFocus();
				const int	nBefore	= s_nDialogs;
				BYTE		ab[256]	= {};
				ab[VK_CONTROL]	= 0x80;
				::SetKeyboardState(ab);
				::PostMessageW(::GetFocus(), WM_KEYDOWN, 'O', 1);
				Pump();
				SetModifiers(false, false);
				if (s_nDialogs == nBefore)
				{
					Fail("shortcut dead", "Ctrl+O does nothing after " + Name(nId));
				}
			}, false);
			DestroyFrame();
		}
		// 詳細グラフの設定画面を取消した後に、キーで固まらない-------------------------------------
		for (const int nView : { ID_VIEW_GRAPH_EXT, ID_VIEW_GRAPH_LINE_EXT })
		{
			CreateFrame();
			s_pFrame->OpenFile(DataPath("d1.tmd"));
			Pump();
			s_strContext = "repro detail graph setup";
			Run([nView]
			{
				Menu(nView);
				Pump();
				Log("menu " + Name(ID_VIEW_SETUP) + ", cancel");
				Menu(ID_VIEW_SETUP);
				Pump();
				VisibleView()->SetFocus();
				if (FreezesKeys(::GetFocus()))
				{
					Fail("keyboard freeze", "arrow or Tab key after the setup dialog would hang: " + Name(nView));
				}
			}, false);
			DestroyFrame();
		}
		// 大きな分割数でも、表の表示で待たせない(行数は 10000 まで)--------------------------------
		CreateFrame();
		s_strContext = "repro multi range";
		{
			wxString			strLastLoad;
			CMultiRangeDlg		dlg(s_pFrame, CHsCalcRangeInfo(), wxString(), strLastLoad);
			wxDynamicCast(dlg.FindWindow(CMultiRangeDlg::ID_COUNT), wxTextCtrl)->SetValue("999999999");
			const ULONGLONG		nStart	= ::GetTickCount64();
			Fire(*dlg.FindWindow(CMultiRangeDlg::ID_COUNT), wxEVT_TEXT_ENTER);
			const ULONGLONG		nTime	= ::GetTickCount64() - nStart;
			const int			nRows	= wxDynamicCast(dlg.FindWindow(CMultiRangeDlg::ID_GRID), wxGrid)->GetNumberRows();
			std::printf("multi range: %d rows %llu ms\n", nRows, nTime);
			CHsCalcRangeInfo	info;
			info.SetMultiCount(nRows);
			const ULONGLONG		nSave	= ::GetTickCount64();
			info.Save(U8(DataPath("big.mcc")).c_str());
			std::printf("multi range: save %llu ms\n", ::GetTickCount64() - nSave);
			if (nRows != 10000 || nTime > (HS_TEST_ASAN ? 6000u : 2000u))
			{
				Fail("slow table", Format("%d rows %llu ms", nRows, nTime));
			}
		}
		DestroyFrame();
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	RunTests
	// [機能]	一時フォルダーを準備し、指定の試験を行って後片付けする
	// [引数]	なし
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void RunTests()
	{
		// 一時フォルダー。TEMP もその中にする------------------------------------------------------
		s_dir	= fs::temp_directory_path() / ("hs_ui_monkey_" + std::to_string(::GetCurrentProcessId()));
		s_src	= s_dir / "src";
		fs::create_directories(s_src);
		fs::current_path(s_dir);
		::SetEnvironmentVariableW(L"TEMP", s_dir.c_str());
		::SetEnvironmentVariableW(L"TMP", s_dir.c_str());
		s_rng.seed(s_args.nSeed);
		// データの準備と、設定画面の捕捉-----------------------------------------------------------
		MakeFiles();
		ProbePaint();
		CDialogHook	hook;
		hook.Register();
		const ULONGLONG	nStart	= ::GetTickCount64();
		const DWORD		nGdi0	= ::GetGuiResources(::GetCurrentProcess(), GR_GDIOBJECTS);
		const DWORD		nUser0	= ::GetGuiResources(::GetCurrentProcess(), GR_USEROBJECTS);
		// 網羅試験と、資源の残りの確認-------------------------------------------------------------
		if (s_args.strMode == "sweep" || s_args.strMode == "all")
		{
			Sweep();
			std::printf("sweep: %d combos (%d popup), %d dialogs, %.1f s\n", s_nCombos, s_nPopups, s_nDialogs,
				(::GetTickCount64() - nStart) / 1000.0);
			if (s_pFrame)
			{
				DestroyFrame();
			}
			const DWORD	nGdi	= ::GetGuiResources(::GetCurrentProcess(), GR_GDIOBJECTS);
			const DWORD	nUser	= ::GetGuiResources(::GetCurrentProcess(), GR_USEROBJECTS);
			std::printf("sweep resources: gdi %lu -> %lu, user %lu -> %lu\n", nGdi0, nGdi, nUser0, nUser);
			if (nGdi > nGdi0 + 400 || nUser > nUser0 + 300)
			{
				Fail("resource growth", Format("gdi %lu -> %lu, user %lu -> %lu", nGdi0, nGdi, nUser0, nUser));
			}
		}
		// 再現の試験-------------------------------------------------------------------------------
		if (s_args.strMode == "repro")
		{
			if (s_pFrame)
			{
				DestroyFrame();
			}
			Repro();
		}
		// ランダムな操作の試験---------------------------------------------------------------------
		if (s_args.strMode == "monkey" || s_args.strMode == "all")
		{
			if (s_pFrame)
			{
				DestroyFrame();
			}
			Monkey();
		}
		// 終了と、結果の出力-----------------------------------------------------------------------
		CloseByExit();
		std::printf("slowest operation: %llu ms %s\n", s_nSlowest, s_strSlowest.c_str());
		std::printf("elapsed %.1f s, paint checks %d, menu loops closed %d\n", (::GetTickCount64() - nStart) / 1000.0,
			s_nPaintChecks, s_nMenuLoops);
		fs::current_path(s_dir.parent_path());
		std::error_code	ec;
		fs::remove_all(s_dir, ec);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	OnAssert
	// [機能]	wxWidgets の assert を失敗にする
	// [引数]	file	: ファイル名
	//			line	: 行番号
	//			cond	: 条件の式
	//			msg		: 説明
	// [戻値]	なし
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	void OnAssert(const wxString& file, int line, const wxString&, const wxString& cond, const wxString& msg)
	{
		Fail("assert " + U8(file.AfterLast('\\')) + Format(":%d", line),
			U8(file) + Format(":%d: ", line) + U8(cond) + " " + U8(msg), true);
	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	ParseArgs
	// [機能]	コマンドラインの引数を s_args に読む
	// [引数]	argc	: 引数の数
	//			argv	: 引数の文字列
	// [戻値]	true:成功、false:知らない引数か、値の形が誤り
	// [備考]	--only を指定すると、mode は sweep になる
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool ParseArgs(int argc, char** argv)
	{
		// 引数を1つずつ読む------------------------------------------------------------------------
		for (int i = 1; i < argc; ++i)
		{
			const std::string	str		= argv[i];
			const char*			pszNext	= i + 1 < argc ? argv[i + 1] : "";
			if (str == "--trace")
			{
				s_args.bTrace = true;
				continue;
			}
			// 値を1つ取る指定----------------------------------------------------------------------
			if (str == "--mode")		{ s_args.strMode = pszNext;										}
			else if (str == "--seed")	{ s_args.nSeed = static_cast<unsigned>(std::atoi(pszNext));		}
			else if (str == "--steps")	{ s_args.nSteps = std::atoi(pszNext);							}
			else if (str == "--seconds"){ s_args.nSeconds = std::atoi(pszNext);							}
			else if (str == "--stride")	{ s_args.nStride = std::max(1, std::atoi(pszNext));				}
			// 形を確かめる指定(--part、--only)-----------------------------------------------------
			else if (str == "--part")
			{
				if (std::sscanf(pszNext, "%d/%d", &s_args.nPart, &s_args.nParts) != 2 || s_args.nParts < 1)
				{
					return false;
				}
			}
			else if (str == "--only")
			{
				if (std::sscanf(pszNext, "%d,%d,%d,%d", &s_args.nOnlyState, &s_args.nOnlyView, &s_args.nOnlyId,
					&s_args.nOnlyPolicy) < 3)
				{
					return false;
				}
				s_args.strMode = "sweep";
			}
			else
			{
				return false;
			}
			++i;
		}
		return true;
	}
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [機能]	試験用のアプリケーション
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
class CTestApp : public wxApp
{
public:
	bool OnInit() override		{ return true;	}

	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	// [関数]	CTestApp::OnExceptionInMainLoop
	// [機能]	イベントの処理の中の例外を失敗にして、続ける
	// [引数]	なし
	// [戻値]	true:ループを続ける
	// [備考]	なし
	//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
	bool OnExceptionInMainLoop() override
	{
		try
		{
			throw;
		}
		catch (const std::exception& e)
		{
			Fail("c++ exception in event", e.what());
		}
		catch (...)
		{
			Fail("c++ exception in event", "unknown");
		}
		return true;
	}
};

wxIMPLEMENT_APP_NO_MAIN(CTestApp);

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	main
// [機能]	引数を読み、異常終了の処理と画面を準備して、試験を実行する
// [引数]	argc	: 引数の数
//			argv	: 引数の文字列
// [戻値]	0:失敗なし、1:失敗あり(画面の初期化の失敗を含む)、2:引数の誤り
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int main(int argc, char** argv)
{
	// 引数-----------------------------------------------------------------------------------------
	std::setvbuf(stdout, nullptr, _IONBF, 0);
	if (!ParseArgs(argc, argv))
	{
		std::printf("usage: hs_ui_monkey [--mode all|sweep|monkey|repro] [--seed N] [--steps N] [--seconds N] [--part i/n]"
			" [--stride N] [--only state,view,id[,policy]] [--trace]\n");
		return 2;
	}
	std::printf("mode=%s seed=%u part=%d/%d stride=%d\n", s_args.strMode.c_str(), s_args.nSeed, s_args.nPart, s_args.nParts,
		s_args.nStride);
	SetupCrashHandlers();
	// メモリーの上限-------------------------------------------------------------------------------
	// 大きな値の入力で端末のメモリを使い切らないように、このプロセスの上限を決める(超える確保は失敗になる)
	if (HANDLE hJob = ::CreateJobObjectW(nullptr, nullptr))
	{
		JOBOBJECT_EXTENDED_LIMIT_INFORMATION	limit	= {};
		limit.BasicLimitInformation.LimitFlags	= JOB_OBJECT_LIMIT_PROCESS_MEMORY;
		limit.ProcessMemoryLimit				= (HS_TEST_ASAN ? 8192ULL : 1536ULL) << 20;
		::SetInformationJobObject(hJob, JobObjectExtendedLimitInformation, &limit, sizeof(limit));
		::AssignProcessToJobObject(hJob, ::GetCurrentProcess());
	}
	// 画面の初期化---------------------------------------------------------------------------------
	int	nArgc	= 1;
	const CHsTestGuiLock	guiLock(true);
	::DuplicateHandle(::GetCurrentProcess(), ::GetCurrentThread(), ::GetCurrentProcess(), &s_hMainThread, 0, FALSE,
		DUPLICATE_SAME_ACCESS);
	if (!wxEntryStart(nArgc, argv))
	{
		return 1;
	}
	wxSetAssertHandler(OnAssert);
	delete wxLog::SetActiveTarget(new CFailLog);
	wxImage::AddHandler(new wxPNGHandler);
	wxTheApp->CallOnInit();
	if (!HsTestLoadPlugins())
	{
		std::printf("NG plugins\n");
		return 1;
	}
	wxTheApp->SetExitOnFrameDelete(false);
	// メニューのフック、窓口の差し替え、監視を始めて実行する---------------------------------------
	HHOOK	hHook	= ::SetWindowsHookExW(WH_MSGFILTER, OnMsgFilter, nullptr, ::GetCurrentThreadId());
	HsSetUi(&s_ui);
	std::thread	watch(Watch);
	RunTests();
	s_bDone = true;
	watch.join();
	// 後片付けと、結果の出力-----------------------------------------------------------------------
	HsSetUi(nullptr);
	::UnhookWindowsHookEx(hHook);
	wxTheApp->OnExit();
	wxEntryCleanup();
	for (const auto& [strKind, nCount] : s_mapFail)
	{
		std::printf("failure summary: %s x%d\n", strKind.c_str(), nCount);
	}
	std::printf("%d failed\n", s_nFailTotal);
	return s_nFailTotal == 0 ? 0 : 1;
}
