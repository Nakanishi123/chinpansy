#include "chinpansy/game.hpp"
#include "chinpansy/move.hpp"
#include "chinpansy/position.hpp"
#include "chinpansy/search.hpp"
#include "chinpansy/types.hpp"
#include "move_order.hpp"
#include <algorithm>
#include <array>
#include <doctest/doctest.h>
#include <stdexcept>
#include <string_view>

namespace chinpansy::detail {
namespace {
SearchOptions continuation_only() {
  SearchOptions options;
  options.history = false;
  options.killers = false;
  options.continuation = true;
  return options;
}

Candidate response(const Game &game, std::string_view usi) {
  if (const auto move = game.position().find_move(usi)) {
    return {.move = *move, .priority = 0};
  }
  throw std::logic_error("テスト局面で応手を指せません");
}

int priority(const Frame &frame, Move move) {
  const auto it = std::ranges::find(frame.candidates, move, &Candidate::move);
  if (it == frame.candidates.end()) {
    throw std::logic_error("テスト局面の候補手がありません");
  }
  return it->priority;
}

TEST_CASE("継続履歴は直前手ごとに静かな応手の成功と失敗を区別し、未探索手を罰しない") {
  Game game;
  REQUIRE(game.play("7g7f").has_value());
  Game other;
  REQUIRE(other.play("2g2f").has_value());
  Game no_previous(game.position());
  const auto options = continuation_only();
  MoveOrder order;
  Frame frame;
  auto tried = std::array{response(game, "8c8d"), response(game, "9c9d"), response(game, "3c3d")};
  tried.at(1).skipped = true;
  order.cutoff(game.position().turn(), 4, tried, frame, options, game.last_move());
  order.prepare(game, frame, {}, false, options);
  CHECK(frame.candidates.front().move == tried.back().move);
  CHECK(priority(frame, tried.back().move) > 0);
  CHECK(priority(frame, tried.front().move) < 0);
  CHECK(priority(frame, tried.at(1).move) == 0);
  for (const auto *unrelated : {&other, &no_previous}) {
    order.prepare(*unrelated, frame, {}, false, options);
    CHECK(priority(frame, tried.back().move) == 0);
    CHECK(priority(frame, tried.front().move) == 0);
  }
}

TEST_CASE("継続履歴は単独で無効化でき、持ち越し時に減衰し、新規対局では消える") {
  Game game;
  REQUIRE(game.play("7g7f").has_value());
  MoveOrder order;
  Frame frame;
  auto options = continuation_only();
  const auto tried = std::array{response(game, "8c8d"), response(game, "3c3d")};
  const auto learn = [&] { order.cutoff(game.position().turn(), 4, tried, frame, options, game.last_move()); };
  const auto inspect = [&] {
    order.prepare(game, frame, {}, false, options);
    return priority(frame, tried.back().move);
  };
  options.continuation = false;
  learn();
  options.continuation = true;
  CHECK(inspect() == 0);
  learn();
  const auto bonus = inspect();
  const auto penalty = priority(frame, tried.front().move);
  REQUIRE(bonus > 0);
  REQUIRE(penalty < 0);
  options.tuning.continuation_percent = 50;
  CHECK(inspect() == bonus / 2);
  options.tuning.continuation_percent = 100;
  options.continuation = false;
  CHECK(inspect() == 0);
  options.continuation = true;
  order.decay();
  CHECK(inspect() == bonus / 2);
  CHECK(priority(frame, tried.front().move) == penalty / 2);
  order.clear();
  CHECK(inspect() == 0);
  CHECK(priority(frame, tried.front().move) == 0);
}

TEST_CASE("継続履歴は成り後の直前駒と着地点を識別する") {
  const auto start = Position::from_sfen("4k4/9/9/2P6/9/9/9/9/4K4 b - 1").value();
  Game promoted(start);
  Game plain(start);
  Game tokin(Position::from_sfen("4k4/9/9/2+P6/9/9/9/9/4K4 b - 1").value());
  REQUIRE(promoted.play("7d7c+").has_value());
  REQUIRE(plain.play("7d7c").has_value());
  REQUIRE(tokin.play("7d7c").has_value());
  MoveOrder order;
  Frame frame;
  const auto options = continuation_only();
  const auto tried = std::array{response(promoted, "5a4a")};
  order.cutoff(Color::White, 3, tried, frame, options, promoted.last_move());
  order.prepare(plain, frame, {}, false, options);
  CHECK(priority(frame, tried.front().move) == 0);
  order.prepare(tokin, frame, {}, false, options);
  CHECK(priority(frame, tried.front().move) > 0);
}

TEST_CASE("同種の駒の移動と駒打ちが同じ応手になる場合、成功分を失敗扱いしない") {
  Game game(Position::from_sfen("3gkg3/9/9/9/9/9/2P6/9/4K4 b g 1").value());
  REQUIRE(game.play("7g7f").has_value());
  MoveOrder order;
  Frame frame;
  const auto options = continuation_only();
  const auto tried = std::array{response(game, "4a5b"), response(game, "6a5b"), response(game, "G*5b")};
  order.cutoff(Color::White, 4, tried, frame, options, game.last_move());
  order.prepare(game, frame, {}, false, options);
  const auto score = priority(frame, tried.back().move);
  CHECK(score > 0);
  CHECK(priority(frame, tried.front().move) == score);
  CHECK(priority(frame, tried.at(1).move) == score);
  CHECK(priority(frame, response(game, "5a5b").move) == 0);
}

TEST_CASE("継続履歴は直マップの衝突で別の手に加点しない") {
  // 1八香・3二銀と4八銀・1四歩の組は、16384要素の表で同じ場所を参照する。
  Game first;
  Game other;
  REQUIRE(first.play("1i1h").has_value());
  REQUIRE(other.play("3i4h").has_value());
  MoveOrder order;
  Frame frame;
  const auto options = continuation_only();
  const auto tried = std::array{response(first, "3a3b")};
  order.cutoff(Color::White, 3, tried, frame, options, first.last_move());
  order.prepare(other, frame, {}, false, options);
  CHECK(priority(frame, response(other, "1c1d").move) == 0);
}

TEST_CASE("通常履歴と継続履歴の合計はキラー・置換表の優先度を越えない") {
  Game game;
  REQUIRE(game.play("7g7f").has_value());
  MoveOrder order;
  Frame frame;
  auto options = continuation_only();
  options.history = true;
  const auto tried = std::array{response(game, "8c8d"), response(game, "3c3d")};
  for (int i = 0; i < 100; ++i) {
    order.cutoff(Color::White, 12, tried, frame, options, game.last_move());
  }
  options.killers = true;
  frame.remember(response(game, "4c4d").move.packed());
  frame.remember(response(game, "5c5d").move.packed());
  order.prepare(game, frame, tried.front().move.packed(), false, options);
  CHECK(frame.candidates.front().move == tried.front().move);
  CHECK(frame.candidates.at(1).packed == frame.killers.front());
  CHECK(frame.candidates.at(2).packed == frame.killers.back());
  CHECK(frame.candidates.at(3).move == tried.back().move);
  CHECK(frame.candidates.at(3).priority > 12000);
  CHECK(frame.candidates.at(3).priority < 20000);
  order.clear();
  order.prepare(game, frame, {}, false, options);
  CHECK(priority(frame, tried.back().move) == 0);
}
} // namespace
} // namespace chinpansy::detail
