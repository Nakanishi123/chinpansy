add_executable(perft perft.cpp)
target_link_libraries(perft PRIVATE chinpansy::chinpansy)
target_include_directories(perft PRIVATE ../core/src)

add_executable(legal legal.cpp)
target_link_libraries(legal PRIVATE chinpansy::chinpansy)

add_executable(selfplay selfplay.cpp)
target_link_libraries(selfplay PRIVATE chinpansy::chinpansy)

add_executable(mini-bench mini-bench.cpp)
target_link_libraries(mini-bench PRIVATE chinpansy::chinpansy)
target_include_directories(mini-bench PRIVATE ../usi)
if(EMSCRIPTEN)
  # Node.jsのローカル計測専用。テスト対象のモデルをホストから読む。
  target_link_options(mini-bench PRIVATE -sENVIRONMENT=node -sNODERAWFS=1
    -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=2097152)
endif()

if(NOT EMSCRIPTEN)
  add_executable(search-bench search-bench.cpp)
  target_link_libraries(search-bench PRIVATE chinpansy::chinpansy)
  target_include_directories(search-bench PRIVATE ../usi)
endif()
