#++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
#	装置		:	MuFTDR2 時系列データ表示・解析（ビルド定義）
#	ファイル名	:	Makefile
#	目的		:	Git Bash から、Windows 版と Linux 版をビルド、試験する入口
#					構成は CMakePresets.json、内容は CMakeLists.txt にある
#	作成		:	2026/12/28	渡辺　裕朗
#++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++++
JOBS		?= 8
WSL_DISTRO	?= Ubuntu
# Linux 版の中間ファイルの場所。/mnt/c は遅いので、Linux 側に置く。実行ファイルは bin_linux に出る
LINUX_OUT	?= $(HOME)/develop/$(notdir $(CURDIR))-build

WIN		:= win-rel win-dbg
LINUX	:= linux-rel linux-dbg

# JEPX スポット市場の取引結果の年度(4月始まり)。複数なら YEAR="2024 2025"。既定は今の年度
YEAR		?= $(shell date -d '3 months ago' +%Y)
JEPX_URL	:= https://www.jepx.jp/_download.php
JEPX_PAGE	:= https://www.jepx.jp/electricpower/market-data/spot/

.PHONY: help jepx dist $(WIN) $(LINUX) $(addprefix test-,$(WIN) $(LINUX))
.DEFAULT_GOAL := help

help:
	@echo "make win-rel | win-dbg | linux-rel | linux-dbg    build"
	@echo "make test-win-rel (test-win-dbg, test-linux-rel, test-linux-dbg)    build and test"
	@echo "make dist    build both releases and add license files to bin_win and bin_linux"
	@echo "make jepx [YEAR=2025]    download JEPX spot prices to data/jepx"

# JEPX のスポット価格の CSV を取得する。MF_TXT で開ける。
# 年度がないか、参照元(-e)がダウンロードのページでないと空の応答が返るので、大きさを調べる
jepx:
	@mkdir -p data/jepx
	@for y in $(YEAR); do \
		f=data/jepx/spot_summary_$$y.csv; \
		curl -fsS -m 120 -e $(JEPX_PAGE) -o $$f.tmp --data "dir=spot_summary&file=spot_summary_$$y.csv" $(JEPX_URL) && test -s $$f.tmp \
			|| { rm -f $$f.tmp; echo "$$y: download failed"; exit 1; }; \
		mv -f $$f.tmp $$f && echo "=> $$f"; sleep 1; \
	done

# 名前の後ろから、CMake のプリセットを決める
win-rel   test-win-rel:		PRESET := release
win-dbg   test-win-dbg:		PRESET := debug
linux-rel test-linux-rel:	PRESET := linux-release
linux-dbg test-linux-dbg:	PRESET := linux-debug
# 実行ファイルの出力先(表示用)。ルートの CMakeLists.txt の HS_BIN_DIR と合わせる
win-rel   test-win-rel:		BIN := bin_win
win-dbg   test-win-dbg:		BIN := bin_win/debug
linux-rel test-linux-rel:	BIN := bin_linux
linux-dbg test-linux-dbg:	BIN := bin_linux/debug

ifeq ($(OS),Windows_NT)
# INCLUDE と LIB は VC98 を指していることがあるので、外して呼ぶ。
# Git Bash は大文字と小文字を区別するので、両方の名前を外す
CLEAN_ENV	:= env -u INCLUDE -u LIB -u include -u lib

$(WIN):
	$(CLEAN_ENV) cmake --preset $(PRESET)
	$(CLEAN_ENV) cmake --build --preset $(PRESET) -j $(JOBS)
	@echo "=> $(BIN)/MuFTDR2.exe"

$(addprefix test-,$(WIN)): test-%: %
	$(CLEAN_ENV) ctest --preset $(PRESET) -j 6

# 配布する bin_win と bin_linux を作る。ライセンスを添える
dist: win-rel linux-rel
	@for d in bin_win bin_linux; do cp LICENSE $$d/LICENSE.txt && cp THIRD_PARTY.txt $$d/ && echo "=> $$d"; done

# WSL の中で、同じ Makefile の同じ名前を作る
$(LINUX) $(addprefix test-,$(LINUX)):
	wsl.exe -d $(WSL_DISTRO) -- make --no-print-directory $@ JOBS=$(JOBS)
else
$(LINUX):
	cmake --preset $(PRESET) -B $(LINUX_OUT)/$@
	cmake --build $(LINUX_OUT)/$@ -j $(JOBS)
	@echo "=> $(BIN)/MuFTDR2"

$(addprefix test-,$(LINUX)): test-%: %
	ctest --test-dir $(LINUX_OUT)/$* --output-on-failure -j $(JOBS)

$(WIN) $(addprefix test-,$(WIN)):
	@echo "$@ は Windows の Git Bash で実行する"; exit 1
endif
