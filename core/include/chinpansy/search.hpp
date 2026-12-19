#pragma once
#include "chinpansy/game.hpp"
#include "chinpansy/move.hpp"
#include <atomic>
#include <chrono>
#include <cstdint>
#include <optional>

namespace chinpansy {
class Mini;

struct Limits {
  int depth = 64;
  std::uint64_t nodes = 0;
  std::chrono::milliseconds time{0};
};

struct SearchResult {
  std::optional<Move> move;
  int score = 0;
  int depth = 0;
  std::uint64_t nodes = 0;
};

// 評価値は手番視点。勝敗の確定値は±(30000−手数)。終局・宣言可なら指し手なし。
// ノード数と時間は0で無制限。深さ0の結果は反復完了前の代替手を表す。
[[nodiscard]] SearchResult search(const Game &game, const Mini &model, Limits limits, const std::atomic_bool &stop);
} // namespace chinpansy
