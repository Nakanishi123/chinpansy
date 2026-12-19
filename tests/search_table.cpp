#include "search_table.hpp"
#include "chinpansy/game.hpp"
#include "chinpansy/move.hpp"
#include "chinpansy/search.hpp"
#include "move_order.hpp"
#include <doctest/doctest.h>
#include <span>

namespace chinpansy::detail {
namespace {
TEST_CASE("削減探索の子の値を親視点に戻し、αを超えたらβカット候補も再探索する") {
  for (const int alpha : {-200, 0, 300}) {
    const Window child{.alpha = -(alpha + 50), .beta = -alpha};
    CHECK_FALSE(child.improves_parent(-alpha + 1));
    CHECK_FALSE(child.improves_parent(-alpha));
    CHECK(child.improves_parent(-alpha - 1));
    CHECK(child.improves_parent(child.alpha));
    CHECK(child.improves_parent(child.alpha - 1));
  }
}

TEST_CASE("置換表の境界・手順・世代と静止探索の残り深さ") {
  SearchTable table;
  table.next_search();
  constexpr Window window{.alpha = -10, .beta = 10};
  Node node{.depth = 3, .ply = 2, .path = 123};
  Entry entry{.key = 42, .path = node.path, .score = 10, .evaluation = 53, .depth = 3, .bound = Bound::Lower};
  table.save(entry);
  const auto probe = [&] { return table.lookup(42).cutoff(node, window, table.generation()); };
  CHECK(probe() == 10);
  entry.score = 9;
  table.save(entry);
  CHECK_FALSE(probe().has_value());
  entry.score = -10;
  entry.bound = Bound::Upper;
  table.save(entry);
  CHECK(probe() == -10);
  entry.score = -9;
  table.save(entry);
  CHECK_FALSE(probe().has_value());
  entry.bound = Bound::Exact;
  table.save(entry);
  CHECK(probe() == -9);
  node.depth = 4;
  CHECK_FALSE(probe().has_value());
  node.depth = 2;
  node.path = 321;
  CHECK_FALSE(probe().has_value());
  node.path = entry.path;
  table.next_search();
  CHECK_FALSE(probe().has_value());
  CHECK(table.lookup(42).evaluation == 53);
  node.depth = -1;
  entry.depth = -1;
  table.save(entry);
  CHECK(probe() == -9);
  node.depth = -2;
  CHECK_FALSE(probe().has_value());
  table.clear();
  CHECK(table.lookup(42).evaluation == infinity);
}

TEST_CASE("詰み距離を保存時に局面基準に直し通常の評価値は変えない") {
  CHECK(adjust_distance(win - 5, 3) == win - 2);
  CHECK(adjust_distance(2 - win, -6) == 8 - win);
  CHECK(adjust_distance(eval_limit, 3) == eval_limit);
  CHECK(adjust_distance(-eval_limit, -3) == -eval_limit);
}

TEST_CASE("静かなカット手の履歴は手番ごとに学習し置換表の手を優先する") {
  const Game game;
  Frame frame;
  MoveOrder order;
  const auto side = game.position().turn();
  const SearchOptions options{.killers = false};
  order.prepare(game, frame, {}, false, options);
  const auto cut = frame.candidates.back().move;
  const auto first = frame.candidates.front().move;
  for (int repeat = 0; repeat < 50; ++repeat) {
    order.cutoff(side, 12, frame.candidates, frame, options);
  }
  order.prepare(game, frame, {}, false, options);
  CHECK(frame.candidates.front().move == cut);
  CHECK(frame.candidates.front().priority <= 12000);
  CHECK(frame.candidates.back().priority >= -12000);
  order.prepare(game, frame, first.packed(), false, options);
  CHECK(frame.candidates.front().move == first);
  order.cutoff(side, 2, std::span{frame.candidates}.first(1), frame, {});
  CHECK(frame.killers.front() == first.packed());
  order.prepare(game, frame, {}, false, {});
  CHECK(frame.candidates.front().move == first);
}
} // namespace
} // namespace chinpansy::detail
