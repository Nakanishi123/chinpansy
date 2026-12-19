#include "chinpansy/game.hpp"
#include "chinpansy/position.hpp"
#include "chinpansy/types.hpp"
#include "search_access.hpp"
#include <doctest/doctest.h>

#include <algorithm>
#include <string>
#include <string_view>

namespace chinpansy {
namespace {
using detail::SearchAccess;

Position from_sfen(std::string_view sfen) {
  return Position::from_sfen(sfen).value();
}

void check_pass(const Game &game) {
  REQUIRE(SearchAccess::can_pass(game));
  const auto original = game.position();
  const auto original_last = game.last_move();
  auto sfen = original.sfen();
  sfen.at(sfen.find(' ') + 1) = original.turn() == Color::Black ? 'w' : 'b';
  const Game expected{from_sfen(sfen)};
  auto passed = SearchAccess::passed(game);
  CHECK(passed.position() == expected.position());
  CHECK(passed.position().hash() != original.hash());
  CHECK(passed.position().ply() == original.ply());
  CHECK(std::ranges::equal(passed.legal_moves(), expected.legal_moves()));
  CHECK_FALSE(passed.last_move().has_value());
  CHECK_FALSE(passed.undo());
  REQUIRE_FALSE(passed.legal_moves().empty());
  REQUIRE(passed.play(passed.legal_moves().front()).has_value());
  REQUIRE(passed.undo());
  CHECK(passed.position() == expected.position());
  CHECK(game.position() == original);
  CHECK(game.last_move() == original_last);
  CHECK(std::ranges::equal(game.legal_moves(), original.legal_moves()));
}

TEST_CASE("仮想パスで先後の手番とハッシュだけを反転し、合法手を再生成する") {
  Game game;
  check_pass(game);
  REQUIRE(game.play("7g7f").has_value());
  REQUIRE(game.play("3c3d").has_value());
  REQUIRE(game.play("8h2b+").has_value());
  check_pass(game);
  REQUIRE(game.play("3a2b").has_value());
  check_pass(game);
}

TEST_CASE("終局・手数制限・王手中にパスしない") {
  Game game;
  REQUIRE(game.resign());
  CHECK_FALSE(SearchAccess::can_pass(game));
  CHECK_FALSE(SearchAccess::can_pass(Game{Position::initial(), 320}));
  const Game checked{from_sfen("4k4/9/9/9/4r4/9/9/9/2G1K1G2 b RBGS 1")};
  REQUIRE(SearchAccess::in_check(checked));
  REQUIRE(checked.legal_moves().size() >= 8);
  CHECK_FALSE(SearchAccess::can_pass(checked));
}

TEST_CASE("入玉宣言や手待ちの乏しい局面はパスの対象外") {
  const Game declaration{from_sfen("4K4/PPPPPPPPP/3GG4/9/9/9/9/9/4k4 b 2RB3P 1")};
  REQUIRE(declaration.can_declare_win());
  CHECK_FALSE(SearchAccess::can_pass(declaration));
  const Game bare{from_sfen("4k4/9/9/9/9/9/9/9/4K4 b - 1")};
  CHECK_FALSE(SearchAccess::can_pass(bare));
  const Game drops{from_sfen("4k4/9/9/9/9/9/4P4/9/4K4 b RBGS 1")};
  REQUIRE(drops.legal_moves().size() > 100);
  CHECK_FALSE(SearchAccess::can_pass(drops));
  const Game one_piece{from_sfen("4k4/9/9/9/9/9/4P4/1R7/4K4 b - 1")};
  REQUIRE(one_piece.legal_moves().size() > 8);
  CHECK_FALSE(SearchAccess::can_pass(one_piece));
}

TEST_CASE("千日手候補は盤面が平手に戻ってもパスせず、履歴を持たない同一局面とは区別する") {
  Game game;
  for (int i = 0; i < 2; ++i) {
    for (const std::string_view move : {"5i5h", "5a5b", "5h5i", "5b5a"}) {
      REQUIRE(game.play(move).has_value());
    }
    REQUIRE_FALSE(game.result().has_value());
    CHECK_FALSE(SearchAccess::can_pass(game));
    CHECK(SearchAccess::can_pass(Game{game.position()}));
  }
}
} // namespace
} // namespace chinpansy
