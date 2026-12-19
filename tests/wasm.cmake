find_program(NODE node REQUIRED)
execute_process(
  COMMAND "${NODE}" build/wasm/tools/perft.js 4
  OUTPUT_VARIABLE result COMMAND_ERROR_IS_FATAL ANY TIMEOUT 30)
if(NOT result MATCHES "nodes=719731 ")
  message(FATAL_ERROR "WASMでのPerftが一致しません: ${result}")
endif()
message(STATUS "WASM: ${result}")
execute_process(
  COMMAND build/release/tools/selfplay 5
  OUTPUT_VARIABLE native COMMAND_ERROR_IS_FATAL ANY TIMEOUT 30)
execute_process(
  COMMAND "${NODE}" build/wasm/tools/selfplay.js 5
  OUTPUT_VARIABLE wasm COMMAND_ERROR_IS_FATAL ANY TIMEOUT 30)
if(NOT native STREQUAL wasm OR native STREQUAL "")
  message(FATAL_ERROR "ネイティブ版とWASM版の自己対局の結果が一致しません")
endif()
message(STATUS "ネイティブ版とWASM版で10局の棋譜と対局結果が一致しました")
