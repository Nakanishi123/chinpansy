#include "chinpansy/game.hpp"
#include "chinpansy/mini.hpp"
#include "chinpansy/search.hpp"
#include "model_io.hpp"
#include "think.hpp"
#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#endif
#include "chinpansy/policy.hpp"
#include "chinpansy/position.hpp"
#include "chinpansy/types.hpp"
#include <array>
#include <charconv>
#include <cstdint>
#include <expected>
#include <iostream>
#include <optional>
#include <random>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace {
using chinpansy::Game;
using chinpansy::Player;
using chinpansy::Policy;
using chinpansy::Position;
using chinpansy::SearchTuning;

struct Spin {
  std::string_view name;
  std::uint16_t SearchTuning::*field;
  std::uint16_t minimum;
  std::uint16_t maximum;
};

// 公開する範囲と入力検証は同じ定義を使う。
constexpr std::array settings{
    Spin{.name = "LMRHistory", .field = &SearchTuning::lmr_history, .minimum = 1, .maximum = 18000},
    Spin{.name = "NullReduction", .field = &SearchTuning::null_reduction, .minimum = 0, .maximum = 4},
    Spin{.name = "ContinuationPercent", .field = &SearchTuning::continuation_percent, .minimum = 0, .maximum = 100},
    Spin{.name = "DeltaMargin", .field = &SearchTuning::delta_margin, .minimum = 0, .maximum = 2000},
    Spin{.name = "CheckExtensions", .field = &SearchTuning::check_extensions, .minimum = 0, .maximum = 4},
    Spin{.name = "MateNodes", .field = &SearchTuning::mate_nodes, .minimum = 0, .maximum = 65535}};

void identify() {
  std::ostringstream reply;
  reply << "id name Chinpansy " CHINPANSY_VERSION "+11mini\n"
           "id author Chinpansy contributors\n"
           "option name Policy type combo default Beginner var Beginner var Random var Mini\n"
           "option name EvalDir type string default eval\n"
           "option name Seed type spin default 0 min 0 max 2147483647\n";
  const SearchTuning defaults;
  for (const auto &setting : settings) {
    reply << "option name " << setting.name << " type spin default " << defaults.*setting.field << " min "
          << setting.minimum << " max " << setting.maximum << '\n';
  }
  reply << "usiok";
  usi::send(reply.str());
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
  SearchTuning tuning{};

  bool set(std::istream &input, Player &player) {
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
      player = make_player();
      return true;
    }
    if (name == "Seed") {
      std::uint32_t parsed = 0;
      const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), parsed);
      if (error == std::errc{} && end == value.data() + value.size() && parsed <= 2147483647U) {
        seed = parsed;
        player = make_player();
        return true;
      }
    }
    for (const auto &setting : settings) {
      if (name == setting.name) {
        std::uint16_t number = 0;
        const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), number);
        if (error != std::errc{} || end != value.data() + value.size() || number < setting.minimum ||
            number > setting.maximum) {
          return false;
        }
        tuning.*setting.field = number;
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
      if (options_.set(input, player_)) {
        if (!options_.mini || directory != options_.directory) {
          searcher_.reset();
        }
      } else {
        usi::send("info string invalid option");
      }
    } else if (command == "usinewgame" || command == "gameover") {
      thinking_.finish(false);
      game_.reset();
      if (command == "usinewgame") {
        if (searcher_) {
          searcher_->new_game();
        }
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
    if (options_.mini && !searcher_) {
      auto loaded = chinpansy::io::read_mini(options_.directory);
      if (!loaded) {
        usi::send("info string error loading 11mini: " + loaded.error());
      } else {
        searcher_.emplace(std::move(*loaded));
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
    if (searcher_ && game_) {
      const int value = searcher_->model().evaluate(game_->position());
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
      usi::send("info string invalid position: " + parsed.error());
      return;
    }
    game_ = std::move(*parsed);
  }

  void go(std::istream &input) {
    auto request = usi::request(input, game_ ? &*game_ : nullptr);
    request.limits.options.tuning = options_.tuning;
    if (request.mate) {
      usi::send("checkmate notimplemented");
      return;
    }
    if (!game_ || game_->result()) {
      thinking_.output("bestmove resign", request.wait);
    } else if (game_->can_declare_win()) {
      thinking_.output("bestmove win", request.wait);
    } else if (!options_.mini) {
      const auto move = player_.choose(*game_);
      thinking_.output(move ? "bestmove " + move->usi() : "bestmove resign", request.wait);
    } else if (searcher_) {
      thinking_.start(*game_, *searcher_, request);
    } else {
      usi::send("info string error 11mini unavailable; set EvalDir and call isready");
      thinking_.output("bestmove resign", request.wait);
    }
  }

  Options options_;
  Player player_ = options_.make_player();
  std::optional<Game> game_;
  std::optional<chinpansy::Searcher> searcher_;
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
  // 各応答側で同期してフラッシュする。入力時に別スレッドの出力をフラッシュしない。
  std::cin.tie(nullptr);
  Session session;
  for (std::string line; std::getline(std::cin, line);) {
    if (!dispatch(session, std::move(line))) {
      break;
    }
  }
}
#endif
