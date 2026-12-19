#include "chinpansy/move.hpp"
#include "chinpansy/position.hpp"
#include "chinpansy/types.hpp"
#include "move_access.hpp"
#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <random>
#include <string_view>
#include <vector>

namespace chinpansy {
namespace {
// 製品版とは異なり、盤上の全組み合わせについて座標差で移動可否を調べる。
// ピンも王手回避も特別扱いせず、候補ごとに局面を複製して自玉への利きを再計算する。
bool clear_path(const Position &position, Square from, int dx, int dy, int distance) {
  for (int i = 1; i < distance; ++i) {
    const auto between = square(file_of(from) + (i * dx / distance), rank_of(from) + (i * dy / distance));
    if (position.at(between).kind != Kind::Empty) {
      return false;
    }
  }
  return true;
}

bool reaches(const Position &position, Square from, Square to) {
  const auto moving = position.at(from);
  const int dx = file_of(to) - file_of(from);
  const int dy = rank_of(to) - rank_of(from);
  const int x = std::abs(dx);
  const int y = moving.color == Color::Black ? -dy : dy;
  const int distance = std::max(x, std::abs(y));
  if (distance == 0) {
    return false;
  }
  switch (moving.kind) {
  case Kind::Pawn:
    return x == 0 && y == 1;
  case Kind::Knight:
    return x == 1 && y == 2;
  case Kind::Silver:
    return distance == 1 && (y == 1 || (x == 1 && y == -1));
  case Kind::Gold:
  case Kind::Tokin:
  case Kind::ProLance:
  case Kind::ProKnight:
  case Kind::ProSilver:
    return distance == 1 && (x == 0 || y >= 0);
  case Kind::King:
    return distance == 1;
  case Kind::Lance:
    if (x != 0 || y <= 0) {
      return false;
    }
    break;
  case Kind::Bishop:
  case Kind::Horse:
    if (moving.kind == Kind::Horse && distance == 1) {
      return true;
    }
    if (x != std::abs(y)) {
      return false;
    }
    break;
  case Kind::Rook:
  case Kind::Dragon:
    if (moving.kind == Kind::Dragon && distance == 1) {
      return true;
    }
    if (x != 0 && y != 0) {
      return false;
    }
    break;
  default:
    return false;
  }
  return clear_path(position, from, dx, dy, distance);
}

bool attacked(const Position &position, Color side) {
  const auto king = position.king(side);
  for (int i = 0; i < 81; ++i) {
    const auto from = static_cast<Square>(i);
    if (position.at(from).color != side && reaches(position, from, king)) {
      return true;
    }
  }
  return false;
}

bool can_stay(Kind kind, Square to, Color side) {
  const int remaining = side == Color::Black ? rank_of(to) - 1 : 9 - rank_of(to);
  switch (kind) {
  case Kind::Pawn:
  case Kind::Lance:
    return remaining >= 1;
  case Kind::Knight:
    return remaining >= 2;
  default:
    return true;
  }
}

bool enemy_camp(Square sq, Color side) {
  return side == Color::Black ? rank_of(sq) <= 3 : rank_of(sq) >= 7;
}

std::vector<Move> board_moves(const Position &position) {
  const auto side = position.turn();
  std::vector<Move> moves;
  for (int i = 0; i < 81; ++i) {
    const auto from = static_cast<Square>(i);
    const auto piece = position.at(from);
    if (piece.kind == Kind::Empty || piece.color != side) {
      continue;
    }
    for (int j = 0; j < 81; ++j) {
      const auto to = static_cast<Square>(j);
      const auto target = position.at(to);
      if ((target.kind != Kind::Empty && target.color == side) || !reaches(position, from, to)) {
        continue;
      }
      const auto move = Move::normal(from, to, false, piece.kind, target.kind);
      auto next = position;
      detail::MoveAccess::make(next, move);
      if (attacked(next, side)) {
        continue;
      }
      if (can_stay(piece.kind, to, side)) {
        moves.push_back(move);
      }
      if (promote(piece.kind) != piece.kind && (enemy_camp(from, side) || enemy_camp(to, side))) {
        moves.push_back(Move::normal(from, to, true, piece.kind, target.kind));
      }
    }
  }
  return moves;
}

bool double_pawn(const Position &position, int file) {
  for (int rank = 1; rank <= 9; ++rank) {
    const auto piece = position.at(square(file, rank));
    if (piece.kind == Kind::Pawn && piece.color == position.turn()) {
      return true;
    }
  }
  return false;
}

std::vector<Move> reference_moves(const Position &position) {
  auto moves = board_moves(position);
  const auto side = position.turn();
  for (const auto kind : {Kind::Rook, Kind::Bishop, Kind::Gold, Kind::Silver, Kind::Knight, Kind::Lance, Kind::Pawn}) {
    if (position.hand(side, kind) == 0) {
      continue;
    }
    for (int i = 0; i < 81; ++i) {
      const auto to = static_cast<Square>(i);
      if (position.at(to).kind != Kind::Empty || !can_stay(kind, to, side) ||
          (kind == Kind::Pawn && double_pawn(position, file_of(to)))) {
        continue;
      }
      const auto drop = Move::drop(kind, to);
      auto next = position;
      detail::MoveAccess::make(next, drop);
      if (attacked(next, side)) {
        continue;
      }
      if (kind == Kind::Pawn && attacked(next, next.turn()) && board_moves(next).empty()) {
        continue;
      }
      moves.push_back(drop);
    }
  }
  return moves;
}

TEST_CASE("種々の開始局面から固定乱数で指し進め、全探索した合法手集合と照合する") {
  std::minstd_rand random(4816);
  constexpr std::array<std::string_view, 5> starts{"lnsgkgsnl/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL b - 1",
                                                   "2Rskl3/9/4G4/9/9/9/9/9/8K b P 1",
                                                   "k8/9/9/9/9/9/9/9/8K w RBGSNLPrbgsnlp 1",
                                                   "k3r4/9/9/9/9/7b1/9/9/4K4 b GSNL 1",
                                                   "8k/9/9/9/4+b4/9/4g4/9/3LKL3 w p 1"};
  for (const auto start : starts) {
    auto position = Position::from_sfen(start).value();
    for (int ply = 0; ply < 60; ++ply) {
      INFO(position.sfen());
      const auto moves = position.legal_moves();
      const auto expected = reference_moves(position);
      REQUIRE(std::ranges::is_permutation(moves, expected));
      if (moves.empty()) {
        break;
      }
      detail::MoveAccess::make(position, moves.at(random() % moves.size()));
    }
  }
}
} // namespace
} // namespace chinpansy
