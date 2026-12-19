#pragma once

#include "chinpansy/game.hpp"
#include "chinpansy/move.hpp"
#include <cstdint>
#include <optional>
#include <random>

namespace chinpansy {
enum class Policy : std::uint8_t { Random, Beginner };

class Player {
public:
  Player(Policy policy, std::uint32_t seed) : policy_(policy), random_(seed) {}
  // 宣言・投了は対局側で扱う。終局していれば指し手なし。
  [[nodiscard]] std::optional<Move> choose(const Game &game);

private:
  [[nodiscard]] std::uint32_t draw(std::uint32_t bound);
  Policy policy_;
  std::mt19937 random_;
};
} // namespace chinpansy
