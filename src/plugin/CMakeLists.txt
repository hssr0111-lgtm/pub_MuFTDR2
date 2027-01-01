#++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#	装置		:	MuFTDR2 時系列データ表示・解析（ビルド定義）
#	ファイル名	:	src/plugin/CMakeLists.txt
#	目的		:	取込みのプラグインのビルド定義
#	作成		:	2026/12/28	渡辺　裕朗
#++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
# 取込みのプラグインを作る。name は形式の名前で、残りの引数はリンクするライブラリ(なければ hs_import_read)。
# ソース HsPlugin<name>.cpp、説明書 doc/<name>.txt、設定 cfg/<name>.cfg は、呼び出した側のフォルダーから取る。
# 共用の HsPluginCommon と HsPlugin.map は、このフォルダーのものを使う
function(hs_add_import_plugin name)
	set(target hs_plugin_${name})
	set(common ${CMAKE_CURRENT_FUNCTION_LIST_DIR})
	add_library(${target} MODULE HsPlugin${name}.cpp ${common}/HsPluginCommon.cpp ${common}/HsPluginCommon.h)
	target_include_directories(${target} PRIVATE ${common})
	set(libs ${ARGN})
	if(NOT libs)
		set(libs hs_import_read)
	endif()
	target_link_libraries(${target} PRIVATE ${libs})
	set_target_properties(${target} PROPERTIES
		PREFIX ""
		OUTPUT_NAME ${name}
		LIBRARY_OUTPUT_DIRECTORY ${HS_BIN_DIR}/plugins
		CXX_VISIBILITY_PRESET hidden
		VISIBILITY_INLINES_HIDDEN ON
	)
	# 説明書(旧版の写し)をプラグインと同じフォルダーに出す
	set(doc ${CMAKE_CURRENT_SOURCE_DIR}/doc/${name}.txt)
	set(doc_out ${HS_BIN_DIR}/plugins/${name}.txt)
	add_custom_command(
		OUTPUT ${doc_out}
		COMMAND ${CMAKE_COMMAND} -E copy ${doc} ${doc_out}
		DEPENDS ${doc}
		VERBATIM
	)
	target_sources(${target} PRIVATE ${doc_out})
	# 設定(cfg)のある形式は、プラグインと同じフォルダーに出す。利用者が書き換えたものは、元が新しくなるまで残す
	set(cfg ${CMAKE_CURRENT_SOURCE_DIR}/cfg/${name}.cfg)
	if(EXISTS ${cfg})
		set(cfg_out ${HS_BIN_DIR}/plugins/${name}.cfg)
		set(script ${PROJECT_SOURCE_DIR}/src/cmake/CopyCfg.cmake)
		add_custom_command(
			OUTPUT ${cfg_out}
			COMMAND ${CMAKE_COMMAND} -DFROM=${cfg} -DTO=${cfg_out} -P ${script}
			DEPENDS ${cfg} ${script}
			VERBATIM
		)
		target_sources(${target} PRIVATE ${cfg_out})
		# 試験用の写し。plugins の cfg は利用者が書き換えるので、試験はこちらを読む
		configure_file(${cfg} ${CMAKE_BINARY_DIR}/cfg/${name}.cfg COPYONLY)
	endif()
	# 試験が、作ったプラグインの一覧を使う
	set_property(GLOBAL APPEND PROPERTY HS_IMPORT_PLUGINS ${name})
	# 静的ライブラリの関数を公開しない(本体の同じ名前の関数と混ざらないように)。未解決の名前は残さない
	# テンプレートの実体など、ソースの指定では隠せない名前は HsPlugin.map で隠す
	if(NOT WIN32)
		set(map ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/HsPlugin.map)
		target_link_options(${target} PRIVATE -Wl,--exclude-libs,ALL -Wl,-z,defs -Wl,--version-script=${map})
		set_target_properties(${target} PROPERTIES LINK_DEPENDS ${map})
	endif()
endfunction()

# 公開する形式。非公開の形式は、plugin_priv があればそこで加える
hs_add_import_plugin(JMA)
hs_add_import_plugin(MF_TXT)
hs_add_import_plugin(MSEED)
# NETCDF だけは、NetCDF のライブラリもリンクする
hs_add_import_plugin(NETCDF hs_import_netcdf)
