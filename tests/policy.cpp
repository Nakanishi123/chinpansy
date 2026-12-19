#include "chinpansy/policy.hpp"
#include "chinpansy/game.hpp"
#include "chinpansy/move.hpp"
#include "chinpansy/position.hpp"
#include "chinpansy/types.hpp"
#include <doctest/doctest.h>

namespace chinpansy {
namespace {
TEST_CASE("同じシードと履歴なら同じ合法手を選び、思考で局面を書き換えない") {
  for (const auto policy : {Policy::Random, Policy::Beginner}) {
    Game game{Position::initial(), 160};
    Player first{policy, 403};
    Player second{policy, 403};
    while (!game.result()) {
      const auto before = game.position();
      const auto move = first.choose(game);
      CHECK(move == second.choose(game));
      CHECK(game.position() == before);
      if (!move) {
        FAIL("対局中に手がない");
        return;
      }
      REQUIRE(game.play(*move).has_value());
    }
    CHECK_FALSE(first.choose(game).has_value());
  }
}

TEST_CASE("合法手が一手なら両方の方針がその手を選ぶ") {
  const Game game{Position::from_sfen("8k/8R/7K1/9/9/9/9/9/9 w - 1").value()};
  REQUIRE(game.legal_moves().size() == 1);
  for (const auto policy : {Policy::Random, Policy::Beginner}) {
    Player player{policy, 0};
    CHECK(player.choose(game) == game.legal_moves().front());
  }
}

TEST_CASE("直前のマスに戻す成りと不成だけで王手を防げる場合も選べる") {
  Game game{Position::from_sfen("9/8B/6k1K/9/8g/9/9/9/9 b r 1").value()};
  REQUIRE(game.play("1b2a").has_value());
  REQUIRE(game.play("R*1a").has_value());
  REQUIRE(game.legal_moves().size() == 2);
  Player player{Policy::Beginner, 42};
  for (int i = 0; i < 30; ++i) {
    const auto move = player.choose(game);
    CHECK((move == game.legal_moves().front() || move == game.legal_moves().back()));
  }
}

TEST_CASE("初心者は駒を取れることに気付くが、大駒でも頻繁に見逃す") {
  const Game game{Position::from_sfen("4k4/9/9/2r6/2P6/9/9/9/4K4 b G 1").value()};
  Player beginner{Policy::Beginner, 1234};
  int captures = 0;
  for (int i = 0; i < 1000; ++i) {
    const auto move = beginner.choose(game);
    if (!move) {
      FAIL("対局中に手がない");
      return;
    }
    if (move->captured() == Kind::Rook) {
      ++captures;
    }
  }
  CHECK(captures > 50);
  CHECK(captures < 500);
}

TEST_CASE("駒を取らずに玉を直前のマスへ戻す頻度を抑える") {
  Game game{Position::from_sfen("4k4/9/9/9/9/9/9/9/4K4 b - 1").value()};
  REQUIRE(game.play("5i5h").has_value());
  REQUIRE(game.play("5a5b").has_value());
  Player player{Policy::Beginner, 56};
  int returns = 0;
  const auto back = game.position().find_move("5h5i");
  REQUIRE(back.has_value());
  for (int i = 0; i < 1000; ++i) {
    if (player.choose(game) == back) {
      ++returns;
    }
  }
  CHECK(returns > 0);
  CHECK(returns < 50);
}
} // namespace
} // namespace chinpansy
