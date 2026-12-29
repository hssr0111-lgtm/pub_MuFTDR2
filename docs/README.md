# MuFTDR2 の文書

MuFTDR2 は、計測器やセンサーの時系列データを、グラフと表で見て、計算、フィルター、統計で解析するアプリケーション。Windows と Linux で動く。

この文書は、版 0.3.1 の内容。

| 文書 | 内容 | 読む人 |
|---|---|---|
| [01_user_guide.md](01_user_guide.md) | 機能の説明と操作 | 利用者 |
| [02_calculation.md](02_calculation.md) | 演算処理: 計算式の書き方、設定、関数の一覧 | 利用者 |
| [03_filtering.md](03_filtering.md) | フィルタリング: 種類、選び方、計算の方法 | 利用者 |
| [06_statistics.md](06_statistics.md) | 統計、複数区間解析、積算、2次元頻度 | 利用者 |
| [07_import_settings.md](07_import_settings.md) | 読込みの設定ファイル: MF_TXT、MSEED、NETCDF | 利用者 |
| [08_try_earthquake.md](08_try_earthquake.md) | 公開されている地震の波形で、大きなデータの表示と解析を試す | 利用者 |
| [04_code_overview.md](04_code_overview.md) | ソースの構成、データの流れ、ビルド、試験 | 開発者 |
| [05_agent_guide.md](05_agent_guide.md) | 作業の決まり、変えてはいけないこと、変更の手順 | コーディングエージェント、開発者 |

[sample/](sample) に、説明で使う見本のデータと設定がある。

| ファイル | 内容 |
|---|---|
| `sample.csv` | 1秒周期、30分の気温、湿度、流量、運転状態（合成したデータ） |
| `MF_TXT.cfg` | `sample.csv` を読む設定 |
| `sample.cfg` | グラフ表示設定 |
| `eq_2026_hokkaido.cfg`、`eq_2011_tohoku.cfg` | 地震の波形のグラフ表示設定（[08](08_try_earthquake.md)） |
| `sample.fcf` | 演算処理設定 |
| `sample.mcc` | 複数区間解析条件 |
| `sample.idc` | 積算条件 |

