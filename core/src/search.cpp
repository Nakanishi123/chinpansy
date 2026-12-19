#include "chinpansy/search.hpp"
#include "chinpansy/game.hpp"
#include "chinpansy/mini.hpp"
#include "chinpansy/move.hpp"
#include "move_order.hpp"
#include "search_access.hpp"
#include "search_table.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <utility>

namespace chinpansy {
namespace {
using detail::Candidate;
using detail::Entry;
using detail::eval_limit;
using detail::Frame;
using detail::infinity;
using detail::max_ply;
using detail::Node;
using detail::SearchAccess;
using detail::win;
using detail::Window;
using Clock = std::chrono::steady_clock;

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

struct Buffers {
  detail::SearchTable table;
  detail::MoveOrder order;
  std::array<Frame, max_ply + 1> frames;

  void begin() {
    table.next_search();
    order.decay();
    for (auto &frame : frames) {
      frame.killers = {};
    }
  }
};

struct Branch {
  Move move;
  bool scout;
  int reduction;
};

struct Outcome {
  int score;
  std::optional<Move> move;
};

// 遅い静かな手だけを浅く読む。王手を掛ける手は着手後に除外する。
int reduction(Node node, std::size_t index, const Candidate &candidate, bool checked) {
  if (node.depth < 3 || index < 3 || checked || detail::tactical(candidate.move) || candidate.priority >= 20000) {
    return 0;
  }
  const int extra = (index >= 10 && node.depth >= 4 ? 1 : 0) + (index >= 22 && node.depth >= 6 ? 1 : 0);
  return std::min(node.depth - 2, 1 + extra);
}

class Search {
public:
  Search(const Game &game, const Mini &model, Limits limits, const std::atomic_bool &stop, Buffers &buffers)
      : start_(Clock::now()), game_(game), evaluator_(model, game.position()), limits_(limits), stop_(stop),
        buffers_(buffers) {}

  SearchResult run() {
    if (const auto score = terminal(game_, 0)) {
      return {.move = std::nullopt, .score = *score};
    }
    result_.move = game_.legal_moves().front();
    buffers_.get().begin();
    limits_.ply_limit = std::clamp(limits_.ply_limit, 1, max_ply);
    const int max_depth = std::clamp(limits_.depth, 1, std::min(limits_.ply_limit, max_ply - 1));
    for (int depth = 1; depth <= max_depth; ++depth) {
      const auto score = iteration(depth);
      if (!score) {
        break;
      }
      result_.move = best_;
      result_.score = *score;
      result_.depth = depth;
      if (std::abs(*score) > eval_limit) {
        break;
      }
    }
    return result_;
  }

private:
  [[nodiscard]] bool interrupted() const {
    if (stop_.get().load(std::memory_order_relaxed) || (limits_.nodes != 0 && result_.nodes >= limits_.nodes)) {
      return true;
    }
    return limits_.time.count() != 0 &&
           std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start_) >= limits_.time;
  }

  std::optional<int> iteration(int depth) {
    const Node root{.depth = depth, .ply = 0, .path = game_.position().hash()};
    if (limits_.options.aspiration && depth >= 3) {
      for (const int radius : {64, 256}) {
        const Window bounds{.alpha = result_.score - radius, .beta = result_.score + radius};
        const auto score = visit(root, bounds);
        if (!score || (*score > bounds.alpha && *score < bounds.beta)) {
          return score;
        }
        ++result_.stats.aspiration_retries;
      }
    }
    return visit(root, {.alpha = -infinity, .beta = infinity});
  }

  Frame &frame(Node node) {
    return buffers_.get().frames.at(static_cast<std::size_t>(node.ply));
  }

  std::optional<int> descend(Node next, Window full, Branch branch) {
    const Window scout{.alpha = full.beta - 1, .beta = full.beta};
    if (branch.reduction > 0 && !SearchAccess::in_check(game_)) {
      ++result_.stats.reductions;
      auto shallow = next;
      shallow.depth -= branch.reduction;
      const auto reduced = visit(shallow, scout);
      if (!reduced || !full.improves_parent(*reduced)) {
        return reduced;
      }
      // 浅い結果だけで最善手やカットを決めない。元の深さで必ず再確認する。
      ++result_.stats.researches;
    }
    if (branch.scout) {
      const auto score = visit(next, scout);
      if (!score || !full.improves_parent(*score) || *score <= full.alpha) {
        return score;
      }
    }
    return visit(next, full);
  }

  std::optional<int> child(Node parent, Window window, Branch branch) {
    if (interrupted()) {
      return std::nullopt;
    }
    auto &saved = frame(parent).saved;
    evaluator_.update(game_.position(), branch.move, false);
    SearchAccess::push(game_, branch.move, saved);
    const Node next{
        .depth = parent.depth - 1, .ply = parent.ply + 1, .path = std::rotl(parent.path, 11) ^ game_.position().hash()};
    const auto value = descend(next, {.alpha = -window.beta, .beta = -window.alpha}, branch);
    SearchAccess::pop(game_, saved);
    evaluator_.update(game_.position(), branch.move, true);
    if (!value) {
      return std::nullopt;
    }
    return -*value;
  }

  int evaluate(Entry &entry) {
    if (entry.evaluation != infinity) {
      ++result_.stats.cached_evaluations;
    } else {
      ++result_.stats.evaluations;
      entry.evaluation = evaluator_.evaluate(game_.position());
    }
    return entry.evaluation;
  }

  void store(Node node, Window original, Entry entry, const Outcome &outcome) {
    if (outcome.move && node.ply == 0) {
      best_ = outcome.move;
    }
    if (!limits_.options.table) {
      return;
    }
    entry.path = node.path;
    entry.depth = static_cast<std::int8_t>(node.depth);
    entry.score = detail::adjust_distance(outcome.score, node.ply);
    entry.bound = detail::classify(outcome.score, original);
    if (outcome.move) {
      entry.move = outcome.move->packed();
    }
    buffers_.get().table.save(entry);
  }

  std::optional<int> visit(Node node, Window window) {
    if (interrupted()) {
      return std::nullopt;
    }
    ++result_.nodes;
    if (node.depth <= 0) {
      ++result_.stats.qnodes;
    }
    if (const auto score = terminal(game_, node.ply)) {
      return score;
    }
    if (node.ply >= limits_.ply_limit) {
      // 安全上限はこの枝だけを止める。王手中は静止評価せず回避手を読んでから打ち切る。
      if (!SearchAccess::in_check(game_)) {
        ++result_.stats.evaluations;
        return evaluator_.evaluate(game_.position());
      }
      if (node.ply > limits_.ply_limit) {
        // 回避が逆王手で、かつ上の終局判定でも未決着なら中立値とする。
        return 0;
      }
    }
    const auto key = game_.position().hash();
    auto &table = buffers_.get().table;
    Entry entry{.key = key};
    if (limits_.options.table) {
      entry = table.lookup(key);
      if (const auto score = entry.cutoff(node, window, table.generation())) {
        ++result_.stats.table_cutoffs;
        return score;
      }
    }
    const auto result = search_node(node, window, entry);
    if (!result) {
      return std::nullopt;
    }
    store(node, window, entry, *result);
    return result->score;
  }

  std::optional<Outcome> search_node(Node node, Window window, Entry &entry) {
    const bool checked = SearchAccess::in_check(game_);
    // 王手中は静止探索の上限でも必ず回避手を読む。静的評価では打ち切らない。
    const bool quiet = node.depth <= 0 && !checked;
    int score = -infinity;
    if (quiet) {
      score = evaluate(entry);
      if (score >= window.beta || node.depth <= -4) {
        return Outcome{.score = score, .move = std::nullopt};
      }
    } else if (can_prune(node, window, checked) && evaluate(entry) >= window.beta + (180 * node.depth)) {
      ++result_.stats.futility_prunes;
      return Outcome{.score = window.beta, .move = std::nullopt};
    }
    auto &current = frame(node);
    buffers_.get().order.prepare(game_, current, entry.move, quiet, limits_.options);
    return expand(node, window, score, checked);
  }

  [[nodiscard]] bool can_prune(Node node, Window window, bool checked) const {
    return limits_.options.futility && node.ply > 0 && !checked && node.depth > 0 && node.depth <= 2 &&
           window.narrow() && std::abs(window.beta) < eval_limit;
  }

  // 浅い非PV節点の後方にある、履歴の評価が低い静かな手だけを対象とする。
  bool skip_late(Node node, Window window, bool checked, std::size_t index, const Candidate &candidate) {
    if (!limits_.options.late_pruning || node.depth < 1 || node.depth > 2 || !window.narrow() || checked ||
        index < (node.depth == 1 ? 6U : 15U) || candidate.priority > 0 || detail::tactical(candidate.move) ||
        std::abs(window.alpha) >= eval_limit || SearchAccess::gives_check(game_, candidate.move)) {
      return false;
    }
    ++result_.stats.late_prunes;
    return true;
  }

  bool skip(Node node, bool checked, const Candidate &candidate) {
    if (node.depth > 0 || checked || !limits_.options.prune_exchanges || !candidate.losing ||
        candidate.move.is_promotion() || SearchAccess::gives_check(game_, candidate.move)) {
      return false;
    }
    ++result_.stats.exchange_prunes;
    return true;
  }

  std::optional<Outcome> expand(Node node, Window window, int score, bool checked) {
    auto &current = frame(node);
    const std::span<Candidate> moves{current.candidates};
    std::optional<Move> best;
    for (std::size_t index = 0; index < moves.size(); ++index) {
      auto &candidate = moves[index];
      if (skip(node, checked, candidate) ||
          (score >= -eval_limit && skip_late(node, window, checked, index, candidate))) {
        candidate.skipped = true;
        continue;
      }
      window.alpha = std::max(window.alpha, score);
      const Branch branch{.move = candidate.move,
                          .scout = best && node.depth > 1 && !window.narrow(),
                          .reduction = limits_.options.lmr ? reduction(node, index, candidate, checked) : 0};
      const auto value = child(node, window, branch);
      if (!value) {
        return std::nullopt;
      }
      if (*value > score) {
        score = *value;
        best = candidate.move;
      }
      if (score >= window.beta) {
        buffers_.get().order.cutoff(
            game_.position().turn(), node.depth, moves.first(index + 1), current, limits_.options);
        break;
      }
      // 終局判定済みなので最短でもあと一手。それより良い手はない。
      if (score == win - node.ply - 1) {
        break;
      }
    }
    return Outcome{.score = score, .move = best};
  }

  Clock::time_point start_;
  Game game_;
  MiniEvaluator evaluator_;
  Limits limits_;
  std::reference_wrapper<const std::atomic_bool> stop_;
  std::reference_wrapper<Buffers> buffers_;
  SearchResult result_{};
  std::optional<Move> best_;
};
} // namespace

struct Searcher::Storage {
  Mini model;
  Buffers buffers;
  explicit Storage(Mini source) : model(std::move(source)) {}
};

Searcher::Searcher(Mini model) : storage_(std::make_unique<Storage>(std::move(model))) {}
Searcher::~Searcher() = default;
const Mini &Searcher::model() const {
  return storage_->model;
}
void Searcher::new_game() {
  storage_->buffers.table.clear();
  storage_->buffers.order = {};
}
SearchResult Searcher::run(const Game &game, Limits limits, const std::atomic_bool &stop) {
  return Search(game, model(), limits, stop, storage_->buffers).run();
}
SearchResult search(const Game &game, const Mini &model, Limits limits, const std::atomic_bool &stop) {
  return Searcher(model).run(game, limits, stop);
}
} // namespace chinpansy
