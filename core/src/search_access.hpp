#pragma once
#include "chinpansy/game.hpp"
#include "chinpansy/move.hpp"
#include "move_access.hpp"

#include <vector>

namespace chinpansy::detail {
// 未終局の局面で生成済みの合法手だけを受け取る。各深さの scratch は
// push から対になる pop まで親の合法手を保持するため、途中で再利用しない。
struct SearchAccess {
  static void push(Game &game, Move move, std::vector<Move> &scratch) {
    game.play_legal(move, scratch);
  }

  static void pop(Game &game, std::vector<Move> &scratch) {
    game.undo_legal(&scratch);
  }

  [[nodiscard]] static bool in_check(const Game &game) {
    return game.history_.empty() ? game.position_.in_check(game.position_.turn()) : game.history_.back().gave_check;
  }

  [[nodiscard]] static bool gives_check(Game &game, Move move) {
    auto &position = game.position_;
    MoveAccess::make(position, move);
    const bool checked = position.in_check(position.turn());
    MoveAccess::unmake(position, move);
    return checked;
  }
};
} // namespace chinpansy::detail
