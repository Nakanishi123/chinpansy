# つようら王11miniを使う・やねうら王と比べる

> 以下の設定手順は現行版でも使える。測定値と改善候補は初期版（`74c53e5`）の記録。
> 高速化後の結果は[探索の高速化と対局比較](search-performance.md)を参照。

**同じ11miniで、静的評価の内部値は照合可能な延べ1,019局面で全て一致した。
一方、WASMで1手100ミリ秒の対局はChinpansyの0勝10敗だった。**
評価関数の互換性と、制限時間内に良い手を探せるかは別の問題である。
今回は小規模な比較で、レーティングや人間に対する勝率は推定しない。

## 対局を始める

リポジトリ直下で `just mini-test` を実行する。justを使わない場合は以下と同じ。

```sh
cmake -P tools/fetch-mini.cmake
cmake --preset release -DBUILD_TESTING=ON -DCHINPANSY_MINI_DIR="$PWD/build/eval"
cmake --build --preset release
ctest --preset release
```

[配布記事](https://yaneurao.fanbox.cc/posts/12761272)の**11mini**（microではない）を使う。
[取得スクリプト](../tools/fetch-mini.cmake)は配布アーカイブと取り出した2ファイルをSHA-256で照合する。
取得先は `build/eval`。既存の重みは上書きしない。重みの再配布には[MITの表示](11mini-LICENSE.txt)を添える。
通常のビルドは重みを取得しない。実データ試験を無効に戻すには同じプリセットで
`-DCHINPANSY_MINI_DIR=` を指定して再構成する。

USI対応GUIに `build/release/usi/chinpansy-usi` を登録し、
**Policy = Mini**、**EvalDir = `build/eval` の絶対パス**にする。Linuxで端末から試す場合は、
リポジトリ直下で実行ファイルを起動し、次を順に入力する。

```text
usi
setoption name Policy value Mini
setoption name EvalDir value build/eval
isready
usinewgame
position startpos
eval
go movetime 100
```

初期局面の `eval` は手番視点で **39（内部値）、43 cp**。探索後の `score cp` とは異なる。
`bestmove` を受け取ってから次の局面または `quit` を送る。読み込みに失敗すると
`info string error` が出る。自動的に別のCPUに切り替わることはない。
既定のBeginnerは従来どおり評価関数・先読みを使わない。

- ネイティブ版は1探索スレッド。`go depth`、`go nodes`、`go movetime`、残り時間・秒読み・加算、
  `stop` に対応する。時間指定は目標であり、OSスケジューリングなどの遅延はあり得る。
  `go` 単独は1秒。時間切れでは最後に完了した深さの結果を使い、
  1回も完了しなければ合法手を返す（`depth 0`、評価値なし）。`pv` は現状先頭の1手のみ。
- 検証用WASM版はNode.js上の同期呼び出し。探索中に次のUSIコマンドを処理できないため、
  `infinite` と `ponder` は100msで探索を切り、応答だけを保留する。
  ブラウザ向けの非同期APIではない。
- C++からは[Mini](../core/include/chinpansy/mini.hpp)に2ファイルのバイト列を渡す。
  `Mini::load` はヘッダー、圧縮列、層、進行度データを検査し、成功時だけモデルを返す。
  [search](../core/include/chinpansy/search.hpp)には履歴を含む対局、モデル、制限、停止フラグを渡す。
  呼び出し元の局面は変えない。重みは読み取り専用で共有し、探索経路ごとに差分状態を持つ。
  同じ対局で繰り返し探索するときは `Searcher` をモデルごとに作り、`run` を呼ぶ。
  次の対局を始める前に `new_game` で置換表と手の履歴評価を消去する。

## 測定条件（2026-12-19）

| 項目 | 条件 |
| --- | --- |
| 実行環境 | Linux、AMD Ryzen 7 7800X3D、Node.js 24.19.0。Intel N100・スマートフォンの値ではない |
| Chinpansy | v0.1.0に11miniを追加した開発版。[探索・推論](../core/src/)はコミット `e3d78b4`。Emscripten 7.0.5、Release、`-msimd128` |
| 比較対象 | YaneuraOu SFNN 10.00beta 32WASM、4096用。手元のAhoShogi検証環境のビルド済みモジュールを独立プロセスで使用 |
| モデル | 両者とも `SFNN_ka2_4096_8_64_progress8`（epoch0010、2026-10-03版）、同じ `nn.bin` と `progress.bin`、FV_SCALE 24 |
| 条件 | 各1探索スレッド、置換表16MiB、定跡なし、`go movetime 100`。同じマシンで交互に探索 |
| やねうら王の時刻設定 | NetworkDelay・NetworkDelay2は0、MinimumThinkingTimeは1、RoundUpToFullSecondはfalse |
| 局面 | [比較スクリプト](../tools/compare.py)の固定10局面を各1回。対局は先頭5局面を先後交換し、開始手順を含めて160手で打ち切り |

配布のWindows版V990DEVはWine上でUSI開始前に `std::out_of_range` となったため、
ネイティブ対WASMの混在を避けて**両方をWASM**で測った。やねうら王のソースは参照していない。
同じ実行環境でもビルドオプション、ノードの数え方、深さの定義までは同一と保証できない。

### 評価値と探索

手順 `7g7f 3c3d 2g2f 8c8d 8h2b+ 3a2b B*4e` と、固定シードの自己対局4局について
開始局面から全手順を照合した。重複を含む延べ1,085局面のうち、やねうら王が
`none (in check)` を返した66局面は除外。残る**1,019件で内部値が一致**した。
着手・巻き戻しと全再計算の比較は[実データ試験](../tests/mini.cpp)でも行う。

| 固定10局面 | Chinpansy | やねうら王 |
| --- | ---: | ---: |
| NPS中央値（各エンジンの報告値） | 78,305 | 228,751 |
| 探索ノード数中央値 | 7,830.5 | 23,097.5 |
| 報告深さの中央値（範囲） | 3（3–4） | 13（11–15） |
| go送信からbestmove受信までの中央値 | 100.16 ms | 102.52 ms |

固定10局面でも静的評価は10件とも同じだが、選んだ手の一致は1件だけ。
NPSの中央値の比は約34%。対局を増やさずに固定10局面だけ再測定したところ、
NPSは75,880対244,434.5、深さは再び3対13だった。NPSの比をそのまま棋力差とはみなさない。

| 局面番号 | 内部値 | Chinpansyの手 / 深さ / NPS | やねうら王の手 / 深さ / NPS |
| ---: | ---: | --- | --- |
| 1 | 39 | `6i7h` / 4 / 73,010 | `2g2f` / 13 / 213,554 |
| 2 | -87 | `2b8h+` / 3 / 69,600 | `4a3b` / 11 / 235,110 |
| 3 | 46 | `1g1f` / 3 / 70,520 | `3g3f` / 13 / 222,392 |
| 4 | -29 | `1g1f` / 3 / 75,570 | `1g1f` / 13 / 278,270 |
| 5 | -24 | `4a3a` / 4 / 83,930 | `1c1d` / 13 / 235,730 |
| 6 | -51 | `7i6h` / 3 / 77,320 | `6g6f` / 12 / 255,480 |
| 7 | -8 | `3i3h` / 3 / 81,050 | `5i4h` / 12 / 205,267 |
| 8 | -207 | `2g2f` / 4 / 82,050 | `3i4h` / 14 / 237,280 |
| 9 | -82 | `4a3b` / 4 / 84,750 | `8c8d` / 15 / 220,352 |
| 10 | -62 | `9c9d` / 3 / 79,290 | `8c8d` / 14 / 209,782 |

### 対局結果

[全10局のUSI棋譜](11mini-games.usi)は表の上から順に、各組でChinpansyが先手、後手の順。
全着手を[Game](../core/src/game.cpp)で再生し、最終局面の詰みと勝者を確認した。
不正な着手、手数上限、千日手、モデル読み込みエラーによる敗戦はなかった。

| 開始局面 | 開始手順の手数 | Chinpansy先手 | Chinpansy後手 |
| --- | ---: | ---: | ---: |
| 1 平手 | 0 | 122手で負け | 85手で負け |
| 2 | 9 | 62手で負け | 59手で負け |
| 3 | 16 | 68手で負け | 93手で負け |
| 4 | 12 | 80手で負け | 77手で負け |
| 5 | 13 | 110手で負け | 73手で負け |

Chinpansyが実際に指した362手のうち1手（第1局113手目）は100msで深さ1が完了せず、
初期候補の合法手を返した。残り361手では反復が少なくとも1回完了した。

## 初期版のコードから分かった改善候補

[分解計測](../tools/mini-bench.cpp)では、初期局面からの合法手30通りを100周して
1手当たりの平均時間を求め、これを5回繰り返した中央値を記載した。モデル読み込みは計測外。
ネイティブはGCC 15.2、Release（`-O3`、`-march=native` なし）。
各行は独立した計測で、探索全体のプロファイルや構成比ではない。

| Chinpansyの処理 | ネイティブ | WASM |
| --- | ---: | ---: |
| 1手後の盤面から全再計算 | 37.85 µs | 41.34 µs |
| 特徴量の差分更新＋評価＋巻き戻し | 14.67 µs | 9.31 µs |
| 初期局面の蓄積済み特徴量からの評価のみ | 6.21 µs | 5.43 µs |
| 対局の着手＋巻き戻し（合法手再生成を含む） | 1.44 µs | 1.91 µs |

1. **短時間でも有力な手を先に読む。** [探索](../core/src/search.cpp)は反復深化、αβ、PVS、
   置換表の手・駒取り・成りの順序付けが中心。静止探索は基本4手までで、王手中は回避手を読む。
   置換表の得点は千日手の誤判定を避けるため同じ経路に限定し、探索ごとに表を作り直す。
   まず手の順序付けや静止探索のノード数を調べ、履歴ヒューリスティック、交換評価、遅い手の削減を
   個別に比較する。深さ0の発生と同一時間の対局成績も追う。
2. **評価コストを下げる。** [評価器](../core/src/mini.cpp)は両視点各4,096要素の加算値を
   差分更新しており、WASMでは全再計算に比べて約4.4倍速い。一方で、進行度は評価ごとに
   盤上・持ち駒の特徴を列挙し直し、出力層は密な積和を行う。差分化やベクトル化の候補だが、
   先に評価値の一致を再検証する必要がある。
3. **探索用の盤面操作を軽くする。** [着手と巻き戻し](../core/src/game.cpp)の両方で
   [全合法手](../core/src/rules.cpp)を作り直し、探索でも候補を別の配列にコピーして並べ替えている。
   親局面の手リスト再利用と探索用バッファの再利用を検討する。

これらは自作側の計測と実装に基づく候補で、相手側の実装や各変更の棋力改善幅を断定するものではない。

## 再現手順

`just mini-test` 後、Emscripten SDKの環境を有効にする。比較対象は別途用意する。
下記の `build/mini/yaneuraou.cjs` は同じディレクトリのWASMをロードし、
`ccall("usi_command", ...)`、ファイルシステムとメッセージリスナーを提供するビルドを想定する。
[Node用アダプター](../tools/wasm-usi.cjs)は両モジュールの仮想ファイルシステムに同じ重みを配置する。

```sh
just mini-wasm
build/release/tools/mini-bench build/eval
node build/wasm/tools/mini-bench.js build/eval
build/release/tools/selfplay 2 > build/mini-selfplay.log

python3 tools/compare.py \
  --ours 'node tools/wasm-usi.cjs build/wasm/usi/chinpansy-usi.cjs build/eval' \
  --reference 'node tools/wasm-usi.cjs build/mini/yaneuraou.cjs build/eval' \
  --eval-dir "$PWD/build/eval" --ms 100 --positions 10 --pairs 5 \
  > build/mini-results.json
```

内部値の全手照合だけを行う場合は上の `--positions 10 --pairs 5` を
`--positions 0 --eval-games build/mini-selfplay.log` に置き換える。
比較スクリプトはPython 3.9以上の標準ライブラリのみを使い、既定の対局数は0、最大5組。
時間指定のため手順・速度は実行ごとに変わり得る。外部モジュールのSHA-256は以下のとおり。

- `yaneuraou.wasm`: `24df05443ea4d46ece39a8992a743ae0db47d8803ac1945cb8624134306dec43`
- `yaneuraou.cjs`: `f18c03c4ce75ab272ae1e4d0a7aaecbb2e3a8f0a1967c762247b91c096371d41`

やねうら王本体（GPLv3）やモデルをリンク・同梱する手順ではない。[出典とライセンス](references.md)も参照。
