#pragma once
#include "chinpansy/position.hpp"
namespace chinpansy::detail {
// 合法性を別途確認する内部処理だけに許可する。
struct MoveAccess {
  static void make(Position &position, Move move) {
    position.make_move(move);
  }
  static void unmake(Position &position, Move move) {
    position.unmake_move(move);
  }
  // 探索の仮想パスだけに用いる。実着手ではないため手数を進めない。
  static void pass(Position &position) {
    position.switch_turn();
  }

  // 王手局面専用。玉の移動、王手駒の捕獲、合駒を含む合法な応手の有無。
  [[nodiscard]] static bool has_evasion(const Position &position);
};
} // namespace chinpansy::detail
