#pragma once

#include "chinpansy/move.hpp"
#include "chinpansy/position.hpp"
#include "chinpansy/types.hpp"
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace chinpansy {

namespace detail {
struct SearchAccess;
}

enum class Reason : std::uint8_t {
  Checkmate,
  NoLegalMoves,
  Repetition,
  PerpetualCheck,
  MoveLimit,
  Declaration,
  Resignation
};

struct Result {
  std::optional<Color> winner;
  Reason reason;
  bool operator==(const Result &) const = default;
};

class Game {
public:
  // 手数制限は開始局面からの実着手数。SFENの手数は含まない。
  explicit Game(Position position = Position::initial(), std::optional<std::uint32_t> max_plies = std::nullopt);

  [[nodiscard]] const Position &position() const;
  // 終局後は空。次の着手・巻き戻しで参照は無効になる。
  [[nodiscard]] std::span<const Move> legal_moves() const;
  [[nodiscard]] std::optional<Move> last_move(std::size_t offset = 0) const;
  [[nodiscard]] std::optional<Result> result() const;

  [[nodiscard]] std::expected<void, std::string> play(Move move);
  [[nodiscard]] std::expected<void, std::string> play(std::string_view usi);
  [[nodiscard]] bool can_declare_win() const;
  [[nodiscard]] bool declare_win();
  [[nodiscard]] bool resign();
  // 投了・宣言はそれだけを取り消す。それ以外は盤面を一手戻す。
  [[nodiscard]] bool undo();

private:
  struct Entry {
    std::uint64_t hash_before;
    Move move;
    bool gave_check;
  };

  friend struct detail::SearchAccess;
  void play_legal(Move move, std::vector<Move> &scratch, bool tactical_only = false);
  void undo_legal(std::vector<Move> *saved_moves);
  [[nodiscard]] std::optional<Result> adjudicate() const;
  [[nodiscard]] std::optional<Result> repetition() const;

  Position position_;
  std::optional<std::uint32_t> max_plies_;
  std::vector<Entry> history_;
  std::vector<Move> moves_;
  std::optional<Result> result_;
};
} // namespace chinpansy
