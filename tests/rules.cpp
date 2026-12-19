#include "chinpansy/move.hpp"
#include "chinpansy/position.hpp"
#include "chinpansy/types.hpp"
#include "move_access.hpp"
#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <set>
#include <string>
#include <string_view>

namespace chinpansy {
namespace {
Position load(std::string_view sfen) {
  const auto result = Position::from_sfen(sfen);
  INFO(sfen);
  REQUIRE(result.has_value());
  return *result;
}

TEST_CASE("平手初期局面は王手でなく、合法手は重複なく30手") {
  const auto position = Position::initial();
  CHECK_FALSE(position.in_check(Color::Black));
  CHECK_FALSE(position.in_check(Color::White));
  const auto moves = position.legal_moves();
  CHECK(moves.size() == 30);
  std::set<PackedMove> unique;
  for (const auto move : moves) {
    CHECK(unique.insert(move.packed()).second);
  }
  CHECK(position.find_move("7g7f").has_value());
  CHECK_FALSE(position.find_move("7g7f+").has_value());
  CHECK_FALSE(position.find_move("8h3c+").has_value());
}

TEST_CASE("盤央の各駒の移動先を成・不成で重複させずに数える") {
  struct Case {
    std::string_view token;
    std::size_t targets;
  };
  constexpr std::array cases{Case{.token = "P", .targets = 1},
                             Case{.token = "L", .targets = 4},
                             Case{.token = "N", .targets = 2},
                             Case{.token = "S", .targets = 5},
                             Case{.token = "G", .targets = 6},
                             Case{.token = "B", .targets = 16},
                             Case{.token = "R", .targets = 16},
                             Case{.token = "+P", .targets = 6},
                             Case{.token = "+L", .targets = 6},
                             Case{.token = "+N", .targets = 6},
                             Case{.token = "+S", .targets = 6},
                             Case{.token = "+B", .targets = 20},
                             Case{.token = "+R", .targets = 20}};
  for (const auto &[token, count] : cases) {
    const auto position = load("9/k8/9/9/4" + std::string(token) + "4/9/9/8K/9 b - 1");
    std::set<Square> targets;
    for (const auto move : position.legal_moves()) {
      if (move.from() == square(5, 5)) {
        targets.insert(move.to());
      }
    }
    INFO(token);
    CHECK(targets.size() == count);
  }
}

TEST_CASE("歩・香・桂は行き所がなくなる場合に限り成りが必須") {
  const auto position = load("k8/4P4/5L3/2N6/9/9/9/9/8K b - 1");
  for (const std::string move : {"5b5a", "4c4a", "7d6b", "7d8b"}) {
    CHECK_FALSE(position.find_move(move).has_value());
    CHECK(position.find_move(move + "+").has_value());
  }
  CHECK(position.find_move("4c4b").has_value());
  CHECK(position.find_move("4c4b+").has_value());
  const auto white = load("8k/9/9/9/9/2n6/5l3/4p4/K8 w - 1");
  CHECK_FALSE(white.find_move("5h5i").has_value());
  CHECK(white.find_move("5h5i+").has_value());
  CHECK_FALSE(white.find_move("7f6h").has_value());
  CHECK(white.find_move("7f6h+").has_value());
  CHECK_FALSE(white.find_move("4g4i").has_value());
  CHECK(white.find_move("4g4i+").has_value());
}

TEST_CASE("敵陣からの退却でも成れ、飛び駒は途中の駒を越せない") {
  const auto position = load("k8/9/4S4/9/4R1+b2/9/9/9/8K b - 1");
  CHECK(position.find_move("5c4d").has_value());
  CHECK(position.find_move("5c4d+").has_value());
  CHECK_FALSE(position.find_move("5e5c").has_value());
  CHECK_FALSE(position.find_move("5e5a+").has_value());
  CHECK_FALSE(position.find_move("5e2e").has_value());
  if (const auto capture = position.find_move("5e3e")) {
    CHECK(capture->captured() == Kind::Horse);
  } else {
    FAIL("飛車で馬を取れない");
  }
}

TEST_CASE("二歩の判定は味方の生歩だけを数え、行き所のない駒打ちを除く") {
  const auto position = load("k8/9/9/9/4Pp3/3+P5/9/9/8K b PLN 1");
  CHECK_FALSE(position.find_move("P*5b").has_value());
  CHECK(position.find_move("P*6b").has_value());
  CHECK(position.find_move("P*4b").has_value());
  CHECK_FALSE(position.find_move("P*4a").has_value());
  CHECK_FALSE(position.find_move("L*4a").has_value());
  CHECK(position.find_move("L*4b").has_value());
  CHECK_FALSE(position.find_move("N*4b").has_value());
  CHECK(position.find_move("N*4c").has_value());
  CHECK_FALSE(position.find_move("N*4e").has_value());
  const auto white = load("k8/9/9/9/4Pp3/3+P5/9/9/8K w pln 1");
  CHECK_FALSE(white.find_move("P*4h").has_value());
  CHECK(white.find_move("P*5h").has_value());
  CHECK_FALSE(white.find_move("L*5i").has_value());
  CHECK_FALSE(white.find_move("N*5h").has_value());
  CHECK(white.find_move("N*5g").has_value());
}

TEST_CASE("ピンされた駒も利きを遮ったままなら動ける") {
  const auto position = load("k3r4/9/9/9/9/9/9/4G4/4K4 b - 1");
  CHECK_FALSE(position.in_check(Color::Black));
  CHECK_FALSE(position.find_move("5h4h").has_value());
  CHECK(position.find_move("5h5g").has_value());
}

TEST_CASE("王手中は合駒で遮れる直線上にのみ打てるが、両王手では玉を逃がす") {
  const auto single = load("k3r4/9/9/9/9/9/9/9/4K4 b P 1");
  CHECK(single.in_check(Color::Black));
  CHECK(std::ranges::count_if(single.legal_moves(), &Move::is_drop) == 7);
  CHECK(single.find_move("P*5b").has_value());
  CHECK_FALSE(single.find_move("P*6b").has_value());
  const auto both = load("k3r4/9/9/9/9/7b1/9/9/4K4 b S 1");
  const auto moves = both.legal_moves();
  REQUIRE_FALSE(moves.empty());
  for (const auto move : moves) {
    CHECK(move.moving() == Kind::King);
  }
  CHECK_FALSE(both.find_move("5i4h").has_value());
}

TEST_CASE("先後の桂跳びの王手に合駒はできない") {
  for (const std::string_view sfen : {"k8/9/9/9/9/9/3n5/9/4K4 b G 1", "4k4/9/5N3/9/9/9/9/9/8K w g 1"}) {
    const auto position = load(sfen);
    CHECK(position.in_check(position.turn()));
    CHECK(std::ranges::none_of(position.legal_moves(), &Move::is_drop));
  }
}

TEST_CASE("打ち歩詰めと、逃げられる歩打ち・歩以外の詰みを区別する") {
  const auto mate = load("3lkl3/9/4G4/9/9/9/9/9/8K b GP 1");
  CHECK_FALSE(mate.find_move("P*5b").has_value());
  CHECK(mate.find_move("G*5b").has_value());
  CHECK_FALSE(load("8k/9/9/9/9/9/4g4/9/3LKL3 w p 1").find_move("P*5h").has_value());
  CHECK(load("3lk4/9/4G4/9/9/9/9/9/8K b P 1").find_move("P*5b").has_value());
  CHECK(load("3lkl3/9/9/9/9/9/9/9/8K b P 1").find_move("P*5b").has_value());
  CHECK(load("3skl3/9/4G4/9/9/9/9/9/8K b P 1").find_move("P*5b").has_value());
  // 銀で歩を取ると飛車の利きが玉に届くため、銀では逃れられない。
  CHECK_FALSE(load("2Rskl3/9/4G4/9/9/9/9/9/8K b P 1").find_move("P*5b").has_value());
}

TEST_CASE("盤上の歩を突いて詰ませるのは合法") {
  auto position = load("3lkl3/9/3GPG3/9/9/9/9/9/8K b - 1");
  if (const auto push = position.find_move("5c5b")) {
    detail::MoveAccess::make(position, *push);
    CHECK(position.in_check(Color::White));
    CHECK(position.legal_moves().empty());
  } else {
    FAIL("歩を突けない");
  }
}
} // namespace
} // namespace chinpansy
