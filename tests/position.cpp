#include "chinpansy/position.hpp"
#include "chinpansy/bitboard.hpp"
#include "chinpansy/move.hpp"
#include "chinpansy/types.hpp"
#include "move_access.hpp"

#include <doctest/doctest.h>

#include <random>
#include <string>
#include <string_view>
#include <vector>

namespace chinpansy {
namespace {
constexpr std::string_view initial_sfen = "lnsgkgsnl/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL b - 1";

TEST_CASE("初期局面の座標、駒、ビットボード、SFEN") {
  const auto position = Position::initial();
  CHECK(position.sfen() == initial_sfen);
  CHECK(position.ply() == 1);
  CHECK(position.turn() == Color::Black);
  CHECK(position.king(Color::Black) == square(5, 9));
  CHECK(position.king(Color::White) == square(5, 1));
  CHECK(position.at(square(8, 2)) == Piece{.kind = Kind::Rook, .color = Color::White});
  CHECK(position.at(square(8, 8)) == Piece{.kind = Kind::Bishop, .color = Color::Black});
  CHECK(position.pieces(Kind::Pawn).count() == 18);
  CHECK(position.pieces(Kind::Empty).count() == 41);
  for (const auto side : {Color::Black, Color::White}) {
    CHECK(position.occupied(side).count() == 20);
    CHECK(position.hand(side, Kind::Pawn) == 0);
    CHECK(position.hand(side, Kind::King) == 0);
    CHECK(position.hand(side, Kind::Horse) == 0);
  }
}

TEST_CASE("SFENは成駒、持ち駒、手番、手数を往復できる") {
  const auto position = Position::from_sfen("4k4/9/9/+p+l+n+s5/9/5+S+N+L+P/9/9/4K4 w 16P4G2l2N2S2bRr 4294967295");
  REQUIRE(position.has_value());
  CHECK(position->turn() == Color::White);
  CHECK(position->hand(Color::Black, Kind::Pawn) == 16);
  CHECK(position->hand(Color::White, Kind::Lance) == 2);
  CHECK(position->hand(Color::White, Kind::Bishop) == 2);
  CHECK(position->sfen() == "4k4/9/9/+p+l+n+s5/9/5+S+N+L+P/9/9/4K4 w R4G2S2N16Pr2b2l 4294967295");
  CHECK(Position::from_sfen(position->sfen()) == position);

  const auto partial = Position::from_sfen("  4k4/9/9/2+b6/9/6+R2/9/9/4K4 b - 23\n");
  REQUIRE(partial.has_value());
  CHECK(partial->at(square(7, 4)).kind == Kind::Horse);
  CHECK(partial->at(square(3, 6)).kind == Kind::Dragon);
  CHECK(Position::from_sfen(partial->sfen()) == partial);
  CHECK(Position::from_sfen("4k4/9/9/9/4P4/4+P4/9/9/4K4 b - 5").has_value());
  CHECK(Position::from_sfen("4k4/9/9/9/4r4/9/9/9/4K4 b - 1").has_value());
}

TEST_CASE("壊れたSFENと対局に使えない局面を拒否する") {
  for (const std::string_view text : {"",
                                      "9/9/9/9/9/9/9/9/9 b - 1",
                                      "4k4/9/9/9/9/9/9/4K4 b - 1",
                                      "4k4/9/9/9/9/9/9/9/4K4/9 b - 1",
                                      "4k4/9/9/9/9/9/9/9/4K5 b - 1",
                                      "4k4/9/9/9/9/9/9/9/4K3 b - 1",
                                      "4k4/9/9/9/9/9/9/9/4K22 b - 1",
                                      "4k4/9/9/9/9/9/9/9/4K3+ b - 1",
                                      "4k4/9/9/9/9/9/9/9/4K3+G b - 1",
                                      "4k4/9/9/9/9/9/9/9/4+K4 b - 1",
                                      "4k4/9/9/9/9/9/9/9/4K3X b - 1",
                                      "4k4/9/9/9/9/9/9/9/4k4 b - 1",
                                      "4k4/9/9/9/9/9/9/9/K3K4 b - 1",
                                      "4k4/9/9/9/4P4/4P4/9/9/4K4 b - 1",
                                      "4k4/9/9/9/4p4/4p4/9/9/4K4 w - 1",
                                      "P3k4/9/9/9/9/9/9/9/4K4 b - 1",
                                      "4k4/9/9/9/9/9/9/9/4K3l b - 1",
                                      "4k4/N8/9/9/9/9/9/9/4K4 b - 1",
                                      "4k4/9/9/9/9/9/9/8n/4K4 b - 1",
                                      "4k4/9/9/9/4R4/9/9/9/4K4 b - 1",
                                      "4k4/9/9/9/9/9/9/9/4K3+R b 2r 1",
                                      "4k4/9/9/9/9/9/9/9/4K4 x - 1",
                                      "4k4/9/9/9/9/9/9/9/4K4 b -",
                                      "4k4/9/9/9/9/9/9/9/4K4 b - 1 extra"}) {
    CAPTURE(text);
    CHECK_FALSE(Position::from_sfen(text).has_value());
  }
}

TEST_CASE("持ち駒の種類、重複、総数と手数の境界を検査する") {
  const std::string board = "4k4/9/9/9/9/9/9/9/4K4 b ";
  for (const auto *invalid : {"K 1",
                              "k 1",
                              "X 1",
                              "-p 1",
                              "P- 1",
                              "0P 1",
                              "1P 1",
                              "01P 1",
                              "PP 1",
                              "2P3P 1",
                              "2 1",
                              "19P 1",
                              "18Pp 1",
                              "2bB 1",
                              "99999999999999999999999P 1",
                              "- 0",
                              "- -1",
                              "- 1x",
                              "- 4294967296"}) {
    CAPTURE(invalid);
    CHECK_FALSE(Position::from_sfen(board + invalid).has_value());
  }
  CHECK(Position::from_sfen(board + "18P 1").has_value());
}

TEST_CASE("局面ハッシュは手数に依存せず、手番・持ち駒・盤上の駒を区別する") {
  const auto start = Position::from_sfen("4k4/9/9/9/9/9/9/9/4K4 b P 1");
  const auto other_ply = Position::from_sfen("4k4/9/9/9/9/9/9/9/4K4 b P 51");
  REQUIRE(start.has_value());
  REQUIRE(other_ply.has_value());
  CHECK(start->hash() == other_ply->hash());
  for (const auto *sfen : {"4k4/9/9/9/9/9/9/9/4K4 w P 1",
                           "4k4/9/9/9/9/9/9/9/4K4 b p 1",
                           "4k4/9/9/9/9/9/9/9/4K4 b 2P 1",
                           "4k4/9/9/9/4P4/9/9/9/4K4 b P 1"}) {
    const auto other = Position::from_sfen(sfen);
    REQUIRE(other.has_value());
    CHECK(start->hash() != other->hash());
  }
}

TEST_CASE("成駒を取って成り、持ち駒を打った後に巻き戻せる") {
  auto parsed = Position::from_sfen("4k4/9/2+p6/2R6/9/9/9/9/4K4 b - 27");
  REQUIRE(parsed.has_value());
  auto &position = *parsed;
  const auto original = position;
  std::vector<Move> history;
  for (const auto *usi : {"7d7c+", "5a4a", "P*8d"}) {
    CAPTURE(usi);
    const auto move = position.find_move(usi);
    if (!move) {
      FAIL("指定手が合法手にない");
      return;
    }
    history.push_back(*move);
    detail::MoveAccess::make(position, *move);
    const auto rebuilt = Position::from_sfen(position.sfen());
    REQUIRE(rebuilt.has_value());
    CHECK(position == *rebuilt);
  }
  CHECK(position.sfen() == "5k3/9/2+R6/1P7/9/9/9/9/4K4 w - 30");
  detail::MoveAccess::unmake(position, history.back());
  history.pop_back();
  CHECK(position.hand(Color::Black, Kind::Pawn) == 1);
  while (!history.empty()) {
    detail::MoveAccess::unmake(position, history.back());
    history.pop_back();
  }
  CHECK(position == original);
}

TEST_CASE("乱数で進めた対局は全手順で再構築した局面および巻き戻した局面と一致する") {
  std::mt19937 rng(1785);
  auto position = Position::initial();
  std::vector<Position> states;
  std::vector<Move> history;
  for (int ply = 0; ply < 256; ++ply) {
    const auto legal = position.legal_moves();
    if (legal.empty()) {
      break;
    }
    const auto move = legal.at(rng() % legal.size());
    states.push_back(position);
    history.push_back(move);
    detail::MoveAccess::make(position, move);
    CAPTURE(ply);
    CAPTURE(position.sfen());
    const auto rebuilt = Position::from_sfen(position.sfen());
    REQUIRE(rebuilt.has_value());
    CHECK(position.hash() == rebuilt->hash());
    CHECK(position == *rebuilt);
  }
  while (!history.empty()) {
    detail::MoveAccess::unmake(position, history.back());
    REQUIRE(position == states.back());
    CHECK(position.legal_moves() == states.back().legal_moves());
    history.pop_back();
    states.pop_back();
  }
  CHECK(position == Position::initial());
}
} // namespace
} // namespace chinpansy
