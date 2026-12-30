# コードの説明

ファイルごとの一覧は [src/README.md](../src/README.md)。ここでは、全体の作りと、データの流れを説明する。

## 1. 概要

| 項目 | 内容 |
|---|---|
| 言語 | C++20。標準ライブラリの文字列や配列は使わず、独自のクラスを使う（3章） |
| 画面 | wxWidgets 3.3.1 |
| 圧縮 | Blosc2（ZSTD）、NIFSQ8（旧版の形式。NIFSqueeze を元にした実装） |
| NetCDF | netcdf-c。NETCDF のプラグインだけが使う |
| Windows | clang-cl、静的リンク |
| Linux | clang、GTK 3 |
| 文字コード | 中では UTF-8。ファイルの多くは Shift_JIS |

元は VC6 と MFC のアプリケーション MuFTDR。計算の結果、ファイルの形式、画面の操作は、旧版と同じにしてある。

## 2. 層

```mermaid
flowchart TD
  app["app: 画面、描画、起動<br>(wxWidgets)"] --> doc["doc: 文書<br>開いているデータと解析の状態"]
  doc --> import["import: 読込みの入口"]
  import --> core["core: 統計、積算、間引き、表"]
  core --> lib["lib: データ、計算式、フィルター、<br>保存、文字列、配列"]
  plugin["plugin: 読込みのプラグイン<br>(.dll / .so)"] --> import
  app -. 起動時に読み込む .-> plugin
```

| 層 | 行数 | wxWidgets | 役割 |
|---|---:|---|---|
| `app` | 30,600 | 使う | 画面、グラフの描画、印刷、メニュー。計算はしない |
| `doc` | 1,400 | 使わない | 開いているデータ、表示範囲、読み取り線、解析の条件と結果。変わったら画面に知らせる |
| `core` | 5,600 | 使わない | 統計、積算、2次元頻度、間引き、自動の読み取り線、一括処理、表の文字 |
| `import` | 15,900 | 使わない | 形式の判定と、各形式の読込み |
| `plugin` | 800 | 使わない | 読込みを1形式ずつ `.dll` か `.so` にする薄い層 |
| `lib` | 25,000 | 一部だけ | データの入れ物、計算式、フィルター、TMD の読み書き、文字列、配列、ファイル |
| `platform` | 2,300 | 一部だけ | OS に依存する処理。Windows 版と Linux 版がある |

行数はコメントと空行を含む（2026-12-29）。

決まり:

- 矢印の向きにだけ使う。
- wxWidgets は、`app` と、`lib` の画面用の部分（`hs_libgui`）だけで使う。
- OS の API は、`platform` だけで使う。

## 3. 基礎のクラス（lib/base）

| クラス | 代わりに使わないもの |
|---|---|
| `CHsString`（UTF-8） | `std::string` |
| `CHsArray<T>`、`CHsInt64Array` など | `std::vector` |
| `CHsFile` | `std::fstream` |
| `CHsConv` | 文字コードの変換 |

配列の確保の失敗は、例外ではなく戻値で返る（`SetSize` は `false`、`Add` は負の値）。必ず調べる。文字列は、確保の失敗で `std::bad_alloc` を投げる。

画面の層では `wxString` を使い、`utf8_str()` と `wxString::FromUTF8` で渡す。

## 4. データの入れ物

中心は `CHsDataMF`（`lib/HsMeas/HsDataMF.h`）。

| クラス | 内容 |
|---|---|
| `CHsDataMF` | 1つのファイルのデータ。ヘッダー、チャンネルの一覧、値の表 |
| `CHsScaleData` | チャンネル1つの情報。名称、TAG、型、換算の係数、有効範囲、遅れ |
| `CHsDataGroup` | 周期が同じチャンネルのまとまり。行と、共通の時間軸の位置の対応 |

### 値の持ち方

- 値は、元の型（uint16 など）のまま、ステップの順に並べて持つ。読むたびに換算する。
- `GetData(チャンネル, 位置, 遅れの補正)` が、換算した値を返す。
- まとめて読むときは `ReadValues`。速い。
- 欠測は、値が有効範囲の外にあること。`GetData(ch, pos, value, …)` の形は、欠測なら `false` を返す。

### 周波数の違うチャンネル

普通のファイルは、1つの表。miniSEED のように周波数が混じるときは、`CHsDataGroup` ごとに別の表を持つ。

- 画面と操作の「位置」は、一番高い周波数の共通の時間軸で数える。
- `GetData` は、その位置までで一番新しい行の値を返す。
- 計算では、`AssignGroupView` で1つのグループを普通の表に見せ、同じ計算の関数を使う。
- 編集は `CHsGroupEdit` が、グループの表のまま行う。
- グループを持てない保存や、周波数の変換の前に、`ExpandGroups` で1つの表に引き伸ばす。利用者に確認してから行う。

### 長い欠測を省いた表

`CHsDataGroup` は、行を 4,096 行ずつの塊に分け、欠測だけの塊を持たない形にもできる（`IsSparse`）。長い途切れのある miniSEED と、それを保存した BLOSC2 の TMD で使う。

- 行の番地は `RowTop`、隙間なく並ぶ行の数は `RunLength` で求める。`m_abData` を行の番号で直接引かない。
- 欠測の塊は1つを共有するので、書き込めない。書く前に `AskMakeDense` か `MakeDense` で普通の表に戻す。
- 値と計算の結果は、普通の表と bit まで同じ。`tests/test_sparse.cpp` で比べている。

## 5. 主な処理の流れ

### ファイルを開く

1. `CMainFrame::OpenFile` → `CMuFTDRDoc::Load` → `HsImportFile`
2. TMD なら `CHsDataMF::Load`。違えば、登録されたプラグインを順に試す。
3. プラグインは、TMD と同じ並びのメモリ上のイメージを返す。`CHsDataMF::LoadImage` が、それを取り込む。
4. 文書が `IDocListener::OnDocChanged(DOC_DATA)` で画面に知らせる。

失敗や中止では、前のデータを残す。

### プラグイン

境界は `import/HsImportPlugin.h`。C の構造体と関数だけで、C++ のクラスと例外は越えない。公開する関数は `HsImportGetPlugin` の1つ。起動時に `app/ImportPlugins` が `plugins` フォルダーを読む。

加える手順は [src/README.md](../src/README.md) の「プラグインを加える手順」。設定は `.cfg` ファイルに書き、コードに埋め込まない。

### グラフを描く

1. `core/HsDecimate` が、画素の列ごとに、最小、最大、平均を求める。点が多いときは `core/HsDecimateMulti` が、列のまとまりごとに分けて並列に行う。1つのスレッドが全チャンネルを続けて読むので、同じメモリを読み直さない。縦軸の自動調整（`core/HsChartScale`）も同じ方法で行う。
2. `app/GraphRenderer` が、画素の列ごとに縦線と平均の線を描く。**スパイクは必ず残る。**
3. 結果は画像で持ち、`GetRevision` が変わったときだけ描き直す。

印刷と図のコピーも、同じ `GraphRenderer` を使う。詳細グラフは `ExtGraphRenderer`。

### 計算式

| クラス | 内容 |
|---|---|
| `CHsFuncParser` | 1行の式の解釈と計算。関数の表は `HsFuncParserFunc.cpp` |
| `CHsFuncParserEx` | 式を命令の列に直して、ステップごとに速く計算する |
| `CHsFormulaAnal` | `.fcf` の読み書きと、データ全体への計算 |

前のステップに依存しない式は、複数のスレッドで計算する。結果は1スレッドのときと全ビット同じ。

### フィルター、統計、積算

| 機能 | 入口 |
|---|---|
| フィルター | `HsApplyFilter`（`lib/HsMeas/HsFilter.h`）。条件の並びは `HsRunFilterList`（`core/HsFilterList.h`） |
| 統計 | 区間を作る `HsStatFromLines` などと、計算の `HsCalcStat`（`core/HsStatAnal.h`） |
| 積算 | `HsCalcIntegrate`（`core/HsIntegAnal.h`） |
| 2次元頻度 | `core/HsHist2D.h` |

どれも、写しに計算し、成功したときだけ入れ替える。中止やメモリ不足で、元のデータは変わらない。

進捗と中止は `IHsProgress` で受け渡す。画面を知らない層から、画面に知らせるための窓口。

### 保存

`HsSaveTmd`（`lib/HsMeas/HsSaveTmd.h`）。別の名前で書き終えてから、元のファイルと入れ替える。失敗しても、元のファイルは残る。

ファイルの構造は `lib/HsMeas/HsTmdFormat.h`。

### コマンド

メニューとツールバーの操作は、`app/MainFrameCommand.cpp` の表に1行ずつある。使える条件、処理、チェックの状態を書く。

ダイアログ、クリップボード、印刷は `CUiHost` を通す。試験では、これを差し替えて、画面を出さずに答える。

## 6. ビルド

Git Bash で、ルートのフォルダーから実行する。

```bash
make win-rel          # Windows の Release。bin_win/MuFTDR2.exe
make win-dbg          # Windows の Debug。bin_win/debug/
make linux-rel        # Linux の Release(WSL の中で作る)。bin_linux/MuFTDR2
make linux-dbg
make test-win-rel     # ビルドと試験。ほかも test- を付ける
```

`make` がなければ、Windows では `build.bat release` でもよい。構成は `CMakePresets.json`。

必要なもの:

| | Windows | Linux |
|---|---|---|
| コンパイラ | Visual Studio 付属の clang-cl | clang |
| wxWidgets | vcpkg `wxwidgets` | 3.3.1 を `~/opt/wx-3.3.1` に入れる |
| Blosc2 | vcpkg `blosc2` | apt `libblosc2-dev` |
| NetCDF | vcpkg `netcdf-c` | apt `libnetcdf-dev` |
| 試験 | | apt `xvfb` |

vcpkg は、`C:\vcpkg` に置き、`C:\vcpkg\installed`（`x64-windows-static`、クラシックモード）を使う。このフォルダーの中には入れない。

```powershell
cd C:\vcpkg
.\vcpkg.exe install wxwidgets:x64-windows-static blosc2:x64-windows-static netcdf-c:x64-windows-static --classic
```

- vcpkg と clang-cl の場所が違うときは、`CMakePresets.json` のパスを直す。
- `make` は `winget install ezwinports.make` で入れる。
- Linux の wxWidgets は、`-DwxBUILD_SHARED=OFF` で作って `~/opt/wx-3.3.1` に入れる。

## 7. 試験

Windows で28本、Linux で24本。照合用のデータがなければ、3本は省略される。

| 名前 | 内容 |
|---|---|
| `hs_tests` | 文字列、配列、日時、間引きなどの単体試験 |
| `hs_formula_test`、`hs_analysis_test`、`hs_save_test`、`hs_edit_test` | 旧版で作った正解データとの照合 |
| `hs_plugin_test`、`hs_mf_txt_test`、`hs_mseed_test`、`hs_netcdf_test` | プラグイン、テキスト、miniSEED、NetCDF |
| `hs_groups_test0`～`3` | 周波数の違うチャンネル |
| `hs_doc_test` | 文書 |
| `hs_render`、`hs_extgraph_*` | 描画した画像 |
| `hs_ui_*` | 画面の操作 |
| `hs_ui_monkey`、`hs_ui_sweep*` | でたらめな操作と、全コマンドの総当たり |

正解データ（`golden_*`）と旧版のサンプルは、git に入れていない。なければ、その照合は省略される。

## 8. 旧版から残している動作

計算の結果を旧版と合わせるため、不自然に見える動作を残した所がある。

| 内容 | 場所 |
|---|---|
| 毎ステップの式を、準備で1回余分に実行する | `HsFuncParserEx.cpp` の `SetupFastCalc` |

直すかどうかは、開発者が決める。
