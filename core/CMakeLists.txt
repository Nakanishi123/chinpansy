add_library(chinpansy STATIC
  src/move.cpp
  src/position.cpp
  src/sfen.cpp
  src/rules.cpp
  src/game.cpp
  src/policy.cpp
  src/weights.cpp
  src/mini.cpp
  src/search.cpp
)
add_library(chinpansy::chinpansy ALIAS chinpansy)
target_include_directories(chinpansy PUBLIC include)
target_compile_features(chinpansy PUBLIC cxx_std_23)
