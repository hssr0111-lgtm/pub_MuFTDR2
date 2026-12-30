# コーディングエージェント向けの説明

最初に、ルートの `AGENTS.md` を読む。`AGENTS.md` とこの文書が違うときは、`AGENTS.md` に従う。全体の作りは [04_code_overview.md](04_code_overview.md)。

## 1. 守ること

### 変えてはいけないもの

- 計算の結果。旧版と全ビット同じことを、正解データで試験している。おかしく見える動作も、勝手に直さない（[04 の8章](04_code_overview.md#8-旧版から残している動作)）。
- ファイルの形式。旧版の形式の TMD と設定ファイルは、旧版でも読めること。
- グラフのスパイクが必ず描かれること。
- `golden_*` のデータと、`bin_win`、`bin_linux`。

### 先に開発者の承認が要ること

- 外部ライブラリの追加
- `main` への統合、push、履歴の書き換え（`--amend` を含む）
- `AGENTS.md` と、決まった方針の変更
- 旧版と、計算の結果や操作が変わる修正
- PC の設定の変更

### コミットしないもの

- 実行ファイル、プラグインの `.dll` と `.so`、正解データ、計測データ
- vcpkg のライブラリ。`vcpkg install` を、このフォルダーの中で実行しない。`vcpkg.json` も置かない

## 2. コードの決まり

| 項目 | 決まり |
|---|---|
| 文字列、配列 | `CHsString`、`CHsArray`。`std::string`、`std::vector` などを使わない |
| 画面の文字列 | `wxString`。日本語は `wxString::FromUTF8("…")`（`U("…")`）。`_T()` と `wxT()` は使わない |
| 配置 | `wxBoxSizer`、`wxFlexGridSizer`、`wxGridBagSizer`。座標を直に書かない |
| イベント | `Bind()`。イベントテーブルは使わない |
| `wxWindow` の派生 | スマートポインタで持たない。親が破棄する |
| スレッドから画面へ | `CallAfter()` か `wxQueueEvent()` |
| OS の API | `src/platform` だけ。Windows 版と Linux 版の両方を書く |
| 確保の失敗 | `SetSize`、`Add` の戻値を調べる |
| 警告 | 0件。`-Wall -Wextra` で、警告はエラーになる |

### 書き方

- ファイルは UTF-8（BOM なし）、改行は CRLF、字下げはタブ（4桁）。
- コメントの箱の形は、`src/core/HsDecimate.cpp` と `HsDecimate.h` を見本にする。関数には `[関数] [機能] [引数] [戻値] [備考]` の箱を付ける。
- 名前の付け方は、周りのコードに合わせる: クラス `CHs…`、メンバー `m_`、整数 `n`、実数 `d` と `f`、真偽 `b`、文字列 `str`、配列 `a`（`an`、`ad`）、ポインタ `p`、UTF-8 の文字列 `psz`。
- `=` や注釈は、タブで縦にそろえる。

## 3. 層をまたぐ決まり

- `lib`、`core`、`import`、`doc` で、wxWidgets を使わない。画面に知らせたいときは `IHsProgress` か `IDocListener`。
- 計算の関数は、データの写しに計算し、成功したら入れ替える。中止で元のデータを変えない。
- 複数のスレッドで計算するときも、結果はスレッド数によらず同じにする。スレッドは `HsParallelInvoke` を使う。
- データの値を直接触るのは、`HsDataMF`、`HsDataEdit`、`HsGroupEdit`、`HsSaveTmd`、`HsDecimate`、`HsBatch`。ほかは `GetData` と `ReadValues` を通す。
- 新しい処理は、周波数の違うデータ（`IsGrouped()`）でも動くようにする。元の点で計算できなければ、`AskExpandGroups` で確認してから引き伸ばす。
- 機器や会社に固有の設定は、`.cfg` に書く。コードに埋め込まない。

## 4. 作業の手順

1. `feature/` で始まるブランチを作る。
2. 1つの機能ずつ直す。
3. 4つの構成でビルドと試験をする。
4. 画面を変えたら、変える前と後の画面を画像にして比べる。試験は、部品の配置の崩れを見つけられない。
5. 文書を直す（6章）。
6. 結果を報告し、統合の承認を待つ。

### ビルドと試験

```bash
make test-win-rel     # 変更したら、まずこれ
make test-win-dbg
make test-linux-rel
make test-linux-dbg
```

- 4つは、同時に動かせる。
- 1つの試験だけなら、`ctest --preset release -R hs_formula_test`。
- `hs_ui_*` は、画面を実際に出す。終わるまで、マウスとキーボードの操作が混ざらないようにする。
- 環境変数 `INCLUDE` と `LIB` は、古い VC6 のフォルダーを指していることがある。`make` と `build.bat` は、これを外して呼ぶ。直接 `cmake` を呼ぶときも外す。

### 試験を加える

- 計算を加えたら、独立した方法（Python など）で求めた値と比べる。同じコードの結果を正解にしない。
- 画面の操作は、`tests/HsTestUi.h` と `CUiHost` の差し替えを使う。

## 5. よくある変更

| 変更 | 直す所 |
|---|---|
| 計算式の関数を加える | `lib/HsFuncParser/HsFuncParserFunc.cpp` に関数を書き、最後の表に加える。`tests/test_formula.cpp`。`docs/02_calculation.md` |
| フィルターを加える | `HsFilter.h` の `EHsFilterType`、`HsFilter.cpp`、`core/HsFilterList.cpp` の `TYPE_NAMES`、`app/AnalysisDlgs.cpp` の `CFilterDlg`。`docs/03_filtering.md` |
| メニューの操作を加える | `CommandIds.h`、`MainFrameCommand.cpp` の表、`MainFrameMenu.cpp`、`CommandBar.cpp`（説明文とアイコン） |
| 読込みの形式を加える | [src/README.md](../src/README.md) の「プラグインを加える手順」。`docs/07_import_settings.md` |
| 設定の項目を加える | `AppSettings` |
| 保存の形式を変える | `HsTmdFormat.h`、`HsSaveTmd.cpp`、`HsDataMF.cpp`。古い版で読めなくなる変更では、版の番号を上げる |
| ファイルを加える | そのフォルダーの `CMakeLists.txt`（一覧は手で書く）と `src/README.md` |

### つまずきやすい所

- 番号で保存している設定（保存の形式、コマンドなど）は、並びを変えない。後ろに加える。
- 数値を文字列にするときは `HsFormatG`（旧版と同じ `%g`）を使う。実数の計算の順番を変えると、最後のビットが変わる。
- `-ffast-math` などの、計算の結果を変える最適化を使わない。
- 設定ファイルは Shift_JIS。変換で失われる文字があるときは、知らせてから保存する。
- 遅れ時間のあるチャンネルでは、`GetSteps()`（補正の後の点数）と `GetAbsSteps()`（元の点数）が違う。
- Git Bash の `sed -i` は、CRLF を LF に変えることがある。直した後に確かめる。
- Linux の GTK では、部品の幅が Windows より広い。両方で画面を確かめる。

## 6. 文書

| 文書 | 直すとき |
|---|---|
| `docs/` | 利用者から見える動作か、構成が変わったとき |
| `src/README.md` | ファイルや層の役割が変わったとき |

- 日本語で、短く書く。確かめたことだけを書く。
- 計算の例は、`docs/sample` のデータで実行して確かめる。

## 7. Rust 版

[pub_MuFTDR2R](https://github.com/hssr0111-lgtm/pub_MuFTDR2R) に、計算部（`core`、`lib`）を Rust にした版がある。画面とプラグインは、このリポジトリの C++ のソースを使う。

- C ABI の境界（`hs_ffi`）を通して、C++ のクラスの中身を差し替える作り。
- 結果は C++ 版と全ビット同じで、時間は 1.05 倍以内を目標にしている。
- C++ 側の `lib` と `core` のヘッダーや関数を変えると、Rust 版にも影響する。
