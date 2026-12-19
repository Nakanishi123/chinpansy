#include "selectivity.hpp"
#include "chinpansy/game.hpp"
#include "chinpansy/move.hpp"
#include "chinpansy/position.hpp"
#include "chinpansy/search.hpp"
#include "chinpansy/types.hpp"
#include "move_access.hpp"
#include "move_order.hpp"
#include "search_access.hpp"
#include "search_table.hpp"
#include <algorithm>
#include <doctest/doctest.h>
#include <ranges>
#include <string_view>
#include <vector>

namespace chinpansy::detail {
namespace {
TEST_CASE("遅い手の削減量は深さ・順位・探索窓・履歴に応じて変え、最低1手は残す") {
  Node node{.depth = 7, .ply = 1, .path = 1};
  Candidate quiet{.move = Move::drop(Kind::Silver, square(4, 5)), .priority = 0};
  const SearchOptions adaptive;
  CHECK(reduction(node, 2, quiet, false, true, adaptive) == 0);
  CHECK(reduction(node, 31, quiet, true, true, adaptive) == 0);
  const int base = reduction(node, 31, quiet, false, true, adaptive);
  CHECK(base > reduction(node, 3, quiet, false, true, adaptive));
  CHECK(base > reduction(node, 31, quiet, false, false, adaptive));
  quiet.priority = 1000;
  CHECK(reduction(node, 31, quiet, false, true, adaptive) < base);
  CHECK(reduction(node, 31, quiet, false, true, {.tuning = {.lmr_history = 2000}}) == base);
  quiet.priority = -1000;
  CHECK(reduction(node, 31, quiet, false, true, adaptive) > base);
  CHECK(reduction(node, 31, quiet, false, true, {.adaptive_lmr = false}) == 3);
  for (int depth = 3; depth <= max_ply; ++depth) {
    node.depth = depth;
    CHECK(reduction(node, 580, quiet, false, true, adaptive) <= depth - 2);
  }
  quiet.priority = 20000;
  CHECK(reduction(node, 31, quiet, false, true, adaptive) == 0);
  for (const auto move : {Move::normal(square(5, 4), square(5, 3), true, Kind::Pawn, Kind::Empty),
                          Move::normal(square(5, 4), square(5, 3), false, Kind::Pawn, Kind::Silver)}) {
    CHECK(reduction(node, 31, {.move = move, .priority = -2000}, false, true, adaptive) == 0);
  }
}

TEST_CASE("静止探索の枝刈りは成り・詰み窓を除き、成駒を取っても手駒は生駒として見積もる") {
  const auto take = Move::normal(square(3, 4), square(3, 3), false, Kind::Pawn, Kind::Tokin);
  CHECK(below_delta(100, 930, take, {}));
  CHECK_FALSE(below_delta(100, 930, take, {.delta_margin = 181}));
  CHECK_FALSE(below_delta(100, 929, take, {}));
  CHECK_FALSE(below_delta(100, win - 4, take, {}));
  CHECK_FALSE(below_delta(100, 1000, Move::normal(square(3, 4), square(3, 3), true, Kind::Pawn, Kind::Tokin), {}));
}

TEST_CASE("仮想パスの枝と王手延長の残りが異なる同一手順には探索値を流用しない") {
  const Entry entry{.key = 1, .path = 42, .generation = 3, .score = 15, .depth = 5, .bound = Bound::Exact};
  Node node{.depth = 4, .ply = 3, .path = 42};
  const auto probe = [&] { return entry.cutoff(node, {.alpha = -20, .beta = 20}, 3); };
  CHECK(probe() == 15);
  node.artificial = true;
  CHECK_FALSE(probe().has_value());
  node.artificial = false;
  node.extensions = 1;
  CHECK_FALSE(probe().has_value());
  node.extensions = 2;
  CHECK_FALSE(probe().has_value());
}

void compare_tactical(Game game) {
  std::vector<Move> saved;
  const auto before = game.position();
  for (const auto move : game.legal_moves()) {
    INFO(move.usi());
    auto full = game;
    REQUIRE(full.play(move).has_value());
    SearchAccess::push(game, move, saved, true);
    CHECK(game.result() == full.result());
    CHECK(game.can_declare_win() == full.can_declare_win());
    CHECK(game.legal_moves().empty() == full.legal_moves().empty());
    if (SearchAccess::in_check(full)) {
      CHECK(MoveAccess::has_evasion(full.position()) == !full.position().legal_moves().empty());
      CHECK(std::ranges::equal(game.legal_moves(), full.legal_moves()));
    } else {
      CHECK(std::ranges::equal(game.legal_moves() | std::views::filter(tactical),
                               full.legal_moves() | std::views::filter(tactical)));
      CHECK(std::ranges::count_if(game.legal_moves(), [](Move reply) { return !tactical(reply); }) <= 1);
    }
    SearchAccess::pop(game, saved);
    CHECK(game.position() == before);
  }
}

TEST_CASE("静止探索専用の生成でも駒取り・成り・全王手回避・終局判定を失わない") {
  compare_tactical(Game{});
  // 後手玉は動けない。9九の金を動かした後、持ち駒がある場合だけ駒打ちで続く。
  compare_tactical(Game{Position::from_sfen("8k/6K2/8G/9/9/9/9/9/G8 b p 1").value()});
  compare_tactical(Game{Position::from_sfen("8k/6K2/8G/9/9/9/9/9/G8 b - 1").value()});
  for (const std::string_view sfen : {"8k/9/7KG/9/9/9/9/9/9 b - 1",
                                      "4k4/9/9/4p4/4n4/4R4/4L4/9/4K4 b Bp 1",
                                      "4K4/PPPPPPPPP/4G4/9/9/9/9/9/4k4 w 2RB3P 1",
                                      "3lkl3/9/4G4/9/9/9/9/9/8K b P 1"}) {
    compare_tactical(Game{Position::from_sfen(sfen).value()});
  }
}
} // namespace
} // namespace chinpansy::detail
