#include "chinpansy/position.hpp"
#include "move_access.hpp"

#include <charconv>
#include <chrono>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <string_view>
#include <system_error>

namespace {
// 対局の終局裁定は行わず、ちょうど指定手数まで進める手順だけを数える。
std::uint64_t perft(chinpansy::Position &position, unsigned depth) {
  if (depth == 0) {
    return 1;
  }
  const auto moves = position.legal_moves();
  if (depth == 1) {
    return moves.size();
  }
  std::uint64_t nodes = 0;
  for (const auto move : moves) {
    chinpansy::detail::MoveAccess::make(position, move);
    nodes += perft(position, depth - 1);
    chinpansy::detail::MoveAccess::unmake(position, move);
  }
  return nodes;
}
} // namespace

int main(int argc, char **argv) {
  if (argc != 2 && argc != 3) {
    std::cerr << "使い方: perft <depth> [\"SFEN\"]\n";
    return 1;
  }
  const std::string_view text{argv[1]};
  unsigned depth = 0;
  const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), depth);
  if (error != std::errc{} || end != text.data() + text.size() || depth > 6) {
    std::cerr << "深さは0～6の整数で指定してください\n";
    return 1;
  }
  auto position = chinpansy::Position::initial();
  if (argc == 3) {
    const auto parsed = chinpansy::Position::from_sfen(argv[2]);
    if (!parsed) {
      std::cerr << parsed.error() << '\n';
      return 1;
    }
    position = *parsed;
  }

  const auto start = std::chrono::steady_clock::now();
  const auto nodes = perft(position, depth);
  const std::chrono::duration<double> elapsed = std::chrono::steady_clock::now() - start;
  const auto seconds = elapsed.count();
  const auto nps = seconds > 0 ? static_cast<double>(nodes) / seconds : 0.0;
  std::cout << "depth=" << depth << " nodes=" << nodes << " time_ms=" << std::fixed << std::setprecision(3)
            << seconds * 1000 << " nps=" << std::setprecision(0) << nps << '\n';
}
