#include "chinpansy/game.hpp"
#include "chinpansy/move.hpp"
#include "chinpansy/policy.hpp"
#include "chinpansy/position.hpp"
#include "chinpansy/types.hpp"

#include <charconv>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>

namespace {
using chinpansy::Color;
using chinpansy::Game;
using chinpansy::Kind;
using chinpansy::Move;
using chinpansy::Player;
using chinpansy::Policy;
using chinpansy::Position;
using chinpansy::Reason;

constexpr std::uint32_t max_pairs = 5;

std::optional<std::uint32_t> parse_pairs(std::span<char *> args) {
  if (args.size() == 1) {
    return max_pairs;
  }
  if (args.size() != 2) {
    return std::nullopt;
  }
  const std::string_view text = args.back();
  std::uint32_t count = 0;
  const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), count);
  if (error != std::errc{} || end != text.data() + text.size() || count == 0 || count > max_pairs) {
    return std::nullopt;
  }
  return count;
}

std::string_view reason_name(Reason reason) {
  switch (reason) {
  case Reason::Checkmate:
    return "checkmate";
  case Reason::NoLegalMoves:
    return "no_legal_moves";
  case Reason::Repetition:
    return "repetition";
  case Reason::PerpetualCheck:
    return "perpetual_check";
  case Reason::MoveLimit:
    return "move_limit";
  case Reason::Declaration:
    return "declaration";
  case Reason::Resignation:
    return "resignation";
  }
  return "unknown";
}

struct Stats {
  int wins = 0;
  int moves = 0;
  int captures = 0;
  int returns = 0;

  void record(Move move, std::optional<Move> previous) {
    ++moves;
    if (move.captured() != Kind::Empty) {
      ++captures;
    }
    // 前回の自分の着手と移動元・先が逆の手を数える。駒取りを伴う場合も含む。
    if (previous && previous->from() == move.to() && previous->to() == move.from()) {
      ++returns;
    }
  }

  void print(std::string_view policy) const {
    const auto rate = [this](int count) { return moves == 0 ? 0.0 : 100.0 * count / moves; };
    std::cout << policy << " wins=" << wins << " moves=" << moves << " captures=" << captures
              << " capture_rate=" << rate(captures) << "% returns=" << returns << " return_rate=" << rate(returns)
              << "%\n";
  }
};

bool play_game(std::uint32_t pair, Color beginner_side, Stats &beginner_stats, Stats &random_stats) {
  // 同じ組では各方針の乱数シードを固定し、先後のみ入れ替える。
  const std::uint32_t seed = 20261219 + (2 * pair);
  Player beginner{Policy::Beginner, seed};
  Player random{Policy::Random, seed + 1};
  Game game{Position::initial(), 320};
  std::string record = "position startpos moves";
  int plies = 0;
  while (!game.result()) {
    if (game.can_declare_win()) {
      if (!game.declare_win()) {
        return false;
      }
      break;
    }
    const bool is_beginner = game.position().turn() == beginner_side;
    auto &player = is_beginner ? beginner : random;
    const auto move = player.choose(game);
    const auto previous = game.last_move(1);
    // Game::playが候補一覧と照合し、捕獲駒を含む不正な手を拒否する。
    if (!move || !game.play(*move)) {
      std::cerr << record << '\n';
      return false;
    }
    auto &stats = is_beginner ? beginner_stats : random_stats;
    stats.record(*move, previous);
    record += ' ';
    record += move->usi();
    ++plies;
  }

  const auto result = game.result();
  if (!result) {
    return false;
  }
  std::string_view winner = "draw";
  if (result->winner == beginner_side) {
    ++beginner_stats.wins;
    winner = "Beginner";
  } else if (result->winner) {
    ++random_stats.wins;
    winner = "Random";
  }
  std::cout << "pair=" << pair + 1 << " black=" << (beginner_side == Color::Black ? "Beginner" : "Random")
            << " beginner_seed=" << seed << " random_seed=" << seed + 1 << " plies=" << plies
            << " reason=" << reason_name(result->reason) << " winner=" << winner << '\n'
            << record << '\n';
  return true;
}
} // namespace

int main(int argc, char **argv) {
  const auto pairs = parse_pairs({argv, static_cast<std::size_t>(argc)});
  if (!pairs) {
    std::cerr << "使い方: selfplay [組数: 1～5]\n";
    return 2;
  }
  Stats beginner;
  Stats random;
  for (std::uint32_t pair = 0; pair < *pairs; ++pair) {
    for (const auto side : {Color::Black, Color::White}) {
      if (!play_game(pair, side, beginner, random)) {
        std::cerr << "自己対局の手続きに失敗しました\n";
        return 1;
      }
    }
  }
  std::cout << std::fixed << std::setprecision(2);
  beginner.print("Beginner");
  random.print("Random");
}
