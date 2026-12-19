#include "chinpansy/game.hpp"
#include "chinpansy/move.hpp"
#include "chinpansy/position.hpp"
#include "chinpansy/types.hpp"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace chinpansy {
namespace {
constexpr bool in_enemy_camp(Color side, Square sq) {
  return side == Color::Black ? rank_of(sq) <= 3 : rank_of(sq) >= 7;
}

constexpr int points(Kind kind) {
  const auto raw = unpromote(kind);
  return raw == Kind::Bishop || raw == Kind::Rook ? 5 : 1;
}
} // namespace

Game::Game(Position position, std::optional<std::uint32_t> max_plies)
    : position_(position), max_plies_(max_plies), moves_(position_.legal_moves()), result_(adjudicate()) {}

const Position &Game::position() const {
  return position_;
}

std::span<const Move> Game::legal_moves() const {
  if (result_) {
    return {};
  }
  return moves_;
}

std::optional<Move> Game::last_move(std::size_t offset) const {
  if (offset >= history_.size()) {
    return std::nullopt;
  }
  return history_.at(history_.size() - offset - 1).move;
}

std::optional<Result> Game::result() const {
  return result_;
}

std::expected<void, std::string> Game::play(Move move) {
  if (result_) {
    return std::unexpected("すでに終局しています");
  }
  if (!std::ranges::contains(moves_, move)) {
    return std::unexpected("合法手ではありません");
  }
  std::vector<Move> scratch;
  play_legal(move, scratch);
  return {};
}

std::expected<void, std::string> Game::play(std::string_view usi) {
  if (result_) {
    return std::unexpected("すでに終局しています");
  }
  const auto found = std::ranges::find(moves_, usi, &Move::usi);
  if (found == moves_.end()) {
    return std::unexpected("合法なUSI指し手ではありません");
  }
  std::vector<Move> scratch;
  play_legal(*found, scratch);
  return {};
}

void Game::play_legal(Move move, std::vector<Move> &scratch, bool tactical_only) {
  history_.push_back({.hash_before = position_.hash(), .move = move, .gave_check = false});
  position_.make_move(move);
  try {
    history_.back().gave_check = position_.generate_legal_moves(scratch, tactical_only);
  } catch (...) {
    position_.unmake_move(move);
    history_.pop_back();
    throw;
  }
  moves_.swap(scratch);
  result_ = adjudicate();
}

bool Game::undo() {
  if (result_ && (result_->reason == Reason::Resignation || result_->reason == Reason::Declaration)) {
    result_.reset();
    return true;
  }
  if (history_.empty()) {
    return false;
  }
  undo_legal(nullptr);
  return true;
}

void Game::undo_legal(std::vector<Move> *saved_moves) {
  const auto move = history_.back().move;
  position_.unmake_move(move);
  if (saved_moves != nullptr) {
    moves_.swap(*saved_moves);
  } else {
    try {
      moves_ = position_.legal_moves();
    } catch (...) {
      position_.make_move(move);
      throw;
    }
  }
  history_.pop_back();
  result_.reset();
}

std::optional<Result> Game::adjudicate() const {
  if (moves_.empty()) {
    const auto side = position_.turn();
    return Result{.winner = opposite(side),
                  .reason = position_.in_check(side) ? Reason::Checkmate : Reason::NoLegalMoves};
  }
  if (const auto repeated = repetition()) {
    return repeated;
  }
  if (max_plies_ && history_.size() >= *max_plies_) {
    return Result{.winner = std::nullopt, .reason = Reason::MoveLimit};
  }
  return std::nullopt;
}

std::optional<Result> Game::repetition() const {
  // 現局面を含めて4回。候補が揃ったときだけ逆再生し、ハッシュ衝突を除外する。
  const auto key = position_.hash();
  // 手番が同じ履歴に限って調べる。衝突があっても後段で盤面と持駒を照合する。
  int candidates = 0;
  for (auto i = history_.size(); i >= 2 && candidates < 3; i -= 2) {
    if (history_.at(i - 2).hash_before == key) {
      ++candidates;
    }
  }
  if (candidates < 3) {
    return std::nullopt;
  }
  auto previous = position_;
  int matches = 0;
  std::array continuous{true, true};
  for (const auto &entry : history_ | std::views::reverse) {
    previous.unmake_move(entry.move);
    if (!entry.gave_check) {
      continuous.at(std::to_underlying(previous.turn())) = false;
    }
    if (entry.hash_before == key && previous.turn() == position_.turn() && previous.board_ == position_.board_ &&
        previous.hands_ == position_.hands_) {
      ++matches;
      if (matches == 3) {
        for (const auto side : {position_.turn(), opposite(position_.turn())}) {
          if (continuous.at(std::to_underlying(side))) {
            return Result{.winner = opposite(side), .reason = Reason::PerpetualCheck};
          }
        }
        return Result{.winner = std::nullopt, .reason = Reason::Repetition};
      }
    }
  }
  return std::nullopt;
}

bool Game::can_declare_win() const {
  const auto side = position_.turn();
  if (result_ || !in_enemy_camp(side, position_.king(side)) || position_.in_check(side)) {
    return false;
  }

  int count = 0;
  int score = 0;
  auto pieces = position_.occupied(side);
  pieces.reset(position_.king(side));
  while (const auto sq = pieces.pop_first()) {
    if (in_enemy_camp(side, *sq)) {
      ++count;
      score += points(position_.at(*sq).kind);
    }
  }
  for (const auto kind : {Kind::Pawn, Kind::Lance, Kind::Knight, Kind::Silver, Kind::Gold, Kind::Bishop, Kind::Rook}) {
    score += position_.hand(side, kind) * points(kind);
  }
  return count >= 10 && score >= (side == Color::Black ? 28 : 27);
}

bool Game::declare_win() {
  if (!can_declare_win()) {
    return false;
  }
  result_ = Result{.winner = position_.turn(), .reason = Reason::Declaration};
  return true;
}

bool Game::resign() {
  if (result_) {
    return false;
  }
  result_ = Result{.winner = opposite(position_.turn()), .reason = Reason::Resignation};
  return true;
}
} // namespace chinpansy
