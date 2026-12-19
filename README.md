# Chinpansy

ゲームへの組み込みを目的とした、C++23の独立実装の将棋エンジンです。
v0.1.0 では将棋のルール、対局履歴、先読みしない初心者向けCPU、比較用ランダムCPUを使えます。
この開発版（USI名 `0.1.0+11mini`）では、任意で[つようら王11miniと探索](docs/11mini.md)も利用できます。
エンジン本体は標準ライブラリのみで動作します。WASMプリセットではSDKのSIMD命令も使用します。
ライセンスは [MPL-2.0](LICENSE) です。

## 対局する

CMake 3.28以上、Ninja、C++23対応のコンパイラと標準ライブラリが必要です。
まずはリポジトリ直下で以下を実行します。テストを無効化すれば外部ライブラリの取得は不要です。

```sh
cmake --preset release -DBUILD_TESTING=OFF
cmake --build --preset release --target chinpansy-usi
```

USI対応の将棋GUIでエンジンの新規登録を開き、Linuxでは
`build/release/usi/chinpansy-usi` を実行ファイルとして指定してください。
`just usi` は端末での確認用です。GUIにはビルドコマンドではなく実行ファイルを登録します。

- **Policy = Beginner**（既定）: Lv.1の初期案。先を読まず、前進や駒取りなどの行動を選びます。
- **Policy = Random**: 全合法手から一様に選びます。棋力比較用です。
- **Policy = Mini**: `just mini-test` で重みを取得・検証してから、GUIの **EvalDir** に
  リポジトリ直下の `build/eval` の絶対パスを指定します。既定では重みを読み込みません。
- **Seed = 0**（既定）: 対局ごとに自動で決定。1～2147483647なら対局ごとに指定したシードから開始します。Miniでは使いません。

動作確認例です。最後の応答は `bestmove 9g9f` になります。

```sh
build/release/usi/chinpansy-usi <<'USI'
usi
setoption name Seed value 42
isready
usinewgame
position startpos moves 7g7f 3c3d
go btime 0 wtime 0 byoyomi 1000
quit
USI
```

`position sfen <盤面> <手番> <持ち駒> <手数> moves ...` も受け付けます。
不正な局面や着手には `info string invalid position` を出し、前局面を誤用しません。
入玉宣言可能なら `bestmove win`、指せる手がない場合や局面未設定なら `bestmove resign` です。
千日手や時間切れの裁定はGUI側でも行ってください。

BeginnerとRandomは通常の `go` に即答します。Miniでは `go movetime 100`、`go depth 3`、
`go nodes 10000`、持ち時間と秒読みなどの制限を指定できます。
`go infinite` は `stop`、`go ponder` は `stop` または `ponderhit` まで応答を保留します。
`gameover` と `quit` に対応しています。Miniの通常探索では、連続王手で5手以内の詰みも調べます。
[探索設定の例](docs/search-options.usi)にある6項目はUSIから再コンパイルせずに変更できます。
専用の `go mate` コマンド、独自学習モデル、
駒得・手作り評価のCPUと10段階の調整は後続版の対象です。

## C++から組み込む

親プロジェクトから以下のように組み込むと、既定ではライブラリだけがビルドされます。

```cmake
add_subdirectory(external/chinpansy)
target_link_libraries(my_game PRIVATE chinpansy::chinpansy)
```

```cpp
#include <chinpansy/game.hpp>
#include <chinpansy/policy.hpp>
#include <iostream>

int main() {
  chinpansy::Game game;
  chinpansy::Player cpu{chinpansy::Policy::Beginner, 42};
  if (!game.play("7g7f")) {
    return 1;
  }
  if (const auto reply = cpu.choose(game)) {
    std::cout << reply->usi() << '\n';
    return game.play(*reply) ? 0 : 1;
  }
  return 1;
}
```

局面だけが必要なら [Position](core/include/chinpansy/position.hpp)、
対局履歴・終局・待ったが必要なら [Game](core/include/chinpansy/game.hpp) を使います。
[Player](core/include/chinpansy/policy.hpp) は局面を変更しません。宣言や投了は対局側で処理してください。

## 開発・検証

[.mise.toml](.mise.toml) にCMake、Ninja、justのバージョンを指定しています。
`mise install` 後にmiseを有効にするか、各コマンドを `mise exec -- just check` のように実行します。
LLVMのclang-format、clang-tidy、run-clang-tidyは別途必要です。初回のテスト構成時に
[doctest](tests/CMakeLists.txt) を取得します。上でReleaseのテストを無効にした場合は、
`cmake --preset release -DBUILD_TESTING=ON` で戻してください。

| コマンド | 内容 |
| --- | --- |
| `just check` | Debugの構成、ビルド、CTest |
| `just test release` | Releaseで深さ5のPerftも実行 |
| `just sanitize` | ASan・UBSan付きのテスト |
| `just tidy` / `just format-check` | 静的解析 / 書式検査 |
| `just format` | C++ソースの整形 |
| `just perft 5` / `just bench` | 初期局面の手順数と速度（Release / RelWithDebInfo） |
| `just selfplay 5` | 先後交換で5組10局。組数は1～5。棋譜と集計を標準出力に出す |
| `just build native` | GCC・Clangで開発機向けに最適化。配布には使わない |
| `just mini` / `just mini-test` | 11miniの取得・ハッシュ検証 / 実データを含むReleaseテスト |
| `just mini-wasm` | WASMで11miniの評価値、1・3・5手詰め、通常探索を検証 |
| `just tidy-wasm` | WASM専用のSIMD実装を静的解析 |
| `just search-bench` | 固定10局面で探索の各機能を個別に切り替え、ノード数・所要時間などをCSVに出力 |
| `just wasm` | Emscriptenでビルドし、Node.jsでPerftとネイティブ版との棋譜一致を検証 |

WASM検証では [公式SDK](https://emscripten.org/docs/getting_started/downloads.html) の
`emsdk_env.sh` を先に読み込み、`EMSDK` とNode.jsを使える状態にしてください。
今回はビルドと動作の確認までで、ブラウザ向けの公開APIや画面は含みません。

- [盤面表現・採用ルール・初心者CPU](docs/architecture.md)
- [検証条件、計測結果、プレイテストの進め方](docs/validation.md)
- [11miniの設定・初期の比較結果・再現手順](docs/11mini.md)
- [探索の高速化と旧版・やねうら王との速度・対局比較](docs/search-performance.md)
- [選択探索・詰み探索の仕組み、再コンパイル不要の設定、固定局面での検証](docs/search-selectivity.md)
- [出典と外部依存](docs/references.md)
