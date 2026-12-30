#++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#	装置		:	MuFTDR2 時系列データ表示・解析（ビルド定義）
#	ファイル名	:	src/app/CMakeLists.txt
#	目的		:	描画と画面のライブラリと、アプリ本体のビルド定義
#	作成		:	2026/12/22	渡辺　裕朗
#++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
# GUI の部品(wxWidgets)
find_package(wxWidgets CONFIG REQUIRED)

# 取込みのプラグインの読込み。GUIに依存しない
add_library(hs_plugin_host STATIC
	ImportPlugins.cpp
	ImportPlugins.h
)
target_link_libraries(hs_plugin_host PUBLIC hs_import wx::base)
target_include_directories(hs_plugin_host PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

# グラフの描画。アプリと描画の試験で共用する
add_library(hs_graph STATIC
	GraphRenderer.cpp
	GraphRenderer.h
	ExtGraphRenderer.cpp
	ExtGraphRenderer.h
	WxText.h
	${PROJECT_SOURCE_DIR}/src/platform/HsPlatformGraph.h
	${PROJECT_SOURCE_DIR}/src/platform/$<IF:$<BOOL:${WIN32}>,HsPlatformGraphWin.cpp,HsPlatformGraphLinux.cpp>
)
target_link_libraries(hs_graph PUBLIC hs_core wx::core wx::base)
target_include_directories(hs_graph PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

# 画面。アプリと画面の試験で共用する
add_library(hs_gui STATIC
	AnalysisDlgs.cpp
	AnalysisDlgs.h
	FilterListDlg.cpp
	FilterListDlg.h
	AppSettings.cpp
	AppSettings.h
	AutoLineDlgs.cpp
	AutoLineDlgs.h
	BatchDlgs.cpp
	BatchDlgs.h
	CommandBar.cpp
	CommandBar.h
	CommandIds.h
	DataFileText.cpp
	DataFileText.h
	DataViews.cpp
	DataViews.h
	Dialogs.cpp
	Dialogs.h
	DlgGrid.cpp
	DlgGrid.h
	EditDlgs.cpp
	EditDlgs.h
	ExtGraphView.cpp
	ExtGraphView.h
	GraphView.cpp
	GraphView.h
	InfoPages.cpp
	InfoPages.h
	MargeDlg.cpp
	MargeDlg.h
	MargeGraph.cpp
	MargeGraph.h
	MainFrame.cpp
	MainFrame.h
	MainFrameAnalysis.cpp
	MainFrameBatch.cpp
	MainFrameCommand.cpp
	MainFrameEdit.cpp
	MainFrameFile.cpp
	MainFrameGraph.cpp
	MainFrameLine.cpp
	MainFrameMenu.cpp
	MainFrameSave.cpp
	Printing.cpp
	Printing.h
	PrintPreview.cpp
	PrintPreview.h
	PrintTable.cpp
	PrintTable.h
	Progress.cpp
	Progress.h
	SingleInstance.cpp
	SingleInstance.h
	StatusBar.cpp
	StatusBar.h
	AboutDlg.cpp
	AboutDlg.h
	${PROJECT_SOURCE_DIR}/src/platform/HsPlatformApp.h
	${PROJECT_SOURCE_DIR}/src/platform/$<IF:$<BOOL:${WIN32}>,HsPlatformAppWin.cpp,HsPlatformAppLinux.cpp>
	SelectTagDlg.cpp
	SelectTagDlg.h
	SetupExtGraphDlg.cpp
	SetupExtGraphDlg.h
	SetupGraphDlg.cpp
	SetupGraphDlg.h
	TableGrid.cpp
	TableGrid.h
	UiHost.cpp
	UiHost.h
)
target_link_libraries(hs_gui PUBLIC hs_graph hs_doc hs_import hs_libgui)

# Linux にはリソースがないので、画像を実行ファイルに内蔵する。単一起動の通信(wxIPC)はソケットを使う
if(NOT WIN32)
	find_package(PkgConfig REQUIRED)
	pkg_check_modules(GTK3 REQUIRED IMPORTED_TARGET GLOBAL gtk+-3.0)
	target_link_libraries(hs_gui PUBLIC wx::net PRIVATE PkgConfig::GTK3)
	set(HS_RES_NAMES MuFTDR.ico Toolbar.bmp mainfram.bmp)
	list(TRANSFORM HS_RES_NAMES PREPEND ${CMAKE_CURRENT_SOURCE_DIR}/res/ OUTPUT_VARIABLE HS_RES_FILES)
	list(JOIN HS_RES_NAMES "," HS_RES_NAME_ARG)
	set(HS_RES_CPP ${CMAKE_CURRENT_BINARY_DIR}/generated/HsResourceData.cpp)
	add_custom_command(
		OUTPUT ${HS_RES_CPP}
		COMMAND ${CMAKE_COMMAND} -DCFG_DIR=${CMAKE_CURRENT_SOURCE_DIR}/res -DCFG_NAMES=${HS_RES_NAME_ARG}
			-DOUT_FILE=${HS_RES_CPP} -DFUNC_NAME=HsPlatformGetResource -DFUNC_HEADER=platform/HsPlatformResource.h
			-P ${PROJECT_SOURCE_DIR}/src/cmake/EmbedCfg.cmake
		DEPENDS ${HS_RES_FILES} ${PROJECT_SOURCE_DIR}/src/cmake/EmbedCfg.cmake
		VERBATIM
	)
	target_sources(hs_gui PRIVATE ${HS_RES_CPP} ${PROJECT_SOURCE_DIR}/src/platform/HsPlatformResource.h)
endif()

# アプリ本体
add_executable(MuFTDR2 WIN32
	MainApp.cpp
)
target_link_libraries(MuFTDR2 PRIVATE hs_gui hs_plugin_host)
# 取込みに要るので、本体だけを作るときもプラグインを作る
get_property(HS_PLUGIN_NAMES GLOBAL PROPERTY HS_IMPORT_PLUGINS)
list(TRANSFORM HS_PLUGIN_NAMES PREPEND hs_plugin_ OUTPUT_VARIABLE HS_PLUGIN_TARGETS)
add_dependencies(MuFTDR2 ${HS_PLUGIN_TARGETS})

# マニフェストは wx.rc のもの（高DPI対応版）を使うため、リンカーには作らせない
if(WIN32)
	target_sources(MuFTDR2 PRIVATE MuFTDR2.rc)
	target_link_options(MuFTDR2 PRIVATE /MANIFEST:NO)
endif()

# EXEの場所はルートの CMakeLists.txt の HS_BIN_DIR
set_target_properties(MuFTDR2 PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${HS_BIN_DIR})
