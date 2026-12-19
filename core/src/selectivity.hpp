#pragma once

#include "chinpansy/move.hpp"
#include "chinpansy/search.hpp"
#include "chinpansy/types.hpp"
#include "move_order.hpp"
#include "search_table.hpp"
#include "see.hpp"
#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdlib>

namespace chinpansy::detail {
// 先頭3手、駒取り・成り、置換表・キラーの手と王手回避は削減しない。
// 王手を掛ける手かどうかは実際に進めてから判定する。
inline int reduction(
    Node node, std::size_t index, const Candidate &candidate, bool checked, bool narrow, const SearchOptions &options) {
  if (!options.lmr || node.depth < 3 || index < 3 || checked || tactical(candidate.move) ||
      candidate.priority >= 20000) {
    return 0;
  }
  if (!options.adaptive_lmr) {
    const int extra = (index >= 10 && node.depth >= 4 ? 1 : 0) + (index >= 22 && node.depth >= 6 ? 1 : 0);
    return std::min(node.depth - 2, 1 + extra);
  }
  // 深さと順位の対数を整数で近似する。履歴の良い応手は保護し、非PVや失敗の多い手は浅く試す。
  const int depth_band = std::bit_width(static_cast<unsigned>(node.depth)) - 1;
  const int rank_band = std::bit_width(index + 1) - 1;
  const int base = 1 + ((depth_band * rank_band - 2) / 4);
  const int late = narrow && node.depth >= 5 && index >= 6 ? 1 : 0;
  const int threshold = std::max<int>(1, options.tuning.lmr_history);
  const int history = (candidate.priority <= -threshold ? 1 : 0) - (candidate.priority >= threshold ? 1 : 0);
  return std::clamp(base + late + history, 0, node.depth - 2);
}

// 手番視点の静的評価と、取る駒の盤上・持ち駒双方の価値から見積もる。
// 詰み・成り・王手はこの見積もりで省かない。王手判定は候補を絞った後に呼び出し側で行う。
inline bool below_delta(int stand_pat, int alpha, Move move, SearchTuning tuning) {
  if (std::abs(alpha) >= eval_limit || move.is_promotion() || move.captured() == Kind::Empty) {
    return false;
  }
  const auto captured = move.captured();
  return stand_pat + piece_value(captured) + piece_value(unpromote(captured)) + tuning.delta_margin <= alpha;
}
} // namespace chinpansy::detail
