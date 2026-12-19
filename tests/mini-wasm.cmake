find_program(NODE node REQUIRED)
set(input "build/wasm/mini-usi.in")
file(WRITE "${input}" "usi
setoption name Policy value Mini
setoption name EvalDir value /eval
isready
usinewgame
position startpos moves 7g7f 3c3d 2g2f 8c8d 8h2b+ 3a2b B*4e
eval
position sfen 8k/9/7KG/9/9/9/9/9/9 b - 1
go depth 1
quit
")
execute_process(COMMAND "${NODE}" tools/wasm-usi.cjs build/wasm/usi/chinpansy-usi.cjs build/eval
  INPUT_FILE "${input}" OUTPUT_VARIABLE output COMMAND_ERROR_IS_FATAL ANY TIMEOUT 30)
if(NOT output MATCHES "Final evaluation: 313 cp .side to move., 282 .internal units."
   OR NOT output MATCHES "score mate 1 pv 1c1b\nbestmove 1c1b")
  message(FATAL_ERROR "11miniのWASM検証に失敗しました:\n${output}")
endif()
message(STATUS "WASM: 11miniの評価値と1手詰めを確認しました")
