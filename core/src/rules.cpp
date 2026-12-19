#include "chinpansy/bitboard.hpp"
#include "chinpansy/move.hpp"
#include "chinpansy/position.hpp"
#include "chinpansy/types.hpp"
#include "move_access.hpp"

#include <array>
#include <bitset>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <vector>

namespace chinpansy {
namespace {
struct Direction {
  int file;
  int rank;
};

// 先手から見た前、斜め前、横、後、斜め後、桂跳びの順。後手は段の向きを反転する。
constexpr std::array<Direction, 10> directions{{
    {.file = 0, .rank = -1},
    {.file = -1, .rank = -1},
    {.file = 1, .rank = -1},
    {.file = -1, .rank = 0},
    {.file = 1, .rank = 0},
    {.file = 0, .rank = 1},
    {.file = -1, .rank = 1},
    {.file = 1, .rank = 1},
    {.file = -1, .rank = -2},
    {.file = 1, .rank = -2},
}};

enum class Reach : std::uint8_t { None, Step, Ray };
using Motion = std::array<Reach, directions.size()>;

constexpr Motion motion(Kind kind) {
  using enum Reach;
  switch (kind) {
  case Kind::Pawn:
    return {Step};
  case Kind::Lance:
    return {Ray};
  case Kind::Knight:
    return {None, None, None, None, None, None, None, None, Step, Step};
  case Kind::Silver:
    return {Step, Step, Step, None, None, None, Step, Step};
  case Kind::Gold:
  case Kind::Tokin:
  case Kind::ProLance:
  case Kind::ProKnight:
  case Kind::ProSilver:
    return {Step, Step, Step, Step, Step, Step};
  case Kind::Bishop:
    return {None, Ray, Ray, None, None, None, Ray, Ray};
  case Kind::Rook:
    return {Ray, None, None, Ray, Ray, Ray};
  case Kind::King:
    return {Step, Step, Step, Step, Step, Step, Step, Step};
  case Kind::Horse:
    return {Step, Ray, Ray, Step, Step, Step, Ray, Ray};
  case Kind::Dragon:
    return {Ray, Step, Step, Ray, Ray, Ray, Step, Step};
  default:
    return {};
  }
}

constexpr Direction oriented(std::size_t index, Color side) {
  auto direction = directions.at(index);
  if (side == Color::White) {
    direction.rank = -direction.rank;
  }
  return direction;
}

constexpr std::optional<Square> advance(Square from, Direction direction) {
  const int file = file_of(from) + direction.file;
  const int rank = rank_of(from) + direction.rank;
  if (file < 1 || file > 9 || rank < 1 || rank > 9) {
    return std::nullopt;
  }
  return square(file, rank);
}

struct Threats {
  bool checked = false;
  Bitboard pinned;
};

bool attacks_along(Kind kind, std::size_t index, bool adjacent) {
  const auto reach = motion(kind).at(index);
  return reach == Reach::Ray || (reach == Reach::Step && adjacent);
}

// 駒の動きは左右対称なので、玉から自分の向きでたどると敵の利きを逆引きできる。
// 味方の駒を一枚だけ挟んで飛び駒が利いている場合、その駒はピンされている。
Threats king_threats(const Position &position, Color side, bool find_pins) {
  Threats threats;
  const auto king = position.king(side);
  for (std::size_t index = 0; index < directions.size(); ++index) {
    const auto direction = oriented(index, side);
    const auto nearest = advance(king, direction);
    std::optional<Square> blocker;
    for (auto to = nearest; to; to = advance(*to, direction)) {
      const auto piece = position.at(*to);
      if (piece.kind != Kind::Empty && piece.color != side) {
        if (!attacks_along(piece.kind, index, to == nearest)) {
          break;
        }
        if (!blocker) {
          return {.checked = true, .pinned = {}};
        }
        threats.pinned.set(*blocker);
        break;
      }
      if (std::abs(direction.rank) == 2) {
        break;
      }
      if (piece.kind == Kind::Empty) {
        continue;
      }
      if (!find_pins || blocker) {
        break;
      }
      blocker = to;
    }
  }
  return threats;
}

constexpr int relative_rank(Square sq, Color side) {
  return side == Color::Black ? rank_of(sq) : 10 - rank_of(sq);
}

constexpr bool dead_end(Kind kind, int rank) {
  return (rank == 1 && (kind == Kind::Pawn || kind == Kind::Lance)) || (rank <= 2 && kind == Kind::Knight);
}

bool king_safe_after(Position &position, Move move) {
  const auto side = position.turn();
  detail::MoveAccess::make(position, move);
  const bool safe = !position.in_check(side);
  detail::MoveAccess::unmake(position, move);
  return safe;
}

void append_moves(Position &position, Square from, bool verify, std::vector<Move> &moves) {
  const auto side = position.turn();
  const auto kind = position.at(from).kind;
  const auto reaches = motion(kind);
  for (std::size_t index = 0; index < directions.size(); ++index) {
    const auto reach = reaches.at(index);
    if (reach == Reach::None) {
      continue;
    }
    const auto direction = oriented(index, side);
    for (auto to = advance(from, direction); to; to = advance(*to, direction)) {
      const auto target = position.at(*to);
      if (target.kind == Kind::King || (target.kind != Kind::Empty && target.color == side)) {
        break;
      }
      const int rank = relative_rank(*to, side);
      const bool forced = dead_end(kind, rank);
      const auto move = Move::normal(from, *to, forced, kind, target.kind);
      // 成・不成で自玉への利きは変わらないため、安全確認は一度だけでよい。
      if (!verify || king_safe_after(position, move)) {
        moves.push_back(move);
        if (!forced && promote(kind) != kind && (rank <= 3 || relative_rank(from, side) <= 3)) {
          moves.push_back(Move::normal(from, *to, true, kind, target.kind));
        }
      }
      if (reach != Reach::Ray || target.kind != Kind::Empty) {
        break;
      }
    }
  }
}

void append_board_moves(Position &position, const Threats &threats, std::vector<Move> &moves) {
  auto sources = position.occupied(position.turn());
  while (const auto from = sources.pop_first()) {
    const bool verify = threats.checked || position.at(*from).kind == Kind::King || threats.pinned.test(*from);
    append_moves(position, *from, verify, moves);
  }
}

bool pawn_drop_mate(Position &position, Move move) {
  const auto front = advance(move.to(), oriented(0, position.turn()));
  if (front != position.king(opposite(position.turn()))) {
    return false;
  }
  // 直前の歩からの王手は合駒で防げない。玉の移動か盤上の駒で歩を取れるかだけを調べる。
  detail::MoveAccess::make(position, move);
  std::vector<Move> replies;
  append_board_moves(position, {.checked = true, .pinned = {}}, replies);
  detail::MoveAccess::unmake(position, move);
  return replies.empty();
}

void append_drops(Position &position, bool checked, std::vector<Move> &moves) {
  constexpr std::array kinds{Kind::Pawn, Kind::Lance, Kind::Knight, Kind::Silver, Kind::Gold, Kind::Bishop, Kind::Rook};
  const auto side = position.turn();
  const auto friendly = position.occupied(side);
  const auto vacant = ~(friendly | position.occupied(opposite(side)));
  std::bitset<10> pawn_files;
  auto pawns = friendly & position.pieces(Kind::Pawn);
  while (const auto pawn = pawns.pop_first()) {
    pawn_files.set(static_cast<std::size_t>(file_of(*pawn)));
  }
  for (const auto kind : kinds) {
    if (position.hand(side, kind) == 0) {
      continue;
    }
    auto targets = vacant;
    while (const auto to = targets.pop_first()) {
      if (dead_end(kind, relative_rank(*to, side)) ||
          (kind == Kind::Pawn && pawn_files.test(static_cast<std::size_t>(file_of(*to))))) {
        continue;
      }
      const auto move = Move::drop(kind, *to);
      if ((!checked || king_safe_after(position, move)) && (kind != Kind::Pawn || !pawn_drop_mate(position, move))) {
        moves.push_back(move);
      }
    }
  }
}
} // namespace

bool Position::in_check(Color color) const {
  return king_threats(*this, color, false).checked;
}

std::vector<Move> Position::legal_moves() const {
  const auto threats = king_threats(*this, turn(), true);
  Position scratch = *this;
  std::vector<Move> moves;
  moves.reserve(64);
  append_board_moves(scratch, threats, moves);
  append_drops(scratch, threats.checked, moves);
  return moves;
}
} // namespace chinpansy
