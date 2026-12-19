add_library(chinpansy STATIC
  src/move.cpp
  src/position.cpp
  src/sfen.cpp
  src/rules.cpp
  src/game.cpp
  src/policy.cpp
  src/weights.cpp
  src/mini.cpp
  src/see.cpp
  src/mate.cpp
  src/search.cpp
)
add_library(chinpansy::chinpansy ALIAS chinpansy)
target_include_directories(chinpansy PUBLIC include)
target_compile_features(chinpansy PUBLIC cxx_std_23)

option(CHINPANSY_WASM_SIMD "WASM SIMDで11miniの積和を高速化" OFF)
if(EMSCRIPTEN AND CHINPANSY_WASM_SIMD)
  target_sources(chinpansy PRIVATE ../platform/mini_wasm.cpp)
  target_include_directories(chinpansy PRIVATE src)
  target_compile_definitions(chinpansy PRIVATE CHINPANSY_CUSTOM_MINI_PRODUCT)
  target_compile_options(chinpansy PRIVATE -msimd128)
endif()
