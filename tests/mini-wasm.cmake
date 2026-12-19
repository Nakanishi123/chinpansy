find_program(NODE node REQUIRED)
file(READ "${CMAKE_CURRENT_LIST_DIR}/../docs/search-options.usi" settings)
set(input "build/wasm/mini-usi.in")
file(WRITE "${input}" "usi
${settings}
setoption name Policy value Mini
setoption name EvalDir value /eval
isready
usinewgame
position startpos moves 7g7f 3c3d 2g2f 8c8d 8h2b+ 3a2b B*4e
eval
position sfen 8k/9/7KG/9/9/9/9/9/9 b - 1
go depth 1
position sfen 8k/9/6K2/9/9/9/9/9/9 b 2Sr 1
go depth 3
position sfen 8k/9/5K3/9/9/9/9/9/9 b GL 1
go depth 5
setoption name MateNodes value 0
usinewgame
position sfen 8k/9/5K3/9/9/9/9/9/9 b GL 1
go nodes 3000
usinewgame
position startpos
go depth 5
quit
")
execute_process(COMMAND "${NODE}" tools/wasm-usi.cjs build/wasm/usi/chinpansy-usi.cjs build/eval
  INPUT_FILE "${input}" OUTPUT_VARIABLE output COMMAND_ERROR_IS_FATAL ANY TIMEOUT 30)
if(output MATCHES "info string invalid option" OR NOT output MATCHES "Final evaluation: 313 cp .side to move., 282 .internal units."
   OR NOT output MATCHES "score mate 1 pv 1c1b\nbestmove 1c1b"
   OR NOT output MATCHES "score mate 3 pv S[*]2b\nbestmove S[*]2b"
   OR NOT output MATCHES "score mate 5 pv L[*]1d\nbestmove L[*]1d"
   OR NOT output MATCHES "info depth [0-9]+ nodes 3000 time "
   OR NOT output MATCHES "info depth 5 nodes [0-9]+ time [0-9]+ nps [0-9]+ score cp -?[0-9]+ pv ")
  message(FATAL_ERROR "11miniのWASM検証に失敗しました:\n${output}")
endif()
message(STATUS "WASM: 11miniの評価値、1・3・5手詰め、通常探索を確認しました")
