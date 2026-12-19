#pragma once
#include "chinpansy/game.hpp"
#include "chinpansy/move.hpp"
#include "chinpansy/position.hpp"
#include "chinpansy/search.hpp"
#include "chinpansy/types.hpp"
#include "see.hpp"
#include <algorithm>
#include <array>
#include <cstdlib>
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
  void decay() {
    for (auto &side : history_) {
      for (auto &value : side) {
        value /= 2;
      }
    }
  }

  void
  prepare(const Game &game, Frame &frame, PackedMove hint, bool captures_only, const SearchOptions &options) const {
    auto &list = frame.candidates;
    list.clear();
    list.reserve(game.legal_moves().size());
    for (const auto move : game.legal_moves()) {
      if (tactical(move)) {
        list.push_back(exchange(game.position(), move, options.see));
      } else if (!captures_only) {
        list.push_back({.move = move, .priority = quiet(game.position().turn(), move, frame, options)});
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

  void cutoff(Color side, int depth, std::span<const Candidate> tried, Frame &frame, const SearchOptions &options) {
    const auto move = tried.back().move;
    if (depth <= 0 || tactical(move)) {
      return;
    }
    if (options.killers) {
      frame.remember(move.packed());
    }
    if (options.history) {
      const int bonus = std::min(2048, 32 * depth * depth);
      reward(side, move, bonus);
      for (const auto &earlier : tried.first(tried.size() - 1)) {
        if (!earlier.skipped && !tactical(earlier.move)) {
          reward(side, earlier.move, -bonus / 2);
        }
      }
    }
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

  [[nodiscard]] int quiet(Color side, Move move, const Frame &frame, const SearchOptions &options) const {
    const auto packed = move.packed();
    if (options.killers && packed == frame.killers.front()) {
      return 30000;
    }
    if (options.killers && packed == frame.killers.back()) {
      return 20000;
    }
    return options.history ? history_.at(std::to_underlying(side)).at(std::to_underlying(packed)) : 0;
  }

  void reward(Color side, Move move, int bonus) {
    auto &value = history_.at(std::to_underlying(side)).at(std::to_underlying(move.packed()));
    value += bonus - ((std::abs(bonus) * value) / 12000);
  }

  // 静かな手には成りビットが立たない。移動元（駒打ちを含む）と移動先で索引する。
  std::array<std::array<int, 1U << 14U>, 2> history_{};
};
} // namespace chinpansy::detail
