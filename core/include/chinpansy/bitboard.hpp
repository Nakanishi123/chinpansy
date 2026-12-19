#pragma once

#include "chinpansy/types.hpp"
#include <bit>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <utility>

namespace chinpansy {

// １〜７筋と８〜９筋に分け、どの筋もワードをまたがない。
class Bitboard {
public:
  constexpr void set(Square sq) {
    const auto bits = mask(sq);
    word(sq) |= bits;
  }
  constexpr void reset(Square sq) {
    const auto bits = mask(sq);
    word(sq) &= ~bits;
  }
  [[nodiscard]] constexpr bool test(Square sq) const {
    return ((std::to_underlying(sq) < split ? low_ : high_) & mask(sq)) != 0;
  }
  [[nodiscard]] constexpr bool empty() const {
    return (low_ | high_) == 0;
  }
  [[nodiscard]] constexpr int count() const {
    return std::popcount(low_) + std::popcount(high_);
  }
  [[nodiscard]] constexpr std::optional<Square> first() const {
    if (low_ != 0) {
      return static_cast<Square>(std::countr_zero(low_));
    }
    if (high_ != 0) {
      return static_cast<Square>(split + std::countr_zero(high_));
    }
    return std::nullopt;
  }
  [[nodiscard]] constexpr std::optional<Square> pop_first() {
    const auto result = first();
    if (result) {
      auto &bits = word(*result);
      bits &= bits - 1;
    }
    return result;
  }
  [[nodiscard]] constexpr Bitboard operator|(Bitboard rhs) const {
    rhs.low_ |= low_;
    rhs.high_ |= high_;
    return rhs;
  }
  [[nodiscard]] constexpr Bitboard operator&(Bitboard rhs) const {
    rhs.low_ &= low_;
    rhs.high_ &= high_;
    return rhs;
  }
  [[nodiscard]] constexpr Bitboard operator~() const {
    Bitboard result;
    result.low_ = ~low_ & ((std::uint64_t{1} << split) - 1);
    result.high_ = ~high_ & ((std::uint64_t{1} << (81 - split)) - 1);
    return result;
  }
  bool operator==(const Bitboard &) const = default;

private:
  static constexpr int split = 63;
  static constexpr std::uint64_t mask(Square sq) {
    const auto index = std::to_underlying(sq);
    if (index >= 81) {
      throw std::out_of_range("盤外のマス");
    }
    return std::uint64_t{1} << (index < split ? index : index - split);
  }
  constexpr std::uint64_t &word(Square sq) {
    return std::to_underlying(sq) < split ? low_ : high_;
  }
  std::uint64_t low_ = 0;
  std::uint64_t high_ = 0;
};
} // namespace chinpansy
