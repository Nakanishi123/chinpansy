#pragma once

#include "chinpansy/mini.hpp"
#include "model_io.hpp"

namespace chinpansy {
inline const Mini &test_model() {
  static const auto model = io::read_mini(CHINPANSY_MINI_DIR).value();
  return model;
}
} // namespace chinpansy
