execute_process(
  COMMAND "${ENGINE}"
  INPUT_FILE "${CMAKE_CURRENT_LIST_DIR}/usi.in"
  OUTPUT_VARIABLE actual
  RESULT_VARIABLE status
  TIMEOUT 10
)
# 固定シードで棋譜の再構築と対局ごとの乱数初期化も検証する。
# 無制限・先読み中は isready の応答が bestmove よりも先に来る。
set(expected "id name Chinpansy ${VERSION}+11mini
id author Chinpansy contributors
option name Policy type combo default Beginner var Beginner var Random var Mini
option name EvalDir type string default eval
option name Seed type spin default 0 min 0 max 2147483647
option name LMRHistory type spin default 512 min 1 max 18000
option name NullReduction type spin default 2 min 0 max 4
option name ContinuationPercent type spin default 100 min 0 max 100
option name DeltaMargin type spin default 180 min 0 max 2000
option name CheckExtensions type spin default 2 min 0 max 4
option name MateNodes type spin default 4096 min 0 max 65535
usiok
info string invalid option
info string invalid option
info string invalid option
info string invalid option
readyok
bestmove 9g9f
readyok
bestmove 9g9f
readyok
bestmove 1a2a
status black
bestmove resign
status declaration
bestmove win
info string invalid position: illegal move: 7g7f
bestmove resign
info string invalid position: 玉の枚数または駒の総数が不正です
bestmove resign
status draw
status playing
bestmove 4g4f
")
if(NOT status STREQUAL "0" OR NOT actual STREQUAL expected)
  message(FATAL_ERROR "USI応答が不正です (${status})\n期待値:\n${expected}\n実際:\n${actual}")
endif()
