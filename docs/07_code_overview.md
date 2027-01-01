# プログラムの構成

MuFTDR2 のソースを読む人、直す人のための説明です。全体の作り、データの流れ、機能ごとの入口、ビルド、試験の順に並べます。

| 知りたいこと | 場所 |
|---|---|
| ファイルごとの一覧 | [src/README.md](../src/README.md) |
| データの持ち方と TMD の圧縮 | [データ構造と TMD の圧縮](08_data_structure.md) |
| コーディングの決まりと、直すときの手順 | [AI エージェント向けの案内](09_agent_guide.md) |

## 1. 概要

| 項目 | 内容 |
|---|---|
| 言語 | C++20。標準ライブラリの文字列と配列は使わず、独自のクラスを使う（3章） |
| 画面 | wxWidgets 3.3.1 |
| 圧縮 | Blosc2（ZSTD）、NIFSQ8（旧版の形式。NIFSqueeze を元にした実装） |
| FFT | PocketFFT（ヘッダーだけ。`src/lib/pocketfft`） |
| NetCDF | netcdf-c。NETCDF のプラグインだけが使う |
| Windows | clang-cl、静的リンク |
| Linux | clang、GTK 3 |
| 文字コード | 中では UTF-8 |

元は VC6 と MFC のアプリケーション MuFTDR です。計算の結果と画面の操作は、旧版に合わせてあります。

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
| `app` | 35,300 | 使う | 画面、グラフの描画、印刷、メニュー。計算はしない |
| `doc` | 1,600 | 使わない | 開いているデータ、表示範囲、読み取り線、解析の条件と結果。変わったら画面に知らせる |
| `core` | 8,800 | 使わない | 統計、積算、2次元頻度、間引き、距離順の配置、自動の読み取り線、スペクトル、一括処理、表の文字 |
| `import` | 16,200 | 使わない | 形式の判定、各形式の読込み、地震波の計算 |
| `plugin` | 300 | 使わない | 読込みを1形式ずつ `.dll` か `.so` にする薄い層 |
| `lib` | 27,400 | 一部だけ | データの入れ物、計算式、フィルター、TMD の読み書き、文字列、配列、ファイル |
| `platform` | 2,300 | 一部だけ | OS に依存する処理。Windows 版と Linux 版がある |

行数はコメントと空行を含み、PocketFFT は含みません（0.4.0）。

決まりは3つです。

- 矢印の向きにだけ使います。`lib` から `core` や `app` を使いません。
- wxWidgets は、`app` と、`lib` の画面用の部分（`hs_libgui`）だけで使います。
- OS の API は、`platform` だけで使います。

### 2.1 CMake のターゲット

| ターゲット | 中身 | 結び付けるもの |
|---|---|---|
| `hs_options` | 警告をエラーにするなどの共通の設定 | |
| `hs_lib` | `lib` の画面に依存しない部分 | Blosc2 |
| `hs_libgui` | `lib` の画面用の部品 | wxWidgets |
| `hs_core` | `core` | |
| `hs_import` | 読込みの入口（プラグインの登録と判定） | |
| `hs_import_read` | テキストと miniSEED の読込み、地震波の計算 | PocketFFT |
| `hs_import_netcdf` | NetCDF の読込み | netcdf-c |
| `hs_plugin_MF_TXT`、`_MSEED`、`_NETCDF`、`_JMA` | プラグイン | 上の2つ |
| `hs_doc` | `doc` | |
| `hs_plugin_host` | プラグインを読み込む部分 | |
| `hs_graph` | グラフの描画 | wxWidgets |
| `hs_gui` | 画面 | wxWidgets |
| `MuFTDR2` | 実行ファイル | |

`hs_import_read` と `hs_import_netcdf` は、本体に結び付けません。プラグインと試験だけが使います。

## 3. 基礎のクラス（lib/base）

| クラス | 内容 | 代わりに使わないもの |
|---|---|---|
| `CHsString` | UTF-8 の文字列。位置と長さは byte で数える | `std::string` |
| `CHsArray<T>`、`CHsInt64Array` など | 可変長の配列。大きさと位置は `int64_t` | `std::vector` |
| `CHsStringArray` | 文字列の配列 | |
| `CHsFile` | バイナリファイルの入出力 | `std::fstream` |
| `CHsConv` | Shift_JIS と UTF-8 の変換 | |
| `HsParallelFor`、`HsParallelInvoke` | 仕事を複数のスレッドに分ける | OpenMP |
| `HsCrc32` | CRC-32 | |

### 失敗の返し方

- 配列の確保の失敗は、例外ではなく戻り値で返ります。`SetSize` は `false`、`Add` は負の値です。必ず調べます。
- 文字列は、確保の失敗で `std::bad_alloc` を投げます。
- 処理の結果は、`EHsLoadResult` や `EHsAnalResult` のような列挙型で返します。中止とメモリ不足は、ほかの失敗と区別します。

画面の層では `wxString` を使い、`utf8_str()` と `wxString::FromUTF8` で受け渡します。

## 4. データの入れ物

中心は `CHsDataMF`（`lib/HsMeas/HsDataMF.h`）です。

| クラス | 内容 |
|---|---|
| `CHsDataMF` | 1つのファイルのデータ。ヘッダー、チャンネルの一覧、値の表 |
| `CHsScaleData` | チャンネル1つの設定。名称、TAG、型、換算の係数、有効範囲、遅れ、拡張情報 |
| `CHsDataGroup` | 周波数の同じチャンネルのまとまり。値の表と、共通の時間軸の位置との対応 |
| `CHsExtInfo` | チャンネル1つの拡張情報。緯度、経度など |

持ち方は次の3通りです。図と式は[データ構造の3章](08_data_structure.md#3-値の置き方)にあります。

| 持ち方 | 使うとき | 見分け方 |
|---|---|---|
| 1枚の表 | 普通のファイル | `IsGrouped()` が `false` |
| グループ | 周波数か時刻のずれが混じる | `IsGrouped()` が `true` |
| 疎なグループ | 長い欠測がある | `IsSparse()` が `true` |

### 読む

- 値は元の型（uint16 など）のまま持ち、読むたびに換算します。
- `GetData(チャンネル, 位置, 遅れの補正)` が、換算した値を返します。
- 続けて読むときは `ReadValues` を使います。1点ずつより速くなります。
- 欠測は、値が有効範囲の外にあることです。`GetData(ch, pos, value, …)` の形は、欠測なら `false` を返します。
- 省いた欠測は、`GetBlankRun` で長さを調べて飛ばせます。

### グループのあるデータを計算する

`AssignGroupView` で1つのグループを1枚の表に見せ、普通のデータと同じ計算の関数を使います。まとめて準備するのが `CHsGroupViews` です。周波数の低いチャンネルを引き伸ばさないので、点の数が増えず、平均や積算も元の点で計算できます。

### 書き換える

- 省いた塊は1つの欠測の行を共有しているので、そのままでは書けません。先に `AskMakeDense` か `MakeDense` で広げます。
- グループを持てない保存や、周波数の変換の前には、`AskExpandGroups` で1枚の表にします。
- `Ask` の付く関数は、必要なメモリを利用者に確認してから行います。
- `m_abData` を行の番号で直接引かないこと。行の番地は `RowTop`、隙間なく並ぶ行の数は `RunLength` で求めます。

持ち方が違っても、値と計算の結果は同じです。`tests/test_groups.cpp` と `tests/test_sparse.cpp` で比べています。

## 5. 文書と画面の知らせ

`CMuFTDRDoc`（`doc/MuFTDRDoc.h`）が、開いているデータと画面に出す状態を1か所で持ちます。

| 持つもの | 内容 |
|---|---|
| データ | `CHsDataMF` |
| グラフの面 | 全面、上、下の3つ。それぞれに表示設定、範囲、変更の番号 |
| 読み取り線 | `CHsReadLine` |
| 解析の状態 | `AnalysisState.h`。計算式、フィルター、統計、積算などの条件と結果 |
| 保存の範囲 | `CHsSaveRange` |

画面は、文書の関数を呼んで状態を変えます。文書は `IDocListener::OnDocChanged` で、変わったものを知らせます。メインウィンドウがそれを受けて、要る画面だけを直します。

| 知らせ | 変わったもの |
|---|---|
| `DOC_DATA` | データの読込み |
| `DOC_GRAPH` | グラフの曲線と範囲 |
| `DOC_LINES` | 読み取り線 |
| `DOC_TABLE` | 表の条件 |
| `DOC_VALUES` | 計算やフィルターによる値とチャンネル |
| `DOC_STAT`、`DOC_INTEG`、`DOC_HIST` | 統計、積算、2次元頻度の結果 |
| `DOC_EDIT` | ヘッダーとチャンネル情報 |
| `DOC_STEPS` | ステップ数 |
| `DOC_MODIFIED` | 変更の印 |
| `DOC_ACTIVE` | 操作中のグラフ |
| `DOC_EVENT` | イベント一覧の結果 |

知らせは bit なので、1回で複数を渡せます。

## 6. ファイルを開く流れ

```
CMainFrame::LoadDataFile        画面。履歴、失敗の知らせ
 └ CMuFTDRDoc::Load             文書。表示設定と範囲の初期化
    └ HsImportFile              形式の判定
       ├ CHsDataMF::Load        TMD
       └ プラグイン → CHsDataMF::LoadImage
```

1. 先頭の文字が TMD なら、`CHsDataMF::Load` で読みます。
2. 違えば、登録されたプラグインを順に試します。バイナリの形式が先、テキストが後で、それぞれ識別名の順です。
3. プラグインが「対象でない」「壊れている」と返したら、次を試します。中止とメモリ不足では、そこでやめます。
4. 読めたら、線の設定を TAG で割り当てます。TAG の合う線がなく、震央距離のある観測点が2つ以上あれば、距離順に並べます。
5. 文書が `DOC_DATA` を知らせ、画面が直ります。
6. 設定があれば、条件をまとめたフィルター、計算式の順に実行します。

失敗や中止では、前のデータを残します。

### 6.1 プラグイン

境界は `import/HsImportPlugin.h` です。C の構造体と関数だけで、C++ のクラスと例外は越えません。公開する関数は `HsImportGetPlugin` の1つです。起動時に `app/ImportPlugins` が `plugins` フォルダーを読みます。

| 構造体 | 内容 |
|---|---|
| `HsImportPlugin` | 識別名、表示名、ワイルドカード、版、読む関数、解放する関数 |
| `HsImportHost` | 本体が渡すもの。進捗の通知先、設定ファイルのフォルダー、時間帯 |
| `HsImportImage` | プラグインが返すもの。TMD と同じ並びのデータと、拡張情報 |

返すデータの並びは[データ構造の12章](08_data_structure.md#12-プラグインが返すイメージ)にあります。設定は `.cfg` に書き、コードに埋め込みません。加える手順は [src/README.md](../src/README.md) の「プラグインを加える手順」にあります。

### 6.2 miniSEED の読込み

`import/HsReadMSEED.cpp` が次の順に行います。

| 順 | 処理 | 内容 |
|---|---|---|
| 1 | `LoadSettings` | `MSEED.cfg` を読む |
| 2 | `ScanRecords` | 全レコードのヘッダーだけを調べる。チャンネルと時刻が決まる |
| 3 | `MakeAxis` | 共通の時間軸を決める |
| 4 | `LoadMeta` | 観測点、チャンネル、震源の表から必要な行を探す |
| 5 | `MakeTables`、`SplitSparse` | 周波数と時刻のずれでグループに分け、長い欠測を省く |
| 6 | `DecodeChannel` | 値を復号して表に書く。チャンネルごとに並列 |
| 7 | `DetectClip`、`ApplyBaseline` | 振り切れを探し、基線を補正する |
| 8 | `CHsMseedCalc::Execute` | 加速度、変位、合成加速度、震度を計算して書く |
| 9 | `MakeChannel` など | チャンネル情報、拡張情報、コメントを作る |

計算は、途切れのない区間ごとに行います。計算そのものは `HsSeismicCalc` にあり、ファイルの形式には依存しません。3成分の計算では、復号した値と微分の結果を使い回します。

## 7. グラフを描く流れ

1. `core/HsDecimateMulti` が、画素の列ごとに最小、最大、平均を求めます。
2. `app/GraphRenderer` が、最小から最大までの縦線と、平均を結ぶ線を描きます。1点だけの鋭い値も必ず残ります。
3. 結果は画像で持ち、`GetRevision` が変わったときだけ描き直します。
4. 読み取り線とマウスの表示は、画像の上に毎回重ねます。

表示する点が画面の幅の3倍より少ないときは、間引かずに全部の点を結びます。共通の時間軸でないグループは、元の点の数で決めます。

間引きは、列のまとまりごとにスレッドに分けます。1つのスレッドが全チャンネルを続けて読むので、同じメモリを読み直しません。縦軸の自動調整（`core/HsChartScale`）も同じ方法です。

| 描くもの | クラス |
|---|---|
| グラフの画面 | `GraphView`（操作）、`GraphRenderer`（描画） |
| 詳細グラフ | `ExtGraphView`、`ExtGraphRenderer`、`ExtGraphSvg`（SVG）。設定は `lib/HsGraph/HsExtGraph` |
| マージの画面 | `MargeGraph` |
| 印刷と図のコピー | `Printing`。描画は同じ `GraphRenderer` |

距離順の配置は `core/HsDistanceLayout` が、線の設定（`CHsLineChartCfgArray`）を並べ替えて作ります。描画は普通のグラフと同じです。

地震の横分割は、文書の面 `GRAPH_COL1`～`GRAPH_COL4` を使います。`core/HsSeismicLayout` が観測点の一覧、最大値、列ごとの線の設定と、重ねて描く P波・S波の位置を作ります。範囲は4つの面で常に同じです。細かい位置（`m_dDispST`、`m_dDispRNG`）と、P波の到着にそろえるためのずらし量（`m_nShift`）は `.cfg` に書きません。ずらすのは描くときだけです。点数や開始日時が変わる編集をすると、配置し直します。

## 8. 計算の入口

どれも、写しに計算して、成功したときだけ入れ替えます。中止やメモリ不足で、元のデータは変わりません。

| 機能 | 入口 | ファイル |
|---|---|---|
| 計算式 | `CHsFormulaAnal::CalcSingleData` | `lib/HsMeas/HsFormulaAnal` |
| フィルター（1つ） | `HsApplyFilter` | `lib/HsMeas/HsFilter` |
| フィルター（条件の並び） | `HsRunFilterList` | `core/HsFilterList` |
| 統計 | `HsStatFromLines` などで区間を作り、`HsCalcStat` | `core/HsStatAnal` |
| 積算 | `HsCalcIntegrate` | `core/HsIntegAnal` |
| 2次元頻度 | `core/HsHist2D.h` | `core/HsHist2D` |
| 読み取り線の自動追加 | `core/HsAutoLine.h` | `core/HsAutoLine` |
| イベント一覧 | `HsFindEvents`。欠測の区切りは `HsScanMissing`（自動の読み取り線と共用） | `core/HsEventList` |
| スペクトル | `HsCalcSpectrum`。区切りごとの FFT（PocketFFT）を並列で行い、決まった順に足す | `core/HsSpectrum` |
| 時刻を合わせて一括追加 | `CMainFrame::OnAppendByTime` → `CHsTimeMerge`（`lib/HsMeas`）。引数 `-convert` は `app/FolderConvert` が同じものを使う |
| 地震波形表示 | `HsFindWaveStations` で観測点を探し、`HsPickArrivals` で P波の到着を見つけ、`HsCalcWave` で計算し、`HsDrawSeismicFigure` で描く | `core/HsSeismicWave`、`core/HsPArrival`、`core/HsSeismicFigure`、`app/SeismicView` |
| グラフ横分割（地震） | `HsFindLayoutPoints` で観測点をまとめ、`HsCalcLayoutPeaks` で最大値を求め、`HsBuildSeismicLayout` で列に並べる | `core/HsSeismicLayout`、`app/SeismicLayoutPanel` |
| 編集 | `HsDataEdit`。グループがあれば `CHsGroupEdit` | `lib/HsMeas` |
| 一括処理 | `core/HsBatch.h` | `core/HsBatch`、`app/MainFrameBatch` |

### 8.1 計算式

| クラス | 内容 |
|---|---|
| `CHsFuncParser` | 1行の式の解釈と計算。関数の表は `HsFuncParserFunc.cpp` |
| `CHsFuncParserEx`、`CHsFuncParserSeq` | 式を命令の列に直し、ステップごとに速く実行する |
| `CHsFormulaAnal` | `.fcf` の読み書きと、データ全体への計算 |

前のステップの結果を使わない式だけ、複数のスレッドで計算します。使っているかどうかは、命令の列から調べます。調べて分からないものは、順に計算します。結果は1スレッドのときと全 bit 同じです。

### 8.2 並列処理

`HsPickThreads` が仕事の量からスレッド数を決めます。小さい仕事は1スレッドで行います。

| 使う所 | 分け方 |
|---|---|
| BLOSC2 の圧縮と展開 | 列と行のまとまりごと |
| フィルター、統計、計算式 | チャンネルか、行の範囲ごと |
| グラフの間引き | 画素の列のまとまりごと |
| miniSEED の復号、計算、振り切れの検出 | チャンネルごと |
| NetCDF、観測点の表 | 変数か、行の範囲ごと |
| 一括処理 | ファイルごと |

スレッド数を変えても、結果は変わりません。進捗の通知と画面の処理は、呼び出したスレッドだけが行います。

### 8.3 進捗と中止

`IHsProgress`（`lib/HsMisc/HsProgress.h`）が窓口です。画面を知らない層は、この窓口で進み具合を渡し、戻り値で中止を知ります。画面では `CProgressBox` が窓を出します。

## 9. 保存

`HsSaveTmd`（`lib/HsMeas/HsSaveTmd.h`）が TMD、`HsSaveText` がテキストを書きます。別の名前で書き終えてから、元のファイルと入れ替えるので、失敗しても元のファイルは残ります。

| 保存の形 | 版 | 文字コード | グループ | 拡張情報 |
|---|---|---|---|---|
| BLOSC2 | TMD_MK3 | UTF-8 | 残る（間引きをしないとき） | 残る |
| 無圧縮、NIFSQ8 | TMD_MK1 | Shift_JIS | 1枚の表に引き伸ばす | 残らない |
| テキスト | | 選ぶ | 1枚の表と同じ並び | 残らない |

`HsCheckTmdText` が、選んだ形で失われる文字を先に調べます。ファイルの構造と圧縮の手順は[データ構造の4～9章](08_data_structure.md#4-tmd_mk1-と-tmd_mk2)にあります。

## 10. 画面の作り

### 10.1 コマンド

メニューとツールバーの操作は、`app/MainFrameCommand.cpp` の表に1行ずつあります。使える条件（データがある、読み取り線があるなど）、処理、チェックの状態を書きます。メニュー、ツールバー、ショートカットは、同じ表から動きます。

### 10.2 ダイアログ

- 位置は座標で書かず、`wxBoxSizer` などで並べます。
- イベントは `Bind()` で結び付けます。
- 確認の窓、ファイルの選択、クリップボード、印刷は `CUiHost` を通します。試験では、これを差し替えて、画面を出さずに答えます。

### 10.3 設定の保存

`CAppSettings` が INI ファイルに読み書きします。窓の位置、保存の条件、10種類のファイルの履歴（それぞれ16件まで）などです。

### 10.4 表示の言語

日本語の文そのものを見出しにして、言語ファイル（`lang/*.po`）の訳に置き換えます。

- 画面は `U("…")`、計算側は `HsTr("…")`（`lib/base/HsTranslate`）を通します。訳がないか、書式（`%d` など）の並びが日本語と違う訳は使わず、日本語を出します。
- 起動時に、画面を作る前に1回だけ読みます（`app/Language`）。動いている間は変えません。表（static な配列）には日本語を置き、使う所で訳します。
- TMD、`.cfg`、INI に保存する名前と値、照合に使う文字は訳しません。
- `hs_translate` が、ソースの日本語の文と言語ファイルを比べます。訳していない文、使わない訳、書式の違いがあれば失敗します。訳さない文は `lang/keep.txt` に書きます。
- 説明は日本語（`docs`）と英語（`docs/en`）があります。画面が日本語でなければ、F1 は英語を開きます（`HsHelpFile`）。

## 11. ビルド

Git Bash で、ルートのフォルダーから実行します。

```bash
make win-rel          # Windows の Release。bin_win/MuFTDR2.exe
make win-dbg          # Windows の Debug。bin_win/debug/
make linux-rel        # Linux の Release(WSL の中で作る)。bin_linux/MuFTDR2
make linux-dbg
make test-win-rel     # ビルドと試験。ほかも test- を付ける
```

`make` がなければ、Windows では `build.bat release` でも作れます。構成は `CMakePresets.json` の `debug`、`release`、`linux-debug`、`linux-release` です。

| 変数 | 既定 | 内容 |
|---|---|---|
| `JOBS` | 8 | 同時に動かす数 |
| `WSL_DISTRO` | Ubuntu | Linux のビルドに使う WSL |

例: `make win-rel JOBS=16`

### 11.1 必要なもの

| | Windows | Linux |
|---|---|---|
| コンパイラ | Visual Studio 付属の clang-cl | clang |
| wxWidgets | vcpkg `wxwidgets` | 3.3.1 を `~/opt/wx-3.3.1` に入れる |
| Blosc2 | vcpkg `blosc2` | apt `libblosc2-dev` |
| NetCDF | vcpkg `netcdf-c` | apt `libnetcdf-dev` |
| 説明（`help`） | Python 3 | Python 3 |
| 試験 | | apt `xvfb` |

vcpkg は `C:\vcpkg` に置き、`C:\vcpkg\installed`（`x64-windows-static`、クラシックモード）を使います。このフォルダーの中には入れません。

```powershell
cd C:\vcpkg
.\vcpkg.exe install wxwidgets:x64-windows-static blosc2:x64-windows-static netcdf-c:x64-windows-static --classic
```

- vcpkg と clang-cl の場所が違うときは、`CMakePresets.json` のパスを直します。
- Python 3 は、利用者向けの説明（`docs/01`～`06` と、英語の `docs/en`）を HTML にするのに使います（`src/cmake/MakeHelp.py`）。なければ `help` を作らないだけで、ビルドはできます。
- `make` は `winget install ezwinports.make` で入ります。
- Linux の wxWidgets は、`-DwxBUILD_SHARED=OFF` で作って `~/opt/wx-3.3.1` に入れます。

## 12. 試験

Windows で54本、Linux で50本です。1本だけ動かすときは、次のようにします。

```bash
ctest --test-dir build/release -R hs_mseed_calc --output-on-failure
```

| 名前 | 内容 |
|---|---|
| `hs_tests` | 文字列、配列、日時、間引きなどの単体試験 |
| `hs_formula_test`、`hs_analysis_test`、`hs_save_test`、`hs_edit_test` | 計算式、解析、保存、編集。旧版で作った正解データとの照合を含む |
| `hs_plugin_test`、`hs_mf_txt_test`、`hs_text_cfg_test`、`hs_mseed_test`、`hs_netcdf_test` | プラグイン、テキスト、テキストの読込設定の作成、miniSEED、NetCDF |
| `hs_mseed_calc`、`hs_seismic`、`hs_station_table`、`hs_extinfo` | 読込時の計算、地震波の計算、観測点の表、拡張情報 |
| `hs_jma`、`hs_timemerge`、`hs_ui_merge` | 気象庁の強震データ、時刻を合わせたまとめ、その画面と `-convert`、プラグインの順 |
| `hs_groups_test0`～`3` | 周波数の違うチャンネル |
| `hs_sparse_test0`～`3` | 長い欠測を省いた表 |
| `hs_translate`、`hs_language` | 言語ファイルの読込みと訳の漏れ、言語の選び方 |
| `hs_doc_test`、`hs_layout`、`hs_event_test`、`hs_spectrum_test` | 文書、距離順の配置、イベント一覧、スペクトル |
| `hs_render`、`hs_extgraph_test`、`hs_extgraph_golden`、`hs_print_test` | 描いた画像、詳細グラフ、印刷 |
| `hs_ui`、`hs_ui_analysis`、`hs_ui_save`、`hs_ui_edit`、`hs_ui_marge`、`hs_ui_dual`、`hs_ui_extgraph`、`hs_ui_m8`、`hs_ui_paste`、`hs_ui_textcfg` | 画面の操作 |
| `hs_ui_input`、`hs_ui_monkey`、`hs_ui_sweep1`、`2` | キーとマウスの入力、でたらめな操作、全コマンドの総当たり。Windows だけ |

正解データ（`golden_*`）と旧版のサンプルは、git に入れていません。なければ、その照合は省略されます。Linux の画面の試験は、`xvfb-run` で仮の画面に出します。

速度を測るプログラム `hs_bench`、`hs_bench_tmd`、`hs_bench_calc` は、試験には含めません。

## 13. 旧版から残している動作

計算の結果を旧版と合わせるため、不自然に見える動作を残した所があります。

| 内容 | 場所 |
|---|---|
| 毎ステップの式を、準備で1回余分に実行する | `HsFuncParserEx.cpp` の `SetupFastCalc` |

直すかどうかは、開発者が決めます。
