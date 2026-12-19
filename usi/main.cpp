#include "chinpansy/game.hpp"
#include "chinpansy/mini.hpp"
#include "model_io.hpp"
#include "think.hpp"
#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#endif
#include "chinpansy/policy.hpp"
#include "chinpansy/position.hpp"
#include "chinpansy/types.hpp"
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
  std::cout << "id name Chinpansy " CHINPANSY_VERSION "+11mini\n"
               "id author Chinpansy contributors\n"
               "option name Policy type combo default Beginner var Beginner var Random var Mini\n"
               "option name EvalDir type string default eval\n"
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
  bool mini = false;
  std::string directory = "eval";
  std::uint32_t seed = 0;

  bool set(std::istream &input) {
    std::string name_tag;
    std::string name;
    std::string value_tag;
    std::string value;
    if (!(input >> name_tag >> name >> value_tag) || name_tag != "name" || value_tag != "value" ||
        !std::getline(input >> std::ws, value)) {
      return false;
    }
    if (name == "EvalDir") {
      directory = std::move(value);
      return true;
    }
    if (name == "Policy" && (value == "Beginner" || value == "Random" || value == "Mini")) {
      mini = value == "Mini";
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
    if (command == "stop" || command == "ponderhit") {
      thinking_.finish(true);
      return;
    }
    if (command == "isready") {
      ready();
      return;
    }
    if (command == "usi") {
      thinking_.finish(false);
      identify();
    } else if (command == "setoption") {
      thinking_.finish(false);
      const auto directory = options_.directory;
      if (options_.set(input)) {
        if (!options_.mini || directory != options_.directory) {
          model_.reset();
        }
        player_ = options_.make_player();
      } else {
        std::cout << "info string invalid option\n";
      }
    } else if (command == "usinewgame" || command == "gameover") {
      thinking_.finish(false);
      game_.reset();
      if (command == "usinewgame") {
        player_ = options_.make_player();
      }
    } else if (command == "position") {
      thinking_.finish(false);
      set_position(input);
    } else if (command == "go") {
      thinking_.finish(false);
      go(input);
    } else if (command == "game_status") {
      show_status();
    } else if (command == "eval") {
      show_evaluation();
    }
  }

private:
  void ready() {
    if (options_.mini && !model_) {
      auto loaded = chinpansy::io::read_mini(options_.directory);
      if (!loaded) {
        std::cout << "info string error loading 11mini: " << loaded.error() << '\n';
      } else {
        model_ = std::move(*loaded);
      }
    }
    usi::send("readyok");
  }

  // 比較ツール用の拡張。終局後のbestmove resignだけでは千日手を区別できない。
  void show_status() const {
    if (!game_) {
      usi::send("info string error game_status requires position");
      return;
    }
    const auto result = game_->result();
    if (!result) {
      usi::send(game_->can_declare_win() ? "status declaration" : "status playing");
    } else if (!result->winner) {
      usi::send("status draw");
    } else {
      usi::send(result->winner == chinpansy::Color::Black ? "status black" : "status white");
    }
  }

  void show_evaluation() const {
    if (model_ && game_) {
      const int value = model_->evaluate(game_->position());
      usi::send("Final evaluation: " + std::to_string(value * 10 / 9) + " cp (side to move), " + std::to_string(value) +
                " (internal units)");
    } else {
      usi::send("info string error eval requires Mini, isready and position");
    }
  }

  void set_position(std::istream &input) {
    auto parsed = parse_game(input);
    if (!parsed) {
      // 前局面や、反則直前までの棋譜で誤って応答しない。
      game_.reset();
      std::cout << "info string invalid position: " << parsed.error() << '\n';
      return;
    }
    game_ = std::move(*parsed);
  }

  void go(std::istream &input) {
    const auto request = usi::request(input, game_ ? &*game_ : nullptr);
    if (request.mate) {
      std::cout << "checkmate notimplemented\n";
      return;
    }
    if (!game_ || game_->result()) {
      thinking_.output("bestmove resign", request.wait);
    } else if (game_->can_declare_win()) {
      thinking_.output("bestmove win", request.wait);
    } else if (!options_.mini) {
      const auto move = player_.choose(*game_);
      thinking_.output(move ? "bestmove " + move->usi() : "bestmove resign", request.wait);
    } else if (model_) {
      thinking_.start(*game_, *model_, request);
    } else {
      std::cout << "info string error 11mini unavailable; set EvalDir and call isready\n";
      thinking_.output("bestmove resign", request.wait);
    }
  }

  Options options_;
  Player player_ = options_.make_player();
  std::optional<Game> game_;
  std::optional<chinpansy::Mini> model_;
  usi::Thinking thinking_;
};

bool dispatch(Session &session, std::string line) {
  if (line.ends_with('\r')) {
    line.pop_back();
  }
  std::istringstream input(line);
  std::string command;
  input >> command;
  if (command == "quit") {
    return false;
  }
  if (!command.empty()) {
    session.handle(command, input);
  }
  std::cout.flush();
  return true;
}
} // namespace

#ifdef __EMSCRIPTEN__
extern "C" EMSCRIPTEN_KEEPALIVE void usi_command(const char *line) {
  static Session session;
  dispatch(session, line);
}
#else
int main() {
  Session session;
  for (std::string line; std::getline(std::cin, line);) {
    if (!dispatch(session, std::move(line))) {
      break;
    }
  }
}
#endif
