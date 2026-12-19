#include "chinpansy/game.hpp"
#include "chinpansy/policy.hpp"
#include "chinpansy/position.hpp"
#include <charconv>
#include <cstdint>
#include <expected>
#include <iostream>
#include <optional>
#include <random>
#include <sstream>
#include <string>
#include <system_error>
#include <utility>

namespace {
using chinpansy::Game;
using chinpansy::Player;
using chinpansy::Policy;
using chinpansy::Position;

void identify() {
  std::cout << "id name Chinpansy " CHINPANSY_VERSION "\n"
               "id author Chinpansy contributors\n"
               "option name Policy type combo default Beginner var Beginner var Random\n"
               "option name Seed type spin default 0 min 0 max 2147483647\n"
               "usiok\n";
}

std::expected<Position, std::string> start_position(std::istream &input) {
  std::string type;
  input >> type;
  if (type == "startpos") {
    return Position::initial();
  }
  if (type != "sfen") {
    return std::unexpected("expected startpos or sfen");
  }
  std::string sfen;
  for (int field = 0; field < 4; ++field) {
    std::string value;
    if (!(input >> value)) {
      return std::unexpected("incomplete sfen");
    }
    sfen += value + ' ';
  }
  return Position::from_sfen(sfen);
}

std::expected<Game, std::string> parse_game(std::istream &input) {
  const auto position = start_position(input);
  if (!position) {
    return std::unexpected(position.error());
  }
  Game game{*position};
  std::string word;
  if (input >> word && word != "moves") {
    return std::unexpected("expected moves");
  }
  while (input >> word) {
    if (!game.play(word)) {
      return std::unexpected("illegal move: " + word);
    }
  }
  return game;
}

struct Options {
  Policy policy = Policy::Beginner;
  std::uint32_t seed = 0;

  bool set(std::istream &input) {
    std::string name_tag;
    std::string name;
    std::string value_tag;
    std::string value;
    std::string extra;
    if (!(input >> name_tag >> name >> value_tag >> value) || name_tag != "name" || value_tag != "value" ||
        input >> extra) {
      return false;
    }
    if (name == "Policy" && (value == "Beginner" || value == "Random")) {
      policy = value == "Beginner" ? Policy::Beginner : Policy::Random;
      return true;
    }
    if (name == "Seed") {
      std::uint32_t parsed = 0;
      const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), parsed);
      if (error == std::errc{} && end == value.data() + value.size() && parsed <= 2147483647U) {
        seed = parsed;
        return true;
      }
    }
    return false;
  }

  [[nodiscard]] Player make_player() const {
    return {policy, seed == 0 ? std::random_device{}() : seed};
  }
};

class Session {
public:
  void handle(const std::string &command, std::istream &input) {
    if (command == "usi") {
      identify();
    } else if (command == "isready") {
      std::cout << "readyok\n";
    } else if (command == "setoption") {
      if (options_.set(input)) {
        player_ = options_.make_player();
      } else {
        std::cout << "info string invalid option\n";
      }
    } else if (command == "usinewgame" || command == "gameover") {
      pending_.reset();
      game_.reset();
      if (command == "usinewgame") {
        player_ = options_.make_player();
      }
    } else if (command == "position") {
      set_position(input);
    } else if (command == "go") {
      go(input);
    } else if (command == "stop" || command == "ponderhit") {
      respond();
    }
  }

private:
  void set_position(std::istream &input) {
    pending_.reset();
    auto parsed = parse_game(input);
    if (!parsed) {
      // 前局面や、反則直前までの棋譜で誤って応答しない。
      game_.reset();
      std::cout << "info string invalid position: " << parsed.error() << '\n';
      return;
    }
    game_ = std::move(*parsed);
  }

  std::string best_move() {
    if (game_) {
      if (game_->can_declare_win()) {
        return "win";
      }
      if (const auto move = player_.choose(*game_)) {
        return move->usi();
      }
    }
    return "resign";
  }

  void go(std::istream &input) {
    std::string mode;
    input >> mode;
    if (mode == "mate") {
      std::cout << "checkmate notimplemented\n";
      return;
    }
    // 先読みしない方針のため即決する。無制限・先読み待機時だけ送信を保留。
    pending_ = best_move();
    if (mode != "infinite" && mode != "ponder") {
      respond();
    }
  }

  void respond() {
    if (pending_) {
      std::cout << "bestmove " << *pending_ << '\n';
      pending_.reset();
    }
  }

  Options options_;
  Player player_ = options_.make_player();
  std::optional<Game> game_;
  std::optional<std::string> pending_;
};
} // namespace

int main() {
  Session session;
  for (std::string line; std::getline(std::cin, line);) {
    std::istringstream input(line);
    std::string command;
    input >> command;
    if (command == "quit") {
      break;
    }
    session.handle(command, input);
    std::cout.flush();
  }
}
