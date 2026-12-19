default:
    @just --list

build preset="debug":
    cmake --preset {{preset}}
    cmake --build --preset {{preset}}

release: (build "release")

test preset="debug": (build preset)
    ctest --preset {{preset}}

check: test

sanitize: (test "sanitize")

tidy:
    cmake --preset debug
    run-clang-tidy -p build/debug -j 4 -quiet -header-filter='/(core|usi|tests|tools)/' '^(?!.*[/]build[/]).*\.cpp$'

format:
    find core usi tests tools \( -name '*.cpp' -o -name '*.hpp' \) -exec clang-format -i {} +

format-check:
    find core usi tests tools \( -name '*.cpp' -o -name '*.hpp' \) -exec clang-format --dry-run --Werror {} +

perft depth="4": release
    build/release/tools/perft {{depth}}

bench: (build "benchmark")
    build/benchmark/tools/perft 5

wasm: release (build "wasm")
    cmake -P tests/wasm.cmake

selfplay pairs="5": release
    build/release/tools/selfplay {{pairs}}

usi: release
    build/release/usi/chinpansy-usi

mini:
    cmake -P tools/fetch-mini.cmake

mini-test: mini
    cmake --preset release -DBUILD_TESTING=ON -DCHINPANSY_MINI_DIR="$PWD/build/eval"
    cmake --build --preset release
    ctest --preset release

mini-wasm: mini wasm
    cmake -P tests/mini-wasm.cmake
