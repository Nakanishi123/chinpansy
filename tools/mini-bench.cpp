#include "chinpansy/game.hpp"
#include "chinpansy/mini.hpp"
#include "chinpansy/move.hpp"
#include "chinpansy/position.hpp"
#include "model_io.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <iostream>
#include <ratio>
#include <span>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {
using chinpansy::Game;
using chinpansy::Mini;
using chinpansy::MiniEvaluator;
using chinpansy::Move;
using chinpansy::Position;
struct Sample {
  Move move;
  Position after;
};

template <class Operation>
std::int64_t measure(std::string_view name, std::span<const Sample> samples, Operation operation) {
  using Clock = std::chrono::steady_clock;
  constexpr int repeats = 100;
  std::array<double, 5> times{};
  std::int64_t checksum = 0;
  for (auto &time : times) {
    const auto start = Clock::now();
    for (int iteration = 0; iteration < repeats; ++iteration) {
      for (const auto &sample : samples) {
        checksum += operation(sample);
      }
    }
    time = std::chrono::duration<double, std::nano>(Clock::now() - start).count() /
           (repeats * static_cast<double>(samples.size()));
  }
  std::ranges::sort(times);
  std::cout << name << " ns=" << times.at(times.size() / 2) << " checksum=" << checksum << '\n';
  return checksum;
}

void advance(Game &game, Move move) {
  if (!game.play(move)) {
    throw std::logic_error("初期局面からの着手に失敗しました");
  }
}

void restore(Game &game) {
  if (!game.undo()) {
    throw std::logic_error("初期局面に戻せませんでした");
  }
}

bool benchmark(const Mini &model) {
  Game game;
  const auto initial = game.position();
  std::vector<Sample> samples;
  for (const auto move : initial.legal_moves()) {
    advance(game, move);
    samples.push_back({.move = move, .after = game.position()});
    restore(game);
  }
  // 一手後の局面は計測の外で用意し、盤面処理と評価処理を分ける。
  MiniEvaluator evaluator(model, initial);
  const auto full = measure("full", samples, [&](const Sample &sample) { return model.evaluate(sample.after); });
  const auto delta = measure("update+eval+undo", samples, [&](const Sample &sample) {
    evaluator.update(initial, sample.move, false);
    const int score = evaluator.evaluate(sample.after);
    evaluator.update(initial, sample.move, true);
    return score;
  });
  measure("eval-initial", samples, [&](const Sample &) { return evaluator.evaluate(initial); });
  measure("play+undo", samples, [&](const Sample &sample) {
    advance(game, sample.move);
    const auto size = game.legal_moves().size();
    restore(game);
    return static_cast<int>(size);
  });
  return full == delta && evaluator.evaluate(initial) == model.evaluate(initial) && game.position() == initial;
}
} // namespace

int main(int argc, char **argv) try {
  const std::span args(argv, static_cast<std::size_t>(argc));
  if (args.size() != 2) {
    std::cerr << "使い方: mini-bench 評価関数ディレクトリ\n";
    return 2;
  }
  const auto model = chinpansy::io::read_mini(args.back());
  if (!model) {
    std::cerr << model.error() << '\n';
    return 1;
  }
  return benchmark(*model) ? 0 : 1;
} catch (const std::exception &error) {
  std::cerr << error.what() << '\n';
  return 1;
}
