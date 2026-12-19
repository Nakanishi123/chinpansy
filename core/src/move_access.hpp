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
};
} // namespace chinpansy::detail
