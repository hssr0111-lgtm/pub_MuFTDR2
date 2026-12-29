#++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#	装置		:	MuFTDR2 時系列データ表示・解析（ビルド定義）
#	ファイル名	:	EmbedCfg.cmake
#	目的		:	既定の設定ファイルを byte 配列の .cpp にする(ビルド時に cmake -P で実行する)
#	備考		:	-DCFG_DIR=ファイルのフォルダー -DCFG_NAMES=名前をカンマで区切ったもの -DOUT_FILE=出力
#					-DFUNC_NAME=取り出す関数の名前 -DFUNC_HEADER=関数を宣言するヘッダー
#	作成		:	2026/12/23	渡辺　裕朗
#++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
string(REPLACE "," ";" CFG_NAMES "${CFG_NAMES}")

# 出力の先頭部分と、名前の表の初期化
set(text "// src/cmake/EmbedCfg.cmake が生成する。編集しない\n#include <cstring>\n\n#include \"${FUNC_HEADER}\"\n\nnamespace\n{\n")
set(table "")
set(index 0)
# ファイルごとに、内容を配列にして表へ加える
foreach(name IN LISTS CFG_NAMES)
	file(READ "${CFG_DIR}/${name}" hex HEX)
	string(LENGTH "${hex}" length)
	math(EXPR size "${length} / 2")
	# 64文字(32byte)ごとに改行する
	string(REGEX REPLACE "(................................................................)" "\\1\n" hex "${hex}")
	string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${hex}")
	string(APPEND text "constexpr unsigned char CFG_${index}[] = {\n${bytes}\n0 };\n")
	string(APPEND table "\t\t{ \"${name}\", CFG_${index}, ${size} },\n")
	math(EXPR index "${index} + 1")
endforeach()
# 名前で配列を引く関数を作り、ファイルに書く
string(APPEND text "}\n\nbool ${FUNC_NAME}(const char* pszName, const uint8_t*& pData, int64_t& nSize)\n{\n")
string(APPEND text "\tstatic constexpr struct { const char* pszName; const unsigned char* pData; int64_t nSize; } CFG[] =\n\t{\n${table}\t};\n")
string(APPEND text "\tfor (const auto& cfg : CFG)\n\t{\n\t\tif (std::strcmp(cfg.pszName, pszName) == 0)\n\t\t{\n")
string(APPEND text "\t\t\tpData = cfg.pData;\n\t\t\tnSize = cfg.nSize;\n\t\t\treturn true;\n\t\t}\n\t}\n\treturn false;\n}\n")
file(WRITE "${OUT_FILE}" "${text}")
