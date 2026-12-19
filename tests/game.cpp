#include "chinpansy/game.hpp"
#include "chinpansy/move.hpp"
#include "chinpansy/position.hpp"
#include "chinpansy/types.hpp"
#include "search_access.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <initializer_list>
#include <optional>
#include <string_view>
#include <vector>

namespace chinpansy {
namespace {
Position parse_position(std::string_view sfen) {
  const auto position = Position::from_sfen(sfen);
  REQUIRE_MESSAGE(position.has_value(), sfen);
  return *position;
}

void play_cycle(Game &game, const std::array<std::string_view, 4> &cycle) {
  for (const auto usi : cycle) {
    REQUIRE_FALSE(game.result().has_value());
    REQUIRE_MESSAGE(game.play(usi).has_value(), usi);
  }
}

void check_result(const Game &game, Reason reason, std::optional<Color> winner) {
  const Result expected{.winner = winner, .reason = reason};
  CHECK(game.result() == expected);
  CHECK(game.legal_moves().empty());
}

TEST_CASE("不正な指し手・捕獲情報を拒否し、巻き戻しで着手履歴も復元する") {
  Game game;
  CHECK_FALSE(game.undo());
  CHECK_FALSE(game.last_move().has_value());
  CHECK_FALSE(game.play("7g7e").has_value());
  const auto forged = Move::normal(square(7, 7), square(7, 6), false, Kind::Pawn, Kind::Rook);
  CHECK_FALSE(game.play(forged).has_value());
  CHECK(game.position() == Position::initial());

  const auto first = Move::normal(square(7, 7), square(7, 6), false, Kind::Pawn, Kind::Empty);
  REQUIRE(game.play(first).has_value());
  REQUIRE(game.play("3c3d").has_value());
  CHECK(game.last_move() == Move::normal(square(3, 3), square(3, 4), false, Kind::Pawn, Kind::Empty));
  CHECK(game.last_move(1) == first);
  CHECK_FALSE(game.last_move(2).has_value());
  REQUIRE(game.undo());
  CHECK(game.last_move() == first);
  REQUIRE(game.undo());
  CHECK(game.position() == Position::initial());
  CHECK_FALSE(game.undo());
}

TEST_CASE("投了は手番側の負けで、直前の着手とは別に戻せる") {
  Game game;
  REQUIRE(game.play("7g7f").has_value());
  const auto position = game.position();
  REQUIRE(game.resign());
  check_result(game, Reason::Resignation, Color::Black);
  CHECK_FALSE(game.resign());
  CHECK_FALSE(game.play("3c3d").has_value());
  REQUIRE(game.undo());
  CHECK(game.position() == position);
  CHECK_FALSE(game.result().has_value());
  REQUIRE(game.play("3c3d").has_value());
}

TEST_CASE("手数上限はSFENの手数を含まず、終局後は着手を受け付けない") {
  const auto position = parse_position("4k4/9/9/9/9/9/9/9/4K4 b - 100");
  Game game{position, 1};
  REQUIRE(game.play("5i5h").has_value());
  check_result(game, Reason::MoveLimit, std::nullopt);
  CHECK_FALSE(game.play(Move::normal(square(5, 1), square(5, 2), false, Kind::King, Kind::Empty)).has_value());
  REQUIRE(game.undo());
  CHECK(game.position() == position);
  CHECK_FALSE(game.result().has_value());
  check_result(Game{position, 0}, Reason::MoveLimit, std::nullopt);
}

TEST_CASE("詰みを手数上限より優先し、初期局面の詰みも検出する") {
  Game game{parse_position("8k/9/7KG/9/9/9/9/9/9 b - 1"), 1};
  REQUIRE(game.play("1c1b").has_value());
  check_result(game, Reason::Checkmate, Color::Black);
  check_result(Game{game.position()}, Reason::Checkmate, Color::Black);
  CHECK_FALSE(game.resign());
  REQUIRE(game.undo());
  CHECK_FALSE(game.result().has_value());
}

TEST_CASE("王手されていない合法手なしも負けとし詰みとは区別する") {
  const Game game{parse_position("8k/9/8G/9/9/9/9/9/K6R1 w - 1")};
  check_result(game, Reason::NoLegalMoves, Color::Black);
}

TEST_CASE("初期局面を含む4回目の同一局面で千日手、戻した後は再判定できる") {
  Game game{parse_position("4k4/9/9/9/9/9/9/9/4K4 b - 1")};
  for (int i = 0; i < 3; ++i) {
    play_cycle(game, {"5i6i", "5a6a", "6i5i", "6a5a"});
  }
  check_result(game, Reason::Repetition, std::nullopt);
  REQUIRE(game.undo());
  REQUIRE(game.play("6a7a").has_value());
  CHECK_FALSE(game.result().has_value());
  REQUIRE(game.undo());
  REQUIRE(game.play("6a5a").has_value());
  check_result(game, Reason::Repetition, std::nullopt);
}

TEST_CASE("連続王手の千日手では循環に入る前の手を除き、先手の王手を全て数える") {
  Game game{parse_position("3k5/9/5R3/9/9/9/9/9/3K5 b - 1")};
  REQUIRE(game.play("6i5i").has_value());
  REQUIRE(game.play("6a5a").has_value());
  for (int i = 0; i < 3; ++i) {
    play_cycle(game, {"4c5c", "5a4a", "5c4c", "4a5a"});
  }
  check_result(game, Reason::PerpetualCheck, Color::White);
}

TEST_CASE("後手の王手を受けた局面からの循環でも後手が負ける") {
  Game game{parse_position("4k4/9/9/9/9/9/4r4/9/4K4 b - 1")};
  for (int i = 0; i < 3; ++i) {
    play_cycle(game, {"5i4i", "5g4g", "4i5i", "4g5g"});
  }
  check_result(game, Reason::PerpetualCheck, Color::Black);
}

TEST_CASE("4回の同一局面に至る途中で王手が途切れれば通常の千日手") {
  Game game{parse_position("4k4/9/5R3/9/9/9/9/9/4K4 b - 1")};
  play_cycle(game, {"4c3c", "5a6a", "3c4c", "6a5a"});
  for (int i = 0; i < 2; ++i) {
    play_cycle(game, {"4c5c", "5a4a", "5c4c", "4a5a"});
  }
  check_result(game, Reason::Repetition, std::nullopt);
}

TEST_CASE("先手の入玉宣言は28点、後手は27点。宣言するまでは終局しない") {
  Game black{parse_position("4K4/PPPPPPPPP/4G4/9/9/9/9/9/4k4 b 2RB3P 1")};
  CHECK_FALSE(black.result().has_value());
  CHECK(black.can_declare_win());
  REQUIRE(black.declare_win());
  check_result(black, Reason::Declaration, Color::Black);
  CHECK_FALSE(black.can_declare_win());
  CHECK_FALSE(black.declare_win());
  REQUIRE(black.undo());
  CHECK(black.can_declare_win());

  Game white{parse_position("4K4/9/9/9/9/9/4g4/ppppppppp/4k4 w 2rb2p 1")};
  REQUIRE(white.declare_win());
  check_result(white, Reason::Declaration, Color::White);
}

TEST_CASE("入玉宣言の枚数に玉と持駒は含めず、点数に敵陣外の駒は含めない") {
  for (const std::string_view sfen : {"4K4/PPPPPPPPP/4G4/4G4/9/9/9/9/4k4 b 2RB2P 1",
                                      "4K4/9/9/9/9/9/4g4/ppppppppp/4k4 w 2rbp 1",
                                      "4K4/PPPPPPPPP/9/9/9/9/9/9/4k4 b 2R2B 1",
                                      "9/PPPPPPPPP/4G4/4K4/9/9/9/9/4k4 b 2RB3P 1",
                                      "r3K4/PPPPPPPPP/4G4/9/9/9/9/9/4k4 b R2B3P 1"}) {
    Game game{parse_position(sfen)};
    CHECK_FALSE_MESSAGE(game.can_declare_win(), sfen);
    CHECK_FALSE(game.declare_win());
    CHECK_FALSE(game.result().has_value());
  }
}

TEST_CASE("入玉宣言で竜と馬はそれぞれ5点として数える") {
  const Game game{parse_position("4K4/PPPPPPPPP/3+B+R4/9/9/9/9/9/k8 b R4P 1")};
  CHECK(game.can_declare_win());
}

void check_search_state(const Game &search, const Game &normal) {
  CHECK(search.position() == normal.position());
  CHECK(search.last_move() == normal.last_move());
  CHECK(search.last_move(1) == normal.last_move(1));
  CHECK(std::ranges::equal(search.legal_moves(), normal.legal_moves()));
  CHECK(search.result() == normal.result());
  CHECK(search.can_declare_win() == normal.can_declare_win());
  CHECK(detail::SearchAccess::in_check(search) == normal.position().in_check(normal.position().turn()));
}

// 通常着手と同じ手順を探索側でたどり、戻した後に同じバッファを再使用する。
void verify_search_line(const Game &root, std::initializer_list<std::string_view> line) {
  auto search = root;
  auto normal = root;
  std::vector<std::vector<Move>> buffers(line.size());
  for (int iteration = 0; iteration < 2; ++iteration) {
    std::size_t depth = 0;
    for (const auto usi : line) {
      INFO(usi);
      check_search_state(search, normal);
      REQUIRE(normal.play(usi).has_value());
      const auto move = normal.last_move();
      if (!move) {
        FAIL("着手が記録されていません");
        return;
      }
      const auto parent = search.legal_moves();
      const auto before = search.position();
      CHECK(detail::SearchAccess::gives_check(search, *move) == normal.position().in_check(normal.position().turn()));
      CHECK(search.position() == before);
      auto &buffer = buffers.at(depth++);
      detail::SearchAccess::push(search, *move, buffer);
      CHECK(buffer.data() == parent.data());
      CHECK(buffer.size() == parent.size());
      check_search_state(search, normal);
    }
    while (depth != 0) {
      auto &buffer = buffers.at(--depth);
      const auto *const parent_data = buffer.data();
      detail::SearchAccess::pop(search, buffer);
      CHECK(search.legal_moves().data() == parent_data);
      REQUIRE(normal.undo());
      check_search_state(search, normal);
    }
    check_search_state(search, root);
  }
}

TEST_CASE("探索用着手と巻き戻しは成駒取り・駒打ち・手数制限で通常の履歴と一致する") {
  verify_search_line(Game{Position::initial(), 5}, {"7g7f", "3c3d", "8h2b+", "3a2b", "B*5e"});
  verify_search_line(Game{parse_position("8k/9/7KG/9/9/9/9/9/9 b - 1"), 1}, {"1c1b"});
  verify_search_line(Game{parse_position("4K4/PPPPPPPPP/4G4/9/9/9/9/9/4k4 w 2RB3P 1")}, {"5i6i"});
}

TEST_CASE("探索用着手は実戦の履歴を含めて千日手と連続王手の千日手を判定する") {
  Game repetition{parse_position("4k4/9/9/9/9/9/9/9/4K4 b - 1")};
  Game perpetual{parse_position("4k4/9/9/9/9/9/4r4/9/4K4 b - 1")};
  for (int i = 0; i < 2; ++i) {
    play_cycle(repetition, {"5i6i", "5a6a", "6i5i", "6a5a"});
    play_cycle(perpetual, {"5i4i", "5g4g", "4i5i", "4g5g"});
  }
  verify_search_line(repetition, {"5i6i", "5a6a", "6i5i", "6a5a"});
  verify_search_line(perpetual, {"5i4i", "5g4g", "4i5i", "4g5g"});
}
} // namespace
} // namespace chinpansy
