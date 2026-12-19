#include "chinpansy/mini.hpp"
#include "chinpansy/move.hpp"
#include "chinpansy/position.hpp"
#include "chinpansy/types.hpp"
#include "weights.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <span>
#include <string>
#include <utility>

namespace chinpansy {
namespace {
constexpr std::size_t plane = 81;
constexpr std::size_t regular = 1548;
constexpr std::size_t kings = regular + plane;
constexpr std::array hands{Kind::Pawn, Kind::Lance, Kind::Knight, Kind::Silver, Kind::Gold, Kind::Bishop, Kind::Rook};

std::size_t orient(Color view, Square sq) {
  const std::size_t n = std::to_underlying(sq);
  return view == Color::Black ? n : 80 - n;
}

std::size_t board_id(Color view, Square sq, Piece piece) {
  // 金と同じ動きの成駒は金の面にまとめる。各駒に自分・相手の2面がある。
  constexpr std::array<std::size_t, 15> groups{0, 0, 1, 2, 3, 4, 5, 7, 0, 4, 4, 4, 4, 6, 8};
  const auto base = piece.kind == Kind::King ? kings : 90 + (2 * plane * groups.at(std::to_underlying(piece.kind)));
  return base + (view == piece.color ? 0 : plane) + orient(view, sq);
}

std::size_t hand_id(Color view, Color owner, Kind kind, int ordinal) {
  // 1枚目から順に有効にする。各陣営につき最大枚数+1の領域を使用する。
  constexpr std::array<std::size_t, 8> start{0, 1, 39, 49, 59, 69, 79, 85};
  constexpr std::array<std::size_t, 8> stride{0, 19, 5, 5, 5, 5, 3, 3};
  const auto k = std::to_underlying(kind);
  return start.at(k) + (owner == view ? 0 : stride.at(k)) + static_cast<std::size_t>(ordinal);
}

template <class Callback> void visit_features(const Position &pos, Color view, Callback visitor) {
  for (const auto owner : {Color::Black, Color::White}) {
    auto pieces = pos.occupied(owner);
    while (const auto sq = pieces.pop_first()) {
      visitor(board_id(view, *sq, pos.at(*sq)));
    }
    for (const auto kind : hands) {
      const int count = pos.hand(owner, kind);
      for (int n = 0; n < count; ++n) {
        visitor(hand_id(view, owner, kind, n));
      }
    }
  }
}

std::size_t stage(const detail::Weights &weights, const Position &pos) {
  double logit = 0;
  for (const auto view : {Color::Black, Color::White}) {
    const auto row = orient(view, pos.king(view)) * regular;
    visit_features(pos, view, [&](std::size_t id) {
      if (id < regular) {
        logit += weights.progress.at(row + id);
      }
    });
  }
  const double probability = 1.0 / (1.0 + std::exp(-logit));
  return std::min(std::size_t{7}, static_cast<std::size_t>(8 * probability));
}

int clip(std::int64_t value) {
  return static_cast<int>(std::clamp<std::int64_t>(value, 0, 127));
}

using Input = std::array<std::int16_t, 4096>;

template <std::size_t N>
std::int32_t product(const std::array<std::int16_t, N> &values, const std::array<std::int8_t, N> &weights) {
  std::int32_t result = 0;
  for (std::size_t i = 0; i < N; ++i) {
    result += values.at(i) * weights.at(i);
  }
  return result;
}

int predict(const detail::Head &head, const Input &input) {
  // 中間層は二乗と通常の2通り。格納幅32のうち後半16はパディング。
  std::array<std::int16_t, 32> hidden{};
  for (std::size_t unit = 0; unit < 8; ++unit) {
    const auto value = static_cast<std::int64_t>(head.bias1.at(unit)) + product(input, head.layer1.at(unit));
    const auto bounded = std::clamp<std::int64_t>(value, -8192, 8192);
    hidden.at(unit) = static_cast<std::int16_t>(clip((bounded * bounded) >> 19));
    hidden.at(unit + 8) = static_cast<std::int16_t>(clip(value >> 6));
  }
  std::int64_t result = head.bias3;
  for (std::size_t unit = 0; unit < 64; ++unit) {
    const auto value = static_cast<std::int64_t>(head.bias2.at(unit)) + product(hidden, head.layer2.at(unit));
    result += static_cast<std::int64_t>(clip(value >> 6) * head.layer3.at(unit));
  }
  return static_cast<int>(std::clamp<std::int64_t>(result / 24, -28000, 28000));
}
} // namespace

Mini::Mini(std::shared_ptr<const detail::Weights> weights) : weights_(std::move(weights)) {}
std::expected<Mini, std::string> Mini::load(std::span<const std::byte> nn, std::span<const std::byte> progress) {
  auto weights = detail::load_weights(nn, progress);
  if (!weights) {
    return std::unexpected(weights.error());
  }
  return Mini(std::move(*weights));
}
int Mini::evaluate(const Position &position) const {
  return MiniEvaluator(*this, position).evaluate(position);
}

MiniEvaluator::MiniEvaluator(const Mini &model, const Position &initial) : weights_(model.weights_) {
  for (const auto view : {Color::Black, Color::White}) {
    const auto index = std::to_underlying(view);
    std::ranges::copy(weights_->bias, sums_.at(index).begin());
    visit_features(initial, view, [&](std::size_t id) { add(index, id, 1); });
  }
}

void MiniEvaluator::add(std::size_t view, std::size_t index, int sign) {
  auto &sum = sums_.at(view);
  const auto &feature = weights_->features.at(index);
  for (std::size_t i = 0; i < sum.size(); ++i) {
    sum.at(i) += sign * feature.at(i);
  }
  // 玉には持ち主別の面と、両者共通の位置の面がある。
  if (index >= kings) {
    add(view, regular + ((index - kings) % plane), sign);
  }
}

void MiniEvaluator::update(const Position &before, Move move, bool undo) {
  const auto mover = before.turn();
  const int sign = undo ? -1 : 1;
  for (const auto view : {Color::Black, Color::White}) {
    const auto index = std::to_underlying(view);
    if (const auto from = move.from()) {
      add(index, board_id(view, *from, before.at(*from)), -sign);
    } else {
      add(index, hand_id(view, mover, move.moving(), before.hand(mover, move.moving()) - 1), -sign);
    }
    if (move.captured() != Kind::Empty) {
      const auto kind = unpromote(move.captured());
      add(index, board_id(view, move.to(), before.at(move.to())), -sign);
      add(index, hand_id(view, mover, kind, before.hand(mover, kind)), sign);
    }
    const auto kind = move.is_promotion() ? promote(move.moving()) : move.moving();
    add(index, board_id(view, move.to(), {.kind = kind, .color = mover}), sign);
  }
}

int MiniEvaluator::evaluate(const Position &position) const {
  Input input{};
  std::size_t base = 0;
  for (const auto view : {position.turn(), opposite(position.turn())}) {
    const auto &sum = sums_.at(std::to_underlying(view));
    for (std::size_t i = 0; i < 2048; ++i) {
      input.at(base + i) = static_cast<std::int16_t>((clip(sum.at(i)) * clip(sum.at(i + 2048))) >> 7);
    }
    base += 2048;
  }
  return predict(weights_->heads.at(stage(*weights_, position)), input);
}
} // namespace chinpansy
