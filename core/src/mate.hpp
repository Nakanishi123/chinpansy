#pragma once

#include "chinpansy/game.hpp"
#include "chinpansy/move.hpp"

#include <functional>
#include <optional>

namespace chinpansy::detail {
struct Mate {
  Move move;
  int plies;
};

// 5手以内で最短の連続王手による詰みを探す。各着手直前に visit を呼び、
// false のときは全体を中断する。詰みが証明できない場合も中断時も空を返す。
[[nodiscard]] std::optional<Mate> find_mate(Game &game, int max_plies, const std::function<bool()> &visit);
} // namespace chinpansy::detail
