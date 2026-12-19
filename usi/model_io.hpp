#pragma once
#include "chinpansy/mini.hpp"
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>
#include <vector>

namespace chinpansy::io {
inline std::expected<std::vector<char>, std::string> read_bytes(const std::filesystem::path &path) {
  std::ifstream file(path, std::ios::binary | std::ios::ate);
  const std::streamoff length = file.tellg();
  if (length <= 0 || length > static_cast<std::streamoff>(24 * 1024 * 1024)) {
    return std::unexpected("cannot open or invalid size: " + path.filename().string());
  }
  std::vector<char> data(static_cast<std::size_t>(length));
  file.seekg(0);
  if (!file.read(data.data(), length)) {
    return std::unexpected("cannot read model file");
  }
  return data;
}
inline std::expected<Mini, std::string> read_mini(const std::filesystem::path &dir) {
  const auto nn = read_bytes(dir / "nn.bin");
  if (!nn) {
    return std::unexpected(nn.error());
  }
  const auto progress = read_bytes(dir / "progress.bin");
  if (!progress) {
    return std::unexpected(progress.error());
  }
  return Mini::load(std::as_bytes(std::span{*nn}), std::as_bytes(std::span{*progress}));
}
} // namespace chinpansy::io
