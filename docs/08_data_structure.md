# データ構造と TMD の圧縮

MuFTDR2 が計測データをメモリとファイルにどう置くかをまとめます。TMD を読み書きする道具を作る人と、計算部を直す人のための説明です。プログラム全体の構成は[プログラムの構成](07_code_overview.md)にあります。

構造体の定義は `src/lib/HsMeas/HsTmdFormat.h` にあります。この説明と定義が違うときは、定義が正です。

## 1. 全体像

```
計測データ（CHsDataMF）
├─ ヘッダーの内容 … 開始日時、周波数、装置名、コメント
├─ チャンネルの設定（CHsScaleData）× チャンネル数
│    └─ 型、換算の係数、TAG、名称、単位、拡張情報
└─ 値。次の2つのどちらか
     ├─ 1枚の表            … 全部のチャンネルが同じ周波数で、省く欠測がない
     └─ グループ（1つ以上） … 周波数や時刻のずれごとの表。長い欠測を省ける
```

TMD ファイルには、先頭の文字（magic）で見分ける3つの版があります。

| magic | 文字コード | 値の持ち方 | 使う場面 |
|---|---|---|---|
| `TMD_MK1` | Shift_JIS | 無圧縮、NIFSQ8 | 旧版の MuFTDR と受け渡す |
| `TMD_MK2` | UTF-8 | 無圧縮、NIFSQ8 | 前に保存したファイルを読む。画面からの新しい保存では選べない |
| `TMD_MK3` | UTF-8 | BLOSC2 | MuFTDR2 の標準 |

共通の決まりは次のとおりです。

- 数値はリトルエンディアンです。構造体に隙間はありません（1 byte 境界）。
- 文字列は固定長の欄に入れ、残りを 0 で埋めます。
- 時刻は等間隔です。行ごとの時刻は持たず、開始日時と周波数から求めます。

## 2. チャンネルと値

### 2.1 型

| 番号 | 型 | 1点の大きさ | 番号 | 型 | 1点の大きさ |
|---|---|---|---|---|---|
| 0 | 符号なし 16 bit | 2 | 6 | float | 4 |
| 1 | 符号付き 16 bit | 2 | 7 | double | 8 |
| 2 | 符号なし 32 bit | 4 | 10 | 接点（8本で1組） | 1 |
| 3 | 符号付き 32 bit | 4 | 11 | 接点（16本で1組） | 2 |
| 4 | 符号なし 8 bit | 1 | 12 | 接点（32本で1組） | 4 |
| 5 | 符号付き 8 bit | 1 | 13 | 日時（32 bit の `time_t`） | 4 |
| | | | 14 | 日時（Excel の通し番号、double） | 8 |

接点は、続いた 8、16、32 チャンネルが1つの値を共有します。組の中の n 番目のチャンネルが使う bit は次のとおりです。

| 型 | bit の位置 |
|---|---|
| 10（8本） | n |
| 11（16本） | n xor 8（前半が上位の byte） |
| 12（32本） | n xor 24（最初の8本が最上位の byte） |

### 2.2 記録した値から物理量への換算

記録した値 raw を、傾き A と切片 B で物理量にします。

`値 = A × raw + B`

A と B は、チャンネル情報の6つの数から決まります。

| 場合 | A | B |
|---|---|---|
| Full - Zero と Max - Min が等しい | Slope | (Offset - Min) + Zero |
| 等しくない | Slope × (Full - Zero) / (Max - Min) | (Offset - Min) × (Full - Zero) / (Max - Min) + Zero |

考え方は2段階です。まず Slope と Offset で、記録した値を計測器の値（例: 1～5 V）にします。次に、計測器の値の Min～Max を、物理量の Zero～Full に割り当てます。

例: Slope 0.0002、Offset -1、Min 1、Max 5、Zero 0、Full 200 で、raw が 20,000 のとき、計測器の値は 0.0002 × 20,000 - 1 = 3 V、物理量は 100 です。式では A = 0.01、B = -100 なので、0.01 × 20,000 - 100 = 100 で同じになります。

例外は次の2つです。

- 日時（13、14）は換算せず、そのままの値です。
- 接点（10～12）は、bit の 0 か 1 を raw とします。

### 2.3 欠測と有効な範囲

`MinLimit < 値 < MaxLimit` の値だけが有効です。両端は含みません。範囲の外は欠測として扱い、グラフでは線を切り、計算と統計では除きます。MinLimit が MaxLimit より小さくないときは、float の全範囲とみなします。

欠測を表す専用の印はなく、範囲から外れた値を書いておきます。miniSEED では、32 bit 整数の一番小さい値か、-FLT_MAX です。

### 2.4 遅れの補正

チャンネルごとの遅れ（fDelay、秒）は、記録の位置を直すために使います。`遅れ × 周波数` の小数点以下を切り捨てたステップ数だけ、後ろの行を読みます。値そのものは動かしません。

表示できるステップ数は、前後それぞれの一番大きい遅れの分だけ、記録したステップ数より少なくなります。

### 2.5 周波数の単位

周波数は「1単位時間あたりの点の数」と、その単位の組で持ちます。60 秒周期は「1時間あたり 60」と書けます。

| 番号 | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 |
|---|---|---|---|---|---|---|---|---|
| 単位 | ナノ秒 | マイクロ秒 | ミリ秒 | 秒 | 分 | 時 | 日 | 週 |

## 3. 値の置き方

### 3.1 1枚の表

行が時刻、列がチャンネルの表を、行の順に続けて置きます。

```
        ch0  ch1  ch2 …
行 0   [ 2 ][ 4 ][ 2 ]        1行の大きさ = 全部の列の幅の合計
行 1   [ 2 ][ 4 ][ 2 ]
```

1つの時刻の全チャンネルが近くに並ぶので、多くのチャンネルを同時に扱う処理が速くなります。

### 3.2 グループ

周波数や、点の時刻のずれが違うチャンネルは、別の表（グループ）に分けます。周波数の低いチャンネルを、一番高い周波数に合わせて引き伸ばさずに済みます。

全部のグループに共通の時間軸は、一番高い周波数のグループの点です。画面の「位置」と計算は、この軸で数えます。周波数の低いグループの値は、次の点まで同じ値が続くものとして読みます。

グループの行 i が始まる位置は次の式です。

`始まり(i) = floor(ずれ + i × R / r + 0.5 + 0.000001)`

- R は共通の軸の周波数 [Hz]、r はグループの周波数 [Hz]。
- ずれは `nStartOffset [ナノ秒] × R / 10^9`。
- 位置 k の値は、`始まり(i) <= k` になる一番大きい i の行です。

例: 共通の軸が 100 Hz、グループが 20 Hz でずれがなければ、行 0 は位置 0～4、行 1 は位置 5～9 です。

### 3.3 欠測の塊を省く表（疎なグループ）

地震の観測では、起動したときだけ記録するチャンネルがあります。値のない時間が長いと、欠測の値だけでメモリもファイルも埋まります。そこで、4,096 行を1つの塊とし、全部の行が欠測の塊を持たないようにします。

```
塊       0    1    2    3    4    5
記録    有   無   無   有   有   無
持つ行  0～4095        4096～12287      ← 有る塊だけを詰めて置く
```

- 塊ごとの有無は bit で持ちます。
- 省いた塊を読むと、「欠測の1行」の内容が返ります。
- 値を書き換える処理では、先に全部の塊を持つ形に広げます。広げる前に、必要なメモリの大きさを確かめます。

miniSEED では、省くことで 1 MiB 以上、かつ 1割以上小さくなるときだけ、この形にします。

### 3.4 メモリの中のクラス

| クラス | 役割 |
|---|---|
| `CHsDataMF` | 計測データ全体。`m_abData` が1枚の表、`m_aGroup` がグループ |
| `CHsDataGroup` | 1つのグループ。`m_abData` が値、`m_anChunk` が塊から格納した行への対応 |
| `CHsScaleData` | 1チャンネルの設定。換算の A と B を先に計算して持つ |
| `CHsExtInfo` | 1チャンネルの拡張情報 |

どの置き方でも同じように使えるように、読み書きは次の関数を通します。

| 使い方 | 関数 |
|---|---|
| 1点を読む、書く | `GetData`、`SetData` |
| 続けて読む | `ReadValues` |
| グループの行と位置を変換する | `RowAt`、`RowStart`、`RowFrom` |
| 省いた塊をまとめて飛ばす | `GetBlankRun` |
| 書き換えの前に、省いた塊を広げる | `MakeDense` |
| グループをやめて1枚の表にする | `ExpandGroups` |

## 4. TMD_MK1 と TMD_MK2

```
[ヘッダー 634 byte][チャンネル情報 260 byte × チャンネル数][値]
```

### 4.1 ヘッダー（HSS_TMD_HEADER、634 byte）

| 位置 | 名前 | 型 | 内容 |
|---|---|---|---|
| 0 | szMagic | char[8] | `TMD_MK1` か `TMD_MK2` |
| 8 | nType | int32 | 圧縮。0:無圧縮、1:NIFSQ8 |
| 12 | fSmpRate | float | 周波数の値 |
| 16 | cSmpRateType | int8 | 周波数の単位 |
| 17 | dwChNum | uint32 | チャンネル数 |
| 21 | dwStepNum | uint32 | ステップ数 |
| 25 | dwStepSize | uint32 | 1行の大きさ [byte] |
| 29 | dwDataSize | uint32 | 値の大きさ [byte]。読むときは使わない |
| 33 | szTime | char[20] | 開始日時 `YYYY/MM/DD-hh:mm:ss` |
| 53 | szDeviceName | char[65] | 装置名 |
| 118 | szzComment | char[4][129] | コメント4行 |

### 4.2 チャンネル情報（HSS_TMD_DATAINFO、260 byte）

| 位置 | 名前 | 型 | 内容 |
|---|---|---|---|
| 0 | szDeviceName | char[33] | 計測器の名前 |
| 33 | szTagName | char[33] | TAG |
| 66 | szDataName | char[65] | データの名称 |
| 131 | szUnit | char[17] | 物理量の単位 |
| 148 | szMeasUnit | char[9] | 計測器の値の単位 |
| 157 | szReserve1 | char[41] | 予約 |
| 198 | cDataType | int8 | 型（2.1節） |
| 199 | fSlope、fOffset | float × 2 | 記録した値から計測器の値への換算 |
| 207 | fMin、fMax | float × 2 | 計測器の値の範囲 |
| 215 | fZero、fFull | float × 2 | 物理量の範囲 |
| 223 | cDigit | int8 | 小数点以下の桁数。-1 は指定なし |
| 224 | fDelay | float | 遅れ [秒] |
| 228 | fFilter | float | フィルターの値 |
| 232 | fMinLimit、fMaxLimit | float × 2 | 有効な範囲 |
| 240 | szReserve2 | char[20] | 予約 |

### 4.3 無圧縮の値

3.1節の表をそのまま置きます。読むときのステップ数は、ヘッダーの値と、ファイルの大きさから求めた値の小さいほうです。ヘッダーが 0 なら、ファイルの大きさから求めます。後ろに余った byte は読みません。

## 5. TMD_MK3

```
[ヘッダー 2,560 byte]
[チャンネル情報 768 byte + 拡張情報] × チャンネル数
[データ部]
```

TMD_MK3 は、文字の欄を広くし、周波数を double にし、CRC で壊れたファイルを見分けられるようにした版です。

### 5.1 ヘッダー（HSS_TMD3_HEADER、2,560 byte）

| 位置 | 名前 | 型 | 内容 |
|---|---|---|---|
| 0 | szMagic | char[8] | `TMD_MK3` |
| 8 | wVersion | uint16 | 1 |
| 10 | wHeaderSize | uint16 | ヘッダーの大きさ。2560 |
| 12 | wChannelSize | uint16 | チャンネル1つ分の大きさ。768 以上 |
| 14 | wReserved | uint16 | 予約 |
| 16 | nCompress | int32 | 2（BLOSC2）だけ |
| 20 | dwChNum | uint32 | チャンネル数 |
| 24 | qwSteps | uint64 | 共通の時間軸のステップ数 |
| 32 | dSmpRate | double | 周波数の値 |
| 40 | cSmpRateType | int8 | 周波数の単位 |
| 41 | ucReserved | uint8[7] | 予約 |
| 48 | qwStepSize | uint64 | 全部の列の幅の合計 [byte] |
| 56 | szTime | char[32] | 開始日時 |
| 88 | szDeviceName | char[256] | 装置名 |
| 344 | szzComment | char[4][512] | コメント4行 |
| 2392 | dwReserved | uint32[41] | 予約 |
| 2556 | dwCrc32 | uint32 | ヘッダーと全チャンネルの CRC-32。この欄は 0 として計算する |

`wHeaderSize` と `wChannelSize` が知っている大きさより大きければ、余りを読み飛ばします。後から項目を足しても、前の版で開けるようにするためです。`wVersion` が 1 より大きいファイルは「この版では開けません」と知らせます。

### 5.2 チャンネル情報（HSS_TMD3_CHANNEL、768 byte）

| 位置 | 名前 | 型 | 位置 | 名前 | 型 |
|---|---|---|---|---|---|
| 0 | szDeviceName | char[128] | 666 | fZero、fFull | float × 2 |
| 128 | szTagName | char[128] | 674 | cDigit | int8 |
| 256 | szDataName | char[256] | 675 | fDelay | float |
| 512 | szUnit | char[64] | 679 | fFilter | float |
| 576 | szMeasUnit | char[32] | 683 | fMinLimit、fMaxLimit | float × 2 |
| 608 | szReserve1 | char[41] | 691 | szReserve2 | char[20] |
| 649 | cDataType | int8 | 711 | ucReserved | uint8[57] |
| 650 | fSlope、fOffset | float × 2 | | | |
| 658 | fMin、fMax | float × 2 | | | |

内容は 4.2節と同じです。文字の欄は、TMD_MK1 の欄に入る Shift_JIS の文字列なら、UTF-8 にしても必ず入る大きさです。

### 5.3 拡張情報

チャンネル情報の 768 byte の後ろに、名前と値の組を置けます。観測点の緯度や経度などに使います。画面での見方と名前の一覧は[ユーザーガイド](01_user_guide.md#拡張情報)にあります。

```
[uint32 領域の大きさ（この4 byte を含む）]
[uint8 型][uint8 名前の長さ][uint16 値の長さ][名前][値]
[uint8 型][uint8 名前の長さ][uint16 値の長さ][名前][値]
…
```

| 型 | 値 |
|---|---|
| 1 | 実数（double、8 byte） |
| 2 | 整数（int64、8 byte） |
| 3 | 文字列（UTF-8、4,095 byte まで。終わりの 0 はない） |

- 名前は英数字と `_` の 1～31 文字です。大文字と小文字を区別しません。
- `wChannelSize` は、768 に、一番大きい領域を 16 の倍数に切り上げた値を足したものです。どのチャンネルにも拡張情報がなければ 768 です。
- 知らない型の項目は、読んだ内容のまま持ち、保存するときに書き戻します。

## 6. BLOSC2 のデータ部

TMD_MK3 のデータ部は、次の順に隙間なく並びます。

```
[データ部のヘッダー 64 byte]
[グループの表   64 byte × グループ数]
[列の表          8 byte × 列数]
[省いた塊の表   疎なグループの分だけ]
[索引           24 byte × 圧縮した塊の数]
[圧縮した塊] [圧縮した塊] …
```

この中の位置は、データ部の先頭（`wHeaderSize + wChannelSize × チャンネル数`）から数えます。

### 6.1 データ部のヘッダー（HSS_TMD_BLOCK_HEADER、64 byte）

| 位置 | 名前 | 型 | 内容 |
|---|---|---|---|
| 0 | szMagic | char[4] | `HSB2` |
| 4 | wVersion | uint16 | 2。TMD_MK1 と TMD_MK2 に BLOSC2 を入れた古いファイルは 1 |
| 6 | wHeaderSize | uint16 | 64 |
| 8 | dwGroups | uint32 | グループの数。1枚の表なら 1 |
| 12 | dwColumns | uint32 | 列の数の合計 |
| 16 | dwIndexCount | uint32 | 圧縮した塊の数 |
| 20 | dwCrc32 | uint32 | データ部の先頭から索引の終わりまでの CRC-32。この欄は 0 として計算する |
| 24 | wGroupSize、wColumnSize、wIndexSize | uint16 × 3 | それぞれの表の1行の大きさ |
| 30 | wReserved | uint16 | 予約 |
| 32 | qwSparseSize | uint64 | 省いた塊の表の大きさ [byte] |
| 40 | dwSparseRows | uint32 | 省く単位の行数。4096 |
| 44 | dwReserved | uint32[5] | 予約 |

24 以降の欄は、版 1 では使いません。

### 6.2 グループの表（HSS_TMD_BLOCK_GROUP、64 byte）

| 位置 | 名前 | 型 | 内容 |
|---|---|---|---|
| 0 | qwSteps | uint64 | 行数。省いた塊の行も数える |
| 8 | nStartOffset | int64 | 開始日時からのずれ [ナノ秒] |
| 16 | dSmpRate | double | 周波数の値 |
| 24 | cSmpRateType | int8 | 周波数の単位 |
| 25 | ucSparse | uint8 | 1:欠測の塊を省いた表 |
| 26 | ucReserved | uint8[2] | 予約 |
| 28 | dwColumns | uint32 | 列の数 |
| 32 | dwStepSize | uint32 | 1行の大きさ [byte] |
| 36 | dwBlockRows | uint32 | 1回に圧縮する行数。普通は 65,536 |
| 40 | dwChunks | uint32 | 持っている塊の数（疎なグループだけ） |
| 44 | dwReserved | uint32[5] | 予約 |

### 6.3 列の表（HSS_TMD_BLOCK_COLUMN、8 byte）

| 位置 | 名前 | 型 | 内容 |
|---|---|---|---|
| 0 | ucWidth | uint8 | 1点の大きさ。1、2、4、8 |
| 1 | ucValidBits | uint8 | 記録計の有効な bit 数。0 は不明 |
| 2 | wGroup | uint16 | グループの番号 |
| 4 | dwReserved | uint32 | グループが2つ以上のとき、この列の最初のチャンネルの番号 |

接点は 8、16、32 チャンネルで1列です。列はグループの順に並びます。チャンネル情報は元の順のままなので、グループが2つ以上のときは、この番号で対応を取ります。

### 6.4 省いた塊の表

疎なグループごとに、次の2つを続けて置きます。

1. 塊ごとの有無。1つの塊に 1 bit で、下位の bit から使います。1 が「有る」です。大きさは `ceil(塊の数 / 8)` byte。
2. 欠測の1行。`dwStepSize` byte。

塊の数は `ceil(qwSteps / 4096)` です。圧縮するのは、有る塊の行だけを詰めた表です。

### 6.5 索引（HSS_TMD_BLOCK_INDEX、24 byte）

| 位置 | 名前 | 型 | 内容 |
|---|---|---|---|
| 0 | qwOffset | uint64 | 圧縮した塊の位置 |
| 8 | dwSize | uint32 | 圧縮した大きさ [byte] |
| 12 | dwCrc32 | uint32 | 圧縮した塊の CRC-32 |
| 16 | ucFilter | uint8 | 前処理。0:なし、1:1次差分、2:2次差分 |
| 17 | ucReserved | uint8[7] | 予約 |

並ぶ順は、グループ → 行のまとまり → 列です。ある時刻の範囲だけ、またはあるチャンネルだけを、ほかを展開せずに取り出せます。

```
グループ0  行 0～65535       列0 列1 列2
           行 65536～131071  列0 列1 列2
グループ1  行 0～65535       列0
```

### 6.6 実際の値の例

[見本](sample/sample.csv)（5チャンネル、1秒周期、1,800 ステップ）を保存したファイルは 15,198 byte です。先頭の 48 byte は次のようになります。

```
54 4d 44 5f 4d 4b 33 00   "TMD_MK3"
01 00                     版 1
00 0a                     ヘッダー 2560
00 03                     チャンネル1つ分 768
00 00
02 00 00 00               圧縮 2（BLOSC2）
05 00 00 00               5 チャンネル
08 07 00 00 00 00 00 00   1800 ステップ
00 00 00 00 00 00 4e 40   周波数 60.0
04                        単位 4（分）。1分あたり 60 点 = 1秒周期
00 00 00 00 00 00 00
```

データ部は 2560 + 768 × 5 = 6400 から始まります。索引は次のとおりです。

| 列 | 位置 | 大きさ [byte] | 元の大きさ [byte] | 前処理 |
|---|---:|---:|---:|---|
| 0 | 288 | 132 | 7,200 | 2次差分 |
| 1 | 420 | 3,796 | 7,200 | 2次差分 |
| 2 | 4,216 | 2,337 | 7,200 | 1次差分 |
| 3 | 6,553 | 2,062 | 7,200 | 1次差分 |
| 4 | 8,615 | 183 | 7,200 | 1次差分 |

列 0 は一定の間隔で進む値なので、2次差分がほとんど 0 になり、小さくなります。

## 7. BLOSC2 の圧縮の手順

1列の 65,536 行を1つの単位にして、次の順に処理します。

```
値の列 → 列だけを抜き出す → 前処理（差分とジグザグ）→ byte ごとに並べ替え → ZSTD
```

### 7.1 列を抜き出す

同じチャンネルの値を続けて並べます。続けて並ぶ値は似ているので、縮みやすくなります。

### 7.2 前処理

隣との差を取ると、ゆっくり変わる値は小さい数になります。

| 前処理 | 計算 | 合う値 |
|---|---|---|
| なし | そのまま | 不規則な値、float |
| 1次差分 | d[i] = x[i] - x[i-1] | ゆっくり変わる値 |
| 2次差分 | 1次差分の差分 | 一定の割合で変わる値、滑らかな波 |

- 差分は、符号なし整数の引き算です。あふれた桁は捨てるので、必ず元に戻せます。
- 最初の値の1つ前は 0 とします。
- float と double も、同じ大きさの整数とみなして扱います。

差分の後で、符号を一番下の bit に移します（ジグザグ）。小さい負の数も小さい正の数になります。

`z = (d << 1) xor (d >> (n - 1))`　（n は bit 数。右シフトは符号付き）

| d | 0 | -1 | 1 | -2 | 2 |
|---|---|---|---|---|---|
| z | 0 | 1 | 2 | 3 | 4 |

「なし」のときは、ジグザグも行いません。

3つのうちどれを使うかは、単位ごとに選びます。2,048 行ごとに先頭の 128 行を調べ、ジグザグ後の値の有効な bit 数の合計が一番小さいものにします。同じなら番号の小さいほうです。

### 7.3 並べ替えと ZSTD

Blosc2 の SHUFFLE で、各値の1番目の byte だけ、2番目の byte だけ、と並べ直します。前処理の後は上位の byte が 0 ばかりになるので、同じ byte が長く続きます。それを ZSTD のレベル 1 で圧縮します。

### 7.4 単位の大きさと並列化

- 行数は 65,536 です。1行が大きく、まとまりが 192 MB を超えるときは、超えなくなるまで半分にします（下限 1,024）。読む側は 1,048,576 行までを受け付けます。
- 単位は互いに独立しているので、複数のスレッドで圧縮、展開します。
- スレッド数を変えても、できるファイルは同じです。

### 7.5 書き込む順

圧縮した大きさは、終わるまで分かりません。先に表の場所を空けて塊を書き、最後に先頭へ戻って表を書きます。書くのは別の名前のファイルで、終わってから元のファイルと入れ替えます。

## 8. BLOSC2 の読み取りの例

Python で TMD_MK3 の全部の列を読む例です。`pip install blosc2 numpy` が要ります。本体の道具ではなく、形式を説明するためのものです。

```python
import struct
import zlib
import blosc2
import numpy as np

DTYPE = {0: "<u2", 1: "<i2", 2: "<u4", 3: "<i4", 4: "u1", 5: "i1", 6: "<f4", 7: "<f8",
         10: "u1", 11: "<u2", 12: "<u4", 13: "<u4", 14: "<f8"}
BITS = {10: 8, 11: 16, 12: 32}      # 接点は、この本数のチャンネルで1列
WIDTH = {1: "u1", 2: "<u2", 4: "<u4", 8: "<u8"}


def text(b):
    return b.split(b"\0")[0].decode("utf-8")


def undo(raw, width, kind):         # 前処理を戻す
    z = np.frombuffer(raw, WIDTH[width])
    if kind == 0:
        return z
    one = z.dtype.type(1)
    d = (z >> one) ^ (0 - (z & one)).astype(z.dtype)            # ジグザグの逆
    for _ in range(kind):                                       # 1次差分は1回、2次差分は2回足し込む
        d = np.cumsum(d, dtype=z.dtype)
    return d


def read(path):
    f = open(path, "rb").read()
    assert f[:7] == b"TMD_MK3"
    version, header_size, channel_size = struct.unpack_from("<3H", f, 8)
    channels, steps, rate, unit = struct.unpack_from("<IQdb", f, 20)
    top = header_size + channels * channel_size                 # データ部の始まり
    lead = bytearray(f[:top])
    crc = struct.unpack_from("<I", lead, 2556)[0]
    lead[2556:2560] = bytes(4)
    assert version == 1 and zlib.crc32(lead) == crc

    # チャンネル情報
    info = []
    for c in range(channels):
        p = header_size + c * channel_size
        kind = f[p + 649]
        slope, offset, mn, mx, zero, full = struct.unpack_from("<6f", f, p + 650)
        k = 1.0 if full - zero == mx - mn else (full - zero) / (mx - mn)
        info.append(dict(tag=text(f[p + 128:p + 256]), kind=kind, a=slope * k, b=(offset - mn) * k + zero))

    # データ部の表
    d = f[top:]
    _, ver, hs, groups, columns, entries, _, gs, cs, xs, _, sparse_size = struct.unpack_from("<4s2H4I4HQ", d, 0)
    assert d[:4] == b"HSB2" and ver == 2
    p_col = hs + groups * gs
    p_sparse = p_col + columns * cs
    p_index = p_sparse + sparse_size
    col = [struct.unpack_from("<BBHI", d, p_col + i * cs) for i in range(columns)]
    first = 0                                                   # 全体の中の、列の番号
    out = []
    for g in range(groups):
        rows, shift, grate, gunit, sparse, ncol, width, block, chunks = \
            struct.unpack_from("<QqdbB2x4I", d, hs + g * gs)
        held = None
        stored = rows
        if sparse:                                              # 持っている塊のビット列と、欠測の1行
            n = (rows + 4095) // 4096
            bits = np.frombuffer(d, "u1", (n + 7) // 8, p_sparse)
            held = np.unpackbits(bits, bitorder="little")[:n].astype(bool)
            blank = d[p_sparse + (n + 7) // 8:][:width]
            p_sparse += (n + 7) // 8 + width
            stored = int(np.minimum(4096, rows - np.arange(n) * 4096)[held].sum())
        blocks = (stored + block - 1) // block
        x = 0
        for i in range(ncol):
            w = col[first + i][0]
            part = []
            for b in range(blocks):
                pos, size, crc, kind = struct.unpack_from("<QIIB", d, p_index + (b * ncol + i) * xs)
                z = d[pos:pos + size]
                assert zlib.crc32(z) == crc
                part.append(undo(blosc2.decompress2(z), w, kind))
            v = np.concatenate(part)
            if sparse:
                full = np.full(rows, np.frombuffer(blank[x:x + w], WIDTH[w])[0], WIDTH[w])
                full[np.repeat(held, 4096)[:rows]] = v
                v = full
            out.append((g, shift, grate, gunit, col[first + i][3], v))
            x += w
        first += ncol
        p_index += blocks * ncol * xs
    return dict(rate=rate, unit=unit, steps=steps, info=info, groups=groups, columns=out)
```

`columns` の1つは（グループ、ずれ、周波数、単位、最初のチャンネルの番号、値）です。値は符号なし整数のまま返すので、型に合わせて読み替え、`a × 値 + b` で物理量にします。

```python
import numpy as np

t = read("sample.tmd")
q = t["info"][0]
raw = t["columns"][0][5].view(DTYPE[q["kind"]])     # グループが1つで接点がないとき、列の番号 = チャンネルの番号
print(q["tag"], (q["a"] * raw + q["b"])[:5])
```

この例で読んだ値は、本体で読んだ値と比べて確かめました（グループのないもの、周波数の混じるもの、長い欠測を省いたものの3つ。合わせて 9,200 点）。

## 9. NIFSQ8

旧版の MuFTDR と同じ圧縮です。奥村晴彦さんの NIFSqueeze を元にしています。旧版が書くファイルと同じ byte 列になります。

`[ヘッダー][チャンネル情報][圧縮した 16 bit の並び]`

圧縮した部分は、次の順の 16 bit の値です。

| 順 | 内容 |
|---|---|
| 1 | 0xE0E1（印。byte の順を見分ける） |
| 2 | 0x0A00 |
| 3 | 8（方式の番号） |
| 4 | 1ステップの 16 bit の値の数 |
| 5～ | 符号を詰めたもの。上位の bit から使う |

圧縮のしかたは次のとおりです。

1. 1ステップを 16 bit ずつに分け、それぞれを1つの列として扱います。
2. 列ごとに、1次、2次、3次の差分のうち、直前の 16 ステップで絶対値の合計が一番小さかったものを使います。
3. その合計の大きさに合わせて、32 種類の符号の表から1つを選びます。
4. 差分の bit 数を表の符号で書き、続けて差分の値を書きます。
5. 合計が大きすぎる所は、16 bit の値をそのまま書きます。
6. 最後に、終わりの符号を書きます。

差分の次数も表も、前の値から決まるのでファイルには書きません。読む側は同じ計算をたどって戻します。

| | NIFSQ8 | BLOSC2 |
|---|---|---|
| 途中から読む | できない。先頭から順に戻す | できる。索引で塊を選ぶ |
| 並列化 | できない | できる |
| 1ステップの大きさ | 4,096 byte まで、偶数だけ | 制限は実質ない |
| 32 bit や float の値 | 16 bit に分けるので、縮みにくい | 1つの値として扱う |
| 壊れた所の検出 | なし | CRC-32 |
| 旧版の MuFTDR | 読める | 読めない |

## 10. 壊れたファイルと途切れたファイル

| 状態 | 動作 |
|---|---|
| ヘッダーか表の CRC が合わない | 壊れたファイルとして開かない |
| 圧縮した塊の CRC が合わない、展開できない | 同じ |
| 塊が、自分の書く形（前処理、並べ替え、ZSTD、大きさ）と違う | 同じ |
| 途中で切れている | 全部の列がそろう行のまとまりまでを読み、途切れていることを知らせる |
| 途中で切れていて、値の1つもないグループがある | 開かない |
| 版が新しい | 「この版では開けません」と知らせる |
| メモリが足りない | 読むのをやめる。前に開いたデータは残る |

TMD_MK1 と TMD_MK2 の無圧縮と NIFSQ8 には CRC がないので、値が壊れていても分かりません。

## 11. 版と互換

| 書いたもの | 旧版の MuFTDR | MuFTDR2 0.3.6 まで | 0.3.7 から |
|---|---|---|---|
| TMD_MK1（無圧縮、NIFSQ8） | 読める | 読める | 読める |
| TMD_MK2（無圧縮、NIFSQ8） | 読めない | 読める | 読める |
| TMD_MK3（BLOSC2） | 読めない | 読めない | 読める |

- 拡張情報は 0.3.9 で加えました。0.3.7 と 0.3.8 は、拡張情報を読み飛ばして開きます。その版で保存し直すと、拡張情報はなくなります。
- TMD_MK1 に保存すると、Shift_JIS にない文字と、欄に入らない文字が失われます。保存の前に、失われるものを表示します。
- 間引きをせずに BLOSC2 で保存すると、グループはそのまま残ります。ほかの保存では、1枚の表に引き伸ばします。

## 12. プラグインが返すイメージ

読込みのプラグインは、TMD と同じ並びのデータをメモリの上に作って返します。ファイルには書きません。

| nType | 並び |
|---|---|
| 0 | TMD_MK1 の無圧縮と同じ（4章） |
| 3 | `[ヘッダー][チャンネル情報][データ部のヘッダー][グループの表][列の表][省いた塊の表][グループごとの値]`。値は圧縮せず、索引はない |

拡張情報は、5.3節の領域をチャンネルの順に並べ、イメージとは別に渡します。境界の版と関数は `src/import/HsImportPlugin.h` にあります。

| 境界の版 | 加わったもの |
|---|---|
| 1 | 1枚の表のイメージ |
| 2 | グループ |
| 3 | 欠測の塊を省いたグループ |
| 4 | 拡張情報 |

本体は、版 1 からのプラグインを読み込めます。

## 13. 定数の一覧

| 項目 | 値 | 定義 |
|---|---:|---|
| BLOSC2 の1単位の行数 | 65,536 | `src/lib/HsMeas/HsBlosc2.cpp` |
| 省く欠測の塊の行数 | 4,096 | `HS_SPARSE_ROWS` |
| 拡張情報の名前 | 31 文字まで | `src/lib/HsMeas/HsExtInfo.h` |
| 拡張情報の文字列 | 4,095 byte まで | 同じ |

