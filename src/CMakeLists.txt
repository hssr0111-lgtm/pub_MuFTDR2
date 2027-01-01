#++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#	装置		:	MuFTDR2 時系列データ表示・解析（ビルド定義）
#	ファイル名	:	src/CMakeLists.txt
#	目的		:	データ処理、取込み、文書のライブラリのビルド定義。共通ライブラリ(lib)、プラグイン(plugin)、
#					画面(app)を加える
#	作成		:	2026/12/25	渡辺　裕朗
#++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
# 旧版の共通ライブラリから移植したクラス
add_subdirectory(lib)

# アプリのデータ処理。GUIに依存しない
add_library(hs_core STATIC
	core/HsAnalTable.cpp
	core/HsAnalTable.h
	core/HsAutoLine.cpp
	core/HsAutoLine.h
	core/HsBatch.cpp
	core/HsBatch.h
	core/HsChartScale.cpp
	core/HsChartScale.h
	core/HsEventList.cpp
	core/HsEventList.h
	core/HsFilterList.cpp
	core/HsFilterList.h
	core/HsFilterSetting.cpp
	core/HsFilterSetting.h
	core/HsDecimate.cpp
	core/HsDecimate.h
	core/HsDecimateMulti.cpp
	core/HsDecimateMulti.h
	core/HsDispLimit.cpp
	core/HsDispLimit.h
	core/HsDistanceLayout.cpp
	core/HsDistanceLayout.h
	core/HsHist2D.cpp
	core/HsHist2D.h
	core/HsIntegAnal.cpp
	core/HsIntegAnal.h
	core/HsSaveRange.cpp
	core/HsSaveRange.h
	core/HsSeismicLayout.cpp
	core/HsSeismicLayout.h
	core/HsSeismicCalc.cpp
	core/HsSeismicCalc.h
	core/HsSeismicFigure.cpp
	core/HsSeismicFigure.h
	core/HsPArrival.cpp
	core/HsPArrival.h
	core/HsSeismicWave.cpp
	core/HsSeismicWave.h
	core/HsTravelTime.cpp
	core/HsTravelTime.h
	core/HsSpectrum.cpp
	core/HsSpectrum.h
	core/HsStatAnal.cpp
	core/HsStatAnal.h
	core/HsTableText.cpp
	core/HsTableText.h
)
target_link_libraries(hs_core PUBLIC hs_lib)
# スペクトルが PocketFFT を使う
target_include_directories(hs_core SYSTEM PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/lib/pocketfft)

# 計測データの取込みの入口。TMD以外の形式はプラグインで読む。GUIに依存しない
add_library(hs_import STATIC
	import/HsImport.cpp
	import/HsImport.h
	import/HsImportPlugin.h
)
target_link_libraries(hs_import PUBLIC hs_core)

# TMD以外の公開する形式の読込みと、各形式が共用するもの。プラグインと試験だけが使い、本体にはリンクしない
add_library(hs_import_read STATIC
	import/HsImportCommon.cpp
	import/HsImportCommon.h
	import/HsImportCfg.cpp
	import/HsImportCfg.h
	import/HsImportOld.cpp
	import/HsImportOld.h
	import/HsReadJMA.cpp
	import/HsReadMF_TXT.cpp
	import/HsReadMSEED.cpp
	import/HsMseedCalc.cpp
	import/HsMseedCalc.h
	import/HsMseedClip.cpp
	import/HsMseedClip.h
	import/HsMseedInternal.h
	import/HsMseedMeta.cpp
	import/HsMseedMeta.h
	import/HsStationTable.cpp
	import/HsStationTable.h
	import/HsTextCfg.cpp
	import/HsTextCfg.h
	import/HsTmdImage.cpp
	import/HsTmdImage.h
)
target_link_libraries(hs_import_read PUBLIC hs_core)
# 地震波の計算が PocketFFT (取り込んだヘッダー1つ)を使う
target_include_directories(hs_import_read SYSTEM PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/lib/pocketfft)

# NetCDF の取込み。ライブラリを、このプラグインと、直接呼ぶ試験だけに結び付けるので分ける
add_library(hs_import_netcdf STATIC
	import/HsReadNETCDF.cpp
)
target_link_libraries(hs_import_netcdf PUBLIC hs_import_read)
if(WIN32)
	find_package(hdf5 CONFIG REQUIRED)
	find_package(netCDF CONFIG REQUIRED)
	target_link_libraries(hs_import_netcdf PRIVATE netCDF::netcdf)
else()
	find_package(PkgConfig REQUIRED)
	pkg_check_modules(NetCDF REQUIRED IMPORTED_TARGET netcdf)
	target_link_libraries(hs_import_netcdf PRIVATE PkgConfig::NetCDF)
endif()

# 取込みのプラグイン。非公開の形式は、plugin_priv があるときだけ加える(plugin の関数を使うので後に置く)
add_subdirectory(plugin)
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/plugin_priv/CMakeLists.txt)
	add_subdirectory(plugin_priv)
endif()

# 文書(表示中のデータ、設定、解析の条件と結果)。GUIに依存しない
add_library(hs_doc STATIC
	doc/AnalysisState.h
	doc/MuFTDRDoc.cpp
	doc/MuFTDRDoc.h
)
target_link_libraries(hs_doc PUBLIC hs_import)

# 画面とアプリ本体
add_subdirectory(app)
