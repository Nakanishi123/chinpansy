#include "chinpansy/search.hpp"
#include "chinpansy/game.hpp"
#include "chinpansy/move.hpp"
#include "chinpansy/position.hpp"
#include "mini_fixture.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <doctest/doctest.h>
#include <string_view>

namespace chinpansy {
namespace {
Game setup(std::string_view sfen) {
  return Game{Position::from_sfen(sfen).value()};
}

TEST_CASE("探索開始前の停止と僅かな予算でも合法手を返す") {
  const Game game;
  const std::atomic_bool stop{true};
  const auto cancelled = search(game, test_model(), {}, stop);
  CHECK(cancelled.nodes == 0);
  CHECK(std::ranges::contains(game.legal_moves(), cancelled.move));
  const auto tiny = search(game, test_model(), {.nodes = 1}, false);
  CHECK(tiny.nodes == 1);
  CHECK(tiny.depth == 0);
  CHECK(std::ranges::contains(game.legal_moves(), tiny.move));
  const auto timed = search(game, test_model(), {.time = std::chrono::milliseconds{1}}, false);
  CHECK(std::ranges::contains(game.legal_moves(), timed.move));
}

TEST_CASE("反復の途中でノード上限を迎えたら直前の完了結果を保つ") {
  const auto game = setup("4k4/9/9/9/9/9/9/9/4K4 b - 1");
  const auto first = search(game, test_model(), {.depth = 1}, false);
  CHECK(first.depth == 1);
  CHECK(first.nodes == 6);
  const auto interrupted = search(game, test_model(), {.depth = 4, .nodes = first.nodes + 2}, false);
  CHECK(interrupted.nodes == first.nodes + 2);
  CHECK(interrupted.depth == 1);
  CHECK(interrupted.move == first.move);
  CHECK(interrupted.score == first.score);
  CHECK_FALSE(game.last_move().has_value());
}

TEST_CASE("1手詰めは評価値より優先され、詰んだ局面に指し手はない") {
  auto game = setup("8k/9/7KG/9/9/9/9/9/9 b - 1");
  const auto best = search(game, test_model(), {.depth = 1}, false);
  CHECK(best.score == 29999);
  REQUIRE((best.move && game.play(*best.move).has_value()));
  REQUIRE(game.result().has_value());
  const auto lost = search(game, test_model(), {}, false);
  CHECK_FALSE(lost.move.has_value());
  CHECK(lost.score == -30000);
}

TEST_CASE("入玉宣言ができれば通常の着手を選ばず勝ちとする") {
  const auto game = setup("4K4/PPPPPPPPP/4G4/9/9/9/9/9/4k4 b 2RB3P 1");
  const auto result = search(game, test_model(), {}, false);
  CHECK_FALSE(result.move.has_value());
  CHECK(result.score == 30000);
}

TEST_CASE("探索でも実戦の手数制限と千日手の履歴を参照する") {
  const Game limited{Position::initial(), 1};
  CHECK(search(limited, test_model(), {.depth = 2}, false).score == 0);

  auto game = setup("4k4/9/9/9/9/9/9/9/4K4 b - 1");
  for (int i = 0; i < 3; ++i) {
    for (const std::string_view move : {"5i6i", "5a6a", "6i5i", "6a5a"}) {
      REQUIRE(game.play(move).has_value());
    }
  }
  const auto result = search(game, test_model(), {}, false);
  CHECK(result.score == 0);
  CHECK_FALSE(result.move.has_value());
}

TEST_CASE("安全上限は探索全体を止めず、王手時は回避手を読んで終局を優先する") {
  Searcher searcher(test_model());
  const auto game = setup("4k4/9/9/9/9/9/9/5R3/4K4 b - 1");
  const Limits limits{.depth = 3, .ply_limit = 1};
  const auto result = searcher.run(game, limits, false);
  CHECK(result.depth == 1);
  CHECK(result.stats.qnodes > game.legal_moves().size());
  CHECK(std::ranges::contains(game.legal_moves(), result.move));
  const auto mate = setup("8k/9/7KG/9/9/9/9/9/9 b - 1");
  CHECK(searcher.run(mate, limits, false).score == 29999);
  CHECK(searcher.run(game, {.depth = 3, .nodes = 1, .ply_limit = 1}, false).depth == 0);
}

TEST_CASE("探索間で静的評価を再利用するが手数制限が違う探索値は流用しない") {
  const Game root;
  Searcher searcher(test_model());
  const Limits limits{.depth = 1};
  const auto first = searcher.run(root, limits, false);
  CHECK(first.stats.evaluations == 30);
  const auto second = searcher.run(root, limits, false);
  CHECK(second.move == first.move);
  CHECK(second.score == first.score);
  CHECK(second.stats.cached_evaluations == 30);
  CHECK(second.stats.evaluations == 0);
  const auto limited = searcher.run(Game{root.position(), 1}, limits, false);
  CHECK(limited.score == 0);
  CHECK(limited.stats.cached_evaluations == 0);
  searcher.new_game();
  CHECK(searcher.run(root, limits, false).stats.cached_evaluations == 0);
}

TEST_CASE("王手回避と3手詰めを選択探索の有無によらず読み切る") {
  const auto game = setup("8k/9/6K2/9/9/9/9/9/9 b 2Sr 1");
  for (const bool enabled : {true, false}) {
    Searcher searcher(test_model());
    SearchOptions options;
    options.lmr = enabled;
    options.futility = enabled;
    options.prune_exchanges = enabled;
    options.late_pruning = enabled;
    const auto solution = searcher.run(game, {.depth = 3, .options = options}, false);
    REQUIRE(solution.score == 29997);
    CHECK(solution.move == game.position().find_move("S*2b"));
    auto reply = game;
    REQUIRE(reply.play("S*2b").has_value());
    REQUIRE(reply.legal_moves().size() == 1);
    const auto defense = searcher.run(reply, {.depth = 2, .options = options}, false);
    CHECK(defense.move == reply.legal_moves().front());
    CHECK(defense.score == -29998);
  }
}

TEST_CASE("非選択探索は置換表と並べ替えの有無で評価値を変えない") {
  Searcher searcher(test_model());
  const auto game = setup("4k4/9/9/4p4/4n4/4R4/4L4/9/4K4 b - 1");
  Limits limits{.depth = 3};
  auto &options = limits.options;
  options.lmr = options.futility = options.prune_exchanges = options.late_pruning = false;
  const auto ordered = searcher.run(game, limits, false);
  options.table = options.see = options.killers = options.history = options.aspiration = false;
  const auto plain = searcher.run(game, limits, false);
  CHECK(plain.score == ordered.score);
  CHECK(plain.depth == ordered.depth);
  CHECK(plain.stats.cached_evaluations == 0);
  CHECK(plain.stats.table_cutoffs == 0);
  CHECK(plain.stats.reductions == 0);
  CHECK(plain.stats.late_prunes == 0);
}

TEST_CASE("探索の枝削減と中断後の復帰を実局面で確認する") {
  const Game game;
  Searcher searcher(test_model());
  const auto result = searcher.run(game, {.depth = 4}, false);
  CHECK(result.depth == 4);
  CHECK(result.stats.reductions > 0);
  CHECK(result.stats.researches <= result.stats.reductions);
  CHECK(result.stats.late_prunes > 0);
  CHECK(result.stats.qnodes > 0);
  CHECK(result.stats.table_cutoffs > 0);
  searcher.new_game();
  const auto interrupted = searcher.run(game, {.depth = 5, .nodes = result.nodes + 1}, false);
  CHECK(interrupted.depth == 4);
  CHECK(interrupted.move == result.move);
  CHECK(interrupted.score == result.score);
  CHECK(interrupted.nodes == result.nodes + 1);
  const auto again = searcher.run(game, {.depth = 1}, false);
  CHECK(again.score == search(game, test_model(), {.depth = 1}, false).score);
}
} // namespace
} // namespace chinpansy
