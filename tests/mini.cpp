#include "chinpansy/mini.hpp"
#include "chinpansy/game.hpp"
#include "chinpansy/move.hpp"
#include "mini_fixture.hpp"
#include "model_io.hpp"
#include <algorithm>
#include <array>
#include <cstddef>
#include <doctest/doctest.h>
#include <filesystem>
#include <iterator>
#include <random>
#include <span>
#include <string_view>

namespace chinpansy {
namespace {
TEST_CASE("11miniの内部値が平手からの成り・取り・駒打ちで一致する") {
  // 別プロセスのUSI evalで照合した手番視点の内部値。cpへの換算前。
  constexpr std::array<std::string_view, 7> moves{"7g7f", "3c3d", "2g2f", "8c8d", "8h2b+", "3a2b", "B*4e"};
  constexpr std::array expected{39, -62, 41, -46, 51, -1445, -45, 282};
  Game game;
  MiniEvaluator evaluator(test_model(), game.position());
  CHECK(evaluator.evaluate(game.position()) == expected.front());
  for (std::size_t index = 0; index < moves.size(); ++index) {
    const auto move = game.position().find_move(moves.at(index));
    if (!move) {
      FAIL("検証用の指し手が見つかりません");
      return;
    }
    evaluator.update(game.position(), *move, false);
    REQUIRE(game.play(*move).has_value());
    CHECK(evaluator.evaluate(game.position()) == expected.at(index + 1));
    CHECK(test_model().evaluate(game.position()) == expected.at(index + 1));
  }
}

TEST_CASE("11miniは着手と巻き戻しの各局面で全計算と差分計算が一致する") {
  Game game;
  MiniEvaluator evaluator(test_model(), game.position());
  std::mt19937 random{719731};
  for (int ply = 0; ply < 128 && !game.result(); ++ply) {
    const auto moves = game.legal_moves();
    const auto move = moves[random() % moves.size()];
    evaluator.update(game.position(), move, false);
    REQUIRE(game.play(move).has_value());
    CHECK(evaluator.evaluate(game.position()) == test_model().evaluate(game.position()));
  }
  while (const auto move = game.last_move()) {
    REQUIRE(game.undo());
    evaluator.update(game.position(), *move, true);
    CHECK(evaluator.evaluate(game.position()) == test_model().evaluate(game.position()));
  }
  CHECK(evaluator.evaluate(game.position()) == 39);
}

TEST_CASE("11miniは壊れたヘッダー・圧縮列・出力層・進行度を拒否する") {
  const std::filesystem::path directory = CHINPANSY_MINI_DIR;
  auto nn = io::read_bytes(directory / "nn.bin").value();
  auto progress = io::read_bytes(directory / "progress.bin").value();
  const auto network = std::as_bytes(std::span{nn});
  const auto stages = std::as_bytes(std::span{progress});
  CHECK_FALSE(Mini::load(network, stages.subspan(1)).has_value());
  CHECK_FALSE(Mini::load(network.first(network.size() - 1), stages).has_value());
  CHECK_FALSE(Mini::load(network.subspan(1), stages).has_value());
  auto invalid = progress;
  std::fill_n(invalid.begin(), 8, static_cast<char>(0xff));
  CHECK_FALSE(Mini::load(network, std::as_bytes(std::span{invalid})).has_value());
  constexpr std::string_view tag = "COMPRESSED_LEB128";
  const auto block = std::ranges::search(nn, tag);
  REQUIRE(std::distance(block.end(), nn.end()) >= 7);
  // 長さフィールドの次の値を3バイト目でも終端しない表現にする。
  std::fill_n(block.end() + 4, 3, static_cast<char>(0x80));
  CHECK_FALSE(Mini::load(network, stages).has_value());
}
} // namespace
} // namespace chinpansy
