#pragma once
#include "chinpansy/game.hpp"
#include "chinpansy/move.hpp"
#include "chinpansy/position.hpp"
#include "chinpansy/search.hpp"
#include "chinpansy/types.hpp"
#include "see.hpp"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace chinpansy::detail {

struct Candidate {
  Move move;
  int priority;
  bool losing = false;
  bool skipped = false;
  PackedMove packed{};
};

inline bool tactical(Move move) {
  return move.captured() != Kind::Empty || move.is_promotion();
}

struct Frame {
  std::vector<Move> saved;
  std::vector<Candidate> candidates;
  std::array<PackedMove, 2> killers{};

  void remember(PackedMove move) {
    if (killers.front() != move) {
      killers.back() = killers.front();
      killers.front() = move;
    }
  }
};

class MoveOrder {
public:
  void clear() {
    for (auto &side : history_) {
      side.fill(0);
    }
    continuation_.fill({});
  }

  void decay() {
    for (auto &side : history_) {
      for (auto &value : side) {
        value /= 2;
      }
    }
    for (auto &entry : continuation_) {
      entry.score /= 2;
    }
  }

  void
  prepare(const Game &game, Frame &frame, PackedMove hint, bool captures_only, const SearchOptions &options) const {
    auto &list = frame.candidates;
    list.clear();
    list.reserve(game.legal_moves().size());
    const auto side = game.position().turn();
    const auto tag = options.continuation && !captures_only ? context(side, game.last_move()) : std::nullopt;
    for (const auto move : game.legal_moves()) {
      if (tactical(move)) {
        list.push_back(exchange(game.position(), move, options.see));
      } else if (!captures_only) {
        list.push_back({.move = move, .priority = quiet(side, move, frame, options, tag)});
      } else {
        continue;
      }
      list.back().packed = move.packed();
      if (list.back().packed == hint) {
        list.back().priority = 100000;
      }
    }
    // 同点の順序も固定する。部分探索で標準ライブラリごとに異なる手を省かないため。
    std::ranges::sort(list, [](const Candidate &a, const Candidate &b) {
      return a.priority == b.priority ? a.packed < b.packed : a.priority > b.priority;
    });
  }

  void cutoff(Color side,
              int depth,
              std::span<const Candidate> tried,
              Frame &frame,
              const SearchOptions &options,
              std::optional<Move> previous = std::nullopt) {
    if (depth <= 0 || tried.empty() || tried.back().skipped) {
      return;
    }
    const auto move = tried.back().move;
    if (tactical(move)) {
      return;
    }
    if (options.killers) {
      frame.remember(move.packed());
    }
    const auto tag = options.continuation ? context(side, previous) : std::nullopt;
    if (!options.history && !tag) {
      return;
    }
    const int bounded_depth = std::min(depth, 8);
    const int bonus = 32 * bounded_depth * bounded_depth;
    for (const auto &earlier : tried.first(tried.size() - 1)) {
      if (!earlier.skipped && !tactical(earlier.move)) {
        // 同じ駒種で同じ升に移動する応手は、移動元が異なっても継続履歴では同一。
        const auto penalty_tag = tag && action(earlier.move) == action(move) ? std::nullopt : tag;
        reward(side, earlier.move, -bonus / 2, options.history, penalty_tag);
      }
    }
    reward(side, move, bonus, options.history, tag);
  }

private:
  static Candidate exchange(const Position &position, Move move, bool use_see) {
    const int gain = piece_value(move.captured()) + piece_value(unpromote(move.captured()));
    const int promotion = move.is_promotion() ? piece_value(promote(move.moving())) - piece_value(move.moving()) : 0;
    const int cost = piece_value(move.moving());
    const int balance = use_see ? see(position, move) : 0;
    // 取り返されて損な交換は静かな手の後へ。成りと安い駒での取りを優先する。
    const int group = balance < 0 ? -40000 : 50000;
    return {.move = move, .priority = group + gain + promotion + balance - (cost / 8), .losing = balance < 0};
  }

  using Tag = std::optional<std::uint16_t>;
  struct Continuation {
    std::uint16_t tag{};
    std::int16_t score{};
  };

  // 直前手も応手も着手後の駒種と着地点で区別する。
  static constexpr std::size_t action_count = std::size_t{15} * 81;
  static constexpr std::size_t slots = 1U << 14U;

  static std::uint16_t action(Move move) {
    const auto kind = move.is_promotion() ? promote(move.moving()) : move.moving();
    return static_cast<std::uint16_t>((std::to_underlying(kind) * 81) + std::to_underlying(move.to()));
  }

  static Tag context(Color side, std::optional<Move> previous) {
    if (!previous) {
      return std::nullopt;
    }
    return static_cast<std::uint16_t>((std::to_underlying(side) * action_count) + action(*previous));
  }

  // 同一タグ内では応手の索引は必ず異なる。他の直前手との衝突はタグで見分ける。
  static std::size_t slot(std::uint16_t tag, Move move) {
    return ((tag * action_count) + action(move)) % slots;
  }

  [[nodiscard]] int quiet(Color side, Move move, const Frame &frame, const SearchOptions &options, Tag tag) const {
    const auto packed = move.packed();
    if (options.killers && packed == frame.killers.front()) {
      return 30000;
    }
    if (options.killers && packed == frame.killers.back()) {
      return 20000;
    }
    int score = options.history ? history_.at(std::to_underlying(side)).at(std::to_underlying(packed)) : 0;
    if (tag) {
      const auto &entry = continuation_.at(slot(*tag, move));
      if (entry.tag == *tag) {
        score += (entry.score * std::min<int>(options.tuning.continuation_percent, 100)) / 100;
      }
    }
    return score;
  }

  static void adjust(std::int16_t &score, int bonus, int limit) {
    score = static_cast<std::int16_t>(score + bonus - ((std::abs(bonus) * score) / limit));
  }

  void reward(Color side, Move move, int bonus, bool history, Tag tag) {
    if (history) {
      adjust(history_.at(std::to_underlying(side)).at(std::to_underlying(move.packed())), bonus, 12000);
    }
    if (tag) {
      auto &entry = continuation_.at(slot(*tag, move));
      if (entry.tag != *tag) {
        entry = {.tag = *tag};
      }
      adjust(entry.score, bonus, 6000);
    }
  }

  // 静かな手には成りビットが立たない。移動元（駒打ちを含む）と移動先で索引する。
  // 通常履歴と継続履歴は各64KiB。合計の最大値18000は第2キラーより低い。
  std::array<std::array<std::int16_t, 1U << 14U>, 2> history_{};
  std::array<Continuation, slots> continuation_{};
};
} // namespace chinpansy::detail
