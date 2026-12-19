#pragma once
#include "chinpansy/game.hpp"
#include "chinpansy/move.hpp"
#include "chinpansy/types.hpp"
#include "move_access.hpp"

#include <algorithm>
#include <optional>
#include <vector>

namespace chinpansy::detail {
// 未終局の局面で生成済みの合法手だけを受け取る。各深さの scratch は
// push から対になる pop まで親の合法手を保持するため、途中で再利用しない。
struct SearchAccess {
  static void push(Game &game, Move move, std::vector<Move> &scratch, bool tactical_only = false) {
    game.play_legal(move, scratch, tactical_only);
  }

  static void pop(Game &game, std::vector<Move> &scratch) {
    game.undo_legal(&scratch);
  }

  [[nodiscard]] static bool in_check(const Game &game) {
    return game.history_.empty() ? game.position_.in_check(game.position_.turn()) : game.history_.back().gave_check;
  }

  [[nodiscard]] static bool can_pass(const Game &game) {
    if (game.result_ || game.max_plies_ || game.moves_.size() < 8 || in_check(game)) {
      return false;
    }
    // 宣言可能な局面だけでなく、相手も含め入玉済みなら安全側に倒す。
    const auto &position = game.position_;
    if (rank_of(position.king(Color::Black)) <= 3 || rank_of(position.king(Color::White)) >= 7) {
      return false;
    }
    // 既出局面では履歴を切ると千日手に至る読み筋が変わり得る。
    if (std::ranges::contains(game.history_, position.hash(), &Game::Entry::hash_before)) {
      return false;
    }
    // 玉・歩しか動けない終盤や、持ち駒だけで手数が多い局面を避ける。
    // 盤上の異なる2枚に、駒取りや成りを伴わない手が必要。
    std::optional<Square> first;
    for (const auto move : game.moves_) {
      if (move.moving() == Kind::King || move.moving() == Kind::Pawn || move.captured() != Kind::Empty ||
          move.is_promotion() || move.is_drop()) {
        continue;
      }
      const auto from = move.from();
      if (first && first != from) {
        return true;
      }
      first = from;
    }
    return false;
  }

  // can_pass確認後に限る。仮想手を実戦の履歴に加えず、手番に応じて合法手も作り直す。
  [[nodiscard]] static Game passed(const Game &game) {
    auto position = game.position_;
    MoveAccess::pass(position);
    return Game{position};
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
