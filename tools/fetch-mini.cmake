cmake_minimum_required(VERSION 3.28)
set(root "${CMAKE_CURRENT_LIST_DIR}/../build")
set(target "${root}/eval")

function(verify_weight name expected)
  file(SHA256 "${target}/${name}" actual)
  if(NOT actual STREQUAL expected)
    message(FATAL_ERROR "${name} が11miniの配布ファイルと一致しません。既存のファイルは上書きしません。")
  endif()
endfunction()

if(NOT EXISTS "${target}/nn.bin" AND NOT EXISTS "${target}/progress.bin")
  set(archive "${root}/TuyouraOu11mini.7z")
  file(MAKE_DIRECTORY "${root}")
  file(DOWNLOAD
    "https://storage.yaneu.com/yaneuraou/TuyouraOu11mini-SFNN_ka2_4096_8_64_progress8-epoch0010-20261003.7z"
    "${archive}"
    EXPECTED_HASH SHA256=bd5cd719e000ee3e8c4f158ecd7b56913655569fa73911bd95209f55bbb772ea
    TLS_VERIFY ON TIMEOUT 120)
  file(ARCHIVE_EXTRACT INPUT "${archive}" DESTINATION "${target}" PATTERNS nn.bin progress.bin)
endif()
verify_weight(nn.bin 45323c65135da65d6c2c364eea93a5af6a285c27ebfb07eab4afbe737ef74508)
verify_weight(progress.bin a2d18f0564639c945b5d6469e9b437cd64a526ad4fbcef02ab1d8f547d08e5f1)
file(COPY "${CMAKE_CURRENT_LIST_DIR}/../docs/11mini-LICENSE.txt" DESTINATION "${target}")
message(STATUS "つようら王11mini（MIT）を確認しました: ${target}")
