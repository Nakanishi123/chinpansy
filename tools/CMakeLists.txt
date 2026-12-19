add_executable(perft perft.cpp)
target_link_libraries(perft PRIVATE chinpansy::chinpansy)
target_include_directories(perft PRIVATE ../core/src)

add_executable(legal legal.cpp)
target_link_libraries(legal PRIVATE chinpansy::chinpansy)

add_executable(selfplay selfplay.cpp)
target_link_libraries(selfplay PRIVATE chinpansy::chinpansy)
