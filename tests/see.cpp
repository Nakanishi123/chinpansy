#include "see.hpp"
#include "chinpansy/move.hpp"
#include "chinpansy/position.hpp"
#include "chinpansy/types.hpp"
#include "move_access.hpp"
#include <doctest/doctest.h>

#include <algorithm>
#include <optional>
#include <random>
#include <string_view>
#include <tuple>

namespace chinpansy {
namespace {
using detail::piece_value;

int exchange(std::string_view sfen, std::string_view usi) {
  const auto position = Position::from_sfen(sfen).value();
  const auto move = position.find_move(usi);
  if (move) {
    return detail::see(position, *move);
  }
  FAIL("局面に指定の合法手がありません: " << sfen << " " << usi);
  return 0;
}

TEST_CASE("駒取りは盤上の損失に持ち駒を足し、成駒は生駒として手に入る") {
  CHECK(exchange("4k4/9/9/9/4p4/4P4/9/9/4K4 b - 1", "5f5e") == 200);
  CHECK(exchange("4k4/9/9/9/4+p4/4P4/9/9/4K4 b - 1", "5f5e") == 650);
  CHECK(exchange("4k4/9/4p4/4P4/9/9/9/9/4K4 b - 1", "5d5c") == 200);
  CHECK(exchange("4k4/9/4p4/4P4/9/9/9/9/4K4 b - 1", "5d5c+") == 650);
}

TEST_CASE("着手の駒打ちと取り返しの成りも損益に反映する") {
  CHECK(exchange("4k4/9/9/4p4/9/9/9/9/4K4 b P 1", "P*5e") == -200);
  CHECK(exchange("4k4/9/9/9/9/4p4/4s4/4R4/4K4 b - 1", "5h5g") == -1550);
}

TEST_CASE("飛車が動いて開いた香の利きと、さらに奥の飛車の利きを追う") {
  CHECK(exchange("4k4/9/9/4p4/4n4/4R4/9/9/4K4 b - 1", "5f5e") == -1360);
  CHECK(exchange("4k4/9/9/4p4/4n4/4R4/4L4/9/4K4 b - 1", "5f5e") == -1160);
  CHECK(exchange("4k4/9/4r4/4p4/4n4/4R4/4L4/9/4K4 b - 1", "5f5e") == -1360);
  // 5六の飛、5七の香が順番に動くと、その後ろの5八の香も取り返せる。
  CHECK(exchange("4k4/9/4r4/4p4/4n4/4R4/4L4/4L4/4K4 b - 1", "5f5e") == -1160);
}

TEST_CASE("玉による取り返しは相手の利きがある場合には許さない") {
  CHECK(exchange("4k4/4p4/9/9/9/4R4/9/9/4K4 b - 1", "5f5b+") == -1800);
  CHECK(exchange("4k4/4p4/9/6B2/9/4R4/9/9/4K4 b - 1", "5f5b+") == 400);
}

TEST_CASE("ピンされた金で取れないときは次に安い合法な駒を調べる") {
  CHECK(exchange("4k4/9/9/4g4/5p3/5S3/9/4R4/4K4 b - 1", "4f4e") == 200);
  CHECK(exchange("4k4/9/5r3/4g4/5p3/5S3/9/4R4/4K4 b - 1", "4f4e") == -700);
}

TEST_CASE("桂の利きの向きは先後で反転する") {
  CHECK(exchange("4k4/9/5n3/9/4p4/4R4/9/9/4K4 b - 1", "5f5e") == -1800);
  CHECK(exchange("4k4/9/9/4r4/4P4/9/5N3/9/4K4 w - 1", "5d5e") == -1800);
}

// 比較側は探索用の逆引き表に依存せず、合法手をすべて作って同じマスへの着手を選別する。
int captured_value(Kind kind) {
  return piece_value(kind) + piece_value(unpromote(kind));
}

auto order_key(Move move) {
  return std::tuple{captured_value(move.moving()), move.from(), !move.is_promotion()};
}

int reference_exchange(Position position, Move move) {
  int value = captured_value(move.captured());
  if (move.is_promotion()) {
    value += piece_value(promote(move.moving())) - piece_value(move.moving());
  }
  detail::MoveAccess::make(position, move);
  std::optional<Move> cheapest;
  for (const auto reply : position.legal_moves()) {
    if (reply.to() == move.to() && (!cheapest || order_key(reply) < order_key(*cheapest))) {
      cheapest = reply;
    }
  }
  return cheapest ? value - std::max(0, reference_exchange(position, *cheapest)) : value;
}

TEST_CASE("静的交換評価をランダム対局の全合法手方式と照合する") {
  auto position = Position::initial();
  std::mt19937 random{493};
  for (int i = 0; i < 160; ++i) {
    const auto moves = position.legal_moves();
    if (moves.empty()) {
      position = Position::initial();
      continue;
    }
    for (const auto move : moves) {
      if (move.captured() != Kind::Empty || i % 10 == 0) {
        CHECK_MESSAGE(detail::see(position, move) == reference_exchange(position, move),
                      position.sfen() << " " << move.usi());
      }
    }
    detail::MoveAccess::make(position, moves.at(random() % moves.size()));
  }
}
} // namespace
} // namespace chinpansy
