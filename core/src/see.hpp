#pragma once

#include "chinpansy/move.hpp"
#include "chinpansy/position.hpp"
#include "chinpansy/types.hpp"

namespace chinpansy::detail {
[[nodiscard]] int piece_value(Kind kind);

// 合法手を指した側から見た同一マス上の駒交換の概算。歩をただ取りすれば+200。
[[nodiscard]] int see(const Position &position, Move move);
} // namespace chinpansy::detail
