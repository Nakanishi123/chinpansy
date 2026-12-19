#pragma once

#include "weights.hpp"
#include <cstdint>

namespace chinpansy::detail {
// 第1層の入力は0～127、重みは-128～127。どの順序で加算しても結果は32ビットに収まる。
[[nodiscard]] std::int32_t mini_product(const Row &values, const Row &weights);
} // namespace chinpansy::detail
