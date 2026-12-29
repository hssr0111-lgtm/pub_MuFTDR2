# MuFTDR2

計測器やセンサーの時系列データを、グラフと表で見て、計算、フィルター、統計で解析するアプリケーション。Windows と Linux で動く。

![グラフ](docs/img/graph.png)

## できること

- **読む**: 区切り文字のテキスト（CSV など）、地震波形の miniSEED 2、NetCDF、独自形式の TMD。読込みはプラグインで、`plugins` フォルダーに加えられる。
- **見る**: 最大60系列のグラフ、2面のグラフ、印刷用の詳細グラフ、数値の表。間引いて描くときも、スパイクは必ず残る。
- **解析する**: 計算式、移動平均、中央値、FFT のフィルター、統計、複数区間の解析、積算、2次元頻度。
- **保存する**: TMD（圧縮あり）、テキスト、図と数値のコピー、印刷。

## 使い方

実行ファイルのフォルダーを好きな場所に置き、`MuFTDR2.exe`（Linux は `MuFTDR2`）を起動する。最初は `docs/sample/sample.csv` で試せる。

大きなデータでの速さは、公開されている地震の波形で試せる。3日分、21チャンネル、約4億点の全体を、約0.15秒で描く（[地震の波形で試す](docs/08_try_earthquake.md)）。

| 文書 | 内容 |
|---|---|
| [利用者向けの説明](docs/01_user_guide.md) | 導入、機能と操作 |
| [地震の波形で試す](docs/08_try_earthquake.md) | データの取得、見どころ、速さの目安 |
| [演算処理](docs/02_calculation.md)、[フィルタリング](docs/03_filtering.md)、[統計](docs/06_statistics.md) | 解析の使い方 |
| [読込みの設定](docs/07_import_settings.md) | テキスト、miniSEED、NetCDF の設定ファイル |
| [コードの説明](docs/04_code_overview.md)、[エージェント向けの説明](docs/05_agent_guide.md) | 開発者向け |

## ビルド

必要なものは [コードの説明の6章](docs/04_code_overview.md#6-ビルド)。Git Bash で実行する。

```bash
make win-rel          # Windows。出力は bin_win/
make linux-rel        # Linux(WSL の中で作る)。出力は bin_linux/
make test-win-rel     # ビルドと試験
make dist             # 配布する bin_win と bin_linux を作り、ライセンスを添える
```

計算部を Rust にした版は [pub_MuFTDR2R](https://github.com/hssr0111-lgtm/pub_MuFTDR2R)。

## 問い合わせと変更の提案

- 不具合の報告は Issues へ。版、OS、操作の手順、出たメッセージを書いてください。
- 質問、要望、感想は Discussions へ。
- プルリクエストは受け付けていません。直したい所があれば、Issues か Discussions で知らせてください。フォークして改変することは、ライセンスの範囲で自由です。

## ライセンス

[MIT](LICENSE)。使っている第三者のソフトウェアは [THIRD_PARTY.txt](THIRD_PARTY.txt)。
