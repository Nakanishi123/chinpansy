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
  void add(std::size_t view, std::size_t index, int sign);
  std::shared_ptr<const detail::Weights> weights_;
  std::array<std::array<std::int32_t, 4096>, 2> sums_{};
};
} // namespace chinpansy
