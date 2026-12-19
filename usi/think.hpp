#pragma once
#include "chinpansy/game.hpp"
#include "chinpansy/mini.hpp"
#include "chinpansy/search.hpp"
#include <atomic>
#include <istream>
#include <optional>
#include <string>
#ifndef __EMSCRIPTEN__
#include <thread>
#endif

namespace usi {
void send(const std::string &text);

struct Request {
  chinpansy::Limits limits;
  bool wait = false;
  bool mate = false;
};
[[nodiscard]] Request request(std::istream &input, const chinpansy::Game *game);

class Thinking {
public:
  Thinking() = default;
  ~Thinking();
  Thinking(const Thinking &) = delete;
  Thinking(Thinking &&) = delete;
  Thinking &operator=(const Thinking &) = delete;
  Thinking &operator=(Thinking &&) = delete;

  void start(const chinpansy::Game &game, const chinpansy::Mini &model, Request request);
  void output(std::string text, bool wait);
  void finish(bool respond);

private:
  std::atomic_bool stop_{false};
  std::optional<std::string> pending_;
#ifndef __EMSCRIPTEN__
  std::jthread worker_;
#endif
};
} // namespace usi
