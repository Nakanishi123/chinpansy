#include "mate.hpp"
#include "chinpansy/game.hpp"
#include "chinpansy/move.hpp"
#include "move_access.hpp"
#include "search_access.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

namespace chinpansy::detail {
namespace {
constexpr int max_depth = 5;

// 中断やコールバックの例外でも、呼び出し元の履歴と合法手バッファを元に戻す。
class ScopedMove {
public:
  ScopedMove(Game &game, Move move, std::vector<Move> &saved) : game_(game), saved_(saved) {
    SearchAccess::push(game_, move, saved_);
  }
  ScopedMove(const ScopedMove &) = delete;
  ScopedMove &operator=(const ScopedMove &) = delete;
  ScopedMove(ScopedMove &&) = delete;
  ScopedMove &operator=(ScopedMove &&) = delete;
  ~ScopedMove() {
    SearchAccess::pop(game_, saved_);
  }

private:
  Game &game_;
  std::vector<Move> &saved_;
};

enum class Proof : std::uint8_t { Mate, Escape, Stopped };

struct Solver {
  std::array<std::vector<Move>, max_depth> saved{};
  std::optional<Mate> solution;
  bool tried_check = false;

  Proof prove(Game &game, int ply, int limit, const std::function<bool()> &visit) {
    const bool attacker = ply % 2 == 0;
    if (const auto result = game.result()) {
      return !attacker && result->reason == Reason::Checkmate ? Proof::Mate : Proof::Escape;
    }

    // 攻め方は王手を一つ証明すればよい。玉方は合駒も含め全応手を調べる。
    for (const auto move : game.legal_moves()) {
      if (attacker && !SearchAccess::gives_check(game, move)) {
        continue;
      }
      if (!visit()) {
        return Proof::Stopped;
      }
      tried_check = true;
      const auto child = descend(game, move, ply, limit, visit);
      if (child == Proof::Stopped) {
        return child;
      }
      if (attacker && child == Proof::Mate) {
        if (ply == 0) {
          solution = Mate{.move = move, .plies = limit};
        }
        return child;
      }
      if (!attacker && child == Proof::Escape) {
        return child;
      }
    }
    return attacker ? Proof::Escape : Proof::Mate;
  }

  Proof descend(Game &game, Move move, int ply, int limit, const std::function<bool()> &visit) {
    if (ply + 1 == limit) {
      // 奇数手目の王手。詰みは千日手・手数上限より優先されるので合法な応手が一つでもあれば十分。
      auto after = game.position();
      MoveAccess::make(after, move);
      return MoveAccess::has_evasion(after) ? Proof::Escape : Proof::Mate;
    }
    const ScopedMove branch(game, move, saved.at(static_cast<std::size_t>(ply)));
    return prove(game, ply + 1, limit, visit);
  }
};
} // namespace

std::optional<Mate> find_mate(Game &game, int max_plies, const std::function<bool()> &visit) {
  Solver solver;
  for (int limit = 1; limit <= max_depth && limit <= max_plies; limit += 2) {
    if (solver.prove(game, 0, limit, visit) != Proof::Escape || !solver.tried_check) {
      break;
    }
  }
  return solver.solution;
}
} // namespace chinpansy::detail
