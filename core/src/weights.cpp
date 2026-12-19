#include "weights.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>

namespace chinpansy::detail {
namespace {
using Bytes = std::span<const std::byte>;
constexpr std::string_view architecture =
    "ModelType=SFNNWithoutPsqt;Features=K-A2(Friend)[1791->4096x2],Network=SFNN-4096{LayerStack=8}";
constexpr std::size_t feature_count = 1791;
constexpr std::size_t progress_count = std::size_t{81} * 1548;
static_assert(sizeof(double) == 8 && std::numeric_limits<double>::is_iec559);
static_assert(std::endian::native == std::endian::little || std::endian::native == std::endian::big);

class Reader {
public:
  explicit Reader(Bytes data) : remaining_(data) {}

  [[nodiscard]] bool empty() const {
    return remaining_.empty();
  }

  bool match(std::string_view text) {
    return std::ranges::equal(take(text.size()), std::as_bytes(std::span{text}));
  }

  bool match(std::uint32_t expected) {
    std::uint32_t actual = 0;
    return read(std::span{&actual, 1}) && actual == expected;
  }

  // 連続する数値の表現だけをコピーし、構造体のパディングや入力のアライメントには依存しない。
  template <typename T, std::size_t N> bool read(std::span<T, N> values) {
    const auto source = take(values.size_bytes());
    if (source.size() != values.size_bytes()) {
      return false;
    }
    std::ranges::copy(source, std::as_writable_bytes(values).begin());
    if constexpr (sizeof(T) > 1 && std::endian::native == std::endian::big) {
      for (auto &value : values) {
        std::ranges::reverse(std::as_writable_bytes(std::span{&value, 1}));
      }
    }
    return true;
  }

  Bytes compressed(std::size_t count) {
    std::uint32_t length = 0;
    if (!match("COMPRESSED_LEB128") || !read(std::span{&length, 1}) || length < count || length > 3 * count) {
      return {};
    }
    return take(length);
  }

private:
  Bytes take(std::size_t size) {
    if (remaining_.size() < size) {
      return {};
    }
    const auto bytes = remaining_.first(size);
    remaining_ = remaining_.subspan(size);
    return bytes;
  }

  Bytes remaining_;
};

// 符号付き16ビットのLEB128は最長3バイト。最大21ビット分を集めてから符号を復元する。
bool decode_value(Bytes &data, std::int16_t &value) {
  std::uint32_t bits = 0;
  for (unsigned shift = 0; shift <= 14 && !data.empty(); shift += 7) {
    const auto byte = std::to_integer<std::uint32_t>(data.front());
    data = data.subspan(1);
    bits |= (byte & 0x7FU) << shift;
    if ((byte & 0x80U) != 0) {
      continue;
    }
    const auto sign = (byte & 0x40U) != 0 ? 1U << (shift + 7) : 0U;
    const auto result = static_cast<std::int32_t>(bits) - static_cast<std::int32_t>(sign);
    // 前のバイトまでで表せる値の冗長な符号拡張も拒否する。
    if (!std::in_range<std::int16_t>(result) || (shift == 7 && result >= -64 && result < 64) ||
        (shift == 14 && result >= -8192 && result < 8192)) {
      return false;
    }
    value = static_cast<std::int16_t>(result);
    return true;
  }
  return false;
}

bool decode_rows(Bytes data, std::span<Row> rows) {
  for (auto &row : rows) {
    for (auto &value : row) {
      if (!decode_value(data, value)) {
        return false;
      }
    }
  }
  return data.empty();
}

// 読み込み時に符号を拡張。第2層は各32列のうち後半16列がパディング。
template <std::size_t Stride, std::size_t Rows, std::size_t Columns>
bool read_layer(Reader &reader, std::array<std::array<std::int16_t, Columns>, Rows> &layer) {
  static_assert(Columns <= Stride);
  std::array<std::int8_t, Stride> packed{};
  for (auto &row : layer) {
    if (!reader.read(std::span{packed})) {
      return false;
    }
    std::ranges::copy_n(packed.begin(), Columns, row.begin());
  }
  return true;
}

bool read_head(Reader &reader, Head &head) {
  return reader.match(0x6333718aU) && reader.read(std::span{head.bias1}) && read_layer<4096>(reader, head.layer1) &&
         reader.read(std::span{head.bias2}) && read_layer<32>(reader, head.layer2) &&
         reader.read(std::span{&head.bias3, 1}) && reader.read(std::span{head.layer3});
}

// 最大40駒と両玉の共通面、バイアスを任意の組合せで加算しても16ビットに収まるか。
bool narrow_row(const Row &row) {
  constexpr int limit = std::numeric_limits<std::int16_t>::max() / 43;
  return std::ranges::all_of(row, [](int value) { return value >= -limit && value <= limit; });
}

bool valid_progress(double value) {
  return std::isfinite(value) && std::abs(value) <= 1.0;
}
} // namespace

std::expected<std::shared_ptr<const Weights>, std::string> load_weights(Bytes nn, Bytes progress) {
  if (progress.size() != progress_count * sizeof(double)) {
    return std::unexpected("progress.binのサイズが不正です");
  }
  Reader reader{nn};
  if (!reader.match(0x7af32f16U) || !reader.match(0x3c203b32U) || !reader.match(architecture.size()) ||
      !reader.match(architecture) || !reader.match(0x5f134ab8U)) {
    return std::unexpected("nn.binの形式またはネットワーク構造が11miniと異なります");
  }
  constexpr auto width = std::tuple_size_v<Row>;
  const auto bias = reader.compressed(width);
  const auto features = reader.compressed(feature_count * width);
  if (bias.empty() || features.empty()) {
    return std::unexpected("nn.binの圧縮ブロックが不正です");
  }

  auto weights = std::make_shared<Weights>();
  for (auto &head : weights->heads) {
    if (!read_head(reader, head)) {
      return std::unexpected("nn.binの出力層が不正です");
    }
  }
  if (!reader.empty()) {
    return std::unexpected("nn.binの末尾に余分なデータがあります");
  }
  weights->progress.resize(progress_count);
  if (!Reader{progress}.read(std::span{weights->progress}) || !std::ranges::all_of(weights->progress, valid_progress)) {
    return std::unexpected("progress.binの進行度の重みが不正です");
  }
  weights->features.resize(feature_count);
  if (!decode_rows(bias, std::span{&weights->bias, 1}) || !decode_rows(features, weights->features)) {
    return std::unexpected("nn.binの圧縮データが不正です");
  }
  weights->narrow_sums = narrow_row(weights->bias) && std::ranges::all_of(weights->features, narrow_row);
  // 11miniの進行度は2^-16刻み。加減算中の値は高々80項なので丸めが発生しない。
  weights->exact_progress = std::ranges::all_of(weights->progress, [](double value) {
    const double scaled = value * 65536;
    return scaled == std::trunc(scaled);
  });
  return weights;
}
} // namespace chinpansy::detail
