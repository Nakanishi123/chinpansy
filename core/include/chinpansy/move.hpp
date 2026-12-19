#pragma once
#include "chinpansy/types.hpp"
#include <cstdint>
#include <optional>
#include <string>

namespace chinpansy {
enum class PackedMove : std::uint16_t {};

class Move {
public:
  [[nodiscard]] static Move normal(Square from, Square to, bool promotion, Kind moving, Kind captured);
  [[nodiscard]] static Move drop(Kind kind, Square to);
  [[nodiscard]] std::optional<Square> from() const;
  [[nodiscard]] Square to() const;
  [[nodiscard]] Kind moving() const;
  [[nodiscard]] Kind captured() const;
  [[nodiscard]] bool is_drop() const;
  [[nodiscard]] bool is_promotion() const;
  [[nodiscard]] PackedMove packed() const;
  [[nodiscard]] std::string usi() const;
  bool operator==(const Move &) const = default;

private:
  explicit Move(std::uint32_t bits) : bits_(bits) {}
  std::uint32_t bits_;
};
static_assert(sizeof(Move) == 4 && sizeof(PackedMove) == 2);
} // namespace chinpansy
