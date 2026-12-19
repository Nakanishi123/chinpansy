#include "see.hpp"
#include "chinpansy/bitboard.hpp"
#include "chinpansy/move.hpp"
#include "chinpansy/position.hpp"
#include "chinpansy/types.hpp"
#include "move_access.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <initializer_list>
#include <optional>
#include <span>
#include <utility>

namespace chinpansy::detail {
int piece_value(Kind kind) {
  constexpr std::array values{0, 100, 300, 320, 450, 550, 800, 1000, 20000, 550, 550, 550, 550, 1000, 1200};
  return values.at(std::to_underlying(kind));
}

namespace {
int capture_value(Kind kind) {
  return piece_value(kind) + piece_value(unpromote(kind));
}

int gain(Move move) {
  const auto kind = move.moving();
  const int bonus = move.is_promotion() ? piece_value(promote(kind)) - piece_value(kind) : 0;
  return capture_value(move.captured()) + bonus;
}

constexpr unsigned bit(Kind kind) {
  return 1U << std::to_underlying(kind);
}

constexpr unsigned mask(std::initializer_list<Kind> kinds) {
  unsigned result = 0;
  for (const auto kind : kinds) {
    result |= bit(kind);
  }
  return result;
}

struct Direction {
  int file;
  int rank;
  unsigned step;
  unsigned slide;
};

// 着地点から先手の攻め駒を逆引きする。後手では段方向だけ反転する。
constexpr auto directions() {
  using enum Kind;
  constexpr auto gold = mask({Gold, Tokin, ProLance, ProKnight, ProSilver});
  constexpr auto straight = gold | mask({King, Horse});
  constexpr auto diagonal = mask({King, Dragon, Silver});
  constexpr auto rook = mask({Rook, Dragon});
  constexpr auto bishop = mask({Bishop, Horse});
  return std::array<Direction, 10>{{
      {.file = 0, .rank = 1, .step = straight | mask({Pawn, Silver}), .slide = rook | bit(Lance)},
      {.file = 1, .rank = 1, .step = diagonal | gold, .slide = bishop},
      {.file = -1, .rank = 1, .step = diagonal | gold, .slide = bishop},
      {.file = 1, .rank = 0, .step = straight, .slide = rook},
      {.file = -1, .rank = 0, .step = straight, .slide = rook},
      {.file = 0, .rank = -1, .step = straight, .slide = rook},
      {.file = 1, .rank = -1, .step = diagonal, .slide = bishop},
      {.file = -1, .rank = -1, .step = diagonal, .slide = bishop},
      {.file = 1, .rank = 2, .step = bit(Knight), .slide = 0},
      {.file = -1, .rank = 2, .step = bit(Knight), .slide = 0},
  }};
}

struct Ray {
  std::array<Square, 8> squares{};
  std::size_t length = 0;
};

constexpr auto paths = directions();

consteval auto build_rays(Color side) {
  std::array<std::array<Ray, paths.size()>, 81> table{};
  for (std::size_t index = 0; index < table.size(); ++index) {
    const auto to = static_cast<Square>(index);
    for (std::size_t i = 0; i < paths.size(); ++i) {
      const auto &path = paths.at(i);
      auto &ray = table.at(index).at(i);
      const int dy = side == Color::Black ? path.rank : -path.rank;
      for (int step = 1; step <= (path.slide == 0 ? 1 : 8); ++step) {
        const int file = file_of(to) + (step * path.file);
        const int rank = rank_of(to) + (step * dy);
        if (file < 1 || file > 9 || rank < 1 || rank > 9) {
          break;
        }
        ray.squares.at(ray.length++) = square(file, rank);
      }
    }
  }
  return table;
}

constexpr std::array rays{build_rays(Color::Black), build_rays(Color::White)};

struct Attacker {
  Square from;
  Kind kind;
  int cost;
};

std::optional<Attacker> nearest(const Position &position, Bitboard occupied, const Ray &ray, Direction path) {
  for (const auto sq : std::span{ray.squares}.first(ray.length)) {
    if (!occupied.test(sq)) {
      continue;
    }
    const auto piece = position.at(sq);
    const auto attacking = path.slide | (sq == ray.squares.front() ? path.step : 0U);
    if (piece.color == position.turn() && (bit(piece.kind) & attacking) != 0) {
      return Attacker{.from = sq, .kind = piece.kind, .cost = capture_value(piece.kind)};
    }
    break;
  }
  return std::nullopt;
}

bool in_camp(Color side, Square sq) {
  return side == Color::Black ? rank_of(sq) <= 3 : rank_of(sq) >= 7;
}

// 取り返すたびに空いた筋・斜線を引き直す。候補のうち自玉が安全な最安の一手だけを進める。
std::optional<Move> recapture(Position &position, Square to) {
  const auto side = position.turn();
  const auto occupied = position.occupied(side) | position.occupied(opposite(side));
  const auto &lines = rays.at(std::to_underlying(side)).at(std::to_underlying(to));
  std::array<Attacker, paths.size()> sources{};
  std::size_t count = 0;
  for (std::size_t i = 0; i < paths.size(); ++i) {
    if (const auto source = nearest(position, occupied, lines.at(i), paths.at(i))) {
      sources.at(count++) = *source;
    }
  }
  const auto candidates = std::span{sources}.first(count);
  std::ranges::sort(candidates, [](const Attacker &a, const Attacker &b) {
    return a.cost == b.cost ? a.from < b.from : a.cost < b.cost;
  });
  for (const auto &attacker : candidates) {
    const auto kind = attacker.kind;
    const bool promotion = promote(kind) != kind && (in_camp(side, attacker.from) || in_camp(side, to));
    const auto move = Move::normal(attacker.from, to, promotion, kind, position.at(to).kind);
    MoveAccess::make(position, move);
    if (!position.in_check(side)) {
      return move;
    }
    MoveAccess::unmake(position, move);
  }
  return std::nullopt;
}

// 最初の一手以外は、取り返さず交換を打ち切ってもよい。毎回盤上の駒が1枚減る。
int continuation(Position &position, Square to) {
  if (position.at(to).kind != Kind::King) {
    if (const auto reply = recapture(position, to)) {
      return std::max(0, gain(*reply) - continuation(position, to));
    }
  }
  return 0;
}
} // namespace

int see(const Position &position, Move move) {
  auto scratch = position;
  MoveAccess::make(scratch, move);
  return gain(move) - continuation(scratch, move.to());
}
} // namespace chinpansy::detail
