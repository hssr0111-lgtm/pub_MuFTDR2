//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
//	装置		:	MuFTDR2 時系列データ表示・解析（試験）
//	ファイル名	:	test_main.cpp
//	目的		:	試験の入口
//	作成		:	2026/12/22	渡辺　裕朗
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#include <cstring>

#include "HsTest.h"

void TestBase();		// test_base.cpp
void TestCore();		// test_core.cpp
void TestDecimate();	// test_decimate.cpp
void TestChart();		// test_chart.cpp
void TestImage();		// test_image.cpp
void TestProfile();		// test_profile.cpp
void TestReadLine();	// test_readline.cpp
void TestDateTime();	// test_datetime.cpp

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	TestBuildSettings
// [機能]	ビルド設定を確かめる
// [引数]	なし
// [戻値]	なし
// [備考]	ここが崩れると、後の文字列とファイル入出力の前提が成り立たない
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
static void TestBuildSettings()
{
	HS_CHECK(sizeof(void*) == 8);							// x64
	HS_CHECK(std::strcmp("あ", "\xE3\x81\x82") == 0);		// 文字列リテラルがUTF-8
}

//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
// [関数]	main
// [機能]	単体試験を順に実行する
// [引数]	なし
// [戻値]	0:成功、1:失敗
// [備考]	なし
//+++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
int main()
{
	TestBuildSettings();
	TestBase();
	TestCore();
	TestDecimate();
	TestChart();
	TestImage();
	TestProfile();
	TestReadLine();
	TestDateTime();
	std::printf("%d checks, %d failed\n", g_nHsTestCount, g_nHsTestFail);
	return g_nHsTestFail == 0 ? 0 : 1;
}
