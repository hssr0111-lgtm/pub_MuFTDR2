#++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#	装置		:	MuFTDR2 時系列データ表示・解析（ビルド定義）
#	ファイル名	:	CopyCfg.cmake
#	目的		:	取込みの設定(cfg)を、プラグインのフォルダーに写す
#	備考		:	写し先の方が新しければ、利用者の変更とみなして残す。元の方が新しければ、
#					内容の違う古いものを .bak に残してから写す。FROM:元、TO:写し先
#	作成		:	2026/12/28	渡辺　裕朗
#++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
if(EXISTS ${TO})
	if(NOT ${FROM} IS_NEWER_THAN ${TO})
		return()
	endif()
	file(SHA256 ${FROM} hash_from)
	file(SHA256 ${TO} hash_to)
	if(NOT hash_from STREQUAL hash_to)
		file(RENAME ${TO} ${TO}.bak)
	endif()
endif()
# 写し先の時刻は今にする(元の時刻のままだと、次のビルドでも写すことになる)
execute_process(COMMAND ${CMAKE_COMMAND} -E copy ${FROM} ${TO} COMMAND_ERROR_IS_FATAL ANY)
file(TOUCH ${TO})
