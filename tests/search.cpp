#include "chinpansy/search.hpp"
#include "chinpansy/game.hpp"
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
} // namespace
} // namespace chinpansy
