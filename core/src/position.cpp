#include "chinpansy/position.hpp"
#include "chinpansy/bitboard.hpp"
#include "chinpansy/move.hpp"
#include "chinpansy/types.hpp"
#include <stdexcept>

#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>

namespace chinpansy {
namespace {
// 盤上は駒の種類・色・位置、持ち駒は種類・色・枚数で別のキーを割り当てる。
// 同一局面の判定に手数は用いない。持ち駒が0枚ならキーも0とする。
struct ZobristKeys {
  std::array<std::array<std::array<std::uint64_t, 81>, 15>, 2> board{};
  std::array<std::array<std::array<std::uint64_t, 19>, 8>, 2> hands{};
  std::uint64_t turn{};
};

consteval ZobristKeys generate_keys() {
  std::uint64_t state = 0xa36f90865bc14ed7ULL;
  const auto next = [&state] {
    state ^= state << 13;
    state ^= state >> 7;
    state ^= state << 17;
    return state * 0x9e3779b97f4a7c15ULL;
  };
  ZobristKeys keys{};
  for (auto &side : keys.board) {
    for (auto &squares : side) {
      for (auto &key : squares) {
        key = next();
      }
    }
  }
  for (auto &side : keys.hands) {
    for (auto &counts : side) {
      for (std::size_t i = 1; i < counts.size(); ++i) {
        counts.at(i) = next();
      }
    }
  }
  keys.turn = next();
  return keys;
}

constexpr auto keys = generate_keys();

std::uint64_t board_key(Square sq, Piece piece) {
  return keys.board.at(std::to_underlying(piece.color)).at(std::to_underlying(piece.kind)).at(std::to_underlying(sq));
}
} // namespace

Piece Position::at(Square sq) const {
  return board_.at(std::to_underlying(sq));
}

int Position::hand(Color color, Kind kind) const {
  if (kind < Kind::Pawn || kind > Kind::Rook) {
    return 0;
  }
  return hands_.at(std::to_underlying(color)).at(std::to_underlying(kind));
}

Color Position::turn() const {
  return turn_;
}

std::uint64_t Position::ply() const {
  return ply_;
}

std::uint64_t Position::hash() const {
  return hash_;
}

Bitboard Position::occupied(Color color) const {
  return occupied_.at(std::to_underlying(color));
}

Bitboard Position::pieces(Kind kind) const {
  if (kind == Kind::Empty) {
    return ~(occupied(Color::Black) | occupied(Color::White));
  }
  return pieces_.at(std::to_underlying(kind));
}

Square Position::king(Color color) const {
  if (const auto sq = (pieces(Kind::King) & occupied(color)).first()) {
    return *sq;
  }
  throw std::logic_error("盤上に玉がありません");
}

void Position::replace(Square sq, Piece piece) {
  auto &previous = board_.at(std::to_underlying(sq));
  if (previous.kind != Kind::Empty) {
    occupied_.at(std::to_underlying(previous.color)).reset(sq);
    pieces_.at(std::to_underlying(previous.kind)).reset(sq);
    hash_ ^= board_key(sq, previous);
  }
  if (piece.kind != Kind::Empty) {
    occupied_.at(std::to_underlying(piece.color)).set(sq);
    pieces_.at(std::to_underlying(piece.kind)).set(sq);
    hash_ ^= board_key(sq, piece);
  }
  previous = piece;
}

void Position::set_hand(Color color, Kind kind, int count) {
  const auto &counts = keys.hands.at(std::to_underlying(color)).at(std::to_underlying(kind));
  auto &old = hands_.at(std::to_underlying(color)).at(std::to_underlying(kind));
  hash_ ^= counts.at(static_cast<std::size_t>(old)) ^ counts.at(static_cast<std::size_t>(count));
  old = count;
}

void Position::switch_turn() {
  turn_ = opposite(turn_);
  hash_ ^= keys.turn;
}

void Position::make_move(Move move) {
  if (const auto from = move.from()) {
    replace(*from, {});
    if (move.captured() != Kind::Empty) {
      const auto kind = unpromote(move.captured());
      set_hand(turn_, kind, hand(turn_, kind) + 1);
    }
  } else {
    set_hand(turn_, move.moving(), hand(turn_, move.moving()) - 1);
  }
  replace(move.to(), {.kind = move.is_promotion() ? promote(move.moving()) : move.moving(), .color = turn_});
  switch_turn();
  ++ply_;
}

void Position::unmake_move(Move move) {
  --ply_;
  switch_turn();
  if (const auto from = move.from()) {
    replace(*from, {.kind = move.moving(), .color = turn_});
    if (move.captured() != Kind::Empty) {
      const auto kind = unpromote(move.captured());
      set_hand(turn_, kind, hand(turn_, kind) - 1);
      replace(move.to(), {.kind = move.captured(), .color = opposite(turn_)});
      return;
    }
  } else {
    set_hand(turn_, move.moving(), hand(turn_, move.moving()) + 1);
  }
  replace(move.to(), {});
}
} // namespace chinpansy
