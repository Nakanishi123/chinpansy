#include "chinpansy/position.hpp"
#include "chinpansy/types.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace chinpansy {
namespace {
constexpr std::array hand_order{
    Kind::Rook, Kind::Bishop, Kind::Gold, Kind::Silver, Kind::Knight, Kind::Lance, Kind::Pawn};
constexpr std::array material_limits{0, 18, 4, 4, 4, 4, 2, 2};

std::optional<Piece> decode_piece(char letter) {
  const bool white = letter >= 'a' && letter <= 'z';
  const auto upper = white ? static_cast<char>(letter - 'a' + 'A') : letter;
  const auto pos = piece_letters.find(upper);
  if (pos == std::string_view::npos || pos == 0) {
    return std::nullopt;
  }
  return Piece{.kind = static_cast<Kind>(pos), .color = white ? Color::White : Color::Black};
}

char encode_piece(Kind kind, Color color) {
  const char letter = piece_letters.at(std::to_underlying(unpromote(kind)));
  return color == Color::White ? static_cast<char>(letter - 'A' + 'a') : letter;
}

std::string_view next_field(std::string_view &text) {
  constexpr std::string_view spaces = " \t\r\n";
  const auto start = text.find_first_not_of(spaces);
  if (start == std::string_view::npos) {
    text = {};
    return {};
  }
  text.remove_prefix(start);
  const auto field = text.substr(0, text.find_first_of(spaces));
  text.remove_prefix(field.size());
  return field;
}

bool consume(std::string_view &text, char symbol) {
  if (!text.starts_with(symbol)) {
    return false;
  }
  text.remove_prefix(1);
  return true;
}

std::optional<Piece> consume_piece(std::string_view &text) {
  const bool promoted = consume(text, '+');
  if (text.empty()) {
    return std::nullopt;
  }
  auto piece = decode_piece(text.front());
  if (!piece || (promoted && promote(piece->kind) == piece->kind)) {
    return std::nullopt;
  }
  if (promoted) {
    piece->kind = promote(piece->kind);
  }
  text.remove_prefix(1);
  return piece;
}

bool valid_material(const Position &position) {
  for (const auto color : {Color::Black, Color::White}) {
    if ((position.pieces(Kind::King) & position.occupied(color)).count() != 1) {
      return false;
    }
  }
  return std::ranges::all_of(hand_order, [&position](Kind kind) {
    const auto on_board = position.pieces(kind) | position.pieces(promote(kind));
    const int total = on_board.count() + position.hand(Color::Black, kind) + position.hand(Color::White, kind);
    return total <= material_limits.at(std::to_underlying(kind));
  });
}

bool valid_placement(const Position &position) {
  for (const auto color : {Color::Black, Color::White}) {
    const auto side = position.occupied(color);
    auto pawns = position.pieces(Kind::Pawn) & side;
    std::array<bool, 10> files{};
    while (const auto sq = pawns.pop_first()) {
      if (std::exchange(files.at(static_cast<std::size_t>(file_of(*sq))), true)) {
        return false;
      }
    }
    const int last = color == Color::Black ? 1 : 9;
    const int second_last = color == Color::Black ? 2 : 8;
    const auto knights = position.pieces(Kind::Knight) & side;
    const auto restricted = knights | ((position.pieces(Kind::Pawn) | position.pieces(Kind::Lance)) & side);
    for (int file = 1; file <= 9; ++file) {
      if (restricted.test(square(file, last)) || knights.test(square(file, second_last))) {
        return false;
      }
    }
  }
  return true;
}

void append_rank(std::string &text, const Position &position, int rank) {
  int spaces = 0;
  for (int file = 9; file > 0; --file) {
    const auto piece = position.at(square(file, rank));
    if (piece.kind == Kind::Empty) {
      ++spaces;
      continue;
    }
    if (spaces > 0) {
      text += static_cast<char>('0' + spaces);
      spaces = 0;
    }
    if (piece.kind != unpromote(piece.kind)) {
      text += '+';
    }
    text += encode_piece(piece.kind, piece.color);
  }
  if (spaces > 0) {
    text += static_cast<char>('0' + spaces);
  }
}
} // namespace

Position Position::initial() {
  static const Position start = from_sfen("lnsgkgsnl/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL b - 1").value();
  return start;
}

bool Position::read_board(std::string_view text) {
  for (int rank = 1; rank <= 9; ++rank) {
    if (rank != 1 && !consume(text, '/')) {
      return false;
    }
    int file = 9;
    while (file > 0) {
      if (text.empty()) {
        return false;
      }
      if (text.front() >= '1' && text.front() <= '9') {
        file -= text.front() - '0';
        text.remove_prefix(1);
        if (file < 0 || (!text.empty() && text.front() >= '1' && text.front() <= '9')) {
          return false;
        }
        continue;
      }
      const auto piece = consume_piece(text);
      if (!piece) {
        return false;
      }
      replace(square(file, rank), *piece);
      --file;
    }
  }
  return text.empty();
}

bool Position::read_hands(std::string_view text) {
  if (text == "-") {
    return true;
  }
  while (!text.empty()) {
    int count = 1;
    if (text.front() >= '0' && text.front() <= '9') {
      const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), count);
      if (error != std::errc{} || count < 2 || text.front() == '0' || end == text.data() + text.size()) {
        return false;
      }
      text.remove_prefix(static_cast<std::size_t>(end - text.data()));
    }
    const auto piece = decode_piece(text.front());
    if (!piece || piece->kind == Kind::King || hand(piece->color, piece->kind) != 0 ||
        count > material_limits.at(std::to_underlying(piece->kind))) {
      return false;
    }
    set_hand(piece->color, piece->kind, count);
    text.remove_prefix(1);
  }
  return true;
}

std::expected<Position, std::string> Position::from_sfen(std::string_view text) {
  const auto board = next_field(text);
  const auto side = next_field(text);
  const auto hands = next_field(text);
  const auto ply = next_field(text);
  if (ply.empty() || !next_field(text).empty()) {
    return std::unexpected("SFENは盤面・手番・持ち駒・手数の4項目です");
  }
  Position position;
  if (!position.read_board(board)) {
    return std::unexpected("盤面の表記が不正です");
  }
  if (side == "w") {
    position.switch_turn();
  } else if (side != "b") {
    return std::unexpected("手番はbまたはwです");
  }
  if (!position.read_hands(hands)) {
    return std::unexpected("持ち駒の表記が不正です");
  }
  std::uint32_t count = 0;
  const auto [end, error] = std::from_chars(ply.data(), ply.data() + ply.size(), count);
  if (error != std::errc{} || end != ply.data() + ply.size() || count == 0) {
    return std::unexpected("手数は1～4294967295の整数です");
  }
  position.ply_ = count;
  if (!valid_material(position)) {
    return std::unexpected("玉の枚数または駒の総数が不正です");
  }
  if (!valid_placement(position)) {
    return std::unexpected("二歩または行き所のない駒があります");
  }
  if (position.in_check(opposite(position.turn_))) {
    return std::unexpected("手番でない側の玉に王手がかかっています");
  }
  return position;
}

std::string Position::sfen() const {
  std::string text;
  for (int rank = 1; rank <= 9; ++rank) {
    if (rank != 1) {
      text += '/';
    }
    append_rank(text, *this, rank);
  }
  text += turn_ == Color::Black ? " b " : " w ";
  const auto start = text.size();
  for (const auto color : {Color::Black, Color::White}) {
    for (const auto kind : hand_order) {
      const auto count = hand(color, kind);
      if (count > 1) {
        text += std::to_string(count);
      }
      if (count > 0) {
        text += encode_piece(kind, color);
      }
    }
  }
  if (start == text.size()) {
    text += '-';
  }
  text += ' ';
  text += std::to_string(ply_);
  return text;
}
} // namespace chinpansy
