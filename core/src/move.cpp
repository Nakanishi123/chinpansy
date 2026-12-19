#include "chinpansy/move.hpp"
#include "chinpansy/position.hpp"
#include "chinpansy/types.hpp"
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace chinpansy {
namespace {
// 下位16ビットは移動先7、移動元7、成り1、予備1。移動元81以上は駒打ち。
constexpr std::uint32_t drop_base = 80;
constexpr std::uint32_t square_mask = 127;
constexpr std::uint32_t promote_bit = 1U << 14U;

std::string coordinate(Square sq) {
  return {static_cast<char>('0' + file_of(sq)), static_cast<char>('a' + rank_of(sq) - 1)};
}
} // namespace

Move Move::normal(Square from, Square to, bool promotion, Kind moving, Kind captured) {
  return Move(std::to_underlying(to) | (static_cast<std::uint32_t>(from) << 7U) | (promotion ? promote_bit : 0U) |
              (static_cast<std::uint32_t>(moving) << 16U) | (static_cast<std::uint32_t>(captured) << 24U));
}

Move Move::drop(Kind kind, Square to) {
  if (kind < Kind::Pawn || kind > Kind::Rook) {
    throw std::invalid_argument("持ち駒ではありません");
  }
  return Move(std::to_underlying(to) | ((drop_base + std::to_underlying(kind)) << 7U) |
              (static_cast<std::uint32_t>(kind) << 16U));
}

std::optional<Square> Move::from() const {
  if (is_drop()) {
    return std::nullopt;
  }
  return static_cast<Square>((bits_ >> 7U) & square_mask);
}

Square Move::to() const {
  return static_cast<Square>(bits_ & square_mask);
}
Kind Move::moving() const {
  return static_cast<Kind>((bits_ >> 16U) & 0xFFU);
}
Kind Move::captured() const {
  return static_cast<Kind>(bits_ >> 24U);
}
bool Move::is_drop() const {
  return ((bits_ >> 7U) & square_mask) > drop_base;
}
bool Move::is_promotion() const {
  return (bits_ & promote_bit) != 0;
}
PackedMove Move::packed() const {
  return static_cast<PackedMove>(bits_ & 0xFFFFU);
}

std::string Move::usi() const {
  const auto source = from();
  auto text = source ? coordinate(*source) : std::string{piece_letters.at(std::to_underlying(moving())), '*'};
  text += coordinate(to());
  if (is_promotion()) {
    text += '+';
  }
  return text;
}

std::optional<Move> Position::find_move(std::string_view usi) const {
  for (const auto move : legal_moves()) {
    if (move.usi() == usi) {
      return move;
    }
  }
  return std::nullopt;
}

std::optional<Move> Position::unpack(PackedMove packed) const {
  for (const auto move : legal_moves()) {
    if (move.packed() == packed) {
      return move;
    }
  }
  return std::nullopt;
}
} // namespace chinpansy
