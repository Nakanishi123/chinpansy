#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace chinpansy::detail {
struct Head {
  std::array<std::int32_t, 8> bias1{};
  std::array<std::array<std::int16_t, 4096>, 8> layer1{};
  std::array<std::int32_t, 64> bias2{};
  std::array<std::array<std::int16_t, 16>, 64> layer2{};
  std::int32_t bias3{};
  std::array<std::int8_t, 64> layer3{};
};

using Row = std::array<std::int16_t, 4096>;

struct Weights {
  Row bias{};
  std::vector<Row> features;
  std::array<Head, 8> heads{};
  std::vector<double> progress;
  bool narrow_sums{};
  bool exact_progress{};
};

[[nodiscard]] std::expected<std::shared_ptr<const Weights>, std::string>
load_weights(std::span<const std::byte> nn, std::span<const std::byte> progress);
} // namespace chinpansy::detail
