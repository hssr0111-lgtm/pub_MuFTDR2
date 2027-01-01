# AI エージェント向けの案内

最初に、ルートの `AGENTS.md` を読みます。`AGENTS.md` とこの文書が違うときは、`AGENTS.md` に従います。人が直すときも、決まりは同じ。

| 読む順 | 文書 | 分かること |
|---|---|---|
| 1 | `AGENTS.md` | 必ず守る決まり |
| 2 | この文書 | 書き方、手順、試験の選び方、よくある変更 |
| 3 | [プログラムの構成](07_code_overview.md) | 層、流れ、機能ごとの入口、ビルドと試験 |
| 4 | [データ構造と TMD の圧縮](08_data_structure.md) | 値の持ち方、ファイルの構造。データを直接触るとき |
| 5 | [src/README.md](../src/README.md) | ファイルごとの役割 |

## 1. 守ること

変えてはいけないもの、先に承認が要ること、コミットしないものは、`AGENTS.md` にあります。ここでは、補足だけを書きます。

- 計算の結果は、旧版の正解データと比べて試験しています。残してある不自然な動作は、[07 の13章](07_code_overview.md#13-旧版から残している動作)にあります。
- `golden_*` のデータは、試験を通すために作り直しません。

## 2. コードの決まり

| 項目 | 決まり |
|---|---|
| 文字列、配列 | `CHsString`、`CHsArray`。`std::string`、`std::vector` などを使わない |
| 画面の文字列 | `wxString`。日本語は `U("…")`（今の言語の訳に置き換える。計算側は `HsTr("…")`）。文は `+` でつながず、書式で作る。`_T()` と `wxT()` は使わない |
| 配置 | `wxBoxSizer`、`wxFlexGridSizer`、`wxGridBagSizer`。座標を直に書かない |
| イベント | `Bind()`。イベントテーブルは使わない |
| `wxWindow` の派生 | スマートポインタで持たない。親が破棄する |
| スレッドから画面へ | `CallAfter()` か `wxQueueEvent()` |
| OS の API | `src/platform` だけ。Windows 版と Linux 版の両方を書く |
| 確保の失敗 | `SetSize`、`Add` の戻値を調べる |
| 警告 | 0件。`-Wall -Wextra` で、警告はエラーになる |

### 書き方

- ファイルは UTF-8（BOM なし）、改行は CRLF、字下げはタブ（4桁）。
- コメントの箱の形は、`src/core/HsDecimate.cpp` と `HsDecimate.h` を見本にします。関数には `[関数] [機能] [引数] [戻値] [備考]` の箱を付けます。
- 名前の付け方は、周りのコードに合わせる: クラス `CHs…`、メンバー `m_`、整数 `n`、実数 `d` と `f`、真偽 `b`、文字列 `str`、配列 `a`（`an`、`ad`）、ポインタ `p`、UTF-8 の文字列 `psz`。
- `=` や注釈は、タブで縦にそろえます。

## 3. 層をまたぐ決まり

- `lib`、`core`、`import`、`doc` で、wxWidgets を使いません。画面に知らせたいときは `IHsProgress` か `IDocListener`。
- 計算の関数は、データの写しに計算し、成功したら入れ替えます。中止で元のデータを変えません。
- 複数のスレッドで計算するときも、結果はスレッド数によらず同じにします。スレッドは `HsParallelInvoke` を使います。
- データの値を直接触るのは、`HsDataMF`、`HsDataEdit`、`HsGroupEdit`、`HsSaveTmd`、`HsDecimate`、`HsBatch`。ほかは `GetData` と `ReadValues` を通します。
- 新しい処理は、周波数の違うデータ（`IsGrouped()`）でも動くようにします。元の点で計算できなければ、`AskExpandGroups` で確認してから引き伸ばします。
- 機器や会社に固有の設定は、`.cfg` に書きます。コードに埋め込みません。

### データの持ち方ごとの注意

| 持ち方 | 読むとき | 書くとき |
|---|---|---|
| 1枚の表 | `GetData`、`ReadValues` | そのまま書ける |
| グループ | 位置は共通の時間軸。行の番号と違うので、`RowAt` と `RowStart` で変換する | グループの行に書く |
| 疎なグループ | 省いた塊も普通に読める。長い所は `GetBlankRun` で飛ばす | 先に `AskMakeDense` か `MakeDense` で広げる |

新しい処理は、この3つのどれでも同じ結果になることを試験します。`tests/test_groups.cpp` と `tests/test_sparse.cpp` に、比べ方の例があります。

### 並列処理の決まり

- 仕事の量からスレッド数を決めるのは `HsPickThreads`。小さい仕事は1スレッドにします。
- 進捗の通知と中止の確認は、呼び出したスレッドだけで行います。
- 足し算の順が変わると、実数の最後の bit が変わります。スレッド数で区切りを変えず、決まった大きさで区切ります。
- 確保の失敗は、ほかのスレッドも止めてから、戻値で返します。スレッドの外へ例外を出しません。

## 4. 作業の手順

1. `feature/` で始まるブランチを作ります。
2. 1つの機能ずつ直します。
3. 4つの構成でビルドと試験をします。
4. 画面を変えたら、変える前と後の画面を画像にして比べます。試験は、部品の配置の崩れを見つけられません。
5. 文書を直します（6章）。
6. 結果を報告し、統合の承認を待ちます。

設計の文書は、ファイルの形式や層をまたぐ変更など、後で理由を知りたくなるものだけ作ります。

### ビルドと試験

```bash
make test-win-rel     # 変更したら、まずこれ
make test-win-dbg
make test-linux-rel
make test-linux-dbg
```

- 4つは、同時に動かせます。
- 1つの試験だけなら、`ctest --preset release -R hs_formula_test`。
- `hs_ui_*` は、画面を実際に出します。終わるまで、マウスとキーボードの操作が混ざらないようにします。
- 環境変数 `INCLUDE` と `LIB` は、古い VC6 のフォルダーを指していることがあります。`make` と `build.bat` は、これを外して呼びます。直接 `cmake` を呼ぶときも外します。

- 試験を途中で止めたら、`ctest` と `hs_*` が残っていないことを確かめます。残ると、次の試験と重なり、エラーの画面が出続けます。
- 時間のかかる試験は、分けて同時に動かします。`hs_groups_test0`～`3` のように、番号で分けたものがあります。

### 直した所と、まず動かす試験

| 直した所 | 試験 |
|---|---|
| 文字列、配列、ファイル、日時 | `hs_tests` |
| 計算式 | `hs_formula_test` |
| フィルター、統計、積算 | `hs_analysis_test` |
| TMD の読み書き、圧縮 | `hs_save_test`、`hs_groups_test*`、`hs_sparse_test*` |
| 拡張情報 | `hs_extinfo` |
| 編集、結合 | `hs_edit_test` |
| テキスト、miniSEED、NetCDF | `hs_mf_txt_test`、`hs_mseed_test`、`hs_netcdf_test` |
| 地震波の計算、観測点の表 | `hs_seismic`、`hs_mseed_calc`、`hs_station_table` |
| 距離順の配置、地震の横分割 | `hs_layout`、`hs_seismic_layout`、`hs_ui_columns` |
| グラフの描画 | `hs_render`、`hs_extgraph_golden`、`hs_print_test` |
| 画面 | `hs_ui_*` |
| 画面の文、言語 | `hs_translate`、`hs_language`。環境変数 `HS_TEST_LANG` に `lang/en.po` のパスを入れて `hs_ui_* --png <フォルダー>` を動かすと、英語の画像と、収まらない文字（`CLIP`）が出る（日本語を調べる試験は失敗する） |

最後に、4つの構成で全部を動かします。

### 試験を加える

- 計算を加えたら、独立した方法（Python など）で求めた値と比べます。同じコードの結果を正解にしません。
- 画面の操作は、`tests/HsTestUi.h` と `CUiHost` の差し替えを使います。

## 5. よくある変更

| 変更 | 直す所 |
|---|---|
| 計算式の関数を加える | `lib/HsFuncParser/HsFuncParserFunc.cpp` に関数を書き、最後の表に加える。`tests/test_formula.cpp`。`docs/02_calculation.md` |
| フィルターを加える | `HsFilter.h` の `EHsFilterType`、`HsFilter.cpp`、`core/HsFilterList.cpp` の `TYPE_NAMES`、`app/AnalysisDlgs.cpp` の `CFilterDlg`。`docs/03_filtering.md` |
| メニューの操作を加える | `CommandIds.h`、`MainFrameCommand.cpp` の表、`MainFrameMenu.cpp`、`CommandBar.cpp`（説明文とアイコン） |
| 読込みの形式を加える | [src/README.md](../src/README.md) の「プラグインを加える手順」。`docs/05_import_settings.md` |
| 設定の項目を加える | `AppSettings` |
| miniSEED の計算を加える | `HsSeismicCalc`（計算）、`HsMseedCalc`（チャンネルを足す所）、`src/plugin/cfg/MSEED.cfg`、`src/plugin/doc/MSEED.txt`。`tests/test_seismic.cpp`、`tests/test_mseed_calc.cpp`。`docs/05_import_settings.md` |
| 拡張情報の項目を加える | 付ける所（miniSEED なら `HsReadMSEED.cpp`）。名前は `docs/01_user_guide.md` の表に加える |
| プラグインの境界を変える | `HsImportPlugin.h` の版を上げ、項目は後ろに足す。前の版のプラグインも読めるようにする |
| 保存の形式を変える | `HsTmdFormat.h`、`HsSaveTmd.cpp`、`HsDataMF.cpp`。古い版で読めなくなる変更では、版の番号を上げる。`docs/08_data_structure.md` |
| 画面の文を加える、変える | `lang` の全部の `.po` に訳を加える。`hs_translate_test --missing` が、訳のない文を `.po` の形で出す。訳さない文は `lang/keep.txt` |
| 利用者向けの説明を変える | `docs` と、英語の `docs/en`（`README.md` は `README.en.md`）の両方を直す |
| ファイルを加える | そのフォルダーの `CMakeLists.txt`（一覧は手で書く）と `src/README.md` |

### つまずきやすい所

- 番号で保存している設定（保存の形式、コマンドなど）は、並びを変えません。後ろに加えます。
- 数値を文字列にするときは `HsFormatG`（旧版と同じ `%g`）を使います。実数の計算の順番を変えると、最後のビットが変わります。
- `-ffast-math` などの、計算の結果を変える最適化を使いません。
- 設定ファイルは Shift_JIS。変換で失われる文字があるときは、知らせてから保存します。
- 遅れ時間のあるチャンネルでは、`GetSteps()`（補正の後の点数）と `GetAbsSteps()`（元の点数）が違います。
- Git Bash の `sed -i` は、CRLF を LF に変えることがあります。直した後に確かめます。
- Linux の GTK では、部品の幅が Windows より広いです。両方で画面を確かめます。

## 6. 文書

| 文書 | 直すとき |
|---|---|
| `docs/` | 利用者から見える動作か、構成が変わったとき |
| `docs/07_code_overview.md` | 層、流れ、入口、試験の本数が変わったとき |
| `docs/08_data_structure.md` | 構造体、圧縮、版が変わったとき。読み取りの例も動かして確かめる |
| `src/README.md` | ファイルや層の役割が変わったとき |

- 日本語で、短く書きます。確かめたことだけを書きます。
- 計算の例は、`docs/sample` のデータで実行して確かめます。

## 7. Rust 版

[pub_MuFTDR2R](https://github.com/hssr0111-lgtm/pub_MuFTDR2R) に、計算部（`core`、`lib`）を Rust にした版があります。画面とプラグインは、このリポジトリの C++ のソースを使います。

- C ABI の境界（`hs_ffi`）を通して、C++ のクラスの中身を差し替える作り。
- 結果は C++ 版と全ビット同じで、時間は 1.05 倍以内を目標にしています。
- C++ 側の `lib` と `core` のヘッダーや関数を変えると、Rust 版にも影響します。
