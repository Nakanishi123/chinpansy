add_executable(chinpansy-usi main.cpp)
target_link_libraries(chinpansy-usi PRIVATE chinpansy::chinpansy)
target_compile_definitions(chinpansy-usi PRIVATE CHINPANSY_VERSION="${PROJECT_VERSION}")
