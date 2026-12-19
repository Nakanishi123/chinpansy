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
    find core tests tools \( -name '*.cpp' -o -name '*.hpp' \) -exec clang-format -i {} +

format-check:
    find core tests tools \( -name '*.cpp' -o -name '*.hpp' \) -exec clang-format --dry-run --Werror {} +

perft depth="4": release
    build/release/tools/perft {{depth}}

wasm: (build "wasm")
    node build/wasm/tools/perft.js 3

selfplay pairs="5": release
    build/release/tools/selfplay {{pairs}}
