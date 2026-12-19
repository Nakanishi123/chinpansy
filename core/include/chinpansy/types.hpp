#pragma once

#include <cstdint>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace chinpansy {
enum class Color : std::uint8_t { Black, White };
[[nodiscard]] constexpr Color opposite(Color color) {
  return color == Color::Black ? Color::White : Color::Black;
}

enum class Kind : std::uint8_t {
  Empty,
  Pawn,
  Lance,
  Knight,
  Silver,
  Gold,
  Bishop,
  Rook,
  King,
  Tokin,
  ProLance,
  ProKnight,
  ProSilver,
  Horse,
  Dragon
};

inline constexpr std::string_view piece_letters = " PLNSGBRK";

struct Piece {
  Kind kind = Kind::Empty;
  Color color = Color::Black;
  bool operator==(const Piece &) const = default;
};

[[nodiscard]] constexpr Kind promote(Kind kind) {
  switch (kind) {
  case Kind::Pawn:
    return Kind::Tokin;
  case Kind::Lance:
    return Kind::ProLance;
  case Kind::Knight:
    return Kind::ProKnight;
  case Kind::Silver:
    return Kind::ProSilver;
  case Kind::Bishop:
    return Kind::Horse;
  case Kind::Rook:
    return Kind::Dragon;
  default:
    return kind;
  }
}
[[nodiscard]] constexpr Kind unpromote(Kind kind) {
  switch (kind) {
  case Kind::Tokin:
    return Kind::Pawn;
  case Kind::ProLance:
    return Kind::Lance;
  case Kind::ProKnight:
    return Kind::Knight;
  case Kind::ProSilver:
    return Kind::Silver;
  case Kind::Horse:
    return Kind::Bishop;
  case Kind::Dragon:
    return Kind::Rook;
  default:
    return kind;
  }
}

// １一が0、９九が80。筋・段はどちらも1始まり。
enum class Square : std::uint8_t {};
[[nodiscard]] constexpr Square square(int file, int rank) {
  if (file < 1 || file > 9 || rank < 1 || rank > 9) {
    throw std::out_of_range("盤外の座標");
  }
  return static_cast<Square>(((file - 1) * 9) + rank - 1);
}
[[nodiscard]] constexpr int file_of(Square sq) {
  return (std::to_underlying(sq) / 9) + 1;
}
[[nodiscard]] constexpr int rank_of(Square sq) {
  return (std::to_underlying(sq) % 9) + 1;
}
} // namespace chinpansy
