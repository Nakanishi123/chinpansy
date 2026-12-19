#include "chinpansy/bitboard.hpp"
#include "chinpansy/move.hpp"
#include "chinpansy/position.hpp"
#include "chinpansy/types.hpp"
#include "move_access.hpp"

#include <array>
#include <bitset>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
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

// 各マスから一歩進む先をコンパイル時に生成する。飛び駒は同じ方向を繰り返し引く。
using Neighbors = std::array<std::optional<Square>, directions.size()>;
consteval auto make_neighbors() {
  std::array<std::array<Neighbors, 81>, 2> table{};
  for (const auto side : {Color::Black, Color::White}) {
    auto &squares = table.at(std::to_underlying(side));
    for (std::size_t sq = 0; sq < squares.size(); ++sq) {
      for (std::size_t index = 0; index < directions.size(); ++index) {
        squares.at(sq).at(index) = advance(static_cast<Square>(sq), oriented(index, side));
      }
    }
  }
  return table;
}

constexpr auto neighbors = make_neighbors();

std::optional<Square> step(Square from, Color side, std::size_t index) {
  return neighbors.at(std::to_underlying(side)).at(std::to_underlying(from)).at(index);
}

using Board = std::array<Piece, 81>;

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
Threats king_threats(const Board &board, Square king, Color side, bool find_pins) {
  Threats threats;
  for (std::size_t index = 0; index < directions.size(); ++index) {
    const auto nearest = step(king, side, index);
    std::optional<Square> blocker;
    for (auto to = nearest; to; to = step(*to, side, index)) {
      const auto piece = board.at(std::to_underlying(*to));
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
      if (directions.at(index).rank == -2) {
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

// 自玉の安全確認に必要なのは盤上の駒だけ。局面ハッシュや持ち駒は変更しない。
struct MoveBoard {
  Board board;
  Color side;
  Square king;

  Piece &at(Square sq) {
    return board.at(std::to_underlying(sq));
  }

  bool safe_after(std::optional<Square> from, Square to, Kind kind) {
    if (from) {
      at(*from) = {};
    }
    const auto captured = std::exchange(at(to), Piece{.kind = kind, .color = side});
    const bool safe = !king_threats(board, kind == Kind::King ? to : king, side, false).checked;
    at(to) = captured;
    if (from) {
      at(*from) = {.kind = kind, .color = side};
    }
    return safe;
  }
};

// 打ち歩詰めの確認では、最初の回避手を見つけた段階で列挙を終了する。
template <typename Accept> bool visit_moves(MoveBoard &position, Square from, bool verify, const Accept &accept) {
  const auto side = position.side;
  const auto kind = position.at(from).kind;
  const auto reaches = motion(kind);
  for (std::size_t index = 0; index < directions.size(); ++index) {
    const auto reach = reaches.at(index);
    if (reach == Reach::None) {
      continue;
    }
    for (auto to = step(from, side, index); to; to = step(*to, side, index)) {
      const auto target = position.at(*to);
      if (target.kind == Kind::King || (target.kind != Kind::Empty && target.color == side)) {
        break;
      }
      if ((!verify || position.safe_after(from, *to, kind)) && accept(from, *to, kind, target.kind)) {
        return true;
      }
      if (reach != Reach::Ray || target.kind != Kind::Empty) {
        break;
      }
    }
  }
  return false;
}

template <bool Tactical>
void append_board_moves(MoveBoard &position, Bitboard sources, const Threats &threats, std::vector<Move> &moves) {
  const auto side = position.side;
  while (const auto from = sources.pop_first()) {
    const bool verify = threats.checked || *from == position.king || threats.pinned.test(*from);
    visit_moves(position, *from, verify, [&](Square source, Square to, Kind kind, Kind captured) {
      // 成・不成で自玉への利きは変わらないため、安全確認は一度だけでよい。
      const int rank = relative_rank(to, side);
      const bool forced = dead_end(kind, rank);
      // 静止探索では駒取りと成りだけを読む。合法手なしと区別するため最初の一手は必ず残す。
      if (!Tactical || forced || captured != Kind::Empty || moves.empty()) {
        moves.push_back(Move::normal(source, to, forced, kind, captured));
      }
      if (!forced && promote(kind) != kind && (rank <= 3 || relative_rank(source, side) <= 3)) {
        moves.push_back(Move::normal(source, to, true, kind, captured));
      }
      return false;
    });
  }
}

bool board_evasion(MoveBoard &reply, Bitboard sources) {
  const auto accept = [](Square, Square, Kind, Kind) { return true; };
  if (visit_moves(reply, reply.king, true, accept)) {
    return true;
  }
  sources.reset(reply.king);
  while (const auto from = sources.pop_first()) {
    if (visit_moves(reply, *from, true, accept)) {
      return true;
    }
  }
  return false;
}

bool pawn_drop_mate(const Position &position, const Board &board, Square to) {
  // 玉の目の前の歩からの王手は合駒で防げない。盤上の駒の移動だけを調べる。
  const auto enemy = opposite(position.turn());
  MoveBoard reply{.board = board, .side = enemy, .king = position.king(enemy)};
  reply.at(to) = {.kind = Kind::Pawn, .color = position.turn()};
  return !board_evasion(reply, position.occupied(enemy));
}

template <typename Accept>
bool visit_drops(const Position &position, MoveBoard &scratch, bool checked, const Accept &accept) {
  constexpr std::array kinds{Kind::Pawn, Kind::Lance, Kind::Knight, Kind::Silver, Kind::Gold, Kind::Bishop, Kind::Rook};
  const auto side = position.turn();
  const auto friendly = position.occupied(side);
  const auto vacant = ~(friendly | position.occupied(opposite(side)));
  for (const auto kind : kinds) {
    if (position.hand(side, kind) == 0) {
      continue;
    }
    std::bitset<10> pawn_files;
    std::optional<Square> checking_drop;
    if (kind == Kind::Pawn) {
      auto pawns = friendly & position.pieces(Kind::Pawn);
      while (const auto pawn = pawns.pop_first()) {
        pawn_files.set(static_cast<std::size_t>(file_of(*pawn)));
      }
      const auto enemy = opposite(side);
      checking_drop = step(position.king(enemy), enemy, 0);
    }
    auto targets = vacant;
    while (const auto to = targets.pop_first()) {
      if (dead_end(kind, relative_rank(*to, side)) ||
          (kind == Kind::Pawn && pawn_files.test(static_cast<std::size_t>(file_of(*to))))) {
        continue;
      }
      if ((!checked || scratch.safe_after(std::nullopt, *to, kind)) &&
          (to != checking_drop || !pawn_drop_mate(position, scratch.board, *to))) {
        if (accept(Move::drop(kind, *to))) {
          return true;
        }
      }
    }
  }
  return false;
}
} // namespace

bool detail::MoveAccess::has_evasion(const Position &position) {
  const auto side = position.turn();
  MoveBoard scratch{.board = position.board_, .side = side, .king = position.king(side)};
  return board_evasion(scratch, position.occupied(side)) ||
         visit_drops(position, scratch, true, [](Move) { return true; });
}

bool Position::in_check(Color color) const {
  return king_threats(board_, king(color), color, false).checked;
}

bool Position::generate_legal_moves(std::vector<Move> &moves, bool tactical_only) const {
  MoveBoard scratch{.board = board_, .side = turn_, .king = king(turn_)};
  const auto threats = king_threats(scratch.board, scratch.king, turn_, true);
  moves.clear();
  moves.reserve(64);
  const bool shortened = tactical_only && !threats.checked;
  if (shortened) {
    append_board_moves<true>(scratch, occupied(turn_), threats, moves);
  } else {
    append_board_moves<false>(scratch, occupied(turn_), threats, moves);
  }
  if (!shortened || moves.empty()) {
    visit_drops(*this, scratch, threats.checked, [&](Move move) {
      moves.push_back(move);
      return shortened;
    });
  }
  return threats.checked;
}

std::vector<Move> Position::legal_moves() const {
  std::vector<Move> moves;
  generate_legal_moves(moves);
  return moves;
}
} // namespace chinpansy
