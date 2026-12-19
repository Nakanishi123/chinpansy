#include "chinpansy/game.hpp"
#include "chinpansy/move.hpp"
#include "chinpansy/search.hpp"
#include "model_io.hpp"
#include <array>
#include <chrono>
#include <cstddef>
#include <iostream>
#include <span>
#include <sstream>
#include <string>
#include <string_view>

namespace {
using chinpansy::Game;
using chinpansy::Limits;
using chinpansy::Searcher;
using chinpansy::SearchOptions;

struct Variant {
  std::string_view name;
  bool SearchOptions::*disable;
};

constexpr std::array variants{Variant{.name = "all", .disable = nullptr},
                              Variant{.name = "no_table", .disable = &SearchOptions::table},
                              Variant{.name = "no_history", .disable = &SearchOptions::history},
                              Variant{.name = "no_killers", .disable = &SearchOptions::killers},
                              Variant{.name = "no_see", .disable = &SearchOptions::see},
                              Variant{.name = "no_exchange_pruning", .disable = &SearchOptions::prune_exchanges},
                              Variant{.name = "no_lmr", .disable = &SearchOptions::lmr},
                              Variant{.name = "fixed_lmr", .disable = &SearchOptions::adaptive_lmr},
                              Variant{.name = "no_null", .disable = &SearchOptions::null_move},
                              Variant{.name = "no_continuation", .disable = &SearchOptions::continuation},
                              Variant{.name = "full_generation", .disable = &SearchOptions::tactical_generation},
                              Variant{.name = "no_delta", .disable = &SearchOptions::delta_pruning},
                              Variant{.name = "no_mate", .disable = &SearchOptions::mate_search},
                              Variant{.name = "no_extension", .disable = &SearchOptions::check_extension},
                              Variant{.name = "no_aspiration", .disable = &SearchOptions::aspiration},
                              Variant{.name = "no_futility", .disable = &SearchOptions::futility},
                              Variant{.name = "no_late_pruning", .disable = &SearchOptions::late_pruning}};

void measure(Searcher &searcher, const Game &game, std::size_t index, Variant variant) {
  // 深さを揃え、過去の局面や別の設定で得た候補手を持ち込まない。
  searcher.new_game();
  Limits limits{.depth = 5, .nodes = 150000};
  if (variant.disable != nullptr) {
    limits.options.*(variant.disable) = false;
  }
  const auto start = std::chrono::steady_clock::now();
  const auto result = searcher.run(game, limits, false);
  const auto elapsed = std::chrono::steady_clock::now() - start;
  const auto &stats = result.stats;
  std::cout << index << ',' << variant.name << ',' << result.depth << ',' << (result.move ? result.move->usi() : "-")
            << ',' << result.score << ',' << result.nodes << ',' << stats.qnodes << ',' << stats.evaluations << ','
            << stats.cached_evaluations << ',' << stats.table_cutoffs << ',' << stats.reductions << ','
            << stats.researches << ',' << stats.exchange_prunes << ',' << stats.futility_prunes << ','
            << stats.late_prunes << ',' << stats.aspiration_retries << ',' << stats.reduced_plies << ','
            << stats.null_searches << ',' << stats.null_cutoffs << ',' << stats.delta_prunes << ','
            << stats.check_extensions << ',' << stats.mate_nodes << ','
            << std::chrono::duration_cast<std::chrono::microseconds>(elapsed).count() << '\n';
}
} // namespace

int main(int argc, char **argv) {
  const std::span args(argv, static_cast<std::size_t>(argc));
  if (args.size() != 2) {
    std::cerr << "使い方: search-bench 評価関数ディレクトリ < 平手からの手順（1行1局面、空行は初期局面）\n";
    return 2;
  }
  const auto model = chinpansy::io::read_mini(args.back());
  if (!model) {
    std::cerr << model.error() << '\n';
    return 1;
  }
  Searcher searcher(*model);
  std::size_t index = 0;
  std::cout << "position,variant,depth,move,score,nodes,qnodes,eval,eval_hits,tt_cuts,lmr,researches,"
               "see_cuts,futility_cuts,late_cuts,retries,reduced_plies,null_searches,null_cuts,delta_cuts,"
               "extensions,mate_nodes,time_us\n";
  for (std::string line; std::getline(std::cin, line);) {
    ++index;
    Game game;
    std::istringstream moves(line);
    for (std::string token; moves >> token;) {
      if (!game.play(token)) {
        std::cerr << index << "行目に不正な手: " << token << '\n';
        return 1;
      }
    }
    for (const auto variant : variants) {
      measure(searcher, game, index, variant);
    }
  }
  return index == 0 ? 1 : 0;
}
