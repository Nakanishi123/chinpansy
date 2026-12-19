#pragma once
#include "chinpansy/move.hpp"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace chinpansy::detail {
constexpr int win = 30000;
constexpr int infinity = 31000;
constexpr int eval_limit = 28000;
constexpr int max_ply = 128;

struct Node {
  int depth;
  int ply;
  std::uint64_t path;
  int extensions = 0;
  bool artificial = false;

  // 同じ着手列でも延長の残り回数が違えば、探索値の有効範囲が異なる。
  [[nodiscard]] std::uint64_t scope() const {
    return path ^ static_cast<std::uint64_t>(extensions);
  }
};

struct Window {
  int alpha;
  int beta;
  // 子のβは親の−α。子の得点がβ未満なら、符号を戻すと親のαを更新し得る。
  [[nodiscard]] bool improves_parent(int child_score) const {
    return child_score < beta;
  }
  [[nodiscard]] bool narrow() const {
    return beta == alpha + 1;
  }
};

enum class Bound : std::uint8_t { None, Exact, Lower, Upper };

inline Bound classify(int score, Window window) {
  if (score <= window.alpha) {
    return Bound::Upper;
  }
  return score >= window.beta ? Bound::Lower : Bound::Exact;
}

// 勝敗の確定値だけを局面からの距離に直して保存する。
inline int adjust_distance(int score, int offset) {
  if (score > eval_limit) {
    return score + offset;
  }
  if (score < -eval_limit) {
    return score - offset;
  }
  return score;
}

struct Entry {
  std::uint64_t key{};
  std::uint64_t path{};
  std::uint32_t generation{};
  int score{};
  int evaluation = infinity;
  PackedMove move{};
  std::int8_t depth{};
  Bound bound{};

  [[nodiscard]] std::optional<int> cutoff(Node node, Window window, std::uint32_t current) const {
    // 手順・対局履歴・手数制限は探索値に影響する。局面だけで共有するのは静的評価と候補手のみ。
    if (generation != current || path != node.scope() || node.ply == 0 || bound == Bound::None || node.artificial) {
      return std::nullopt;
    }
    // 静止探索の残り手数が異なる値を通常探索や他の静止探索に流用しない。
    if (node.depth > 0 ? depth < node.depth : depth != node.depth) {
      return std::nullopt;
    }
    const int value = adjust_distance(score, -node.ply);
    if (bound == Bound::Exact || (bound == Bound::Lower && value >= window.beta) ||
        (bound == Bound::Upper && value <= window.alpha)) {
      return value;
    }
    return std::nullopt;
  }
};

class SearchTable {
public:
  SearchTable() : buckets_(bucket_count) {}

  void clear() {
    std::ranges::fill(buckets_, Bucket{});
    generation_ = 0;
  }

  void next_search() {
    if (++generation_ == 0) {
      clear();
      ++generation_;
    }
  }

  [[nodiscard]] std::uint32_t generation() const {
    return generation_;
  }

  [[nodiscard]] Entry lookup(std::uint64_t key) const {
    for (const auto &entry : buckets_.at(key % bucket_count)) {
      if (entry.key == key && entry.generation != 0) {
        return entry;
      }
    }
    return {.key = key};
  }

  void save(Entry entry) {
    auto &bucket = buckets_.at(entry.key % bucket_count);
    auto &target = slot(bucket, entry.key);
    // 再探索中に同じ局面の深い結果が得られた場合は残す。
    if (target.key == entry.key && target.generation == generation_ && target.depth > entry.depth) {
      if (entry.evaluation != infinity) {
        target.evaluation = entry.evaluation;
      }
      return;
    }
    entry.generation = generation_;
    target = entry;
  }

private:
  using Bucket = std::array<Entry, 2>;
  static constexpr std::size_t bucket_count = (std::size_t{16} * 1024 * 1024) / sizeof(Bucket);

  Entry &slot(Bucket &bucket, std::uint64_t key) const {
    for (auto &entry : bucket) {
      if (entry.key == key && entry.generation != 0) {
        return entry;
      }
    }
    // 優先して空き、古い探索、浅い結果の順に置き換える。
    const auto priority = [this](const Entry &entry) {
      if (entry.generation == 0) {
        return -1000;
      }
      return (entry.generation == generation_ ? 256 : 0) + entry.depth;
    };
    return priority(bucket.front()) <= priority(bucket.back()) ? bucket.front() : bucket.back();
  }

  std::vector<Bucket> buckets_;
  std::uint32_t generation_ = 0;
};
} // namespace chinpansy::detail
