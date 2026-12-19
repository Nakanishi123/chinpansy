#include "chinpansy/search.hpp"
#include "chinpansy/game.hpp"
#include "chinpansy/mini.hpp"
#include "chinpansy/move.hpp"
#include "mate.hpp"
#include "move_order.hpp"
#include "search_access.hpp"
#include "search_table.hpp"
#include "selectivity.hpp"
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
    if (const auto mate = probe_mate(max_depth)) {
      result_.move = mate->move;
      result_.score = win - mate->plies;
      result_.depth = mate->plies;
      return result_;
    }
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
  std::optional<detail::Mate> probe_mate(int depth) {
    // 最初の反復が始まる前に予算を使い切らない。証明に失敗しても不詰みとはみなさない。
    const std::uint64_t cap = limits_.options.tuning.mate_nodes;
    const auto budget = limits_.nodes == 0 ? cap : std::min(cap, limits_.nodes / 10);
    if (!limits_.options.mate_search || budget == 0 || interrupted()) {
      return std::nullopt;
    }
    return detail::find_mate(game_, depth, [&] {
      if (result_.stats.mate_nodes >= budget || interrupted() ||
          (limits_.time.count() != 0 &&
           std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start_) >= limits_.time / 10)) {
        return false;
      }
      ++result_.nodes;
      ++result_.stats.mate_nodes;
      return true;
    });
  }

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
      result_.stats.reduced_plies += static_cast<std::uint64_t>(branch.reduction);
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
    // 通常探索で回避が一手に限られる王手だけを延長する。試し読みや静止探索では延長しない。
    if (!full.narrow() && limits_.options.check_extension && next.depth >= 0 &&
        std::cmp_less(next.extensions, limits_.options.tuning.check_extensions) && next.ply < limits_.ply_limit &&
        SearchAccess::in_check(game_) && game_.legal_moves().size() == 1) {
      ++next.depth;
      ++next.extensions;
      ++result_.stats.check_extensions;
    }
    return visit(next, full);
  }

  std::optional<int> child(Node parent, Window window, Branch branch) {
    if (interrupted()) {
      return std::nullopt;
    }
    auto &saved = frame(parent).saved;
    evaluator_.update(game_.position(), branch.move, false);
    SearchAccess::push(game_, branch.move, saved, limits_.options.tactical_generation && parent.depth <= 1);
    Node next = parent;
    --next.depth;
    ++next.ply;
    next.path = std::rotl(parent.path, 11) ^ game_.position().hash();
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
    if (!limits_.options.table || node.artificial) {
      return;
    }
    entry.path = node.scope();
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
    if (limits_.options.table && !node.artificial) {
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
    } else if (can_try_null(node, window, checked) && evaluate(entry) >= window.beta && SearchAccess::can_pass(game_)) {
      const auto score_after_pass = null_probe(node, window);
      if (!score_after_pass) {
        return std::nullopt;
      }
      if (*score_after_pass >= window.beta && *score_after_pass <= eval_limit) {
        ++result_.stats.null_cutoffs;
        return Outcome{.score = window.beta, .move = std::nullopt};
      }
    }
    auto &current = frame(node);
    buffers_.get().order.prepare(game_, current, entry.move, quiet, limits_.options);
    return expand(node, window, score, checked);
  }

  [[nodiscard]] bool can_try_null(Node node, Window window, bool checked) const {
    return limits_.options.null_move && limits_.options.tuning.null_reduction != 0 && !node.artificial && !checked &&
           node.ply > 0 && node.depth >= 3 && window.narrow() && std::abs(window.alpha) < eval_limit &&
           std::abs(window.beta) < eval_limit;
  }

  std::optional<int> null_probe(Node node, Window window) {
    // 手番を渡してもβ以上なら枝を切る。両視点の特徴量は手番以外の局面が同じなので共用できる。
    // 仮想の枝は実戦履歴、置換表、履歴学習から切り離し、二度目のパスを許さない。
    ++result_.stats.null_searches;
    auto original = std::exchange(game_, SearchAccess::passed(game_));
    node.artificial = true;
    const int reduction = limits_.options.tuning.null_reduction + (node.depth / 5);
    node.depth = std::max(0, node.depth - 1 - reduction);
    ++node.ply;
    const auto value = visit(node, {.alpha = -window.beta, .beta = -window.alpha});
    game_ = std::move(original);
    if (!value) {
      return std::nullopt;
    }
    return -*value;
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

  bool skip_exchange(Node node, bool checked, const Candidate &candidate, int stand_pat, int alpha) {
    if (node.depth > 0 || checked || candidate.move.is_promotion()) {
      return false;
    }
    const bool losing = limits_.options.prune_exchanges && candidate.losing;
    const bool delta =
        limits_.options.delta_pruning && detail::below_delta(stand_pat, alpha, candidate.move, limits_.options.tuning);
    if ((!losing && !delta) || SearchAccess::gives_check(game_, candidate.move)) {
      return false;
    }
    if (losing) {
      ++result_.stats.exchange_prunes;
    } else {
      ++result_.stats.delta_prunes;
    }
    return true;
  }

  std::optional<Outcome> expand(Node node, Window window, int score, bool checked) {
    auto &current = frame(node);
    const std::span<Candidate> moves{current.candidates};
    std::optional<Move> best;
    const int stand_pat = score;
    for (std::size_t index = 0; index < moves.size(); ++index) {
      auto &candidate = moves[index];
      window.alpha = std::max(window.alpha, score);
      if (skip_exchange(node, checked, candidate, stand_pat, window.alpha) ||
          (score >= -eval_limit && skip_late(node, window, checked, index, candidate))) {
        candidate.skipped = true;
        continue;
      }
      const Branch branch{.move = candidate.move,
                          .scout = best && node.depth > 1 && !window.narrow(),
                          .reduction =
                              detail::reduction(node, index, candidate, checked, window.narrow(), limits_.options)};
      const auto value = child(node, window, branch);
      if (!value) {
        return std::nullopt;
      }
      if (*value > score) {
        score = *value;
        best = candidate.move;
      }
      if (score >= window.beta) {
        if (!node.artificial) {
          buffers_.get().order.cutoff(
              game_.position().turn(), node.depth, moves.first(index + 1), current, limits_.options, game_.last_move());
        }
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
  storage_->buffers.order.clear();
}
SearchResult Searcher::run(const Game &game, Limits limits, const std::atomic_bool &stop) {
  return Search(game, model(), limits, stop, storage_->buffers).run();
}
SearchResult search(const Game &game, const Mini &model, Limits limits, const std::atomic_bool &stop) {
  return Searcher(model).run(game, limits, stop);
}
} // namespace chinpansy
