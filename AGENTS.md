# AGENTS.md

## Architecture

- Keep `core/` pure C++23 without GUI, platform, or external library dependencies
- Use `std::optional` for normal absence, `std::expected` for recoverable failures, and translate third-party exceptions at integration boundaries.
- Implement shogi rules and algorithms independently. Do not consult or port YaneuraOu, Stockfish, or other GPL engine code. Record references in `docs/references.md`.

## Workflow

- Run `just check` after changes
- Run `just tidy` and `just format-check` to verify static analysis and formatting
- Create a branch from main for each group of related changes, even when no PR is required. Commit incrementally on that branch. Merge or push only when explicitly requested for that action. Use --no-ff for merges and delete the branch after merging.

## C++ Coding Guidelines

- Follow the [C++ Core Guidelines](https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines)
- Prioritize memory safety, lifetime safety, type safety, and RAII
- Prefer value semantics and explicit ownership
- Avoid undefined behavior and unsafe operations
- Follow the project's clang-format and clang-tidy configurations
- Do not suppress diagnostics or weaken safety checks merely to make code pass

## Language

- Write commit messages and code comments in Japanese.
