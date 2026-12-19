include(FetchContent)
FetchContent_Declare(doctest
  URL https://codeload.github.com/doctest/doctest/tar.gz/refs/tags/v2.5.3
  URL_HASH SHA256=174ebc4e769928959614789c5b4e9c3d0a0f81a62bb608756b127bfebfb21331
  SYSTEM EXCLUDE_FROM_ALL
)
FetchContent_MakeAvailable(doctest)

add_executable(chinpansy-tests types.cpp position.cpp rules.cpp reference.cpp game.cpp policy.cpp see.cpp
  search_table.cpp continuation.cpp null_move.cpp mate.cpp selectivity.cpp)
target_compile_definitions(chinpansy-tests PRIVATE DOCTEST_CONFIG_SUPER_FAST_ASSERTS)
target_link_libraries(chinpansy-tests PRIVATE chinpansy::chinpansy doctest::doctest_with_main)
target_include_directories(chinpansy-tests PRIVATE ../core/src)
include("${doctest_SOURCE_DIR}/scripts/cmake/doctest.cmake")
doctest_discover_tests(chinpansy-tests)

if(TARGET perft)
  function(check_perft depth nodes)
    add_test(NAME perft-${depth} COMMAND perft ${depth})
    set_tests_properties(perft-${depth} PROPERTIES PASS_REGULAR_EXPRESSION "nodes=${nodes} ")
  endfunction()
  check_perft(0 1)
  check_perft(1 30)
  check_perft(2 900)
  check_perft(3 25470)
  check_perft(4 719731)
  add_test(NAME perft-pawn-drop COMMAND perft 3 "2Rskl3/9/4G4/9/9/9/9/9/8K b P 1")
  set_tests_properties(perft-pawn-drop PROPERTIES PASS_REGULAR_EXPRESSION "nodes=50650 ")
  add_test(NAME perft-double-check COMMAND perft 3 "k3r4/9/9/9/9/7b1/9/9/4K4 b GSNL 1")
  set_tests_properties(perft-double-check PROPERTIES PASS_REGULAR_EXPRESSION "nodes=24908 ")
  if(CMAKE_BUILD_TYPE STREQUAL "Release")
    check_perft(5 19861490)
  endif()
endif()

if(TARGET selfplay)
  add_test(NAME selfplay COMMAND selfplay 1)
endif()

if(TARGET chinpansy-usi)
  add_test(NAME usi COMMAND ${CMAKE_COMMAND}
    -DENGINE=$<TARGET_FILE:chinpansy-usi> -DVERSION=${PROJECT_VERSION} -P ${CMAKE_CURRENT_SOURCE_DIR}/usi.cmake)
endif()

set(CHINPANSY_MINI_DIR "" CACHE PATH "11mini実データ試験用のディレクトリ。未指定なら取得も試験もしない")
if(CHINPANSY_MINI_DIR)
  add_executable(mini-tests mini.cpp search.cpp)
  target_compile_definitions(mini-tests PRIVATE DOCTEST_CONFIG_SUPER_FAST_ASSERTS
    CHINPANSY_MINI_DIR="${CHINPANSY_MINI_DIR}")
  target_include_directories(mini-tests PRIVATE ../usi)
  target_link_libraries(mini-tests PRIVATE chinpansy::chinpansy doctest::doctest_with_main)
  # モデルの展開を1プロセスで共有する。
  add_test(NAME mini COMMAND mini-tests)
  if(TARGET chinpansy-usi)
    add_test(NAME mini-usi COMMAND ${CMAKE_COMMAND}
      -DENGINE=$<TARGET_FILE:chinpansy-usi> -DEVAL_DIR=${CHINPANSY_MINI_DIR}
      -P ${CMAKE_CURRENT_SOURCE_DIR}/mini-usi.cmake)
  endif()
endif()
