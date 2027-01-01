# src の構成

MuFTDR2 のソース。移植元の共通ライブラリ `Lib` と `include` から移したクラスは `lib/` に、アプリ本体 `AppMC/MuFTDR` から移したものは `lib/` の外に置く。

| ディレクトリ | 内容 | 移植元 | wxWidgets | ビルドの単位 |
|---|---|---|---|---|
| [app/](app) | 画面、描画、印刷、アプリの起動。計算はしない | `AppMC/MuFTDR` の画面 | 使う | `hs_graph`、`hs_gui`、`MuFTDR2` |
| [doc/](doc) | 文書。表示中のデータ、設定、解析の条件と結果を持ち、変更を知らせる | `AppMC/MuFTDR` の文書 | 使わない | `hs_doc` |
| [core/](core) | アプリに固有のデータ処理（統計、積算、2次元頻度、間引き、一括処理など） | `AppMC/MuFTDR` の文書と画面の中の計算 | 使わない | `hs_core` |
| [import/](import) | 計測データの取込みの入口と、TMD以外の公開する形式（区切りテキスト、miniSEED、NetCDF）の読込み | `AppMC/MuFTDR/Plugin` | 使わない | `hs_import`（入口）、`hs_import_read`、`hs_import_netcdf`（各形式。プラグインと、読込設定の画面が使う） |
| [plugin/](plugin) | 取込みのプラグイン（Windows は `.dll`、Linux は `.so`）。公開する形式の説明書と設定ファイルを含む | `AppMC/MuFTDR/Plugin` | 使わない | `hs_plugin_形式名` |
| [lib/](lib) | 共通ライブラリ。ほかのアプリでも使えるクラス | `Lib`、`include` | 一部だけ使う | `hs_lib`、`hs_libgui` |
| [platform/](platform) | OSに依存する処理。Win32 API はここだけで使う | 各所に分散 | 使わない | 使う側に含める |
| [cmake/](cmake) | ビルド時に使うスクリプト | なし（新規） | - | - |

試験は `tests/` にあり、`src` には含めない。処理の流れは [docs/07_code_overview.md](../docs/07_code_overview.md)、データの持ち方と TMD の構造は [docs/08_data_structure.md](../docs/08_data_structure.md)。

## 依存の向き

```
app ──> doc ──> import ──> core ──> lib
 └────────────────────────────────────^
plugin ──> import
```

- 矢印の向きにだけ使ってよい。`lib` から `core`、`import`、`doc`、`app` を使わない。
- `plugin` は本体にリンクしない。起動時に `app`（`ImportPlugins`）が読み込む。本体との境界は `import/HsImportPlugin.h` だけ。
- `platform` の宣言（`HsPlatform*.h`）は、`lib`、`core`、`app` から使う。実装はOSごとに分ける（`*Win.cpp`、`*Linux.cpp`）。どの宣言にもWindows版とLinux版がある。
- `#include` は `src` からのパスで書く（例: `#include "lib/HsMeas/HsDataMF.h"`）。同じ `app` の中と、同じ `doc` の中は、ファイル名だけでよい。

## app

| 分類 | ファイル |
|---|---|
| 起動、設定 | `MainApp`、`SingleInstance`、`AppSettings`、`Language`（表示の言語） |
| メインウィンドウ | `MainFrame`（処理は `MainFrameAnalysis`、`MainFrameBatch`、`MainFrameCommand`（コマンドの表。コマンドはここに1行で加える）、`MainFrameEdit`、`MainFrameEvent`、`MainFrameFile`、`MainFrameGraph`、`MainFrameLine`、`MainFrameMenu`、`MainFrameSave` に分ける）、`CommandBar`、`CommandIds.h`、`DataFileText`、`StatusBar` |
| 引数 `-convert` の一括変換（画面の部品は進捗だけ） | `FolderConvert` |
| グラフ | `GraphView`、`GraphRenderer`、`ExtGraphView`、`ExtGraphRenderer`、`MargeGraph` |
| 情報と結果の表 | `DataViews`、`InfoPages`、`TableGrid` |
| 設定画面 | `Dialogs`、`AnalysisDlgs`、`AutoLineDlgs`、`BatchDlgs`、`EditDlgs`、`EventListDlg`、`MargeDlg`、`SelectTagDlg`、`SetupGraphDlg`、`DistanceLayoutDlg`（距離順の配置）、`SeismicLayoutPanel`（グラフ表示設定の「地震」タブ）、`FilterListDlg`（フィルターの条件の並び）、`SetupExtGraphDlg`、`AboutDlg`、`DlgGrid` |
| 印刷 | `Printing`、`PrintPreview`、`PrintTable` |
| 進捗、利用者の環境への操作 | `Progress`、`UiHost` |
| 取込みのプラグインの読込み | `ImportPlugins`（画面に依存しない。`hs_plugin_host`） |
| 文字列の変換 | `WxText` |
| リソース | `MuFTDR2.rc`、`res/`（アイコン、ツールバーの画像） |

## doc

| ファイル | 内容 |
|---|---|
| `MuFTDRDoc` | 表示中のデータ、設定、表示範囲、読み取り線を持つ文書クラス。変更を知らせる |
| `AnalysisState` | 解析の条件と結果 |

## core

| ファイル | 内容 |
|---|---|
| `HsStatAnal`、`HsIntegAnal`、`HsHist2D` | 統計、積算、2次元頻度の計算 |
| `HsAnalTable`、`HsTableText` | 結果の表と情報ページの文字列 |
| `HsDecimate`、`HsDecimateMulti` | グラフ用の間引き。`HsDecimateMulti` は全チャンネルをまとめて並列に行う |
| `HsDispLimit`、`HsChartScale` | 表示制限、軸の自動調整 |
| `HsDistanceLayout` | 震源からの距離の順の配置 |
| `HsSeismicLayout` | 地震の横分割の、観測点の一覧、最大値、配置、P波・S波の線の位置 |
| `HsFilterList`、`HsFilterSetting` | フィルターの条件の並び（`.flc`）、フィルターの初期値 |
| `HsAutoLine` | 読み取り線の自動追加 |
| `HsEventList` | イベント一覧。区間の検索と、区間ごとの値 |
| `HsSpectrum` | スペクトルの計算と、数値のコピーの表 |
| `HsSeismicCalc` | 微分、積分、合成、震度の計算。形式に依存しない |
| `HsPArrival` | 波形からの、P波の到着の検出 |
| `HsSeismicWave`、`HsSeismicFigure` | 地震波形表示の観測点の検索と計算、図の描画 |
| `HsTravelTime` | P波とS波の到着の目安の表。地球モデル IASP91 から計算したもの |
| `HsBatch`、`HsSaveRange` | 一括処理、保存する範囲の換算 |

## import

旧版にない形式は、地震波形の miniSEED 2（`HsReadMSEED`、*.mseed、復号は複数のスレッド。周波数が混じるファイルは、周波数と開始の位相のグループごとの表にして、プラグインの境界の版2のイメージで渡す。長い欠測は版3、拡張情報は版4で渡す）と、NetCDF の classic、64bit offset、CDF5、NetCDF-4（`HsReadNETCDF`、*.nc など）。`HsReadNETCDF` は NetCDF の C ライブラリを使うので、別の `hs_import_netcdf` にして、そのプラグインと試験だけに結び付ける。Linux では libnetcdf がなければ、このプラグインだけが読み込めない。

周波数ごとの表を持つデータでは、グラフは元の点を直線で結び、統計、積算、2次元頻度、フィルター、計算式は元の点で計算する。`CHsDataMF::AssignGroupView`（1つのグループを普通の表に見せる）と `CHsGroupViews` を通して、1つの周波数のデータと同じ計算の関数を使う。引き伸ばしの要る保存と編集の前には `IHsProgress::OnExpand` か `HsConfirmExpand` で確認する。

気象庁の強震観測データ（`HsReadJMA`、*.csv）は、1行目の `SITE CODE` で見分ける。拡張子が同じなので、MF_TXT より先に試す。

区切りテキスト（`HsReadMF_TXT`、*.csv）は、区切り、見出しの行、日時の形、チャンネルを `MF_TXT.cfg` の区分で指定する。どの区分にも合わないファイルは読まず、後の形式に任せる。読込みは、識別名と合わないときの扱いを引数にした `HsReadDelimText`。

TMD以外の形式はプラグインで読む。本体には入っていないので、`plugins` がないとTMDだけを開ける。`HsImport` が、登録されたプラグインを順に試す。各形式の読込みは1形式が1ファイル（`HsRead形式名.cpp`）で、本体にはリンクしない。

| ファイル | 内容 |
|---|---|
| `HsImport` | プラグインの登録と、形式を判定して読む入口 |
| `HsImportPlugin.h` | 本体とプラグインの境界（C の形）。版4。版1からのプラグインを使える |
| `HsTextCfg` | 区切りテキストの読込設定の推定と、`MF_TXT.cfg` への差し込み。設定の画面と `HsReadMF_TXT` が使う |
| `HsImportCommon`、`HsImportCfg`、`HsImportOld` | 各形式が共用する行の読み方、設定ファイル、旧版と同じ変換 |
| `HsTmdImage` | 読んだ内容をTMDの形に組み立てる |
| `HsMseedMeta`、`HsStationTable` | miniSEED の設定、観測点とチャンネルと震源の表 |
| `HsMseedCalc` | 読込時の計算。計算そのものは `core/HsSeismicCalc` |
| `HsMseedClip` | 振り切れの検出 |
| `HsMseedInternal.h` | miniSEED の読込みの中で共用する型 |

設定ファイル（UTF-8。Shift_JIS のcfgも読める）の元は `plugin/cfg/` にある。ビルドすると `plugins` のプラグインと同じ場所に出て、試験用の写しがビルドのフォルダーの `cfg/` に出る。`MF_TXT.cfg` は「JEPXスポット」と旧版の区分の1つ、`MSEED.cfg`、`NETCDF.cfg`、`JMA.cfg` は新版で加えたもの。

### プラグインを加える手順

プラグインは実行ファイルのフォルダーの下の `plugins` に置く。起動時に読み込み、バイナリ、テキストの順で、それぞれ識別名の順に試す（旧版と同じ順）。

1. 読込み関数（`FuncHsImportRead` の形）を作る。
2. `plugin/HsPlugin形式名.cpp` を、`HsPluginMF_TXT.cpp` を見本にして作る。識別名、表示名、ワイルドカード、版を書き、公開する関数は `HsImportGetPlugin` だけにする。
3. `plugin/CMakeLists.txt` に `hs_add_import_plugin(形式名)` を加える。`hs_import_read` 以外のライブラリを結び付けるときは、名前を続けて書く。ソース、説明書、設定ファイル（`cfg/形式名.cfg`）は、呼び出した `CMakeLists.txt` のフォルダーから取る。
4. 説明書を `plugin/doc/形式名.txt` に置く。ビルドすると `plugins` に写る。
5. `tests/HsTestReaders.h` の一覧に加え、試験で作るファイルで確かめる。

## lib

フォルダーの名前は、移植元のライブラリの名前に合わせる。`base` だけは、`include` にあった基礎のクラスを入れる。

| フォルダー | ファイル | 移植元 |
|---|---|---|
| `base/` | `HsString`、`HsStringArray`、`HsArray`、`HsFile` | `include` の `HsString`、`HsArray`、`HsBufferedFile` |
| | `HsConv`、`HsNumText` | 新規。文字コードの変換と、VC6と同じ数値の文字列化 |
| | `HsParallel`、`HsCrc32` | 新規。複数のスレッドへの割り振り、CRC-32 |
| | `HsTranslate` | 新規。画面の文を、言語ファイル（.po）の訳に置き換える |
| `HsMisc/` | `HsProfile`、`BalloonTip` | `Lib/HsMisc` の `HsProfile`、`HsBalloonHelp` |
| | `HsProgress` | 新規。進捗の通知と中止の窓口 |
| `HsMath/` | `HsMathVC6` | 新規。VC6と同じ結果になる数学関数 |
| `HsFuncParser/` | `HsFuncParser`、`HsFuncParserFunc`、`HsFuncParserTables` | `Lib/HsFuncParser` |
| `HsMeas/` | `HsDataMF`、`HsScaleData`、`HsTmdFormat`、`HsTmdText`、`HsValueText`、`HsNifsq8`、`HsDateTime`（日時と経過時間の文字列、時間帯。新版で追加） | `Lib/HsMeas` の `HsDataMF`、`HsScaleData`、`TMD.h`、`HsNifsq8Ex`、`include` の `Nifsq8` |
| | `HsDataEdit`、`HsFilter`、`HsSaveTmd`、`HsSaveText`、`HsAnalResult` | `HsDataMF` の結合、フィルター、保存を分けたもの |
| | `HsDataGroup`、`HsBlosc2`、`HsExtInfo`、`HsEpicenter` | 新規。周波数ごとの表（欠測の塊を省ける）、BLOSC2 の圧縮、チャンネルの拡張情報、震央距離と方位 |
| | `HsFftBand` | 新規。PocketFFT で周波数の範囲を残す。`include/HsMath` の `HSMFFT4` の代わり |
| | `HsGroupEdit` | 新規。周波数の違うチャンネルを持つデータの編集 |
| | `HsTimeMerge` | 新規。開始日時の違うデータを1つの時間軸にまとめる |
| | `HsFormulaAnal`、`HsFuncParserEx`、`HsIntegralData`、`HsLineChartCfg`、`HsReadLine` | `Lib/HsMeas` の同じ名前のもの（`HsReadLine` は `HsDataReadLine`） |
| `pocketfft/` | `pocketfft_hdronly.h` | 外部。PocketFFT（BSD-3-Clause）の `cpp` ブランチのヘッダーをそのまま取り込んだもの |
| `HsGraph/` | `HsExtGraph`、`grp/`（内蔵する既定の設定） | `Lib/HsGraph` |
| `HsControl/` | `TabBook` | `Lib/HsControl` の `HsTabCtrl` |
| `HsGrid/` | `TableLook` | `Lib/HsGrid` の `GridCtrl` の見た目 |

`TabBook`、`TableLook`、`BalloonTip` は wxWidgets を使うので、`hs_libgui` に分ける。`hs_lib` は画面に依存しない。

### 移植元が両方にまたがるもの

主な部分の出所で置き場所を決めた。

- `HsDataEdit`: 空白の追加と欠測データの除去は、アプリ本体（`MuFTDRDoc`）にあった処理。
- `HsReadLine`: 線の並べ替えと移動は、アプリ本体（`GraphView`）にあった処理。
- `HsExtGraph`: 描画の条件の一部は、アプリ本体（`ExtGraphView`）にあった処理。
- `StatusBar`、`Progress`、`SingleInstance`、`DlgGrid`、`TableGrid`、`AboutDlg`: 旧版では `Lib` の画面部品が元だが、メインウィンドウや設定画面など `app` の中のものを使うので `app` に置く。

## platform

| ファイル | 内容 | 使う側 |
|---|---|---|
| `HsPlatform.h`、`HsPlatformWin.cpp` | ファイル、文字コード、実行ファイルの場所 | `lib` |
| `HsPlatformGraph.h`、`HsPlatformGraphWin.cpp` | 旧版と同じ線と文字の描画、EMF | `app` のグラフ |
| `HsPlatformApp.h`、`HsPlatformAppWin.cpp` | 窓を前面に出す、日付と時刻の表示など | `app` |

ほかのOSに対応するときは、`Win` の付くファイルに当たるものを加える。

## ファイルを加えるとき

- 置いたフォルダーの `CMakeLists.txt` に書く（`core`、`import`、`doc` は `src/CMakeLists.txt`）。
- 実行ファイルはリポジトリ直下の `bin_win`（Linux は `bin_linux`）に、プラグインはその下の `plugins` に出る。Debug はそれぞれの下の `debug`。
- コメントの書き方は `core/HsDecimate.cpp` を見本にする。規約は `AGENTS.md`。
- この文書の表も直す。
