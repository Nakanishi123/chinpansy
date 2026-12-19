#include "chinpansy/mini.hpp"
#include "chinpansy/game.hpp"
#include "chinpansy/move.hpp"
#include "chinpansy/position.hpp"
#include "mini_fixture.hpp"
#include "model_io.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <doctest/doctest.h>
#include <filesystem>
#include <iterator>
#include <random>
#include <span>
#include <string_view>
#include <vector>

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

std::uint64_t little_endian(double value) {
  const auto bits = std::bit_cast<std::uint64_t>(value);
  if constexpr (std::endian::native == std::endian::big) {
    return std::byteswap(bits);
  }
  return bits;
}

TEST_CASE("11miniは玉での駒取りと駒打ちで進行度の境界を正確に往復する") {
  const std::filesystem::path directory = CHINPANSY_MINI_DIR;
  auto nn = io::read_bytes(directory / "nn.bin").value();
  // 終端の各出力層の重みを0、バイアスを層番号×24とし、選ばれた層を直接観測する。
  constexpr std::size_t head_size = 35176;
  REQUIRE(nn.size() >= 8 * head_size);
  for (std::size_t layer = 0; layer < 8; ++layer) {
    auto output = std::span{nn}.subspan(nn.size() - ((7 - layer) * head_size) - 68, 68);
    std::ranges::fill(output, 0);
    output.front() = static_cast<char>(layer * 24);
  }

  // どちらの玉も自分視点で5九（44）から6八（52）へ動く。進行度が0なら第4層、微小な負なら第3層。
  constexpr std::array<std::string_view, 4> moves{"5i6h", "5a4b", "P*7d", "P*3f"};
  constexpr std::array layers{4, 3, 4, 3, 3};
  for (const auto epsilon : {1.0 / 65536, 1e-5}) {
    CAPTURE(epsilon);
    std::vector<std::uint64_t> progress(std::size_t{81} * 1548);
    progress.at((44 * 1548) + 223) = little_endian(0.25);
    progress.at((44 * 1548) + 118) = little_endian(-0.25);
    progress.at((52 * 1548) + 118) = little_endian(-0.25);
    progress.at((52 * 1548) + 1) = little_endian(-epsilon);
    progress.at((52 * 1548) + 20) = little_endian(epsilon);
    progress.at((52 * 1548) + 147) = little_endian(-epsilon);
    const auto model = Mini::load(std::as_bytes(std::span{nn}), std::as_bytes(std::span{progress})).value();
    Game game(Position::from_sfen("4k4/5P3/9/9/9/9/9/3p5/4K4 b - 1").value());
    MiniEvaluator evaluator(model, game.position());
    CHECK(evaluator.evaluate(game.position()) == layers.front());
    for (const auto usi : moves) {
      CAPTURE(usi);
      const auto move = game.position().find_move(usi);
      if (!move) {
        FAIL("玉の移動または駒打ちができません");
        return;
      }
      evaluator.update(game.position(), *move, false);
      REQUIRE(game.play(*move).has_value());
      CHECK(evaluator.evaluate(game.position()) == layers.at(game.position().ply() - 1));
      CHECK(evaluator.evaluate(game.position()) == model.evaluate(game.position()));
    }
    while (const auto move = game.last_move()) {
      REQUIRE(game.undo());
      evaluator.update(game.position(), *move, true);
      CHECK(evaluator.evaluate(game.position()) == layers.at(game.position().ply() - 1));
    }
  }
}

TEST_CASE("11miniは16ビットに収まらない累積値でも飽和後の出力を保つ") {
  const std::filesystem::path directory = CHINPANSY_MINI_DIR;
  auto nn = io::read_bytes(directory / "nn.bin").value();
  const auto progress = io::read_bytes(directory / "progress.bin").value();
  constexpr std::string_view tag = "COMPRESSED_LEB128";
  const auto block = std::ranges::search(nn, tag);
  REQUIRE(std::distance(block.end(), nn.end()) >= 4 + 4096);
  // 実モデルのバイアスは1要素1バイト。すべて正の3バイト表現に置き換える。
  const auto start = static_cast<std::size_t>(std::distance(nn.begin(), block.end()));
  nn.at(start + 1) = 0x30;
  nn.insert(block.end() + 4, std::size_t{2} * 4096, 0);
  const auto load = [&](unsigned bias) {
    for (std::size_t i = 0; i < 4096; ++i) {
      nn.at(start + 4 + (3 * i)) = static_cast<char>(0x80U | (bias & 0x7fU));
      nn.at(start + 5 + (3 * i)) = static_cast<char>(0x80U | ((bias >> 7) & 0x7fU));
      nn.at(start + 6 + (3 * i)) = static_cast<char>(bias >> 14);
    }
    return Mini::load(std::as_bytes(std::span{nn}), std::as_bytes(std::span{progress})).value();
  };
  // 実モデルの特徴量の絶対値は最大538。どちらのバイアスでも全入力が127に飽和する。
  const auto saturated = load(24576);
  const auto extreme = load(32767);
  Game game;
  MiniEvaluator evaluator(extreme, game.position());
  CHECK(evaluator.evaluate(game.position()) == saturated.evaluate(game.position()));
  const auto move = game.legal_moves().front();
  evaluator.update(game.position(), move, false);
  REQUIRE(game.play(move).has_value());
  CHECK(evaluator.evaluate(game.position()) == saturated.evaluate(game.position()));
  REQUIRE(game.undo());
  evaluator.update(game.position(), move, true);
  CHECK(evaluator.evaluate(game.position()) == saturated.evaluate(game.position()));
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
