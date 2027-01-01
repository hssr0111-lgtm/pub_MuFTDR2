#++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#	装置		:	MuFTDR2 時系列データ表示・解析（ビルド定義）
#	ファイル名	:	CMakeLists.txt
#	目的		:	全体のビルド定義。共通の設定をして、ソース(src)と試験(tests)を加える
#	作成		:	2026/12/22	渡辺　裕朗
#++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
cmake_minimum_required(VERSION 3.25)

# VC6のパスが混ざると、リンクに失敗したり古いヘッダーを拾ったりする
if("$ENV{INCLUDE};$ENV{LIB}" MATCHES "VC98")
	message(FATAL_ERROR "環境変数 INCLUDE/LIB に VC98 のパスが含まれています。make か build.bat を使うか、2つの変数を外してから実行してください。")
endif()

# CRTも静的リンクにする（EXE単体で配布するため）。project() より前に必要
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# プロジェクトの定義
project(MuFTDR2 VERSION 0.4.4 LANGUAGES CXX)
if(WIN32)
	enable_language(RC)
endif()

# C++20。コンパイラ独自の拡張は使わない
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# Linux のプラグイン(.so)に静的ライブラリをリンクするため
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# 実行ファイルとプラグインの出力先。Debug は Release を上書きしないように debug の下にする
if(WIN32)
	set(HS_BIN_DIR ${PROJECT_SOURCE_DIR}/bin_win)
else()
	set(HS_BIN_DIR ${PROJECT_SOURCE_DIR}/bin_linux)
endif()
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
	string(APPEND HS_BIN_DIR /debug)
endif()

# 自前コード共通の設定。外部ライブラリのヘッダーは SYSTEM 扱いなので警告の対象外
add_library(hs_options INTERFACE)
if(WIN32)
	target_compile_options(hs_options INTERFACE
		$<$<COMPILE_LANGUAGE:CXX>:/utf-8>
		$<$<COMPILE_LANGUAGE:CXX>:/W4>
		$<$<COMPILE_LANGUAGE:CXX>:/WX>
	)
	target_compile_definitions(hs_options INTERFACE NOMINMAX _CRT_SECURE_NO_WARNINGS)
else()
	target_compile_options(hs_options INTERFACE -Wall -Wextra -Werror)
endif()

# ソース。構成の説明は src/README.md
add_subdirectory(src)

# 試験
enable_testing()
add_subdirectory(tests)
