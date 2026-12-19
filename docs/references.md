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
  WASMビルドとNode.jsによる早期の互換性試験に使用。
- [cshogi 1.3.4](https://pypi.org/project/cshogi/1.3.4/)：
  [GPL-3.0](https://github.com/TadaoYamaoka/cshogi#ライセンス)。
  外部の照合環境で配布バイナリの公開APIだけを使用。エンジンとはプロセスを分離し、
  SFENとUSI指し手だけを交換した。ソース参照、移植、リンク、同梱はしていない。
  ビルドや通常のテストには不要。

一般的なBitboard、Zobristハッシュ、Perftを本プロジェクトの座標系と型で実装した。
利き表、乱数キー、初心者の行動確率は独自に定義。将来追加するモデル、推論コード、
学習用データの利用条件は本体と別に確認する。
