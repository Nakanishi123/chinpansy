#include "chinpansy/policy.hpp"
#include "chinpansy/game.hpp"
#include "chinpansy/move.hpp"
#include "chinpansy/types.hpp"
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <iterator>
#include <optional>
#include <ranges>

namespace chinpansy {
namespace {

enum class Intent : std::uint8_t { Any, Capture, Promote, Advance, Approach, Drop };

// まず行動を選ぶ。駒打ちの候補が何十手あっても、駒取りを試す頻度は変えない。
Intent intent_for(std::uint32_t roll) {
  if (roll < 8) {
    return Intent::Capture;
  }
  if (roll < 14) {
    return Intent::Promote;
  }
  if (roll < 36) {
    return Intent::Advance;
  }
  if (roll < 46) {
    return Intent::Approach;
  }
  if (roll < 51) {
    return Intent::Drop;
  }
  return Intent::Any;
}

int distance_to(Square from, Square target) {
  return std::abs(file_of(from) - file_of(target)) + std::abs(rank_of(from) - rank_of(target));
}

bool matches(Intent intent, Move move, Color side, Square enemy_king) {
  const auto from = move.from();
  switch (intent) {
  case Intent::Capture:
    return move.captured() != Kind::Empty;
  case Intent::Promote:
    return move.is_promotion();
  case Intent::Advance:
    return from && move.moving() != Kind::King &&
           (side == Color::Black ? rank_of(move.to()) < rank_of(*from) : rank_of(move.to()) > rank_of(*from));
  case Intent::Approach:
    return from && move.moving() != Kind::King && distance_to(move.to(), enemy_king) < distance_to(*from, enemy_king);
  case Intent::Drop:
    return move.is_drop();
  case Intent::Any:
    return true;
  }
  return false;
}

bool backtracks(Move move, std::optional<Move> previous) {
  return previous && move.captured() == Kind::Empty && move.from() == previous->to() && move.to() == previous->from();
}
} // namespace

std::uint32_t Player::draw(std::uint32_t bound) {
  // 標準ライブラリごとの分布実装に依存せず、剰余の偏りが出る余りを捨てる。
  constexpr auto range = std::uint64_t{1} << 32U;
  const auto limit = range - (range % bound);
  for (;;) {
    const auto value = random_();
    if (value < limit) {
      return static_cast<std::uint32_t>(value % bound);
    }
  }
}

std::optional<Move> Player::choose(const Game &game) {
  const auto moves = game.legal_moves();
  if (moves.empty()) {
    return std::nullopt;
  }
  if (moves.size() == 1) {
    return moves.front();
  }
  if (policy_ == Policy::Random) {
    return moves[draw(static_cast<std::uint32_t>(moves.size()))];
  }

  const auto side = game.position().turn();
  const auto enemy = game.position().king(opposite(side));
  const auto previous = game.last_move(1);
  const auto intent = intent_for(draw(100));
  const bool avoid_return = draw(8) != 0;
  const auto acceptable = [&](Move move) { return !avoid_return || !backtracks(move, previous); };
  const auto preferred = [&](Move move) { return acceptable(move) && matches(intent, move, side, enemy); };
  // 希望に合う手がないときは、往復を除いた合法手から選び直す。
  const bool use_intent = std::ranges::any_of(moves, preferred);
  const auto candidate = [&](Move move) { return use_intent ? preferred(move) : acceptable(move); };
  auto candidates = moves | std::views::filter(candidate);
  const auto count = std::ranges::distance(candidates);
  // 王手回避が同じマスに戻る成り・不成の二択しかない場合もある。
  if (count == 0) {
    return moves[draw(static_cast<std::uint32_t>(moves.size()))];
  }
  return *std::ranges::next(candidates.begin(), draw(static_cast<std::uint32_t>(count)));
}
} // namespace chinpansy
