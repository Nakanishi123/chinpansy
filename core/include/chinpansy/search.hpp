#pragma once
#include "chinpansy/game.hpp"
#include "chinpansy/move.hpp"
#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>

namespace chinpansy {
class Mini;

// 比較実験用。無効にしても合法手生成と終局判定は変わらない。
struct SearchOptions {
  bool table = true;
  bool history = true;
  bool killers = true;
  bool see = true;
  bool prune_exchanges = true;
  bool lmr = true;
  bool aspiration = true;
  bool futility = true;
  bool late_pruning = true;
};

struct Limits {
  int depth = 64;
  std::uint64_t nodes = 0;
  std::chrono::milliseconds time{0};
  SearchOptions options{};
  // 静止探索も含む安全上限（1～128）。王手中のみ最後の回避をもう1手許す。
  int ply_limit = 128;
};

struct SearchStats {
  std::uint64_t qnodes = 0;
  std::uint64_t evaluations = 0;
  std::uint64_t cached_evaluations = 0;
  std::uint64_t table_cutoffs = 0;
  std::uint64_t reductions = 0;
  std::uint64_t researches = 0;
  std::uint64_t exchange_prunes = 0;
  std::uint64_t futility_prunes = 0;
  std::uint64_t aspiration_retries = 0;
  std::uint64_t late_prunes = 0;
};

struct SearchResult {
  std::optional<Move> move;
  int score = 0;
  int depth = 0;
  std::uint64_t nodes = 0;
  SearchStats stats{};
};

// 1モデル・1探索スレッドごとに作成する。探索間で置換表と作業領域を再利用する。
class Searcher {
public:
  explicit Searcher(Mini model);
  ~Searcher();
  Searcher(const Searcher &) = delete;
  Searcher &operator=(const Searcher &) = delete;
  Searcher(Searcher &&) = delete;
  Searcher &operator=(Searcher &&) = delete;

  [[nodiscard]] const Mini &model() const;
  void new_game();
  [[nodiscard]] SearchResult run(const Game &game, Limits limits, const std::atomic_bool &stop);

private:
  struct Storage;
  std::unique_ptr<Storage> storage_;
};

// 評価値は手番視点。勝敗の確定値は±(30000−手数)。終局・宣言可なら指し手なし。
// ノード数と時間は0で無制限。深さ0の結果は反復完了前の代替手を表す。
[[nodiscard]] SearchResult search(const Game &game, const Mini &model, Limits limits, const std::atomic_bool &stop);
} // namespace chinpansy
