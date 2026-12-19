#pragma once

#include "chinpansy/move.hpp"
#include "chinpansy/position.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <span>
#include <string>
#include <variant>

namespace chinpansy {
namespace detail {
struct Weights;
}

class Mini {
public:
  [[nodiscard]] static std::expected<Mini, std::string> load(std::span<const std::byte> nn,
                                                             std::span<const std::byte> progress);
  [[nodiscard]] int evaluate(const Position &position) const;

private:
  friend class MiniEvaluator;
  explicit Mini(std::shared_ptr<const detail::Weights> weights);
  std::shared_ptr<const detail::Weights> weights_;
};

// 一つの探索経路に対応する差分状態。重みは読み取り専用で共有する。
class MiniEvaluator {
public:
  MiniEvaluator(const Mini &model, const Position &initial);
  [[nodiscard]] int evaluate(const Position &position) const;
  // 合法手に限る。進めるときも巻き戻すときも着手前の局面を指定する。
  void update(const Position &before, Move move, bool undo);

private:
  template <typename Value> using Sums = std::array<std::array<Value, 4096>, 2>;
  std::shared_ptr<const detail::Weights> weights_;
  std::variant<Sums<std::int16_t>, Sums<std::int32_t>> sums_;
  std::array<double, 2> progress_{};
};
} // namespace chinpansy
