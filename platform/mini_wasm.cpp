#include "mini_product.hpp"
#include "weights.hpp"
#include <cstddef>
#include <cstdint>
#include <tuple>
#include <wasm_simd128.h>

namespace chinpansy::detail {
namespace {
v128_t dot(const Row &values, const Row &weights, std::size_t i) {
  return wasm_i32x4_dot_i16x8(wasm_v128_load(&values.at(i)), wasm_v128_load(&weights.at(i)));
}
} // namespace

std::int32_t mini_product(const Row &values, const Row &weights) {
  // 16ビット×8要素を一度にロードし、2要素ずつの積和を4本の32ビットレーンに累積する。
  static_assert(std::tuple_size_v<Row> % 32 == 0);
  auto first = wasm_i32x4_splat(0);
  auto second = wasm_i32x4_splat(0);
  auto third = wasm_i32x4_splat(0);
  auto fourth = wasm_i32x4_splat(0);
  for (std::size_t i = 0; i < values.size(); i += 32) {
    first = wasm_i32x4_add(first, dot(values, weights, i));
    second = wasm_i32x4_add(second, dot(values, weights, i + 8));
    third = wasm_i32x4_add(third, dot(values, weights, i + 16));
    fourth = wasm_i32x4_add(fourth, dot(values, weights, i + 24));
  }
  const auto total = wasm_i32x4_add(wasm_i32x4_add(first, second), wasm_i32x4_add(third, fourth));
  return wasm_i32x4_extract_lane(total, 0) + wasm_i32x4_extract_lane(total, 1) + wasm_i32x4_extract_lane(total, 2) +
         wasm_i32x4_extract_lane(total, 3);
}
} // namespace chinpansy::detail
