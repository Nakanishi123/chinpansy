#include "chinpansy/mini.hpp"
#include "chinpansy/move.hpp"
#include "chinpansy/position.hpp"
#include "chinpansy/types.hpp"
#include "mini_product.hpp"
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
#include <variant>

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

std::size_t stage(const detail::Weights &weights, const Position &pos, const std::array<double, 2> &progress) {
  double logit = progress.at(0) + progress.at(1);
  if (!weights.exact_progress) {
    // 非量子化モデルでも境界で丸め順により出力層が変わらないよう、常に元の順で集計する。
    logit = 0;
    for (const auto view : {Color::Black, Color::White}) {
      const auto row = orient(view, pos.king(view)) * regular;
      visit_features(pos, view, [&](std::size_t id) {
        if (id < regular) {
          logit += weights.progress.at(row + id);
        }
      });
    }
  }
  const double probability = 1.0 / (1.0 + std::exp(-logit));
  return std::min(std::size_t{7}, static_cast<std::size_t>(8 * probability));
}

struct Change {
  std::size_t removed;
  std::size_t added;
};

struct Changes {
  std::array<Change, 3> pairs{};
  std::size_t count = 0;
  void append(std::size_t removed, std::size_t added) {
    pairs.at(count++) = {.removed = removed, .added = added};
  }
};

Changes changes_for(const Position &before, Move move, Color view) {
  const auto mover = before.turn();
  const auto from = move.from();
  const auto moved = move.moving();
  const auto kind = move.is_promotion() ? promote(moved) : moved;
  Changes changes;
  const auto source =
      from ? board_id(view, *from, before.at(*from)) : hand_id(view, mover, moved, before.hand(mover, moved) - 1);
  changes.append(source, board_id(view, move.to(), {.kind = kind, .color = mover}));
  if (move.captured() != Kind::Empty) {
    const auto captured = unpromote(move.captured());
    changes.append(board_id(view, move.to(), before.at(move.to())),
                   hand_id(view, mover, captured, before.hand(mover, captured)));
  }
  if (from && moved == Kind::King) {
    changes.append(regular + orient(view, *from), regular + orient(view, move.to()));
  }
  return changes;
}

void update_progress(double &progress,
                     const detail::Weights &weights,
                     const Position &before,
                     Move move,
                     Color view,
                     const Changes &changes,
                     bool undo) {
  const bool king_moved = move.moving() == Kind::King && before.turn() == view;
  const auto king = king_moved && !undo ? move.to() : before.king(view);
  const auto row = orient(view, king) * regular;
  if (king_moved) {
    // 玉の位置が進行度表の行を決める。移動した側だけ新しい行で計算し直す。
    progress = 0;
    visit_features(before, view, [&](std::size_t id) {
      if (id < regular) {
        progress += weights.progress.at(row + id);
      }
    });
    if (undo) {
      return;
    }
  }
  for (std::size_t i = 0; i < changes.count; ++i) {
    const auto [removed, added] = changes.pairs.at(i);
    if (removed < regular) {
      const double diff = weights.progress.at(row + added) - weights.progress.at(row + removed);
      progress += undo ? -diff : diff;
    }
  }
}

struct RowPair {
  std::span<const std::int16_t, 4096> removed;
  std::span<const std::int16_t, 4096> added;
  [[nodiscard]] int diff(std::size_t i) const {
    return added[i] - removed[i];
  }
};

// 駒取りや玉の共通面の増減を同じループにまとめ、累積値の読み書きは1要素につき一度だけにする。
template <typename Value, typename... Pairs> void apply_changes(std::array<Value, 4096> &sum, Pairs... pairs) {
  for (std::size_t i = 0; i < sum.size(); ++i) {
    sum.at(i) = static_cast<Value>(sum.at(i) + (pairs.diff(i) + ...));
  }
}

template <typename Value>
void update_sums(std::array<Value, 4096> &sum, const detail::Weights &weights, const Changes &changes, bool undo) {
  const auto rows = [&](std::size_t i) {
    const auto [removed, added] = changes.pairs.at(i);
    return RowPair{.removed = weights.features.at(undo ? added : removed),
                   .added = weights.features.at(undo ? removed : added)};
  };
  if (changes.count == 1) {
    apply_changes(sum, rows(0));
  } else if (changes.count == 2) {
    apply_changes(sum, rows(0), rows(1));
  } else {
    apply_changes(sum, rows(0), rows(1), rows(2));
  }
}

template <typename Value> void add_feature(std::array<Value, 4096> &sum, const detail::Row &feature) {
  for (std::size_t i = 0; i < sum.size(); ++i) {
    sum.at(i) = static_cast<Value>(sum.at(i) + feature.at(i));
  }
}

template <typename Value> Value clip(Value value) {
  return std::clamp<Value>(value, 0, 127);
}

using Input = detail::Row;

template <typename Value> void activate(std::span<std::int16_t, 2048> input, const std::array<Value, 4096> &sum) {
  for (std::size_t i = 0; i < input.size(); ++i) {
    input[i] = static_cast<std::int16_t>((clip(sum.at(i)) * clip(sum.at(i + 2048))) >> 7);
  }
}

template <std::size_t N>
std::int32_t product(const std::array<std::int16_t, N> &values, const std::array<std::int16_t, N> &weights) {
  std::int32_t result = 0;
  for (std::size_t i = 0; i < N; ++i) {
    result += values.at(i) * weights.at(i);
  }
  return result;
}

int predict(const detail::Head &head, const Input &input) {
  // 中間層は二乗と通常の2通り。
  std::array<std::int16_t, 16> hidden{};
  for (std::size_t unit = 0; unit < 8; ++unit) {
    const auto value =
        static_cast<std::int64_t>(head.bias1.at(unit)) + detail::mini_product(input, head.layer1.at(unit));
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

#ifndef CHINPANSY_CUSTOM_MINI_PRODUCT
std::int32_t detail::mini_product(const Row &values, const Row &weights) {
  return product(values, weights);
}
#endif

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
  if (!weights_->narrow_sums) {
    sums_.emplace<1>();
  }
  std::visit(
      [&](auto &sums) {
        for (const auto view : {Color::Black, Color::White}) {
          const auto index = std::to_underlying(view);
          auto &sum = sums.at(index);
          const auto row = orient(view, initial.king(view)) * regular;
          std::ranges::copy(weights_->bias, sum.begin());
          visit_features(initial, view, [&](std::size_t id) {
            add_feature(sum, weights_->features.at(id));
            if (id >= kings) {
              add_feature(sum, weights_->features.at(regular + ((id - kings) % plane)));
            } else if (weights_->exact_progress) {
              progress_.at(index) += weights_->progress.at(row + id);
            }
          });
        }
      },
      sums_);
}

void MiniEvaluator::update(const Position &before, Move move, bool undo) {
  for (const auto view : {Color::Black, Color::White}) {
    const auto index = std::to_underlying(view);
    const auto changes = changes_for(before, move, view);
    if (weights_->exact_progress) {
      update_progress(progress_.at(index), *weights_, before, move, view, changes, undo);
    }
    std::visit([&](auto &sums) { update_sums(sums.at(index), *weights_, changes, undo); }, sums_);
  }
}

int MiniEvaluator::evaluate(const Position &position) const {
  const auto side = position.turn();
  Input input{};
  std::visit(
      [&](const auto &sums) {
        activate(std::span{input}.first<2048>(), sums.at(std::to_underlying(side)));
        activate(std::span{input}.last<2048>(), sums.at(std::to_underlying(opposite(side))));
      },
      sums_);
  return predict(weights_->heads.at(stage(*weights_, position, progress_)), input);
}
} // namespace chinpansy
