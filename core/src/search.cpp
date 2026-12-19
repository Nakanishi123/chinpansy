#include "chinpansy/search.hpp"
#include "chinpansy/game.hpp"
#include "chinpansy/mini.hpp"
#include "chinpansy/move.hpp"
#include "chinpansy/types.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

namespace chinpansy {
namespace {
using Clock = std::chrono::steady_clock;
constexpr int win = 30000;
constexpr int infinity = 31000;
constexpr int eval_limit = 28000;
constexpr int max_ply = 128;

std::optional<int> terminal(const Game &game, int ply) {
  if (const auto result = game.result()) {
    if (!result->winner) {
      return 0;
    }
    return *result->winner == game.position().turn() ? win - ply : ply - win;
  }
  if (game.can_declare_win()) {
    return win - ply;
  }
  return std::nullopt;
}

enum class Bound : std::uint8_t { Exact, Lower, Upper };

struct Entry {
  std::uint64_t key{};
  std::uint64_t path{};
  int score{};
  PackedMove move{};
  std::uint8_t depth{};
  Bound bound{};
};

constexpr std::size_t table_size = (std::size_t{16} * 1024 * 1024) / sizeof(Entry);

struct Node {
  int depth;
  int ply;
  std::uint64_t path;
};

struct Window {
  int alpha;
  int beta;
};

// 確定した勝敗だけを局面からの距離に直して保存する。
int adjust_distance(int score, int offset) {
  if (score > eval_limit) {
    return score + offset;
  }
  if (score < -eval_limit) {
    return score - offset;
  }
  return score;
}

std::optional<int> probe(const Entry &entry, Node node, Window window) {
  if (entry.path != node.path || std::cmp_less(entry.depth, node.depth) || node.ply == 0) {
    return std::nullopt;
  }
  const int score = adjust_distance(entry.score, -node.ply);
  if (entry.bound == Bound::Exact || (entry.bound == Bound::Lower && score >= window.beta) ||
      (entry.bound == Bound::Upper && score <= window.alpha)) {
    return score;
  }
  return std::nullopt;
}

Bound classify(int score, Window window) {
  if (score <= window.alpha) {
    return Bound::Upper;
  }
  return score >= window.beta ? Bound::Lower : Bound::Exact;
}

struct Candidate {
  Move move;
  int priority;
};

int priority(Move move, std::optional<PackedMove> hint) {
  if (move.packed() == hint) {
    return 100000;
  }
  constexpr std::array values{0, 1, 3, 3, 4, 5, 8, 10, 12, 5, 5, 5, 5, 10, 12};
  int score = move.is_promotion() ? 16 : 0;
  if (move.captured() != Kind::Empty) {
    score += (32 * values.at(std::to_underlying(move.captured()))) - values.at(std::to_underlying(move.moving()));
  }
  return score;
}

std::vector<Candidate> ordered(const Game &game, std::optional<PackedMove> hint, bool tactical_only) {
  // play/undoで合法手への参照が失効するので、指し手を値で保持する。
  std::vector<Candidate> moves;
  moves.reserve(game.legal_moves().size());
  for (const auto move : game.legal_moves()) {
    if (!tactical_only || move.captured() != Kind::Empty || move.is_promotion()) {
      moves.push_back({.move = move, .priority = priority(move, hint)});
    }
  }
  std::ranges::sort(moves, std::greater{}, &Candidate::priority);
  return moves;
}

class Search {
public:
  Search(const Game &game, const Mini &model, Limits limits, const std::atomic_bool &stop, Clock::time_point start)
      : game_(game), evaluator_(model, game.position()), limits_(limits), stop_(stop), start_(start),
        table_(table_size) {}

  SearchResult run(SearchResult result) {
    const int max_depth = std::clamp(limits_.depth, 1, max_ply - 1);
    for (int depth = 1; depth <= max_depth; ++depth) {
      const auto score =
          visit({.depth = depth, .ply = 0, .path = game_.position().hash()}, {.alpha = -infinity, .beta = infinity});
      if (!score) {
        break;
      }
      result.move = best_;
      result.score = *score;
      result.depth = depth;
      if (*score > eval_limit || *score < -eval_limit) {
        break;
      }
    }
    result.nodes = nodes_;
    return result;
  }

private:
  [[nodiscard]] bool interrupted() const {
    if (stop_.get().load(std::memory_order_relaxed) || (limits_.nodes != 0 && nodes_ >= limits_.nodes)) {
      return true;
    }
    return limits_.time.count() != 0 &&
           std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start_) >= limits_.time;
  }

  std::optional<int> child(Node parent, Window window, Move move, bool scout) {
    if (interrupted()) {
      return std::nullopt;
    }
    evaluator_.update(game_.position(), move, false);
    if (!game_.play(move)) {
      throw std::logic_error("探索中に合法手の適用に失敗しました");
    }
    // 開始局面と実戦履歴は探索ごとに固定。経路が異なる局面の得点は共有しない。
    const Node next{
        .depth = parent.depth - 1, .ply = parent.ply + 1, .path = std::rotl(parent.path, 11) ^ game_.position().hash()};
    const Window full{.alpha = -window.beta, .beta = -window.alpha};
    auto value = visit(next, scout ? Window{.alpha = full.beta - 1, .beta = full.beta} : full);
    if (scout && value && *value < full.beta && *value > full.alpha) {
      value = visit(next, full);
    }
    if (!game_.undo()) {
      throw std::logic_error("探索中に巻き戻しに失敗しました");
    }
    evaluator_.update(game_.position(), move, true);
    if (!value) {
      return std::nullopt;
    }
    return -*value;
  }

  std::optional<int> visit(Node node, Window window) {
    if (interrupted() || node.ply >= max_ply) {
      return std::nullopt;
    }
    ++nodes_;
    if (const auto score = terminal(game_, node.ply)) {
      return score;
    }

    const auto &position = game_.position();
    const auto key = position.hash();
    const auto &entry = table_.at(key % table_size);
    std::optional<PackedMove> hint;
    if (node.depth > 0 && entry.depth != 0 && entry.key == key) {
      hint = entry.move;
      if (const auto score = probe(entry, node, window)) {
        return score;
      }
    }

    const bool quiet = node.depth <= 0 && !position.in_check(position.turn());
    int score = -infinity;
    if (quiet) {
      score = std::clamp(evaluator_.evaluate(position), -eval_limit, eval_limit);
      // 王手中は静止探索の深さにかかわらず、必ず合法な回避手を探索する。
      if (score >= window.beta || node.depth <= -4) {
        return score;
      }
    }
    return expand(node, window, score, ordered(game_, hint, quiet));
  }

  std::optional<int> expand(Node node, Window window, int score, const std::vector<Candidate> &moves) {
    const auto original = window;
    std::optional<Move> best;
    for (const auto &candidate : moves) {
      window.alpha = std::max(window.alpha, score);
      const bool scout = best && node.depth > 1 && window.beta > window.alpha + 1;
      const auto value = child(node, window, candidate.move, scout);
      if (!value) {
        return std::nullopt;
      }
      if (*value > score) {
        score = *value;
        best = candidate.move;
      }
      if (score >= window.beta) {
        break;
      }
    }
    if (node.depth > 0 && best) {
      const auto key = game_.position().hash();
      table_.at(key % table_size) = {.key = key,
                                     .path = node.path,
                                     .score = adjust_distance(score, node.ply),
                                     .move = best->packed(),
                                     .depth = static_cast<std::uint8_t>(node.depth),
                                     .bound = classify(score, original)};
      if (node.ply == 0) {
        best_ = *best;
      }
    }
    return score;
  }

  Game game_;
  MiniEvaluator evaluator_;
  Limits limits_;
  std::reference_wrapper<const std::atomic_bool> stop_;
  Clock::time_point start_;
  std::vector<Entry> table_;
  std::uint64_t nodes_ = 0;
  std::optional<Move> best_;
};
} // namespace

SearchResult search(const Game &game, const Mini &model, Limits limits, const std::atomic_bool &stop) {
  const auto start = Clock::now();
  if (const auto score = terminal(game, 0)) {
    return {.move = std::nullopt, .score = *score};
  }
  const SearchResult fallback{.move = game.legal_moves().front()};
  if (stop.load(std::memory_order_relaxed)) {
    return fallback;
  }
  return Search(game, model, limits, stop, start).run(fallback);
}
} // namespace chinpansy
