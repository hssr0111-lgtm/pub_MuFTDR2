#++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#	装置		:	MuFTDR2 時系列データ表示・解析（ビルド定義）
#	ファイル名	:	src/lib/CMakeLists.txt
#	目的		:	旧版の共通ライブラリ(Lib と include)から移植したクラスのビルド定義
#	作成		:	2026/12/25	渡辺　裕朗
#++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
# 画面に依存しないクラス。OSに依存する処理の実装も含める
add_library(hs_lib STATIC
	base/HsArray.h
	base/HsConv.cpp
	base/HsConv.h
	base/HsCrc32.cpp
	base/HsCrc32.h
	base/HsFile.cpp
	base/HsFile.h
	base/HsNumText.cpp
	base/HsNumText.h
	base/HsParallel.cpp
	base/HsParallel.h
	base/HsString.cpp
	base/HsString.h
	base/HsStringArray.h
	base/HsTranslate.cpp
	base/HsTranslate.h
	HsFuncParser/HsFuncParser.cpp
	HsFuncParser/HsFuncParser.h
	HsFuncParser/HsFuncParserFunc.cpp
	HsFuncParser/HsFuncParserTables.h
	HsGraph/HsExtGraph.cpp
	HsGraph/HsExtGraph.h
	HsMath/HsMathVC6.cpp
	HsMath/HsMathVC6.h
	HsMeas/HsAnalResult.h
	HsMeas/HsBlosc2.cpp
	HsMeas/HsBlosc2.h
	HsMeas/HsDataEdit.cpp
	HsMeas/HsDataEdit.h
	HsMeas/HsGroupEdit.cpp
	HsMeas/HsGroupEdit.h
	HsMeas/HsTimeMerge.cpp
	HsMeas/HsTimeMerge.h
	HsMeas/HsDataGroup.cpp
	HsMeas/HsDataGroup.h
	HsMeas/HsDataMF.cpp
	HsMeas/HsDataMF.h
	HsMeas/HsDateTime.cpp
	HsMeas/HsDateTime.h
	HsMeas/HsEpicenter.cpp
	HsMeas/HsEpicenter.h
	HsMeas/HsExtInfo.cpp
	HsMeas/HsExtInfo.h
	HsMeas/HsFftBand.cpp
	HsMeas/HsFftBand.h
	HsMeas/HsFilter.cpp
	HsMeas/HsFilter.h
	HsMeas/HsFormulaAnal.cpp
	HsMeas/HsFormulaAnal.h
	HsMeas/HsFuncParserEx.cpp
	HsMeas/HsFuncParserEx.h
	HsMeas/HsIntegralData.cpp
	HsMeas/HsIntegralData.h
	HsMeas/HsLineChartCfg.cpp
	HsMeas/HsLineChartCfg.h
	HsMeas/HsNifsq8.cpp
	HsMeas/HsNifsq8.h
	HsMeas/HsReadLine.cpp
	HsMeas/HsReadLine.h
	HsMeas/HsSaveText.cpp
	HsMeas/HsSaveText.h
	HsMeas/HsSaveTmd.cpp
	HsMeas/HsSaveTmd.h
	HsMeas/HsScaleData.cpp
	HsMeas/HsScaleData.h
	HsMeas/HsTmdFormat.h
	HsMeas/HsTmdText.cpp
	HsMeas/HsTmdText.h
	HsMeas/HsValueText.cpp
	HsMeas/HsValueText.h
	HsMisc/HsProfile.cpp
	HsMisc/HsProfile.h
	HsMisc/HsProgress.h
	${PROJECT_SOURCE_DIR}/src/platform/HsPlatform.h
	${PROJECT_SOURCE_DIR}/src/platform/$<IF:$<BOOL:${WIN32}>,HsPlatformWin.cpp,HsPlatformLinux.cpp>
)
target_link_libraries(hs_lib PUBLIC hs_options)
# TMD の BLOSC2 の圧縮と、並列の処理
find_package(Threads REQUIRED)
if(WIN32)
	find_package(Blosc2 CONFIG REQUIRED)
	target_link_libraries(hs_lib PRIVATE Blosc2::blosc2 Threads::Threads)
else()
	# Ubuntu の Blosc2 の CMake の設定は lz4 の設定ファイルを要求するが、apt にはないので、pkg-config を使う(共有ライブラリ)
	find_package(PkgConfig REQUIRED)
	pkg_check_modules(Blosc2 REQUIRED IMPORTED_TARGET blosc2)
	target_link_libraries(hs_lib PRIVATE PkgConfig::Blosc2 Threads::Threads)
endif()
# #include は src からのパスで書く
target_include_directories(hs_lib PUBLIC ${PROJECT_SOURCE_DIR}/src)
# PocketFFT(取り込んだヘッダー1つ)
target_include_directories(hs_lib SYSTEM PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/pocketfft)

# 詳細グラフの既定の設定(.grp)をEXEに内蔵する
set(HS_GRP_NAMES default.grp default_ext2.grp)
list(TRANSFORM HS_GRP_NAMES PREPEND ${CMAKE_CURRENT_SOURCE_DIR}/HsGraph/grp/ OUTPUT_VARIABLE HS_GRP_FILES)
list(JOIN HS_GRP_NAMES "," HS_GRP_NAME_ARG)
set(HS_GRP_CPP ${CMAKE_CURRENT_BINARY_DIR}/generated/HsExtGraphData.cpp)
add_custom_command(
	OUTPUT ${HS_GRP_CPP}
	COMMAND ${CMAKE_COMMAND} -DCFG_DIR=${CMAKE_CURRENT_SOURCE_DIR}/HsGraph/grp -DCFG_NAMES=${HS_GRP_NAME_ARG}
		-DOUT_FILE=${HS_GRP_CPP} -DFUNC_NAME=HsExtGraphGetBuiltin -DFUNC_HEADER=lib/HsGraph/HsExtGraph.h
		-P ${PROJECT_SOURCE_DIR}/src/cmake/EmbedCfg.cmake
	DEPENDS ${HS_GRP_FILES} ${PROJECT_SOURCE_DIR}/src/cmake/EmbedCfg.cmake
	VERBATIM
)
target_sources(hs_lib PRIVATE ${HS_GRP_CPP})

# 画面の部品(wxWidgets)
find_package(wxWidgets CONFIG REQUIRED)
add_library(hs_libgui STATIC
	HsControl/TabBook.cpp
	HsControl/TabBook.h
	HsGrid/TableLook.cpp
	HsGrid/TableLook.h
	HsMisc/BalloonTip.cpp
	HsMisc/BalloonTip.h
)
target_link_libraries(hs_libgui PUBLIC hs_lib wx::core wx::base)
