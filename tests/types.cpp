#include "chinpansy/types.hpp"
#include "chinpansy/bitboard.hpp"
#include "chinpansy/move.hpp"
#include "chinpansy/position.hpp"
#include <doctest/doctest.h>
#include <set>
#include <stdexcept>
#include <utility>

using namespace chinpansy;

TEST_CASE("筋単位のマス番号と63+18ビットの境界") {
  static_assert(std::to_underlying(square(7, 9)) == 62);
  static_assert(std::to_underlying(square(8, 1)) == 63);
  Bitboard all;
  CHECK_FALSE(all.first().has_value());
  CHECK_FALSE(all.pop_first().has_value());
  for (int file = 1; file <= 9; ++file) {
    for (int rank = 1; rank <= 9; ++rank) {
      const auto sq = square(file, rank);
      CHECK(file_of(sq) == file);
      CHECK(rank_of(sq) == rank);
      all.set(sq);
      CHECK(all.test(sq));
      CHECK((~all).count() == 80 - std::to_underlying(sq));
    }
  }
  CHECK((~all).empty());
  Bitboard edge;
  edge.set(square(7, 9));
  edge.set(square(8, 1));
  CHECK((all & edge) == edge);
  CHECK((~edge | edge) == all);
  edge.reset(square(7, 9));
  CHECK(edge.count() == 1);
  CHECK(edge.first() == square(8, 1));
  for (int i = 0; i < 81; ++i) {
    CHECK(all.pop_first() == static_cast<Square>(i));
  }
  CHECK(all.empty());
}

TEST_CASE("盤外を拒否する") {
  Bitboard all;
  CHECK_THROWS_AS(all.set(static_cast<Square>(81)), std::out_of_range);
  CHECK_THROWS_AS(static_cast<void>(square(0, 1)), std::out_of_range);
}

TEST_CASE("成りと駒打ちを含む指し手の保存・局面からの復元") {
  const auto pos = Position::from_sfen("4k4/9/3+p5/2B6/9/9/9/9/4K4 b RBGSNLP 1");
  REQUIRE(pos.has_value());
  const auto capture = pos->find_move("7d6c+");
  if (!capture) {
    FAIL("合法手 7d6c+ がない");
    return;
  }
  CHECK(capture->moving() == Kind::Bishop);
  CHECK(capture->captured() == Kind::Tokin);
  CHECK(capture->is_promotion());
  CHECK(capture->from() == square(7, 4));
  CHECK(capture->to() == square(6, 3));
  const auto drop = pos->find_move("P*1i");
  if (!drop) {
    FAIL("合法手 P*1i がない");
    return;
  }
  CHECK(drop->is_drop());
  CHECK_FALSE(drop->from().has_value());
  CHECK(drop->moving() == Kind::Pawn);
  CHECK_FALSE(pos->unpack(static_cast<PackedMove>(0xFFFFU)).has_value());
  CHECK_FALSE(pos->find_move("7d6c++").has_value());
  std::set<PackedMove> seen;
  for (const auto move : pos->legal_moves()) {
    CHECK(seen.insert(move.packed()).second);
    CHECK(pos->unpack(move.packed()) == move);
    CHECK(pos->find_move(move.usi()) == move);
  }
}
