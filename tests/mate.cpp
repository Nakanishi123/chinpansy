#include "mate.hpp"
#include "chinpansy/game.hpp"
#include "chinpansy/move.hpp"
#include "chinpansy/position.hpp"
#include "chinpansy/types.hpp"

#include <algorithm>
#include <doctest/doctest.h>
#include <stdexcept>
#include <string_view>

namespace chinpansy {
namespace {
using detail::find_mate;

bool proceed() {
  return true;
}

void same_game(const Game &actual, const Game &expected) {
  CHECK(actual.position() == expected.position());
  CHECK(actual.last_move() == expected.last_move());
  CHECK(actual.result() == expected.result());
  CHECK(std::ranges::equal(actual.legal_moves(), expected.legal_moves()));
}

TEST_CASE("王手のない局面・深さゼロ・終局済みの局面では新しい節点を訪問しない") {
  Game initial;
  Game one{Position::from_sfen("8k/9/7KG/9/9/9/9/9/9 b - 1").value()};
  int nodes = 0;
  const auto count = [&nodes] {
    ++nodes;
    return true;
  };
  CHECK_FALSE(find_mate(initial, 5, count).has_value());
  CHECK_FALSE(find_mate(one, 0, count).has_value());
  REQUIRE(one.play("1c1b").has_value());
  CHECK_FALSE(find_mate(one, 5, count).has_value());
  CHECK(nodes == 0);
}

TEST_CASE("5手まで読めても1手詰めを優先し、着手直前に一度だけ訪問を通知する") {
  Game game{Position::from_sfen("8k/9/7KG/9/9/9/9/9/9 b - 1").value()};
  const auto before = game;
  int nodes = 0;
  const auto mate = find_mate(game, 5, [&] {
    same_game(game, before);
    ++nodes;
    return true;
  });
  same_game(game, before);
  CHECK(nodes == 1);
  if (!mate) {
    FAIL("1手詰めを検出できません");
    return;
  }
  CHECK(mate->plies == 1);
  REQUIRE(game.play(mate->move).has_value());
  CHECK(game.result() == Result{.winner = Color::Black, .reason = Reason::Checkmate});
}

TEST_CASE("3手詰めは先後ともに攻め方の王手と玉方の回避手を読む") {
  Game black{Position::from_sfen("8k/9/6K2/9/9/9/9/9/9 b 2Sr 1").value()};
  Game white{Position::from_sfen("9/9/9/9/9/9/2k6/9/K8 w R2s 1").value()};
  CHECK_FALSE(find_mate(black, 2, proceed).has_value());
  const auto mate = find_mate(black, 5, proceed);
  REQUIRE((mate && mate->plies == 3 && mate->move.usi() == "S*2b"));
  const auto reverse = find_mate(white, 3, proceed);
  REQUIRE((reverse && reverse->plies == 3 && reverse->move.usi() == "S*8h"));
}

TEST_CASE("5手詰めは玉方が最長の応手を選ぶ。歩の合駒が可能なら同じ手順では詰まない") {
  Game game{Position::from_sfen("8k/9/5K3/9/9/9/9/9/9 b GL 1").value()};
  CHECK_FALSE(find_mate(game, 4, proceed).has_value());
  const auto mate = find_mate(game, 5, proceed);
  REQUIRE((mate && mate->plies == 5 && mate->move.usi() == "L*1d"));
  REQUIRE(game.play("L*1d").has_value());
  REQUIRE(game.legal_moves().size() == 2);
  auto shortest = game;
  REQUIRE(shortest.play("1a2a").has_value());
  CHECK(find_mate(shortest, 1, proceed).has_value());
  REQUIRE(game.play("1a2b").has_value());
  CHECK_FALSE(find_mate(game, 1, proceed).has_value());
  CHECK(find_mate(game, 3, proceed).has_value());
  Game interpose{Position::from_sfen("8k/9/5K3/9/9/9/9/9/9 b GLp 1").value()};
  CHECK_FALSE(find_mate(interpose, 5, proceed).has_value());
  REQUIRE(interpose.play("L*1d").has_value());
  CHECK(interpose.play("P*1b").has_value());
}

TEST_CASE("打ち歩詰めと手数上限を詰みと誤認しない") {
  Game forbidden{Position::from_sfen("3lkl3/9/4G4/9/9/9/9/9/8K b P 1").value()};
  CHECK_FALSE(find_mate(forbidden, 5, proceed).has_value());
  const auto start = Position::from_sfen("8k/9/6K2/9/9/9/9/9/9 b 2Sr 1").value();
  Game limited{start, 2};
  CHECK_FALSE(find_mate(limited, 5, proceed).has_value());
  Game at_limit{start, 3};
  CHECK(find_mate(at_limit, 3, proceed).has_value());
}

TEST_CASE("詰み探索も対局履歴から連続王手の千日手を判定する") {
  Game game{Position::from_sfen("4k4/9/9/9/9/9/4r4/9/4K4 b - 1").value()};
  for (int i = 0; i < 2; ++i) {
    for (const std::string_view move : {"5i4i", "5g4g", "4i5i", "4g5g"}) {
      REQUIRE(game.play(move).has_value());
    }
  }
  for (const std::string_view move : {"5i4i", "5g4g", "4i5i"}) {
    REQUIRE(game.play(move).has_value());
  }
  CHECK_FALSE(find_mate(game, 1, proceed).has_value());
  REQUIRE(game.play("4g5g").has_value());
  CHECK(game.result() == Result{.winner = Color::Black, .reason = Reason::PerpetualCheck});
}

TEST_CASE("探索を任意の着手直前で中断すると、未証明の詰みを返さず全ての局面を戻す") {
  Game game{Position::from_sfen("7k1/9/6K2/9/9/9/9/9/9 w 2Sr 1").value()};
  REQUIRE(game.play("2a1a").has_value());
  const auto before = game;
  const auto *const original = game.legal_moves().data();
  int total = 0;
  const auto mate = find_mate(game, 3, [&total] {
    ++total;
    return true;
  });
  REQUIRE(mate.has_value());
  REQUIRE(total > 3);
  for (int stop = 1; stop <= total; ++stop) {
    int calls = 0;
    CHECK_FALSE(find_mate(game, 3, [&] { return ++calls < stop; }).has_value());
    CHECK(calls == stop);
    same_game(game, before);
    CHECK(game.legal_moves().data() == original);
  }
  const auto fail_deep = [&] {
    if (game.position().ply() > before.position().ply()) {
      throw std::runtime_error("応手検査中に例外");
    }
    return true;
  };
  CHECK_THROWS_AS(static_cast<void>(find_mate(game, 3, fail_deep)), std::runtime_error);
  same_game(game, before);
}
} // namespace
} // namespace chinpansy
