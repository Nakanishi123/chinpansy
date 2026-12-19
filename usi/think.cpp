#include "think.hpp"
#include "chinpansy/game.hpp"
#include "chinpansy/mini.hpp"
#include "chinpansy/search.hpp"
#include "chinpansy/types.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <istream>
#include <sstream>
#include <string>
#include <utility>
#ifndef __EMSCRIPTEN__
#include <syncstream>
#include <thread>
#endif

namespace usi {
namespace {
using Clock = std::chrono::steady_clock;
using Ms = std::chrono::milliseconds;
struct Budget {
  std::int64_t remaining = 0;
  std::int64_t extra = 0;
  bool timed = false;

  void set(const std::string &name, std::int64_t value, bool black) {
    if (name == (black ? "btime" : "wtime")) {
      remaining = value;
      timed = true;
    } else if (name == "byoyomi" || name == (black ? "binc" : "winc")) {
      extra = value;
      timed = true;
    }
  }
};

std::string answer(const chinpansy::Game &game,
                   const chinpansy::Mini &model,
                   chinpansy::Limits limits,
                   const std::atomic_bool &stop) {
  const auto start = Clock::now();
  const auto result = chinpansy::search(game, model, limits, stop);
  const auto elapsed = std::max<std::int64_t>(1, std::chrono::duration_cast<Ms>(Clock::now() - start).count());
  const auto nps = result.nodes * 1000 / static_cast<std::uint64_t>(elapsed);
  std::ostringstream text;
  text << "info depth " << result.depth << " nodes " << result.nodes << " time " << elapsed << " nps " << nps;
  if (result.depth > 0) {
    if (result.score > 28000) {
      text << " score mate " << 30000 - result.score;
    } else if (result.score < -28000) {
      text << " score mate " << -30000 - result.score;
    } else {
      text << " score cp " << result.score * 10 / 9;
    }
  }
  if (result.move) {
    text << " pv " << result.move->usi();
  }
  text << "\nbestmove " << (result.move ? result.move->usi() : "resign");
  return text.str();
}
} // namespace

void send(const std::string &text) {
#ifdef __EMSCRIPTEN__
  std::cout << text << '\n' << std::flush;
#else
  // 探索中のisreadyに対する応答と探索結果が行の途中で混ざらないようにする。
  std::osyncstream(std::cout) << text << '\n' << std::flush;
#endif
}

Request request(std::istream &input, const chinpansy::Game *game) {
  Request command;
  Budget budget;
  bool bounded = false;
  std::string name;
  while (input >> name) {
    if (name == "mate") {
      command.mate = true;
      break;
    }
    if (name == "infinite" || name == "ponder") {
      command.wait = true;
      continue;
    }
    std::int64_t value = 0;
    if (!(input >> value)) {
      break;
    }
    value = std::clamp<std::int64_t>(value, 0, 2147483647);
    if (name == "depth") {
      command.limits.depth = static_cast<int>(std::clamp<std::int64_t>(value, 1, 127));
      bounded = true;
    } else if (name == "nodes") {
      command.limits.nodes = static_cast<std::uint64_t>(std::max<std::int64_t>(value, 1));
      bounded = true;
    } else if (name == "movetime") {
      command.limits.time = Ms{std::max<std::int64_t>(value, 1)};
      bounded = true;
    } else {
      budget.set(name, value, (game != nullptr) && game->position().turn() == chinpansy::Color::Black);
    }
  }
  if (budget.timed && command.limits.time.count() == 0) {
    command.limits.time = Ms{std::max<std::int64_t>(1, (budget.remaining / 30) + budget.extra - 10)};
  } else if (!bounded && !command.wait) {
    command.limits.time = Ms{1000};
  }
  return command;
}

Thinking::~Thinking() {
  finish(false);
}
void Thinking::finish(bool respond) {
  stop_.store(true);
#ifndef __EMSCRIPTEN__
  if (worker_.joinable()) {
    worker_.join();
  }
#endif
  if (respond && pending_) {
    send(*pending_);
  }
  pending_.reset();
}
void Thinking::output(std::string text, bool wait) {
  if (wait) {
    pending_ = std::move(text);
  } else {
    send(text);
  }
}
void Thinking::start(const chinpansy::Game &game, const chinpansy::Mini &model, Request request) {
  stop_.store(false);
#ifdef __EMSCRIPTEN__
  // 同期式の検証用WASMでは、未完了の探索へ別コマンドを送れない。
  if (request.wait) {
    request.limits.time = Ms{100};
  }
  output(answer(game, model, request.limits, stop_), request.wait);
#else
  worker_ = std::jthread(
      [this, game, model, request]() { output(answer(game, model, request.limits, stop_), request.wait); });
#endif
}
} // namespace usi
