#++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#	装置		:	MuFTDR2 時系列データ表示・解析（ビルド定義）
#	ファイル名	:	tests/CMakeLists.txt
#	目的		:	試験と計測のプログラムのビルドと、ctest への登録
#	作成		:	2026/12/22	渡辺　裕朗
#++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
# 開発用の照合の場所。plugin_priv があるときだけ指定する
include(${PROJECT_SOURCE_DIR}/src/plugin_priv/tests/TestData.cmake OPTIONAL)
# 試験が使う実データと照合用のTMDファイル。指定がなければ、ない場所にする(実データとの照合は省略される)
set(HS_SAMPLE_DIR "${CMAKE_SOURCE_DIR}/testdata" CACHE PATH "照合に使うTMDファイルのあるフォルダー")
# 旧版で作った正解データ(golden_～)のあるフォルダー。大きいので git には入れていない
set(HS_GOLDEN_ROOT "${CMAKE_SOURCE_DIR}" CACHE PATH "正解データのフォルダーのある場所")

# Linux では、画面を使う試験を1本ずつ別の仮想の画面で動かすので、同時に動かせる
if(NOT WIN32)
	find_program(HS_XVFB_RUN xvfb-run REQUIRED)
	# Wayland があると GTK はそちらを使うので、X11 に固定する
	set(HS_DISPLAY ${CMAKE_COMMAND} -E env --unset=WAYLAND_DISPLAY GDK_BACKEND=x11
		${HS_XVFB_RUN} -a -s "-screen 0 1600x1200x24")
endif()

# コンソールの試験。wxには依存させない
add_executable(hs_tests test_main.cpp test_base.cpp test_core.cpp test_decimate.cpp test_chart.cpp test_image.cpp test_profile.cpp
	test_readline.cpp test_datetime.cpp HsTest.h)
target_link_libraries(hs_tests PRIVATE hs_import_read)
target_compile_definitions(hs_tests PRIVATE HS_DATA_DIR="${HS_SAMPLE_DIR}/DATA")
add_test(NAME hs_tests COMMAND hs_tests)

# 言語ファイルの読み込みと、訳の漏れ。ソースと lang を読む
add_executable(hs_translate_test test_translate.cpp HsTest.h)
target_link_libraries(hs_translate_test PRIVATE hs_lib)
target_compile_definitions(hs_translate_test PRIVATE HS_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
add_test(NAME hs_translate COMMAND hs_translate_test)

# 試験がファイルを作るための NetCDF。hs_import_netcdf は PRIVATE でリンクしているので、ここでも指定する
if(WIN32)
	find_package(hdf5 CONFIG REQUIRED)
	find_package(netCDF CONFIG REQUIRED)
	set(HS_NETCDF_LIB netCDF::netcdf)
else()
	find_package(PkgConfig REQUIRED)
	pkg_check_modules(NetCDF REQUIRED IMPORTED_TARGET netcdf)
	set(HS_NETCDF_LIB PkgConfig::NetCDF)
endif()

# 取込みのプラグインの一覧。試験は、本体と同じフォルダーのプラグインを読む
get_property(HS_PLUGIN_NAMES GLOBAL PROPERTY HS_IMPORT_PLUGINS)
list(LENGTH HS_PLUGIN_NAMES HS_PLUGIN_COUNT)
list(TRANSFORM HS_PLUGIN_NAMES PREPEND hs_plugin_ OUTPUT_VARIABLE HS_PLUGIN_TARGETS)

# 取込みのプラグインの読込みと照合。画面は使わない。入口のないライブラリは、読込みの失敗の確認に使う
add_library(hs_plugin_noentry MODULE test_plugin_noentry.cpp)
target_link_libraries(hs_plugin_noentry PRIVATE hs_options)
target_include_directories(hs_plugin_noentry PRIVATE ${PROJECT_SOURCE_DIR}/src)
set_target_properties(hs_plugin_noentry PROPERTIES PREFIX "")
add_executable(hs_plugin_test test_plugin.cpp HsTest.h HsTestMseed.h HsTestNetcdf.h HsTestReaders.h)
target_link_libraries(hs_plugin_test PRIVATE hs_plugin_host hs_import_netcdf ${HS_NETCDF_LIB})
add_dependencies(hs_plugin_test ${HS_PLUGIN_TARGETS} hs_plugin_noentry)
target_compile_definitions(hs_plugin_test PRIVATE
	HS_SAMPLE_DIR="${HS_SAMPLE_DIR}"
	HS_PLUGIN_COUNT=${HS_PLUGIN_COUNT}
	HS_PLUGIN_DIR="$<TARGET_FILE_DIR:hs_plugin_MF_TXT>"
	HS_CFG_DIR="${CMAKE_BINARY_DIR}/cfg"
	HS_NOENTRY_FILE="$<TARGET_FILE:hs_plugin_noentry>"
)
add_test(NAME hs_plugin_test COMMAND hs_plugin_test)

# 区切りテキスト(MF_TXT)の取込み。試験の中で作ったファイルと、docs/sample の見本を読む
add_executable(hs_mf_txt_test test_mf_txt.cpp HsTest.h)
target_link_libraries(hs_mf_txt_test PRIVATE hs_import_read)
target_compile_definitions(hs_mf_txt_test PRIVATE
	HS_CFG_DIR="${CMAKE_BINARY_DIR}/cfg"
	HS_DOC_SAMPLE_DIR="${PROJECT_SOURCE_DIR}/docs/sample"
)
add_test(NAME hs_mf_txt_test COMMAND hs_mf_txt_test)

# 読込設定の作成(推定、区分の作成、cfg への差し込み)。作った設定を MF_TXT で読んで確かめる
add_executable(hs_text_cfg_test test_text_cfg.cpp HsTest.h)
target_link_libraries(hs_text_cfg_test PRIVATE hs_import_read)
target_compile_definitions(hs_text_cfg_test PRIVATE
	HS_CFG_DIR="${CMAKE_BINARY_DIR}/cfg"
	HS_DOC_SAMPLE_DIR="${PROJECT_SOURCE_DIR}/docs/sample"
	HS_REPO_DIR="${PROJECT_SOURCE_DIR}"
)
add_test(NAME hs_text_cfg_test COMMAND hs_text_cfg_test)

# チャンネルの拡張情報。プラグインの境界の形にする処理も確かめる
add_executable(hs_extinfo_test test_extinfo.cpp ${PROJECT_SOURCE_DIR}/src/plugin/HsPluginCommon.cpp HsTest.h HsTestTmd.h)
target_link_libraries(hs_extinfo_test PRIVATE hs_import_read)
add_test(NAME hs_extinfo COMMAND hs_extinfo_test)
set_tests_properties(hs_extinfo PROPERTIES TIMEOUT 300)

# 気象庁の強震観測データの取込みと、その地震波形の計算。正解は、別に Python で計算した値
add_executable(hs_jma_test test_jma.cpp HsTest.h)
target_link_libraries(hs_jma_test PRIVATE hs_import_read)
target_compile_definitions(hs_jma_test PRIVATE HS_CFG_DIR="${CMAKE_BINARY_DIR}/cfg")
add_test(NAME hs_jma COMMAND hs_jma_test)
set_tests_properties(hs_jma PROPERTIES TIMEOUT 300)

# miniSEED の取込み。試験の中で作ったファイルを読むので、サンプルは要らない
add_executable(hs_mseed_test test_mseed.cpp HsTest.h HsTestMseed.h)
target_link_libraries(hs_mseed_test PRIVATE hs_import_read)
add_test(NAME hs_mseed_test COMMAND hs_mseed_test)
set_tests_properties(hs_mseed_test PROPERTIES TIMEOUT 300)

# miniSEED の表による換算、基線の補正、読込時の計算
add_executable(hs_mseed_calc_test test_mseed_calc.cpp HsTest.h HsTestMseed.h)
target_link_libraries(hs_mseed_calc_test PRIVATE hs_import_read)
add_test(NAME hs_mseed_calc COMMAND hs_mseed_calc_test)
set_tests_properties(hs_mseed_calc PROPERTIES TIMEOUT 300)

# 地震波の計算の部品。正解は、試験の中の式と、別に Python で計算した値
add_executable(hs_seismic_test test_seismic.cpp HsTest.h)
target_link_libraries(hs_seismic_test PRIVATE hs_import_read)
add_test(NAME hs_seismic COMMAND hs_seismic_test)
set_tests_properties(hs_seismic PROPERTIES TIMEOUT 300)

# 地震波形の図の計算。正解は、解析解と、別に Python で計算した値
add_executable(hs_seismic_wave_test test_seismic_wave.cpp HsTest.h HsTestMseed.h)
target_link_libraries(hs_seismic_wave_test PRIVATE hs_import_read)
add_test(NAME hs_seismic_wave COMMAND hs_seismic_wave_test)
set_tests_properties(hs_seismic_wave PROPERTIES TIMEOUT 600)

# 観測点、チャンネル、イベントの表の読込み。試験の中で作った表を読む
add_executable(hs_station_table_test test_station_table.cpp HsTest.h)
target_link_libraries(hs_station_table_test PRIVATE hs_import_read)
add_test(NAME hs_station_table COMMAND hs_station_table_test)

# NetCDF の取込み。試験の中で作ったファイルを読むので、サンプルは要らない。作るために NetCDF をリンクする
add_executable(hs_netcdf_test test_netcdf.cpp HsTest.h HsTestNetcdf.h)
target_link_libraries(hs_netcdf_test PRIVATE hs_import_netcdf ${HS_NETCDF_LIB})
add_test(NAME hs_netcdf_test COMMAND hs_netcdf_test)
set_tests_properties(hs_netcdf_test PROPERTIES TIMEOUT 300)

# 非公開の形式の試験と、開発用の照合。plugin_priv があるときだけ加える
include(${PROJECT_SOURCE_DIR}/src/plugin_priv/tests/CMakeLists.txt OPTIONAL)

# 計算式を旧コードの結果と照合する。正解データがない環境では照合を省略する
add_executable(hs_formula_test test_formula.cpp HsTest.h HsTestTmd.h)
target_link_libraries(hs_formula_test PRIVATE hs_core)
target_compile_definitions(hs_formula_test PRIVATE
	HS_SAMPLE_DIR="${HS_SAMPLE_DIR}"
	HS_GOLDEN_DIR="${HS_GOLDEN_ROOT}/golden_calc"
)
add_test(NAME hs_formula_test COMMAND hs_formula_test)
set_tests_properties(hs_formula_test PROPERTIES SKIP_RETURN_CODE 77)

# 統計、積算、フィルター、2次元頻度を旧コードの結果と照合する。正解データがない環境では照合を省略する
add_executable(hs_analysis_test test_analysis.cpp HsTest.h HsTestTmd.h)
target_link_libraries(hs_analysis_test PRIVATE hs_core)
target_compile_definitions(hs_analysis_test PRIVATE
	HS_SAMPLE_DIR="${HS_SAMPLE_DIR}"
	HS_GOLDEN_DIR="${HS_GOLDEN_ROOT}/golden_calc"
)
add_test(NAME hs_analysis_test COMMAND hs_analysis_test)
set_tests_properties(hs_analysis_test PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 300)

# 間引きの計測。時間がかかり、実ファイルも要るので ctest には登録しない
add_executable(hs_bench bench_decimate.cpp)
target_link_libraries(hs_bench PRIVATE hs_core)

# TMD の保存と読込みの計測。同じ理由で ctest には登録しない
add_executable(hs_bench_tmd bench_tmd.cpp)
target_link_libraries(hs_bench_tmd PRIVATE hs_core)

# 演算の計測。ctest には入れない
add_executable(hs_bench_calc bench_calc.cpp)
target_link_libraries(hs_bench_calc PRIVATE hs_core)

# 保存と抽出。旧コードの正解データがない環境では照合を省略する
add_executable(hs_save_test test_save.cpp HsTest.h HsTestGolden.h HsTestTmd.h)
target_link_libraries(hs_save_test PRIVATE hs_core)
target_compile_definitions(hs_save_test PRIVATE
	HS_SAMPLE_DIR="${HS_SAMPLE_DIR}"
	HS_GOLDEN_DIR="${HS_GOLDEN_ROOT}/golden_save"
)
add_test(NAME hs_save_test COMMAND hs_save_test)
set_tests_properties(hs_save_test PROPERTIES TIMEOUT 300)

# 1つのファイルに複数の周波数を持つデータ
add_executable(hs_groups_test test_groups.cpp HsTest.h HsTestDecimate.h HsTestTmd.h)
target_link_libraries(hs_groups_test PRIVATE hs_core)
# 長いので、4つに分けて同時に動かす
foreach(HS_PART RANGE 0 3)
	add_test(NAME hs_groups_test${HS_PART} COMMAND hs_groups_test ${HS_PART})
	set_tests_properties(hs_groups_test${HS_PART} PROPERTIES TIMEOUT 300)
endforeach()

# 欠測の塊を省いた疎な表。密にしたデータと同じ結果になること
add_executable(hs_sparse_test test_sparse.cpp HsTest.h HsTestDecimate.h HsTestTmd.h)
target_link_libraries(hs_sparse_test PRIVATE hs_import_read)
# Debug 版では全部で4分以上かかるので、データの種類ごとに分けて行う
foreach(part RANGE 3)
	add_test(NAME hs_sparse_test${part} COMMAND hs_sparse_test ${part})
	set_tests_properties(hs_sparse_test${part} PROPERTIES TIMEOUT 600)
endforeach()

# 結合、編集、読み取り線の自動追加。旧コードの正解データがない環境では照合を省略する
add_executable(hs_edit_test test_edit.cpp HsTest.h HsTestGolden.h HsTestTmd.h)
target_link_libraries(hs_edit_test PRIVATE hs_core)
target_compile_definitions(hs_edit_test PRIVATE
	HS_SAMPLE_DIR="${HS_SAMPLE_DIR}"
	HS_GOLDEN_DIR="${HS_GOLDEN_ROOT}/golden_save"
)
add_test(NAME hs_edit_test COMMAND hs_edit_test)
set_tests_properties(hs_edit_test PROPERTIES TIMEOUT 300)

add_executable(hs_timemerge_test test_timemerge.cpp HsTest.h)
target_link_libraries(hs_timemerge_test PRIVATE hs_core)
add_test(NAME hs_timemerge_test COMMAND hs_timemerge_test)
set_tests_properties(hs_timemerge_test PROPERTIES TIMEOUT 300)

# 文書クラスの試験。wx には依存させない
add_executable(hs_doc_test test_doc.cpp HsTest.h HsTestTmd.h)
target_link_libraries(hs_doc_test PRIVATE hs_doc)
add_test(NAME hs_doc_test COMMAND hs_doc_test)

# イベント一覧。震度の丸めは取込みの計算と比べる
add_executable(hs_event_test test_event.cpp HsTest.h HsTestTmd.h)
target_link_libraries(hs_event_test PRIVATE hs_doc hs_import_read)
add_test(NAME hs_event_test COMMAND hs_event_test)
set_tests_properties(hs_event_test PROPERTIES TIMEOUT 300)

# スペクトル(core/HsSpectrum)。直接の DFT と照合する
add_executable(hs_spectrum_test test_spectrum.cpp HsTest.h HsTestTmd.h)
target_link_libraries(hs_spectrum_test PRIVATE hs_core)
add_test(NAME hs_spectrum_test COMMAND hs_spectrum_test)
set_tests_properties(hs_spectrum_test PROPERTIES TIMEOUT 300)

# 震源からの距離の順の配置。計算と、文書の読込での自動の配置
add_executable(hs_layout_test test_layout.cpp HsTest.h HsTestStation.h HsTestTmd.h)
target_link_libraries(hs_layout_test PRIVATE hs_doc)
add_test(NAME hs_layout COMMAND hs_layout_test)

# 地震用の横分割の配置。計算、文書、P波・S波の線の描画
add_executable(hs_seismic_layout_test test_seismic_layout.cpp HsTest.h HsTestTmd.h)
target_link_libraries(hs_seismic_layout_test PRIVATE hs_graph hs_doc)
add_test(NAME hs_seismic_layout COMMAND ${HS_DISPLAY} $<TARGET_FILE:hs_seismic_layout_test>)

# グラフの描画の試験。画像の出力にも使う
add_executable(hs_render test_render.cpp HsTest.h)
target_link_libraries(hs_render PRIVATE hs_graph)
add_test(NAME hs_render COMMAND ${HS_DISPLAY} $<TARGET_FILE:hs_render>)

# 地震波形の図。描画の命令を記録して調べる
add_executable(hs_seismic_figure_test test_seismic_figure.cpp HsTest.h)
target_link_libraries(hs_seismic_figure_test PRIVATE hs_graph)
add_test(NAME hs_seismic_figure COMMAND ${HS_DISPLAY} $<TARGET_FILE:hs_seismic_figure_test>)

# 表示の言語の選び方
add_executable(hs_language_test test_language.cpp HsTest.h)
target_link_libraries(hs_language_test PRIVATE hs_gui)
add_test(NAME hs_language COMMAND ${HS_DISPLAY} $<TARGET_FILE:hs_language_test>)

# 画面の試験の実行ファイル。アプリと同じリソースを使う。引数は名前とソース(とヘッダー)
if(WIN32)
	# ツールバーの画像を差し替えたときに、リソースを作り直す
	set_source_files_properties(${CMAKE_SOURCE_DIR}/src/app/MuFTDR2.rc PROPERTIES
		OBJECT_DEPENDS ${CMAKE_SOURCE_DIR}/src/app/res/Toolbar.bmp)
endif()

function(hs_add_gui_executable name)
	add_executable(${name} ${ARGN})
	target_link_libraries(${name} PRIVATE hs_gui hs_plugin_host)
	add_dependencies(${name} ${HS_PLUGIN_TARGETS})
	target_compile_definitions(${name} PRIVATE HS_PLUGIN_COUNT=${HS_PLUGIN_COUNT}
		HS_PLUGIN_DIR="$<TARGET_FILE_DIR:hs_plugin_MF_TXT>")
	if(WIN32)
		target_sources(${name} PRIVATE ${CMAKE_SOURCE_DIR}/src/app/MuFTDR2.rc)
		target_link_options(${name} PRIVATE /MANIFEST:NO)
	else()
		target_sources(${name} PRIVATE HsTestLinux.cpp HsTestLinux.h)
		target_link_libraries(${name} PRIVATE PkgConfig::GTK3 X11)
	endif()
endfunction()

# 画面の試験を作って ctest に登録する。画面の試験は同時に動かさない(HsTestGui.h)。待ち時間も TIMEOUT に含まれる
function(hs_add_gui_test name)
	hs_add_gui_executable(${name} ${ARGN})
	add_test(NAME ${name} COMMAND ${HS_DISPLAY} $<TARGET_FILE:${name}>)
	set_tests_properties(${name} PROPERTIES TIMEOUT 600)
	if(WIN32)
		set_tests_properties(${name} PROPERTIES RESOURCE_LOCK gui)
	endif()
endfunction()

# 画面の試験
hs_add_gui_test(hs_ui test_ui.cpp HsTest.h HsTestUi.h)

# 時刻を合わせた一括追加、プラグインの順、一括変換の試験
hs_add_gui_test(hs_ui_merge test_ui_merge.cpp HsTest.h HsTestUi.h)

# 解析の画面の試験。M1015 の一連の操作は、データと正解データがない環境では省略する
hs_add_gui_test(hs_ui_analysis test_ui_analysis.cpp HsTest.h HsTestTmd.h HsTestUi.h)
target_compile_definitions(hs_ui_analysis PRIVATE
	HS_SAMPLE_DIR="${HS_SAMPLE_DIR}"
	HS_GOLDEN_DIR="${HS_GOLDEN_ROOT}/golden_calc"
)

# 保存、情報ページの編集、変更の確認の画面の試験。旧版の結果がない環境では照合を省略する
hs_add_gui_test(hs_ui_save test_ui_save.cpp HsTest.h HsTestTmd.h HsTestUi.h)
target_compile_definitions(hs_ui_save PRIVATE HS_GOLDEN_DIR="${HS_GOLDEN_ROOT}/golden_save")

# 一括処理、ファイルの追加、編集、自動追加の画面の試験。旧版の結果がない環境では照合を省略する
hs_add_gui_test(hs_ui_edit test_ui_edit.cpp HsTest.h HsTestTmd.h HsTestUi.h)
target_compile_definitions(hs_ui_edit PRIVATE HS_GOLDEN_DIR="${HS_GOLDEN_ROOT}/golden_save"
	HS_SAMPLE_DIR="${HS_SAMPLE_DIR}")

# ファイルのマージの画面の試験。旧版の結果と同梱のデータがない環境では照合を省略する
hs_add_gui_test(hs_ui_marge test_ui_marge.cpp HsTest.h HsTestTmd.h HsTestUi.h)
target_compile_definitions(hs_ui_marge PRIVATE HS_GOLDEN_DIR="${HS_GOLDEN_ROOT}/golden_save"
	HS_SAMPLE_DIR="${HS_SAMPLE_DIR}")

# グラフ2面表示の画面の試験
hs_add_gui_test(hs_ui_dual test_ui_dual.cpp HsTest.h HsTestGui.h HsTestTmd.h HsTestUi.h)

# 詳細グラフの設定、描画、図としてのコピー。旧版の描画との照合は、正解データがない環境では省略する
set(HS_GOLDEN_GRAPH_DIR "${HS_GOLDEN_ROOT}/golden_graph" CACHE PATH "詳細グラフの正解データのフォルダー")
add_executable(hs_extgraph_test test_extgraph.cpp HsTest.h HsTestTmd.h)
target_link_libraries(hs_extgraph_test PRIVATE hs_graph)
target_compile_definitions(hs_extgraph_test PRIVATE HS_SAMPLE_DIR="${HS_SAMPLE_DIR}"
	HS_GOLDEN_GRAPH_DIR="${HS_GOLDEN_GRAPH_DIR}")
add_test(NAME hs_extgraph_test COMMAND ${HS_DISPLAY} $<TARGET_FILE:hs_extgraph_test>)
add_test(NAME hs_extgraph_golden COMMAND ${HS_DISPLAY} $<TARGET_FILE:hs_extgraph_test> golden)
set_tests_properties(hs_extgraph_golden PROPERTIES SKIP_RETURN_CODE 77)
set_tests_properties(hs_extgraph_test hs_extgraph_golden PROPERTIES TIMEOUT 300)

# 印刷、プレビュー、図としてのコピー。プリンターへの印刷とクリップボードの書換えはしない
hs_add_gui_test(hs_print_test test_print.cpp HsTest.h HsTestGui.h HsTestTmd.h HsTestUi.h)
target_compile_definitions(hs_print_test PRIVATE HS_SAMPLE_DIR="${HS_SAMPLE_DIR}")

# 詳細グラフの表示と設定の画面の試験
hs_add_gui_test(hs_ui_extgraph test_ui_extgraph.cpp HsTest.h HsTestTmd.h HsTestUi.h)
target_compile_definitions(hs_ui_extgraph PRIVATE HS_SAMPLE_DIR="${HS_SAMPLE_DIR}")

# 詳細グラフ、印刷、図のコピーを組み込んだメインウィンドウの試験
hs_add_gui_test(hs_ui_m8 test_ui_m8.cpp HsTest.h HsTestGui.h HsTestTmd.h HsTestUi.h)

# 設定画面の表のコピーと貼り付けの試験
hs_add_gui_test(hs_ui_paste test_ui_paste.cpp HsTest.h HsTestTmd.h HsTestUi.h)

# 読込設定の作成の画面と、読めなかったときの流れの試験
hs_add_gui_test(hs_ui_textcfg test_ui_textcfg.cpp HsTest.h HsTestUi.h)
target_compile_definitions(hs_ui_textcfg PRIVATE HS_DOC_SAMPLE_DIR="${PROJECT_SOURCE_DIR}/docs/sample")

# 地震波形の画面の試験
hs_add_gui_test(hs_ui_seismic test_ui_seismic.cpp HsTest.h HsTestStation.h HsTestTmd.h HsTestUi.h)

# 地震用の横分割と、グラフ表示設定の「地震」タブの試験
hs_add_gui_test(hs_ui_columns test_ui_columns.cpp HsTest.h HsTestTmd.h HsTestUi.h)

# ここから後は Win32 API で入力を送るので、Windows だけで動く
if(NOT WIN32)
	return()
endif()

# ツールバーのクリックとショートカットキーを、利用者と同じ入力で確かめる試験
hs_add_gui_test(hs_ui_input test_ui_input.cpp HsTest.h HsTestGui.h HsTestTmd.h HsTestUi.h)

# 画面操作の網羅試験(全コマンドと設定画面の総当たり、ランダムな操作)。長く回すときは引数を変える
hs_add_gui_executable(hs_ui_monkey test_ui_monkey.cpp HsTest.h HsTestGui.h HsTestTmd.h)
target_link_libraries(hs_ui_monkey PRIVATE dbghelp)
target_compile_definitions(hs_ui_monkey PRIVATE HS_SAMPLE_DIR="${HS_SAMPLE_DIR}")
add_test(NAME hs_ui_monkey COMMAND hs_ui_monkey --mode monkey --seed 1 --seconds 30)
# sweep は全部で30分ほどかかるので、ctest では 1/20 だけを2つに分けて行う
add_test(NAME hs_ui_sweep1 COMMAND hs_ui_monkey --mode sweep --part 0/2 --stride 20)
add_test(NAME hs_ui_sweep2 COMMAND hs_ui_monkey --mode sweep --part 1/2 --stride 20)
set_tests_properties(hs_ui_monkey hs_ui_sweep1 hs_ui_sweep2 PROPERTIES RESOURCE_LOCK gui TIMEOUT 1200)	# ほかの画面の試験を待つ時間も入る
