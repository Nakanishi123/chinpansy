# 出典・依存関係

Chinpansyの独自コードは [MPL-2.0](../LICENSE)。本体に外部将棋エンジンのソース、
調整済み定数、定跡、学習済みモデルを含めない。やねうら王・Stockfishのソースは参照していない。

## 仕様

- [日本将棋連盟 対局規則](https://www.shogi.or.jp/match/taikyoku_rules/)：
  駒の動き、成り、禁じ手、千日手、連続王手。大会運用の全項目を実装するものではない。
- [第23回世界コンピュータ将棋選手権 大会ルール](https://www.computer-shogi.org/wcsc23/rule.html)：
  入玉宣言の盤面条件と先後別の必要点数。具体的な採用範囲は[設計](architecture.md)を参照。
- [将棋所 USIプロトコルとは](https://shogidokoro2.stars.ne.jp/usi.html)：
  標準入出力のコマンド、局面・指し手表記、待機と応答の順序。

## ツール

- [doctest v2.5.3](https://github.com/doctest/doctest/releases/tag/v2.5.3)：
  [MIT](https://github.com/doctest/doctest/blob/v2.5.3/LICENSE.txt)。
  テスト構成時にのみCMakeが取得し、SHA-256を確認。ライブラリ・USIにはリンクしない。
- [Emscripten SDK](https://emscripten.org/docs/getting_started/downloads.html)：
  WASMビルドとNode.jsによる早期の互換性試験に使用。オプションの
  [WASM専用内積](../platform/mini_wasm.cpp)にはSDKの `wasm_simd128.h` の組み込み命令を使用。
  [標準C++の実装](../core/src/mini.cpp)はこのヘッダーに依存しない。
- [cshogi 1.3.4](https://pypi.org/project/cshogi/1.3.4/)：
  [GPL-3.0](https://github.com/TadaoYamaoka/cshogi#ライセンス)。
  外部の照合環境で配布バイナリの公開APIだけを使用。エンジンとはプロセスを分離し、
  SFENとUSI指し手だけを交換した。ソース参照、移植、リンク、同梱はしていない。
  ビルドや通常のテストには不要。

一般的なBitboard、Zobristハッシュ、Perftを本プロジェクトの座標系と型で実装した。
利き表、乱数キー、初心者の行動確率は独自に定義。将来追加するモデル、推論コード、
学習用データの利用条件は本体と別に確認する。

## つようら王11mini（オプション）

- [配布元の記事](https://yaneurao.fanbox.cc/posts/12761272)・[公式告知](https://yaneuraou.yaneu.com/2026/10/14/tsuyou-11-mini-micro-released-under-mit-license/)：
  2026-10-03版の `SFNN_ka2_4096_8_64_progress8`、`FV_SCALE=24`。
  `nn.bin` と `progress.bin` のみ [MIT](11mini-LICENSE.txt)。
  [取得処理](../tools/fetch-mini.cmake)でアーカイブと各ファイルのSHA-256を固定。
  取得は任意で、重み・画像・外部エンジンの実行ファイルはリポジトリに含めない。
- [AhoShogiのKA2形式の実装](https://github.com/Nakanishi123/ahoshogi/blob/d7e053720e0b1c05fd50456430f52182419dedf2/engine/mini/ka2.rs)
  （[MIT](ahoshogi-LICENSE.txt)、ローカルの同コミットで確認）を形式・特徴番号・推論演算の照合資料とした。
  本体はC++23で実装し、Rustコードの組み込み、外部推論ライブラリのリンクはない。
- 探索は一般的なNegamax、αβ法、反復深化、PVS、静止探索、置換表を独立に実装した。
  高速化には履歴・キラー手、静的交換評価（SEE）、探索窓の絞り込み、遅い手の削減（LMR）・
  枝刈り、浅い節点の静的評価による枝刈りを使用。閾値は本プロジェクトの試験用に設定し、
  [機能別に計測](search-performance.md)した。
  続いて、順位・履歴に応じたLMR、Null Move Pruning、Continuation History、静止探索の
  デルタ枝刈り、連続王手と全応手による短手数詰みの証明、王手延長を独自に実装。
  いずれも一般的な探索手法に基づき、局面の適用条件と初期値は本プロジェクトで決めた。
  [選択探索の検証](search-selectivity.md)には本プロジェクトの比較対局の棋譜を使用した。
  比較には外部のやねうら王SFNN版（GPLv3）のビルド済みWASMを別プロセスで実行し、
  USIで入出力した。GPLエンジンのソース、探索パラメータ、ヘッダーは参照・利用していない。
