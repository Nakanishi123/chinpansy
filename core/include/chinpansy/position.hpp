#pragma once
#include "chinpansy/bitboard.hpp"
#include "chinpansy/move.hpp"
#include "chinpansy/types.hpp"
#include <array>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace chinpansy {
class Game;
namespace detail {
struct MoveAccess;
}
class Position {
public:
  [[nodiscard]] static Position initial();
  [[nodiscard]] static std::expected<Position, std::string> from_sfen(std::string_view text);
  [[nodiscard]] std::string sfen() const;
  [[nodiscard]] Piece at(Square sq) const;
  [[nodiscard]] int hand(Color color, Kind kind) const;
  [[nodiscard]] Color turn() const;
  [[nodiscard]] std::uint64_t ply() const;
  [[nodiscard]] std::uint64_t hash() const;
  [[nodiscard]] Bitboard occupied(Color color) const;
  [[nodiscard]] Bitboard pieces(Kind kind) const;
  [[nodiscard]] Square king(Color color) const;
  [[nodiscard]] bool in_check(Color color) const;
  [[nodiscard]] std::vector<Move> legal_moves() const;
  [[nodiscard]] std::optional<Move> find_move(std::string_view usi) const;
  [[nodiscard]] std::optional<Move> unpack(PackedMove packed) const;
  bool operator==(const Position &) const = default;

private:
  Position() = default;
  friend class Game;
  friend struct detail::MoveAccess;
  // 合法手を書き込み、手番側が王手を受けているかも同時に返す。
  // 静止探索専用の短縮時も、合法手の有無と王手回避の全候補を保つ。
  bool generate_legal_moves(std::vector<Move> &moves, bool tactical_only = false) const;
  void make_move(Move move);
  void unmake_move(Move move);
  void replace(Square sq, Piece piece);
  void set_hand(Color color, Kind kind, int count);
  void switch_turn();
  bool read_board(std::string_view text);
  bool read_hands(std::string_view text);

  std::array<Piece, 81> board_{};
  std::array<std::array<int, 8>, 2> hands_{};
  std::array<Bitboard, 2> occupied_{};
  std::array<Bitboard, 15> pieces_{};
  Color turn_ = Color::Black;
  std::uint64_t ply_ = 1;
  std::uint64_t hash_ = 0;
};
} // namespace chinpansy
