set(input "${CMAKE_CURRENT_BINARY_DIR}/mini-usi.in")
file(WRITE "${input}" "setoption name Policy value Mini
setoption name EvalDir value ${EVAL_DIR}/missing
isready
position startpos
go nodes 1
setoption name EvalDir value ${EVAL_DIR}
isready
usinewgame
position startpos
eval
go infinite
isready
stop
stop
quit
")
execute_process(COMMAND "${ENGINE}" INPUT_FILE "${input}" OUTPUT_VARIABLE output
  COMMAND_ERROR_IS_FATAL ANY TIMEOUT 30)
set(expected "^info string error loading 11mini: [^\n]+
readyok
info string error 11mini unavailable; set EvalDir and call isready
bestmove resign
readyok
Final evaluation: 43 cp .side to move., 39 .internal units.
readyok
info depth [0-9]+ nodes [0-9]+ time [0-9]+ nps [0-9]+ [^\n]*pv ([1-9][a-i][1-9][a-i])
bestmove ([1-9][a-i][1-9][a-i])
$")
if(NOT output MATCHES "${expected}" OR NOT CMAKE_MATCH_1 STREQUAL CMAKE_MATCH_2)
  message(FATAL_ERROR "11miniのUSI応答が不正です:\n${output}")
endif()
