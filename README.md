# Chinpansy

ゲームへの組み込みを目的とした、C++23の独立実装の将棋エンジンです。
v0.1.0 では将棋のルール、対局履歴、先読みしない初心者向けCPU、比較用ランダムCPUを使えます。
エンジン本体の依存は標準ライブラリのみです。ライセンスは [MPL-2.0](LICENSE) です。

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
- **Seed = 0**（既定）: 対局ごとに自動で決定。1～2147483647なら対局ごとに指定したシードから開始します。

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

通常の `go` は即答します。時間・深さ・ノード数で棋力は変わりません。
`go infinite` は `stop`、`go ponder` は `stop` または `ponderhit` まで応答を保留します。
`gameover` と `quit` に対応しています。詰将棋探索、評価値・読み筋表示、独自NN、
残りのCPU（駒得・手作り評価・NN）と10段階の調整は後続版の対象です。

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
| `just wasm` | Emscriptenでビルドし、Node.jsでPerftとネイティブ版との棋譜一致を検証 |

WASM検証では [公式SDK](https://emscripten.org/docs/getting_started/downloads.html) の
`emsdk_env.sh` を先に読み込み、`EMSDK` とNode.jsを使える状態にしてください。
今回はビルドと動作の確認までで、ブラウザ向けの公開APIや画面は含みません。

- [盤面表現・採用ルール・初心者CPU](docs/architecture.md)
- [検証条件、計測結果、プレイテストの進め方](docs/validation.md)
- [出典と外部依存](docs/references.md)
